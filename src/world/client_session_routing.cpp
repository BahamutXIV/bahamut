#include "client_session.h"
#include "client_session_internal.h"

#include <random>

#include "group/world_group_cache.h"
#include "log/log.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "route/character_zone.h"
#include "settings.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildWorldLoginMessagePackets(
    std::uint32_t sessionId)
{
    constexpr std::string_view       nameToken  = "{SERVER_NAME}";
    const std::string                serverName = settings::Get<std::string>("main.SERVER_NAME");
    std::vector<protocol::SubPacket> packets;
    std::istringstream               announcement(settings::Get<std::string>("main.SERVER_MESSAGE"));
    for (std::string line; std::getline(announcement, line);)
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }
        for (std::size_t position = 0; (position = line.find(nameToken, position)) != std::string::npos; position += serverName.size())
        {
            line.replace(position, nameToken.size(), serverName);
        }
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSendMessagePacket(
                sessionId,
                protocol::map::kMessageTypeGeneralInfo,
                "",
                line);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
    }

    return packets;
}

// Client packets bound for map remain opaque wire bytes. World only relays them.
[[nodiscard]] std::optional<bahamut::ipc::AnyMessage> MakeClientPacketRelay(
    std::uint32_t              sessionId,
    const protocol::SubPacket& packet)
{
    std::optional<std::vector<std::uint8_t>> stream = protocol::SerializeSubPacket(packet);
    if (!stream.has_value())
    {
        return std::nullopt;
    }

    return bahamut::ipc::AnyMessage{ bahamut::ipc::ClientPacketRelay{ sessionId, std::move(*stream) } };
}

} // namespace

std::vector<std::uint32_t> WorldClientSessionRegistry::SessionIdsRoutedTo(const ZoneEndpoint& endpoint) const
{
    std::vector<std::uint32_t> sessionIds;
    for (const auto& [sessionId, session] : zoneSessions_)
    {
        if (session.currentRoute.has_value() && *session.currentRoute == endpoint)
        {
            sessionIds.push_back(sessionId);
        }
    }
    for (const auto& [sessionId, owner] : retiringMapOwners_)
    {
        if (owner.session.currentRoute == endpoint)
        {
            sessionIds.push_back(sessionId);
        }
    }
    return sessionIds;
}

