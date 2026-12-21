#include "ipc/ipc_transport.h"

#include "log/log.h"

#include <fmt/ranges.h>

#include <algorithm>
#include <chrono>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace bahamut::ipc
{

std::vector<Ipp> IpcTransport::ConfiguredPeers() const
{
    const std::lock_guard lock(mutex_);
    std::vector<Ipp>      peers;
    peers.reserve(peers_.size());
    for (const auto& [ipp, peer] : peers_)
    {
        peers.push_back(ipp);
    }
    return peers;
}

IpcBudget::IpcBudget(common::IpcPolicy policy)
: policy_(policy)
{
    if (!common::IsValidIpcPolicy(policy))
    {
        throw std::invalid_argument("Invalid IPC policy");
    }
}

bool IpcBudget::Reserve(const Ipp& peer, bool incoming, std::size_t bytes)
{
    const std::lock_guard lock(mutex_);
    const std::size_t     direction = incoming ? 1 : 0;
    auto&                 usage     = peers_[direction][peer];
    auto&                 total     = totals_[direction];
    if (bytes > policy_.queueBytesPerPeer - usage.bytes || bytes > policy_.queueBytesTotal - total.bytes ||
        usage.messages >= policy_.queueMessagesPerPeer || total.messages >= policy_.queueMessagesTotal)
    {
        return false;
    }
    usage.bytes += bytes;
    ++usage.messages;
    total.bytes += bytes;
    ++total.messages;
    return true;
}

void IpcBudget::Release(const Ipp& peer, bool incoming, std::size_t bytes)
{
    const std::lock_guard lock(mutex_);
    const std::size_t     direction = incoming ? 1 : 0;
    auto&                 usage     = peers_[direction].at(peer);
    auto&                 total     = totals_[direction];
    usage.bytes -= bytes;
    --usage.messages;
    total.bytes -= bytes;
    --total.messages;
}

IpcQueueUsage IpcBudget::Usage(bool incoming) const
{
    const std::lock_guard lock(mutex_);
    return totals_[incoming ? 1 : 0];
}

IpcQueueUsage IpcBudget::Usage(const Ipp& peer, bool incoming) const
{
    const std::lock_guard lock(mutex_);
    const auto&           usages = peers_[incoming ? 1 : 0];
    const auto            it     = usages.find(peer);
    return it == usages.end() ? IpcQueueUsage{} : it->second;
}

IncomingReservation::IncomingReservation(std::shared_ptr<IpcBudget> budget, Ipp peer, std::size_t bytes) noexcept
: budget_(std::move(budget))
, peer_(peer)
, bytes_(bytes)
{
}

IncomingReservation::~IncomingReservation()
{
    Release();
}

IncomingReservation::IncomingReservation(IncomingReservation&& other) noexcept
: budget_(std::move(other.budget_))
, peer_(std::exchange(other.peer_, Ipp{}))
, bytes_(std::exchange(other.bytes_, 0))
{
}

IncomingReservation& IncomingReservation::operator=(IncomingReservation&& other) noexcept
{
    if (this != &other)
    {
        Release();
        budget_ = std::move(other.budget_);
        peer_   = std::exchange(other.peer_, Ipp{});
        bytes_  = std::exchange(other.bytes_, 0);
    }
    return *this;
}

IncomingReservation::operator bool() const noexcept
{
    return static_cast<bool>(budget_);
}

void IncomingReservation::Release() noexcept
{
    if (auto budget = std::move(budget_))
    {
        budget->Release(std::exchange(peer_, Ipp{}), true, std::exchange(bytes_, 0));
    }
}

IpcTransport::IpcTransport(common::IpcPolicy policy, bool router, std::shared_ptr<IpcBudget> budget, Clock clock)
: policy_(policy)
, router_(router)
, budget_(budget ? std::move(budget) : std::make_shared<IpcBudget>(policy))
, clock_(clock ? std::move(clock) : Clock{ NowMillis })
{
    if (!common::IsValidIpcPolicy(policy))
    {
        throw std::invalid_argument("Invalid IPC policy");
    }
}

IpcTransport::~IpcTransport()
{
    Stop();
}

std::uint64_t IpcTransport::NowMillis()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count());
}

