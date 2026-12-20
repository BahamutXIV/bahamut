#pragma once

#include "client_session.h"
#include "deferred_backend_response.h"
#include "net/tcp_listener.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "world_peer.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::world
{

class IpcServer;
struct WorldIpcContext;

inline constexpr std::size_t kWorldPendingClientPacketByteLimit = 1048576;

struct PendingWorldClientPacketBatch
{
    std::vector<WorldClientPacketSend> sends;
    std::size_t                        heldBytes = 0;
};

using PendingWorldClientPackets =
    std::unordered_map<std::string, PendingWorldClientPacketBatch>;

void LogWorldListenerEvent(const bahamut::net::TcpListenerEvent& event);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildWaitingWorldAdmissionResponse(
    const bahamut::net::TcpPeer&                                    peer,
    const WorldPeerChannel&                                         identity,
    WorldClientSessionRegistry&                                     registry,
    const RouteTable&                                               routeTable,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    IpcServer&                                                      ipcServer,
    WorldIpcContext&                                                ipcContext,
    bool&                                                           closePeer);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildWorldResponse(
    const bahamut::net::TcpPeer&                                    peer,
    std::span<const std::uint8_t>                                   bytes,
    WorldClientSessionRegistry&                                     registry,
    const RouteTable&                                               routeTable,
    std::uint32_t                                                   currentZoneId,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    PendingWorldClientPackets&                                      pendingWorldClientPackets,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity,
    IpcServer&                                                      ipcServer,
    bool*                                                           closePeer = nullptr);

void QueueCrossPeerWorldClientPackets(
    std::string_view                                         currentPeerKey,
    std::span<const WorldClientPacketSend>                   sends,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    PendingWorldClientPackets&                               pendingWorldClientPackets,
    std::size_t                                              byteLimit = kWorldPendingClientPacketByteLimit,
    const WorldClientSessionRegistry*                        registry  = nullptr);

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildPendingWorldClientResponse(
    const bahamut::net::TcpPeer&                                          peer,
    PendingWorldClientPackets&                                            pendingWorldClientPackets,
    WorldClientSessionRegistry&                                           registry,
    const std::unordered_map<std::string, WorldPeerChannel>*              peerChannels            = nullptr,
    const std::unordered_map<std::string, DeferredBackendClientResponse>* pendingBackendResponses = nullptr);

void ReleasePendingBackendResponseGateForWorldGroupInit(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::uint32_t                                                   sessionId,
    std::span<const WorldClientPacketSend>                          sends);

// Existing entries preserve drip-time wait fields while gaining initialized group ids.
void RecordDispatchedBackendSends(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    const std::string&                                              peerKey,
    std::uint32_t                                                   sessionId,
    std::size_t                                                     backendSendCount,
    std::size_t                                                     dispatchedReplyCount,
    std::optional<std::uint64_t>                                    worldPartyGroupId,
    bool                                                            worldPartyGroupInitialized,
    const bahamut::ipc::IpcScope&                                   scope = {});

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildPendingBackendResponse(
    const bahamut::net::TcpPeer&                                    peer,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    WorldClientSessionRegistry*                                     registry     = nullptr,
    const std::unordered_map<std::string, WorldPeerChannel>*        peerChannels = nullptr);

// Only a Zone channel may drain its established session's pending sends.
[[nodiscard]] std::optional<BackendSend> BuildPendingSendDrainBackendSend(
    std::uint32_t       ownerSessionId,
    const WorldSession* ownerSession,
    bool                peerIsZoneChannel);

// Includes the drained prefix still retained by the response vector.
[[nodiscard]] std::size_t PendingBackendResponseHeldBytes(
    const DeferredBackendClientResponse& response);

struct WorldPendingResponseLimitExceeded
{
    std::optional<bahamut::net::TcpPeer> peer;
    std::string                          peerKey;
    std::size_t                          heldBytes = 0;
};

[[nodiscard]] std::vector<WorldPendingResponseLimitExceeded> SweepPendingBackendResponseLimits(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    const std::unordered_map<std::string, WorldPeerActivity>&       peerActivity,
    std::size_t                                                     byteLimit);

} // namespace bahamut::world
