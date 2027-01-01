#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actors.h"
#include "harness/test_application.h"
#include "harness/test_player.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "map_runtime_tests_common.h"
#include "map_settings.h"
#include "protocol/game/c2s/0x00ce_unknown_0xce.h"
#include "transports/ferry.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut::map;
using bahamut::protocol::MapServerOpcode;
using bahamut::protocol::SubPacket;
using bahamut::test::TestApplication;
using bahamut::test::TestPlayer;

constexpr std::uint32_t kLimsaZone           = 230;
constexpr std::uint32_t kWesternThanalanZone = 172;
constexpr std::uint32_t kDeckZone            = 200;
constexpr std::uint32_t kSteersmanClass      = 1001291;

// A cycle start, so each offset below reads as a second of the 600 s cycle.
constexpr std::int64_t kDeparture = 600 * 3'000'000LL;
constexpr std::int64_t kArrival   = kDeparture + 540;

constexpr FerrySchedule kSchedule{ 600, 0, 15, 540, 30, 180, 15 };

// Independent expectations of scripts/data/ferry.lua, not a second catalog.
struct Leg
{
    std::uint32_t     attendantClass;
    std::uint32_t     origin;
    std::uint32_t     destination;
    std::string_view  scene;
    std::string_view  name;
    std::string_view  steersman;
    CharacterPosition waiting;
    CharacterPosition deck;
    CharacterPosition landing;
    std::uint16_t     arrivalText;
};

constexpr Leg kGert{ 1500004, kLimsaZone, kWesternThanalanZone, "vsl0l010", "FerryGert", "Ferry_Man_Noceatothan", { -812.644, 8.000, 234.744, -1.545 }, { 4.458, 11.750, -127.088, 1.592 }, { -2187.191, 14.600, -400.850, -0.047 }, 4 };
constexpr Leg kSylviel{ 1500109, kWesternThanalanZone, kLimsaZone, "vsl0u010", "FerrySylv", "Ferry_Man_Thantonocea", { -2187.191, 14.600, -400.850, -0.047 }, { -4.141, 11.750, 128.004, -1.565 }, { -812.644, 8.000, 234.744, -1.545 }, 3 };

struct Passenger
{
    std::uint32_t id        = 0;
    std::uint32_t attendant = 0;
    const Leg*    leg       = nullptr;
};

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

MapSession& SessionOf(TestApplication& app, const std::uint32_t id)
{
    auto* session = app.Runtime().Sessions().GetSession(id);
    REQUIRE(session != nullptr);
    return *session;
}

void Tick(TestApplication& app, const std::uint32_t id, const std::int64_t seconds, const std::int64_t extraMillis = 0)
{
    app.Runtime().Movement().TickFerryVoyage(id, seconds * 1000 + extraMillis);
}

std::vector<SubPacket> Drain(TestApplication& app, const std::uint32_t id)
{
    return app.Runtime().DrainPendingSessionSends(id);
}

std::size_t Count(const std::vector<SubPacket>& sends, const MapServerOpcode opcode)
{
    return static_cast<std::size_t>(std::count_if(sends.begin(), sends.end(), [&](const SubPacket& packet)
                                                  {
                                                      return HasOpcode(packet, opcode);
                                                  }));
}

const SubPacket* Find(const std::vector<SubPacket>& sends, const MapServerOpcode opcode)
{
    const auto found = std::find_if(sends.begin(), sends.end(), [&](const SubPacket& packet)
                                    {
                                        return HasOpcode(packet, opcode);
                                    });
    return found == sends.end() ? nullptr : &*found;
}

std::uint32_t ReadU32(const SubPacket& packet, const std::size_t offset)
{
    std::uint32_t value = 0;
    for (std::size_t byte = 0; byte != 4; ++byte)
    {
        value |= static_cast<std::uint32_t>(packet.payload[offset + byte]) << (8 * byte);
    }
    return value;
}

std::uint32_t ReadU16(const SubPacket& packet, const std::size_t offset)
{
    return static_cast<std::uint32_t>(packet.payload[offset]) | (static_cast<std::uint32_t>(packet.payload[offset + 1]) << 8);
}

// The one announcement packet in a drained batch, or nullptr.
const SubPacket* Announcement(const std::vector<SubPacket>& sends)
{
    for (const auto& packet : sends)
    {
        if (HasOpcode(packet, MapServerOpcode::GameMessageWithActor1) || HasOpcode(packet, MapServerOpcode::GameMessageWithoutActor1))
        {
            return &packet;
        }
    }
    return nullptr;
}

std::uint32_t AnnouncementText(const SubPacket& packet)
{
    return ReadU16(packet, HasOpcode(packet, MapServerOpcode::GameMessageWithActor1) ? 8 : 4);
}

// The animation a drained batch plays on one door, or an empty string.
std::string DoorAnimation(const std::vector<SubPacket>& sends, const std::uint32_t door)
{
    for (const auto& packet : sends)
    {
        if (HasOpcode(packet, MapServerOpcode::PlayBGAnimation) && packet.header.sourceId == door)
        {
            std::string name;
            for (const auto byte : packet.payload)
            {
                if (byte == 0)
                {
                    break;
                }
                name.push_back(static_cast<char>(byte));
            }
            return name;
        }
    }
    return {};
}

std::vector<std::string> DoorAnimations(const std::vector<SubPacket>& sends, const std::uint32_t door)
{
    std::vector<std::string> names;
    for (const auto& packet : sends)
    {
        const auto name = DoorAnimation({ packet }, door);
        if (!name.empty())
        {
            names.push_back(name);
        }
    }
    return names;
}

// Just inside the open radius of the first Nosceatothan deck door, and well outside its hold radius.
const CharacterPosition kDoorStep{ 10.0, 11.75, -130.0, 0.0 };
const CharacterPosition kDownDeck{ -20.0, 11.75, -100.0, 0.0 };

void LoadDeckDoors(TestApplication& app)
{
    app.Runtime().SetForcedInstanceActorSpawn(bahamut::test::ProductionActorSpawnDefinitions(kDeckZone));
}

ScriptActorLookup ProductionLookup(TestApplication& app)
{
    QueryScriptActors  query;
    ScriptActorsResult actors = query.GetScriptActors();
    REQUIRE(actors.Succeeded());
    ScriptActorLookupBuildResult built = BuildScriptActorLookup(actors.spawns, app.Runtime().Zones());
    REQUIRE(built.Succeeded());
    return std::move(built.lookup);
}

std::uint32_t SteersmanActor(const Leg& leg)
{
    return bahamut::test::ProductionScriptActorId(kDeckZone, std::string(leg.steersman));
}

void RequireAt(const MapSession& session, const CharacterPosition& position)
{
    REQUIRE(session.character.has_value());
    CHECK(session.character->position.x == position.x);
    CHECK(session.character->position.y == position.y);
    CHECK(session.character->position.z == position.z);
    CHECK(session.character->position.rotation == position.rotation);
}

