#include "net/tcp_listener.h"

#include <algorithm>
#include <asio.hpp>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <utility>

namespace bahamut::net
{
namespace
{

using Tcp = asio::ip::tcp;

void MaxUpdate(std::atomic<std::uint64_t>& target, std::uint64_t candidate)
{
    std::uint64_t current = target.load(std::memory_order_relaxed);
    while (candidate > current && !target.compare_exchange_weak(current, candidate, std::memory_order_relaxed))
    {
    }
}

[[nodiscard]] TcpPeer ToTcpPeer(const Tcp::endpoint& endpoint)
{
    return { endpoint.address().to_string(), endpoint.port() };
}

inline constexpr int kWin32ErrorConnectionAborted = 1236;

// Windows reports a locally closed pending operation as system error 1236.
[[nodiscard]] int ClassifyListenerError(const asio::error_code& error)
{
    if (error == asio::error::connection_reset)
    {
        return kTcpListenerErrorConnectionReset;
    }
    if (error == asio::error::connection_aborted)
    {
        return kTcpListenerErrorConnectionAborted;
    }
    if (error == asio::error::eof)
    {
        return kTcpListenerErrorEof;
    }
    if (error == asio::error::bad_descriptor ||
        error == asio::error::operation_aborted ||
        (error.category() == asio::error::get_system_category() && error.value() == kWin32ErrorConnectionAborted))
    {
        return kTcpListenerErrorClosedHandle;
    }
    return 0;
}

struct TcpSession
{
    explicit TcpSession(
        Tcp::socket acceptedSocket,
        std::size_t firstReadLimit,
        std::size_t followUpReadLimit)
    : socket(std::move(acceptedSocket))
    , firstReadBuffer(firstReadLimit)
    , followUpReadBuffer(followUpReadLimit)
    {
    }

    Tcp::socket               socket;
    std::vector<std::uint8_t> firstReadBuffer;
    std::vector<std::uint8_t> followUpReadBuffer;
    std::size_t               followUpReads = 0;
    TcpPeer                   peer;

    std::vector<std::uint8_t> frameAccumulator;
    std::size_t               framesDelivered = 0;

    bool followUpReadInFlight = false;
    bool writeInFlight        = false;

    // Serializes responses because asio forbids overlapping writes on one socket.
    std::optional<std::vector<std::uint8_t>> queuedFollowUpResponse;
};

} // namespace

bool TcpListenerStartResult::Succeeded() const
{
    return success;
}

class TcpListener::Impl
{
public:
    explicit Impl(TcpListenerConfig listenerConfig)
    : config_(std::move(listenerConfig))
    , acceptor_(ioContext_)
    {
    }

    ~Impl()
    {
        Stop();
    }

    TcpListenerStartResult Start()
    {
        if (started_)
        {
            return { false, "tcp listener has already started", {} };
        }

        asio::error_code  error;
        asio::ip::address address = asio::ip::make_address(config_.address, error);
        if (error)
        {
            return { false, "invalid listen address: " + error.message(), {} };
        }

        Tcp::endpoint endpoint(address, config_.port);
        acceptor_.open(endpoint.protocol(), error);
        if (error)
        {
            return { false, "could not open tcp acceptor: " + error.message(), {} };
        }

        acceptor_.set_option(Tcp::acceptor::reuse_address(true), error);
        if (error)
        {
            CloseAcceptor();
            return { false, "could not enable tcp address reuse: " + error.message(), {} };
        }

        acceptor_.bind(endpoint, error);
        if (error)
        {
            CloseAcceptor();
            return { false, "could not bind tcp endpoint: " + error.message(), {} };
        }

        acceptor_.listen(asio::socket_base::max_listen_connections, error);
        if (error)
        {
            CloseAcceptor();
            return { false, "could not listen on tcp endpoint: " + error.message(), {} };
        }

        localEndpoint_ = ToTcpPeer(acceptor_.local_endpoint());
        workGuard_.emplace(ioContext_.get_executor());
        started_ = true;

        Emit({ TcpListenerEventKind::Listening, *localEndpoint_, {}, {} });
        StartAccept();

        return { true, {}, *localEndpoint_ };
    }

