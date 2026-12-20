#include "client_session.h"
#include "client_session_internal.h"
#include "deferred_backend_response.h"

#include "group/world_group_cache.h"
#include "hash/murmur2.h"
#include "log/log.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "route/character_zone.h"
#include "settings.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{

bool IsWorldClientPacketSendAuthorized(
    const WorldClientPacketSend&      send,
    const WorldClientSessionRegistry& registry)
{
    const auto currentScope = registry.CaptureIpcScope(send.targetSessionId);
    if ((currentScope.kind == bahamut::ipc::MessageScope::Session || send.scope.kind == bahamut::ipc::MessageScope::Session) &&
        (send.scope.sessionId != send.targetSessionId || !registry.MatchesIpcScope(send.scope)))
    {
        return false;
    }
    if (send.tellAuthorization.has_value())
    {
        return registry.IsTellDeliveryAuthorized(send);
    }
    if (!send.selectedGroupAuthorization.has_value())
    {
        return true;
    }

    const WorldClientPacketSend::SelectedGroupAuthorization& authorization =
        *send.selectedGroupAuthorization;
    const WorldSession* session = registry.GetZoneSession(send.targetSessionId);
    if (session == nullptr || authorization.entryToken == 0 ||
        authorization.targetSessionId != send.targetSessionId ||
        authorization.targetChannel != send.targetChannel ||
        authorization.sessionGeneration != session->registrationGeneration)
    {
        return false;
    }

    if (authorization.kind ==
        WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell)
    {
        return send.targetChannel == WorldClientChannel::Zone &&
               authorization.linkshellSlot.has_value() &&
               authorization.linkshellSlot == registry.GetPlayerLinkshellSlot(send.targetSessionId, authorization.groupId) &&
               registry.IsPlayerLinkshellChatDeliveryAuthorized(
                   send.targetSessionId,
                   authorization.groupId,
                   authorization.entryToken,
                   authorization.membershipGeneration);
    }

    const std::optional<WorldPartySnapshot> party =
        registry.GetPartySnapshot(send.targetSessionId);
    return send.targetChannel == WorldClientChannel::Chat &&
           party.has_value() && party->groupId == authorization.groupId &&
           session->partyGroupId == authorization.groupId &&
           session->partyEntryToken.has_value() &&
           authorization.entryToken == *session->partyEntryToken &&
           authorization.membershipGeneration == session->partyMembershipGeneration;
}

void WorldClientSessionRegistry::BindIpcAssociation(const ZoneEndpoint& endpoint, const bahamut::ipc::PeerNonce& incarnation)
{
    const auto bind = [&](auto& associations)
    {
        const auto found = std::find_if(associations.begin(), associations.end(), [&](const auto& row)
                                        {
                                            return row.first == endpoint;
                                        });
        if (found == associations.end())
        {
            associations.emplace_back(endpoint, incarnation);
        }
        else
        {
            found->second = incarnation;
        }
    };
    bind(ipcAssociations_);
    for (auto& [id, session] : zoneSessions_)
    {
        bind(session.ipcAssociations);
    }
    // A retained End keeps its logical owner but must travel under the current association.
    // Envelopes still carrying the closed incarnation match no owner.
    const auto rebase = [&](WorldSession& session)
    {
        auto& scope = session.attachmentScope;
        if (session.currentRoute == endpoint && scope.kind == bahamut::ipc::MessageScope::Session &&
            bahamut::ipc::IsNonzeroNonce(scope.peerIncarnation))
        {
            scope.peerIncarnation = incarnation;
        }
    };
    for (auto& entry : retiringMapOwners_)
    {
        rebase(entry.second.session);
    }
    for (auto& owner : supersededMapOwners_)
    {
        rebase(owner.session);
    }
}

void WorldClientSessionRegistry::CloseIpcAssociation(const ZoneEndpoint& endpoint, const bahamut::ipc::PeerNonce& incarnation)
{
    const auto closeAssociations = [&](auto& associations)
    {
        std::erase_if(associations, [&](const auto& row)
                      {
                          return row.first == endpoint && row.second == incarnation;
                      });
    };
    closeAssociations(ipcAssociations_);
    for (auto& [id, session] : zoneSessions_)
    {
        closeAssociations(session.ipcAssociations);
    }
}