SubPacket Notice(const std::uint32_t id, const std::uint32_t selector, const std::string_view scene)
{
    std::vector<std::uint8_t> payload(0x28, 0);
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

// The scene call's native return: unknown1 0 and one nil param.
SubPacket SceneReturn(const std::uint32_t id)
{
    auto packet = BuildEventUpdatePacket(id, id, 0, 0, 0, 1, { 0x05, 0x0F });
    REQUIRE(packet);
    return *packet;
}

Passenger Join(TestApplication& app, const std::uint32_t id, const Leg& leg)
{
    const auto actors  = bahamut::test::ProductionActorSpawnDefinitions(leg.origin);
    const auto counter = std::find_if(actors.begin(), actors.end(), [&](const ScriptActorSpawnDefinition& actor)
                                      {
                                          return actor.actorClassId == leg.attendantClass && actor.privateAreaName.empty();
                                      });
    REQUIRE(counter != actors.end());
    bahamut::test::PlayerSpec spec;
    spec.sessionId = id;
    spec.zoneId    = leg.origin;
    spec.position  = counter->position;
    spec.name      = std::string(leg.name);
    app.RegisterPlayer(spec);
    TestPlayer player(app, id);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    player.SeedStreamedActor(counter->actorId);
    return { id, counter->actorId, &leg };
}

// The production talk: open the NPC, then pick the boarding topic (nav 0, row 1).
void Book(TestApplication& app, const Passenger& passenger)
{
    auto&      runtime = app.Runtime();
    const auto start   = BuildEventStartPacket(passenger.id, passenger.attendant, passenger.attendant, 0x410U, 0x510U, 1U, "talkDefault", { 0x0FU });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    const auto choice = BuildEventUpdatePacket(passenger.id, passenger.attendant, 0x411U, 0x511U, 0x611U, 1U, { 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x01U, 0x0FU });
    REQUIRE(choice);
    REQUIRE(ProcessClientPacket(runtime, *choice).Succeeded());
    auto& session = SessionOf(app, passenger.id);
    REQUIRE(session.ferryVoyage.has_value());
    // The registration read the real clock. Pin the sailing to a known cycle start.
    session.ferryVoyage->departureSeconds = kDeparture;
}

void WaitAtPad(TestApplication& app, const Passenger& passenger)
{
    Tick(app, passenger.id, kDeparture - 300);
    {
        const auto& session = SessionOf(app, passenger.id);
        REQUIRE(session.ferryVoyage.has_value());
        REQUIRE(session.ferryVoyage->moveIssued);
        REQUIRE(session.pendingZoneIn.has_value());
        RequireAt(session, passenger.leg->waiting);
        // The move to the pad is an NPC warp.
        CHECK(session.pendingZoneIn->spawnType == 10);
    }
    TestPlayer player(app, passenger.id);
    REQUIRE(player.CompleteZoneIn().succeeded);
    player.SeedStreamedActor(passenger.attendant);
    Tick(app, passenger.id, kDeparture - 299);
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Waiting);
    static_cast<void>(Drain(app, passenger.id));
}

// The client answers the type-5 kick with a pending type-55 block, then starts the type-5 event.
MapRuntimeResult Admit(TestApplication& app, const std::uint32_t id, const std::uint32_t owner)
{
    auto&      runtime = app.Runtime();
    const auto pending = BuildEventStartPacket(id, id, owner, 0, 0, 55, "ferryTravel", { 0x0F });
    REQUIRE(pending);
    const auto admitted = ProcessClientPacket(runtime, *pending);
    REQUIRE(admitted.clientSends.size() == 1);
    CHECK(admitted.clientSends.front().payload[4] == 2);
    CHECK(admitted.clientSends.front().payload[8] == 55);
    const auto start = BuildEventStartPacket(id, id, owner, 0, 0, 5, "ferryTravel", { 0x0F });
    REQUIRE(start);
    auto delegated = ProcessClientPacket(runtime, *start);
    REQUIRE(delegated.Succeeded());
    return delegated;
}

void PlayDepartureScene(TestApplication& app, const Passenger& passenger)
{
    auto&      runtime = app.Runtime();
    const auto id      = passenger.id;
    static_cast<void>(ProcessClientPacket(runtime, Notice(id, 0, passenger.leg->scene)));
    static_cast<void>(ProcessClientPacket(runtime, Notice(id, 2, passenger.leg->scene)));
    static_cast<void>(ProcessClientPacket(runtime, SceneReturn(id)));
}

// A registered passenger through the departure scene, standing on the deck at sea.
void Sail(TestApplication& app, const Passenger& passenger, const bool streamSteersman = true)
{
    Book(app, passenger);
    WaitAtPad(app, passenger);
    Tick(app, passenger.id, kDeparture);
    static_cast<void>(Drain(app, passenger.id));
    static_cast<void>(Admit(app, passenger.id, passenger.attendant));
    PlayDepartureScene(app, passenger);
    REQUIRE(SessionOf(app, passenger.id).zoneId == kDeckZone);
    TestPlayer player(app, passenger.id);
    REQUIRE(player.CompleteZoneIn().succeeded);
    auto& streamed = SessionOf(app, passenger.id).streamedActorIds;
    if (streamSteersman)
    {
        player.SeedStreamedActor(SteersmanActor(*passenger.leg));
    }
    else
    {
        std::erase(streamed, SteersmanActor(*passenger.leg));
    }
    static_cast<void>(Drain(app, passenger.id));
}

} // namespace

namespace bahamut::map
{

struct MapRuntimeFerryTestAccess
{
    static MapLuaAirshipResult Command(MapRuntime& runtime, MapSession& session, const std::string& operation, const std::uint32_t actorClassId)
    {
        MapRuntimeResult result;
        const auto       handler = runtime.Movement().MakeAirshipHandlerForSession(result, session, session.currentEventOwner);
        return handler({ session.sessionId, "ferry:" + operation, actorClassId, 0 });
    }

    static bool EventStartHandled(MapRuntime& runtime, MapSession& session)
    {
        MapRuntimeResult result;
        return runtime.Movement().HandleFerryEventStart(result, session);
    }
};

} // namespace bahamut::map

namespace
{

} // namespace

TEST_CASE("Ferry registration takes the coming departure up to the cutoff", "[map][ferry]")
{
    // Cycle second 585 is 15 s before the next departure: still boardable.
    CHECK(NextFerryDeparture(kSchedule, kDeparture + 585) == kDeparture + 600);
    // Second 586 is inside the cutoff, so the following departure is taken.
    CHECK(NextFerryDeparture(kSchedule, kDeparture + 586) == kDeparture + 1200);
    CHECK(NextFerryDeparture(kSchedule, kDeparture + 1) == kDeparture + 600);

    CHECK(CurrentFerryArrival(kSchedule, kDeparture + 100) == kArrival);
    CHECK_FALSE(CurrentFerryArrival(kSchedule, kArrival).has_value());
    CHECK_FALSE(CurrentFerryArrival(kSchedule, kDeparture + 545).has_value());
}

TEST_CASE("Ferry projects the authored catalog", "[map][lua][ferry]")
{
    ActiveMapSettingsScope settings;
    bahamut::lua::LuaHost  host{ std::filesystem::current_path() / "scripts" };
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua{ host };
    const auto        catalog = lua.GetFerryCatalog();
    REQUIRE(catalog != nullptr);
    REQUIRE(catalog->Valid());
    CHECK(catalog->Schedule().cycleSeconds == 600);
    CHECK(catalog->Schedule().voyageSeconds == 540);
    CHECK(catalog->Schedule().boardingCutoffSeconds == 15);
    CHECK(catalog->Schedule().departureSceneTimeoutSeconds == 180);
    CHECK(catalog->Schedule().arrivalFadeTimeoutSeconds == 15);
    CHECK(catalog->Text().castingOff == 2);
    CHECK(catalog->Text().arrivingLimsa == 3);
    CHECK(catalog->Text().arrivingVesperBay == 4);
    CHECK(catalog->SteersmanActorClassId() == kSteersmanClass);
    CHECK(catalog->DeckZoneId() == kDeckZone);
    REQUIRE(catalog->Routes().size() == 2);
    const auto doors = lua.GetApproachDoorCatalog();
    REQUIRE(doors != nullptr);
    CHECK(doors->scanIntervalMillis == 250);
    CHECK(doors->settleMillis == 1000);
    for (const std::string_view id : { "Ferry_Door1_Nosceatothan", "Ferry_Door2_Thantonoscea" })
    {
        const auto door = std::find_if(doors->doors.begin(), doors->doors.end(), [id](const ApproachDoorEntry& entry)
                                       {
                                           return entry.uniqueId == id;
                                       });
        REQUIRE(door != doors->doors.end());
        CHECK(door->rule.openRadius == 7);
        CHECK(door->rule.holdRadius == 10);
        CHECK(door->rule.verticalTolerance == 8);
        CHECK(door->rule.closeDelayMillis == 2500);
    }

    for (const Leg* leg : { &kGert, &kSylviel })
    {
        const auto* route = catalog->Route(leg->attendantClass);
        REQUIRE(route != nullptr);
        CHECK(route->originZoneId == leg->origin);
        CHECK(route->destinationZoneId == leg->destination);
        CHECK(route->departureScene == leg->scene);
        CHECK(route->arrivalTextId == leg->arrivalText);
        CHECK(route->waiting.x == leg->waiting.x);
        CHECK(route->waiting.z == leg->waiting.z);
        CHECK(route->deck.x == leg->deck.x);
        CHECK(route->deck.z == leg->deck.z);
        CHECK(route->landing.x == leg->landing.x);
        CHECK(route->landing.z == leg->landing.z);
        // The ship whose deck lies on this side of the centre line owns the route.
        CHECK(catalog->RouteForDeckSide(leg->deck.z) == route);
    }
}