    void Run()
    {
        ioContext_.run();
    }

    void RunFor(std::chrono::milliseconds duration)
    {
        ioContext_.run_for(duration);
        if (ioContext_.stopped())
        {
            ioContext_.restart();
        }
    }

    void Stop()
    {
        if (!started_ || stopping_.exchange(true))
        {
            return;
        }

        asio::post(ioContext_,
                   [this]()
                   {
                       CloseSessions();
                       CloseAcceptor();
                       workGuard_.reset();
                       Emit({ TcpListenerEventKind::Stopped, localEndpoint_.value_or(TcpPeer{}), {}, {} });
                   });
    }

    void KickDeferredResponses()
    {
        if (!config_.postResponseResponder)
        {
            return;
        }

        asio::post(ioContext_,
                   [this]()
                   {
                       for (const std::shared_ptr<TcpSession>& session : sessions_)
                       {
                           if (!session->socket.is_open() || session->writeInFlight || !session->followUpReadInFlight)
                           {
                               continue;
                           }

                           std::optional<std::vector<std::uint8_t>> response =
                               config_.postResponseResponder(session->peer);
                           if (response.has_value() && !response->empty())
                           {
                               StartResponseWrite(session, session->peer, std::move(*response), true);
                           }
                       }
                   });
    }

    void ClosePeer(const TcpPeer& peer)
    {
        if (!started_)
        {
            return;
        }

        asio::post(ioContext_,
                   [this, peer]()
                   {
                       for (const std::shared_ptr<TcpSession>& session : sessions_)
                       {
                           if (session->socket.is_open() && session->peer.address == peer.address && session->peer.port == peer.port)
                           {
                               asio::error_code ignored;
                               session->socket.close(ignored);
                           }
                       }
                   });
    }

    TcpListenerStats Stats() const
    {
        TcpListenerStats stats;
        stats.queuedResponseBytes          = queuedResponseBytes_.load(std::memory_order_relaxed);
        stats.highWaterQueuedResponseBytes = highWaterQueuedResponseBytes_.load(std::memory_order_relaxed);
        stats.queuedResponseCapCloses      = queuedResponseCapCloses_.load(std::memory_order_relaxed);
        return stats;
    }

private:
    void StartAccept()
    {
        if (stopping_)
        {
            return;
        }

        auto socket = std::make_shared<Tcp::socket>(ioContext_);
        acceptor_.async_accept(*socket,
                               [this, socket](asio::error_code error)
                               {
                                   if (stopping_)
                                   {
                                       return;
                                   }

                                   if (error)
                                   {
                                       if (error != asio::error::operation_aborted)
                                       {
                                           Emit({ TcpListenerEventKind::Error, localEndpoint_.value_or(TcpPeer{}), {}, error.message(), ClassifyListenerError(error) });
                                           StartAccept();
                                       }

                                       return;
                                   }

                                   asio::error_code endpointError;
                                   Tcp::endpoint    remoteEndpoint = socket->remote_endpoint(endpointError);
                                   TcpPeer          peer           = endpointError ? TcpPeer{} : ToTcpPeer(remoteEndpoint);
                                   Emit({ TcpListenerEventKind::Accepted, peer, {}, {} });

                                   auto session = std::make_shared<TcpSession>(
                                       std::move(*socket),
                                       config_.firstReadByteLimit,
                                       config_.followUpReadByteLimit);
                                   session->peer = peer;
                                   sessions_.push_back(session);
                                   StartFirstRead(session, peer);
                                   StartAccept();
                               });
    }