bahamut::ipc::IpcScope WorldClientSessionRegistry::CaptureIpcPeerScope(const ZoneEndpoint& endpoint) const
{
    for (const auto& [target, incarnation] : ipcAssociations_)
    {
        if (target == endpoint && bahamut::ipc::IsNonzeroNonce(incarnation))
        {
            return { bahamut::ipc::MessageScope::Peer, 0, 0, 0, incarnation };
        }
    }
    return {};
}

bahamut::ipc::IpcScope WorldClientSessionRegistry::CaptureIpcScope(std::uint32_t sessionId) const
{
    const auto* session = GetZoneSession(sessionId);
    return session ? session->attachmentScope : bahamut::ipc::IpcScope{};
}

bool WorldClientSessionRegistry::MatchesIpcScope(const bahamut::ipc::IpcScope& scope, bool allowRetiring) const
{
    return GetIpcSessionOwner(scope, allowRetiring) != nullptr;
}

const WorldSession* WorldClientSessionRegistry::GetIpcSessionOwner(const bahamut::ipc::IpcScope& scope, bool allowRetiring) const
{
    const auto matches = [&](const WorldSession* session)
    {
        return session && scope.kind == bahamut::ipc::MessageScope::Session &&
               bahamut::ipc::IsNonzeroNonce(scope.peerIncarnation) && scope.sessionId == session->sessionId &&
               scope.worldRegistrationGeneration == session->registrationGeneration && scope.attachmentGeneration != 0 &&
               scope == session->attachmentScope;
    };
    if (const auto* session = GetZoneSession(scope.sessionId); matches(session))
    {
        return session;
    }
    if (allowRetiring)
    {
        if (const auto* session = GetRetiringMapOwner(scope.sessionId); matches(session))
        {
            return session;
        }
        for (const auto& owner : supersededMapOwners_)
        {
            if (matches(&owner.session))
            {
                return &owner.session;
            }
        }
    }
    return nullptr;
}

WorldClientPacketSend WorldClientSessionRegistry::MakeClientPacketSend(std::uint32_t sessionId, protocol::SubPacket packet) const
{
    StampGameMessageTimestamp(packet);
    WorldClientPacketSend send{ sessionId, std::move(packet) };
    send.scope = CaptureIpcScope(sessionId);
    return send;
}

bool WorldClientSessionPlan::Succeeded() const
{
    return error == WorldClientSessionError::None;
}

bool WorldBackendSessionPlan::Succeeded() const
{
    return error == WorldBackendSessionError::None;
}

bool WorldLoginReplayPlan::Succeeded() const
{
    return error == WorldLoginReplayError::None;
}

WorldClientSessionRegistry::WorldClientSessionRegistry()
: WorldClientSessionRegistry([]
                             {
                                 return WorldPartyManager::Clock::now();
                             })
{
}

WorldClientSessionRegistry::WorldClientSessionRegistry(WorldPartyManager::Now now)
: groupIdAllocator_(std::make_shared<WorldGroupIdAllocator>())
, partyManager_(groupIdAllocator_, std::move(now))
, linkshellRelationManager_(kLinkshellInviteRelationKind, groupIdAllocator_)
, tradeRelationManager_(kTradeRelationKind, groupIdAllocator_)
{
}

WorldClientSessionRegistry::WorldClientSessionRegistry(WorldAdmissionConfig admissionConfig)
: WorldClientSessionRegistry()
{
    admissionConfig_ = admissionConfig;
}

WorldClientSessionRegistry::WorldClientSessionRegistry(
    WorldAdmissionConfig admissionConfig,
    WithLinkshellManager)
: WorldClientSessionRegistry(WithLinkshellManager{})
{
    admissionConfig_ = admissionConfig;
}

WorldClientSessionRegistry::WorldClientSessionRegistry(WithLinkshellManager)
: WorldClientSessionRegistry()
{
    linkshellManager_ = std::make_unique<WorldLinkshellManager>(groupIdAllocator_);
}

WorldClientSessionRegistry::WorldClientSessionRegistry(WithRetainerManager)
: WorldClientSessionRegistry()
{
    retainerGroupManager_ = std::make_unique<WorldRetainerGroupManager>(groupIdAllocator_);
}

