#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "net/tcp_listener.h"
#include "tcp_test_client.h"

#include <algorithm>
#include <array>
#include <asio.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <iostream>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using namespace std::chrono_literals;

class EventSink
{
public:
    void Add(const bahamut::net::TcpListenerEvent& event)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            events_.push_back(event);
        }

        condition_.notify_all();
    }

    [[nodiscard]] std::optional<bahamut::net::TcpListenerEvent> WaitFor(
        bahamut::net::TcpListenerEventKind kind,
        std::chrono::milliseconds          timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        bool                         found = condition_.wait_for(
            lock,
            timeout,
            [this, kind]()
            {
                return std::any_of(
                    events_.begin(),
                    events_.end(),
                    [kind](const bahamut::net::TcpListenerEvent& event)
                    {
                        return event.kind == kind;
                    });
            });

        if (!found)
        {
            return std::nullopt;
        }

        auto iterator = std::find_if(
            events_.begin(),
            events_.end(),
            [kind](const bahamut::net::TcpListenerEvent& event)
            {
                return event.kind == kind;
            });
        return *iterator;
    }

    [[nodiscard]] bool WaitForCount(
        bahamut::net::TcpListenerEventKind kind,
        std::size_t                        expectedCount,
        std::chrono::milliseconds          timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return condition_.wait_for(
            lock,
            timeout,
            [this, kind, expectedCount]()
            {
                std::size_t count = static_cast<std::size_t>(std::count_if(
                    events_.begin(),
                    events_.end(),
                    [kind](const bahamut::net::TcpListenerEvent& event)
                    {
                        return event.kind == kind;
                    }));
                return count >= expectedCount;
            });
    }

    [[nodiscard]] std::vector<bahamut::net::TcpListenerEvent> Events()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return events_;
    }

private:
    std::mutex                                  mutex_;
    std::condition_variable                     condition_;
    std::vector<bahamut::net::TcpListenerEvent> events_;
};

void StopListener(bahamut::net::TcpListener& listener, std::thread& thread)
{
    listener.Stop();
    if (thread.joinable())
    {
        thread.join();
    }
}

class ListenerThreadCleanup
{
public:
    ListenerThreadCleanup(bahamut::net::TcpListener& listener, std::thread& thread, std::atomic_bool* stopPump = nullptr)
    : listener_(listener)
    , thread_(thread)
    , stopPump_(stopPump)
    {
    }

    ~ListenerThreadCleanup()
    {
        if (stopPump_)
        {
            stopPump_->store(true);
        }
        StopListener(listener_, thread_);
    }

    ListenerThreadCleanup(const ListenerThreadCleanup&)            = delete;
    ListenerThreadCleanup& operator=(const ListenerThreadCleanup&) = delete;

private:
    bahamut::net::TcpListener& listener_;
    std::thread&               thread_;
    std::atomic_bool*          stopPump_;
};

TEST_CASE("TCP listener binds an ephemeral localhost port", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 0;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should bind to an ephemeral localhost port");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup                   threadCleanup(listener, serverThread);
    std::optional<bahamut::net::TcpListenerEvent> listening =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::Listening, 2s);

    BAHAMUT_REQUIRE(listening.has_value(), "listener should emit a listening event");
    BAHAMUT_REQUIRE(started.localEndpoint.address == "127.0.0.1", "listener should preserve localhost address");
    BAHAMUT_REQUIRE(started.localEndpoint.port != 0, "listener should publish the selected ephemeral port");

    StopListener(listener, serverThread);
}

bool SendClientBytes(const bahamut::net::TcpPeer& endpoint, std::span<const std::uint8_t> bytes)
{
    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);

    asio::error_code error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(endpoint.address, error), endpoint.port),
        error);
    if (error)
    {
        std::cerr << "client connect failed: " << error.message() << '\n';
        return false;
    }

    asio::write(socket, asio::buffer(bytes), error);
    if (error)
    {
        std::cerr << "client write failed: " << error.message() << '\n';
        return false;
    }

    socket.close(error);
    return true;
}

bool ProbeClientResponseAndFollowUp(
    const bahamut::net::TcpPeer&  endpoint,
    std::span<const std::uint8_t> firstBytes,
    std::span<const std::uint8_t> followUpBytes,
    std::vector<std::uint8_t>&    response)
{
    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);

    asio::error_code error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(endpoint.address, error), endpoint.port),
        error);
    if (error)
    {
        std::cerr << "client connect failed: " << error.message() << '\n';
        return false;
    }

    asio::write(socket, asio::buffer(firstBytes), error);
    if (error)
    {
        std::cerr << "client first write failed: " << error.message() << '\n';
        return false;
    }

    std::array<std::uint8_t, 16> readBuffer{};
    std::size_t                  bytesRead = socket.read_some(asio::buffer(readBuffer), error);
    if (error)
    {
        std::cerr << "client response read failed: " << error.message() << '\n';
        return false;
    }

    response.assign(
        readBuffer.begin(),
        readBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));

    asio::write(socket, asio::buffer(followUpBytes), error);
    if (error)
    {
        std::cerr << "client follow-up write failed: " << error.message() << '\n';
        return false;
    }

    socket.close(error);
    return true;
}

bool ProbeClientResponseAndTwoFollowUps(
    const bahamut::net::TcpPeer&  endpoint,
    std::span<const std::uint8_t> firstBytes,
    std::span<const std::uint8_t> firstFollowUpBytes,
    std::span<const std::uint8_t> secondFollowUpBytes,
    std::vector<std::uint8_t>&    firstResponse,
    std::vector<std::uint8_t>&    followUpResponse)
{
    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);

    asio::error_code error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(endpoint.address, error), endpoint.port),
        error);
    if (error)
    {
        std::cerr << "client connect failed: " << error.message() << '\n';
        return false;
    }

    asio::write(socket, asio::buffer(firstBytes), error);
    if (error)
    {
        std::cerr << "client first write failed: " << error.message() << '\n';
        return false;
    }

    std::array<std::uint8_t, 16> readBuffer{};
    std::size_t                  bytesRead = socket.read_some(asio::buffer(readBuffer), error);
    if (error)
    {
        std::cerr << "client first response read failed: " << error.message() << '\n';
        return false;
    }

    firstResponse.assign(
        readBuffer.begin(),
        readBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));

    asio::write(socket, asio::buffer(firstFollowUpBytes), error);
    if (error)
    {
        std::cerr << "client first follow-up write failed: " << error.message() << '\n';
        return false;
    }

    bytesRead = socket.read_some(asio::buffer(readBuffer), error);
    if (error)
    {
        std::cerr << "client follow-up response read failed: " << error.message() << '\n';
        return false;
    }

    followUpResponse.assign(
        readBuffer.begin(),
        readBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));

    asio::write(socket, asio::buffer(secondFollowUpBytes), error);
    if (error)
    {
        std::cerr << "client second follow-up write failed: " << error.message() << '\n';
        return false;
    }

    socket.close(error);
    return true;
}