    void StartFirstRead(const std::shared_ptr<TcpSession>& session, TcpPeer peer)
    {
        if (session->firstReadBuffer.empty())
        {
            return;
        }

        session->socket.async_read_some(asio::buffer(session->firstReadBuffer),
                                        [this, session, peer = std::move(peer)](asio::error_code error, std::size_t bytesRead)
                                        {
                                            if (stopping_ && error == asio::error::operation_aborted)
                                            {
                                                return;
                                            }

                                            if (error)
                                            {
                                                int                  errorCode = ClassifyListenerError(error);
                                                TcpListenerEventKind kind      = (error == asio::error::eof || errorCode == kTcpListenerErrorClosedHandle)
                                                                                     ? TcpListenerEventKind::ClientDisconnected
                                                                                     : TcpListenerEventKind::Error;
                                                Emit({ kind, peer, {}, error.message(), errorCode });
                                                CloseSession(session);
                                                return;
                                            }

                                            std::vector<std::uint8_t> bytes(
                                                session->firstReadBuffer.begin(),
                                                session->firstReadBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));

                                            if (config_.frameDecoder)
                                            {
                                                session->frameAccumulator.insert(
                                                    session->frameAccumulator.end(), bytes.begin(), bytes.end());
                                                DrainFrames(session, peer, TcpListenerEventKind::FirstBytesReceived, std::move(bytes));
                                                return;
                                            }

                                            std::optional<std::vector<std::uint8_t>> response;
                                            if (config_.firstReadResponder)
                                            {
                                                response = config_.firstReadResponder(peer, bytes);
                                            }

                                            Emit({ TcpListenerEventKind::FirstBytesReceived, peer, std::move(bytes), {} });
                                            if (response.has_value() && !response->empty())
                                            {
                                                StartResponseWrite(session, peer, std::move(*response), true);
                                                return;
                                            }

                                            if (CanReadFollowUp(*session))
                                            {
                                                StartFollowUpRead(session, peer);
                                                return;
                                            }

                                            CloseSession(session);
                                        });
    }

    void StartResponseWrite(
        const std::shared_ptr<TcpSession>& session,
        const TcpPeer&                     peer,
        std::vector<std::uint8_t>          response,
        bool                               allowPostResponse)
    {
        session->writeInFlight = true;
        auto responseBytes     = std::make_shared<std::vector<std::uint8_t>>(std::move(response));
        asio::async_write(
            session->socket,
            asio::buffer(*responseBytes),
            [this, session, peer, responseBytes, allowPostResponse](
                asio::error_code error,
                std::size_t      bytesWritten)
            {
                if (stopping_ && error == asio::error::operation_aborted)
                {
                    return;
                }

                if (error)
                {
                    session->writeInFlight         = false;
                    int                  errorCode = ClassifyListenerError(error);
                    TcpListenerEventKind kind      = (error == asio::error::eof || errorCode == kTcpListenerErrorClosedHandle)
                                                         ? TcpListenerEventKind::ClientDisconnected
                                                         : TcpListenerEventKind::Error;
                    Emit({ kind, peer, {}, error.message(), errorCode });
                    CloseSession(session);
                    return;
                }

                std::vector<std::uint8_t> sent(
                    responseBytes->begin(),
                    responseBytes->begin() + static_cast<std::ptrdiff_t>(bytesWritten));
                Emit({ TcpListenerEventKind::ResponseSent, peer, std::move(sent), {} });

                if (allowPostResponse && config_.postResponseResponder)
                {
                    std::optional<std::vector<std::uint8_t>> postResponse =
                        config_.postResponseResponder(peer);
                    if (postResponse.has_value() && !postResponse->empty())
                    {
                        StartResponseWrite(session, peer, std::move(*postResponse), true);
                        return;
                    }
                }

                if (session->queuedFollowUpResponse.has_value())
                {
                    std::vector<std::uint8_t> queued = std::move(*session->queuedFollowUpResponse);
                    session->queuedFollowUpResponse.reset();
                    SubtractQueuedResponseBytes(queued.size());
                    StartResponseWrite(session, peer, std::move(queued), true);
                    return;
                }

                session->writeInFlight = false;

                if (session->followUpReadInFlight)
                {
                    return;
                }

                if (CanReadFollowUp(*session))
                {
                    StartFollowUpRead(session, peer);
                    return;
                }

                CloseSession(session);
            });
    }

