#pragma once

#include "ipp_message.h"
#include "zmq/channel.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bahamut::ipc
{

// Owns the context and the sole thread permitted to operate its sockets.
class ZmqService final
{
public:
    explicit ZmqService(std::string threadName = "zmq-io");
    explicit ZmqService(common::IpcPolicy policy, std::string threadName = "zmq-io", IpcTransport::SendOperation send = {}, IpcTransport::Clock clock = {}, std::function<void(SendResult)> observer = {});
    ~ZmqService();

    ZmqService(const ZmqService&)            = delete;
    ZmqService& operator=(const ZmqService&) = delete;
    ZmqService(ZmqService&&)                 = delete;
    ZmqService& operator=(ZmqService&&)      = delete;

    // Registration opens asynchronously; the returned channel shares service-owned queues.
    [[nodiscard]] Channel RegisterRouter(const std::string& endpoint, const std::vector<Ipp>& configuredPeers);

    // The routing id is sent as the dealer's wire identity.
    [[nodiscard]] Channel RegisterDealer(const std::string& endpoint, std::uint64_t routingId, const Ipp& peer);

    // True only when every registration so far opened before the timeout.
    [[nodiscard]] bool WaitForOpenEndpoints(std::chrono::milliseconds timeout);

    void Stop() noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bahamut::ipc