WorldClientSessionRegistry::WorldClientSessionRegistry(WithLinkshellManager, WithRetainerManager)
: WorldClientSessionRegistry()
{
    linkshellManager_     = std::make_unique<WorldLinkshellManager>(groupIdAllocator_);
    retainerGroupManager_ = std::make_unique<WorldRetainerGroupManager>(groupIdAllocator_);
}

WorldClientSessionRegistry::WorldClientSessionRegistry(
    WorldAdmissionConfig admissionConfig,
    WithLinkshellManager,
    WithRetainerManager)
: WorldClientSessionRegistry(WithLinkshellManager{}, WithRetainerManager{})
{
    admissionConfig_ = admissionConfig;
}

bool WorldClientSessionRegistry::Contains(WorldClientChannel channel, std::uint32_t sessionId) const
{
    if (channel == WorldClientChannel::Zone)
    {
        return zoneSessions_.contains(sessionId);
    }

    return chatSessions_.contains(sessionId);
}

std::size_t WorldClientSessionRegistry::Count(WorldClientChannel channel) const
{
    if (channel == WorldClientChannel::Zone)
    {
        return zoneSessions_.size();
    }

    return chatSessions_.size();
}

const WorldSession* WorldClientSessionRegistry::GetZoneSession(std::uint32_t sessionId) const
{
    auto found = zoneSessions_.find(sessionId);
    if (found == zoneSessions_.end())
    {
        return nullptr;
    }

    return &found->second;
}

const WorldSession* WorldClientSessionRegistry::GetRetiringMapOwner(std::uint32_t sessionId) const
{
    const auto found = retiringMapOwners_.find(sessionId);
    return found == retiringMapOwners_.end() ? nullptr : &found->second.session;
}

bool WorldClientSessionRegistry::IsCurrentPeer(const WorldPeerChannel& identity) const
{
    if (IsWaitingForSave(identity))
    {
        return true;
    }
    if (identity.connectionGeneration == 0)
    {
        return !admissionConfig_.required &&
               (Contains(WorldClientChannel::Zone, identity.ownedSessionId) || Contains(WorldClientChannel::Chat, identity.ownedSessionId));
    }
    const auto& generations = identity.channel == WorldClientChannel::Zone ? zonePeerGenerations_ : chatSessions_;
    const auto  found       = generations.find(identity.ownedSessionId);
    return found != generations.end() && found->second == identity.connectionGeneration;
}

std::optional<BackendSend> WorldClientSessionRegistry::RetryRetiringMapOwner(
    std::uint32_t                         sessionId,
    std::chrono::steady_clock::time_point now)
{
    const auto found = retiringMapOwners_.find(sessionId);
    if (found == retiringMapOwners_.end())
    {
        return std::nullopt;
    }
    return BuildRetiringMapOwnerEnd(sessionId, found->second, now);
}

std::optional<BackendSend> WorldClientSessionRegistry::BuildRetiringMapOwnerEnd(
    std::uint32_t                         sessionId,
    RetiringMapOwner&                     owner,
    std::chrono::steady_clock::time_point now)
{
    if (now < owner.nextEndRetry)
    {
        return std::nullopt;
    }
    owner.nextEndRetry                       = now + kRetiringMapEndRetryInterval;
    const auto&              airshipTransfer = owner.session.pendingRoute.has_value()
                                                   ? owner.session.pendingAirshipTransfer
                                                   : owner.session.arrivingAirshipTransfer;
    const auto               requestId       = owner.session.pendingZoneRequest ? owner.session.pendingZoneRequest->requestId : owner.session.arrivingZoneRequest ? owner.session.arrivingZoneRequest->requestId
                                                                                                                                                                  : owner.session.currentZoneRequestId;
    bahamut::ipc::SessionEnd end{ sessionId, owner.destination, owner.session.registrationGeneration, airshipTransfer, requestId };
    end.admissionStatus = GrantFor(owner.session, *owner.session.currentRoute);
    if (owner.session.pendingRoute)
    {
        end.destinationAdmissionStatus = GrantFor(owner.session, *owner.session.pendingRoute);
    }
    return BackendSend{ *owner.session.currentRoute, std::move(end), owner.session.attachmentScope };
}