bool IpcTransport::ConfigurePeer(const Ipp& peer)
{
    const std::lock_guard lock(mutex_);
    return !stopped_ && peers_.try_emplace(peer).second;
}

bool IpcTransport::ActivatePeer(const Ipp& ipp, const PeerNonce& incarnation)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (stopped_ || !IsNonzeroNonce(incarnation) || it == peers_.end() || it->second.fault || it->second.closurePending)
    {
        return false;
    }
    auto& peer = it->second;
    if (peer.active)
    {
        return peer.incarnation == incarnation;
    }
    peer.incarnation = incarnation;
    peer.active      = true;
    peer.activationPending.reset();
    return true;
}

bool IpcTransport::ReceptionPaused() const
{
    const std::lock_guard lock(mutex_);
    return std::any_of(peers_.begin(), peers_.end(), [](const auto& row)
                       {
                           const auto& peer = row.second;
                           return peer.controlIn || peer.dispatchedControl || peer.activationPending;
                       });
}

void IpcTransport::CompleteBootstrap(const Ipp& ipp, const IpcEnvelope& envelope)
{
    const std::lock_guard lock(mutex_);
    const auto            found   = peers_.find(ipp);
    const auto            receipt = IdentifyControl(ipp, envelope);
    if (found == peers_.end() || !receipt || !found->second.dispatchedControl)
    {
        return;
    }
    const auto& dispatched = *found->second.dispatchedControl;
    if (dispatched.type == receipt->type && dispatched.mapNonce == receipt->mapNonce && dispatched.peerIncarnation == receipt->peerIncarnation)
    {
        found->second.dispatchedControl.reset();
    }
}

std::size_t IpcTransport::Charge(std::size_t bytes) const
{
    return bytes + (router_ ? sizeof(std::uint64_t) : 0);
}

std::deque<IpcTransport::Entry>::iterator IpcTransport::NextOutgoing(Peer& peer)
{
    for (auto entry = peer.outgoing.begin(); entry != peer.outgoing.end(); ++entry)
    {
        // Admission holds only this scope; its later work must not overtake it.
        if (!entry->held && std::none_of(peer.outgoing.begin(), entry, [&](const Entry& earlier)
                                         {
                                             return earlier.scope == entry->scope;
                                         }))
        {
            return entry;
        }
    }
    return peer.outgoing.end();
}

PublicationResult IpcTransport::Publish(const Ipp& ipp, const IpcEnvelope& envelope, bool held)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (stopped_ || it == peers_.end() || !it->second.active ||
        envelope.scope.peerIncarnation != it->second.incarnation || envelope.scope.kind == MessageScope::Bootstrap)
    {
        return PublicationResult::Rejected;
    }
    auto&      peer              = it->second;
    const auto now               = clock_();
    bool       allocationFailure = false;
    auto       bytes             = EncodeEnvelope(envelope.scope, envelope.message, policy_.maxMessageBytes, &allocationFailure);
    if (!bytes)
    {
        CloseLocked(ipp, peer, allocationFailure ? IpcFaultReason::AllocationFailure : IpcFaultReason::InvalidEnvelope, now);
        return PublicationResult::Rejected;
    }
    const std::size_t charge   = Charge(bytes->size());
    bool              reserved = false;
    try
    {
        reserved = budget_->Reserve(ipp, false, charge);
        if (!reserved)
        {
            CloseLocked(ipp, peer, IpcFaultReason::QueueLimitExceeded, now);
            return PublicationResult::Rejected;
        }
        peer.outgoing.push_back(Entry{ envelope.scope, std::move(*bytes), held });
    }
    catch (const std::bad_alloc&)
    {
        if (reserved)
        {
            budget_->Release(ipp, false, charge);
        }
        CloseLocked(ipp, peer, IpcFaultReason::AllocationFailure, now);
        return PublicationResult::Rejected;
    }
    if (!peer.progressMillis && NextOutgoing(peer) != peer.outgoing.end())
    {
        peer.progressMillis = now;
    }
    return held ? PublicationResult::HeldForAdmission : PublicationResult::Queued;
}

