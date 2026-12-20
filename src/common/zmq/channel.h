#pragma once

#include "ipc/ipc_transport.h"

#include <vector>

namespace bahamut::ipc
{

// Thread-safe non-owning transport; the channel must not outlive its ZmqService.
class Channel
{
public:
    explicit Channel(IpcTransport& transport)
    : transport_(&transport)
    {
    }

    [[nodiscard]] std::vector<Ipp> ConfiguredPeers() const
    {
        return transport_->ConfiguredPeers();
    }

    [[nodiscard]] PublicationResult Publish(const Ipp& peer, const IpcEnvelope& envelope, bool holdForAdmission = false)
    {
        return transport_->Publish(peer, envelope, holdForAdmission);
    }

    [[nodiscard]] bool TryReceive(Ipp& peer, IpcEnvelope& envelope)
    {
        return transport_->TryReceive(peer, envelope);
    }

    [[nodiscard]] bool TryReceive(Ipp& peer, IpcEnvelope& envelope, IncomingReservation& reservation)
    {
        return transport_->TryReceive(peer, envelope, reservation);
    }

    [[nodiscard]] bool ActivatePeer(const Ipp& peer, const PeerNonce& incarnation)
    {
        return transport_->ActivatePeer(peer, incarnation);
    }

    [[nodiscard]] std::vector<PublicationReceipt> ReleaseAdmission(const Ipp& peer, const IpcScope& scope)
    {
        return transport_->ReleaseAdmission(peer, scope);
    }

    void DiscardScope(const Ipp& peer, const IpcScope& scope)
    {
        transport_->DiscardScope(peer, scope);
    }

    void Close(const Ipp& peer, const PeerNonce& incarnation, IpcFaultReason reason)
    {
        transport_->Close(peer, incarnation, reason);
    }

    [[nodiscard]] bool TryReceiveFault(IpcFault& fault)
    {
        return transport_->TryReceiveFault(fault);
    }

    void AcknowledgeClosure(const Ipp& peer, const PeerNonce& incarnation)
    {
        transport_->AcknowledgeClosure(peer, incarnation);
    }

    [[nodiscard]] bool RequestReopen()
    {
        return transport_->RequestReopen();
    }

    [[nodiscard]] PublicationResult PublishBootstrap(const Ipp& peer, const IpcEnvelope& envelope)
    {
        return transport_->PublishBootstrap(peer, envelope);
    }

    void DiscardBootstrap(const Ipp& peer, const PeerNonce& mapNonce, const PeerNonce& incarnation)
    {
        transport_->DiscardBootstrap(peer, mapNonce, incarnation);
    }

    [[nodiscard]] bool TryReceiveControlAcceptance(ControlReceipt& receipt)
    {
        return transport_->TryReceiveControlAcceptance(receipt);
    }

    void CompleteBootstrap(const Ipp& peer, const IpcEnvelope& envelope)
    {
        transport_->CompleteBootstrap(peer, envelope);
    }

private:
    IpcTransport* transport_;
};

} // namespace bahamut::ipc
