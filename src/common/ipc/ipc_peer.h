#pragma once

#include "crypto/ipc_nonce.h"
#include "zmq/channel.h"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>

namespace bahamut::ipc
{

// Serialized by the service owner. Only the transport's I/O owner touches sockets.
class IpcPeer final
{
public:
    enum class Role
    {
        World,
        Map
    };

    IpcPeer(Role role, Channel channel, std::span<const Ipp> configuredPeers, crypto::IpcNonceGenerator nonces = {})
    : role_(role)
    , nonces_(std::move(nonces))
    , channel_(channel)
    {
        for (const auto& peer : configuredPeers)
        {
            peers_.try_emplace(peer);
        }
    }

    bool                                   Start(const Ipp& peer, std::uint64_t nowMillis);
    void                                   Tick(std::uint64_t nowMillis);
    bool                                   ProcessBootstrap(const Ipp& peer, const IpcEnvelope& envelope, std::uint64_t nowMillis);
    void                                   Close(const Ipp& peer, const PeerNonce& incarnation, IpcFaultReason reason);
    [[nodiscard]] std::optional<PeerNonce> Current(const Ipp& peer) const;
    [[nodiscard]] bool                     IsCurrent(const Ipp& peer, const PeerNonce& incarnation) const;
    [[nodiscard]] std::optional<IpcFault>  Closure(const Ipp& peer) const;
    // Call only after the captured owner's cleanup and persistence have settled.
    bool AcknowledgeClosure(const Ipp& peer, const PeerNonce& incarnation);

private:
    enum class Phase
    {
        AwaitChallenge,
        AwaitReady,
        AwaitEstablished,
        AwaitCleanup,
        Provisional
    };

    struct Attempt
    {
        PeerNonce                    mapNonce{};
        PeerNonce                    incarnation{};
        Phase                        phase         = Phase::AwaitChallenge;
        std::uint64_t                startedMillis = 0;
        std::optional<std::uint64_t> lastSentMillis;
        bool                         accepted = false;
    };

    struct Peer
    {
        PeerNonce               incarnation{};
        PeerNonce               activeMapNonce{};
        PeerNonce               previousMapNonce{};
        PeerNonce               previousIncarnation{};
        std::optional<Attempt>  attempt;
        std::optional<IpcFault> closure;
        bool                    reopening = false;
    };

    std::optional<PeerNonce> FreshNonce(const Peer& peer, const PeerNonce& excluded = {});
    void                     Expire(const Ipp& ipp, Peer& peer, std::uint64_t nowMillis);
    void                     PublishStep(const Ipp& ipp, Attempt& attempt, std::uint64_t nowMillis);
    void                     Advance(const Ipp& ipp, Peer& peer, Phase phase, std::uint64_t nowMillis);
    void                     Activate(const Ipp& ipp, Peer& peer);
    void                     CollectFaults();

    Role                      role_;
    crypto::IpcNonceGenerator nonces_;
    std::map<Ipp, Peer>       peers_;
    Channel                   channel_;
    bool                      reopenWhenIdle_ = false;
};

} // namespace bahamut::ipc
