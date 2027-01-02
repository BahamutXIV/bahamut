#include "lua_host_runtime.h"
#include "class_id.h"
#include "command/action_owner.h"
#include "data/enums/action.h"
#include "data/enums/consumable_rules.h"
#include "data/enums/status_effect.h"
#include "environment/eorzea_time.h"
#include "gm_command_registry.h"
#include "lua/lua_mob_behaviors.h"
#include "mob/mob_behavior.h"

#include "actor/attribute_medicine.h"
#include "actor/quest_state.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "battle/combat_status.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/enums/materia_conversion.h"
#include "director/mob_spawn_points.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "inventory/equipment_effect.h"
#include "inventory/item_persistence.h"
#include "inventory/materia_worn_catalog.h"
#include "inventory/repair.h"
#include "log/log.h"
#include "lua/script_resolver.h"
#include "lua_actor_bindings.h"
#include "lua_battle_command.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_catalog_bindings.h"
#include "lua_content_bindings.h"
#include "lua_director_bindings.h"
#include "lua_handle_resolver.h"
#include "lua_item_package_bindings.h"
#include "lua_mob_battle_command.h"
#include "lua_player_bindings.h"
#include "lua_player_crafting_bindings.h"
#include "lua_player_retainer_bindings.h"
#include "lua_quest_bindings.h"
#include "lua_status_bindings.h"
#include "lua_status_effect.h"
#include "lua_world_bindings.h"
#include "lua_zone_bindings.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/packet_defaults.h"
#include "transports/airship.h"
#include "transports/ferry.h"
#include "utils/charutils.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

std::optional<std::uint32_t> readAirshipUnsigned(const sol::object& object)
{
    if (object.get_type() != sol::type::number)
    {
        return std::nullopt;
    }
    const double value = object.as<double>();
    if (!std::isfinite(value) || value <= 0 || std::floor(value) != value ||
        value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

std::optional<double> readAirshipCoordinate(const sol::object& object)
{
    if (object.get_type() != sol::type::number)
    {
        return std::nullopt;
    }
    const double value = object.as<double>();
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

std::optional<std::string> readAirshipScene(const sol::object& object)
{
    if (object.get_type() != sol::type::string)
    {
        return std::nullopt;
    }
    const std::string value = object.as<std::string>();
    return value.empty() || value.find('\0') != std::string::npos
               ? std::nullopt
               : std::optional(value);
}

// A root without valid behavior data answers the explicit empty catalog; production
// startup refuses that case through ValidateMobBehaviors before the map serves.
std::shared_ptr<const MobBehaviorCatalog> loadMobBehaviors(lua::LuaHost& host)
{
    std::shared_ptr<const MobBehaviorCatalog> catalog = ReadMobBehaviorCatalog(host).catalog;
    return catalog ? catalog : EmptyMobBehaviorCatalog();
}

std::shared_ptr<const AirshipCatalog> readAirshipCatalog(lua::LuaHost& host)
{
    // RawState is the existing startup-cache interface. Do not execute a second
    // catalog or provide native fallback rows for absent/invalid authoring.
    sol::state_view state(host.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::table  root          = rootObject.as<sol::table>();
    sol::object catalogObject = root["airship"];
    if (catalogObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::table  catalog           = catalogObject.as<sol::table>();
    sol::object scheduleObject    = catalog["schedule"];
    sol::object attendantsObject  = catalog["attendantActorClass"];
    sol::object routesObject      = catalog["routes"];
    sol::object exitsObject       = catalog["exits"];
    const auto  landingExitChoice = readAirshipUnsigned(catalog["landingExitChoice"]);
    if (scheduleObject.get_type() != sol::type::table ||
        attendantsObject.get_type() != sol::type::table ||
        routesObject.get_type() != sol::type::table ||
        exitsObject.get_type() != sol::type::table || !landingExitChoice.has_value())
    {
        return {};
    }
    sol::table schedule    = scheduleObject.as<sol::table>();
    const auto cycle       = readAirshipUnsigned(schedule["cycleSeconds"]);
    const auto departure   = readAirshipUnsigned(schedule["departureSecond"]);
    const auto cutoff      = readAirshipUnsigned(schedule["boardingCutoffSecond"]);
    sol::table attendants  = attendantsObject.as<sol::table>();
    const auto faezbroes   = readAirshipUnsigned(attendants["FAEZBROES"]);
    const auto lionnellais = readAirshipUnsigned(attendants["LIONNELLAIS"]);
    const auto hida        = readAirshipUnsigned(attendants["HIDA"]);
    const auto wineburg    = readAirshipUnsigned(attendants["WINEBURG"]);
    const auto stangyth    = readAirshipUnsigned(attendants["STANGYTH"]);
    const auto lunnie      = readAirshipUnsigned(attendants["LUNNIE"]);
    if (!cycle || !departure || !cutoff || !faezbroes || !lionnellais ||
        !hida || !wineburg || !stangyth || !lunnie)
    {
        return {};
    }

    std::vector<AirshipRoute> routes;
    for (const auto& attendantEntry : routesObject.as<sol::table>())
    {
        const auto actorClass = readAirshipUnsigned(attendantEntry.first);
        if (!actorClass || attendantEntry.second.get_type() != sol::type::table)
        {
            return {};
        }
        for (const auto& routeEntry : attendantEntry.second.as<sol::table>())
        {
            const auto choice = readAirshipUnsigned(routeEntry.first);
            if (!choice || *choice > 3 || routeEntry.second.get_type() != sol::type::table)
            {
                return {};
            }
            sol::table                   route          = routeEntry.second.as<sol::table>();
            const auto                   zone           = readAirshipUnsigned(route["zone"]);
            const auto                   departureScene = readAirshipScene(route["departure"]);
            const auto                   arrivalScene   = readAirshipScene(route["arrival"]);
            sol::object                  ticketObject   = route["ticket"];
            std::optional<std::uint32_t> ticket;
            if (ticketObject.get_type() != sol::type::nil && ticketObject.valid())
            {
                ticket = readAirshipUnsigned(ticketObject);
                if (!ticket)
                {
                    return {};
                }
            }
            if (!zone || !departureScene || !arrivalScene)
            {
                return {};
            }
            routes.push_back({ *actorClass, static_cast<std::uint8_t>(*choice), *zone, ticket, *departureScene, *arrivalScene });
        }
    }
    const auto readPlacements = [](const sol::object& object, std::vector<AirshipExit>& placements)
    {
        if (object.get_type() != sol::type::table)
        {
            return false;
        }
        for (const auto& entry : object.as<sol::table>())
        {
            const auto zone = readAirshipUnsigned(entry.first);
            if (!zone || entry.second.get_type() != sol::type::table)
            {
                return false;
            }
            sol::table placement = entry.second.as<sol::table>();
            const auto x         = readAirshipCoordinate(placement["x"]);
            const auto y         = readAirshipCoordinate(placement["y"]);
            const auto z         = readAirshipCoordinate(placement["z"]);
            const auto rotation  = readAirshipCoordinate(placement["rot"]);
            if (!x || !y || !z || !rotation)
            {
                return false;
            }
            placements.push_back({ *zone, { *x, *y, *z, *rotation } });
        }
        return true;
    };
    std::vector<AirshipExit> exits;
    std::vector<AirshipExit> boarding;
    if (!readPlacements(exitsObject, exits) || !readPlacements(catalog["boarding"], boarding))
    {
        return {};
    }
    auto result = std::make_shared<const AirshipCatalog>(
        AirshipSchedule{ *cycle, *departure, *cutoff },
        AirshipAttendantClasses{ *faezbroes, *lionnellais, *hida, *wineburg, *stangyth, *lunnie },
        *landingExitChoice,
        std::move(routes),
        std::move(exits),
        std::move(boarding));
    return result->Valid() ? result : std::shared_ptr<const AirshipCatalog>{};
}

std::optional<std::uint32_t> readFerryCount(const sol::object& object)
{
    // A schedule second may be zero, unlike an id.
    if (object.get_type() != sol::type::number)
    {
        return std::nullopt;
    }
    const double value = object.as<double>();
    if (!std::isfinite(value) || value < 0 || std::floor(value) != value ||
        value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(value);
}

std::optional<CharacterPosition> readFerryPosition(const sol::object& object)
{
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table position = object.as<sol::table>();
    const auto x        = readAirshipCoordinate(position[1]);
    const auto y        = readAirshipCoordinate(position[2]);
    const auto z        = readAirshipCoordinate(position[3]);
    const auto rotation = readAirshipCoordinate(position[4]);
    if (!x || !y || !z || !rotation)
    {
        return std::nullopt;
    }
    return CharacterPosition{ *x, *y, *z, *rotation };
}

std::shared_ptr<const FerryCatalog> readFerryCatalog(lua::LuaHost& host)
{
    // Same startup-cache rule as the airship catalog: absent or invalid authoring
    // answers no catalog, never native fallback rows.
    sol::state_view state(host.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::object catalogObject = rootObject.as<sol::table>()["ferry"];
    if (catalogObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::table        catalog        = catalogObject.as<sol::table>();
    const sol::object scheduleObject = catalog["schedule"];
    const sol::object textObject     = catalog["text"];
    const sol::object routesObject   = catalog["routes"];
    const auto        steersman      = readAirshipUnsigned(catalog["steersmanActorClass"]);
    const auto        deckZone       = readAirshipUnsigned(catalog["deckZone"]);
    if (scheduleObject.get_type() != sol::type::table || textObject.get_type() != sol::type::table ||
        routesObject.get_type() != sol::type::table || !steersman || !deckZone)
    {
        return {};
    }
    sol::table schedule = scheduleObject.as<sol::table>();
    const auto cycle    = readFerryCount(schedule["cycleSeconds"]);
    const auto depart   = readFerryCount(schedule["departureSecond"]);
    const auto cutoff   = readFerryCount(schedule["boardingCutoffSeconds"]);
    const auto voyage   = readFerryCount(schedule["voyageSeconds"]);
    const auto notice   = readFerryCount(schedule["arrivalNoticeSeconds"]);
    const auto stall    = readFerryCount(schedule["departureSceneTimeoutSeconds"]);
    const auto fade     = readFerryCount(schedule["arrivalFadeTimeoutSeconds"]);
    sol::table text     = textObject.as<sol::table>();
    const auto casting  = readAirshipUnsigned(text["CASTING_OFF"]);
    const auto limsa    = readAirshipUnsigned(text["ARRIVING_LIMSA"]);
    const auto vesper   = readAirshipUnsigned(text["ARRIVING_VESPER_BAY"]);
    if (!cycle || !depart || !cutoff || !voyage || !notice || !stall || !fade || !casting || !limsa || !vesper ||
        std::max({ *casting, *limsa, *vesper }) > std::numeric_limits<std::uint16_t>::max())
    {
        return {};
    }

    std::vector<FerryRoute> routes;
    for (const auto& entry : routesObject.as<sol::table>())
    {
        const auto actorClass = readAirshipUnsigned(entry.first);
        if (!actorClass || entry.second.get_type() != sol::type::table)
        {
            return {};
        }
        sol::table route   = entry.second.as<sol::table>();
        const auto origin  = readAirshipUnsigned(route["originZone"]);
        const auto scene   = readAirshipScene(route["scene"]);
        const auto waiting = readFerryPosition(route["waiting"]);
        const auto deck    = readFerryPosition(route["deck"]);
        const auto dest    = readAirshipUnsigned(route["destinationZone"]);
        const auto landing = readFerryPosition(route["landing"]);
        const auto arrival = readAirshipUnsigned(route["arrivalText"]);
        if (!origin || !scene || !waiting || !deck || !dest || !landing || !arrival ||
            *arrival > std::numeric_limits<std::uint16_t>::max())
        {
            return {};
        }
        routes.push_back({ *actorClass, *origin, *scene, *waiting, *deck, *dest, *landing, static_cast<std::uint16_t>(*arrival) });
    }
    // Coast classes encode the sailing direction. Keep the animation role from
    // the authored placement, so the native tick replays its own window.
    std::vector<FerryVisualPlacement> placements;
    sol::object                       visualsObject = catalog["visuals"];
    if (visualsObject.get_type() == sol::type::table)
    {
        sol::table visuals = visualsObject.as<sol::table>();
        for (const char* group : { "shipPorts", "routeLand" })
        {
            sol::object groupObject = visuals[group];
            if (groupObject.get_type() != sol::type::table)
            {
                return {};
            }
            for (const auto& entry : groupObject.as<sol::table>())
            {
                if (entry.first.get_type() != sol::type::string)
                {
                    return {};
                }
                const bool dock = std::string_view(group) == "shipPorts";
                if (dock)
                {
                    if (entry.second.get_type() != sol::type::boolean || !entry.second.as<bool>())
                    {
                        return {};
                    }
                    placements.push_back({ entry.first.as<std::string>(), FerryVisualRole::DockPort });
                }
                else
                {
                    if (entry.second.get_type() != sol::type::string)
                    {
                        return {};
                    }
                    const auto clip = entry.second.as<std::string>();
                    if (clip != "fdot" && clip != "fdin")
                    {
                        return {};
                    }
                    placements.push_back({ entry.first.as<std::string>(),
                                           clip == "fdot" ? FerryVisualRole::DepartureCoast : FerryVisualRole::ArrivalCoast });
                }
            }
        }
    }
    auto result = std::make_shared<const FerryCatalog>(
        FerrySchedule{ *cycle, *depart, *cutoff, *voyage, *notice, *stall, *fade },
        FerryTextIds{ static_cast<std::uint16_t>(*casting), static_cast<std::uint16_t>(*limsa), static_cast<std::uint16_t>(*vesper) },
        *steersman,
        *deckZone,
        std::move(routes),
        std::move(placements));
    return result->Valid() ? result : std::shared_ptr<const FerryCatalog>{};
}

std::shared_ptr<const ApproachDoorCatalog> parseApproachDoorCatalog(const sol::table& catalog)
{
    const auto        scan        = readFerryCount(catalog["scanIntervalMillis"]);
    const auto        settle      = readFerryCount(catalog["settleMillis"]);
    const sol::object rulesObject = catalog["rules"];
    const sol::object doorsObject = catalog["doors"];
    if (!scan || !settle || rulesObject.get_type() != sol::type::table || doorsObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::table          rules  = rulesObject.as<sol::table>();
    ApproachDoorCatalog result = { *scan, *settle, {} };
    for (const auto& entry : doorsObject.as<sol::table>())
    {
        if (entry.first.get_type() != sol::type::string || entry.second.get_type() != sol::type::table)
        {
            return {};
        }
        sol::table        door     = entry.second.as<sol::table>();
        const sol::object ruleName = door["rule"];
        if (ruleName.get_type() != sol::type::string)
        {
            return {};
        }
        const sol::object ruleObject = rules[ruleName.as<std::string>()];
        if (ruleObject.get_type() != sol::type::table)
        {
            return {};
        }
        sol::table rule       = ruleObject.as<sol::table>();
        const auto openRadius = readAirshipCoordinate(rule["openRadius"]);
        const auto holdRadius = readAirshipCoordinate(rule["holdRadius"]);
        const auto vertical   = readAirshipCoordinate(rule["verticalTolerance"]);
        const auto closeDelay = readFerryCount(rule["closeDelayMillis"]);
        if (!openRadius || !holdRadius || !vertical || !closeDelay)
        {
            return {};
        }
        ApproachDoorEntry row{ entry.first.as<std::string>(), { *openRadius, *holdRadius, *vertical, *closeDelay }, std::nullopt };
        const sol::object x = door["x"];
        const sol::object z = door["z"];
        if (x.get_type() != sol::type::lua_nil || z.get_type() != sol::type::lua_nil)
        {
            const auto centreX = readAirshipCoordinate(x);
            const auto centreZ = readAirshipCoordinate(z);
            if (!centreX || !centreZ)
            {
                return {};
            }
            row.centre = ApproachDoorCentre{ *centreX, *centreZ };
        }
        result.doors.push_back(std::move(row));
    }
    std::sort(result.doors.begin(), result.doors.end(), [](const ApproachDoorEntry& left, const ApproachDoorEntry& right)
              {
                  return left.uniqueId < right.uniqueId;
              });
    return result.Valid() ? std::make_shared<const ApproachDoorCatalog>(std::move(result)) : nullptr;
}

std::shared_ptr<const ApproachDoorCatalog> readApproachDoorCatalog(lua::LuaHost& host)
{
    // Absent or malformed authoring answers no catalog, so every door stays shut.
    sol::state_view state(host.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return {};
    }
    sol::object catalogObject = rootObject.as<sol::table>()["approachDoors"];
    if (catalogObject.get_type() != sol::type::table)
    {
        return {};
    }
    auto result = parseApproachDoorCatalog(catalogObject.as<sol::table>());
    if (!result)
    {
        ShowErrorFmt("gamedata: approach door table refused: malformed authoring");
    }
    return result;
}

inline constexpr std::string_view kPlayerScriptPath                = "globals/player";
inline constexpr std::string_view kOnBeginLoginFunction            = "onBeginLogin";
inline constexpr std::string_view kOnLoginFunction                 = "onLogin";
inline constexpr std::string_view kOnZoneInFunction                = "onZoneIn";
inline constexpr std::string_view kOnZoneInCompleteFunction        = "onZoneInComplete";
inline constexpr std::string_view kOnClassLevelChangedFunction     = "onClassLevelChanged";
inline constexpr std::string_view kOnEventStartedFunction          = "onEventStarted";
inline constexpr std::string_view kOnSpawnFunction                 = "onSpawn";
inline constexpr std::string_view kItemPackagePurchaseItemFunction = "purchaseItem";
inline constexpr std::string_view kReturnHomeFunction              = "returnHome";
inline constexpr std::string_view kSetCraftingOrbFunction          = "setCraftingOrb";
inline constexpr std::string_view kPlayCraftingStepResultFunction  = "playCraftingStepResult";
inline constexpr std::string_view kPlayCraftingCompletionFunction  = "playCraftingCompletion";

[[nodiscard]] std::uint64_t luaActorSourceIdentity(
    const MapSession&             session,
    const MapLuaStaticActorEntry& actor)
{
    constexpr std::uint64_t kOffset = 1469598103934665603ULL;
    constexpr std::uint64_t kPrime  = 1099511628211ULL;
    std::uint64_t           value   = kOffset;
    const auto              mix     = [&value](std::uint64_t part)
    {
        value ^= part;
        value *= kPrime;
    };
    const auto mixString = [&mix](std::string_view text)
    {
        for (const unsigned char byte : text)
        {
            mix(byte);
        }
    };
    mix(actor.actorId);
    mix(actor.actorClassId);
    mix(session.registrationGeneration != 0 ? session.registrationGeneration
                                            : session.sessionId);
    mixString(actor.actorName);
    mixString(actor.className);
    mixString(actor.classPath);
    return value == 0 ? 1 : value;
}

inline constexpr std::string_view kPlayBgAnimationFunction = "playBgAnimation";
// Another player's quest writes; the resolver records them under these names.
inline constexpr std::string_view kPlayerSetQuestFlagFunction    = "setPlayerQuestFlag";
inline constexpr std::string_view kPlayerSetQuestCounterFunction = "setPlayerQuestCounter";
// graphicChange updates state. sendAppearance publishes it.
// blockInformationRequests moves playerWork.requestBurstBlocker into the future.
// resetMusic returns to the composed field track with a fade.
inline constexpr std::string_view                kClearEnmityFunction                = "clearEnmity";
inline constexpr std::string_view                kSetAttackableFunction              = "setAttackable";
inline constexpr std::string_view                kSetSubStatModeFunction             = "setSubStatMode";
inline constexpr std::string_view                kSetSubStatGuardFunction            = "setSubStatGuard";
inline constexpr std::string_view                kSetChantFunction                   = "setChant";
inline constexpr std::string_view                kAddAutoAttackFunction              = "addAutoAttack";
inline constexpr std::string_view                kClearAutoAttacksFunction           = "clearAutoAttacks";
inline constexpr std::string_view                kWarpFunction                       = "warp";
inline constexpr std::string_view                kSetTargetableFunction              = "setTargetable";
inline constexpr std::string_view                kRefreshMapMarkerFunction           = "refreshMapMarker";
inline constexpr std::string_view                kRemoveEnmityFunction               = "removeEnmity";
inline constexpr std::string_view                kPlayActionFunction                 = "playAction";
inline constexpr std::string_view                kRefreshRetainerRosterFunction      = "refreshRetainerRoster";
inline constexpr std::string_view                kCreateGuildleveContentAreaFunction = "createGuildleveContentArea";
inline constexpr std::string_view                kCreatePartyContentAreaFunction     = "createPartyContentArea";
inline constexpr std::string_view                kUseSkillAtFunction                 = "useSkillAt";
inline constexpr std::string_view                kContentAreaSetQuestPhaseFunction   = "setQuestPhase";
inline constexpr std::string_view                kAddBaseEnmityFunction              = "addBaseEnmity";
inline constexpr std::string_view                kEnmityCutFunction                  = "enmityCut";
inline constexpr std::array<std::string_view, 4> kPlayerPositionFields               = {
    "positionX",
    "positionY",
    "positionZ",
    "rotation"
};

[[nodiscard]] std::string functionNameForHook(MapLuaHookKind hook)
{
    switch (hook)
    {
        case MapLuaHookKind::OnBeginLogin:
            return std::string(kOnBeginLoginFunction);
        case MapLuaHookKind::OnLogin:
            return std::string(kOnLoginFunction);
        case MapLuaHookKind::OnZoneIn:
            return std::string(kOnZoneInFunction);
        case MapLuaHookKind::OnZoneInComplete:
            return std::string(kOnZoneInCompleteFunction);
        case MapLuaHookKind::OnClassLevelChanged:
            return std::string(kOnClassLevelChangedFunction);
        case MapLuaHookKind::Quest:
            return {};
        case MapLuaHookKind::Actor:
            return {};
        case MapLuaHookKind::Director:
            return {};
        case MapLuaHookKind::Content:
            return {};
        case MapLuaHookKind::Event:
            return std::string(kOnEventStartedFunction);
        case MapLuaHookKind::Effect:
            return {};
        case MapLuaHookKind::BattleCommand:
            return {};
        case MapLuaHookKind::GatheringAction:
            return {};
        case MapLuaHookKind::Update:
            return {};
        case MapLuaHookKind::GmCommand:
            return "onTrigger";
    }

    return {};
}

[[nodiscard]] std::string buildZoneLayoutPath(std::string_view zoneName)
{
    // Zone folder naming follows docs/conventions.md.
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 82> kZoneLayoutMap = { {
        { "_jail", "zones/Jail" },
        { "fst0Battle01", "zones/Central_Shroud" },
        { "fst0Battle02", "zones/Central_Shroud" },
        { "fst0Battle03", "zones/Central_Shroud" },
        { "fst0Battle04", "zones/Central_Shroud" },
        { "fst0Battle05", "zones/Central_Shroud" },
        { "fst0Dungeon01", "zones/The_Mun-Tuy_Cellars" },
        { "fst0Dungeon02", "zones/The_Tam-Tara_Deepcroft" },
        { "fst0Dungeon03", "zones/The_Thousand_Maws_of_Toto-Rak" },
        { "fst0Event01", "zones/Peasants_Ward" },
        { "fst0Field01", "zones/Central_Shroud" },
        { "fst0Field01a", "zones/Central_Shroud" },
        { "fst0Field02", "zones/East_Shroud" },
        { "fst0Field03", "zones/North_Shroud" },
        { "fst0Field03a", "zones/North_Shroud" },
        { "fst0Field04", "zones/West_Shroud" },
        { "fst0Field05", "zones/South_Shroud" },
        { "fst0Field05a", "zones/South_Shroud" },
        { "fst0Market01", "zones/Market_Wards" },
        { "fst0Office01", "zones/Adders_Nest" },
        { "fst0Town01", "zones/Gridania" },
        { "fst0Town01a", "zones/Gridania" },
        { "lak0Field01", "zones/Mor_Dhona" },
        { "lak0Field01a", "zones/Mor_Dhona" },
        { "lak0Dungeon01", "zones/Mor_Dhona" },
        { "ocn0Battle02", "zones/Rhotano_Sea" },
        { "ocn1Battle01", "zones/Rhotano_Sea" },
        { "ocn1Battle03", "zones/Rhotano_Sea" },
        { "ocn1Battle04", "zones/Rhotano_Sea" },
        { "ocn1Battle05", "zones/Rhotano_Sea" },
        { "ocn1Battle06", "zones/Rhotano_Sea" },
        { "prv0Cottage00", "zones/Prv0Cottage00" },
        { "prv0Inn01", "zones/Inn_Room" },
        { "roc0Dungeon01", "zones/Dzemael_Darkhold" },
        { "roc0Dungeon04", "zones/The_Aurum_Vale" },
        { "roc0Field01", "zones/Coerthas_Central_Highlands" },
        { "roc0Field02", "zones/Coerthas_Eastern_Highlands" },
        { "roc0Field02a", "zones/The_Howling_Eye" },
        { "roc0Field03", "zones/Coerthas_Eastern_Lowlands" },
        { "roc0Field04", "zones/Coerthas_Central_Lowlands" },
        { "roc0Field05", "zones/Coerthas_Western_Highlands" },
        { "roc1Field01", "zones/Rivenroad" },
        { "roc1Field02", "zones/Rivenroad" },
        { "roc1Field03", "zones/Rivenroad" },
        { "sea0Dungeon01", "zones/Mistbeard_Cove" },
        { "sea0Dungeon03", "zones/Cassiopeia_Hollow" },
        { "sea0Dungeon04", "zones/Shposhae" },
        { "sea0Dungeon06", "zones/UGhamaro_Mines" },
        { "sea0Event01", "zones/Sailors_Ward" },
        { "sea0Field01", "zones/Lower_La_Noscea" },
        { "sea0Field01a", "zones/The_Cieldalaes" },
        { "sea0Field05", "zones/The_Cieldalaes" },
        { "sea0Field02", "zones/Western_La_Noscea" },
        { "sea0Field02a", "zones/Western_La_Noscea" },
        { "sea0Field03", "zones/Eastern_La_Noscea" },
        { "sea0Field03a", "zones/Eastern_La_Noscea" },
        { "sea0Field04", "zones/Upper_La_Noscea" },
        { "sea0Market01", "zones/Market_Wards" },
        { "sea0Office01", "zones/Maelstrom_Command" },
        { "sea0Town01", "zones/Limsa_Lominsa" },
        { "sea0Town01a", "zones/Limsa_Lominsa" },
        { "sea1Cruise01", "zones/Strait_of_Merlthor" },
        { "sea1Field04", "zones/Lockes_Lie" },
        { "sea1Field05", "zones/Turtleback_Island" },
        { "wil0Battle01", "zones/Uldah" },
        { "wil0Battle02", "zones/Uldah" },
        { "wil0Battle03", "zones/Uldah" },
        { "wil0Battle04", "zones/Uldah" },
        { "wil0Dungeon02", "zones/Nanawa_Mines" },
        { "wil0Dungeon04", "zones/Copperbell_Mines" },
        { "wil0Dungeon05", "zones/Cutters_Cry" },
        { "wil0Event01", "zones/Merchants_Ward" },
        { "wil0Field01", "zones/Central_Thanalan" },
        { "wil0Field02", "zones/Eastern_Thanalan" },
        { "wil0Field03", "zones/Western_Thanalan" },
        { "wil0Field04", "zones/Northern_Thanalan" },
        { "wil0Field05", "zones/Southern_Thanalan" },
        { "wil0Field05a", "zones/The_Bowl_of_Embers" },
        { "wil0Market01", "zones/Market_Wards" },
        { "wil0Office01", "zones/Hall_of_Flames" },
        { "wil0Town01", "zones/Uldah" },
        { "wil0Town01a", "zones/Uldah" },
    } };

    for (const auto& [crypticId, zonePath] : kZoneLayoutMap)
    {
        if (crypticId == zoneName)
        {
            return std::string(zonePath);
        }
    }
    return {};
}

[[nodiscard]] std::string scriptPathForHook(
    MapLuaHookKind   hook,
    std::string_view zoneName)
{
    if (hook == MapLuaHookKind::OnBeginLogin || hook == MapLuaHookKind::OnLogin ||
        hook == MapLuaHookKind::OnZoneInComplete || hook == MapLuaHookKind::OnClassLevelChanged)
    {
        return std::string(kPlayerScriptPath);
    }

    if (hook == MapLuaHookKind::Quest || hook == MapLuaHookKind::Actor || hook == MapLuaHookKind::Director || hook == MapLuaHookKind::Content || hook == MapLuaHookKind::Event || hook == MapLuaHookKind::Effect || hook == MapLuaHookKind::BattleCommand || zoneName.empty())
    {
        return {};
    }

    std::string zonePath = buildZoneLayoutPath(zoneName);
    if (zonePath.empty())
    {
        return {};
    }
    zonePath += "/Zone";
    return zonePath;
}

[[nodiscard]] bool isOptionalMissingScript(const lua::LuaHostStatus& status)
{
    return status.error == lua::LuaHostError::ScriptResolveFailed && status.resolveError == lua::LuaScriptResolveError::NotFound;
}

[[nodiscard]] const MapDirectorState* findDirectorByActorId(
    const MapSession& session,
    std::uint32_t     directorActorId)
{
    const auto found = std::find_if(
        session.directors.begin(),
        session.directors.end(),
        [directorActorId](const MapDirectorState& director)
        {
            return director.actorId == directorActorId;
        });

    if (found == session.directors.end())
    {
        return nullptr;
    }

    return &*found;
}

[[nodiscard]] std::string buildDirectorScriptPath(std::string_view directorPath)
{
    if (directorPath.empty())
    {
        return {};
    }

    std::string scriptPath = "directors/";
    scriptPath += directorPath;
    return scriptPath;
}

[[nodiscard]] std::string buildContentScriptPath(
    lua::LuaHost&    host,
    std::string_view zoneName,
    std::string_view contentAreaName)
{
    // Content lifecycle scripts use instances/quests/<Zone>.
    if (contentAreaName.empty())
    {
        return {};
    }

    if (const auto mapped = host.GetGlobalString("bahamut.instance.lookup." + std::string(contentAreaName));
        mapped.has_value() && !mapped->empty())
    {
        return "instances/quests/" + *mapped;
    }

    std::string zonePath = buildZoneLayoutPath(zoneName);
    if (zonePath.empty())
    {
        return {};
    }
    static constexpr std::string_view kZonesPrefix = "zones/";
    if (zonePath.rfind(kZonesPrefix, 0) == 0)
    {
        zonePath.erase(0, kZonesPrefix.size());
    }
    std::string contentPath = "instances/quests/";
    contentPath += zonePath;
    contentPath += '/';
    contentPath += contentAreaName;
    return contentPath;
}

[[nodiscard]] MapLuaContentDeclaration readContentDeclaration(
    const lua::LuaHost& host,
    std::string_view    areaName)
{
    MapLuaContentDeclaration declaration;
    if (areaName.empty())
    {
        return declaration;
    }
    const std::string prefix = "bahamut.content.declared." + std::string(areaName) + ".";
    if (const auto script = host.GetGlobalString(prefix + "script"); script.has_value())
    {
        declaration.script = *script;
    }
    declaration.exclusive         = host.GetGlobalBoolean(prefix + "exclusive").value_or(false);
    declaration.tickBeforeArrival = host.GetGlobalBoolean(prefix + "tickBeforeArrival").value_or(false);
    declaration.noTrusts          = host.GetGlobalBoolean(prefix + "noTrusts").value_or(false);
    return declaration;
}

// A declared script is the path as given. An explicit content script otherwise
// names a path below instances/quests/, as lookup rows do; Guildleve
// definitions name one below guildleves/ instead. Only an empty field or an
// absent file falls back to the area-name route; any other resolve error keeps
// the explicit path so the load reports it.
[[nodiscard]] std::string resolveNormalContentScript(
    lua::LuaHost&              host,
    std::string_view           zoneName,
    const MapContentAreaState& contentArea)
{
    if (const MapLuaContentDeclaration declared = readContentDeclaration(host, contentArea.areaName);
        !declared.script.empty())
    {
        return declared.script;
    }
    if (!contentArea.contentScript.empty())
    {
        std::string explicitPath = "instances/quests/" + contentArea.contentScript;
        if (host.Resolver().ResolveScript(explicitPath).error != lua::LuaScriptResolveError::NotFound)
        {
            return explicitPath;
        }
    }
    return buildContentScriptPath(host, zoneName, contentArea.areaName);
}

[[nodiscard]] const MapContentAreaState* findContentAreaById(
    const MapSession& session,
    std::uint32_t     contentAreaId)
{
    const auto found = std::find_if(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [contentAreaId](const MapContentAreaState& contentArea)
        {
            return contentArea.contentAreaId == contentAreaId;
        });

    if (found == session.contentAreas.end())
    {
        return nullptr;
    }

    return &*found;
}

// Content actors live only on the session roster; neither scriptActors_ nor
// staticActors_ ever receives one, so an event on a content actor resolves its
// script from here.
[[nodiscard]] const MapContentActorState* findContentRosterActor(
    const MapSession& session,
    std::uint32_t     actorId)
{
    for (const MapContentAreaState& contentArea : session.contentAreas)
    {
        if (contentArea.isFinished)
        {
            continue;
        }
        for (const MapContentActorState& actor : contentArea.spawnedActors)
        {
            if (actor.actorId == actorId)
            {
                return &actor;
            }
        }
    }

    if (const auto* shared = session.guildleveParticipationView ? session.guildleveParticipationView() : nullptr;
        shared && !shared->isFinished)
    {
        for (const auto& actor : shared->spawnedActors)
        {
            if (actor.actorId == actorId)
            {
                return &actor;
            }
        }
    }
    return nullptr;
}

[[nodiscard]] MapLuaStaticActorEntry makeContentActorEntry(
    const MapContentActorState& actor)
{
    MapLuaStaticActorEntry entry;
    entry.actorId      = actor.actorId;
    entry.actorName    = actor.uniqueId;
    entry.actorClassId = actor.actorClassId;
    entry.classPath    = actor.classPath;
    entry.className    = actor.className;
    entry.hasPosition  = true;
    entry.position     = actor.position;
    return entry;
}

[[nodiscard]] const MapLuaStaticActorEntry* findActorByActorId(
    const std::vector<MapLuaStaticActorEntry>& actors,
    std::uint32_t                              actorId)
{
    const auto found = std::find_if(
        actors.begin(),
        actors.end(),
        [actorId](const MapLuaStaticActorEntry& actor)
        {
            return actor.actorId == actorId;
        });
    if (found == actors.end())
    {
        return nullptr;
    }

    return &*found;
}

// The actor an event hook dispatches to for an owner id: script actors first,
// then static ones. Content and retainer owners resolve elsewhere.
[[nodiscard]] const MapLuaStaticActorEntry* findEventHookActor(
    const std::vector<MapLuaStaticActorEntry>& scriptActors,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::uint32_t                              actorId)
{
    const MapLuaStaticActorEntry* actor = findActorByActorId(scriptActors, actorId);
    return actor != nullptr ? actor : findActorByActorId(staticActors, actorId);
}

// NPC child scripts resolve in the actor's owning zone.
[[nodiscard]] std::string_view findActorOwnerZoneName(
    const std::vector<MapLuaZoneEntry>& zones,
    std::uint32_t                       actorId,
    std::string_view                    sessionZoneName)
{
    const std::optional<std::uint32_t> ownerZoneId = ZoneIdFromNpcActorId(actorId);
    if (!ownerZoneId.has_value())
    {
        return sessionZoneName;
    }

    for (const MapLuaZoneEntry& zone : zones)
    {
        if (zone.zoneId == *ownerZoneId)
        {
            return zone.zoneName.empty() ? sessionZoneName : std::string_view(zone.zoneName);
        }
    }

    return sessionZoneName;
}

[[nodiscard]] std::uint16_t findZoneDayMusic(
    const std::vector<MapLuaZoneEntry>& zones,
    std::uint32_t                       zoneId)
{
    for (const MapLuaZoneEntry& zone : zones)
    {
        if (zone.zoneId == zoneId)
        {
            return zone.dayMusic;
        }
    }

    return 0;
}

[[nodiscard]] bool isCommandActor(const MapLuaStaticActorEntry& actor)
{
    return actor.isCommand || actor.classPath.rfind("commands/", 0) == 0 || actor.classPath.rfind("actions/", 0) == 0 || actor.classPath.rfind("/Command/", 0) == 0;
}

[[nodiscard]] std::string buildCommandScriptPath(const MapLuaStaticActorEntry& actor)
{
    if (actor.actorName.empty())
    {
        return {};
    }

    // Command script names match actorName directly.
    return BuildCommandActorScriptPath(actor.actorName);
}

[[nodiscard]] std::string buildActorBaseScriptPath(std::string_view classPath)
{
    // Normalize rooted and unrooted client class paths.
    if (!classPath.empty() && classPath.front() == '/')
    {
        classPath.remove_prefix(1);
    }

    if (classPath.empty())
    {
        return {};
    }

    // NPC class paths map to actor templates; mob families flatten one level.
    constexpr std::string_view kCharaNpcPrefix = "chara/npc/";
    if (classPath.rfind(kCharaNpcPrefix, 0) == 0)
    {
        std::string_view tail = classPath;
        tail.remove_prefix(kCharaNpcPrefix.size());
        constexpr std::string_view kClientClassPrefix = "monster/";
        if (tail.rfind(kClientClassPrefix, 0) == 0)
        {
            tail.remove_prefix(kClientClassPrefix.size());
            const std::size_t familySlash = tail.find('/');
            if (familySlash != std::string_view::npos)
            {
                tail.remove_prefix(familySlash + 1);
            }
            std::string scriptPath = "actor_templates/mob/";
            scriptPath.append(tail);
            return scriptPath;
        }
        std::string scriptPath = "actor_templates/";
        scriptPath.append(tail);
        return scriptPath;
    }

    std::string scriptPath = "base/";
    scriptPath += classPath;
    return scriptPath;
}

// Private area handlers omit the common PrivateArea prefix.
[[nodiscard]] std::string_view stripPrivateAreaPrefix(std::string_view privateAreaName)
{
    constexpr std::string_view kPrivateAreaPrefix = "PrivateArea";
    if (privateAreaName.rfind(kPrivateAreaPrefix, 0) == 0)
    {
        privateAreaName.remove_prefix(kPrivateAreaPrefix.size());
    }
    return privateAreaName;
}

[[nodiscard]] std::string buildActorChildScriptPath(
    std::string_view              zoneName,
    const MapLuaStaticActorEntry& actor,
    const lua::LuaScriptResolver& resolver)
{
    if (zoneName.empty() || actor.className.empty() || actor.actorName.empty())
    {
        return {};
    }

    std::string zonePath = buildZoneLayoutPath(zoneName);
    if (zonePath.empty())
    {
        return {};
    }
    zonePath += (actor.className == "Monster") ? "/mobs/" : "/npcs/";
    // Fold hyphens to underscores for script filename matching.
    std::string actorName(actor.actorName);
    std::replace(actorName.begin(), actorName.end(), '-', '_');

    if (!actor.privateAreaName.empty())
    {
        // Private area actors prefer their suffixed handler.
        std::string privateAreaPath = zonePath;
        privateAreaPath += actorName;
        privateAreaPath += '_';
        privateAreaPath += stripPrivateAreaPrefix(actor.privateAreaName);
        privateAreaPath += '_';
        privateAreaPath += std::to_string(actor.privateAreaLevel);
        if (resolver.ResolveScript(privateAreaPath).Succeeded())
        {
            return privateAreaPath;
        }
        // Fall back to the bare actor handler.
    }

    zonePath += actorName;
    return zonePath;
}

// Hard load failures are not cached; absent hooks are cached negatives.
// winningScriptPath is meaningful only after a cache miss.
struct ActorHookResolutionOutcome
{
    bool               loadedScript = false;
    std::string        winningScriptPath;
    bool               hardFailure  = false;
    bool               failedOnBase = false;
    lua::LuaHostStatus failure;
};

// Resolves base then child, with the child winning when both define the hook.
// The cache key includes both paths and the function name.
[[nodiscard]] sol::function resolveActorHookFunction(
    lua::LuaHost&               host,
    lua::LuaCache&              cache,
    std::string_view            baseScriptPath,
    std::string_view            childScriptPath,
    std::string_view            functionName,
    ActorHookResolutionOutcome& outcome)
{
    std::string& keyBuffer = cache.KeyBuffer();
    keyBuffer.clear();
    keyBuffer.append(baseScriptPath);
    keyBuffer.push_back('|');
    keyBuffer.append(childScriptPath);
    keyBuffer.append("::");
    keyBuffer.append(functionName);

    if (const sol::reference* entry = cache.FindEntry(keyBuffer); entry != nullptr)
    {
        if (!entry->valid())
        {
            return sol::lua_nil;
        }
        return sol::function(*entry);
    }

    // Copy shared scratch storage before nested resolution.
    std::string key(keyBuffer);

    sol::function baseFunction;
    if (!baseScriptPath.empty())
    {
        baseFunction = host.ResolveFunctionFromActorTemplate(baseScriptPath, functionName);
        if (baseFunction.valid())
        {
            outcome.loadedScript      = true;
            outcome.winningScriptPath = std::string(baseScriptPath);
        }
        else
        {
            lua::LuaHostStatus loadBase = host.LoadScriptCached(baseScriptPath);
            if (loadBase.Succeeded())
            {
                outcome.loadedScript      = true;
                outcome.winningScriptPath = std::string(baseScriptPath);
                baseFunction              = host.ResolveFunctionFromScriptCache(baseScriptPath, functionName);
            }
            else if (!isOptionalMissingScript(loadBase))
            {
                outcome.hardFailure  = true;
                outcome.failedOnBase = true;
                outcome.failure      = loadBase;
                return sol::lua_nil;
            }
        }
    }

    sol::function childFunction;
    if (!childScriptPath.empty())
    {
        lua::LuaHostStatus loadChild = host.LoadScriptCached(childScriptPath);
        if (loadChild.Succeeded())
        {
            outcome.loadedScript      = true;
            outcome.winningScriptPath = std::string(childScriptPath);
            childFunction             = host.ResolveFunctionFromScriptCache(childScriptPath, functionName);
        }
        else if (!isOptionalMissingScript(loadChild))
        {
            outcome.hardFailure = true;
            outcome.failure     = loadChild;
            return sol::lua_nil;
        }
    }

    sol::function resolved = childFunction.valid() ? childFunction : baseFunction;
    cache.Store(std::move(key), sol::reference(resolved));
    return resolved;
}

// Preload the owning zone before child script resolution.
void preloadActorZoneLayout(lua::LuaHost& host, std::string_view zoneName)
{
    std::string                layoutPath   = buildZoneLayoutPath(zoneName);
    constexpr std::string_view kZonesPrefix = "zones/";
    if (layoutPath.rfind(kZonesPrefix, 0) == 0)
    {
        static_cast<void>(host.EnsureZoneLoaded(
            std::string_view(layoutPath).substr(kZonesPrefix.size())));
    }
}

[[nodiscard]] std::vector<MapLuaStaticActorEntry> buildWorldActorEntries(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    const std::vector<MapLuaStaticActorEntry>& scriptActors)
{
    std::vector<MapLuaStaticActorEntry> entries;
    entries.reserve(staticActors.size() + scriptActors.size());
    entries.insert(entries.end(), staticActors.begin(), staticActors.end());
    entries.insert(entries.end(), scriptActors.begin(), scriptActors.end());
    return entries;
}

// bahamut.stats.expectedForLevel(classId, level) reads the stat line that
// combat formulas measure characters against. A non-integer or out-of-range
// argument returns nil.
int returnExpectedStats(lua_State* state)
{
    const int  first        = lua_istable(state, 1) != 0 && lua_gettop(state) >= 3 ? 2 : 1;
    const auto exactInteger = [state](int index, lua_Integer maximum) -> std::optional<lua_Integer>
    {
        if (lua_type(state, index) != LUA_TNUMBER)
        {
            return std::nullopt;
        }
        const lua_Number value = lua_tonumber(state, index);
        if (!std::isfinite(value) || std::trunc(value) != value || value < 0.0 ||
            value > static_cast<lua_Number>(maximum))
        {
            return std::nullopt;
        }
        return static_cast<lua_Integer>(value);
    };
    const std::optional<lua_Integer> classValue = exactInteger(first, std::numeric_limits<std::uint8_t>::max());
    const std::optional<lua_Integer> levelValue = exactInteger(first + 1, std::numeric_limits<std::uint16_t>::max());
    if (!classValue.has_value() || !levelValue.has_value())
    {
        lua_pushnil(state);
        return 1;
    }

    const ClassId       classId  = ClassIdFromValue(static_cast<std::uint32_t>(*classValue));
    const auto          level    = static_cast<std::uint16_t>(*levelValue);
    const ExpectedStats expected = CalculateExpectedStats(classId, level);

    lua_createtable(state, 0, 11);
    const auto set = [state](const char* key, const double value)
    {
        lua_pushnumber(state, value);
        lua_setfield(state, -2, key);
    };
    set("strength", expected.strength);
    set("vitality", expected.vitality);
    set("dexterity", expected.dexterity);
    set("intelligence", expected.intelligence);
    set("mind", expected.mind);
    set("piety", expected.piety);
    set("attack", expected.attack);
    set("defense", expected.defense);
    set("gearDefense", expected.gearDefense);
    set("magic", expected.magic);
    set("expectedWeaponDamage", expected.expectedWeaponDamage);
    return 1;
}

// Publishes bahamut.stats.expectedForLevel on the host state. Scripts only read it.
void installExpectedStatsBinding(lua::LuaHost& host)
{
    lua_State* state = host.RawState();
    lua_getglobal(state, "bahamut");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, "bahamut");
    }
    lua_getfield(state, -1, "stats");
    if (lua_istable(state, -1) == 0)
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, -3, "stats");
    }
    lua_pushcfunction(state, returnExpectedStats);
    lua_setfield(state, -2, "expectedForLevel");
    lua_pop(state, 2);
}

[[nodiscard]] lua::LuaHostStatus installRuntimeGlobals(
    lua::LuaHost&                                        host,
    const std::vector<lua::LuaCallbackActorLookupEntry>& staticActorLookupEntries,
    const std::vector<lua::LuaCallbackActorLookupEntry>& worldActorLookupEntries,
    const std::vector<lua::LuaCallbackActorLookupEntry>& playerLookupEntries,
    const std::vector<MapLuaItemEntry>&                  items,
    bool                                                 shopRequired,
    bool                                                 gcSealShopRequired,
    const std::vector<MapLuaGuildleveEntry>&             guildleves,
    const std::vector<MapLuaRecipeEntry>&                recipes,
    std::span<const MapLuaZoneEntry>                     zones,
    std::span<const std::int32_t>                        zoneEntranceDefaults,
    std::span<const MapContentBattleSpawnPoint>          mobSpawnPoints,
    std::uint32_t                                        nextDirectorId,
    const std::shared_ptr<MapLuaHandleResolver>&         handleResolver = {})
{
    host.SetHandleResolver(handleResolver);
    if (handleResolver)
    {
        for (const std::string_view name : {
                 kGetWorldManagerFunction,
                 kGetWorldMasterFunction,
                 kGetStaticActorFunction,
                 kGetStaticActorByIdFunction,
                 kGetLuaInstanceFunction })
        {
            lua::LuaHostStatus installed = host.SetGlobalCallbackFunction(
                lua::LuaCallbackTableFunction::HandleResolverCall(std::string(name)));
            if (!installed.Succeeded())
            {
                return installed;
            }
        }
    }
    else
    {
        lua::LuaHostStatus worldMaster =
            host.SetGlobalCallbackFunction(MakeWorldMasterFunction());
        if (!worldMaster.Succeeded())
        {
            return worldMaster;
        }

        lua::LuaHostStatus staticActor =
            host.SetGlobalCallbackFunction(MakeStaticActorFunction(staticActorLookupEntries));
        if (!staticActor.Succeeded())
        {
            return staticActor;
        }

        lua::LuaHostStatus staticActorById =
            host.SetGlobalCallbackFunction(MakeStaticActorByIdFunction(staticActorLookupEntries));
        if (!staticActorById.Succeeded())
        {
            return staticActorById;
        }
    }

    lua::LuaHostStatus item =
        host.SetGlobalCallbackFunction(MakeGetItemDataFunction(items));
    if (!item.Succeeded())
    {
        return item;
    }

    lua::LuaHostStatus shopItemsStatus =
        PrepareShopStock(host, shopRequired, true);
    if (!shopItemsStatus.Succeeded())
    {
        return shopItemsStatus;
    }

    lua::LuaHostStatus gcSealShopItemsStatus =
        PrepareGcSealShopStock(host, gcSealShopRequired, true);
    if (!gcSealShopItemsStatus.Succeeded())
    {
        return gcSealShopItemsStatus;
    }

    lua::LuaHostStatus guildleveStatus =
        host.SetGlobalCallbackFunction(MakeGetGuildleveDataFunction(guildleves));
    if (!guildleveStatus.Succeeded())
    {
        return guildleveStatus;
    }

    lua::LuaHostStatus recipeResolverStatus =
        host.SetGlobalCallbackFunction(MakeRecipeResolverFunction(recipes));
    if (!recipeResolverStatus.Succeeded())
    {
        return recipeResolverStatus;
    }

    if (!handleResolver)
    {
        lua::LuaHostStatus luaInstance =
            host.SetGlobalCallbackFunction(MakeLuaInstanceFunction());
        if (!luaInstance.Succeeded())
        {
            return luaInstance;
        }
    }

    if (!handleResolver)
    {
        lua::LuaHostStatus worldManager =
            host.SetGlobalCallbackFunction(
                MakeWorldManagerFunction(
                    worldActorLookupEntries,
                    playerLookupEntries,
                    zones,
                    zoneEntranceDefaults,
                    mobSpawnPoints,
                    nextDirectorId));
        if (!worldManager.Succeeded())
        {
            return worldManager;
        }
    }

    installExpectedStatsBinding(host);
    return {};
}

[[nodiscard]] MapLuaRuntimeStatus makeStatus(
    MapLuaHookKind    hook,
    const MapSession& session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::string       scriptPath,
    std::string       functionName)
{
    MapLuaRuntimeStatus status;
    status.hook              = hook;
    status.sessionId         = session.sessionId;
    status.sessionGeneration = session.registrationGeneration;
    status.characterId       = session.character.has_value() ? session.character->id : 0;
    status.zoneId            = zoneId;
    status.zoneName          = std::string(zoneName);
    status.scriptPath        = std::move(scriptPath);
    status.functionName      = std::move(functionName);
    return status;
}

[[nodiscard]] lua::LuaCallbackArgument makeLuaCallbackArgument(
    const MapLuaRuntimeActionArgument& argument)
{
    switch (argument.type)
    {
        case MapLuaRuntimeActionArgumentType::Nil:
            return lua::LuaCallbackArgument::Nil();
        case MapLuaRuntimeActionArgumentType::Boolean:
            return lua::LuaCallbackArgument::Boolean(argument.boolValue);
        case MapLuaRuntimeActionArgumentType::Number:
            return lua::LuaCallbackArgument::Number(argument.numberValue);
        case MapLuaRuntimeActionArgumentType::String:
            return lua::LuaCallbackArgument::String(argument.stringValue);
        case MapLuaRuntimeActionArgumentType::ActorId:
            return lua::LuaCallbackArgument::Table(
                { lua::LuaCallbackTableField::Number(
                    "actorId",
                    static_cast<double>(argument.actorId)) },
                {});
        case MapLuaRuntimeActionArgumentType::ItemRef:
            return lua::LuaCallbackArgument::ItemRef(
                argument.actorId,
                argument.itemRefUnknown,
                argument.itemRefSlot,
                argument.itemRefPackageId);
        case MapLuaRuntimeActionArgumentType::ItemOffer:
        {
            std::vector<lua::LuaCallbackTableField> slots;
            std::vector<lua::LuaCallbackTableField> packages;
            for (std::size_t index = 0; index < argument.offerReferences.size(); ++index)
            {
                slots.push_back(lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(index), argument.offerReferences[index].slot));
                packages.push_back(lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(index), argument.offerReferences[index].packageId));
            }
            return lua::LuaCallbackArgument::Table(
                { lua::LuaCallbackTableField::Number(
                      "actorId",
                      static_cast<double>(argument.actorId)),
                  lua::LuaCallbackTableField::Table(
                      "itemSlots",
                      std::vector<lua::LuaCallbackTableField>{
                          lua::LuaCallbackTableField::Number(
                              "length", static_cast<double>(argument.offerReferences.size())) }),
                  lua::LuaCallbackTableField::Table("slots", std::move(slots)),
                  lua::LuaCallbackTableField::Table("itemPackages", std::move(packages)),
                  lua::LuaCallbackTableField::Number(
                      "offerSlot",
                      static_cast<double>(argument.offerSlot)),
                  lua::LuaCallbackTableField::Number(
                      "offerPackageId",
                      static_cast<double>(argument.offerPackageId)),
                  lua::LuaCallbackTableField::Number(
                      "unknown1",
                      static_cast<double>(argument.offerUnknown1)),
                  lua::LuaCallbackTableField::Number(
                      "seekSlot",
                      static_cast<double>(argument.seekSlot)),
                  lua::LuaCallbackTableField::Number(
                      "seekPackageId",
                      static_cast<double>(argument.seekPackageId)),
                  lua::LuaCallbackTableField::Number(
                      "unknown2",
                      static_cast<double>(argument.seekUnknown2)) },
                {});
        }
        case MapLuaRuntimeActionArgumentType::KeyItem:
            return lua::LuaCallbackArgument::Number(argument.numberValue);
        case MapLuaRuntimeActionArgumentType::Type9:
            return lua::LuaCallbackArgument::Table(
                { lua::LuaCallbackTableField::Number(
                      "item1",
                      static_cast<double>(argument.type9Item1)),
                  lua::LuaCallbackTableField::Number(
                      "item2",
                      static_cast<double>(argument.type9Item2)) },
                {});
    }

    return lua::LuaCallbackArgument::Nil();
}

[[nodiscard]] std::vector<lua::LuaCallbackArgument> makeLuaCallbackArguments(
    std::span<const MapLuaRuntimeActionArgument> arguments)
{
    std::vector<lua::LuaCallbackArgument> result;
    result.reserve(arguments.size());
    for (const MapLuaRuntimeActionArgument& argument : arguments)
    {
        result.push_back(makeLuaCallbackArgument(argument));
    }

    return result;
}

[[nodiscard]] bool appendCurrentEventArguments(
    MapLuaRuntimeStatus&                   status,
    const MapSession&                      session,
    std::vector<lua::LuaCallbackArgument>& arguments)
{
    arguments.push_back(lua::LuaCallbackArgument::String(session.currentEventName));
    if (session.currentEventLuaParams.empty())
    {
        return true;
    }

    MapLuaRuntimeParamDecodeResult decoded =
        DecodeLuaParams(session.currentEventLuaParams);
    if (!decoded.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = "failed to decode event start Lua params";
        return false;
    }

    std::vector<lua::LuaCallbackArgument> decodedArguments =
        makeLuaCallbackArguments(decoded.arguments);
    arguments.insert(
        arguments.end(),
        std::make_move_iterator(decodedArguments.begin()),
        std::make_move_iterator(decodedArguments.end()));
    return true;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSendGameMessageAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> textOwnerActorId;
    std::optional<std::uint16_t> textId;
    std::optional<std::uint8_t>  log;
    std::size_t                  parameterOffset = 0;

    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    if (call.arguments.size() >= 4 && actorId.has_value() && ReadActorIdArgument(call.arguments, 1).has_value() && ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2).has_value() && ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3).has_value())
    {
        textOwnerActorId = ReadActorIdArgument(call.arguments, 1);
        textId           = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2);
        log              = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3);
        parameterOffset  = 4;
    }
    else
    {
        // Text owners may be actor tables or numeric actor ids.
        actorId          = 0;
        textOwnerActorId = ReadActorIdOrNumberArgument(call.arguments, 0);
        textId           = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
        log              = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
        parameterOffset  = 3;
    }

    if (!textOwnerActorId.has_value() || !textId.has_value() || !log.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::SendGameMessage;
    action.actorId          = *actorId;
    action.textOwnerActorId = *textOwnerActorId;
    action.textId           = *textId;
    action.log              = *log;
    AppendRuntimeActionParameters(action, call.arguments, parameterOffset);
    return action;
}