    void StartFollowUpRead(const std::shared_ptr<TcpSession>& session, TcpPeer peer)
    {
        session->followUpReadInFlight = true;
        session->socket.async_read_some(asio::buffer(session->followUpReadBuffer),
                                        [this, session, peer = std::move(peer)](asio::error_code error, std::size_t bytesRead)
                                        {
                                            if (stopping_ && error == asio::error::operation_aborted)
                                            {
                                                return;
                                            }

                                            session->followUpReadInFlight = false;

                                            if (error)
                                            {
                                                int                  errorCode = ClassifyListenerError(error);
                                                TcpListenerEventKind kind      = (error == asio::error::eof || errorCode == kTcpListenerErrorClosedHandle)
                                                                                     ? TcpListenerEventKind::ClientDisconnected
                                                                                     : TcpListenerEventKind::Error;
                                                Emit({ kind, peer, {}, error.message(), errorCode });
                                                CloseSession(session);
                                                return;
                                            }

                                            std::vector<std::uint8_t> bytes(
                                                session->followUpReadBuffer.begin(),
                                                session->followUpReadBuffer.begin() + static_cast<std::ptrdiff_t>(bytesRead));
                                            ++session->followUpReads;

                                            if (config_.frameDecoder)
                                            {
                                                session->frameAccumulator.insert(
                                                    session->frameAccumulator.end(), bytes.begin(), bytes.end());
                                                DrainFrames(session, peer, TcpListenerEventKind::FollowUpBytesReceived, std::move(bytes));
                                                return;
                                            }

                                            std::optional<std::vector<std::uint8_t>> response;
                                            if (config_.followUpResponder)
                                            {
                                                response = config_.followUpResponder(peer, bytes);
                                            }

                                            Emit({ TcpListenerEventKind::FollowUpBytesReceived, peer, std::move(bytes), {} });

                                            if (response.has_value() && !response->empty())
                                            {
                                                if (session->writeInFlight)
                                                {
                                                    if (!QueueFollowUpResponse(*session, std::move(*response)))
                                                    {
                                                        queuedResponseCapCloses_.fetch_add(1, std::memory_order_relaxed);
                                                        Emit({ TcpListenerEventKind::Error, peer, {}, "tcp queued response bytes exceeded queuedResponseByteLimit", 0 });
                                                        CloseSession(session);
                                                    }
                                                    return;
                                                }

                                                StartResponseWrite(session, peer, std::move(*response), true);
                                                return;
                                            }

                                            if (CanReadFollowUp(*session))
                                            {
                                                StartFollowUpRead(session, peer);
                                                return;
                                            }

                                            CloseSession(session);
                                        });
    }

    bool CanReadFollowUp(const TcpSession& session) const
    {
        return !session.followUpReadBuffer.empty() && HasFollowUpBudget(session);
    }

    bool HasFollowUpBudget(const TcpSession& session) const
    {
        return config_.maxFollowUpReads == 0 || FollowUpBudgetSpent(session) < config_.maxFollowUpReads;
    }

    std::size_t FollowUpBudgetSpent(const TcpSession& session) const
    {
        if (!config_.frameDecoder)
        {
            return session.followUpReads;
        }

        return session.framesDelivered > 0 ? session.framesDelivered - 1 : 0;
    }