std::vector<BackendSend> WorldClientSessionRegistry::RetryRetiringMapOwners(
    const ZoneEndpoint&                   recoveredEndpoint,
    std::chrono::steady_clock::time_point now)
{
    std::vector<BackendSend> sends;
    for (const auto& [sessionId, owner] : retiringMapOwners_)
    {
        if (owner.session.currentRoute == recoveredEndpoint)
        {
            if (auto send = RetryRetiringMapOwner(sessionId, now); send.has_value())
            {
                sends.push_back(std::move(*send));
            }
        }
    }
    for (auto& owner : supersededMapOwners_)
    {
        if (owner.session.currentRoute == recoveredEndpoint)
        {
            if (auto send = BuildRetiringMapOwnerEnd(owner.session.sessionId, owner, now); send.has_value())
            {
                sends.push_back(std::move(*send));
            }
        }
    }
    return sends;
}

std::vector<ZoneEndpoint> WorldClientSessionRegistry::PeriodicRetryRoutes() const
{
    std::vector<ZoneEndpoint> routes;
    for (const auto& [sessionId, owner] : retiringMapOwners_)
    {
        static_cast<void>(sessionId);
        if (owner.periodicRetry && owner.session.currentRoute.has_value() &&
            std::find(routes.begin(), routes.end(), *owner.session.currentRoute) == routes.end())
        {
            routes.push_back(*owner.session.currentRoute);
        }
    }
    for (const auto& owner : supersededMapOwners_)
    {
        if (owner.session.currentRoute.has_value() &&
            std::find(routes.begin(), routes.end(), *owner.session.currentRoute) == routes.end())
        {
            routes.push_back(*owner.session.currentRoute);
        }
    }
    return routes;
}

std::vector<BackendSend> WorldClientSessionRegistry::RetryPeriodicRetiringMapOwners(
    const ZoneEndpoint&                   route,
    std::chrono::steady_clock::time_point now)
{
    std::vector<BackendSend> sends;
    for (const auto& [sessionId, owner] : retiringMapOwners_)
    {
        if (owner.periodicRetry && owner.session.currentRoute == route)
        {
            if (auto send = RetryRetiringMapOwner(sessionId, now); send.has_value())
            {
                sends.push_back(std::move(*send));
            }
        }
    }
    for (auto& owner : supersededMapOwners_)
    {
        if (owner.session.currentRoute == route)
        {
            if (auto send = BuildRetiringMapOwnerEnd(owner.session.sessionId, owner, now); send.has_value())
            {
                sends.push_back(std::move(*send));
            }
        }
    }
    return sends;
}

void WorldClientSessionRegistry::ReleaseStalledMapOwner(
    std::uint32_t                         sessionId,
    std::chrono::steady_clock::time_point now)
{
    const auto found = retiringMapOwners_.find(sessionId);
    if (found == retiringMapOwners_.end() || now < found->second.releaseAt)
    {
        return;
    }
    ShowWarningFmt(
        "session: released stalled character sessionId={} registrationGeneration={}; its End keeps retrying",
        sessionId,
        found->second.session.registrationGeneration);
    RetiringMapOwner owner = std::move(found->second);
    retiringMapOwners_.erase(found);
    owner.periodicRetry = true;
    owner.nextEndRetry  = now;
    supersededMapOwners_.push_back(std::move(owner));
}

std::size_t WorldClientSessionRegistry::SupersededMapOwnerCount(std::uint32_t sessionId) const
{
    return static_cast<std::size_t>(std::count_if(supersededMapOwners_.begin(), supersededMapOwners_.end(), [sessionId](const auto& owner)
                                                  {
                                                      return owner.session.sessionId == sessionId;
                                                  }));
}

void WorldClientSessionRegistry::NoteClientPacket(
    const WorldPeerChannel&               identity,
    std::chrono::steady_clock::time_point now)
{
    if (IsWaitingForSave(identity) || !IsCurrentPeer(identity))
    {
        return;
    }
    if (const auto session = zoneSessions_.find(identity.ownedSessionId); session != zoneSessions_.end())
    {
        session->second.lastClientPacket = now;
    }
}