WorldLoginReplayPlan WorldClientSessionRegistry::BuildLoginReplayPlan(
    std::uint32_t              sessionId,
    const protocol::SubPacket& loginSubPacket)
{
    WorldLoginReplayPlan plan;
    plan.sessionId = sessionId;

    auto session = zoneSessions_.find(sessionId);
    if (session == zoneSessions_.end())
    {
        plan.error = WorldLoginReplayError::MissingSession;
        return plan;
    }

    if (!session->second.currentRoute.has_value())
    {
        plan.error = WorldLoginReplayError::MissingRoute;
        return plan;
    }

    if (admissionBarrierPredicate_ && session->second.initialLoginPending &&
        (session->second.freshAirshipReload || AdmissionStatusFor(sessionId, *session->second.currentRoute).mapRegistrationGeneration == 0))
    {
        if (!session->second.pendingLoginControl)
        {
            session->second.pendingLoginControl = loginSubPacket;
        }
        return plan;
    }

    std::optional<std::vector<protocol::SubPacket>> messagePackets =
        BuildWorldLoginMessagePackets(sessionId);
    if (!messagePackets.has_value())
    {
        plan.error = WorldLoginReplayError::InvalidPacket;
        return plan;
    }

    for (protocol::SubPacket& packet : *messagePackets)
    {
        plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(packet)));
    }

    const std::size_t                       partyInsertOffset = plan.clientPacketSends.size();
    const std::optional<WorldPartySnapshot> party             = partyManager_.GetPartySnapshot(sessionId);

    if (retainerGroupManager_ != nullptr)
    {
        WorldRetainerGroupLoadResult retainerGroup =
            retainerGroupManager_->LoadRetainerGroup(sessionId);
        if (!retainerGroup.Succeeded() || !retainerGroup.group.has_value())
        {
            plan.error = retainerGroup.error == WorldRetainerGroupError::InvalidCharacter
                             ? WorldLoginReplayError::InvalidPacket
                             : WorldLoginReplayError::RepositoryFailure;
            return plan;
        }

        std::optional<WorldRetainerGroupCache> cache =
            retainerGroupManager_->BuildRetainerGroupCache(
                sessionId,
                session->second.currentZoneId,
                retainerGroup.group->groupId);
        if (!cache.has_value())
        {
            plan.error = WorldLoginReplayError::InvalidPacket;
            return plan;
        }

        std::optional<std::vector<protocol::SubPacket>> roster =
            BuildWorldGroupRosterPackets(cache->roster);
        if (!roster.has_value())
        {
            plan.error = WorldLoginReplayError::InvalidPacket;
            return plan;
        }

        for (protocol::SubPacket& packet : *roster)
        {
            plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(packet)));
        }
    }

    std::unordered_map<std::uint64_t, std::uint32_t> stagedLinkshellEntryTokens;
    std::vector<std::uint64_t>                       stagedLinkshellSlots;
    std::uint16_t                                    activeCrestIcon = 0;
    if (linkshellManager_ != nullptr)
    {
        WorldLinkshellMembershipLoadResult memberships =
            linkshellManager_->LoadPlayerLinkshellMemberships(sessionId);
        if (!memberships.Succeeded())
        {
            plan.error = WorldLoginReplayError::RepositoryFailure;
            return plan;
        }

        const auto& slots = session->second.playerLinkshellSlots;
        std::stable_sort(memberships.linkshells.begin(), memberships.linkshells.end(), [&slots](const WorldLinkshellSnapshot& left, const WorldLinkshellSnapshot& right)
                         {
                             return std::find(slots.begin(), slots.end(), left.groupId) <
                                    std::find(slots.begin(), slots.end(), right.groupId);
                         });
        for (const WorldLinkshellSnapshot& linkshell : memberships.linkshells)
        {
            std::optional<WorldLinkshellCache> cache =
                linkshellManager_->BuildLinkshellCache(
                    sessionId,
                    session->second.currentZoneId,
                    linkshell.groupId,
                    IsOnlinePredicate());
            if (!cache.has_value())
            {
                plan.error = WorldLoginReplayError::InvalidPacket;
                return plan;
            }

            std::optional<std::vector<protocol::SubPacket>> roster =
                BuildWorldGroupRosterPackets(cache->roster);
            if (!roster.has_value())
            {
                plan.error = WorldLoginReplayError::InvalidPacket;
                return plan;
            }

            const std::optional<std::uint32_t> selectedEntryToken =
                protocol::map::ReadGroupHeaderSelectedEntryToken((*roster)[0]);
            if (!selectedEntryToken.has_value() || *selectedEntryToken == 0)
            {
                plan.error = WorldLoginReplayError::InvalidPacket;
                return plan;
            }

            stagedLinkshellEntryTokens[linkshell.groupId] = *selectedEntryToken;
            stagedLinkshellSlots.push_back(linkshell.groupId);

            for (protocol::SubPacket& packet : *roster)
            {
                plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(packet)));
            }
        }
        if (!session->second.activeLinkshellName.empty())
        {
            WorldLinkshellLoadResult active =
                linkshellManager_->LoadLinkshellByName(session->second.activeLinkshellName);
            if (active.Succeeded() && active.linkshell.has_value() && ContainsLinkshellMember(*active.linkshell, sessionId))
            {
                session->second.activeLinkshellGroupId = active.linkshell->groupId;
                activeCrestIcon                        = active.linkshell->crestIcon;
                session->second.activeLinkshellCrest   = activeCrestIcon;
            }
            else
            {
                WorldLinkshellActiveResult cleared =
                    linkshellManager_->SetActiveLinkshell(sessionId, "");
                if (!cleared.Succeeded())
                {
                    plan.error = WorldLoginReplayError::RepositoryFailure;
                    return plan;
                }

                session->second.activeLinkshellName.clear();
                session->second.activeLinkshellGroupId = 0;
                session->second.activeLinkshellCrest   = 0;
            }
        }
    }

    std::optional<protocol::SubPacket> active =
        BuildWorldActiveLinkshellCache(
            sessionId, session->second.activeLinkshellGroupId);
    if (!active.has_value())
    {
        plan.error = WorldLoginReplayError::InvalidPacket;
        return plan;
    }

    // Relay the client's login SubPacket opaquely through the map backend.
    std::optional<bahamut::ipc::AnyMessage> loginRelay = MakeClientPacketRelay(sessionId, loginSubPacket);
    if (!loginRelay.has_value())
    {
        plan.error = WorldLoginReplayError::InvalidPacket;
        return plan;
    }

    // Validate the rest of replay before changing any recipient's party tokens.
    if (party.has_value())
    {
        WorldPartyResult refresh;
        refresh.actorId = sessionId;
        refresh.dirtyParties.push_back(*party);
        WorldBackendSessionPlan partyPlan = BuildPartyBackendPlan(sessionId, refresh);
        if (!partyPlan.Succeeded())
        {
            plan.error = WorldLoginReplayError::InvalidPacket;
            return plan;
        }
        plan.clientPacketSends.insert(
            plan.clientPacketSends.begin() + static_cast<std::ptrdiff_t>(partyInsertOffset),
            std::make_move_iterator(partyPlan.clientPacketSends.begin()),
            std::make_move_iterator(partyPlan.clientPacketSends.end()));
        for (BackendSend& send : partyPlan.backendSends)
        {
            plan.backendSends.push_back(std::move(send));
        }
    }

    if (linkshellManager_ != nullptr)
    {
        WorldBackendSessionPlan presence;
        for (const std::uint64_t groupId : stagedLinkshellSlots)
        {
            if (session->second.playerLinkshellEntryTokens.contains(groupId))
            {
                continue;
            }
            const auto linkshell = linkshellManager_->GetLinkshellByGroupId(groupId);
            if (!linkshell.has_value())
            {
                continue;
            }
            for (const WorldLinkshellMember& member : linkshell->members)
            {
                auto peer = zoneSessions_.find(member.characterId);
                if (member.characterId == sessionId || peer == zoneSessions_.end() ||
                    !peer->second.playerLinkshellEntryTokens.contains(groupId))
                {
                    continue;
                }
                static_cast<void>(AppendLinkshellRosterRefresh(*this,
                                                               presence,
                                                               *linkshellManager_,
                                                               peer->second,
                                                               groupId,
                                                               IsOnlinePredicate(),
                                                               nextPlayerLinkshellMembershipGeneration_));
            }
        }
        plan.clientPacketSends.insert(
            plan.clientPacketSends.end(),
            std::make_move_iterator(presence.clientPacketSends.begin()),
            std::make_move_iterator(presence.clientPacketSends.end()));

        for (const std::uint64_t groupId : stagedLinkshellSlots)
        {
            RetainPlayerLinkshellEntryToken(
                session->second,
                groupId,
                stagedLinkshellEntryTokens.at(groupId),
                nextPlayerLinkshellMembershipGeneration_);
        }
        std::erase_if(
            session->second.playerLinkshellEntryTokens,
            [&stagedLinkshellEntryTokens](const auto& entry)
            {
                return !stagedLinkshellEntryTokens.contains(entry.first);
            });
        std::erase_if(
            session->second.playerLinkshellMembershipGenerations,
            [&stagedLinkshellEntryTokens](const auto& entry)
            {
                return !stagedLinkshellEntryTokens.contains(entry.first);
            });
    }

    session->second.playerLinkshellSlots = std::move(stagedLinkshellSlots);

    plan.clientPacketSends.push_back(MakeClientPacketSend(sessionId, std::move(*active)));
    plan.backendSends.push_back({ *session->second.currentRoute, std::move(*loginRelay), session->second.attachmentScope });
    // After the login relay, so the map has spawned the player it decorates.

    if (activeCrestIcon != 0)
    {
        plan.backendSends.push_back(
            { *session->second.currentRoute, bahamut::ipc::LinkshellPlate{ sessionId, activeCrestIcon }, session->second.attachmentScope });
    }
    return plan;
}