TEST_CASE("Ferry wakes same-class coast placements in their own role windows", "[map][lua][ferry]")
{
    ActiveMapSettingsScope settings;
    bahamut::lua::LuaHost  host{ std::filesystem::current_path() / "scripts" };
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua{ host };
    const auto        catalog = lua.GetFerryCatalog();
    REQUIRE(catalog);
    CHECK(catalog->VisualRole("Ferry_Departure_Limsa") == FerryVisualRole::DepartureCoast);
    CHECK(catalog->VisualRole("Ferry_Route_Nosceatothan") == FerryVisualRole::DepartureCoast);
    CHECK(catalog->VisualRole("Ferry_Arrival_Vesper_Bay") == FerryVisualRole::ArrivalCoast);
    CHECK(catalog->VisualRole("Ferry_Route_Thantonoscea") == FerryVisualRole::ArrivalCoast);
    CHECK(catalog->VisualRole("Limsa_Shipport") == FerryVisualRole::DockPort);
    CHECK(catalog->VisualRole("Thanalan_Ferry_Shipport") == FerryVisualRole::DockPort);
    CHECK_FALSE(catalog->IsVisualPlacement("OtherRouteLand"));

    // Use the direction-specific classes: both shores share a class on a deck,
    // yet the registered placement names have different animation boundaries.
    struct Coast
    {
        std::uint32_t    spawnId;
        std::string_view name;
        std::uint32_t    actorClass;
    };

    const std::array<Coast, 5> deckCoasts{
        Coast{ 729, "Ferry_Route_Thantonoscea", 5900014 },
        Coast{ 730, "Ferry_Route_Nosceatothan", 5900014 },
        Coast{ 3487, "Ferry_Departure_Limsa", 5900013 },
        Coast{ 3488, "Ferry_Arrival_Vesper_Bay", 5900013 },
        Coast{ 9999, "OtherRouteLand", 5900013 },
    };
    ZoneRegistry zones;
    REQUIRE(zones.AddZone(MakeZone(kDeckZone, "sea1Cruise01")) == ZoneRegistryError::None);
    REQUIRE(zones.AddZone(MakeZone(kLimsaZone, "sea0Town01a")) == ZoneRegistryError::None);
    std::vector<ScriptActorSpawn> spawns;
    for (const auto& [spawnId, name, actorClass] : deckCoasts)
    {
        ScriptActorSpawn spawn;
        spawn.spawnId      = spawnId;
        spawn.uniqueId     = name;
        spawn.actorClassId = actorClass;
        spawn.zoneId       = kDeckZone;
        spawns.push_back(std::move(spawn));
    }
    ScriptActorSpawn dock;
    dock.spawnId      = 500;
    dock.actorClassId = 5900011;
    dock.uniqueId     = "Limsa_Shipport";
    dock.zoneId       = kLimsaZone;
    spawns.push_back(std::move(dock));
    auto actors = BuildScriptActorLookup(spawns, zones);
    REQUIRE(actors.Succeeded());

    // Tick the real movement runtime at controlled timestamps and observe
    // exactly which actor IDs it hands to the spawn-hook Lua boundary. This
    // avoids relying on getServerTime()'s real wall-clock in a unit test.
    class RecordingRuntime final : public IMapLuaRuntime
    {
    public:
        explicit RecordingRuntime(std::shared_ptr<const FerryCatalog> catalog)
        : catalog_(std::move(catalog))
        {
        }

        [[nodiscard]] std::shared_ptr<const FerryCatalog> GetFerryCatalog() const override
        {
            return catalog_;
        }

        MapLuaRuntimeStatus CallPlayerHook(MapLuaHookKind, MapSession&, std::uint32_t, std::string_view) override
        {
            MapLuaRuntimeStatus status;
            status.executed = false;
            return status;
        }

        MapLuaRuntimeStatus CallActorSpawnHooks(MapSession&, std::uint32_t, std::string_view, std::span<const std::uint32_t> actorIds) override
        {
            replayed.assign(actorIds.begin(), actorIds.end());
            MapLuaRuntimeStatus status;
            status.executed = false;
            return status;
        }

        std::vector<std::uint32_t> replayed;

    private:
        std::shared_ptr<const FerryCatalog> catalog_;
    } recording(catalog);

    bahamut::test::PlayerSpec spec;
    spec.sessionId = 0x201;
    spec.zoneId    = kDeckZone;
    spec.position  = kGert.deck;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        bahamut::test::MakeTestCharacter(spec));
    SeededMapRuntime runtime(zones, recording);
    runtime.SetRetainerRuntime(actors.lookup);
    REQUIRE(runtime.ProcessSessionBegin({ spec.sessionId, true, 0, 1 }).Succeeded());
    auto* session = runtime.Sessions().GetSession(spec.sessionId);
    REQUIRE(session);
    REQUIRE(session->character);
    REQUIRE(session->zoneId == kDeckZone);
    session->zoneInComplete = true;
    session->pendingZoneIn.reset();
    session->isLinkDead = false;
    // No crossing is being tested here; isolate the visual tick.
    session->ferrySeenZoneIn = session->zoneInArrivalCount;
    const auto actorId       = [&](const std::string_view name)
    {
        const auto* actor = actors.lookup.FindByUniqueId(name);
        REQUIRE(actor);
        return actor->actorId;
    };
    // Include the unrelated actor and a wrong-zone dock deliberately.
    session->streamedActorIds.clear();
    for (const auto& entry : actors.lookup.Entries())
    {
        session->streamedActorIds.push_back(entry.actorId);
    }
    const auto check = [&](std::int64_t second, std::vector<std::uint32_t> expected)
    {
        recording.replayed.clear();
        runtime.Movement().TickFerryVoyage(spec.sessionId, (kDeparture + second) * 1000);
        std::sort(recording.replayed.begin(), recording.replayed.end());
        std::sort(expected.begin(), expected.end());
        CHECK(recording.replayed == expected);
    };
    check(239, {});
    check(240, { actorId("Ferry_Route_Nosceatothan"), actorId("Ferry_Departure_Limsa") });
    check(241, {});
    check(300, {});
    check(360, { actorId("Ferry_Route_Thantonoscea"), actorId("Ferry_Arrival_Vesper_Bay") });
    check(361, {});
    // Unstreamed coasts must not be replayed at the next cycle.
    std::erase(session->streamedActorIds, actorId("Ferry_Arrival_Vesper_Bay"));
    check(600, { actorId("Ferry_Route_Nosceatothan"), actorId("Ferry_Departure_Limsa"), actorId("Ferry_Route_Thantonoscea") });
    // The exact dock name still replays on the port's own half-cycle.
    session->zoneId = kLimsaZone;
    check(900, { actorId("Limsa_Shipport") });
}

