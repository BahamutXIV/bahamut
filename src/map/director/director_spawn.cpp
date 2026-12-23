#include "director_spawn.h"

#include "actor/actor_event_conditions.h"
#include "actor/actor_name.h"
#include "actor/system_actor_spawn.h"
#include "log/log.h"
#include "protocol/game/s2c/0x00ca_add_actor.h"
#include "protocol/game/s2c/0x00cc_actor_instantiate.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0136_set_event_status.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x017b_change_shadow_actor_flag.h"
#include "protocol/game/support/lua_params.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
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

inline constexpr std::string_view kDirectorClassPathPrefix     = "/Director/";
inline constexpr std::string_view kGuildleveDirectorPathPrefix = "/Director/Guildleve/";
inline constexpr std::string_view kBase62Digits =
    "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";

[[nodiscard]] std::string toBase62Pair(std::uint32_t number)
{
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

// The client looks a kicked event up among its owner's notice conditions and
// dereferences the entry unchecked, so every name the server kicks must be
// registered first. Instance raid directors carry two more (enter_ifrit.xiv).
[[nodiscard]] ActorEventConditions buildDirectorEventConditions(std::string_view classPath)
{
    ActorEventConditions conditions;
    conditions.noticeEventConditions.push_back({ 0x0E, 0x00, "noticeEvent" });
    conditions.noticeEventConditions.push_back({ 0x00, 0x01, "noticeRequest" });
    conditions.noticeEventConditions.push_back({ 0x00, 0x01, "reqForChild" });
    if (classPath.starts_with("/Director/InstanceRaid/"))
    {
        conditions.noticeEventConditions.push_back({ 0x00, 0x01, "raidNoticeEvent" });
        conditions.noticeEventConditions.push_back({ 0x0E, 0x00, "raidPlayerNoticeEvent" });
    }
    return conditions;
}

[[nodiscard]] bool addActorEventConditionEntries(
    DirectorSpawnPlan& plan,
    std::uint32_t      actorId,
    std::string_view   classPath)
{
    return AddEventConditionSpawnEntries(
        plan,
        DirectorSpawnEntryKind::ActorEventConditionPacket,
        BuildActorEventConditionPacketPlan(actorId, buildDirectorEventConditions(classPath)));
}

} // namespace

std::string BuildDirectorClassPath(std::string_view scriptPath)
{
    if (scriptPath.empty())
    {
        return {};
    }

    // The field Director's script is server-side only, and the client has no class of
    // that name. CALIBRATION: it binds QuestDirectorMan0g001, a content lifecycle class
    // the retail capture does not establish for this Director.
    if (scriptPath == "Guildleve/GuildleveContentArea")
    {
        scriptPath = "Quest/QuestDirectorMan0g001";
    }

    if (scriptPath.starts_with(kDirectorClassPathPrefix))
    {
        return std::string(scriptPath);
    }

    if (scriptPath.front() == '/')
    {
        std::string classPath(kDirectorClassPathPrefix);
        classPath.append(scriptPath.substr(1));
        return classPath;
    }

    std::string classPath(kDirectorClassPathPrefix);
    classPath.append(scriptPath);
    return classPath;
}

std::string BuildDirectorActorName(
    std::string_view className,
    std::string_view zoneName,
    std::uint32_t    directorId,
    std::uint32_t    zoneId,
    bool             isPrivateArea,
    std::uint32_t    privateAreaType)
{
    constexpr std::size_t kDirectorNameClassZoneBudget = 20;
    std::string           abbreviatedClassName         = AbbreviateActorClassName(className);
    const std::string     abbreviatedZoneName          = AbbreviateActorZoneName(zoneName, isPrivateArea);
    const std::size_t     remainingClassBudget =
        kDirectorNameClassZoneBudget - std::min(abbreviatedZoneName.size(), kDirectorNameClassZoneBudget);
    abbreviatedClassName.resize(
        std::min(abbreviatedClassName.size(), remainingClassBudget));

    const std::string directorNumber = toBase62Pair(directorId);
    if (directorNumber.empty())
    {
        return {};
    }

    auto appendFixedHex = [](std::string& value, std::uint32_t number, std::size_t width)
    {
        constexpr char kHexDigits[] = "0123456789ABCDEF";
        std::string    digits;
        do
        {
            digits.push_back(kHexDigits[number & 0x0F]);
            number >>= 4;
        } while (number != 0);

        while (digits.size() < width)
        {
            digits.push_back('0');
        }

        value.insert(value.end(), digits.rbegin(), digits.rend());
    };

    std::string actorName;
    actorName.reserve(
        abbreviatedClassName.size() + abbreviatedZoneName.size() + directorNumber.size() + 9);
    actorName += abbreviatedClassName;
    actorName.push_back('_');
    actorName += abbreviatedZoneName;
    actorName.push_back('_');
    actorName += directorNumber;
    actorName.push_back('@');
    appendFixedHex(actorName, zoneId, 3);
    appendFixedHex(actorName, privateAreaType, 2);
    return actorName;
}

