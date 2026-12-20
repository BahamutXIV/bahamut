#include "retainer_meeting.h"

#include "actor/actor_event_conditions.h"
#include "actor/actor_event_conditions_json.h"
#include "actor/actor_property.h"
#include "actor/appearance_packing.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/s2c/0x017d_group_members_begin.h"
#include "protocol/game/s2c/0x017e_group_members_end.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/game/support/lua_params.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

using protocol::game::support::AppendLuaBoolean;
using protocol::game::support::AppendLuaEnd;
using protocol::game::support::AppendLuaInt32;
using protocol::game::support::AppendLuaString;

[[nodiscard]] std::string toLowerAscii(std::string_view value)
{
    std::string lowered;
    lowered.reserve(value.size());
    for (char character : value)
    {
        lowered.push_back(
            static_cast<char>(
                std::tolower(static_cast<unsigned char>(character))));
    }

    return lowered;
}

[[nodiscard]] std::vector<std::uint8_t> buildRetainerScriptBindInitParams(
    std::string_view scriptPath,
    std::uint32_t    actorClassId)
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, scriptPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, static_cast<std::int32_t>(actorClassId));
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 0);
    AppendLuaEnd(params);
    return params;
}

[[nodiscard]] bool isEmptyEventConditions(std::string_view eventConditionsJson)
{
    std::string compact;
    compact.reserve(eventConditionsJson.size());
    for (char character : eventConditionsJson)
    {
        if (!std::isspace(static_cast<unsigned char>(character)))
        {
            compact.push_back(character);
        }
    }

    return compact.empty() || compact == "{}";
}

[[nodiscard]] std::string propertyIndexName(std::string_view prefix, std::size_t index)
{
    std::ostringstream name;
    name << prefix << '[' << index << ']';
    return name.str();
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
buildRetainerActorInitProperties(const RetainerMeetingRetainerState& retainer)
{
    constexpr std::size_t   kRetainerPropertyFlagBits = 32;
    constexpr std::uint16_t kRetainerInitialHp        = 80;
    constexpr std::uint8_t  kRetainerMainSkillId      = 3;

    std::vector<protocol::map::SetActorPropertyValue> values;
    values.push_back(Float32Property("charaWork.battleSave.potencial", 1.0F));

    for (std::size_t index = 0; index < kRetainerPropertyFlagBits; ++index)
    {
        if (((retainer.propertyFlags >> index) & 1U) != 0)
        {
            values.push_back(ByteProperty(
                propertyIndexName("charaWork.property", index),
                1));
        }
    }

    values.push_back(UInt16Property("charaWork.parameterSave.hp[0]", kRetainerInitialHp));
    values.push_back(UInt16Property("charaWork.parameterSave.hpMax[0]", kRetainerInitialHp));
    values.push_back(UInt16Property("charaWork.parameterSave.mp", 0));
    values.push_back(UInt16Property("charaWork.parameterSave.mpMax", 0));
    values.push_back(UInt16Property("charaWork.parameterTemp.tp", 0));
    values.push_back(ByteProperty("charaWork.parameterSave.state_mainSkill[0]", kRetainerMainSkillId));
    values.push_back(ByteProperty("charaWork.parameterSave.state_mainSkill[2]", kRetainerMainSkillId));
    values.push_back(UInt16Property("charaWork.parameterSave.state_mainSkillLevel", 1));
    values.push_back(ByteProperty("npcWork.hateType", 1));

    if (retainer.pushCommand != 0)
    {
        values.push_back(UInt16Property("npcWork.pushCommand", retainer.pushCommand));
        if (retainer.pushCommandSub != 0)
        {
            values.push_back(UInt32Property(
                "npcWork.pushCommandSub",
                retainer.pushCommandSub));
        }

        values.push_back(ByteProperty(
            "npcWork.pushCommandPriority",
            retainer.pushCommandPriority));
    }

    return values;
}

[[nodiscard]] bool pushPacket(
    std::vector<protocol::SubPacket>&  packets,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        return false;
    }

    packets.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] std::optional<std::array<std::uint32_t, protocol::map::kSetActorAppearanceIdCount>>
