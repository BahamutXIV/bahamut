#include "map_runtime.h"

#include "battle/battle_entity.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_social.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/s2c/0x0188_create_named_group.h"
#include "protocol/game/s2c/0x0189_create_named_group_multiple.h"
#include "protocol/game/s2c/0x018b_set_group_layout_id.h"
#include "protocol/game/s2c/0x018d_party_map_marker_update.h"
#include "protocol/game/s2c/0x01c3_start_recruiting_response.h"
#include "protocol/game/s2c/0x01c4_end_recruitment.h"
#include "protocol/game/s2c/0x01c5_recruiter_state.h"
#include "protocol/game/s2c/0x01c8_current_recruitment_details.h"
#include "protocol/game/s2c/content_members.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AllocateFreshPartyGroupId;
using runtime_detail::AppendEventPacket;
using runtime_detail::AppendUniqueActorId;
using runtime_detail::CanProjectDirector;
using runtime_detail::ContentActorSpawnMetadata;
using runtime_detail::FindContentActorSpawnMetadata;
using runtime_detail::FindContentGroup;
using runtime_detail::HasMapServerOpcode;
using runtime_detail::kContentGroupDirectorProperty;
using runtime_detail::kContentGroupInitTarget;
using runtime_detail::kContentGroupPartyLockProperty;
using runtime_detail::ReadPayloadUInt32At;

namespace runtime_detail
{

[[nodiscard]] std::uint64_t AllocateFreshPartyGroupId(MapSession& session)
{
    const std::uint64_t ordinal = ++session.partyCompositionOrdinal;
    return protocol::game::support::kPlayerWorkGroupFlag | (ordinal << 32) | static_cast<std::uint64_t>(session.sessionId);
}

void ResetCurrentPartyToSoloSelf(MapSession& session)
{
    MapPartyState soloParty;
    soloParty.ownerActorId = session.character->id;
    soloParty.memberActorIds.push_back(session.character->id);
    soloParty.isLocalContentBoundary = false;
    soloParty.hasBeenProjected       = false;
    soloParty.groupId                = AllocateFreshPartyGroupId(session);
    session.currentParty             = std::move(soloParty);
}

} // namespace runtime_detail

namespace runtime_detail
{

[[nodiscard]] bool HasMapServerOpcode(
    const protocol::SubPacket& packet,
    protocol::MapServerOpcode  opcode)
{
    std::optional<std::uint16_t> gameOpcode = packet.GameOpcode();
    return gameOpcode.has_value() && *gameOpcode == static_cast<std::uint16_t>(opcode);
}

[[nodiscard]] std::optional<std::uint32_t> ReadPayloadUInt32At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset)
{
    if (payload.size() < offset + sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(payload[offset]) | (static_cast<std::uint32_t>(payload[offset + 1]) << 8) | (static_cast<std::uint32_t>(payload[offset + 2]) << 16) | (static_cast<std::uint32_t>(payload[offset + 3]) << 24);
}

} // namespace runtime_detail

namespace
{

inline constexpr std::string_view kLinkshellResultSignal   = "ls_result";
inline constexpr std::string_view kPartyGroupOwnerProperty = "partyGroupWork._globalTemp.owner";
inline constexpr std::uint64_t    kPartyGroupOwnerLowBits  = 0xB36F92ULL;
// Server calibration: charaWork defaults, not confirmed by retail
// evidence.
inline constexpr std::uint8_t     kLinkshellPlateGameParameter  = 1;
inline constexpr std::uint32_t    kLinkshellPlateDepictionJudge = 0xA0F50911U;
inline constexpr std::string_view kGameParameterTarget          = "charaWork/gameParameter";
inline constexpr std::string_view kLinkshellIconTarget          = "charaWork/linkshellIcon";

} // namespace

std::optional<std::vector<protocol::SubPacket>> BuildLinkshellPlatePackets(
    std::uint32_t playerActorId,
    std::uint16_t crestIcon)
{
    const std::array<protocol::map::SetActorPropertyValue, 1> gameParameter = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.gameParameter"), kLinkshellPlateGameParameter),
    };
    const std::array<protocol::map::SetActorPropertyValue, 2> linkshellIcon = {
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.eventTemp.linkshellIcon[0]"), crestIcon),
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2("charaWork.depictionJudge"), kLinkshellPlateDepictionJudge),
    };

    std::optional<protocol::SubPacket> gameParameterPacket =
        protocol::map::BuildSetActorPropertyValuesPacket(playerActorId, kGameParameterTarget, gameParameter);
    std::optional<protocol::SubPacket> linkshellIconPacket =
        protocol::map::BuildSetActorPropertyValuesPacket(playerActorId, kLinkshellIconTarget, linkshellIcon);
    if (!gameParameterPacket.has_value() || !linkshellIconPacket.has_value())
    {
        return std::nullopt;
    }

    std::vector<protocol::SubPacket> packets;
    packets.push_back(std::move(*gameParameterPacket));
    packets.push_back(std::move(*linkshellIconPacket));
    return packets;
}