std::vector<PublicationReceipt> IpcTransport::ReleaseAdmission(const Ipp& ipp, const IpcScope& scope)
{
    const std::lock_guard           lock(mutex_);
    std::vector<PublicationReceipt> receipts;
    const auto                      it = peers_.find(ipp);
    if (stopped_ || it == peers_.end() || !it->second.active || it->second.incarnation != scope.peerIncarnation)
    {
        return receipts;
    }
    auto& peer = it->second;
    try
    {
        for (const auto& entry : peer.outgoing)
        {
            if (entry.held && entry.scope == scope)
            {
                receipts.push_back({ entry.scope, static_cast<MessageType>(entry.bytes[kEnvelopeHeaderBytes]) });
            }
        }
    }
    catch (const std::bad_alloc&)
    {
        CloseLocked(ipp, peer, IpcFaultReason::AllocationFailure, clock_());
        return {};
    }
    for (auto& entry : peer.outgoing)
    {
        if (entry.scope == scope)
        {
            entry.held = false;
        }
    }
    if (!receipts.empty() && !peer.progressMillis)
    {
        peer.progressMillis = clock_();
    }
    return receipts;
}

void IpcTransport::DiscardScope(const Ipp& ipp, const IpcScope& scope)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (it == peers_.end())
    {
        return;
    }
    auto& peer = it->second;
    for (const bool incoming : { false, true })
    {
        std::erase_if(incoming ? peer.incoming : peer.outgoing, [&](const Entry& entry)
                      {
                          if (entry.scope != scope)
                          {
                              return false;
                          }
                          budget_->Release(ipp, incoming, Charge(entry.bytes.size()));
                          return true;
                      });
    }
    if (NextOutgoing(peer) == peer.outgoing.end())
    {
        peer.progressMillis.reset();
    }
}

IpcQueueUsage IpcTransport::UsageLocked(const Peer& peer, bool incoming) const
{
    IpcQueueUsage usage;
    for (const auto& entry : incoming ? peer.incoming : peer.outgoing)
    {
        usage.bytes += Charge(entry.bytes.size());
        ++usage.messages;
    }
    return usage;
}

IpcQueueUsage IpcTransport::Usage(const Ipp& ipp, bool incoming) const
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    return it == peers_.end() ? IpcQueueUsage{} : incoming ? budget_->Usage(ipp, true)
                                                           : UsageLocked(it->second, false);
}

void IpcTransport::PurgeLocked(const Ipp& ipp, Peer& peer)
{
    for (const auto& entry : peer.outgoing)
    {
        budget_->Release(ipp, false, Charge(entry.bytes.size()));
    }
    for (const auto& entry : peer.incoming)
    {
        budget_->Release(ipp, true, Charge(entry.bytes.size()));
    }
    peer.outgoing.clear();
    peer.incoming.clear();
    peer.progressMillis.reset();
}

std::string_view IpcFaultReasonName(const IpcFaultReason reason) noexcept
{
    switch (reason)
    {
        case IpcFaultReason::QueueLimitExceeded:
            return "QueueLimitExceeded";
        case IpcFaultReason::InvalidEnvelope:
            return "InvalidEnvelope";
        case IpcFaultReason::Stall:
            return "Stall";
        case IpcFaultReason::PeerUnavailable:
            return "PeerUnavailable";
        case IpcFaultReason::Framing:
            return "Framing";
        case IpcFaultReason::SocketFailure:
            return "SocketFailure";
        case IpcFaultReason::Stopped:
            return "Stopped";
        case IpcFaultReason::AllocationFailure:
            return "AllocationFailure";
        case IpcFaultReason::OwnerClosed:
            return "OwnerClosed";
        case IpcFaultReason::MissingQueueReservation:
            return "MissingQueueReservation";
    }
    return "Unknown";
}