bool ProbeClientResponseAndFollowUps(
    const bahamut::net::TcpPeer&               endpoint,
    std::span<const std::uint8_t>              firstBytes,
    std::span<const std::vector<std::uint8_t>> followUpWrites,
    std::vector<std::vector<std::uint8_t>>&    responses)
{
    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);

    asio::error_code error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(endpoint.address, error), endpoint.port),
        error);
    if (error)
    {
        std::cerr << "client connect failed: " << error.message() << '\n';
        return false;
    }

    auto readResponse =
        [&socket](std::vector<std::uint8_t>& response)
    {
        std::array<std::uint8_t, 16> readBuffer{};
        asio::error_code             readError;
        std::size_t                  bytesRead = socket.read_some(asio::buffer(readBuffer), readError);
        if (readError)
        {
            std::cerr << "client response read failed: " << readError.message() << '\n';
            return false;
        }

        response.assign(
            readBuffer.begin(),
            readBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));
        return true;
    };

    asio::write(socket, asio::buffer(firstBytes), error);
    if (error)
    {
        std::cerr << "client first write failed: " << error.message() << '\n';
        return false;
    }

    responses.clear();
    responses.emplace_back();
    if (!readResponse(responses.back()))
    {
        return false;
    }

    for (const std::vector<std::uint8_t>& followUpBytes : followUpWrites)
    {
        asio::write(socket, asio::buffer(followUpBytes), error);
        if (error)
        {
            std::cerr << "client follow-up write failed: " << error.message() << '\n';
            return false;
        }

        responses.emplace_back();
        if (!readResponse(responses.back()))
        {
            return false;
        }
    }

    socket.close(error);
    return true;
}

TEST_CASE("TCP listener accepts a client and captures the first bytes", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 16;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before client probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> payload    = { 0x10, 0x20, 0x30, 0x40 };
    bool                      clientSent = SendClientBytes(started.localEndpoint, payload);

    std::optional<bahamut::net::TcpListenerEvent> accepted =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::Accepted, 2s);
    std::optional<bahamut::net::TcpListenerEvent> firstBytes =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::FirstBytesReceived, 2s);

    BAHAMUT_REQUIRE(clientSent, "client probe should send bytes");
    BAHAMUT_REQUIRE(accepted.has_value(), "listener should emit accepted event");
    BAHAMUT_REQUIRE(firstBytes.has_value(), "listener should emit first-byte event");
    BAHAMUT_REQUIRE(firstBytes->bytes == payload, "listener should preserve first received bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP write helper delivers its payload to the listener", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 16;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before tcp write probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t>             payload = { 0xAA, 0xBB, 0xCC };
    bahamut::net::testing::TcpWriteResult written =
        bahamut::net::testing::WriteTcpBytes(started.localEndpoint, payload);

    std::optional<bahamut::net::TcpListenerEvent> firstBytes =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::FirstBytesReceived, 2s);

    BAHAMUT_REQUIRE(written.Succeeded(), "tcp write helper should report success");
    BAHAMUT_REQUIRE(written.bytesWritten == payload.size(), "tcp write helper should report bytes written");
    BAHAMUT_REQUIRE(firstBytes.has_value(), "listener should receive tcp write payload");
    BAHAMUT_REQUIRE(firstBytes->bytes == payload, "tcp write helper should preserve payload bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP write reaches an IPv4 listener through a hostname", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 16;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before hostname probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    bahamut::net::TcpPeer target = started.localEndpoint;
    target.address               = "localhost";

    std::vector<std::uint8_t>             payload = { 0x01, 0x02, 0x03 };
    bahamut::net::testing::TcpWriteResult written = bahamut::net::testing::WriteTcpBytes(target, payload);

    std::optional<bahamut::net::TcpListenerEvent> firstBytes =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::FirstBytesReceived, 2s);

    BAHAMUT_REQUIRE(written.Succeeded(), "hostname connect should reach the ipv4 listener");
    BAHAMUT_REQUIRE(firstBytes.has_value(), "listener should receive hostname-connected payload");
    BAHAMUT_REQUIRE(firstBytes->bytes == payload, "hostname connect should preserve payload bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP exchange helper reads the listener response", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.size() != 2 || firstBytes[0] != 0x10 || firstBytes[1] != 0x20)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x30, 0x40, 0x50 };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before tcp exchange probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t>                payload = { 0x10, 0x20 };
    bahamut::net::testing::TcpExchangeResult exchanged =
        bahamut::net::testing::ExchangeTcpBytes(started.localEndpoint, payload);

    std::optional<bahamut::net::TcpListenerEvent> responseSent =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::ResponseSent, 2s);

    BAHAMUT_REQUIRE(exchanged.Succeeded(), "tcp exchange helper should report success");
    BAHAMUT_REQUIRE(exchanged.bytesWritten == payload.size(), "tcp exchange helper should report bytes written");
    BAHAMUT_REQUIRE(exchanged.responseBytes == std::vector<std::uint8_t>({ 0x30, 0x40, 0x50 }), "tcp exchange helper should read response bytes");
    BAHAMUT_REQUIRE(responseSent.has_value(), "listener should emit response-sent for tcp exchange");
    BAHAMUT_REQUIRE(responseSent->bytes == exchanged.responseBytes, "tcp exchange response should match listener response");

    StopListener(listener, serverThread);
}

