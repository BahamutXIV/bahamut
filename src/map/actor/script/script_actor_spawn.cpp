#include "script_actor_spawn.h"

#include "actor/actor_name.h"
#include "actor/actor_property.h"
#include "actor/actor_status_update.h"
#include "mob/hp_per_mille.h"
#include "mob/monster_speeds.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x00d8_set_actor_bg_properties.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/support/lua_params.h"
#include "script_actor_lookup.h"

#include <algorithm>
#include <array>
#include <iomanip>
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

inline constexpr std::string_view kNpcInitTarget = "/_init";
// Spawns are unclaimed; hateType 3 follows a claim's occupancy group, never a spawn.
inline constexpr std::uint8_t     kNpcHateTypeUnclaimed = 1;
inline constexpr std::string_view kBase62Digits =
    "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

// Retail repeats a non-player spawn position as a stationary 0x00CF right after
// 0x00CE: xivl-captures:sources/pcap-1.23b/objects/from_gridania_to_blackshroud.pcapng
inline constexpr std::uint16_t kSpawnMoveState = 0;

[[nodiscard]] std::string toBase62PairOrDecimal(std::uint32_t number)
{
    // Two base-62 digits stop at 3843; reserved bands above that use decimal names.
    if (number >= kContentActorNumberOffset ||
        (number >= kAllSaintsWakeActorNumberBase &&
         number < kAllSaintsWakeActorNumberBase +
                      kAllSaintsWakeCityActorNumberCount * kAllSaintsWakeCityCountLimit))
    {
        return std::to_string(number);
    }

    const std::size_t secondDigit =
        static_cast<std::size_t>(number / kBase62Digits.size());
    const std::size_t firstDigit =
        static_cast<std::size_t>(number % kBase62Digits.size());
    if (secondDigit >= kBase62Digits.size())
    {
        return {};
    }

    std::string value;
    value.push_back(kBase62Digits[secondDigit]);
    value.push_back(kBase62Digits[firstDigit]);
    return value;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue>
BuildNpcInitProperties(
    float         potencial,
    std::uint32_t propertyFlags,
    std::uint16_t hp,
    std::uint16_t hpMax,
    std::uint16_t mp,
    std::uint16_t mpMax,
    std::uint16_t level,
    std::uint8_t  hateType,
    std::uint16_t pushCommand,
    std::uint32_t pushCommandSub,
    std::uint8_t  pushCommandPriority)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.push_back(Float32Property("charaWork.battleSave.potencial", potencial));

    for (std::uint8_t index = 0; index < 32; ++index)
    {
        if ((propertyFlags & (1U << index)) != 0)
        {
            std::ostringstream propertyName;
            propertyName << "charaWork.property[" << static_cast<int>(index) << ']';
            values.push_back(ByteProperty(propertyName.str(), 1));
        }
    }

    values.push_back(UInt16Property("charaWork.parameterSave.hp[0]", hp));
    values.push_back(UInt16Property("charaWork.parameterSave.hpMax[0]", hpMax));
    values.push_back(UInt16Property("charaWork.parameterSave.mp", mp));
    values.push_back(UInt16Property("charaWork.parameterSave.mpMax", mpMax));
    values.push_back(UInt16Property("charaWork.parameterTemp.tp", 0));
    values.push_back(ByteProperty("charaWork.parameterSave.state_mainSkill[0]", 3));
    values.push_back(ByteProperty("charaWork.parameterSave.state_mainSkill[2]", 3));
    values.push_back(UInt16Property("charaWork.parameterSave.state_mainSkillLevel", level));
    values.push_back(ByteProperty("npcWork.hateType", hateType));
    if (pushCommand != 0)
    {
        values.push_back(UInt16Property("npcWork.pushCommand", pushCommand));
        if (pushCommandSub != 0)
        {
            values.push_back(UInt32Property("npcWork.pushCommandSub", pushCommandSub));
        }
        values.push_back(ByteProperty("npcWork.pushCommandPriority", pushCommandPriority));
    }
    return values;
}

[[nodiscard]] bool addActorEventConditionEntries(
    ScriptActorSpawnPlan&                      plan,
    std::uint32_t                              actorId,
    const std::optional<ActorEventConditions>& eventConditions)
{
    return !eventConditions.has_value() ||
           AddEventConditionSpawnEntries(
               plan,
               ScriptActorSpawnEntryKind::ActorEventConditionPacket,
               BuildActorEventConditionPacketPlan(actorId, *eventConditions));
}

[[nodiscard]] bool addActorEventStatusEntries(
    ScriptActorSpawnPlan&                      plan,
    std::uint32_t                              actorId,
    const std::optional<ActorEventConditions>& eventConditions)
{
    return !eventConditions.has_value() ||
           AddEventConditionSpawnEntries(
               plan,
               ScriptActorSpawnEntryKind::ActorEventStatusPacket,
               BuildActorEventStatusPacketPlan(actorId, *eventConditions));
}