// xivl-captures:war_quest_update3.pcapng: "You obtain a key item" reads id, quantity, item.
[[nodiscard]] std::optional<MapLuaRuntimeAction> makeKeyItemObtainedAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> itemId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (call.arguments.size() != 1 || !itemId.has_value() || *itemId == 0)
    {
        return std::nullopt;
    }

    constexpr std::uint16_t kObtainKeyItemText = 25249;
    MapLuaRuntimeAction     action;
    action.kind             = MapLuaRuntimeActionKind::SendGameMessage;
    action.actorId          = 0;
    action.textOwnerActorId = kWorldMasterActorId;
    action.textId           = kObtainKeyItemText;
    action.log              = static_cast<std::uint8_t>(protocol::map::kMessageTypeSystem);
    action.luaParams.resize(3);
    action.luaParams[0].type        = MapLuaRuntimeActionArgumentType::Number;
    action.luaParams[0].numberValue = static_cast<double>(*itemId);
    action.luaParams[1].type        = MapLuaRuntimeActionArgumentType::Number;
    action.luaParams[1].numberValue = 1.0;
    action.luaParams[2].type        = MapLuaRuntimeActionArgumentType::KeyItem;
    action.luaParams[2].numberValue = static_cast<double>(*itemId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeCustomSenderGameMessageAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> textOwnerActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint16_t> textId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    std::optional<std::uint8_t> log =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
    std::optional<std::string> customSender = ReadStringArgument(call.arguments, 3);
    if (!textOwnerActorId.has_value() || !textId.has_value() || !log.has_value() || !customSender.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::SendGameMessageCustomSender;
    action.textOwnerActorId = *textOwnerActorId;
    action.textId           = *textId;
    action.log              = *log;
    action.customSender     = std::move(*customSender);
    AppendRuntimeActionParameters(action, call.arguments, 4);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeDisplayIdSenderGameMessageAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // Text owners may be actor tables or numeric actor ids.
    std::optional<std::uint32_t> textOwnerActorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint16_t> textId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    std::optional<std::uint8_t> log =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
    std::optional<std::uint32_t> senderDisplayNameId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    if (!textOwnerActorId.has_value() || !textId.has_value() || !log.has_value() || !senderDisplayNameId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::SendGameMessageDisplayIdSender;
    action.textOwnerActorId    = *textOwnerActorId;
    action.textId              = *textId;
    action.log                 = *log;
    action.senderDisplayNameId = *senderDisplayNameId;
    AppendRuntimeActionParameters(action, call.arguments, 4);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSendMessageAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            actorId)
{
    std::optional<std::uint32_t> messageType =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::string> sender  = ReadStringArgument(call.arguments, 1);
    std::optional<std::string> message = ReadStringArgument(call.arguments, 2);
    if (!messageType.has_value() || !sender.has_value() || !message.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::SendMessage;
    action.actorId       = actorId;
    action.messageType   = *messageType;
    action.messageSender = std::move(*sender);
    action.message       = std::move(*message);
    return action;
}

// 0x0133 forwards all Lua arguments and dispatches on the leading value.
[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSendUserDataAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::SendUserData;
    AppendRuntimeActionParameters(action, call.arguments, 0);
    return action;
}

// The package id, then ten values per item starting at `offset`.
[[nodiscard]] std::optional<NpcRepairQuote> readNpcRepairQuote(
    const std::vector<lua::LuaCallbackArgument>& arguments, std::size_t offset)
{
    const auto package   = ReadUnsignedNumberArgument<std::uint16_t>(arguments, 0);
    const auto slot      = ReadUnsignedNumberArgument<std::uint16_t>(arguments, offset);
    const auto instance  = ReadStringArgument(arguments, offset + 1);
    const auto item      = ReadUnsignedNumberArgument<std::uint32_t>(arguments, offset + 2);
    const auto quantity  = ReadUnsignedNumberArgument<std::uint32_t>(arguments, offset + 3);
    const auto quality   = ReadUnsignedNumberArgument<std::uint8_t>(arguments, offset + 4);
    const auto classId   = ReadUnsignedNumberArgument<std::uint8_t>(arguments, offset + 5);
    const auto equipSlot = ReadUnsignedNumberArgument<std::uint16_t>(arguments, offset + 6);
    const auto condition = ReadUnsignedNumberArgument<std::uint32_t>(arguments, offset + 7);
    const auto target    = ReadUnsignedNumberArgument<std::uint32_t>(arguments, offset + 8);
    const auto gil       = ReadUnsignedNumberArgument<std::uint32_t>(arguments, offset + 9);
    if (!package || !slot || !instance || instance->empty() || (*instance)[0] == '0' ||
        !item || !quantity || !quality || !classId || !equipSlot || !condition || !target || !gil)
    {
        return std::nullopt;
    }
    std::uint64_t exact  = 0;
    const auto    parsed = std::from_chars(instance->data(), instance->data() + instance->size(), exact);
    if (parsed.ec != std::errc{} || parsed.ptr != instance->data() + instance->size() || exact == 0)
    {
        return std::nullopt;
    }
    NpcRepairQuote quote;
    quote.packageId          = *package;
    quote.slot               = *slot;
    quote.serverItemId       = exact;
    quote.itemId             = *item;
    quote.quantity           = *quantity;
    quote.quality            = *quality;
    quote.classId            = ClassIdFromValue(*classId);
    quote.equipSlot          = *equipSlot;
    quote.expectedDurability = *condition;
    quote.targetDurability   = *target;
    quote.gil                = *gil;
    return quote;
}

[[nodiscard]] MapLuaRuntimeAction makeNpcRepairItemAction(const lua::LuaCallbackTableRecordedCall& call, bool batch)
{
    constexpr std::size_t kQuoteValues = 10;

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::ItemPackageRepairItemNpc;
    // Invalid NPC arguments retain a refused intent, never a slot-only fallback.
    const std::size_t values = call.arguments.empty() ? 0 : call.arguments.size() - 1;
    if (values == 0 || values % kQuoteValues != 0 || (!batch && values != kQuoteValues))
    {
        return action;
    }
    std::vector<NpcRepairQuote> quotes;
    for (std::size_t offset = 1; offset < call.arguments.size(); offset += kQuoteValues)
    {
        const auto quote = readNpcRepairQuote(call.arguments, offset);
        if (!quote)
        {
            return action;
        }
        quotes.push_back(*quote);
    }
    action.itemPackageId   = quotes.front().packageId;
    action.inventorySlot   = quotes.front().slot;
    action.npcRepairQuotes = std::move(quotes);
    return action;
}

} // namespace

std::optional<MapLuaRuntimeAction> MakePushActionResultAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!targetActorId.has_value())
    {
        return std::nullopt;
    }
    // An absent or nil amount is zero; any other invalid value rejects the call.
    const std::optional<std::uint16_t> amount =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 1, std::uint16_t{ 0 });
    if (!amount.has_value())
    {
        return std::nullopt;
    }
    // The optional crit flag propagates the interrupt bonus. Absence means
    // non-crit; 2, 3 and 4 mark a blocked, parried or evaded swing.
    bool         wasCrit = false;
    std::uint8_t defense = 0;
    if (call.arguments.size() >= 3)
    {
        const auto& third = call.arguments[2];
        if (third.numberValue == 2.0 || third.numberValue == 3.0 || third.numberValue == 4.0)
        {
            defense = static_cast<std::uint8_t>(third.numberValue);
        }
        else
        {
            wasCrit = (third.numberValue != 0.0) || third.boolValue;
        }
    }
    const bool hpAbsorb = call.arguments.size() >= 4 &&
                          (call.arguments[3].numberValue != 0.0 || call.arguments[3].boolValue);
    if (call.arguments.size() > 6 && call.arguments.size() != 10 && call.arguments.size() != 11 && call.arguments.size() != 12)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::PushActionResult;
    action.targetActorId     = *targetActorId;
    action.actionAmount      = *amount;
    action.actionWasCrit     = wasCrit;
    action.actionDefense     = defense;
    action.actionHpAbsorb    = hpAbsorb;
    const bool hasMitigation = call.arguments.size() == 6 || call.arguments.size() == 12;
    if (hasMitigation)
    {
        const auto prevented = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, call.arguments.size() - 1);
        if (!prevented)
        {
            return std::nullopt;
        }
        action.actionAmountMitigated = *prevented;
    }
    if (call.arguments.size() == 5 || call.arguments.size() == 11 || hasMitigation)
    {
        const auto& multiplier = call.arguments[call.arguments.size() - (hasMitigation ? 2 : 1)];
        if (multiplier.type != lua::LuaCallbackArgumentType::Number ||
            !std::isfinite(multiplier.numberValue) || multiplier.numberValue < 0.0)
        {
            return std::nullopt;
        }
        action.actionEnmityModifier = multiplier.numberValue;
    }
    if (call.arguments.size() >= 10)
    {
        const auto effect   = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
        const auto text     = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 5);
        const auto param    = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 6);
        const auto hit      = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 7);
        const auto noDamage = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 8);
        const auto landed   = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 9);
        if (!effect || !text || !param || !hit || *hit == 0 || !noDamage || *noDamage > 1 || !landed || *landed > 1)
        {
            return std::nullopt;
        }
        action.actionHasResultFields = true;
        action.actionEffectId        = *effect;
        action.actionTextId          = *text;
        action.actionParam           = *param;
        action.actionHitNum          = *hit;
        action.actionNoDamage        = *noDamage != 0;
        action.actionLanded          = *landed != 0;
    }
    return action;
}

