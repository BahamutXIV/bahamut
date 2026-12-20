#include <catch2/catch_test_macros.hpp>

#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"

#include "actor/status_effect_container.h"
#include "common/db/fake_database.h"
#include "cpp_module.h"
#include "harness/level_growth_harness.h"
#include "harness/test_char.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "ipc_client.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_tests_common.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x00ce_unknown_0xce.h"
#include "settings.h"
#include "tests/map/item_change_saves.h"
#include "transports/airship.h"
#include "transports/airship_persistence.h"
#include "world/client_session.h"
#include "zone/zone_in.h"

#include <sol/sol.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>

namespace bahamut::map
{

struct MapRuntimeAirshipTestAccess
{
    static auto Handler(MapRuntime& runtime, MapRuntimeResult& result, const MapSession& session)
    {
        return runtime.Movement().MakeAirshipHandlerForSession(result, session, session.currentEventOwner);
    }

    static void TickJourney(MapRuntime& runtime, std::uint32_t id, std::int64_t now)
    {
        runtime.Movement().TickAirshipJourney(id, now);
    }

    static bool Stage(MapRuntime& runtime, const CharacterCore& character, std::uint64_t generation)
    {
        return runtime.Movement().StagePositionPersistence(character.id, generation, character);
    }

    static auto Slot(const MapRuntime& runtime, std::uint32_t characterId)
    {
        return runtime.Movement().SnapshotPositionPersistence(characterId);
    }

    static void InjectSlot(MapRuntime& runtime, const CharacterCore& character, std::uint64_t generation)
    {
        runtime.Movement().dirtyPositionSlots_[character.id] = {
            generation,
            character.position,
            character.destinationZoneId,
            character.destinationSpawnType,
            character.currentZoneId,
            character.currentPrivateArea,
            character.currentPrivateAreaType,
            character.contentReturn
        };
    }

    static auto Watermark(const MapRuntime& runtime, std::uint32_t characterId)
    {
        return runtime.Movement().positionPersistenceRegistrationGenerations_.at(characterId);
    }

    static auto Fence(const MapRuntime& runtime, std::uint32_t characterId)
    {
        const auto found = runtime.Movement().airshipPositionFences_.find(characterId);
        return found == runtime.Movement().airshipPositionFences_.end()
                   ? std::optional<MapRuntimeMovement::AirshipPositionFence>{}
                   : std::optional{ found->second };
    }

    static void Release(MapRuntime& runtime, std::uint32_t characterId, std::uint64_t generation)
    {
        runtime.Movement().ReleaseAirshipPositionFence(characterId, generation);
    }

    static void Install(
        MapRuntime&                                 runtime,
        std::uint32_t                               characterId,
        std::uint64_t                               generation,
        const bahamut::ipc::AirshipTransferContext& owner = {})
    {
        runtime.Movement().InstallAirshipPositionFence(characterId, generation, owner);
    }

    static std::uint32_t FirstSlotCharacterId(const MapRuntime& runtime)
    {
        return runtime.Movement().dirtyPositionSlots_.begin()->first;
    }

    static bool ReturnParticipant(MapRuntime& runtime, MapSession& member, const MapContentParticipant& target)
    {
        return runtime.TryReturnContentParticipant(member, target.returnZoneId, target.returnPosition);
    }

    static void ReturnParticipants(MapRuntime& runtime, const MapSession& owner, const MapContentAreaState& area)
    {
        runtime.ReturnContentParticipants(owner.sessionId, owner.registrationGeneration, area.contentAreaId, area.participants, "airship-test");
    }

    static void DeferReturn(MapRuntime& runtime, const MapContentParticipant& target)
    {
        runtime.pendingParticipantReturns_[target.sessionId] = {
            target.registrationGeneration, target.returnZoneId, target.returnPosition
        };
    }

    static auto PendingReturn(const MapRuntime& runtime, std::uint32_t sessionId)
    {
        const auto found = runtime.pendingParticipantReturns_.find(sessionId);
        return found == runtime.pendingParticipantReturns_.end()
                   ? std::optional<MapRuntime::PendingParticipantReturn>{}
                   : std::optional{ found->second };
    }

    static void RetryReturns(MapRuntime& runtime)
    {
        runtime.RetryPendingParticipantReturns();
    }

    static std::uint32_t FirstReturnSessionId(const MapRuntime& runtime)
    {
        return runtime.pendingParticipantReturns_.begin()->first;
    }

    static void QueueBackend(MapRuntime& runtime, std::uint32_t bucketSessionId, bahamut::ipc::AnyMessage message)
    {
        auto scope                                            = CaptureMapSessionScope(runtime.Sessions(), bucketSessionId);
        runtime.pendingSessionBackendScopes_[bucketSessionId] = scope;
        const auto kind                                       = std::visit([]<typename Message>(const Message&)
                                                                           {
                                         return bahamut::ipc::ScopeOf(bahamut::ipc::kMessageTypeV<Message>);
                                                                           },
                                                                           message);
        if (kind == bahamut::ipc::MessageScope::Peer)
        {
            scope = { kind, 0, 0, 0, scope.peerIncarnation };
        }
        runtime.pendingSessionScopedBackendSends_[bucketSessionId].push_back({ scope, std::move(message) });
    }

    static void DropQueued(MapRuntime& runtime, std::uint32_t id, std::uint64_t generation)
    {
        runtime.Movement().DropQueuedZoneRequests(id, generation);
    }

    static bool HasQueuedRequestView(const MapRuntime& runtime)
    {
        return runtime.queuedZoneRequestScope_ != nullptr;
    }

    static void HoldAllSaintsEvidence(MapRuntime& runtime, std::uint32_t sessionId)
    {
        MapRuntime::AllSaintsWakeClaim claim;
        const auto*                    session = runtime.sessions_.GetSession(sessionId);
        claim.request.sessionId                = sessionId;
        claim.request.characterId              = session->ActorId();
        claim.request.sessionGeneration        = session->registrationGeneration;
        claim.resultCode                       = InventorySaveResult::Unknown;
        claim.before                           = *session->character;
        claim.after                            = *session->character;
        runtime.allSaintsWakeClaims_.emplace(1, std::move(claim));
    }

    static bool HasAllSaintsEvidence(const MapRuntime& runtime)
    {
        const auto& claim = runtime.allSaintsWakeClaims_.at(1);
        return claim.before && claim.after && claim.resultCode == InventorySaveResult::Unknown;
    }

    static auto RetainedEndPlayTime(const MapRuntime& runtime, std::uint32_t sessionId)
    {
        return runtime.owedSessionEnds_.at(sessionId).retained->playTime;
    }
};

} // namespace bahamut::map

namespace
{

using namespace bahamut::map;

class ActiveMapSettingsScope
{
public:
    ActiveMapSettingsScope()
    : previous_(ActiveMapSettings())
    {
        SetActiveMapSettings(MapSettings{});
    }

    ~ActiveMapSettingsScope()
    {
        SetActiveMapSettings(previous_);
    }

private:
    MapSettings previous_;
};

class ProcessSettingsScope
{
public:
    ProcessSettingsScope()
    : previous_(bahamut::settings::settingsMap)
    {
    }

    ~ProcessSettingsScope()
    {
        bahamut::settings::settingsMap = std::move(previous_);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    }

private:
    bahamut::settings::SettingsMap previous_;
};

struct AirshipFixture
{
    ActiveMapSettingsScope settings;
    bahamut::lua::LuaHost  host{ std::filesystem::current_path() / "scripts" };
    LuaHostMapRuntime      luaRuntime{ host };
    ZoneRegistry           zones;
    SeededMapRuntime       runtime{ zones, luaRuntime };
};

class QueuedRequestProbe final : public CppModule
{
public:
    inline static std::function<void(bool)> observe;

    void OnIncomingSubPacket(const bahamut::protocol::SubPacket&) override
    {
        if (observe)
        {
            observe(false);
        }
    }

    void OnOutgoingSubPacket(const bahamut::protocol::SubPacket&) override
    {
        if (observe)
        {
            observe(true);
        }
    }
};

BAHAMUT_REGISTER_CPP_MODULE(QueuedRequestProbe)

struct QueuedRequestProbeScope
{
    ~QueuedRequestProbeScope()
    {
        QueuedRequestProbe::observe = {};
    }
};

CharacterCore FareCharacter(const std::uint16_t level)
{
    CharacterCore character;
    character.classLevels.pug           = level;
    character.parameters.mainSkillLevel = level;
    return character;
}

// Literal expectations for the attendant classes authored in scripts/data/airship.lua.
constexpr AirshipAttendantClasses kAttendants{ 1500003U, 1500055U, 1500056U, 1500207U, 1500208U, 1500209U };

// The authored exit zones, ascending; each is the destination of two routes.
std::vector<std::uint32_t> AirshipExitZones(const AirshipCatalog& catalog)
{
    std::vector<std::uint32_t> zones;
    for (const AirshipRoute& route : catalog.Routes())
    {
        zones.push_back(route.destinationZoneId);
    }
    std::sort(zones.begin(), zones.end());
    zones.erase(std::unique(zones.begin(), zones.end()), zones.end());
    return zones;
}

} // namespace

TEST_CASE("Airship projects the actual six authored routes and exits", "[map][lua][airship]")
{
    AirshipFixture fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    REQUIRE(catalog->Valid());
    REQUIRE(catalog->Routes().size() == 6);
    REQUIRE(AirshipExitZones(*catalog).size() == 3);

    struct Wait
    {
        std::uint32_t zone;
        double        x;
        double        y;
        double        z;
        double        rot;
    };

    for (const Wait& wait : { Wait{ 133, -472.0, 92.0, 194.0, -0.3 }, Wait{ 155, 54.5, -7.0, -1199.0, 0.0 }, Wait{ 209, -126.0, 271.2, 156.3, -1.3 } })
    {
        const AirshipExit* boarding = catalog->Boarding(wait.zone);
        REQUIRE(boarding != nullptr);
        CHECK(boarding->position.x == wait.x);
        CHECK(boarding->position.y == wait.y);
        CHECK(boarding->position.z == wait.z);
        CHECK(boarding->position.rotation == wait.rot);
    }

    // Independent key expectations, not a second catalog fed to production.
    const std::array keys{
        std::pair{ kAttendants.faezbroes, std::uint8_t{ 2 } },
        std::pair{ kAttendants.faezbroes, std::uint8_t{ 3 } },
        std::pair{ kAttendants.lionnellais, std::uint8_t{ 1 } },
        std::pair{ kAttendants.lionnellais, std::uint8_t{ 3 } },
        std::pair{ kAttendants.stangyth, std::uint8_t{ 1 } },
        std::pair{ kAttendants.stangyth, std::uint8_t{ 2 } },
    };
    for (const auto& [actorClass, choice] : keys)
    {
        REQUIRE(catalog->Route(actorClass, choice) != nullptr);
    }
    CHECK(catalog->Route(kAttendants.faezbroes, 1) == nullptr);
    CHECK(catalog->Route(kAttendants.lionnellais, 2) == nullptr);
    CHECK(catalog->Route(kAttendants.stangyth, 3) == nullptr);
    CHECK(catalog->Route(kAttendants.hida, 1) == nullptr);

    sol::state_view state(fixture.host.RawState());
    sol::table      authored = state["bahamut"]["airship"];
    CHECK(authored.get<std::uint32_t>("landingExitChoice") == 30010);
    sol::table authoredClasses = authored["attendantActorClass"];
    CHECK(authoredClasses.get<std::uint32_t>("FAEZBROES") == kAttendants.faezbroes);
    CHECK(authoredClasses.get<std::uint32_t>("LIONNELLAIS") == kAttendants.lionnellais);
    CHECK(authoredClasses.get<std::uint32_t>("HIDA") == kAttendants.hida);
    CHECK(authoredClasses.get<std::uint32_t>("WINEBURG") == kAttendants.wineburg);
    CHECK(authoredClasses.get<std::uint32_t>("STANGYTH") == kAttendants.stangyth);
    CHECK(authoredClasses.get<std::uint32_t>("LUNNIE") == kAttendants.lunnie);
    for (const AirshipRoute& route : catalog->Routes())
    {
        sol::table row = authored["routes"][route.attendantActorClassId][route.destinationChoice];
        CHECK(route.destinationZoneId == row.get<std::uint32_t>("zone"));
        CHECK(route.departureScene == row.get<std::string>("departure"));
        CHECK(route.arrivalScene == row.get<std::string>("arrival"));
        sol::object ticket = row["ticket"];
        CHECK(route.ticketItemId.has_value() == (ticket.get_type() != sol::type::nil));
        if (route.ticketItemId.has_value())
        {
            CHECK(*route.ticketItemId == ticket.as<std::uint32_t>());
        }
        const AirshipExit* exit = catalog->Exit(route.destinationZoneId);
        REQUIRE(exit != nullptr);
        sol::table authoredExit = authored["exits"][route.destinationZoneId];
        CHECK(exit->position.x == authoredExit.get<double>("x"));
        CHECK(exit->position.y == authoredExit.get<double>("y"));
        CHECK(exit->position.z == authoredExit.get<double>("z"));
        CHECK(exit->position.rotation == authoredExit.get<double>("rot"));
    }
    const auto& schedule = catalog->Schedule();
    CHECK(schedule.cycleSeconds == 300);
    CHECK(schedule.departureSecond == 150);
    CHECK(schedule.boardingCutoffSecond == 135);
}

TEST_CASE("Airship quotes highest class fares without changing character state", "[map][airship]")
{
    AirshipFixture fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    const auto       actorClass = kAttendants.faezbroes;
    const std::array fareCases{
        std::pair{ std::uint16_t{ 1 }, 2500U },
        std::pair{ std::uint16_t{ 25 }, 2500U },
        std::pair{ std::uint16_t{ 26 }, 2600U },
        std::pair{ std::uint16_t{ 50 }, 5000U },
    };
    for (const auto& [level, fare] : fareCases)
    {
        CharacterCore character = FareCharacter(level);
        const auto    result    = fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, false);
        REQUIRE(result.Succeeded());
        CHECK(result.quote->highestClassLevel == level);
        CHECK(result.quote->gilFare == fare);
        CHECK(result.quote->payment.kind == AirshipPaymentKind::Gil);
        CHECK(result.quote->payment.amount == fare);
        CHECK_FALSE(result.quote->payment.ticketItemId.has_value());
        CHECK(character.classLevels.pug == level);
        CHECK(character.parameters.mainSkillLevel == level);
    }

    // Every persisted class can be the highest, including crafting/gathering.
    const std::array members{
        &CharacterClassLevels::pug,
        &CharacterClassLevels::gla,
        &CharacterClassLevels::mrd,
        &CharacterClassLevels::arc,
        &CharacterClassLevels::lnc,
        &CharacterClassLevels::thm,
        &CharacterClassLevels::cnj,
        &CharacterClassLevels::crp,
        &CharacterClassLevels::bsm,
        &CharacterClassLevels::arm,
        &CharacterClassLevels::gsm,
        &CharacterClassLevels::ltw,
        &CharacterClassLevels::wvr,
        &CharacterClassLevels::alc,
        &CharacterClassLevels::cul,
        &CharacterClassLevels::min,
        &CharacterClassLevels::btn,
        &CharacterClassLevels::fsh,
    };
    for (const auto member : members)
    {
        CharacterCore character       = FareCharacter(1);
        character.classLevels.*member = 50;
        const auto result             = fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, false);
        REQUIRE(result.Succeeded());
        CHECK(result.quote->highestClassLevel == 50);
        CHECK(result.quote->gilFare == 5000);
        CHECK(character.parameters.mainSkillLevel == 1);
    }
    for (const std::uint16_t invalid : { std::uint16_t{ 0 }, std::uint16_t{ 51 } })
    {
        const auto result = fixture.runtime.Movement().QuoteAirship(FareCharacter(invalid), actorClass, 2, false);
        CHECK_FALSE(result.Succeeded());
        CHECK_FALSE(result.quote.has_value());
    }
    CHECK_FALSE(fixture.runtime.Movement().QuoteAirship(FareCharacter(25), actorClass, 1, false).Succeeded());
    CHECK_FALSE(fixture.runtime.Movement().QuoteAirship(FareCharacter(25), kAttendants.hida, 1, false).Succeeded());
}

TEST_CASE("Airship quotes route ticket precedence and gil-only legs", "[map][airship]")
{
    AirshipFixture fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    const CharacterCore character = FareCharacter(25);

    struct ExpectedQuote
    {
        AirshipRoute      route;
        CharacterPosition exit;
    };

    // Literal quote expectations do not construct the production catalog.
    const std::array<ExpectedQuote, 6> routes       = { {
        { { 1500003U, 2U, 155U, 11000208U, "zep0l000", "zep0g010" }, { 67.685, -7.000, -1204.824, 3.125 } },
        { { 1500003U, 3U, 209U, 11000209U, "zep0l000", "zep0u010" }, { -119.067, 271.200, 169.496, 0.250 } },
        { { 1500055U, 1U, 133U, 11000208U, "zep0g000", "zep0l010" }, { -459.000, 91.500, 183.800, 2.750 } },
        { { 1500055U, 3U, 209U, std::nullopt, "zep0g000", "zep0u010" }, { -119.067, 271.200, 169.496, 0.250 } },
        { { 1500208U, 1U, 133U, 11000209U, "zep0u000", "zep0l010" }, { -459.000, 91.500, 183.800, 2.750 } },
        { { 1500208U, 2U, 155U, std::nullopt, "zep0u000", "zep0g010" }, { 67.685, -7.000, -1204.824, 3.125 } },
    } };
    std::size_t                        ticketRoutes = 0;
    for (const auto& expected : routes)
    {
        const auto& route  = expected.route;
        const auto  ticket = fixture.runtime.Movement().QuoteAirship(
            character, route.attendantActorClassId, route.destinationChoice, true);
        const auto gil = fixture.runtime.Movement().QuoteAirship(
            character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(ticket.Succeeded());
        REQUIRE(gil.Succeeded());
        for (const auto* quote : { &*ticket.quote, &*gil.quote })
        {
            CHECK(quote->route.attendantActorClassId == route.attendantActorClassId);
            CHECK(quote->route.destinationChoice == route.destinationChoice);
            CHECK(quote->route.destinationZoneId == route.destinationZoneId);
            CHECK(quote->route.ticketItemId == route.ticketItemId);
            CHECK(quote->route.departureScene == route.departureScene);
            CHECK(quote->route.arrivalScene == route.arrivalScene);
            CHECK(quote->destinationExit.x == expected.exit.x);
            CHECK(quote->destinationExit.y == expected.exit.y);
            CHECK(quote->destinationExit.z == expected.exit.z);
            CHECK(quote->destinationExit.rotation == expected.exit.rotation);
        }
        CHECK(ticket.quote->gilFare == 2500);
        CHECK(gil.quote->payment.kind == AirshipPaymentKind::Gil);
        CHECK(gil.quote->payment.amount == 2500);
        CHECK_FALSE(gil.quote->payment.ticketItemId.has_value());
        if (route.ticketItemId.has_value())
        {
            ++ticketRoutes;
            CHECK(ticket.quote->payment.kind == AirshipPaymentKind::Ticket);
            CHECK(ticket.quote->payment.ticketItemId == route.ticketItemId);
            CHECK(ticket.quote->payment.amount == 1);
        }
        else
        {
            CHECK(ticket.quote->payment.kind == AirshipPaymentKind::Gil);
            CHECK(ticket.quote->payment.amount == 2500);
            CHECK_FALSE(ticket.quote->payment.ticketItemId.has_value());
        }
    }
    CHECK(ticketRoutes == 4);
    const auto* gridaniaUldah = catalog->Route(kAttendants.lionnellais, 3);
    const auto* uldahGridania = catalog->Route(kAttendants.stangyth, 2);
    REQUIRE(gridaniaUldah != nullptr);
    REQUIRE(uldahGridania != nullptr);
    CHECK_FALSE(gridaniaUldah->ticketItemId.has_value());
    CHECK_FALSE(uldahGridania->ticketItemId.has_value());
}

TEST_CASE("Airship typed disabled-by-default setting gates the active class quote", "[map][settings][airship]")
{
    ProcessSettingsScope processSettings;
    AirshipFixture       fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    sol::state defaults;
    defaults.open_libraries(sol::lib::base);
    const auto loaded = defaults.safe_script_file(
        (std::filesystem::current_path() / "settings" / "default" / "main.lua").string());
    REQUIRE(loaded.valid());
    sol::object authoredDefault = defaults["bahamut"]["settings"]["main"]["AIRSHIP_REQUIRE_LEVEL_50"];
    REQUIRE(authoredDefault.get_type() == sol::type::boolean);
    CHECK_FALSE(authoredDefault.as<bool>());

    bahamut::settings::settingsMap.erase("main.AIRSHIP_REQUIRE_LEVEL_50");
    bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    CHECK_FALSE(LoadMapSettingsFromProcessSettings().airshipRequireLevel50);
    CharacterCore character   = FareCharacter(49);
    character.classLevels.fsh = 50;
    const auto actorClass     = kAttendants.faezbroes;
    bahamut::settings::Set("main.AIRSHIP_REQUIRE_LEVEL_50", false);
    SetActiveMapSettings(LoadMapSettingsFromProcessSettings());
    const auto disabled = fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, false);
    REQUIRE(disabled.Succeeded());
    CHECK(disabled.quote->gilFare == 5000);
    bahamut::settings::Set("main.AIRSHIP_REQUIRE_LEVEL_50", true);
    SetActiveMapSettings(LoadMapSettingsFromProcessSettings());
    CHECK(ActiveMapSettings().airshipRequireLevel50);
    const auto refused = fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, true);
    CHECK_FALSE(refused.Succeeded());
    CHECK_FALSE(refused.quote.has_value());
    character.parameters.mainSkillLevel = 50;
    const auto acceptedQuote            = fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, true);
    REQUIRE(acceptedQuote.Succeeded());
    CHECK(acceptedQuote.quote->payment.kind == AirshipPaymentKind::Ticket);
    bahamut::settings::Set("main.AIRSHIP_REQUIRE_LEVEL_50", false);
    SetActiveMapSettings(LoadMapSettingsFromProcessSettings());
    character.parameters.mainSkillLevel = 49;
    CHECK(fixture.runtime.Movement().QuoteAirship(character, actorClass, 2, false).Succeeded());
}

TEST_CASE("Airship authored schedule floors cutoff and retains fractional milliseconds", "[map][airship]")
{
    AirshipFixture fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    const std::array cases{
        std::pair{ std::int64_t{ 0 }, std::int64_t{ 150000 } },
        std::pair{ std::int64_t{ 134999 }, std::int64_t{ 150999 } },
        std::pair{ std::int64_t{ 135000 }, std::int64_t{ 150000 } },
        std::pair{ std::int64_t{ 135999 }, std::int64_t{ 150999 } },
        std::pair{ std::int64_t{ 136000 }, std::int64_t{ 450000 } },
        std::pair{ std::int64_t{ 136001 }, std::int64_t{ 450001 } },
        std::pair{ std::int64_t{ 150000 }, std::int64_t{ 450000 } },
        std::pair{ std::int64_t{ 299999 }, std::int64_t{ 450999 } },
        std::pair{ std::int64_t{ 300001 }, std::int64_t{ 450001 } },
        std::pair{ std::int64_t{ 435999 }, std::int64_t{ 450999 } },
        std::pair{ std::int64_t{ 436001 }, std::int64_t{ 750001 } },
    };
    for (const auto& [now, expected] : cases)
    {
        const auto departure = NextAirshipDepartureUtcMillis(catalog->Schedule(), now);
        REQUIRE(departure.has_value());
        CHECK(*departure == expected);
        CHECK(NextAirshipDepartureUtcMillis(catalog->Schedule(), now) == departure);
    }
    CHECK_FALSE(NextAirshipDepartureUtcMillis(AirshipSchedule{}, 135999).has_value());
}

TEST_CASE("Airship rejects malformed authoring without replacing an immutable projection", "[map][lua][airship]")
{
    AirshipFixture fixture;
    REQUIRE(fixture.host.StartupSucceeded());
    const auto catalog = fixture.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog != nullptr);
    const auto      actorClass = kAttendants.faezbroes;
    sol::state_view state(fixture.host.RawState());
    state["bahamut"]["airship"]["routes"][actorClass][2]["zone"] = true;
    LuaHostMapRuntime malformed(fixture.host);
    CHECK(malformed.GetAirshipCatalog() == nullptr);
    SeededMapRuntime malformedRuntime(fixture.zones, malformed);
    CHECK(malformedRuntime.Movement().QuoteAirship(FareCharacter(25), actorClass, 2, false).error ==
          AirshipQuoteError::Refused);
    CHECK(fixture.luaRuntime.GetAirshipCatalog() == catalog);
    CHECK(fixture.runtime.Movement().QuoteAirship(FareCharacter(25), actorClass, 2, false).Succeeded());

    SeededMapRuntime withoutLua(fixture.zones);
    CHECK(withoutLua.Movement().QuoteAirship(FareCharacter(25), actorClass, 2, false).error ==
          AirshipQuoteError::Refused);
}

namespace
{

// Owns only TestChar identities and IDs observed in this fixture's operations.
class AirshipDatabaseCharacter
{
public:
    explicit AirshipDatabaseCharacter(CharacterCore core)
    : fixture_(bahamut::test::TestChar::Create(std::move(core)))
    {
        auto residue = bahamut::db::PreparedStmt("SELECT booking_id FROM chara_airship_bookings WHERE character_id=?", Id());
        if (!residue || residue->Next())
        {
            throw std::runtime_error("airship fixture booking preflight failed or found residue");
        }
        Track(fixture_.Character());
    }

    ~AirshipDatabaseCharacter()
    {
        (void)Cleanup();
    }

    std::uint32_t Id() const
    {
        return fixture_.CharacterId();
    }

    void Track(const AirshipRepositoryResult& result)
    {
        const auto booking = result.transaction.immutableRequest ? result.transaction.immutableRequest : result.booking;
        if (!booking)
        {
            return;
        }
        if (std::find(bookings_.begin(), bookings_.end(), booking->bookingId) == bookings_.end())
        {
            bookings_.push_back(booking->bookingId);
        }
        for (const auto& part : booking->refundParts)
        {
            TrackId(part.serverItemId);
        }
    }

    void Track(const CharacterCore& core)
    {
        for (const auto& pack : core.itemPackages)
        {
            for (const auto& item : pack.items)
            {
                TrackId(item.serverItemId);
            }
        }
    }

    bool Cleanup()
    {
        if (cleaned_)
        {
            return true;
        }
        auto rows = bahamut::db::PreparedStmt("SELECT booking_id FROM chara_airship_bookings WHERE character_id=?", Id());
        if (!rows)
        {
            return false;
        }
        if (rows->Next())
        {
            const auto identity = AirshipOperationId::Parse(rows->Get<std::string>("booking_id"));
            if (!identity || std::find(bookings_.begin(), bookings_.end(), *identity) == bookings_.end())
            {
                return false;
            }
            auto removed = bahamut::db::PreparedStmt("DELETE FROM chara_airship_bookings WHERE character_id=? AND booking_id=?", Id(), identity->ToString());
            if (!removed || removed->RowsAffected() != 1)
            {
                return false;
            }
        }
        if (!fixture_.Cleanup())
        {
            return false;
        }
        auto booking = bahamut::db::PreparedStmt("SELECT booking_id FROM chara_airship_bookings WHERE character_id=?", Id());
        if (!booking || booking->Next())
        {
            return false;
        }
        for (const auto id : ids_)
        {
            auto residue = bahamut::db::PreparedStmt("SELECT (SELECT COUNT(*) FROM item_instances WHERE id=?) AS instances,"
                                                     "(SELECT COUNT(*) FROM item_instance_modifiers WHERE item_instance_id=?) AS modifiers,"
                                                     "(SELECT COUNT(*) FROM item_instance_dealing WHERE item_instance_id=?) AS dealing",
                                                     id,
                                                     id,
                                                     id);
            if (!residue || !residue->Next() || residue->Get<std::uint32_t>("instances") != 0 ||
                residue->Get<std::uint32_t>("modifiers") != 0 || residue->Get<std::uint32_t>("dealing") != 0)
            {
                return false;
            }
        }
        cleaned_ = true;
        return true;
    }

private:
    bahamut::test::TestChar         fixture_;
    std::vector<AirshipOperationId> bookings_;
    std::vector<std::uint64_t>      ids_;
    bool                            cleaned_ = false;

    void TrackId(std::uint64_t id)
    {
        fixture_.TrackServerItemIdForCleanup(id);
        if (std::find(ids_.begin(), ids_.end(), id) == ids_.end())
        {
            ids_.push_back(id);
        }
    }
};

CharacterCore AirshipSeed(const AirshipCatalog& catalog, std::uint32_t gil = 2500)
{
    auto core                      = MakeCharacter(AirshipExitZones(catalog).front());
    core.id                        = 0;
    core.name                      = "AirshipTest";
    core.classLevels.thm           = 25;
    core.parameters.mainSkillLevel = 25;
    auto* currency                 = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
    if (gil)
    {
        currency->items.push_back({ 0, 1000001, gil, 1, std::nullopt, std::nullopt });
    }
    return core;
}

AirshipTransaction BookTransaction(const AirshipCatalog& catalog, CharacterCore& core, const AirshipRoute& route, bool ticket = false)
{
    AirshipTransaction transaction;
    transaction.operationId = NewAirshipOperationId();
    transaction.kind        = AirshipOperationKind::Book;
    AirshipBooking request;
    request.characterId        = core.id;
    request.bookingId          = transaction.operationId;
    request.originZoneId       = core.EffectiveZoneId();
    request.bookedUtcMillis    = 135999;
    request.updatedUtcMillis   = 135999;
    request.departureUtcMillis = *NextAirshipDepartureUtcMillis(catalog.Schedule(), request.bookedUtcMillis);
    auto quote                 = MakeAirshipQuote(catalog, core, route.attendantActorClassId, route.destinationChoice, ticket, false);
    if (!quote.Succeeded())
    {
        throw std::runtime_error("authored airship quote unavailable");
    }
    request.quote                = *quote.quote;
    transaction.immutableRequest = request;
    return transaction;
}

AirshipTransaction NextTransaction(const AirshipBooking& booking, AirshipOperationKind kind)
{
    AirshipTransaction transaction;
    transaction.operationId       = NewAirshipOperationId();
    transaction.kind              = kind;
    transaction.expectedBookingId = booking.bookingId;
    transaction.expectedVersion   = booking.version;
    transaction.expectedState     = booking.state;
    transaction.immutableRequest  = booking;
    transaction.immutableRequest->updatedUtcMillis += 1;
    return transaction;
}

std::uint64_t Gil(const CharacterCore& core)
{
    std::uint64_t sum  = 0;
    const auto*   pack = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
    if (pack)
    {
        for (const auto& item : pack->items)
        {
            if (item.itemId == 1000001 && item.quality == 1)
            {
                sum += item.quantity;
            }
        }
    }
    return sum;
}

// Installed once before any worker starts. The production backend retains its
// per-thread connections; no global backend is swapped during a barrier test.
class AirshipDelegatingDatabase final : public bahamut::db::Database
{
public:
    enum class CommitFault
    {
        None,
        Refuse,
        LostAck,
        LostRollbackAck
    };

    explicit AirshipDelegatingDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::atomic<CommitFault> commitFault{ CommitFault::None };
    std::atomic<unsigned>    commitFaultAfter{ 0 };
    std::atomic<bool>        failBookingWrite{ false };
    std::atomic<bool>        failPositionWrite{ false };
    std::atomic<bool>        failInstanceInsert{ false }, failDealingInsert{ false };
    std::atomic<unsigned>    operationCalls{ 0 };
    std::atomic<unsigned>    emptyExpiredVarDeletes{ 0 }, transactionStarts{ 0 };
    std::atomic<unsigned>    positionWrites{ 0 };
    std::atomic<unsigned>    bookingWrites{ 0 };
    std::atomic<unsigned>    endSaves{ 0 }, failEndSave{ 0 };
    std::atomic<unsigned>    jailReads{ 0 }, jailWrites{ 0 };
    std::function<void()>    afterCommit;
    std::function<void()>    beforePositionWrite;
    std::function<void()>    beforeBookingWrite;
    std::function<void()>    beforeCharacterLock;
    std::function<void()>    beforeEndSave;
    unsigned                 afterCommitAfter = 0;
    std::atomic<bool>        readUnavailable{ false };
    std::atomic<bool>        failRecastRead{ false };

    void GateNextCommit()
    {
        std::lock_guard lock(mutex_);
        gate_        = true;
        waiting_     = false;
        lockReached_ = false;
        released_    = false;
    }

    bool WaitForCommit()
    {
        std::unique_lock lock(mutex_);
        return condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                   {
                                       return waiting_;
                                   });
    }

    bool WaitForAdmissionLock()
    {
        std::unique_lock lock(mutex_);
        return condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                   {
                                       return lockReached_;
                                   });
    }

    void Release()
    {
        std::lock_guard lock(mutex_);
        released_ = true;
        condition_.notify_all();
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (sql == "START TRANSACTION")
        {
            ++transactionStarts;
        }
        if (sql == kGetCharacterJailSql)
        {
            ++jailReads;
        }
        if (sql.starts_with("SELECT command_id, recast_time FROM chara_hotbar") && failRecastRead)
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        if (sql == kSaveCharacterJailSql || sql == kDeleteCharacterJailSql)
        {
            ++jailWrites;
        }
        if (sql == kSavePlayerPlayTimeSql || sql == kSaveRestedExperienceSql ||
            sql.starts_with(kDeletePlayerStatusEffectsSql))
        {
            if (beforeEndSave)
            {
                std::exchange(beforeEndSave, {})();
            }
            if (++endSaves == failEndSave.load())
            {
                bahamut::db::detail::SetLastErrorNumber(1);
                return nullptr;
            }
        }
        if (sql == kSavePlayerPositionSql)
        {
            ++positionWrites;
            if (beforePositionWrite)
            {
                std::exchange(beforePositionWrite, {})();
            }
        }
        if (sql.starts_with("INSERT ") || sql.starts_with("UPDATE ") || sql.starts_with("DELETE "))
        {
            ++operationCalls;
        }
        if ((sql == kInsertServerItemSql && failInstanceInsert.exchange(false)) ||
            (sql.starts_with("INSERT INTO item_instance_dealing") && failDealingInsert.exchange(false)))
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        const bool bookingWrite = sql.starts_with("INSERT INTO chara_airship_bookings") || sql.starts_with("UPDATE chara_airship_bookings");
        if (bookingWrite)
        {
            ++bookingWrites;
            if (beforeBookingWrite)
            {
                std::exchange(beforeBookingWrite, {})();
            }
        }
        if ((bookingWrite && failBookingWrite.exchange(false)) ||
            (sql == kSavePlayerPositionSql && failPositionWrite.exchange(false)))
        {
            bahamut::db::detail::SetLastErrorNumber(1);
            return nullptr;
        }
        if (sql == kLockCharacterRowSql)
        {
            if (beforeCharacterLock)
            {
                beforeCharacterLock();
            }
            {
                std::lock_guard lock(mutex_);
                if (waiting_)
                {
                    lockReached_ = true;
                    condition_.notify_all();
                }
            }
            if (readUnavailable)
            {
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
        }
        if (sql == "COMMIT")
        {
            {
                std::unique_lock lock(mutex_);
                if (gate_)
                {
                    gate_    = false;
                    waiting_ = true;
                    condition_.notify_all();
                    if (!condition_.wait_for(lock, std::chrono::seconds(5), [&]
                                             {
                                                 return released_;
                                             }))
                    {
                        bahamut::db::detail::SetLastErrorNumber(2013);
                        return nullptr;
                    }
                    waiting_ = false;
                }
            }
            const auto fault = commitFaultAfter.load() != 0 ? (commitFaultAfter.fetch_sub(1), CommitFault::None) : commitFault.exchange(CommitFault::None);
            if (fault == CommitFault::Refuse)
            {
                bahamut::db::detail::SetLastErrorNumber(1);
                return nullptr;
            }
            if (fault == CommitFault::LostRollbackAck)
            {
                auto rolledBack = production_.Execute("ROLLBACK", {});
                REQUIRE(rolledBack);
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
            auto actual = production_.Execute(sql, params);
            if (actual && afterCommit)
            {
                if (afterCommitAfter)
                {
                    --afterCommitAfter;
                }
                else
                {
                    auto callback = std::exchange(afterCommit, {});
                    callback();
                }
            }
            if (fault == CommitFault::LostAck && actual)
            {
                bahamut::db::detail::SetLastErrorNumber(2013);
                return nullptr;
            }
            return actual;
        }
        auto result = production_.Execute(sql, params);
        if (sql == kDeleteExpiredCharacterVarsSql && result && result->RowsAffected() == 0)
        {
            ++emptyExpiredVarDeletes;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database&  production_;
    std::mutex              mutex_;
    std::condition_variable condition_;
    bool                    gate_ = false, waiting_ = false, lockReached_ = false, released_ = false;
};

const AirshipRoute& TicketRoute(const AirshipCatalog& catalog)
{
    return *std::find_if(catalog.Routes().begin(), catalog.Routes().end(), [](const auto& route)
                         {
                             return route.ticketItemId.has_value();
                         });
}

const AirshipRoute& GilOnlyRoute(const AirshipCatalog& catalog)
{
    return *std::find_if(catalog.Routes().begin(), catalog.Routes().end(), [](const auto& route)
                         {
                             return !route.ticketItemId.has_value();
                         });
}

class AirshipCallbackRuntime final : public IMapLuaRuntime
{
public:
    std::vector<MapLuaPlayerInWorldEntry> playersInWorld;

    void SetPlayersInWorld(std::vector<MapLuaPlayerInWorldEntry> players) override
    {
        playersInWorld = std::move(players);
    }

    explicit AirshipCallbackRuntime(std::shared_ptr<const AirshipCatalog> catalog)
    : catalog_(std::move(catalog))
    {
    }

    std::shared_ptr<const AirshipCatalog> GetAirshipCatalog() const override
    {
        return catalog_;
    }

    std::optional<PlayerEquipmentBonuses> CalculateEquipmentBonuses(const CharacterCore&) override
    {
        if (onEquipmentProjection)
        {
            std::exchange(onEquipmentProjection, {})();
        }
        return PlayerEquipmentBonuses{};
    }

    void SetCraftInventoryBatchHandler(MapLuaCraftInventoryBatchHandler handler) override
    {
        craft_ = std::move(handler);
    }

    void SetDolMethodHandler(MapLuaDolMethodHandler handler) override
    {
        dol_ = std::move(handler);
    }

    MapLuaRuntimeStatus CallPlayerHook(MapLuaHookKind hook, MapSession& session, std::uint32_t zone, std::string_view) override
    {
        if (onPlayerHook)
        {
            return onPlayerHook(hook, session, zone);
        }
        auto status = Status(session, zone);
        status.hook = hook;
        return status;
    }

    MapLuaRuntimeStatus CallEventUpdateHook(MapSession& session, std::uint32_t zone, std::string_view, std::span<const MapLuaRuntimeActionArgument>) override
    {
        auto status = Status(session, zone);
        status.hook = MapLuaHookKind::Event;
        invoked     = true;
        if (mode == "craft")
        {
            MapLuaCraftInventoryOperation output;
            output.itemId     = 3920016;
            output.quantity   = 1;
            output.quality    = 1;
            output.hasQuality = true;
            refusal           = craft_ ? craft_(std::span{ &output, std::size_t{ 1 } }) : "handlerMissing";
        }
        else if (mode == "recorded")
        {
            MapLuaRuntimeAction first;
            first.kind     = MapLuaRuntimeActionKind::PlayerSetVar;
            first.varName  = "AirshipRejectedBatch";
            first.varValue = 1;
            MapLuaRuntimeAction last;
            last.kind             = MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot;
            last.itemPackageId    = 99;
            last.inventorySlot    = 0;
            last.quantity         = 1;
            status.runtimeActions = { first, last };
        }
        else if (dol_)
        {
            auto        result = dol_(session.ActorId(), mode, {});
            const auto* table  = result ? result->AsTable() : nullptr;
            if (table && table->fields.contains("error"))
            {
                refusal = std::get<std::string>(table->fields.at("error").value);
            }
        }
        return status;
    }

    MapLuaRuntimeStatus CallEventStartedHook(MapSession& session, std::uint32_t zone, std::string_view zoneName) override
    {
        return onEventStart ? onEventStart(session, zone) : IMapLuaRuntime::CallEventStartedHook(session, zone, zoneName);
    }

    std::string                                                                    mode, refusal;
    bool                                                                           invoked = false;
    std::function<void()>                                                          onEquipmentProjection;
    std::function<MapLuaRuntimeStatus(MapLuaHookKind, MapSession&, std::uint32_t)> onPlayerHook;
    std::function<MapLuaRuntimeStatus(MapSession&, std::uint32_t)>                 onEventStart;

private:
    static MapLuaRuntimeStatus Status(MapSession& session, std::uint32_t zone)
    {
        MapLuaRuntimeStatus status;
        status.sessionId   = session.sessionId;
        status.characterId = session.ActorId();
        status.zoneId      = zone;
        status.executed    = true;
        return status;
    }

    std::shared_ptr<const AirshipCatalog> catalog_;
    MapLuaCraftInventoryBatchHandler      craft_;
    MapLuaDolMethodHandler                dol_;
};

} // namespace

TEST_CASE("Airship raw payment codec preserves uint64 and optional metadata", "[map][airship]")
{
    AirshipPaymentPart part;
    part.packageId       = 99;
    part.originalSlot    = 0;
    part.originalItem    = { 18446744073709551614ULL, 1000001, 2500, 1, std::nullopt, std::nullopt };
    part.chargedQuantity = 2500;
    for (const bool present : { false, true })
    {
        if (present)
        {
            part.originalItem.modifiers = CharacterItemModifiers{};
            part.originalItem.dealing   = CharacterItemDealing{ 255, 254, 4294967295U, 2, 3, 253, 252 };
        }
        const auto text = EncodeAirshipPaymentParts(std::span{ &part, std::size_t{ 1 } });
        const auto read = DecodeAirshipPaymentParts(text);
        REQUIRE(read);
        REQUIRE(read->size() == 1);
        CHECK(read->front().originalItem.serverItemId == part.originalItem.serverItemId);
        CHECK(SameItemMetadata(read->front().originalItem, part.originalItem));
        CHECK(EncodeAirshipPaymentParts(*read) == text);
    }
    auto       text = EncodeAirshipPaymentParts(std::span{ &part, std::size_t{ 1 } });
    const auto pos  = text.find("18446744073709551614");
    REQUIRE(pos != std::string::npos);
    text.replace(pos, 20, "18446744073709551614.0");
    CHECK_FALSE(DecodeAirshipPaymentParts(text));
}

TEST_CASE("Airship actual booking atomically debits and exactly refunds both route domains", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const auto& route : catalog->Routes())
    {
        for (const bool useTicket : { false, true })
        {
            if (useTicket && !route.ticketItemId)
            {
                continue;
            }
            auto seed = AirshipSeed(*catalog);
            if (useTicket)
            {
                FindCharacterItemPackage(seed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, std::nullopt, CharacterItemDealing{ 1, 2, 3, 4, 5, 6, 7 } });
            }
            AirshipDatabaseCharacter fixture(std::move(seed));
            auto                     loaded = LoadCharacterCore(fixture.Id());
            REQUIRE(loaded.Succeeded());
            auto       core        = *loaded.character;
            const auto originalGil = Gil(core);
            if (useTicket)
            {
                auto* currency = FindCharacterItemPackage(core, kCharacterItemPackageCurrencyCrystals);
                REQUIRE(currency != nullptr);
                REQUIRE_FALSE(currency->items.empty());
                currency->tradeQuantities.push_back({ 0, currency->items.front().serverItemId, 2 });
            }
            const auto projectedGil = [](const CharacterCore& character)
            {
                const auto* package = FindCharacterItemPackage(character, kCharacterItemPackageCurrencyCrystals);
                REQUIRE(package != nullptr);
                return package->items.empty() ? 0U : BuildInventoryItemPacketData(*package, 0).dealingAttached3;
            };
            const auto request = BookTransaction(*catalog, core, route, useTicket);
            auto       booked  = SaveAirshipInventoryOperation(core.id, request, catalog.get(), &core, false);
            fixture.Track(booked);
            REQUIRE(booked.Succeeded());
            REQUIRE(booked.booking);
            CHECK(ValidAirshipBooking(*booked.booking));
            CHECK(booked.booking->quote.route.ticketItemId == route.ticketItemId);
            CHECK(booked.booking->departureUtcMillis == 150999);
            CHECK(booked.booking->version == 1);
            CHECK(projectedGil(*booked.character) == (useTicket ? 2U : 0U));
            auto read = ReadAirshipOutcomeFenced(core.id, &booked.transaction);
            REQUIRE(read.Succeeded());
            REQUIRE(read.booking);
            CHECK(SameAirshipQuote(read.booking->quote, booked.booking->quote));
            CHECK(EncodeAirshipPaymentParts(read.booking->paymentParts) == EncodeAirshipPaymentParts(booked.booking->paymentParts));
            CHECK(Gil(*read.character) == (useTicket ? originalGil : 0));
            CHECK(projectedGil(*read.character) == 0);
            auto duplicate = SaveAirshipInventoryOperation(core.id, booked.transaction, catalog.get(), &core, false);
            fixture.Track(duplicate);
            REQUIRE(duplicate.Succeeded());
            CHECK(duplicate.booking->version == 1);
            auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*booked.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
            fixture.Track(due);
            REQUIRE(due.Succeeded());
            auto refunded = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
            fixture.Track(refunded);
            REQUIRE(refunded.Succeeded());
            CHECK(refunded.booking->state == AirshipFinancialState::Refunded);
            CHECK(refunded.booking->refundParts.size() == refunded.booking->paymentParts.size());
            CHECK(Gil(*refunded.character) == originalGil);
            CHECK(projectedGil(*refunded.character) == (useTicket ? 2U : 0U));
            auto repeat = SaveAirshipInventoryOperation(core.id, refunded.transaction, nullptr, &core, false);
            fixture.Track(repeat);
            REQUIRE(repeat.Succeeded());
            CHECK(repeat.booking->version == refunded.booking->version);
            CHECK(Gil(*repeat.character) == originalGil);
            CHECK(projectedGil(*repeat.character) == (useTicket ? 2U : 0U));
            auto late = SaveAirshipInventoryOperation(core.id, NextTransaction(*refunded.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
            CHECK_FALSE(late.Succeeded());
            CHECK(late.error == AirshipBookingError::StaleBooking);
            REQUIRE(fixture.Cleanup());
        }
    }
}

TEST_CASE("Airship strict native funds and stale copied quote refuse without partial debit", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const auto gil : { 0U, 2499U })
    {
        AirshipDatabaseCharacter fixture(AirshipSeed(*catalog, gil));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core        = *loaded.character;
        auto transaction = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
        auto failed      = SaveAirshipInventoryOperation(core.id, transaction, catalog.get(), &core, false);
        CHECK(failed.resultCode == AirshipSaveResult::NotSaved);
        CHECK(failed.error == AirshipBookingError::InsufficientPayment);
        auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        CHECK_FALSE(read.booking);
        CHECK(Gil(*read.character) == gil);
        REQUIRE(fixture.Cleanup());
    }
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto       core = *loaded.character;
    const auto good = BookTransaction(*catalog, core, TicketRoute(*catalog));
    for (const int field : { 0, 1, 2, 3 })
    {
        auto  bad   = good;
        auto& quote = bad.immutableRequest->quote;
        if (field == 0)
        {
            quote.destinationExit.x += 1;
        }
        else if (field == 1)
        {
            quote.route.arrivalScene += "x";
        }
        else if (field == 2)
        {
            quote.route.ticketItemId.reset();
        }
        else
        {
            quote.highestClassLevel = 50;
        }
        auto failed = SaveAirshipInventoryOperation(core.id, bad, catalog.get(), &core, false);
        CHECK_FALSE(failed.Succeeded());
        CHECK(failed.error == AirshipBookingError::StaleQuote);
    }
    auto gate = SaveAirshipInventoryOperation(core.id, good, catalog.get(), &core, true);
    CHECK_FALSE(gate.Succeeded());
    CHECK(Gil(*LoadCharacterCore(core.id).character) == 2500);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship full debit lost acknowledgement fences stale currency and keeps new income", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        REQUIRE(session->character);
        const auto quote = MakeAirshipQuote(*catalog, *session->character, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        const auto orphan = FindCharacterItemPackage(*session->character, 99)->items.front().serverItemId;
        // Book's explicit reload saves first. Arm only the next booking COMMIT.
        auto recovered = runtime.Movement().EnsureAirshipRecovered(fixture.Id());
        REQUIRE(recovered.Succeeded());
        auto transaction                   = BookTransaction(*catalog, *session->character, GilOnlyRoute(*catalog));
        transaction.registrationGeneration = session->registrationGeneration;
        backend.commitFault                = AirshipDelegatingDatabase::CommitFault::LostAck;
        auto paid                          = SaveAirshipInventoryOperation(fixture.Id(), transaction, catalog.get(), &*session->character, false);
        fixture.Track(paid);
        REQUIRE(paid.resultCode == AirshipSaveResult::Unknown);
        // The runtime applies this same unknown transaction through its public API
        // in the companion runtime test below. Here the actual owned-link CAS
        // must independently reject a retained, fully consumed instance.
        ItemChange stale;
        stale.kind             = ItemChangeKind::UpdateItemQuantity;
        stale.packageId        = 99;
        stale.item             = { orphan, 1000001, 2600, 1, std::nullopt, std::nullopt };
        stale.expectedQuantity = 2500;
        CHECK_FALSE(bahamut::test::SaveItemChange(fixture.Id(), stale).Succeeded());
        auto definitive = ReadAirshipOutcomeFenced(fixture.Id(), &paid.transaction);
        REQUIRE(definitive.Succeeded());
        REQUIRE(definitive.character);
        CHECK(Gil(*definitive.character) == 0);
        auto* currency = FindCharacterItemPackage(*definitive.character, 99);
        REQUIRE(currency);
        CHECK(currency->items.empty());
        InventoryOperation add;
        add.kind      = InventoryOperationKind::AddItem;
        add.packageId = 99;
        add.itemId    = 1000001;
        add.quantity  = 100;
        add.quality   = 1;
        auto plan     = ApplyInventoryOperations(*definitive.character, fixture.Id(), std::span{ &add, std::size_t{ 1 } });
        REQUIRE(plan.Succeeded());
        fixture.Track(*definitive.character);
        // Use the production persistence mapping, rather than updating the orphan.
        ItemChange income;
        income.kind      = ItemChangeKind::AddItem;
        income.packageId = 99;
        income.slot      = 0;
        income.item      = currency->items.front();
        REQUIRE(bahamut::test::SaveItemChange(fixture.Id(), income).Succeeded());
        auto after = LoadCharacterCore(fixture.Id());
        REQUIRE(after.Succeeded());
        CHECK(Gil(*after.character) == 100);
        CHECK(currency->items.front().serverItemId != orphan);
        auto due = SaveAirshipInventoryOperation(fixture.Id(), NextTransaction(*definitive.booking, AirshipOperationKind::MarkRefundDue), nullptr, &*after.character, false);
        fixture.Track(due);
        REQUIRE(due.Succeeded());
        auto refund = SaveAirshipInventoryOperation(fixture.Id(), NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &*after.character, false);
        fixture.Track(refund);
        REQUIRE(refund.Succeeded());
        CHECK(Gil(*refund.character) == 2600);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship admission refuses ambiguous read commit without publishing a session", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
        CHECK_FALSE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        CHECK(runtime.Sessions().GetSession(fixture.Id()) == nullptr);
        backend.readUnavailable = true;
        CHECK_FALSE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        CHECK(runtime.Sessions().GetSession(fixture.Id()) == nullptr);
        backend.readUnavailable = false;
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        CHECK_FALSE(runtime.Sessions().GetSession(fixture.Id())->airshipBooking);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship fresh registration waits before loading an in flight debit or refund", "[map][airship][database]")
{
    ProcessSettingsScope processSettings;
    bahamut::settings::Init(std::filesystem::current_path());
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const bool refund : { false, true })
    {
        AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core        = *loaded.character;
        auto transaction = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
        if (refund)
        {
            auto booked = SaveAirshipInventoryOperation(core.id, transaction, catalog.get(), &core, false);
            fixture.Track(booked);
            REQUIRE(booked.Succeeded());
            auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*booked.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
            fixture.Track(due);
            REQUIRE(due.Succeeded());
            transaction = NextTransaction(*due.booking, AirshipOperationKind::Refund);
        }
        AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            backend.GateNextCommit();
            auto       writer      = std::async(std::launch::async, [&]
                                                {
                                         return SaveAirshipInventoryOperation(core.id, transaction, refund ? nullptr : catalog.get(), &core, false);
                                                });
            const bool waiting     = backend.WaitForCommit();
            auto       reader      = std::async(std::launch::async, [&]
                                                {
                                         auto              zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
                                         FakeMapLuaRuntime lua;
                                         SeededMapRuntime  fresh(zones, lua);
                                         auto              begin   = fresh.ProcessSessionBegin({ fixture.Id(), true });
                                         auto*             session = fresh.Sessions().GetSession(fixture.Id());
                                         if (begin.Succeeded() && session && session->character)
                                         {
                                             auto income = fresh.Inventory().ItemPackageAddItem(fixture.Id(), fixture.Id(), 99, 1000001, 100, 1);
                                             if (!income.Succeeded())
                                             {
                                                 return std::pair{ false, std::optional<CharacterCore>{} };
                                             }
                                         }
                                         return std::pair{ begin.Succeeded(), session && session->character ? std::optional(*session->character) : std::nullopt };
                                                });
            const bool lockReached = backend.WaitForAdmissionLock();
            const bool blocked     = reader.wait_for(std::chrono::milliseconds(100)) == std::future_status::timeout;
            backend.Release();
            auto saved = writer.get();
            fixture.Track(saved);
            auto admitted = reader.get();
            CHECK(waiting);
            CHECK(lockReached);
            CHECK(blocked);
            REQUIRE(saved.Succeeded());
            REQUIRE(admitted.first);
            REQUIRE(admitted.second);
            fixture.Track(*admitted.second);
            CHECK(Gil(*admitted.second) == (refund ? 2600 : 100));
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship unknown runtime refuses normal preparation until fenced resync", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     peerSeed = AirshipSeed(*catalog);
    peerSeed.name                     = "AirshipPeer";
    AirshipDatabaseCharacter  peer(std::move(peerSeed));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        REQUIRE(runtime.ProcessSessionBegin({ peer.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        const auto before = *session->character;
        REQUIRE(runtime.Inventory().StartTradeTransaction(17, fixture.Id(), peer.Id()).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(fixture.Id(), 0, 99, 0, 100).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(peer.Id(), 0, 99, 0, 100).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(fixture.Id(), true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(peer.Id(), true).Succeeded());
        auto quote = MakeAirshipQuote(*catalog, before, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        backend.commitFaultAfter = 1;
        backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
        auto paid                = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.resultCode == AirshipSaveResult::Unknown);
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::OutcomeUnknown);
        CHECK(Gil(*session->character) == 2500);
        CHECK(paid.clientSends.empty());
        CHECK_FALSE(runtime.Inventory().IsTrading(fixture.Id()));
        CHECK_FALSE(runtime.Inventory().IsTrading(peer.Id()));
        backend.readUnavailable = true;
        CHECK_FALSE(runtime.Movement().EnsureAirshipRecovered(fixture.Id()).Succeeded());
        const auto writes  = backend.operationCalls.load();
        auto       refused = runtime.Inventory().ItemPackageAddItem(fixture.Id(), fixture.Id(), 99, 1000001, 100, 1);
        CHECK_FALSE(refused.Succeeded());
        CHECK(refused.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
        const std::array<std::uint16_t, 1> slots{ 0 };
        CHECK_FALSE(runtime.Inventory().EquipmentSet(fixture.Id(), fixture.Id(), slots, slots, 0).Succeeded());
        CHECK_FALSE(runtime.Inventory().StartTradeTransaction(1, peer.Id(), fixture.Id()).Succeeded());
        CHECK_FALSE(runtime.Inventory().StartTradeTransaction(2, fixture.Id(), peer.Id()).Succeeded());
        // The accepted pre-existing offers were closed by the same CloseTrade
        // boundary that owns direct item-change saves. Late close
        // callbacks cannot settle their stale item/currency snapshots.
        static_cast<void>(runtime.Inventory().CloseTradeTransaction(fixture.Id()));
        static_cast<void>(runtime.Inventory().CloseTradeTransaction(peer.Id()));
        CHECK(backend.operationCalls.load() == writes);
        CHECK(Gil(*session->character) == 2500);
        CHECK_FALSE(runtime.Inventory().IsTrading(peer.Id()));
        CHECK(Gil(*LoadCharacterCore(peer.Id()).character) == 2500);
        backend.readUnavailable = false;
        auto recovered          = runtime.Movement().EnsureAirshipRecovered(fixture.Id());
        fixture.Track(recovered);
        REQUIRE(recovered.Succeeded());
        CHECK_FALSE(recovered.clientSends.empty());
        CHECK(Gil(*session->character) == 0);
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
        // This is a new post-resync intent. Its saved income must be linked.
        auto income = runtime.Inventory().ItemPackageAddItem(fixture.Id(), fixture.Id(), 99, 1000001, 100, 1);
        REQUIRE(income.Succeeded());
        fixture.Track(*session->character);
        CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 100);
        auto due = runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), recovered.booking->bookingId, recovered.booking->version, 136000);
        fixture.Track(due);
        REQUIRE(due.Succeeded());
        auto refunded = runtime.Movement().TryRefundAirship(fixture.Id(), 136001);
        fixture.Track(refunded);
        REQUIRE(refunded.Succeeded());
        CHECK(Gil(*session->character) == 2600);
    }
    REQUIRE(peer.Cleanup());
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship definite write failure and uncertain rollback outcome remain distinct", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto                      core = *loaded.character;
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        transaction = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
        backend.failBookingWrite                                = true;
        auto definite                                           = SaveAirshipInventoryOperation(core.id, transaction, catalog.get(), &core, false);
        fixture.Track(definite);
        CHECK(definite.resultCode == AirshipSaveResult::NotSaved);
        CHECK_FALSE(definite.Succeeded());
        auto unchanged = ReadAirshipOutcomeFenced(core.id, &definite.transaction);
        CHECK(unchanged.resultCode == AirshipSaveResult::NotSaved);
        REQUIRE(unchanged.character);
        CHECK(Gil(*unchanged.character) == 2500);
        CHECK_FALSE(unchanged.booking);
        transaction         = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
        backend.commitFault = AirshipDelegatingDatabase::CommitFault::Refuse;
        auto unknown        = SaveAirshipInventoryOperation(core.id, transaction, catalog.get(), &core, false);
        fixture.Track(unknown);
        CHECK(unknown.resultCode == AirshipSaveResult::Unknown);
        auto rolledBack = ReadAirshipOutcomeFenced(core.id, &unknown.transaction);
        CHECK(rolledBack.resultCode == AirshipSaveResult::NotSaved);
        REQUIRE(rolledBack.character);
        CHECK(Gil(*rolledBack.character) == 2500);
        CHECK_FALSE(rolledBack.booking);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship all eighteen stale class snapshots fail strict native booking", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto             core        = *loaded.character;
    const auto       transaction = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
    const std::array members{ &CharacterClassLevels::pug, &CharacterClassLevels::gla, &CharacterClassLevels::mrd, &CharacterClassLevels::arc, &CharacterClassLevels::lnc, &CharacterClassLevels::thm, &CharacterClassLevels::cnj, &CharacterClassLevels::crp, &CharacterClassLevels::bsm, &CharacterClassLevels::arm, &CharacterClassLevels::gsm, &CharacterClassLevels::ltw, &CharacterClassLevels::wvr, &CharacterClassLevels::alc, &CharacterClassLevels::cul, &CharacterClassLevels::min, &CharacterClassLevels::btn, &CharacterClassLevels::fsh };
    for (const auto member : members)
    {
        auto stale = core;
        ++(stale.classLevels.*member);
        auto rejected = SaveAirshipInventoryOperation(core.id, transaction, catalog.get(), &stale, false);
        CHECK(rejected.resultCode == AirshipSaveResult::NotSaved);
        CHECK(rejected.error == AirshipBookingError::StaleQuote);
    }
    CHECK(Gil(*LoadCharacterCore(core.id).character) == 2500);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship exact ticket refund stays owed in a full bag and reserves new raw instance", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route       = TicketRoute(*catalog);
    auto        controlSeed = AirshipSeed(*catalog);
    controlSeed.name        = "AirshipControl";
    FindCharacterItemPackage(controlSeed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, CharacterItemModifiers{}, CharacterItemDealing{ 8, 9, 10, 11, 12, 13, 14 } });
    AirshipDatabaseCharacter control(std::move(controlSeed));
    auto                     controlLoad = LoadCharacterCore(control.Id());
    REQUIRE(controlLoad.Succeeded());
    auto controlCore    = *controlLoad.character;
    auto controlBooking = SaveAirshipInventoryOperation(control.Id(), BookTransaction(*catalog, controlCore, route, true), catalog.get(), &controlCore, false);
    control.Track(controlBooking);
    REQUIRE(controlBooking.Succeeded());
    const auto controlJson = EncodeAirshipPaymentParts(controlBooking.booking->paymentParts);
    const auto controlId   = controlBooking.booking->paymentParts.front().originalItem.serverItemId;
    auto       seed        = AirshipSeed(*catalog);
    FindCharacterItemPackage(seed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, CharacterItemModifiers{}, CharacterItemDealing{ 1, 2, 3, 4, 5, 6, 7 } });
    AirshipDatabaseCharacter fixture(std::move(seed));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core = *loaded.character;
    auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, route, true), catalog.get(), &core, false);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
    fixture.Track(due);
    REQUIRE(due.Succeeded());
    const auto old = paid.booking->paymentParts.front().originalItem.serverItemId;
    // The original retained instance is no longer an exact raw reattachment.
    REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quality=2 WHERE id=?", old));
    auto refreshed = LoadCharacterCore(core.id);
    REQUIRE(refreshed.Succeeded());
    core                = *refreshed.character;
    const auto capacity = GetCharacterItemPackageCapacity(0);
    REQUIRE(capacity);
    std::vector<std::uint64_t> filler;
    for (std::uint16_t slot = 0; slot < *capacity; ++slot)
    {
        InventoryOperation add;
        add.kind      = InventoryOperationKind::AddItem;
        add.packageId = 0;
        add.itemId    = 3920016;
        add.quantity  = 1;
        add.quality   = 1;
        add.maxStack  = 1;
        auto plan     = ApplyInventoryOperations(core, core.id, std::span{ &add, std::size_t{ 1 } });
        REQUIRE(plan.Succeeded());
        fixture.Track(core);
        REQUIRE(bahamut::test::SaveItemChanges(core.id, plan.stateChanges).Succeeded());
        filler.push_back(FindCharacterItemPackage(core, 0)->items.back().serverItemId);
    }
    fixture.Track(core);
    auto refused = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
    fixture.Track(refused);
    CHECK(refused.resultCode == AirshipSaveResult::NotSaved);
    CHECK(refused.error == AirshipBookingError::RefundFull);
    auto stillDue = ReadAirshipOutcomeFenced(core.id);
    REQUIRE(stillDue.Succeeded());
    CHECK(stillDue.booking->state == AirshipFinancialState::RefundDue);
    ItemChange remove;
    remove.kind             = ItemChangeKind::RemoveItem;
    remove.packageId        = 0;
    remove.item             = FindCharacterItemPackage(core, 0)->items.back();
    remove.expectedQuantity = 1;
    REQUIRE(bahamut::test::SaveItemChange(core.id, remove).Succeeded());
    FindCharacterItemPackage(core, 0)->items.pop_back();
    const auto                floor = core.nextGeneratedServerItemIdFloor;
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
        auto unknown        = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
        fixture.Track(unknown);
        REQUIRE(unknown.resultCode == AirshipSaveResult::Unknown);
        CHECK(core.nextGeneratedServerItemIdFloor >= floor);
        CHECK(core.nextGeneratedServerItemIdFloor == unknown.reservedItemIdFloor);
        REQUIRE(unknown.transaction.immutableRequest);
        CHECK(unknown.transaction.immutableRequest->refundParts.front().serverItemId != old);
        backend.readUnavailable = true;
        CHECK(ReadAirshipOutcomeFenced(core.id, &unknown.transaction).resultCode == AirshipSaveResult::Unknown);
        backend.readUnavailable = false;
        auto recovered          = ReadAirshipOutcomeFenced(core.id, &unknown.transaction);
        fixture.Track(recovered);
        REQUIRE(recovered.Succeeded());
        CHECK(recovered.booking->state == AirshipFinancialState::Refunded);
        const auto newId = recovered.booking->refundParts.front().serverItemId;
        auto       row   = bahamut::db::PreparedStmt("SELECT modifiers.item_instance_id AS modifiers,dealing.dealing_value FROM item_instances item LEFT JOIN item_instance_modifiers modifiers ON modifiers.item_instance_id=item.id LEFT JOIN item_instance_dealing dealing ON dealing.item_instance_id=item.id WHERE item.id=?", newId);
        REQUIRE(row);
        REQUIRE(row->Next());
        CHECK_FALSE(row->IsNull("modifiers"));
        CHECK(row->Get<std::uint8_t>("dealing_value") == 1);
        CHECK(EncodeAirshipPaymentParts(recovered.booking->paymentParts) == EncodeAirshipPaymentParts(paid.booking->paymentParts));
        // Consume the native refund before cleanup; the chat bridge cannot
        // discover this now-unlinked instance or its metadata.
        const auto* restored = FindCharacterItemPackage(*recovered.character, 0);
        const auto  found    = std::find_if(restored->items.begin(), restored->items.end(), [&](const auto& item)
                                            {
                                            return item.serverItemId == newId;
                                            });
        REQUIRE(found != restored->items.end());
        ItemChange consume;
        consume.kind             = ItemChangeKind::RemoveItem;
        consume.packageId        = 0;
        consume.item             = *found;
        consume.expectedQuantity = 1;
        REQUIRE(bahamut::test::SaveItemChange(core.id, consume).Succeeded());
    }
    REQUIRE(fixture.Cleanup());
    auto preserved = ReadAirshipOutcomeFenced(control.Id());
    REQUIRE(preserved.Succeeded());
    REQUIRE(preserved.booking);
    CHECK(preserved.booking->bookingId == controlBooking.booking->bookingId);
    CHECK(EncodeAirshipPaymentParts(preserved.booking->paymentParts) == controlJson);
    CHECK(Gil(*preserved.character) == 2500);
    auto metadata = bahamut::db::PreparedStmt("SELECT item.quantity,item.quality,modifiers.durability,dealing.dealing_value,dealing.dealing_attached1,dealing.dealing_tag FROM item_instances item LEFT JOIN item_instance_modifiers modifiers ON modifiers.item_instance_id=item.id LEFT JOIN item_instance_dealing dealing ON dealing.item_instance_id=item.id WHERE item.id=?", controlId);
    REQUIRE(metadata);
    REQUIRE(metadata->Next());
    CHECK(metadata->Get<std::uint32_t>("quantity") == 1);
    CHECK(metadata->Get<std::uint8_t>("quality") == 1);
    CHECK_FALSE(metadata->IsNull("durability"));
    CHECK(metadata->Get<std::uint32_t>("durability") == 0);
    CHECK(metadata->Get<std::uint8_t>("dealing_value") == 8);
    CHECK(metadata->Get<std::uint32_t>("dealing_attached1") == 10);
    CHECK(metadata->Get<std::uint8_t>("dealing_tag") == 13);
    REQUIRE(control.Cleanup());
}

namespace
{

constexpr std::size_t kAirshipRecordItemIdOffset = 0x0CU;
constexpr std::size_t kAirshipRecordTagsOffset   = 0x20U;

// First inventory list record for itemId in the given packets, or nullopt.
std::optional<std::vector<std::uint8_t>> AirshipInventoryRecord(const std::vector<bahamut::protocol::SubPacket>& packets, std::uint32_t itemId)
{
    using bahamut::protocol::MapServerOpcode;
    constexpr std::size_t kSize = bahamut::protocol::map::kInventoryItemRecordSize;
    for (const auto& packet : packets)
    {
        const auto opcode = packet.GameOpcode();
        if (!opcode.has_value() ||
            (*opcode != static_cast<std::uint16_t>(MapServerOpcode::InventoryListX01) &&
             *opcode != static_cast<std::uint16_t>(MapServerOpcode::InventoryListX08) &&
             *opcode != static_cast<std::uint16_t>(MapServerOpcode::InventoryListX16) &&
             *opcode != static_cast<std::uint16_t>(MapServerOpcode::InventoryListX32) &&
             *opcode != static_cast<std::uint16_t>(MapServerOpcode::InventoryListX64)))
        {
            continue;
        }
        for (std::size_t offset = 0; offset + kSize <= packet.payload.size(); offset += kSize)
        {
            const std::size_t   at   = offset + kAirshipRecordItemIdOffset;
            const std::uint32_t read = static_cast<std::uint32_t>(packet.payload[at]) |
                                       (static_cast<std::uint32_t>(packet.payload[at + 1U]) << 8U) |
                                       (static_cast<std::uint32_t>(packet.payload[at + 2U]) << 16U) |
                                       (static_cast<std::uint32_t>(packet.payload[at + 3U]) << 24U);
            if (read == itemId)
            {
                return std::vector<std::uint8_t>(packet.payload.begin() + static_cast<std::ptrdiff_t>(offset), packet.payload.begin() + static_cast<std::ptrdiff_t>(offset + kSize));
            }
        }
    }
    return std::nullopt;
}

// The packets a rerequest or login would send for the Normal package.
std::vector<bahamut::protocol::SubPacket> AirshipNormalPackagePackets(std::uint32_t characterId, const CharacterCore& core)
{
    const auto* package = FindCharacterItemPackage(core, 0);
    REQUIRE(package);
    auto plan = BuildFullItemPackagePlan(characterId, *package);
    REQUIRE(plan.Succeeded());
    std::vector<bahamut::protocol::SubPacket> packets;
    for (auto& entry : plan.entries)
    {
        if (entry.HasPacket())
        {
            packets.push_back(std::move(*entry.packet));
        }
    }
    return packets;
}

} // namespace

TEST_CASE("Airship refunded Exclusive pass keeps tag 3 in the refund packet and rerequest and reload", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route = TicketRoute(*catalog);
    const auto  pass  = *route.ticketItemId;
    // The authored passes are the Exclusive Airship Passes.
    REQUIRE((pass == 11000208U || pass == 11000209U));
    // The second pass changes the stored quality so the refund cannot reattach
    // the retained raw instance and must add a new one.
    for (const bool reinstance : { false, true })
    {
        auto seed = AirshipSeed(*catalog);
        FindCharacterItemPackage(seed, 0)->items.push_back({ 0, pass, 1, 1, std::nullopt, std::nullopt });
        AirshipDatabaseCharacter fixture(std::move(seed));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core   = *loaded.character;
        auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, route, true), catalog.get(), &core, false);
        fixture.Track(booked);
        REQUIRE(booked.Succeeded());
        auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*booked.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
        fixture.Track(due);
        REQUIRE(due.Succeeded());
        if (reinstance)
        {
            const auto old = booked.booking->paymentParts.front().originalItem.serverItemId;
            REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quality=2 WHERE id=?", old));
            auto refreshed = LoadCharacterCore(core.id);
            REQUIRE(refreshed.Succeeded());
            core = *refreshed.character;
            fixture.Track(core);
        }
        auto refunded = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
        fixture.Track(refunded);
        REQUIRE(refunded.Succeeded());
        REQUIRE(refunded.character);

        const auto sent = AirshipInventoryRecord(refunded.clientSends, pass);
        REQUIRE(sent.has_value());
        CHECK((*sent)[kAirshipRecordTagsOffset] == bahamut::protocol::map::kInventoryItemTagNone);
        CHECK((*sent)[kAirshipRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

        const auto rerequested = AirshipInventoryRecord(AirshipNormalPackagePackets(core.id, *refunded.character), pass);
        REQUIRE(rerequested.has_value());
        CHECK((*rerequested)[kAirshipRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

        const auto reloadedCore = LoadCharacterCore(core.id);
        REQUIRE(reloadedCore.Succeeded());
        const auto reloaded = AirshipInventoryRecord(AirshipNormalPackagePackets(core.id, *reloadedCore.character), pass);
        REQUIRE(reloaded.has_value());
        CHECK((*reloaded)[kAirshipRecordTagsOffset + 1U] == bahamut::protocol::map::kInventoryItemTagExclusive);

        if (reinstance)
        {
            const auto  newId    = refunded.booking->refundParts.front().serverItemId;
            const auto* restored = FindCharacterItemPackage(*refunded.character, 0);
            const auto  found    = std::find_if(restored->items.begin(), restored->items.end(), [&](const auto& item)
                                                {
                                                return item.serverItemId == newId;
                                                });
            REQUIRE(found != restored->items.end());
            ItemChange consume;
            consume.kind             = ItemChangeKind::RemoveItem;
            consume.packageId        = 0;
            consume.item             = *found;
            consume.expectedQuantity = 1;
            REQUIRE(bahamut::test::SaveItemChange(core.id, consume).Succeeded());
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship owned ticket precedence and split gil debit are strict native authority", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route = TicketRoute(*catalog);
    auto        seed  = AirshipSeed(*catalog);
    FindCharacterItemPackage(seed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, std::nullopt, std::nullopt });
    AirshipDatabaseCharacter ticketOwner(std::move(seed));
    auto                     loaded = LoadCharacterCore(ticketOwner.Id());
    REQUIRE(loaded.Succeeded());
    auto core      = *loaded.character;
    auto incorrect = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, route, false), catalog.get(), &core, false);
    CHECK(incorrect.error == AirshipBookingError::StaleQuote);
    CHECK(Gil(*LoadCharacterCore(core.id).character) == 2500);
    auto correct = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, route, true), catalog.get(), &core, false);
    ticketOwner.Track(correct);
    REQUIRE(correct.Succeeded());
    CHECK(Gil(*correct.character) == 2500);
    REQUIRE(ticketOwner.Cleanup());
    seed = AirshipSeed(*catalog, 1000);
    FindCharacterItemPackage(seed, 99)->items.push_back({ 0, 1000001, 1500, 1, std::nullopt, std::nullopt });
    AirshipDatabaseCharacter split(std::move(seed));
    loaded = LoadCharacterCore(split.Id());
    REQUIRE(loaded.Succeeded());
    core      = *loaded.character;
    auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    split.Track(paid);
    REQUIRE(paid.Succeeded());
    CHECK(paid.booking->paymentParts.size() == 2);
    CHECK(Gil(*paid.character) == 0);
    auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
    split.Track(due);
    REQUIRE(due.Succeeded());
    auto refund = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
    split.Track(refund);
    REQUIRE(refund.Succeeded());
    CHECK(Gil(*refund.character) == 2500);
    CHECK(refund.booking->refundParts.size() == 2);
    REQUIRE(split.Cleanup());
}

TEST_CASE("Airship real owned callback scopes and recorded packet batch refuse quarantine before preparation", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipCallbackRuntime    callbacks(catalog);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, callbacks);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        auto quote = MakeAirshipQuote(*catalog, *session->character, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        backend.commitFaultAfter = 1;
        backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
        auto paid                = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.resultCode == AirshipSaveResult::Unknown);
        for (const std::string mode : { "craft", "beginLandGatheringSession", "advanceLandGatheringSession", "beginFishingSession", "advanceFishingSession", "recorded" })
        {
            // Existing event state fixture: these packets exercise the native
            // dispatcher and installed callback scopes, not scene completion.
            session->currentEventOwner = kStaticActorIdBase | 22001U;
            session->currentEventType  = 2;
            session->currentEventName  = "craftTime";
            callbacks.mode             = mode;
            callbacks.refusal.clear();
            callbacks.invoked = false;
            const auto writes = backend.operationCalls.load();
            auto       packet = BuildEventUpdatePacket(fixture.Id(), fixture.Id(), 0, 0, 0, 2, { 0x0F });
            REQUIRE(packet);
            auto result = ProcessClientPacket(runtime, *packet);
            CHECK(callbacks.invoked);
            CHECK(backend.operationCalls.load() == writes);
            if (mode == "recorded")
            {
                CHECK_FALSE(result.Succeeded());
            }
            else
            {
                CHECK(callbacks.refusal == "persistenceFailed");
            }
            CHECK(Gil(*session->character) == 2500);
            CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::OutcomeUnknown);
        }
        auto vars = bahamut::db::PreparedStmt("SELECT name FROM chara_vars WHERE character_id=? AND name=?", fixture.Id(), std::string("AirshipRejectedBatch"));
        REQUIRE(vars);
        CHECK_FALSE(vars->Next());
        auto recovered = runtime.Movement().EnsureAirshipRecovered(fixture.Id());
        fixture.Track(recovered);
        REQUIRE(recovered.Succeeded());
        CHECK(Gil(*session->character) == 0);
        const std::array<std::uint16_t, 1> slots{ 0 };
        const auto                         writes = backend.operationCalls.load();
        CHECK_FALSE(runtime.Inventory().EquipmentSet(fixture.Id(), fixture.Id(), slots, slots, 0).Succeeded());
        CHECK(backend.operationCalls.load() == writes);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship partial gil refund preserves absent versus zero raw rows and exact uint64 identity", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const bool present : { false, true })
    {
        auto seed = AirshipSeed(*catalog, 5000);
        if (present)
        {
            auto& item     = FindCharacterItemPackage(seed, 99)->items.front();
            item.modifiers = CharacterItemModifiers{};
            item.dealing   = CharacterItemDealing{};
        }
        AirshipDatabaseCharacter fixture(std::move(seed));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core = *loaded.character;
        auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        REQUIRE(paid.booking->paymentParts.size() == 1);
        const auto& raw = paid.booking->paymentParts.front();
        CHECK(raw.originalItem.serverItemId > 9007199254740992ULL);
        CHECK(raw.originalItem.quantity == 5000);
        CHECK(raw.chargedQuantity == 2500);
        CHECK(raw.originalItem.modifiers.has_value() == present);
        CHECK(raw.originalItem.dealing.has_value() == present);
        CHECK(Gil(*paid.character) == 2500);
        auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
        fixture.Track(due);
        REQUIRE(due.Succeeded());
        auto refund = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
        fixture.Track(refund);
        REQUIRE(refund.Succeeded());
        CHECK(Gil(*refund.character) == 5000);
        CHECK(refund.booking->refundParts.front().serverItemId == raw.originalItem.serverItemId);
        auto rows = bahamut::db::PreparedStmt("SELECT item.quantity,modifiers.item_instance_id AS modifiers,dealing.item_instance_id AS dealing FROM item_instances item LEFT JOIN item_instance_modifiers modifiers ON modifiers.item_instance_id=item.id LEFT JOIN item_instance_dealing dealing ON dealing.item_instance_id=item.id WHERE item.id=?", raw.originalItem.serverItemId);
        REQUIRE(rows);
        REQUIRE(rows->Next());
        CHECK(rows->Get<std::uint32_t>("quantity") == 5000);
        CHECK(rows->IsNull("modifiers") == !present);
        CHECK(rows->IsNull("dealing") == !present);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship full uint32 currency rows leave an exact refund owed without clamping", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    auto       seed     = AirshipSeed(*catalog, 0);
    const auto capacity = GetCharacterItemPackageCapacity(99);
    REQUIRE(capacity);
    for (std::uint16_t slot = 0; slot < *capacity; ++slot)
    {
        FindCharacterItemPackage(seed, 99)->items.push_back({ 0, 1000001, 4294967295U, 1, std::nullopt, std::nullopt });
    }
    AirshipDatabaseCharacter fixture(std::move(seed));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core = *loaded.character;
    auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    ItemChange income;
    income.kind             = ItemChangeKind::UpdateItemQuantity;
    income.packageId        = 99;
    income.item             = FindCharacterItemPackage(*paid.character, 99)->items.front();
    income.expectedQuantity = income.item.quantity;
    income.item.quantity    = 4294967295U;
    REQUIRE(bahamut::test::SaveItemChange(core.id, income).Succeeded());
    auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
    fixture.Track(due);
    REQUIRE(due.Succeeded());
    auto refused = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
    fixture.Track(refused);
    CHECK(refused.error == AirshipBookingError::RefundFull);
    CHECK(refused.resultCode == AirshipSaveResult::NotSaved);
    auto unchanged = ReadAirshipOutcomeFenced(core.id);
    REQUIRE(unchanged.Succeeded());
    CHECK(unchanged.booking->state == AirshipFinancialState::RefundDue);
    CHECK(Gil(*unchanged.character) == std::uint64_t(*capacity) * 4294967295ULL);
    auto*      currency = FindCharacterItemPackage(*unchanged.character, 99);
    ItemChange remove;
    remove.kind             = ItemChangeKind::RemoveItem;
    remove.packageId        = 99;
    remove.item             = currency->items.back();
    remove.expectedQuantity = 4294967295U;
    REQUIRE(bahamut::test::SaveItemChange(core.id, remove).Succeeded());
    const auto before = std::uint64_t(*capacity - 1) * 4294967295ULL;
    auto       refund = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
    fixture.Track(refund);
    REQUIRE(refund.Succeeded());
    CHECK(Gil(*refund.character) == before + 2500);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship refund instance dealing and outcome failures roll back whole exact restoration", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route = TicketRoute(*catalog);
    auto        seed  = AirshipSeed(*catalog);
    FindCharacterItemPackage(seed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, CharacterItemModifiers{}, CharacterItemDealing{ 1, 2, 3, 4, 5, 6, 7 } });
    AirshipDatabaseCharacter fixture(std::move(seed));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core = *loaded.character;
    auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, route, true), catalog.get(), &core, false);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
    fixture.Track(due);
    REQUIRE(due.Succeeded());
    REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quality=2 WHERE id=?", paid.booking->paymentParts.front().originalItem.serverItemId));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        floor = core.nextGeneratedServerItemIdFloor;
        for (const int failure : { 0, 1, 2 })
        {
            backend.failInstanceInsert = failure == 0;
            backend.failDealingInsert  = failure == 1;
            backend.failBookingWrite   = failure == 2;
            auto failed                = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
            fixture.Track(failed);
            CHECK(failed.resultCode == AirshipSaveResult::NotSaved);
            CHECK_FALSE(failed.Succeeded());
            CHECK(failed.clientSends.empty());
            CHECK(core.nextGeneratedServerItemIdFloor > floor);
            floor     = core.nextGeneratedServerItemIdFloor;
            auto read = ReadAirshipOutcomeFenced(core.id, &failed.transaction);
            REQUIRE(read.character);
            CHECK(read.resultCode == AirshipSaveResult::NotSaved);
            CHECK(read.booking->state == AirshipFinancialState::RefundDue);
            CHECK(FindCharacterItemPackage(*read.character, 0)->items.empty());
            REQUIRE(failed.transaction.immutableRequest);
            const auto id      = failed.transaction.immutableRequest->refundParts.front().serverItemId;
            auto       residue = bahamut::db::PreparedStmt("SELECT (SELECT COUNT(*) FROM item_instances WHERE id=?) AS instances,(SELECT COUNT(*) FROM item_instance_dealing WHERE item_instance_id=?) AS dealing", id, id);
            REQUIRE(residue);
            REQUIRE(residue->Next());
            CHECK(residue->Get<std::uint32_t>("instances") == 0);
            CHECK(residue->Get<std::uint32_t>("dealing") == 0);
        }
        auto refund = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
        fixture.Track(refund);
        REQUIRE(refund.Succeeded());
        CHECK(refund.reservedItemIdFloor > floor);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship stored arrived fixture excludes stale refund and live completion commands remain held", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core = *loaded.character;
    auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    auto held = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::PrepareTransfer), nullptr, &core, false);
    CHECK(held.error == AirshipBookingError::InvalidRequest);
    CHECK(held.resultCode == AirshipSaveResult::NotSaved);
    // A persisted terminal-state fixture proves exclusion only. It supplies
    // no evidence of client scenes, handoff, transfer or journey completion.
    const auto terminal = NewAirshipOperationId();
    auto       row      = bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET state=5,last_operation_kind=5,last_operation_id=?,version=version+1 WHERE character_id=? AND booking_id=? AND version=? AND state=1", terminal.ToString(), core.id, paid.booking->bookingId.ToString(), paid.booking->version);
    REQUIRE(row);
    REQUIRE(row->RowsAffected() == 1);
    auto late = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
    CHECK(late.resultCode == AirshipSaveResult::Conflict);
    CHECK(late.error == AirshipBookingError::StaleBooking);
    auto read = ReadAirshipOutcomeFenced(core.id);
    REQUIRE(read.Succeeded());
    CHECK(read.booking->state == AirshipFinancialState::Arrived);
    CHECK(Gil(*read.character) == 0);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship saved callback cannot publish into a replacement registration", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        const auto generation = session->registrationGeneration;
        auto       quote      = MakeAirshipQuote(*catalog, *session->character, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        bool replacementSucceeded = false;
        backend.afterCommitAfter  = 1;
        backend.afterCommit       = [&]
        {
            replacementSucceeded = runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded();
        };
        auto saved = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(saved);
        REQUIRE(replacementSucceeded);
        CHECK(saved.resultCode == AirshipSaveResult::Saved);
        CHECK_FALSE(saved.Succeeded());
        CHECK(saved.error == AirshipBookingError::ResyncRequired);
        CHECK(saved.clientSends.empty());
        CHECK_FALSE(saved.character);
        const auto* replacement = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(replacement);
        CHECK(replacement->registrationGeneration != generation);
        CHECK(Gil(*replacement->character) == 0);
        REQUIRE(replacement->airshipBooking);
        CHECK(replacement->airshipBooking->bookingId == saved.booking->bookingId);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship recovered sends obey the final registration for every financial method", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const auto kind : { AirshipOperationKind::Book, AirshipOperationKind::MarkRefundDue, AirshipOperationKind::Refund })
    {
        for (const bool replace : { false, true })
        {
            AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
            AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
            {
                bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
                auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
                SeededMapRuntime                            runtime(zones, authored.luaRuntime);
                REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
                auto* session = runtime.Sessions().GetSession(fixture.Id());
                REQUIRE(session);
                const auto  generation = session->registrationGeneration;
                const auto& route      = GilOnlyRoute(*catalog);
                auto        quote      = MakeAirshipQuote(*catalog, *session->character, route.attendantActorClassId, route.destinationChoice, false, false);
                REQUIRE(quote.Succeeded());
                AirshipRepositoryResult pending;
                if (kind == AirshipOperationKind::MarkRefundDue)
                {
                    backend.commitFaultAfter = 1;
                    backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
                    pending                  = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
                }
                else
                {
                    auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
                    fixture.Track(paid);
                    REQUIRE(paid.Succeeded());
                    if (kind == AirshipOperationKind::Refund)
                    {
                        backend.commitFaultAfter = 1;
                        backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
                        pending                  = runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), paid.booking->bookingId, paid.booking->version, 136000);
                    }
                    else
                    {
                        auto due = runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), paid.booking->bookingId, paid.booking->version, 136000);
                        fixture.Track(due);
                        REQUIRE(due.Succeeded());
                        backend.commitFaultAfter = 1;
                        backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
                        pending                  = runtime.Movement().TryRefundAirship(fixture.Id(), 136001);
                    }
                }
                fixture.Track(pending);
                REQUIRE(pending.resultCode == AirshipSaveResult::Unknown);
                REQUIRE(pending.transaction.immutableRequest);
                REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::OutcomeUnknown);
                bool replacementSucceeded = false;
                if (replace)
                {
                    // Skip reload COMMIT. Replace only after the following
                    // financial operation actually saves.
                    backend.afterCommitAfter = 1;
                    backend.afterCommit      = [&]
                    {
                        replacementSucceeded = runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded();
                    };
                }
                else
                {
                    backend.failBookingWrite = true;
                }
                const auto& observed = *pending.transaction.immutableRequest;
                auto        result   = kind == AirshipOperationKind::Book ? runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 136002) : kind == AirshipOperationKind::MarkRefundDue ? runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), observed.bookingId, observed.version, 136002)
                                                                                                                                                                                             : runtime.Movement().TryRefundAirship(fixture.Id(), 136002);
                fixture.Track(result);
                session = runtime.Sessions().GetSession(fixture.Id());
                REQUIRE(session);
                REQUIRE(session->character);
                fixture.Track(*session->character);
                if (replace)
                {
                    REQUIRE(replacementSucceeded);
                    CHECK(session->registrationGeneration != generation);
                    CHECK(result.resultCode == AirshipSaveResult::Saved);
                    CHECK(result.error == AirshipBookingError::ResyncRequired);
                    CHECK(result.clientSends.empty());
                    CHECK_FALSE(result.character);
                    REQUIRE(session->airshipBooking);
                    CHECK(session->airshipBooking->lastOperationId == result.transaction.operationId);
                    CHECK(Gil(*session->character) == (kind == AirshipOperationKind::Refund ? 2500U : 0U));
                }
                else
                {
                    CHECK(session->registrationGeneration == generation);
                    CHECK(result.resultCode == AirshipSaveResult::NotSaved);
                    CHECK(result.error == AirshipBookingError::RepositoryFailed);
                    // Normal refusal under this registration retains the
                    // preceding full inventory/equipment reload packets.
                    CHECK_FALSE(result.clientSends.empty());
                    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
                    auto saved = ReadAirshipOutcomeFenced(fixture.Id());
                    REQUIRE(saved.Succeeded());
                    CHECK(Gil(*session->character) == Gil(*saved.character));
                    CHECK(saved.booking->lastOperationId == observed.lastOperationId);
                }
            }
            REQUIRE(fixture.Cleanup());
        }
    }
}

TEST_CASE("Airship identical split refunds share the sole free currency slot atomically", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto capacity = GetCharacterItemPackageCapacity(99);
    REQUIRE(capacity);
    REQUIRE(*capacity == 320);
    for (const bool sameRaw : { false, true })
    {
        auto  seed     = AirshipSeed(*catalog, 1000);
        auto* currency = FindCharacterItemPackage(seed, 99);
        currency->items.push_back({ 0, 1000001, 1500, 1, std::nullopt, std::nullopt });
        if (!sameRaw)
        {
            currency->items.back().modifiers = CharacterItemModifiers{};
        }
        for (std::uint16_t slot = 2; slot < *capacity; ++slot)
        {
            currency->items.push_back({ 0, 1000001, 4294967295U, 1, std::nullopt, std::nullopt });
        }
        AirshipDatabaseCharacter fixture(std::move(seed));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core = *loaded.character;
        auto paid = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        REQUIRE(paid.booking->paymentParts.size() == 2);
        CHECK(paid.booking->paymentParts[0].chargedQuantity == 1000);
        CHECK(paid.booking->paymentParts[1].chargedQuantity == 1500);
        CHECK(FindCharacterItemPackage(*paid.character, 99)->items.size() == 318);
        // Use an actual authored currency/crystal row through normal native
        // add; no synthetic item or alternate route catalog is supplied.
        auto crystal = bahamut::db::PreparedStmt("SELECT item_id FROM item WHERE item_id>1000001 AND item_id<2000000 ORDER BY item_id LIMIT 1");
        REQUIRE(crystal);
        REQUIRE(crystal->Next());
        const auto       crystalId = crystal->Get<std::uint32_t>("item_id");
        auto             zones     = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        REQUIRE(runtime.Inventory().ItemPackageAddItem(fixture.Id(), fixture.Id(), 99, crystalId, 1, 1).Succeeded());
        fixture.Track(*session->character);
        REQUIRE(FindCharacterItemPackage(*session->character, 99)->items.size() == 319);
        core     = *session->character;
        auto due = SaveAirshipInventoryOperation(core.id, NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false);
        fixture.Track(due);
        REQUIRE(due.Succeeded());
        const auto before = 318ULL * 4294967295ULL;
        if (!sameRaw)
        {
            auto refused = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
            fixture.Track(refused);
            CHECK(refused.error == AirshipBookingError::RefundFull);
            CHECK(refused.resultCode == AirshipSaveResult::NotSaved);
            CHECK(refused.clientSends.empty());
            auto read = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(read.Succeeded());
            CHECK(read.booking->state == AirshipFinancialState::RefundDue);
            CHECK(Gil(*read.character) == before);
            CHECK(FindCharacterItemPackage(*read.character, 99)->items.size() == 319);
        }
        else
        {
            AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
            {
                bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
                backend.failBookingWrite = true;
                auto failed              = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
                fixture.Track(failed);
                CHECK(failed.resultCode == AirshipSaveResult::NotSaved);
                CHECK(failed.clientSends.empty());
                auto read = ReadAirshipOutcomeFenced(core.id);
                REQUIRE(read.Succeeded());
                CHECK(read.booking->state == AirshipFinancialState::RefundDue);
                CHECK(Gil(*read.character) == before);
                CHECK(FindCharacterItemPackage(*read.character, 99)->items.size() == 319);
                auto raw = bahamut::db::PreparedStmt("SELECT item.quantity,link.character_id AS owner,modifiers.item_instance_id AS modifiers,dealing.item_instance_id AS dealing FROM item_instances item LEFT JOIN chara_inventory link ON link.item_instance_id=item.id LEFT JOIN item_instance_modifiers modifiers ON modifiers.item_instance_id=item.id LEFT JOIN item_instance_dealing dealing ON dealing.item_instance_id=item.id WHERE item.id=?", paid.booking->paymentParts[0].originalItem.serverItemId);
                REQUIRE(raw);
                REQUIRE(raw->Next());
                CHECK(raw->Get<std::uint32_t>("quantity") == 1000);
                CHECK(raw->IsNull("owner"));
                CHECK(raw->IsNull("modifiers"));
                CHECK(raw->IsNull("dealing"));
                auto refund = SaveAirshipInventoryOperation(core.id, NextTransaction(*due.booking, AirshipOperationKind::Refund), nullptr, &core, false);
                fixture.Track(refund);
                REQUIRE(refund.Succeeded());
                REQUIRE(refund.booking->refundParts.size() == 2);
                const auto& first  = refund.booking->refundParts[0];
                const auto& second = refund.booking->refundParts[1];
                CHECK(first.serverItemId == paid.booking->paymentParts[0].originalItem.serverItemId);
                CHECK(second.serverItemId == first.serverItemId);
                CHECK(first.quantity == 1000);
                CHECK(second.quantity == 1500);
                CHECK(FindCharacterItemPackage(*refund.character, 99)->items.size() == 320);
                CHECK(Gil(*refund.character) == before + 2500);
                auto exact = ReadAirshipOutcomeFenced(core.id, &refund.transaction);
                REQUIRE(exact.Succeeded());
                CHECK(EncodeAirshipRefundParts(exact.booking->refundParts) == EncodeAirshipRefundParts(refund.booking->refundParts));
                auto repeat = SaveAirshipInventoryOperation(core.id, refund.transaction, nullptr, &core, false);
                fixture.Track(repeat);
                REQUIRE(repeat.Succeeded());
                CHECK(Gil(*repeat.character) == before + 2500);
                raw = bahamut::db::PreparedStmt("SELECT item.quantity,link.character_id AS owner,modifiers.item_instance_id AS modifiers,dealing.item_instance_id AS dealing FROM item_instances item LEFT JOIN chara_inventory link ON link.item_instance_id=item.id LEFT JOIN item_instance_modifiers modifiers ON modifiers.item_instance_id=item.id LEFT JOIN item_instance_dealing dealing ON dealing.item_instance_id=item.id WHERE item.id=?", first.serverItemId);
                REQUIRE(raw);
                REQUIRE(raw->Next());
                CHECK(raw->Get<std::uint32_t>("quantity") == 2500);
                CHECK(raw->Get<std::uint32_t>("owner") == core.id);
                CHECK(raw->IsNull("modifiers"));
                CHECK(raw->IsNull("dealing"));
            }
        }
        REQUIRE(fixture.Cleanup());
    }
}

namespace
{

AirshipTransaction TravelTransaction(const AirshipBooking& booking, AirshipOperationKind kind)
{
    AirshipTransaction transaction;
    transaction.operationId             = NewAirshipOperationId();
    transaction.kind                    = kind;
    transaction.expectedBookingId       = booking.bookingId;
    transaction.expectedVersion         = booking.version;
    transaction.expectedState           = booking.state;
    transaction.expectedLastOperationId = booking.lastOperationId;
    return transaction;
}

// A public boarding placement with private identity and a content return, so
// every snapshot column carries a value.
AirshipPlacement OriginPlacement(const AirshipBooking& booking)
{
    AirshipPlacement origin;
    origin.zoneId          = booking.originZoneId;
    origin.position        = { 101.125, -7.25, 33.5, 1.75 };
    origin.spawnType       = 2;
    origin.privateArea     = "PrivateAreaAirshipTest";
    origin.privateAreaType = 3;
    origin.contentReturn   = CharacterContentReturn{ booking.originZoneId, { -12.5, 4.0, 88.25, -0.5 } };
    return origin;
}

AirshipPlacement LandingPlacement(const AirshipBooking& booking)
{
    AirshipPlacement landing;
    landing.zoneId    = booking.quote.route.destinationZoneId;
    landing.position  = booking.quote.destinationExit;
    landing.spawnType = kAirshipLandingSpawnType;
    return landing;
}

double Stored(double value)
{
    return static_cast<double>(static_cast<float>(value));
}

void RequirePlaced(const CharacterCore& character, const AirshipPlacement& placement)
{
    INFO("character " << character.id << " zone " << character.currentZoneId);
    REQUIRE(character.currentZoneId == placement.zoneId);
    REQUIRE(character.destinationZoneId == 0);
    REQUIRE(character.destinationSpawnType == placement.spawnType);
    REQUIRE(character.position.x == Stored(placement.position.x));
    REQUIRE(character.position.y == Stored(placement.position.y));
    REQUIRE(character.position.z == Stored(placement.position.z));
    REQUIRE(character.position.rotation == Stored(placement.position.rotation));
    REQUIRE(character.currentPrivateArea == placement.privateArea);
    REQUIRE(character.currentPrivateAreaType == placement.privateAreaType);
    REQUIRE(character.contentReturn.has_value() == placement.contentReturn.has_value());
}

AirshipBooking RequireStoredBooking(std::uint32_t characterId)
{
    auto read = ReadAirshipOutcomeFenced(characterId);
    INFO("fenced read error " << int(read.error));
    REQUIRE(read.Succeeded());
    REQUIRE(read.booking);
    return *read.booking;
}

// Each wrong field alone must leave the row untouched as a Conflict.
template <typename Run>
void RequireStalePredecessorsRefused(std::uint32_t characterId, const AirshipTransaction& exact, Run run)
{
    const auto before = RequireStoredBooking(characterId);
    for (const int field : { 0, 1 })
    {
        auto stale = exact;
        if (field == 0)
        {
            ++stale.expectedVersion;
        }
        else
        {
            stale.expectedLastOperationId = NewAirshipOperationId();
        }
        const auto refused = run(stale);
        INFO("stale field " << field << " resultCode " << int(refused.resultCode) << " error " << int(refused.error));
        REQUIRE(refused.resultCode == AirshipSaveResult::Conflict);
        REQUIRE(refused.error == AirshipBookingError::StaleBooking);
        REQUIRE_FALSE(refused.booking);
        const auto after = RequireStoredBooking(characterId);
        REQUIRE(after.version == before.version);
        REQUIRE(after.lastOperationId == before.lastOperationId);
        REQUIRE(after.state == before.state);
    }
}

} // namespace

TEST_CASE("Airship origin snapshot reads back and gates only origin restoration", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core   = *loaded.character;
    auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(booked);
    REQUIRE(booked.Succeeded());
    REQUIRE(RequireStoredBooking(core.id).originStatus == AirshipOriginStatus::Absent);

    const auto origin = OriginPlacement(*booked.booking);
    for (const int field : { 0, 1, 2, 3, 4 })
    {
        auto bad = origin;
        if (field == 0)
        {
            ++bad.zoneId;
        }
        else if (field == 1)
        {
            bad.position.x = std::numeric_limits<double>::quiet_NaN();
        }
        else if (field == 2)
        {
            bad.privateArea.reset();
        }
        else if (field == 3)
        {
            bad.privateArea = "SimpleContentAirship";
        }
        else
        {
            bad.contentReturn->zoneId = 0;
        }
        const auto refused = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), bad, 136000);
        INFO("snapshot field " << field << " error " << int(refused.error));
        REQUIRE(refused.resultCode == AirshipSaveResult::NotSaved);
        REQUIRE(refused.error == AirshipBookingError::InvalidRequest);
        REQUIRE(RequireStoredBooking(core.id).state == AirshipFinancialState::Booked);
    }

    const auto prepare = TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer);
    auto       pending = PrepareAirshipTransfer(core.id, prepare, origin, 136000);
    fixture.Track(pending);
    REQUIRE(pending.Succeeded());
    auto witnessed = ReadAirshipOutcomeFenced(core.id, &pending.transaction);
    REQUIRE(witnessed.resultCode == AirshipSaveResult::Saved);
    REQUIRE(witnessed.booking);
    const auto& read = *witnessed.booking;
    REQUIRE(read.state == AirshipFinancialState::TransferPending);
    REQUIRE(read.originStatus == AirshipOriginStatus::Captured);
    REQUIRE(read.origin);
    REQUIRE(read.origin->zoneId == origin.zoneId);
    REQUIRE(read.origin->position.x == origin.position.x);
    REQUIRE(read.origin->position.y == origin.position.y);
    REQUIRE(read.origin->position.z == origin.position.z);
    REQUIRE(read.origin->position.rotation == origin.position.rotation);
    REQUIRE(read.origin->spawnType == origin.spawnType);
    REQUIRE(read.origin->privateArea == origin.privateArea);
    REQUIRE(read.origin->privateAreaType == origin.privateAreaType);
    REQUIRE(read.origin->contentReturn);
    REQUIRE(read.origin->contentReturn->zoneId == origin.contentReturn->zoneId);
    REQUIRE(read.origin->contentReturn->position.x == origin.contentReturn->position.x);
    REQUIRE(read.origin->contentReturn->position.rotation == origin.contentReturn->position.rotation);
    REQUIRE(EncodeAirshipPaymentParts(read.paymentParts) == EncodeAirshipPaymentParts(booked.booking->paymentParts));

    // Incomplete, unsupported and legacy layouts stay readable as financial rows.
    for (const auto* corruption : { "origin_return_x=NULL", "origin_snapshot_version=2", "origin_private_area_type=NULL" })
    {
        auto row = bahamut::db::PreparedStmt(std::string("UPDATE chara_airship_bookings SET ") + corruption + " WHERE character_id=?", core.id);
        REQUIRE(row);
        REQUIRE(row->RowsAffected() == 1);
        const auto malformed = RequireStoredBooking(core.id);
        INFO("corruption " << corruption);
        REQUIRE(malformed.originStatus == AirshipOriginStatus::Malformed);
        REQUIRE_FALSE(malformed.origin);
        // A claim advances the journey and keeps the unusable origin as stored.
        auto claim = ClaimAirshipTransfer(core.id, TravelTransaction(malformed, AirshipOperationKind::PrepareTransfer), 136001);
        fixture.Track(claim);
        INFO("claim error " << int(claim.error));
        REQUIRE(claim.Succeeded());
        const auto claimed = RequireStoredBooking(core.id);
        REQUIRE(claimed.version == malformed.version + 1);
        REQUIRE(claimed.originStatus == AirshipOriginStatus::Malformed);
        const auto abort = AbortAirshipTransfer(core.id, TravelTransaction(claimed, AirshipOperationKind::MarkRefundDue), nullptr, 136001);
        REQUIRE(abort.error == AirshipBookingError::InvalidSnapshot);
        REQUIRE(RequireStoredBooking(core.id).version == claimed.version);
        auto restore = bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_return_x=?,origin_snapshot_version=1,origin_private_area_type=? WHERE character_id=?", origin.contentReturn->position.x, origin.privateAreaType, core.id);
        REQUIRE(restore);
        REQUIRE(RequireStoredBooking(core.id).originStatus == AirshipOriginStatus::Captured);
    }
    auto legacy = bahamut::db::PreparedStmt(
        "UPDATE chara_airship_bookings SET origin_snapshot_version=NULL,origin_x=NULL,origin_y=NULL,origin_z=NULL,origin_rotation=NULL,"
        "origin_spawn_type=NULL,origin_private_area=NULL,origin_private_area_type=NULL,origin_return_zone_id=NULL,origin_return_x=NULL,"
        "origin_return_y=NULL,origin_return_z=NULL,origin_return_rotation=NULL WHERE character_id=?",
        core.id);
    REQUIRE(legacy);
    const auto legacyPending = RequireStoredBooking(core.id);
    REQUIRE(legacyPending.originStatus == AirshipOriginStatus::Absent);
    auto legacyClaim = ClaimAirshipTransfer(core.id, TravelTransaction(legacyPending, AirshipOperationKind::PrepareTransfer), 136002);
    fixture.Track(legacyClaim);
    REQUIRE(legacyClaim.Succeeded());
    const auto absent = RequireStoredBooking(core.id);
    REQUIRE(absent.version == legacyPending.version + 1);
    REQUIRE(absent.originStatus == AirshipOriginStatus::Absent);
    REQUIRE(AbortAirshipTransfer(core.id, TravelTransaction(absent, AirshipOperationKind::MarkRefundDue), nullptr, 136002).error == AirshipBookingError::InvalidSnapshot);

    // An independently authorized placement still aborts without an origin.
    AirshipPlacement authorized;
    authorized.zoneId   = origin.zoneId;
    authorized.position = { 5.5, 6.5, 7.5, 0.25 };
    auto aborted        = AbortAirshipTransfer(core.id, TravelTransaction(absent, AirshipOperationKind::MarkRefundDue), &authorized, 136002);
    fixture.Track(aborted);
    INFO("authorized abort error " << int(aborted.error));
    REQUIRE(aborted.Succeeded());
    REQUIRE(aborted.character);
    RequirePlaced(*aborted.character, authorized);
    const auto due = RequireStoredBooking(core.id);
    REQUIRE(due.state == AirshipFinancialState::RefundDue);
    REQUIRE(due.originStatus == AirshipOriginStatus::Absent);
    auto refunded = SaveAirshipInventoryOperation(core.id, NextTransaction(due, AirshipOperationKind::Refund), nullptr, &core, false);
    fixture.Track(refunded);
    REQUIRE(refunded.Succeeded());
    REQUIRE(Gil(*refunded.character) == 2500);

    // A malformed origin does not block an otherwise valid landing.
    core                      = *refunded.character;
    auto replace              = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
    replace.expectedBookingId = refunded.booking->bookingId;
    replace.expectedVersion   = refunded.booking->version;
    replace.expectedState     = AirshipFinancialState::Refunded;
    auto rebooked             = SaveAirshipInventoryOperation(core.id, replace, catalog.get(), &core, false);
    fixture.Track(rebooked);
    REQUIRE(rebooked.Succeeded());
    auto reprepared = PrepareAirshipTransfer(core.id, TravelTransaction(*rebooked.booking, AirshipOperationKind::PrepareTransfer), OriginPlacement(*rebooked.booking), 136003);
    fixture.Track(reprepared);
    REQUIRE(reprepared.Succeeded());
    auto corrupt = bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_snapshot_version=2 WHERE character_id=?", core.id);
    REQUIRE(corrupt);
    const auto malformedPending = RequireStoredBooking(core.id);
    REQUIRE(malformedPending.originStatus == AirshipOriginStatus::Malformed);
    const auto landing = LandingPlacement(malformedPending);
    auto       landed  = AcceptAirshipArrival(core.id, TravelTransaction(malformedPending, AirshipOperationKind::MarkArrived), landing, 136004);
    fixture.Track(landed);
    INFO("malformed-origin accept error " << int(landed.error));
    REQUIRE(landed.Succeeded());
    REQUIRE(landed.booking->state == AirshipFinancialState::Arrived);
    REQUIRE(landed.character);
    RequirePlaced(*landed.character, landing);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship travel transitions advance only the exact pending predecessor", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog, 5000));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core   = *loaded.character;
    auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(booked);
    REQUIRE(booked.Succeeded());
    const auto& b1 = *booked.booking;

    // Pending-only operations meet a Booked row with matching version and operation.
    for (const auto kind : { AirshipOperationKind::PrepareTransfer, AirshipOperationKind::MarkArrived, AirshipOperationKind::MarkRefundDue })
    {
        auto wrongState          = TravelTransaction(b1, kind);
        wrongState.expectedState = AirshipFinancialState::TransferPending;
        const auto landing       = LandingPlacement(b1);
        const auto refused       = kind == AirshipOperationKind::PrepareTransfer ? ClaimAirshipTransfer(core.id, wrongState, 136000)
                                   : kind == AirshipOperationKind::MarkArrived   ? AcceptAirshipArrival(core.id, wrongState, landing, 136000)
                                                                                 : AbortAirshipTransfer(core.id, wrongState, nullptr, 136000);
        INFO("wrong state kind " << int(kind));
        REQUIRE(refused.resultCode == AirshipSaveResult::Conflict);
    }

    const auto origin  = OriginPlacement(b1);
    const auto prepare = TravelTransaction(b1, AirshipOperationKind::PrepareTransfer);
    RequireStalePredecessorsRefused(core.id, prepare, [&](const AirshipTransaction& transaction)
                                    {
                                        return PrepareAirshipTransfer(core.id, transaction, origin, 136000);
                                    });
    auto pending = PrepareAirshipTransfer(core.id, prepare, origin, 136000);
    fixture.Track(pending);
    REQUIRE(pending.Succeeded());
    const auto b2 = *pending.booking;
    REQUIRE(b2.state == AirshipFinancialState::TransferPending);
    REQUIRE(b2.lastOperationKind == AirshipOperationKind::PrepareTransfer);
    REQUIRE(b2.lastOperationId == prepare.operationId);
    REQUIRE(b2.version == b1.version + 1);
    auto bookedAgain          = TravelTransaction(b2, AirshipOperationKind::PrepareTransfer);
    bookedAgain.expectedState = AirshipFinancialState::Booked;
    REQUIRE(PrepareAirshipTransfer(core.id, bookedAgain, origin, 136001).resultCode == AirshipSaveResult::Conflict);

    const auto claim = TravelTransaction(b2, AirshipOperationKind::PrepareTransfer);
    RequireStalePredecessorsRefused(core.id, claim, [&](const AirshipTransaction& transaction)
                                    {
                                        return ClaimAirshipTransfer(core.id, transaction, 136001);
                                    });
    std::optional<AirshipTransaction> retainedClaim;
    const auto                        rolledBack = ClaimAirshipTransfer(core.id, claim, 136001, [&](const AirshipTransaction& retained)
                                                                        {
                                                     retainedClaim = retained;
                                                     REQUIRE(retained.immutableRequest);
                                                     CHECK(retained.immutableRequest->version == b2.version + 1);
                                                     CHECK(retained.immutableRequest->lastOperationId == claim.operationId);
                                                     CHECK(retained.immutableRequest->state == AirshipFinancialState::TransferPending);
                                                     return false;
                                                                        });
    REQUIRE(retainedClaim);
    CHECK(rolledBack.resultCode == AirshipSaveResult::NotSaved);
    CHECK(ReadAirshipOutcomeFenced(core.id, &*retainedClaim).resultCode == AirshipSaveResult::NotSaved);
    CHECK(RequireStoredBooking(core.id).version == b2.version);
    auto claimed = ClaimAirshipTransfer(core.id, claim, 136001, [&](const AirshipTransaction& retained)
                                        {
                                            CHECK(retained.immutableRequest->lastOperationId == retainedClaim->immutableRequest->lastOperationId);
                                            CHECK(retained.immutableRequest->updatedUtcMillis == retainedClaim->immutableRequest->updatedUtcMillis);
                                            return true;
                                        });
    fixture.Track(claimed);
    REQUIRE(claimed.Succeeded());
    const auto b3 = RequireStoredBooking(core.id);
    REQUIRE(b3.version == b2.version + 1);
    REQUIRE(b3.lastOperationId == claim.operationId);
    REQUIRE(b3.state == AirshipFinancialState::TransferPending);
    REQUIRE(b3.originStatus == AirshipOriginStatus::Captured);
    REQUIRE(b3.origin->position.x == origin.position.x);
    REQUIRE(b3.bookedUtcMillis == b1.bookedUtcMillis);
    REQUIRE(b3.departureUtcMillis == b1.departureUtcMillis);
    REQUIRE(SameAirshipQuote(b3.quote, b1.quote));
    REQUIRE(EncodeAirshipPaymentParts(b3.paymentParts) == EncodeAirshipPaymentParts(b1.paymentParts));

    // The superseded pending identity can no longer land the journey.
    const auto landing = LandingPlacement(b3);
    REQUIRE(AcceptAirshipArrival(core.id, TravelTransaction(b2, AirshipOperationKind::MarkArrived), landing, 136002).resultCode == AirshipSaveResult::Conflict);
    auto offRoute = landing;
    offRoute.position.x += 1;
    REQUIRE(AcceptAirshipArrival(core.id, TravelTransaction(b3, AirshipOperationKind::MarkArrived), offRoute, 136002).error == AirshipBookingError::InvalidRequest);

    // A locked character already at the landing writes no changed position row.
    CharacterCore atLanding          = *LoadCharacterCore(core.id).character;
    atLanding.position               = landing.position;
    atLanding.currentZoneId          = landing.zoneId;
    atLanding.destinationZoneId      = 0;
    atLanding.destinationSpawnType   = landing.spawnType;
    atLanding.currentPrivateArea     = std::nullopt;
    atLanding.currentPrivateAreaType = 0;
    atLanding.contentReturn          = std::nullopt;
    REQUIRE(SavePlayerPosition(atLanding).Succeeded());
    const auto unchanged = SavePlayerPosition(atLanding);
    INFO("unchanged position rows " << unchanged.rowsAffected);
    REQUIRE(unchanged.Succeeded());
    REQUIRE(unchanged.rowsAffected == 0);

    const auto accept = TravelTransaction(b3, AirshipOperationKind::MarkArrived);
    RequireStalePredecessorsRefused(core.id, accept, [&](const AirshipTransaction& transaction)
                                    {
                                        return AcceptAirshipArrival(core.id, transaction, landing, 136002);
                                    });
    auto arrived = AcceptAirshipArrival(core.id, accept, landing, 136002);
    fixture.Track(arrived);
    INFO("accept error " << int(arrived.error));
    REQUIRE(arrived.Succeeded());
    REQUIRE(arrived.booking->state == AirshipFinancialState::Arrived);
    REQUIRE(arrived.booking->lastOperationKind == AirshipOperationKind::MarkArrived);
    REQUIRE(arrived.character);
    RequirePlaced(*arrived.character, landing);

    // Arrived excludes both the travel abort and the financial refund path.
    REQUIRE(AbortAirshipTransfer(core.id, TravelTransaction(b3, AirshipOperationKind::MarkRefundDue), nullptr, 136003).resultCode == AirshipSaveResult::Conflict);
    REQUIRE(SaveAirshipInventoryOperation(core.id, NextTransaction(*arrived.booking, AirshipOperationKind::MarkRefundDue), nullptr, &core, false).error == AirshipBookingError::StaleBooking);

    // A replacing Book clears the terminal row's origin; abort then restores a new one.
    core                      = *arrived.character;
    auto replace              = BookTransaction(*catalog, core, GilOnlyRoute(*catalog));
    replace.expectedBookingId = arrived.booking->bookingId;
    replace.expectedVersion   = arrived.booking->version;
    replace.expectedState     = AirshipFinancialState::Arrived;
    auto again                = SaveAirshipInventoryOperation(core.id, replace, catalog.get(), &core, false);
    fixture.Track(again);
    INFO("second book error " << int(again.error));
    REQUIRE(again.Succeeded());
    REQUIRE(RequireStoredBooking(core.id).originStatus == AirshipOriginStatus::Absent);
    const auto secondOrigin = OriginPlacement(*again.booking);
    auto       second       = PrepareAirshipTransfer(core.id, TravelTransaction(*again.booking, AirshipOperationKind::PrepareTransfer), secondOrigin, 136004);
    fixture.Track(second);
    REQUIRE(second.Succeeded());
    const auto abort = TravelTransaction(*second.booking, AirshipOperationKind::MarkRefundDue);
    RequireStalePredecessorsRefused(core.id, abort, [&](const AirshipTransaction& transaction)
                                    {
                                        return AbortAirshipTransfer(core.id, transaction, nullptr, 136005);
                                    });
    auto aborted = AbortAirshipTransfer(core.id, abort, nullptr, 136005);
    fixture.Track(aborted);
    REQUIRE(aborted.Succeeded());
    REQUIRE(aborted.booking->state == AirshipFinancialState::RefundDue);
    REQUIRE(aborted.booking->lastOperationKind == AirshipOperationKind::MarkRefundDue);
    REQUIRE(aborted.character);
    RequirePlaced(*aborted.character, secondOrigin);
    REQUIRE(aborted.character->contentReturn->zoneId == secondOrigin.contentReturn->zoneId);
    REQUIRE(AcceptAirshipArrival(core.id, TravelTransaction(*second.booking, AirshipOperationKind::MarkArrived), LandingPlacement(*second.booking), 136006).resultCode == AirshipSaveResult::Conflict);
    auto refunded = SaveAirshipInventoryOperation(core.id, NextTransaction(*aborted.booking, AirshipOperationKind::Refund), nullptr, &core, false);
    fixture.Track(refunded);
    REQUIRE(refunded.Succeeded());
    REQUIRE(Gil(*refunded.character) == 2500);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship coupled travel writes roll back together and fenced readback resolves save", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto core   = *loaded.character;
    auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(booked);
    REQUIRE(booked.Succeeded());
    auto pendingResult = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), OriginPlacement(*booked.booking), 136000);
    fixture.Track(pendingResult);
    REQUIRE(pendingResult.Succeeded());
    const auto pending = *pendingResult.booking;
    const auto landing = LandingPlacement(pending);
    const auto before  = core.position;

    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        const auto                                  requireUnchanged = [&](const char* fault)
        {
            auto read = ReadAirshipOutcomeFenced(core.id);
            INFO("fault " << fault);
            REQUIRE(read.Succeeded());
            REQUIRE(read.booking->version == pending.version);
            REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
            REQUIRE(read.character->position.x == before.x);
            REQUIRE(read.character->position.z == before.z);
            REQUIRE(read.character->currentZoneId == core.currentZoneId);
        };
        backend.failPositionWrite = true;
        auto positionFault        = AcceptAirshipArrival(core.id, TravelTransaction(pending, AirshipOperationKind::MarkArrived), landing, 136001);
        REQUIRE(positionFault.resultCode == AirshipSaveResult::NotSaved);
        REQUIRE(positionFault.error == AirshipBookingError::RepositoryFailed);
        requireUnchanged("accept position write");

        backend.failBookingWrite = true;
        auto bookingFault        = AcceptAirshipArrival(core.id, TravelTransaction(pending, AirshipOperationKind::MarkArrived), landing, 136001);
        REQUIRE(bookingFault.resultCode == AirshipSaveResult::NotSaved);
        requireUnchanged("accept booking write");

        backend.failBookingWrite = true;
        auto abortFault          = AbortAirshipTransfer(core.id, TravelTransaction(pending, AirshipOperationKind::MarkRefundDue), nullptr, 136001);
        REQUIRE(abortFault.resultCode == AirshipSaveResult::NotSaved);
        requireUnchanged("abort booking write");

        backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
        auto lost           = AcceptAirshipArrival(core.id, TravelTransaction(pending, AirshipOperationKind::MarkArrived), landing, 136001);
        fixture.Track(lost);
        REQUIRE(lost.resultCode == AirshipSaveResult::Unknown);
        REQUIRE(lost.transaction.immutableRequest);
        REQUIRE(lost.transaction.immutableRequest->state == AirshipFinancialState::Arrived);
        auto resolved = ReadAirshipOutcomeFenced(core.id, &lost.transaction);
        REQUIRE(resolved.resultCode == AirshipSaveResult::Saved);
        REQUIRE(resolved.booking->state == AirshipFinancialState::Arrived);
        REQUIRE(resolved.character);
        RequirePlaced(*resolved.character, landing);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship travel blocks financial application", "[map][airship][database]")
{
    enum class Scenario
    {
        PrepareRolledBack,
        PrepareSaved,
        AcceptSaved,
        AbortSaved,
        PendingRead,
        LivePending,
        AdmissionHeld,
        RetainedFence,
        DuringRead,
        DuringProjection
    };
    Scenario    scenario{};
    const char* description = "";
    SECTION("unknown Prepare with an unchanged Booked predecessor")
    {
        scenario    = Scenario::PrepareRolledBack;
        description = "Prepare lost its reply after rollback; Booked is still the predecessor";
    }
    SECTION("unknown Prepare with a saved Pending result")
    {
        scenario    = Scenario::PrepareSaved;
        description = "Prepare lost its reply after saving Pending";
    }
    SECTION("unknown acceptance with a saved Arrived result")
    {
        scenario    = Scenario::AcceptSaved;
        description = "acceptance lost its reply after saving Arrived and landing";
    }
    SECTION("unknown abort with a saved RefundDue result")
    {
        scenario    = Scenario::AbortSaved;
        description = "abort lost its reply after saving RefundDue and origin";
    }
    SECTION("financial read discovers Pending without travel authority")
    {
        scenario    = Scenario::PendingRead;
        description = "a snapshot read finds Pending without an authorized travel consumer";
    }
    SECTION("a retained character fence outlives its registration")
    {
        scenario    = Scenario::RetainedFence;
        description = "the character's fence belongs to an earlier registration";
    }
    SECTION("only the admission latch holds financial reload")
    {
        scenario    = Scenario::AdmissionHeld;
        description = "airshipPendingHeld alone blocks reload with a Booked live booking";
    }
    SECTION("only the live TransferPending booking holds financial reload")
    {
        scenario    = Scenario::LivePending;
        description = "a live TransferPending booking alone blocks reload before any transaction";
    }
    SECTION("travel is installed during financial readback")
    {
        scenario    = Scenario::DuringRead;
        description = "readback's COMMIT callback installs unknown travel";
    }
    SECTION("travel is installed during temporary stat projection")
    {
        scenario    = Scenario::DuringProjection;
        description = "the equipment projector installs unknown travel";
    }
    INFO(description);
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog, 5000));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front(), GilOnlyRoute(*catalog).destinationZoneId });
        AirshipCallbackRuntime                      lua(catalog);
        SeededMapRuntime                            runtime(zones, lua);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto booked = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(booked);
        REQUIRE(booked.Succeeded());
        const auto              origin    = OriginPlacement(*booked.booking);
        const auto              landing   = LandingPlacement(*booked.booking);
        const bool              preparing = scenario == Scenario::PrepareRolledBack || scenario == Scenario::PrepareSaved;
        AirshipRepositoryResult attempted;
        if (preparing)
        {
            backend.commitFault = scenario == Scenario::PrepareRolledBack
                                      ? AirshipDelegatingDatabase::CommitFault::LostRollbackAck
                                      : AirshipDelegatingDatabase::CommitFault::LostAck;
            attempted           = PrepareAirshipTransfer(fixture.Id(), TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), origin, 136000);
        }
        else if (scenario != Scenario::AdmissionHeld)
        {
            auto pending = PrepareAirshipTransfer(fixture.Id(), TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), origin, 136000);
            fixture.Track(pending);
            REQUIRE(pending.Succeeded());
            if (scenario == Scenario::AcceptSaved || scenario == Scenario::AbortSaved || scenario == Scenario::LivePending)
            {
                session->airshipBooking = pending.booking;
            }
            if (scenario != Scenario::PendingRead && scenario != Scenario::LivePending)
            {
                backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
                attempted           = scenario == Scenario::AbortSaved
                                          ? AbortAirshipTransfer(fixture.Id(), TravelTransaction(*pending.booking, AirshipOperationKind::MarkRefundDue), nullptr, 136001)
                                          : AcceptAirshipArrival(fixture.Id(), TravelTransaction(*pending.booking, AirshipOperationKind::MarkArrived), landing, 136001);
            }
        }
        if (scenario != Scenario::PendingRead && scenario != Scenario::AdmissionHeld && scenario != Scenario::LivePending)
        {
            fixture.Track(attempted);
            REQUIRE(attempted.resultCode == AirshipSaveResult::Unknown);
            REQUIRE(attempted.transaction.immutableRequest);
        }

        // The source can retain destination coordinates before a coupled landing or abort resolves.
        session->character->position                 = preparing ? origin.position : landing.position;
        session->character->destinationZoneId        = preparing ? 0 : landing.zoneId;
        session->character->destinationSpawnType     = preparing ? origin.spawnType : landing.spawnType;
        session->character->currentPrivateArea       = origin.privateArea;
        session->character->currentPrivateAreaType   = origin.privateAreaType;
        session->character->contentReturn            = origin.contentReturn;
        session->airshipInventoryStatus              = AirshipInventoryStatus::OutcomeUnknown;
        session->airshipPendingHeld                  = scenario == Scenario::AdmissionHeld;
        const auto before                            = *session;
        attempted.transaction.registrationGeneration = session->registrationGeneration;
        MapAirshipTravel travel;
        travel.transaction = attempted.transaction;
        travel.landing     = landing;
        if (!preparing && scenario != Scenario::PendingRead && scenario != Scenario::AdmissionHeld && scenario != Scenario::LivePending)
        {
            travel.context = { fixture.Id(), booked.booking->bookingId.words[0], booked.booking->bookingId.words[1], attempted.transaction.expectedVersion, attempted.transaction.expectedLastOperationId.words[0], attempted.transaction.expectedLastOperationId.words[1] };
        }
        bool       installedTravel = false;
        const auto installTravel   = [&]
        {
            session->airshipTravel = travel;
            installedTravel        = true;
        };
        if (scenario == Scenario::RetainedFence)
        {
            MapRuntimeAirshipTestAccess::Install(runtime, fixture.Id(), session->registrationGeneration - 1, travel.context);
        }
        else if (scenario == Scenario::DuringRead)
        {
            backend.afterCommit = installTravel;
        }
        else if (scenario == Scenario::DuringProjection)
        {
            lua.onEquipmentProjection = installTravel;
        }
        else if (scenario != Scenario::PendingRead && scenario != Scenario::AdmissionHeld && scenario != Scenario::LivePending)
        {
            installTravel();
        }
        if (scenario == Scenario::LivePending)
        {
            INFO("TransferPending is the only live travel hold");
            REQUIRE(session->airshipBooking);
            REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
            REQUIRE_FALSE(session->airshipTravel);
            REQUIRE_FALSE(session->pendingAirshipTransaction);
            REQUIRE_FALSE(session->airshipPendingHeld);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id()));
        }
        static_cast<void>(runtime.ProcessDrainPendingSends(fixture.Id()));
        // Fenced snapshots prune expired vars; only a confirmed zero-row delete is harmless.
        const auto writes       = backend.operationCalls.load() - backend.emptyExpiredVarDeletes.load();
        const auto transactions = backend.transactionStarts.load();
        const auto recovered    = runtime.Movement().EnsureAirshipRecovered(fixture.Id());
        session                 = runtime.Sessions().GetSession(fixture.Id());

        INFO("a financial snapshot cannot decide or expose a travel outcome");
        REQUIRE(recovered.resultCode == AirshipSaveResult::Unknown);
        REQUIRE(recovered.error == AirshipBookingError::ResyncRequired);
        REQUIRE_FALSE(recovered.character);
        REQUIRE_FALSE(recovered.booking);
        REQUIRE(recovered.clientSends.empty());
        const bool readsSnapshot = scenario == Scenario::PendingRead || scenario == Scenario::DuringRead || scenario == Scenario::DuringProjection;
        REQUIRE(backend.transactionStarts.load() == transactions + (readsSnapshot ? 1U : 0U));
        REQUIRE(backend.operationCalls.load() - backend.emptyExpiredVarDeletes.load() == writes);

        const auto samePlacement = [&]
        {
            return session && session->character &&
                   session->zoneId == before.zoneId &&
                   session->character->currentZoneId == before.character->currentZoneId &&
                   session->character->position.x == before.character->position.x &&
                   session->character->position.y == before.character->position.y &&
                   session->character->position.z == before.character->position.z &&
                   session->character->position.rotation == before.character->position.rotation &&
                   session->character->destinationZoneId == before.character->destinationZoneId &&
                   session->character->destinationSpawnType == before.character->destinationSpawnType &&
                   session->character->currentPrivateArea == before.character->currentPrivateArea &&
                   session->character->currentPrivateAreaType == before.character->currentPrivateAreaType &&
                   session->character->contentReturn &&
                   session->character->contentReturn->zoneId == origin.contentReturn->zoneId &&
                   session->character->contentReturn->position.x == origin.contentReturn->position.x &&
                   session->character->contentReturn->position.y == origin.contentReturn->position.y &&
                   session->character->contentReturn->position.z == origin.contentReturn->position.z &&
                   session->character->contentReturn->position.rotation == origin.contentReturn->position.rotation;
        };
        const auto sameBooking = [&]
        {
            return session && session->airshipBooking &&
                   session->airshipBooking->bookingId == before.airshipBooking->bookingId &&
                   session->airshipBooking->version == before.airshipBooking->version &&
                   session->airshipBooking->state == before.airshipBooking->state &&
                   session->airshipBooking->lastOperationId == before.airshipBooking->lastOperationId &&
                   SameAirshipQuote(session->airshipBooking->quote, before.airshipBooking->quote) &&
                   EncodeAirshipPaymentParts(session->airshipBooking->paymentParts) == EncodeAirshipPaymentParts(before.airshipBooking->paymentParts);
        };
        bool sameRegistration = session && session->registrationGeneration == before.registrationGeneration &&
                                session->airshipInventoryStatus == before.airshipInventoryStatus;
        if (scenario == Scenario::RetainedFence)
        {
            const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id());
            sameRegistration = sameRegistration && fence && fence->registrationGeneration == before.registrationGeneration - 1 && fence->owner == travel.context;
        }
        if (scenario == Scenario::PendingRead || scenario == Scenario::AdmissionHeld || scenario == Scenario::LivePending)
        {
            INFO("financial reload cannot create travel authority or change the admission latch");
            REQUIRE(session);
            REQUIRE_FALSE(session->airshipTravel);
            REQUIRE_FALSE(session->pendingAirshipTransaction);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id()));
            REQUIRE(session->airshipPendingHeld == before.airshipPendingHeld);
        }
        if (scenario != Scenario::PendingRead && scenario != Scenario::RetainedFence && scenario != Scenario::AdmissionHeld && scenario != Scenario::LivePending)
        {
            const auto* retained = session && session->airshipTravel ? &*session->airshipTravel : nullptr;
            sameRegistration     = sameRegistration && installedTravel && retained && retained->context == travel.context &&
                                   retained->phase == travel.phase && retained->transaction &&
                                   retained->requestSent == travel.requestSent &&
                                   retained->landing.zoneId == landing.zoneId &&
                                   retained->landing.position.x == landing.position.x &&
                                   retained->landing.position.y == landing.position.y &&
                                   retained->landing.position.z == landing.position.z &&
                                   retained->landing.position.rotation == landing.position.rotation &&
                                   retained->transaction->operationId == attempted.transaction.operationId &&
                                   retained->transaction->kind == attempted.transaction.kind &&
                                   retained->transaction->expectedBookingId == attempted.transaction.expectedBookingId &&
                                   retained->transaction->expectedVersion == attempted.transaction.expectedVersion &&
                                   retained->transaction->expectedState == attempted.transaction.expectedState &&
                                   retained->transaction->expectedLastOperationId == attempted.transaction.expectedLastOperationId &&
                                   retained->transaction->registrationGeneration == attempted.transaction.registrationGeneration &&
                                   retained->transaction->immutableRequest &&
                                   retained->transaction->immutableRequest->bookingId == attempted.transaction.immutableRequest->bookingId &&
                                   retained->transaction->immutableRequest->version == attempted.transaction.immutableRequest->version &&
                                   retained->transaction->immutableRequest->state == attempted.transaction.immutableRequest->state &&
                                   retained->transaction->immutableRequest->lastOperationId == attempted.transaction.immutableRequest->lastOperationId;
        }
        INFO("the booking, placement and exact travel expectedResult retain their authority together");
        REQUIRE((sameBooking() && samePlacement() && sameRegistration));

        INFO("live travel holds stop before a transaction; snapshot-only Pending requires fenced readback");
        const auto entryTransactions = backend.transactionStarts.load();
        const auto readbacksPerEntry = scenario == Scenario::PendingRead ? 1U : 0U;
        REQUIRE(runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 136002).error == AirshipBookingError::ResyncRequired);
        REQUIRE(backend.transactionStarts.load() == entryTransactions + readbacksPerEntry);
        REQUIRE(backend.operationCalls.load() - backend.emptyExpiredVarDeletes.load() == writes);
        REQUIRE((sameBooking() && samePlacement()));
        REQUIRE(session->airshipInventoryStatus == before.airshipInventoryStatus);
        REQUIRE(runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), before.airshipBooking->bookingId, before.airshipBooking->version, 136002).error == AirshipBookingError::ResyncRequired);
        REQUIRE(backend.transactionStarts.load() == entryTransactions + 2U * readbacksPerEntry);
        REQUIRE(backend.operationCalls.load() - backend.emptyExpiredVarDeletes.load() == writes);
        REQUIRE((sameBooking() && samePlacement()));
        REQUIRE(session->airshipInventoryStatus == before.airshipInventoryStatus);
        REQUIRE(runtime.Movement().TryRefundAirship(fixture.Id(), 136002).error == AirshipBookingError::ResyncRequired);
        REQUIRE(backend.transactionStarts.load() == entryTransactions + 3U * readbacksPerEntry);
        REQUIRE(backend.operationCalls.load() - backend.emptyExpiredVarDeletes.load() == writes);
        REQUIRE((sameBooking() && samePlacement()));
        REQUIRE(runtime.ProcessDrainPendingSends(fixture.Id()).clientSends.empty());
        REQUIRE(session->airshipInventoryStatus == before.airshipInventoryStatus);
        if (scenario == Scenario::PendingRead || scenario == Scenario::AdmissionHeld || scenario == Scenario::LivePending)
        {
            REQUIRE_FALSE(session->airshipTravel);
            REQUIRE_FALSE(session->pendingAirshipTransaction);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id()));
            REQUIRE(session->airshipPendingHeld == before.airshipPendingHeld);
        }
    }
    REQUIRE(fixture.Cleanup());
}

namespace
{

AirshipBooking PreparePendingAdmission(AirshipDatabaseCharacter& fixture, const AirshipCatalog& catalog, CharacterCore& core)
{
    auto loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    core        = *loaded.character;
    auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(catalog, core, GilOnlyRoute(catalog)), &catalog, &core, false);
    fixture.Track(booked);
    REQUIRE(booked.Succeeded());
    auto pending = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), OriginPlacement(*booked.booking), 136000);
    fixture.Track(pending);
    REQUIRE(pending.Succeeded());
    return *pending.booking;
}

} // namespace

TEST_CASE("Airship queued requests retain ownership", "[map][airship][ipc]")
{
    ActiveMapSettingsScope settings;
    auto                   fixture = bahamut::test::TestChar::Create(MakeCharacter());
    auto                   zones   = MakeZoneRegistry();
    AirshipCallbackRuntime lua(nullptr);
    SeededMapRuntime       runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.CharacterId(), true }).Succeeded());
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    auto* session = runtime.Sessions().GetSession(fixture.CharacterId());
    REQUIRE(session);
    const auto id         = session->sessionId;
    const auto generation = session->registrationGeneration;
    const auto request    = runtime.Movement().CreateZoneChangeRequest(id, MakeDestination(24002));

    SECTION("bucket ownership follows the request rather than the caller")
    {
        MapRuntimeAirshipTestAccess::QueueBackend(runtime, id + 1, request);
        INFO("a different caller bucket still contains this registration's queued request");
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation));
        INFO("another registration or player cannot inherit the queued request");
        REQUIRE_FALSE(runtime.Movement().HasQueuedZoneRequest(id, generation + 1));
        REQUIRE_FALSE(runtime.Movement().HasQueuedZoneRequest(id + 1, generation));

        auto                                     drained = runtime.ProcessDrainPendingSends(id + 1);
        const MapRuntime::QueuedZoneRequestScope outer(runtime, drained);
        INFO("a drained result keeps the request visible while its scope is open");
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation));
        drained.backendSends.clear();
        INFO("removing a vector does not drop its queued owner");
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation));
        MapRuntimeAirshipTestAccess::DropQueued(runtime, id, generation);
        REQUIRE_FALSE(runtime.Movement().HasQueuedZoneRequest(id, generation));
    }

    const auto exercise = [&](bool drained, bool fail)
    {
        INFO("drained=" << drained << " fail=" << fail);
        if (drained)
        {
            MapRuntimeAirshipTestAccess::QueueBackend(runtime, id, request);
        }
        else
        {
            runtime.Movement().DiscardQueuedZoneChangeRequest(request);
        }
        std::size_t hooks        = 0;
        bool        seenInPacket = false, seenInHook = false, seenAfterNested = false;
        lua.onEventStart = [&](MapSession& current, std::uint32_t zone)
        {
            MapLuaRuntimeStatus status;
            status.hook              = MapLuaHookKind::Event;
            status.executed          = true;
            status.sessionId         = current.sessionId;
            status.characterId       = current.ActorId();
            status.sessionGeneration = current.registrationGeneration;
            status.zoneId            = zone;
            if (++hooks == 1 && !drained)
            {
                MapLuaRuntimeAction change;
                change.kind                = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
                change.actorId             = id;
                change.destinationZoneId   = 24002;
                change.spawnType           = 1;
                change.destinationPosition = { 9.0, 8.0, 7.0, 1.5 };
                status.runtimeActions.push_back(change);
                // A following stat projection observes the same packet's request.
                MapLuaRuntimeAction project;
                project.kind        = MapLuaRuntimeActionKind::WorldManagerSetPlayerLevel;
                project.actorId     = id;
                project.playerLevel = current.character->parameters.mainSkillLevel;
                status.runtimeActions.push_back(project);
                lua.onEquipmentProjection = [&]
                {
                    seenInPacket = runtime.Movement().HasQueuedZoneRequest(id, generation);
                };
                return status;
            }
            seenInHook = runtime.Movement().HasQueuedZoneRequest(id, generation);
            // Reenter the actual stream owner with no work, then inspect its parent.
            static_cast<void>(runtime.ProcessClientPacketStream({}));
            seenAfterNested = runtime.Movement().HasQueuedZoneRequest(id, generation);
            if (fail)
            {
                status.error = MapLuaRuntimeError::HookFailed;
            }
            return status;
        };

        auto                              event = BuildEventStartPacket(id, id, kEventOwnerActorId, 0, 0, 2, "queuedOwnership", { 0x0F });
        const std::array<std::uint8_t, 4> pingPayload{};
        auto                              ping = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping), id, pingPayload);
        REQUIRE(event);
        REQUIRE(ping);
        auto bytes = MakeStream(drained ? std::vector{ *event, *ping } : std::vector{ *event, *event, *ping });
        REQUIRE(bytes);

        bool                    seenIncoming = false, seenOutgoing = false;
        QueuedRequestProbeScope probeScope;
        QueuedRequestProbe::observe = [&](bool outgoingPacket)
        {
            if (outgoingPacket)
            {
                seenOutgoing = runtime.Movement().HasQueuedZoneRequest(id, generation);
            }
            else
            {
                seenIncoming = runtime.Movement().HasQueuedZoneRequest(id, generation);
            }
        };
        channelFixture.Deliver(bahamut::ipc::ClientPacketRelay{ id, *bytes });
        lua.onEventStart          = {};
        lua.onEquipmentProjection = {};

        if (!drained)
        {
            INFO("the active packet result exposes requests before its next action projects stats");
            REQUIRE(seenInPacket);
        }
        INFO("the actual IpcClient drain or earlier stream packet retains ownership during the next hook");
        REQUIRE(seenInHook);
        INFO("nested stream cleanup restores the enclosing queued ownership view");
        REQUIRE(seenAfterNested);
        if (!fail)
        {
            INFO("the merged result remains visible during incoming and outgoing module notifications");
            REQUIRE(seenIncoming);
            REQUIRE(seenOutgoing);
        }
        INFO("success and hook-error returns release every stack-bound view");
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::HasQueuedRequestView(runtime));
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation) == !fail);

        std::vector<std::uint8_t> message;
        std::size_t               requests = 0;
        while (outgoing.TryTakePublished(message))
        {
            if (const auto sent = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::WorldRequestZoneChange>(message))
            {
                ++requests;
                static_cast<void>(runtime.Movement().ProcessWorldError({ id, 0, sent->sessionGeneration, sent->airshipTransfer, sent->requestId }));
            }
        }
        INFO("observation preserves one success dispatch and the existing failed-result discard");
        REQUIRE(requests == (fail ? 0U : 1U));
        REQUIRE_FALSE(runtime.Movement().HasQueuedZoneRequest(id, generation));
    };

    SECTION("IpcClient drained result")
    {
        exercise(true, false);
    }
    SECTION("IpcClient drained result with hook failure")
    {
        exercise(true, true);
    }
    SECTION("stream accumulator")
    {
        exercise(false, false);
    }
    SECTION("stream accumulator with hook failure")
    {
        exercise(false, true);
    }
}

TEST_CASE("Airship pending admission selects the destination", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    auto seed                   = AirshipSeed(*catalog);
    seed.position               = { 101.125, -7.25, 33.5, 1.75 };
    seed.currentPrivateArea     = "PrivateAreaAirshipTest";
    seed.currentPrivateAreaType = 3;
    seed.contentReturn          = CharacterContentReturn{ seed.currentZoneId, { -12.5, 4.0, 88.25, -0.5 } };
    auto* attemptPackage        = FindCharacterItemPackage(seed, kCharacterItemPackageNormal);
    REQUIRE(attemptPackage);
    attemptPackage->items.push_back({ 0, 12000042, 1, 0 });
    AirshipDatabaseCharacter fixture(seed);
    CharacterCore            core;
    const auto               pending = PreparePendingAdmission(fixture, *catalog, core);
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET current_title=821 WHERE id=?", core.id));
    const auto requireStoredTitle = [&](std::uint32_t expected)
    {
        auto title = bahamut::db::PreparedStmt("SELECT current_title FROM chara WHERE id=?", core.id);
        REQUIRE((title && title->Next()));
        REQUIRE(title->Get<std::uint32_t>("current_title") == expected);
    };
    const auto                                 sourceZones      = MakeZoneRegistry({ core.currentZoneId });
    const auto                                 destinationZones = MakeZoneRegistry({ pending.quote.route.destinationZoneId });
    const bahamut::ipc::AirshipTransferContext context{
        core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1]
    };
    bahamut::ipc::SessionBegin begin{ core.id, false };
    begin.worldRegistrationGeneration = 41;
    begin.airshipTransfer             = context;
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        MapSessionContainer                         sessions;

        SECTION("disjoint destination admission keeps the source until save")
        {
            INFO("B is hosted without A; selecting the loaded zone instead of the quote refuses admission");
            const auto admitted = sessions.ApplySessionBegin(begin, destinationZones);
            REQUIRE(admitted.Succeeded());
            REQUIRE(admitted.zoneId == pending.quote.route.destinationZoneId);
            const auto* session = sessions.GetSession(core.id);
            REQUIRE(session);
            REQUIRE(session->zoneId == pending.quote.route.destinationZoneId);
            INFO("accepted pending admission still normalizes an invalid saved title");
            REQUIRE(session->character->currentTitle == 0U);
            requireStoredTitle(0U);
            REQUIRE(session->character->currentZoneId == core.currentZoneId);
            REQUIRE(session->character->destinationZoneId == pending.quote.route.destinationZoneId);
            REQUIRE(session->character->destinationSpawnType == kAirshipLandingSpawnType);
            REQUIRE(session->character->position.x == pending.quote.destinationExit.x);
            REQUIRE(session->character->position.y == pending.quote.destinationExit.y);
            REQUIRE(session->character->position.z == pending.quote.destinationExit.z);
            REQUIRE(session->character->position.rotation == pending.quote.destinationExit.rotation);
            REQUIRE(!session->character->currentPrivateArea);
            REQUIRE(session->character->currentPrivateAreaType == 0);
            REQUIRE(!session->character->contentReturn);
            REQUIRE(session->airshipTravel);
            REQUIRE(session->airshipTravel->context == context);
            REQUIRE(session->airshipTravel->phase == MapAirshipTravelPhase::Landing);
            const auto& landing = session->airshipTravel->landing;
            REQUIRE(landing.zoneId == pending.quote.route.destinationZoneId);
            REQUIRE(landing.position.x == pending.quote.destinationExit.x);
            REQUIRE(landing.position.y == pending.quote.destinationExit.y);
            REQUIRE(landing.position.z == pending.quote.destinationExit.z);
            REQUIRE(landing.position.rotation == pending.quote.destinationExit.rotation);
            REQUIRE(landing.spawnType == kAirshipLandingSpawnType);
            INFO("prematurely replacing current A with B selects the resident-geometry recipe");
            const auto transfer = PlanTransferZoneIn(*session, destinationZones);
            REQUIRE(transfer.Succeeded());
            REQUIRE(!transfer.residentGeometry);
            REQUIRE(transfer.areaKind == ZoneAreaKind::PublicZone);
        }

        SECTION("the runtime atomically accepts the projected landing before hooks")
        {
            AirshipCallbackRuntime lua(catalog);
            SeededMapRuntime       runtime(destinationZones, lua);
            const auto             result = runtime.ProcessSessionBegin(begin);
            REQUIRE(result.Succeeded());
            const auto* session = runtime.Sessions().GetSession(core.id);
            REQUIRE(session);
            REQUIRE(session->character->currentZoneId == pending.quote.route.destinationZoneId);
            REQUIRE(session->character->destinationZoneId == 0);
            REQUIRE_FALSE(session->airshipPendingHeld);
            const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
            REQUIRE_FALSE(fence);
            REQUIRE(backend.positionWrites.load() == 1);
            REQUIRE(session->zoneInArrivalCount == 1);
            const auto read = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(read.Succeeded());
            REQUIRE(read.booking);
            REQUIRE(read.character);
            REQUIRE(read.booking->state == AirshipFinancialState::Arrived);
            REQUIRE(read.booking->version == pending.version + 1);
            RequirePlaced(*read.character, LandingPlacement(pending));
        }

        SECTION("each context mismatch preserves the admitted registration")
        {
            REQUIRE(sessions.ApplySessionBegin(begin, destinationZones).Succeeded());
            const auto generation = sessions.GetSession(core.id)->registrationGeneration;
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET current_title=821 WHERE id=?", core.id));
            std::array<bahamut::ipc::AirshipTransferContext, 6> wrong;
            wrong.fill(context);
            ++wrong[0].characterId;
            wrong[1].bookingIdWord0 ^= 1;
            wrong[2].bookingIdWord1 ^= 1;
            ++wrong[3].pendingVersion;
            wrong[4].pendingOperationIdWord0 ^= 1;
            wrong[5].pendingOperationIdWord1 ^= 1;
            for (std::size_t field = 0; field < wrong.size(); ++field)
            {
                INFO("wrong pending identity field " << field << " cannot project or replace the current owner");
                auto stale            = begin;
                stale.airshipTransfer = wrong[field];
                const auto refused    = sessions.ApplySessionBegin(stale, destinationZones);
                REQUIRE(refused.error == MapSessionError::InvalidAirshipContext);
                requireStoredTitle(821U);
                REQUIRE(sessions.GetSession(core.id)->registrationGeneration == generation);
            }
        }

        SECTION("a context-free Begin cannot acquire the loaded Pending quote")
        {
            auto generic            = begin;
            generic.airshipTransfer = {};
            INFO("without a pending identity the unhosted current A is retained, not projected to B");
            const auto refused = sessions.ApplySessionBegin(generic, destinationZones);
            REQUIRE(refused.error == MapSessionError::MissingZone);
            REQUIRE(refused.zoneId == core.currentZoneId);
            REQUIRE(!sessions.GetSession(core.id));
            REQUIRE(sessions.ApplySessionBegin(generic, sourceZones).Succeeded());
            const auto* held = sessions.GetSession(core.id);
            REQUIRE(!held->airshipTravel);
            REQUIRE(held->character->destinationZoneId == 0);
        }

        SECTION("a source-only registry cannot admit the pending destination")
        {
            REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_quest_guildleve_regional (character_id, slot, guildleve_id, completed, attempt_state, attempt_count, start_time, aim_num1) VALUES (?, 0, 12487, 1, 1, 3, 500, 2)", core.id));
            const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
            REQUIRE(package);
            REQUIRE(package->items.size() == 1U);
            const auto& item = package->items.front();
            REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_quest_guildleve_item_acquisition (character_id, guildleve_id, attempt_count, battle_npc_id, aim_slot, item_id, item_instance_id, quantity) VALUES (?, 12487, 3, 60823000, 0, ?, ?, ?)", core.id, item.itemId, item.serverItemId, item.quantity));
            INFO("looking up current A or falling back to it would incorrectly admit the source registry");
            const auto refused = sessions.ApplySessionBegin(begin, sourceZones);
            REQUIRE(refused.error == MapSessionError::MissingZone);
            REQUIRE(refused.zoneId == pending.quote.route.destinationZoneId);
            REQUIRE(!sessions.GetSession(core.id));
            INFO("unhosted pending admission refuses before title, journal or attempt-item writes");
            requireStoredTitle(821U);
            const auto saved = LoadCharacterCore(core.id);
            REQUIRE(saved.Succeeded());
            REQUIRE(saved.character);
            REQUIRE(saved.character->regionalGuildleves.size() == 1U);
            const auto& leve = saved.character->regionalGuildleves.front();
            REQUIRE(leve.state == CharacterRegionalGuildleve::AttemptState::Active);
            REQUIRE(leve.attemptCount == 3U);
            REQUIRE(leve.startTime == 500U);
            REQUIRE(leve.completionTime == 0U);
            const auto* savedPackage = FindCharacterItemPackage(*saved.character, kCharacterItemPackageNormal);
            REQUIRE(savedPackage);
            REQUIRE(savedPackage->items.size() == 1U);
            REQUIRE(savedPackage->items.front().serverItemId == item.serverItemId);
            REQUIRE(savedPackage->items.front().quantity == item.quantity);
            auto receipt = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND guildleve_id=12487 AND attempt_count=3 AND item_instance_id=? AND consumed_at IS NULL", core.id, item.serverItemId);
            REQUIRE((receipt && receipt->Next()));
            REQUIRE(receipt->Get<std::uint32_t>("count") == 1U);
        }

        SECTION("only a pending Pending row yields a landing")
        {
            INFO("exact identity alone cannot authorize a non-Pending or non-PrepareTransfer row");
            auto changed  = pending;
            changed.state = AirshipFinancialState::Arrived;
            REQUIRE(!PendingAirshipLanding(changed, context));
            changed                   = pending;
            changed.lastOperationKind = AirshipOperationKind::Book;
            REQUIRE(!PendingAirshipLanding(changed, context));
            INFO("a terminal row cannot reacquire landing authority from its old matching identity");
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET state=5,last_operation_kind=5 WHERE character_id=?", core.id));
            REQUIRE(sessions.ApplySessionBegin(begin, sourceZones).error == MapSessionError::InvalidAirshipContext);
            INFO("no booking row must refuse context instead of admitting normal placement");
            AirshipDatabaseCharacter unbooked(AirshipSeed(*catalog));
            auto                     missing    = begin;
            missing.sessionId                   = unbooked.Id();
            missing.airshipTransfer.characterId = unbooked.Id();
            REQUIRE(sessions.ApplySessionBegin(missing, sourceZones).error == MapSessionError::InvalidAirshipContext);
            REQUIRE(unbooked.Cleanup());
        }

        SECTION("an unavailable origin snapshot does not gate a valid destination")
        {
            INFO("landing authority does not require an origin that could be restored");
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_snapshot_version=2 WHERE character_id=?", core.id));
            REQUIRE(sessions.ApplySessionBegin(begin, destinationZones).Succeeded());
            REQUIRE(sessions.GetSession(core.id)->airshipTravel->landing.zoneId == pending.quote.route.destinationZoneId);
        }

        SECTION("mandatory content admission cannot be replaced by the airship quote")
        {
            INFO("a login content return remains held for owned abort even when its zone is hosted");
            auto login           = begin;
            login.isLogin        = true;
            const auto bothZones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
            REQUIRE(sessions.ApplySessionBegin(login, bothZones).error == MapSessionError::InvalidAirshipContext);
            requireStoredTitle(821U);
            INFO("a retained Guildleve reservation cannot overwrite a projected landing after validation");
            auto generic            = begin;
            generic.airshipTransfer = {};
            REQUIRE(sessions.ApplySessionBegin(generic, sourceZones).Succeeded());
            sessions.GetSession(core.id)->guildleveAdmissionReserved = true;
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET current_title=821 WHERE id=?", core.id));
            REQUIRE(sessions.ApplySessionBegin(begin, destinationZones).error == MapSessionError::InvalidAirshipContext);
            requireStoredTitle(821U);
        }

        SECTION("mandatory jail admission cannot be replaced by the airship quote")
        {
            INFO("jail requires an owned abort, so hosting both placements cannot authorize the airship projection");
            REQUIRE(SaveCharacterJail(core.id, { core.currentZoneId, core.position, 1, std::nullopt, 0 }).Succeeded());
            REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_quest_guildleve_regional (character_id, slot, guildleve_id, completed, attempt_state, attempt_count, start_time, aim_num1) VALUES (?, 0, 12487, 1, 1, 3, 500, 2)", core.id));
            const auto jailedZones = MakeZoneRegistry({ 177, pending.quote.route.destinationZoneId });
            REQUIRE(sessions.ApplySessionBegin(begin, jailedZones).error == MapSessionError::InvalidAirshipContext);
            requireStoredTitle(821U);
            REQUIRE(!sessions.GetSession(core.id));
            INFO("the refusal precedes admission writes, so the active Guildleve row is unchanged");
            auto leve = bahamut::db::PreparedStmt("SELECT attempt_state, start_time FROM chara_quest_guildleve_regional WHERE character_id=? AND guildleve_id=12487", core.id);
            REQUIRE((leve && leve->Next()));
            REQUIRE(leve->Get<std::uint32_t>("attempt_state") == 1U);
            REQUIRE(leve->Get<std::uint32_t>("start_time") == 500U);
            REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_regional WHERE character_id=?", core.id));
            REQUIRE(DeleteCharacterJail(core.id).Succeeded());
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship held admission discards ended placement and fences staging and flush", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    const AirshipPlacement    stored{ core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn };
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        auto                                        endedCore = core;
        endedCore.position                                    = { 71.25, -3.5, 19.75, 0.5 };
        INFO("unfenced staging succeeds; removing application discard replays the ended position");
        REQUIRE(MapRuntimeAirshipTestAccess::Stage(runtime, endedCore, 0));
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        const auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        REQUIRE(session->airshipPendingHeld);
        RequirePlaced(*session->character, stored);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));
        const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
        REQUIRE(fence);
        REQUIRE(fence->registrationGeneration == session->registrationGeneration);
        REQUIRE_FALSE(bahamut::ipc::HasAirshipTransferContext(fence->owner));
        MapRuntimeAirshipTestAccess::InjectSlot(runtime, endedCore, 0);
        backend.positionWrites = 0;

        SECTION("staging refuses before changing the retained slot or generation watermark")
        {
            INFO("removing the stage guard permits a newer registration to replace both slot and watermark");
            const auto watermark = MapRuntimeAirshipTestAccess::Watermark(runtime, core.id);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Stage(runtime, core, watermark + 1));
            REQUIRE(MapRuntimeAirshipTestAccess::Watermark(runtime, core.id) == watermark);
            const auto slot = MapRuntimeAirshipTestAccess::Slot(runtime, core.id);
            REQUIRE(slot);
            REQUIRE(slot->registrationGeneration == 0);
            REQUIRE(slot->position.x == endedCore.position.x);
        }
        SECTION("flush discards a fenced retained slot without position SQL")
        {
            INFO("removing flush discard writes the injected slot even though staging is fenced");
            REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
            REQUIRE(backend.positionWrites.load() == 0);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));

            AirshipDatabaseCharacter otherFixture(AirshipSeed(*catalog));
            auto                     other = core;
            other.id                       = otherFixture.Id();
            MapRuntimeAirshipTestAccess::Release(runtime, core.id, session->registrationGeneration);
            MapRuntimeAirshipTestAccess::InjectSlot(runtime, core, 0);
            MapRuntimeAirshipTestAccess::InjectSlot(runtime, other, 0);
            // Fence the first visited slot so an early loop exit always skips the unfenced writer.
            MapRuntimeAirshipTestAccess::Install(runtime, MapRuntimeAirshipTestAccess::FirstSlotCharacterId(runtime), session->registrationGeneration);
            backend.positionWrites = 0;
            INFO("replacing flush discard's continue with return or break skips the unfenced character write");
            REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
            REQUIRE(backend.positionWrites.load() == 1);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, other.id));
            REQUIRE(otherFixture.Cleanup());
        }
        SECTION("release requires the exact registration")
        {
            AirshipDatabaseCharacter otherFixture(AirshipSeed(*catalog));
            MapRuntimeAirshipTestAccess::Install(runtime, otherFixture.Id(), session->registrationGeneration);
            INFO("a stale registration cannot release the current character fence");
            MapRuntimeAirshipTestAccess::Release(runtime, core.id, session->registrationGeneration + 1);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            MapRuntimeAirshipTestAccess::Release(runtime, core.id, session->registrationGeneration);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            INFO("releasing one character must not clear another character's fence");
            const auto otherFence = MapRuntimeAirshipTestAccess::Fence(runtime, otherFixture.Id());
            REQUIRE(otherFence);
            REQUIRE(otherFence->registrationGeneration == session->registrationGeneration);
            REQUIRE(otherFixture.Cleanup());
        }
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.booking->bookingId == pending.bookingId);
        REQUIRE(read.booking->version == pending.version);
        REQUIRE(read.booking->lastOperationId == pending.lastOperationId);
        REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(read.character);
        RequirePlaced(*read.character, stored);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship replacement preserves held ownership until fresh Arrived admission", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto generation  = session->registrationGeneration;
        backend.operationCalls = 0;

        SECTION("malformed context refuses before loading or replacing the session")
        {
            INFO("removing malformed-context validation reaches the unavailable admission read");
            bahamut::ipc::SessionBegin malformed{ core.id, true };
            malformed.airshipTransfer.characterId = core.id;
            backend.readUnavailable               = true;
            auto plan                             = runtime.Sessions().ApplySessionBegin(malformed, zones);
            REQUIRE(plan.error == MapSessionError::InvalidAirshipContext);
            REQUIRE(WrapSessionPlan(core.id, std::move(plan)).error == MapPacketProcessorError::InvalidPacket);
            backend.readUnavailable = false;
            REQUIRE(runtime.ProcessSessionBegin(malformed).packetError == MapPacketProcessorError::InvalidPacket);
            REQUIRE(runtime.Sessions().GetSession(core.id)->registrationGeneration == generation);
            const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
            REQUIRE(fence);
            REQUIRE(fence->registrationGeneration == generation);
            REQUIRE(backend.operationCalls.load() == 0);
        }
        SECTION("an unknown travel transaction holds replacement before settlement")
        {
            INFO("removing the unknown-transaction hold replaces its registration and loses the expectedResult");
            session->airshipTravel.emplace();
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            const auto operation                = session->airshipTravel->transaction->operationId;
            const auto held                     = runtime.ProcessSessionBegin({ core.id, true });
            REQUIRE(held.error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(held.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
            session = runtime.Sessions().GetSession(core.id);
            REQUIRE(session);
            REQUIRE(session->registrationGeneration == generation);
            REQUIRE(session->airshipTravel);
            REQUIRE(session->airshipTravel->transaction);
            REQUIRE(session->airshipTravel->transaction->operationId == operation);
            const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
            REQUIRE(fence);
            REQUIRE(fence->registrationGeneration == generation);
            REQUIRE(backend.operationCalls.load() == 0);
        }
        SECTION("fresh Arrived replacement releases the old fence and persists normal movement")
        {
            INFO("removing admitted-replacement release leaves the Arrived registration fenced");
            const auto landing = LandingPlacement(pending);
            auto       arrived = AcceptAirshipArrival(core.id, TravelTransaction(pending, AirshipOperationKind::MarkArrived), landing, 136001);
            fixture.Track(arrived);
            REQUIRE(arrived.Succeeded());
            REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
            session = runtime.Sessions().GetSession(core.id);
            REQUIRE(session->registrationGeneration > generation);
            REQUIRE_FALSE(session->airshipPendingHeld);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            RequirePlaced(*session->character, landing);
            backend.positionWrites = 0;
            REQUIRE(runtime.Movement().MovePlayerWithinZone(core.id, { 15.25, 2.5, -8.75, 0.25 }).Succeeded());
            REQUIRE(runtime.Movement().FlushDirtyPositions().Succeeded());
            REQUIRE(backend.positionWrites.load() == 1);
            const auto read = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(read.Succeeded());
            REQUIRE(read.booking);
            REQUIRE(read.character);
            REQUIRE(read.booking->state == AirshipFinancialState::Arrived);
            REQUIRE(read.booking->version == arrived.booking->version);
            REQUIRE(read.character->position.x == 15.25);
            REQUIRE(read.character->position.y == 2.5);
            REQUIRE(read.character->position.z == -8.75);
            REQUIRE(read.character->position.rotation == 0.25);
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship End requires matching context", "[map][airship][database][ipc]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        bahamut::ipc::SessionBegin                  begin{ core.id, true };
        begin.worldRegistrationGeneration = 41;
        REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto                                 generation = session->registrationGeneration;
        const bahamut::ipc::AirshipTransferContext owner{
            core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1]
        };
        session->airshipTravel.emplace();
        session->airshipTravel->context = owner;
        session->airshipTravel->phase   = MapAirshipTravelPhase::Requested;
        session->airshipTravel->landing = LandingPlacement(pending);
        MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, owner);
        auto endedCore     = core;
        endedCore.position = { 71.25, -3.5, 19.75, 0.5 };
        MapRuntimeAirshipTestAccess::InjectSlot(runtime, endedCore, generation);
        bahamut::ipc::SessionEnd end{ core.id, MakeDestination(pending.quote.route.destinationZoneId), 41, owner, { 91, 101 } };
        backend.operationCalls = 0;
        backend.positionWrites = 0;
        backend.endSaves       = 0;

        bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
        auto&                                      outgoing = channelFixture;
        channelFixture.AttachExisting();
        const auto sendEnd = [&](const bahamut::ipc::SessionEnd& request)
        {
            channelFixture.Deliver(bahamut::ipc::SessionEnd{ request });
            std::optional<bahamut::ipc::SessionEndConfirm> confirmation;
            std::vector<std::uint8_t>                      bytes;
            while (outgoing.TryTakePublished(bytes))
            {
                if (auto decoded = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes))
                {
                    confirmation = *decoded;
                }
            }
            return confirmation;
        };
        const auto ownsUnchangedSession = [&]
        {
            const auto* current = runtime.Sessions().GetSession(core.id);
            const auto  fence   = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
            const auto  slot    = MapRuntimeAirshipTestAccess::Slot(runtime, core.id);
            return current && current->registrationGeneration == generation &&
                   current->airshipTravel && current->airshipTravel->context == owner &&
                   current->airshipBooking && current->airshipBooking->bookingId == pending.bookingId &&
                   current->airshipBooking->version == pending.version &&
                   current->airshipBooking->state == AirshipFinancialState::TransferPending &&
                   current->airshipPendingHeld &&
                   current->character && current->character->currentZoneId == core.currentZoneId &&
                   current->character->destinationZoneId == core.destinationZoneId &&
                   current->character->destinationSpawnType == core.destinationSpawnType &&
                   current->character->currentPrivateArea == core.currentPrivateArea &&
                   current->character->currentPrivateAreaType == core.currentPrivateAreaType &&
                   current->character->contentReturn.has_value() == core.contentReturn.has_value() &&
                   current->character->position.x == core.position.x &&
                   current->character->position.y == core.position.y &&
                   current->character->position.z == core.position.z &&
                   current->character->position.rotation == core.position.rotation &&
                   fence && fence->registrationGeneration == generation && fence->owner == owner &&
                   slot && slot->position.x == endedCore.position.x && backend.operationCalls.load() == 0;
        };

        SECTION("registry rejects every missing or mismatched identity before callback")
        {
            std::array<bahamut::ipc::AirshipTransferContext, 7> wrong;
            wrong.fill(owner);
            wrong[0] = {};
            ++wrong[1].characterId;
            wrong[2].bookingIdWord0 ^= 1;
            wrong[3].bookingIdWord1 ^= 1;
            ++wrong[4].pendingVersion;
            wrong[5].pendingOperationIdWord0 ^= 1;
            wrong[6].pendingOperationIdWord1 ^= 1;
            for (std::size_t index = 0; index < wrong.size(); ++index)
            {
                INFO("End identity field " << index << " cannot end the current airship owner");
                end.airshipTransfer = wrong[index];
                bool       erased   = false;
                const auto plan     = runtime.Sessions().ApplySessionEnd(end, [&](MapSession&)
                                                                         {
                                                                         erased = true;
                                                                         });
                REQUIRE((plan.error == MapSessionError::InvalidAirshipContext && !plan.send &&
                         !plan.persistenceCharacter && !erased && ownsUnchangedSession()));
            }
        }

        SECTION("exact registry authorization echoes the pending identity")
        {
            INFO("the exact End invokes teardown and returns its context with the success confirmation");
            bool       erased = false;
            const auto plan   = runtime.Sessions().ApplySessionEnd(end, [&](MapSession&)
                                                                   {
                                                                     erased = true;
                                                                   });
            REQUIRE((plan.Succeeded() && plan.send && plan.send->airshipTransfer == owner &&
                     erased && !runtime.Sessions().GetSession(core.id)));
        }

        SECTION("IPC rejects a wrong context before unknown travel settlement")
        {
            INFO("authorization refusal precedes runtime's unknown-transaction save hold");
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            const auto operation                = session->airshipTravel->transaction->operationId;
            ++end.airshipTransfer.pendingVersion;
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::PacketProcessorFailed) &&
                     confirmation->airshipTransfer == end.airshipTransfer && ownsUnchangedSession() &&
                     runtime.Sessions().GetSession(core.id)->airshipTravel->transaction->operationId == operation));
        }

        SECTION("IPC refuses a generic End for an owned airship transfer")
        {
            INFO("missing context preserves the session, booking, placement, dirty slot and fence");
            end.airshipTransfer     = {};
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::PacketProcessorFailed) &&
                     ownsUnchangedSession()));
        }

        SECTION("a request context cannot acquire an unassociated session")
        {
            INFO("a loaded Pending booking alone does not authorize a context-bearing End");
            session->airshipTravel.reset();
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::PacketProcessorFailed) &&
                     confirmation->airshipTransfer == owner && runtime.Sessions().GetSession(core.id) &&
                     backend.operationCalls.load() == 0));
        }

        SECTION("matching malformed context is refused")
        {
            INFO("exact equality does not authorize an incomplete pending identity");
            end.airshipTransfer.pendingVersion = 0;
            session->airshipTravel->context    = end.airshipTransfer;
            const auto confirmation            = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::PacketProcessorFailed) &&
                     confirmation->airshipTransfer == end.airshipTransfer && runtime.Sessions().GetSession(core.id) &&
                     backend.operationCalls.load() == 0));
        }

        SECTION("absent session confirms the request context")
        {
            INFO("no local writer confirmation echoes even malformed request context without acquiring it");
            ++end.sessionId;
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == 0 && confirmation->sessionId == end.sessionId &&
                     confirmation->destinationZone == end.destination.destinationZoneId &&
                     confirmation->worldRegistrationGeneration == end.worldRegistrationGeneration &&
                     confirmation->airshipTransfer == owner));
        }

        SECTION("authorized held transaction error echoes context")
        {
            INFO("a matching End cannot release an unknown transaction but its error remains correlated");
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            const auto confirmation             = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::CharacterSaveFailed) &&
                     confirmation->airshipTransfer == owner));
        }

        SECTION("authorized remaining-save failure echoes context")
        {
            INFO("a remaining End save failure carries the same pending identity back to World");
            backend.failEndSave     = 1;
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == static_cast<std::uint16_t>(MapRuntimeError::CharacterSaveFailed) &&
                     confirmation->airshipTransfer == owner));
            const auto saves = backend.endSaves.load();
            auto       wrong = end;
            ++wrong.airshipTransfer.pendingVersion;
            REQUIRE_FALSE(sendEnd(wrong).has_value());
            wrong = end;
            --wrong.worldRegistrationGeneration;
            REQUIRE_FALSE(sendEnd(wrong).has_value());
            wrong = end;
            ++wrong.destination.destinationZoneId;
            REQUIRE_FALSE(sendEnd(wrong).has_value());
            auto replacement = begin;
            ++replacement.worldRegistrationGeneration;
            REQUIRE(runtime.ProcessSessionBegin(replacement).error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(backend.endSaves.load() == saves);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            backend.failEndSave = 0;
            const auto retried  = sendEnd(end);
            REQUIRE(retried);
            REQUIRE(retried->errorCode == 0);
            REQUIRE(backend.endSaves.load() == saves + 3);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            const auto completedSaves = backend.endSaves.load();
            REQUIRE(sendEnd(end)->errorCode == 0);
            REQUIRE(backend.endSaves.load() == completedSaves);
            MapRuntimeAirshipTestAccess::QueueBackend(runtime, core.id, bahamut::ipc::WorldRequestZoneChange{ core.id, end.destination, generation + 1 });
            MapRuntimeAirshipTestAccess::QueueBackend(runtime, core.id, bahamut::ipc::Heartbeat{});
            REQUIRE(sendEnd(end)->errorCode != 0);
            REQUIRE(runtime.Movement().HasQueuedZoneRequest(core.id, generation + 1));
            REQUIRE(runtime.ProcessDrainPendingSends(core.id).backendSends.size() == 2);
            REQUIRE(backend.endSaves.load() == completedSaves);
        }

        SECTION("authorized IPC success echoes context and ends ownership")
        {
            INFO("exact authorization completes remaining saves and releases the session and fence");
            const auto confirmation = sendEnd(end);
            REQUIRE((confirmation && confirmation->errorCode == 0 && confirmation->airshipTransfer == owner &&
                     !runtime.Sessions().GetSession(core.id) && !MapRuntimeAirshipTestAccess::Fence(runtime, core.id) &&
                     !MapRuntimeAirshipTestAccess::Slot(runtime, core.id) && backend.positionWrites.load() == 0));
        }

        SECTION("remaining-save callback cannot replace or recursively end the owner")
        {
            bool blocked          = false;
            backend.beforeEndSave = [&]
            {
                auto replacement = begin;
                ++replacement.worldRegistrationGeneration;
                const auto admission = runtime.ProcessSessionBegin(replacement);
                const auto recursive = runtime.ProcessSessionEnd(end);
                blocked              = admission.error == MapRuntimeError::CharacterSaveFailed &&
                                       recursive.error == MapRuntimeError::CharacterSaveFailed;
            };
            REQUIRE(sendEnd(end)->errorCode == 0);
            REQUIRE(blocked);
            REQUIRE(backend.endSaves.load() == 3);
        }

        SECTION("delayed persistence stops before status after registration replacement")
        {
            std::uint64_t replacementGeneration = 0;
            backend.beforeEndSave               = [&]
            {
                auto replacement = begin;
                ++replacement.worldRegistrationGeneration;
                REQUIRE(runtime.Sessions().ApplySessionBegin(replacement, zones).Succeeded());
                auto* admitted = runtime.Sessions().GetSession(core.id);
                REQUIRE(admitted);
                replacementGeneration = admitted->registrationGeneration;
                MapRuntimeAirshipTestAccess::Install(runtime, core.id, replacementGeneration);
                MapRuntimeAirshipTestAccess::InjectSlot(runtime, *admitted->character, replacementGeneration);
            };
            REQUIRE(sendEnd(end)->errorCode != 0);
            REQUIRE(backend.endSaves.load() == 1);
            REQUIRE(replacementGeneration != generation);
            REQUIRE(sendEnd(end)->errorCode != 0);
            REQUIRE(backend.endSaves.load() == 1);
            REQUIRE(runtime.Sessions().GetSession(core.id)->registrationGeneration == replacementGeneration);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == replacementGeneration);
            REQUIRE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id)->registrationGeneration == replacementGeneration);
        }

        SECTION("suspended Guildleve retains its registration and position fence")
        {
            MapContentAreaState area;
            area.guildleveId           = 1;
            area.guildleveOwnerRemoved = true;
            area.participants.push_back({ core.id + 1, generation, 41 });
            session->contentAreas.push_back(std::move(area));
            end.destination = {};
            REQUIRE(sendEnd(end)->errorCode == 0);
            const auto* suspended = runtime.Sessions().GetSession(core.id);
            REQUIRE(suspended);
            REQUIRE(suspended->guildleveSessionSuspended);
            REQUIRE(suspended->registrationGeneration == generation);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == generation);
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship peer loss retries captured owners through IPC liveness", "[map][airship][database][ipc]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        bahamut::ipc::SessionBegin                  begin{ core.id, true };
        begin.worldRegistrationGeneration = 41;
        REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto                                 generation = session->registrationGeneration;
        const bahamut::ipc::AirshipTransferContext owner{
            core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1]
        };
        session->airshipTravel.emplace();
        session->airshipTravel->context = owner;
        session->airshipTravel->phase   = MapAirshipTravelPhase::Requested;
        session->airshipTravel->landing = LandingPlacement(pending);
        MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, owner);
        auto dirty     = core;
        dirty.position = { 71.25, -3.5, 19.75, 0.5 };
        MapRuntimeAirshipTestAccess::InjectSlot(runtime, dirty, generation);
        backend.positionWrites = 0;
        backend.bookingWrites  = 0;
        backend.endSaves       = 0;
        backend.operationCalls = 0;

        bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
        auto&                                      incoming = channelFixture;
        auto&                                      outgoing = channelFixture;
        channelFixture.AttachExisting();
        constexpr std::uint64_t start = 1'000'000;
        constexpr auto          loss  = start + bahamut::ipc::kIpcPeerTimeoutMillis;
        constexpr auto          retry = loss + bahamut::ipc::kIpcHeartbeatIntervalMillis;
        incoming.Receive(incoming.Encode(bahamut::ipc::Heartbeat{}));
        channelFixture.PumpIncoming(start);

        bool held = false;
        SECTION("owned travel ends immediately")
        {
            channelFixture.TickPeerLiveness(loss);
            REQUIRE(backend.endSaves.load() == 3);
        }
        SECTION("failed remaining save retries once per heartbeat even after reconnect")
        {
            backend.failEndSave = 2;
            channelFixture.TickPeerLiveness(loss);
            REQUIRE_FALSE(runtime.Sessions().Contains(core.id));
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            REQUIRE(backend.endSaves.load() == 2);
            channelFixture.TickPeerLiveness(loss + 1);
            channelFixture.TickPeerLiveness(retry - 1);
            REQUIRE(backend.endSaves.load() == 2);
            auto replacement = begin;
            ++replacement.worldRegistrationGeneration;
            REQUIRE(runtime.ProcessSessionBegin(replacement).error == MapRuntimeError::CharacterSaveFailed);
            incoming.Receive(incoming.Encode(bahamut::ipc::Heartbeat{}));
            channelFixture.PumpIncoming(retry);
            backend.failEndSave = 0;
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(backend.endSaves.load() == 4);
            channelFixture.TickPeerLiveness(retry + bahamut::ipc::kIpcHeartbeatIntervalMillis);
            REQUIRE(backend.endSaves.load() == 4);
        }
        SECTION("already absent retained End keeps its exact destination and owner")
        {
            backend.failEndSave = 1;
            const bahamut::ipc::SessionEnd end{ core.id, MakeDestination(pending.quote.route.destinationZoneId), 41, owner };
            REQUIRE(runtime.ProcessSessionEnd(end).error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE_FALSE(runtime.Sessions().Contains(core.id));
            backend.failEndSave = 0;
            channelFixture.TickPeerLiveness(loss);
            REQUIRE(backend.endSaves.load() == 4);
        }
        SECTION("unknown transaction stays held on later ticks")
        {
            held                                = true;
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            const auto operation                = session->airshipTravel->transaction->operationId;
            channelFixture.TickPeerLiveness(loss);
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(runtime.Sessions().GetSession(core.id)->airshipTravel->transaction->operationId == operation);
            REQUIRE(backend.operationCalls.load() == 0);
        }
        SECTION("suspended Guildleve keeps retry authority until its content releases")
        {
            MapContentAreaState area;
            area.guildleveId           = 1;
            area.guildleveOwnerRemoved = true;
            area.participants.push_back({ core.id + 1, generation, 41 });
            session->contentAreas.push_back(std::move(area));
            channelFixture.TickPeerLiveness(loss);
            session = runtime.Sessions().GetSession(core.id);
            REQUIRE(session);
            REQUIRE(session->guildleveSessionSuspended);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            REQUIRE(backend.endSaves.load() == 3);
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(backend.endSaves.load() == 3);
            session->contentAreas.front().isFinished = true;
            session->contentAreas.front().participants.clear();
            runtime.TickContentUpdate(retry);
            REQUIRE(runtime.Sessions().Contains(core.id));
            REQUIRE(backend.endSaves.load() == 3);
            channelFixture.TickPeerLiveness(retry + bahamut::ipc::kIpcHeartbeatIntervalMillis);
            REQUIRE(backend.endSaves.load() == 6);
        }
        SECTION("new local registration with the same World generation is untouched")
        {
            held                                = true;
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            channelFixture.TickPeerLiveness(loss);
            // Exercise the lower registry replacement boundary independently of admission's hold.
            REQUIRE(runtime.Sessions().ApplySessionBegin(begin, zones).Succeeded());
            auto* replacement = runtime.Sessions().GetSession(core.id);
            REQUIRE(replacement);
            REQUIRE(replacement->registrationGeneration != generation);
            replacement->airshipTravel.emplace();
            replacement->airshipTravel->context = owner;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, replacement->registrationGeneration, owner);
            MapRuntimeAirshipTestAccess::InjectSlot(runtime, *replacement->character, replacement->registrationGeneration);
            const auto replacementGeneration = replacement->registrationGeneration;
            const auto writes                = backend.operationCalls.load();
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(runtime.Sessions().GetSession(core.id)->registrationGeneration == replacementGeneration);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == replacementGeneration);
            REQUIRE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id)->registrationGeneration == replacementGeneration);
            REQUIRE(backend.operationCalls.load() == writes);
        }
        SECTION("changed World registration is untouched")
        {
            held                                = true;
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            channelFixture.TickPeerLiveness(loss);
            session->airshipTravel->transaction.reset();
            ++session->worldRegistrationGeneration;
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(runtime.Sessions().GetSession(core.id)->worldRegistrationGeneration == 42);
            REQUIRE(backend.operationCalls.load() == 0);
        }
        SECTION("changed travel authority is untouched")
        {
            held                                = true;
            session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
            channelFixture.TickPeerLiveness(loss);
            session->airshipTravel->transaction.reset();
            ++session->airshipTravel->context.pendingVersion;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, session->airshipTravel->context);
            channelFixture.TickPeerLiveness(retry);
            REQUIRE(runtime.Sessions().GetSession(core.id)->airshipTravel->context.pendingVersion == owner.pendingVersion + 1);
            REQUIRE(backend.operationCalls.load() == 0);
        }
        REQUIRE(runtime.Sessions().Contains(core.id) == held);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id).has_value() == held);
        REQUIRE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id).has_value() == held);
        REQUIRE(backend.positionWrites.load() == 0);
        REQUIRE(backend.bookingWrites.load() == 0);
        if (held)
        {
            REQUIRE(backend.endSaves.load() == 0);
        }
        std::vector<std::uint8_t> bytes;
        while (outgoing.TryTakePublished(bytes))
        {
            REQUIRE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(bytes));
        }
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.booking->version == pending.version);
        REQUIRE(read.booking->lastOperationId == pending.lastOperationId);
        REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(read.character);
        RequirePlaced(*read.character, { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn });
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship reload tick resolves only its retained Prepare owner", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const std::string fault : { "saved", "walked before Prepare", "rollback", "rollback movement", "read failure", "conflict", "no expectedResult", "local owner", "World owner", "fence", "context", "transaction reentry", "booking reentry", "placement reentry", "World reentry", "live movement", "later saved movement" })
    {
        INFO(fault);
        AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog, 5000));
        AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front(), GilOnlyRoute(*catalog).destinationZoneId });
            AirshipCallbackRuntime                      lua(catalog);
            SeededMapRuntime                            runtime(zones, lua);
            REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 41 }).Succeeded());
            auto* session = runtime.Sessions().GetSession(fixture.Id());
            REQUIRE(session);
            const auto quote = runtime.Movement().QuoteAirship(*session->character, GilOnlyRoute(*catalog).attendantActorClassId, GilOnlyRoute(*catalog).destinationChoice, false);
            REQUIRE(quote.Succeeded());
            const auto booked = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
            fixture.Track(booked);
            REQUIRE(booked.Succeeded());
            const auto paidGil    = Gil(*session->character);
            const auto generation = session->registrationGeneration;
            if (fault == "walked before Prepare")
            {
                session->character->position.x = 432.125;
            }
            const auto&                           core = *session->character;
            const MapAirshipTravel::RefusalSource source{
                { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn },
                core.destinationZoneId,
                session->zoneId,
                session->worldRegistrationGeneration
            };
            const bool rollback                = fault == "rollback" || fault == "rollback movement";
            auto       transaction             = TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer);
            transaction.registrationGeneration = generation;
            backend.commitFault                = rollback ? AirshipDelegatingDatabase::CommitFault::LostRollbackAck : AirshipDelegatingDatabase::CommitFault::LostAck;
            const auto pending                 = PrepareAirshipTransfer(core.id, transaction, source.placement, 136000);
            fixture.Track(pending);
            REQUIRE(pending.resultCode == AirshipSaveResult::Unknown);
            REQUIRE(pending.transaction.immutableRequest);
            const auto&                                result = *pending.transaction.immutableRequest;
            const bahamut::ipc::AirshipTransferContext context{ core.id, result.bookingId.words[0], result.bookingId.words[1], result.version, result.lastOperationId.words[0], result.lastOperationId.words[1] };
            session->airshipTravel                    = MapAirshipTravel{ context, MapAirshipTravelPhase::Held, LandingPlacement(result), pending.transaction };
            session->airshipTravel->transactionSource = source;
            session->airshipPendingHeld               = true;
            session->airshipInventoryStatus           = AirshipInventoryStatus::OutcomeUnknown;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, context);
            runtime.EndAllSessionsForPeerLoss();
            REQUIRE(runtime.Sessions().Contains(core.id));
            if (fault == "rollback movement" || fault == "live movement")
            {
                session->character->position.x = 432.125;
            }
            if (fault == "later saved movement")
            {
                REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x=? WHERE id=?", 321.25, core.id));
            }
            if (fault == "conflict")
            {
                REQUIRE(ClaimAirshipTransfer(core.id, TravelTransaction(result, AirshipOperationKind::PrepareTransfer), 136001).Succeeded());
            }
            if (fault == "read failure")
            {
                backend.readUnavailable = true;
            }
            if (fault == "no expectedResult")
            {
                session->airshipTravel->transactionSource.reset();
            }
            if (fault == "local owner")
            {
                ++session->registrationGeneration;
            }
            if (fault == "World owner")
            {
                ++session->worldRegistrationGeneration;
            }
            if (fault == "fence")
            {
                MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation + 1, context);
            }
            if (fault == "context")
            {
                ++session->airshipTravel->context.pendingVersion;
            }
            backend.afterCommit = [&]
            {
                if (fault == "transaction reentry")
                {
                    ++session->airshipTravel->transaction->immutableRequest->version;
                }
                if (fault == "booking reentry")
                {
                    ++session->airshipBooking->version;
                }
                if (fault == "placement reentry")
                {
                    session->character->position.x = 432.125;
                }
                if (fault == "World reentry")
                {
                    ++session->worldRegistrationGeneration;
                }
            };
            const auto writes    = backend.bookingWrites.load();
            const auto positions = backend.positionWrites.load();
            runtime.TickInventoryReload();
            REQUIRE(backend.bookingWrites.load() == writes);
            REQUIRE(backend.positionWrites.load() == positions);
            REQUIRE(Gil(*session->character) == paidGil);
            REQUIRE(runtime.ProcessDrainPendingSends(core.id).backendSends.empty());
            if (rollback)
            {
                REQUIRE_FALSE(session->airshipTravel);
                REQUIRE_FALSE(session->airshipPendingHeld);
                REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
                REQUIRE(session->airshipBooking->state == AirshipFinancialState::Booked);
                REQUIRE(session->character->position.x == (fault == "rollback movement" ? 432.125 : source.placement.position.x));
                REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
                REQUIRE(runtime.Movement().EnsureAirshipRecovered(core.id).Succeeded());
            }
            else
            {
                REQUIRE(session->airshipTravel);
                REQUIRE(session->airshipTravel->phase == MapAirshipTravelPhase::Held);
                REQUIRE(session->airshipPendingHeld);
                REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
                const bool applied = fault == "saved" || fault == "walked before Prepare" || fault == "later saved movement";
                REQUIRE(session->airshipTravel->transaction.has_value() == !applied);
                if (applied)
                {
                    REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
                    REQUIRE(session->airshipBooking->lastOperationId == pending.transaction.operationId);
                    REQUIRE(session->character->position.x == source.placement.position.x);
                }
                else
                {
                    REQUIRE(session->airshipTravel->transaction->operationId == pending.transaction.operationId);
                    REQUIRE(session->airshipTravel->transaction->immutableRequest);
                    REQUIRE(session->airshipBooking->state == AirshipFinancialState::Booked);
                    if (fault == "live movement" || fault == "placement reentry")
                    {
                        REQUIRE(session->character->position.x == 432.125);
                    }
                }
            }
            backend.readUnavailable = false;
            backend.afterCommit     = {};
            if (fault == "read failure")
            {
                runtime.TickInventoryReload();
                REQUIRE_FALSE(session->airshipTravel->transaction);
                REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
                REQUIRE(backend.bookingWrites.load() == writes);
            }
            if (rollback || fault == "saved")
            {
                runtime.RetryOwedSessionEnds();
                REQUIRE_FALSE(runtime.Sessions().Contains(fixture.Id()));
                REQUIRE(backend.bookingWrites.load() == writes);
                const auto saved = ReadAirshipOutcomeFenced(fixture.Id());
                REQUIRE(saved.Succeeded());
                REQUIRE(saved.booking->state == (rollback ? AirshipFinancialState::Booked : AirshipFinancialState::TransferPending));
            }
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship peer loss continues after exact travel resolution", "[map][airship][database][ipc]")
{
    bool landing       = false;
    bool automatic     = false;
    bool laterMovement = false;
    SECTION("ended World refusal waits for local reload")
    {
    }
    SECTION("landing continuation resolves its acceptance")
    {
        landing = true;
    }
    SECTION("reload tick resolves the attempted abort")
    {
        automatic = true;
    }
    SECTION("reload tick resolves the attempted acceptance")
    {
        automatic = true;
        landing   = true;
    }
    SECTION("reload tick applies current placement after abort")
    {
        automatic     = true;
        laterMovement = true;
    }
    SECTION("reload tick applies current placement after acceptance")
    {
        automatic     = true;
        landing       = true;
        laterMovement = true;
    }
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    const auto               loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    auto       core   = *loaded.character;
    const auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
    fixture.Track(booked);
    REQUIRE(booked.Succeeded());
    const AirshipPlacement origin{ core.currentZoneId, { 101.125, -7.25, 33.5, 1.75 }, 2 };
    const auto             pendingResult = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), origin, 136000);
    fixture.Track(pendingResult);
    REQUIRE(pendingResult.Succeeded());
    const auto                pending = *pendingResult.booking;
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        AirshipCallbackRuntime                      lua(catalog);
        SeededMapRuntime                            runtime(zones, lua);
        bahamut::tests::harness::ScopedMapEndpoint  channelFixture{ runtime };
        auto&                                       incoming = channelFixture;
        auto&                                       outgoing = channelFixture;
        channelFixture.AttachExisting();
        constexpr std::uint64_t start = 1'000'000;
        constexpr auto          loss  = start + bahamut::ipc::kIpcPeerTimeoutMillis;
        constexpr auto          retry = loss + bahamut::ipc::kIpcHeartbeatIntervalMillis;
        incoming.Receive(incoming.Encode(bahamut::ipc::Heartbeat{}));
        channelFixture.PumpIncoming(start);
        const bahamut::ipc::AirshipTransferContext context{
            core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1]
        };
        const auto failReadback = [&]
        {
            backend.beforePositionWrite = [&]
            {
                backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
                backend.afterCommit = [&]
                {
                    backend.readUnavailable = true;
                };
            };
        };
        bahamut::ipc::SessionBegin begin{ core.id, !landing, 0, 41 };
        if (landing)
        {
            begin.airshipTransfer = context;
            failReadback();
            REQUIRE(runtime.ProcessSessionBegin(begin).error == MapRuntimeError::CharacterSaveFailed);
        }
        else
        {
            REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
        }
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        channelFixture.AttachExisting();
        const auto               generation = session->registrationGeneration;
        bahamut::ipc::WorldError error{ core.id, bahamut::ipc::kWorldErrorZoneChangeAirshipRejected, generation, context };
        if (!landing)
        {
            session->airshipTravel                = MapAirshipTravel{ context, MapAirshipTravelPhase::Requested, LandingPlacement(pending), {}, true };
            session->character->position          = pending.quote.destinationExit;
            session->character->destinationZoneId = pending.quote.route.destinationZoneId;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, context);
            const auto request = runtime.Movement().CreateZoneChangeRequest(core.id, MakeDestination(pending.quote.route.destinationZoneId), context);
            REQUIRE(runtime.Movement().PublishZoneChangeRequest(request));
            error.requestId = request.requestId;
            failReadback();
            incoming.Receive(incoming.Encode(error));
            channelFixture.PumpIncoming(start);
        }
        REQUIRE(session->airshipTravel);
        REQUIRE(session->airshipTravel->transaction);
        REQUIRE(session->airshipTravel->transaction->immutableRequest);
        REQUIRE(backend.readUnavailable);
        const auto settledOperation = session->airshipTravel->transaction->operationId;
        backend.endSaves            = 0;
        channelFixture.TickPeerLiveness(loss);
        REQUIRE(runtime.Sessions().Contains(core.id));
        REQUIRE(backend.endSaves.load() == 0);

        backend.beforePositionWrite = {};
        backend.afterCommit         = {};
        backend.readUnavailable     = false;
        const auto travelWrites     = backend.bookingWrites.load();
        if (!automatic && !landing)
        {
            REQUIRE_FALSE(incoming.Receive(incoming.Encode(error)));
            REQUIRE(session->airshipTravel->transaction->operationId == settledOperation);
            automatic = true;
        }
        if (automatic)
        {
            session->pendingAirshipTransaction = session->airshipTravel->transaction;
            session->airshipInventoryStatus    = AirshipInventoryStatus::OutcomeUnknown;
            if (laterMovement)
            {
                REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x=? WHERE id=?", 432.125, core.id));
            }
            runtime.TickInventoryReload();
            REQUIRE_FALSE(session->pendingAirshipTransaction);
            REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
            if (laterMovement)
            {
                REQUIRE(session->character->position.x == 432.125);
            }
        }
        else
        {
            if (landing)
            {
                const auto packet = BuildLanguageCodePacket(core.id, 1);
                REQUIRE(packet);
                REQUIRE(ProcessClientPacket(runtime, *packet).Succeeded());
            }
            else
            {
                incoming.Receive(incoming.Encode(error));
                channelFixture.PumpIncoming(retry);
            }
        }
        REQUIRE(backend.bookingWrites.load() == travelWrites);
        REQUIRE(session->registrationGeneration == generation);
        REQUIRE(session->worldRegistrationGeneration == 41);
        REQUIRE_FALSE(session->airshipTravel);
        REQUIRE_FALSE(session->airshipPendingHeld);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        REQUIRE(session->airshipBooking->lastOperationId == settledOperation);
        const auto resolvedPosition = session->character->position;
        const auto bookingWrites    = backend.bookingWrites.load();
        incoming.Receive(incoming.Encode(bahamut::ipc::Heartbeat{}));
        channelFixture.PumpIncoming(retry);
        channelFixture.TickPeerLiveness(retry);
        REQUIRE_FALSE(runtime.Sessions().Contains(core.id));
        REQUIRE(backend.endSaves.load() == 3);
        REQUIRE(backend.bookingWrites.load() == bookingWrites);
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking->lastOperationId == settledOperation);
        REQUIRE(read.booking->state == (landing ? AirshipFinancialState::Arrived : AirshipFinancialState::RefundDue));
        REQUIRE(read.character->position.x == resolvedPosition.x);
        REQUIRE(read.character->position.y == resolvedPosition.y);
        REQUIRE(read.character->position.z == resolvedPosition.z);
        std::vector<std::uint8_t> bytes;
        while (outgoing.TryTakePublished(bytes))
        {
            REQUIRE_FALSE(bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes));
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship unknown travel holds only the matching End generation", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        bahamut::ipc::SessionBegin                  begin{ core.id, true };
        begin.worldRegistrationGeneration = 41;
        REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto generation = session->registrationGeneration;
        session->airshipTravel.emplace();
        session->airshipTravel->transaction = TravelTransaction(pending, AirshipOperationKind::MarkArrived);
        const auto operation                = session->airshipTravel->transaction->operationId;
        backend.operationCalls              = 0;
        bahamut::ipc::SessionEnd end{ core.id };
        end.worldRegistrationGeneration = 40;
        INFO("a stale End stays a successful no-op while a transaction is unknown");
        const auto stale = runtime.ProcessSessionEnd(end);
        REQUIRE(stale.Succeeded());
        REQUIRE(stale.backendSends.empty());
        end.worldRegistrationGeneration = 41;
        INFO("removing the unknown-transaction guard erases the owner and confirms End");
        const auto held = runtime.ProcessSessionEnd(end);
        REQUIRE(held.error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE(held.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
        REQUIRE(held.backendSends.empty());
        session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        REQUIRE(session->registrationGeneration == generation);
        REQUIRE(session->airshipTravel);
        REQUIRE(session->airshipTravel->transaction);
        REQUIRE(session->airshipTravel->transaction->operationId == operation);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        REQUIRE(backend.operationCalls.load() == 0);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship fenced End discards placement and releases after remaining saves", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        const auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto generation = session->registrationGeneration;
        auto       endedCore  = core;
        endedCore.position    = { 71.25, -3.5, 19.75, 0.5 };
        MapRuntimeAirshipTestAccess::InjectSlot(runtime, endedCore, generation);
        backend.positionWrites = 0;
        backend.endSaves       = 0;
        bool newerFence        = false;
        SECTION("successful End releases its fence")
        {
        }
        SECTION("failed play time retains its fence")
        {
            backend.failEndSave = 1;
        }
        SECTION("failed rest retains its fence")
        {
            backend.failEndSave = 2;
        }
        SECTION("failed status retains its fence")
        {
            backend.failEndSave = 3;
        }
        SECTION("old End cannot end a newer fence")
        {
            newerFence = true;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation + 1);
        }
        bahamut::ipc::SessionEnd end{ core.id };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;
        const auto result               = runtime.ProcessSessionEnd(end);
        INFO("removing End disposal leaves the injected slot despite the staging guard");
        REQUIRE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id).has_value() == newerFence);
        REQUIRE(backend.positionWrites.load() == 0);
        INFO("End must save play time, rest and status before releasing its matching fence");
        if (newerFence)
        {
            REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(backend.endSaves.load() == 0);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == generation + 1);
        }
        else if (backend.failEndSave.load() != 0)
        {
            REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(backend.endSaves.load() == backend.failEndSave.load());
            const auto fence = MapRuntimeAirshipTestAccess::Fence(runtime, core.id);
            REQUIRE(fence);
            REQUIRE(fence->registrationGeneration == generation);
            const auto fixedPlayTime = MapRuntimeAirshipTestAccess::RetainedEndPlayTime(runtime, core.id);
            REQUIRE(fixedPlayTime);
            if (backend.failEndSave.load() == 2)
            {
                // The playtime write succeeded before rest failed; retry cannot count logout time.
                std::this_thread::sleep_for(std::chrono::milliseconds(1100));
            }
            const auto failedStage = backend.failEndSave.load();
            backend.failEndSave    = 0;
            backend.endSaves       = 0;
            const auto retry       = runtime.ProcessSessionEnd(end);
            REQUIRE(retry.Succeeded());
            REQUIRE(backend.endSaves.load() == 4 - failedStage);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            const auto saved = LoadCharacterCore(core.id);
            REQUIRE(saved.Succeeded());
            REQUIRE(saved.character->playTime == *fixedPlayTime);
        }
        else
        {
            REQUIRE(result.Succeeded());
            REQUIRE(backend.endSaves.load() == 3);
            REQUIRE(result.backendSends.size() == 1);
            REQUIRE(std::holds_alternative<bahamut::ipc::SessionEndConfirm>(result.backendSends.front()));
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id).has_value() == newerFence);
            if (newerFence)
            {
                REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == generation + 1);
            }
        }
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.booking->version == pending.version);
        REQUIRE(read.booking->lastOperationId == pending.lastOperationId);
        REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(read.character);
        RequirePlaced(*read.character, { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn });
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship refused fenced End retains no planless owner", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    CharacterCore            core;
    static_cast<void>(PreparePendingAdmission(fixture, *catalog, core));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto generation = session->registrationGeneration;
        MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation);
        bahamut::ipc::SessionEnd end{ core.id };
        end.worldRegistrationGeneration = session->worldRegistrationGeneration;

        // The registry refuses this End before planning, with no medicine record to settle.
        session->cleanseMedicinePending = true;
        INFO("a registry refusal keeps the session and its fence");
        REQUIRE(runtime.ProcessSessionEnd(end).error != MapRuntimeError::None);
        REQUIRE(runtime.Sessions().GetSession(core.id));
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));

        INFO("the refused End leaves no retained owner, so the same End can retry and end the session");
        runtime.Sessions().GetSession(core.id)->cleanseMedicinePending = false;
        REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
        REQUIRE_FALSE(runtime.Sessions().GetSession(core.id));
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship absent End persists a failed session-end save before confirming", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    // A normal character: a pending booking would fence the position and skip the write.
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    auto                     loaded = LoadCharacterCore(fixture.Id());
    REQUIRE(loaded.Succeeded());
    const auto                core = *loaded.character;
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        constexpr std::uint64_t                     worldGeneration = 1;
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true, 0, worldGeneration }).Succeeded());
        bahamut::ipc::SessionEnd first{ core.id };
        first.worldRegistrationGeneration = worldGeneration;
        REQUIRE(runtime.ProcessSessionEnd(first).Succeeded());
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true, 0, worldGeneration }).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        INFO("Map and World counters are independent; comparing them skips the retry");
        REQUIRE(session->registrationGeneration > worldGeneration);
        session->character->position = { 71.25, -3.5, 19.75, 0.5 };
        const auto savedX            = session->character->position.x;
        backend.positionWrites       = 0;

        bahamut::ipc::SessionEnd end{ core.id };
        end.worldRegistrationGeneration = worldGeneration;
        INFO("removing the absent-path save lets a failed session-end save confirm and be lost");
        backend.failPositionWrite = true;
        const auto held           = runtime.ProcessSessionEnd(end);
        REQUIRE(held.error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE_FALSE(runtime.Sessions().Contains(core.id));
        REQUIRE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));

        const auto released = runtime.ProcessSessionEnd(end);
        REQUIRE(released.Succeeded());
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));
        REQUIRE(backend.positionWrites.load() == 2);
        const auto saved = LoadCharacterCore(core.id);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character->position.x == savedX);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship End drops scoped requests before IPC egress", "[map][airship][database][ipc]")
{
    ActiveMapSettingsScope settings;
    auto                   fixture = bahamut::test::TestChar::Create(MakeCharacter());
    auto                   zones   = MakeZoneRegistry();
    AirshipCallbackRuntime lua(nullptr);
    SeededMapRuntime       runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.CharacterId(), true }).Succeeded());
    bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
    auto&                                      outgoing = channelFixture;
    channelFixture.AttachExisting();
    const auto* session = runtime.Sessions().GetSession(fixture.CharacterId());
    REQUIRE(session);
    const auto                                 id              = session->sessionId;
    const auto                                 generation      = session->registrationGeneration;
    const auto                                 worldGeneration = session->worldRegistrationGeneration;
    const bahamut::ipc::AirshipTransferContext owner{ id, 1, 2, 3, 4, 5 };
    const auto                                 request     = runtime.Movement().CreateZoneChangeRequest(id, { 24002, 1, 9.0F, 8.0F, 7.0F, 1.5F });
    auto                                       replacement = request;
    ++replacement.sessionGeneration;
    auto other = request;
    ++other.sessionId;
    MapRuntimeAirshipTestAccess::QueueBackend(runtime, id, replacement);
    MapRuntimeAirshipTestAccess::QueueBackend(runtime, id, other);
    MapRuntimeAirshipTestAccess::QueueBackend(runtime, id, bahamut::ipc::Heartbeat{});
    MapRuntimeAirshipTestAccess::QueueBackend(runtime, id + 10, request);
    MapRuntimeResult older;
    older.backendSends.push_back(request);
    const MapRuntime::QueuedZoneRequestScope olderScope(runtime, older);
    bool                                     drained = false;
    SECTION("earlier drained window")
    {
        drained = true;
        MapRuntimeAirshipTestAccess::QueueBackend(runtime, id, request);
    }
    SECTION("current stream result")
    {
        lua.onEventStart = [&](MapSession& current, std::uint32_t zone)
        {
            MapLuaRuntimeStatus status;
            status.hook              = MapLuaHookKind::Event;
            status.executed          = true;
            status.sessionId         = id;
            status.characterId       = current.ActorId();
            status.sessionGeneration = generation;
            status.zoneId            = zone;
            MapLuaRuntimeAction change;
            change.kind                = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
            change.actorId             = id;
            change.destinationZoneId   = 24002;
            change.spawnType           = 1;
            change.destinationPosition = { 9.0, 8.0, 7.0, 1.5 };
            status.runtimeActions.push_back(change);
            return status;
        };
    }
    auto                              event = BuildEventStartPacket(id, id, kEventOwnerActorId, 0, 0, 2, "queuedDrop", { 0x0F });
    const std::array<std::uint8_t, 4> payload{};
    auto                              ping = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping), id, payload);
    REQUIRE(event);
    REQUIRE(ping);
    const auto stream = MakeStream(drained ? std::vector{ *ping } : std::vector{ *event, *ping });
    REQUIRE(stream);
    bool                    ended = false;
    QueuedRequestProbeScope probeScope;
    QueuedRequestProbe::observe = [&](bool outbound)
    {
        if (!outbound || ended)
        {
            return;
        }
        ended         = true;
        auto* current = runtime.Sessions().GetSession(id);
        REQUIRE(current);
        current->airshipTravel.emplace();
        current->airshipTravel->context = owner;
        current->airshipTravel->phase   = MapAirshipTravelPhase::Requested;
        MapRuntimeAirshipTestAccess::Install(runtime, id, generation, owner);
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation));
        channelFixture.Deliver(bahamut::ipc::SessionEnd{ id, request.destination, worldGeneration, owner, request.requestId });
        REQUIRE_FALSE(runtime.Movement().HasQueuedZoneRequest(id, generation));
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, generation + 1));
        REQUIRE(runtime.Movement().HasQueuedZoneRequest(id + 1, generation));
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, id));
    };
    channelFixture.Deliver(bahamut::ipc::ClientPacketRelay{ id, *stream });
    REQUIRE(ended);
    REQUIRE(older.backendSends.empty());
    REQUIRE(runtime.ProcessDrainPendingSends(id + 10).backendSends.empty());
    std::vector<std::uint8_t> bytes;
    unsigned                  confirmations = 0, survivingRequests = 0, heartbeats = 0;
    while (outgoing.TryTakePublished(bytes))
    {
        if (const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionEndConfirm>(bytes))
        {
            REQUIRE(confirm->errorCode == 0);
            REQUIRE(confirm->airshipTransfer == owner);
            ++confirmations;
        }
        if (const auto sent = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::WorldRequestZoneChange>(bytes))
        {
            REQUIRE((sent->sessionId != id || sent->sessionGeneration != generation));
            ++survivingRequests;
        }
        if (bahamut::tests::harness::EnvelopeBody<bahamut::ipc::Heartbeat>(bytes))
        {
            ++heartbeats;
        }
    }
    REQUIRE(confirmations == 1);
    INFO("unowned replacement requests survive scoped drop but cannot publish");
    REQUIRE(survivingRequests == 0);
    REQUIRE(heartbeats == 1);
}

TEST_CASE("Airship fenced landing refuses before applying the save state", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        FakeMapLuaRuntime                           lua;
        SeededMapRuntime                            runtime(zones, lua);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        session->character->destinationZoneId      = pending.quote.route.destinationZoneId;
        session->character->destinationSpawnType   = kAirshipLandingSpawnType;
        session->character->position               = pending.quote.destinationExit;
        session->character->currentPrivateArea     = "PrivateAreaAirshipTest";
        session->character->currentPrivateAreaType = 3;
        session->character->contentReturn          = CharacterContentReturn{ core.currentZoneId, { -12.5, 4.0, 88.25, -0.5 } };
        SECTION("held Pending")
        {
        }
        SECTION("owned Landing refuses a different admitted private placement")
        {
            session->airshipTravel.emplace();
            session->airshipTravel->phase   = MapAirshipTravelPhase::Landing;
            session->airshipTravel->context = {
                core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1]
            };
            session->airshipTravel->landing = LandingPlacement(pending);
            session->airshipPendingHeld     = false;
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, session->registrationGeneration, session->airshipTravel->context);
        }
        const auto before      = *session;
        backend.positionWrites = 0;
        auto packet            = BuildLanguageCodePacket(core.id, 1);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(runtime, *packet);
        INFO("omitting or moving the guard past the state helper changes the pre-save transfer tuple");
        REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE(session->needsZoneIn == before.needsZoneIn);
        REQUIRE(session->zoneId == before.zoneId);
        REQUIRE(session->character->currentZoneId == before.character->currentZoneId);
        REQUIRE(session->character->destinationZoneId == before.character->destinationZoneId);
        REQUIRE(session->character->destinationSpawnType == before.character->destinationSpawnType);
        REQUIRE(session->character->position.x == before.character->position.x);
        REQUIRE(session->character->position.y == before.character->position.y);
        REQUIRE(session->character->position.z == before.character->position.z);
        REQUIRE(session->character->position.rotation == before.character->position.rotation);
        REQUIRE(session->character->currentPrivateArea == before.character->currentPrivateArea);
        REQUIRE(session->character->currentPrivateAreaType == before.character->currentPrivateAreaType);
        REQUIRE(session->character->currentContentInstanceId == before.character->currentContentInstanceId);
        REQUIRE(session->character->contentReturn.has_value() == before.character->contentReturn.has_value());
        REQUIRE(session->character->contentReturn->zoneId == before.character->contentReturn->zoneId);
        REQUIRE(session->character->contentReturn->position.x == before.character->contentReturn->position.x);
        REQUIRE(session->character->contentReturn->position.y == before.character->contentReturn->position.y);
        REQUIRE(session->character->contentReturn->position.z == before.character->contentReturn->position.z);
        REQUIRE(session->character->contentReturn->position.rotation == before.character->contentReturn->position.rotation);
        REQUIRE(session->zoneInArrivalCount == before.zoneInArrivalCount);
        REQUIRE(std::none_of(lua.calls.begin(), lua.calls.end(), [](const auto& call)
                             {
                                 return call.hook == MapLuaHookKind::OnZoneIn || call.hook == MapLuaHookKind::OnLogin;
                             }));
        REQUIRE_FALSE(session->zoneInComplete);
        REQUIRE(result.zoneInClientSendSegments.empty());
        REQUIRE(result.backendSends.empty());
        REQUIRE(backend.positionWrites.load() == 0);
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.booking->version == pending.version);
        REQUIRE(read.booking->lastOperationId == pending.lastOperationId);
        REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(read.character);
        RequirePlaced(*read.character, { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn });
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship definitive World refusal couples origin and refund authority", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const std::string fault : { "none", "generic", "ambiguous", "character", "booking0", "booking1", "version", "operation0", "operation1", "generation", "unsent", "phase", "fence", "origin", "origin zone", "origin private", "origin content", "jail", "content", "queued", "old queued", "position", "booking", "rollback", "lost", "readback", "readback movement", "replacement", "live movement", "later movement", "arrived", "context reentry" })
    {
        INFO(fault);
        AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
        auto                     loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto core   = *loaded.character;
        auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
        fixture.Track(booked);
        REQUIRE(booked.Succeeded());
        AirshipPlacement origin{ core.currentZoneId, { 101.125, -7.25, 33.5, 1.75 }, 2 };
        if (fault == "origin private")
        {
            origin.privateArea     = "PrivateAreaAirshipTest";
            origin.privateAreaType = 3;
        }
        if (fault == "origin content")
        {
            origin.contentReturn = CharacterContentReturn{ core.currentZoneId, core.position };
        }
        auto preparation = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), origin, 136000);
        fixture.Track(preparation);
        REQUIRE(preparation.Succeeded());
        const auto                pending = *preparation.booking;
        AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
            AirshipCallbackRuntime                      lua(catalog);
            SeededMapRuntime                            runtime(zones, lua);
            REQUIRE(runtime.ProcessSessionBegin({ core.id, true, 0, 41 }).Succeeded());
            auto* session = runtime.Sessions().GetSession(core.id);
            REQUIRE(session);
            const auto                                 generation = session->registrationGeneration;
            const bahamut::ipc::AirshipTransferContext context{ core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
            session->airshipTravel                = MapAirshipTravel{ context, MapAirshipTravelPhase::Requested, LandingPlacement(pending), {}, true };
            session->airshipBooking               = pending;
            session->airshipPendingHeld           = true;
            session->character->position          = pending.quote.destinationExit;
            session->character->destinationZoneId = pending.quote.route.destinationZoneId;
            session->pendingZoneTransferOrigin    = MapPendingZoneTransferOrigin{ origin.position, 0, origin.spawnType };
            MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation, context);
            MapRuntimeAirshipTestAccess::InjectSlot(runtime, *session->character, generation);
            const auto request = runtime.Movement().CreateZoneChangeRequest(core.id, MakeDestination(pending.quote.route.destinationZoneId), context);
            REQUIRE(runtime.Movement().PublishZoneChangeRequest(request));
            bahamut::ipc::WorldError error{ core.id, bahamut::ipc::kWorldErrorZoneChangeAirshipRejected, generation, context, request.requestId };
            if (fault == "generic")
            {
                error.errorCode       = bahamut::ipc::kWorldErrorZoneChangeMissingRoute;
                error.airshipTransfer = {};
            }
            if (fault == "ambiguous")
            {
                error.errorCode = bahamut::ipc::kWorldErrorZoneChangeAirshipRefused;
            }
            if (fault == "character")
            {
                ++error.airshipTransfer.characterId;
            }
            if (fault == "booking0")
            {
                ++error.airshipTransfer.bookingIdWord0;
            }
            if (fault == "booking1")
            {
                ++error.airshipTransfer.bookingIdWord1;
            }
            if (fault == "version")
            {
                ++error.airshipTransfer.pendingVersion;
            }
            if (fault == "operation0")
            {
                ++error.airshipTransfer.pendingOperationIdWord0;
            }
            if (fault == "operation1")
            {
                ++error.airshipTransfer.pendingOperationIdWord1;
            }
            if (fault == "generation")
            {
                ++error.sessionGeneration;
            }
            if (fault == "unsent")
            {
                session->airshipTravel->requestSent = false;
            }
            if (fault == "phase")
            {
                session->airshipTravel->phase = MapAirshipTravelPhase::Held;
            }
            if (fault == "fence")
            {
                MapRuntimeAirshipTestAccess::Install(runtime, core.id, generation + 1, context);
            }
            if (fault == "origin")
            {
                session->airshipBooking->originStatus = AirshipOriginStatus::Malformed;
            }
            if (fault == "origin zone")
            {
                zones = MakeZoneRegistry({ pending.quote.route.destinationZoneId });
            }
            if (fault == "jail")
            {
                session->character->jailOrigin = CharacterJailOrigin{ core.currentZoneId, core.position, 1 };
            }
            if (fault == "content")
            {
                session->character->currentContentInstanceId = 1;
            }
            if (fault == "queued" || fault == "old queued")
            {
                MapRuntimeAirshipTestAccess::QueueBackend(runtime, core.id, bahamut::ipc::WorldRequestZoneChange{ core.id, {}, fault == "old queued" ? generation - 1 : generation, {} });
            }
            if (fault == "arrived")
            {
                REQUIRE(AcceptAirshipArrival(core.id, TravelTransaction(pending, AirshipOperationKind::MarkArrived), LandingPlacement(pending), 136001).Succeeded());
            }
            backend.positionWrites      = 0;
            bool retained               = false;
            backend.beforePositionWrite = [&]
            {
                if (fault == "position")
                {
                    backend.failPositionWrite = true;
                }
                if (fault == "booking")
                {
                    backend.failBookingWrite = true;
                }
                if (fault == "rollback")
                {
                    backend.commitFault = AirshipDelegatingDatabase::CommitFault::Refuse;
                }
                if (fault == "lost" || fault == "readback" || fault == "readback movement")
                {
                    backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
                }
                if (fault == "context reentry")
                {
                    ++session->airshipTravel->context.pendingVersion;
                }
                backend.afterCommit = [&]
                {
                    retained = session->airshipTravel && session->airshipTravel->transaction && session->airshipTravel->transaction->immutableRequest &&
                               session->airshipTravel->transaction->immutableRequest->state == AirshipFinancialState::RefundDue;
                    if (fault == "readback" || fault == "readback movement")
                    {
                        backend.readUnavailable = true;
                    }
                    if (fault == "replacement")
                    {
                        ++session->registrationGeneration;
                        MapRuntimeAirshipTestAccess::Install(runtime, core.id, session->registrationGeneration, context);
                    }
                    if (fault == "replacement" || fault == "live movement")
                    {
                        session->character->position.x = 432.125;
                    }
                    if (fault == "later movement")
                    {
                        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x=? WHERE id=?", 432.125, core.id));
                    }
                };
            };
            const auto result = runtime.Movement().ProcessWorldError(error);
            REQUIRE(result.clientSends.empty());
            const bool saved    = fault == "none" || fault == "lost" || fault == "readback" || fault == "readback movement" || fault == "replacement" || fault == "live movement" || fault == "later movement";
            const bool released = fault == "none" || fault == "lost" || fault == "later movement";
            REQUIRE(session->airshipPendingHeld == !released);
            REQUIRE(session->pendingZoneTransferOrigin.has_value() == !released);
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id).has_value() == !released);
            if (saved)
            {
                REQUIRE(retained);
            }
            backend.beforePositionWrite = {};
            backend.afterCommit         = {};
            backend.readUnavailable     = false;
            if (fault == "readback movement")
            {
                session->character->position.x = 432.125;
                REQUIRE(runtime.Movement().ProcessWorldError(error).clientSends.empty());
                REQUIRE(session->character->position.x == 432.125);
                REQUIRE(session->airshipPendingHeld);
            }
            if (fault == "readback")
            {
                REQUIRE(runtime.Movement().ProcessWorldError(error).clientSends.empty());
                REQUIRE_FALSE(session->airshipPendingHeld);
                REQUIRE(backend.positionWrites.load() == 1);
            }
            const auto read = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(read.Succeeded());
            REQUIRE(read.booking->state == (saved ? AirshipFinancialState::RefundDue : fault == "arrived" ? AirshipFinancialState::Arrived
                                                                                                          : AirshipFinancialState::TransferPending));
            if (!saved && fault != "arrived")
            {
                RequirePlaced(*read.character, { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn });
            }
            if (fault == "live movement")
            {
                REQUIRE(runtime.Movement().ProcessWorldError(error).clientSends.empty());
                REQUIRE(session->character->position.x == 432.125);
                REQUIRE(session->airshipPendingHeld);
            }
            if (released || fault == "readback")
            {
                REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));
                REQUIRE(session->character->position.x == read.character->position.x);
                REQUIRE(read.character->position.x == (fault == "later movement" ? 432.125 : origin.position.x));
                REQUIRE(read.character->destinationZoneId == 0);
                session->character->position.x = 876.25;
                REQUIRE(runtime.Movement().ProcessWorldError(error).clientSends.empty());
                REQUIRE(session->character->position.x == 876.25);
                REQUIRE(runtime.Movement().TryRefundAirship(core.id, 136002).Succeeded());
                REQUIRE(runtime.Movement().TryRefundAirship(core.id, 136003).error == AirshipBookingError::StaleBooking);
            }
            else
            {
                REQUIRE(runtime.Movement().TryRefundAirship(core.id, 136002).error == AirshipBookingError::ResyncRequired);
            }
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship runtime landing reconciles the coupled save before publication", "[map][airship][database]")
{
    enum class Fault
    {
        None,
        Position,
        Booking,
        Rollback,
        LostAck,
        Unavailable,
        LaterMovement,
        UnservedMovement,
        LiveMovement,
        Context,
        Replacement,
        Hook,
        Redirect
    };
    Fault fault = Fault::None;
    SECTION("saved")
    {
    }
    SECTION("position rollback")
    {
        fault = Fault::Position;
    }
    SECTION("booking rollback")
    {
        fault = Fault::Booking;
    }
    SECTION("save rollback")
    {
        fault = Fault::Rollback;
    }
    SECTION("lost save reply")
    {
        fault = Fault::LostAck;
    }
    SECTION("unavailable readback recovers from the retained transaction")
    {
        fault = Fault::Unavailable;
    }
    SECTION("readback applies later movement without replaying landing or reporting a save failure")
    {
        fault = Fault::LaterMovement;
    }
    SECTION("readback applies a zone this map does not serve")
    {
        fault = Fault::UnservedMovement;
    }
    SECTION("changed context before save")
    {
        fault = Fault::Context;
    }
    SECTION("newer movement in the same registration is not overwritten")
    {
        fault = Fault::LiveMovement;
    }
    SECTION("replacement after save")
    {
        fault = Fault::Replacement;
    }
    SECTION("postaccept hook failure")
    {
        fault = Fault::Hook;
    }
    SECTION("postaccept hook redirects")
    {
        fault = Fault::Redirect;
    }

    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry(fault == Fault::UnservedMovement ? std::vector<std::uint32_t>{ pending.quote.route.destinationZoneId } : std::vector<std::uint32_t>{ core.currentZoneId, pending.quote.route.destinationZoneId });
        AirshipCallbackRuntime                      lua(catalog);
        SeededMapRuntime                            runtime(zones, lua);
        bool                                        redirected = false;
        lua.onPlayerHook                                       = [&](MapLuaHookKind hook, MapSession& current, std::uint32_t zone)
        {
            MapLuaRuntimeStatus status;
            status.hook              = hook;
            status.executed          = true;
            status.sessionId         = current.sessionId;
            status.characterId       = current.ActorId();
            status.sessionGeneration = current.registrationGeneration;
            status.zoneId            = zone;
            if (hook == MapLuaHookKind::OnZoneIn)
            {
                REQUIRE(current.airshipBooking->state == AirshipFinancialState::Arrived);
                REQUIRE_FALSE(current.airshipPendingHeld);
                REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
                if (fault == Fault::Hook)
                {
                    status.error = MapLuaRuntimeError::HookFailed;
                }
                if (fault == Fault::Redirect && !std::exchange(redirected, true))
                {
                    MapLuaRuntimeAction action;
                    action.kind                = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
                    action.actorId             = core.id;
                    action.destinationZoneId   = core.currentZoneId;
                    action.destinationPosition = core.position;
                    action.spawnType           = 1;
                    status.runtimeActions.push_back(action);
                }
            }
            return status;
        };
        bahamut::ipc::SessionBegin begin{ core.id, false };
        begin.worldRegistrationGeneration = 41;
        begin.airshipTransfer             = { core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
        if (fault == Fault::Unavailable)
        {
            begin.requestId = { 71, 81 };
        }
        bool retainedBeforeCommit   = false;
        backend.beforePositionWrite = [&]
        {
            if (fault == Fault::Position)
            {
                backend.failPositionWrite = true;
            }
            if (fault == Fault::Booking)
            {
                backend.failBookingWrite = true;
            }
            if (fault == Fault::Rollback)
            {
                backend.commitFault = AirshipDelegatingDatabase::CommitFault::Refuse;
            }
            if (fault == Fault::LostAck || fault == Fault::Unavailable)
            {
                backend.commitFault = AirshipDelegatingDatabase::CommitFault::LostAck;
            }
            if (fault == Fault::Context)
            {
                ++runtime.Sessions().GetSession(core.id)->airshipTravel->context.pendingVersion;
            }
            backend.afterCommit = [&]
            {
                auto* live           = runtime.Sessions().GetSession(core.id);
                retainedBeforeCommit = live && live->airshipTravel && live->airshipTravel->transaction &&
                                       live->airshipTravel->transaction->immutableRequest &&
                                       live->airshipTravel->transaction->immutableRequest->state == AirshipFinancialState::Arrived;
                if (fault == Fault::Unavailable)
                {
                    backend.readUnavailable = true;
                }
                if (fault == Fault::Replacement)
                {
                    ++live->registrationGeneration;
                    live->character->position.x = 432.125;
                    live->pendingZoneIn->zoneId = core.currentZoneId;
                    MapRuntimeAirshipTestAccess::Install(runtime, core.id, live->registrationGeneration, live->airshipTravel->context);
                }
                if (fault == Fault::LaterMovement)
                {
                    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x=? WHERE id=?", 432.125, core.id));
                }
                if (fault == Fault::UnservedMovement)
                {
                    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara SET position_x=?, destination_zone_id=?, current_zone_id=? WHERE id=?", 432.125, core.currentZoneId, core.currentZoneId, core.id));
                }
                if (fault == Fault::LiveMovement)
                {
                    live->character->position.x = 432.125;
                }
            };
        };
        const bahamut::ipc::IpcScope scope{ bahamut::ipc::MessageScope::Session, begin.sessionId, begin.worldRegistrationGeneration, 1, bahamut::tests::harness::ScopedIpcFixture::Nonce(3) };
        const auto                   result  = runtime.ProcessSessionBegin(begin, scope);
        auto*                        session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const bool rolledBack = fault == Fault::Position || fault == Fault::Booking || fault == Fault::Rollback || fault == Fault::Context;
        const bool held       = rolledBack || fault == Fault::Unavailable || fault == Fault::Replacement || fault == Fault::LiveMovement;
        if (fault == Fault::LaterMovement)
        {
            // The arrival saved and the readback applied the moved placement. The stale
            // plan is dropped and the zone-in is planned again from the applied placement.
            REQUIRE(result.error == MapRuntimeError::None);
            REQUIRE(result.characterRepositoryError == CharacterRepositoryError::None);
            REQUIRE(result.zoneInPlans.size() == 1);
            REQUIRE(result.zoneInPlans.back().Succeeded());
            REQUIRE(result.zoneInPlans.back().sessionId == session->sessionId);
            // The admitted Begin owes World its confirm and requests no zone change.
            REQUIRE(result.backendSends.size() == 1);
            const auto* confirm = std::get_if<bahamut::ipc::SessionBeginConfirm>(&result.backendSends.front());
            REQUIRE(confirm);
            REQUIRE(confirm->errorCode == 0);
            REQUIRE(session->character->position.x == 432.125);
            // One arrival: the discarded plan leaves no hook run and no instance update behind.
            REQUIRE(session->zoneInArrivalCount == 1);
            REQUIRE(session->instanceUpdateCount == 2);
            std::size_t positions = 0;
            for (const auto& packet : result.zoneInClientSends)
            {
                // Zone-in also spawns system actors with their own positions.
                if (packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetActorPosition) &&
                    packet.header.sourceId == session->sessionId)
                {
                    ++positions;
                    REQUIRE(ReadFloat32At(packet.payload, 8) == 432.125F);
                }
            }
            REQUIRE(positions == 1);
            // The replacement arrival awaits the client's completion on this registration.
            REQUIRE(session->pendingZoneIn);
            REQUIRE(session->pendingZoneIn->zoneId == session->character->EffectiveZoneId());
            REQUIRE_FALSE(session->zoneInComplete);
        }
        else if (fault == Fault::UnservedMovement)
        {
            // Another map serves the applied placement. The booking stays Arrived and the
            // saved row holds that placement, so this dispatch fails and login places it later.
            REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(result.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
            REQUIRE(result.zoneInPlans.empty());
            REQUIRE(result.zoneInClientSends.empty());
            for (const auto& sent : result.backendSends)
            {
                REQUIRE_FALSE(std::holds_alternative<bahamut::ipc::WorldRequestZoneChange>(sent));
            }
            const auto saved = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(saved.Succeeded());
            REQUIRE(saved.booking->state == AirshipFinancialState::Arrived);
            REQUIRE(saved.character->EffectiveZoneId() == core.currentZoneId);
            REQUIRE(saved.character->position.x == 432.125);
            REQUIRE_FALSE(session->pendingZoneIn);
            REQUIRE(session->zoneInArrivalCount == 0);
        }
        else if (held)
        {
            REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
            REQUIRE(result.clientSends.empty());
            REQUIRE(result.zoneInClientSends.empty());
            REQUIRE(result.zoneInClientSendSegments.empty());
            REQUIRE(result.backendSends.empty());
            REQUIRE(session->zoneInArrivalCount == 0);
        }
        else if (fault == Fault::Hook)
        {
            REQUIRE_FALSE(result.Succeeded());
            REQUIRE(session->zoneInArrivalCount >= 1);
        }
        else
        {
            REQUIRE(result.Succeeded());
            REQUIRE(session->zoneInArrivalCount >= 1);
        }
        REQUIRE(session->airshipPendingHeld == held);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id).has_value() == held);
        REQUIRE(session->airshipTravel.has_value() == held);
        if (!rolledBack)
        {
            REQUIRE(retainedBeforeCommit);
        }
        if (fault == Fault::Unavailable)
        {
            REQUIRE(session->airshipTravel->transaction->immutableRequest);
            REQUIRE(runtime.Movement().TryRefundAirship(core.id, 136001).error == AirshipBookingError::ResyncRequired);
            backend.readUnavailable = false;
            const auto generation   = session->registrationGeneration;
            runtime.TickInventoryReload();
            REQUIRE(session->registrationGeneration == generation);
            REQUIRE(session->incomingZoneAdmissionSucceeded);
            REQUIRE(session->zoneInArrivalCount >= 1);
            bahamut::tests::harness::ScopedMapEndpoint channelFixture{ runtime };
            auto&                                      outgoing = channelFixture;
            channelFixture.AttachExisting();
            channelFixture.Deliver(bahamut::ipc::MapDrainPendingSends{ core.id });
            bool                      confirmed = false;
            std::vector<std::uint8_t> bytes;
            while (outgoing.TryTakePublished(bytes))
            {
                if (const auto confirm = bahamut::tests::harness::EnvelopeBody<bahamut::ipc::SessionBeginConfirm>(bytes))
                {
                    REQUIRE(confirm->requestId == begin.requestId);
                    REQUIRE(confirm->airshipTransfer == begin.airshipTransfer);
                    REQUIRE(confirm->errorCode == 0);
                    confirmed = true;
                }
            }
            REQUIRE(confirmed);
            REQUIRE_FALSE(session->airshipPendingHeld);
            REQUIRE_FALSE(session->airshipTravel);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
            // Resumed transfer saves current placement once without repeating the coupled Accept.
            REQUIRE(backend.positionWrites.load() == 2);
        }
        backend.afterCommit = {};
        const auto read     = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.character);
        REQUIRE(read.booking->state == (rolledBack ? AirshipFinancialState::TransferPending : AirshipFinancialState::Arrived));
        REQUIRE(read.booking->version == pending.version + (rolledBack ? 0 : 1));
        if (rolledBack)
        {
            REQUIRE(read.character->currentZoneId == core.currentZoneId);
            REQUIRE(read.character->position.x == core.position.x);
        }
        else if (fault != Fault::Replacement && fault != Fault::LiveMovement)
        {
            REQUIRE(runtime.Movement().EnsureAirshipRecovered(core.id).Succeeded());
            REQUIRE(runtime.Movement().TryRefundAirship(core.id, 136002).error == AirshipBookingError::StaleBooking);
            REQUIRE(runtime.Movement().CancelAirshipBeforeTravel(core.id, read.booking->bookingId, read.booking->version, 136002).error == AirshipBookingError::StaleBooking);
            REQUIRE(session->character->position.x == read.character->position.x);
            REQUIRE(session->airshipBooking->state == AirshipFinancialState::Arrived);
            REQUIRE_FALSE(session->zoneInComplete);
            const auto writes = backend.positionWrites.load();
            const auto packet = BuildLanguageCodePacket(core.id, 1);
            REQUIRE(packet);
            // A new dispatch may save the current position, but cannot repeat Accept.
            (void)ProcessClientPacket(runtime, *packet);
            const auto repeated = ReadAirshipOutcomeFenced(core.id);
            REQUIRE(repeated.Succeeded());
            REQUIRE(repeated.booking->version == read.booking->version);
            REQUIRE(repeated.character->position.x == read.character->position.x);
            REQUIRE(backend.positionWrites.load() <= writes + 1);
        }
        else
        {
            REQUIRE(session->character->position.x == 432.125);
            REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
            if (fault == Fault::Replacement)
            {
                REQUIRE(session->pendingZoneIn);
                REQUIRE(session->pendingZoneIn->zoneId == core.currentZoneId);
            }
            REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id)->registrationGeneration == session->registrationGeneration);
        }
        if (fault == Fault::Unavailable)
        {
            const bahamut::ipc::SessionEnd ending{ core.id, {}, begin.worldRegistrationGeneration, begin.airshipTransfer, begin.requestId };
            auto                           wrong = ending;
            ++wrong.airshipTransfer.pendingVersion;
            REQUIRE(runtime.ProcessSessionEnd(wrong).error == MapRuntimeError::PacketProcessorFailed);
            REQUIRE(runtime.ProcessSessionBegin(begin).error == MapRuntimeError::None);
            const auto endResult = runtime.ProcessSessionEnd(ending);
            REQUIRE(endResult.error == MapRuntimeError::None);
            REQUIRE_FALSE(runtime.Sessions().Contains(core.id));
            REQUIRE(runtime.ProcessSessionBegin(begin).error == MapRuntimeError::PacketProcessorFailed);
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship rolled back landing clears the transaction and retries with a fresh operation", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        AirshipCallbackRuntime                      lua(catalog);
        SeededMapRuntime                            runtime(zones, lua);
        bahamut::ipc::SessionBegin                  begin{ core.id, false };
        begin.worldRegistrationGeneration = 41;
        begin.airshipTransfer             = { core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
        AirshipOperationId firstTransactionId;
        backend.beforePositionWrite = [&]
        {
            firstTransactionId        = runtime.Sessions().GetSession(core.id)->airshipTravel->transaction->operationId;
            backend.failPositionWrite = true;
        };
        const auto result  = runtime.ProcessSessionBegin(begin);
        auto*      session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE(firstTransactionId.Valid());
        // The proven rollback releases only the transaction; the hold and fence stay.
        REQUIRE(session->airshipTravel);
        REQUIRE_FALSE(session->airshipTravel->transaction);
        REQUIRE_FALSE(session->airshipTravel->transactionSource);
        REQUIRE(session->airshipTravel->phase == MapAirshipTravelPhase::Landing);
        REQUIRE(session->airshipPendingHeld);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        const auto rolledBack = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(rolledBack.Succeeded());
        REQUIRE(rolledBack.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(rolledBack.booking->version == pending.version);
        REQUIRE(rolledBack.booking->lastOperationId == pending.lastOperationId);

        const auto packet = BuildLanguageCodePacket(core.id, 1);
        REQUIRE(packet);
        REQUIRE(ProcessClientPacket(runtime, *packet).Succeeded());
        REQUIRE_FALSE(session->airshipPendingHeld);
        REQUIRE_FALSE(session->airshipTravel);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::Arrived);
        const auto landed = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(landed.Succeeded());
        REQUIRE(landed.booking->state == AirshipFinancialState::Arrived);
        REQUIRE(landed.booking->version == pending.version + 1);
        REQUIRE(landed.booking->lastOperationKind == AirshipOperationKind::MarkArrived);
        REQUIRE(landed.booking->lastOperationId != firstTransactionId);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship landing refuses a replaced predecessor without an acceptance expectedResult", "[map][airship][database]")
{
    bool terminal = false;
    SECTION("another pending claim")
    {
    }
    SECTION("Arrived snapshot without this transaction")
    {
        terminal = true;
    }
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ pending.quote.route.destinationZoneId });
        FakeMapLuaRuntime                           lua;
        SeededMapRuntime                            runtime(zones, lua);
        const auto                                  replacement = NewAirshipOperationId();
        // Change the persisted predecessor after admission's fenced snapshot.
        backend.afterCommit = [&]
        {
            REQUIRE(bahamut::db::PreparedStmt(
                "UPDATE chara_airship_bookings SET version=version+1,last_operation_id=?,last_operation_kind=?,state=? WHERE character_id=?",
                replacement.ToString(),
                terminal ? 5 : 4,
                terminal ? 5 : 2,
                core.id));
        };
        bahamut::ipc::SessionBegin begin{ core.id, false };
        begin.worldRegistrationGeneration = 41;
        begin.airshipTransfer             = { core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
        const auto result                 = runtime.ProcessSessionBegin(begin);
        REQUIRE(result.error == MapRuntimeError::CharacterSaveFailed);
        REQUIRE(result.zoneInClientSends.empty());
        REQUIRE(result.clientSends.empty());
        REQUIRE(result.backendSends.empty());
        REQUIRE(backend.positionWrites.load() == 0);
        const auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        REQUIRE(session->airshipPendingHeld);
        REQUIRE(session->airshipTravel);
        REQUIRE(session->airshipTravel->transaction);
        REQUIRE_FALSE(session->airshipTravel->transaction->immutableRequest);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        REQUIRE(session->zoneInArrivalCount == 0);
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking->lastOperationId == replacement);
        REQUIRE(read.character->currentZoneId == core.currentZoneId);
        REQUIRE(read.character->position.x == core.position.x);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship fenced returns preserve deferred work", "[map][airship][database]")
{
    ActiveMapSettingsScope                                    settings;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase database(MakeCharacter());
    auto                                                      ownerCore = MakeCharacter();
    ownerCore.id                                                        = 0x200;
    ownerCore.name                                                      = "AirshipOwner";
    database.db.AddCharacter(ownerCore);
    auto              zones = MakeZoneRegistry({ 23001, 23002 });
    FakeMapLuaRuntime lua;
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    REQUIRE(runtime.ProcessSessionBegin({ ownerCore.id, true }).Succeeded());
    auto* member = runtime.Sessions().GetSession(0x100);
    auto* owner  = runtime.Sessions().GetSession(ownerCore.id);
    REQUIRE(member);
    REQUIRE(owner);
    REQUIRE(member->character);

    MapContentParticipant target;
    target.sessionId              = member->sessionId;
    target.registrationGeneration = member->registrationGeneration;
    target.returnZoneId           = 23002;
    target.returnPosition         = { -12.5, 4.0, 88.25, -0.5 };
    auto& area                    = owner->contentAreas.emplace_back();
    area.contentAreaId            = 1;
    area.ownerSessionId           = owner->sessionId;
    area.registrationGeneration   = 7;
    area.directorActorId          = 0x500001;
    area.parentZoneId             = 23001;
    area.areaName                 = "PrivateAreaAirshipTest";
    area.privateAreaType          = 3;
    area.participants             = { target };
    member->contentParticipation  = MapContentParticipation{
        owner->sessionId, owner->registrationGeneration, area.contentAreaId, area.registrationGeneration, area.directorActorId
    };
    auto& mirror                                = member->directors.emplace_back();
    mirror.actorId                              = area.directorActorId;
    mirror.isParticipantMirror                  = true;
    const auto directorCount                    = member->directors.size();
    member->character->position                 = { 71.25, -3.5, 19.75, 0.5 };
    member->character->currentPrivateArea       = area.areaName;
    member->character->currentPrivateAreaType   = area.privateAreaType;
    member->character->currentContentInstanceId = ContentInstanceIdOf(area);
    member->character->contentReturn            = CharacterContentReturn{ target.returnZoneId, target.returnPosition };
    MapRuntimeAirshipTestAccess::Install(runtime, member->ActorId(), member->registrationGeneration);

    const auto positionOf = [](const CharacterPosition& position)
    {
        return std::array{ position.x, position.y, position.z, position.rotation };
    };
    const auto placementOf = [&](const MapSession& session)
    {
        const auto& character    = *session.character;
        using ReturnPoint        = std::pair<std::uint32_t, std::array<double, 4>>;
        const auto contentReturn = character.contentReturn
                                       ? std::optional<ReturnPoint>{ { character.contentReturn->zoneId, positionOf(character.contentReturn->position) } }
                                       : std::nullopt;
        return std::tuple{
            session.zoneId, session.needsZoneIn, character.currentZoneId, character.destinationZoneId, character.destinationSpawnType, positionOf(character.position), character.currentPrivateArea, character.currentPrivateAreaType, character.currentContentInstanceId, contentReturn
        };
    };
    const auto beforePlacement      = placementOf(*member);
    const auto requireParticipation = [&]
    {
        REQUIRE(member->contentParticipation);
        REQUIRE(area.participants.size() == 1);
        REQUIRE(member->directors.size() == directorCount);
    };
    const auto requirePending = [&](const MapContentParticipant& expected)
    {
        const auto pending = MapRuntimeAirshipTestAccess::PendingReturn(runtime, expected.sessionId);
        REQUIRE((pending && pending->registrationGeneration == expected.registrationGeneration &&
                 pending->zoneId == expected.returnZoneId && positionOf(pending->position) == positionOf(expected.returnPosition)));
    };

    SECTION("direct return refuses before normal placement and participation changes")
    {
        INFO("direct return under a character fence must not enter ChangePlayerZone, detach, or erase an existing retry");
        MapRuntimeAirshipTestAccess::DeferReturn(runtime, target);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::ReturnParticipant(runtime, *member, target));
        REQUIRE(placementOf(*member) == beforePlacement);
        requireParticipation();
        requirePending(target);
    }
    SECTION("direct KO return refuses before detach")
    {
        INFO("TryReturnContentParticipant must check the fence before its KO shortcut");
        member->playerState = PlayerLifeState::KO;
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::ReturnParticipant(runtime, *member, target));
        requireParticipation();
    }
    SECTION("owner return defers a normal participant before changing placement")
    {
        INFO("the production owner-return loop must record refused normal work without changing placement or membership");
        MapRuntimeAirshipTestAccess::ReturnParticipants(runtime, *owner, area);
        REQUIRE(placementOf(*member) == beforePlacement);
        requireParticipation();
        requirePending(target);
    }
    SECTION("owner return records fenced KO and not yet arrived work")
    {
        SECTION("KO member")
        {
            member->playerState = PlayerLifeState::KO;
        }
        SECTION("member has not arrived in the content instance")
        {
            member->character->currentContentInstanceId = 0;
        }
        INFO("the owner return must defer before its detach shortcut and retain the exact return target");
        MapRuntimeAirshipTestAccess::ReturnParticipants(runtime, *owner, area);
        requireParticipation();
        requirePending(target);

        INFO("a second content retry while fenced must retain both the pending entry and its participation");
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        requireParticipation();
        requirePending(target);
    }
    SECTION("retry preserves current and stale registrations until the fence releases")
    {
        bool stale = false;
        bool ko    = false;
        SECTION("normal retry")
        {
        }
        SECTION("KO retry")
        {
            ko                  = true;
            member->playerState = PlayerLifeState::KO;
        }
        SECTION("stale registration retry")
        {
            stale = true;
            ++target.registrationGeneration;
        }
        INFO("retry under a fence: stale=" << stale << " KO=" << ko);
        MapRuntimeAirshipTestAccess::DeferReturn(runtime, target);
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        if (stale || ko)
        {
            requirePending(target);
        }
        if (!stale)
        {
            requireParticipation();
            if (!ko)
            {
                REQUIRE(placementOf(*member) == beforePlacement);
            }
        }

        if (stale || ko)
        {
            INFO("after exact fence release, stale cleanup or KO detach consumes the deferred entry");
            MapRuntimeAirshipTestAccess::Release(runtime, member->ActorId(), member->registrationGeneration);
            MapRuntimeAirshipTestAccess::RetryReturns(runtime);
            REQUIRE_FALSE(MapRuntimeAirshipTestAccess::PendingReturn(runtime, member->sessionId));
            if (ko)
            {
                REQUIRE_FALSE(member->contentParticipation);
                REQUIRE(area.participants.empty());
                REQUIRE(member->directors.size() == directorCount - 1);
            }
        }
    }
    SECTION("a fenced retry does not prevent another character's KO return")
    {
        MapContentParticipant otherTarget;
        otherTarget.sessionId              = owner->sessionId;
        otherTarget.registrationGeneration = owner->registrationGeneration;
        otherTarget.returnZoneId           = 23001;
        otherTarget.returnPosition         = { 15.25, 2.5, -8.75, 0.25 };
        owner->contentParticipation        = MapContentParticipation{ 0x300, 1, 1, 1, 0x500002 };
        owner->playerState                 = PlayerLifeState::KO;
        member->playerState                = PlayerLifeState::KO;
        MapRuntimeAirshipTestAccess::DeferReturn(runtime, target);
        MapRuntimeAirshipTestAccess::DeferReturn(runtime, otherTarget);

        // Visit the fenced entry first so replacing continue with return or break is observable.
        MapRuntimeAirshipTestAccess::Release(runtime, member->ActorId(), member->registrationGeneration);
        const auto firstId    = MapRuntimeAirshipTestAccess::FirstReturnSessionId(runtime);
        auto*      held       = runtime.Sessions().GetSession(firstId);
        auto*      free       = firstId == member->sessionId ? owner : member;
        const auto heldTarget = firstId == member->sessionId ? target : otherTarget;
        MapRuntimeAirshipTestAccess::Install(runtime, held->ActorId(), held->registrationGeneration);

        INFO("a character fence must preserve its own entry while allowing another character's retry to detach");
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        requirePending(heldTarget);
        REQUIRE(held->contentParticipation);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::PendingReturn(runtime, free->sessionId));
        REQUIRE_FALSE(free->contentParticipation);

        INFO("releasing the remaining fence lets the next retry finish its KO detach");
        MapRuntimeAirshipTestAccess::Release(runtime, held->ActorId(), held->registrationGeneration);
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::PendingReturn(runtime, held->sessionId));
        REQUIRE_FALSE(held->contentParticipation);
    }
    SECTION("retry retains fenced work without a live registration")
    {
        INFO("a missing live session cannot clear a character's deferred return while its fence is held");
        auto absentTarget                   = target;
        absentTarget.sessionId              = 0x300;
        absentTarget.registrationGeneration = 11;
        MapRuntimeAirshipTestAccess::DeferReturn(runtime, absentTarget);
        MapRuntimeAirshipTestAccess::Install(runtime, absentTarget.sessionId, absentTarget.registrationGeneration);
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        requirePending(absentTarget);

        INFO("once the fence releases, the normal missing-session cleanup clears the deferred return");
        MapRuntimeAirshipTestAccess::Release(runtime, absentTarget.sessionId, absentTarget.registrationGeneration);
        MapRuntimeAirshipTestAccess::RetryReturns(runtime);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::PendingReturn(runtime, absentTarget.sessionId));
    }
}

TEST_CASE("Airship fenced jail and pardon refuse before target side effects", "[map][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, 177 });
        FakeMapLuaRuntime                           lua;
        SeededMapRuntime                            runtime(zones, lua);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true }).Succeeded());
        auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        MapLuaRuntimeAction action;
        action.actorId = core.id;
        SECTION("jail refuses before the jail snapshot write")
        {
            action.kind = MapLuaRuntimeActionKind::WorldManagerJailPlayer;
        }
        SECTION("pardon refuses before loading its jail snapshot")
        {
            action.kind                       = MapLuaRuntimeActionKind::WorldManagerPardonPlayer;
            session->zoneId                   = 177;
            session->character->currentZoneId = 177;
            REQUIRE(SaveCharacterJail(core.id, { core.currentZoneId, core.position, 2 }).Succeeded());
        }
        const auto before             = *session;
        session->currentEventOwner    = kStaticActorIdBase | 22001U;
        session->currentEventType     = 2;
        session->currentEventName     = "moderate";
        lua.eventUpdateRuntimeActions = { action };
        backend.jailReads             = 0;
        backend.jailWrites            = 0;
        backend.positionWrites        = 0;
        auto packet                   = BuildEventUpdatePacket(core.id, core.id, 0, 0, 0, 2, { 0x0F });
        REQUIRE(packet);
        const auto result = ProcessClientPacket(runtime, *packet);
        INFO("removing jail's guard writes its snapshot; removing pardon's guard loads its snapshot");
        REQUIRE(lua.eventUpdateHookCalls == 1);
        REQUIRE(result.error == MapRuntimeError::LuaRuntimeFailed);
        REQUIRE(result.luaRuntimeStatus.error == MapLuaRuntimeError::ActionFailed);
        REQUIRE(backend.jailReads.load() == 0);
        REQUIRE(backend.jailWrites.load() == 0);
        REQUIRE(backend.positionWrites.load() == 0);
        REQUIRE(session->zoneId == before.zoneId);
        REQUIRE(session->needsZoneIn == before.needsZoneIn);
        REQUIRE(session->character->currentZoneId == before.character->currentZoneId);
        REQUIRE(session->character->destinationZoneId == before.character->destinationZoneId);
        REQUIRE(session->character->destinationSpawnType == before.character->destinationSpawnType);
        REQUIRE(session->character->position.x == before.character->position.x);
        REQUIRE(session->character->position.y == before.character->position.y);
        REQUIRE(session->character->position.z == before.character->position.z);
        REQUIRE(session->character->position.rotation == before.character->position.rotation);
        REQUIRE_FALSE(session->character->jailOrigin);
        REQUIRE_FALSE(session->pendingZoneTransferOrigin);
        REQUIRE(result.backendSends.empty());
        REQUIRE(runtime.DrainPendingSessionSends(core.id).empty());
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        REQUIRE(read.booking->version == pending.version);
        REQUIRE(read.booking->lastOperationId == pending.lastOperationId);
        REQUIRE(read.booking->state == AirshipFinancialState::TransferPending);
        REQUIRE(read.character);
        RequirePlaced(*read.character, { core.currentZoneId, core.position, core.destinationSpawnType, core.currentPrivateArea, core.currentPrivateAreaType, core.contentReturn });

        MapRuntimeAirshipTestAccess::Release(runtime, core.id, session->registrationGeneration);
        REQUIRE_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        session->currentEventOwner = kStaticActorIdBase | 22001U;
        session->currentEventType  = 2;
        session->currentEventName  = "moderate";
        auto unfenced              = BuildEventUpdatePacket(core.id, core.id, 0, 0, 0, 2, { 0x0F });
        REQUIRE(unfenced);
        static_cast<void>(ProcessClientPacket(runtime, *unfenced));
        INFO("without the fence the same action reaches its jail snapshot, so the fence was the refusal");
        REQUIRE(lua.eventUpdateHookCalls == 2);
        REQUIRE(backend.jailReads.load() + backend.jailWrites.load() > 0);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship lost source End acknowledgement retries the exact Sent owner", "[map][airship][ipc]")
{
    auto                        fixture = bahamut::test::TestChar::Create(MakeCharacter());
    auto                        zones   = MakeZoneRegistry();
    SeededMapRuntime            runtime(zones);
    const auto                  id         = fixture.CharacterId();
    const auto                  sourceZone = MakeCharacter().EffectiveZoneId();
    const bahamut::ZoneEndpoint source{ "127.0.0.1", 1989 };
    auto                        routes = bahamut::world::BuildRouteTable(std::vector<bahamut::ServerZoneRecord>{
        { sourceZone, source }, { 24002, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } } });
    REQUIRE(routes.table);
    bahamut::world::WorldClientSessionRegistry world;
    std::vector<std::uint8_t>                  payload(0x20, 0);
    auto                                       digits = std::to_string(id);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, payload);
    REQUIRE(sessionFrame);
    const auto admitted = world.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, sourceZone, *routes.table);
    REQUIRE(admitted.backendSend);
    REQUIRE(runtime.ProcessSessionBegin(std::get<bahamut::ipc::SessionBegin>(admitted.backendSend->message)).Succeeded());
    auto* session = runtime.Sessions().GetSession(id);
    REQUIRE(session);
    const auto                                 generation = session->registrationGeneration;
    const bahamut::ipc::AirshipTransferContext context{ id, 1, 2, 3, 4, 5 };
    session->airshipTravel.emplace();
    session->airshipTravel->context = context;
    session->airshipTravel->phase   = MapAirshipTravelPhase::Requested;
    MapRuntimeAirshipTestAccess::Install(runtime, id, generation, context);
    const auto request = runtime.Movement().CreateZoneChangeRequest(id, MakeDestination(24002), context);
    REQUIRE(runtime.Movement().PublishZoneChangeRequest(request));
    const auto handoff = world.ApplyBackendWorldRequestZoneChange(request, *routes.table);
    REQUIRE(handoff.backendSend);
    const auto end   = std::get<bahamut::ipc::SessionEnd>(handoff.backendSend->message);
    const auto first = runtime.ProcessSessionEnd(end);
    REQUIRE(first.error == MapRuntimeError::None);
    REQUIRE_FALSE(runtime.Sessions().Contains(id));
    REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, 0));
    static_cast<void>(world.ApplyClientDisconnect(id));
    const auto retry = world.RetryRetiringMapOwners(source, std::chrono::steady_clock::now() + std::chrono::seconds(2));
    REQUIRE(retry.size() == 1);
    const auto repeated = runtime.ProcessSessionEnd(std::get<bahamut::ipc::SessionEnd>(retry[0].message));
    REQUIRE(repeated.error == MapRuntimeError::None);
    REQUIRE(repeated.backendSends.size() == 1);
    const auto confirmation = std::get<bahamut::ipc::SessionEndConfirm>(repeated.backendSends[0]);
    REQUIRE(confirmation.requestId == request.requestId);
    REQUIRE(runtime.Movement().HasQueuedZoneRequest(id, 0));
    const auto terminal = world.ApplyBackendSessionEndConfirm(confirmation, *routes.table);
    REQUIRE(terminal.backendSends.size() == 1);
    static_cast<void>(runtime.Movement().ProcessWorldError(std::get<bahamut::ipc::WorldError>(terminal.backendSends[0].message)));
    CHECK_FALSE(runtime.Movement().HasQueuedZoneRequest(id, 0));
}

namespace
{

bahamut::ipc::MapAdmissionConfirm NativeDrainConfirm(MapRuntime& runtime, std::uint32_t characterId, bahamut::ipc::AdmissionId barrier)
{
    const auto challenge = runtime.QueryAdmission({ characterId, barrier });
    REQUIRE(challenge);
    return { characterId, barrier, challenge->incarnation, challenge->challenge };
}

void NativeAdmit(MapRuntime& runtime, std::uint32_t characterId)
{
    const auto confirm = NativeDrainConfirm(runtime, characterId, { 9101, 9102 });
    const auto ready   = runtime.ConfirmAdmission(confirm);
    REQUIRE(ready);
    REQUIRE(ready->ready);
    const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
    REQUIRE(runtime.ProcessSessionBegin({ characterId, true, 0, 77, {}, {}, admissionStatus }).error == MapRuntimeError::None);
    REQUIRE(runtime.Sessions().Contains(characterId));
}

} // namespace

TEST_CASE("Airship admission drains pendingResult context without financial or placement writes", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        const auto                                  loaded = LoadCharacterCore(fixture.Id());
        REQUIRE(loaded.Succeeded());
        auto       core   = *loaded.character;
        const auto booked = SaveAirshipInventoryOperation(core.id, BookTransaction(*catalog, core, GilOnlyRoute(*catalog)), catalog.get(), &core, false);
        fixture.Track(booked);
        REQUIRE(booked.Succeeded());
        auto                   zones = MakeZoneRegistry({ core.currentZoneId, booked.booking->quote.route.destinationZoneId });
        AirshipCallbackRuntime lua(catalog);
        SeededMapRuntime       runtime(zones, lua);
        bool                   currentWriter = true;
        runtime.ConfigureAdmissionBarrier([&]
                                          {
                                              return currentWriter;
                                          });
        NativeAdmit(runtime, core.id);
        const auto pendingResult = PrepareAirshipTransfer(core.id, TravelTransaction(*booked.booking, AirshipOperationKind::PrepareTransfer), OriginPlacement(*booked.booking), 136000);
        fixture.Track(pendingResult);
        REQUIRE(pendingResult.Succeeded());
        const auto&                                pending = *pendingResult.booking;
        const bahamut::ipc::AirshipTransferContext context{ core.id, pending.bookingId.words[0], pending.bookingId.words[1], pending.version, pending.lastOperationId.words[0], pending.lastOperationId.words[1] };
        auto*                                      session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        session->airshipBooking = pending;
        session->airshipTravel  = MapAirshipTravel{ context, MapAirshipTravelPhase::Requested, LandingPlacement(pending) };
        MapRuntimeAirshipTestAccess::Install(runtime, core.id, session->registrationGeneration, context);
        const auto writes     = backend.bookingWrites.load();
        const auto positions  = backend.positionWrites.load();
        const auto confirm    = NativeDrainConfirm(runtime, core.id, { 9201, 9202 });
        bool       lostWriter = false;
        SECTION("closed pendingResult owner keeps its exact Pending obligation")
        {
        }
        SECTION("lease loss during a drain save emits no Ready")
        {
            lostWriter            = true;
            backend.beforeEndSave = [&]
            {
                currentWriter = false;
            };
        }
        const auto result = runtime.ConfirmAdmission(confirm);
        if (lostWriter)
        {
            CHECK_FALSE(result);
        }
        else
        {
            REQUIRE(result);
            CHECK(result->ready);
            CHECK(result->grant.Valid());
            CHECK_FALSE(runtime.Sessions().Contains(core.id));
        }
        CHECK(backend.bookingWrites.load() == writes);
        CHECK(backend.positionWrites.load() == positions);
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        CHECK(read.booking->state == AirshipFinancialState::TransferPending);
        CHECK(read.booking->version == pending.version);
        CHECK(read.booking->lastOperationId == pending.lastOperationId);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship admission holds direct financial save callbacks and unknown debit", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        runtime.ConfigureAdmissionBarrier([]
                                          {
                                              return true;
                                          });
        NativeAdmit(runtime, fixture.Id());
        auto*       session = runtime.Sessions().GetSession(fixture.Id());
        const auto& route   = GilOnlyRoute(*catalog);
        const auto  quote   = MakeAirshipQuote(*catalog, *session->character, route.attendantActorClassId, route.destinationChoice, false, false);
        REQUIRE(quote.Succeeded());
        const auto confirm   = NativeDrainConfirm(runtime, fixture.Id(), { 9301, 9302 });
        bool       uncertain = false;
        SECTION("saved direct Book callback cannot certify closure")
        {
        }
        SECTION("lost acknowledgement retains the immutable financial transaction")
        {
            uncertain                = true;
            backend.commitFaultAfter = 1;
            backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
        }
        bool observed            = false;
        backend.afterCommitAfter = 1;
        backend.afterCommit      = [&]
        {
            observed          = true;
            const auto nested = runtime.ConfirmAdmission(confirm);
            REQUIRE(nested);
            CHECK(nested->accepted);
            CHECK_FALSE(nested->ready);
            CHECK_FALSE(nested->grant.Valid());
            if (uncertain)
            {
                backend.readUnavailable = true;
            }
        };
        const auto saved = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(saved);
        REQUIRE(observed);
        if (uncertain)
        {
            session = runtime.Sessions().GetSession(fixture.Id());
            REQUIRE(session);
            REQUIRE(session->pendingAirshipTransaction);
            const auto held = runtime.ConfirmAdmission(confirm);
            REQUIRE(held);
            CHECK_FALSE(held->ready);
            REQUIRE(runtime.Sessions().GetSession(fixture.Id())->pendingAirshipTransaction);
            backend.readUnavailable = false;
        }
        else
        {
            const auto closed = runtime.ConfirmAdmission(confirm);
            REQUIRE(closed);
            CHECK(closed->ready);
        }
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship admission preserves unknown AllSaints befores", "[map][airship][database][admission]")
{
    auto             fixture = bahamut::test::TestChar::Create(MakeCharacter());
    auto             zones   = MakeZoneRegistry();
    SeededMapRuntime runtime(zones);
    runtime.ConfigureAdmissionBarrier([]
                                      {
                                          return true;
                                      });
    NativeAdmit(runtime, fixture.CharacterId());
    MapRuntimeAirshipTestAccess::HoldAllSaintsEvidence(runtime, fixture.CharacterId());
    const auto confirm = NativeDrainConfirm(runtime, fixture.CharacterId(), { 9401, 9402 });
    const auto held    = runtime.ConfirmAdmission(confirm);
    REQUIRE(held);
    CHECK(held->accepted);
    CHECK_FALSE(held->ready);
    CHECK_FALSE(held->grant.Valid());
    CHECK(runtime.Sessions().Contains(fixture.CharacterId()));
    CHECK(MapRuntimeAirshipTestAccess::HasAllSaintsEvidence(runtime));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship admission closes real Pending-only login authority", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        REQUIRE(runtime.ProcessSessionBegin({ core.id, true, 0, 77 }).Succeeded());
        runtime.ConfigureAdmissionBarrier([]
                                          {
                                              return true;
                                          });
        const auto* held = runtime.Sessions().GetSession(core.id);
        REQUIRE(held);
        REQUIRE(held->airshipPendingHeld);
        REQUIRE_FALSE(held->airshipTravel);
        REQUIRE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        const auto writes    = backend.bookingWrites.load();
        const auto positions = backend.positionWrites.load();
        const auto confirm   = NativeDrainConfirm(runtime, core.id, { 9601, 9602 });
        const auto ready     = runtime.ConfirmAdmission(confirm);
        REQUIRE(ready);
        REQUIRE(ready->ready);
        CHECK_FALSE(runtime.Sessions().Contains(core.id));
        CHECK_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        CHECK_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, core.id));
        CHECK(backend.bookingWrites.load() == writes);
        CHECK(backend.positionWrites.load() == positions);
        const auto read = ReadAirshipOutcomeFenced(core.id);
        REQUIRE(read.Succeeded());
        REQUIRE(read.booking);
        CHECK(read.booking->state == AirshipFinancialState::TransferPending);
        CHECK(read.booking->version == pending.version);
        CHECK(read.booking->lastOperationId == pending.lastOperationId);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship fresh granted login claims and couples hosted landing", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (bool destinationRoute : { false, true })
    {
        AirshipDatabaseCharacter fixture(AirshipSeed(*catalog, 5000));
        CharacterCore            core;
        const auto               pending = PreparePendingAdmission(fixture, *catalog, core);
        if (destinationRoute)
        {
            core.destinationZoneId = pending.quote.route.destinationZoneId;
            REQUIRE(SavePlayerPosition(core).Succeeded());
        }
        // Origin restoration is not authority for this independently valid destination.
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_snapshot_version=2 WHERE character_id=?", core.id));
        const auto             zones = destinationRoute ? MakeZoneRegistry({ pending.quote.route.destinationZoneId }) : MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        AirshipCallbackRuntime lua(catalog);
        SeededMapRuntime       runtime(zones, lua);
        const auto             growth = bahamut::tests::harness::MakeTestLevelGrowth();
        runtime.SetLevelGrowth(growth);
        runtime.ConfigureAdmissionBarrier([]
                                          {
                                              return true;
                                          });
        const auto confirm = NativeDrainConfirm(runtime, core.id, { 9701, 9702 });
        const auto ready   = runtime.ConfirmAdmission(confirm);
        REQUIRE(ready);
        REQUIRE(ready->ready);
        const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
        auto                                denied = admissionStatus;
        denied.grant.word0 ^= 1;
        CHECK_FALSE(runtime.ProcessSessionBegin({ core.id, true, 0, 77, {}, {}, denied }).Succeeded());
        CHECK(RequireStoredBooking(core.id).version == pending.version);
        CHECK_FALSE(runtime.ProcessSessionBegin({ core.id, false, 0, 77, {}, {}, admissionStatus }).Succeeded());
        const bahamut::ipc::SessionBegin begin{ core.id, true, 0, 77, {}, {}, admissionStatus };
        core.contentReturn = CharacterContentReturn{ core.currentZoneId, core.position };
        REQUIRE(SavePlayerPosition(core).Succeeded());
        CHECK_FALSE(runtime.ProcessSessionBegin(begin).Succeeded());
        CHECK(RequireStoredBooking(core.id).version == pending.version);
        const auto mandatory = LoadCharacterCore(core.id);
        REQUIRE(mandatory.Succeeded());
        CHECK(mandatory.character->contentReturn.has_value());
        core.contentReturn.reset();
        REQUIRE(SavePlayerPosition(core).Succeeded());
        const auto admitted = runtime.ProcessSessionBegin(begin);
        REQUIRE(admitted.Succeeded());
        REQUIRE(admitted.backendSends.size() == 1);
        const auto confirmation = std::get<bahamut::ipc::SessionBeginConfirm>(admitted.backendSends.front());
        CHECK_FALSE(bahamut::ipc::HasAirshipTransferContext(confirmation.airshipTransfer));
        CHECK_FALSE(confirmation.requestId.Valid());
        CHECK(runtime.Movement().OwnsSessionBeginConfirm(confirmation));
        const auto* session = runtime.Sessions().GetSession(core.id);
        REQUIRE(session);
        const auto& policy = growth.entries[core.parameters.mainSkillLevel - 1];
        REQUIRE(policy.bonus);
        REQUIRE(policy.cap);
        CHECK(*policy.bonus > 0);
        CHECK(session->bonusPointBudget == static_cast<std::uint32_t>(*policy.bonus));
        CHECK(session->bonusPointCap == static_cast<std::uint32_t>(*policy.cap));
        REQUIRE(lua.playersInWorld.size() == 1);
        CHECK(lua.playersInWorld.front().actorId == core.id);
        CHECK(lua.playersInWorld.front().zoneId == pending.quote.route.destinationZoneId);
        const auto arrived = RequireStoredBooking(core.id);
        CHECK(arrived.state == AirshipFinancialState::Arrived);
        CHECK(arrived.version == pending.version + 2);
        CHECK(arrived.bookedUtcMillis == pending.bookedUtcMillis);
        CHECK(arrived.departureUtcMillis == pending.departureUtcMillis);
        CHECK(EncodeAirshipPaymentParts(arrived.paymentParts) == EncodeAirshipPaymentParts(pending.paymentParts));
        const auto saved = LoadCharacterCore(core.id);
        REQUIRE(saved.Succeeded());
        RequirePlaced(*saved.character, LandingPlacement(arrived));
        CHECK(Gil(*saved.character) == 2500);
        const auto generation = runtime.Sessions().GetSession(core.id)->registrationGeneration;
        CHECK(runtime.ProcessSessionBegin(begin).error == MapRuntimeError::None);
        CHECK(runtime.Sessions().GetSession(core.id)->registrationGeneration == generation);
        CHECK(RequireStoredBooking(core.id).version == arrived.version);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship fresh granted login re-arms a saved battle recast from another class", "[map][airship][database][admission][recast]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog, 5000));
    CharacterCore            core;
    const auto               pending = PreparePendingAdmission(fixture, *catalog, core);
    REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_airship_bookings SET origin_snapshot_version=2 WHERE character_id=?", core.id));
    // The saved recast belongs to a class other than the login class.
    constexpr std::uint32_t kCommandId = 27182U;
    const auto              nowSeconds = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    const std::uint32_t savedDeadline = nowSeconds + 600U;
    REQUIRE(bahamut::db::PreparedStmt(
        "INSERT INTO chara_hotbar (character_id, class_id, hotbar_slot, command_id, recast_time) VALUES (?, ?, ?, ?, ?)",
        core.id,
        static_cast<std::uint32_t>(core.parameters.mainSkill) + 1U,
        0U,
        kCommandId,
        savedDeadline));

    const auto             zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
    AirshipCallbackRuntime lua(catalog);
    SeededMapRuntime       runtime(zones, lua);
    runtime.SetLevelGrowth(bahamut::tests::harness::MakeTestLevelGrowth());
    BattleCommandSpec spec;
    spec.commandType = BattleCommandType::Ability;
    REQUIRE(runtime.BattleCommands().Register(kCommandId, spec));
    runtime.ConfigureAdmissionBarrier([]
                                      {
                                          return true;
                                      });
    const auto confirm = NativeDrainConfirm(runtime, core.id, { 9751, 9752 });
    const auto ready   = runtime.ConfirmAdmission(confirm);
    REQUIRE(ready);
    REQUIRE(ready->ready);
    const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
    const bahamut::ipc::SessionBegin    begin{ core.id, true, 0, 77, {}, {}, admissionStatus };
    REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
    const auto* session = runtime.Sessions().GetSession(core.id);
    REQUIRE(session);
    // The pending booking took the fresh-reload return, which must not skip the restore.
    const auto ready_at = session->battleCommandReadyAt.find(static_cast<std::uint16_t>(kCommandId));
    REQUIRE(ready_at != session->battleCommandReadyAt.end());
    CHECK(ready_at->second == static_cast<std::uint64_t>(savedDeadline) * 1000U);
    REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_hotbar WHERE character_id=?", core.id));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship login fails admission when the saved recast query fails", "[map][airship][database][admission][recast]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter fixture(AirshipSeed(*catalog));
    constexpr std::uint32_t  kCommandId = 27182U;
    const auto               nowSeconds = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
    const std::uint32_t savedDeadline = nowSeconds + 600U;
    REQUIRE(bahamut::db::PreparedStmt(
        "INSERT INTO chara_hotbar (character_id, class_id, hotbar_slot, command_id, recast_time) VALUES (?, ?, ?, ?, ?)",
        fixture.Id(),
        4U,
        0U,
        kCommandId,
        savedDeadline));

    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ AirshipExitZones(*catalog).front() });
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        BattleCommandSpec                           spec;
        spec.commandType = BattleCommandType::Ability;
        REQUIRE(runtime.BattleCommands().Register(kCommandId, spec));

        // A cooldown the server cannot read must not admit a session with an empty map.
        backend.failRecastRead = true;
        const auto refused     = runtime.ProcessSessionBegin({ fixture.Id(), true });
        CHECK_FALSE(refused.Succeeded());
        CHECK(runtime.Sessions().GetSession(fixture.Id()) == nullptr);

        backend.failRecastRead = false;
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true }).Succeeded());
        const auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        const auto readyAt = session->battleCommandReadyAt.find(static_cast<std::uint16_t>(kCommandId));
        REQUIRE(readyAt != session->battleCommandReadyAt.end());
        CHECK(readyAt->second == static_cast<std::uint64_t>(savedDeadline) * 1000U);
    }
    REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_hotbar WHERE character_id=?", fixture.Id()));
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship fresh claim retains unknown save and exact login retry", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
    CharacterCore             core;
    const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
        AirshipCallbackRuntime                      lua(catalog);
        SeededMapRuntime                            runtime(zones, lua);
        runtime.ConfigureAdmissionBarrier([]
                                          {
                                              return true;
                                          });
        const auto ready = runtime.ConfirmAdmission(NativeDrainConfirm(runtime, core.id, { 9801, 9802 }));
        REQUIRE(ready);
        const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
        const bahamut::ipc::SessionBegin    begin{ core.id, true, 0, 77, {}, {}, admissionStatus };
        backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
        backend.commitFaultAfter = 1;
        backend.afterCommitAfter = 1;
        backend.afterCommit      = [&]
        {
            backend.readUnavailable = true;
        };
        CHECK_FALSE(runtime.ProcessSessionBegin(begin).Succeeded());
        auto* held = runtime.Sessions().GetSession(core.id);
        REQUIRE(held);
        REQUIRE(held->airshipTravel);
        REQUIRE(held->airshipTravel->transaction);
        REQUIRE(held->airshipTravel->transaction->immutableRequest);
        const auto retained   = *held->airshipTravel->transaction;
        const auto generation = held->registrationGeneration;
        CHECK(retained.expectedState == AirshipFinancialState::TransferPending);
        CHECK(retained.immutableRequest->version == pending.version + 1);
        CHECK(held->airshipPendingHeld);
        CHECK(MapRuntimeAirshipTestAccess::Fence(runtime, core.id));
        CHECK_FALSE(runtime.ProcessSessionBegin(begin).Succeeded());
        CHECK(runtime.Sessions().GetSession(core.id)->registrationGeneration == generation);
        CHECK(runtime.Sessions().GetSession(core.id)->airshipTravel->transaction->operationId == retained.operationId);
        backend.readUnavailable = false;
        REQUIRE(runtime.ProcessSessionBegin(begin).Succeeded());
        CHECK(RequireStoredBooking(core.id).version == pending.version + 2);
        CHECK_FALSE(runtime.Sessions().GetSession(core.id)->airshipPendingHeld);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship revoked fresh claim resolves only for admission closure", "[map][airship][database][admission]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (int fault : { 0, 1, 2, 3 })
    {
        INFO("Claim fault " << fault);
        AirshipDatabaseCharacter  fixture(AirshipSeed(*catalog));
        CharacterCore             core;
        const auto                pending = PreparePendingAdmission(fixture, *catalog, core);
        AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            auto                                        zones = MakeZoneRegistry({ core.currentZoneId, pending.quote.route.destinationZoneId });
            AirshipCallbackRuntime                      lua(catalog);
            SeededMapRuntime                            runtime(zones, lua);
            runtime.ConfigureAdmissionBarrier([]
                                              {
                                                  return true;
                                              });
            const auto ready = runtime.ConfirmAdmission(NativeDrainConfirm(runtime, core.id, { 9901, 9902 }));
            REQUIRE(ready);
            const bahamut::ipc::AdmissionStatus admissionStatus{ ready->incarnation, ready->grant, 77 };
            const auto                          replacement = NativeDrainConfirm(runtime, core.id, { 9911, 9912 });
            const auto                          revoke      = [&]
            {
                const auto held = runtime.ConfirmAdmission(replacement);
                REQUIRE(held);
                CHECK(held->accepted);
                CHECK_FALSE(held->ready);
                backend.readUnavailable = true;
            };
            unsigned locks = 0;
            if (fault == 0 || fault == 3)
            {
                if (fault == 0)
                {
                    backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
                    backend.commitFaultAfter = 1;
                }
                backend.afterCommitAfter = fault == 0 ? 1 : 2;
                backend.afterCommit      = revoke;
            }
            else if (fault == 1)
            {
                backend.beforeBookingWrite = revoke;
            }
            else
            {
                backend.beforeCharacterLock = [&]
                {
                    if (++locks == 2)
                    {
                        revoke();
                    }
                };
            }
            CHECK_FALSE(runtime.ProcessSessionBegin({ core.id, true, 0, 77, {}, {}, admissionStatus }).Succeeded());
            auto* held = runtime.Sessions().GetSession(core.id);
            REQUIRE(held);
            REQUIRE(held->airshipTravel);
            REQUIRE(held->airshipTravel->transaction);
            CHECK(held->airshipTravel->transaction->immutableRequest.has_value() == (fault != 2));
            CHECK_FALSE(runtime.AuthorizeAdmissionTraffic(core.id, admissionStatus));
            const auto unknown = runtime.ConfirmAdmission(replacement);
            REQUIRE(unknown);
            CHECK_FALSE(unknown->ready);
            const auto writes       = backend.bookingWrites.load();
            const auto positions    = backend.positionWrites.load();
            backend.readUnavailable = false;
            runtime.TickInventoryReload();
            held = runtime.Sessions().GetSession(core.id);
            REQUIRE(held);
            REQUIRE(held->airshipTravel);
            CHECK_FALSE(held->airshipTravel->transaction);
            CHECK(held->airshipPendingHeld);
            CHECK(runtime.ProcessDrainPendingSends(core.id).backendSends.empty());
            const auto closed = runtime.ConfirmAdmission(replacement);
            REQUIRE(closed);
            CHECK(closed->ready);
            CHECK_FALSE(runtime.Sessions().Contains(core.id));
            CHECK(backend.bookingWrites.load() == writes);
            CHECK(backend.positionWrites.load() == positions);
            const auto stored = RequireStoredBooking(core.id);
            CHECK(stored.state == AirshipFinancialState::TransferPending);
            CHECK(stored.version == pending.version + (fault == 0 || fault == 3 ? 1 : 0));
        }
        REQUIRE(fixture.Cleanup());
    }
}

namespace
{

std::uint32_t AirshipTestOrigin(const AirshipCatalog& catalog, const AirshipRoute& route)
{
    for (const auto zoneId : AirshipExitZones(catalog))
    {
        if (std::none_of(catalog.Routes().begin(), catalog.Routes().end(), [&](const auto& other)
                         {
                             return other.attendantActorClassId == route.attendantActorClassId && other.destinationZoneId == zoneId;
                         }))
        {
            return zoneId;
        }
    }
    throw std::runtime_error("airship origin missing from authored catalog");
}

std::string AirshipTestAttendant(const AirshipRoute& route)
{
    return route.attendantActorClassId == kAttendants.faezbroes     ? "Faezbroes"
           : route.attendantActorClassId == kAttendants.lionnellais ? "Lionnellais"
                                                                    : "Stangyth";
}

ZoneRegistry AirshipTestZones(const AirshipCatalog& catalog)
{
    ZoneRegistry zones;
    for (const auto zoneId : AirshipExitZones(catalog))
    {
        const auto name = zoneId == 133 ? "sea0Town01" : zoneId == 155 ? "fst0Town01"
                                                                       : "wil0Town01";
        REQUIRE(zones.AddZone(MakeZone(zoneId, name)) == ZoneRegistryError::None);
    }
    return zones;
}

ScriptActorLookup AirshipTestActors(const ZoneRegistry& zones, const AirshipCatalog& catalog, const AirshipRoute& route)
{
    ScriptActorSpawn spawn;
    spawn.spawnId      = 1;
    spawn.actorClassId = route.attendantActorClassId;
    spawn.uniqueId     = AirshipTestAttendant(route);
    spawn.zoneId       = AirshipTestOrigin(catalog, route);
    spawn.classPath    = "/Chara/Npc/Populace/PopulaceFlyingShip";
    spawn.className    = "PopulaceFlyingShip";
    auto built         = BuildScriptActorLookup(std::span{ &spawn, std::size_t{ 1 } }, zones);
    REQUIRE(built.Succeeded());
    return std::move(built.lookup);
}

void InitializeAirshipTestOrigin(MapSession& session, const ScriptActorLookup& actors)
{
    session.zoneInComplete = true;
    session.pendingZoneIn.reset();
    session.isLinkDead                   = false;
    session.updatesLocked                = false;
    session.character->destinationZoneId = 0;
    session.streamedActorIds             = { actors.Entries().front().actorId };
}

bahamut::protocol::SubPacket AirshipTestNotice(std::uint32_t id, std::uint32_t selector, std::string_view scene, std::uint8_t tail = 0)
{
    std::vector<std::uint8_t> payload(0x28, tail);
    std::fill(payload.begin(), payload.begin() + 0x24, 0);
    for (unsigned byte = 0; byte != 4; ++byte)
    {
        payload[byte] = static_cast<std::uint8_t>(selector >> (8 * byte));
    }
    std::copy(scene.begin(), scene.end(), payload.begin() + 4);
    auto packet = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0xCE), id, payload);
    REQUIRE(packet);
    return *packet;
}

// The scene call's native return: unknown1 0 and one nil param. Other arguments build a non-void update.
bahamut::protocol::SubPacket AirshipTestSceneReturn(
    std::uint32_t id, std::uint32_t unknown1 = 0, const std::vector<std::uint8_t>& params = { 0x05, 0x0F })
{
    auto packet = BuildEventUpdatePacket(id, id, 0, unknown1, 0, 1, params);
    REQUIRE(packet);
    return *packet;
}

void TrackAirshipSession(AirshipDatabaseCharacter& fixture, const MapSession& session)
{
    AirshipRepositoryResult tracked;
    tracked.booking = session.airshipBooking;
    fixture.Track(tracked);
    fixture.Track(*session.character);
}

} // namespace

TEST_CASE("Airship real Lua attendants book all six routes once", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    REQUIRE(authored.host.StartupSucceeded());
    const auto catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    for (const auto& route : catalog->Routes())
    {
        CAPTURE(route.attendantActorClassId, route.destinationChoice);
        auto seed              = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter fixture(seed);
        auto                     zones  = AirshipTestZones(*catalog);
        auto                     actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
        SeededMapRuntime         runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto actor = actors.Entries().front().actorId;
        auto       start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 1, "talkDefault", { 0x0F });
        REQUIRE(start);
        auto opened = ProcessClientPacket(runtime, *start);
        REQUIRE(opened.Succeeded());
        REQUIRE(opened.luaRuntimeStatus.executed);
        REQUIRE(session->eventCoroutineWait);
        CHECK_FALSE(session->airshipBooking);
        CHECK(Gil(*session->character) == 9000);
        auto update = BuildEventUpdatePacket(fixture.Id(), fixture.Id(), 0, 0, 0, 1, LuaNumberTail(route.destinationChoice));
        REQUIRE(update);
        auto booked = ProcessClientPacket(runtime, *update);
        REQUIRE(booked.Succeeded());
        REQUIRE(session->airshipBooking);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Booked);
        // The real attendant script ran: it booked this attendant's route from the client choice.
        CHECK(session->airshipBooking->quote.route.attendantActorClassId == route.attendantActorClassId);
        CHECK(session->airshipBooking->quote.route.destinationZoneId == route.destinationZoneId);
        CHECK(session->airshipBooking->quote.gilFare == 2500);
        CHECK(Gil(*session->character) == 6500);
        CHECK_FALSE(session->airshipTravel);
        CHECK_FALSE(session->eventCoroutineWait);
        const auto bookingId = session->airshipBooking->bookingId;
        static_cast<void>(ProcessClientPacket(runtime, *update));
        CHECK(session->airshipBooking->bookingId == bookingId);
        CHECK(Gil(*session->character) == 6500);
        CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 6500);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship native attendant bridge refuses stale authority and choices", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    SeededMapRuntime         runtime(zones, authored.luaRuntime);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    session->currentEventOwner = actors.Entries().front().actorId;
    session->currentEventName  = "talkDefault";
    session->currentEventType  = 1;
    MapRuntimeResult result;
    auto             handler = MapRuntimeAirshipTestAccess::Handler(runtime, result, *session);
    CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, 255 }).status == "refused");
    CHECK(handler({ fixture.Id(), "book", kAttendants.hida, route.destinationChoice }).status == "refused");
    CHECK(handler({ fixture.Id() + 1, "book", route.attendantActorClassId, route.destinationChoice }).status == "refused");
    ++session->registrationGeneration;
    CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "refused");
    --session->registrationGeneration;
    ++session->worldRegistrationGeneration;
    CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "refused");
    --session->worldRegistrationGeneration;
    session->currentEventName = "other";
    CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "refused");
    CHECK_FALSE(session->airshipBooking);
    CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 9000);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship saved wait binds one ordered pair before native transfer", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    for (const bool skip : { false, true })
    {
        const auto& route      = GilOnlyRoute(*catalog);
        auto        seed       = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter fixture(seed);
        auto                     zones  = AirshipTestZones(*catalog);
        auto                     actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
        SeededMapRuntime         runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        const auto departure = paid.booking->departureUtcMillis;
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure - 1);
        CHECK(runtime.DrainPendingSessionSends(fixture.Id()).empty());
        REQUIRE(session->airshipScene);
        CHECK(session->airshipScene->phase == AirshipSceneReceipt::Phase::Waiting);
        // An early result, and an arrival before departure, cannot authorize travel.
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
        CHECK_FALSE(session->airshipTravel);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure);
        CHECK(runtime.DrainPendingSessionSends(fixture.Id()).size() == 3);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure + 1);
        CHECK(runtime.DrainPendingSessionSends(fixture.Id()).empty());
        const auto actor   = actors.Entries().front().actorId;
        auto       pending = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 55, "airshipTravel", { 0x0F });
        REQUIRE(pending);
        // The client answers the type-5 kick with a pending type-55 block, which the server admits.
        auto admitted = ProcessClientPacket(runtime, *pending);
        REQUIRE(admitted.clientSends.size() == 1);
        CHECK(admitted.clientSends.front().payload[4] == 2);
        CHECK(admitted.clientSends.front().payload[8] == 55);
        auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 5, "airshipTravel", { 0x0F });
        REQUIRE(start);
        auto delegated = ProcessClientPacket(runtime, *start);
        REQUIRE(delegated.Succeeded());
        REQUIRE(session->airshipScene);
        CHECK(session->airshipScene->phase == AirshipSceneReceipt::Phase::Playing);
        CHECK_FALSE(session->eventCoroutineWait);
        REQUIRE(delegated.clientSends.size() == 1);
        const auto arguments = DecodeLuaParams(std::span<const std::uint8_t>(delegated.clientSends.front().payload).subspan(0x49));
        REQUIRE(arguments.Succeeded());
        REQUIRE(arguments.arguments.size() == 5);
        CHECK(arguments.arguments[0].actorId == fixture.Id());
        CHECK(arguments.arguments[1].actorId == lua.AirshipSceneDirectorActorId());
        CHECK(arguments.arguments[2].stringValue == "eventDeparture");
        CHECK(arguments.arguments[3].stringValue == route.departureScene);
        CHECK(arguments.arguments[4].stringValue == route.arrivalScene);
        CHECK(ProcessClientPacket(runtime, *start).clientSends.empty());
        auto duplicatePending = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 55, "airshipTravel", { 0x0F });
        REQUIRE(duplicatePending);
        auto removed = ProcessClientPacket(runtime, *duplicatePending);
        REQUIRE(removed.clientSends.size() == 1);
        CHECK(removed.clientSends.front().payload[4] == 3);
        CHECK(removed.clientSends.front().payload[8] == 55);
        auto strayPending = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 55, "otherTalk", { 0x0F });
        REQUIRE(strayPending);
        auto stray = ProcessClientPacket(runtime, *strayPending);
        REQUIRE(stray.clientSends.size() == 1);
        CHECK(stray.clientSends.front().payload[4] == 3);
        CHECK(stray.clientSends.front().payload[8] == 55);
        CHECK(session->currentEventOwner == actor);
        CHECK(session->currentEventType == 5);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, "otherScene")));
        CHECK_FALSE(session->airshipScene->playSeen);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene)));
        CHECK(session->airshipScene->sceneIndex == 0);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
        CHECK(session->airshipScene->sceneIndex == 0);
        const auto generation = session->registrationGeneration;
        ++session->registrationGeneration;
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
        CHECK_FALSE(session->airshipScene->playSeen);
        session->registrationGeneration = generation;
        session->currentEventOwner      = fixture.Id();
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
        CHECK_FALSE(session->airshipScene->playSeen);
        session->currentEventOwner = actor;
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
        REQUIRE(session->airshipScene->playSeen);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), skip ? 1 : 2, route.departureScene, skip ? 0xFF : 0)));
        CHECK(session->airshipScene->sceneIndex == 1);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), skip ? 1 : 2, route.departureScene)));
        CHECK(session->airshipScene->sceneIndex == 1);
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), skip ? 1 : 2, route.arrivalScene, skip ? 0xFF : 0)));
        // The result pair only arms the landing; the scene call's void return lands.
        CHECK(session->airshipBooking->state == AirshipFinancialState::Booked);
        CHECK(session->zoneId == AirshipTestOrigin(*catalog, route));
        auto landed = ProcessClientPacket(runtime, AirshipTestSceneReturn(fixture.Id()));
        REQUIRE(landed.Succeeded());
        REQUIRE(session->airshipBooking);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Arrived);
        CHECK(session->zoneId == route.destinationZoneId);
        CHECK(Gil(*session->character) == 6500);
        auto repeated = ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene));
        CHECK(repeated.backendSends.empty());
        CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 6500);
        CHECK(runtime.Movement().TryRefundAirship(fixture.Id(), departure + 2).error == AirshipBookingError::StaleBooking);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship flight invitation binds DftSrt before a type 5 airshipTravel kick", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
    SeededMapRuntime         runtime(zones, lua);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
    REQUIRE(quote.Succeeded());
    auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
    const auto sends = runtime.DrainPendingSessionSends(fixture.Id());
    REQUIRE(sends.size() == 3);
    using bahamut::protocol::MapServerOpcode;
    // Condition, then the DftSrt bind, then the kick that starts the flight.
    REQUIRE(HasOpcode(sends[0], MapServerOpcode::SetNoticeEventCondition));
    REQUIRE(HasOpcode(sends[1], MapServerOpcode::ActorInstantiate));
    REQUIRE(HasOpcode(sends[2], MapServerOpcode::KickEvent));
    const auto text = [](const bahamut::protocol::SubPacket& packet, const std::size_t offset)
    {
        return std::string(reinterpret_cast<const char*>(packet.payload.data() + offset));
    };
    CHECK(text(sends[0], 2) == "airshipTravel");
    CHECK(text(sends[1], 0x04) == "DftSrt");
    CHECK(text(sends[1], 0x24) == "DftSrt");
    CHECK(sends[2].payload[8] == 5);
    CHECK(text(sends[2], 0x10) == "airshipTravel");
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship passengers land while live position updates keep their slot dirty", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    const auto& route = GilOnlyRoute(*catalog);
    for (const std::size_t passengers : { std::size_t{ 1 }, std::size_t{ 2 } })
    {
        CAPTURE(passengers);
        std::vector<std::unique_ptr<AirshipDatabaseCharacter>> fixtures;
        for (std::size_t index = 0; index != passengers; ++index)
        {
            auto seed              = AirshipSeed(*catalog, 9000);
            seed.name              = index == 0 ? "AirshipTest" : "AirshipTwo";
            seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
            seed.destinationZoneId = 0;
            fixtures.push_back(std::make_unique<AirshipDatabaseCharacter>(seed));
        }
        auto              zones  = AirshipTestZones(*catalog);
        auto              actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime lua(authored.host, statics.actors, actors);
        SeededMapRuntime  runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        const auto actor   = actors.Entries().front().actorId;
        const auto session = [&](std::size_t index)
        {
            auto* found = runtime.Sessions().GetSession(fixtures[index]->Id());
            REQUIRE(found);
            return found;
        };
        std::int64_t departure = 0;
        for (std::size_t index = 0; index != passengers; ++index)
        {
            REQUIRE(runtime.ProcessSessionBegin({ fixtures[index]->Id(), true, 0, 1 }).Succeeded());
            InitializeAirshipTestOrigin(*session(index), actors);
            const auto quote = runtime.Movement().QuoteAirship(*session(index)->character, route.attendantActorClassId, route.destinationChoice, false);
            REQUIRE(quote.Succeeded());
            auto paid = runtime.Movement().BookAirship(fixtures[index]->Id(), *quote.quote, 135999);
            fixtures[index]->Track(paid);
            REQUIRE(paid.Succeeded());
            departure = paid.booking->departureUtcMillis;
        }
        for (std::size_t index = 0; index != passengers; ++index)
        {
            MapRuntimeAirshipTestAccess::TickJourney(runtime, fixtures[index]->Id(), departure);
            auto start = BuildEventStartPacket(fixtures[index]->Id(), fixtures[index]->Id(), actor, 0, 0, 5, "airshipTravel", { 0x0F });
            REQUIRE(start);
            REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
            REQUIRE(session(index)->airshipScene);
            CHECK(session(index)->airshipScene->phase == AirshipSceneReceipt::Phase::Playing);
        }
        // Both clients play their scenes together; a result for one never advances the other.
        const std::array<std::pair<std::uint32_t, std::string_view>, 3> steps = { { { 0, route.departureScene }, { 2, route.departureScene }, { 0, route.arrivalScene } } };
        for (const auto& [selector, scene] : steps)
        {
            for (std::size_t index = 0; index != passengers; ++index)
            {
                static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixtures[index]->Id(), selector, scene)));
            }
        }
        for (std::size_t index = 0; index != passengers; ++index)
        {
            // A standing client still re-stages its position between the five second flushes.
            MapRuntimeAirshipTestAccess::InjectSlot(runtime, *session(index)->character, session(index)->registrationGeneration);
        }
        for (std::size_t index = 0; index != passengers; ++index)
        {
            for (std::size_t other = index + 1; other < passengers; ++other)
            {
                CHECK(session(other)->airshipBooking->state == AirshipFinancialState::Booked);
                CHECK(session(other)->zoneId == AirshipTestOrigin(*catalog, route));
            }
            static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixtures[index]->Id(), 2, route.arrivalScene)));
            CHECK(session(index)->airshipBooking->state == AirshipFinancialState::Booked);
            auto landed = ProcessClientPacket(runtime, AirshipTestSceneReturn(fixtures[index]->Id()));
            REQUIRE(landed.Succeeded());
            TrackAirshipSession(*fixtures[index], *session(index));
            CHECK(session(index)->airshipBooking->state == AirshipFinancialState::Arrived);
            CHECK(session(index)->zoneId == route.destinationZoneId);
            CHECK_FALSE(MapRuntimeAirshipTestAccess::Slot(runtime, fixtures[index]->Id()));
            CHECK(Gil(*session(index)->character) == 6500);
        }
        for (auto& fixture : fixtures)
        {
            REQUIRE(fixture->Cleanup());
        }
    }
}

TEST_CASE("Airship stalled scene phases refund once and release Lua talk", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    // No invitation reply, no first/second scene callback, and no prepare admission. Phase 4 admits
    // the pending type-55 reply to the kick but never sends the type-5 start.
    for (unsigned phase = 0; phase != 5; ++phase)
    {
        CAPTURE(phase);
        const auto& route      = GilOnlyRoute(*catalog);
        auto        seed       = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter fixture(seed);
        auto                     zones  = AirshipTestZones(*catalog);
        auto                     actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
        SeededMapRuntime         runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
        REQUIRE(session->airshipScene);
        REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Invited);
        const auto actor = actors.Entries().front().actorId;
        auto       start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 5, "airshipTravel", { 0x0F });
        REQUIRE(start);
        if (phase == 4)
        {
            auto pending = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 55, "airshipTravel", { 0x0F });
            REQUIRE(pending);
            auto admitted = ProcessClientPacket(runtime, *pending);
            REQUIRE(admitted.clientSends.size() == 1);
            CHECK(admitted.clientSends.front().payload[4] == 2);
            CHECK(admitted.clientSends.front().payload[8] == 55);
            REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Invited);
        }
        else if (phase != 0)
        {
            REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
            REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Playing);
            static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
            if (phase >= 2)
            {
                static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 1, route.departureScene)));
                REQUIRE(session->airshipScene->sceneIndex == 1);
                static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
            }
            if (phase == 3)
            {
                // An older registration's slot is a competing writer that prepare must not save over.
                MapRuntimeAirshipTestAccess::InjectSlot(runtime, *session->character, session->registrationGeneration - 1);
                static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene)));
                static_cast<void>(ProcessClientPacket(runtime, AirshipTestSceneReturn(fixture.Id())));
                REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Complete);
                REQUIRE_FALSE(session->airshipTravel);
            }
        }
        const auto deadline = session->airshipScene->phaseDeadlineUtcMillis;
        REQUIRE(deadline > paid.booking->departureUtcMillis);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), deadline - 1);
        REQUIRE(session->airshipScene);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::Booked);
        static_cast<void>(runtime.DrainPendingSessionSends(fixture.Id()));
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), deadline);
        const auto cleanup = runtime.DrainPendingSessionSends(fixture.Id());
        if (phase != 3)
        {
            // A scene that never reached its type-5 start still holds a pending type-55 block.
            const bool pendingBlock = phase == 0 || phase == 4;
            CHECK(std::any_of(cleanup.begin(), cleanup.end(), [&](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent) && packet.payload.size() > 8 &&
                                         packet.payload[4] == (pendingBlock ? 3 : 0) && packet.payload[8] == (pendingBlock ? 55 : 5);
                              }));
        }
        CHECK_FALSE(session->airshipScene);
        CHECK(session->currentEventOwner == 0);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), deadline + 1000);
        TrackAirshipSession(fixture, *session);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::Refunded);
        const auto refundedVersion = session->airshipBooking->version;
        CHECK(Gil(*session->character) == 9000);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), deadline + 2000);
        CHECK(session->airshipBooking->version == refundedVersion);
        CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 9000);
        // A stray airshipTravel notice kick outside a scene is ended by the script; the normal talk stays released.
        auto talk = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 1, "talkDefault", { 0x0F });
        REQUIRE(talk);
        auto opened = ProcessClientPacket(runtime, *talk);
        REQUIRE(opened.Succeeded());
        CHECK(opened.luaRuntimeStatus.executed);
        REQUIRE(session->eventCoroutineWait);
        REQUIRE(runtime.EndCurrentEvent(fixture.Id()).Succeeded());
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship prepare conflict releases an unretained transaction", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
    SeededMapRuntime         runtime(zones, lua);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
    REQUIRE(quote.Succeeded());
    auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
    auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actors.Entries().front().actorId, 0, 0, 5, "airshipTravel", { 0x0F });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
    // Advance the saved owner without updating this registration's projection.
    auto due = SaveAirshipInventoryOperation(fixture.Id(), NextTransaction(*paid.booking, AirshipOperationKind::MarkRefundDue), nullptr, nullptr, false);
    fixture.Track(due);
    REQUIRE(due.Succeeded());
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene)));
    auto completed = ProcessClientPacket(runtime, AirshipTestSceneReturn(fixture.Id()));
    REQUIRE(completed.Succeeded());
    REQUIRE(session->airshipScene);
    CHECK(session->airshipScene->phase == AirshipSceneReceipt::Phase::Complete);
    CHECK_FALSE(session->airshipTravel);
    CHECK_FALSE(session->airshipPendingHeld);
    CHECK_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id()));
    CHECK(completed.backendSends.empty());
    CHECK(RequireStoredBooking(fixture.Id()).state == AirshipFinancialState::RefundDue);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship failed local landing returns to held for retry", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter  fixture(seed);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones  = AirshipTestZones(*catalog);
        auto                                        actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime                           lua(authored.host, statics.actors, actors);
        SeededMapRuntime                            runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
        auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actors.Entries().front().actorId, 0, 0, 5, "airshipTravel", { 0x0F });
        REQUIRE(start);
        REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
        // Prepare writes only the booking; fail the subsequent coupled arrival placement.
        backend.beforeBookingWrite = [&]
        {
            backend.failPositionWrite = true;
        };
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene)));
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestSceneReturn(fixture.Id())));
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
        REQUIRE(session->airshipTravel);
        REQUIRE(session->airshipScene);
        CHECK(session->airshipTravel->phase == MapAirshipTravelPhase::Held);
        CHECK_FALSE(session->airshipTravel->transaction);
        CHECK_FALSE(session->zoneInComplete);
        CHECK_FALSE(session->pendingZoneIn);
        CHECK_FALSE(backend.failPositionWrite.load());
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), session->airshipScene->phaseDeadlineUtcMillis - 1);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Arrived);
        CHECK_FALSE(session->airshipTravel);
        CHECK_FALSE(MapRuntimeAirshipTestAccess::Fence(runtime, fixture.Id()));
        CHECK(session->zoneId == route.destinationZoneId);
        CHECK(Gil(*session->character) == 6500);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship busy waiting receipt refunds after departure grace", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    for (const bool background : { false, true })
    {
        CAPTURE(background);
        const auto& route      = GilOnlyRoute(*catalog);
        auto        seed       = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter fixture(seed);
        auto                     zones  = AirshipTestZones(*catalog);
        auto                     actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
        SeededMapRuntime         runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        const auto departure = paid.booking->departureUtcMillis;
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure - 1);
        REQUIRE(session->airshipScene);
        REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Waiting);
        MapEventCoroutineWait wait;
        wait.actorId    = fixture.Id();
        wait.eventOwner = actors.Entries().front().actorId;
        wait.eventType  = 1;
        wait.eventName  = "otherTalk";
        if (background)
        {
            session->backgroundCoroutineWait = wait;
        }
        else
        {
            session->currentEventOwner  = wait.eventOwner;
            session->currentEventName   = wait.eventName;
            session->currentEventType   = wait.eventType;
            session->eventCoroutineWait = wait;
        }
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure + 29999);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::Booked);
        CHECK(runtime.DrainPendingSessionSends(fixture.Id()).empty());
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure + 30000);
        CHECK_FALSE(session->airshipScene);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
        CHECK((background ? session->backgroundCoroutineWait : session->eventCoroutineWait).has_value());
        CHECK(session->currentEventOwner == (background ? 0 : wait.eventOwner));
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), departure + 31000);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
        CHECK(Gil(*session->character) == 9000);
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship financial retry ignores subsecond event polls", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter  fixture(seed);
    AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
    {
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        auto                                        zones  = AirshipTestZones(*catalog);
        auto                                        actors = AirshipTestActors(zones, *catalog, route);
        SeededMapRuntime                            runtime(zones, authored.luaRuntime);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        REQUIRE(runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), paid.booking->bookingId, paid.booking->version, paid.booking->departureUtcMillis).Succeeded());
        backend.failBookingWrite = true;
        runtime.TickEventCoroutines(1000);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
        REQUIRE_FALSE(backend.failBookingWrite.load());
        const auto writes        = backend.bookingWrites.load();
        const auto transactions  = backend.transactionStarts.load();
        backend.failBookingWrite = true;
        runtime.TickEventCoroutines(1010);
        runtime.TickEventCoroutines(1999);
        CHECK(backend.bookingWrites.load() == writes);
        CHECK(backend.transactionStarts.load() == transactions);
        runtime.TickEventCoroutines(2000);
        CHECK(backend.bookingWrites.load() == writes + 1);
        CHECK_FALSE(backend.failBookingWrite.load());
        runtime.TickEventCoroutines(3000);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
        CHECK(Gil(*session->character) == 9000);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship attendant booking failure and lost acknowledgement keep one debit", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    for (const bool uncertain : { false, true })
    {
        const auto& route      = GilOnlyRoute(*catalog);
        auto        seed       = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter  fixture(seed);
        AirshipDelegatingDatabase backend(bahamut::db::GetDatabase());
        {
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            auto                                        zones  = AirshipTestZones(*catalog);
            auto                                        actors = AirshipTestActors(zones, *catalog, route);
            SeededMapRuntime                            runtime(zones, authored.luaRuntime);
            runtime.SetRetainerRuntime(actors);
            REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
            auto* session = runtime.Sessions().GetSession(fixture.Id());
            REQUIRE(session);
            InitializeAirshipTestOrigin(*session, actors);
            session->currentEventOwner = actors.Entries().front().actorId;
            session->currentEventName  = "talkDefault";
            session->currentEventType  = 1;
            MapRuntimeResult result;
            auto             handler = MapRuntimeAirshipTestAccess::Handler(runtime, result, *session);
            REQUIRE(handler({ fixture.Id(), "quote", route.attendantActorClassId, 0 }).status == "quoted");
            if (uncertain)
            {
                // Handler reload, Book reload, then the debit COMMIT.
                backend.commitFaultAfter = 2;
                backend.commitFault      = AirshipDelegatingDatabase::CommitFault::LostAck;
            }
            else
            {
                backend.failBookingWrite = true;
            }
            const auto outcome = handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice });
            CHECK(outcome.status == (uncertain ? "held" : "refused"));
            if (session->pendingAirshipTransaction)
            {
                AirshipRepositoryResult retained;
                retained.transaction = *session->pendingAirshipTransaction;
                fixture.Track(retained);
            }
            CHECK_FALSE(session->airshipTravel);
            CHECK_FALSE(session->airshipScene);
            CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == (uncertain ? 6500 : 9000));
            session->currentEventOwner = 0;
            session->currentEventName.clear();
            MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), 0);
            CHECK(runtime.DrainPendingSessionSends(fixture.Id()).empty() == !uncertain);
            if (uncertain)
            {
                REQUIRE(session->airshipBooking);
                TrackAirshipSession(fixture, *session);
                CHECK(Gil(*session->character) == 6500);
                session->currentEventOwner = actors.Entries().front().actorId;
                session->currentEventName  = "talkDefault";
                CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "waiting");
                CHECK(Gil(*session->character) == 6500);
            }
            else
            {
                CHECK_FALSE(session->airshipBooking);
                CHECK(Gil(*session->character) == 9000);
            }
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship ticket booking cancels and refunds through its native owner", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route      = TicketRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    FindCharacterItemPackage(seed, 0)->items.push_back({ 0, *route.ticketItemId, 1, 1, std::nullopt, std::nullopt });
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    SeededMapRuntime         runtime(zones, authored.luaRuntime);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    session->currentEventOwner = actors.Entries().front().actorId;
    session->currentEventName  = "talkDefault";
    session->currentEventType  = 1;
    MapRuntimeResult result;
    auto             handler = MapRuntimeAirshipTestAccess::Handler(runtime, result, *session);
    CHECK(handler({ fixture.Id(), "quote", route.attendantActorClassId, 0 }).status == "quoted");
    REQUIRE(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "booked");
    TrackAirshipSession(fixture, *session);
    CHECK(session->airshipBooking->quote.payment.kind == AirshipPaymentKind::Ticket);
    CHECK(Gil(*session->character) == 9000);
    CHECK(FindCharacterItemPackage(*session->character, 0)->items.empty());
    CHECK(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "waiting");
    const auto booked = *session->airshipBooking;
    REQUIRE(runtime.Movement().CancelAirshipBeforeTravel(fixture.Id(), booked.bookingId, booked.version, booked.departureUtcMillis).Succeeded());
    CHECK(session->airshipBooking->state == AirshipFinancialState::RefundDue);
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), session->airshipBooking->departureUtcMillis);
    TrackAirshipSession(fixture, *session);
    CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
    REQUIRE(FindCharacterItemPackage(*session->character, 0)->items.size() == 1);
    CHECK(FindCharacterItemPackage(*session->character, 0)->items.front().itemId == *route.ticketItemId);
    CHECK(Gil(*session->character) == 9000);
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), session->airshipBooking->departureUtcMillis + 1);
    CHECK(FindCharacterItemPackage(*session->character, 0)->items.front().quantity == 1);
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship booked and playing disconnects recover loaded obligations", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    for (const bool playing : { false, true })
    {
        const auto& route      = GilOnlyRoute(*catalog);
        auto        seed       = AirshipSeed(*catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
        seed.destinationZoneId = 0;
        AirshipDatabaseCharacter fixture(seed);
        auto                     zones  = AirshipTestZones(*catalog);
        auto                     actors = AirshipTestActors(zones, *catalog, route);
        LuaHostMapRuntime        lua(authored.host, statics.actors, actors);
        SeededMapRuntime         runtime(zones, lua);
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        auto* session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto actor           = actors.Entries().front().actorId;
        session->currentEventOwner = actor;
        session->currentEventName  = "talkDefault";
        session->currentEventType  = 1;
        MapRuntimeResult result;
        auto             oldHandler = MapRuntimeAirshipTestAccess::Handler(runtime, result, *session);
        const auto       quote      = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        session->currentEventOwner = 0;
        session->currentEventName.clear();
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis - (playing ? 0 : 1));
        if (playing)
        {
            auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actor, 0, 0, 5, "airshipTravel", { 0x0F });
            REQUIRE(start);
            REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
            static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
            REQUIRE(session->airshipScene->playSeen);
        }
        const auto               oldGeneration = session->registrationGeneration;
        bahamut::ipc::SessionEnd end{ fixture.Id() };
        end.worldRegistrationGeneration = 1;
        REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 2 }).Succeeded());
        session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        REQUIRE(session->registrationGeneration != oldGeneration);
        REQUIRE(session->airshipBooking);
        CHECK(session->airshipBooking->bookingId == paid.booking->bookingId);
        CHECK_FALSE(session->airshipScene);
        CHECK_FALSE(session->eventCoroutineWait);
        CHECK(Gil(*session->character) == 6500);
        CHECK(oldHandler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "refused");
        static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
        CHECK_FALSE(session->airshipTravel);
        InitializeAirshipTestOrigin(*session, actors);
        static_cast<void>(runtime.DrainPendingSessionSends(fixture.Id()));
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis + (playing ? 1 : 0));
        if (playing)
        {
            CHECK_FALSE(session->airshipScene);
            REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
            MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis + 2);
            TrackAirshipSession(fixture, *session);
            CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
            CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 9000);
        }
        else
        {
            REQUIRE(session->airshipScene);
            CHECK(session->airshipScene->phase == AirshipSceneReceipt::Phase::Invited);
            CHECK(runtime.DrainPendingSessionSends(fixture.Id()).size() == 3);
            CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 6500);
        }
        REQUIRE(fixture.Cleanup());
    }
}

TEST_CASE("Airship missing scene support holds and lost origin refunds", "[map][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto& route      = GilOnlyRoute(*catalog);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = AirshipTestOrigin(*catalog, route);
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    SeededMapRuntime         runtime(zones, authored.luaRuntime);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    REQUIRE(authored.luaRuntime.AirshipSceneDirectorActorId() == 0);
    const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
    REQUIRE(quote.Succeeded());
    auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    SECTION("missing scene support holds at departure")
    {
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
        CHECK(runtime.DrainPendingSessionSends(fixture.Id()).empty());
        CHECK_FALSE(session->airshipTravel);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Booked);
        CHECK(Gil(*session->character) == 6500);
    }
    SECTION("lost origin refunds before departure")
    {
        // Loss of origin is independent of the missed-departure policy.
        session->zoneId = route.destinationZoneId;
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis - 2000);
        REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis - 1000);
        TrackAirshipSession(fixture, *session);
        CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
        CHECK(Gil(*session->character) == 9000);
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
        CHECK(Gil(*LoadCharacterCore(fixture.Id()).character) == 9000);
    }
    REQUIRE(fixture.Cleanup());
}

TEST_CASE("Airship paired scene hands a pending remote request to its native owner", "[map][airship][database][ipc]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    const auto& route      = GilOnlyRoute(*catalog);
    const auto  origin     = AirshipTestOrigin(*catalog, route);
    auto        seed       = AirshipSeed(*catalog, 9000);
    seed.currentZoneId     = origin;
    seed.destinationZoneId = 0;
    AirshipDatabaseCharacter fixture(seed);
    auto                     zones  = AirshipTestZones(*catalog);
    auto                     actors = AirshipTestActors(zones, *catalog, route);
    ZoneRegistry             sourceZones;
    REQUIRE(sourceZones.AddZone(*zones.GetZone(origin)) == ZoneRegistryError::None);
    LuaHostMapRuntime lua(authored.host, statics.actors, actors);
    SeededMapRuntime  runtime(sourceZones, lua);
    runtime.SetRetainerRuntime(actors);
    REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(fixture.Id());
    REQUIRE(session);
    InitializeAirshipTestOrigin(*session, actors);
    const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
    REQUIRE(quote.Succeeded());
    auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
    fixture.Track(paid);
    REQUIRE(paid.Succeeded());
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis);
    auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actors.Entries().front().actorId, 0, 0, 5, "airshipTravel", { 0x0F });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
    static_cast<void>(ProcessClientPacket(runtime, AirshipTestNotice(fixture.Id(), 2, route.arrivalScene)));
    auto transferred = ProcessClientPacket(runtime, AirshipTestSceneReturn(fixture.Id()));
    REQUIRE(transferred.Succeeded());
    REQUIRE(transferred.backendSends.size() == 1);
    const auto* request = std::get_if<bahamut::ipc::WorldRequestZoneChange>(&transferred.backendSends.front());
    REQUIRE(request);
    REQUIRE(session->airshipBooking->state == AirshipFinancialState::TransferPending);
    CHECK(request->airshipTransfer == session->airshipTravel->context);
    CHECK(request->destination.destinationZoneId == route.destinationZoneId);
    CHECK(request->requestId.Valid());
    CHECK(session->zoneId == origin);
    CHECK(Gil(*session->character) == 6500);
    REQUIRE(runtime.Movement().PublishZoneChangeRequest(*request));
    bahamut::ipc::WorldError rejected{ fixture.Id(), bahamut::ipc::kWorldErrorZoneChangeAirshipRejected, session->registrationGeneration, request->airshipTransfer, request->requestId };
    static_cast<void>(runtime.Movement().ProcessWorldError(rejected));
    REQUIRE(session->airshipBooking->state == AirshipFinancialState::RefundDue);
    CHECK_FALSE(session->airshipTravel);
    MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), paid.booking->departureUtcMillis + 1);
    TrackAirshipSession(fixture, *session);
    CHECK(session->airshipBooking->state == AirshipFinancialState::Refunded);
    CHECK(Gil(*session->character) == 9000);
    REQUIRE(fixture.Cleanup());
}

namespace
{

// One buyer who books through the attendant handler, the path that owes a dock move.
struct AirshipBoardingRig
{
    template <typename Statics>
    AirshipBoardingRig(AirshipFixture& authored, const AirshipCatalog& catalogIn, const Statics& statics)
    : catalog(catalogIn)
    , route(GilOnlyRoute(catalogIn))
    , fixture(Seed(catalogIn, route))
    , zones(AirshipTestZones(catalogIn))
    , actors(AirshipTestActors(zones, catalogIn, route))
    , lua(authored.host, statics, actors)
    , runtime(zones, lua)
    {
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        session->currentEventOwner = actors.Entries().front().actorId;
        session->currentEventName  = "talkDefault";
        session->currentEventType  = 1;
        MapRuntimeResult result;
        auto             handler = MapRuntimeAirshipTestAccess::Handler(runtime, result, *session);
        REQUIRE(handler({ fixture.Id(), "book", route.attendantActorClassId, route.destinationChoice }).status == "booked");
        TrackAirshipSession(fixture, *session);
        session->currentEventOwner = 0;
        session->currentEventName.clear();
        session->currentEventType = 0;
    }

    static CharacterCore Seed(const AirshipCatalog& catalog, const AirshipRoute& route)
    {
        auto seed              = AirshipSeed(catalog, 9000);
        seed.currentZoneId     = AirshipTestOrigin(catalog, route);
        seed.destinationZoneId = 0;
        return seed;
    }

    void Tick(std::int64_t now)
    {
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), now);
    }

    // The client answers the dock arrival: the zone-in completes and the origin actor streams again.
    void FinishZoneIn()
    {
        InitializeAirshipTestOrigin(*session, actors);
    }

    std::int64_t Departure() const
    {
        return session->airshipBooking->departureUtcMillis;
    }

    const AirshipCatalog&    catalog;
    const AirshipRoute&      route;
    AirshipDatabaseCharacter fixture;
    ZoneRegistry             zones;
    ScriptActorLookup        actors;
    LuaHostMapRuntime        lua;
    SeededMapRuntime         runtime;
    MapSession*              session = nullptr;
};

} // namespace

TEST_CASE("Airship purchase moves the buyer to the boarding position", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipBoardingRig rig(authored, *catalog, statics.actors);
    auto&              session = *rig.session;
    const auto*        dock    = catalog->Boarding(session.airshipBooking->originZoneId);
    REQUIRE(dock);
    CHECK_FALSE(session.character->currentPrivateArea);
    REQUIRE(session.airshipBoarding);
    CHECK_FALSE(session.pendingZoneIn);

    rig.Tick(session.airshipBooking->bookedUtcMillis);

    REQUIRE(session.pendingZoneIn);
    CHECK(session.pendingZoneIn->spawnType == 10);
    CHECK(session.pendingZoneIn->zoneId == dock->zoneId);
    CHECK_FALSE(session.zoneInComplete);
    CHECK(session.airshipBoarding->moving);
    CHECK(session.character->position.x == dock->position.x);
    CHECK(session.character->position.y == dock->position.y);
    CHECK(session.character->position.z == dock->position.z);
    CHECK(session.character->position.rotation == dock->position.rotation);
    CHECK_FALSE(session.pendingZoneIn->privateArea);
    CHECK(session.airshipBooking->state == AirshipFinancialState::Booked);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship departure waits for the boarding zone-in", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipBoardingRig rig(authored, *catalog, statics.actors);
    auto&              session   = *rig.session;
    const auto         departure = rig.Departure();

    rig.Tick(departure - 1);
    REQUIRE(session.pendingZoneIn);
    rig.Tick(departure - 1);
    CHECK_FALSE(session.airshipScene);

    rig.FinishZoneIn();
    rig.Tick(departure - 1);
    REQUIRE(session.airshipScene);
    CHECK(session.airshipScene->phase == AirshipSceneReceipt::Phase::Waiting);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship refused boarding move keeps one paid booking for retry", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipBoardingRig rig(authored, *catalog, statics.actors);
    auto&              session   = *rig.session;
    const auto         bookingId = session.airshipBooking->bookingId;
    const auto         before    = session.character->position;
    const auto         departure = rig.Departure();

    session.tonicMedicineRaisePending = true;
    rig.Tick(departure - 2);
    CHECK_FALSE(session.pendingZoneIn);
    CHECK(session.zoneInComplete);
    REQUIRE(session.airshipBoarding);
    CHECK_FALSE(session.airshipBoarding->moving);
    CHECK(session.character->position.x == before.x);
    CHECK(session.character->destinationZoneId == 0);
    REQUIRE(session.airshipBooking);
    CHECK(session.airshipBooking->bookingId == bookingId);
    CHECK(session.airshipBooking->state == AirshipFinancialState::Booked);
    CHECK_FALSE(session.airshipScene);

    session.tonicMedicineRaisePending = false;
    rig.Tick(departure - 1);
    CHECK(session.pendingZoneIn);
    CHECK(session.airshipBoarding->moving);
    CHECK(session.airshipBooking->bookingId == bookingId);
    CHECK(Gil(*session.character) == 6500);
    CHECK(Gil(*LoadCharacterCore(rig.fixture.Id()).character) == 6500);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship boarding zone change keeps its own booking", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipBoardingRig rig(authored, *catalog, statics.actors);
    auto&              session   = *rig.session;
    const auto         bookingId = session.airshipBooking->bookingId;
    const auto         departure = rig.Departure();

    rig.Tick(departure - 2);
    REQUIRE(session.pendingZoneIn);
    REQUIRE(session.airshipBooking);
    CHECK(session.airshipBooking->bookingId == bookingId);
    CHECK(session.airshipBooking->state == AirshipFinancialState::Booked);

    rig.FinishZoneIn();
    rig.Tick(departure - 1);
    REQUIRE(session.airshipBooking);
    CHECK(session.airshipBooking->bookingId == bookingId);
    CHECK(session.airshipBooking->state == AirshipFinancialState::Booked);
    CHECK(Gil(*session.character) == 6500);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship boarding that finishes after departure takes the missed-departure refund once", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipBoardingRig rig(authored, *catalog, statics.actors);
    auto&              session   = *rig.session;
    const auto         departure = rig.Departure();

    rig.Tick(departure - 1);
    REQUIRE(session.pendingZoneIn);
    rig.FinishZoneIn();
    rig.Tick(departure + 1);
    CHECK_FALSE(session.airshipScene);
    CHECK_FALSE(session.airshipBoarding);
    REQUIRE(session.airshipBooking);
    CHECK(session.airshipBooking->state == AirshipFinancialState::RefundDue);
    rig.Tick(departure + 2);
    TrackAirshipSession(rig.fixture, session);
    CHECK(session.airshipBooking->state == AirshipFinancialState::Refunded);
    const auto version = session.airshipBooking->version;
    rig.Tick(departure + 3);
    CHECK(session.airshipBooking->version == version);
    CHECK(Gil(*session.character) == 9000);
    REQUIRE(rig.fixture.Cleanup());
}

namespace
{

// A booked passenger inside the departure scene call, after the first scene's result.
struct AirshipSceneReturnRig
{
    template <typename Statics>
    AirshipSceneReturnRig(AirshipFixture& authored, const AirshipCatalog& catalogIn, const Statics& statics)
    : route(GilOnlyRoute(catalogIn))
    , origin(AirshipTestOrigin(catalogIn, route))
    , fixture(Seed(catalogIn, origin))
    , zones(AirshipTestZones(catalogIn))
    , actors(AirshipTestActors(zones, catalogIn, route))
    , lua(authored.host, statics, actors)
    , runtime(zones, lua)
    {
        runtime.SetRetainerRuntime(actors);
        REQUIRE(runtime.ProcessSessionBegin({ fixture.Id(), true, 0, 1 }).Succeeded());
        session = runtime.Sessions().GetSession(fixture.Id());
        REQUIRE(session);
        InitializeAirshipTestOrigin(*session, actors);
        const auto quote = runtime.Movement().QuoteAirship(*session->character, route.attendantActorClassId, route.destinationChoice, false);
        REQUIRE(quote.Succeeded());
        auto paid = runtime.Movement().BookAirship(fixture.Id(), *quote.quote, 135999);
        fixture.Track(paid);
        REQUIRE(paid.Succeeded());
        departure = paid.booking->departureUtcMillis;
        Tick(departure);
        auto start = BuildEventStartPacket(fixture.Id(), fixture.Id(), actors.Entries().front().actorId, 0, 0, 5, "airshipTravel", { 0x0F });
        REQUIRE(start);
        REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
        static_cast<void>(Send(AirshipTestNotice(fixture.Id(), 0, route.departureScene)));
        static_cast<void>(Send(AirshipTestNotice(fixture.Id(), 2, route.departureScene)));
        static_cast<void>(Send(AirshipTestNotice(fixture.Id(), 0, route.arrivalScene)));
        REQUIRE(session->airshipScene);
        REQUIRE(session->airshipScene->phase == AirshipSceneReceipt::Phase::Playing);
        REQUIRE(session->airshipScene->sceneIndex == 1);
    }

    static CharacterCore Seed(const AirshipCatalog& catalog, std::uint32_t origin)
    {
        auto seed              = AirshipSeed(catalog, 9000);
        seed.currentZoneId     = origin;
        seed.destinationZoneId = 0;
        return seed;
    }

    void Tick(std::int64_t now)
    {
        MapRuntimeAirshipTestAccess::TickJourney(runtime, fixture.Id(), now);
    }

    bahamut::map::MapRuntimeResult Send(const bahamut::protocol::SubPacket& packet)
    {
        return ProcessClientPacket(runtime, packet);
    }

    // The second scene's result: both results are in, the scene call has not returned.
    bahamut::map::MapRuntimeResult SecondResult()
    {
        return Send(AirshipTestNotice(fixture.Id(), 2, route.arrivalScene));
    }

    static std::size_t EndEvents(const std::vector<bahamut::protocol::SubPacket>& packets)
    {
        return static_cast<std::size_t>(std::count_if(packets.begin(), packets.end(), [](const auto& packet)
                                                      {
                                                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                                                      }));
    }

    // Still inside the scene call: booked at the origin with the attendant event open and no landing started.
    void CheckHeld() const
    {
        CHECK(session->airshipBooking->state == AirshipFinancialState::Booked);
        CHECK_FALSE(session->airshipTravel);
        CHECK(session->zoneId == origin);
        CHECK(session->currentEventOwner == actors.Entries().front().actorId);
        CHECK(session->currentEventType == 5);
        REQUIRE(session->airshipScene);
        CHECK(session->airshipScene->phase == AirshipSceneReceipt::Phase::Playing);
        CHECK(Gil(*session->character) == 6500);
    }

    const AirshipRoute&      route;
    std::uint32_t            origin;
    AirshipDatabaseCharacter fixture;
    ZoneRegistry             zones;
    ScriptActorLookup        actors;
    LuaHostMapRuntime        lua;
    SeededMapRuntime         runtime;
    MapSession*              session   = nullptr;
    std::int64_t             departure = 0;
};

} // namespace

TEST_CASE("Airship holds the landing until the scene call returns", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipSceneReturnRig rig(authored, *catalog, statics.actors);
    static_cast<void>(rig.runtime.DrainPendingSessionSends(rig.fixture.Id()));

    const auto second = rig.SecondResult();
    REQUIRE(second.Succeeded());
    CHECK(AirshipSceneReturnRig::EndEvents(second.clientSends) == 0);
    CHECK(second.backendSends.empty());
    CHECK(rig.session->airshipScene->sceneIndex == 2);
    rig.CheckHeld();

    // A tick before the deadline neither ends the event nor lands.
    rig.Tick(rig.session->airshipScene->phaseDeadlineUtcMillis - 1);
    CHECK(AirshipSceneReturnRig::EndEvents(rig.runtime.DrainPendingSessionSends(rig.fixture.Id())) == 0);
    rig.CheckHeld();
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship lands once on the void scene return", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipSceneReturnRig rig(authored, *catalog, statics.actors);
    static_cast<void>(rig.SecondResult());
    static_cast<void>(rig.runtime.DrainPendingSessionSends(rig.fixture.Id()));
    rig.CheckHeld();

    const auto landed = rig.Send(AirshipTestSceneReturn(rig.fixture.Id()));
    REQUIRE(landed.Succeeded());
    TrackAirshipSession(rig.fixture, *rig.session);
    auto sends = landed.clientSends;
    for (auto& packet : rig.runtime.DrainPendingSessionSends(rig.fixture.Id()))
    {
        sends.push_back(std::move(packet));
    }
    CHECK(AirshipSceneReturnRig::EndEvents(sends) == 1);
    CHECK(rig.session->currentEventOwner == 0);
    CHECK(rig.session->airshipBooking->state == AirshipFinancialState::Arrived);
    CHECK(rig.session->zoneId == rig.route.destinationZoneId);
    CHECK(Gil(*rig.session->character) == 6500);
    const auto version = rig.session->airshipBooking->version;

    // A second return, or a later tick, lands nothing more.
    const auto repeated = rig.Send(AirshipTestSceneReturn(rig.fixture.Id()));
    CHECK(AirshipSceneReturnRig::EndEvents(repeated.clientSends) == 0);
    CHECK(repeated.backendSends.empty());
    rig.Tick(rig.session->airshipBooking->departureUtcMillis + 1);
    CHECK(AirshipSceneReturnRig::EndEvents(rig.runtime.DrainPendingSessionSends(rig.fixture.Id())) == 0);
    CHECK(rig.session->airshipBooking->version == version);
    CHECK(rig.session->zoneId == rig.route.destinationZoneId);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship early or non void scene replies do not land", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipSceneReturnRig rig(authored, *catalog, statics.actors);
    const auto            id = rig.fixture.Id();

    // A void return before both results are in is not the end of the call.
    const auto early = rig.Send(AirshipTestSceneReturn(id));
    CHECK(AirshipSceneReturnRig::EndEvents(early.clientSends) == 0);
    CHECK(rig.session->airshipScene->sceneIndex == 1);
    rig.CheckHeld();

    static_cast<void>(rig.SecondResult());
    static_cast<void>(rig.runtime.DrainPendingSessionSends(id));
    rig.CheckHeld();

    const std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> replies = {
        { 1, { 0x05, 0x0F } },
        { 0, { 0x0F } },
    };
    for (const auto& [unknown1, params] : replies)
    {
        CAPTURE(unknown1, params);
        const auto reply = rig.Send(AirshipTestSceneReturn(id, unknown1, params));
        CHECK(AirshipSceneReturnRig::EndEvents(reply.clientSends) == 0);
        CHECK(reply.backendSends.empty());
        CHECK(AirshipSceneReturnRig::EndEvents(rig.runtime.DrainPendingSessionSends(id)) == 0);
        rig.CheckHeld();
    }

    // The event stayed alive, so the real return still lands.
    static_cast<void>(rig.Send(AirshipTestSceneReturn(id)));
    TrackAirshipSession(rig.fixture, *rig.session);
    CHECK(rig.session->airshipBooking->state == AirshipFinancialState::Arrived);
    CHECK(rig.session->zoneId == rig.route.destinationZoneId);
    REQUIRE(rig.fixture.Cleanup());
}

TEST_CASE("Airship missing scene return cancels at the deadline without landing", "[map][lua][airship][database]")
{
    AirshipFixture authored;
    const auto     catalog = authored.luaRuntime.GetAirshipCatalog();
    REQUIRE(catalog);
    const auto statics = LoadStaticActorsManifest(std::filesystem::current_path() / "data/staticactor_class_paths.json");
    REQUIRE(statics.Succeeded());
    AirshipSceneReturnRig rig(authored, *catalog, statics.actors);
    const auto            id = rig.fixture.Id();
    static_cast<void>(rig.SecondResult());
    static_cast<void>(rig.runtime.DrainPendingSessionSends(id));
    const auto deadline = rig.session->airshipScene->phaseDeadlineUtcMillis;

    rig.Tick(deadline - 1);
    CHECK(AirshipSceneReturnRig::EndEvents(rig.runtime.DrainPendingSessionSends(id)) == 0);
    rig.CheckHeld();

    rig.Tick(deadline);
    // The cancel releases the event with selector 0 and refunds; it never starts a landing.
    const auto cleanup = rig.runtime.DrainPendingSessionSends(id);
    CHECK(AirshipSceneReturnRig::EndEvents(cleanup) == 1);
    CHECK(std::any_of(cleanup.begin(), cleanup.end(), [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent) && packet.payload.size() > 8 &&
                                 packet.payload[4] == 0 && packet.payload[8] == 5;
                      }));
    CHECK_FALSE(rig.session->airshipScene);
    CHECK_FALSE(rig.session->airshipTravel);
    CHECK(rig.session->currentEventOwner == 0);
    CHECK(rig.session->zoneId == rig.origin);
    REQUIRE(rig.session->airshipBooking->state == AirshipFinancialState::RefundDue);

    rig.Tick(deadline + 1000);
    TrackAirshipSession(rig.fixture, *rig.session);
    CHECK(rig.session->airshipBooking->state == AirshipFinancialState::Refunded);
    CHECK(Gil(*rig.session->character) == 9000);

    // A reply that arrives after the cancel lands nothing.
    const auto late = rig.Send(AirshipTestSceneReturn(id));
    CHECK(AirshipSceneReturnRig::EndEvents(late.clientSends) == 0);
    CHECK(late.backendSends.empty());
    CHECK(rig.session->zoneId == rig.origin);
    CHECK(rig.session->airshipBooking->state == AirshipFinancialState::Refunded);
    REQUIRE(rig.fixture.Cleanup());
}