[[nodiscard]] bool appendPlanEntries(
    ScriptActorSpawnPlan& plan,
    ScriptActorSpawnPlan& tail)
{
    if (!tail.Succeeded())
    {
        return FailSpawnPlan(plan);
    }

    plan.entries.insert(
        plan.entries.end(),
        std::make_move_iterator(tail.entries.begin()),
        std::make_move_iterator(tail.entries.end()));
    return true;
}

} // namespace

std::string BuildScriptActorName(
    std::string_view className,
    std::string_view zoneName,
    std::uint32_t    actorNumber,
    std::uint32_t    zoneId,
    bool             isPrivateArea,
    std::uint32_t    privateAreaLevel)
{
    std::string       abbreviatedClassName = AbbreviateActorClassName(className);
    const std::string abbreviatedZoneName  = AbbreviateActorZoneName(zoneName, isPrivateArea);
    if (abbreviatedZoneName.size() < 20)
    {
        const std::size_t classLimit = 20 - abbreviatedZoneName.size();
        if (abbreviatedClassName.size() > classLimit)
        {
            abbreviatedClassName.resize(classLimit);
        }
    }

    constexpr int      kScriptActorZoneHexWidth      = 3;
    constexpr int      kScriptActorAreaLevelHexWidth = 2;
    std::ostringstream stream;
    stream << abbreviatedClassName << '_' << abbreviatedZoneName << '_'
           << toBase62PairOrDecimal(actorNumber)
           << '@' << std::uppercase << std::hex << std::setw(kScriptActorZoneHexWidth)
           << std::setfill('0') << zoneId
           << std::setw(kScriptActorAreaLevelHexWidth) << std::setfill('0') << privateAreaLevel;
    return stream.str();
}

std::vector<std::uint8_t> BuildScriptActorInitParams(
    std::string_view              classPath,
    std::uint32_t                 actorClassId,
    std::span<const std::uint8_t> sourceReturnParams)
{
    std::vector<std::uint8_t> params;
    const std::string         clientClassPath = BuildScriptActorClientClassPath(classPath);
    AppendLuaString(params, clientClassPath);
    for (int index = 0; index < 5; ++index)
    {
        AppendLuaBoolean(params, false);
    }
    AppendLuaInt32(params, static_cast<std::int32_t>(actorClassId));
    params.insert(params.end(), sourceReturnParams.begin(), sourceReturnParams.end());
    AppendLuaEnd(params);
    return params;
}

ScriptActorSpawnPlan BuildScriptActorSpawnPlan(const ScriptActorSpawnDefinition& actor)
{
    ScriptActorSpawnPlan plan;

    protocol::map::ActorSubStat subStat;
    subStat.motionPack          = static_cast<std::uint16_t>(actor.animationId & 0xFFFF);
    subStat.mode                = actor.subStatMode;
    subStat.guard               = actor.subStatGuard;
    subStat.breakage            = actor.breakage;
    const std::string actorName = BuildScriptActorName(
        actor.className,
        actor.zoneName,
        actor.actorNumber,
        actor.zoneId,
        actor.isPrivateArea,
        actor.privateAreaLevel);
    const std::string_view customName =
        actor.customDisplayName.has_value() ? std::string_view(*actor.customDisplayName) : std::string_view{};
    const ActorGaitSpeeds    gaits = ResolveActorGaitSpeeds(actor.actorClassId, actor.movementSpeed);
    const PlayerSpeedProfile speed = ScalePlayerSpeedProfile(
        kDefaultPlayerSpeedProfile, gaits.run / protocol::map::kSetActorSpeedDefaultRun);
    const std::array<float, 4> bands = { speed.stop, gaits.walk, gaits.run, speed.active };
    // Slot count by class: xivl-decomp:docs/actor/retail-movement-attribution.md
    const std::string                  clientClassPath = BuildScriptActorClientClassPath(actor.classPath);
    const bool                         threeBands      = clientClassPath.starts_with("/chara/npc/monster/") ||
                                                         clientClassPath.starts_with("/chara/npc/object/") ||
                                                         clientClassPath.starts_with("/chara/npc/mapobj/");
    std::optional<protocol::SubPacket> speedPacket     = protocol::map::BuildSetActorSpeedBandsPacket(
        actor.actorId, std::span<const float>(bands).first(threeBands ? 3U : 4U));

    if (!AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::AddActorPacket,
            protocol::map::BuildAddActorPacket(actor.actorId, protocol::map::kAddActorSpawnValue)) ||
        !addActorEventConditionEntries(plan, actor.actorId, actor.eventConditions) || !AddSpawnPacketEntry(plan, ScriptActorSpawnEntryKind::SetActorSpeedPacket, std::move(speedPacket)) || !AddSpawnPacketEntry(plan, ScriptActorSpawnEntryKind::SetActorPositionPacket, protocol::map::BuildSetActorPositionPacket(actor.actorId, actor.actorId, static_cast<float>(actor.position.x), static_cast<float>(actor.position.y), static_cast<float>(actor.position.z), static_cast<float>(actor.position.rotation), protocol::map::kSetActorPositionSpawnTypeImmediate, false)) ||
        !AddSpawnPacketEntry(plan, ScriptActorSpawnEntryKind::MoveActorToPositionPacket, protocol::map::BuildMoveActorToPositionPacket(actor.actorId, static_cast<float>(actor.position.x), static_cast<float>(actor.position.y), static_cast<float>(actor.position.z), static_cast<float>(actor.position.rotation), kSpawnMoveState, 0, ResolveActorHoverHeight(actor.actorClassId, actor.actorId))))
    {
        return plan;
    }

    if (actor.mapObjectProperties.has_value())
    {
        if (!AddSpawnPacketEntry(
                plan,
                ScriptActorSpawnEntryKind::SetActorBGPropertiesPacket,
                protocol::map::BuildSetActorBGPropertiesPacket(
                    actor.actorId,
                    actor.mapObjectProperties->instance,
                    actor.mapObjectProperties->layout)))
        {
            return plan;
        }
    }
    else if (!AddSpawnPacketEntry(
                 plan,
                 ScriptActorSpawnEntryKind::AppearancePacket,
                 protocol::map::BuildSetActorAppearancePacket(
                     actor.actorId,
                     actor.appearance.modelId,
                     actor.appearance.appearanceIds)))
    {
        return plan;
    }

    if (!AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::SetDisplayNamePacket,
            protocol::map::BuildSetDisplayNamePacket(
                actor.actorId,
                actor.customDisplayName.has_value()
                    ? protocol::map::kSetDisplayNameCustomNameId
                    : actor.displayNameId,
                customName)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::SetActorStatePacket,
            protocol::map::BuildSetActorStatePacket(
                actor.actorId,
                actor.actorState,
                protocol::map::kSetActorSubStateNone)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::SetActorSubStatPacket,
            protocol::map::BuildSetActorSubStatPacket(actor.actorId, subStat)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::InitStatusPacket,
            BuildActorStatusSnapshotPacket(actor.actorId, actor.statusEffects)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::ActorIconPacket,
            protocol::map::BuildSetActorIconPacket(actor.actorId, actor.actorIcon)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::SetActorIsZoningPacket,
            protocol::map::BuildChangeShadowActorFlagPacket(actor.actorId, false)) ||
        !AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::ActorInstantiatePacket,
            protocol::map::BuildActorInstantiatePacket(
                actor.actorId,
                actorName,
                actor.className,
                actor.encodedInitParams)))
    {
        return plan;
    }

    return plan;
}

