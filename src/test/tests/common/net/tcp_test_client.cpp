#include "tcp_test_client.h"

#include <array>
#include <asio.hpp>
#include <string>
#include <vector>

namespace bahamut::net::testing
{
namespace
{

using Tcp = asio::ip::tcp;

void AwaitWithDeadline(
    asio::io_context&         ioContext,
    std::chrono::milliseconds timeout,
    asio::error_code&         operationError)
{
    ioContext.restart();
    ioContext.run_for(timeout);
    if (operationError == asio::error::would_block)
    {
        operationError = asio::error::timed_out;
    }
}

[[nodiscard]] std::vector<Tcp::endpoint> ResolveTarget(
    asio::io_context& ioContext,
    const TcpPeer&    endpoint,
    std::string&      errorMessage)
{
    asio::error_code  parseError;
    asio::ip::address address = asio::ip::make_address(endpoint.address, parseError);
    if (!parseError)
    {
        return { Tcp::endpoint(address, endpoint.port) };
    }

    asio::ip::tcp::resolver     resolver(ioContext);
    asio::error_code            resolveError;
    Tcp::resolver::results_type results =
        resolver.resolve(endpoint.address, std::to_string(endpoint.port), resolveError);
    if (resolveError || results.empty())
    {
        errorMessage = "invalid remote address: " +
                       (resolveError ? resolveError.message()
                                     : "no DNS results for " + endpoint.address);
        return {};
    }

    std::vector<Tcp::endpoint> endpoints;
    endpoints.reserve(results.size());
    for (const auto& result : results)
    {
        endpoints.push_back(result.endpoint());
    }
    return endpoints;
}

asio::error_code ConnectWithDeadline(
    asio::io_context&         ioContext,
    Tcp::socket&              socket,
    const Tcp::endpoint&      endpoint,
    std::chrono::milliseconds timeout)
{
    asio::error_code connectError = asio::error::would_block;
    socket.async_connect(
        endpoint,
        [&connectError](asio::error_code error)
        {
            connectError = error;
        });
    AwaitWithDeadline(ioContext, timeout, connectError);
    return connectError;
}

asio::error_code ConnectAnyWithDeadline(
    asio::io_context&                 ioContext,
    Tcp::socket&                      socket,
    const std::vector<Tcp::endpoint>& endpoints,
    std::chrono::milliseconds         timeout)
{
    asio::error_code lastError = asio::error::host_not_found;
    for (const Tcp::endpoint& target : endpoints)
    {
        lastError = ConnectWithDeadline(ioContext, socket, target, timeout);
        if (!lastError)
        {
            return lastError;
        }
        asio::error_code ignored;
        socket.close(ignored);
    }
    return lastError;
}

struct WriteOutcome
{
    asio::error_code error;
    std::size_t      bytesWritten = 0;
};

WriteOutcome WriteWithDeadline(
    asio::io_context&             ioContext,
    Tcp::socket&                  socket,
    std::span<const std::uint8_t> bytes,
    std::chrono::milliseconds     timeout)
{
    WriteOutcome outcome;
    outcome.error = asio::error::would_block;
    asio::async_write(
        socket,
        asio::buffer(bytes.data(), bytes.size()),
        [&outcome](asio::error_code error, std::size_t written)
        {
            outcome.error        = error;
            outcome.bytesWritten = written;
        });
    AwaitWithDeadline(ioContext, timeout, outcome.error);
    return outcome;
}

} // namespace

bool TcpWriteResult::Succeeded() const
{
    return success;
}

bool TcpExchangeResult::Succeeded() const
{
    return success;
}

TcpWriteResult WriteTcpBytes(
    const TcpPeer&                endpoint,
    std::span<const std::uint8_t> bytes,
    std::chrono::milliseconds     timeout)
{
    asio::io_context ioContext;
    Tcp::socket      socket(ioContext);

    std::string                addressError;
    std::vector<Tcp::endpoint> targets = ResolveTarget(ioContext, endpoint, addressError);
    if (targets.empty())
    {
        return { false, addressError, endpoint, 0 };
    }

    asio::error_code connectError = ConnectAnyWithDeadline(ioContext, socket, targets, timeout);
    if (connectError)
    {
        asio::error_code ignored;
        socket.close(ignored);
        return { false, "tcp connect failed: " + connectError.message(), endpoint, 0 };
    }

    std::size_t bytesWritten = 0;
    if (!bytes.empty())
    {
        WriteOutcome write = WriteWithDeadline(ioContext, socket, bytes, timeout);
        bytesWritten       = write.bytesWritten;
        if (write.error)
        {
            asio::error_code ignored;
            socket.close(ignored);
            return { false, "tcp write failed: " + write.error.message(), endpoint, bytesWritten };
        }
    }

    asio::error_code ignored;
    socket.shutdown(Tcp::socket::shutdown_both, ignored);
    socket.close(ignored);
    return { true, {}, endpoint, bytesWritten };
}

TcpExchangeResult ExchangeTcpBytes(
    const TcpPeer&                endpoint,
    std::span<const std::uint8_t> bytes,
    std::chrono::milliseconds     timeout)
{
    asio::io_context ioContext;
    Tcp::socket      socket(ioContext);

    std::string                addressError;
    std::vector<Tcp::endpoint> targets = ResolveTarget(ioContext, endpoint, addressError);
    if (targets.empty())
    {
        return { false, addressError, endpoint, 0, {} };
    }

    asio::error_code connectError = ConnectAnyWithDeadline(ioContext, socket, targets, timeout);
    if (connectError)
    {
        asio::error_code ignored;
        socket.close(ignored);
        return { false, "tcp connect failed: " + connectError.message(), endpoint, 0, {} };
    }

    std::size_t bytesWritten = 0;
    if (!bytes.empty())
    {
        WriteOutcome write = WriteWithDeadline(ioContext, socket, bytes, timeout);
        bytesWritten       = write.bytesWritten;
        if (write.error)
        {
            asio::error_code ignored;
            socket.close(ignored);
            return { false, "tcp write failed: " + write.error.message(), endpoint, bytesWritten, {} };
        }
    }

    asio::error_code shutdownError;
    socket.shutdown(Tcp::socket::shutdown_send, shutdownError);
    if (shutdownError)
    {
        return { false, "tcp shutdown-send failed: " + shutdownError.message(), endpoint, bytesWritten, {} };
    }

    std::vector<std::uint8_t>      response;
    std::array<std::uint8_t, 4096> buffer{};
    for (;;)
    {
        asio::error_code readError = asio::error::would_block;
        std::size_t      bytesRead = 0;
        socket.async_read_some(
            asio::buffer(buffer),
            [&readError, &bytesRead](asio::error_code error, std::size_t read)
            {
                readError = error;
                bytesRead = read;
            });
        AwaitWithDeadline(ioContext, timeout, readError);

        if (readError == asio::error::eof)
        {
            break;
        }

        if (readError == asio::error::timed_out)
        {
            asio::error_code ignored;
            socket.close(ignored);
            return { false, "tcp response read timed out", endpoint, bytesWritten, response };
        }

        if (readError)
        {
            return { false, "tcp response read failed: " + readError.message(), endpoint, bytesWritten, response };
        }

        response.insert(
            response.end(),
            buffer.begin(),
            buffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));
    }

    asio::error_code ignored;
    socket.close(ignored);
    return { true, {}, endpoint, bytesWritten, std::move(response) };
}

} // namespace bahamut::net::testing