void IpcTransport::CloseLocked(const Ipp& ipp, Peer& peer, IpcFaultReason reason, std::uint64_t now)
{
    if (!peer.active)
    {
        return;
    }
    peer.active         = false;
    peer.closurePending = true;
    const auto usage    = UsageLocked(peer, false);
    const auto incoming = budget_->Usage(ipp, true);
    const auto elapsed  = peer.progressMillis && now >= *peer.progressMillis ? now - *peer.progressMillis : 0;
    peer.fault          = IpcFault{ ipp, peer.incarnation, reason, usage.bytes, usage.messages, elapsed };
    peer.faultDelivered = false;
    try
    {
        ShowWarningFmt("IPC closure {} token={} reason={}({}) queuedBytes={} queuedMessages={} incomingBytes={} incomingMessages={} peerLimits={}/{} totalLimits={}/{} stalled={}ms",
                       ipp.RawIpp(),
                       fmt::join(peer.incarnation, ":"),
                       static_cast<int>(reason),
                       IpcFaultReasonName(reason),
                       usage.bytes,
                       usage.messages,
                       incoming.bytes,
                       incoming.messages,
                       policy_.queueBytesPerPeer,
                       policy_.queueMessagesPerPeer,
                       policy_.queueBytesTotal,
                       policy_.queueMessagesTotal,
                       elapsed);
    }
    catch (...)
    {
        // A diagnostic allocation must not prevent fault delivery or repeat a release.
    }
}

void IpcTransport::PurgeClosedLocked(const Ipp& ipp, Peer& peer)
{
    if (!peer.closurePending)
    {
        return;
    }
    PurgeLocked(ipp, peer);
    if (peer.controlOut && peer.controlOut->receipt.peerIncarnation == peer.incarnation)
    {
        peer.controlOut.reset();
    }
    if (peer.controlIn && peer.controlIn->receipt.peerIncarnation == peer.incarnation)
    {
        peer.controlIn.reset();
    }
    if (peer.acceptedControl && peer.acceptedControl->peerIncarnation == peer.incarnation)
    {
        peer.acceptedControl.reset();
    }
    if (peer.activationPending && peer.activationPending->peerIncarnation == peer.incarnation)
    {
        peer.activationPending.reset();
    }
    peer.closurePending = false;
}

void IpcTransport::Close(const Ipp& ipp, const PeerNonce& incarnation, IpcFaultReason reason)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (it != peers_.end() && it->second.incarnation == incarnation)
    {
        CloseLocked(ipp, it->second, reason, clock_());
    }
}

bool IpcTransport::TryReceiveFault(IpcFault& fault)
{
    const std::lock_guard lock(mutex_);
    for (auto& [ipp, peer] : peers_)
    {
        if (peer.fault && !peer.faultDelivered)
        {
            fault               = *peer.fault;
            peer.faultDelivered = true;
            return true;
        }
    }
    return false;
}

void IpcTransport::AcknowledgeClosure(const Ipp& ipp, const PeerNonce& incarnation)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (it != peers_.end() && it->second.fault && it->second.fault->peerIncarnation == incarnation)
    {
        it->second.fault.reset();
    }
}

bool IpcTransport::RequestReopen()
{
    const std::lock_guard lock(mutex_);
    for (const auto& [ipp, peer] : peers_)
    {
        if (peer.active || peer.fault || peer.closurePending)
        {
            return false;
        }
    }
    stopped_         = true;
    reopenRequested_ = true;
    for (auto& [ipp, peer] : peers_)
    {
        peer.controlOut.reset();
        peer.controlIn.reset();
        peer.acceptedControl.reset();
        peer.dispatchedControl.reset();
        peer.activationPending.reset();
    }
    return true;
}

