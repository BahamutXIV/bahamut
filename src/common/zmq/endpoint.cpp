#include "zmq/endpoint.h"

#include <stdexcept>
#include <utility>

namespace bahamut::ipc
{

ZmqEndpoint::ZmqEndpoint(std::shared_ptr<IpcTransport> transport)
: transport_(std::move(transport))
{
    if (!transport_)
    {
        throw std::invalid_argument("IPC endpoints require a transport");
    }
}

ZmqEndpoint::~ZmqEndpoint() = default;

bool ZmqEndpoint::Opened() const
{
    return opened_.load(std::memory_order_acquire);
}

void ZmqEndpoint::FlushOutbound()
{
    FlushOutbound(IpcTransport::NowMillis());
}

void ZmqEndpoint::SetSendOperation(IpcTransport::SendOperation operation)
{
    sendOperation_ = std::move(operation);
}

void ZmqEndpoint::SetSendObserver(std::function<void(SendResult)> observer)
{
    sendObserver_ = std::move(observer);
}

void ZmqEndpoint::SetSocketLimits(SocketLimits limits)
{
    limits_ = limits;
}

void ZmqEndpoint::SetStopFlag(const std::atomic<bool>* stop)
{
    stop_ = stop;
}

IpcTransport* ZmqEndpoint::Transport()
{
    return transport_.get();
}

void ZmqEndpoint::ReopenIfRequested(zmq::context_t& context)
{
    if (!IsStopping() && transport_ && transport_->ReopenRequested())
    {
        Close();
        if (transport_->BeginReopen())
        {
            Open(context);
        }
    }
}

bool ZmqEndpoint::IsStopping() const
{
    return stop_ && stop_->load(std::memory_order_relaxed);
}

void ZmqEndpoint::ConfigureSocket(zmq::socket_t& socket)
{
    socket.set(zmq::sockopt::linger, 0);
    socket.set(zmq::sockopt::sndhwm, limits_.sendHighWaterMark);
    socket.set(zmq::sockopt::rcvhwm, limits_.receiveHighWaterMark);
    socket.set(zmq::sockopt::maxmsgsize, limits_.maxMessageBytes);
}

SendResult ZmqEndpoint::Send(zmq::socket_t& socket, const Ipp& peer, std::span<const std::uint8_t> bytes, bool router)
{
    const auto result = AttemptSend(socket, peer, bytes, router);
    if (sendObserver_)
    {
        sendObserver_(result);
    }
    return result;
}

SendResult ZmqEndpoint::AttemptSend(zmq::socket_t& socket, const Ipp& peer, std::span<const std::uint8_t> bytes, bool router)
{
    if (IsStopping())
    {
        return SendResult::Stopped;
    }
    if (sendOperation_)
    {
        return sendOperation_(peer, bytes);
    }
    bool partial = false;
    try
    {
        if (router)
        {
            const auto identity = peer.RawIpp();
            if (!socket.send(zmq::const_buffer(&identity, sizeof(identity)), zmq::send_flags::sndmore | zmq::send_flags::dontwait))
            {
                return SendResult::WouldBlock;
            }
            partial = true;
            if (IsStopping())
            {
                return SendResult::Stopped;
            }
        }
        if (!socket.send(zmq::const_buffer(bytes.data(), bytes.size()), zmq::send_flags::dontwait))
        {
            return partial ? SendResult::FramingFailure : SendResult::WouldBlock;
        }
        return SendResult::Accepted;
    }
    catch (const zmq::error_t& error)
    {
        if (error.num() == ETERM)
        {
            return SendResult::Stopped;
        }
        if (partial)
        {
            return SendResult::FramingFailure;
        }
        if (error.num() == EHOSTUNREACH)
        {
            return SendResult::PeerUnavailable;
        }
        return SendResult::SocketFailure;
    }
}

void ZmqEndpoint::CloseSocket(IpcFaultReason reason)
{
    if (transport_)
    {
        transport_->Stop(reason);
    }
    Close();
}

} // namespace bahamut::ipc
