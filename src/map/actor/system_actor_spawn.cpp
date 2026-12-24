#include "system_actor_spawn.h"

#include "actor_event_conditions.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/support/lua_params.h"

#include <array>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

using protocol::game::support::AppendLuaBoolean;
using protocol::game::support::AppendLuaByte;
using protocol::game::support::AppendLuaEnd;
using protocol::game::support::AppendLuaInt32;
using protocol::game::support::AppendLuaNil;
using protocol::game::support::AppendLuaString;

inline constexpr std::uint32_t kAreaMasterActorKind         = 4;
inline constexpr std::uint32_t kDirectorActorKind           = 6;
inline constexpr std::uint32_t kActorKindShift              = 28;
inline constexpr std::uint32_t kZoneActorShift              = 19;
inline constexpr std::uint32_t kDirectorReservedSystemSlots = 2;
inline constexpr std::uint32_t kDirectorIdMask              = 0x7FFFF;
inline constexpr std::uint32_t kDirectorZoneMask            = 0x1FF;

inline constexpr std::string_view kAreaMasterDisplayName = "_areaMaster";
inline constexpr std::string_view kDebugActorName        = "debug";
inline constexpr std::string_view kDebugClassName        = "Debug";
inline constexpr std::string_view kDebugScriptPath       = "/System/Debug.prog";
inline constexpr std::string_view kWorldMasterActorName  = "worldMaster";
inline constexpr std::string_view kWorldMasterClassName  = "WorldMaster";
inline constexpr std::string_view kWorldMasterScriptPath = "/World/WorldMaster_event";
inline constexpr std::uint32_t    kDebugInitValue        = 0xC51F;
// Retail area, director and world actors list one stopped slot.
inline constexpr std::array<float, 1> kSystemActorSpeeds = { 0.0F };

[[nodiscard]] std::vector<std::uint8_t> buildWorldMasterInitParams()
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, kWorldMasterScriptPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaNil(params);
    AppendLuaEnd(params);
    return params;
}

[[nodiscard]] std::vector<std::uint8_t> buildDebugInitParams()
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, kDebugScriptPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, true);
    AppendLuaInt32(params, static_cast<std::int32_t>(kDebugInitValue));
    AppendLuaBoolean(params, true);
    AppendLuaBoolean(params, true);
    AppendLuaEnd(params);
    return params;
}

[[nodiscard]] std::vector<std::uint8_t> buildAreaMasterInitParams(const ZoneDefinition& zone)
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, zone.classPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, true);
    AppendLuaString(params, zone.zoneName);
    AppendLuaString(params, "");
    AppendLuaInt32(params, -1);
    AppendLuaByte(params, zone.canRideChocobo ? 1 : 0);
    AppendLuaBoolean(params, zone.canStealth);
    AppendLuaBoolean(params, zone.isInn);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, true);
    AppendLuaBoolean(params, zone.isInstanceRaid);
    AppendLuaBoolean(params, false);
    AppendLuaEnd(params);
    return params;
}

[[nodiscard]] std::vector<std::uint8_t> buildPrivateAreaMasterInitParams(
    const ZoneDefinition&  zone,
    const ZonePrivateArea& privateArea)
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, privateArea.classPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, true);
    AppendLuaString(params, zone.zoneName);
    AppendLuaString(params, privateArea.privateAreaName);
    AppendLuaInt32(params, static_cast<std::int32_t>(privateArea.privateAreaType));
    AppendLuaByte(params, zone.canRideChocobo ? 1 : 0);
    AppendLuaBoolean(params, zone.canStealth);
    AppendLuaBoolean(params, zone.isInn);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaEnd(params);
    return params;
}

[[nodiscard]] bool addActorEventConditionEntries(
    SystemActorSpawnPlan&       plan,
    std::uint32_t               actorId,
    const ActorEventConditions* eventConditions)
{
    return eventConditions == nullptr ||
           AddEventConditionSpawnEntries(
               plan,
               SystemActorSpawnEntryKind::ActorEventConditionPacket,
               BuildActorEventConditionPacketPlan(actorId, *eventConditions));
}

[[nodiscard]] SystemActorSpawnPlan buildSystemActorSpawnPlanImpl(const SystemActorSpawnDefinition& actor)
{
    SystemActorSpawnPlan plan;
    if (!AddSpawnPacketEntry(
            plan,
            SystemActorSpawnEntryKind::AddActorPacket,
            protocol::map::BuildAddActorPacket(actor.actorId, 0)) ||
        !addActorEventConditionEntries(plan, actor.actorId, actor.eventConditions) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::SetActorSpeedPacket, protocol::map::BuildSetActorSpeedBandsPacket(actor.actorId, kSystemActorSpeeds)) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::SetActorPositionPacket, protocol::map::BuildSetActorPositionPacket(actor.actorId, actor.actorId, 0.0F, 0.0F, 0.0F, 0.0F, protocol::map::kSetActorPositionSpawnTypePlayerWake, false)) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::SetDisplayNamePacket, protocol::map::BuildSetDisplayNamePacket(actor.actorId, protocol::map::kSetDisplayNameCustomNameId, actor.displayName)) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::SetActorStatePacket, protocol::map::BuildSetActorStatePacket(actor.actorId, protocol::map::kSetActorStatePassive, protocol::map::kSetActorSubStateNone)) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::SetActorIsZoningPacket, protocol::map::BuildChangeShadowActorFlagPacket(actor.actorId, false)) || !AddSpawnPacketEntry(plan, SystemActorSpawnEntryKind::ActorInstantiatePacket, protocol::map::BuildActorInstantiatePacket(actor.actorId, actor.actorName, actor.className, actor.initParams)))
    {
        return plan;
    }

    return plan;
}

} // namespace