std::span<const GuildleveAetheryteLocationRow> GuildleveAetheryteLocationTable()
{
    static constexpr GuildleveAetheryteLocationRow kRows[] = {
        { 1280000, 0 },
        { 1280001, 1 },
        { 1280002, 6 },
        { 1280003, 6 },
        { 1280004, 6 },
        { 1280005, 6 },
        { 1280006, 6 },
        { 1280007, 6 },
        { 1280008, 6 },
        { 1280009, 6 },
        { 1280010, 6 },
        { 1280011, 6 },
        { 1280012, 6 },
        { 1280013, 6 },
        { 1280014, 6 },
        { 1280015, 6 },
        { 1280016, 6 },
        { 1280017, 6 },
        { 1280018, 7 },
        { 1280019, 7 },
        { 1280020, 7 },
        { 1280021, 7 },
        { 1280022, 7 },
        { 1280023, 7 },
        { 1280031, 1 },
        { 1280032, 6 },
        { 1280033, 6 },
        { 1280034, 6 },
        { 1280035, 6 },
        { 1280036, 6 },
        { 1280037, 6 },
        { 1280038, 6 },
        { 1280039, 6 },
        { 1280040, 6 },
        { 1280041, 6 },
        { 1280042, 6 },
        { 1280043, 6 },
        { 1280044, 6 },
        { 1280045, 6 },
        { 1280046, 6 },
        { 1280047, 6 },
        { 1280048, 6 },
        { 1280049, 6 },
        { 1280050, 6 },
        { 1280051, 7 },
        { 1280052, 7 },
        { 1280053, 7 },
        { 1280054, 7 },
        { 1280055, 7 },
        { 1280056, 7 },
        { 1280057, 6 },
        { 1280058, 6 },
        { 1280059, 6 },
        { 1280061, 1 },
        { 1280062, 6 },
        { 1280063, 6 },
        { 1280064, 6 },
        { 1280065, 6 },
        { 1280066, 6 },
        { 1280067, 6 },
        { 1280068, 6 },
        { 1280069, 6 },
        { 1280070, 6 },
        { 1280071, 6 },
        { 1280072, 6 },
        { 1280073, 6 },
        { 1280074, 6 },
        { 1280075, 6 },
        { 1280076, 6 },
        { 1280077, 6 },
        { 1280078, 6 },
        { 1280079, 6 },
        { 1280080, 6 },
        { 1280081, 6 },
        { 1280082, 7 },
        { 1280083, 7 },
        { 1280084, 7 },
        { 1280085, 7 },
        { 1280086, 7 },
        { 1280087, 7 },
        { 1280088, 6 },
        { 1280089, 6 },
        { 1280091, 1 },
        { 1280092, 6 },
        { 1280093, 6 },
        { 1280094, 6 },
        { 1280095, 6 },
        { 1280096, 6 },
        { 1280097, 6 },
        { 1280098, 6 },
        { 1280099, 6 },
        { 1280100, 6 },
        { 1280101, 6 },
        { 1280102, 6 },
        { 1280103, 6 },
        { 1280104, 6 },
        { 1280105, 6 },
        { 1280106, 6 },
        { 1280107, 6 },
        { 1280108, 6 },
        { 1280109, 6 },
        { 1280110, 6 },
        { 1280111, 7 },
        { 1280112, 7 },
        { 1280113, 7 },
        { 1280114, 7 },
        { 1280115, 7 },
        { 1280116, 7 },
        { 1280117, 6 },
        { 1280118, 6 },
        { 1280119, 6 },
        { 1280121, 6 },
        { 1280122, 6 },
        { 1280123, 6 },
        { 1280124, 6 },
        { 1280125, 6 },
        { 1280126, 6 },
        { 1280127, 6 },
    };
    return kRows;
}

std::optional<std::int32_t> GuildleveAetheryteLocation(std::uint32_t aetheryteActorClassId)
{
    for (const GuildleveAetheryteLocationRow& row : GuildleveAetheryteLocationTable())
    {
        if (row.aetheryteActorClassId == aetheryteActorClassId)
        {
            return row.location;
        }
    }
    return std::nullopt;
}