bool IpcTransport::ReopenRequested() const
{
    const std::lock_guard lock(mutex_);
    return reopenRequested_;
}

bool IpcTransport::BeginReopen()
{
    const std::lock_guard lock(mutex_);
    if (!reopenRequested_)
    {
        return false;
    }
    reopenRequested_ = false;
    stopped_         = false;
    return true;
}

std::optional<ControlReceipt> IpcTransport::IdentifyControl(const Ipp& ipp, const IpcEnvelope& envelope)
{
    return std::visit([&]<typename T>(const T& value) -> std::optional<ControlReceipt>
                      {
                          if constexpr (ScopeOf(kMessageTypeV<T>) == MessageScope::Bootstrap)
                          {
                              ControlReceipt receipt{ ipp, value.mapNonce, {}, kMessageTypeV<T> };
                              if constexpr (!std::is_same_v<T, PeerHello>)
                              {
                                  receipt.peerIncarnation = value.peerIncarnation;
                              }
                              return receipt;
                          }
                          else
                          {
                              return std::nullopt;
                          }
                      },
                      envelope.message);
}

PublicationResult IpcTransport::PublishBootstrap(const Ipp& ipp, const IpcEnvelope& envelope)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (stopped_ || it == peers_.end() || envelope.scope.kind != MessageScope::Bootstrap)
    {
        return PublicationResult::Rejected;
    }
    auto& peer    = it->second;
    auto  bytes   = EncodeEnvelope(envelope.scope, envelope.message, kEnvelopeMinBytes);
    auto  receipt = IdentifyControl(ipp, envelope);
    if (!bytes || !receipt || peer.acceptedControl)
    {
        return PublicationResult::Rejected;
    }
    if (peer.controlOut)
    {
        return peer.controlOut->bytes == *bytes ? PublicationResult::Queued : PublicationResult::Rejected;
    }
    peer.controlOut = Control{ *receipt, std::move(*bytes) };
    return PublicationResult::Queued;
}

void IpcTransport::DiscardBootstrap(const Ipp& ipp, const PeerNonce& mapNonce, const PeerNonce& incarnation)
{
    const std::lock_guard lock(mutex_);
    const auto            it = peers_.find(ipp);
    if (it == peers_.end())
    {
        return;
    }
    auto matches = [&](const ControlReceipt& receipt)
    {
        return receipt.mapNonce == mapNonce && receipt.peerIncarnation == incarnation;
    };
    auto& peer = it->second;
    if (peer.controlOut && matches(peer.controlOut->receipt))
    {
        peer.controlOut.reset();
    }
    if (peer.controlIn && matches(peer.controlIn->receipt))
    {
        peer.controlIn.reset();
    }
    if (peer.acceptedControl && matches(*peer.acceptedControl))
    {
        peer.acceptedControl.reset();
    }
    if (peer.activationPending && matches(*peer.activationPending))
    {
        peer.activationPending.reset();
    }
}

bool IpcTransport::TryReceiveControlAcceptance(ControlReceipt& receipt)
{
    const std::lock_guard lock(mutex_);
    for (auto& [ipp, peer] : peers_)
    {
        if (peer.acceptedControl)
        {
            receipt = *peer.acceptedControl;
            peer.acceptedControl.reset();
            return true;
        }
    }
    return false;
}

