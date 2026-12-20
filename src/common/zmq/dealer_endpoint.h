#pragma once

#include "zmq/endpoint.h"

#include <zmq/zmq.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace bahamut::ipc
{

class DealerEndpoint final : public ZmqEndpoint
{
public:
    DealerEndpoint(std::string endpoint, std::uint64_t routingId, Ipp peer, std::shared_ptr<IpcTransport> transport);

    bool  Open(zmq::context_t& ctx) override;
    void  Close() override;
    void* SocketHandle() override;
    void  OnReadable() override;
    using ZmqEndpoint::FlushOutbound;
    void FlushOutbound(std::uint64_t nowMillis) override;

private:
    std::string   endpoint_;
    std::uint64_t routingId_;
    zmq::socket_t socket_;
    Ipp           peer_;
};

} // namespace bahamut::ipc