TEST_CASE("Ferry registration warps to the pad and waits without a kick", "[map][ferry]")
{
    const Leg* leg = GENERATE(&kGert, &kSylviel);
    INFO(leg->name);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, *leg);
    Book(app, passenger);

    auto& session = SessionOf(app, passenger.id);
    REQUIRE(session.ferryVoyage.has_value());
    CHECK(session.ferryVoyage->registered);
    CHECK(session.ferryVoyage->phase == FerryPhase::Moving);
    CHECK(session.ferryVoyage->routeClassId == leg->attendantClass);
    // The command only registers. The event is over and nothing has moved yet.
    CHECK(session.currentEventOwner == 0);
    CHECK_FALSE(session.pendingZoneIn.has_value());
    CHECK(session.zoneId == leg->origin);

    WaitAtPad(app, passenger);
    CHECK(session.zoneId == leg->origin);

    // Before the departure nothing is sent.
    Tick(app, passenger.id, kDeparture - 1);
    const auto early = Drain(app, passenger.id);
    CHECK(Count(early, MapServerOpcode::KickEvent) == 0);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Waiting);
}

TEST_CASE("Ferry departure kicks, admits one scene and boards the deck", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);

    // At the departure: the DftSrt bind, then the type-5 kick.
    Tick(app, passenger.id, kDeparture);
    const auto sends = Drain(app, passenger.id);
    // The dock ship may also send an animation packet, so the invitation is read by opcode.
    REQUIRE(Count(sends, MapServerOpcode::SetNoticeEventCondition) == 0);
    REQUIRE(Count(sends, MapServerOpcode::ActorInstantiate) == 1);
    REQUIRE(Count(sends, MapServerOpcode::KickEvent) == 1);
    const auto* bind = Find(sends, MapServerOpcode::ActorInstantiate);
    const auto* kick = Find(sends, MapServerOpcode::KickEvent);
    const auto  text = [](const SubPacket& packet, const std::size_t offset)
    {
        return std::string(reinterpret_cast<const char*>(packet.payload.data() + offset));
    };
    CHECK(text(*bind, 0x04) == "DftSrt");
    CHECK(kick->payload[8] == 5);
    CHECK(text(*kick, 0x10) == "ferryTravel");
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Departing);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->arrivalSeconds == kArrival);

    // The invitation is sent once.
    Tick(app, passenger.id, kDeparture + 1);
    CHECK(Drain(app, passenger.id).empty());

    const auto delegated = Admit(app, passenger.id, passenger.attendant);
    {
        const auto& session = SessionOf(app, passenger.id);
        REQUIRE(session.ferryVoyage->scene.has_value());
        CHECK(session.ferryVoyage->scene->phase == TransportSceneReceipt::Phase::Playing);
    }
    REQUIRE(delegated.clientSends.size() == 1);
    const auto arguments = DecodeLuaParams(std::span<const std::uint8_t>(delegated.clientSends.front().payload).subspan(0x49));
    REQUIRE(arguments.Succeeded());
    // The actor, the director, the function and exactly one scene.
    REQUIRE(arguments.arguments.size() == 4);
    CHECK(arguments.arguments[0].actorId == passenger.id);
    CHECK(arguments.arguments[1].actorId != 0);
    CHECK(arguments.arguments[2].stringValue == "eventDeparture");
    CHECK(arguments.arguments[3].stringValue == "vsl0l010");

    auto& runtime = app.Runtime();
    // The scene call's return before both notices does not board.
    static_cast<void>(ProcessClientPacket(runtime, SceneReturn(passenger.id)));
    CHECK(SessionOf(app, passenger.id).zoneId == kLimsaZone);
    // A result without its play notice does not count. A play notice for another scene is ignored.
    static_cast<void>(ProcessClientPacket(runtime, Notice(passenger.id, 2, "vsl0l010")));
    CHECK(SessionOf(app, passenger.id).ferryVoyage->scene->sceneIndex == 0);
    static_cast<void>(ProcessClientPacket(runtime, Notice(passenger.id, 0, "otherScene")));
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage->scene->playSeen);
    // Selector 0 then 2 pairs into one finished scene.
    static_cast<void>(ProcessClientPacket(runtime, Notice(passenger.id, 0, "vsl0l010")));
    CHECK(SessionOf(app, passenger.id).ferryVoyage->scene->playSeen);
    static_cast<void>(ProcessClientPacket(runtime, Notice(passenger.id, 2, "vsl0l010")));
    CHECK(SessionOf(app, passenger.id).ferryVoyage->scene->sceneIndex == 1);
    CHECK(SessionOf(app, passenger.id).zoneId == kLimsaZone);

    // The void return of the scene call carries the passenger to the deck.
    static_cast<void>(ProcessClientPacket(runtime, SceneReturn(passenger.id)));
    const auto& session = SessionOf(app, passenger.id);
    CHECK(session.zoneId == kDeckZone);
    RequireAt(session, kGert.deck);
    REQUIRE(session.ferryVoyage.has_value());
    CHECK(session.ferryVoyage->phase == FerryPhase::AtSea);
    CHECK_FALSE(session.ferryVoyage->scene.has_value());
    CHECK(session.currentEventOwner == 0);
}

TEST_CASE("Ferry announces at sea and lands on the destination pad", "[map][ferry]")
{
    const Leg* leg = GENERATE(&kGert, &kSylviel);
    INFO(leg->name);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, *leg);
    Sail(app, passenger);
    const auto steersman = SteersmanActor(*leg);
    REQUIRE(steersman != 0);

    // Text 2 once, spoken by the steersman of this ship.
    Tick(app, passenger.id, kDeparture + 1);
    auto        sends   = Drain(app, passenger.id);
    const auto* casting = Announcement(sends);
    REQUIRE(casting != nullptr);
    CHECK(HasOpcode(*casting, MapServerOpcode::GameMessageWithActor1));
    CHECK(ReadU32(*casting, 0) == steersman);
    CHECK(AnnouncementText(*casting) == 2);
    Tick(app, passenger.id, kDeparture + 2);
    CHECK(Announcement(Drain(app, passenger.id)) == nullptr);

    // The arrival text goes out thirty seconds ahead.
    Tick(app, passenger.id, kArrival - 31);
    CHECK(Announcement(Drain(app, passenger.id)) == nullptr);
    Tick(app, passenger.id, kArrival - 30);
    sends               = Drain(app, passenger.id);
    const auto* arrival = Announcement(sends);
    REQUIRE(arrival != nullptr);
    CHECK(AnnouncementText(*arrival) == leg->arrivalText);
    Tick(app, passenger.id, kArrival - 29);
    CHECK(Announcement(Drain(app, passenger.id)) == nullptr);

    // At the arrival the steersman invites the fade. One scene call and its void return land.
    Tick(app, passenger.id, kArrival);
    sends = Drain(app, passenger.id);
    CHECK(Count(sends, MapServerOpcode::KickEvent) == 1);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Arriving);
    const auto delegated = Admit(app, passenger.id, steersman);
    REQUIRE(delegated.clientSends.size() == 1);
    const auto arguments = DecodeLuaParams(std::span<const std::uint8_t>(delegated.clientSends.front().payload).subspan(0x49));
    REQUIRE(arguments.Succeeded());
    REQUIRE(arguments.arguments.size() == 3);
    CHECK(arguments.arguments[2].stringValue == "processAfterWarpFadeOutGeneral");
    CHECK(SessionOf(app, passenger.id).zoneId == kDeckZone);

    static_cast<void>(ProcessClientPacket(app.Runtime(), SceneReturn(passenger.id)));
    const auto& session = SessionOf(app, passenger.id);
    CHECK(session.zoneId == leg->destination);
    RequireAt(session, leg->landing);
    CHECK_FALSE(session.ferryVoyage.has_value());
    CHECK(session.currentEventOwner == 0);
}