makeAppearanceIds(const db::ResultSet& rset)
{
    std::array<std::uint32_t, protocol::map::kSetActorAppearanceIdCount> appearanceIds = {};

    bool rowComplete = true;
    auto read        = [&](const char* column) -> std::uint32_t
    {
        if (rset.IsNull(column))
        {
            rowComplete = false;
            return 0;
        }

        return rset.Get<std::uint32_t>(column);
    };

    appearanceIds[0] = read("size");
    appearanceIds[1] = PackColorInfo(
        static_cast<std::uint16_t>(read("skin_color")),
        static_cast<std::uint16_t>(read("hair_color")),
        static_cast<std::uint16_t>(read("eye_color")));
    appearanceIds[2] = PackFaceInfo(
        static_cast<std::uint8_t>(read("characteristics")),
        static_cast<std::uint8_t>(read("characteristics_color")),
        static_cast<std::uint8_t>(read("face_type")),
        static_cast<std::uint8_t>(read("ears")),
        static_cast<std::uint8_t>(read("face_mouth")),
        static_cast<std::uint8_t>(read("face_features")),
        static_cast<std::uint8_t>(read("face_nose")),
        static_cast<std::uint8_t>(read("face_eye_shape")),
        static_cast<std::uint8_t>(read("face_iris_size")),
        static_cast<std::uint8_t>(read("face_eyebrows")));
    appearanceIds[3] = PackHighlightHair(
        static_cast<std::uint16_t>(read("hair_highlight_color")),
        static_cast<std::uint16_t>(read("hair_variation")),
        static_cast<std::uint16_t>(read("hair_style")));
    appearanceIds[4]  = read("voice");
    appearanceIds[5]  = read("main_hand");
    appearanceIds[6]  = read("off_hand");
    appearanceIds[7]  = read("sp_main_hand");
    appearanceIds[8]  = read("sp_off_hand");
    appearanceIds[9]  = read("throwing");
    appearanceIds[10] = read("pack");
    appearanceIds[11] = read("pouch");
    appearanceIds[12] = read("head");
    appearanceIds[13] = read("body");
    appearanceIds[14] = read("legs");
    appearanceIds[15] = read("hands");
    appearanceIds[16] = read("feet");
    appearanceIds[17] = read("waist");
    appearanceIds[18] = read("neck");
    appearanceIds[19] = read("left_ear");
    appearanceIds[20] = read("right_ear");
    appearanceIds[23] = read("right_finger");
    appearanceIds[24] = read("left_finger");
    appearanceIds[25] = read("left_index");
    appearanceIds[26] = read("right_index");

    if (!rowComplete)
    {
        return std::nullopt;
    }

    return appearanceIds;
}

[[nodiscard]] std::optional<PlayerRetainer> makePlayerRetainer(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("actor_class_id") || rset.IsNull("class_path") || rset.IsNull("display_name_id") || rset.IsNull("property_flags") || rset.IsNull("base"))
    {
        return std::nullopt;
    }

    const std::uint32_t actorClassId   = rset.Get<std::uint32_t>("actor_class_id");
    std::string         actorClassPath = rset.Get<std::string>("class_path");
    if (actorClassId == 0 || actorClassPath.empty() || actorClassPath.find('/') == std::string::npos)
    {
        return std::nullopt;
    }

    std::optional<std::array<std::uint32_t, protocol::map::kSetActorAppearanceIdCount>> appearanceIds =
        makeAppearanceIds(rset);
    if (!appearanceIds.has_value())
    {
        return std::nullopt;
    }

    PlayerRetainer retainer;
    retainer.id                  = rset.Get<std::uint32_t>("id");
    retainer.name                = rset.Get<std::string>("name");
    retainer.actorClassId        = actorClassId;
    retainer.actorClassPath      = std::move(actorClassPath);
    retainer.displayNameId       = rset.Get<std::uint32_t>("display_name_id");
    retainer.propertyFlags       = rset.Get<std::uint32_t>("property_flags");
    retainer.eventConditionsJson = rset.GetOrDefault<std::string>("event_conditions", std::string("{}"));
    retainer.pushCommand         = rset.Get<std::uint16_t>(7);
    retainer.pushCommandSub      = rset.Get<std::uint32_t>(8);
    retainer.pushCommandPriority = rset.Get<std::uint8_t>(9);
    retainer.modelId             = rset.Get<std::uint32_t>("base");
    retainer.appearanceIds       = *appearanceIds;
    return retainer;
}

[[nodiscard]] RetainerLoadResult makeInvalidRowResult(std::string_view message)
{
    return {
        RetainerRepositoryError::InvalidRow,
        { db::DbError::QueryFailed, std::string(message) },
        {}
    };
}

} // namespace

