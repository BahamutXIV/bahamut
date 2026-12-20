#include "world_peer.h"

#include "ipc.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::world
{

std::uint64_t SteadyMillisecondsNow()
{
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void EraseDisconnectedWorldPeerState(
    const std::string&                                              peerKey,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity)
{
    peerSessions.erase(peerKey);
    peerChannels.erase(peerKey);
    pendingBackendResponses.erase(peerKey);
    peerActivity.erase(peerKey);
}

namespace
{

// Disconnect sends for other sessions wait on each target's zone peer, the
// same queue map-originated world sends use.
void StashDisconnectClientSends(
    std::span<const WorldClientPacketSend>                          sends,
    const WorldClientSessionRegistry&                               registry,
    const std::unordered_map<std::string, WorldPeerChannel>&        peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses)
{
    for (const WorldClientPacketSend& send : sends)
    {
        if (!IsWorldClientPacketSendAuthorized(send, registry))
        {
            continue;
        }
        const auto peer = std::find_if(
            peerChannels.begin(),
            peerChannels.end(),
            [&send, &registry](const auto& entry)
            {
                return entry.second.channel == WorldClientChannel::Zone &&
                       entry.second.ownedSessionId == send.targetSessionId && registry.IsCurrentPeer(entry.second);
            });
        if (peer == peerChannels.end())
        {
            continue;
        }

        protocol::SubPacket packet = send.packet;
        packet.header.targetId     = send.targetSessionId;

        auto [pending, inserted] = pendingBackendResponses.try_emplace(peer->first);
        if (inserted)
        {
            pending->second.sessionId = send.targetSessionId;
            pending->second.scope     = send.scope;
        }
        if (send.scope.kind == bahamut::ipc::MessageScope::Session && pending->second.scope != send.scope)
        {
            pending->second           = {};
            pending->second.sessionId = send.targetSessionId;
            pending->second.scope     = send.scope;
        }
        pending->second.backendClientSends.push_back(std::move(packet));
    }
}

} // namespace

WorldBackendSessionPlan HandleWorldPeerDisconnect(
    const std::string&                                              peerKey,
    WorldClientSessionRegistry&                                     registry,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity)
{
    std::optional<std::uint32_t> sessionId;
    bool                         currentPeer = true;
    if (const auto identity = peerChannels.find(peerKey); identity != peerChannels.end())
    {
        currentPeer = registry.IsCurrentPeer(identity->second);
        registry.CancelWaitingAdmission(identity->second);
    }
    if (auto found = peerSessions.find(peerKey); found != peerSessions.end())
    {
        sessionId = found->second;
    }

    EraseDisconnectedWorldPeerState(peerKey, peerSessions, peerChannels, pendingBackendResponses, peerActivity);

    if (!sessionId.has_value() || !currentPeer)
    {
        return {};
    }

    for (const auto& [otherPeerKey, otherSessionId] : peerSessions)
    {
        if (otherSessionId == *sessionId)
        {
            const auto identity = peerChannels.find(otherPeerKey);
            if (identity == peerChannels.end() || registry.IsCurrentPeer(identity->second))
            {
                return {};
            }
        }
    }

    WorldBackendSessionPlan plan = registry.ApplyClientDisconnect(*sessionId);
    StashDisconnectClientSends(plan.clientPacketSends, registry, peerChannels, pendingBackendResponses);
    return plan;
}

WorldBackendSessionPlan HandleDeadMapSessionDisconnect(
    std::uint32_t                                                   sessionId,
    const ZoneEndpoint&                                             deadEndpoint,
    WorldClientSessionRegistry&                                     registry,
    const std::unordered_map<std::string, WorldPeerChannel>&        peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses)
{
    const WorldSession* session = registry.GetZoneSession(sessionId);
    if (session == nullptr)
    {
        session = registry.GetRetiringMapOwner(sessionId);
    }
    if (session == nullptr || session->currentRoute != deadEndpoint)
    {
        return {};
    }

    WorldBackendSessionPlan plan = registry.ApplyClientDisconnect(sessionId);
    plan.backendSend.reset();
    plan.action = WorldBackendSessionAction::None;
    std::erase_if(plan.backendSends, [&deadEndpoint](const BackendSend& send)
                  {
                      return send.target == deadEndpoint;
                  });
    std::erase_if(plan.clientPacketSends, [&registry, &deadEndpoint](const WorldClientPacketSend& send)
                  {
                      const WorldSession* target = registry.GetZoneSession(send.targetSessionId);
                      return target == nullptr || !target->currentRoute.has_value() || *target->currentRoute == deadEndpoint;
                  });
    StashDisconnectClientSends(plan.clientPacketSends, registry, peerChannels, pendingBackendResponses);
    return plan;
}

WorldBackendSessionPlan CloseWorldIpcSession(
    const bahamut::ipc::IpcScope&                                   scope,
    const ZoneEndpoint&                                             endpoint,
    WorldClientSessionRegistry&                                     registry,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::vector<std::string>&                                       peerKeysToClose)
{
    const WorldSession* session = registry.GetZoneSession(scope.sessionId);
    if (session == nullptr)
    {
        session = registry.GetRetiringMapOwner(scope.sessionId);
    }
    if (scope.kind != bahamut::ipc::MessageScope::Session || !bahamut::ipc::IsNonzeroNonce(scope.peerIncarnation) ||
        scope.attachmentGeneration == 0 || session == nullptr ||
        session->attachmentScope != scope || !registry.MatchesIpcScope(scope, true) || session->currentRoute != endpoint)
    {
        return {};
    }
    for (const auto& [key, identity] : peerChannels)
    {
        if (identity.ownedSessionId == scope.sessionId && registry.IsCurrentPeer(identity))
        {
            peerKeysToClose.push_back(key);
        }
    }
    WorldBackendSessionPlan plan = HandleDeadMapSessionDisconnect(
        scope.sessionId, endpoint, registry, peerChannels, pendingBackendResponses);
    for (const auto& key : peerKeysToClose)
    {
        const auto owned = peerSessions.find(key);
        if (owned != peerSessions.end() && owned->second == scope.sessionId)
        {
            pendingBackendResponses.erase(key);
            peerChannels.erase(key);
            peerSessions.erase(owned);
        }
    }
    return plan;
}

std::vector<bahamut::net::TcpPeer> CollectTimedOutWorldPeers(
    std::uint64_t                                             nowMillis,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity,
    std::uint64_t                                             timeoutMillis,
    const std::unordered_map<std::string, WorldPeerChannel>&  peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions)
{
    const auto isSilent = [&](const std::string& peerKey) -> bool
    {
        const auto found = peerActivity.find(peerKey);
        if (found == peerActivity.end())
        {
            return false;
        }

        const std::uint64_t idleMillis =
            nowMillis > found->second.lastActivityMillis ? nowMillis - found->second.lastActivityMillis : 0;
        return idleMillis >= timeoutMillis;
    };

    std::vector<bahamut::net::TcpPeer> idlePeers;
    for (const auto& [peerKey, activity] : peerActivity)
    {
        if (!isSilent(peerKey))
        {
            continue;
        }

        const auto channelEntry = peerChannels.find(peerKey);
        if (channelEntry != peerChannels.end() && channelEntry->second.channel == WorldClientChannel::Chat)
        {
            // An idle Chat peer survives only while its Zone sibling is live.
            const std::uint32_t sessionId          = channelEntry->second.ownedSessionId;
            bool                hasLiveZoneSibling = false;
            for (const auto& [otherPeerKey, otherChannel] : peerChannels)
            {
                if (otherPeerKey == peerKey || otherChannel.channel != WorldClientChannel::Zone ||
                    otherChannel.ownedSessionId != sessionId)
                {
                    continue;
                }

                const auto sessionEntry = peerSessions.find(otherPeerKey);
                if (sessionEntry == peerSessions.end() || sessionEntry->second != sessionId)
                {
                    continue;
                }

                if (!isSilent(otherPeerKey))
                {
                    hasLiveZoneSibling = true;
                    break;
                }
            }

            if (hasLiveZoneSibling)
            {
                continue;
            }
        }

        idlePeers.push_back(activity.peer);
    }

    return idlePeers;
}

WorldIdleSweepPlan PlanWorldIdleSweep(
    std::uint64_t                                             nowMillis,
    const std::unordered_map<std::string, WorldPeerActivity>& peerActivity,
    std::uint64_t                                             timeoutMillis,
    std::uint64_t                                             graceMillis,
    const std::unordered_map<std::string, WorldPeerChannel>&  peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&     peerSessions)
{
    WorldIdleSweepPlan plan;

    // Saturate so an oversized configuration cannot wrap into an early close.
    const std::uint64_t closeThresholdMillis =
        timeoutMillis > std::numeric_limits<std::uint64_t>::max() - graceMillis
            ? std::numeric_limits<std::uint64_t>::max()
            : timeoutMillis + graceMillis;
    plan.peersToClose = CollectTimedOutWorldPeers(
        nowMillis, peerActivity, closeThresholdMillis, peerChannels, peerSessions);

    const std::vector<bahamut::net::TcpPeer> markCandidates =
        CollectTimedOutWorldPeers(nowMillis, peerActivity, timeoutMillis, peerChannels, peerSessions);
    for (const bahamut::net::TcpPeer& peer : markCandidates)
    {
        const std::string peerKey = bahamut::net::FormatTcpPeer(peer);
        const auto        found   = peerActivity.find(peerKey);
        if (found != peerActivity.end() && found->second.linkDeadMarked)
        {
            continue;
        }

        const bool alreadyClosing = std::any_of(
            plan.peersToClose.begin(),
            plan.peersToClose.end(),
            [&peer](const bahamut::net::TcpPeer& closingPeer)
            {
                return bahamut::net::FormatTcpPeer(closingPeer) == bahamut::net::FormatTcpPeer(peer);
            });
        if (alreadyClosing)
        {
            continue;
        }

        plan.peerKeysToMark.push_back(peerKey);
    }

    return plan;
}

std::optional<BackendSend> PlanSessionLinkDeadSend(
    const std::string&                                       peerKey,
    bool                                                     linkDead,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry)
{
    const auto channelEntry = peerChannels.find(peerKey);
    if (channelEntry == peerChannels.end() || channelEntry->second.channel != WorldClientChannel::Zone)
    {
        return std::nullopt;
    }

    const auto sessionEntry = peerSessions.find(peerKey);
    if (sessionEntry == peerSessions.end())
    {
        return std::nullopt;
    }

    const WorldSession* zoneSession = registry.GetZoneSession(sessionEntry->second);
    if (zoneSession == nullptr || !zoneSession->currentRoute.has_value())
    {
        return std::nullopt;
    }

    return BackendSend{ *zoneSession->currentRoute, bahamut::ipc::SessionLinkDead{ sessionEntry->second, linkDead }, zoneSession->attachmentScope };
}

std::vector<BackendSend> ApplyLinkDeadMarks(
    const std::vector<std::string>&                          peerKeysToMark,
    std::unordered_map<std::string, WorldPeerActivity>&      peerActivity,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry)
{
    std::vector<BackendSend> linkDeadSends;
    for (const std::string& peerKey : peerKeysToMark)
    {
        std::optional<BackendSend> send =
            PlanSessionLinkDeadSend(peerKey, true, peerChannels, peerSessions, registry);
        if (!send.has_value())
        {
            continue;
        }

        const auto activityEntry = peerActivity.find(peerKey);
        if (activityEntry != peerActivity.end())
        {
            activityEntry->second.linkDeadMarked = true;
        }
        linkDeadSends.push_back(*send);
    }

    return linkDeadSends;
}

std::optional<BackendSend> RefreshWorldPeerActivity(
    std::unordered_map<std::string, WorldPeerActivity>&      peerActivity,
    const std::string&                                       peerKey,
    const bahamut::net::TcpPeer&                             peer,
    std::uint64_t                                            nowMillis,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    const std::unordered_map<std::string, std::uint32_t>&    peerSessions,
    const WorldClientSessionRegistry&                        registry)
{
    const auto previousActivity = peerActivity.find(peerKey);
    const bool wasLinkDeadMarked =
        previousActivity != peerActivity.end() && previousActivity->second.linkDeadMarked;
    peerActivity[peerKey] = WorldPeerActivity{ peer, nowMillis, false };

    if (!wasLinkDeadMarked)
    {
        return std::nullopt;
    }

    return PlanSessionLinkDeadSend(peerKey, false, peerChannels, peerSessions, registry);
}

} // namespace bahamut::world