std::vector<std::uint8_t> BuildDirectorScriptBindInitParams(
    std::string_view                 classPath,
    const DirectorGuildleveInitArgs* guildleve,
    std::span<const std::uint8_t>    caravanInitParams)
{
    std::vector<std::uint8_t> params;
    AppendLuaString(params, classPath);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    if (guildleve != nullptr && classPath.starts_with(kGuildleveDirectorPathPrefix))
    {
        // Order is fixed by the client: directorId, guildleveId, aetheryteLocation,
        // exMarkerX/Y/Z (retail 12487: 20005, 12487, 6, 0, 0, 0), read by
        // DirectorBaseClass._onInit and GuildleveBaseClass.init. Sources:
        // xivl-captures:studies/regional-guildleve-publisher-contract/README.md,
        // xivl-client-scripts:docs/guildleve-initializer-arguments.md,
        // xivl-decomp:docs/net/guildleve-initializer-route.md.
        AppendLuaInt32(params, guildleve->directorId);
        AppendLuaInt32(params, guildleve->guildleveId);
        AppendLuaInt32(params, guildleve->aetheryteLocation);
        AppendLuaInt32(params, guildleve->exMarkerX);
        AppendLuaInt32(params, guildleve->exMarkerY);
        AppendLuaInt32(params, guildleve->exMarkerZ);
        if (classPath == "/Director/Guildleve/RequestDirector" && guildleve->requestId)
        {
            // xivl-client-scripts:docs/request-warden-event-contract.md, Initialization.
            AppendLuaInt32(params, *guildleve->requestId);
        }
    }
    if (classPath == "/Director/CaravanGuard/CaravanGuardDirector" && !caravanInitParams.empty())
    {
        // town, placeStart, placeEnd, name1..3: xivl-client-scripts:docs/content-director-ui-contracts.md.
        params.insert(params.end(), caravanInitParams.begin(), caravanInitParams.end());
        return params;
    }
    AppendLuaEnd(params);
    return params;
}

DirectorSpawnPlan BuildDirectorSpawnPlan(const DirectorSpawnDefinition& director)
{
    DirectorSpawnPlan plan;
    const std::string classPath = BuildDirectorClassPath(director.scriptPath);
    const std::string className = BuildClassNameFromPath(classPath);
    const std::string actorName =
        BuildDirectorActorName(
            className,
            director.zoneName,
            director.directorId,
            director.zoneId,
            director.isPrivateArea,
            director.isPrivateArea ? director.privateAreaType : 0);
    const std::vector<std::uint8_t> initParams =
        BuildDirectorScriptBindInitParams(
            classPath,
            director.guildleve ? &*director.guildleve : nullptr,
            director.caravanInitParams);

    if (initParams.size() > kDirectorInitParamsMaxBytes)
    {
        ShowErrorFmt(
            "director {} init stream is {} bytes, over the client bound of {}",
            director.actorId,
            initParams.size(),
            kDirectorInitParamsMaxBytes);
        plan.error = SpawnPlanError::PacketBuildFailed;
        return plan;
    }

    if (director.actorId == 0 || classPath.empty() || className.empty() || actorName.empty())
    {
        plan.error = SpawnPlanError::PacketBuildFailed;
        return plan;
    }

    if (!AddSpawnPacketEntry(
            plan,
            DirectorSpawnEntryKind::AddActorPacket,
            protocol::map::BuildAddActorPacket(director.actorId, 0)) ||
        !addActorEventConditionEntries(plan, director.actorId, classPath) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::SetActorSpeedPacket, protocol::map::BuildSetActorSpeedBandsPacket(director.actorId, std::array<float, 1>{ 0.0F })) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::SetActorPositionPacket, protocol::map::BuildSetActorPositionPacket(director.actorId, director.actorId, 0.0F, 0.0F, 0.0F, 0.0F, protocol::map::kSetActorPositionSpawnTypeImmediate, false)) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::SetDisplayNamePacket, protocol::map::BuildSetDisplayNamePacket(director.actorId, 0, actorName)) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::SetActorStatePacket, protocol::map::BuildSetActorStatePacket(director.actorId, protocol::map::kSetActorStatePassive, protocol::map::kSetActorSubStateNone)) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::SetActorIsZoningPacket, protocol::map::BuildChangeShadowActorFlagPacket(director.actorId, false)) || !AddSpawnPacketEntry(plan, DirectorSpawnEntryKind::ActorInstantiatePacket, protocol::map::BuildActorInstantiatePacket(director.actorId, actorName, className, initParams)))
    {
        return plan;
    }

    return plan;
}

DirectorSpawnPlan BuildDirectorInitPlan(std::uint32_t actorId)
{
    DirectorSpawnPlan                                           plan;
    const std::span<const protocol::map::SetActorPropertyValue> emptyValues;
    if (!AddSpawnPacketEntry(
            plan,
            DirectorSpawnEntryKind::SetActorPropertyPacket,
            protocol::map::BuildSetActorPropertyValuesPacket(
                actorId,
                "/_init",
                emptyValues)))
    {
        return plan;
    }

    return plan;
}

DirectorSpawnPlan BuildDirectorSpawnAndInitPlan(
    const DirectorSpawnDefinition& director)
{
    DirectorSpawnPlan plan = BuildDirectorSpawnPlan(director);
    if (!plan.Succeeded())
    {
        return plan;
    }

    DirectorSpawnPlan initPlan = BuildDirectorInitPlan(director.actorId);
    if (!initPlan.Succeeded())
    {
        plan.entries.clear();
        plan.error = initPlan.error;
        return plan;
    }

    plan.entries.insert(
        plan.entries.end(),
        std::make_move_iterator(initPlan.entries.begin()),
        std::make_move_iterator(initPlan.entries.end()));

    return plan;
}

} // namespace bahamut::map