bool IpcTransport::Receive(const Ipp& ipp, std::span<const std::uint8_t> frame)
{
    const std::lock_guard lock(mutex_);
    const auto            it    = peers_.find(ipp);
    const auto            scope = InspectEnvelope(frame, policy_.maxMessageBytes);
    if (stopped_ || it == peers_.end() || !scope)
    {
        return false;
    }
    auto& peer = it->second;
    if (scope->kind == MessageScope::Bootstrap)
    {
        if (frame.size() > kEnvelopeMinBytes || peer.controlIn)
        {
            return false;
        }
        auto envelope = DecodeEnvelope(frame, policy_.maxMessageBytes);
        auto receipt  = envelope ? IdentifyControl(ipp, *envelope) : std::nullopt;
        if (!receipt)
        {
            return false;
        }
        try
        {
            peer.controlIn = Control{ *receipt, { frame.begin(), frame.end() } };
            return true;
        }
        catch (const std::bad_alloc&)
        {
            return false;
        }
    }
    if (!peer.active || scope->peerIncarnation != peer.incarnation)
    {
        return false;
    }
    const std::size_t charge   = Charge(frame.size());
    bool              reserved = false;
    try
    {
        reserved = budget_->Reserve(ipp, true, charge);
        if (!reserved)
        {
            CloseLocked(ipp, peer, IpcFaultReason::QueueLimitExceeded, clock_());
            return false;
        }
        bool allocationFailure = false;
        if (!DecodeEnvelope(frame, policy_.maxMessageBytes, &allocationFailure))
        {
            budget_->Release(ipp, true, charge);
            if (allocationFailure)
            {
                CloseLocked(ipp, peer, IpcFaultReason::AllocationFailure, clock_());
            }
            return false;
        }
        peer.incoming.push_back(Entry{ *scope, { frame.begin(), frame.end() }, false });
        return true;
    }
    catch (const std::bad_alloc&)
    {
        if (reserved)
        {
            budget_->Release(ipp, true, charge);
        }
        CloseLocked(ipp, peer, IpcFaultReason::AllocationFailure, clock_());
        return false;
    }
}

bool IpcTransport::TryReceive(Ipp& ipp, IpcEnvelope& envelope)
{
    IncomingReservation reservation;
    return TryReceive(ipp, envelope, reservation);
}

bool IpcTransport::TryReceive(Ipp& ipp, IpcEnvelope& envelope, IncomingReservation& reservation)
{
    reservation.Release();
    const std::lock_guard lock(mutex_);
    for (auto& [key, peer] : peers_)
    {
        if (peer.controlIn)
        {
            auto decoded           = DecodeEnvelope(peer.controlIn->bytes, policy_.maxMessageBytes);
            peer.dispatchedControl = peer.controlIn->receipt;
            peer.controlIn.reset();
            if (decoded)
            {
                ipp      = key;
                envelope = std::move(*decoded);
                return true;
            }
            peer.dispatchedControl.reset();
        }
        if (peer.active && !peer.incoming.empty())
        {
            auto&               entry   = peer.incoming.front();
            auto                decoded = DecodeEnvelope(entry.bytes, policy_.maxMessageBytes);
            IncomingReservation received(budget_, key, Charge(entry.bytes.size()));
            peer.incoming.pop_front();
            if (!decoded)
            {
                CloseLocked(key, peer, IpcFaultReason::AllocationFailure, clock_());
                continue;
            }
            ipp         = key;
            envelope    = std::move(*decoded);
            reservation = std::move(received);
            return true;
        }
    }
    return false;
}