TEST_CASE("Post-response responder writes a separate deferred response", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    std::size_t                     postResponseCalls = 0;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.size() != 1 || firstBytes[0] != 0x10)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x20 };
    };
    config.postResponseResponder =
        [&postResponseCalls](const bahamut::net::TcpPeer&)
        -> std::optional<std::vector<std::uint8_t>>
    {
        ++postResponseCalls;
        if (postResponseCalls > 1)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x30, 0x31 };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before deferred response probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t>                payload = { 0x10 };
    bahamut::net::testing::TcpExchangeResult exchanged =
        bahamut::net::testing::ExchangeTcpBytes(started.localEndpoint, payload);

    bool sawTwoResponses =
        sink.WaitForCount(bahamut::net::TcpListenerEventKind::ResponseSent, 2, 2s);
    std::vector<bahamut::net::TcpListenerEvent> events = sink.Events();
    std::vector<std::vector<std::uint8_t>>      sentResponses;
    for (const bahamut::net::TcpListenerEvent& event : events)
    {
        if (event.kind == bahamut::net::TcpListenerEventKind::ResponseSent)
        {
            sentResponses.push_back(event.bytes);
        }
    }

    BAHAMUT_REQUIRE(exchanged.Succeeded(), "tcp exchange should read deferred response bytes");
    BAHAMUT_REQUIRE(exchanged.responseBytes == std::vector<std::uint8_t>({ 0x20, 0x30, 0x31 }), "tcp exchange should receive first and deferred responses");
    BAHAMUT_REQUIRE(sawTwoResponses, "listener should emit two response-sent events");
    BAHAMUT_REQUIRE(postResponseCalls == 2, "post-response callback should confirm the queue drained");
    BAHAMUT_REQUIRE(sentResponses.size() == 2, "listener should preserve separate response writes");
    BAHAMUT_REQUIRE(sentResponses[0] == std::vector<std::uint8_t>({ 0x20 }), "first response event should contain only immediate bytes");
    BAHAMUT_REQUIRE(sentResponses[1] == std::vector<std::uint8_t>({ 0x30, 0x31 }), "second response event should contain only deferred bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("Post-response responder drains multiple deferred responses", "[common][net-tcp-listener]")
{
    EventSink                             sink;
    std::size_t                           postResponseCalls = 0;
    std::deque<std::vector<std::uint8_t>> deferredResponses;
    deferredResponses.push_back({ 0x30 });
    deferredResponses.push_back({ 0x40, 0x41 });

    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.size() != 1 || firstBytes[0] != 0x10)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x20 };
    };
    config.postResponseResponder =
        [&postResponseCalls, &deferredResponses](const bahamut::net::TcpPeer&)
        -> std::optional<std::vector<std::uint8_t>>
    {
        ++postResponseCalls;
        if (deferredResponses.empty())
        {
            return std::nullopt;
        }

        std::vector<std::uint8_t> response = std::move(deferredResponses.front());
        deferredResponses.pop_front();
        return response;
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before multi-deferred response probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t>                payload = { 0x10 };
    bahamut::net::testing::TcpExchangeResult exchanged =
        bahamut::net::testing::ExchangeTcpBytes(started.localEndpoint, payload);

    bool sawThreeResponses =
        sink.WaitForCount(bahamut::net::TcpListenerEventKind::ResponseSent, 3, 2s);
    std::vector<bahamut::net::TcpListenerEvent> events = sink.Events();
    std::vector<std::vector<std::uint8_t>>      sentResponses;
    for (const bahamut::net::TcpListenerEvent& event : events)
    {
        if (event.kind == bahamut::net::TcpListenerEventKind::ResponseSent)
        {
            sentResponses.push_back(event.bytes);
        }
    }

    BAHAMUT_REQUIRE(exchanged.Succeeded(), "tcp exchange should read all deferred response bytes");
    BAHAMUT_REQUIRE(exchanged.responseBytes == std::vector<std::uint8_t>({ 0x20, 0x30, 0x40, 0x41 }), "tcp exchange should receive immediate and deferred responses");
    BAHAMUT_REQUIRE(sawThreeResponses, "listener should emit three response-sent events");
    BAHAMUT_REQUIRE(postResponseCalls == 3, "post-response callback should drain until empty");
    BAHAMUT_REQUIRE(sentResponses.size() == 3, "listener should preserve each deferred write");
    BAHAMUT_REQUIRE(sentResponses[0] == std::vector<std::uint8_t>({ 0x20 }), "first response event should contain immediate bytes");
    BAHAMUT_REQUIRE(sentResponses[1] == std::vector<std::uint8_t>({ 0x30 }), "second response event should contain first deferred bytes");
    BAHAMUT_REQUIRE(sentResponses[2] == std::vector<std::uint8_t>({ 0x40, 0x41 }), "third response event should contain second deferred bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP listener captures a response and the client follow-up", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.empty() || firstBytes[0] != 0xA0)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0xB0, 0xB1, 0xB2 };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before response probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> firstBytes    = { 0xA0, 0x01 };
    std::vector<std::uint8_t> followUpBytes = { 0xC0, 0xC1, 0xC2, 0xC3 };
    std::vector<std::uint8_t> response;
    bool                      clientSucceeded = ProbeClientResponseAndFollowUp(
        started.localEndpoint,
        firstBytes,
        followUpBytes,
        response);

    std::optional<bahamut::net::TcpListenerEvent> responseSent =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::ResponseSent, 2s);
    std::optional<bahamut::net::TcpListenerEvent> followUp =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::FollowUpBytesReceived, 2s);

    BAHAMUT_REQUIRE(clientSucceeded, "client should read response and send follow-up");
    BAHAMUT_REQUIRE(response == std::vector<std::uint8_t>({ 0xB0, 0xB1, 0xB2 }), "client should receive listener response bytes");
    BAHAMUT_REQUIRE(responseSent.has_value(), "listener should emit response-sent event");
    BAHAMUT_REQUIRE(responseSent->bytes == response, "listener should preserve sent response bytes");
    BAHAMUT_REQUIRE(followUp.has_value(), "listener should emit follow-up bytes");
    BAHAMUT_REQUIRE(followUp->bytes == followUpBytes, "listener should preserve follow-up bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("Repeated follow-up responder answers each follow-up read", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.maxFollowUpReads      = 2;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>{ 0xB0 };
    };
    config.followUpResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> followUpBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (followUpBytes.empty() || followUpBytes[0] != 0xC0)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0xD0, followUpBytes[1] };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before repeated follow-up probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> firstBytes          = { 0xA0 };
    std::vector<std::uint8_t> firstFollowUpBytes  = { 0xC0, 0x01 };
    std::vector<std::uint8_t> secondFollowUpBytes = { 0xC1, 0x02 };
    std::vector<std::uint8_t> firstResponse;
    std::vector<std::uint8_t> followUpResponse;
    bool                      clientSucceeded = ProbeClientResponseAndTwoFollowUps(
        started.localEndpoint,
        firstBytes,
        firstFollowUpBytes,
        secondFollowUpBytes,
        firstResponse,
        followUpResponse);

    bool sawTwoFollowUps =
        sink.WaitForCount(bahamut::net::TcpListenerEventKind::FollowUpBytesReceived, 2, 2s);

    BAHAMUT_REQUIRE(clientSucceeded, "client should complete repeated follow-up probe");
    BAHAMUT_REQUIRE(firstResponse == std::vector<std::uint8_t>({ 0xB0 }), "client should receive first-read response");
    BAHAMUT_REQUIRE(followUpResponse == std::vector<std::uint8_t>({ 0xD0, 0x01 }), "client should receive follow-up response");
    BAHAMUT_REQUIRE(sawTwoFollowUps, "listener should capture two bounded follow-up reads");

    StopListener(listener, serverThread);
}

TEST_CASE("Unlimited follow-up responder keeps answering past the bounded case", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.maxFollowUpReads      = 0;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>{ 0xB0 };
    };
    config.followUpResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> followUpBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (followUpBytes.size() < 2 || followUpBytes[0] != 0xC0)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0xD0, followUpBytes[1] };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before unlimited follow-up probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t>              firstBytes     = { 0xA0 };
    std::vector<std::vector<std::uint8_t>> followUpWrites = {
        { 0xC0, 0x01 },
        { 0xC0, 0x02 },
        { 0xC0, 0x03 }
    };
    std::vector<std::vector<std::uint8_t>> responses;
    bool                                   clientSucceeded = ProbeClientResponseAndFollowUps(
        started.localEndpoint,
        firstBytes,
        followUpWrites,
        responses);

    bool sawThreeFollowUps =
        sink.WaitForCount(bahamut::net::TcpListenerEventKind::FollowUpBytesReceived, 3, 2s);

    std::vector<std::vector<std::uint8_t>> expectedResponses = {
        { 0xB0 },
        { 0xD0, 0x01 },
        { 0xD0, 0x02 },
        { 0xD0, 0x03 }
    };

    BAHAMUT_REQUIRE(clientSucceeded, "client should complete unlimited follow-up probe");
    BAHAMUT_REQUIRE(responses == expectedResponses, "client should receive every unbounded response");
    BAHAMUT_REQUIRE(sawThreeFollowUps, "listener should keep reading past the bounded follow-up case");

    StopListener(listener, serverThread);
}

[[nodiscard]] bool NoBytesArriveWithin(asio::ip::tcp::socket& socket, std::chrono::milliseconds wait)
{
    std::this_thread::sleep_for(wait);
    asio::error_code error;
    std::size_t      available = socket.available(error);
    if (error)
    {
        std::cerr << "client availability probe failed: " << error.message() << '\n';
        return false;
    }

    return available == 0;
}