void WorldClientSessionRegistry::RestoreZoneAuthorizationState(
    std::uint32_t                                           sessionId,
    const std::optional<std::uint32_t>&                     partyEntryToken,
    const std::unordered_map<std::uint64_t, std::uint32_t>& playerLinkshellEntryTokens,
    const std::unordered_map<std::uint64_t, std::uint64_t>& playerLinkshellMembershipGenerations,
    const std::vector<std::uint64_t>&                       playerLinkshellSlots,
    std::uint64_t                                           partyMembershipGeneration,
    std::uint64_t                                           partyGroupId)
{
    auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        return;
    }

    session->second.partyEntryToken                      = partyEntryToken;
    session->second.playerLinkshellEntryTokens           = playerLinkshellEntryTokens;
    session->second.playerLinkshellMembershipGenerations = playerLinkshellMembershipGenerations;
    session->second.playerLinkshellSlots                 = playerLinkshellSlots;
    session->second.partyMembershipGeneration            = partyMembershipGeneration;
    session->second.partyGroupId                         = partyGroupId;
}

std::optional<std::string> WorldClientSessionRegistry::GetSessionName(std::uint32_t sessionId) const
{
    return partyManager_.GetSessionName(sessionId);
}

bool WorldClientSessionRegistry::HasLinkshellManager() const noexcept
{
    return linkshellManager_ != nullptr;
}

bool WorldClientSessionRegistry::HasRetainerManager() const noexcept
{
    return retainerGroupManager_ != nullptr;
}

void WorldClientSessionRegistry::SetSessionName(std::uint32_t sessionId, std::string_view name)
{
    partyManager_.SetSessionName(sessionId, name);
    if (linkshellManager_ != nullptr)
    {
        linkshellManager_->SetCharacterName(sessionId, name);
    }
    if (retainerGroupManager_ != nullptr)
    {
        retainerGroupManager_->SetCharacterName(sessionId, name);
    }
}

WorldBackendSessionPlan WorldClientSessionRegistry::ApplyClientDisconnect(std::uint32_t sessionId)
{
    auto zoneFound = zoneSessions_.find(sessionId);
    if (zoneFound == zoneSessions_.end())
    {
        // A chat connection has no backend route to notify. Drop its
        // entry (if any is even present) and report nothing further.
        chatSessions_.erase(sessionId);
        chatCredentials_.erase(sessionId);
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }

    const auto          route                       = zoneFound->second.currentRoute;
    const auto          scope                       = zoneFound->second.attachmentScope;
    const std::uint64_t worldRegistrationGeneration = zoneFound->second.registrationGeneration;
    const bool          handoffPending              = zoneFound->second.pendingRoute.has_value();
    const auto          arrivingAirshipTransfer     = zoneFound->second.arrivingAirshipTransfer;
    const auto          arrivingRequestId           = zoneFound->second.arrivingZoneRequest ? zoneFound->second.arrivingZoneRequest->requestId : zoneFound->second.currentZoneRequestId;
    if (route.has_value())
    {
        const auto now        = std::chrono::steady_clock::now();
        const auto lastPacket = zoneFound->second.lastClientPacket == std::chrono::steady_clock::time_point{}
                                    ? now
                                    : zoneFound->second.lastClientPacket;
        retiringMapOwners_.insert_or_assign(
            sessionId,
            RetiringMapOwner{ zoneFound->second,
                              handoffPending ? zoneFound->second.pendingEndDestination : bahamut::ipc::ZoneTransferDestination{},
                              now + kRetiringMapEndRetryInterval,
                              false,
                              lastPacket + kStalledSessionRelease });
    }
    // A granted Map refuses an End without its grant, as the periodic retry carries.
    const auto              admissionStatus = route.has_value() ? GrantFor(zoneFound->second, *route) : bahamut::ipc::AdmissionStatus{};
    WorldBackendSessionPlan plan;
    plan.sessionId    = sessionId;
    plan.backendSends = GrantReleasesFor(zoneFound->second);
    // The retiring owner's End retries still carry the current Map's grant. That
    // hold lapses through the Map's idle report once the End settles.
    if (route.has_value())
    {
        std::erase_if(plan.backendSends, [&](const auto& send)
                      {
                          return send.target == *route;
                      });
    }
    EraseDepartingSession(plan, sessionId);

    if (route.has_value() && !handoffPending)
    {
        bahamut::ipc::SessionEnd end{ sessionId, {}, worldRegistrationGeneration, arrivingAirshipTransfer, arrivingRequestId };
        end.admissionStatus = admissionStatus;
        plan.action         = WorldBackendSessionAction::SendSessionEnd;
        plan.backendSend    = BackendSend{ *route, end, scope };
    }

    return plan;
}

