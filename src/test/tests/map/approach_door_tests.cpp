#include <catch2/catch_test_macros.hpp>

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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace
{

using namespace bahamut::map;
using bahamut::protocol::MapServerOpcode;
using bahamut::test::TestApplication;
using bahamut::test::TestPlayer;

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

ScriptActorSpawnDefinition Door(const std::uint32_t zoneId, const std::string_view uniqueId)
{
    const auto actors = bahamut::test::ProductionActorSpawnDefinitions(zoneId);
    const auto found  = std::find_if(actors.begin(), actors.end(), [uniqueId](const ScriptActorSpawnDefinition& actor)
                                     {
                                        return actor.uniqueId == uniqueId;
                                     });
    REQUIRE(found != actors.end());
    return *found;
}

struct Walker
{
    TestApplication& app;
    std::uint32_t    id;

    MapSession& Session() const
    {
        auto* session = app.Runtime().Sessions().GetSession(id);
        REQUIRE(session != nullptr);
        return *session;
    }

    void StandAt(const double x, const double y, const double z) const
    {
        Session().character->position = CharacterPosition{ x, y, z, 0.0 };
    }

    // The animations sent for one door since the last call, oldest first.
    std::vector<std::string> Told(const std::vector<bahamut::protocol::SubPacket>& sends, const std::uint32_t door) const
    {
        std::vector<std::string> names;
        for (const auto& packet : sends)
        {
            if (!HasOpcode(packet, MapServerOpcode::PlayBGAnimation) || packet.header.sourceId != door)
            {
                continue;
            }
            std::string name;
            for (const auto byte : packet.payload)
            {
                if (byte == 0)
                {
                    break;
                }
                name.push_back(static_cast<char>(byte));
            }
            names.push_back(name);
        }
        return names;
    }
};

// Loads the zone's spawns and puts one settled-in player at the first door.
Walker Enter(TestApplication& app, const std::uint32_t zoneId, const ScriptActorSpawnDefinition& door)
{
    app.Runtime().SetForcedInstanceActorSpawn(bahamut::test::ProductionActorSpawnDefinitions(zoneId));
    bahamut::test::PlayerSpec spec;
    spec.sessionId = 0x301;
    spec.zoneId    = zoneId;
    spec.position  = door.position;
    spec.name      = "Door Walker";
    app.RegisterPlayer(spec);
    TestPlayer player(app, spec.sessionId);
    REQUIRE(player.Login().succeeded);
    REQUIRE(player.CompleteZoneIn().succeeded);
    static_cast<void>(app.Runtime().DrainPendingSessionSends(spec.sessionId));
    return { app, spec.sessionId };
}

} // namespace

TEST_CASE("Every approach door row resolves", "[map][approach-door]")
{
    TestApplication        app;
    ActiveMapSettingsScope settings;
    bahamut::lua::LuaHost  host{ std::filesystem::current_path() / "scripts" };
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua{ host };
    const auto        catalog = lua.GetApproachDoorCatalog();
    REQUIRE(catalog != nullptr);

    QueryScriptActors  query;
    ScriptActorsResult actors = query.GetScriptActors();
    REQUIRE(actors.Succeeded());
    const auto built = BuildScriptActorLookup(actors.spawns, app.Runtime().Zones());
    REQUIRE(built.Succeeded());
    std::vector<ScriptActorSpawnDefinition> definitions;
    for (const std::uint32_t zoneId : { 131U, 137U, 143U, 157U, 174U, 176U, 178U, 200U })
    {
        const auto zone = bahamut::test::ProductionActorSpawnDefinitions(zoneId);
        definitions.insert(definitions.end(), zone.begin(), zone.end());
    }

    const auto resolved = ResolveApproachDoors(*catalog, built.lookup, definitions);
    CHECK(resolved.rejection.empty());
    CHECK(resolved.skippedZones.empty());
    // 79 dungeon and stronghold doors and the four ferry doors.
    CHECK(resolved.doors.size() == 83);
    // Gate 15834 passes one way only, whatever its state, so it keeps its old row.
    CHECK(std::none_of(catalog->doors.begin(), catalog->doors.end(), [](const ApproachDoorEntry& door)
                       {
                           return door.uniqueId == "Zaharak_Door_15834";
                       }));
}