namespace
{

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSetEventStatusAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::string> conditionName =
        ReadStringArgument(call.arguments, 1);
    std::optional<bool> enabled =
        ReadBooleanArgument(call.arguments, 2);
    std::optional<std::uint8_t> type =
        ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 3);
    if (!actorId.has_value() || !conditionName.has_value() || !enabled.has_value() || !type.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind               = MapLuaRuntimeActionKind::SetEventStatus;
    action.actorId            = *actorId;
    action.eventConditionName = std::move(*conditionName);
    action.eventEnabled       = *enabled;
    action.eventType          = *type;
    return action;
}

// OnSignal reads the first string because it is colon-called.
[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSendSignalAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    for (const lua::LuaCallbackArgument& argument : call.arguments)
    {
        if (argument.type == lua::LuaCallbackArgumentType::String && !argument.stringValue.empty())
        {
            MapLuaRuntimeAction action;
            action.kind       = MapLuaRuntimeActionKind::SendSignal;
            action.signalName = argument.stringValue;
            return action;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeCurrentPartyAddMemberAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> memberActorId =
        ReadActorIdOrNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || !memberActorId.has_value() || *actorId != characterId)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::CurrentPartyAddMember;
    action.actorId       = *actorId;
    action.memberActorId = *memberActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeSetCalamityModeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<bool> enabled = ReadBooleanArgument(call.arguments, 0);
    if (!enabled.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::PlayerSetCalamityMode;
    action.calamityMode = *enabled;
    return action;
}

// reloadGlobal gives the path alone. reloadScript gives the command name first;
// it is carried in the action message, and the apply replies to the caller
// under that name.
[[nodiscard]] std::optional<MapLuaRuntimeAction> makeReloadScriptFileAction(
    const lua::LuaCallbackTableRecordedCall& call,
    bool                                     namesCommand)
{
    std::optional<std::string> commandName;
    if (namesCommand)
    {
        commandName = ReadStringArgument(call.arguments, 0);
        if (!commandName.has_value() || commandName->empty())
        {
            return std::nullopt;
        }
    }
    std::optional<std::string> scriptPath = ReadStringArgument(call.arguments, namesCommand ? 1 : 0);
    if (!scriptPath.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::ReloadScriptFile;
    action.reloadScriptPath = std::move(*scriptPath);
    if (commandName.has_value())
    {
        action.message = std::move(*commandName);
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeRunEventFunctionAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::string> functionName =
        ReadStringArgument(call.arguments, 0);
    if (!functionName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::RunEventFunction;
    action.eventFunctionName = std::move(*functionName);
    AppendRuntimeActionParameters(action, call.arguments, 1);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeKickEventAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::string> eventName =
        ReadStringArgument(call.arguments, 1);
    if (!actorId.has_value() || !eventName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::KickEvent;
    action.actorId   = *actorId;
    action.eventName = std::move(*eventName);
    action.eventType = 5;
    AppendRuntimeActionParameters(action, call.arguments, 2);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeKickCommandEventAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::string> eventName =
        ReadStringArgument(call.arguments, 1);
    if (!actorId.has_value() || !eventName.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::KickCommandEvent;
    action.actorId   = *actorId;
    action.eventName = std::move(*eventName);
    AppendRuntimeActionParameters(action, call.arguments, 2);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> makeEndEventAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (!call.arguments.empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::EndEvent;
    return action;
}

void applyRecordedRuntimeActions(
    MapLuaRuntimeStatus&                                  status,
    const std::vector<lua::LuaCallbackTableRecordedCall>& recordedCalls,
    const std::vector<MapLuaStaticActorEntry>&            staticActors,
    const MobSpawnPoints&                                 mobSpawnPoints,
    CharacterCore*                                        character                        = nullptr,
    std::uint64_t                                         statusExpectedInstanceGeneration = 0,
    std::uint64_t                                         statusExpectedSessionGeneration  = 0,
    std::uint64_t                                         expectedEntityIdentity           = 0,
    bool                                                  statusUpdateHasIdentity          = false,
    bool                                                  resolverOwned                    = false)
{
    for (const lua::LuaCallbackTableRecordedCall& call : recordedCalls)
    {
        if (std::optional<MapLuaRuntimeAction> guildleveAction =
                MakeGuildleveRuntimeAction(call);
            guildleveAction.has_value())
        {
            status.runtimeActions.push_back(std::move(*guildleveAction));
            continue;
        }

        std::optional<MapLuaRuntimeAction> action;
        bool                               matched = true;
        if (call.name == kSendMessageFunction)
        {
            action = makeSendMessageAction(call, status.characterId);
        }
        else if (call.name == kSendGameMessageFunction)
        {
            action = makeSendGameMessageAction(call);
        }
        else if (call.name == kSendKeyItemObtainedFunction)
        {
            action = makeKeyItemObtainedAction(call);
        }
        else if (call.name == kBroadcastGameMessageFunction)
        {
            action = makeSendGameMessageAction(call);
            if (action.has_value())
            {
                action->kind = MapLuaRuntimeActionKind::BroadcastGameMessage;
            }
        }
        else if (call.name == kSendGameMessageCustomSenderFunction)
        {
            action = makeCustomSenderGameMessageAction(call);
        }
        else if (call.name == kSendGameMessageLocalizedDisplayNameFunction)
        {
            action = makeDisplayIdSenderGameMessageAction(call);
        }
        else if (call.name == kSendUserDataFunction)
        {
            action = makeSendUserDataAction(call);
        }
        else if (call.name == kItemPackageAddItemFunction)
        {
            action = MakeItemPackageAddItemAction(call);
        }
        else if (call.name == kItemPackageAddItemsFunction)
        {
            action = MakeItemPackageAddItemsAction(call);
        }
        else if (call.name == kItemPackageRemoveItemFunction)
        {
            action = MakeItemPackageRemoveItemAction(call);
        }
        else if (call.name == kItemPackageRemoveItemAtSlotFunction)
        {
            action = MakeItemPackageRemoveItemAtSlotAction(call);
        }
        else if (call.name == kItemPackageRepairItemFunction)
        {
            action = MakeItemPackageRepairItemAction(call);
        }
        else if (call.name == "openWorldCoffer")
        {
            const std::optional<std::uint32_t> cofferActorId =
                ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 0, 0U);
            if (cofferActorId.has_value())
            {
                MapLuaRuntimeAction open;
                open.kind    = MapLuaRuntimeActionKind::PlayerOpenWorldCoffer;
                open.actorId = *cofferActorId;
                action       = open;
            }
        }
        else if (call.name == "useFood")
        {
            action = MakeOwnedFoodAction(call);
        }
        else if (call.name == kItemPackageRepairItemNpcFunction)
        {
            action = makeNpcRepairItemAction(call, false);
        }
        else if (call.name == kItemPackageRepairItemsNpcFunction)
        {
            action = makeNpcRepairItemAction(call, true);
        }
        else if (call.name == kItemPackagePurchaseItemFunction)
        {
            action = MakeItemPackagePurchaseItemAction(call);
        }
        else if (call.name == kEquipmentSetFunction)
        {
            action = MakeEquipmentSetAction(call);
        }
        else if (call.name == kSetHpFunction)
        {
            // Roster setHP calls include the owner id before the value.
            action = call.arguments.size() >= 2 && status.hook != MapLuaHookKind::GmCommand
                         ? MakeContentActorSetHpAction(call)
                         : MakePlayerSetHpAction(call, status.characterId);
        }
        else if (call.name == kSetMaxHpFunction)
        {
            action = MakePlayerSetHpAction(call, status.characterId);
            if (action.has_value())
            {
                action->kind = MapLuaRuntimeActionKind::PlayerSetMaxHp;
            }
        }
        else if (call.name == kSetMpFunction)
        {
            action = MakePlayerSetResourceAction(
                call,
                status.characterId,
                MapLuaRuntimeActionKind::PlayerSetMp);
        }
        else if (call.name == kSetMaxMpFunction)
        {
            action = MakePlayerSetResourceAction(
                call,
                status.characterId,
                MapLuaRuntimeActionKind::PlayerSetMaxMp);
        }
        else if (call.name == kSetTpFunction)
        {
            action = MakePlayerSetResourceAction(
                call,
                status.characterId,
                MapLuaRuntimeActionKind::PlayerSetTp);
        }
        else if (call.name == kSetClassJobFunction)
        {
            action = MakePlayerSetClassJobAction(call);
        }
        else if (call.name == kSetGrandCompanyFunction)
        {
            action = MakePlayerSetGrandCompanyAction(call, status.characterId);
        }
        else if (call.name == kInductGrandCompanyRecruitFunction)
        {
            action = MakePlayerInductGrandCompanyRecruitAction(call, status.characterId);
        }
        else if (call.name == kChangeJobFunction)
        {
            action = MakePlayerChangeJobAction(call);
        }
        else if (call.name == kSetBonusPointAllocationFunction)
        {
            action = MakePlayerSetBonusPointAllocationAction(call);
        }
        else if (call.name == kResetBonusPointAllocationFunction)
        {
            action.emplace().kind = MapLuaRuntimeActionKind::PlayerResetBonusPointAllocation;
        }
        else if (call.name == kRaiseFunction)
        {
            action = MakePlayerRaiseAction(call, status.characterId);
        }
        else if (call.name == kOfferRaiseFunction)
        {
            action = MakePlayerOfferRaiseAction(call);
        }
        else if (call.name == kResetRecastsFunction)
        {
            action = MakePlayerTargetOnlyAction(call, status.characterId, MapLuaRuntimeActionKind::PlayerResetRecasts);
        }
        else if (call.name == kResolveRaiseOfferFunction || call.name == kResolvePartyTeleportOfferFunction)
        {
            const auto variation = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
            const auto answer    = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            if (call.arguments.size() == 2U && variation && answer)
            {
                MapLuaRuntimeAction resolve;
                resolve.kind                  = call.name == kResolveRaiseOfferFunction
                                                    ? MapLuaRuntimeActionKind::PlayerResolveRaiseOffer
                                                    : MapLuaRuntimeActionKind::PlayerResolvePartyTeleportOffer;
                resolve.actorId               = status.characterId;
                resolve.confirmationVariation = *variation;
                resolve.confirmationAnswer    = *answer;
                action                        = resolve;
            }
        }
        else if (call.name == kReturnHomeFunction)
        {
            MapLuaRuntimeAction returnHomeAction;
            returnHomeAction.kind    = MapLuaRuntimeActionKind::PlayerReturnHome;
            returnHomeAction.actorId = status.characterId;
            action                   = returnHomeAction;
        }
        else if (call.name == kSetHomePointFunction)
        {
            // Applied immediately to the mutable session.
            ApplySetHomePoint(call, character);
            matched = false;
        }
        else if (call.name == kSetHomePointInnFunction)
        {
            // Applied immediately to the mutable session.
            ApplySetHomePointInn(call, character);
            matched = false;
        }
        else if (call.name == kUnlockAetheryteNodeFunction)
        {
            // Applied immediately to the mutable session.
            ApplyUnlockAetheryteNode(call, character);
            matched = false;
        }
        else if (call.name == "setBoundaryCircle" || call.name == "setBoundaryRect" || call.name == "setBoundaryLine" || call.name == "clearBoundaries")
        {
            const auto area       = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
            const auto generation = ReadUnsignedNumberArgument<std::uint64_t>(call.arguments, 1);
            const bool clear      = call.name == "clearBoundaries";
            const bool circle     = call.name == "setBoundaryCircle";
            const auto x          = clear ? std::optional<double>{ 0.0 } : ReadNumberArgument(call.arguments, 2);
            const auto z          = clear ? std::optional<double>{ 0.0 } : ReadNumberArgument(call.arguments, 3);
            const auto a          = clear ? std::optional<double>{ 0.0 } : ReadNumberArgument(call.arguments, 4);
            const auto b          = clear || circle ? std::optional<double>{ 0.0 } : ReadNumberArgument(call.arguments, 5);
            if (area && generation && *generation != 0 && x && z && a && b &&
                std::isfinite(*x) && std::isfinite(*z) && std::isfinite(*a) && std::isfinite(*b))
            {
                MapLuaRuntimeAction boundary;
                boundary.kind                         = MapLuaRuntimeActionKind::ContentAreaBattleBoundary;
                boundary.contentAreaId                = *area;
                boundary.battleBoundaryAreaGeneration = *generation;
                boundary.battleBoundary               = { clear ? BattleBoundaryKind::None : circle                       ? BattleBoundaryKind::Circle
                                                                                         : call.name == "setBoundaryRect" ? BattleBoundaryKind::Rectangle
                                                                                                                          : BattleBoundaryKind::Line,
                                                          *x,
                                                          *z,
                                                          *a,
                                                          *b };
                action                                = std::move(boundary);
            }
        }
        else if (ContentTrustHintKindOf(call.name).has_value())
        {
            action = MakeContentAreaTrustHintAction(call);
        }
        else if (call.name == kPushActionResultFunction)
        {
            action = MakePushActionResultAction(call);
        }
        else if (call.name == "purchaseCraftingFacility")
        {
            const auto provider = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
            const auto tier     = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
            if (provider.has_value() && tier.has_value())
            {
                MapLuaRuntimeAction purchase;
                purchase.kind                = MapLuaRuntimeActionKind::CraftingFacilityPurchase;
                purchase.contentActorClassId = *provider;
                purchase.statusTier          = *tier;
                action                       = purchase;
            }
        }
        else if (call.name == kSetCraftingOrbFunction)
        {
            action = MakeCraftingOrbAction(call);
        }
        else if (call.name == kPlayCraftingStepResultFunction)
        {
            action = MakeCraftingStepResultAction(call);
        }
        else if (call.name == kPlayCraftingCompletionFunction)
        {
            action = MakeCraftingCompletionAction(call);
        }
        else if (call.name == kAddStatusEffectFunction)
        {
            action = MakeStatusEffectAddAction(call, status.characterId);
        }
        else if (call.name == kRemoveStatusEffectFunction)
        {
            action = MakeStatusEffectRemoveAction(call, status.characterId);
        }
        else if (call.name == kReplaceEffectFunction)
        {
            action = MakeStatusEffectReplaceAction(call);
        }
        else if (call.name == kDoPlayerMoveInZoneFunction)
        {
            action = MakeWorldManagerMoveInZoneAction(call);
        }
        else if (call.name == kDoZoneChangeFunction)
        {
            action = MakeWorldManagerZoneChangeAction(call);
        }
        else if (call.name == kDoZoneChangeContentFunction)
        {
            action = MakeWorldManagerZoneChangeContentAction(call);
        }
        else if (call.name == kJailPlayerFunction)
        {
            action = MakeWorldManagerPlayerAction(call, MapLuaRuntimeActionKind::WorldManagerJailPlayer);
        }
        else if (call.name == kPardonPlayerFunction)
        {
            action = MakeWorldManagerPlayerAction(call, MapLuaRuntimeActionKind::WorldManagerPardonPlayer);
        }
        else if (call.name == kSetPlayerLevelFunction)
        {
            action = MakeWorldManagerSetPlayerLevelAction(call);
        }
        else if (call.name == kToggleImmortalFunction)
        {
            action = MakeWorldManagerPlayerAction(call, MapLuaRuntimeActionKind::WorldManagerToggleImmortal);
        }
        else if (call.name == kToggleGmBadgeFunction)
        {
            action = MakeWorldManagerPlayerAction(call, MapLuaRuntimeActionKind::WorldManagerToggleGmBadge);
        }
        else if (call.name == kWarpToPublicAreaFunction)
        {
            action = MakeWorldManagerWarpToPublicAreaAction(call);
        }
        else if (call.name == kWarpToPrivateAreaFunction)
        {
            action = MakeWorldManagerWarpToPrivateAreaAction(call);
        }
        else if (call.name == kWarpToAetheryteFunction)
        {
            action = MakeWorldManagerWarpToAetheryteAction(call);
        }
        else if (call.name == kReleasePlayerFunction)
        {
            action = MakeWorldManagerReleasePlayerAction(call);
        }
        else if (call.name == kWarpToActorFunction)
        {
            action = MakeWorldManagerWarpToActorAction(call);
        }
        else if (call.name == kMovePlayerToActorFunction)
        {
            action = MakeWorldManagerMovePlayerToActorAction(call);
        }
        else if (call.name == kGmBehestFunction &&
                 status.hook == MapLuaHookKind::GmCommand)
        {
            action = MakeWorldManagerGmBehestAction(call);
        }
        else if (call.name == kGmAcceptGuildleveFunction &&
                 status.hook == MapLuaHookKind::GmCommand)
        {
            action = MakeWorldManagerGmGuildleveAction(call, MapLuaRuntimeActionKind::WorldManagerGmAcceptGuildleve);
        }
        else if (call.name == kGmRestoreAllowanceFunction &&
                 status.hook == MapLuaHookKind::GmCommand)
        {
            action = MakeWorldManagerGmGuildleveAction(call, MapLuaRuntimeActionKind::WorldManagerGmRestoreGuildleveAllowance);
        }
        else if (call.name == kSpawnActorFunction &&
                 status.hook == MapLuaHookKind::GmCommand)
        {
            action = MakeWorldManagerSpawnActorAction(call);
        }
        else if (call.name == kDespawnActorFunction)
        {
            action = MakeWorldManagerActorAction(
                call,
                MapLuaRuntimeActionKind::WorldManagerDespawnActor);
        }
        else if (call.name == kSetActorStateFunction)
        {
            action = MakeWorldManagerSetActorStateAction(call);
        }
        else if (call.name == kSpawnAmbientMobFunction)
        {
            action = MakeWorldManagerAmbientMobAction(
                call,
                MapLuaRuntimeActionKind::WorldManagerSpawnAmbientMob);
        }
        else if (call.name == kDespawnAmbientMobFunction)
        {
            action = MakeWorldManagerAmbientMobAction(
                call,
                MapLuaRuntimeActionKind::WorldManagerDespawnAmbientMob);
        }
        else if (call.name == kWarpToPositionFunction)
        {
            action = MakeWorldManagerWarpToPositionAction(call);
        }
        else if (IsWorldServiceRequestFunction(call.name))
        {
            action = MakeWorldServiceRequestAction(call);
        }
        else if (call.name == kSetPartySignFunction)
        {
            action = MakePlayerSetPartySignAction(call);
        }
        else if (call.name == kSetQuestGraphicFunction)
        {
            action = MakeSetQuestGraphicAction(call);
        }
        else if (call.name == kPlayBgAnimationFunction)
        {
            action = MakePlayBgAnimationAction(call);
        }
        else if (call.name == kQuestTransitionFunction)
        {
            action = MakeQuestTransitionAction(call, staticActors);
        }
        else if (call.name == kQuestSettleFunction)
        {
            action = MakeQuestOutcomeAction(call, staticActors);
        }
        else if (call.name == kQuestNextPhaseFunction ||
                 call.name == kContentAreaSetQuestPhaseFunction)
        {
            // Content and quest phase calls share the NextPhase action.
            action = MakeQuestNextPhaseAction(call, staticActors);
        }
        else if (call.name == kQuestSetQuestFlagFunction)
        {
            action = MakeQuestSetFlagAction(call, staticActors);
        }
        else if (call.name == kQuestIncCounterFunction)
        {
            action = MakeQuestIncCounterAction(call, staticActors);
        }
        else if (call.name == kQuestSetCounterFunction)
        {
            action = MakeQuestSetCounterAction(call, staticActors);
        }
        else if (call.name == kPlayerSetQuestFlagFunction)
        {
            action = MakeQuestSetFlagAction(call, staticActors, true);
        }
        else if (call.name == kPlayerSetQuestCounterFunction)
        {
            action = MakeQuestSetCounterAction(call, staticActors, true);
        }
        else if (call.name == kQuestClearQuestDataFunction)
        {
            action = MakeQuestClearDataAction(call, staticActors);
        }
        else if (call.name == kQuestClearQuestFlagsFunction)
        {
            action = MakeQuestClearFlagsAction(call, staticActors);
        }
        else if (call.name == kQuestNewNpcLsMsgFunction)
        {
            action = MakeQuestNewNpcLsMsgAction(call, staticActors);
        }
        else if (call.name == kQuestReadNpcLsMsgFunction)
        {
            action = MakeQuestNpcLsStepAction(
                call,
                staticActors,
                MapLuaRuntimeActionKind::QuestReadNpcLsMsg);
        }
        else if (call.name == kQuestEndNpcLsMsgsFunction)
        {
            action = MakeQuestNpcLsStepAction(
                call,
                staticActors,
                MapLuaRuntimeActionKind::QuestEndNpcLsMsgs);
        }
        else
        {
            matched = false;
        }
        // Keep this as a separate chain; MSVC rejects the combined dispatch depth.
        bool matchedSecond = true;
        if (action.has_value() ||
            (call.name == kSpawnActorFunction && status.hook == MapLuaHookKind::GmCommand))
        {
            // The first chain already matched this call.
        }
        else if (call.name == "publishSavedLocalGuildleve")
        {
            const auto    slot       = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
            const auto    id         = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            const auto    variant    = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 2);
            const auto    text       = ReadStringArgument(call.arguments, 3);
            const auto    remaining  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
            std::uint64_t generation = 0;
            const auto    parsed     = text ? std::from_chars(text->data(), text->data() + text->size(), generation) : std::from_chars_result{};
            if (resolverOwned && call.arguments.size() == 5 && slot && *slot < 8 && id && *id != 0 &&
                variant && *variant >= 1 && *variant <= 4 && text && parsed.ec == std::errc{} &&
                parsed.ptr == text->data() + text->size() && generation != 0 && *text == std::to_string(generation) && remaining && *remaining != 0)
            {
                MapLuaRuntimeAction presentation;
                presentation.kind                = MapLuaRuntimeActionKind::SavedLocalGuildlevePresentation;
                presentation.savedLocalGuildleve = CharacterLocalGuildleve{ *slot, *id, false, false, CharacterLocalGuildleveAttempt{ *variant, generation, CharacterLocalGuildleveAttempt::State::Accepted, *remaining } };
                action                           = std::move(presentation);
            }
        }
        else if (call.name == "publishSavedGuildleve")
        {
            const auto                                 slot    = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 0);
            const auto                                 id      = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
            const auto                                 attempt = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 2);
            std::array<std::optional<std::uint8_t>, 4> aims;
            for (std::size_t index = 0; index < aims.size(); ++index)
            {
                aims[index] = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, index + 3);
            }
            const auto gil = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 7);
            const auto exp = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 8);
            // A history bonus leve carries its reward percent as a tenth argument.
            const auto bonus = call.arguments.size() == 10 ? ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 9) : std::optional<std::uint8_t>(0);
            if (resolverOwned && (call.arguments.size() == 9 || call.arguments.size() == 10) && slot && *slot < 8 && id && *id != 0 && attempt && *attempt != 0 && gil && exp && bonus &&
                std::all_of(aims.begin(), aims.end(), [](const auto& aim)
                            {
                                return aim.has_value();
                            }))
            {
                MapLuaRuntimeAction presentation;
                presentation.kind = MapLuaRuntimeActionKind::SavedGuildlevePresentation;
                CharacterRegionalGuildleve journal{ *slot, *id, false, false };
                journal.attemptCount        = *attempt;
                journal.aimTargets          = { *aims[0], *aims[1], *aims[2], *aims[3] };
                journal.rewardGil           = *gil;
                journal.rewardExp           = *exp;
                journal.historyBonus        = *bonus;
                presentation.guildleveIndex = *slot;
                presentation.guildleveId    = *id;
                presentation.savedGuildleve = journal;
                action                      = std::move(presentation);
            }
        }
        else if (call.name == "publishClearedGuildleves")
        {
            MapLuaRuntimeAction presentation;
            presentation.kind = MapLuaRuntimeActionKind::ClearedGuildlevePresentation;
            bool valid        = resolverOwned && !call.arguments.empty() && call.arguments.size() <= 8;
            for (std::size_t index = 0; valid && index < call.arguments.size(); ++index)
            {
                const auto slot = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, index);
                valid           = slot && *slot < 8 &&
                                  std::find(presentation.clearedGuildleveSlots.begin(), presentation.clearedGuildleveSlots.end(), *slot) == presentation.clearedGuildleveSlots.end();
                if (valid)
                {
                    presentation.clearedGuildleveSlots.push_back(*slot);
                }
            }
            if (valid)
            {
                action = std::move(presentation);
            }
        }
        else if (call.name == kPlayerAddQuestFunction)
        {
            action = MakePlayerAddQuestAction(call, staticActors);
        }
        else if (call.name == kPlayerCompleteQuestFunction)
        {
            action = MakePlayerCompleteQuestAction(call, staticActors);
        }
        else if (call.name == kPlayerAbandonQuestFunction)
        {
            action = MakePlayerAbandonQuestAction(call, staticActors);
        }
        else if (call.name == kPlayerRemoveCompletedQuestFunction)
        {
            action = MakePlayerRemoveCompletedQuestAction(call, staticActors);
        }
        else if (call.name == "publishSynthesisExperience")
        {
            const auto token = ReadStringArgument(call.arguments, 0);
            if (call.arguments.size() == 1 && token && !token->empty())
            {
                MapLuaRuntimeAction presentation;
                presentation.kind           = MapLuaRuntimeActionKind::SynthesisExperiencePresentation;
                presentation.synthesisToken = *token;
                action                      = std::move(presentation);
            }
        }
        else if (call.name == kPlayerAddExpFunction)
        {
            // Roster EXP is accepted only for the session character.
            const std::optional<std::uint32_t> addExpOwner =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            // A boolean second argument is the self call's reward flag.
            if (addExpOwner.has_value() && *addExpOwner == status.characterId &&
                call.arguments.size() >= 2 && !ReadBooleanArgument(call.arguments, 1))
            {
                action = MakeRosterPlayerAddExpAction(call);
            }
            else
            {
                action = MakePlayerAddExpAction(call);
            }
        }
        else if (call.name == "releaseCofferLoot")
        {
            const auto itemIds = ReadUnsignedNumberTableArgument<std::uint32_t>(call.arguments, 0);
            if (call.arguments.size() == 1 && itemIds && !itemIds->empty())
            {
                MapLuaRuntimeAction release;
                release.kind         = MapLuaRuntimeActionKind::PlayerReleaseCofferLoot;
                release.batchItemIds = *itemIds;
                action               = std::move(release);
            }
        }
        else if (call.name == "sendGuildleveLine")
        {
            const auto textId = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
            if (call.arguments.size() == 1 && textId)
            {
                MapLuaRuntimeAction line;
                line.kind   = MapLuaRuntimeActionKind::PlayerSendGuildleveLine;
                line.textId = *textId;
                action      = std::move(line);
            }
        }
        else if (call.name == "sendGuildleveAttention")
        {
            const auto textId = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
            const auto count  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            if (call.arguments.size() == 2 && textId && count)
            {
                MapLuaRuntimeAction toast;
                toast.kind     = MapLuaRuntimeActionKind::PlayerSendGuildleveAttention;
                toast.textId   = *textId;
                toast.quantity = *count;
                action         = std::move(toast);
            }
        }
        else if (call.name == "claimCaravanReward")
        {
            MapLuaRuntimeAction claim;
            claim.kind = MapLuaRuntimeActionKind::PlayerClaimCaravanReward;
            // The optional flag limits the payment to failure greens.
            const auto greensOnly = ReadBooleanArgument(call.arguments, 0);
            if (call.arguments.empty() || (call.arguments.size() == 1 && greensOnly))
            {
                claim.actorId           = status.characterId;
                claim.caravanGreensOnly = greensOnly.value_or(false);
            }
            action = std::move(claim);
        }
        else if (call.name == kSetFavoredAetheryteFunction)
        {
            action = MakePlayerSetFavoredAetheryteAction(call, status.characterId);
        }
        else if (call.name == kPlayerSetVarFunction)
        {
            action = MakePlayerSetVarAction(call, status.characterId);
        }
        else if (call.name == kPlayerIncrementVarFunction)
        {
            action = MakePlayerIncrementVarAction(call, status.characterId);
        }
        else if (call.name == kPlayerSetVarExpirationFunction)
        {
            action = MakePlayerSetVarExpirationAction(call, status.characterId);
        }
        else if (call.name == kPlayerClearVarsWithPrefixFunction)
        {
            action = MakePlayerClearVarsWithPrefixAction(call, status.characterId);
        }
        else if (call.name == kPlayerSetLocalVarFunction)
        {
            action = MakePlayerSetLocalVarAction(call);
        }
        else if (call.name == kGraphicChangeFunction)
        {
            action = MakePlayerGraphicChangeAction(
                call,
                status.characterId,
                status.hook == MapLuaHookKind::GmCommand);
        }
        else if (call.name == kSendAppearanceFunction)
        {
            action = MakePlayerSendAppearanceAction(
                call,
                status.characterId,
                status.hook == MapLuaHookKind::GmCommand);
        }
        else if (call.name == kSetEventStatusFunction)
        {
            action = makeSetEventStatusAction(call);
        }
        else if (call.name == kCreateDirectorFunction)
        {
            action = MakeZoneCreateDirectorAction(call);
        }
        else if (call.name == kCreateGuildleveDirectorFunction)
        {
            action = call.arguments.size() == 5
                         ? MakeZoneCreateGuildleveDirectorAction(call)
                         : std::nullopt;
            if (!action.has_value())
            {
                MapLuaRuntimeAction invalid;
                invalid.kind = MapLuaRuntimeActionKind::InvalidGuildleveCall;
                action       = invalid;
            }
        }
        else if (call.name == kCreateGuildleveContentAreaFunction)
        {
            action = MakeZoneCreateGuildleveContentAreaAction(call);
            if (!action.has_value())
            {
                MapLuaRuntimeAction invalid;
                invalid.kind = MapLuaRuntimeActionKind::InvalidGuildleveCall;
                action       = invalid;
            }
        }
        else if (call.name == kCreateContentAreaFunction)
        {
            action = MakeZoneCreateContentAreaAction(call);
        }
        else if (call.name == kCreatePartyContentAreaFunction)
        {
            action = MakeZoneCreatePartyContentAreaAction(call);
        }
        else if (call.name == kSpawnActorFunction)
        {
            action = MakeContentAreaSpawnActorAction(call);
        }
        else if (call.name == kSpawnBattleNpcByIdFunction)
        {
            action = MakeContentAreaSpawnBattleNpcAction(call, mobSpawnPoints);
        }
        else if (call.name == kOnSignalFunction)
        {
            action = makeSendSignalAction(call);
        }
        else if (call.name == kEngageContentBattleNpcFunction)
        {
            action = MakeContentAreaEngageBattleNpcAction(call, mobSpawnPoints);
        }
        else if (call.name == kMoveToFunction)
        {
            action = MakeContentActorMoveToAction(call);
        }
        else if (call.name == kAddBaseEnmityFunction)
        {
            action = MakeContentActorAddBaseEnmityAction(call);
        }
        else if (call.name == kEnmityCutFunction)
        {
            if (resolverOwned && status.hook == MapLuaHookKind::BattleCommand &&
                status.battleCommandEnmityCutMax != 0U)
            {
                action = MakeContentActorEnmityCutAction(call, status.battleCommandEnmityCutMax);
                if (!action.has_value())
                {
                    // An out-of-range cut stays counted so the command is refused.
                    MapLuaRuntimeAction invalid;
                    invalid.kind = MapLuaRuntimeActionKind::ContentActorEnmityCut;
                    action       = invalid;
                }
            }
        }
        else if (call.name == kContentFinishedFunction)
        {
            action = MakeContentAreaContentFinishedAction(call);
        }
        else if (call.name == kContentFailedFunction)
        {
            action = MakeContentAreaContentFailedAction(call);
        }
        else if (call.name == kChangeMusicFunction || call.name == kResetMusicFunction)
        {
            action = MakePlayerChangeMusicAction(call);
            if (action.has_value() && call.name == kResetMusicFunction)
            {
                action->musicTrackMode = protocol::map::kSetMusicEffectFadeIn;
                action->resetMusic     = true;
            }
        }
        else if (call.name == kBlockInformationRequestsFunction)
        {
            action = MakePlayerBlockInformationRequestsAction(call);
        }
        else if (call.name == kPlayAnimationFunction && call.arguments.size() == 2)
        {
            action = MakeContentActorPlayAnimationAction(call);
        }
        else if (call.name == kPlayAnimationFunction)
        {
            action = MakePlayerPlayAnimationAction(call);
        }
        else if (call.name == kSetNpcLinkshellStateFunction)
        {
            action = MakePlayerSetNpcLinkshellStateAction(call);
        }
        else if (call.name == kSimulateBattleNpcKillFunction)
        {
            action = MakePlayerSimulateBattleNpcKillAction(call);
        }
        else if (call.name == kSetCalamityModeFunction && status.hook == MapLuaHookKind::GmCommand)
        {
            action = makeSetCalamityModeAction(call);
        }
        else if (call.name == kReloadGlobalFunction)
        {
            action = makeReloadScriptFileAction(call, false);
        }
        else if (call.name == kReloadScriptFunction && status.hook == MapLuaHookKind::GmCommand)
        {
            action = makeReloadScriptFileAction(call, true);
        }
        else if (call.name == kLogoutFunction)
        {
            action = MakePlayerLogoutAction();
        }
        else if (call.name == kQuitGameFunction)
        {
            action = MakePlayerQuitGameAction();
        }
        else if (call.name == kSetAwayFunction)
        {
            action = MakePlayerSetAwayAction(call);
        }
        else if (call.name == kSetGearHiddenFunction)
        {
            action = MakePlayerSetGearHiddenAction(call);
        }
        else if (call.name == kSetActionQueueEnabledFunction)
        {
            action = MakePlayerSetActionQueueEnabledAction(call);
        }
        else if (call.name == kDisengageFunction)
        {
            action = MakePlayerDisengageAction();
        }
        else if (call.name == kEngageFunction)
        {
            // The owner-threaded form engages a roster actor.
            const std::optional<std::uint32_t> engageOwner =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            if (engageOwner.has_value() && *engageOwner != 0 && call.arguments.size() >= 2)
            {
                action = MakeContentActorEngageAction(call);
            }
            else
            {
                action = MakePlayerEngageAction(call);
            }
        }
        else if (call.name == kClearEnmityFunction)
        {
            action = MakeContentActorClearEnmityAction(call);
        }
        else if (call.name == kSetAttackableFunction)
        {
            action = MakeContentActorSetAttackableAction(call);
        }
        else if (call.name == kSetSubStatModeFunction)
        {
            action = MakeContentActorSetSubStatModeAction(call);
        }
        else if (call.name == kSetSubStatGuardFunction)
        {
            action = MakeContentActorSetSubStatGuardAction(call);
        }
        else if (call.name == kSetChantFunction)
        {
            action = MakeContentActorSetChantAction(call);
        }
        else if (call.name == kAddAutoAttackFunction)
        {
            action = MakeContentActorAddAutoAttackAction(call);
        }
        else if (call.name == kClearAutoAttacksFunction)
        {
            action = MakeContentActorClearAutoAttacksAction(call);
        }
        else if (call.name == kWarpFunction)
        {
            action = MakeContentActorWarpAction(call);
        }
        else if (call.name == kSetTargetableFunction)
        {
            action = MakeContentActorSetTargetableAction(call);
        }
        else if (call.name == kRefreshMapMarkerFunction)
        {
            action = MakeContentActorRefreshMapMarkerAction(call);
        }
        else if (call.name == kRemoveEnmityFunction)
        {
            action = MakeContentActorRemoveEnmityAction(call);
        }
        else if (call.name == kPlayActionFunction)
        {
            action = MakeContentActorPlayActionAction(call);
        }
        else if (call.name == kChangeStateFunction)
        {
            if (call.arguments.size() == 1)
            {
                action = MakePlayerChangeStateAction(call);
            }
            else
            {
                // Roster calls prepend the owner id; the owner's own actor
                // id routes to the player arm (setMod precedent), else the
                // content-actor apply would abort the batch.
                const std::optional<std::uint32_t> changeStateOwner =
                    ReadActorIdOrNumberArgument(call.arguments, 0);
                if (changeStateOwner.has_value() && *changeStateOwner != 0 &&
                    *changeStateOwner == status.characterId)
                {
                    const std::optional<std::uint32_t> ownerActorState =
                        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
                    if (ownerActorState.has_value())
                    {
                        MapLuaRuntimeAction playerAction;
                        playerAction.kind       = MapLuaRuntimeActionKind::PlayerChangeState;
                        playerAction.actorState = *ownerActorState;
                        action                  = playerAction;
                    }
                }
                else
                {
                    action = MakeActorChangeStateAction(call);
                }
            }
        }
        else if (call.name == kSetBattleModeFunction)
        {
            action = MakePlayerSetBattleModeAction(call);
        }
        else if (call.name == "setMobMod")
        {
            action = MakeContentActorSetModAction(call);
            if (action.has_value())
            {
                action->kind = MapLuaRuntimeActionKind::ContentActorSetMobMod;
            }
        }
        else if (call.name == kSetModFunction)
        {
            // SetMod routes by its recorded owner actor id.
            const std::optional<std::uint32_t> setModOwner =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            if (status.hook == MapLuaHookKind::GmCommand)
            {
                action = MakePlayerSetModAction(call, status.characterId);
            }
            else if (call.arguments.size() >= 3 && setModOwner.has_value() &&
                     *setModOwner != 0 && *setModOwner != status.characterId)
            {
                action = MakeContentActorSetModAction(call);
            }
            else
            {
                action = MakePlayerSetModAction(call, status.characterId);
            }
        }
        else if (call.name == kUseSkillAtFunction)
        {
            action = MakeContentActorUseSkillAtAction(call);
        }
        else if (call.name == kDoEmoteFunction)
        {
            action = MakePlayerDoEmoteAction(call);
        }
        else if (call.name == kSetLoginDreamFunction)
        {
            action = MakePlayerSetLoginDreamAction(call);
        }
        else if (call.name == kSetMountStateFunction)
        {
            action = MakePlayerSetMountStateAction(call);
        }
        else if (call.name == kChangeSpeedFunction)
        {
            action = MakePlayerChangeSpeedAction(call);
        }
        else if (call.name == "setMovementSpeed")
        {
            MapLuaRuntimeAction speed;
            speed.kind       = MapLuaRuntimeActionKind::PlayerSetMovementSpeed;
            const auto value = ReadNumberArgument(call.arguments, 0);
            if (value.has_value())
            {
                speed.movementSpeed = static_cast<float>(*value);
            }
            if (call.arguments.empty() || value.has_value())
            {
                action = speed;
            }
        }
        else if (call.name == kStartChocoboRentalFunction)
        {
            action = MakePlayerStartChocoboRentalAction(call);
        }
        else if (call.name == kSetChocoboAppearanceFunction)
        {
            action = MakePlayerSetChocoboAppearanceAction(call);
        }
        else if (call.name == kSetSNpcFunction)
        {
            action = MakePlayerSetSNpcAction(call);
        }
        else if (call.name == kSetSNpcNicknameFunction)
        {
            action = MakePlayerSetSNpcNicknameAction(call);
        }
        else if (call.name == kGrantNpcLinkshellFunction)
        {
            action = MakePlayerGrantNpcLinkshellAction(call);
        }
        else if (call.name == kLearnCommandFunction)
        {
            action = MakePlayerLearnCommandAction(call);
        }
        else if (call.name == kExaminePlayerFunction)
        {
            action = MakePlayerExamineAction(call, status.characterId);
        }
        else if (call.name == kChangeEquipmentFunction)
        {
            action = MakePlayerChangeEquipmentAction(call);
        }
        else if (call.name == kEquipAbilityFunction)
        {
            action = MakePlayerEquipAbilityAction(call);
        }
        else if (call.name == kChangeWeatherFunction)
        {
            action = MakeZoneChangeWeatherAction(call);
        }
        else if (call.name == kSetDalamudFunction)
        {
            action = MakeZoneSetDalamudAction(call);
        }
        else if (call.name == kAddDirectorFunction)
        {
            action = MakeAddDirectorAction(call);
        }
        else if (call.name == kSetLoginDirectorFunction)
        {
            action = MakeSetLoginDirectorAction(call);
        }
        else if (call.name == kStartDirectorFunction)
        {
            action = MakeDirectorStartDirectorAction(call);
        }
        else if (call.name == kAddMemberFunction)
        {
            action = makeCurrentPartyAddMemberAction(call, status.characterId);
            if (!action.has_value())
            {
                action = MakeDirectorAddMemberAction(call);
            }
        }
        else if (call.name == kStartContentGroupFunction)
        {
            action = MakeDirectorStartContentGroupAction(call);
        }
        else if (call.name == kRunEventFunctionFunction)
        {
            action = makeRunEventFunctionAction(call);
        }
        else if (call.name == kKickEventFunction)
        {
            action = makeKickEventAction(call);
        }
        else if (call.name == kKickCommandEventFunction)
        {
            action = makeKickCommandEventAction(call);
        }
        else if (call.name == kAcceptTradeFunction)
        {
            action = MakeTradeAcceptAction(call);
        }
        else if (call.name == kAddTradeItemFunction)
        {
            action = MakeTradeAddItemAction(call);
        }
        else if (call.name == kRemoveTradeItemFunction)
        {
            action = MakeTradeRemoveItemAction(call);
        }
        else if (call.name == kClearTradeItemsFunction)
        {
            action = MakeTradeClearItemsAction(call);
        }
        else if (call.name == kCloseTradeTransactionFunction)
        {
            action = MakeTradeCloseAction(call);
        }
        else if (call.name == kEndEventFunction)
        {
            action = makeEndEventAction(call);
        }
        else if (call.name == kSpawnTrustFunction)
        {
            action = MakePlayerSpawnTrustAction(call);
            if (action.has_value())
            {
                action->actorId = status.characterId;
            }
        }
        else if (call.name == kDespawnTrustFunction)
        {
            action = MakePlayerDespawnTrustAction(call);
            if (action.has_value())
            {
                action->actorId = status.characterId;
            }
        }
        else if (call.name == kSetTrustLoadoutFunction)
        {
            action = MakePlayerSetTrustLoadoutAction(call);
            if (action.has_value())
            {
                action->actorId = status.characterId;
            }
        }
        else if (call.name == kOrderTrustFunction)
        {
            action = MakePlayerOrderTrustAction(call);
            if (action.has_value())
            {
                action->actorId = status.characterId;
            }
        }
        else if (call.name == kSpawnRetainerFunction)
        {
            action = MakeSpawnRetainerAction(call);
        }
        else if (call.name == kDespawnRetainerFunction)
        {
            action = MakeDespawnRetainerAction(call);
        }
        else if (call.name == kRefreshRetainerRosterFunction)
        {
            action = MakeRefreshRetainerRosterAction(call);
        }
        else
        {
            matchedSecond = false;
        }

        if (action.has_value())
        {
            if (statusUpdateHasIdentity &&
                (action->kind == MapLuaRuntimeActionKind::StatusEffectRemove ||
                 action->kind == MapLuaRuntimeActionKind::StatusEffectUpdate ||
                 action->kind == MapLuaRuntimeActionKind::StatusEffectReplace))
            {
                action->statusExpectedInstanceGeneration =
                    statusExpectedInstanceGeneration;
                action->statusExpectedSessionGeneration =
                    statusExpectedSessionGeneration;
                action->statusUpdateHasIdentity = true;
            }
            if (action->kind == MapLuaRuntimeActionKind::QuestTransition ||
                action->kind == MapLuaRuntimeActionKind::QuestOutcome)
            {
                action->transitionExpectedQuestIdentity =
                    expectedEntityIdentity;
                action->transitionExpectedSessionGeneration =
                    statusExpectedSessionGeneration;
                action->transitionHasIdentity = expectedEntityIdentity != 0;
            }
            // A removal aimed at another actor (a mob) is (owner, status,
            // container, message); the removal itself carries no text, so the
            // message becomes a no-damage result row naming the lost status.
            std::optional<MapLuaRuntimeAction> removalRow;
            if (action->kind == MapLuaRuntimeActionKind::StatusEffectRemove &&
                call.name == kRemoveStatusEffectFunction && action->actorId != status.characterId &&
                call.arguments.size() >= 3 && call.arguments.front().type == lua::LuaCallbackArgumentType::ActorId)
            {
                const auto text = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, call.arguments.size() - 1);
                if (text.has_value() && *text != 0)
                {
                    MapLuaRuntimeAction row;
                    row.kind                  = MapLuaRuntimeActionKind::PushActionResult;
                    row.targetActorId         = action->actorId;
                    row.actionHasResultFields = true;
                    row.actionEffectId        = action->statusEffectId < kCharacterStatusEffectIdBase
                                                    ? action->statusEffectId + kCharacterStatusEffectIdBase
                                                    : action->statusEffectId;
                    row.actionTextId          = *text;
                    row.actionNoDamage        = true;
                    row.actionLanded          = true;
                    row.actionRemovalRow      = true;
                    removalRow                = row;
                }
            }
            // Script-built status rows for withheld statuses never reach the client.
            const auto withheldStatusRow = [](const MapLuaRuntimeAction& candidate)
            {
                if (candidate.kind != MapLuaRuntimeActionKind::PushActionResult || !candidate.actionHasResultFields ||
                    !IsWithheldClientStatusId(candidate.actionEffectId & 0x00FFFFFFU))
                {
                    return false;
                }
                // Built removal rows carry an untyped id; script rows must be a no-damage gain (0x20) or loss (0x28) row.
                const std::uint32_t type = candidate.actionEffectId >> 24U;
                return candidate.actionRemovalRow ||
                       ((type == 0x20U || type == 0x28U) && candidate.actionAmount == 0U && candidate.actionNoDamage);
            };
            if (!withheldStatusRow(*action))
            {
                status.runtimeActions.push_back(std::move(*action));
            }
            if (removalRow.has_value() && !withheldStatusRow(*removalRow))
            {
                status.runtimeActions.push_back(std::move(*removalRow));
            }
        }
        else if (matched || matchedSecond)
        {
            // A matched call the maker rejects would otherwise vanish without a
            // trace, and a dropped warp or message strands the client.
            ShowWarningFmt(
                "lua: action {} rejected by its runtime action maker: arguments={}",
                call.name,
                call.arguments.size());
        }
    }
}