MapRuntimeResult MapRuntimeSocial::ProcessLinkshellResult(const bahamut::ipc::LinkshellResult& message)
{
    MapSession* session = runtime_.sessions_.GetSession(message.sessionId);
    if (session == nullptr || !session->pendingLinkshellOperation.has_value())
    {
        return {};
    }
    const MapLinkshellOperation                 operation = *session->pendingLinkshellOperation;
    const std::optional<MapEventCoroutineWait>& ownerWait = session->backgroundCoroutineWait;
    if (operation.operationId != message.operationId ||
        operation.sessionGeneration != message.sessionGeneration ||
        session->registrationGeneration != operation.sessionGeneration ||
        !ownerWait.has_value() || ownerWait->eventOwner != operation.eventOwner ||
        ownerWait->eventType != operation.eventType || ownerWait->eventName != operation.eventName ||
        ownerWait->coroutineId != operation.coroutineId ||
        ownerWait->waitKind != MapCoroutineWaitKind::Signal ||
        (ownerWait->signalName != "ls_result" && ownerWait->alternateSignalName != "ls_result"))
    {
        return {};
    }
    session->pendingLinkshellOperation.reset();
    MapLuaRuntimeActionArgument resultCode;
    resultCode.type        = MapLuaRuntimeActionArgumentType::Number;
    resultCode.numberValue = static_cast<double>(message.result);

    const std::array<MapLuaRuntimeActionArgument, 1> resumeArguments = { std::move(resultCode) };
    return runtime_.ResumeLuaSignal(message.sessionId, kLinkshellResultSignal, resumeArguments);
}

// Retain the projected crest for later player initialization.
MapRuntimeResult MapRuntimeSocial::ProcessLinkshellPlate(const bahamut::ipc::LinkshellPlate& message)
{
    MapRuntimeResult result;
    result.scope        = CaptureMapSessionScope(runtime_.sessions_, message.sessionId);
    MapSession* session = runtime_.sessions_.GetSession(message.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return result;
    }

    if (!session->character.has_value())
    {
        return result;
    }

    session->character->activeLinkshellCrest                  = message.crestIcon;
    const CharacterCore&                            character = *session->character;
    std::optional<std::vector<protocol::SubPacket>> packets =
        BuildLinkshellPlatePackets(character.id, message.crestIcon);
    if (!packets.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return result;
    }

    runtime_.BroadcastToZone(
        character.EffectiveZoneId(),
        *packets,
        message.sessionId,
        character.position,
        runtime_.SessionBroadcastScope(*session));
    result.clientSends = std::move(*packets);
    return result;
}

EventRuntimeResult MapRuntimeSocial::SendGroupRoster(
    std::uint32_t                               sessionId,
    std::uint32_t                               actorId,
    std::uint32_t                               locationCode,
    std::uint64_t                               sequenceId,
    const protocol::map::GroupHeader&           group,
    std::span<const protocol::map::GroupMember> members,
    bool                                        useContentMemberRows)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> header =
        protocol::map::BuildGroupHeaderPacket(actorId, locationCode, sequenceId, group);
    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildGroupMembersBeginPacket(
            actorId,
            locationCode,
            sequenceId,
            group.groupId,
            group.memberCount);
    std::optional<protocol::SubPacket> end =
        protocol::map::BuildGroupMembersEndPacket(
            actorId,
            locationCode,
            sequenceId,
            group.groupId);

    if (!header.has_value() || !begin.has_value() || !end.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    std::vector<protocol::SubPacket> packets;
    packets.push_back(std::move(*header));
    packets.push_back(std::move(*begin));

    static_assert(
        protocol::map::kGroupMembersX08Capacity == protocol::map::kContentMembersX08Capacity && protocol::map::kGroupMembersX16Capacity == protocol::map::kContentMembersX16Capacity && protocol::map::kGroupMembersX32Capacity == protocol::map::kContentMembersX32Capacity && protocol::map::kGroupMembersX64Capacity == protocol::map::kContentMembersX64Capacity,
        "group and content member row capacities must match for the shared roster "
        "chunking to dispatch to the correct builder");

    std::size_t offset = 0;
    while (offset < members.size())
    {
        const std::size_t remaining = members.size() - offset;
        std::size_t       capacity  = protocol::map::kGroupMembersX08Capacity;
        if (remaining >= protocol::map::kGroupMembersX64Capacity)
        {
            capacity = protocol::map::kGroupMembersX64Capacity;
        }
        else if (remaining >= protocol::map::kGroupMembersX32Capacity)
        {
            capacity = protocol::map::kGroupMembersX32Capacity;
        }
        else if (remaining >= protocol::map::kGroupMembersX16Capacity)
        {
            capacity = protocol::map::kGroupMembersX16Capacity;
        }

        const std::size_t                           count = std::min(remaining, capacity);
        std::span<const protocol::map::GroupMember> chunk = members.subspan(offset, count);
        std::optional<protocol::SubPacket>          body;
        if (useContentMemberRows)
        {
            if (capacity == protocol::map::kContentMembersX64Capacity)
            {
                body = protocol::map::BuildContentMembersX64Packet(
                    actorId,
                    locationCode,
                    sequenceId,
                    chunk);
            }
            else if (capacity == protocol::map::kContentMembersX32Capacity)
            {
                body = protocol::map::BuildContentMembersX32Packet(
                    actorId,
                    locationCode,
                    sequenceId,
                    chunk);
            }
            else if (capacity == protocol::map::kContentMembersX16Capacity)
            {
                body = protocol::map::BuildContentMembersX16Packet(
                    actorId,
                    locationCode,
                    sequenceId,
                    chunk);
            }
            else
            {
                body = protocol::map::BuildContentMembersX08Packet(
                    actorId,
                    locationCode,
                    sequenceId,
                    chunk);
            }
        }
        else if (capacity == protocol::map::kGroupMembersX64Capacity)
        {
            body = protocol::map::BuildGroupMembersX64Packet(
                actorId,
                locationCode,
                sequenceId,
                chunk);
        }
        else if (capacity == protocol::map::kGroupMembersX32Capacity)
        {
            body = protocol::map::BuildGroupMembersX32Packet(
                actorId,
                locationCode,
                sequenceId,
                chunk);
        }
        else if (capacity == protocol::map::kGroupMembersX16Capacity)
        {
            body = protocol::map::BuildGroupMembersX16Packet(
                actorId,
                locationCode,
                sequenceId,
                chunk);
        }
        else
        {
            body = protocol::map::BuildGroupMembersX08Packet(
                actorId,
                locationCode,
                sequenceId,
                chunk);
        }

        if (!body.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }

        packets.push_back(std::move(*body));
        offset += count;
    }

    packets.push_back(std::move(*end));
    result.clientSends = std::move(packets);
    return result;
}