[[nodiscard]] std::vector<std::uint8_t> ReadAvailableBytesWithDeadline(
    asio::ip::tcp::socket&    socket,
    std::size_t               expectedByteCount,
    std::chrono::milliseconds deadline)
{
    std::vector<std::uint8_t> collected;
    auto                      start = std::chrono::steady_clock::now();
    while (collected.size() < expectedByteCount && std::chrono::steady_clock::now() - start < deadline)
    {
        asio::error_code error;
        std::size_t      available = socket.available(error);
        if (error || available == 0)
        {
            std::this_thread::sleep_for(5ms);
            continue;
        }

        std::array<std::uint8_t, 64> buffer{};
        std::size_t                  toRead    = std::min(available, buffer.size());
        std::size_t                  bytesRead = socket.read_some(asio::buffer(buffer, toRead), error);
        if (error)
        {
            break;
        }

        collected.insert(
            collected.end(),
            buffer.begin(),
            buffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));
    }

    return collected;
}

[[nodiscard]] std::vector<std::uint8_t> DrainBytesWithDeadline(
    asio::ip::tcp::socket&    socket,
    std::size_t               expectedByteCount,
    std::chrono::milliseconds deadline)
{
    std::vector<std::uint8_t> collected;
    auto                      start = std::chrono::steady_clock::now();
    while (collected.size() < expectedByteCount && std::chrono::steady_clock::now() - start < deadline)
    {
        asio::error_code error;
        std::size_t      available = socket.available(error);
        if (error || available == 0)
        {
            std::this_thread::sleep_for(5ms);
            continue;
        }

        std::array<std::uint8_t, 65536> buffer{};
        std::size_t                     toRead    = std::min(available, buffer.size());
        std::size_t                     bytesRead = socket.read_some(asio::buffer(buffer, toRead), error);
        if (error)
        {
            break;
        }

        collected.insert(
            collected.end(),
            buffer.begin(),
            buffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));
    }

    return collected;
}

[[nodiscard]] bool WaitForAvailableBytes(asio::ip::tcp::socket& socket, std::chrono::milliseconds deadline)
{
    auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < deadline)
    {
        asio::error_code error;
        std::size_t      available = socket.available(error);
        if (!error && available > 0)
        {
            return true;
        }

        std::this_thread::sleep_for(5ms);
    }

    return false;
}

TEST_CASE("Kicking deferred responses drains an asynchronous burst", "[common][net-tcp-listener]")
{
    EventSink                             sink;
    std::mutex                            burstMutex;
    std::deque<std::vector<std::uint8_t>> burstQueue;

    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.maxFollowUpReads      = 0;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.empty() || firstBytes[0] != 0x01)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0xF0 };
    };
    config.postResponseResponder =
        [&burstMutex, &burstQueue](const bahamut::net::TcpPeer&)
        -> std::optional<std::vector<std::uint8_t>>
    {
        std::lock_guard<std::mutex> lock(burstMutex);
        if (burstQueue.empty())
        {
            return std::nullopt;
        }

        std::vector<std::uint8_t> next = std::move(burstQueue.front());
        burstQueue.pop_front();
        return next;
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before kick probe");

    std::atomic_bool stopPump{ false };
    std::thread      pumpThread([&listener, &stopPump]()
                                {
                               while (!stopPump.load())
                               {
                                   listener.RunFor(5ms);
                               }
                                });

    const ListenerThreadCleanup threadCleanup(listener, pumpThread, &stopPump);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect to the kick-probe listener");

    {
        std::vector<std::uint8_t> firstBytes = { 0x01 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes");

        std::vector<std::uint8_t> firstResponse =
            ReadAvailableBytesWithDeadline(clientSocket, 1, 2000ms);
        BAHAMUT_REQUIRE(firstResponse == std::vector<std::uint8_t>({ 0xF0 }), "client should receive the immediate first-read response");

        BAHAMUT_REQUIRE(NoBytesArriveWithin(clientSocket, 150ms), "drain should stop with nothing more once the deferred deque is empty");

        {
            std::lock_guard<std::mutex> lock(burstMutex);
            burstQueue.push_back({ 0xAA });
            burstQueue.push_back({ 0xBB, 0xBC });
        }
        listener.KickDeferredResponses();

        std::vector<std::uint8_t> burstBytes =
            ReadAvailableBytesWithDeadline(clientSocket, 3, 2000ms);
        BAHAMUT_REQUIRE(burstBytes == std::vector<std::uint8_t>({ 0xAA, 0xBB, 0xBC }), "client should receive both deferred payloads back-to-back without sending anything further");

        listener.KickDeferredResponses();
        BAHAMUT_REQUIRE(NoBytesArriveWithin(clientSocket, 150ms), "a second kick against an empty deque should deliver nothing");

        asio::error_code ignored;
        clientSocket.close(ignored);
    }

    stopPump = true;
    pumpThread.join();
    listener.Stop();
}

[[nodiscard]] bahamut::net::TcpFrameDecodeResult MeasureLengthPrefixedFrame(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 4)
    {
        return { bahamut::net::TcpFrameDecision::NeedMoreBytes, 0 };
    }

    std::uint32_t length = static_cast<std::uint32_t>(bytes[0]) |
                           (static_cast<std::uint32_t>(bytes[1]) << 8) |
                           (static_cast<std::uint32_t>(bytes[2]) << 16) |
                           (static_cast<std::uint32_t>(bytes[3]) << 24);

    if (length < 4)
    {
        return { bahamut::net::TcpFrameDecision::Invalid, 0 };
    }

    if (bytes.size() < length)
    {
        return { bahamut::net::TcpFrameDecision::NeedMoreBytes, 0 };
    }

    return { bahamut::net::TcpFrameDecision::Frame, length };
}

[[nodiscard]] std::vector<std::uint8_t> MakeLengthPrefixedFrame(std::span<const std::uint8_t> payload)
{
    std::uint32_t             length = static_cast<std::uint32_t>(payload.size() + 4);
    std::vector<std::uint8_t> frame;
    frame.reserve(length);
    frame.push_back(static_cast<std::uint8_t>(length & 0xFF));
    frame.push_back(static_cast<std::uint8_t>((length >> 8) & 0xFF));
    frame.push_back(static_cast<std::uint8_t>((length >> 16) & 0xFF));
    frame.push_back(static_cast<std::uint8_t>((length >> 24) & 0xFF));
    frame.insert(frame.end(), payload.begin(), payload.end());
    return frame;
}

[[nodiscard]] std::vector<std::uint8_t> Concat(
    const std::vector<std::uint8_t>& a,
    const std::vector<std::uint8_t>& b)
{
    std::vector<std::uint8_t> result = a;
    result.insert(result.end(), b.begin(), b.end());
    return result;
}

[[nodiscard]] bool WriteRawBytes(asio::ip::tcp::socket& socket, std::span<const std::uint8_t> bytes)
{
    asio::error_code error;
    asio::write(socket, asio::buffer(bytes.data(), bytes.size()), error);
    if (error)
    {
        std::cerr << "client raw write failed: " << error.message() << '\n';
        return false;
    }

    return true;
}