void mergeHandleResolverResult(
    lua::LuaCoroutineResult&                     result,
    MapLuaRuntimeStatus&                         status,
    const std::shared_ptr<MapLuaHandleResolver>& resolver)
{
    if (!resolver)
    {
        return;
    }

    status.resolverRecordedCallStart = result.recordedCalls.size();
    status.resolverIntentsMerged     = true;

    const std::vector<MapLuaResolverRecordedCall> calls = resolver->OrderedRecordedCalls();
    result.recordedCalls.reserve(result.recordedCalls.size() + calls.size());
    for (const MapLuaResolverRecordedCall& ordered : calls)
    {
        result.recordedCalls.push_back(ordered.call);
        MapLuaResolverRuntimeIntent intent;
        intent.sequence                   = ordered.sequence;
        intent.expectedInstanceGeneration = ordered.expectedInstanceGeneration;
        intent.expectedSessionGeneration  = ordered.expectedSessionGeneration;
        intent.expectedEntityIdentity     = ordered.expectedEntityIdentity;
        intent.hasIdentity                = ordered.hasIdentity;
        intent.recordedCall               = ordered.call;
        status.resolverIntents.push_back(std::move(intent));
    }
    for (const MapLuaStatusUpdateIntent& update : resolver->StatusUpdateIntents())
    {
        MapLuaResolverRuntimeIntent intent;
        intent.sequence                   = update.sequence;
        intent.statusUpdate               = true;
        intent.actorId                    = update.ownerActorId;
        intent.statusEffectId             = update.statusEffectId;
        intent.statusUpdateField          = update.field;
        intent.statusUpdateValue          = update.value;
        intent.expectedInstanceGeneration = update.expectedInstanceGeneration;
        intent.expectedSessionGeneration  = update.expectedSessionGeneration;
        intent.hasIdentity                = update.hasIdentity;
        status.resolverIntents.push_back(std::move(intent));
    }
    std::stable_sort(
        status.resolverIntents.begin(), status.resolverIntents.end(), [](const MapLuaResolverRuntimeIntent& lhs, const MapLuaResolverRuntimeIntent& rhs)
        {
            return lhs.sequence < rhs.sequence;
        });
    if (const std::optional<CharacterPosition> position = resolver->PendingPlayerPosition();
        position.has_value())
    {
        status.playerPosition = *position;
    }
}

[[nodiscard]] lua::LuaHostStatus setRetainedCoroutineOwnership(
    lua::LuaHost&              host,
    const MapLuaRuntimeStatus& status,
    std::uint64_t              instanceGeneration,
    lua::LuaHandleWaitKind     waitKind)
{
    if (status.eventCoroutineId == 0)
    {
        return {};
    }
    const lua::LuaCoroutineOwnership ownership = MakeMapLuaCoroutineOwnership(
        status.sessionId,
        status.sessionGeneration,
        status.characterId,
        status.zoneId,
        instanceGeneration,
        waitKind,
        host.ScriptGeneration());
    return host.SetCoroutineOwnership(status.eventCoroutineId, ownership);
}

[[nodiscard]] std::string_view hookKindName(MapLuaHookKind hook)
{
    switch (hook)
    {
        case MapLuaHookKind::OnBeginLogin:
            return "OnBeginLogin";
        case MapLuaHookKind::OnLogin:
            return "OnLogin";
        case MapLuaHookKind::OnZoneIn:
            return "OnZoneIn";
        case MapLuaHookKind::OnZoneInComplete:
            return "OnZoneInComplete";
        case MapLuaHookKind::OnClassLevelChanged:
            return "OnClassLevelChanged";
        case MapLuaHookKind::Quest:
            return "Quest";
        case MapLuaHookKind::Actor:
            return "Actor";
        case MapLuaHookKind::Director:
            return "Director";
        case MapLuaHookKind::Content:
            return "Content";
        case MapLuaHookKind::Event:
            return "Event";
        case MapLuaHookKind::Effect:
            return "Effect";
        case MapLuaHookKind::BattleCommand:
            return "BattleCommand";
        case MapLuaHookKind::GatheringAction:
            return "GatheringAction";
        case MapLuaHookKind::Update:
            return "Update";
        case MapLuaHookKind::GmCommand:
            return "GmCommand";
    }

    return "Unknown";
}

[[nodiscard]] std::string buildLuaDiagnosticMessage(
    std::string_view           summary,
    const MapLuaRuntimeStatus& status,
    std::string_view           detail = {})
{
    std::string message(summary);
    message += ": hook=";
    message += hookKindName(status.hook);
    message += " session=";
    message += std::to_string(status.sessionId);
    message += " character=";
    message += std::to_string(status.characterId);
    message += " zone=";
    message += std::to_string(status.zoneId);

    if (!status.zoneName.empty())
    {
        message += " zoneName=";
        message += status.zoneName;
    }

    if (!status.scriptPath.empty())
    {
        message += " script=";
        message += status.scriptPath;
    }

    if (!status.functionName.empty())
    {
        message += " function=";
        message += status.functionName;
    }

    if (!detail.empty())
    {
        message += " detail=";
        message += detail;
    }

    return message;
}

[[nodiscard]] bool applyCoroutineResult(
    lua::LuaHost&                              host,
    MapLuaRuntimeStatus&                       status,
    const lua::LuaCoroutineResult&             result,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    const MobSpawnPoints&                      mobSpawnPoints,
    CharacterCore*                             character          = nullptr,
    std::uint64_t                              instanceGeneration = 0,
    std::vector<protocol::SubPacket>*          clientSends        = nullptr)
{
    if (!result.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua coroutine hook", status, result.message);
        return false;
    }

    ApplyPlayerPositionFields(status, result.numberFields);
    status.returnValues.clear();
    status.returnValues.reserve(result.returnValues.size());
    for (const lua::LuaCallbackArgument& returnValue : result.returnValues)
    {
        status.returnValues.push_back(MakeRuntimeActionArgument(returnValue));
    }

    const std::size_t                                    hostCallCount = status.resolverIntentsMerged
                                                                             ? std::min(status.resolverRecordedCallStart,
                                                                                        result.recordedCalls.size())
                                                                             : result.recordedCalls.size();
    const std::vector<lua::LuaCallbackTableRecordedCall> hostCalls(
        result.recordedCalls.begin(), result.recordedCalls.begin() + hostCallCount);
    const std::size_t unlockedAetheryteCount = character != nullptr ? character->unlockedAetherytes.size() : 0;
    applyRecordedRuntimeActions(status, hostCalls, staticActors, mobSpawnPoints, character);
    for (const MapLuaResolverRuntimeIntent& intent : status.resolverIntents)
    {
        if (intent.statusUpdate)
        {
            MapLuaRuntimeAction action;
            action.kind                             = MapLuaRuntimeActionKind::StatusEffectUpdate;
            action.actorId                          = intent.actorId;
            action.statusEffectId                   = intent.statusEffectId;
            action.statusUpdateField                = intent.statusUpdateField;
            action.statusUpdateValue                = intent.statusUpdateValue;
            action.statusExpectedInstanceGeneration = intent.expectedInstanceGeneration;
            action.statusExpectedSessionGeneration  = intent.expectedSessionGeneration;
            action.statusUpdateHasIdentity          = intent.hasIdentity;
            status.runtimeActions.push_back(std::move(action));
        }
        else
        {
            const std::vector<lua::LuaCallbackTableRecordedCall> oneCall = { intent.recordedCall };
            applyRecordedRuntimeActions(
                status,
                oneCall,
                staticActors,
                mobSpawnPoints,
                character,
                intent.expectedInstanceGeneration,
                intent.expectedSessionGeneration,
                intent.expectedEntityIdentity,
                intent.hasIdentity,
                true);
        }
    }
    // Unlocks enter CharacterCore only after persistence succeeds.
    if (character != nullptr && clientSends != nullptr && character->unlockedAetherytes.size() != unlockedAetheryteCount)
    {
        ParameterDataPlan achieved = BuildAchievedAetheryteBitfieldData(*character, 0, kAchievedAetheryteBitfieldBits - 1);
        clientSends->insert(clientSends->end(), std::make_move_iterator(achieved.clientSends.begin()), std::make_move_iterator(achieved.clientSends.end()));
    }

    if (result.completed)
    {
        return true;
    }

    if (result.coroutineId == 0)
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("Lua hook yielded without a retained coroutine", status);
        return false;
    }

    const auto failRetainedCoroutine =
        [&status, &host, &result](const lua::LuaHostStatus& ownershipStatus) -> bool
    {
        static_cast<void>(host.ReleaseCoroutine(result.coroutineId));
        status.eventCoroutineId       = 0;
        status.eventCoroutineActorId  = 0;
        status.eventCoroutineWaitKind = std::nullopt;
        status.eventCoroutineSignalName.clear();
        status.eventCoroutineAlternateSignalName.clear();
        status.eventCoroutineWaitSeconds = 0.0;
        status.executed                  = false;
        status.error                     = MapLuaRuntimeError::HookFailed;
        status.message                   = buildLuaDiagnosticMessage(
            "failed to retain Lua coroutine ownership",
            status,
            ownershipStatus.message);
        return false;
    };
    const auto retainCoroutine =
        [&status, &host, instanceGeneration, &failRetainedCoroutine](
            lua::LuaHandleWaitKind waitKind) -> bool
    {
        const lua::LuaHostStatus ownershipStatus =
            setRetainedCoroutineOwnership(host, status, instanceGeneration, waitKind);
        if (!ownershipStatus.Succeeded())
        {
            return failRetainedCoroutine(ownershipStatus);
        }
        return true;
    };

    if (result.waitReason == lua::LuaWaitReason::Event)
    {
        if (!result.actorIdValue.has_value())
        {
            static_cast<void>(host.ReleaseCoroutine(result.coroutineId));
            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message =
                buildLuaDiagnosticMessage("Lua event coroutine yielded without a player actor", status);
            return false;
        }

        status.eventCoroutineId       = result.coroutineId;
        status.eventCoroutineActorId  = *result.actorIdValue;
        status.eventCoroutineWaitKind = MapCoroutineWaitKind::Event;
        return retainCoroutine(lua::LuaHandleWaitKind::Event);
    }

    if (result.waitReason == lua::LuaWaitReason::Signal)
    {
        if (!result.stringValue.has_value())
        {
            static_cast<void>(host.ReleaseCoroutine(result.coroutineId));
            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message =
                buildLuaDiagnosticMessage("Lua signal coroutine yielded without a signal", status);
            return false;
        }

        status.eventCoroutineId         = result.coroutineId;
        status.eventCoroutineActorId    = status.characterId;
        status.eventCoroutineWaitKind   = MapCoroutineWaitKind::Signal;
        status.eventCoroutineSignalName = *result.stringValue;
        if (result.alternateStringValue.has_value())
        {
            status.eventCoroutineAlternateSignalName = *result.alternateStringValue;
        }
        return retainCoroutine(lua::LuaHandleWaitKind::Signal);
    }

    if (result.waitReason == lua::LuaWaitReason::Time)
    {
        if (!result.numberValue.has_value())
        {
            static_cast<void>(host.ReleaseCoroutine(result.coroutineId));
            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message =
                buildLuaDiagnosticMessage("Lua time coroutine yielded without seconds", status);
            return false;
        }

        status.eventCoroutineId          = result.coroutineId;
        status.eventCoroutineActorId     = status.characterId;
        status.eventCoroutineWaitKind    = MapCoroutineWaitKind::Time;
        status.eventCoroutineWaitSeconds = *result.numberValue;
        return retainCoroutine(lua::LuaHandleWaitKind::Time);
    }

    static_cast<void>(host.ReleaseCoroutine(result.coroutineId));
    status.executed = false;
    status.error    = MapLuaRuntimeError::HookFailed;
    status.message =
        buildLuaDiagnosticMessage("Lua hook yielded an unsupported wait reason", status);
    return false;
}

} // namespace

lua::LuaHostStatus ValidateShopStock(lua::LuaHost& host)
{
    return PrepareShopStock(host, true, false);
}

lua::LuaHostStatus ValidateGcSealShopStock(lua::LuaHost& host)
{
    return PrepareGcSealShopStock(host, true, false);
}

namespace
{

// A scripts root with no local definitions (a test fixture root) has nothing
// to complete; one that ships them must cover every published catalog row.
bool shipsLocalGuildleveScripts(sol::state_view state)
{
    const sol::object registry = state["bahamut"]["guildleve"]["_byId"];
    if (registry.get_type() != sol::type::table)
    {
        return false;
    }
    // for_each with a typed read: a range loop with a proxy compare crashes at startup.
    bool ships = false;
    registry.as<sol::table>().for_each([&ships](const sol::object&, const sol::object& definition)
                                       {
                                           if (!ships && definition.get_type() == sol::type::table)
                                           {
                                               const auto category = definition.as<sol::table>()["category"].get<sol::optional<std::string>>();
                                               ships               = category && *category == "local";
                                           }
                                       });
    return ships;
}

} // namespace

LuaHostMapRuntime::LuaHostMapRuntime(lua::LuaHost& host)
: LuaHostMapRuntime(
      host,
      std::vector<MapLuaStaticActorEntry>{},
      std::vector<MapLuaStaticActorEntry>{},
      std::vector<MapLuaItemEntry>{},
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&       host,
    const StaticActors& staticActors)
: LuaHostMapRuntime(
      host,
      BuildMapLuaStaticActorEntries(staticActors),
      std::vector<MapLuaStaticActorEntry>{},
      std::vector<MapLuaItemEntry>{},
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&            host,
    const StaticActors&      staticActors,
    const ScriptActorLookup& scriptActorLookup)
: LuaHostMapRuntime(
      host,
      BuildMapLuaStaticActorEntries(staticActors),
      BuildMapLuaScriptActorEntries(scriptActorLookup),
      std::vector<MapLuaItemEntry>{},
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                       host,
    std::vector<MapLuaStaticActorEntry> staticActors)
: LuaHostMapRuntime(
      host,
      std::move(staticActors),
      std::vector<MapLuaStaticActorEntry>{},
      std::vector<MapLuaItemEntry>{},
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                       host,
    std::vector<MapLuaStaticActorEntry> staticActors,
    std::vector<MapLuaStaticActorEntry> scriptActors)
: LuaHostMapRuntime(
      host,
      std::move(staticActors),
      std::move(scriptActors),
      std::vector<MapLuaItemEntry>{},
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                       host,
    std::vector<MapLuaStaticActorEntry> staticActors,
    std::vector<MapLuaStaticActorEntry> scriptActors,
    std::vector<MapLuaItemEntry>        items)
: LuaHostMapRuntime(
      host,
      std::move(staticActors),
      std::move(scriptActors),
      std::move(items),
      std::vector<MapLuaZoneEntry>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                       host,
    std::vector<MapLuaStaticActorEntry> staticActors,
    std::vector<MapLuaStaticActorEntry> scriptActors,
    std::vector<MapLuaItemEntry>        items,
    std::vector<MapLuaZoneEntry>        zones)
