#include "zmq/router_endpoint.h"

#include "log/log.h"

#include <cstdint>
#include <cstring>
#include <set>
#include <utility>

namespace bahamut::ipc
{

RouterEndpoint::RouterEndpoint(std::string endpoint, std::shared_ptr<IpcTransport> transport)
: ZmqEndpoint(std::move(transport))
, endpoint_(std::move(endpoint))
{
}

bool RouterEndpoint::Open(zmq::context_t& ctx)
{
    try
    {
        socket_ = zmq::socket_t(ctx, zmq::socket_type::router);
        ConfigureSocket(socket_);
        socket_.set(zmq::sockopt::router_mandatory, 1);
        socket_.bind(endpoint_);
        opened_.store(true, std::memory_order_release);
    }
    catch (const zmq::error_t& err)
    {
        ShowErrorFmt("IPC router could not bind '{}': {}", endpoint_, err.what());
        CloseSocket(IpcFaultReason::SocketFailure);
    }
    return Opened();
}

void RouterEndpoint::Close()
{
    opened_.store(false, std::memory_order_release);
    if (transport_)
    {
        transport_->Stop();
    }
    if (socket_)
    {
        socket_.close();
    }
}

void* RouterEndpoint::SocketHandle()
{
    return socket_.handle();
}

void RouterEndpoint::OnReadable()
{
    for (std::size_t received = 0; received < IpcTransport::kBatchOperations && !IsStopping() && Opened(); ++received)
    {
        if (transport_ && transport_->ReceptionPaused())
        {
            break;
        }
        bool partial = false;
        try
        {
            zmq::message_t identity;
            if (!socket_.recv(identity, zmq::recv_flags::dontwait))
            {
                break;
            }
            partial = true;
            if (identity.size() != sizeof(std::uint64_t) || !identity.more() || IsStopping() ||
                (transport_ && transport_->Stopped()))
            {
                CloseSocket(IpcFaultReason::Framing);
                break;
            }
            std::uint64_t raw = 0;
            std::memcpy(&raw, identity.data(), sizeof(raw));
            zmq::message_t payload;
            if (!socket_.recv(payload, zmq::recv_flags::dontwait) || payload.more())
            {
                CloseSocket(IpcFaultReason::Framing);
                break;
            }
            if (IsStopping())
            {
                Close();
                break;
            }
            transport_->Receive(Ipp(raw), { payload.data<std::uint8_t>(), payload.size() });
        }
        catch (const zmq::error_t& error)
        {
            CloseSocket(error.num() == ETERM ? IpcFaultReason::Stopped : partial ? IpcFaultReason::Framing
                                                                                 : IpcFaultReason::SocketFailure);
            break;
        }
    }
}

void RouterEndpoint::FlushOutbound(std::uint64_t nowMillis)
{
    if (IsStopping())
    {
        Close();
        return;
    }
    const auto result = transport_->FlushOutbound(nowMillis, [this](const Ipp& peer, std::span<const std::uint8_t> bytes)
                                                  {
                                                      return Send(socket_, peer, bytes, true);
                                                  });
    if (result == SendResult::SocketFailure || result == SendResult::FramingFailure || result == SendResult::Stopped)
    {
        Close();
    }
}

} // namespace bahamut::ipc