class FrameSink
{
public:
    void Add(std::string tag, std::vector<std::uint8_t> bytes)
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            frames_.emplace_back(std::move(tag), std::move(bytes));
        }

        condition_.notify_all();
    }

    [[nodiscard]] bool WaitForCount(std::size_t expectedCount, std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return condition_.wait_for(
            lock,
            timeout,
            [this, expectedCount]()
            {
                return frames_.size() >= expectedCount;
            });
    }

    [[nodiscard]] std::vector<std::pair<std::string, std::vector<std::uint8_t>>> Frames()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return frames_;
    }

private:
    std::mutex                                                     mutex_;
    std::condition_variable                                        condition_;
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames_;
};

TEST_CASE("TCP framing delivers one frame split across two writes", "[common][net-tcp-listener]")
{
    FrameSink                       frameSink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.firstReadResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("first", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };
    config.followUpResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("followup", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before split-write probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> payload    = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
    std::vector<std::uint8_t> frame      = MakeLengthPrefixedFrame(payload);
    std::size_t               splitPoint = frame.size() / 2;
    std::vector<std::uint8_t> partA(frame.begin(), frame.begin() + static_cast<std::ptrdiff_t>(splitPoint));
    std::vector<std::uint8_t> partB(frame.begin() + static_cast<std::ptrdiff_t>(splitPoint), frame.end());

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wroteA    = connected && WriteRawBytes(socket, partA);
    std::this_thread::sleep_for(100ms);
    bool wroteB = wroteA && WriteRawBytes(socket, partB);

    bool sawOneFrame = frameSink.WaitForCount(1, 2s);
    std::this_thread::sleep_for(150ms);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames = frameSink.Frames();

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for split-write probe");
    BAHAMUT_REQUIRE(wroteA, "client should send the first half of a split frame");
    BAHAMUT_REQUIRE(wroteB, "client should send the second half of a split frame");
    BAHAMUT_REQUIRE(sawOneFrame, "listener should deliver the reassembled frame");
    BAHAMUT_REQUIRE(frames.size() == 1, "a split frame should invoke the responder exactly once");
    BAHAMUT_REQUIRE(frames[0].first == "first", "the connection's first delivered frame should reach firstReadResponder");
    BAHAMUT_REQUIRE(frames[0].second == frame, "the reassembled frame should match the original bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing delivers two coalesced frames in order", "[common][net-tcp-listener]")
{
    FrameSink                       frameSink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.firstReadResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("first", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };
    config.followUpResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("followup", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before coalesced-write probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> frameOne  = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x01 });
    std::vector<std::uint8_t> frameTwo  = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x02, 0x03 });
    std::vector<std::uint8_t> coalesced = Concat(frameOne, frameTwo);

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wrote     = connected && WriteRawBytes(socket, coalesced);

    bool sawTwoFrames = frameSink.WaitForCount(2, 2s);
    std::this_thread::sleep_for(150ms);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames = frameSink.Frames();

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for coalesced-write probe");
    BAHAMUT_REQUIRE(wrote, "client should send both frames in one write");
    BAHAMUT_REQUIRE(sawTwoFrames, "listener should deliver both coalesced frames");
    BAHAMUT_REQUIRE(frames.size() == 2, "a coalesced write should invoke the responder exactly twice");
    BAHAMUT_REQUIRE(frames[0].first == "first", "the first coalesced frame should reach firstReadResponder");
    BAHAMUT_REQUIRE(frames[0].second == frameOne, "the first coalesced frame should match its original bytes");
    BAHAMUT_REQUIRE(frames[1].first == "followup", "the second coalesced frame should reach followUpResponder");
    BAHAMUT_REQUIRE(frames[1].second == frameTwo, "the second coalesced frame should match its original bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing delivers one frame split mid-header", "[common][net-tcp-listener]")
{
    FrameSink                       frameSink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.firstReadResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("first", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };
    config.followUpResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("followup", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before mid-header split probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> payload = { 0x10, 0x20, 0x30 };
    std::vector<std::uint8_t> frame   = MakeLengthPrefixedFrame(payload);
    std::vector<std::uint8_t> partA(frame.begin(), frame.begin() + 2);
    std::vector<std::uint8_t> partB(frame.begin() + 2, frame.end());

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wroteA    = connected && WriteRawBytes(socket, partA);
    std::this_thread::sleep_for(100ms);
    bool wroteB = wroteA && WriteRawBytes(socket, partB);

    bool sawOneFrame = frameSink.WaitForCount(1, 2s);
    std::this_thread::sleep_for(150ms);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames = frameSink.Frames();

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for mid-header split probe");
    BAHAMUT_REQUIRE(wroteA, "client should send a header-short first chunk");
    BAHAMUT_REQUIRE(wroteB, "client should send the remainder completing the header and payload");
    BAHAMUT_REQUIRE(sawOneFrame, "listener should deliver the frame once its header completes");
    BAHAMUT_REQUIRE(frames.size() == 1, "a header-short split should still invoke the responder exactly once");
    BAHAMUT_REQUIRE(frames[0].second == frame, "the reassembled frame should match the original bytes");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing closes the connection when over the limit with no complete frame", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 8;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before overflow probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> declaredLength = { 100, 0, 0, 0 };
    std::vector<std::uint8_t> filler(6, 0xEE);
    std::vector<std::uint8_t> overLimitBytes = Concat(declaredLength, filler);

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wrote     = connected && WriteRawBytes(socket, overLimitBytes);

    std::optional<bahamut::net::TcpListenerEvent> errorEvent =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::Error, 2s);

    std::array<std::uint8_t, 4> probeBuffer{};
    asio::error_code            readError;
    socket.read_some(asio::buffer(probeBuffer), readError);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for overflow probe");
    BAHAMUT_REQUIRE(wrote, "client should send bytes exceeding the frame buffer limit");
    BAHAMUT_REQUIRE(errorEvent.has_value(), "listener should emit an error event on frame buffer overflow");
    BAHAMUT_REQUIRE(static_cast<bool>(readError), "the listener should have closed the connection after overflow");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing concatenates multi-frame responses in frame order", "[common][net-tcp-listener]")
{
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;

    std::vector<std::uint8_t> firstResponse    = { 0x10, 0x11 };
    std::vector<std::uint8_t> followUpResponse = { 0x20, 0x21, 0x22 };

    config.firstReadResponder =
        [firstResponse](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return firstResponse;
    };
    config.followUpResponder =
        [followUpResponse](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return followUpResponse;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before multi-frame response probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> frameOne  = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x01 });
    std::vector<std::uint8_t> frameTwo  = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x02, 0x03 });
    std::vector<std::uint8_t> coalesced = Concat(frameOne, frameTwo);

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wrote     = connected && WriteRawBytes(socket, coalesced);

    std::vector<std::uint8_t> expected = Concat(firstResponse, followUpResponse);
    std::vector<std::uint8_t> received = ReadAvailableBytesWithDeadline(socket, expected.size(), 2000ms);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for multi-frame response probe");
    BAHAMUT_REQUIRE(wrote, "client should send both frames in one write");
    BAHAMUT_REQUIRE(received == expected, "both per-frame responses should arrive concatenated in frame order");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing emits an error and closes on an invalid decision", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before invalid-decision probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> invalidFrame = { 0x02, 0x00, 0x00, 0x00 };

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wrote     = connected && WriteRawBytes(socket, invalidFrame);

    std::optional<bahamut::net::TcpListenerEvent> errorEvent =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::Error, 2s);

    std::array<std::uint8_t, 4> probeBuffer{};
    asio::error_code            readError;
    socket.read_some(asio::buffer(probeBuffer), readError);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for invalid-decision probe");
    BAHAMUT_REQUIRE(wrote, "client should send a structurally invalid frame");
    BAHAMUT_REQUIRE(errorEvent.has_value(), "listener should emit an error event on an invalid frame decision");
    BAHAMUT_REQUIRE(static_cast<bool>(readError), "the listener should have closed the connection after an invalid frame decision");

    StopListener(listener, serverThread);
}