: LuaHostMapRuntime(
      host,
      std::move(staticActors),
      std::move(scriptActors),
      std::move(items),
      std::move(zones),
      std::vector<std::int32_t>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                       host,
    std::vector<MapLuaStaticActorEntry> staticActors,
    std::vector<MapLuaStaticActorEntry> scriptActors,
    std::vector<MapLuaItemEntry>        items,
    std::vector<MapLuaZoneEntry>        zones,
    std::vector<std::int32_t>           zoneEntranceDefaults)
: LuaHostMapRuntime(
      host,
      std::move(staticActors),
      std::move(scriptActors),
      std::move(items),
      std::move(zones),
      std::move(zoneEntranceDefaults),
      std::vector<MapContentBattleSpawnPoint>{})
{
}

LuaHostMapRuntime::LuaHostMapRuntime(
    lua::LuaHost&                                 host,
    std::vector<MapLuaStaticActorEntry>           staticActors,
    std::vector<MapLuaStaticActorEntry>           scriptActors,
    std::vector<MapLuaItemEntry>                  items,
    std::vector<MapLuaZoneEntry>                  zones,
    std::vector<std::int32_t>                     zoneEntranceDefaults,
    std::vector<MapContentBattleSpawnPoint>       mobSpawnPoints,
    std::vector<MapLuaGuildleveEntry>             guildleves,
    std::vector<MapLuaRecipeEntry>                recipes,
    std::shared_ptr<const GatheringCatalog>       gatheringCatalog,
    std::shared_ptr<const FishingCatalog>         fishingCatalog,
    std::vector<MapLuaGatheringPointActorBinding> gatheringPointActorBindings,
    std::vector<MapLuaLocalGuildleveEntry>        localGuildleves)
: host_(host)
, staticActors_(std::move(staticActors))
, scriptActors_(std::move(scriptActors))
, items_(std::move(items))
, zones_(std::move(zones))
, zoneEntranceDefaults_(std::move(zoneEntranceDefaults))
, mobSpawnPoints_(std::move(mobSpawnPoints))
, shopRequired_(HasShopStock(host_))
, gcSealShopRequired_(HasGcSealShopStock(host_))
, guildleves_(std::move(guildleves))
, localGuildleves_(std::move(localGuildleves))
, recipes_(std::move(recipes))
, gatheringCatalog_(std::move(gatheringCatalog))
, fishingCatalog_(std::move(fishingCatalog))
, airshipCatalog_(readAirshipCatalog(host_))
, ferryCatalog_(readFerryCatalog(host_))
, approachDoorCatalog_(readApproachDoorCatalog(host_))
, mobBehaviors_(loadMobBehaviors(host_))
, gatheringPointActorBindings_(std::move(gatheringPointActorBindings))
, worldActorEntries_(buildWorldActorEntries(staticActors_, scriptActors_))
, staticActorLookupEntries_(MakeActorLookupEntries(staticActors_))
, worldActorLookupEntries_(MakeActorLookupEntries(worldActorEntries_))
{
    // A script root without a leaf still starts; its reaction is absent.
    for (const std::string& path : FindMissingDamageTakenHooks(host_))
    {
        ShowInfoFmt("lua: damage-taken hook missing, reaction absent: {}", path);
    }
    for (const std::string& path : FindMissingMobModifierHooks(host_))
    {
        ShowInfoFmt("lua: mob modifier hook missing, effect absent for mobs: {}", path);
    }
    if (!localGuildleves_.empty())
    {
        sol::state_view state(host_.RawState());
        sol::table      catalog = state.create_table();
        for (const auto& entry : localGuildleves_)
        {
            // Class-1 rows stay listed so no script can claim an inert id.
            sol::table record             = state.create_table();
            record["guildleveId"]         = entry.guildleveId;
            record["category"]            = "local";
            record["recommendedClass"]    = entry.recommendedClass;
            record["plateId"]             = entry.plateId;
            record["borderId"]            = entry.borderId;
            record["issuingLocation"]     = entry.issuingLocation;
            record["guildleveLocation"]   = entry.guildleveLocation;
            record["deliveryDisplayName"] = entry.deliveryDisplayName;
            sol::table variants           = state.create_table();
            for (const auto& variant : entry.variants)
            {
                sol::table row            = state.create_table();
                row["variant"]            = variant.variant;
                row["objectiveItemId"]    = variant.objectiveItemId;
                row["objectiveQuantity"]  = variant.objectiveQuantity;
                row["numberOfAttempts"]   = variant.numberOfAttempts;
                row["recommendedLevel"]   = variant.recommendedLevel;
                row["rewardItemId"]       = variant.rewardItemId;
                row["rewardQuantity"]     = variant.rewardQuantity;
                variants[variant.variant] = row;
            }
            record["variants"]         = variants;
            catalog[entry.guildleveId] = record;
        }
        state["bahamut"]["guildleve"]["_localCatalog"] = catalog;
        // Installing the catalog is where a local definition's id and class are checked.
        sol::protected_function        validate = state["bahamut"]["guildleve"]["validateLocalDefinitions"];
        sol::protected_function_result result   = validate(shipsLocalGuildleveScripts(state));
        if (!result.valid())
        {
            sol::error error = result;
            throw std::runtime_error("local Guildleve definition/catalog mismatch: " + std::string(error.what()));
        }
    }
}

std::optional<AllSaintsWakeDefinition> LuaHostMapRuntime::AllSaintsWakePolicy()
{
    constexpr std::string_view path = "events/all_saints_wake.lua";
    if (!host_.Resolver().ResolveScript(path).Succeeded())
    {
        return std::nullopt;
    }
    if (!host_.LoadScriptCached("enum/quest_text.lua").Succeeded() || !host_.LoadScriptCached(path).Succeeded())
    {
        throw std::runtime_error("failed to load All Saints' Wake policy");
    }
    sol::protected_function        definition = host_.ResolveFunctionFromScriptCache(path, "definition");
    sol::protected_function_result result     = definition();
    if (!result.valid())
    {
        sol::error error = result;
        throw std::runtime_error(error.what());
    }
    const auto requireTable = [](const sol::object& value, const std::string& key)
    {
        if (value.get_type() != sol::type::table)
        {
            throw std::runtime_error("All Saints' Wake policy requires table " + key);
        }
        return value.as<sol::table>();
    };
    const auto requireId = [](const sol::object& value, const std::string& key, const std::uint32_t maximum = std::numeric_limits<std::uint32_t>::max())
    {
        if (value.get_type() != sol::type::number)
        {
            throw std::runtime_error("All Saints' Wake policy requires integer " + key);
        }
        const double number = value.as<double>();
        if (!std::isfinite(number) || number <= 0 || std::floor(number) != number || number > maximum)
        {
            throw std::runtime_error("All Saints' Wake policy requires a positive integer in range for " + key);
        }
        return static_cast<std::uint32_t>(number);
    };
    const auto requireArray = [&requireTable](const sol::object& value, const std::string& key, const std::size_t expected)
    {
        const sol::table array = requireTable(value, key);
        if (array.size() != expected)
        {
            throw std::runtime_error("All Saints' Wake policy requires " + std::to_string(expected) + " entries for " + key);
        }
        return array;
    };
    const sol::table policy        = requireTable(result.get<sol::object>(), "definition");
    const auto       requireNumber = [](const sol::object& value, const std::string& key)
    {
        if (value.get_type() != sol::type::number || !std::isfinite(value.as<double>()))
        {
            throw std::runtime_error("All Saints' Wake policy requires finite number " + key);
        }
        return value.as<double>();
    };
    const auto requirePosition = [&](const sol::object& value, const std::string& key)
    {
        const sol::table position = requireArray(value, key, 4);
        return CharacterPosition{
            requireNumber(position[1], key + "[1]"),
            requireNumber(position[2], key + "[2]"),
            requireNumber(position[3], key + "[3]"),
            requireNumber(position[4], key + "[4]")
        };
    };
    AllSaintsWakeDefinition native;
    native.weatherId                   = static_cast<std::uint16_t>(requireId(policy["weatherId"], "weatherId", std::numeric_limits<std::uint16_t>::max()));
    native.musicId                     = static_cast<std::uint16_t>(requireId(policy["musicId"], "musicId", std::numeric_limits<std::uint16_t>::max()));
    native.questId                     = requireId(policy["questId"], "questId");
    native.basketClassId               = requireId(policy["basketClassId"], "basketClassId");
    native.cookieItemId                = requireId(policy["cookieItemId"], "cookieItemId");
    native.correctCookies              = requireId(policy["correctCookies"], "correctCookies");
    native.wrongCookies                = requireId(policy["wrongCookies"], "wrongCookies");
    native.basketCookies               = requireId(policy["basketCookies"], "basketCookies");
    native.basketLifetimeEorzeaMinutes = requireId(policy["basketLifetimeEorzeaMinutes"], "basketLifetimeEorzeaMinutes");
    native.impLeaseMillis              = requireId(policy["impLeaseMillis"], "impLeaseMillis");
    native.impFinalizeDelayMillis      = requireId(policy["impFinalizeDelayMillis"], "impFinalizeDelayMillis");
    native.impRespawnMillis            = 0;
    const auto prizes                  = requireArray(policy["prizes"], "prizes", native.prizes.size());
    for (std::size_t index = 0; index < native.prizes.size(); ++index)
    {
        const auto row       = requireTable(prizes[index + 1], "prizes[]");
        native.prizes[index] = { requireId(row["itemId"], "prizes[].itemId"),
                                 requireId(row["cookieCost"], "prizes[].cookieCost"),
                                 static_cast<std::int32_t>(requireId(row["menuReturn"], "prizes[].menuReturn")) };
    }
    native.minimumImpDistance    = requireNumber(policy["minimumImpDistance"], "minimumImpDistance");
    native.minimumBasketDistance = requireNumber(policy["minimumBasketDistance"], "minimumBasketDistance");
    if (native.minimumImpDistance <= 0 || native.minimumBasketDistance <= 0)
    {
        throw std::runtime_error("All Saints' Wake population separation must be positive");
    }
    const sol::table cities = requireTable(policy["cities"], "cities");
    if (cities.size() == 0 || cities.size() > kAllSaintsWakeCityCountLimit)
    {
        throw std::runtime_error("All Saints' Wake policy exceeds reserved city slots or has no cities");
    }
    for (std::size_t index = 1; index <= cities.size(); ++index)
    {
        const std::string prefix = "cities[" + std::to_string(index) + "].";
        const sol::table  row    = requireTable(cities[index], "cities[" + std::to_string(index) + "]");
        AllSaintsWakeCity city;
        const sol::table  zones     = requireArray(row["zones"], prefix + "zones", city.zones.size());
        const sol::table  layouts   = requireArray(row["layouts"], prefix + "layouts", city.layouts.size());
        const sol::table  disguises = requireArray(row["disguiseClasses"], prefix + "disguiseClasses", city.disguiseClasses.size());
        for (std::size_t pair = 0; pair < city.zones.size(); ++pair)
        {
            const std::string suffix = "[" + std::to_string(pair + 1) + "]";
            city.zones[pair]         = requireId(zones[pair + 1], prefix + "zones" + suffix);
            city.layouts[pair]       = requireId(layouts[pair + 1], prefix + "layouts" + suffix);
        }
        for (std::size_t disguise = 0; disguise < city.disguiseClasses.size(); ++disguise)
        {
            city.disguiseClasses[disguise] = requireId(disguises[disguise + 1], prefix + "disguiseClasses[" + std::to_string(disguise + 1) + "]");
        }
        city.runnerClassId           = requireId(row["runnerClassId"], prefix + "runnerClassId");
        const sol::object runnerName = row["runnerName"];
        if (runnerName.get_type() != sol::type::string)
        {
            throw std::runtime_error("All Saints' Wake policy requires string " + prefix + "runnerName");
        }
        city.runnerName = runnerName.as<std::string>();
        if (city.runnerName.empty() || city.runnerName.size() > 31 ||
            std::any_of(city.runnerName.begin(), city.runnerName.end(), [](const unsigned char value)
                        {
                            return value < 0x20 || value > 0x7E;
                        }))
        {
            throw std::runtime_error("All Saints' Wake policy requires a printable ASCII runnerName of 1-31 bytes");
        }
        city.runnerZoneId      = requireId(row["runnerZoneId"], prefix + "runnerZoneId");
        city.impZoneId         = requireId(row["impZoneId"], prefix + "impZoneId");
        city.impSlots          = requireId(row["impSlots"], prefix + "impSlots", kAllSaintsWakeCityActorNumberCount - 1);
        city.runnerHome        = requirePosition(row["runnerHome"], prefix + "runnerHome");
        const sol::table homes = requireTable(row["homes"], prefix + "homes");
        if (homes.size() < city.impSlots)
        {
            throw std::runtime_error("All Saints' Wake policy requires enough homes for " + prefix + "impSlots");
        }
        for (std::size_t homeIndex = 1; homeIndex <= homes.size(); ++homeIndex)
        {
            const std::string key  = prefix + "homes[" + std::to_string(homeIndex) + "]";
            const sol::table  home = requireTable(homes[homeIndex], key);
            city.homes.push_back({ requirePosition(home["imp"], key + ".imp"),
                                   requirePosition(home["basket"], key + ".basket") });
        }
        native.cities.push_back(std::move(city));
    }
    const sol::table riddles = requireArray(policy["riddles"], "riddles", 20);
    for (std::size_t index = 1; index <= riddles.size(); ++index)
    {
        const auto          row = requireArray(riddles[index], "riddles[]", 6);
        AllSaintsWakeRiddle riddle;
        riddle.question = requireId(row[1], "riddles[].question");
        for (std::size_t candidate = 0; candidate < riddle.candidates.size(); ++candidate)
        {
            riddle.candidates[candidate] = requireId(row[candidate + 2], "riddles[].candidates[]");
        }
        if (std::count(riddle.candidates.begin(), riddle.candidates.end(), riddle.question + 1) != 1)
        {
            throw std::runtime_error("All Saints' Wake policy requires riddles[].question + 1 exactly once among the candidates");
        }
        native.riddles.push_back(riddle);
    }
    return native;
}

AllSaintsWakeState LuaHostMapRuntime::EvaluateAllSaintsWake(
    const std::string_view mode, const AllSaintsWakeClockSample& clock)
{
    if (!host_.LoadScriptCached("events/all_saints_wake.lua").Succeeded())
    {
        throw std::runtime_error("failed to load All Saints' Wake policy");
    }
    sol::protected_function evaluate = host_.ResolveFunctionFromScriptCache(
        "events/all_saints_wake.lua", "evaluate");
    sol::protected_function_result result = evaluate(
        std::string(mode), clock.localMonth, clock.localDay, ToEorzeaTime(clock.unixMillis).hour);
    if (!result.valid())
    {
        sol::error error = result;
        throw std::runtime_error(error.what());
    }
    if (result.return_count() != 2 || result.get<sol::object>(0).get_type() != sol::type::boolean ||
        result.get<sol::object>(1).get_type() != sol::type::boolean)
    {
        throw std::runtime_error("All Saints' Wake evaluate must return active and night booleans");
    }
    return { result.get<bool>(0), result.get<bool>(1), 0 };
}

void LuaHostMapRuntime::SetAllSaintsWakeHandler(
    MapLuaAllSaintsWakeHandler handler, MapLuaAllSaintsWakeStateSource stateSource)
{
    allSaintsWakeHandler_     = std::move(handler);
    allSaintsWakeStateSource_ = std::move(stateSource);
}

void LuaHostMapRuntime::PublishAllSaintsWakeState(const AllSaintsWakeState& eventState)
{
    const char* phase = "off";
    if (eventState.active)
    {
        phase = eventState.night ? "night" : "day";
    }
    sol::state_view state(host_.RawState());
    sol::table      projection                             = state.create_table();
    projection["active"]                                   = eventState.active;
    projection["night"]                                    = eventState.night;
    projection["generation"]                               = eventState.generation;
    projection["phase"]                                    = phase;
    state["bahamut"]["events"]["all_saints_wake"]["state"] = projection;
}

void LuaHostMapRuntime::SetAllSaintsWakeActors(std::vector<MapLuaStaticActorEntry> actors)
{
    std::erase_if(scriptActors_, [this](const auto& entry)
                  {
                      return std::any_of(allSaintsWakeActors_.begin(), allSaintsWakeActors_.end(), [&](const auto& previous)
                                         {
                                             return previous.actorId == entry.actorId;
                                         });
                  });
    allSaintsWakeActors_ = std::move(actors);
    scriptActors_.insert(scriptActors_.end(), allSaintsWakeActors_.begin(), allSaintsWakeActors_.end());
    worldActorEntries_       = buildWorldActorEntries(staticActors_, scriptActors_);
    worldActorLookupEntries_ = MakeActorLookupEntries(worldActorEntries_);
}

void LuaHostMapRuntime::SetBehestWarpPoints(std::vector<MapLuaStaticActorEntry> points)
{
    std::erase_if(scriptActors_, [this](const auto& entry)
                  {
                      return std::any_of(behestWarpPoints_.begin(), behestWarpPoints_.end(), [&](const auto& previous)
                                         {
                                             return previous.actorId == entry.actorId;
                                         });
                  });
    behestWarpPoints_ = std::move(points);
    scriptActors_.insert(scriptActors_.end(), behestWarpPoints_.begin(), behestWarpPoints_.end());
    worldActorEntries_       = buildWorldActorEntries(staticActors_, scriptActors_);
    worldActorLookupEntries_ = MakeActorLookupEntries(worldActorEntries_);
}

std::span<const MapLuaGuildleveEntry> LuaHostMapRuntime::Guildleves() const noexcept
{
    return guildleves_;
}

std::vector<MapLuaLocalGuildleveEntry> LuaHostMapRuntime::LocalGuildleveDefinitions() const
{
    std::vector<MapLuaLocalGuildleveEntry> definitions;
    sol::state_view                        state(host_.RawState());
    if (localGuildleves_.empty() || !shipsLocalGuildleveScripts(state))
    {
        return definitions;
    }
    sol::protected_function        validate = state["bahamut"]["guildleve"]["validateLocalDefinitions"];
    sol::protected_function_result result   = validate(true);
    if (!result.valid())
    {
        sol::error error = result;
        ShowWarningFmt("lua: local Guildleve eligibility validation failed: {}", error.what());
        return definitions;
    }
    // Publish all eight classes only after complete catalog/registry validation.
    constexpr bool localOffersEnabled = true;
    if (!localOffersEnabled)
    {
        return definitions;
    }
    sol::object registryObject = state["bahamut"]["guildleve"]["_byId"];
    if (registryObject.get_type() != sol::type::table)
    {
        return definitions;
    }
    const auto registry = registryObject.as<sol::table>();
    for (const auto& entry : localGuildleves_)
    {
        if (entry.recommendedClass == 1)
        {
            continue;
        }
        sol::object record = registry[entry.guildleveId];
        if (record.get_type() != sol::type::table)
        {
            return {};
        }
        const auto row      = record.as<sol::table>();
        const auto id       = readAirshipUnsigned(row["guildleveId"]);
        const auto classId  = readAirshipUnsigned(row["recommendedClass"]);
        const auto category = readAirshipScene(row["category"]);
        if (id && *id == entry.guildleveId && classId && *classId == entry.recommendedClass && category && *category == "local")
        {
            definitions.push_back(entry);
        }
        else
        {
            return {};
        }
    }
    return definitions;
}

MapLuaContentDeclaration LuaHostMapRuntime::ContentDeclaration(const std::string_view areaName) const
{
    return readContentDeclaration(host_, areaName);
}

std::optional<MapLuaGuildleveDefinition> LuaHostMapRuntime::FindGuildleveDefinition(
    const std::uint16_t guildleveId) const
{
    const auto catalog = std::find_if(guildleves_.begin(), guildleves_.end(), [guildleveId](const auto& entry)
                                      {
                                          return entry.guildleveId == guildleveId;
                                      });
    if (guildleveId == 0 || catalog == guildleves_.end())
    {
        return std::nullopt;
    }
    sol::state_view   state(host_.RawState());
    const sol::object root = state["bahamut"];
    if (root.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    const sol::object leve      = root.as<sol::table>()["guildleve"];
    const sol::object directors = root.as<sol::table>()["director"];
    if (leve.get_type() != sol::type::table || directors.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    const sol::object registry         = leve.as<sol::table>()["_byId"];
    const sol::object directorRegistry = directors.as<sol::table>()["_byClassPath"];
    if (registry.get_type() != sol::type::table || directorRegistry.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    const sol::object rowObject = registry.as<sol::table>()[guildleveId];
    if (rowObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    const auto row        = rowObject.as<sol::table>();
    const auto id         = readAirshipUnsigned(row["guildleveId"]);
    const auto path       = readAirshipScene(row["directorClassPath"]);
    const auto source     = readAirshipScene(row["_source"]);
    const auto sourceRoot = source ? source->rfind("/guildleves/") : std::string::npos;
    if (!id || *id != guildleveId || !path || !source || sourceRoot == std::string::npos ||
        !source->ends_with(".lua") || !path->starts_with("/Director/Guildleve/") || path->find("..") != std::string::npos)
    {
        return std::nullopt;
    }
    MapLuaGuildleveDefinition definition;
    definition.catalog               = *catalog;
    definition.directorPath          = path->substr(10);
    const sol::object directorObject = directorRegistry.as<sol::table>()[definition.directorPath];
    if (directorObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    const sol::object content = row["contentScript"];
    if (catalog->placement)
    {
        const auto script = readAirshipScene(content);
        if (catalog->placement->guildleveId != guildleveId || !script || script->find('/') == std::string::npos ||
            script->find("..") != std::string::npos || script->front() == '/')
        {
            return std::nullopt;
        }
        definition.contentScript = *script;
    }
    else if (content.get_type() != sol::type::nil)
    {
        return std::nullopt;
    }
    return definition;
}

std::shared_ptr<MapLuaHandleResolver> LuaHostMapRuntime::MakeHandleResolver(
    const MapSession&                              session,
    std::uint32_t                                  zoneId,
    const std::optional<MapLuaCurrentTargetEntry>& currentTarget,
    const std::span<const std::int32_t>            derivedTraitIds) const
{
    MapLuaDispatchContext context{
        session,
        zoneId,
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1),
        findZoneDayMusic(zones_, zoneId),
        staticActors_,
        worldActorEntries_,
        playerLookupEntries_,
        zones_,
        currentTarget,
        zoneEntranceDefaults_,
    };
    context.playerDescriptorBuilder = [&session, zoneId, this]()
    {
        return BuildMapLuaPlayerDescriptor(
            session, zoneId, findZoneDayMusic(zones_, zoneId), worldActorEntries_);
    };
    context.derivedTraitIds.assign(derivedTraitIds.begin(), derivedTraitIds.end());
    context.sessions                      = readinessSessions_;
    context.players                       = readinessPlayers_;
    context.statusEffectCatalog           = statusEffectCatalog_;
    context.items                         = items_;
    context.mobSpawnPoints                = mobSpawnPoints_.SpawnPoints();
    context.recipes                       = recipes_;
    context.synthesisActions              = synthesisActions_;
    context.applyCraftInventoryBatch      = craftInventoryBatchHandler_;
    context.synthesisSessionHandler       = synthesisSessionHandler_;
    context.resourceMedicineHandler       = resourceMedicineHandler_;
    context.materiaConversionHandler      = materiaConversionHandler_;
    context.materiaMeldHandler            = materiaMeldHandler_;
    context.armoireHandler                = armoireHandler_;
    context.bazaarPurchaseHandler         = bazaarPurchaseHandler_;
    context.chocoboIssuanceHandler        = chocoboIssuanceHandler_;
    context.airshipHandler                = airshipHandler_;
    context.grandCompanyPromotionHandler  = grandCompanyPromotionHandler_;
    context.grandCompanySupplyHandler     = grandCompanySupplyHandler_;
    context.allSaintsWakeHandler          = allSaintsWakeHandler_;
    context.allSaintsWakeStateSource      = allSaintsWakeStateSource_;
    context.grandCompanyEnlistmentHandler = grandCompanyEnlistmentHandler_;
    context.dolMethodHandler              = dolMethodHandler_;
    context.guildleveRewardHandler        = guildleveRewardHandler_;
    context.guildleveInteractionHandler   = guildleveInteractionHandler_;
    context.behestHandler                 = behestHandler_;
    context.readRecipeHistory             = [this](std::uint32_t characterId, bool awarded)
    {
        return ReadRecipeHistory(characterId, awarded);
    };
    context.addRecipeHistory = [this](std::uint32_t characterId, std::uint32_t recipeId, bool awarded)
    {
        AddRecipeHistory(characterId, recipeId, awarded);
    };
    context.guildleveDefinition = [this](std::uint16_t id)
    {
        return FindGuildleveDefinition(id);
    };
    context.localGuildlevePublisherDefinitions = [this]()
    {
        return LocalGuildleveDefinitions();
    };
    context.guildlevePublisherDefinitions = [this]()
    {
        std::vector<GuildlevePublisherDefinition> definitions;
        sol::state_view                           state(host_.RawState());
        sol::object                               rootObject = state["bahamut"];
        if (rootObject.get_type() != sol::type::table)
        {
            return definitions;
        }
        sol::object guildleveObject = rootObject.as<sol::table>()["guildleve"];
        if (guildleveObject.get_type() != sol::type::table)
        {
            return definitions;
        }
        sol::object registryObject = guildleveObject.as<sol::table>()["_byId"];
        if (registryObject.get_type() != sol::type::table)
        {
            return definitions;
        }
        const auto registry = registryObject.as<sol::table>();
        for (const auto& entry : guildleves_)
        {
            if (entry.guildleveId > std::numeric_limits<std::uint16_t>::max() || entry.aim1 < 0 ||
                entry.aim2 < 0 || entry.aim3 < 0 || entry.aim4 < 0)
            {
                continue;
            }
            if (!FindGuildleveDefinition(static_cast<std::uint16_t>(entry.guildleveId)) || (entry.placement && entry.placement->heldBack))
            {
                continue;
            }
            sol::object rowObject = registry[entry.guildleveId];
            if (rowObject.get_type() != sol::type::table)
            {
                continue;
            }
            const auto row      = rowObject.as<sol::table>();
            const auto id       = readAirshipUnsigned(row["guildleveId"]);
            const auto director = readAirshipScene(row["directorClassPath"]);
            if (!id || *id != entry.guildleveId || !director)
            {
                continue;
            }
            GuildlevePublisherDefinition definition;
            definition.guildleveId = static_cast<std::uint16_t>(entry.guildleveId);
            definition.level       = entry.level;
            definition.faction     = GuildlevePublisherFaction(entry.authority, entry.objective);
            definition.aims        = { static_cast<std::uint8_t>(entry.aim1), static_cast<std::uint8_t>(entry.aim2), static_cast<std::uint8_t>(entry.aim3), static_cast<std::uint8_t>(entry.aim4) };
            definition.borderId    = entry.borderId;
            definition.objective   = entry.objective;
            definition.location    = entry.location;
            if (entry.placement)
            {
                // The accept freezes the levequest gil and the one-star EXP.
                // Completion writes the final reward.
                const auto* rewardRow = data::guildleves::FindRewardRow(data::guildleves::LoadRewardTable(), entry.guildleveId);
                definition.freshQuote = GuildlevePublisherQuote{ data::guildleves::OfferGil(entry, rewardRow), data::guildleves::CompletionReward(entry, rewardRow, 1, 0, data::guildleves::RewardShare::Full, 0).exp };
                if (entry.placement->faction)
                {
                    const auto& faction     = *entry.placement->faction;
                    definition.faction      = faction.id;
                    definition.factionLeve  = true;
                    definition.creditReward = faction.creditReward;
                    definition.creditCost   = data::guildleves::FactionCreditCost(faction, entry);
                }
            }
            definitions.push_back(definition);
        }
        return definitions;
    };
    return std::make_shared<MapLuaHandleResolver>(std::move(context));
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallPlayerHook(
    MapLuaHookKind   hook,
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName)
{
    std::string         scriptPath   = scriptPathForHook(hook, zoneName);
    std::string         functionName = functionNameForHook(hook);
    MapLuaRuntimeStatus status =
        makeStatus(hook, session, zoneId, zoneName, scriptPath, functionName);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);
    host_.SetHandleResolver(handleResolver);
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);

    if (scriptPath.empty() || functionName.empty())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing Lua hook script path or function name", status);
        return status;
    }

    const bool         optional = hook == MapLuaHookKind::OnZoneIn || hook == MapLuaHookKind::OnZoneInComplete ||
                                  hook == MapLuaHookKind::OnClassLevelChanged;
    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (optional && isOptionalMissingScript(load))
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua hook script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        if (optional)
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua hook function", status);
        return status;
    }

    const lua::LuaCallbackArgument playerArgument = lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Entity({ session.ActorId() }));
    const std::array<lua::LuaCallbackArgument, 2> arguments = {
        playerArgument,
        hook == MapLuaHookKind::OnZoneIn
            ? lua::LuaCallbackArgument::Handle(lua::LuaHandleKey::Zone(
                  { zoneId, instanceGeneration }))
            : playerArgument
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua hook function", status, call.message);
        return status;
    }

    // Login and zone-in hooks set home points and attunements directly.
    CharacterCore* hookCharacter = session.character.has_value() ? &*session.character : nullptr;
    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(
            host_, status, call, staticActors_, mobSpawnPoints_, hookCharacter, instanceGeneration, &session.pendingClientSends))
    {
        return status;
    }

    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        call.recordedCalls,
        status.characterId);
    if (hook == MapLuaHookKind::OnBeginLogin || hook == MapLuaHookKind::OnZoneIn)
    {
        // Hooks may mutate scenario quests, so hydrate afterward.
        HydrateActiveQuestsFromCharacter(session);

        // Broadcast active quest ENpc state after login and zone hooks.
        // Zone completion repeats it after the client instantiates actors.
        for (const auto& [questId, quest] : session.activeQuests)
        {
            LuaCommandQuestUpdateEnpcs upd;
            upd.playerId = status.characterId;
            upd.questId  = questId;
            commands_.Push(upd);
        }
    }
    DrainCommands(session);
    return status;
}

void LuaHostMapRuntime::SetPlayersInWorld(std::vector<MapLuaPlayerInWorldEntry> players)
{
    std::vector<lua::LuaCallbackActorLookupEntry> entries;
    entries.reserve(players.size());
    for (MapLuaPlayerInWorldEntry& player : players)
    {
        lua::LuaCallbackActorLookupEntry entry;
        entry.name                               = std::move(player.name);
        entry.actorId                            = player.actorId;
        entry.actorClassId                       = player.actorClassId;
        entry.sourceIdentity                     = player.sourceIdentity != 0
                                                       ? player.sourceIdentity
                                                       : (static_cast<std::uint64_t>(player.actorId) << 32U) |
                                                             static_cast<std::uint64_t>(player.zoneId);
        entry.hasPosition                        = true;
        entry.positionX                          = player.position.x;
        entry.positionY                          = player.position.y;
        entry.positionZ                          = player.position.z;
        entry.rotation                           = player.position.rotation;
        entry.zoneId                             = player.zoneId;
        entry.className                          = "Player";
        entry.privateAreaName                    = player.privateAreaName.value_or(std::string());
        entry.privateAreaType                    = player.privateAreaType;
        entry.hp                                 = player.hp;
        entry.hpMax                              = player.hpMax;
        entry.mp                                 = player.mp;
        entry.mpMax                              = player.mpMax;
        entry.tp                                 = player.tp;
        entry.isAlive                            = player.isAlive;
        entry.hasVariableAccessors               = true;
        entry.characterVars                      = std::move(player.characterVars);
        entry.localVars                          = std::move(player.localVars);
        entry.globalCallFunctionNamesWithActorId = {
            std::string(kSetHpFunction),
            std::string(kSetMpFunction),
            std::string(kSetTpFunction),
            std::string(kAddStatusEffectFunction),
            std::string(kRemoveStatusEffectFunction),
            std::string(kSetModFunction),
            std::string(kGraphicChangeFunction),
            std::string(kSendAppearanceFunction),
            std::string(kRaiseFunction),
            std::string(kResetRecastsFunction)
        };
        entries.push_back(std::move(entry));
    }

    playerLookupEntries_ = std::move(entries);
}