SendResult IpcTransport::FlushOutbound(std::uint64_t now, const SendOperation& send)
{
    const std::lock_guard lock(mutex_);
    if (stopped_)
    {
        return SendResult::Stopped;
    }
    ++pass_;
    for (auto& [ipp, peer] : peers_)
    {
        if (peer.active && peer.progressMillis && now >= *peer.progressMillis &&
            now - *peer.progressMillis >= policy_.stallTimeoutMillis)
        {
            CloseLocked(ipp, peer, IpcFaultReason::Stall, now);
        }
        PurgeClosedLocked(ipp, peer);
    }
    std::size_t idle = 0;
    for (std::size_t attempts = 0; attempts < kBatchOperations && !peers_.empty();)
    {
        auto it = cursor_ ? peers_.upper_bound(*cursor_) : peers_.begin();
        if (it == peers_.end())
        {
            it = peers_.begin();
        }
        cursor_    = it->first;
        auto& peer = it->second;
        now        = std::max(now, clock_());
        if (peer.active && peer.progressMillis && now >= *peer.progressMillis &&
            now - *peer.progressMillis >= policy_.stallTimeoutMillis)
        {
            CloseLocked(it->first, peer, IpcFaultReason::Stall, now);
        }
        PurgeClosedLocked(it->first, peer);
        const auto outgoing         = NextOutgoing(peer);
        const bool controlAvailable = peer.controlOut && peer.controlPass != pass_;
        const bool data             = peer.active && outgoing != peer.outgoing.end() && peer.blockedPass != pass_;
        if (!controlAvailable && !data)
        {
            if (++idle >= peers_.size())
            {
                break;
            }
            continue;
        }
        idle = 0;
        ++attempts;
        const bool control = controlAvailable && (!data || peer.preferControl);
        if (controlAvailable && data)
        {
            peer.preferControl = !control;
        }
        if (control)
        {
            peer.controlPass = pass_;
        }
        const auto& bytes  = control ? peer.controlOut->bytes : outgoing->bytes;
        const auto  result = send(it->first, bytes);
        if (result == SendResult::Accepted)
        {
            if (control)
            {
                peer.acceptedControl = peer.controlOut->receipt;
                if (peer.acceptedControl->type == MessageType::PeerEstablished &&
                    (!peer.active || peer.incarnation != peer.acceptedControl->peerIncarnation))
                {
                    peer.activationPending = peer.acceptedControl;
                }
                peer.controlOut.reset();
            }
            else
            {
                budget_->Release(it->first, false, Charge(bytes.size()));
                peer.outgoing.erase(outgoing);
                peer.progressMillis = NextOutgoing(peer) == peer.outgoing.end() ? std::nullopt : std::optional{ std::max(now, clock_()) };
            }
        }
        else if (result == SendResult::WouldBlock)
        {
            if (!control)
            {
                peer.blockedPass = pass_;
            }
        }
        else if (result == SendResult::PeerUnavailable)
        {
            // A failed unproven candidate must not close an established association.
            if (control)
            {
                peer.controlOut.reset();
            }
            else
            {
                CloseLocked(it->first, peer, IpcFaultReason::PeerUnavailable, now);
                PurgeClosedLocked(it->first, peer);
            }
        }
        else
        {
            StopLocked(result == SendResult::Stopped ? IpcFaultReason::Stopped : result == SendResult::FramingFailure ? IpcFaultReason::Framing
                                                                                                                      : IpcFaultReason::SocketFailure,
                       now);
            return result;
        }
    }
    return SendResult::Accepted;
}

void IpcTransport::StopLocked(IpcFaultReason reason, std::uint64_t now)
{
    stopped_ = true;
    for (auto& [ipp, peer] : peers_)
    {
        CloseLocked(ipp, peer, reason, now);
        PurgeClosedLocked(ipp, peer);
        PurgeLocked(ipp, peer);
        peer.controlOut.reset();
        peer.controlIn.reset();
        peer.acceptedControl.reset();
        peer.dispatchedControl.reset();
        peer.activationPending.reset();
    }
    if ((reason == IpcFaultReason::Framing || reason == IpcFaultReason::SocketFailure) &&
        std::none_of(peers_.begin(), peers_.end(), [](const auto& row)
                     {
                         return row.second.active || row.second.fault || row.second.closurePending;
                     }))
    {
        reopenRequested_ = true;
    }
}

void IpcTransport::Stop(IpcFaultReason reason)
{
    const std::lock_guard lock(mutex_);
    if (!stopped_)
    {
        StopLocked(reason, clock_());
    }
}

bool IpcTransport::Stopped() const
{
    const std::lock_guard lock(mutex_);
    return stopped_;
}

} // namespace bahamut::ipc
