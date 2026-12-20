#pragma once

#include "ipc/ipc_envelope.h"
#include "ipp.h"
#include "service/ipc_endpoint.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::ipc
{

enum class PublicationResult
{
    Queued,
    HeldForAdmission,
    Rejected
};
enum class IpcFaultReason
{
    QueueLimitExceeded,
    InvalidEnvelope,
    Stall,
    PeerUnavailable,
    Framing,
    SocketFailure,
    Stopped,
    AllocationFailure,
    OwnerClosed,
    MissingQueueReservation
};
[[nodiscard]] std::string_view IpcFaultReasonName(IpcFaultReason reason) noexcept;

enum class SendResult
{
    Accepted,
    WouldBlock,
    PeerUnavailable,
    SocketFailure,
    FramingFailure,
    Stopped
};

struct IpcFault
{
    Ipp            peer;
    PeerNonce      peerIncarnation{};
    IpcFaultReason reason         = IpcFaultReason::OwnerClosed;
    std::uint64_t  queuedBytes    = 0;
    std::uint64_t  queuedMessages = 0;
    std::uint64_t  stalledMillis  = 0;
};

struct PublicationReceipt
{
    IpcScope    scope;
    MessageType type{};
};

struct ControlReceipt
{
    Ipp         peer;
    PeerNonce   mapNonce{};
    PeerNonce   peerIncarnation{};
    MessageType type{};
};

struct IpcQueueUsage
{
    std::size_t bytes    = 0;
    std::size_t messages = 0;
};

// One bank per process service; incoming and outgoing reservations are independent.
class IpcBudget final
{
public:
    explicit IpcBudget(common::IpcPolicy policy);
    bool          Reserve(const Ipp& peer, bool incoming, std::size_t bytes);
    void          Release(const Ipp& peer, bool incoming, std::size_t bytes);
    IpcQueueUsage Usage(bool incoming) const;
    IpcQueueUsage Usage(const Ipp& peer, bool incoming) const;

private:
    common::IpcPolicy            policy_;
    mutable std::mutex           mutex_;
    std::map<Ipp, IpcQueueUsage> peers_[2];
    IpcQueueUsage                totals_[2];
};

// Keeps a dequeued data frame charged, including after its transport is destroyed.
class IncomingReservation final
{
public:
    IncomingReservation() = default;
    ~IncomingReservation();
    IncomingReservation(const IncomingReservation&)            = delete;
    IncomingReservation& operator=(const IncomingReservation&) = delete;
    IncomingReservation(IncomingReservation&& other) noexcept;
    IncomingReservation& operator=(IncomingReservation&& other) noexcept;

    explicit operator bool() const noexcept;
    void     Release() noexcept;

private:
    friend class IpcTransport;
    IncomingReservation(std::shared_ptr<IpcBudget> budget, Ipp peer, std::size_t bytes) noexcept;

    std::shared_ptr<IpcBudget> budget_;
    Ipp                        peer_;
    std::size_t                bytes_ = 0;
};

// Queue ownership, gates and socket attempts share this serialization point.
// Socket operations run only on the endpoint owner. Callbacks must not reenter it.
class IpcTransport final
{
public:
    using Clock         = std::function<std::uint64_t()>;
    using SendOperation = std::function<SendResult(const Ipp&, std::span<const std::uint8_t>)>;
    // Bound work between service stop and fault checkpoints.
    static constexpr std::size_t kBatchOperations = 64;

    IpcTransport(common::IpcPolicy policy, bool router, std::shared_ptr<IpcBudget> budget = {}, Clock clock = {});
    ~IpcTransport();

    bool                            ConfigurePeer(const Ipp& peer);
    std::vector<Ipp>                ConfiguredPeers() const;
    bool                            ActivatePeer(const Ipp& peer, const PeerNonce& incarnation);
    PublicationResult               Publish(const Ipp& peer, const IpcEnvelope& envelope, bool holdForAdmission = false);
    std::vector<PublicationReceipt> ReleaseAdmission(const Ipp& peer, const IpcScope& scope);
    // Drops one closed attachment's queued and held work in both directions.
    void DiscardScope(const Ipp& peer, const IpcScope& scope);
    // Admission closes immediately; the socket owner's next batch purges reservations.
    void Close(const Ipp& peer, const PeerNonce& incarnation, IpcFaultReason reason);
    bool TryReceiveFault(IpcFault& fault);
    void AcknowledgeClosure(const Ipp& peer, const PeerNonce& incarnation);
    // All closed owners must acknowledge before the socket owner can reopen.
    bool RequestReopen();
    bool ReopenRequested() const;
    bool BeginReopen();

    // Bootstrap has one coalesced slot per configured peer, outside normal budgets.
    PublicationResult PublishBootstrap(const Ipp& peer, const IpcEnvelope& envelope);
    void              DiscardBootstrap(const Ipp& peer, const PeerNonce& mapNonce, const PeerNonce& incarnation);
    bool              TryReceiveControlAcceptance(ControlReceipt& receipt);
    void              CompleteBootstrap(const Ipp& peer, const IpcEnvelope& envelope);
    // Leave later socket frames in place until bootstrap dispatch or activation settles.
    bool ReceptionPaused() const;

    bool Receive(const Ipp& peer, std::span<const std::uint8_t> frame);
    bool TryReceive(Ipp& peer, IpcEnvelope& envelope);
    // Replaces reservation on every attempt; bootstrap controls carry no reservation.
    bool       TryReceive(Ipp& peer, IpcEnvelope& envelope, IncomingReservation& reservation);
    SendResult FlushOutbound(std::uint64_t nowMillis, const SendOperation& send);
    void       Stop(IpcFaultReason reason = IpcFaultReason::Stopped);
    // Incoming usage includes reservations transferred to receivers in the shared bank.
    IpcQueueUsage        Usage(const Ipp& peer, bool incoming = false) const;
    bool                 Stopped() const;
    static std::uint64_t NowMillis();

private:
    struct Entry
    {
        IpcScope                  scope;
        std::vector<std::uint8_t> bytes;
        bool                      held = false;
    };

    struct Control
    {
        ControlReceipt            receipt;
        std::vector<std::uint8_t> bytes;
    };

    struct Peer
    {
        PeerNonce                     incarnation{};
        bool                          active         = false;
        bool                          closurePending = false;
        std::optional<IpcFault>       fault;
        bool                          faultDelivered = false;
        std::deque<Entry>             outgoing;
        std::deque<Entry>             incoming;
        std::optional<Control>        controlOut;
        std::optional<Control>        controlIn;
        std::optional<ControlReceipt> acceptedControl;
        std::optional<ControlReceipt> dispatchedControl;
        std::optional<ControlReceipt> activationPending;
        std::optional<std::uint64_t>  progressMillis;
        std::uint64_t                 blockedPass   = 0;
        std::uint64_t                 controlPass   = 0;
        bool                          preferControl = true;
    };

    std::size_t                          Charge(std::size_t bytes) const;
    static std::deque<Entry>::iterator   NextOutgoing(Peer& peer);
    IpcQueueUsage                        UsageLocked(const Peer& peer, bool incoming) const;
    void                                 PurgeLocked(const Ipp& ipp, Peer& peer);
    void                                 PurgeClosedLocked(const Ipp& ipp, Peer& peer);
    void                                 CloseLocked(const Ipp& ipp, Peer& peer, IpcFaultReason reason, std::uint64_t nowMillis);
    void                                 StopLocked(IpcFaultReason reason, std::uint64_t nowMillis);
    static std::optional<ControlReceipt> IdentifyControl(const Ipp& peer, const IpcEnvelope& envelope);

    common::IpcPolicy          policy_;
    bool                       router_;
    std::shared_ptr<IpcBudget> budget_;
    Clock                      clock_;
    mutable std::mutex         mutex_;
    std::map<Ipp, Peer>        peers_;
    std::optional<Ipp>         cursor_;
    std::uint64_t              pass_            = 0;
    bool                       stopped_         = false;
    bool                       reopenRequested_ = false;
};

} // namespace bahamut::ipc