TEST_CASE("Ferry holds announcements until the steersman is streamed and lands after the fade timeout", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Sail(app, passenger, false);
    const auto steersman = SteersmanActor(kGert);

    // With no steersman streamed nothing is sent and nothing counts as delivered.
    Tick(app, passenger.id, kDeparture + 1);
    Tick(app, passenger.id, kDeparture + 2);
    CHECK(Announcement(Drain(app, passenger.id)) == nullptr);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage->castingOffSent);

    // Once he is streamed the line goes out, spoken by him.
    TestPlayer player(app, passenger.id);
    player.SeedStreamedActor(steersman);
    Tick(app, passenger.id, kDeparture + 3);
    const auto  sends   = Drain(app, passenger.id);
    const auto* casting = Announcement(sends);
    REQUIRE(casting != nullptr);
    CHECK(HasOpcode(*casting, MapServerOpcode::GameMessageWithActor1));
    CHECK(ReadU32(*casting, 0) == steersman);
    CHECK(AnnouncementText(*casting) == 2);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->castingOffSent);

    // At the arrival he is gone again: no invitation, and the landing follows the fade timeout.
    std::erase(SessionOf(app, passenger.id).streamedActorIds, steersman);
    Tick(app, passenger.id, kArrival);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 0);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Arriving);
    Tick(app, passenger.id, kArrival + 14);
    CHECK(SessionOf(app, passenger.id).zoneId == kDeckZone);
    Tick(app, passenger.id, kArrival + 15);
    const auto& session = SessionOf(app, passenger.id);
    CHECK(session.zoneId == kWesternThanalanZone);
    RequireAt(session, kGert.landing);
    CHECK_FALSE(session.ferryVoyage.has_value());
}

TEST_CASE("Ferry leaves an unrelated event alone and lands when it ends", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    TestPlayer player(app, passenger.id);
    player.SeedCurrentEvent(passenger.attendant, "talkDefault", 1);

    for (const std::int64_t second : { kArrival, kArrival + 20, kArrival + 60 })
    {
        Tick(app, passenger.id, second);
        const auto sends = Drain(app, passenger.id);
        CHECK(Count(sends, MapServerOpcode::KickEvent) == 0);
        CHECK(Count(sends, MapServerOpcode::EndEvent) == 0);
        const auto& session = SessionOf(app, passenger.id);
        CHECK(session.zoneId == kDeckZone);
        CHECK(session.currentEventOwner == passenger.attendant);
        CHECK(session.ferryVoyage.has_value());
    }

    SessionOf(app, passenger.id).currentEventOwner = 0;
    SessionOf(app, passenger.id).currentEventName.clear();
    Tick(app, passenger.id, kArrival + 61);
    const auto& session = SessionOf(app, passenger.id);
    CHECK(session.zoneId == kWesternThanalanZone);
    CHECK_FALSE(session.ferryVoyage.has_value());
}

TEST_CASE("Ferry closes the departure scene of a passenger who drops off", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    Tick(app, passenger.id, kDeparture);
    static_cast<void>(Drain(app, passenger.id));
    static_cast<void>(Admit(app, passenger.id, passenger.attendant));
    REQUIRE(SessionOf(app, passenger.id).currentEventOwner == passenger.attendant);

    SessionOf(app, passenger.id).isLinkDead = true;
    Tick(app, passenger.id, kDeparture + 5);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    CHECK(SessionOf(app, passenger.id).currentEventOwner == 0);
}

TEST_CASE("Ferry deck exit sends a passenger back to the origin pad", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    auto&           runtime   = app.Runtime();
    // Off the deck there is nothing to leave.
    CHECK(MapRuntimeFerryTestAccess::Command(runtime, SessionOf(app, passenger.id), "leave", 0).status == "refused");

    Sail(app, passenger);
    auto& session = SessionOf(app, passenger.id);
    CHECK(MapRuntimeFerryTestAccess::Command(runtime, session, "leave", 0).status == "left");
    Tick(app, passenger.id, kDeparture + 10);
    REQUIRE(session.pendingZoneIn.has_value());
    RequireAt(session, kGert.waiting);
    // The deck exit lands with the landing type, not the NPC warp of the move to the pad.
    CHECK(session.pendingZoneIn->spawnType == 15);
    TestPlayer player(app, passenger.id);
    REQUIRE(player.CompleteZoneIn().succeeded);
    Tick(app, passenger.id, kDeparture + 11);
    CHECK(session.zoneId == kLimsaZone);
    CHECK_FALSE(session.ferryVoyage.has_value());
}

TEST_CASE("Ferry deck exit works in the arrival window and without a voyage", "[map][ferry]")
{
    // 0: the arrival fade is not invited. 1: it is playing. 2: the voyage was cleared at sea.
    // 3: it is invited.
    const int how = GENERATE(0, 1, 2, 3);
    INFO(how);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    auto&           runtime   = app.Runtime();
    // Without the steersman streamed no fade is invited.
    Sail(app, passenger, how == 1 || how == 3);
    auto& session = SessionOf(app, passenger.id);
    if (how == 1)
    {
        // Once the fade plays the landing is past recall: the door refuses.
        Tick(app, passenger.id, kArrival);
        static_cast<void>(Drain(app, passenger.id));
        static_cast<void>(Admit(app, passenger.id, SteersmanActor(kGert)));
        REQUIRE(session.ferryVoyage->scene->phase == TransportSceneReceipt::Phase::Playing);
        CHECK(MapRuntimeFerryTestAccess::Command(runtime, session, "leave", 0).status == "refused");
        CHECK(session.ferryVoyage->phase == FerryPhase::Arriving);
        return;
    }
    if (how == 2)
    {
        // The first tick sees the deck zone-in, so the cleared voyage is not rebuilt afterwards.
        Tick(app, passenger.id, kDeparture + 1);
        static_cast<void>(Drain(app, passenger.id));
        session.ferryVoyage.reset();
        Tick(app, passenger.id, kDeparture + 5);
        REQUIRE_FALSE(session.ferryVoyage.has_value());
    }
    else
    {
        Tick(app, passenger.id, kArrival);
        static_cast<void>(Drain(app, passenger.id));
        REQUIRE(session.ferryVoyage->phase == FerryPhase::Arriving);
        REQUIRE(session.ferryVoyage->scene.has_value() == (how == 3));
    }

    // The passenger confirms the exit door of the Limsa ship while its event is open.
    const auto door = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door2_Nosceatothan");
    REQUIRE(door != 0);
    TestPlayer player(app, passenger.id);
    player.SeedCurrentEvent(door, "talkDefault", 1);
    CHECK(MapRuntimeFerryTestAccess::Command(runtime, session, "leave", 0).status == "left");
    REQUIRE(session.ferryVoyage.has_value());
    CHECK_FALSE(session.ferryVoyage->scene.has_value());
    CHECK(session.currentEventOwner == door);
    // A pending fade invitation is withdrawn without ending the door's event.
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::EndEvent) == (how == 3 ? 1U : 0U));

    session.currentEventOwner = 0;
    session.currentEventName.clear();
    const std::int64_t after = how == 2 ? kDeparture + 10 : kArrival + 20;
    Tick(app, passenger.id, after);
    REQUIRE(session.pendingZoneIn.has_value());
    CHECK(session.pendingZoneIn->zoneId == kLimsaZone);
    CHECK(session.pendingZoneIn->spawnType == 15);
    RequireAt(session, kGert.waiting);
    REQUIRE(player.CompleteZoneIn().succeeded);
    Tick(app, passenger.id, after + 1);
    CHECK(session.zoneId == kLimsaZone);
    CHECK_FALSE(session.ferryVoyage.has_value());
}

TEST_CASE("Ferry deck doors open for a near passenger and close after the delay", "[map][ferry]")
{
    TestApplication app;
    LoadDeckDoors(app);
    const auto passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    auto&      session  = SessionOf(app, passenger.id);
    auto&      movement = app.Runtime().Movement();
    const auto door     = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door1_Nosceatothan");
    TestPlayer(app, passenger.id).SeedStreamedActor(door);
    const auto told = [&](const std::int64_t at)
    {
        movement.TickApproachDoors(at);
        return DoorAnimations(Drain(app, passenger.id), door);
    };

    // The arrival spot is inside the hold radius and outside the open radius.
    CHECK(told(1000).empty());
    CHECK(told(3000).empty());
    // A passenger who has had the door a while hears of it on the first scan inside the radius.
    session.character->position = kDoorStep;
    CHECK(told(3100).empty());
    CHECK(told(3250) == std::vector<std::string>{ "open" });
    CHECK(told(3500).empty());

    // Inside the hold radius the door stays open however long the passenger stays.
    session.character->position = kGert.deck;
    CHECK(told(4000).empty());
    CHECK(told(9000).empty());

    // Beyond it the door closes once the delay has run.
    session.character->position = kDownDeck;
    CHECK(told(10000).empty());
    CHECK(told(12250).empty());
    CHECK(told(12500) == std::vector<std::string>{ "clos" });
    CHECK(told(12750).empty());
}