std::function<bool(std::uint32_t)> WorldClientSessionRegistry::IsOnlinePredicate() const
{
    return [this](std::uint32_t actorId)
    {
        return zoneSessions_.contains(actorId);
    };
}

void WorldClientSessionRegistry::EraseDepartingSession(
    WorldBackendSessionPlan& plan,
    std::uint32_t            sessionId)
{
    std::vector<std::uint64_t> linkshellGroupIds;
    if (const auto session = zoneSessions_.find(sessionId); session != zoneSessions_.end())
    {
        for (const auto& entry : session->second.playerLinkshellEntryTokens)
        {
            linkshellGroupIds.push_back(entry.first);
        }
    }
    const std::vector<WorldPartyInviteRelation> partyInvites =
        partyManager_.GetInviteRelations(sessionId);

    if (std::optional<WorldGroupRelationSnapshot> relation =
            linkshellRelationManager_.Get(sessionId);
        relation.has_value())
    {
        static_cast<void>(linkshellRelationManager_.Delete(relation->groupId));
    }
    zoneSessions_.erase(sessionId);
    ReleaseDepartingTradeRelation(plan, sessionId);
    ForgetInitializedWorldGroups(sessionId);
    zonePeerGenerations_.erase(sessionId);
    chatSessions_.erase(sessionId);
    chatCredentials_.erase(sessionId);
    // A roster change missed while disconnected is picked up by the next login.
    if (retainerGroupManager_ != nullptr)
    {
        retainerGroupManager_->EvictRetainerGroup(sessionId);
    }
    const WorldPartyResult partyTransition = partyManager_.UnregisterSession(sessionId);
    // Departure must not fail on a packet build error, so later sends are
    // skipped rather than reported.
    for (const WorldPartyInviteRelation& partyInvite : partyInvites)
    {
        if (AppendPartyInviteRelationDelete(plan, partyInvite) != WorldBackendSessionError::None)
        {
            return;
        }
    }

    WorldBackendSessionPlan partyPlan = BuildPartyBackendPlan(sessionId, partyTransition);
    if (!partyPlan.Succeeded())
    {
        return;
    }
    for (WorldClientPacketSend& send : partyPlan.clientPacketSends)
    {
        plan.clientPacketSends.push_back(std::move(send));
    }
    for (BackendSend& send : partyPlan.backendSends)
    {
        plan.backendSends.push_back(std::move(send));
    }

    static_cast<void>(AppendLinkshellPresenceRefresh(plan, linkshellGroupIds));
}