EventRuntimeResult MapRuntimeSocial::CreateNamedGroup(
    std::uint32_t                     sessionId,
    std::uint32_t                     actorId,
    const protocol::map::GroupHeader& group)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCreateNamedGroupPacket(actorId, group);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::CreateNamedGroups(
    std::uint32_t                               sessionId,
    std::uint32_t                               actorId,
    std::span<const protocol::map::GroupHeader> groups)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::vector<protocol::SubPacket> packets;
    std::size_t                      offset = 0;
    while (offset < groups.size())
    {
        const std::size_t count = std::min(
            groups.size() - offset,
            protocol::map::kCreateNamedGroupMultipleCapacity);
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildCreateNamedGroupMultiplePacket(
                actorId,
                groups.subspan(offset, count));
        if (!packet.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }

        packets.push_back(std::move(*packet));
        offset += count;
    }

    result.clientSends = std::move(packets);
    return result;
}

EventRuntimeResult MapRuntimeSocial::DeleteGroup(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint64_t groupId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildDeleteGroupPacket(actorId, groupId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::SynchGroupWorkValues(
    std::uint32_t                                  sessionId,
    std::uint32_t                                  actorId,
    std::uint64_t                                  groupId,
    std::string_view                               targetName,
    std::span<const protocol::map::GroupWorkValue> values,
    bool                                           isMore)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSynchGroupWorkValuesPacket(
            actorId,
            groupId,
            targetName,
            values,
            isMore);
    AppendEventPacket(result, std::move(packet));
    return result;
}

MapRuntimeResult MapRuntimeSocial::ProcessPartySync(const bahamut::ipc::PartySync& message)
{
    // Sessions the sync removes from this group reconcile as well.
    std::vector<std::uint32_t> affected;
    for (const auto id : runtime_.sessions_.SessionIds())
    {
        const auto* session = runtime_.sessions_.GetSession(id);
        const auto  held    = runtime_.worldPartySnapshots_.find(id);
        if (session && ((session->currentParty.has_value() && session->currentParty->groupId == message.partyGroupId) ||
                        (held != runtime_.worldPartySnapshots_.end() && held->second.party.groupId == message.partyGroupId)))
        {
            affected.push_back(id);
        }
    }
    const std::vector<std::uint32_t> trustsInParty = runtime_.TrustsInParty();
    MapSessionPlan                   plan          = runtime_.sessions_.ApplyPartySync(message);
    if (plan.Succeeded())
    {
        runtime_.ReconcilePartyLootMembership(message);
        // Record the consumed World snapshot, independent of presentation state.
        for (const auto id : runtime_.sessions_.SessionIds())
        {
            const auto* session = runtime_.sessions_.GetSession(id);
            if (!session || !session->character)
            {
                continue;
            }
            if (std::find(message.memberActorIds.begin(), message.memberActorIds.end(), session->ActorId()) == message.memberActorIds.end())
            {
                // World removed this session from the group, so its confirmed roster is void.
                if (const auto held = runtime_.worldPartySnapshots_.find(id);
                    held != runtime_.worldPartySnapshots_.end() && held->second.party.groupId == message.partyGroupId)
                {
                    runtime_.worldPartySnapshots_.erase(held);
                }
                continue;
            }
            if (!session->currentParty.has_value())
            {
                continue;
            }
            MapRuntime::WorldPartySnapshot snapshot;
            snapshot.mapGeneration            = session->registrationGeneration;
            snapshot.worldGeneration          = session->worldRegistrationGeneration;
            snapshot.party.groupId            = message.partyGroupId;
            snapshot.party.ownerActorId       = message.ownerActorId;
            snapshot.party.memberActorIds     = message.memberActorIds;
            runtime_.worldPartySnapshots_[id] = std::move(snapshot);
        }
        for (const auto id : runtime_.sessions_.SessionIds())
        {
            const auto* session = runtime_.sessions_.GetSession(id);
            if (session && session->character.has_value() &&
                (std::find(message.memberActorIds.begin(), message.memberActorIds.end(), id) != message.memberActorIds.end() ||
                 std::find(message.memberActorIds.begin(), message.memberActorIds.end(), session->ActorId()) !=
                     message.memberActorIds.end()) &&
                std::find(affected.begin(), affected.end(), id) == affected.end())
            {
                affected.push_back(id);
            }
        }
        for (const auto id : affected)
        {
            if (MapSession* session = runtime_.sessions_.GetSession(id))
            {
                runtime_.ReconcilePartyBonus(*session);
                runtime_.ReconcileConfirmationOffers(*session, CurrentMillisecondsUtc());
            }
        }
        for (const auto id : runtime_.sessions_.SessionIds())
        {
            auto* owner = runtime_.sessions_.GetSession(id);
            if (!owner)
            {
                continue;
            }
            for (auto& area : owner->contentAreas)
            {
                if (!area.isFinished && area.guildleveId != 0)
                {
                    runtime_.TickGuildleveParticipants(*owner, area, CurrentMillisecondsUtc());
                }
            }
        }
        runtime_.DespawnDetachedTrusts(trustsInParty);
        runtime_.ReleaseRetiredTrustIds(message);
        runtime_.PruneOrphanedPartyTargetMarks();
    }
    return runtime_.RunPacketResult(WrapSessionPlan(message.sessionId, std::move(plan)), message.sessionId);
}

EventRuntimeResult MapRuntimeSocial::SendCurrentContentGroup(
    std::uint32_t sessionId,
    std::uint32_t locationCode,
    std::uint64_t sequenceId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveSessionCharacter(runtime_.sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (session->currentContentGroupId == 0)
    {
        return result;
    }

    const MapContentGroupState* contentGroup = runtime_.ResolveSessionContentGroup(*session);
    if (contentGroup == nullptr)
    {
        return result;
    }

    protocol::map::GroupHeader group;
    group.groupId       = contentGroup->groupId;
    group.typeId        = protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B;
    group.localizedName = -1;
    group.memberCount   = static_cast<std::uint32_t>(contentGroup->memberActorIds.size());

    std::vector<protocol::map::GroupMember> members;
    members.reserve(contentGroup->memberActorIds.size());
    for (std::uint32_t memberActorId : contentGroup->memberActorIds)
    {
        protocol::map::GroupMember member;
        member.actorId = memberActorId;
        members.push_back(std::move(member));
    }

    const protocol::map::SetActorPropertyValue contentGroupProperty =
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2("charaWork.currentContentGroup"),
            protocol::game::support::GROUP_TYPE_CONTENT_GROUP_SIMPLE_CONTENT_GROUP_24B);
    std::optional<protocol::SubPacket> contentGroupPropertyPacket =
        protocol::map::BuildSetActorPropertyValuesPacket(
            session->character->id,
            "charaWork/currentContentGroup",
            std::span(&contentGroupProperty, 1));
    if (!contentGroupPropertyPacket.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    EventRuntimeResult rosterResult = SendGroupRoster(
        sessionId,
        sessionId,
        locationCode,
        sequenceId == 0 ? CurrentMillisecondsUtc() : sequenceId,
        group,
        members,
        true);
    if (!rosterResult.Succeeded())
    {
        return rosterResult;
    }

    result.clientSends.push_back(std::move(*contentGroupPropertyPacket));
    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(rosterResult.clientSends.begin()),
        std::make_move_iterator(rosterResult.clientSends.end()));
    return result;
}

bool MapRuntimeSocial::AppendPreWarpPartyAnnounce(
    std::vector<protocol::SubPacket>& out,
    MapSession&                       session,
    std::uint32_t                     locationCode)
{
    if (!session.currentParty.has_value() || session.currentParty->memberActorIds.size() <= 1)
    {
        return true;
    }

    protocol::map::GroupHeader              group;
    std::vector<protocol::map::GroupMember> members;
    if (!BuildCurrentPartyCache(session, session.sessionId, group, members))
    {
        return true;
    }

    EventRuntimeResult roster = SendGroupRoster(
        session.sessionId,
        session.sessionId,
        locationCode,
        CurrentMillisecondsUtc(),
        group,
        members);
    if (!roster.Succeeded())
    {
        return false;
    }

    out.insert(
        out.end(),
        std::make_move_iterator(roster.clientSends.begin()),
        std::make_move_iterator(roster.clientSends.end()));
    session.currentParty->hasBeenProjected = true;
    return true;
}

bool MapRuntimeSocial::AppendPreWarpContentGroupKickEvent(
    MapRuntimeResult&          result,
    MapSession&                session,
    const MapContentAreaState& contentArea,
    bool&                      appended)
{
    appended = false;
    if (result.clientSends.empty() || contentArea.directorActorId == 0)
    {
        return true;
    }

    // A kick delivered ahead of the group block corrupts the client's notice
    // record, so find the director's kick wherever it sits in the flush
    // instead of requiring it to be the last packet.
    std::size_t kickIndex = result.clientSends.size();
    for (std::size_t index = result.clientSends.size(); index-- > 0;)
    {
        if (!HasMapServerOpcode(result.clientSends[index], protocol::MapServerOpcode::KickEvent))
        {
            continue;
        }
        const std::optional<std::uint32_t> owner =
            ReadPayloadUInt32At(result.clientSends[index].payload, 0x04);
        if (owner.has_value() &&
            ResolveDirectorActorId(session, *owner) == contentArea.directorActorId)
        {
            kickIndex = index;
        }
        else
        {
            ShowInfoFmt(
                "content area: pre-warp kick owner mismatch sessionId={} contentAreaId={} kickOwner={:#010x} directorActorId={:#010x}",
                session.sessionId,
                contentArea.contentAreaId,
                owner.value_or(0),
                contentArea.directorActorId);
        }
        break;
    }
    if (kickIndex == result.clientSends.size())
    {
        ShowInfoFmt(
            "content area: pre-warp kick skipped sessionId={} contentAreaId={} reason=no-director-kick sends={}",
            session.sessionId,
            contentArea.contentAreaId,
            result.clientSends.size());
        return true;
    }
    const std::uint32_t ownerDirectorActorId = contentArea.directorActorId;

    const MapContentGroupState* contentGroup =
        FindContentGroup(session, session.currentContentGroupId);
    if (contentGroup == nullptr || contentGroup->directorActorId != ownerDirectorActorId)
    {
        ShowInfoFmt(
            "content area: pre-warp kick skipped sessionId={} contentAreaId={} reason=group-mismatch currentContentGroupId={:#x} groupDirector={:#010x}",
            session.sessionId,
            contentArea.contentAreaId,
            session.currentContentGroupId,
            contentGroup != nullptr ? contentGroup->directorActorId : 0);
        return true;
    }

    EventRuntimeResult groupResult =
        SendCurrentContentGroup(session.sessionId, contentArea.parentZoneId);
    if (!groupResult.Succeeded())
    {
        if (groupResult.error == EventRuntimeError::MissingSession)
        {
            result.error = MapRuntimeError::MissingSession;
        }
        else if (groupResult.error == EventRuntimeError::MissingCharacter)
        {
            result.error = MapRuntimeError::MissingCharacter;
        }
        else
        {
            result.error = MapRuntimeError::PacketBuildFailed;
        }

        return false;
    }

    if (groupResult.clientSends.empty())
    {
        ShowInfoFmt(
            "content area: pre-warp kick skipped sessionId={} contentAreaId={} reason=empty-group-send",
            session.sessionId,
            contentArea.contentAreaId);
        return true;
    }

    MapDirectorState* director = FindDirector(session, ownerDirectorActorId);
    if (director == nullptr || !CanProjectDirector(*director))
    {
        ShowInfoFmt(
            "content area: pre-warp kick skipped sessionId={} contentAreaId={} reason=director-unprojectable directorActorId={:#010x} found={}",
            session.sessionId,
            contentArea.contentAreaId,
            ownerDirectorActorId,
            director != nullptr);
        return true;
    }

    const std::size_t   clientSendInsertIndex = kickIndex;
    protocol::SubPacket kick                  = std::move(result.clientSends[kickIndex]);
    result.clientSends.erase(
        result.clientSends.begin() + static_cast<std::ptrdiff_t>(kickIndex));

    std::vector<protocol::SubPacket> preWarpPackets;
    if (!AppendPreWarpPartyAnnounce(preWarpPackets, session, contentArea.parentZoneId))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    preWarpPackets.insert(
        preWarpPackets.end(),
        std::make_move_iterator(groupResult.clientSends.begin()),
        std::make_move_iterator(groupResult.clientSends.end()));
    preWarpPackets.push_back(std::move(kick));
    runtime_.StampClientPacketTargets(preWarpPackets, session.sessionId);

    const std::size_t zoneInClientSendOffset = result.zoneInClientSends.size();
    const std::size_t zoneInClientSendCount  = preWarpPackets.size();
    result.zoneInClientSends.insert(
        result.zoneInClientSends.end(),
        std::make_move_iterator(preWarpPackets.begin()),
        std::make_move_iterator(preWarpPackets.end()));

    ZoneInClientSendSegment segment;
    segment.clientSendInsertIndex  = clientSendInsertIndex;
    segment.zoneInClientSendOffset = zoneInClientSendOffset;
    segment.zoneInClientSendCount  = zoneInClientSendCount;
    result.zoneInClientSendSegments.push_back(segment);

    appended = true;
    return true;
}

bool MapRuntimeSocial::BuildCurrentPartyCache(
    const MapSession&                              session,
    std::uint32_t                                  sessionId,
    protocol::map::GroupHeader&                    group,
    std::vector<protocol::map::GroupMember>&       members,
    std::vector<std::optional<CharacterPosition>>* memberPositions) const
{
    if (!session.currentParty.has_value())
    {
        return false;
    }

    members.clear();
    members.reserve(session.currentParty->memberActorIds.size());
    if (memberPositions != nullptr)
    {
        memberPositions->clear();
        memberPositions->reserve(session.currentParty->memberActorIds.size());
    }

    const ZoneDefinition* viewerZone   = runtime_.zoneRegistry_.GetZone(session.zoneId);
    const auto            inViewRegion = [this, &session, viewerZone](std::uint32_t zoneId)
    {
        if (zoneId == session.zoneId)
        {
            return true;
        }
        const ZoneDefinition* zone = runtime_.zoneRegistry_.GetZone(zoneId);
        return viewerZone != nullptr && zone != nullptr && zone->regionId == viewerZone->regionId;
    };

    auto appendLocalMember =
        [this, &members, memberPositions, &session, sessionId, &inViewRegion](std::uint32_t memberActorId) -> bool
    {
        const MapSession* memberSession = runtime_.sessions_.GetSession(memberActorId);
        if (memberSession != nullptr && memberSession->character.has_value())
        {
            protocol::map::GroupMember member;
            member.actorId = memberActorId;
            member.name    = memberSession->character->name;
            member.flag1   = memberActorId != sessionId;
            members.push_back(std::move(member));
            if (memberPositions != nullptr)
            {
                memberPositions->push_back(
                    inViewRegion(memberSession->zoneId)
                        ? std::optional(memberSession->character->position)
                        : std::nullopt);
            }
            return true;
        }

        for (const MapContentAreaState& contentArea : session.contentAreas)
        {
            for (const MapContentActorState& contentActor : contentArea.spawnedActors)
            {
                if (contentActor.actorId != memberActorId)
                {
                    continue;
                }

                protocol::map::GroupMember member;
                member.actorId = memberActorId;
                member.flag1   = memberActorId != sessionId;
                // The spawn-supplied name wins as it does on the nameplate;
                // displayNameId 2 is the client's "[en]" placeholder row.
                if (!contentActor.customDisplayName.empty())
                {
                    member.name = contentActor.customDisplayName;
                }
                else
                {
                    const ContentActorSpawnMetadata* metadata =
                        FindContentActorSpawnMetadata(contentArea, contentActor);
                    member.localizedName = static_cast<std::int32_t>(
                        metadata != nullptr
                            ? metadata->displayNameId
                            : protocol::map::kSetDisplayNameInvalidDisplayNameId);
                }
                members.push_back(std::move(member));
                if (memberPositions != nullptr)
                {
                    memberPositions->push_back(contentActor.position);
                }
                return true;
            }
        }
        return false;
    };

    bool allMembersResolved = appendLocalMember(sessionId);
    for (std::uint32_t memberActorId : session.currentParty->memberActorIds)
    {
        if (memberActorId != sessionId)
        {
            allMembersResolved = appendLocalMember(memberActorId) && allMembersResolved;
        }
    }

    if (!allMembersResolved)
    {
        return false;
    }

    bool hasOtherPartyMembers = false;
    for (std::uint32_t memberActorId : session.currentParty->memberActorIds)
    {
        if (memberActorId != sessionId)
        {
            hasOtherPartyMembers = true;
            break;
        }
    }

    group.groupId       = (hasOtherPartyMembers && session.currentParty->groupId != 0)
                              ? session.currentParty->groupId
                              : (protocol::game::support::kPlayerWorkGroupFlag | static_cast<std::uint64_t>(sessionId));
    group.typeId        = protocol::game::support::GROUP_TYPE_PARTY;
    group.localizedName = -1;

    group.memberCount = static_cast<std::uint32_t>(members.size());
    return true;
}

namespace runtime_detail
{

// CALIBRATION: retail captures show markers repeating mostly 5 to 30 seconds
// apart. The rule is not established.
inline constexpr std::uint64_t kPartyMapMarkerResendMillis = 10'000;

[[nodiscard]] std::optional<protocol::SubPacket> BuildPartyMapMarkers(
    std::uint32_t                                        sessionId,
    std::uint64_t                                        groupId,
    const std::vector<protocol::map::GroupMember>&       members,
    const std::vector<std::optional<CharacterPosition>>& memberPositions)
{
    std::vector<protocol::map::PartyMapMarker> markers;
    for (std::size_t index = 0; index < members.size(); ++index)
    {
        // An all-zero record keeps the slot. The client hides it.
        if (!memberPositions[index].has_value())
        {
            markers.emplace_back();
            continue;
        }
        const CharacterPosition& position = *memberPositions[index];
        markers.push_back(protocol::map::PartyMapMarker{
            members[index].actorId,
            0,
            static_cast<float>(position.x),
            static_cast<float>(position.y),
            static_cast<float>(position.z),
            members[index].actorId == sessionId
                ? static_cast<float>(position.rotation)
                : 0.0F });
    }
    return protocol::map::BuildPartyMapMarkerUpdatePacket(
        sessionId,
        groupId,
        protocol::game::support::GROUP_TYPE_PARTY,
        markers);
}

} // namespace runtime_detail

void MapRuntimeSocial::TickPartyMapMarkers(const std::uint64_t nowMillis)
{
    for (const std::uint32_t sessionId : runtime_.sessions_.SessionIds())
    {
        MapSession* session = runtime_.sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value() || !session->currentParty.has_value() ||
            session->isClientless || session->isLinkDead || !session->zoneInComplete || session->updatesLocked ||
            session->needsZoneIn || session->pendingZoneIn.has_value())
        {
            continue;
        }
        // The client learns a content roster only from this server's send.
        if (session->currentParty->isLocalContentBoundary && !session->currentParty->hasBeenProjected)
        {
            continue;
        }
        const std::vector<std::uint32_t>& roster = session->currentParty->memberActorIds;
        if (roster == session->partyMapMarkerMembers &&
            nowMillis < session->partyMapMarkerSentMillis + runtime_detail::kPartyMapMarkerResendMillis)
        {
            continue;
        }

        protocol::map::GroupHeader                    group;
        std::vector<protocol::map::GroupMember>       members;
        std::vector<std::optional<CharacterPosition>> memberPositions;
        if (!BuildCurrentPartyCache(*session, sessionId, group, members, &memberPositions))
        {
            continue;
        }
        std::optional<protocol::SubPacket> marker =
            runtime_detail::BuildPartyMapMarkers(sessionId, group.groupId, members, memberPositions);
        if (!marker.has_value())
        {
            continue;
        }
        session->partyMapMarkerMembers    = roster;
        session->partyMapMarkerSentMillis = nowMillis;
        std::vector<protocol::SubPacket> sends{ std::move(*marker) };
        runtime_.StampClientPacketTargets(sends, sessionId);
        runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
    }
}