void LuaHostMapRuntime::SetCraftInventoryBatchHandler(
    MapLuaCraftInventoryBatchHandler handler)
{
    craftInventoryBatchHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetSynthesisSessionHandler(MapLuaSynthesisSessionHandler handler)
{
    synthesisSessionHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetResourceMedicineHandler(MapLuaResourceMedicineHandler handler)
{
    resourceMedicineHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetMateriaConversionHandler(MapLuaMateriaConversionHandler handler)
{
    materiaConversionHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetMateriaMeldHandler(MapLuaMateriaMeldHandler handler)
{
    materiaMeldHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetArmoireHandler(MapLuaArmoireHandler handler)
{
    armoireHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetBazaarPurchaseHandler(MapLuaBazaarPurchaseHandler handler)
{
    bazaarPurchaseHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetChocoboIssuanceHandler(MapLuaChocoboIssuanceHandler handler)
{
    chocoboIssuanceHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetAirshipHandler(MapLuaAirshipHandler handler)
{
    airshipHandler_ = std::move(handler);
}

std::uint32_t LuaHostMapRuntime::AirshipSceneDirectorActorId() const
{
    const auto* actor = FindStaticActorByName(staticActors_, "DftSrt");
    return actor ? actor->actorId : 0;
}

void LuaHostMapRuntime::SetGrandCompanyPromotionHandler(MapLuaGrandCompanyPromotionHandler handler)
{
    grandCompanyPromotionHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetGrandCompanySupplyHandler(MapLuaGrandCompanySupplyHandler handler)
{
    grandCompanySupplyHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetGrandCompanyEnlistmentHandler(MapLuaGrandCompanyEnlistmentHandler handler)
{
    grandCompanyEnlistmentHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetDolMethodHandler(MapLuaDolMethodHandler handler)
{
    dolMethodHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetGuildleveRewardHandler(MapLuaGuildleveRewardHandler handler)
{
    guildleveRewardHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetBehestHandler(MapLuaBehestHandler handler)
{
    behestHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetGuildleveInteractionHandler(MapLuaGuildleveInteractionHandler handler)
{
    guildleveInteractionHandler_ = std::move(handler);
}

void LuaHostMapRuntime::SetPlayerReadinessSources(
    const MapSessionContainer* sessions, const PlayerRegistry* players)
{
    readinessSessions_ = sessions;
    readinessPlayers_  = players;
}

void LuaHostMapRuntime::ReleasePlayerReadinessSources(
    const MapSessionContainer* sessions, const PlayerRegistry* players)
{
    if (readinessSessions_ == sessions && readinessPlayers_ == players)
    {
        readinessSessions_   = nullptr;
        readinessPlayers_    = nullptr;
        statusEffectCatalog_ = nullptr;
    }
}

void LuaHostMapRuntime::SetStatusEffectCatalogSource(const StatusEffectCatalog* catalog)
{
    statusEffectCatalog_ = catalog;
}

std::shared_ptr<const GatheringCatalog> LuaHostMapRuntime::GetGatheringCatalog() const
{
    return gatheringCatalog_;
}

std::shared_ptr<const FishingCatalog> LuaHostMapRuntime::GetFishingCatalog() const
{
    return fishingCatalog_;
}

std::shared_ptr<const AirshipCatalog> LuaHostMapRuntime::GetAirshipCatalog() const
{
    return airshipCatalog_;
}

std::shared_ptr<const ApproachDoorCatalog> LuaHostMapRuntime::GetApproachDoorCatalog() const
{
    return approachDoorCatalog_;
}

std::shared_ptr<const FerryCatalog> LuaHostMapRuntime::GetFerryCatalog() const
{
    return ferryCatalog_;
}

std::shared_ptr<const MobBehaviorCatalog> LuaHostMapRuntime::GetMobBehaviorCatalog() const
{
    return mobBehaviors_;
}

std::span<const MapLuaGatheringPointActorBinding>
LuaHostMapRuntime::GatheringPointActorBindings() const
{
    return gatheringPointActorBindings_;
}

std::vector<std::uint32_t> LuaHostMapRuntime::ReadRecipeHistory(
    const std::uint32_t characterId,
    const bool          awarded) const
{
    const auto& history = awarded ? awardedRecipes_ : recentRecipes_;
    const auto  found   = history.find(characterId);
    return found == history.end() ? std::vector<std::uint32_t>{} : found->second;
}

void LuaHostMapRuntime::AddRecipeHistory(
    const std::uint32_t characterId,
    const std::uint32_t recipeId,
    const bool          awarded) const
{
    auto& history = awarded ? awardedRecipes_[characterId] : recentRecipes_[characterId];
    history.erase(std::remove(history.begin(), history.end(), recipeId), history.end());
    history.push_back(recipeId);
    if (history.size() > 8)
    {
        history.erase(history.begin());
    }
}

// Seamless zone flips need ENpc state without a zone completion callback.
// Content instances must not use this derive path.
MapLuaRuntimeStatus LuaHostMapRuntime::RefreshQuestEnpcs(MapSession& session)
{
    MapLuaRuntimeStatus status;
    status.hook        = MapLuaHookKind::Quest;
    status.sessionId   = session.sessionId;
    status.characterId = session.character.has_value() ? session.character->id : 0;
    status.executed    = true;

    HydrateActiveQuestsFromCharacter(session);
    for (const auto& [questId, quest] : session.activeQuests)
    {
        LuaCommandQuestUpdateEnpcs upd;
        upd.playerId = status.characterId;
        upd.questId  = questId;
        commands_.Push(upd);
    }
    DrainCommands(session);
    // A refresh is a standalone derive with no action batch; it must run
    // outside one so it cannot settle a half-applied outer batch's queue.
    assert(session.luaEnpcBatchDepth == 0 &&
           "RefreshQuestEnpcs must run outside a Lua action batch");
    SettleDeferredCommands(session, true);
    return status;
}

// Actor onSpawn hooks are the only producer of the offer/section overhead
// marker. The recorded actions are returned for the caller to apply, so the
// markers land in the same client bundle as the actors they annotate.
// The runtime globals carry the item/shop/guildleve/recipe lookup tables, so
// they are installed once for the whole pass: zone-in and seamless crossing
// dispatch the entire streamed roster, and a per-actor install would rebuild
// every catalog per actor. The per-actor handle resolvers below swap in behind
// the installed globals, which read the host's current resolver at call time.
MapLuaRuntimeStatus LuaHostMapRuntime::CallActorSpawnHooks(
    MapSession&                    session,
    std::uint32_t                  zoneId,
    std::string_view               zoneName,
    std::span<const std::uint32_t> actorIds)
{
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Actor;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(kOnSpawnFunction);
    // Raised by the first actor whose hook runs; the caller skips the apply
    // when no roster entry had an onSpawn to call.
    status.executed = false;

    if (actorIds.empty())
    {
        return status;
    }

    const std::shared_ptr<MapLuaHandleResolver> installResolver =
        MakeHandleResolver(session, zoneId);
    const lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, installResolver);
    if (!globals.Succeeded())
    {
        ShowWarningFmt(
            "lua: actor onSpawn globals install failed: session={} message=\"{}\"",
            session.sessionId,
            buildLuaDiagnosticMessage(
                "failed to install Lua runtime globals", status, globals.message));
        return status;
    }

    preloadActorZoneLayout(host_, zoneName);

    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);

    // One bad script must not cost the rest of the pass its markers, so every
    // per-actor failure below warns and moves on.
    const auto warnActor = [&session](std::uint32_t actorId, std::string_view message)
    {
        ShowWarningFmt(
            "lua: actor onSpawn failed: session={} actor={} message=\"{}\"",
            session.sessionId,
            actorId,
            message);
    };

    // The hooks can record actions that respawn actors, so iterate a copy.
    const std::vector<std::uint32_t> targets(actorIds.begin(), actorIds.end());
    for (const std::uint32_t actorId : targets)
    {
        const MapLuaStaticActorEntry* actor = findActorByActorId(scriptActors_, actorId);
        // Content actors live only on the session roster.
        MapLuaStaticActorEntry contentActor;
        if (actor == nullptr)
        {
            if (const MapContentActorState* rosterActor = findContentRosterActor(session, actorId))
            {
                contentActor = makeContentActorEntry(*rosterActor);
                actor        = &contentActor;
            }
        }
        if (actor == nullptr)
        {
            continue;
        }

        const std::string_view ownerZoneName =
            findActorOwnerZoneName(zones_, actor->actorId, zoneName);
        std::string         baseScriptPath  = buildActorBaseScriptPath(actor->classPath);
        std::string         childScriptPath = buildActorChildScriptPath(ownerZoneName, *actor, host_.Resolver());
        MapLuaRuntimeStatus actorStatus     = makeStatus(
            MapLuaHookKind::Actor,
            session,
            zoneId,
            zoneName,
            childScriptPath.empty() ? baseScriptPath : childScriptPath,
            std::string(kOnSpawnFunction));

        if (baseScriptPath.empty() && childScriptPath.empty())
        {
            warnActor(
                actorId,
                buildLuaDiagnosticMessage(
                    "missing Lua actor script path or function name", actorStatus));
            continue;
        }

        // A fresh resolver per actor keeps each hook's recorded calls merged
        // exactly once, in that actor's own action run. It is installed before
        // the load below so anything a script chunk records at load time lands
        // on the resolver of the actor that pulled it in.
        const std::shared_ptr<MapLuaHandleResolver> handleResolver =
            MakeHandleResolver(session, zoneId);
        host_.SetHandleResolver(handleResolver);

        // Preload the actor's owning zone before child resolution.
        if (ownerZoneName != zoneName)
        {
            preloadActorZoneLayout(host_, ownerZoneName);
        }

        // Resolve base then child so the child wins.
        ActorHookResolutionOutcome outcome;
        sol::function              hookFunction = resolveActorHookFunction(
            host_, luaCache_, baseScriptPath, childScriptPath, kOnSpawnFunction, outcome);

        if (outcome.hardFailure)
        {
            warnActor(
                actorId,
                buildLuaDiagnosticMessage(
                    outcome.failedOnBase ? "failed to load Lua actor base script" : "failed to load Lua actor child script",
                    actorStatus,
                    outcome.failure.message));
            continue;
        }

        if (!hookFunction.valid())
        {
            // onSpawn is optional; an actor without one contributes nothing.
            continue;
        }

        if (!outcome.winningScriptPath.empty())
        {
            // Cache hits retain the default status path.
            actorStatus.scriptPath = outcome.winningScriptPath;
        }

        const std::array<lua::LuaCallbackArgument, 2> arguments = {
            lua::LuaCallbackArgument::Handle(
                lua::LuaHandleKey::Entity({ session.ActorId() })),
            lua::LuaCallbackArgument::Handle(
                lua::LuaHandleKey::Entity({ actor->actorId }))
        };
        lua::LuaCoroutineResult call =
            host_.StartCoroutineAndReadArgumentTable(
                hookFunction,
                arguments,
                0,
                {});
        if (!call.Succeeded())
        {
            if (call.error != lua::LuaHostError::MissingGlobal)
            {
                warnActor(
                    actorId,
                    buildLuaDiagnosticMessage(
                        "failed to call Lua actor function", actorStatus, call.message));
            }
            continue;
        }

        mergeHandleResolverResult(call, actorStatus, handleResolver);
        const bool applied = applyCoroutineResult(
            host_, actorStatus, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration);
        if (actorStatus.eventCoroutineId != 0)
        {
            // A spawn hook has no event to park against; never leak the thread.
            ReleaseCoroutine(actorStatus.eventCoroutineId);
        }

        if (!applied)
        {
            warnActor(actorId, actorStatus.message);
            continue;
        }

        if (!status.executed)
        {
            // The merged batch spans every contributing actor, so name the
            // first one: a rejection logged against the aggregate then points
            // at a real script instead of an empty path.
            status.scriptPath = actorStatus.scriptPath;
        }
        status.executed = true;
        status.runtimeActions.insert(
            status.runtimeActions.end(),
            std::make_move_iterator(actorStatus.runtimeActions.begin()),
            std::make_move_iterator(actorStatus.runtimeActions.end()));
    }

    return status;
}

std::uint64_t LuaHostMapRuntime::CompanyShopActorSource(
    const MapSession& session,
    std::uint32_t     eventOwner) const
{
    constexpr std::string_view    kCompanyShopBase = "actor_templates/populace/PopulaceCompanyShop";
    const MapLuaStaticActorEntry* actor            = findEventHookActor(scriptActors_, staticActors_, eventOwner);
    if (actor == nullptr || buildActorBaseScriptPath(actor->classPath) != kCompanyShopBase)
    {
        return 0;
    }

    return luaActorSourceIdentity(session, *actor);
}

std::uint32_t LuaHostMapRuntime::FindWorldScriptActorId(
    std::uint32_t    zoneId,
    std::string_view uniqueId,
    std::string_view privateAreaName,
    std::uint32_t    privateAreaType) const
{
    if (uniqueId.empty())
    {
        return 0;
    }
    for (const MapLuaStaticActorEntry& entry : scriptActors_)
    {
        if (entry.actorName != uniqueId || !NpcActorIdInZone(entry.actorId, zoneId))
        {
            continue;
        }

        const bool scopeMatches = privateAreaName.empty()
                                      ? entry.privateAreaName.empty()
                                      : entry.privateAreaName == privateAreaName &&
                                            entry.privateAreaLevel == privateAreaType;
        if (scopeMatches)
        {
            return entry.actorId;
        }
    }

    // Private areas may fall back to public rows, never the reverse.
    if (!privateAreaName.empty())
    {
        for (const MapLuaStaticActorEntry& entry : scriptActors_)
        {
            if (entry.actorName == uniqueId && entry.privateAreaName.empty() &&
                NpcActorIdInZone(entry.actorId, zoneId))
            {
                return entry.actorId;
            }
        }
    }

    return 0;
}

std::vector<std::uint32_t> LuaHostMapRuntime::FindStreamedScriptActorIds(
    std::span<const std::uint32_t> streamedActorIds,
    std::string_view               uniqueId,
    std::string_view               privateAreaName,
    std::uint32_t                  privateAreaType) const
{
    std::vector<std::uint32_t> resolved;
    if (uniqueId.empty() || streamedActorIds.empty())
    {
        return resolved;
    }
    const auto isStreamed = [streamedActorIds](std::uint32_t actorId)
    {
        return std::find(streamedActorIds.begin(), streamedActorIds.end(), actorId) !=
               streamedActorIds.end();
    };

    for (const MapLuaStaticActorEntry& entry : scriptActors_)
    {
        if (entry.actorName != uniqueId || !isStreamed(entry.actorId))
        {
            continue;
        }

        const bool scopeMatches = privateAreaName.empty()
                                      ? entry.privateAreaName.empty()
                                      : entry.privateAreaName == privateAreaName &&
                                            entry.privateAreaLevel == privateAreaType;
        if (scopeMatches)
        {
            resolved.push_back(entry.actorId);
        }
    }
    if (!resolved.empty())
    {
        return resolved;
    }

    // Private areas may fall back to public rows, never the reverse.
    if (!privateAreaName.empty())
    {
        for (const MapLuaStaticActorEntry& entry : scriptActors_)
        {
            if (entry.actorName == uniqueId && entry.privateAreaName.empty() &&
                isStreamed(entry.actorId))
            {
                resolved.push_back(entry.actorId);
            }
        }
    }

    return resolved;
}

std::optional<PlayerEquipmentBonuses> LuaHostMapRuntime::CalculateEquipmentBonuses(
    const CharacterCore& character)
{
    const auto level = character.classLevels.GetLevelForClassId(character.parameters.mainSkill);
    if (!level.has_value())
    {
        return std::nullopt;
    }

    std::vector<lua::LuaCallbackTableField> items;
    std::vector<std::uint64_t>              counted;
    std::array<std::int32_t, 6>             toolStats{};
    const auto*                             normal = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normal != nullptr)
    {
        for (const auto& equipment : character.activeEquipment.entries)
        {
            if (!equipment.normalItemIndex.has_value() ||
                *equipment.normalItemIndex >= normal->items.size() ||
                std::ranges::find(counted, equipment.serverItemId) != counted.end())
            {
                continue;
            }
            const auto& item    = normal->items[*equipment.normalItemIndex];
            const auto  catalog = FindItemData(item.itemId);
            if (item.serverItemId != equipment.serverItemId ||
                item.itemId != equipment.itemId || !catalog.has_value() ||
                (catalog->durability > 0U && item.modifiers.has_value() &&
                 item.modifiers->durability == 0U))
            {
                continue;
            }
            counted.push_back(item.serverItemId);
            bool fullEffect = true;
            if (item.modifiers.has_value())
            {
                const auto& modifiers = *item.modifiers;
                fullEffect            = modifiers.durability <= catalog->durability && modifiers.param1 == 0 && modifiers.param2 == 0 && modifiers.param3 == 0;
            }
            else
            {
                fullEffect = catalog->durability == 0;
            }
            std::vector<lua::LuaCallbackTableField> ids;
            std::vector<lua::LuaCallbackTableField> values;
            for (std::size_t index = 0; index < catalog->wornParameterIds.size(); ++index)
            {
                ids.push_back(lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(index + 1), catalog->wornParameterIds[index]));
                values.push_back(lua::LuaCallbackTableField::NumberIndex(
                    static_cast<std::int32_t>(index + 1), catalog->wornParameterValues[index]));
            }
            // The wire quality, which gates the client's pair, is the stack quality.
            if (item.quality > 1U && catalog->hqParameterId >= 0)
            {
                const auto index = static_cast<std::int32_t>(ids.size() + 1);
                ids.push_back(lua::LuaCallbackTableField::NumberIndex(index, catalog->hqParameterId));
                values.push_back(lua::LuaCallbackTableField::NumberIndex(index, catalog->hqParameterValue));
            }
            if (item.modifiers.has_value() && ClassIdValue(character.parameters.mainSkill) >= 1U &&
                ClassIdValue(character.parameters.mainSkill) <= 44U)
            {
                // Compatibility1001 has literal100 in every source job1-job44 cell.
                // Its ratio is1; missing or unsupported tier restrictions stay inactive.
                for (const auto packed : item.modifiers->materia)
                {
                    const auto type  = static_cast<std::uint16_t>(packed & 0xFFU);
                    const auto grade = static_cast<std::uint16_t>(packed >> 8U);
                    if (type == 0 || grade > 15)
                    {
                        continue;
                    }
                    const auto effect = std::ranges::find(kMateriaWornCatalog, type, &MateriaWornCatalogRow::type);
                    const auto family = std::ranges::find(kMateriaConversionCatalog, type, &MateriaConversionCatalogRow::rowId);
                    if (effect == kMateriaWornCatalog.end() || family == kMateriaConversionCatalog.end())
                    {
                        continue;
                    }
                    const auto tier = FindItemData(family->tierItemIds[grade / 4U]);
                    if (!tier.has_value() || tier->compatibility != 1001 || tier->levelType != 0 ||
                        tier->equipmentLevel < 0 || tier->equipmentLevel > *level)
                    {
                        continue;
                    }
                    for (std::size_t bonus = 0; bonus < effect->parameterIds.size(); ++bonus)
                    {
                        if (effect->parameterIds[bonus] < 0)
                        {
                            continue;
                        }
                        const auto index = static_cast<std::int32_t>(ids.size() + 1);
                        ids.push_back(lua::LuaCallbackTableField::NumberIndex(index, effect->parameterIds[bonus]));
                        values.push_back(lua::LuaCallbackTableField::NumberIndex(index, effect->gradeValues[bonus][grade]));
                    }
                }
            }
            if (!EquipmentTribeAdmits(catalog->equipTribe, character.tribe))
            {
                continue;
            }
            // Armor and accessory ids; only their Defense has a quality step.
            std::int32_t defense = catalog->armorDefense;
            if (item.itemId >= 8000000U && item.itemId < 10000000U)
            {
                defense = HighQualityValue(defense, item.quality, kHighQualityArmorDefensePercent);
            }
            const auto degrade = EquipmentDegradePercent(character, item, *catalog);
            defense            = ScaleEquipmentValue(defense, degrade);
            // Only the primary tool's own values count. The quality and degrade steps are server policy.
            if (equipment.equipSlot == 0U && catalog->equipPoint == 39 && fullEffect &&
                (catalog->mainSkill == 0 || catalog->mainSkill == static_cast<std::int32_t>(ClassIdValue(character.parameters.mainSkill))))
            {
                const std::array<std::uint16_t, 6> base = {
                    catalog->toolCraftsmanship,
                    catalog->toolMagicCraftsmanship,
                    catalog->toolControl,
                    catalog->toolGathering,
                    catalog->toolOutput,
                    catalog->toolPerception,
                };
                for (std::size_t index = 0; index < base.size(); ++index)
                {
                    // The quality step raises by at least 1, so an absent value stays absent.
                    if (base[index] != 0)
                    {
                        toolStats[index] = ScaleEquipmentValue(
                            HighQualityValue(base[index], item.quality, kHighQualityToolStatPercent), degrade);
                    }
                }
            }
            auto entry       = lua::LuaCallbackTableField::Table("", {
                                                                         lua::LuaCallbackTableField::Boolean("fullEffect", fullEffect),
                                                                         lua::LuaCallbackTableField::Number("level", catalog->equipmentLevel),
                                                                         lua::LuaCallbackTableField::Number("mainSkill", catalog->mainSkill),
                                                                         lua::LuaCallbackTableField::Number("defense", defense),
                                                                         lua::LuaCallbackTableField::Table("ids", std::move(ids)),
                                                                         lua::LuaCallbackTableField::Table("values", std::move(values)),
                                                                         lua::LuaCallbackTableField::Number("conditionId", catalog->conditionId),
                                                                         lua::LuaCallbackTableField::Number("conditionValue", catalog->conditionValue),
                                                                         lua::LuaCallbackTableField::Number("conditionalParameterId", catalog->conditionalParameterId),
                                                                         lua::LuaCallbackTableField::Number("conditionalParameterValue", catalog->conditionalParameterValue),
                                                                     });
            entry.key        = lua::LuaCallbackTableFieldKey::Integer;
            entry.integerKey = static_cast<std::int32_t>(items.size() + 1);
            items.push_back(std::move(entry));
        }
    }
    if (items.empty())
    {
        return PlayerEquipmentBonuses{};
    }
    if (!host_.LoadScriptCached("globals/equipment_parameters.lua").Succeeded())
    {
        return std::nullopt;
    }
    sol::function function = host_.ResolveFunctionFromScriptCache(
        "globals/equipment_parameters.lua", "calculateWornBonuses");
    if (!function.valid())
    {
        return std::nullopt;
    }
    const std::array arguments = {
        lua::LuaCallbackArgument::Table(std::move(items), {}),
        lua::LuaCallbackArgument::Number(std::max<std::uint16_t>(*level, 1)),
        lua::LuaCallbackArgument::Number(static_cast<double>(ClassIdValue(character.parameters.mainSkill))),
        lua::LuaCallbackArgument::Boolean(std::ranges::any_of(character.statusEffects, [](const CharacterStatusEffect& row)
                                                              {
                                                                  return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Sanction);
                                                              })),
    };
    const auto result = host_.CallFunctionWithResult(function, arguments);
    if (!result.Succeeded() || result.returnValues.size() != 38)
    {
        return std::nullopt;
    }
    PlayerEquipmentBonuses bonuses;
    const std::array       destinations = {
        &bonuses.hp,
        &bonuses.mp,
        &bonuses.strength,
        &bonuses.vitality,
        &bonuses.dexterity,
        &bonuses.intelligence,
        &bonuses.mind,
        &bonuses.piety,
        &bonuses.accuracy,
        &bonuses.evasion,
        &bonuses.defense,
        &bonuses.attack,
        &bonuses.magicAccuracy,
        &bonuses.magicEvasion,
        &bonuses.criticalHitRating,
        &bonuses.attackMagicPotency,
        &bonuses.healingMagicPotency,
        &bonuses.fireResistance,
        &bonuses.iceResistance,
        &bonuses.windResistance,
        &bonuses.earthResistance,
        &bonuses.lightningResistance,
        &bonuses.waterResistance,
        &bonuses.craftsmanship,
        &bonuses.magicCraftsmanship,
        &bonuses.control,
        &bonuses.gathering,
        &bonuses.output,
        &bonuses.perception,
        &bonuses.criticalHitEvasion,
        &bonuses.criticalHitAttackPower,
        &bonuses.criticalHitResilience,
        &bonuses.enhancementMagicPotency,
        &bonuses.enfeeblingMagicPotency,
        &bonuses.magicCritPotency,
        &bonuses.parry,
        &bonuses.blockRate,
        &bonuses.storeTp,
    };
    for (std::size_t index = 0; index < destinations.size(); ++index)
    {
        const auto& value = result.returnValues[index];
        if (value.type != lua::LuaCallbackArgumentType::Number ||
            !std::isfinite(value.numberValue) || std::trunc(value.numberValue) != value.numberValue ||
            value.numberValue < std::numeric_limits<std::int32_t>::min() ||
            value.numberValue > std::numeric_limits<std::int32_t>::max())
        {
            return std::nullopt;
        }
        *destinations[index] = static_cast<std::int32_t>(value.numberValue);
    }
    bonuses.craftsmanship += toolStats[0];
    bonuses.magicCraftsmanship += toolStats[1];
    bonuses.control += toolStats[2];
    bonuses.gathering += toolStats[3];
    bonuses.output += toolStats[4];
    bonuses.perception += toolStats[5];
    return bonuses;
}

std::optional<MapLuaResourceMedicineDefinition> LuaHostMapRuntime::FindResourceMedicineData(std::uint32_t itemId) const
{
    // Closed source rows share recast_group 2; tuning stays in the loaded catalog.
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Resource)
    {
        return std::nullopt;
    }
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object catalog = rootObject.as<sol::table>()["consumableCatalog"];
    if (catalog.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object object = catalog.as<sol::table>()[itemId];
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row          = object.as<sol::table>();
    sol::object family       = row["family"];
    const auto  recast       = readAirshipUnsigned(row["recast"]);
    sol::object duration     = row["duration"];
    sol::object effectObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        !recast || *recast == 0U || duration.get_type() != sol::type::number || duration.as<double>() != 0.0 || effectObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    MapLuaResourceMedicineDefinition result;
    result.recast      = *recast;
    sol::table effects = effectObject.as<sol::table>();
    if (effects.size() == 0U || effects.size() > 2U)
    {
        return std::nullopt;
    }
    for (std::size_t index = 1; index <= effects.size(); ++index)
    {
        sol::object effect = effects[index];
        if (effect.get_type() != sol::type::table)
        {
            return std::nullopt;
        }
        sol::table  value    = effect.as<sol::table>();
        sol::object kind     = value["kind"];
        sol::object resource = value["resource"];
        sol::object flat     = value["flat"];
        const auto  percent  = readAirshipUnsigned(value["percent"]);
        const auto  cap      = readAirshipUnsigned(value["cap"]);
        if (kind.get_type() != sol::type::string || kind.as<std::string>() != "recover" ||
            resource.get_type() != sol::type::string || flat.get_type() != sol::type::nil ||
            !percent || *percent == 0U || *percent > 100U || !cap || *cap == 0U)
        {
            return std::nullopt;
        }
        const auto name = resource.as<std::string>();
        if (name == "HP" && result.hpPercent == 0U)
        {
            result.hpPercent = *percent;
            result.hpCap     = *cap;
        }
        else if (name == "MP" && result.mpPercent == 0U)
        {
            result.mpPercent = *percent;
            result.mpCap     = *cap;
        }
        else
        {
            return std::nullopt;
        }
    }
    return result;
}

std::optional<MapLuaAttributeMedicineDefinition> LuaHostMapRuntime::FindAttributeMedicineData(std::uint32_t itemId) const
{
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Attribute)
    {
        return std::nullopt;
    }
    const auto* nativeFamily = FindAttributeMedicineFamily(rule->statusId);
    if (nativeFamily == nullptr)
    {
        return std::nullopt;
    }
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  root            = rootObject.as<sol::table>();
    sol::object catalogObject   = root["consumableCatalog"];
    sol::object modifiersObject = root["modifier"];
    if (catalogObject.get_type() != sol::type::table || modifiersObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object rowObject = catalogObject.as<sol::table>()[itemId];
    if (rowObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row           = rowObject.as<sol::table>();
    sol::object family        = row["family"];
    const auto  duration      = readAirshipUnsigned(row["duration"]);
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        !duration || *duration != nativeFamily->durationSeconds || !recast || *recast == 0U ||
        effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table        effects = effectsObject.as<sol::table>();
    const std::size_t count   = nativeFamily->secondaryModifier ? 2U : 1U;
    if (effects.size() != count)
    {
        return std::nullopt;
    }
    MapLuaAttributeMedicineDefinition result;
    result.statusId       = nativeFamily->statusId;
    result.duration       = *duration;
    result.recast         = *recast;
    result.attributeCount = count;
    sol::table modifiers  = modifiersObject.as<sol::table>();
    for (std::size_t index = 0; index < count; ++index)
    {
        sol::object effectObject = effects[index + 1U];
        if (effectObject.get_type() != sol::type::table)
        {
            return std::nullopt;
        }
        sol::table  effect  = effectObject.as<sol::table>();
        sol::object kind    = effect["kind"];
        sol::object name    = effect["modifier"];
        sol::object flat    = effect["flat"];
        const auto  percent = readAirshipUnsigned(effect["percent"]);
        const auto  cap     = readAirshipUnsigned(effect["cap"]);
        if (kind.get_type() != sol::type::string || kind.as<std::string>() != "mod" ||
            name.get_type() != sol::type::string || flat.get_type() != sol::type::nil ||
            !percent || *percent == 0U || *percent > 100U || !cap || *cap == 0U)
        {
            return std::nullopt;
        }
        sol::object modifier         = modifiers[name.as<std::string>()];
        const auto  expectedModifier = index == 0U ? nativeFamily->primaryModifier : *nativeFamily->secondaryModifier;
        const auto  maximumCap       = index == 0U ? nativeFamily->primaryCap : nativeFamily->secondaryCap;
        if (modifier.get_type() != sol::type::number || modifier.as<double>() != expectedModifier || *cap > maximumCap)
        {
            return std::nullopt;
        }
        result.attributes[index] = { expectedModifier, *percent, *cap };
    }
    return result;
}

std::optional<MapLuaTonicMedicineDefinition> LuaHostMapRuntime::FindTonicMedicineData(std::uint32_t itemId) const
{
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Tonic)
    {
        return std::nullopt;
    }
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object catalog = rootObject.as<sol::table>()["consumableCatalog"];
    if (catalog.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object object = catalog.as<sol::table>()[itemId];
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row           = object.as<sol::table>();
    sol::object family        = row["family"];
    sol::object duration      = row["duration"];
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        duration.get_type() != sol::type::number || duration.as<double>() != 0.0 ||
        !recast || *recast != rule->recastSeconds || effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table effects = effectsObject.as<sol::table>();
    if (effects.size() != 1U)
    {
        return std::nullopt;
    }
    sol::object effectObject = effects[1];
    if (effectObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  effect    = effectObject.as<sol::table>();
    sol::object kind      = effect["kind"];
    sol::object qualifier = effect["qualifier"];
    if (kind.get_type() != sol::type::string || kind.as<std::string>() != "raise" ||
        qualifier.get_type() != sol::type::string || qualifier.as<std::string>() != "standard")
    {
        return std::nullopt;
    }
    return MapLuaTonicMedicineDefinition{ *recast };
}

std::optional<MapLuaHarmfulMedicineDefinition> LuaHostMapRuntime::FindHarmfulMedicineData(std::uint32_t itemId) const
{
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Harmful)
    {
        return std::nullopt;
    }
    const std::uint32_t statusId          = rule->statusId;
    const std::uint32_t secondaryStatusId = rule->secondaryStatusId;
    sol::state_view     state(host_.RawState());
    sol::object         rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object catalog = rootObject.as<sol::table>()["consumableCatalog"];
    if (catalog.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object object = catalog.as<sol::table>()[itemId];
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row           = object.as<sol::table>();
    sol::object family        = row["family"];
    const auto  duration      = readAirshipUnsigned(row["duration"]);
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        !duration || *duration != rule->durationSeconds || !recast || *recast != rule->recastSeconds || effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table effects = effectsObject.as<sol::table>();
    if (effects.size() != (secondaryStatusId == 0U ? 1U : 2U))
    {
        return std::nullopt;
    }
    std::array<std::uint32_t, 2> magnitudes{};
    for (std::size_t index = 1U; index <= effects.size(); ++index)
    {
        sol::object effectObject = effects[index];
        if (effectObject.get_type() != sol::type::table)
        {
            return std::nullopt;
        }
        sol::table  effect          = effectObject.as<sol::table>();
        sol::object kind            = effect["kind"];
        sol::object magnitudeObject = effect["magnitude"];
        const auto  status          = readAirshipUnsigned(effect["status"]);
        const auto  effectDuration  = readAirshipUnsigned(effect["duration"]);
        const auto  magnitude       = readAirshipUnsigned(magnitudeObject);
        const auto  expected        = index == 1U ? statusId : secondaryStatusId;
        const bool  hasMagnitude    = magnitudeObject.get_type() != sol::type::nil;
        if (kind.get_type() != sol::type::string || kind.as<std::string>() != "status" ||
            !status || *status != expected || !effectDuration || *effectDuration != *duration ||
            (hasMagnitude && !magnitude))
        {
            return std::nullopt;
        }
        magnitudes[index - 1U] = magnitude.value_or(0U);
    }
    return MapLuaHarmfulMedicineDefinition{ *duration, *recast, statusId, secondaryStatusId, magnitudes[0], magnitudes[1] };
}

std::optional<MapLuaCleanseMedicineDefinition> LuaHostMapRuntime::FindCleanseMedicineData(std::uint32_t itemId) const
{
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Cleanse)
    {
        return std::nullopt;
    }
    MapLuaCleanseMedicineDefinition result;
    result.recast      = rule->recastSeconds;
    result.statusCount = rule->secondaryStatusId == 0U ? 1U : 2U;
    result.statusIds   = { rule->statusId, rule->secondaryStatusId };
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object catalog = rootObject.as<sol::table>()["consumableCatalog"];
    if (catalog.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object object = catalog.as<sol::table>()[itemId];
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row           = object.as<sol::table>();
    sol::object family        = row["family"];
    sol::object duration      = row["duration"];
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        duration.get_type() != sol::type::number || duration.as<double>() != 0.0 ||
        !recast || *recast != result.recast || effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  effects    = effectsObject.as<sol::table>();
    std::size_t entryCount = 0U;
    for (const auto& entry : effects)
    {
        const sol::object& key = entry.first;
        if (key.get_type() != sol::type::number)
        {
            return std::nullopt;
        }
        const double index = key.as<double>();
        if (index != 1.0 && !(result.statusCount == 2U && index == 2.0))
        {
            return std::nullopt;
        }
        ++entryCount;
    }
    if (entryCount != result.statusCount)
    {
        return std::nullopt;
    }
    for (std::size_t index = 0U; index < result.statusCount; ++index)
    {
        sol::object effectObject = effects[index + 1U];
        if (effectObject.get_type() != sol::type::table)
        {
            return std::nullopt;
        }
        sol::table  effect = effectObject.as<sol::table>();
        sol::object kind   = effect["kind"];
        const auto  status = readAirshipUnsigned(effect["status"]);
        if (kind.get_type() != sol::type::string || kind.as<std::string>() != "cleanse" ||
            !status || *status != result.statusIds[index])
        {
            return std::nullopt;
        }
    }
    return result;
}

std::optional<MapLuaProtectMedicineDefinition> LuaHostMapRuntime::FindProtectMedicineData(std::uint32_t itemId) const
{
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Protect)
    {
        return std::nullopt;
    }
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object catalog = rootObject.as<sol::table>()["consumableCatalog"];
    if (catalog.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object object = catalog.as<sol::table>()[itemId];
    if (object.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  row           = object.as<sol::table>();
    sol::object family        = row["family"];
    const auto  duration      = readAirshipUnsigned(row["duration"]);
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "medicine" ||
        !duration || *duration != rule->durationSeconds || !recast || *recast != rule->recastSeconds || effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table effects = effectsObject.as<sol::table>();
    if (effects.size() != 1U)
    {
        return std::nullopt;
    }
    sol::object effectObject = effects[1];
    if (effectObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  effect         = effectObject.as<sol::table>();
    sol::object kind           = effect["kind"];
    const auto  status         = readAirshipUnsigned(effect["status"]);
    const auto  effectDuration = readAirshipUnsigned(effect["duration"]);
    if (kind.get_type() != sol::type::string || kind.as<std::string>() != "status" ||
        !status || *status != rule->statusId ||
        !effectDuration || *effectDuration != *duration)
    {
        return std::nullopt;
    }
    return MapLuaProtectMedicineDefinition{ *duration, *recast, *status };
}

std::optional<MapLuaFoodDefinition> LuaHostMapRuntime::FindFoodData(std::uint32_t itemId) const
{
    // Project the loaded generated catalog; this is not another identity/value authority.
    sol::state_view state(host_.RawState());
    sol::object     rootObject = state["bahamut"];
    if (rootObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::table  root            = rootObject.as<sol::table>();
    sol::object catalogObject   = root["consumableCatalog"];
    sol::object modifiersObject = root["modifier"];
    if (catalogObject.get_type() != sol::type::table || modifiersObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    sol::object rowObject = catalogObject.as<sol::table>()[itemId];
    if (rowObject.get_type() != sol::type::table)
    {
        // A usable food with no generated stat profile is EXP-only: the same
        // Well Fed status and experience bonus, with no attribute entries.
        const auto item = FindItemData(itemId);
        if (!item || item->category != "Normal/FoodItem" || !item->isUseable)
        {
            return std::nullopt;
        }
        MapLuaFoodDefinition exclusive;
        exclusive.itemId            = itemId;
        exclusive.duration          = item->effectDurationSeconds;
        exclusive.recast            = item->recastSeconds;
        exclusive.experiencePercent = kFoodExperiencePercent;
        return exclusive;
    }
    sol::table  row           = rowObject.as<sol::table>();
    sol::object family        = row["family"];
    const auto  duration      = readAirshipUnsigned(row["duration"]);
    const auto  recast        = readAirshipUnsigned(row["recast"]);
    sol::object effectsObject = row["effects"];
    if (family.get_type() != sol::type::string || family.as<std::string>() != "food" ||
        !duration || !recast || effectsObject.get_type() != sol::type::table)
    {
        return std::nullopt;
    }
    MapLuaFoodDefinition definition;
    definition.itemId       = itemId;
    definition.duration     = *duration;
    definition.recast       = *recast;
    bool       status       = false;
    bool       experience   = false;
    const auto signedNumber = [](const sol::object& object) -> std::optional<std::int32_t>
    {
        if (object.get_type() != sol::type::number)
        {
            return std::nullopt;
        }
        const auto value = object.as<double>();
        if (!std::isfinite(value) || value != std::trunc(value) || value < 0 || value > INT32_MAX)
        {
            return std::nullopt;
        }
        return static_cast<std::int32_t>(value);
    };
    sol::table effects   = effectsObject.as<sol::table>();
    sol::table modifiers = modifiersObject.as<sol::table>();
    for (std::size_t index = 1; index <= effects.size(); ++index)
    {
        sol::object effectObject = effects[index];
        if (effectObject.get_type() != sol::type::table)
        {
            return std::nullopt;
        }
        sol::table  effect     = effectObject.as<sol::table>();
        sol::object kindObject = effect["kind"];
        if (kindObject.get_type() != sol::type::string)
        {
            return std::nullopt;
        }
        const auto kind = kindObject.as<std::string>();
        if (kind == "status")
        {
            const auto id      = readAirshipUnsigned(effect["status"]);
            const auto seconds = readAirshipUnsigned(effect["duration"]);
            if (status || !id || *id != static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed) || !seconds || *seconds != *duration)
            {
                return std::nullopt;
            }
            status = true;
        }
        else if (kind == "exp")
        {
            const auto percent = readAirshipUnsigned(effect["percent"]);
            if (experience || !percent)
            {
                return std::nullopt;
            }
            definition.experiencePercent = *percent;
            experience                   = true;
        }
        else if (kind == "mod")
        {
            sol::object name = effect["modifier"];
            if (name.get_type() != sol::type::string)
            {
                return std::nullopt;
            }
            const auto id      = signedNumber(modifiers[name.as<std::string>()]);
            const auto flat    = signedNumber(effect["flat"]);
            const auto percent = signedNumber(effect["percent"]);
            const auto cap     = signedNumber(effect["cap"]);
            if (!id || !PlayerFoodParameter(CharacterParameters{}, static_cast<std::uint32_t>(*id)) ||
                (flat.has_value() == percent.has_value()) || (percent && !cap))
            {
                return std::nullopt;
            }
            definition.attributes.push_back({ static_cast<std::uint32_t>(*id), flat, percent, cap });
        }
        else
        {
            return std::nullopt;
        }
    }
    return status && experience ? std::optional(std::move(definition)) : std::nullopt;
}

std::optional<MapLuaItemEntry> LuaHostMapRuntime::FindItemData(
    std::uint32_t itemId) const
{
    const auto found = std::find_if(
        items_.begin(),
        items_.end(),
        [itemId](const MapLuaItemEntry& entry)
        {
            return entry.itemId == itemId;
        });
    if (found == items_.end())
    {
        return std::nullopt;
    }

    return *found;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallEventHook(
    MapSession&                                  session,
    std::uint32_t                                zoneId,
    std::string_view                             zoneName,
    std::string_view                             functionName,
    std::span<const MapLuaRuntimeActionArgument> callbackArguments)
{
    MapLuaRuntimeStatus status =
        makeStatus(
            MapLuaHookKind::Event,
            session,
            zoneId,
            zoneName,
            {},
            std::string(functionName));
    status.dispatchProvenance = functionName == kOnEventStartedFunction
                                    ? MapLuaDispatchProvenance::EventStart
                                    : MapLuaDispatchProvenance::EventFinish;
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (session.currentEventOwner == 0 || session.currentEventName.empty())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing current event for Lua event hook", status);
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    preloadActorZoneLayout(host_, zoneName);

    sol::function hookFunction;

    std::vector<lua::LuaCallbackArgument> arguments;
    arguments.reserve(4);
    arguments.push_back(lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Entity({ session.ActorId() })));

    const MapDirectorState* director =
        findDirectorByActorId(session, session.currentEventOwner);
    if (director != nullptr)
    {
        status.scriptPath = buildDirectorScriptPath(director->scriptPath);

        if (host_.HasCachedDirectorEntity(director->scriptPath))
        {
            hookFunction = host_.ResolveFunctionFromDirectorEntity(
                director->scriptPath, functionName);
            if (!hookFunction.valid())
            {
                status.executed = false;
                return status;
            }
        }
        else
        {
            if (status.scriptPath.empty())
            {
                status.executed = false;
                return status;
            }

            lua::LuaHostStatus load = host_.LoadScriptCached(status.scriptPath);
            if (!load.Succeeded())
            {
                if (isOptionalMissingScript(load))
                {
                    status.executed = false;
                    return status;
                }

                status.executed = false;
                status.error    = MapLuaRuntimeError::HookFailed;
                status.message  = buildLuaDiagnosticMessage(
                    "failed to load Lua event director script",
                    status,
                    load.message);
                return status;
            }
            hookFunction = host_.ResolveFunctionFromScriptCache(
                status.scriptPath, functionName);
        }

        arguments.push_back(lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ director->actorId })));
    }
    else
    {
        const MapLuaStaticActorEntry* actor =
            findEventHookActor(scriptActors_, staticActors_, session.currentEventOwner);

        MapLuaStaticActorEntry contentActor;
        if (actor == nullptr)
        {
            if (const MapContentActorState* rosterActor =
                    findContentRosterActor(session, session.currentEventOwner))
            {
                contentActor = makeContentActorEntry(*rosterActor);
                actor        = &contentActor;
            }
        }

        // The owner's summoned retainer has a script for exactly as long as its
        // binding lives; another session's binding names no actor here.
        MapLuaStaticActorEntry retainerActor;
        if (actor == nullptr && session.sentRetainerSpawn && session.currentSpawnedRetainer.has_value() &&
            session.character.has_value() && session.currentSpawnedRetainer->actorId == session.currentEventOwner &&
            session.currentSpawnedRetainer->ownerCharacterId == session.character->id)
        {
            const RetainerMeetingRetainerState& retainer        = *session.currentSpawnedRetainer;
            std::optional<std::string>          scriptClassPath = BuildNpcScriptPath(retainer.actorClassPath);
            std::optional<std::string>          className       = BuildNpcClassName(retainer.actorClassPath);
            if (scriptClassPath.has_value() && className.has_value())
            {
                retainerActor.actorId      = retainer.actorId;
                retainerActor.actorName    = retainer.customDisplayName;
                retainerActor.actorClassId = retainer.actorClassId;
                retainerActor.classPath    = std::move(*scriptClassPath);
                retainerActor.className    = std::move(*className);
                actor                      = &retainerActor;
            }
        }

        if (actor == nullptr)
        {
            status.executed = false;
            return status;
        }

        // An exit line acts only for a player inside the actor's own private area.
        if (actor->className == "PrivateAreaPastExit" && session.currentEventName == "exit" && !actor->privateAreaName.empty() &&
            (!session.character.has_value() || session.character->currentPrivateArea != actor->privateAreaName ||
             session.character->currentPrivateAreaType != actor->privateAreaLevel))
        {
            status.executed = false;
            return status;
        }

        if (isCommandActor(*actor))
        {
            status.scriptPath = buildCommandScriptPath(*actor);
            if (status.scriptPath.empty())
            {
                status.executed = false;
                return status;
            }

            lua::LuaHostStatus load = host_.LoadScriptCached(status.scriptPath);
            if (!load.Succeeded())
            {
                if (isOptionalMissingScript(load))
                {
                    status.executed = false;
                    return status;
                }

                status.executed = false;
                status.error    = MapLuaRuntimeError::HookFailed;
                status.message  = buildLuaDiagnosticMessage(
                    "failed to load Lua event command script",
                    status,
                    load.message);
                return status;
            }
            hookFunction = host_.ResolveFunctionFromScriptCache(
                status.scriptPath, functionName);
        }
        else
        {
            const std::string_view ownerZoneName =
                findActorOwnerZoneName(zones_, actor->actorId, zoneName);
            // Preload the actor's owning zone before child resolution.
            if (ownerZoneName != zoneName)
            {
                preloadActorZoneLayout(host_, ownerZoneName);
            }

            std::string baseScriptPath = buildActorBaseScriptPath(actor->classPath);
            std::string childScriptPath =
                buildActorChildScriptPath(ownerZoneName, *actor, host_.Resolver());

            // Cache misses resolve base then child.
            ActorHookResolutionOutcome outcome;
            sol::function              resolvedFunction = resolveActorHookFunction(
                host_, luaCache_, baseScriptPath, childScriptPath, functionName, outcome);

            if (outcome.hardFailure)
            {
                status.executed = false;
                status.error    = MapLuaRuntimeError::HookFailed;
                status.message  = buildLuaDiagnosticMessage(
                    outcome.failedOnBase ? "failed to load Lua event actor base script" : "failed to load Lua event actor child script",
                    status,
                    outcome.failure.message);
                return status;
            }

            const bool loadedScript = resolvedFunction.valid();
            if (loadedScript)
            {
                if (!outcome.winningScriptPath.empty())
                {
                    status.scriptPath = outcome.winningScriptPath;
                }
                hookFunction = resolvedFunction;
            }
            else
            {
                status.executed = false;
                return status;
            }
        }

        arguments.push_back(lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ actor->actorId })));
    }

    if (functionName == kOnEventStartedFunction)
    {
        if (!appendCurrentEventArguments(status, session, arguments))
        {
            return status;
        }
    }
    else
    {
        std::vector<lua::LuaCallbackArgument> decodedArguments =
            makeLuaCallbackArguments(callbackArguments);
        arguments.insert(
            arguments.end(),
            std::make_move_iterator(decodedArguments.begin()),
            std::make_move_iterator(decodedArguments.end()));
    }

    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            {});
    if (!call.Succeeded())
    {
        if (call.error == lua::LuaHostError::MissingGlobal)
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua event hook function", status, call.message);
        return status;
    }

    CharacterCore* eventCharacter = session.character.has_value() ? &*session.character : nullptr;
    mergeHandleResolverResult(call, status, handleResolver);
    ApplySavedRetainerTransfers(session, handleResolver);
    if (!applyCoroutineResult(
            host_, status, call, staticActors_, mobSpawnPoints_, eventCharacter, instanceGeneration, &session.pendingClientSends))
    {
        return status;
    }

    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        call.recordedCalls,
        status.characterId);
    DrainCommands(session);
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallEventStartedHook(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName)
{
    return CallEventHook(
        session,
        zoneId,
        zoneName,
        kOnEventStartedFunction,
        {});
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallEventUpdateHook(
    MapSession&                                  session,
    std::uint32_t                                zoneId,
    std::string_view                             zoneName,
    std::span<const MapLuaRuntimeActionArgument> arguments)
{
    return CallEventHook(
        session,
        zoneId,
        zoneName,
        "onEventUpdate",
        arguments);
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallContentHook(
    const MapSession& session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::uint32_t     contentAreaId,
    std::string_view  functionName)
{
    const MapContentAreaState* contentArea =
        findContentAreaById(session, contentAreaId);
    std::string scriptPath;
    if (contentArea != nullptr && contentArea->guildleveId != 0)
    {
        const auto                        definition = FindGuildleveDefinition(contentArea->guildleveId);
        const auto*                       owner      = findDirectorByActorId(session, contentArea->guildleveDirectorActorId);
        const CharacterRegionalGuildleve* journal    = nullptr;
        if (session.character)
        {
            const auto entry = std::find_if(session.character->regionalGuildleves.begin(),
                                            session.character->regionalGuildleves.end(),
                                            [contentArea](const auto& row)
                                            {
                                                return row.guildleveId == contentArea->guildleveId;
                                            });
            if (entry != session.character->regionalGuildleves.end())
            {
                journal = &*entry;
            }
        }
        if (definition && definition->catalog.placement && owner != nullptr && owner->isOwned && owner->guildleve &&
            owner->guildleve->guildleveId == contentArea->guildleveId &&
            owner->guildleve->attemptCount == contentArea->guildleveAttemptCount && journal != nullptr &&
            journal->attemptCount == contentArea->guildleveAttemptCount &&
            definition->contentScript == contentArea->contentScript &&
            definition->catalog.placement->contentAreaName == contentArea->areaName)
        {
            scriptPath = "guildleves/" + definition->contentScript;
        }
    }
    else if (contentArea != nullptr)
    {
        scriptPath = resolveNormalContentScript(host_, zoneName, *contentArea);
    }
    MapLuaRuntimeStatus status =
        makeStatus(
            MapLuaHookKind::Content,
            session,
            zoneId,
            zoneName,
            scriptPath,
            std::string(functionName));
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (contentArea == nullptr || scriptPath.empty() || functionName.empty())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing Lua content hook script path or function name", status);
        return status;
    }

    const MapDirectorState* director =
        findDirectorByActorId(session, contentArea->directorActorId);
    if (director == nullptr)
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = buildLuaDiagnosticMessage("missing Lua content hook director", status);
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua content script", status, load.message);
        return status;
    }

    // This dispatch has no base and child layering.
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        return status;
    }

    const std::array<lua::LuaCallbackArgument, 3> arguments = {
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ MakeMapLuaContentAreaHandleActorId(contentArea->contentAreaId) })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ director->actorId }))
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            1,
            {});
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua content function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    if (status.eventCoroutineId != 0)
    {
        ReleaseCoroutine(status.eventCoroutineId);
        status.eventCoroutineId      = 0;
        status.eventCoroutineActorId = 0;
        status.executed              = false;
        status.error                 = MapLuaRuntimeError::HookFailed;
        status.message               = buildLuaDiagnosticMessage("Lua content hook yielded an event wait", status);
    }

    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::ResumeEventCoroutine(
    MapSession&                                  session,
    std::uint32_t                                zoneId,
    std::string_view                             zoneName,
    std::uint64_t                                coroutineId,
    std::span<const MapLuaRuntimeActionArgument> arguments)
{
    // Only the retained Guildleve result continuation keeps its original handles.
    struct ContinuationScope
    {
        MapSession& session;

        ~ContinuationScope()
        {
            session.guildleveContinuationDispatch = false;
        }
    } continuationScope{ session };

    const auto retainedContinuation       = host_.CoroutineOwnership(coroutineId);
    session.guildleveContinuationDispatch = retainedContinuation && session.guildleveContinuationGeneration != 0 &&
                                            retainedContinuation->sessionGeneration == session.guildleveContinuationGeneration &&
                                            session.backgroundCoroutineWait && session.backgroundCoroutineWait->coroutineId == coroutineId &&
                                            std::any_of(session.contentAreas.begin(), session.contentAreas.end(), [&session](const auto& area)
                                                        {
                                                            return area.guildleveId != 0 && !area.isFinished &&
                                                                   ContentScopeIdOf(area) == session.backgroundCoroutineWait->contentInstanceId;
                                                        });
    MapLuaRuntimeStatus status =
        makeStatus(
            MapLuaHookKind::Event,
            session,
            zoneId,
            zoneName,
            {},
            "resumeEventCoroutine");

    const std::uint64_t                         instanceGeneration = std::max<std::uint64_t>(session.guildleveContinuationDispatch
                                                                                                 ? session.guildleveContinuationArrivalCount
                                                                                                 : session.zoneInArrivalCount,
                                                                                             1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);
    // The globals are shared VM state and a dispatch for another actor may have
    // installed them without a resolver while this coroutine was parked.
    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }
    lua::LuaCoroutineOwnership ownership = MakeMapLuaCoroutineOwnership(
        session.sessionId,
        session.guildleveContinuationDispatch ? session.guildleveContinuationGeneration : session.registrationGeneration,
        session.ActorId(),
        zoneId,
        instanceGeneration,
        lua::LuaHandleWaitKind::None,
        host_.ScriptGeneration());
    bool retainedHasDomainOwner = false;
    if (const std::optional<lua::LuaCoroutineOwnership> retained =
            host_.CoroutineOwnership(coroutineId);
        retained.has_value())
    {
        retainedHasDomainOwner = retained->sessionId != 0 || retained->sessionGeneration != 0 ||
                                 retained->playerId != 0 ||
                                 retained->zoneId != 0 || retained->instanceId != 0;
        ownership.waitKind     = retained->waitKind;
        // Non-event dispatch permits instanceId == 0 while enforcing other ownership fields.
        if (retained->instanceId == 0)
        {
            ownership.instanceId = 0;
        }
    }
    const lua::LuaHostStatus resolverStatus =
        host_.SetCoroutineResolverChecked(
            coroutineId,
            handleResolver,
            retainedHasDomainOwner ? &ownership : nullptr);
    if (!resolverStatus.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = buildLuaDiagnosticMessage(
            "failed to install Lua coroutine resolver", status, resolverStatus.message);
        return status;
    }

    std::vector<lua::LuaCallbackArgument> resumeArguments =
        makeLuaCallbackArguments(arguments);
    lua::LuaCoroutineResult resumed = retainedHasDomainOwner
                                          ? host_.ResumeCoroutine(
                                                coroutineId, resumeArguments, ownership)
                                          : host_.ResumeCoroutine(
                                                coroutineId, resumeArguments);
    mergeHandleResolverResult(resumed, status, handleResolver);
    ApplySavedRetainerTransfers(session, handleResolver);
    CharacterCore* resumeCharacter = session.character.has_value() ? &*session.character : nullptr;
    if (!applyCoroutineResult(
            host_, status, resumed, staticActors_, mobSpawnPoints_, resumeCharacter, instanceGeneration, &session.pendingClientSends))
    {
        return status;
    }

    // Resumed continuations drain quest state like direct hooks.
    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        resumed.recordedCalls,
        status.characterId);
    DrainCommands(session);
    return status;
}