WorldBackendSessionPlan WorldClientSessionRegistry::BuildWorldGroupWorkUpdatePlan(
    std::uint32_t                               sessionId,
    const protocol::map::GroupWorkUpdatePacket& packet) const
{
    auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        return MakeBackendError(WorldBackendSessionError::MissingSession, sessionId);
    }

    std::vector<protocol::map::GroupWorkValue> initWorkValues;
    bool                                       isWorldGroup = false;

    if (std::optional<WorldPartySnapshot> party =
            partyManager_.GetPartySnapshotByGroupId(packet.groupId);
        party.has_value())
    {
        initWorkValues.push_back(MakePartyOwnerWorkValue(party->leaderActorId));
        isWorldGroup = true;
    }

    // The client asks for the invite relation's /_init after the roster.

    if (!isWorldGroup)
    {
        if (std::optional<WorldPartyInviteRelation> relation =
                partyManager_.GetInviteRelationByGroupId(packet.groupId);
            relation.has_value())
        {
            initWorkValues.push_back(protocol::map::MakeGroupWorkUInt64(
                hash::MurmurHash2("work._globalTemp.host"),
                (static_cast<std::uint64_t>(relation->inviterActorId) << 32) | kGroupRelationHostLowBits));
            initWorkValues.push_back(protocol::map::MakeGroupWorkUInt32(
                hash::MurmurHash2("work._globalTemp.variableCommand"),
                kPartyInviteRelationCommand));
            isWorldGroup = true;
        }
    }

    if (!isWorldGroup && linkshellManager_ != nullptr)
    {
        std::optional<WorldLinkshellCache> cache =
            linkshellManager_->BuildLinkshellCache(
                sessionId,
                session->second.currentZoneId,
                packet.groupId,
                IsOnlinePredicate());
        if (cache.has_value())
        {
            initWorkValues = std::move(cache->initWorkValues);
            isWorldGroup   = true;
        }
    }

    if (!isWorldGroup)
    {
        if (std::optional<WorldGroupRelationSnapshot> relation =
                linkshellRelationManager_.GetById(packet.groupId);
            relation.has_value())
        {
            WorldGroupRelationMemberState hostState{
                relation->hostActorId,
                GetSessionName(relation->hostActorId).value_or(""),
                zoneSessions_.contains(relation->hostActorId)
            };
            WorldGroupRelationMemberState otherState{
                relation->otherActorId,
                GetSessionName(relation->otherActorId).value_or(""),
                zoneSessions_.contains(relation->otherActorId)
            };

            WorldGroupRelationCache cache =
                linkshellRelationManager_.BuildCache(
                    sessionId,
                    session->second.currentZoneId,
                    *relation,
                    hostState,
                    otherState);
            initWorkValues = std::move(cache.initWorkValues);
            isWorldGroup   = true;
        }
    }

    if (!isWorldGroup)
    {
        if (std::optional<WorldGroupRelationSnapshot> relation =
                tradeRelationManager_.GetById(packet.groupId);
            relation.has_value())
        {
            if (sessionId != relation->hostActorId && sessionId != relation->otherActorId)
            {
                WorldBackendSessionPlan plan;
                plan.action    = WorldBackendSessionAction::WorldGroupInitialized;
                plan.sessionId = sessionId;
                return plan;
            }
            WorldGroupRelationMemberState hostState{
                relation->hostActorId,
                GetSessionName(relation->hostActorId).value_or(""),
                zoneSessions_.contains(relation->hostActorId)
            };
            WorldGroupRelationMemberState otherState{
                relation->otherActorId,
                GetSessionName(relation->otherActorId).value_or(""),
                zoneSessions_.contains(relation->otherActorId)
            };

            WorldGroupRelationCache cache =
                tradeRelationManager_.BuildCache(
                    sessionId,
                    session->second.currentZoneId,
                    *relation,
                    hostState,
                    otherState);
            initWorkValues = std::move(cache.initWorkValues);
            isWorldGroup   = true;
        }
    }

    if (!isWorldGroup && retainerGroupManager_ != nullptr)
    {
        std::optional<WorldRetainerGroupCache> cache =
            retainerGroupManager_->BuildRetainerGroupCache(
                sessionId,
                session->second.currentZoneId,
                packet.groupId);
        if (cache.has_value())
        {
            initWorkValues = std::move(cache->initWorkValues);
            isWorldGroup   = true;
        }
    }

    if (!isWorldGroup)
    {
        return { WorldBackendSessionAction::None, WorldBackendSessionError::None, sessionId, std::nullopt };
    }

    std::optional<std::vector<protocol::SubPacket>> initPackets =
        protocol::map::BuildSynchGroupWorkValuesPackets(
            sessionId,
            packet.groupId,
            "/_init",
            initWorkValues);
    if (!initPackets.has_value())
    {
        return MakeBackendError(WorldBackendSessionError::InvalidPacket, sessionId);
    }

    WorldBackendSessionPlan plan;
    plan.action    = WorldBackendSessionAction::WorldGroupInitialized;
    plan.sessionId = sessionId;
    for (protocol::SubPacket& initPacket : *initPackets)
    {
        plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(initPacket)));
    }
    return plan;
}

} // namespace bahamut::world
