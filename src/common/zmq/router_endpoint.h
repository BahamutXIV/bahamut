#pragma once

#include "ipp_message.h"
#include "zmq/endpoint.h"

#include <zmq/zmq.hpp>

#include <string>

namespace bahamut::ipc
{

class RouterEndpoint final : public ZmqEndpoint
{
public:
    RouterEndpoint(std::string endpoint, std::shared_ptr<IpcTransport> transport);

    bool  Open(zmq::context_t& ctx) override;
    void  Close() override;
    void* SocketHandle() override;
    void  OnReadable() override;
    using ZmqEndpoint::FlushOutbound;
    void FlushOutbound(std::uint64_t nowMillis) override;

private:
    std::string   endpoint_;
    zmq::socket_t socket_;
};

} // namespace bahamut::ipc