[[nodiscard]] bahamut::net::TcpFrameDecodeResult MeasureLengthPrefixedFrameHeaderOnly(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 4)
    {
        return { bahamut::net::TcpFrameDecision::NeedMoreBytes, 0 };
    }

    std::uint32_t length = static_cast<std::uint32_t>(bytes[0]) |
                           (static_cast<std::uint32_t>(bytes[1]) << 8) |
                           (static_cast<std::uint32_t>(bytes[2]) << 16) |
                           (static_cast<std::uint32_t>(bytes[3]) << 24);

    if (length < 4)
    {
        return { bahamut::net::TcpFrameDecision::Invalid, 0 };
    }

    return { bahamut::net::TcpFrameDecision::Frame, length };
}

TEST_CASE("TCP framing closes the connection when the declared size is over the limit", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 0;
    config.frameDecoder          = MeasureLengthPrefixedFrameHeaderOnly;
    config.frameBufferByteLimit  = 8;
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before declared-size overflow probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> declaredLength = { 100, 0, 0, 0 };

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wrote     = connected && WriteRawBytes(socket, declaredLength);

    std::optional<bahamut::net::TcpListenerEvent> errorEvent =
        sink.WaitFor(bahamut::net::TcpListenerEventKind::Error, 2s);

    std::array<std::uint8_t, 4> probeBuffer{};
    asio::error_code            readError;
    socket.read_some(asio::buffer(probeBuffer), readError);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for declared-size overflow probe");
    BAHAMUT_REQUIRE(wrote, "client should send only the 4-byte header declaring an oversized frame");
    BAHAMUT_REQUIRE(errorEvent.has_value(), "listener should emit an error event when a declared frame size exceeds the buffer limit");
    BAHAMUT_REQUIRE(static_cast<bool>(readError), "the listener should have closed the connection after a declared-size overflow");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing budgets frames rather than reads", "[common][net-tcp-listener]")
{
    FrameSink                       frameSink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 4;
    config.maxFollowUpReads      = 1;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.firstReadResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("first", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };
    config.followUpResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("followup", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before frame-budget probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> frameOne = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x01 });
    std::vector<std::uint8_t> frameTwo =
        MakeLengthPrefixedFrame(std::vector<std::uint8_t>(12, 0x77));

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wroteOne  = connected && WriteRawBytes(socket, frameOne);
    std::this_thread::sleep_for(100ms);
    bool wroteTwo = wroteOne && WriteRawBytes(socket, frameTwo);

    bool sawTwoFrames = frameSink.WaitForCount(2, 2s);
    std::this_thread::sleep_for(150ms);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames = frameSink.Frames();

    std::array<std::uint8_t, 4> probeBuffer{};
    asio::error_code            readError;
    socket.read_some(asio::buffer(probeBuffer), readError);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for frame-budget probe");
    BAHAMUT_REQUIRE(wroteOne, "client should send the first frame");
    BAHAMUT_REQUIRE(wroteTwo, "client should send a second frame larger than one follow-up read");
    BAHAMUT_REQUIRE(sawTwoFrames, "a frame split across reads should not spend the budget per read");
    BAHAMUT_REQUIRE(frames.size() == 2, "the frame budget should allow exactly one follow-up frame");
    BAHAMUT_REQUIRE(frames[1].first == "followup", "the second frame should reach followUpResponder");
    BAHAMUT_REQUIRE(frames[1].second == frameTwo, "the reassembled follow-up frame should match the original bytes");
    BAHAMUT_REQUIRE(static_cast<bool>(readError), "the listener should close once the follow-up frame budget is spent");

    StopListener(listener, serverThread);
}

TEST_CASE("TCP framing coalesced frames respect the frame budget", "[common][net-tcp-listener]")
{
    FrameSink                       frameSink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 32;
    config.followUpReadByteLimit = 32;
    config.maxFollowUpReads      = 1;
    config.frameDecoder          = MeasureLengthPrefixedFrame;
    config.frameBufferByteLimit  = 256;
    config.firstReadResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("first", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };
    config.followUpResponder =
        [&frameSink](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> frame)
        -> std::optional<std::vector<std::uint8_t>>
    {
        frameSink.Add("followup", std::vector<std::uint8_t>(frame.begin(), frame.end()));
        return std::nullopt;
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before coalesced-budget probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    std::vector<std::uint8_t> frameOne   = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x01 });
    std::vector<std::uint8_t> frameTwo   = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x02, 0x03 });
    std::vector<std::uint8_t> frameThree = MakeLengthPrefixedFrame(std::vector<std::uint8_t>{ 0x04, 0x05, 0x06 });
    std::vector<std::uint8_t> coalesced  = Concat(frameTwo, frameThree);

    asio::io_context      ioContext;
    asio::ip::tcp::socket socket(ioContext);
    asio::error_code      error;
    socket.connect(
        asio::ip::tcp::endpoint(asio::ip::make_address(started.localEndpoint.address, error), started.localEndpoint.port),
        error);
    bool connected = !error;
    bool wroteOne  = connected && WriteRawBytes(socket, frameOne);
    std::this_thread::sleep_for(100ms);
    bool wroteRest = wroteOne && WriteRawBytes(socket, coalesced);

    bool sawTwoFrames = frameSink.WaitForCount(2, 2s);
    std::this_thread::sleep_for(250ms);
    std::vector<std::pair<std::string, std::vector<std::uint8_t>>> frames = frameSink.Frames();

    std::array<std::uint8_t, 4> probeBuffer{};
    asio::error_code            readError;
    socket.read_some(asio::buffer(probeBuffer), readError);

    asio::error_code ignored;
    socket.close(ignored);

    BAHAMUT_REQUIRE(connected, "client should connect for coalesced-budget probe");
    BAHAMUT_REQUIRE(wroteOne, "client should send the first frame");
    BAHAMUT_REQUIRE(wroteRest, "client should send two coalesced follow-up frames in one write");
    BAHAMUT_REQUIRE(sawTwoFrames, "the first coalesced follow-up frame should be dispatched");
    BAHAMUT_REQUIRE(frames.size() == 2, "coalesced frames past the budget should not reach the responder");
    BAHAMUT_REQUIRE(frames[1].first == "followup", "the budgeted frame should reach followUpResponder");
    BAHAMUT_REQUIRE(frames[1].second == frameTwo, "the dispatched follow-up frame should be the first coalesced one");
    BAHAMUT_REQUIRE(static_cast<bool>(readError), "the listener should close once the follow-up frame budget is spent");

    StopListener(listener, serverThread);
}