bool RetainerMeetingPlacementResult::Succeeded() const
{
    return error == RetainerMeetingPlacementError::None;
}

bool RetainerActorSpawnResult::Succeeded() const
{
    return error == RetainerActorSpawnError::None;
}

RetainerMeetingPlacementResult BuildRetainerMeetingPlacement(
    CharacterPosition playerPosition,
    CharacterPosition bellPosition)
{
    const double deltaX   = bellPosition.x - playerPosition.x;
    const double deltaZ   = bellPosition.z - playerPosition.z;
    const double distance = std::sqrt((deltaX * deltaX) + (deltaZ * deltaZ));
    if (distance == 0.0)
    {
        return { RetainerMeetingPlacementError::ZeroDistance, {} };
    }

    CharacterPosition retainerPosition;
    retainerPosition.x        = bellPosition.x + (deltaX / distance);
    retainerPosition.y        = playerPosition.y;
    retainerPosition.z        = bellPosition.z + (deltaZ / distance);
    retainerPosition.rotation = std::atan2(
        playerPosition.x - retainerPosition.x,
        playerPosition.z - retainerPosition.z);

    return { RetainerMeetingPlacementError::None, retainerPosition };
}

std::string BuildRetainerActorName(std::uint32_t actorId)
{
    constexpr int      kRetainerActorNameHexWidth = 7;
    std::ostringstream actorName;
    actorName << kRetainerActorNamePrefix
              << std::hex
              << std::nouppercase
              << std::setfill('0')
              << std::setw(kRetainerActorNameHexWidth)
              << actorId;
    return actorName.str();
}

std::optional<std::string> BuildNpcClassName(std::string_view actorClassPath)
{
    const std::size_t lastSlash = actorClassPath.find_last_of('/');
    if (lastSlash == std::string_view::npos || lastSlash + 1 >= actorClassPath.size())
    {
        return std::nullopt;
    }

    return std::string(actorClassPath.substr(lastSlash + 1));
}

std::optional<std::string> BuildNpcScriptPath(std::string_view actorClassPath)
{
    const std::size_t lastSlash = actorClassPath.find_last_of('/');
    if (lastSlash == std::string_view::npos || lastSlash + 1 >= actorClassPath.size())
    {
        return std::nullopt;
    }

    std::string scriptPath = toLowerAscii(actorClassPath.substr(0, lastSlash));
    scriptPath.push_back('/');
    scriptPath += actorClassPath.substr(lastSlash + 1);
    return scriptPath;
}

RetainerActorSpawnSourceContract BuildRetainerActorSpawnSourceContract()
{
    RetainerActorSpawnSourceContract contract;
    contract.packetOrder = {
        RetainerActorSpawnStepKind::AddActorPacket,
        RetainerActorSpawnStepKind::EventConditionPackets,
        RetainerActorSpawnStepKind::SetActorSpeedPacket,
        RetainerActorSpawnStepKind::SetActorPositionPacket,
        RetainerActorSpawnStepKind::SetActorAppearancePacket,
        RetainerActorSpawnStepKind::SetDisplayNamePacket,
        RetainerActorSpawnStepKind::SetActorStatePacket,
        RetainerActorSpawnStepKind::SetActorSubStatPacket,
        RetainerActorSpawnStepKind::SetActorStatusAllPacket,
        RetainerActorSpawnStepKind::SetActorIconPacket,
        RetainerActorSpawnStepKind::SetActorIsZoningPacket,
        RetainerActorSpawnStepKind::ActorInstantiatePacket,
        RetainerActorSpawnStepKind::SetActorPropertyInitPackets,
        RetainerActorSpawnStepKind::EventStatusPackets
    };
    contract.actorClassPathAvailable    = true;
    contract.appearanceAvailable        = true;
    contract.eventConditionsAvailable   = true;
    contract.propertyFlagsAvailable     = true;
    contract.npcInitPropertiesAvailable = true;
    return contract;
}