std::string BuildAreaMasterActorName(std::uint32_t zoneId)
{
    constexpr int      kAreaMasterActorNameHexWidth = 5;
    std::ostringstream stream;
    stream << "_areaMaster@" << std::uppercase << std::hex << std::setw(kAreaMasterActorNameHexWidth)
           << std::setfill('0') << (zoneId << 8);
    return stream.str();
}

std::string BuildClassNameFromPath(std::string_view classPath)
{
    const std::size_t separator = classPath.find_last_of('/');
    if (separator == std::string_view::npos)
    {
        return std::string(classPath);
    }

    return std::string(classPath.substr(separator + 1));
}

std::uint32_t MakeDirectorActorId(
    std::uint32_t zoneId,
    std::uint32_t directorId)
{
    return (kDirectorActorKind << kActorKindShift) | (zoneId << kZoneActorShift) | ((directorId + kDirectorReservedSystemSlots) & kDirectorIdMask);
}

std::uint32_t DirectorActorZoneId(std::uint32_t actorId)
{
    return (actorId >> kZoneActorShift) & kDirectorZoneMask;
}

std::uint32_t RezoneDirectorActorId(
    std::uint32_t actorId,
    std::uint32_t zoneId)
{
    if ((actorId >> kActorKindShift) != kDirectorActorKind)
    {
        return actorId;
    }

    return (actorId & ~(kDirectorZoneMask << kZoneActorShift)) | ((zoneId & kDirectorZoneMask) << kZoneActorShift);
}

std::uint32_t MakeAreaMasterActorId(std::uint32_t zoneId)
{
    // ZoneMaster sources use category 4, the territory field, and local slot 1.
    // Evidence: xivl-captures:studies/director-wire-identity/derived/zone-controller-identity.md:3-21
    return (kAreaMasterActorKind << kActorKindShift) | (zoneId << kZoneActorShift) | kAreaMasterActorNumber;
}

SystemActorSpawnPlan BuildSystemActorSpawnPlan(const SystemActorSpawnDefinition& actor)
{
    return buildSystemActorSpawnPlanImpl(actor);
}

SystemActorSpawnPlan BuildAreaMasterSpawnPlan(const ZoneDefinition& zone)
{
    const std::string               actorName  = BuildAreaMasterActorName(zone.id);
    const std::string               className  = BuildClassNameFromPath(zone.classPath);
    const std::vector<std::uint8_t> initParams = buildAreaMasterInitParams(zone);
    return buildSystemActorSpawnPlanImpl(
        { MakeAreaMasterActorId(zone.id),
          actorName,
          kAreaMasterDisplayName,
          className,
          std::span<const std::uint8_t>(initParams.data(), initParams.size()),
          nullptr });
}

SystemActorSpawnPlan BuildAreaMasterSpawnPlan(
    const ZoneDefinition&  zone,
    const ZonePrivateArea& privateArea)
{
    const std::string               actorName  = BuildAreaMasterActorName(zone.id);
    const std::string               className  = BuildClassNameFromPath(privateArea.classPath);
    const std::vector<std::uint8_t> initParams = buildPrivateAreaMasterInitParams(zone, privateArea);
    return buildSystemActorSpawnPlanImpl(
        { MakeAreaMasterActorId(zone.id),
          actorName,
          kAreaMasterDisplayName,
          className,
          std::span<const std::uint8_t>(initParams.data(), initParams.size()),
          nullptr });
}

SystemActorSpawnPlan BuildDebugActorSpawnPlan()
{
    const std::vector<std::uint8_t> initParams = buildDebugInitParams();
    return buildSystemActorSpawnPlanImpl(
        { kDebugActorId,
          kDebugActorName,
          kDebugActorName,
          kDebugClassName,
          std::span<const std::uint8_t>(initParams.data(), initParams.size()),
          nullptr });
}

SystemActorSpawnPlan BuildWorldMasterSpawnPlan()
{
    const std::vector<std::uint8_t> initParams = buildWorldMasterInitParams();
    return buildSystemActorSpawnPlanImpl(
        { kWorldMasterActorId,
          kWorldMasterActorName,
          kWorldMasterActorName,
          kWorldMasterClassName,
          std::span<const std::uint8_t>(initParams.data(), initParams.size()),
          nullptr });
}

} // namespace bahamut::map