TEST_CASE("Closing a peer closes the matching TCP connection", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.size() != 1 || firstBytes[0] != 0x10)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x20 };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before close-peer probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect for close-peer probe");

    {
        asio::ip::tcp::endpoint clientLocalEndpoint = clientSocket.local_endpoint();
        bahamut::net::TcpPeer   clientPeer          = { clientLocalEndpoint.address().to_string(), clientLocalEndpoint.port() };

        std::vector<std::uint8_t> firstBytes = { 0x10 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes for close-peer probe");

        std::vector<std::uint8_t> response =
            ReadAvailableBytesWithDeadline(clientSocket, 1, 2000ms);
        BAHAMUT_REQUIRE(response == std::vector<std::uint8_t>({ 0x20 }), "client should receive the first-read response before being closed");

        listener.ClosePeer(clientPeer);

        std::optional<bahamut::net::TcpListenerEvent> disconnected =
            sink.WaitFor(bahamut::net::TcpListenerEventKind::ClientDisconnected, 2s);
        BAHAMUT_REQUIRE(disconnected.has_value(), "ClosePeer should trigger a ClientDisconnected event");
        BAHAMUT_REQUIRE((disconnected.has_value() && disconnected->errorCode == bahamut::net::kTcpListenerErrorClosedHandle), "ClosePeer's disconnect event should classify as a closed handle");

        std::array<std::uint8_t, 4> probeBuffer{};
        asio::error_code            readError;
        std::size_t                 bytesRead = clientSocket.read_some(asio::buffer(probeBuffer), readError);
        BAHAMUT_REQUIRE((static_cast<bool>(readError) || bytesRead == 0), "client should observe the connection closing after ClosePeer");

        asio::error_code ignored;
        clientSocket.close(ignored);
    }

    StopListener(listener, serverThread);
}

TEST_CASE("Closing an unknown peer is a no-op", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address               = "127.0.0.1";
    config.port                  = 0;
    config.firstReadByteLimit    = 16;
    config.followUpReadByteLimit = 16;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t> firstBytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (firstBytes.size() != 1 || firstBytes[0] != 0x10)
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>{ 0x20 };
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before unknown-peer close probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect for unknown-peer close probe");

    {
        std::vector<std::uint8_t> firstBytes = { 0x10 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes for unknown-peer probe");

        std::vector<std::uint8_t> response =
            ReadAvailableBytesWithDeadline(clientSocket, 1, 2000ms);
        BAHAMUT_REQUIRE(response == std::vector<std::uint8_t>({ 0x20 }), "client should receive the first-read response before the no-op close");

        asio::ip::tcp::endpoint clientLocalEndpoint = clientSocket.local_endpoint();
        bahamut::net::TcpPeer   unknownPeer         = { "127.0.0.2", clientLocalEndpoint.port() };
        listener.ClosePeer(unknownPeer);

        bool sawSpuriousDisconnect =
            sink.WaitFor(bahamut::net::TcpListenerEventKind::ClientDisconnected, 150ms).has_value();
        BAHAMUT_REQUIRE(!sawSpuriousDisconnect, "ClosePeer against an unknown peer should not disconnect anything");
        BAHAMUT_REQUIRE(NoBytesArriveWithin(clientSocket, 150ms), "the live connection should remain undisturbed after the no-op close");

        asio::error_code ignored;
        clientSocket.close(ignored);
    }

    StopListener(listener, serverThread);
}

constexpr std::size_t kStallPayloadBytes    = 4 * 1024 * 1024;
constexpr std::size_t kOverCapFollowUpBytes = 16 * 1024;

TEST_CASE("TCP listener closes a slow reader whose queued response is over the limit", "[common][net-tcp-listener]")
{
    EventSink        sink;
    std::atomic_bool releaseStall{ false };

    bahamut::net::TcpListenerConfig config;
    config.address                 = "127.0.0.1";
    config.port                    = 0;
    config.firstReadByteLimit      = 4096;
    config.followUpReadByteLimit   = 4096;
    config.maxFollowUpReads        = 0;
    config.queuedResponseByteLimit = 8192;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>{ 0xAA };
    };
    config.postResponseResponder =
        [&releaseStall](const bahamut::net::TcpPeer&)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (!releaseStall.exchange(false))
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>(kStallPayloadBytes, 0x00);
    };
    config.followUpResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>(kOverCapFollowUpBytes, 0xEE);
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before slow-reader cap probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect for slow-reader cap probe");

    {
        std::vector<std::uint8_t> firstBytes = { 0x01 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes");

        std::vector<std::uint8_t> ack = ReadAvailableBytesWithDeadline(clientSocket, 1, 2000ms);
        BAHAMUT_REQUIRE(ack == std::vector<std::uint8_t>({ 0xAA }), "client should receive the small first-read ack");

        std::this_thread::sleep_for(100ms);
        releaseStall       = true;
        bool stallStarted  = false;
        auto stallDeadline = std::chrono::steady_clock::now() + 5s;
        while (std::chrono::steady_clock::now() < stallDeadline)
        {
            listener.KickDeferredResponses();
            if (WaitForAvailableBytes(clientSocket, 200ms))
            {
                stallStarted = true;
                break;
            }
        }
        BAHAMUT_REQUIRE(stallStarted, "the kicked stall write should start before the follow-up probe");

        std::vector<std::uint8_t> moreBytes = { 0x02 };
        asio::error_code          moreWriteError;
        asio::write(clientSocket, asio::buffer(moreBytes), moreWriteError);
        BAHAMUT_REQUIRE(!moreWriteError, "client should send follow-up bytes while the stall write is outstanding");

        std::optional<bahamut::net::TcpListenerEvent> capError =
            sink.WaitFor(bahamut::net::TcpListenerEventKind::Error, 5s);
        BAHAMUT_REQUIRE(capError.has_value(), "listener should emit an error event when the queued response cap is exceeded");
        BAHAMUT_REQUIRE((capError.has_value() && capError->message.find("queuedResponseByteLimit") != std::string::npos), "cap overflow error message should name queuedResponseByteLimit");

        asio::error_code nonBlockingError;
        clientSocket.non_blocking(true, nonBlockingError);
        BAHAMUT_REQUIRE(!nonBlockingError, "client socket should switch to non-blocking for the close drain");

        bool sawClose      = false;
        auto closeDeadline = std::chrono::steady_clock::now() + 10s;
        while (std::chrono::steady_clock::now() < closeDeadline)
        {
            std::array<std::uint8_t, 65536> drainBuffer{};
            asio::error_code                readError;
            clientSocket.read_some(asio::buffer(drainBuffer), readError);
            if (readError == asio::error::would_block || readError == asio::error::try_again)
            {
                std::this_thread::sleep_for(5ms);
                continue;
            }

            if (readError)
            {
                sawClose = true;
                break;
            }
        }
        BAHAMUT_REQUIRE(sawClose, "the listener should have closed the connection after the cap trips");

        auto zeroDeadline  = std::chrono::steady_clock::now() + 2s;
        bool queuedDrained = false;
        while (std::chrono::steady_clock::now() < zeroDeadline)
        {
            if (listener.Stats().queuedResponseBytes == 0)
            {
                queuedDrained = true;
                break;
            }

            std::this_thread::sleep_for(10ms);
        }
        BAHAMUT_REQUIRE(queuedDrained, "queuedResponseBytes should return to zero after the cap close");

        bahamut::net::TcpListenerStats stats = listener.Stats();
        BAHAMUT_REQUIRE(stats.queuedResponseCapCloses == 1, "listener should record exactly one cap close");
        BAHAMUT_REQUIRE(stats.highWaterQueuedResponseBytes >= kOverCapFollowUpBytes, "high-water mark should reflect the queued over-cap response");

        asio::error_code ignored;
        clientSocket.close(ignored);
    }

    StopListener(listener, serverThread);
}