ScriptActorSpawnPlan BuildScriptActorInitPlan(const ScriptActorSpawnDefinition& actor)
{
    ScriptActorSpawnPlan                                    plan;
    const std::vector<protocol::map::SetActorPropertyValue> initProperties =
        BuildNpcInitProperties(
            actor.potencial,
            actor.propertyFlags,
            actor.hpPerMille ? HpPerMille(actor.hp, actor.hpMax) : actor.hp,
            actor.hpPerMille ? kHpPerMilleMax : actor.hpMax,
            actor.mp,
            actor.mpMax,
            actor.level,
            kNpcHateTypeUnclaimed,
            actor.pushCommand,
            actor.pushCommandSub,
            actor.pushCommandPriority);
    if (!AddSpawnPacketEntry(
            plan,
            ScriptActorSpawnEntryKind::SetActorPropertyInitPacket,
            protocol::map::BuildSetActorPropertyValuesPacket(
                actor.actorId,
                kNpcInitTarget,
                initProperties)))
    {
        return plan;
    }
    // The client treats a battle NPC with no property[0] as targetable and marks
    // it on the minimap, so an untargetable one gets an explicit 0 after its
    // /_init, as retail sends Ifrit's helpers (enter_ifrit.xiv seq 786).
    if (actor.battleKind != ScriptActorBattleKind::None && (actor.propertyFlags & 1U) == 0U)
    {
        const std::array<protocol::map::SetActorPropertyValue, 1> untargetable = {
            ByteProperty("charaWork.property[0]", 0),
        };
        if (!AddSpawnPacketEntry(
                plan,
                ScriptActorSpawnEntryKind::SetActorPropertyInitPacket,
                protocol::map::BuildSetActorPropertyValuesPacket(
                    actor.actorId,
                    "charaWork/property",
                    untargetable)))
        {
            return plan;
        }
    }
    if (!addActorEventStatusEntries(plan, actor.actorId, actor.eventConditions))
    {
        return plan;
    }

    return plan;
}

ScriptActorSpawnPlan BuildScriptActorSpawnAndInitPlan(
    const ScriptActorSpawnDefinition& actor)
{
    ScriptActorSpawnPlan plan = BuildScriptActorSpawnPlan(actor);
    if (!plan.Succeeded())
    {
        return plan;
    }

    ScriptActorSpawnPlan initPlan = BuildScriptActorInitPlan(actor);
    if (!appendPlanEntries(plan, initPlan))
    {
        return plan;
    }

    return plan;
}

} // namespace bahamut::map