    bool QueueFollowUpResponse(TcpSession& session, std::vector<std::uint8_t> response)
    {
        std::size_t before = session.queuedFollowUpResponse.has_value() ? session.queuedFollowUpResponse->size() : 0;

        if (session.queuedFollowUpResponse.has_value())
        {
            session.queuedFollowUpResponse->insert(
                session.queuedFollowUpResponse->end(), response.begin(), response.end());
        }
        else
        {
            session.queuedFollowUpResponse = std::move(response);
        }

        std::size_t after = session.queuedFollowUpResponse->size();
        if (after > before)
        {
            std::uint64_t updated =
                queuedResponseBytes_.fetch_add(static_cast<std::uint64_t>(after - before), std::memory_order_relaxed) +
                (after - before);
            MaxUpdate(highWaterQueuedResponseBytes_, updated);
        }

        // A rejected append remains accounted until session teardown subtracts it.
        return config_.queuedResponseByteLimit == 0 || after <= config_.queuedResponseByteLimit;
    }

    void SubtractQueuedResponseBytes(std::size_t bytes)
    {
        if (bytes == 0)
        {
            return;
        }

        queuedResponseBytes_.fetch_sub(static_cast<std::uint64_t>(bytes), std::memory_order_relaxed);
    }

    void DrainFrames(
        const std::shared_ptr<TcpSession>& session,
        const TcpPeer&                     peer,
        TcpListenerEventKind               rawBytesEventKind,
        std::vector<std::uint8_t>          rawBytes)
    {
        // Complete frames dispatch in stream order and responses concatenate in that order.
        std::vector<std::uint8_t> pendingResponse;
        TcpFrameDecodeResult      result;
        bool                      budgetSpent = false;

        while (true)
        {
            // Check before each frame because one read may contain several frames.
            if (!HasFollowUpBudget(*session))
            {
                budgetSpent = true;
                break;
            }

            result = config_.frameDecoder(session->frameAccumulator);

            if (result.decision == TcpFrameDecision::Frame)
            {
                // A zero-sized frame would leave the accumulator unchanged and loop forever.
                if (result.frameSize == 0)
                {
                    Emit({ TcpListenerEventKind::Error, peer, {}, "tcp frame decider reported a zero-size frame", 0 });
                    CloseSession(session);
                    return;
                }

                // An oversized claim is treated as awaiting more bytes.
                if (result.frameSize > session->frameAccumulator.size())
                {
                    break;
                }

                std::vector<std::uint8_t> frame(
                    session->frameAccumulator.begin(),
                    session->frameAccumulator.begin() + static_cast<std::ptrdiff_t>(result.frameSize));
                session->frameAccumulator.erase(
                    session->frameAccumulator.begin(),
                    session->frameAccumulator.begin() + static_cast<std::ptrdiff_t>(result.frameSize));

                bool isFirstFrame = session->framesDelivered == 0;
                ++session->framesDelivered;

                std::optional<std::vector<std::uint8_t>> response;
                if (isFirstFrame)
                {
                    if (config_.firstReadResponder)
                    {
                        response = config_.firstReadResponder(peer, frame);
                    }
                }
                else if (config_.followUpResponder)
                {
                    response = config_.followUpResponder(peer, frame);
                }

                if (response.has_value() && !response->empty())
                {
                    pendingResponse.insert(pendingResponse.end(), response->begin(), response->end());
                }

                continue;
            }

            if (result.decision == TcpFrameDecision::NeedMoreBytes)
            {
                break;
            }

            Emit({ TcpListenerEventKind::Error, peer, {}, "tcp frame decider reported an invalid frame", 0 });
            CloseSession(session);
            return;
        }

        // Both incomplete-frame paths enforce the buffer cap.
        if (!budgetSpent && config_.frameBufferByteLimit != 0)
        {
            bool pendingFrameOverLimit =
                result.decision == TcpFrameDecision::Frame && result.frameSize > config_.frameBufferByteLimit;
            if (session->frameAccumulator.size() > config_.frameBufferByteLimit || pendingFrameOverLimit)
            {
                Emit({ TcpListenerEventKind::Error,
                       peer,
                       {},
                       "tcp frame buffer exceeded frameBufferByteLimit awaiting a complete frame",
                       0 });
                CloseSession(session);
                return;
            }
        }

        // Responders run before the raw-read event is emitted.
        Emit({ rawBytesEventKind, peer, std::move(rawBytes), {} });

        if (!pendingResponse.empty())
        {
            if (session->writeInFlight)
            {
                if (!QueueFollowUpResponse(*session, std::move(pendingResponse)))
                {
                    queuedResponseCapCloses_.fetch_add(1, std::memory_order_relaxed);
                    Emit({ TcpListenerEventKind::Error, peer, {}, "tcp queued response bytes exceeded queuedResponseByteLimit", 0 });
                    CloseSession(session);
                }
                return;
            }

            StartResponseWrite(session, peer, std::move(pendingResponse), true);
            return;
        }

        if (session->followUpReadInFlight)
        {
            return;
        }

        if (CanReadFollowUp(*session))
        {
            StartFollowUpRead(session, peer);
            return;
        }

        CloseSession(session);
    }