TEST_CASE("TCP listener delivers a queued response under the limit after the drain", "[common][net-tcp-listener]")
{
    EventSink        sink;
    std::atomic_bool releaseStall{ false };

    bahamut::net::TcpListenerConfig config;
    config.address                 = "127.0.0.1";
    config.port                    = 0;
    config.firstReadByteLimit      = 4096;
    config.followUpReadByteLimit   = 4096;
    config.maxFollowUpReads        = 0;
    config.queuedResponseByteLimit = 1024 * 1024;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>{ 0xAA };
    };
    config.postResponseResponder =
        [&releaseStall](const bahamut::net::TcpPeer&)
        -> std::optional<std::vector<std::uint8_t>>
    {
        if (!releaseStall.exchange(false))
        {
            return std::nullopt;
        }

        return std::vector<std::uint8_t>(kStallPayloadBytes, 0x00);
    };
    config.followUpResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>(kOverCapFollowUpBytes, 0xEE);
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before under-limit drain probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect for under-limit drain probe");

    {
        std::vector<std::uint8_t> firstBytes = { 0x01 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes");

        std::vector<std::uint8_t> ack = ReadAvailableBytesWithDeadline(clientSocket, 1, 2000ms);
        BAHAMUT_REQUIRE(ack == std::vector<std::uint8_t>({ 0xAA }), "client should receive the small first-read ack");

        std::this_thread::sleep_for(100ms);
        releaseStall       = true;
        bool stallStarted  = false;
        auto stallDeadline = std::chrono::steady_clock::now() + 5s;
        while (std::chrono::steady_clock::now() < stallDeadline)
        {
            listener.KickDeferredResponses();
            if (WaitForAvailableBytes(clientSocket, 200ms))
            {
                stallStarted = true;
                break;
            }
        }
        BAHAMUT_REQUIRE(stallStarted, "the kicked stall write should start before the follow-up probe");

        std::vector<std::uint8_t> moreBytes = { 0x02 };
        asio::error_code          moreWriteError;
        asio::write(clientSocket, asio::buffer(moreBytes), moreWriteError);
        BAHAMUT_REQUIRE(!moreWriteError, "client should send follow-up bytes while the stall write is outstanding");

        auto queueDeadline = std::chrono::steady_clock::now() + 5s;
        bool queued        = false;
        while (std::chrono::steady_clock::now() < queueDeadline)
        {
            if (listener.Stats().highWaterQueuedResponseBytes >= kOverCapFollowUpBytes)
            {
                queued = true;
                break;
            }

            std::this_thread::sleep_for(10ms);
        }
        BAHAMUT_REQUIRE(queued, "the follow-up response should queue behind the stalled write before the client resumes reading");

        std::size_t               expectedByteCount = kStallPayloadBytes + kOverCapFollowUpBytes;
        std::vector<std::uint8_t> received          = DrainBytesWithDeadline(clientSocket, expectedByteCount, 15000ms);

        std::vector<std::uint8_t> expectedTail(kOverCapFollowUpBytes, 0xEE);
        bool                      tailMatches = received.size() == expectedByteCount &&
                                                std::equal(received.end() - static_cast<std::ptrdiff_t>(kOverCapFollowUpBytes), received.end(), expectedTail.begin());

        BAHAMUT_REQUIRE(received.size() == expectedByteCount, "client should eventually receive the stall payload plus the queued follow-up response");
        BAHAMUT_REQUIRE(tailMatches, "the queued follow-up response should arrive after the stall payload, in order");

        bool sawCapError = false;
        for (const bahamut::net::TcpListenerEvent& event : sink.Events())
        {
            if (event.kind == bahamut::net::TcpListenerEventKind::Error && event.message.find("queuedResponseByteLimit") != std::string::npos)
            {
                sawCapError = true;
            }
        }
        BAHAMUT_REQUIRE(!sawCapError, "a queue under the configured limit should not trip the cap");

        bahamut::net::TcpListenerStats stats;
        auto                           drainDeadline = std::chrono::steady_clock::now() + 2s;
        bool                           drained       = false;
        while (std::chrono::steady_clock::now() < drainDeadline)
        {
            stats = listener.Stats();
            if (stats.queuedResponseBytes == 0)
            {
                drained = true;
                break;
            }
            std::this_thread::sleep_for(10ms);
        }
        BAHAMUT_REQUIRE(drained, "queuedResponseBytes should return to zero once the queued response is written");

        asio::error_code ignored;
        clientSocket.close(ignored);
    }

    StopListener(listener, serverThread);
}

TEST_CASE("Stopping the TCP listener with a stalled write completes the stop", "[common][net-tcp-listener]")
{
    EventSink                       sink;
    bahamut::net::TcpListenerConfig config;
    config.address            = "127.0.0.1";
    config.port               = 0;
    config.firstReadByteLimit = 4096;
    config.firstReadResponder =
        [](const bahamut::net::TcpPeer&, std::span<const std::uint8_t>)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return std::vector<std::uint8_t>(kStallPayloadBytes, 0x00);
    };
    config.onEvent =
        [&sink](const bahamut::net::TcpListenerEvent& event)
    {
        sink.Add(event);
    };

    bahamut::net::TcpListener            listener(std::move(config));
    bahamut::net::TcpListenerStartResult started = listener.Start();
    BAHAMUT_REQUIRE(started.Succeeded(), "listener should start before stop-with-stalled-write probe");

    std::thread serverThread([&listener]()
                             {
                                 listener.Run();
                             });

    const ListenerThreadCleanup threadCleanup(listener, serverThread);

    asio::io_context      clientContext;
    asio::ip::tcp::socket clientSocket(clientContext);
    asio::error_code      connectError;
    clientSocket.connect(
        asio::ip::tcp::endpoint(
            asio::ip::make_address(started.localEndpoint.address, connectError),
            started.localEndpoint.port),
        connectError);

    BAHAMUT_REQUIRE(!connectError, "client should connect for stop-with-stalled-write probe");

    {
        std::vector<std::uint8_t> firstBytes = { 0x01 };
        asio::error_code          writeError;
        asio::write(clientSocket, asio::buffer(firstBytes), writeError);
        BAHAMUT_REQUIRE(!writeError, "client should send the first-read bytes");

        BAHAMUT_REQUIRE(WaitForAvailableBytes(clientSocket, 5s), "the stall write should start before the listener stops");
    }

    StopListener(listener, serverThread);

    std::vector<bahamut::net::TcpListenerEvent> events  = sink.Events();
    bool                                        stopped = std::any_of(
        events.begin(),
        events.end(),
        [](const bahamut::net::TcpListenerEvent& event)
        {
            return event.kind == bahamut::net::TcpListenerEventKind::Stopped;
        });
    BAHAMUT_REQUIRE(stopped, "Stop should finish and emit Stopped while a write is outstanding");

    asio::error_code ignored;
    clientSocket.close(ignored);
}

} // namespace