bahamut::ipc::AdmissionId WorldClientSessionRegistry::NewWorldIncarnation()
{
    std::random_device        random;
    bahamut::ipc::AdmissionId id;
    do
    {
        id = { (static_cast<std::uint64_t>(random()) << 32) | random(), (static_cast<std::uint64_t>(random()) << 32) | random() };
    } while (!id.Valid());
    return id;
}

std::vector<BackendSend> WorldClientSessionRegistry::ObserveMapIncarnation(const ZoneEndpoint& endpoint, const bahamut::ipc::AdmissionId& incarnation)
{
    std::vector<BackendSend> sends;
    if (!incarnation.Valid())
    {
        return sends;
    }
    const auto dropStale = [&](WorldSession& session)
    {
        return std::erase_if(session.mapGrants, [&](const auto& grant)
                             {
                                 return grant.endpoint == endpoint && grant.admissionStatus.incarnation != incarnation;
                             }) != 0;
    };
    for (auto& [sessionId, session] : zoneSessions_)
    {
        if (!dropStale(session) || session.currentRoute != endpoint || session.pendingRoute)
        {
            continue;
        }
        if (session.arrivingZoneRequest)
        {
            const auto& active = *session.arrivingZoneRequest;
            sends.push_back({ endpoint, bahamut::ipc::SessionBegin{ sessionId, session.freshAirshipReload && session.initialLoginPending, session.activeLinkshellCrest, session.registrationGeneration, active.airshipTransfer, active.requestId, {}, active.admissionStatus }, session.attachmentScope, session.freshAirshipReload });
        }
        else if (session.initialLoginPending && !session.pendingZoneRequest)
        {
            sends.push_back({ endpoint, bahamut::ipc::SessionBegin{ sessionId, true, 0, session.registrationGeneration }, session.attachmentScope });
        }
    }
    // A retiring owner drops only the grant its End retries present to the
    // restarted Map; a retained End elsewhere must keep its frozen destination.
    for (auto& [sessionId, owner] : retiringMapOwners_)
    {
        if (owner.session.currentRoute == endpoint)
        {
            static_cast<void>(dropStale(owner.session));
        }
    }
    for (auto& [sessionId, barrier] : admissionBarriers_)
    {
        const auto member = std::find_if(barrier.members.begin(), barrier.members.end(), [&](const auto& value)
                                         {
                                             return value.endpoint == endpoint;
                                         });
        if (member == barrier.members.end() || member->scope != CaptureIpcPeerScope(endpoint) || !member->incarnation.Valid() || member->incarnation == incarnation)
        {
            continue;
        }
        // The old boot's revocation and grant died with it. Every member
        // re-reports, as for a changed boot named in a challenge.
        for (auto& value : barrier.members)
        {
            value.accepted = false;
            value.ready    = false;
            value.grant    = {};
        }
        member->incarnation = {};
        member->challenge   = {};
        member->publishedRequests.clear();
        barrier.complete  = false;
        barrier.nextRetry = {};
    }
    return sends;
}

