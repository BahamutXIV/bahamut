#pragma once

#include "ipc/ipc_transport.h"

#include <zmq/zmq.hpp>

#include <atomic>
#include <memory>

namespace bahamut::ipc
{

class ZmqEndpoint
{
public:
    struct SocketLimits
    {
        // Finite socket queues supplement application reservations.
        int          sendHighWaterMark    = 16;
        int          receiveHighWaterMark = 16;
        std::int64_t maxMessageBytes      = kEnvelopeMaxBytes;
    };

    explicit ZmqEndpoint(std::shared_ptr<IpcTransport> transport);
    virtual ~ZmqEndpoint();

    ZmqEndpoint(const ZmqEndpoint&)            = delete;
    ZmqEndpoint& operator=(const ZmqEndpoint&) = delete;
    ZmqEndpoint(ZmqEndpoint&&)                 = delete;
    ZmqEndpoint& operator=(ZmqEndpoint&&)      = delete;

    [[nodiscard]] bool Opened() const;

    virtual bool Open(zmq::context_t& ctx) = 0;

    virtual void Close() = 0;

    virtual void* SocketHandle() = 0;

    virtual void OnReadable() = 0;

    void         FlushOutbound();
    virtual void FlushOutbound(std::uint64_t nowMillis) = 0;

    // Configure on the socket owner before Open, including in deterministic fixtures.
    void          SetSendOperation(IpcTransport::SendOperation operation);
    void          SetSendObserver(std::function<void(SendResult)> observer);
    void          SetSocketLimits(SocketLimits limits);
    void          SetStopFlag(const std::atomic<bool>* stop);
    IpcTransport* Transport();
    void          ReopenIfRequested(zmq::context_t& context);

protected:
    std::atomic<bool>             opened_{ false };
    std::shared_ptr<IpcTransport> transport_;
    void                          ConfigureSocket(zmq::socket_t& socket);
    bool                          IsStopping() const;
    SendResult                    Send(zmq::socket_t& socket, const Ipp& peer, std::span<const std::uint8_t> bytes, bool router);
    void                          CloseSocket(IpcFaultReason reason);

private:
    IpcTransport::SendOperation     sendOperation_;
    std::function<void(SendResult)> sendObserver_;
    SendResult                      AttemptSend(zmq::socket_t& socket, const Ipp& peer, std::span<const std::uint8_t> bytes, bool router);
    SocketLimits                    limits_;
    const std::atomic<bool>*        stop_ = nullptr;
};

} // namespace bahamut::ipc