EventRuntimeResult MapRuntimeSocial::SendCurrentParty(
    std::uint32_t sessionId,
    std::uint32_t locationCode,
    std::uint64_t sequenceId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveSessionCharacter(runtime_.sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    protocol::map::GroupHeader                    group;
    std::vector<protocol::map::GroupMember>       members;
    std::vector<std::optional<CharacterPosition>> memberPositions;
    if (!BuildCurrentPartyCache(*session, sessionId, group, members, &memberPositions))
    {
        return result;
    }

    EventRuntimeResult roster = SendGroupRoster(
        sessionId,
        sessionId,
        locationCode,
        sequenceId == 0 ? CurrentMillisecondsUtc() : sequenceId,
        group,
        members);
    if (!roster.Succeeded())
    {
        return roster;
    }

    std::optional<protocol::SubPacket> marker =
        runtime_detail::BuildPartyMapMarkers(sessionId, group.groupId, members, memberPositions);
    if (!AppendEventPacket(roster, std::move(marker)))
    {
        return roster;
    }

    for (const protocol::map::GroupMember& member : members)
    {
        const std::uint32_t layoutDisplayNameId =
            member.name.empty()
                ? static_cast<std::uint32_t>(member.localizedName)
                : protocol::game::support::kGroupLayoutPlayerDisplayNameId;
        std::optional<protocol::SubPacket> layout =
            protocol::map::BuildSetGroupLayoutIdPacket(
                sessionId,
                group.groupId,
                member.actorId,
                layoutDisplayNameId,
                0,
                1,
                member.name);
        if (!AppendEventPacket(roster, std::move(layout)))
        {
            return roster;
        }
    }

    // The party widget reads an NPC member's gauges only from the bound
    // actor, and binds it while the list is rebuilt; it refreshes them only
    // on a later stateAtQuicklyForAll, as retail sends after the lists.
    for (const protocol::map::GroupMember& member : members)
    {
        if (runtime_.mobs_.Get(member.actorId) != nullptr &&
            !runtime_.AppendActorStateAtQuicklyForAll(roster.clientSends, member.actorId))
        {
            roster.error = EventRuntimeError::PacketBuildFailed;
            return roster;
        }
    }

    session->currentParty->hasBeenProjected = true;
    return roster;
}

EventRuntimeResult MapRuntimeSocial::StartRecruitingResponse(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          success)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildStartRecruitingResponsePacket(actorId, success);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::EndRecruitment(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildEndRecruitmentPacket(actorId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::RecruiterState(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          isRecruiting,
    bool          isRecruiter,
    std::uint64_t recruitmentId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRecruiterStatePacket(
            actorId,
            isRecruiting,
            isRecruiter,
            recruitmentId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::CurrentRecruitmentDetails(
    std::uint32_t                                         sessionId,
    std::uint32_t                                         actorId,
    const protocol::map::CurrentRecruitmentDetailsPacket& details)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCurrentRecruitmentDetailsPacket(actorId, details);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::EmptyCurrentRecruitmentDetails(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildEmptyCurrentRecruitmentDetailsPacket(actorId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

bool MapRuntimeSocial::ApplyLuaCurrentPartyAddMember(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = runtime_.sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || action.actorId == 0 || action.memberActorId == 0 || action.actorId != session->character->id)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action CurrentPartyAddMember");
        return false;
    }

    bool compositionChanged = false;
    if (!session->currentParty.has_value())
    {
        MapPartyState party;
        party.ownerActorId           = action.actorId;
        party.isLocalContentBoundary = true;
        static_cast<void>(AppendUniqueActorId(party.memberActorIds, action.actorId));
        session->currentParty = std::move(party);
        compositionChanged    = true;
    }
    else
    {
        session->currentParty->isLocalContentBoundary = true;
        compositionChanged |=
            AppendUniqueActorId(session->currentParty->memberActorIds, action.actorId);
    }

    compositionChanged |=
        AppendUniqueActorId(session->currentParty->memberActorIds, action.memberActorId);

    if (compositionChanged)
    {
        if (session->currentParty->groupId == 0 || session->currentParty->hasBeenProjected)
        {
            session->currentParty->groupId = AllocateFreshPartyGroupId(*session);
        }
    }
    return true;
}

bool MapRuntimeSocial::ApplyGroupInitIntent(
    MapRuntimeResult& result,
    std::uint32_t     sessionId)
{
    MapSession* session = runtime_.sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const MapContentGroupState* contentGroup =
        FindContentGroup(*session, session->lastCreatedGroupId);
    // An admitted participant holds the roster of its owner's group, not a copy of it.
    if (contentGroup == nullptr && session->lastCreatedGroupId == session->currentContentGroupId)
    {
        contentGroup = runtime_.ResolveSessionContentGroup(*session);
    }
    if (contentGroup == nullptr)
    {
        // The client shows Invite only to the owner of its party, even a party of one, and
        // learns the owner from this /_init reply.
        protocol::map::GroupHeader              partyGroup;
        std::vector<protocol::map::GroupMember> partyMembers;
        if (BuildCurrentPartyCache(*session, sessionId, partyGroup, partyMembers) &&
            partyGroup.groupId == session->lastCreatedGroupId)
        {
            const std::uint32_t                              ownerActorId = session->currentParty->ownerActorId != 0
                                                                                ? session->currentParty->ownerActorId
                                                                                : sessionId;
            const std::vector<protocol::map::GroupWorkValue> ownerWork    = {
                protocol::map::MakeGroupWorkUInt64(
                    hash::MurmurHash2(kPartyGroupOwnerProperty),
                    (static_cast<std::uint64_t>(ownerActorId) << 32) | kPartyGroupOwnerLowBits)
            };
            std::optional<protocol::SubPacket> ownerInit =
                protocol::map::BuildSynchGroupWorkValuesPacket(
                    session->sessionId,
                    partyGroup.groupId,
                    kContentGroupInitTarget,
                    ownerWork);
            if (!ownerInit.has_value())
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }
            result.clientSends.push_back(std::move(*ownerInit));
            return true;
        }

        if (!runtime_.AppendMonsterGroupInit(*session, session->lastCreatedGroupId, result.clientSends))
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        return true;
    }

    if (!session->character.has_value())
    {
        result.error = MapRuntimeError::MissingCharacter;
        return false;
    }

    const std::uint64_t directorValue =
        static_cast<std::uint64_t>(contentGroup->directorActorId) << 32;
    std::vector<protocol::map::GroupWorkValue> workValues = {
        protocol::map::MakeGroupWorkUInt64(
            hash::MurmurHash2(kContentGroupDirectorProperty),
            directorValue)
    };
    // A levequest leaves the party free to change, and retail sent only its director.
    // xivl-captures:studies/group-combat-wire-contracts/derived/group-work.csv
    const bool levequest =
        (session->contentParticipation && session->contentParticipation->guildleveId != 0 &&
         session->contentParticipation->directorActorId == contentGroup->directorActorId) ||
        std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [contentGroup](const MapContentAreaState& area)
                    {
                        return area.guildleveId != 0 && area.directorActorId == contentGroup->directorActorId;
                    });
    if (!levequest)
    {
        workValues.push_back(protocol::map::MakeGroupWorkByte(hash::MurmurHash2(kContentGroupPartyLockProperty), 1));
    }
    std::optional<protocol::SubPacket> initWork =
        protocol::map::BuildSynchGroupWorkValuesPacket(
            session->sessionId,
            contentGroup->groupId,
            kContentGroupInitTarget,
            workValues);
    if (!initWork.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    result.clientSends.push_back(std::move(*initWork));

    // The zone-in burst's refresh lands while the client is still building
    // the ally actors, so the party widget never binds it. Retail re-sends
    // each NPC member's state after this /_init, once the members are bound.
    if (session->currentParty.has_value())
    {
        for (const std::uint32_t memberActorId : session->currentParty->memberActorIds)
        {
            if (runtime_.mobs_.Get(memberActorId) != nullptr &&
                !runtime_.AppendActorStateAtQuicklyForAll(result.clientSends, memberActorId))
            {
                result.error = MapRuntimeError::PacketBuildFailed;
                return false;
            }
        }
    }
    return true;
}

bool MapRuntimeSocial::ApplyLuaWorldManagerPartyChange(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    switch (action.partyRequest)
    {
        case MapLuaPartyRequest::JoinRecruitmentByName:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyInvite{ status.sessionId, bahamut::ipc::kPartyJoinRecruitmentCommand, action.partyTargetName, 0, IsRecruitmentContentRestricted(runtime_.sessions_, status.sessionId) });
            return true;
        case MapLuaPartyRequest::InviteByName:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyInvite{ status.sessionId, bahamut::ipc::kPartyInviteByNameCommand, action.partyTargetName, 0, IsRecruitmentContentRestricted(runtime_.sessions_, status.sessionId) });
            return true;
        case MapLuaPartyRequest::InviteByActorId:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyInvite{ status.sessionId, bahamut::ipc::kPartyInviteByActorIdCommand, "", action.memberActorId, IsRecruitmentContentRestricted(runtime_.sessions_, status.sessionId) });
            return true;
        case MapLuaPartyRequest::PromoteByName:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyModify{ status.sessionId, bahamut::ipc::kPartyPromoteByNameCommand, action.partyTargetName, 0 });
            return true;
        case MapLuaPartyRequest::PromoteByActorId:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyModify{ status.sessionId, bahamut::ipc::kPartyPromoteByActorIdCommand, "", action.memberActorId });
            return true;
        case MapLuaPartyRequest::OustByName:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyModify{ status.sessionId, bahamut::ipc::kPartyOustByNameCommand, action.partyTargetName, 0 });
            return true;
        case MapLuaPartyRequest::OustByActorId:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyModify{ status.sessionId, bahamut::ipc::kPartyOustByActorIdCommand, "", action.memberActorId });
            return true;
        case MapLuaPartyRequest::Leave:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyLeave{ status.sessionId, false });
            return true;
        case MapLuaPartyRequest::Disband:
            AppendMapBackendSend(result, CaptureMapActionScope(runtime_.sessions_, status.sessionId, status.sessionGeneration), bahamut::ipc::PartyLeave{ status.sessionId, true });
            return true;
        default:
            return true;
    }
}

} // namespace bahamut::map