std::vector<BackendSend> WorldClientSessionRegistry::RetryInitialAirshipReload(const RouteTable& routeTable, std::uint64_t nowMillis)
{
    std::vector<BackendSend> sends;
    for (auto& [id, session] : zoneSessions_)
    {
        static_cast<void>(id);
        if (!session.freshAirshipReload || !session.initialLoginPending || !session.currentRoute ||
            (!session.pendingZoneRequest && !session.arrivingZoneRequest))
        {
            continue;
        }
        if (!session.initialReloadRetryAtMillis)
        {
            session.initialReloadRetryAtMillis = nowMillis + std::chrono::duration_cast<std::chrono::milliseconds>(kRetiringMapEndRetryInterval).count();
            continue;
        }
        if (nowMillis < session.initialReloadRetryAtMillis)
        {
            continue;
        }
        session.initialReloadRetryAtMillis = nowMillis + std::chrono::duration_cast<std::chrono::milliseconds>(kRetiringMapEndRetryInterval).count();
        const auto request                 = session.pendingZoneRequest ? *session.pendingZoneRequest : *session.arrivingZoneRequest;
        auto       replay                  = ApplyBackendWorldRequestZoneChange(request, routeTable);
        sends.insert(sends.end(), replay.backendSends.begin(), replay.backendSends.end());
    }
    return sends;
}

} // namespace bahamut::world
