#include "ipc/ipc_peer.h"

#include <algorithm>
#include <type_traits>

namespace bahamut::ipc
{
namespace
{

// Bootstrap reuses the heartbeat and peer-timeout scale.
constexpr std::uint64_t kRetryMillis   = 2000;
constexpr std::uint64_t kAttemptMillis = 10000;

} // namespace

std::optional<PeerNonce> IpcPeer::FreshNonce(const Peer& peer, const PeerNonce& excluded)
{
    // Bound collision retries by the same work limit as a transport batch.
    for (std::size_t i = 0; i < IpcTransport::kBatchOperations; ++i)
    {
        const auto nonce = nonces_.Generate();
        if (!nonce)
        {
            return std::nullopt;
        }
        if (*nonce != excluded && *nonce != peer.incarnation && *nonce != peer.activeMapNonce &&
            *nonce != peer.previousMapNonce && *nonce != peer.previousIncarnation &&
            (!peer.attempt || (*nonce != peer.attempt->mapNonce && *nonce != peer.attempt->incarnation)))
        {
            return nonce;
        }
    }
    return std::nullopt;
}

void IpcPeer::Expire(const Ipp& ipp, Peer& peer, std::uint64_t now)
{
    if (peer.attempt && now >= peer.attempt->startedMillis && now - peer.attempt->startedMillis >= kAttemptMillis)
    {
        channel_.DiscardBootstrap(ipp, peer.attempt->mapNonce, peer.attempt->incarnation);
        peer.previousMapNonce    = peer.attempt->mapNonce;
        peer.previousIncarnation = peer.attempt->incarnation;
        peer.attempt.reset();
    }
}

bool IpcPeer::Start(const Ipp& ipp, std::uint64_t now)
{
    Tick(now);
    const auto found = peers_.find(ipp);
    if (role_ != Role::Map || found == peers_.end() || reopenWhenIdle_)
    {
        return false;
    }
    auto& peer = found->second;
    if (peer.attempt || peer.closure || IsNonzeroNonce(peer.incarnation) || peer.reopening)
    {
        return false;
    }
    const auto nonce = FreshNonce(peer);
    if (!nonce)
    {
        return false;
    }
    peer.attempt = Attempt{ *nonce, {}, Phase::AwaitChallenge, now, {}, false };
    PublishStep(ipp, *peer.attempt, now);
    return true;
}

void IpcPeer::PublishStep(const Ipp& ipp, Attempt& attempt, std::uint64_t now)
{
    if (attempt.phase == Phase::AwaitCleanup || attempt.accepted ||
        (attempt.lastSentMillis && (now < *attempt.lastSentMillis || now - *attempt.lastSentMillis < kRetryMillis)))
    {
        return;
    }
    IpcEnvelope envelope{ { MessageScope::Bootstrap }, PeerHello{ attempt.mapNonce } };
    switch (attempt.phase)
    {
        case Phase::AwaitChallenge:
            break;
        case Phase::AwaitReady:
            envelope.message = PeerChallenge{ attempt.mapNonce, attempt.incarnation };
            break;
        case Phase::AwaitEstablished:
            envelope.message = PeerReady{ attempt.mapNonce, attempt.incarnation };
            break;
        case Phase::Provisional:
            envelope.message = PeerEstablished{ attempt.mapNonce, attempt.incarnation };
            break;
        case Phase::AwaitCleanup:
            return;
    }
    static_cast<void>(channel_.PublishBootstrap(ipp, envelope));
    attempt.lastSentMillis = now;
}

void IpcPeer::Advance(const Ipp& ipp, Peer& peer, Phase phase, std::uint64_t now)
{
    channel_.DiscardBootstrap(ipp, peer.attempt->mapNonce, peer.attempt->incarnation);
    peer.attempt->phase = phase;
    peer.attempt->lastSentMillis.reset();
    PublishStep(ipp, *peer.attempt, now);
}

void IpcPeer::Activate(const Ipp& ipp, Peer& peer)
{
    if (peer.attempt && !peer.closure && peer.attempt->accepted && channel_.ActivatePeer(ipp, peer.attempt->incarnation))
    {
        peer.incarnation    = peer.attempt->incarnation;
        peer.activeMapNonce = peer.attempt->mapNonce;
        channel_.DiscardBootstrap(ipp, peer.attempt->mapNonce, peer.attempt->incarnation);
        peer.attempt.reset();
    }
}

void IpcPeer::CollectFaults()
{
    IpcFault fault;
    while (channel_.TryReceiveFault(fault))
    {
        const auto found = peers_.find(fault.peer);
        if (found == peers_.end() || found->second.incarnation != fault.peerIncarnation || !IsNonzeroNonce(fault.peerIncarnation))
        {
            continue;
        }
        auto& peer               = found->second;
        peer.previousIncarnation = peer.incarnation;
        peer.incarnation         = {};
        peer.closure             = fault;
        if (role_ == Role::Map && peer.attempt)
        {
            channel_.DiscardBootstrap(fault.peer, peer.attempt->mapNonce, peer.attempt->incarnation);
            peer.previousMapNonce = peer.attempt->mapNonce;
            peer.attempt.reset();
        }
    }
}

void IpcPeer::Tick(std::uint64_t now)
{
    CollectFaults();
    // Expiry precedes acceptance, including a receipt queued at the deadline.
    bool expired = false;
    for (auto& [ipp, peer] : peers_)
    {
        const bool pending = peer.attempt.has_value();
        Expire(ipp, peer, now);
        expired = expired || (pending && !peer.attempt);
    }
    if (expired && std::all_of(peers_.begin(), peers_.end(), [](const auto& row)
                               {
                                   return !IsNonzeroNonce(row.second.incarnation) && !row.second.attempt && !row.second.closure;
                               }))
    {
        // Candidate-only socket failures have no active owner to notify. Rebuild only when idle.
        reopenWhenIdle_ = true;
    }
    if (reopenWhenIdle_ && channel_.RequestReopen())
    {
        reopenWhenIdle_ = false;
    }
    ControlReceipt receipt;
    while (channel_.TryReceiveControlAcceptance(receipt))
    {
        const auto found = peers_.find(receipt.peer);
        if (found == peers_.end() || !found->second.attempt)
        {
            continue;
        }
        auto& attempt = *found->second.attempt;
        if (role_ == Role::World && attempt.phase == Phase::Provisional &&
            receipt.type == MessageType::PeerEstablished && receipt.mapNonce == attempt.mapNonce &&
            receipt.peerIncarnation == attempt.incarnation)
        {
            attempt.accepted = true;
        }
    }
    for (auto& [ipp, peer] : peers_)
    {
        if (peer.reopening && channel_.RequestReopen())
        {
            peer.reopening = false;
        }
        if (!peer.attempt)
        {
            continue;
        }
        if (peer.attempt->phase == Phase::AwaitCleanup && !peer.closure)
        {
            Advance(ipp, peer, Phase::Provisional, now);
        }
        Activate(ipp, peer);
        if (peer.attempt)
        {
            PublishStep(ipp, *peer.attempt, now);
        }
    }
}

bool IpcPeer::ProcessBootstrap(const Ipp& ipp, const IpcEnvelope& envelope, std::uint64_t now)
{
    struct CompleteDispatch
    {
        IpcPeer&           peer;
        const Ipp&         ipp;
        const IpcEnvelope& envelope;

        ~CompleteDispatch()
        {
            peer.channel_.CompleteBootstrap(ipp, envelope);
        }
    } complete{ *this, ipp, envelope };

    Tick(now);
    const auto found = peers_.find(ipp);
    if (found == peers_.end() || reopenWhenIdle_ || envelope.scope != IpcScope{ MessageScope::Bootstrap } ||
        !EncodeEnvelope(envelope.scope, envelope.message, kEnvelopeMinBytes))
    {
        return false;
    }
    auto& peer = found->second;
    return std::visit([&]<typename T>(const T& message) -> bool
                      {
                          if constexpr (std::is_same_v<T, PeerHello>)
                          {
                              if (role_ != Role::World || peer.closure || message.mapNonce == peer.activeMapNonce ||
                                  message.mapNonce == peer.previousMapNonce)
                              {
                                  return false;
                              }
                              if (peer.attempt)
                              {
                                  return peer.attempt->mapNonce == message.mapNonce && peer.attempt->phase == Phase::AwaitReady;
                              }
                              const auto nonce = FreshNonce(peer, message.mapNonce);
                              if (!nonce)
                              {
                                  return false;
                              }
                              peer.attempt = Attempt{ message.mapNonce, *nonce, Phase::AwaitReady, now, {}, false };
                              PublishStep(ipp, *peer.attempt, now);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, PeerChallenge>)
                          {
                              if (role_ != Role::Map || !peer.attempt || peer.attempt->mapNonce != message.mapNonce || peer.closure)
                              {
                                  return false;
                              }
                              auto& attempt = *peer.attempt;
                              if (attempt.phase == Phase::AwaitEstablished)
                              {
                                  return attempt.incarnation == message.peerIncarnation;
                              }
                              if (attempt.phase != Phase::AwaitChallenge || message.peerIncarnation == peer.previousIncarnation ||
                                  message.peerIncarnation == message.mapNonce)
                              {
                                  return false;
                              }
                              // Hello's slot has a zero P; discard it before pinning the challenge P.
                              channel_.DiscardBootstrap(ipp, attempt.mapNonce, {});
                              attempt.incarnation = message.peerIncarnation;
                              Advance(ipp, peer, Phase::AwaitEstablished, now);
                              return true;
                          }
                          else if constexpr (std::is_same_v<T, PeerReady>)
                          {
                              if (role_ != Role::World)
                              {
                                  return false;
                              }
                              if (!peer.attempt)
                              {
                                  if (IsCurrent(ipp, message.peerIncarnation) && peer.activeMapNonce == message.mapNonce)
                                  {
                                      static_cast<void>(channel_.PublishBootstrap(ipp, { { MessageScope::Bootstrap }, PeerEstablished{ message.mapNonce, message.peerIncarnation } }));
                                      return true;
                                  }
                                  return false;
                              }
                              auto& attempt = *peer.attempt;
                              if (attempt.mapNonce != message.mapNonce || attempt.incarnation != message.peerIncarnation)
                              {
                                  return false;
                              }
                              if (attempt.phase == Phase::AwaitReady)
                              {
                                  Advance(ipp, peer, Phase::AwaitCleanup, now);
                                  if (IsNonzeroNonce(peer.incarnation))
                                  {
                                      Close(ipp, peer.incarnation, IpcFaultReason::OwnerClosed);
                                  }
                                  if (!peer.closure)
                                  {
                                      Advance(ipp, peer, Phase::Provisional, now);
                                  }
                              }
                              return attempt.phase == Phase::AwaitCleanup || attempt.phase == Phase::Provisional;
                          }
                          else if constexpr (std::is_same_v<T, PeerEstablished>)
                          {
                              if (role_ != Role::Map)
                              {
                                  return false;
                              }
                              if (!peer.attempt)
                              {
                                  return IsCurrent(ipp, message.peerIncarnation) && peer.activeMapNonce == message.mapNonce;
                              }
                              auto& attempt = *peer.attempt;
                              if (attempt.phase != Phase::AwaitEstablished || attempt.mapNonce != message.mapNonce || attempt.incarnation != message.peerIncarnation)
                              {
                                  return false;
                              }
                              channel_.DiscardBootstrap(ipp, attempt.mapNonce, attempt.incarnation);
                              attempt.accepted = true;
                              Activate(ipp, peer);
                              return true;
                          }
                          else
                          {
                              return false;
                          }
                      },
                      envelope.message);
}

void IpcPeer::Close(const Ipp& ipp, const PeerNonce& incarnation, IpcFaultReason reason)
{
    if (IsCurrent(ipp, incarnation))
    {
        channel_.Close(ipp, incarnation, reason);
        CollectFaults();
    }
}

std::optional<PeerNonce> IpcPeer::Current(const Ipp& ipp) const
{
    const auto found = peers_.find(ipp);
    if (found == peers_.end() || !IsNonzeroNonce(found->second.incarnation))
    {
        return std::nullopt;
    }
    return found->second.incarnation;
}

bool IpcPeer::IsCurrent(const Ipp& ipp, const PeerNonce& incarnation) const
{
    return IsNonzeroNonce(incarnation) && Current(ipp) == incarnation;
}

std::optional<IpcFault> IpcPeer::Closure(const Ipp& ipp) const
{
    const auto found = peers_.find(ipp);
    return found == peers_.end() ? std::nullopt : found->second.closure;
}

bool IpcPeer::AcknowledgeClosure(const Ipp& ipp, const PeerNonce& incarnation)
{
    const auto found = peers_.find(ipp);
    if (found == peers_.end() || !found->second.closure || found->second.closure->peerIncarnation != incarnation)
    {
        return false;
    }
    channel_.AcknowledgeClosure(ipp, incarnation);
    const auto reason = found->second.closure->reason;
    found->second.closure.reset();
    found->second.reopening = role_ == Role::Map || reason == IpcFaultReason::Framing || reason == IpcFaultReason::SocketFailure;
    return true;
}

} // namespace bahamut::ipc
