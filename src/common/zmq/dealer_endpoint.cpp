#include "zmq/dealer_endpoint.h"

#include "log/log.h"

#include <utility>

namespace bahamut::ipc
{

DealerEndpoint::DealerEndpoint(std::string endpoint, std::uint64_t routingId, Ipp peer, std::shared_ptr<IpcTransport> transport)
: ZmqEndpoint(std::move(transport))
, endpoint_(std::move(endpoint))
, routingId_(routingId)
, peer_(peer)
{
}

bool DealerEndpoint::Open(zmq::context_t& ctx)
{
    try
    {
        socket_ = zmq::socket_t(ctx, zmq::socket_type::dealer);
        ConfigureSocket(socket_);
        socket_.set(zmq::sockopt::routing_id, zmq::const_buffer(&routingId_, sizeof(routingId_)));
        if (transport_)
        {
            socket_.set(zmq::sockopt::immediate, 1);
        }
        socket_.connect(endpoint_);
        opened_.store(true, std::memory_order_release);
    }
    catch (const zmq::error_t& err)
    {
        ShowErrorFmt("IPC dealer could not connect '{}': {}", endpoint_, err.what());
        CloseSocket(IpcFaultReason::SocketFailure);
    }
    return Opened();
}

void DealerEndpoint::Close()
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

void* DealerEndpoint::SocketHandle()
{
    return socket_.handle();
}

void DealerEndpoint::OnReadable()
{
    for (std::size_t received = 0; received < IpcTransport::kBatchOperations && !IsStopping() && Opened(); ++received)
    {
        if (transport_ && transport_->ReceptionPaused())
        {
            break;
        }
        try
        {
            zmq::message_t message;
            if (!socket_.recv(message, zmq::recv_flags::dontwait))
            {
                break;
            }
            if (message.more())
            {
                CloseSocket(IpcFaultReason::Framing);
                break;
            }
            transport_->Receive(peer_, { message.data<std::uint8_t>(), message.size() });
        }
        catch (const zmq::error_t& error)
        {
            CloseSocket(error.num() == ETERM ? IpcFaultReason::Stopped : IpcFaultReason::SocketFailure);
            break;
        }
    }
}

void DealerEndpoint::FlushOutbound(std::uint64_t nowMillis)
{
    if (IsStopping())
    {
        Close();
        return;
    }
    const auto result = transport_->FlushOutbound(nowMillis, [this](const Ipp& peer, std::span<const std::uint8_t> bytes)
                                                  {
                                                      return Send(socket_, peer, bytes, false);
                                                  });
    if (result == SendResult::SocketFailure || result == SendResult::FramingFailure || result == SendResult::Stopped)
    {
        Close();
    }
}

} // namespace bahamut::ipc