    void CloseSession(const std::shared_ptr<TcpSession>& session)
    {
        if (session->queuedFollowUpResponse.has_value())
        {
            SubtractQueuedResponseBytes(session->queuedFollowUpResponse->size());
            session->queuedFollowUpResponse.reset();
        }

        asio::error_code ignored;
        session->socket.close(ignored);

        sessions_.erase(
            std::remove(sessions_.begin(), sessions_.end(), session),
            sessions_.end());
    }

    void CloseSessions()
    {
        for (const std::shared_ptr<TcpSession>& session : sessions_)
        {
            if (session->queuedFollowUpResponse.has_value())
            {
                SubtractQueuedResponseBytes(session->queuedFollowUpResponse->size());
                session->queuedFollowUpResponse.reset();
            }

            asio::error_code ignored;
            session->socket.close(ignored);
        }

        sessions_.clear();
    }

    void CloseAcceptor()
    {
        asio::error_code ignored;
        acceptor_.close(ignored);
    }

    void Emit(TcpListenerEvent event) const
    {
        if (config_.onEvent)
        {
            config_.onEvent(event);
        }
    }

    TcpListenerConfig                                                         config_;
    asio::io_context                                                          ioContext_;
    Tcp::acceptor                                                             acceptor_;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> workGuard_;
    std::optional<TcpPeer>                                                    localEndpoint_;
    std::vector<std::shared_ptr<TcpSession>>                                  sessions_;
    std::atomic_bool                                                          stopping_ = false;
    // Start and Stop may run on different threads.
    std::atomic_bool started_ = false;

    // The I/O thread writes these atomics while Stats may read elsewhere.
    std::atomic<std::uint64_t> queuedResponseBytes_          = 0;
    std::atomic<std::uint64_t> highWaterQueuedResponseBytes_ = 0;
    std::atomic<std::uint64_t> queuedResponseCapCloses_      = 0;
};

TcpListener::TcpListener(TcpListenerConfig config)
: impl_(std::make_unique<Impl>(std::move(config)))
{
}

TcpListener::~TcpListener() = default;

TcpListener::TcpListener(TcpListener&&) noexcept            = default;
TcpListener& TcpListener::operator=(TcpListener&&) noexcept = default;

TcpListenerStartResult TcpListener::Start()
{
    return impl_->Start();
}

void TcpListener::Run()
{
    impl_->Run();
}

void TcpListener::RunFor(std::chrono::milliseconds duration)
{
    impl_->RunFor(duration);
}

void TcpListener::Stop()
{
    impl_->Stop();
}

void TcpListener::KickDeferredResponses()
{
    impl_->KickDeferredResponses();
}

void TcpListener::ClosePeer(const TcpPeer& peer)
{
    impl_->ClosePeer(peer);
}

TcpListenerStats TcpListener::Stats() const
{
    return impl_->Stats();
}

std::string FormatTcpPeer(const TcpPeer& peer)
{
    return peer.address + ":" + std::to_string(peer.port);
}

} // namespace bahamut::net