void LuaHostMapRuntime::ReleaseCoroutine(std::uint64_t coroutineId)
{
    static_cast<void>(host_.ReleaseCoroutine(coroutineId));
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallQuestHookById(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName,
    std::uint32_t    questId,
    std::string_view functionName,
    bool             optional,
    bool             settled)
{
    const std::uint32_t questActorId   = kCharacterScenarioQuestPrefix | (questId & kQuestIdMask);
    const std::string   questActorName = FindStaticActorName(staticActors_, questActorId);
    MapLuaRuntimeStatus status =
        makeStatus(
            MapLuaHookKind::Quest,
            session,
            zoneId,
            zoneName,
            {},
            std::string(functionName));
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (functionName.empty())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing Lua quest function name", status);
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    if (!host_.HasCachedQuestById(questId))
    {
        if (optional)
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("Lua quest entity missing from by-id cache", status);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromQuestById(questId, functionName);
    if (!hookFunction.valid())
    {
        if (optional)
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("Lua quest entity missing function", status);
        return status;
    }

    // The third argument tells quest.lua that a native settlement already cleared the quest vars.
    const std::array<lua::LuaCallbackArgument, 3> arguments = {
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Quest({ session.ActorId(), questId })),
        lua::LuaCallbackArgument::Boolean(settled)
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            1,
            {});
    if (!call.Succeeded())
    {
        if (optional && call.error == lua::LuaHostError::MissingGlobal)
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua quest function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    // Derive-only state changes suppress counter and phase mirrors.
    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        call.recordedCalls,
        status.characterId,
        functionName != std::string_view{ "onStateChange" });
    DrainCommands(session);
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallQuestKillHookById(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName,
    std::uint32_t    questId,
    std::uint32_t    bnpcClassId)
{
    constexpr std::string_view kFunctionName  = "onKillBNpc";
    const std::uint32_t        questActorId   = kCharacterScenarioQuestPrefix | (questId & kQuestIdMask);
    const std::string          questActorName = FindStaticActorName(staticActors_, questActorId);
    MapLuaRuntimeStatus        status =
        makeStatus(
            MapLuaHookKind::Quest,
            session,
            zoneId,
            zoneName,
            {},
            std::string(kFunctionName));
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    if (!host_.HasCachedQuestById(questId))
    {
        status.executed = false;
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromQuestById(questId, kFunctionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        return status;
    }

    const std::array<lua::LuaCallbackArgument, 3> arguments = {
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Quest({ session.ActorId(), questId })),
        lua::LuaCallbackArgument::Number(static_cast<double>(bnpcClassId))
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            {});
    if (!call.Succeeded())
    {
        if (call.error == lua::LuaHostError::MissingGlobal)
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua quest function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    // Kill hooks drain quest commands like other quest hooks.
    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        call.recordedCalls,
        status.characterId);
    DrainCommands(session);
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallActorHook(
    const MapSession&             session,
    std::uint32_t                 zoneId,
    std::string_view              zoneName,
    const MapLuaStaticActorEntry& actor,
    std::string_view              functionName,
    bool                          optional)
{
    const std::string_view ownerZoneName   = findActorOwnerZoneName(zones_, actor.actorId, zoneName);
    std::string            baseScriptPath  = buildActorBaseScriptPath(actor.classPath);
    std::string            childScriptPath = buildActorChildScriptPath(ownerZoneName, actor, host_.Resolver());
    MapLuaRuntimeStatus    status =
        makeStatus(
            MapLuaHookKind::Actor,
            session,
            zoneId,
            zoneName,
            childScriptPath.empty() ? baseScriptPath : childScriptPath,
            std::string(functionName));
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    // Direct actor dispatches can receive an actor that is not present in the
    // runtime's static/script catalogs. Keep that live actor visible to the
    // handle resolver so scripts can read getActorClassId/getName just like
    // catalog-backed actor handles.
    MapLuaCurrentTargetEntry actorTarget;
    actorTarget.actorId             = actor.actorId;
    actorTarget.actorClassId        = actor.actorClassId;
    actorTarget.zoneId              = zoneId;
    actorTarget.actorName           = actor.actorName;
    actorTarget.className           = actor.className;
    actorTarget.sourceIdentity      = luaActorSourceIdentity(session, actor);
    const auto catalogContainsActor = [&actor](const std::vector<MapLuaStaticActorEntry>& entries)
    {
        return std::any_of(
            entries.begin(), entries.end(), [&actor](const MapLuaStaticActorEntry& entry)
            {
                return entry.actorId == actor.actorId;
            });
    };
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        catalogContainsActor(staticActors_) || catalogContainsActor(scriptActors_)
            ? MakeHandleResolver(session, zoneId)
            : MakeHandleResolver(session, zoneId, actorTarget);

    if ((baseScriptPath.empty() && childScriptPath.empty()) || functionName.empty())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing Lua actor script path or function name", status);
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    preloadActorZoneLayout(host_, zoneName);
    // Preload the actor's owning zone before child resolution.
    if (ownerZoneName != zoneName)
    {
        preloadActorZoneLayout(host_, ownerZoneName);
    }

    // Resolve base then child so the child wins.
    ActorHookResolutionOutcome outcome;
    sol::function              hookFunction = resolveActorHookFunction(
        host_, luaCache_, baseScriptPath, childScriptPath, functionName, outcome);

    if (outcome.hardFailure)
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = buildLuaDiagnosticMessage(
            outcome.failedOnBase ? "failed to load Lua actor base script" : "failed to load Lua actor child script",
            status,
            outcome.failure.message);
        return status;
    }

    bool loadedScript = hookFunction.valid();
    if (loadedScript && !outcome.winningScriptPath.empty())
    {
        // Cache hits retain the default status path.
        status.scriptPath = outcome.winningScriptPath;
    }

    if (!loadedScript)
    {
        status.executed = false;
        if (optional)
        {
            return status;
        }

        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage("failed to load Lua actor script", status);
        return status;
    }

    const std::array<lua::LuaCallbackArgument, 2> arguments = {
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ actor.actorId }))
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            {});
    if (!call.Succeeded())
    {
        if (optional && call.error == lua::LuaHostError::MissingGlobal)
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua actor function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallDirectorHook(
    const MapSession& session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::uint32_t     directorActorId,
    std::string_view  functionName,
    bool              optional)
{
    const MapDirectorState* director   = findDirectorByActorId(session, directorActorId);
    std::string             scriptPath = director == nullptr
                                             ? std::string()
                                             : buildDirectorScriptPath(director->scriptPath);
    MapLuaRuntimeStatus     status =
        makeStatus(
            MapLuaHookKind::Director,
            session,
            zoneId,
            zoneName,
            scriptPath,
            std::string(functionName));
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (director == nullptr || functionName.empty())
    {
        status.executed = false;
        if (optional)
        {
            return status;
        }

        status.error = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("missing Lua director hook actor or function name", status);
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    sol::function hookFunction;
    if (host_.HasCachedDirectorEntity(director->scriptPath))
    {
        hookFunction = host_.ResolveFunctionFromDirectorEntity(director->scriptPath, functionName);
        if (!hookFunction.valid())
        {
            if (optional)
            {
                status.executed = false;
                return status;
            }

            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message  = buildLuaDiagnosticMessage(
                "Lua director entity missing function", status);
            return status;
        }
    }
    else
    {
        if (scriptPath.empty())
        {
            status.executed = false;
            if (optional)
            {
                return status;
            }

            status.error   = MapLuaRuntimeError::HookFailed;
            status.message = buildLuaDiagnosticMessage(
                "missing Lua director hook script path", status);
            return status;
        }

        lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
        if (!load.Succeeded())
        {
            if (optional && isOptionalMissingScript(load))
            {
                status.executed = false;
                return status;
            }

            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message =
                buildLuaDiagnosticMessage("failed to load Lua director script", status, load.message);
            return status;
        }

        // This dispatch has no base and child layering.
        hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
        if (!hookFunction.valid())
        {
            if (optional)
            {
                status.executed = false;
                return status;
            }

            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message  = buildLuaDiagnosticMessage(
                "Lua director script missing function", status);
            return status;
        }
    }

    const std::array<lua::LuaCallbackArgument, 2> arguments = {
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ director->actorId })),
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ director->actorId }))
    };
    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            {});
    if (!call.Succeeded())
    {
        if (optional && call.error == lua::LuaHostError::MissingGlobal)
        {
            status.executed = false;
            return status;
        }

        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua director function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    // Director hooks have no quest argument or quest command drain.
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireEffectTick(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    std::string         scriptPath   = BuildEffectScriptPath(effect.id);
    std::string         functionName = "onEffectTick";
    MapLuaRuntimeStatus status =
        makeStatus(MapLuaHookKind::Effect, session, zoneId, zoneName, scriptPath, functionName);
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (scriptPath.empty())
    {
        status.executed = false;
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua effect script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        return status;
    }

    const lua::LuaCallbackArgument playerArgument =
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() }));
    const lua::LuaCallbackArgument effectArgument = lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Status(
            { session.ActorId(), ToRawEffectId(effect.id) }));
    const std::array<lua::LuaCallbackArgument, 2> arguments = { playerArgument, effectArgument };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua effect function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireEffectTick(
    const MobState&     mob,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Effect;
    status.executed     = false;
    status.sessionId    = mob.owningSessionId;
    status.characterId  = mob.actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEffectTick";
    // Regen is the supported mob periodic leaf; native status reactions remain native.
    if (ToRawEffectId(effect.id) != (static_cast<std::uint32_t>(bahamut::StatusEffect::Regen) - kCharacterStatusEffectIdBase) || mob.IsKO() || mob.Hp() == 0U)
    {
        return status;
    }
    status.scriptPath  = BuildEffectScriptPath(effect.id);
    const auto globals = installRuntimeGlobals(
        host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), 0);
    if (!globals.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage("failed to install Lua effect globals", status, globals.message);
        return status;
    }
    const auto load = host_.LoadScriptCached(status.scriptPath);
    if (!load.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage("failed to load Lua mob effect", status, load.message);
        return status;
    }
    const sol::function hook = host_.ResolveFunctionFromScriptCache(status.scriptPath, status.functionName);
    if (!hook.valid())
    {
        return status;
    }
    const std::array<lua::LuaCallbackArgument, 2> arguments = {
        MakeMobArgument(mob, MobBehaviorsOrNone(mobBehaviors_)), MakeStatusEffectArgument(effect)
    };
    const auto call = host_.StartCoroutineAndReadArgumentTable(hook, arguments, 0, {});
    if (!call.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage("failed to call Lua mob effect", status, call.message);
        return status;
    }
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_))
    {
        return status;
    }
    status.executed = true;
    return status;
}