TEST_CASE("A ferry deck door is not opened in the first second a client has it", "[map][ferry]")
{
    TestApplication app;
    LoadDeckDoors(app);
    const auto passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    auto&      session  = SessionOf(app, passenger.id);
    auto&      movement = app.Runtime().Movement();
    const auto door     = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door1_Nosceatothan");
    TestPlayer(app, passenger.id).SeedStreamedActor(door);
    const auto told = [&](const std::int64_t at)
    {
        movement.TickApproachDoors(at);
        return DoorAnimations(Drain(app, passenger.id), door);
    };

    session.character->position = kDoorStep;
    CHECK(told(1000).empty());
    CHECK(told(1750).empty());
    CHECK(told(2000) == std::vector<std::string>{ "open" });
    CHECK(told(2250).empty());

    // A fresh spawn between two scans is a closed door again, and waits its second too.
    const auto step = [&](const CharacterPosition& to)
    {
        const auto packet = BuildPositionUpdatePacket(
            passenger.id, static_cast<float>(to.x), static_cast<float>(to.y), static_cast<float>(to.z), 0.0F, 0);
        REQUIRE(packet);
        REQUIRE(ProcessClientPacket(app.Runtime(), *packet).Succeeded());
    };
    step({ 90.0, 11.75, -130.0, 0.0 });
    REQUIRE(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), door) == session.streamedActorIds.end());
    step(kDoorStep);
    REQUIRE(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), door) != session.streamedActorIds.end());
    static_cast<void>(Drain(app, passenger.id));
    CHECK(told(2500).empty());
    CHECK(told(3500) == std::vector<std::string>{ "open" });

    // A backward clock step starts the second again and does not mute the door.
    std::erase(session.streamedActorIds, door);
    CHECK(told(3750).empty());
    TestPlayer(app, passenger.id).SeedStreamedActor(door);
    CHECK(told(9000).empty());
    CHECK(told(5000).empty());
    CHECK(told(6000) == std::vector<std::string>{ "open" });
}

TEST_CASE("Ferry deck doors open for every viewer and again for one that respawns them", "[map][ferry]")
{
    TestApplication app;
    LoadDeckDoors(app);
    const auto closeBy = Join(app, 0x201, kGert);
    const auto distant = Join(app, 0x202, kSylviel);
    Sail(app, closeBy);
    Sail(app, distant);
    auto&      movement = app.Runtime().Movement();
    const auto door     = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door1_Nosceatothan");
    TestPlayer(app, closeBy.id).SeedStreamedActor(door);
    TestPlayer(app, distant.id).SeedStreamedActor(door);

    // A door opens for everyone who has it, outside its radius too.
    SessionOf(app, closeBy.id).character->position = kDoorStep;
    SessionOf(app, distant.id).character->position = kDownDeck;
    movement.TickApproachDoors(1000);
    movement.TickApproachDoors(2000);
    CHECK(DoorAnimation(Drain(app, closeBy.id), door) == "open");
    CHECK(DoorAnimation(Drain(app, distant.id), door) == "open");

    // A client that lost the actor sees it closed, so the open state is sent again once it returns.
    std::erase(SessionOf(app, distant.id).streamedActorIds, door);
    movement.TickApproachDoors(2500);
    CHECK(DoorAnimation(Drain(app, distant.id), door).empty());
    TestPlayer(app, distant.id).SeedStreamedActor(door);
    movement.TickApproachDoors(3000);
    CHECK(DoorAnimation(Drain(app, distant.id), door).empty());
    movement.TickApproachDoors(4000);
    CHECK(DoorAnimation(Drain(app, distant.id), door) == "open");
    CHECK(DoorAnimation(Drain(app, closeBy.id), door).empty());

    // A client about to drop the door is left alone.
    std::erase(SessionOf(app, distant.id).streamedActorIds, door);
    movement.TickApproachDoors(4250);
    TestPlayer(app, distant.id).SeedStreamedActor(door);
    SessionOf(app, distant.id).character->position = CharacterPosition{ 80.0, 11.75, -130.0, 0.0 };
    movement.TickApproachDoors(4500);
    movement.TickApproachDoors(6000);
    CHECK(DoorAnimation(Drain(app, distant.id), door).empty());
}

TEST_CASE("A link-dead viewer of a ferry deck door is told it closed on return", "[map][ferry]")
{
    TestApplication app;
    LoadDeckDoors(app);
    const auto passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    auto&      session  = SessionOf(app, passenger.id);
    auto&      movement = app.Runtime().Movement();
    const auto door     = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door1_Nosceatothan");
    TestPlayer(app, passenger.id).SeedStreamedActor(door);

    session.character->position = kDoorStep;
    movement.TickApproachDoors(1000);
    movement.TickApproachDoors(2000);
    CHECK(DoorAnimation(Drain(app, passenger.id), door) == "open");

    // With nobody left to open it, the door still counts down and shuts.
    session.isLinkDead = true;
    movement.TickApproachDoors(2250);
    movement.TickApproachDoors(4750);
    CHECK(DoorAnimation(Drain(app, passenger.id), door).empty());

    session.isLinkDead          = false;
    session.character->position = kDownDeck;
    movement.TickApproachDoors(5000);
    CHECK(DoorAnimation(Drain(app, passenger.id), door) == "clos");
}

TEST_CASE("Ferry deck doors ignore another floor, private areas and unfinished zone-ins", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    auto&      session  = SessionOf(app, passenger.id);
    auto&      movement = app.Runtime().Movement();
    const auto door     = bahamut::test::ProductionScriptActorId(kDeckZone, "Ferry_Door1_Nosceatothan");
    TestPlayer(app, passenger.id).SeedStreamedActor(door);
    const auto told = [&](const std::int64_t at)
    {
        movement.TickApproachDoors(at);
        return DoorAnimations(Drain(app, passenger.id), door);
    };

    session.character->position = kDoorStep;
    // Nothing is resolved until the zone's spawns are loaded, and loading them later is enough.
    CHECK(told(500).empty());
    LoadDeckDoors(app);

    session.character->position.y += 9.0;
    CHECK(told(1000).empty());
    CHECK(told(2000).empty());

    session.character->position           = kDoorStep;
    session.character->currentPrivateArea = "ContentArea";
    CHECK(told(3000).empty());
    CHECK(told(4000).empty());
    session.character->currentPrivateArea.reset();

    session.zoneInComplete = false;
    CHECK(told(5000).empty());
    CHECK(told(6000).empty());
    session.zoneInComplete = true;

    // The client has had the door all along, so it is told on its first eligible scan.
    CHECK(told(7000) == std::vector<std::string>{ "open" });
    CHECK(told(8000).empty());
}

