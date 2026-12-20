#include "script_actor_init_params.h"

#include "mob/mob_parts.h"
#include "protocol/game/support/lua_params.h"
#include "script_actor_lookup.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace bahamut::map
{
namespace
{

using protocol::game::support::AppendLuaBoolean;
using protocol::game::support::AppendLuaInt32;
using protocol::game::support::AppendLuaString;

// [RCAP] Retail field monsters carried aggro 2 for active species and 0 for
// passive ones; the client picks icon 517 when aggro is positive, else 518.
constexpr std::int32_t kBattleNpcAggroActive  = 2;
constexpr std::int32_t kBattleNpcAggroPassive = 0;

// Class 1500038 is the retained retail vector (town 2); every other warden keeps the
// authored band by class id.
// xivl-client-scripts:docs/skirmish-behest-client-contract.md, Warden initialization.
constexpr std::uint32_t kRetainedWardenClassId = 1500038;
constexpr std::int32_t  kRetainedWardenTown    = 2;

[[nodiscard]] std::int32_t requestWardenTown(std::uint32_t actorClassId)
{
    if (actorClassId == kRetainedWardenClassId)
    {
        return kRetainedWardenTown;
    }
    return actorClassId >= 1500034 ? 1 : actorClassId >= 1500023 ? 2
                                                                 : 0;
}

// Request wardens carry the two variadic counts, the unknown "TEST" slot and
// the child (speechType, townType) suffix.
[[nodiscard]] std::vector<std::uint8_t> buildRequestWardenInitReturnParams(std::uint32_t actorClassId)
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 1);
    AppendLuaString(params, "TEST");
    AppendLuaInt32(params, 3);
    AppendLuaInt32(params, requestWardenTown(actorClassId));
    return params;
}

// Classes whose retail spawns send `false,false,0,1,<marker>`: 1 with a motion
// pack, "TEST" without. Quest classes from 1700000 send a longer vector.
// xivl-captures:sources/pcap-1.23b/objects/from_gridania_to_blackshroud.pcapng
constexpr std::array<std::string_view, 19> kEventCommonTailClasses = {
    "PopulaceStandard",
    "PopulaceCampMaster",
    "PopulaceCampSubMaster",
    "PopulaceShopSalesman",
    "PopulaceGuildShop",
    "PopulaceItemRepairer",
    "PopulaceCutScenePlayer",
    "PopulaceCompanyWarp",
    "InstanceRaidGuide",
    "PopulaceLinkshellManager",
    "PopulacePassiveGLPublisher",
    "PopulaceGuildlevePublisher",
    "PopulaceFlyingShip",
    "PopulaceRetainerManager",
    "PopulaceChocoboLender",
    "PopulaceSpecialEventCryer",
    "PopulaceBlackMarketeer",
    "PopulaceCaravanManager",
    "PopulaceCaravanAdviser",
};
constexpr std::uint32_t kQuestActorClassIdBase = 1700000;

} // namespace

std::vector<std::uint8_t> BuildPopulaceStandardInitReturnParams()
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 0);
    return params;
}

std::vector<std::uint8_t> BuildDoorStandardInitReturnParams(
    std::uint32_t layoutId,
    std::uint32_t instanceId)
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, static_cast<std::int32_t>(layoutId));
    AppendLuaInt32(params, static_cast<std::int32_t>(instanceId));
    return params;
}

std::vector<std::uint8_t> BuildDoorServerInitReturnParams(
    std::uint32_t layoutId,
    std::uint32_t instanceId)
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, static_cast<std::int32_t>(layoutId));
    AppendLuaInt32(params, static_cast<std::int32_t>(instanceId));
    AppendLuaBoolean(params, true);
    return params;
}

std::vector<std::uint8_t> BuildBattleNpcInitReturnParams(
    std::uint8_t partsMask,
    bool         active)
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, true);
    AppendLuaBoolean(params, true);
    AppendLuaInt32(params, 10);
    AppendLuaInt32(params, active ? kBattleNpcAggroActive : kBattleNpcAggroPassive);
    AppendLuaInt32(params, 1);
    for (std::uint8_t part = 1; part <= kMobPartCount; ++part)
    {
        AppendLuaBoolean(params, MaskHasPart(partsMask, static_cast<MobPart>(part)));
    }
    AppendLuaInt32(params, 0);
    return params;
}

std::vector<std::uint8_t> BuildOpeningNpcInitReturnParams(bool activeTarget)
{
    return BuildBattleNpcInitReturnParams(activeTarget ? PartMaskBit(MobPart::Body) : 0U, false);
}

std::vector<std::uint8_t> DeriveActorInitReturnParams(
    std::string_view classPath,
    std::uint32_t    actorClassId)
{
    if (BuildScriptActorClassName(classPath) == "PopulaceRequestWarden")
    {
        return buildRequestWardenInitReturnParams(actorClassId);
    }
    return BuildPopulaceStandardInitReturnParams();
}

std::vector<std::uint8_t> DeriveStaticNpcInitReturnParams(
    std::string_view classPath,
    std::uint32_t    actorClassId,
    std::uint32_t    animationId)
{
    const std::string className = BuildScriptActorClassName(classPath);
    if (actorClassId >= kQuestActorClassIdBase ||
        std::find(kEventCommonTailClasses.begin(), kEventCommonTailClasses.end(), std::string_view(className)) == kEventCommonTailClasses.end())
    {
        return DeriveActorInitReturnParams(classPath, actorClassId);
    }

    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 1);
    if ((animationId & 0xFFFFU) != 0U)
    {
        AppendLuaInt32(params, 1);
    }
    else
    {
        AppendLuaString(params, "TEST");
    }
    return params;
}

} // namespace bahamut::map