TEST_CASE("Neighbouring cellar doors open by their own distance", "[map][approach-door]")
{
    TestApplication app;
    const auto      first    = Door(157, "Muntuy_Cellars_Door_3161");
    const auto      second   = Door(157, "Muntuy_Cellars_Door_3162");
    const auto      third    = Door(157, "Muntuy_Cellars_Door_3163");
    const auto      walker   = Enter(app, 157, first);
    auto&           movement = app.Runtime().Movement();
    for (const auto* door : { &first, &second, &third })
    {
        TestPlayer(app, walker.id).SeedStreamedActor(door->actorId);
    }
    std::vector<bahamut::protocol::SubPacket> sends;
    const auto                                tick = [&](const std::int64_t at)
    {
        movement.TickApproachDoors(at);
        sends = app.Runtime().DrainPendingSessionSends(walker.id);
    };

    walker.StandAt(-1008.0, -19.0, -2097.0);
    tick(1000);
    tick(2000);
    CHECK(walker.Told(sends, first.actorId) == std::vector<std::string>{ "open" });
    CHECK(walker.Told(sends, second.actorId) == std::vector<std::string>{ "open" });
    CHECK(walker.Told(sends, third.actorId).empty());

    // On the first door the second is past its hold radius and shuts after the delay.
    walker.StandAt(first.position.x, first.position.y, first.position.z);
    tick(2250);
    tick(4750);
    CHECK(walker.Told(sends, first.actorId).empty());
    CHECK(walker.Told(sends, second.actorId) == std::vector<std::string>{ "clos" });

    // Five yalms of height is another floor.
    walker.StandAt(first.position.x, first.position.y - 5.0, first.position.z);
    tick(5000);
    tick(7500);
    CHECK(walker.Told(sends, first.actorId) == std::vector<std::string>{ "clos" });
}

TEST_CASE("An off-centre field gate opens from its doorway", "[map][approach-door]")
{
    TestApplication app;
    const auto      gate   = Door(174, "Zaharak_Door_5842");
    const auto      walker = Enter(app, 174, gate);
    TestPlayer(app, walker.id).SeedStreamedActor(gate.actorId);

    // Six yalms from the doorway on the far side from the row, which is more than seven from the row.
    const double centreX = 2388.72;
    const double centreZ = 973.42;
    const double offset  = std::hypot(centreX - gate.position.x, centreZ - gate.position.z);
    REQUIRE(offset > 1.0);
    const double x = centreX + 6.0 * (centreX - gate.position.x) / offset;
    const double z = centreZ + 6.0 * (centreZ - gate.position.z) / offset;
    REQUIRE(std::hypot(x - gate.position.x, z - gate.position.z) > 7.0);
    walker.StandAt(x, gate.position.y, z);
    app.Runtime().Movement().TickApproachDoors(1000);
    app.Runtime().Movement().TickApproachDoors(2000);
    CHECK(walker.Told(app.Runtime().DrainPendingSessionSends(walker.id), gate.actorId) == std::vector<std::string>{ "open" });
}

TEST_CASE("A stronghold gate reaches further than a dungeon door", "[map][approach-door]")
{
    const auto check = [](const std::uint32_t zoneId, const std::string_view uniqueId, const std::vector<std::string>& expected)
    {
        TestApplication app;
        const auto      door   = Door(zoneId, uniqueId);
        const auto      walker = Enter(app, zoneId, door);
        TestPlayer(app, walker.id).SeedStreamedActor(door.actorId);
        walker.StandAt(door.position.x + 9.0, door.position.y, door.position.z);
        app.Runtime().Movement().TickApproachDoors(1000);
        app.Runtime().Movement().TickApproachDoors(2000);
        CHECK(walker.Told(app.Runtime().DrainPendingSessionSends(walker.id), door.actorId) == expected);
    };
    check(174, "Zaharak_Door_15835", { "open" });
    check(176, "Nanawa_Mines_Door_Entrance_2720", {});
}