TEST_CASE("The approach door table is refused whole", "[map][ferry]")
{
    TestApplication app;
    const auto      actors = bahamut::test::ProductionActorSpawnDefinitions(kDeckZone);
    const auto      lookup = ProductionLookup(app);

    const ApproachDoorRule rule{ 7, 10, 8, 2500 };
    const auto             table = [&](std::vector<ApproachDoorEntry> doors)
    {
        return ApproachDoorCatalog{ 250, 1000, std::move(doors) };
    };
    const ApproachDoorEntry good{ "Ferry_Door1_Nosceatothan", rule, std::nullopt };

    CHECK(ResolveApproachDoors(table({ good }), lookup, actors).doors.size() == 1);
    CHECK_FALSE(table({ good, good }).Valid());
    CHECK_FALSE(table({ { good.uniqueId, { 7, 6, 8, 2500 }, std::nullopt } }).Valid());
    CHECK_FALSE(table({ { good.uniqueId, { 0, 10, 8, 2500 }, std::nullopt } }).Valid());
    CHECK_FALSE(table({ { good.uniqueId, { 7, 10, 0, 2500 }, std::nullopt } }).Valid());
    CHECK_FALSE(table({ { good.uniqueId, { 7, 10, 8, 0 }, std::nullopt } }).Valid());
    CHECK_FALSE(ApproachDoorCatalog{ 0, 1000, { good } }.Valid());
    CHECK_FALSE(ApproachDoorCatalog{ 250, 0, { good } }.Valid());

    const auto privateRow = std::find_if(lookup.Entries().begin(), lookup.Entries().end(), [](const ScriptActorLookupEntry& entry)
                                         {
                                             return !entry.spawn.privateAreaName.empty() && !entry.spawn.uniqueId.empty();
                                         });
    REQUIRE(privateRow != lookup.Entries().end());
    for (const std::string& bad : { std::string("No_Such_Door"), std::string("Ferry_Man_Noceatothan"), privateRow->spawn.uniqueId })
    {
        const auto resolved = ResolveApproachDoors(table({ good, { bad, rule, std::nullopt } }), lookup, actors);
        CHECK(resolved.doors.empty());
        CHECK(resolved.rejection == bad);
    }

    // A door of a zone with no spawns here is left out and the rest still work.
    const auto partial = ResolveApproachDoors(table({ good, { "Muntuy_Cellars_Door_3161", rule, std::nullopt } }), lookup, actors);
    CHECK(partial.rejection.empty());
    CHECK(partial.doors.size() == 1);
    CHECK(partial.skippedZones == std::vector<std::uint32_t>{ 157 });
}

TEST_CASE("Ferry retries a busy passenger until the event ends", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    TestPlayer player(app, passenger.id);
    player.SeedCurrentEvent(passenger.attendant, "talkDefault", 1);

    // An open event blocks the invitation. The voyage keeps waiting.
    Tick(app, passenger.id, kDeparture);
    Tick(app, passenger.id, kDeparture + 30);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 0);
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    CHECK(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Waiting);

    // Once the event ends the next tick invites.
    SessionOf(app, passenger.id).currentEventOwner = 0;
    SessionOf(app, passenger.id).currentEventName.clear();
    Tick(app, passenger.id, kDeparture + 31);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 1);
    CHECK(SessionOf(app, passenger.id).ferryVoyage->phase == FerryPhase::Departing);
}

TEST_CASE("Ferry drops the sailing of a passenger busy through the crossing", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kSylviel);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    TestPlayer player(app, passenger.id);
    player.SeedCurrentEvent(passenger.attendant, "talkDefault", 1);
    Tick(app, passenger.id, kDeparture + 539);
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    Tick(app, passenger.id, kDeparture + 540);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
}