RetainerActorSpawnResult BuildRetainerActorSpawnPackets(
    const RetainerMeetingRetainerState& retainer,
    std::uint32_t                       timestamp)
{
    RetainerActorSpawnResult   result;
    std::optional<std::string> className  = BuildNpcClassName(retainer.actorClassPath);
    std::optional<std::string> scriptPath = BuildNpcScriptPath(retainer.actorClassPath);
    if (!className.has_value() || !scriptPath.has_value())
    {
        result.error = RetainerActorSpawnError::MissingActorClassPath;
        return result;
    }

    // The conditions go out as the normal NPC spawn sends them: definitions
    // after the add-actor packet, enabled statuses after the init properties.
    ActorEventConditionPacketPlan conditionPlan;
    ActorEventConditionPacketPlan statusPlan;
    if (!isEmptyEventConditions(retainer.eventConditionsJson))
    {
        const std::optional<ActorEventConditions> conditions = ParseActorEventConditions(retainer.eventConditionsJson);
        if (!conditions.has_value())
        {
            result.error = RetainerActorSpawnError::UnsupportedEventConditions;
            return result;
        }
        conditionPlan = BuildActorEventConditionPacketPlan(retainer.actorId, *conditions);
        statusPlan    = BuildActorEventStatusPacketPlan(retainer.actorId, *conditions);
        if (!conditionPlan.Succeeded() || !statusPlan.Succeeded())
        {
            result.error = RetainerActorSpawnError::PacketBuildFailed;
            return result;
        }
    }

    std::vector<protocol::SubPacket>                                        packets;
    const std::array<std::uint16_t, protocol::map::kSetActorStatusAllCount> statusIds     = {};
    const std::uint32_t                                                     displayNameId = retainer.customDisplayName.empty()
                                                                                                ? retainer.displayNameId
                                                                                                : protocol::map::kSetDisplayNameCustomNameId;
    const std::vector<std::uint8_t>                                         scriptBindParams =
        buildRetainerScriptBindInitParams(*scriptPath, retainer.actorClassId);
    const std::vector<protocol::map::SetActorPropertyValue> initProperties =
        buildRetainerActorInitProperties(retainer);

    if (!pushPacket(
            packets,
            protocol::map::BuildAddActorPacket(
                retainer.actorId,
                protocol::map::kAddActorSpawnValue,
                timestamp)) ||
        !pushPacket(packets, protocol::map::BuildSetActorSpeedPacket(retainer.actorId, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorPositionPacket(retainer.actorId, retainer.actorId, static_cast<float>(retainer.position.x), static_cast<float>(retainer.position.y), static_cast<float>(retainer.position.z), static_cast<float>(retainer.position.rotation), kRetainerActorSpawnType, false, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorAppearancePacket(retainer.actorId, retainer.modelId, retainer.appearanceIds, timestamp)) || !pushPacket(packets, protocol::map::BuildSetDisplayNamePacket(retainer.actorId, displayNameId, retainer.customDisplayName, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorStatePacket(retainer.actorId, protocol::map::kSetActorStatePassive, 0, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorSubStatPacket(retainer.actorId, {}, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorStatusAllPacket(retainer.actorId, statusIds, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorIconPacket(retainer.actorId, protocol::map::kSetActorIconNone, timestamp)) || !pushPacket(packets, protocol::map::BuildChangeShadowActorFlagPacket(retainer.actorId, false, timestamp)) || !pushPacket(packets, protocol::map::BuildActorInstantiatePacket(retainer.actorId, BuildRetainerActorName(retainer.actorId), *className, scriptBindParams, timestamp)) || !pushPacket(packets, protocol::map::BuildSetActorPropertyValuesPacket(retainer.actorId, kRetainerActorInitPropertyTarget, initProperties, false, false, timestamp)))
    {
        result.error = RetainerActorSpawnError::PacketBuildFailed;
        return result;
    }

    std::vector<protocol::SubPacket> conditionPackets;
    for (const ActorEventConditionEntry& entry : conditionPlan.entries)
    {
        if (!entry.packet.has_value())
        {
            result.error = RetainerActorSpawnError::PacketBuildFailed;
            return result;
        }
        conditionPackets.push_back(*entry.packet);
    }
    packets.insert(packets.begin() + 1, conditionPackets.begin(), conditionPackets.end());
    for (const ActorEventConditionEntry& entry : statusPlan.entries)
    {
        if (!entry.packet.has_value())
        {
            result.error = RetainerActorSpawnError::PacketBuildFailed;
            return result;
        }
        packets.push_back(*entry.packet);
    }

    result.packets = std::move(packets);
    return result;
}

RetainerMeetingCache BuildRetainerMeetingCache(
    std::uint32_t    playerActorId,
    std::string_view playerName,
    std::uint32_t    retainerActorId,
    std::string_view retainerName,
    std::uint32_t    locationCode,
    std::uint64_t    sequenceId)
{
    RetainerMeetingCache cache;
    cache.state.groupId         = kRetainerMeetingRelationGroupId;
    cache.state.locationCode    = locationCode;
    cache.state.sequenceId      = sequenceId;
    cache.state.playerActorId   = playerActorId;
    cache.state.retainerActorId = retainerActorId;
    cache.state.playerName      = std::string(playerName);
    cache.state.retainerName    = std::string(retainerName);

    cache.group.groupId       = kRetainerMeetingRelationGroupId;
    cache.group.typeId        = protocol::game::support::GROUP_TYPE_RETAINER_MEETING_RELATION;
    cache.group.localizedName = -1;
    cache.group.memberCount   = 2;

    cache.members.push_back(
        protocol::map::GroupMember{
            playerActorId,
            -1,
            kRetainerMeetingRelationMemberFlags,
            false,
            true,
            std::string(playerName) });
    cache.members.push_back(
        protocol::map::GroupMember{
            retainerActorId,
            -1,
            kRetainerMeetingRelationMemberFlags,
            false,
            true,
            std::string(retainerName) });

    return cache;
}

std::optional<std::vector<protocol::SubPacket>> BuildRetainerMeetingGroupPackets(
    const RetainerMeetingCache& cache,
    std::uint32_t               timestamp)
{
    std::optional<protocol::SubPacket> header =
        protocol::map::BuildGroupHeaderPacket(
            cache.state.playerActorId,
            cache.state.locationCode,
            cache.state.sequenceId,
            cache.group,
            timestamp);
    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildGroupMembersBeginPacket(
            cache.state.playerActorId,
            cache.state.locationCode,
            cache.state.sequenceId,
            cache.state.groupId,
            cache.group.memberCount,
            timestamp);
    std::optional<protocol::SubPacket> members =
        protocol::map::BuildGroupMembersX08Packet(
            cache.state.playerActorId,
            cache.state.locationCode,
            cache.state.sequenceId,
            cache.members,
            timestamp);
    std::optional<protocol::SubPacket> end =
        protocol::map::BuildGroupMembersEndPacket(
            cache.state.playerActorId,
            cache.state.locationCode,
            cache.state.sequenceId,
            cache.state.groupId,
            timestamp);

    if (!header.has_value() || !begin.has_value() || !members.has_value() || !end.has_value())
    {
        return std::nullopt;
    }

    std::vector<protocol::SubPacket> packets;
    packets.push_back(std::move(*header));
    packets.push_back(std::move(*begin));
    packets.push_back(std::move(*members));
    packets.push_back(std::move(*end));
    return packets;
}

std::optional<protocol::SubPacket> BuildRetainerMeetingInitWorkPacket(
    const RetainerMeetingCache& cache,
    std::uint32_t               timestamp)
{
    return protocol::map::BuildSynchGroupWorkValuesPacket(
        cache.state.playerActorId,
        cache.state.groupId,
        "/_init",
        std::span<const protocol::map::GroupWorkValue>(),
        false,
        timestamp);
}

std::optional<protocol::SubPacket> BuildRetainerMeetingDeletePacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId,
    std::uint32_t timestamp)
{
    return protocol::map::BuildDeleteGroupPacket(playerActorId, groupId, timestamp);
}

bool RetainerLoadResult::Succeeded() const
{
    return error == RetainerRepositoryError::None && dbStatus.Succeeded() && retainer.has_value();
}

RetainerLoadResult LoadPlayerRetainer(
    std::uint32_t characterId,
    std::uint32_t retainerIndex)
{
    if (retainerIndex == 0)
    {
        return makeInvalidRowResult("retainer index must be one-based");
    }

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetPlayerRetainerSql), characterId, retainerIndex - 1);
    if (rset == nullptr)
    {
        return { RetainerRepositoryError::QueryFailed, { db::DbError::QueryFailed, "retainer query failed" }, {} };
    }

    if (!rset->Next())
    {
        return { RetainerRepositoryError::NotFound, {}, {} };
    }

    std::optional<PlayerRetainer> retainer = makePlayerRetainer(*rset);
    if (!retainer.has_value())
    {
        return makeInvalidRowResult("retainer query returned an invalid row");
    }

    return { RetainerRepositoryError::None, {}, *retainer };
}

bool CharacterOwnsRetainer(
    std::uint32_t characterId,
    std::uint32_t retainerId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kCharacterOwnsRetainerSql), characterId, retainerId);
    return rset != nullptr && rset->Next();
}

} // namespace bahamut::map
