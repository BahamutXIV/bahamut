#include "map_session_container.h"
#include "session_lifecycle.h"

#include "parameter_data.h"
#include "protocol/game/c2s/0x0001_ping.h"
#include "protocol/game/c2s/0x0002_unknown_0x02.h"
#include "protocol/game/c2s/0x0006_login.h"
#include "protocol/game/c2s/0x012f_actor_work_update.h"
#include "protocol/game/c2s/0x0133_group_work_update.h"
#include "protocol/game/s2c/0x0001_pong.h"
#include "protocol/game/s2c/0x0002_unknown_0x02.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "session/session_handler_common.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map
{

using session_detail::makeInvalidPacketPlan;

MapSessionPlan MapSessionContainer::ApplyPartySync(const bahamut::ipc::PartySync& message)
{
    const auto    scope = CaptureMapSessionScope(*this, message.sessionId);
    MapPartyState party;
    party.groupId        = message.partyGroupId;
    party.ownerActorId   = message.ownerActorId;
    party.memberActorIds = message.memberActorIds;

    for (auto& entry : sessions_)
    {
        MapSession& session = entry.second;

        // World party ids are session ids; local content rosters must survive an unrelated sync.
        const bool isContentBoundary =
            session.currentParty.has_value() && session.currentParty->isLocalContentBoundary;

        const bool isSyncedMember = std::find(
                                        party.memberActorIds.begin(),
                                        party.memberActorIds.end(),
                                        session.sessionId) != party.memberActorIds.end();

        if (isSyncedMember)
        {
            if (!isContentBoundary)
            {
                session.currentParty = party;
            }
        }
        else if (session.currentParty.has_value() && session.currentParty->groupId == party.groupId)
        {
            session.currentParty.reset();
        }
    }

    MapSessionPlan plan;
    plan.action = MapSessionAction::PartySynced;
    plan.scope  = scope;
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyLogin(const protocol::SubPacket& subPacket)
{
    protocol::map::LanguageCodePacketParseResult parsed =
        protocol::map::ParseLanguageCodePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    found->second.languageCode = parsed.packet->languageCode;
    found->second.loginReady   = true;

    MapSessionPlan plan;
    plan.action       = MapSessionAction::LoginReady;
    plan.zoneId       = found->second.zoneId;
    plan.languageCode = parsed.packet->languageCode;

    plan.runtimeIntents = {
        MapRuntimeIntent::OnBeginLogin,
        MapRuntimeIntent::DoLoginZoneIn,
        MapRuntimeIntent::OnLogin
    };
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyPing(const protocol::SubPacket& subPacket)
{
    protocol::map::PingPacketParseResult parsed =
        protocol::map::ParsePingPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    std::optional<protocol::SubPacket> pong =
        protocol::map::BuildPongPacket(sessionId, parsed.packet->time);
    if (!pong.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    found->second.lastClientPingTime = parsed.packet->time;

    MapSessionPlan plan;
    plan.action = MapSessionAction::PingReceived;
    plan.zoneId = found->second.zoneId;
    plan.clientSends.push_back(std::move(*pong));
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyUnknown0x02(const protocol::SubPacket& subPacket)
{
    protocol::map::Unknown0x02ReceivePacketParseResult parsed =
        protocol::map::ParseUnknown0x02ReceivePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    std::optional<protocol::SubPacket> response =
        protocol::map::BuildUnknown0x02Packet(sessionId);
    if (!response.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    found->second.lastUnknown0x02Unknown = parsed.packet->unknown;

    MapSessionPlan plan;
    plan.action = MapSessionAction::Unknown0x02Received;
    plan.zoneId = found->second.zoneId;
    plan.clientSends.push_back(std::move(*response));
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyActorWorkUpdate(const protocol::SubPacket& subPacket)
{
    protocol::map::ActorWorkUpdatePacketParseResult parsed =
        protocol::map::ParseActorWorkUpdatePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.lastActorWorkUpdateActor      = parsed.packet->actorId;
    found->second.lastActorWorkUpdateName       = std::move(parsed.packet->paramName);
    found->second.lastActorWorkUpdateIsBitfield = parsed.packet->isBitfield;
    found->second.lastActorWorkUpdateBitFrom    = parsed.packet->bitFrom;
    found->second.lastActorWorkUpdateBitTo      = parsed.packet->bitTo;

    MapSessionPlan plan;
    plan.action = MapSessionAction::ActorWorkUpdated;
    plan.zoneId = found->second.zoneId;

    // A bitfield reply is only built for a path the client asked for; an
    // unrequested path stays a silent no-op.
    ParameterDataPlan dataPlan;
    if (found->second.lastActorWorkUpdateName == protocol::map::kCharaExperienceParameterName)
    {
        dataPlan = BuildCharaExperienceParameterData(
            *found->second.character,
            found->second.charaExperienceStep,
            found->second.charaExperiencePosition);

        if (!dataPlan.Succeeded())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }

        found->second.charaExperienceStep     = dataPlan.nextCharaExperienceStep;
        found->second.charaExperiencePosition = dataPlan.nextCharaExperiencePosition;
    }
    else if (found->second.lastActorWorkUpdateName == protocol::map::kCompletedQuestBitfieldTarget)
    {
        dataPlan = BuildCompletedQuestBitfieldData(
            *found->second.character,
            found->second.lastActorWorkUpdateBitFrom,
            found->second.lastActorWorkUpdateBitTo);

        if (!dataPlan.Succeeded())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }

        found->second.lastActorWorkUpdateBitFrom = dataPlan.bitfieldFrom;
        found->second.lastActorWorkUpdateBitTo   = dataPlan.bitfieldTo;
    }
    else if (found->second.lastActorWorkUpdateName == protocol::map::kAchievedAetheryteBitfieldTarget)
    {
        dataPlan = BuildAchievedAetheryteBitfieldData(
            *found->second.character,
            found->second.lastActorWorkUpdateBitFrom,
            found->second.lastActorWorkUpdateBitTo);

        if (!dataPlan.Succeeded())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }

        found->second.lastActorWorkUpdateBitFrom = dataPlan.bitfieldFrom;
        found->second.lastActorWorkUpdateBitTo   = dataPlan.bitfieldTo;
    }
    else
    {
        return plan;
    }

    plan.clientSends = std::move(dataPlan.clientSends);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyGroupWorkUpdate(const protocol::SubPacket& subPacket)
{
    protocol::map::GroupWorkUpdatePacketParseResult parsed =
        protocol::map::ParseGroupWorkUpdatePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.lastCreatedGroupId         = parsed.packet->groupId;
    found->second.lastCreatedGroupWorkString = std::move(parsed.packet->workString);

    MapSessionPlan plan;
    plan.action = MapSessionAction::GroupWorkUpdate;
    plan.zoneId = found->second.zoneId;
    plan.runtimeIntents.push_back(MapRuntimeIntent::SendGroupInit);
    return plan;
}

} // namespace bahamut::map