TEST_CASE("Ferry cancels a departure scene that stalls", "[map][ferry]")
{
    const bool playing = GENERATE(false, true);
    INFO(playing);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    Tick(app, passenger.id, kDeparture);
    static_cast<void>(Drain(app, passenger.id));
    auto& runtime = app.Runtime();

    if (!playing)
    {
        // The client never answers the invitation: 180 s after it, the pending block is removed.
        Tick(app, passenger.id, kDeparture, 179'999);
        REQUIRE(SessionOf(app, passenger.id).ferryVoyage.has_value());
        Tick(app, passenger.id, kDeparture, 180'000);
        const auto sends = Drain(app, passenger.id);
        CHECK(Count(sends, MapServerOpcode::EndEvent) == 1);
    }
    else
    {
        static_cast<void>(Admit(app, passenger.id, passenger.attendant));
        const auto deadline = SessionOf(app, passenger.id).ferryVoyage->scene->phaseDeadlineUtcMillis;
        runtime.Movement().TickFerryVoyage(passenger.id, deadline - 1);
        REQUIRE(SessionOf(app, passenger.id).ferryVoyage.has_value());
        runtime.Movement().TickFerryVoyage(passenger.id, deadline);
        CHECK(SessionOf(app, passenger.id).currentEventOwner == 0);
    }
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    CHECK(SessionOf(app, passenger.id).zoneId == kLimsaZone);
}

TEST_CASE("Ferry clears a waiting voyage when the passenger leaves the pad", "[map][ferry]")
{
    const int how = GENERATE(0, 1, 2, 3);
    INFO(how);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    TestPlayer player(app, passenger.id);

    if (how == 0)
    {
        // Leaving the zone.
        REQUIRE(player.GotoZone(kWesternThanalanZone));
        REQUIRE(player.CompleteZoneIn().succeeded);
    }
    else if (how == 1)
    {
        // A warp inside the zone, which is a zone-in the ferry did not order.
        REQUIRE(player.GotoZone(kLimsaZone));
        REQUIRE(player.CompleteZoneIn().succeeded);
    }
    else if (how == 2)
    {
        // A move inside the zone that does not stream a new zone-in.
        auto position = SessionOf(app, passenger.id).character->position;
        position.x += 25.0f;
        const auto moved = app.Runtime().Movement().MovePlayerWithinZone(passenger.id, position);
        REQUIRE(moved.error == SameZoneMoveRuntimeError::None);
    }
    else
    {
        // A disconnect.
        SessionOf(app, passenger.id).isLinkDead = true;
    }
    Tick(app, passenger.id, kDeparture - 250);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
}

TEST_CASE("Ferry resumes a crossing from the schedule after a relog", "[map][ferry]")
{
    const std::int64_t second = GENERATE(100, 545);
    INFO(second);
    TestApplication           app;
    bahamut::test::PlayerSpec spec;
    spec.sessionId = 0x201;
    spec.zoneId    = kDeckZone;
    spec.position  = kGert.deck;
    spec.name      = "FerryRelog";
    app.RegisterPlayer(spec);
    TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    player.SeedStreamedActor(SteersmanActor(kGert));
    static_cast<void>(Drain(app, spec.sessionId));
    CHECK_FALSE(SessionOf(app, spec.sessionId).ferryVoyage.has_value());

    Tick(app, spec.sessionId, kDeparture + second);
    const auto& session = SessionOf(app, spec.sessionId);
    if (second == 100)
    {
        REQUIRE(session.ferryVoyage.has_value());
        CHECK(session.ferryVoyage->routeClassId == kGert.attendantClass);
        // The resumed crossing sends no casting-off text.
        CHECK(Announcement(Drain(app, spec.sessionId)) == nullptr);
        CHECK(session.ferryVoyage->phase == FerryPhase::AtSea);
        CHECK(session.ferryVoyage->arrivalSeconds == kArrival);
    }
    else
    {
        // Past the arrival second the crossing is over: the passenger lands at once.
        CHECK(session.zoneId == kWesternThanalanZone);
        CHECK_FALSE(session.ferryVoyage.has_value());
    }
}

TEST_CASE("Ferry carries both routes in the same tick", "[map][ferry]")
{
    TestApplication app;
    const auto      gert   = Join(app, 0x201, kGert);
    const auto      sylvie = Join(app, 0x202, kSylviel);
    Book(app, gert);
    Book(app, sylvie);
    WaitAtPad(app, gert);
    WaitAtPad(app, sylvie);

    // Both are invited at the same second.
    Tick(app, gert.id, kDeparture);
    Tick(app, sylvie.id, kDeparture);
    CHECK(Count(Drain(app, gert.id), MapServerOpcode::KickEvent) == 1);
    CHECK(Count(Drain(app, sylvie.id), MapServerOpcode::KickEvent) == 1);
    static_cast<void>(Admit(app, gert.id, gert.attendant));
    static_cast<void>(Admit(app, sylvie.id, sylvie.attendant));
    PlayDepartureScene(app, gert);
    PlayDepartureScene(app, sylvie);

    // Each stands on the deck of its own ship.
    CHECK(SessionOf(app, gert.id).zoneId == kDeckZone);
    CHECK(SessionOf(app, sylvie.id).zoneId == kDeckZone);
    RequireAt(SessionOf(app, gert.id), kGert.deck);
    RequireAt(SessionOf(app, sylvie.id), kSylviel.deck);
    CHECK(SessionOf(app, gert.id).ferryVoyage->routeClassId == kGert.attendantClass);
    CHECK(SessionOf(app, sylvie.id).ferryVoyage->routeClassId == kSylviel.attendantClass);
    for (const auto& passenger : { gert, sylvie })
    {
        TestPlayer player(app, passenger.id);
        REQUIRE(player.CompleteZoneIn().succeeded);
        player.SeedStreamedActor(SteersmanActor(*passenger.leg));
        static_cast<void>(Drain(app, passenger.id));
    }

    // Both land on the opposite pad in the same tick.
    Tick(app, gert.id, kArrival);
    Tick(app, sylvie.id, kArrival);
    static_cast<void>(Drain(app, gert.id));
    static_cast<void>(Drain(app, sylvie.id));
    static_cast<void>(Admit(app, gert.id, SteersmanActor(kGert)));
    static_cast<void>(Admit(app, sylvie.id, SteersmanActor(kSylviel)));
    static_cast<void>(ProcessClientPacket(app.Runtime(), SceneReturn(gert.id)));
    static_cast<void>(ProcessClientPacket(app.Runtime(), SceneReturn(sylvie.id)));
    CHECK(SessionOf(app, gert.id).zoneId == kWesternThanalanZone);
    CHECK(SessionOf(app, sylvie.id).zoneId == kLimsaZone);
    RequireAt(SessionOf(app, gert.id), kGert.landing);
    RequireAt(SessionOf(app, sylvie.id), kSylviel.landing);
}

TEST_CASE("Ferry lets an unrelated event start pass while a scene is invited", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    Tick(app, passenger.id, kDeparture);
    REQUIRE(SessionOf(app, passenger.id).ferryVoyage->scene.has_value());

    // Another event of the same NPC is not the ferry's: it is neither ended nor taken over.
    TestPlayer player(app, passenger.id);
    player.SeedCurrentEvent(passenger.attendant, "talkDefault", 1);
    auto& session = SessionOf(app, passenger.id);
    CHECK_FALSE(MapRuntimeFerryTestAccess::EventStartHandled(app.Runtime(), session));
    CHECK(session.currentEventName == "talkDefault");
    CHECK(session.currentEventOwner == passenger.attendant);
    CHECK(session.ferryVoyage->scene.has_value());
}

TEST_CASE("Ferry clears the voyage on a same-zone warp at sea", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    auto position = SessionOf(app, passenger.id).character->position;
    position.x += 2.0;
    REQUIRE(app.Runtime().Movement().MovePlayerWithinZone(passenger.id, position).error == SameZoneMoveRuntimeError::None);
    Tick(app, passenger.id, kDeparture + 5);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
    // The cleared voyage is not rebuilt from the schedule without a new zone-in.
    Tick(app, passenger.id, kDeparture + 6);
    CHECK_FALSE(SessionOf(app, passenger.id).ferryVoyage.has_value());
}

TEST_CASE("Ferry keeps a waiting voyage through a move to the same spot", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);
    WaitAtPad(app, passenger);
    const auto position = SessionOf(app, passenger.id).character->position;
    REQUIRE(app.Runtime().Movement().MovePlayerWithinZone(passenger.id, position).error == SameZoneMoveRuntimeError::None);
    Tick(app, passenger.id, kDeparture - 250);
    CHECK(SessionOf(app, passenger.id).ferryVoyage.has_value());
}

TEST_CASE("Ferry admission ends the fade timeout", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Sail(app, passenger);
    const auto steersman = SteersmanActor(kGert);
    Tick(app, passenger.id, kArrival);
    static_cast<void>(Drain(app, passenger.id));
    const auto invitedDeadline = SessionOf(app, passenger.id).ferryVoyage->scene->phaseDeadlineUtcMillis;
    CHECK(invitedDeadline == kArrival * 1000 + 15'000);

    // The pending block is answered just inside the limit. The scene deadline replaces it.
    const auto pending = BuildEventStartPacket(passenger.id, passenger.id, steersman, 0, 0, 55, "ferryTravel", { 0x0F });
    REQUIRE(pending);
    static_cast<void>(ProcessClientPacket(app.Runtime(), *pending));
    const auto deadline = SessionOf(app, passenger.id).ferryVoyage->scene->phaseDeadlineUtcMillis;
    const auto realNow  = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    CHECK(deadline != invitedDeadline);
    CHECK(deadline > realNow + 100'000);
    app.Runtime().Movement().TickFerryVoyage(passenger.id, deadline - 1);
    CHECK(SessionOf(app, passenger.id).ferryVoyage.has_value());
    CHECK(SessionOf(app, passenger.id).zoneId == kDeckZone);
}

TEST_CASE("Ferry takes the next sailing for a passenger who reaches the pad inside the cutoff", "[map][ferry]")
{
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kGert);
    Book(app, passenger);

    // Registered in time for kDeparture, but the pad zone-in completes 10 s before it.
    Tick(app, passenger.id, kDeparture - 20);
    REQUIRE(SessionOf(app, passenger.id).pendingZoneIn.has_value());
    TestPlayer player(app, passenger.id);
    REQUIRE(player.CompleteZoneIn().succeeded);
    player.SeedStreamedActor(passenger.attendant);
    Tick(app, passenger.id, kDeparture - 10);
    auto& session = SessionOf(app, passenger.id);
    REQUIRE(session.ferryVoyage.has_value());
    REQUIRE(session.ferryVoyage->phase == FerryPhase::Waiting);
    CHECK(session.ferryVoyage->departureSeconds == kDeparture + 600);
    static_cast<void>(Drain(app, passenger.id));

    Tick(app, passenger.id, kDeparture);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 0);
    CHECK(session.ferryVoyage->phase == FerryPhase::Waiting);
    Tick(app, passenger.id, kDeparture + 600);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 1);
    REQUIRE(session.ferryVoyage->phase == FerryPhase::Departing);
    CHECK(session.ferryVoyage->arrivalSeconds == kDeparture + 600 + 540);
}

TEST_CASE("Ferry GM departure sails from the pad at once", "[map][ferry]")
{
    // Either a fresh GM registration or a GM departure for a passenger already waiting.
    const bool waiting = GENERATE(false, true);
    INFO(waiting);
    TestApplication app;
    const auto      passenger = Join(app, 0x201, kSylviel);
    auto&           runtime   = app.Runtime();
    // Mid-cycle, far from the scheduled departures.
    std::int64_t start = kDeparture + 200;
    if (waiting)
    {
        Book(app, passenger);
        WaitAtPad(app, passenger);
        start = kDeparture - 200;
    }
    auto& session = SessionOf(app, passenger.id);
    CHECK(MapRuntimeFerryTestAccess::Command(runtime, session, "depart", kSylviel.attendantClass).status == "departing");
    REQUIRE(session.ferryVoyage.has_value());
    CHECK(session.ferryVoyage->registered);
    if (!waiting)
    {
        Tick(app, passenger.id, start);
        REQUIRE(session.pendingZoneIn.has_value());
        RequireAt(session, kSylviel.waiting);
        TestPlayer player(app, passenger.id);
        REQUIRE(player.CompleteZoneIn().succeeded);
        player.SeedStreamedActor(passenger.attendant);
        Tick(app, passenger.id, start + 1);
        REQUIRE(session.ferryVoyage->phase == FerryPhase::Waiting);
        start += 2;
    }
    static_cast<void>(Drain(app, passenger.id));

    Tick(app, passenger.id, start);
    CHECK(Count(Drain(app, passenger.id), MapServerOpcode::KickEvent) == 1);
    REQUIRE(session.ferryVoyage->phase == FerryPhase::Departing);
    CHECK(session.ferryVoyage->departureSeconds == start);
    CHECK(session.ferryVoyage->arrivalSeconds == start + 540);

    // A sailing under way takes no second GM departure.
    CHECK(MapRuntimeFerryTestAccess::Command(runtime, session, "depart", kSylviel.attendantClass).status == "waiting");
}