namespace
{

// A rejected battle call leaves no staged output, retained wait or position
// behind, so the caller can never apply part of it.
void failBattleCommandCall(
    lua::LuaHost&          host,
    MapLuaRuntimeStatus&   status,
    const std::uint64_t    ownedCoroutineId,
    const std::string_view summary,
    const std::string_view detail = {})
{
    if (ownedCoroutineId != 0U && host.HasCoroutine(ownedCoroutineId))
    {
        static_cast<void>(host.ReleaseCoroutine(ownedCoroutineId));
    }
    status.runtimeActions.clear();
    status.resolverIntents.clear();
    status.returnValues.clear();
    status.playerPosition.reset();
    status.resolverRecordedCallStart = 0;
    status.resolverIntentsMerged     = false;
    status.eventCoroutineId          = 0;
    status.eventCoroutineActorId     = 0;
    status.eventCoroutineWaitKind.reset();
    status.eventCoroutineSignalName.clear();
    status.eventCoroutineAlternateSignalName.clear();
    status.eventCoroutineWaitSeconds = 0.0;
    status.executed                  = false;
    status.error                     = MapLuaRuntimeError::HookFailed;
    status.message                   = buildLuaDiagnosticMessage(summary, status, detail);
}

// Battle callbacks apply only a completed call. A wait, error or unsupported
// yield is terminal because nothing later resumes it into the native command.
[[nodiscard]] bool requireCompletedBattleCall(
    lua::LuaHost&                  host,
    MapLuaRuntimeStatus&           status,
    const lua::LuaCoroutineResult& call,
    const std::string_view         failureSummary)
{
    if (call.Succeeded() && call.completed)
    {
        return true;
    }
    if (!call.Succeeded())
    {
        failBattleCommandCall(host, status, call.coroutineId, failureSummary, call.message);
    }
    else
    {
        failBattleCommandCall(host, status, call.coroutineId, "Lua battle command callback did not complete");
    }
    return false;
}

} // namespace

MapLuaRuntimeStatus LuaHostMapRuntime::FireMobBattleCommand(
    const MobState&                   mob,
    std::uint32_t                     zoneId,
    std::string_view                  zoneName,
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& dispatchStats)
{
    std::string scriptPath   = BuildMobBattleCommandScriptPath(request);
    std::string functionName = "onMobBattleCommand";
    if ((request.commandType == BattleCommandType::Magic && scriptPath.rfind("actions/spells/", 0) == 0) ||
        (request.commandType == BattleCommandType::Ability && scriptPath.rfind("actions/abilities/", 0) == 0) ||
        (request.commandType == BattleCommandType::WeaponSkill && scriptPath.rfind("actions/weaponskills/", 0) == 0))
    {
        functionName = "onBattleCommand";
    }

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::BattleCommand;
    status.sessionId    = 0;
    status.characterId  = mob.actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.scriptPath   = scriptPath;
    status.functionName = functionName;
    status.executed     = false;

    const MobBehaviorCatalog& behaviors = MobBehaviorsOrNone(mobBehaviors_);
    if (behaviors.CohortRefuses(mob, request.commandId))
    {
        return status;
    }
    const bool normalLeaf = scriptPath.rfind("actions/abilities/", 0) == 0 ||
                            scriptPath.rfind("actions/weaponskills/", 0) == 0;
    if (scriptPath.empty() || (normalLeaf && !behaviors.InBehavior(mob)) ||
        (request.commandType != BattleCommandType::AutoAttack &&
         !IsMobBattleAction(request.commandId, IsMobEnemyToPlayer(mob)) &&
         !(request.commandType == BattleCommandType::Magic && behaviors.CanUseSpell(mob, request.commandId))))
    {
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), 0);
    if (!globals.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage(
            "failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            return status;
        }
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage(
            "failed to load Lua mob battle command script",
            status,
            load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        return status;
    }

    const lua::LuaCallbackArgument mobArgument = MakeMobArgument(mob, behaviors, dispatchStats.sourceTraitIds);
    const lua::LuaCallbackArgument targetArgument =
        MakeBattleCommandTargetArgument(request.targetActorId, dispatchStats);
    const lua::LuaCallbackArgument commandArgument =
        MakeBattleCommandArgument(request, dispatchStats);
    const std::array<lua::LuaCallbackArgument, 3> arguments = { mobArgument, targetArgument, commandArgument };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields,
            0);
    if (!requireCompletedBattleCall(host_, status, call, "failed to call Lua mob battle command function"))
    {
        return status;
    }

    if (!call.completed && (dispatchStats.targetAegisBoon || dispatchStats.targetForesight || dispatchStats.targetFeatherfoot))
    {
        if (call.coroutineId != 0U)
        {
            static_cast<void>(host_.ReleaseCoroutine(call.coroutineId));
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = "defensive reaction requires a completed mob command";
        return status;
    }

    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_))
    {
        return status;
    }

    const MobBehavior*           behavior   = behaviors.BehaviorFor(mob);
    const MobBehaviorTierStatus* tierStatus = behavior != nullptr && behavior->tierStatus.has_value() && behavior->tierStatus->commandId == request.commandId
                                                  ? &*behavior->tierStatus
                                                  : nullptr;
    if (tierStatus != nullptr)
    {
        const bool          landed = std::any_of(call.recordedCalls.begin(), call.recordedCalls.end(), [&](const lua::LuaCallbackTableRecordedCall& signal)
                                                 {
                                            return signal.name == "onNormalActionHit" && signal.arguments.size() == 2U &&
                                                   ReadUnsignedNumberArgument<std::uint32_t>(signal.arguments, 0) == request.commandId &&
                                                   ReadUnsignedNumberArgument<std::uint32_t>(signal.arguments, 1) == request.targetActorId;
                                                 });
        const StatusEffect* effect = mob.statusEffects.Get(ToEffectId(tierStatus->statusId - kCharacterStatusEffectIdBase));
        if (landed && effect != nullptr && effect->instanceGeneration != 0U)
        {
            const std::string_view effectPath = tierStatus->effectScript;
            const auto             loadEffect = host_.LoadScriptCached(effectPath);
            const sol::function    onHit      = host_.ResolveFunctionFromScriptCache(effectPath, "onHit");
            if (!loadEffect.Succeeded() || !onHit.valid())
            {
                failBattleCommandCall(host_, status, 0U, "failed to load normal ranger hit effect", loadEffect.message);
                return status;
            }
            const lua::LuaCallbackArgument effectArgument = lua::LuaCallbackArgument::Table(
                { lua::LuaCallbackTableField::Number("tier", effect->tier) },
                { lua::LuaCallbackTableFunction::Number("getTier", effect->tier),
                  lua::LuaCallbackTableFunction::RecordCall("setTier") });
            const std::array<lua::LuaCallbackArgument, 6> effectArguments = {
                effectArgument, mobArgument, targetArgument, lua::LuaCallbackArgument::Table({ lua::LuaCallbackTableField::Number("id", request.commandId) }, {}), lua::LuaCallbackArgument::Table({}, {}), lua::LuaCallbackArgument::Table({}, {})
            };
            const auto effectCall = host_.StartCoroutineAndReadArgumentTable(onHit, effectArguments, 0, {});
            if (!effectCall.Succeeded() || !effectCall.completed)
            {
                failBattleCommandCall(host_, status, effectCall.coroutineId, "failed to resolve normal ranger hit effect", effectCall.message);
                return status;
            }
            for (const auto& change : effectCall.recordedCalls)
            {
                if (change.name != "setTier" || change.arguments.size() != 1U)
                {
                    continue;
                }
                const auto tier = ReadUnsignedNumberArgument<std::uint8_t>(change.arguments, 0);
                if (!tier || *tier > tierStatus->maxTier || *tier != effect->tier + 1U)
                {
                    continue;
                }
                MapLuaRuntimeAction update;
                update.kind                             = MapLuaRuntimeActionKind::StatusEffectUpdate;
                update.actorId                          = mob.actorId;
                update.statusEffectId                   = tierStatus->statusId;
                update.statusUpdateField                = MapLuaStatusUpdateField::Tier;
                update.statusUpdateValue                = *tier;
                update.statusExpectedInstanceGeneration = effect->instanceGeneration;
                update.statusUpdateHasIdentity          = true;
                status.runtimeActions.push_back(update);
            }
        }
    }
    if (dispatchStats.targetForcedMiss)
    {
        // Decoy: whatever the script pushed for this victim, even straight
        // through pushActionResult, resolves as a Miss and nothing else lands.
        std::erase_if(status.runtimeActions, [&](const MapLuaRuntimeAction& action)
                      {
                          const bool onVictim = action.actorId == request.targetActorId;
                          switch (action.kind)
                          {
                              case MapLuaRuntimeActionKind::StatusEffectAdd:
                              case MapLuaRuntimeActionKind::StatusEffectReplace:
                              case MapLuaRuntimeActionKind::StatusEffectUpdate:
                              case MapLuaRuntimeActionKind::PlayerSetHp:
                              case MapLuaRuntimeActionKind::PlayerSetMp:
                              case MapLuaRuntimeActionKind::PlayerSetTp:
                                  return onVictim;
                              default:
                                  return false;
                          }
                      });
        for (MapLuaRuntimeAction& action : status.runtimeActions)
        {
            if (action.kind == MapLuaRuntimeActionKind::PushActionResult &&
                action.targetActorId == request.targetActorId)
            {
                action.actionAmount          = 0U;
                action.actionWasCrit         = false;
                action.actionDefense         = 0U;
                action.actionHpAbsorb        = false;
                action.actionHasResultFields = false;
                action.actionNoDamage        = false;
                action.actionLanded          = false;
            }
        }
    }
    status.executed = true;
    return status;
}

namespace
{

// onUpdate may overwrite the position fields read back into status.
lua::LuaCallbackArgument makeUpdatableArgument(
    std::uint32_t            actorId,
    std::uint32_t            classId,
    const CharacterPosition& position,
    double                   elapsedSeconds)
{
    std::vector<lua::LuaCallbackTableField> fields = {
        lua::LuaCallbackTableField::Number("actorId", static_cast<double>(actorId)),
        lua::LuaCallbackTableField::Number("classId", static_cast<double>(classId)),
        lua::LuaCallbackTableField::Number("positionX", position.x),
        lua::LuaCallbackTableField::Number("positionY", position.y),
        lua::LuaCallbackTableField::Number("positionZ", position.z),
        lua::LuaCallbackTableField::Number("rotation", position.rotation),
        lua::LuaCallbackTableField::Number("elapsedSeconds", elapsedSeconds),
    };
    return lua::LuaCallbackArgument::Table(
        std::move(fields), std::vector<lua::LuaCallbackTableFunction>{});
}

} // namespace

MapLuaRuntimeStatus LuaHostMapRuntime::FireUpdate(
    const std::uint32_t      actorId,
    const std::uint32_t      classId,
    const std::uint32_t      zoneId,
    std::string_view         zoneName,
    std::string_view         scriptPath,
    const CharacterPosition& position,
    const double             elapsedSeconds)
{
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Update;
    status.sessionId    = 0;
    status.characterId  = actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.scriptPath   = std::string(scriptPath);
    status.functionName = "onUpdate";
    status.executed     = false;

    if (status.scriptPath.empty())
    {
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), 0);
    if (!globals.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage(
            "failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(status.scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            return status;
        }
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage(
            "failed to load Lua onUpdate script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(status.scriptPath, "onUpdate");
    if (!hookFunction.valid())
    {
        return status;
    }

    const std::array<lua::LuaCallbackArgument, 1> arguments = { makeUpdatableArgument(actorId, classId, position, elapsedSeconds) };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.error   = MapLuaRuntimeError::HookFailed;
        status.message = buildLuaDiagnosticMessage(
            "failed to call Lua onUpdate function", status, call.message);
        return status;
    }

    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_))
    {
        return status;
    }

    status.executed = true;
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireGatheringAction(
    const MapSession&      session,
    std::uint32_t          zoneId,
    std::string_view       zoneName,
    const GatheringAction& action)
{
    std::string         scriptPath   = action.scriptName;
    std::string         functionName = "onGatheringAction";
    MapLuaRuntimeStatus status =
        makeStatus(MapLuaHookKind::GatheringAction, session, zoneId, zoneName, scriptPath, functionName);
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const auto handleResolver = MakeHandleResolver(session, zoneId);

    if (scriptPath.empty())
    {
        status.executed = false;
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua gathering action script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        return status;
    }

    const lua::LuaCallbackArgument playerArgument = lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Entity({ session.ActorId() }));
    const auto                                    targetArgument  = playerArgument;
    const auto                                    commandArgument = lua::LuaCallbackArgument::Table({ lua::LuaCallbackTableField::Number("commandId", action.id),
                                                                                                      lua::LuaCallbackTableField::Number("statusId", action.statusId),
                                                                                                      lua::LuaCallbackTableField::Number("statusDuration", action.statusDuration),
                                                                                                      lua::LuaCallbackTableField::Number("statusChance", action.statusChance) },
                                                                                                    {});
    const std::array<lua::LuaCallbackArgument, 3> arguments       = { playerArgument, targetArgument, commandArgument };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua gathering action function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireBattleCommand(
    const MapSession&                 session,
    std::uint32_t                     zoneId,
    std::string_view                  zoneName,
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& dispatchStats)
{
    std::string         scriptPath   = BuildBattleCommandScriptPath(request);
    std::string         functionName = "onBattleCommand";
    MapLuaRuntimeStatus status =
        makeStatus(MapLuaHookKind::BattleCommand, session, zoneId, zoneName, scriptPath, functionName);
    status.sourceBattleCommandId     = request.commandId;
    status.battleCommandEnmityCutMax = request.enmityCutMax;
    status.battleCommandPartyEnmity  = request.partyEnmity;
    if (!IsPlayerBattleAction(request.commandId))
    {
        status.executed = false;
        return status;
    }
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    std::optional<MapLuaCurrentTargetEntry> currentTarget;
    if (request.targetActorId != 0U)
    {
        MapLuaCurrentTargetEntry target;
        target.actorId       = request.targetActorId;
        target.zoneId        = zoneId;
        target.mp            = dispatchStats.targetMp;
        target.mpMax         = dispatchStats.targetMpMax;
        target.tp            = dispatchStats.targetTp;
        target.statusEffects = dispatchStats.targetStatusEffects;
        currentTarget        = std::move(target);
    }
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId, currentTarget, dispatchStats.sourceTraitIds);

    if (scriptPath.empty())
    {
        status.executed = false;
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load) && !request.effectiveMpQuote.has_value() &&
            !request.nominalTpQuote.has_value() && !request.manualShotEquipment.has_value() &&
            !request.additionalAction)
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua battle command script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        if (request.effectiveMpQuote.has_value() || request.nominalTpQuote.has_value() ||
            request.manualShotEquipment.has_value() || request.additionalAction)
        {
            status.error   = MapLuaRuntimeError::HookFailed;
            status.message = "missing supported battle command hook";
        }
        return status;
    }

    const lua::LuaCallbackArgument playerArgument = lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Entity({ session.ActorId() }));
    const lua::LuaCallbackArgument                targetArgument  = request.targetActorId == 0
                                                                        ? MakeBattleCommandTargetArgument(
                                                                              request.targetActorId,
                                                                              dispatchStats)
                                                                        : lua::LuaCallbackArgument::Handle(
                                                                              lua::LuaHandleKey::Entity({ request.targetActorId }));
    const lua::LuaCallbackArgument                commandArgument = MakeBattleCommandArgument(request, dispatchStats);
    const std::array<lua::LuaCallbackArgument, 3> arguments       = { playerArgument, targetArgument, commandArgument };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!requireCompletedBattleCall(host_, status, call, "failed to call Lua battle command function"))
    {
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }
    // A completed action may return its changed recast in milliseconds.
    if (call.completed && !call.returnValues.empty() &&
        call.returnValues.front().type == lua::LuaCallbackArgumentType::Number)
    {
        const double value = call.returnValues.front().numberValue;
        if (!std::isfinite(value) || value < 0.0 || value > UINT32_MAX)
        {
            failBattleCommandCall(host_, status, 0U, "invalid script recast override");
            return status;
        }
        MapLuaRuntimeAction recast;
        recast.kind                  = MapLuaRuntimeActionKind::BattleCommandSetRecast;
        recast.actionCommandId       = static_cast<std::uint16_t>(request.commandId);
        recast.battleCommandRecastMs = static_cast<std::uint32_t>(value);
        status.runtimeActions.push_back(recast);
    }
    const StatusEffect* wind = FindCombatStatus(session.statusEffects, static_cast<std::uint32_t>(bahamut::StatusEffect::FistsOfWind));
    if (request.commandType == BattleCommandType::WeaponSkill && wind != nullptr &&
        dispatchStats.skillRecastSeconds != 0U)
    {
        std::uint32_t recastMs = dispatchStats.skillRecastSeconds * 1000U;
        for (const auto& action : status.runtimeActions)
        {
            if (action.kind == MapLuaRuntimeActionKind::BattleCommandSetRecast)
            {
                recastMs = action.battleCommandRecastMs;
            }
        }
        constexpr std::string_view                    windPath      = "effects/fists_of_wind";
        const auto                                    loaded        = host_.LoadScriptCached(windPath);
        const auto                                    hook          = host_.ResolveFunctionFromScriptCache(windPath, "onCommandStart");
        const std::array<lua::LuaCallbackArgument, 4> windArguments = {
            MakeStatusEffectArgument(*wind), playerArgument, lua::LuaCallbackArgument::Table({ lua::LuaCallbackTableField::Number("recastTimeMs", recastMs) }, { lua::LuaCallbackTableFunction::Number("getCommandType", ToRawBattleCommandType(request.commandType)) }), lua::LuaCallbackArgument::Table({}, {})
        };
        constexpr std::array<std::string_view, 1> fields = { "recastTimeMs" };
        if (!loaded.Succeeded() || !hook.valid())
        {
            failBattleCommandCall(host_, status, 0U, "failed to load weaponskill recast hook", loaded.message);
            return status;
        }
        const auto adjusted = host_.StartCoroutineAndReadArgumentTable(hook, windArguments, 2U, fields);
        const auto value    = FindNumberField(adjusted.numberFields, "recastTimeMs");
        if (!adjusted.Succeeded() || !adjusted.completed || !value.has_value() ||
            !std::isfinite(*value) || *value < 0.0 || *value > UINT32_MAX)
        {
            failBattleCommandCall(host_, status, adjusted.coroutineId, "failed to apply weaponskill recast hook", adjusted.message);
            return status;
        }
        MapLuaRuntimeAction recast;
        recast.kind                  = MapLuaRuntimeActionKind::BattleCommandSetRecast;
        recast.actionCommandId       = static_cast<std::uint16_t>(request.commandId);
        recast.battleCommandRecastMs = static_cast<std::uint32_t>(*value);
        status.runtimeActions.push_back(recast);
    }
    if (request.enmityCutMax != 0U)
    {
        const auto cutCount = std::count_if(
            status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
            {
                return action.kind == MapLuaRuntimeActionKind::ContentActorEnmityCut;
            });
        const bool cutMatches = std::all_of(
            status.runtimeActions.begin(), status.runtimeActions.end(), [&request, &session](const auto& action)
            {
                return action.kind != MapLuaRuntimeActionKind::ContentActorEnmityCut ||
                       (action.actorId == request.targetActorId && action.targetActorId == session.ActorId() &&
                        action.actionEnmityDelta < 0 &&
                        action.actionEnmityDelta >= -static_cast<std::int32_t>(request.enmityCutMax));
            });
        if (cutCount != 1 || !cutMatches)
        {
            failBattleCommandCall(host_, status, 0U, "command requires one selected signed enmity cut");
        }
    }

    return status;
}

DamageTakenOutcome LuaHostMapRuntime::RunDamageTakenHook(
    const std::uint32_t fullStatusId, const StatusEffect& effect, const DamageTakenHit& hit)
{
    return EvaluateDamageTakenHook(host_, fullStatusId, effect, hit);
}

MobModifierOutcome LuaHostMapRuntime::RunMobModifierHook(
    const std::uint32_t fullStatusId, const MobState& mob, const StatusEffect& effect, const bool gain)
{
    return EvaluateMobModifierHook(host_, fullStatusId, mob, effect, gain);
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireEffectLose(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    return FireEffectHook(session, zoneId, zoneName, effect, "onEffectLose");
}

MapLuaRuntimeStatus LuaHostMapRuntime::FireEffectHook(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect,
    std::string_view    hookName)
{
    std::string         scriptPath = BuildEffectScriptPath(effect.id);
    std::string         functionName(hookName);
    MapLuaRuntimeStatus status =
        makeStatus(MapLuaHookKind::Effect, session, zoneId, zoneName, scriptPath, functionName);
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId);

    if (scriptPath.empty())
    {
        status.executed = false;
        return status;
    }

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
    if (!load.Succeeded())
    {
        if (isOptionalMissingScript(load))
        {
            status.executed = false;
            return status;
        }
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to load Lua effect script", status, load.message);
        return status;
    }
    sol::function hookFunction = host_.ResolveFunctionFromScriptCache(scriptPath, functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        return status;
    }

    const lua::LuaCallbackArgument playerArgument =
        lua::LuaCallbackArgument::Handle(
            lua::LuaHandleKey::Entity({ session.ActorId() }));
    const lua::LuaCallbackArgument effectArgument = lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Status(
            { session.ActorId(), ToRawEffectId(effect.id) }));
    const std::array<lua::LuaCallbackArgument, 2> arguments = { playerArgument, effectArgument };
    lua::LuaCoroutineResult                       call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call Lua effect function", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::CallGmCommand(
    MapSession&                                    session,
    std::uint32_t                                  zoneId,
    std::string_view                               zoneName,
    std::string_view                               scriptPath,
    std::span<const GmCommandArg>                  args,
    const std::optional<MapLuaCurrentTargetEntry>& currentTarget)
{
    MapLuaRuntimeStatus status = makeStatus(
        MapLuaHookKind::GmCommand,
        session,
        zoneId,
        zoneName,
        std::string(scriptPath),
        "onTrigger");
    const std::uint64_t instanceGeneration =
        std::max<std::uint64_t>(session.zoneInArrivalCount, 1);
    const std::shared_ptr<MapLuaHandleResolver> handleResolver =
        MakeHandleResolver(session, zoneId, currentTarget);

    lua::LuaHostStatus globals =
        installRuntimeGlobals(
            host_, staticActorLookupEntries_, worldActorLookupEntries_, playerLookupEntries_, items_, shopRequired_, gcSealShopRequired_, guildleves_, recipes_, zones_, zoneEntranceDefaults_, mobSpawnPoints_.SpawnPoints(), session.nextDirectorId, handleResolver);
    if (!globals.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to install Lua runtime globals", status, globals.message);
        return status;
    }

    // A module command was executed when the registry loaded; the resolver
    // cannot reach it, so its onTrigger comes from the registry's own table.
    const bool moduleCommand = IsModuleGmCommandScript(scriptPath);
    if (!moduleCommand)
    {
        lua::LuaHostStatus load = host_.LoadScriptCached(scriptPath);
        if (!load.Succeeded())
        {
            status.executed = false;
            status.error    = MapLuaRuntimeError::HookFailed;
            status.message =
                buildLuaDiagnosticMessage("failed to load Lua gm command script", status, load.message);
            return status;
        }
    }

    sol::function hookFunction = moduleCommand
                                     ? FindModuleGmCommandTrigger(host_, scriptPath)
                                     : host_.ResolveFunctionFromScriptCache(scriptPath, status.functionName);
    if (!hookFunction.valid())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to resolve gm command onTrigger", status);
        return status;
    }

    std::vector<lua::LuaCallbackArgument> arguments;
    arguments.reserve(args.size() + 1);
    arguments.push_back(lua::LuaCallbackArgument::Handle(
        lua::LuaHandleKey::Entity({ session.ActorId() })));
    for (const GmCommandArg& arg : args)
    {
        switch (arg.kind)
        {
            case GmCommandArg::Kind::Nil:
                arguments.push_back(lua::LuaCallbackArgument::Nil());
                break;
            case GmCommandArg::Kind::Integer:
                arguments.push_back(
                    lua::LuaCallbackArgument::Number(static_cast<double>(arg.integerValue)));
                break;
            case GmCommandArg::Kind::Number:
                arguments.push_back(lua::LuaCallbackArgument::Number(arg.numberValue));
                break;
            case GmCommandArg::Kind::String:
                arguments.push_back(lua::LuaCallbackArgument::String(arg.stringValue));
                break;
            case GmCommandArg::Kind::FixedControl:
                arguments.push_back(lua::LuaCallbackArgument::Table(
                    { lua::LuaCallbackTableField::Number("category", static_cast<double>(arg.category)),
                      lua::LuaCallbackTableField::Number("key", static_cast<double>(arg.key)) },
                    {}));
                break;
            case GmCommandArg::Kind::UnsupportedControl:
                // Dispatch refuses these before Lua.
                arguments.push_back(lua::LuaCallbackArgument::Nil());
                break;
        }
    }

    lua::LuaCoroutineResult call =
        host_.StartCoroutineAndReadArgumentTable(
            hookFunction,
            arguments,
            0,
            kPlayerPositionFields);
    if (!call.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message =
            buildLuaDiagnosticMessage("failed to call gm command onTrigger", status, call.message);
        return status;
    }

    mergeHandleResolverResult(call, status, handleResolver);
    if (!applyCoroutineResult(host_, status, call, staticActors_, mobSpawnPoints_, nullptr, instanceGeneration))
    {
        return status;
    }

    TranslateQuestLuaCommandsFromRecordedCalls(
        commands_,
        call.recordedCalls,
        status.characterId);
    DrainCommands(session);
    return status;
}

MapLuaRuntimeStatus LuaHostMapRuntime::ReloadScriptFile(std::string_view scriptPath)
{
    MapLuaRuntimeStatus status;
    status.hook               = MapLuaHookKind::GmCommand;
    status.scriptPath         = std::string(scriptPath);
    lua::LuaHostStatus reload = host_.ReloadScriptFile(scriptPath);
    if (!reload.Succeeded())
    {
        status.executed = false;
        status.error    = MapLuaRuntimeError::HookFailed;
        status.message  = reload.message;
    }
    return status;
}

void LuaHostMapRuntime::DrainCommands(MapSession& session)
{
    if (commands_.Empty())
    {
        return;
    }
    LuaCommandApplyContext context;
    context.session      = &session;
    context.runtime      = this;
    context.enpcRegistry = &enpcRegistry_;
    for (LuaCommand& command : commands_.Drain())
    {
        if (IsDeferredLuaCommand(command))
        {
            session.deferredQuestEnpcCommands.Push(std::move(command));
            continue;
        }
        ApplyLuaCommand(context, command);
    }
}

void LuaHostMapRuntime::SettleDeferredCommands(MapSession& session, bool actionsApplied)
{
    if (session.deferredQuestEnpcCommands.Empty())
    {
        return;
    }
    if (!actionsApplied)
    {
        static_cast<void>(session.deferredQuestEnpcCommands.Drain());
        return;
    }

    LuaCommandApplyContext context;
    context.session      = &session;
    context.runtime      = this;
    context.enpcRegistry = &enpcRegistry_;
    DrainAndApplyLuaCommands(session.deferredQuestEnpcCommands, context);
    // No finished onStateChange re-queues updateENpcs; a re-queue would be a
    // script bug, so warn and drop rather than loop.
    if (!session.deferredQuestEnpcCommands.Empty())
    {
        ShowWarningFmt(
            "lua: deferred quest commands re-queued during settle: session={}",
            session.sessionId);
        static_cast<void>(session.deferredQuestEnpcCommands.Drain());
    }
}

} // namespace bahamut::map
