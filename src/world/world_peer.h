#pragma once

#include "client_session.h"
#include "deferred_backend_response.h"
#include "ipc/ipc_envelope.h"
#include "net/tcp_listener.h"

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::world
{

struct WorldPeerActivity
{
    bahamut::net::TcpPeer peer;
    std::uint64_t         lastActivityMillis = 0;
    bool                  linkDeadMarked     = false;
};

[[nodiscard]] std::uint64_t SteadyMillisecondsNow();

void EraseDisconnectedWorldPeerState(
    const std::string&                                              peerKey,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity);

// The backend session ends only after its final connected channel closes.
// Client sends are stashed; the caller dispatches both backend send fields.
[[nodiscard]] WorldBackendSessionPlan HandleWorldPeerDisconnect(
    const std::string&                                              peerKey,
    WorldClientSessionRegistry&                                     registry,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity);

// Dead-map teardown publishes to surviving routes and never sends to the dead map.
[[nodiscard]] WorldBackendSessionPlan HandleDeadMapSessionDisconnect(
    std::uint32_t                                                   sessionId,
    const ZoneEndpoint&                                             deadEndpoint,
    WorldClientSessionRegistry&                                     registry,
    const std::unordered_map<std::string, WorldPeerChannel>&        peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses);

// The caller fences P before cleanup and closes these captured client connections before acknowledgement.
[[nodiscard]] WorldBackendSessionPlan CloseWorldIpcSession(
    const bahamut::ipc::IpcScope&                                   scope,
    const ZoneEndpoint&                                             endpoint,
    WorldClientSessionRegistry&                                     registry,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::vector<std::string>&                                       peerKeysToClose);

[[nodiscard]] std::vector<bahamut::net::TcpPeer> CollectTimedOutWorldPeers(
    std::uint64_t                                             nowMillis,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity,
    std::uint64_t                                             timeoutMillis,
    const std::unordered_map<std::string, WorldPeerChannel>&  peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions);

// Marks at timeout and closes at timeout plus grace, never both in one pass.
struct WorldIdleSweepPlan
{
    std::vector<bahamut::net::TcpPeer> peersToClose;
    std::vector<std::string>           peerKeysToMark;
};

[[nodiscard]] WorldIdleSweepPlan PlanWorldIdleSweep(
    std::uint64_t                                             nowMillis,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity,
    std::uint64_t                                             timeoutMillis,
    std::uint64_t                                             graceMillis,
    const std::unordered_map<std::string, WorldPeerChannel>&  peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions);

[[nodiscard]] std::optional<BackendSend> PlanSessionLinkDeadSend(
    const std::string&                                       peerKey,
    bool                                                     linkDead,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry);

// A peer is marked only when its link-dead send can be routed.
[[nodiscard]] std::vector<BackendSend> ApplyLinkDeadMarks(
    const std::vector<std::string>&                          peerKeysToMark,
    std::unordered_map<std::string, WorldPeerActivity>&      peerActivity,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry);

// Returns a clear marker when a previously marked peer resumes.
[[nodiscard]] std::optional<BackendSend> RefreshWorldPeerActivity(
    std::unordered_map<std::string, WorldPeerActivity>&      peerActivity,
    const std::string&                                       peerKey,
    const bahamut::net::TcpPeer&                             peer,
    std::uint64_t                                            nowMillis,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry);

} // namespace bahamut::world
