#pragma once

#include "client_session.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::world
{

struct DeferredBackendClientResponse
{
    std::uint32_t                    sessionId        = 0;
    std::size_t                      backendSendCount = 0;
    std::vector<protocol::SubPacket> backendClientSends;
    std::size_t                      nextBackendClientSend        = 0;
    bool                             summaryLogged                = false;
    bool                             waitForWorldGroupInit        = false;
    std::uint64_t                    waitForWorldGroupInitGroupId = 0;
    // The client asks for a group's /_init only after the whole roster, so the
    // wait starts at the roster end that follows the header.
    std::optional<std::uint64_t> pendingWorldGroupInitGroupId;
    bool                         waitLogged = false;
    std::vector<std::uint64_t>   initializedWorldGroupIds;
    // Count one pending reply per published backend send. Complete only after
    // all replies arrive.
    std::uint32_t                                          pendingBurstReplies = 0;
    std::unordered_map<std::size_t, WorldClientPacketSend> authorizedClientSends;
    bahamut::ipc::IpcScope                                 scope;
};

enum class DeferredBackendClientSendStatus
{
    Ready,
    WaitingForWorldGroupInit,
    AwaitingBurst,
    Complete
};

struct DeferredBackendClientSendResult
{
    DeferredBackendClientSendStatus      status = DeferredBackendClientSendStatus::Complete;
    std::optional<protocol::SubPacket>   packet;
    bool                                 heldAfterSend                = false;
    std::uint64_t                        waitForWorldGroupInitGroupId = 0;
    std::optional<WorldClientPacketSend> authorization;
};

[[nodiscard]] std::optional<std::uint64_t> FindPartyGroupHeaderGroupId(
    std::span<const WorldClientPacketSend> sends);

[[nodiscard]] std::optional<std::uint64_t> FindPartyGroupHeaderGroupId(
    std::span<const protocol::SubPacket> packets);

[[nodiscard]] bool ContainsWorldGroupInitResponse(
    std::span<const WorldClientPacketSend> sends,
    std::uint64_t                          groupId);

[[nodiscard]] std::size_t RemoveWorldPartyRosterPackets(
    std::vector<protocol::SubPacket>& packets,
    std::span<const std::uint64_t>    worldPartyGroupIds);

[[nodiscard]] DeferredBackendClientSendResult TakeNextDeferredBackendClientSend(
    DeferredBackendClientResponse& response);

// Consumes one arrived ipc::ClientBoundPackets reply against the balance.
// Returns false (and leaves the counter at zero) if none were owed -- an
// underflow means a protocol bug (an extra arrival, or one against an
// already-satisfied dispatch), which the caller should log rather than
// silently absorb.
[[nodiscard]] bool DecrementPendingBurstReplies(DeferredBackendClientResponse& response);

void MarkInitializedWorldGroup(
    DeferredBackendClientResponse& response,
    std::uint64_t                  groupId);

// A new login starts with no groups initialized on the client.
void ForgetInitializedWorldGroups(std::uint32_t sessionId);

bool ReleaseDeferredBackendResponseAfterWorldGroupInit(
    DeferredBackendClientResponse&         response,
    std::span<const WorldClientPacketSend> sends);

[[nodiscard]] bool IsDeferredBackendResponseComplete(
    const DeferredBackendClientResponse& response);

} // namespace bahamut::world
