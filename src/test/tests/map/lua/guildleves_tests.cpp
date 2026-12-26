#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "common/db/fake_database.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/loader.h"
#include "harness/require.h"
#include "harness/test_application.h"
#include "json.h"
#include "lua/guildleves.h"
#include "lua/items.h"
#include "lua/lua_catalog_bindings.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map_static_data.h"
#include "settings.h"
#include "zone/aetheryte_spawns.h"
#include <sol/sol.hpp>

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "class_type", "location", "level", "aetheryte", "plate_id", "border_id", "objective", "party_recommended", "target_location", "authority", "time_limit", "skill", "favor_count", "aim_num1", "aim_num2", "aim_num3", "aim_num4", "item1", "item2", "item3", "item4", "mob1", "mob2", "mob3", "mob4", "faction_credit_required"
};

Row MakeGuildleveRow()
{
    return Row{
        12487, 1, 2, 30, 1280067, 20023, 20005, 10051, 0, 0, 40062, 30, 0, 10, 3, 3, 0, 0, 12000003, 12000001, 0, 12000004, 0, 0, 0, 0, 0
    };
}

TEST_CASE("Guildleves query loads the consumed columns", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeGuildleveRow() });

    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(result.Succeeded(), "guildleve query should succeed");
    BAHAMUT_REQUIRE(result.entries.size() == 1, "guildleve query should keep its row");

    const auto& entry = result.entries.front();
    BAHAMUT_REQUIRE((entry.guildleveId == 12487 && entry.classType == 1 && entry.location == 2 && entry.level == 30 && entry.aetheryte == 1280067 && entry.plateId == 20023 && entry.borderId == 20005 && entry.objective == 10051 && entry.partyRecommended == 0 && entry.targetLocation == 0 && entry.authority == 40062 && entry.timeLimit == 30 && entry.skill == 0 && entry.favorCount == 10 && entry.aim1 == 3 && entry.aim2 == 3 && entry.aim3 == 0 && entry.aim4 == 0 && entry.item1 == 12000003 && entry.item2 == 12000001 && entry.item3 == 0 && entry.item4 == 12000004 && entry.mob1 == 0 && entry.mob2 == 0 && entry.mob3 == 0 && entry.mob4 == 0), "guildleve query should map every consumed field");
}

TEST_CASE("Guildleves query reports a query failure", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve query failure should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::QueryFailed, "guildleve query failure should report QueryFailed");
    BAHAMUT_REQUIRE(result.entries.empty(), "guildleve query failure should return no rows");
}

TEST_CASE("Guildleves query rejects an unknown aetheryte", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeGuildleveRow();
    row[4]                 = static_cast<std::int64_t>(1);
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve with an unmapped aetheryte should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::InvalidRow, "guildleve with an unmapped aetheryte should report InvalidRow");
}

TEST_CASE("Guildleves query rejects a missing field", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeGuildleveRow();
    row[8]                 = Cell{};
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve null field should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::InvalidRow, "guildleve null field should report InvalidRow");
}

TEST_CASE("Guildleves query rejects an out-of-range time field", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeGuildleveRow();
    row[11]                = static_cast<std::int64_t>(256);
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve out-of-range time should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::InvalidRow, "guildleve out-of-range time should report InvalidRow");
}

TEST_CASE("Guildleves query rejects an out-of-range level", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeGuildleveRow();
    row[3]                 = static_cast<std::int64_t>(65536);
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve out-of-range level should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::InvalidRow, "guildleve out-of-range level should report InvalidRow");
}

TEST_CASE("Guildleves query rejects an out-of-range aim", "[map][guildleves]")
{
    ScopedFakeDatabase fake;
    Row                row = MakeGuildleveRow();
    row[14]                = static_cast<std::int64_t>(128);
    fake.db.enqueueSelect(kColumns, { row });
    bahamut::map::QueryGuildleves  query;
    bahamut::map::GuildlevesResult result = query.GetGuildleves();
    BAHAMUT_REQUIRE(!result.Succeeded(), "guildleve out-of-range aim should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::GuildlevesError::InvalidRow, "guildleve out-of-range aim should report InvalidRow");
}

} // namespace

namespace
{

using namespace bahamut::map;
using namespace bahamut::map::data::guildleves;

class GuildleveSettingsScope
{
public:
    GuildleveSettingsScope()
    : previous_(bahamut::settings::settingsMap)
    {
    }

    ~GuildleveSettingsScope()
    {
        bahamut::settings::settingsMap = std::move(previous_);
        bahamut::settings::detail::generation.fetch_add(1, std::memory_order_release);
    }

private:
    bahamut::settings::SettingsMap previous_;
};

// Expected placements typed from the authored data files so a decoder change
// cannot silently alter them. Catalog metadata is acquired separately.
// The pinned table below omits the director blocks. Their own tests check those.
Placement WithoutDirectorBlocks(Placement placement)
{
    placement.aimIncludesEarlier = false;
    placement.stages.reset();
    placement.runner.reset();
    placement.reveal.reset();
    placement.drops.reset();
    placement.faction.reset();
    placement.stageMarkers.reset();
    placement.runners.reset();
    placement.adds.reset();
    placement.allies.reset();
    placement.points.reset();
    placement.supply.reset();
    placement.survive.reset();
    placement.clearCreditAim.reset();
    placement.heldBack = false;
    return placement;
}

// The placeholder leve dodo class marks the client's dummy rows, which are held back.
bool UsesLeveDodoClass(const Placement& placement)
{
    constexpr std::uint32_t kLeveDodo = 9111237;
    const auto              isDodo    = [](const std::uint32_t actorClass)
    {
        return actorClass == kLeveDodo;
    };
    bool found = placement.targetActorClasses && std::any_of(placement.targetActorClasses->begin(), placement.targetActorClasses->end(), isDodo);
    if (placement.targetActorClassesByAim)
    {
        for (const auto& aim : *placement.targetActorClassesByAim)
        {
            found = found || std::any_of(aim.begin(), aim.end(), isDodo);
        }
    }
    return found;
}

std::vector<Placement> ExpectedPlacements()
{
    return {
        Placement{ 1105, "SimpleContentGL1105", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280109 }, std::vector<std::uint32_t>{ 2204202 }, std::vector<std::uint32_t>{ 2204204 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1261.24, -67.82, -869.47, 15.0, 64105012 }, Marker{ 1, 132, 1271.24, -67.82, -869.47, 15.0, 64105013 }, Marker{ 2, 132, 1266.24, -67.82, -864.47, 15.0, 64105014 } } },
        Placement{ 11421, "SimpleContentGL11421", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200601 }, std::vector<std::uint32_t>{ 2205306 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 987.711, -78.375, -902.002, 15.0, 61421009 }, Marker{ 1, 132, 997.711, -78.375, -902.002, 15.0, 61421010 }, Marker{ 2, 132, 992.711, -78.375, -897.002, 15.0, 61421011 } } },
        Placement{ 11422, "SimpleContentGL11422", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205507 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61422000, 61422001, 61422002, 61422003, 61422004, 61422005, 61422006, 61422007, 61422008, 61422009, 61422010, 61422011, 61422012, 61422013, 61422014, 61422015, 61422016, 61422017, 61422018, 61422019, 61422020, 61422021, 61422022, 61422023, 61422024, 61422025, 61422026, 61422027, 61422028, 61422029, 61422030, 61422031 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1543.18, -71.836, -873.221, 15.0, 61422032 }, Marker{ 1, 132, 1523.148, -77.008, -694.626, 15.0, 61422033 }, Marker{ 2, 132, 1393.519, -61.895, -971.337, 15.0, 61422034 } } },
        Placement{ 11423, "SimpleContentGL11423", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204901 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61423000, 61423001, 61423002, 61423003, 61423004, 61423005, 61423006, 61423007, 61423008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1359.341, -79.625, -671.643, 15.0, 61423009 }, Marker{ 1, 132, 1186.74, 4.032, -719.289, 15.0, 61423010 }, Marker{ 2, 132, 1441.804, -67.878, -846.75, 15.0, 61423011 } } },
        Placement{ 11424, "SimpleContentGL11424", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202305 }, std::vector<std::uint32_t>{ 2202305 }, std::vector<std::uint32_t>{ 2202301 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61424000, 61424001, 61424002 }, std::vector<std::uint32_t>{ 61424003, 61424004, 61424005, 61424006, 61424007, 61424008 }, std::vector<std::uint32_t>{ 61424009, 61424010, 61424011 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1317.692, -78.446, -616.958, 15.0, 61424012 }, Marker{ 1, 132, 1393.975, -78.033, -704.177, 15.0, 61424013 }, Marker{ 2, 132, 1409.638, -78.392, -642.801, 15.0, 61424014 } } },
        Placement{ 11425, "SimpleContentGL11425", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2207603 }, std::vector<std::uint32_t>{ 2207603 }, std::vector<std::uint32_t>{ 2105101 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61425000, 61425001 }, std::vector<std::uint32_t>{ 61425002, 61425003, 61425004, 61425005 }, std::vector<std::uint32_t>{ 61425006, 61425007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1584.629, -71.828, -911.699, 15.0, 61425008 }, Marker{ 1, 132, 1518.226, -71.63, -880.62, 15.0, 61425009 }, Marker{ 2, 132, 1583.597, -71.77, -848.428, 15.0, 61425010 } } },
        Placement{ 11426, "SimpleContentGL11426", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61426000, 61426001, 61426002, 61426003, 61426004, 61426005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1413.95, -78.488, -673.883, 15.0, 61426006 }, Marker{ 1, 132, 1409.577, -78.37, -683.625, 15.0, 61426007 }, Marker{ 2, 132, 1479.17, -69.626, -872.358, 15.0, 61426008 } } },
        Placement{ 11427, "SimpleContentGL11427", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1240.468, -68.658, -878.86, 15.0, 61427000 }, Marker{ 1, 132, 1157.58, 11.439, -719.042, 15.0, 61427001 }, Marker{ 2, 132, 1393.519, -61.895, -971.337, 15.0, 61427002 } } },
        Placement{ 11428, "SimpleContentGL11428", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204203 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61428000, 61428001, 61428002, 61428003, 61428004, 61428005, 61428006, 61428007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 132, 1109.863, -78.488, -902.369, 15.0, 61428008 }, Marker{ 1, 132, 1203.702, -5.694, -749.734, 15.0, 61428009 }, Marker{ 2, 132, 1414.571, -51.377, -946.808, 15.0, 61428010 } } },
        Placement{ 12401, "SimpleContentGL12401", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205901 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 343.45, 4.175, -688.813, 15.0, 62401003 }, Marker{ 1, 150, 353.45, 4.175, -688.813, 15.0, 62401004 }, Marker{ 2, 150, 348.45, 4.175, -683.813, 15.0, 62401005 } } },
        Placement{ 12402, "SimpleContentGL12402", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62402000, 62402001, 62402002, 62402003, 62402004, 62402005, 62402006, 62402007, 62402008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62402009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62402010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62402011 } } },
        Placement{ 12421, "SimpleContentGL12421", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204008 }, std::vector<std::uint32_t>{ 2205901 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 62421000, 62421001, 62421002 }, std::vector<std::uint32_t>{ 62421003, 62421004, 62421005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62421006 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62421007 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62421008 } } },
        Placement{ 12422, "SimpleContentGL12422", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205601 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62422000, 62422001, 62422002, 62422003, 62422004, 62422005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 399.566, 15.718, -66.14, 15.0, 62422006 }, Marker{ 1, 150, 513.656, 16.038, -150.88, 15.0, 62422007 }, Marker{ 2, 150, 404.566, 15.718, -61.14, 15.0, 62422008 } } },
        Placement{ 12423, "SimpleContentGL12423", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205801 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62423000, 62423001, 62423002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 277.0, 4.0, -545.928, 15.0, 62423003 }, Marker{ 1, 150, 293.0, 4.0, -545.928, 15.0, 62423004 }, Marker{ 2, 150, 285.0, 4.0, -532.928, 15.0, 62423005 } } },
        Placement{ 12424, "SimpleContentGL12424", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205901 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62424000, 62424001, 62424002, 62424003, 62424004, 62424005, 62424006, 62424007, 62424008, 62424009, 62424010, 62424011, 62424012, 62424013, 62424014, 62424015, 62424016, 62424017, 62424018, 62424019 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 280.0, 4.0, -549.928, 15.0, 62424020 }, Marker{ 1, 150, 296.0, 4.0, -549.928, 15.0, 62424021 }, Marker{ 2, 150, 288.0, 4.0, -536.928, 15.0, 62424022 } } },
        Placement{ 12425, "SimpleContentGL12425", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206201 }, std::vector<std::uint32_t>{ 2205801 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 347.076, 4.099, -160.747, 15.0, 62425006 }, Marker{ 1, 150, 357.076, 4.099, -160.747, 15.0, 62425007 }, Marker{ 2, 150, 352.076, 4.099, -155.747, 15.0, 62425008 } } },
        Placement{ 12426, "SimpleContentGL12426", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205702 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 164.01, 4.069, -26.049, 15.0, 62426006 }, Marker{ 1, 150, 174.01, 4.069, -26.049, 15.0, 62426007 }, Marker{ 2, 150, 169.01, 4.069, -21.049, 15.0, 62426008 } } },
        Placement{ 12427, "SimpleContentGL12427", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205901 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 358.65, 4.819, -181.562, 15.0, 62427006 }, Marker{ 1, 150, 368.65, 4.819, -181.562, 15.0, 62427007 }, Marker{ 2, 150, 363.65, 4.819, -176.562, 15.0, 62427008 } } },
        Placement{ 12428, "SimpleContentGL12428", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205301 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 138.589, 4.926, -27.736, 15.0, 62428006 }, Marker{ 1, 150, 148.589, 4.926, -27.736, 15.0, 62428007 }, Marker{ 2, 150, 143.589, 4.926, -22.736, 15.0, 62428008 } } },
        Placement{ 12429, "SimpleContentGL12429", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62429000, 62429001, 62429002, 62429003, 62429004, 62429005, 62429006, 62429007, 62429008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62429009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62429010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62429011 } } },
        Placement{ 12430, "SimpleContentGL12430", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62430000, 62430001, 62430002, 62430003, 62430004, 62430005, 62430006, 62430007, 62430008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62430009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62430010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62430011 } } },
        Placement{ 12431, "SimpleContentGL12431", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62431000, 62431001, 62431002, 62431003, 62431004, 62431005, 62431006, 62431007, 62431008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62431009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62431010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62431011 } } },
        Placement{ 12432, "SimpleContentGL12432", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62432000, 62432001, 62432002, 62432003, 62432004, 62432005, 62432006, 62432007, 62432008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62432009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62432010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62432011 } } },
        Placement{ 12433, "SimpleContentGL12433", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62433000, 62433001, 62433002, 62433003, 62433004, 62433005, 62433006, 62433007, 62433008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62433009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62433010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62433011 } } },
        Placement{ 12434, "SimpleContentGL12434", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62434000, 62434001, 62434002, 62434003, 62434004, 62434005, 62434006, 62434007, 62434008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62434009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62434010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62434011 } } },
        Placement{ 12435, "SimpleContentGL12435", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280062 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62435000, 62435001, 62435002, 62435003, 62435004, 62435005, 62435006, 62435007, 62435008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 435.186, 4.743, -486.318, 15.0, 62435009 }, Marker{ 1, 150, 407.818, 3.781, -470.175, 15.0, 62435010 }, Marker{ 2, 150, 384.965, 5.911, -418.086, 15.0, 62435011 } } },
        Placement{ 12481, "SimpleContentGL12481", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204013 }, std::vector<std::uint32_t>{ 2204007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -133.743, -0.635, -746.586, 15.0, 62481010 }, Marker{ 1, 150, -123.743, -0.635, -746.586, 15.0, 62481011 }, Marker{ 2, 150, -128.743, -0.635, -741.586, 15.0, 62481012 } } },
        Placement{ 12482, "SimpleContentGL12482", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204502 }, std::vector<std::uint32_t>{ 2204501 }, std::vector<std::uint32_t>{ 2204202 }, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62482000, 62482001, 62482002, 62482003, 62482004, 62482005, 62482006, 62482007, 62482008 }, std::vector<std::uint32_t>{ 62482009 }, std::vector<std::uint32_t>{ 62482010 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -174.468, 4.742, -763.376, 15.0, 62482011 }, Marker{ 1, 150, -291.254, -0.779, -763.489, 15.0, 62482012 }, Marker{ 2, 150, -169.468, 4.742, -758.376, 15.0, 62482013 } } },
        Placement{ 12483, "SimpleContentGL12483", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280122, 2280125 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62483000, 62483001, 62483002, 62483003, 62483004, 62483005, 62483006, 62483007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -149.668, 2.999, -766.353, 15.0, 62483008 }, Marker{ 1, 150, -291.254, -0.779, -763.489, 15.0, 62483009 }, Marker{ 2, 150, -231.675, 4.393, -783.826, 15.0, 62483010 } } },
        Placement{ 12484, "SimpleContentGL12484", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200302 }, std::vector<std::uint32_t>{ 2200302 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62484000, 62484001, 62484002, 62484003, 62484004, 62484005 }, std::vector<std::uint32_t>{ 62484006, 62484007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -523.006, -6.047, -770.97, 15.0, 62484008 }, Marker{ 1, 150, -579.672, 3.792, -791.668, 15.0, 62484009 }, Marker{ 2, 150, -693.11, 4.011, -708.655, 15.0, 62484010 } } },
        Placement{ 12485, "SimpleContentGL12485", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2105101 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62485000, 62485002, 62485004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 62485001, 62485003, 62485005 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -119.635, 0.131, -767.702, 15.0, 62485006 }, Marker{ 1, 150, -291.254, -0.779, -763.489, 15.0, 62485007 }, Marker{ 2, 150, -201.684, 4.546, -775.88, 15.0, 62485008 } } },
        Placement{ 12486, "SimpleContentGL12486", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -141.531, 1.083, -757.487, 15.0, 62486000 }, Marker{ 1, 150, -291.254, -0.779, -763.489, 15.0, 62486001 }, Marker{ 2, 150, -231.675, 4.393, -783.826, 15.0, 62486002 } } },
        Placement{ 12487, "SimpleContentGL12487", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 0.272, 5.009, -413.048, 15.0, 62487000 }, Marker{ 1, 150, 141.184, 16.727, -434.127, 15.0, 62487001 }, Marker{ 2, 150, 60.376, 16.375, -525.834, 15.0, 62487002 } } },
        Placement{ 12488, "SimpleContentGL12488", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2100502 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62488000, 62488001, 62488002, 62488003, 62488004, 62488005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, -128.743, -0.635, -746.586, 15.0, 62488006 }, Marker{ 1, 150, -291.254, -0.779, -763.489, 15.0, 62488007 }, Marker{ 2, 150, -201.68, 4.529, -776.473, 15.0, 62488008 } } },
        Placement{ 4800, "SimpleContentGL4800", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2, 1200052, 0, 386.292, 4.613, -457.814, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 386.292, 4.613, -457.814, 4.0, 54800011 }, Marker{ 1, 150, 394.292, 4.613, -457.814, 4.0, 54800012 }, Marker{ 2, 150, 386.292, 4.613, -449.814, 4.0, 54800013 } } },
        Placement{ 4801, "SimpleContentGL4801", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2, 1200052, 3, 386.292, 4.613, -457.814, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 386.292, 4.613, -457.814, 4.0, 54801011 }, Marker{ 1, 150, 394.292, 4.613, -457.814, 4.0, 54801012 }, Marker{ 2, 150, 386.292, 4.613, -449.814, 4.0, 54801013 } } },
        Placement{ 4803, "SimpleContentGL4803", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2, 1200052, 0, 386.292, 4.613, -457.814, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 386.292, 4.613, -457.814, 4.0, 54803011 }, Marker{ 1, 150, 394.292, 4.613, -457.814, 4.0, 54803012 }, Marker{ 2, 150, 386.292, 4.613, -449.814, 4.0, 54803013 } } },
        Placement{ 4848, "SimpleContentGL4848", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2, 1200052, 3, 386.292, 4.613, -457.814, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 386.292, 4.613, -457.814, 4.0, 54848011 }, Marker{ 1, 150, 394.292, 4.613, -457.814, 4.0, 54848012 }, Marker{ 2, 150, 386.292, 4.613, -449.814, 4.0, 54848013 } } },
        Placement{ 4851, "SimpleContentGL4851", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2, 1200052, 0, 386.292, 4.613, -457.814, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 386.292, 4.613, -457.814, 4.0, 54851011 }, Marker{ 1, 150, 394.292, 4.613, -457.814, 4.0, 54851012 }, Marker{ 2, 150, 386.292, 4.613, -449.814, 4.0, 54851013 } } },
        Placement{ 5000, "SimpleContentGL5000", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 3, 1200054, 0, 390.021, 5.044, -472.116, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 390.021, 5.044, -472.116, 4.0, 55000011 }, Marker{ 1, 150, 398.021, 5.044, -472.116, 4.0, 55000012 }, Marker{ 2, 150, 390.021, 5.044, -464.116, 4.0, 55000013 } } },
        Placement{ 5001, "SimpleContentGL5001", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 3, 1200054, 3, 390.021, 5.044, -472.116, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 390.021, 5.044, -472.116, 4.0, 55001011 }, Marker{ 1, 150, 398.021, 5.044, -472.116, 4.0, 55001012 }, Marker{ 2, 150, 390.021, 5.044, -464.116, 4.0, 55001013 } } },
        Placement{ 5003, "SimpleContentGL5003", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 3, 1200054, 0, 390.021, 5.044, -472.116, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 390.021, 5.044, -472.116, 4.0, 55003011 }, Marker{ 1, 150, 398.021, 5.044, -472.116, 4.0, 55003012 }, Marker{ 2, 150, 390.021, 5.044, -464.116, 4.0, 55003013 } } },
        Placement{ 5048, "SimpleContentGL5048", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 3, 1200054, 3, 390.021, 5.044, -472.116, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 390.021, 5.044, -472.116, 4.0, 55048011 }, Marker{ 1, 150, 398.021, 5.044, -472.116, 4.0, 55048012 }, Marker{ 2, 150, 390.021, 5.044, -464.116, 4.0, 55048013 } } },
        Placement{ 5051, "SimpleContentGL5051", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 3, 1200054, 0, 390.021, 5.044, -472.116, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 390.021, 5.044, -472.116, 4.0, 55051011 }, Marker{ 1, 150, 398.021, 5.044, -472.116, 4.0, 55051012 }, Marker{ 2, 150, 390.021, 5.044, -464.116, 4.0, 55051013 } } },
        Placement{ 5200, "SimpleContentGL5200", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1419, 1200057, 0, 400.22, -0.8, -440.273, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 400.22, -0.8, -440.273, 4.0, 55200011 }, Marker{ 1, 150, 408.22, -0.8, -440.273, 4.0, 55200012 }, Marker{ 2, 150, 400.22, -0.8, -432.273, 4.0, 55200013 } } },
        Placement{ 5201, "SimpleContentGL5201", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1419, 1200057, 3, 400.22, -0.8, -440.273, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 400.22, -0.8, -440.273, 4.0, 55201011 }, Marker{ 1, 150, 408.22, -0.8, -440.273, 4.0, 55201012 }, Marker{ 2, 150, 400.22, -0.8, -432.273, 4.0, 55201013 } } },
        Placement{ 5203, "SimpleContentGL5203", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1419, 1200057, 0, 400.22, -0.8, -440.273, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 400.22, -0.8, -440.273, 4.0, 55203011 }, Marker{ 1, 150, 408.22, -0.8, -440.273, 4.0, 55203012 }, Marker{ 2, 150, 400.22, -0.8, -432.273, 4.0, 55203013 } } },
        Placement{ 5248, "SimpleContentGL5248", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1419, 1200057, 3, 400.22, -0.8, -440.273, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 400.22, -0.8, -440.273, 4.0, 55248011 }, Marker{ 1, 150, 408.22, -0.8, -440.273, 4.0, 55248012 }, Marker{ 2, 150, 400.22, -0.8, -432.273, 4.0, 55248013 } } },
        Placement{ 5251, "SimpleContentGL5251", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1419, 1200057, 0, 400.22, -0.8, -440.273, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 150, 400.22, -0.8, -440.273, 4.0, 55251011 }, Marker{ 1, 150, 408.22, -0.8, -440.273, 4.0, 55251012 }, Marker{ 2, 150, 400.22, -0.8, -432.273, 4.0, 55251013 } } },
        Placement{ 11601, "SimpleContentGL11601", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205702 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -69.888, 184.095, -462.865, 15.0, 61601003 }, Marker{ 1, 170, -59.888, 184.095, -462.865, 15.0, 61601004 }, Marker{ 2, 170, -64.888, 184.095, -457.865, 15.0, 61601005 } } },
        Placement{ 11602, "SimpleContentGL11602", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61602000, 61602001, 61602002, 61602003, 61602004, 61602005, 61602006, 61602007, 61602008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61602009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61602010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61602011 } } },
        Placement{ 11621, "SimpleContentGL11621", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204008 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61621000, 61621001, 61621002, 61621003, 61621004, 61621005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 3.026, 216.139, -390.741, 15.0, 61621006 }, Marker{ 1, 170, 13.026, 216.139, -390.741, 15.0, 61621007 }, Marker{ 2, 170, 8.026, 216.139, -385.741, 15.0, 61621008 } } },
        Placement{ 11622, "SimpleContentGL11622", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203901 }, std::vector<std::uint32_t>{ 2205601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61622000, 61622001 }, std::vector<std::uint32_t>{ 61622002, 61622003, 61622004, 61622005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 138.04, 191.211, -512.791, 15.0, 61622006 }, Marker{ 1, 170, 148.04, 191.211, -512.791, 15.0, 61622007 }, Marker{ 2, 170, 143.04, 191.211, -507.791, 15.0, 61622008 } } },
        Placement{ 11623, "SimpleContentGL11623", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204301 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61623000, 61623001, 61623002, 61623003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 25.0, 200.1, -484.0, 15.0, 61623004 }, Marker{ 1, 170, 41.0, 200.1, -484.0, 15.0, 61623005 }, Marker{ 2, 170, 33.0, 200.1, -471.0, 15.0, 61623006 } } },
        Placement{ 11624, "SimpleContentGL11624", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2102127 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61624000, 61624001, 61624002, 61624003, 61624004, 61624005, 61624006, 61624007, 61624008, 61624009, 61624010, 61624011, 61624012, 61624013, 61624014, 61624015, 61624016, 61624017, 61624018, 61624019, 61624020, 61624021, 61624022, 61624023 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 28.0, 200.1, -488.0, 15.0, 61624024 }, Marker{ 1, 170, 44.0, 200.1, -488.0, 15.0, 61624025 }, Marker{ 2, 170, 36.0, 200.1, -475.0, 15.0, 61624026 } } },
        Placement{ 11625, "SimpleContentGL11625", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205307 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -120.551, 184.0, -460.616, 15.0, 61625006 }, Marker{ 1, 170, -110.551, 184.0, -460.616, 15.0, 61625007 }, Marker{ 2, 170, -115.551, 184.0, -455.616, 15.0, 61625008 } } },
        Placement{ 11626, "SimpleContentGL11626", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205702 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61626000, 61626001, 61626002, 61626003, 61626004, 61626005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -128.136, 183.815, -582.998, 15.0, 61626006 }, Marker{ 1, 170, -227.703, 167.866, -510.811, 15.0, 61626007 }, Marker{ 2, 170, -120.263, 183.8, -563.967, 15.0, 61626008 } } },
        Placement{ 11627, "SimpleContentGL11627", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2206201 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -20.572, 196.365, -473.377, 15.0, 61627006 }, Marker{ 1, 170, -10.572, 196.365, -473.377, 15.0, 61627007 }, Marker{ 2, 170, -15.572, 196.365, -468.377, 15.0, 61627008 } } },
        Placement{ 11628, "SimpleContentGL11628", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102127 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 61628000, 61628001, 61628002, 61628003, 61628004, 61628005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 127.672, 192.0, -512.643, 15.0, 61628006 }, Marker{ 1, 170, 137.672, 192.0, -512.643, 15.0, 61628007 }, Marker{ 2, 170, 132.672, 192.0, -507.643, 15.0, 61628008 } } },
        Placement{ 11629, "SimpleContentGL11629", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61629000, 61629001, 61629002, 61629003, 61629004, 61629005, 61629006, 61629007, 61629008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61629009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61629010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61629011 } } },
        Placement{ 11630, "SimpleContentGL11630", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61630000, 61630001, 61630002, 61630003, 61630004, 61630005, 61630006, 61630007, 61630008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61630009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61630010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61630011 } } },
        Placement{ 11631, "SimpleContentGL11631", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61631000, 61631001, 61631002, 61631003, 61631004, 61631005, 61631006, 61631007, 61631008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61631009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61631010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61631011 } } },
        Placement{ 11632, "SimpleContentGL11632", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61632000, 61632001, 61632002, 61632003, 61632004, 61632005, 61632006, 61632007, 61632008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61632009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61632010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61632011 } } },
        Placement{ 11633, "SimpleContentGL11633", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61633000, 61633001, 61633002, 61633003, 61633004, 61633005, 61633006, 61633007, 61633008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61633009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61633010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61633011 } } },
        Placement{ 11634, "SimpleContentGL11634", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61634000, 61634001, 61634002, 61634003, 61634004, 61634005, 61634006, 61634007, 61634008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61634009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61634010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61634011 } } },
        Placement{ 11635, "SimpleContentGL11635", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280032 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61635000, 61635001, 61635002, 61635003, 61635004, 61635005, 61635006, 61635007, 61635008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 29.0, 200.1, -482.0, 15.0, 61635009 }, Marker{ 1, 170, 37.0, 200.1, -482.0, 15.0, 61635010 }, Marker{ 2, 170, 33.0, 200.1, -488.0, 15.0, 61635011 } } },
        Placement{ 4000, "SimpleContentGL4000", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 4, 1200052, 0, -51.518, 186.513, -292.696, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -51.518, 186.513, -292.696, 4.0, 54000011 }, Marker{ 1, 170, -43.518, 186.513, -292.696, 4.0, 54000012 }, Marker{ 2, 170, -51.518, 186.513, -284.696, 4.0, 54000013 } } },
        Placement{ 4001, "SimpleContentGL4001", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 4, 1200052, 3, -51.518, 186.513, -292.696, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -51.518, 186.513, -292.696, 4.0, 54001011 }, Marker{ 1, 170, -43.518, 186.513, -292.696, 4.0, 54001012 }, Marker{ 2, 170, -51.518, 186.513, -284.696, 4.0, 54001013 } } },
        Placement{ 4003, "SimpleContentGL4003", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 4, 1200052, 0, -51.518, 186.513, -292.696, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -51.518, 186.513, -292.696, 4.0, 54003011 }, Marker{ 1, 170, -43.518, 186.513, -292.696, 4.0, 54003012 }, Marker{ 2, 170, -51.518, 186.513, -284.696, 4.0, 54003013 } } },
        Placement{ 4200, "SimpleContentGL4200", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 48, 1200054, 0, 61.444, 192.934, -228.092, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 61.444, 192.934, -228.092, 4.0, 54200011 }, Marker{ 1, 170, 69.444, 192.934, -228.092, 4.0, 54200012 }, Marker{ 2, 170, 61.444, 192.934, -220.092, 4.0, 54200013 } } },
        Placement{ 4201, "SimpleContentGL4201", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 48, 1200054, 3, 61.444, 192.934, -228.092, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 61.444, 192.934, -228.092, 4.0, 54201011 }, Marker{ 1, 170, 69.444, 192.934, -228.092, 4.0, 54201012 }, Marker{ 2, 170, 61.444, 192.934, -220.092, 4.0, 54201013 } } },
        Placement{ 4203, "SimpleContentGL4203", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 48, 1200054, 0, 61.444, 192.934, -228.092, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, 61.444, 192.934, -228.092, 4.0, 54203011 }, Marker{ 1, 170, 69.444, 192.934, -228.092, 4.0, 54203012 }, Marker{ 2, 170, 61.444, 192.934, -220.092, 4.0, 54203013 } } },
        Placement{ 4400, "SimpleContentGL4400", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2362, 1200057, 0, -350.578, 180.537, -607.269, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -350.578, 180.537, -607.269, 4.0, 54400011 }, Marker{ 1, 170, -342.578, 180.537, -607.269, 4.0, 54400012 }, Marker{ 2, 170, -350.578, 180.537, -599.269, 4.0, 54400013 } } },
        Placement{ 4401, "SimpleContentGL4401", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2362, 1200057, 3, -350.578, 180.537, -607.269, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -350.578, 180.537, -607.269, 4.0, 54401011 }, Marker{ 1, 170, -342.578, 180.537, -607.269, 4.0, 54401012 }, Marker{ 2, 170, -350.578, 180.537, -599.269, 4.0, 54401013 } } },
        Placement{ 4403, "SimpleContentGL4403", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2362, 1200057, 0, -350.578, 180.537, -607.269, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 170, -350.578, 180.537, -607.269, 4.0, 54403011 }, Marker{ 1, 170, -342.578, 180.537, -607.269, 4.0, 54403012 }, Marker{ 2, 170, -350.578, 180.537, -599.269, 4.0, 54403013 } } },
        Placement{ 1009, "SimpleContentGL1009", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 143, 47.98, 288.56, -217.52, 15.0, 64009008 }, Marker{ 1, 143, 57.98, 288.56, -217.52, 15.0, 64009009 }, Marker{ 2, 143, 52.98, 288.56, -212.52, 15.0, 64009010 } } },
        Placement{ 1109, "SimpleContentGL1109", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280147 }, std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 143, 161.56, 264.08, 149.59, 15.0, 64109008 }, Marker{ 1, 143, 171.56, 264.08, 149.59, 15.0, 64109009 }, Marker{ 2, 143, 166.56, 264.08, 154.59, 15.0, 64109010 } } },
        Placement{ 1117, "SimpleContentGL1117", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202504 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2290096 } }, std::vector<std::uint32_t>{ 12007 }, AimGroups{ std::vector<std::uint32_t>{ 64117000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 64117001 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 145, 1411.54, 221.504, 643.568, 15.0, 64117002 }, Marker{ 1, 145, 1421.54, 221.504, 643.568, 15.0, 64117003 }, Marker{ 2, 145, 1416.54, 221.504, 648.568, 15.0, 64117004 } } },
        Placement{ 1017, "SimpleContentGL1017", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206432 }, std::vector<std::uint32_t>{ 2206433 }, std::vector<std::uint32_t>{ 2206434 }, std::vector<std::uint32_t>{ 2206435 } }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 148, -1986.57, 307.42, -238.47, 15.0, 64017004 }, Marker{ 1, 148, -1976.57, 307.42, -238.47, 15.0, 64017005 }, Marker{ 2, 148, -1981.57, 307.42, -233.47, 15.0, 64017006 } } },
        Placement{ 1010, "SimpleContentGL1010", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1596.62, 15.25, -771.97, 15.0, 64010012 }, Marker{ 1, 151, 1606.62, 15.25, -771.97, 15.0, 64010013 }, Marker{ 2, 151, 1601.62, 15.25, -766.97, 15.0, 64010014 } } },
        Placement{ 1108, "SimpleContentGL1108", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280132 }, std::vector<std::uint32_t>{ 2200702 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2200107 } }, std::vector<std::uint32_t>{ 12006 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1495.28, 20.05, -794.27, 15.0, 64108008 }, Marker{ 1, 151, 1505.28, 20.05, -794.27, 15.0, 64108009 }, Marker{ 2, 151, 1500.28, 20.05, -789.27, 15.0, 64108010 } } },
        Placement{ 1110, "SimpleContentGL1110", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280133 }, std::vector<std::uint32_t>{ 2205902 }, std::vector<std::uint32_t>{ 2202706 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1391.29, 19.34, -964.11, 15.0, 64110012 }, Marker{ 1, 151, 1401.29, 19.34, -964.11, 15.0, 64110013 }, Marker{ 2, 151, 1396.29, 19.34, -959.11, 15.0, 64110014 } } },
        Placement{ 12501, "SimpleContentGL12501", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201501 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1609.707, 36.914, -525.939, 15.0, 62501006 }, Marker{ 1, 151, 1619.707, 36.914, -525.939, 15.0, 62501007 }, Marker{ 2, 151, 1614.707, 36.914, -520.939, 15.0, 62501008 } } },
        Placement{ 12502, "SimpleContentGL12502", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201701 }, std::vector<std::uint32_t>{ 2104901 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62502000, 62502001, 62502002, 62502003, 62502004, 62502005, 62502006 }, std::vector<std::uint32_t>{ 62502007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1675.04, 30.502, -1207.635, 15.0, 62502008 }, Marker{ 1, 151, 1517.058, 26.227, -1127.508, 15.0, 62502009 }, Marker{ 2, 151, 1680.04, 30.502, -1202.635, 15.0, 62502010 } } },
        Placement{ 12503, "SimpleContentGL12503", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204504 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62503000, 62503001, 62503002, 62503003, 62503004, 62503005, 62503006, 62503007, 62503008, 62503009, 62503010, 62503011, 62503012, 62503013, 62503014, 62503015, 62503016, 62503017, 62503018, 62503019, 62503020, 62503021, 62503022, 62503023, 62503024, 62503025, 62503026, 62503027, 62503028 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1931.97, 22.519, -564.578, 15.0, 62503029 }, Marker{ 1, 151, 1920.026, 20.001, -735.489, 15.0, 62503030 }, Marker{ 2, 151, 1741.545, 36.325, -511.252, 15.0, 62503031 } } },
        Placement{ 12504, "SimpleContentGL12504", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201302 }, std::vector<std::uint32_t>{ 2201302 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62504000, 62504001, 62504002, 62504003, 62504004, 62504005 }, std::vector<std::uint32_t>{ 62504006, 62504007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1473.683, 22.974, -831.03, 15.0, 62504008 }, Marker{ 1, 151, 1539.485, 19.462, -708.428, 15.0, 62504009 }, Marker{ 2, 151, 1478.683, 22.974, -826.03, 15.0, 62504010 } } },
        Placement{ 12505, "SimpleContentGL12505", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62505000, 62505001, 62505002, 62505003, 62505004, 62505005, 62505006, 62505007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1853.034, 15.964, -646.447, 15.0, 62505008 }, Marker{ 1, 151, 1543.085, 20.541, -751.046, 15.0, 62505009 }, Marker{ 2, 151, 1554.164, 20.913, -760.353, 15.0, 62505010 } } },
        Placement{ 12506, "SimpleContentGL12506", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1572.596, 19.583, -765.345, 15.0, 62506000 }, Marker{ 1, 151, 1474.102, 20.066, -929.943, 15.0, 62506001 }, Marker{ 2, 151, 1720.95, 25.919, -705.357, 15.0, 62506002 } } },
        Placement{ 12507, "SimpleContentGL12507", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1383.433, 31.819, -1280.783, 15.0, 62507000 }, Marker{ 1, 151, 1393.433, 31.819, -1280.783, 15.0, 62507001 }, Marker{ 2, 151, 1388.433, 31.819, -1275.783, 15.0, 62507002 } } },
        Placement{ 12508, "SimpleContentGL12508", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202706 }, std::vector<std::uint32_t>{ 2210001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{ 62508000 }, std::vector<std::uint32_t>{ 62508001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 2014.775, 20.382, -816.041, 15.0, 62508002 }, Marker{ 1, 151, 2024.775, 20.382, -816.041, 15.0, 62508003 }, Marker{ 2, 151, 2019.775, 20.382, -811.041, 15.0, 62508004 } } },
        Placement{ 12509, "SimpleContentGL12509", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2207606 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 62509000, 62509001, 62509002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1855.547, 15.285, -639.876, 15.0, 62509003 }, Marker{ 1, 151, 1989.691, 20.343, -828.141, 15.0, 62509004 }, Marker{ 2, 151, 1860.547, 15.285, -634.876, 15.0, 62509005 } } },
        Placement{ 12510, "SimpleContentGL12510", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62510000, 62510001, 62510002, 62510003, 62510004, 62510005, 62510006, 62510007, 62510008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62510009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62510010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62510011 } } },
        Placement{ 12511, "SimpleContentGL12511", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62511000, 62511001, 62511002, 62511003, 62511004, 62511005, 62511006, 62511007, 62511008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62511009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62511010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62511011 } } },
        Placement{ 12512, "SimpleContentGL12512", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62512000, 62512001, 62512002, 62512003, 62512004, 62512005, 62512006, 62512007, 62512008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62512009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62512010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62512011 } } },
        Placement{ 12513, "SimpleContentGL12513", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62513000, 62513001, 62513002, 62513003, 62513004, 62513005, 62513006, 62513007, 62513008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62513009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62513010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62513011 } } },
        Placement{ 12514, "SimpleContentGL12514", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62514000, 62514001, 62514002, 62514003, 62514004, 62514005, 62514006, 62514007, 62514008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62514009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62514010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62514011 } } },
        Placement{ 12515, "SimpleContentGL12515", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62515000, 62515001, 62515002, 62515003, 62515004, 62515005, 62515006, 62515007, 62515008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1698.0, 20.0, -862.0, 15.0, 62515009 }, Marker{ 1, 151, 1706.0, 20.0, -862.0, 15.0, 62515010 }, Marker{ 2, 151, 1702.0, 20.0, -857.0, 15.0, 62515011 } } },
        Placement{ 5232, "SimpleContentGL5232", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2960, 1200057, 3, 1702.0, 20.0, -862.0, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1702.0, 20.0, -862.0, 4.0, 55232011 }, Marker{ 1, 151, 1710.0, 20.0, -862.0, 4.0, 55232012 }, Marker{ 2, 151, 1702.0, 20.0, -854.0, 4.0, 55232013 } } },
        Placement{ 5234, "SimpleContentGL5234", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2961, 1200057, 0, 1702.0, 20.0, -862.0, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 151, 1702.0, 20.0, -862.0, 4.0, 55234011 }, Marker{ 1, 151, 1710.0, 20.0, -862.0, 4.0, 55234012 }, Marker{ 2, 151, 1702.0, 20.0, -854.0, 4.0, 55234013 } } },
        Placement{ 1002, "SimpleContentGL1002", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1147.63, 44.69, -677.8, 15.0, 64002010 }, Marker{ 1, 130, 1157.63, 44.69, -677.8, 15.0, 64002011 }, Marker{ 2, 130, 1152.63, 44.69, -672.8, 15.0, 64002012 } } },
        Placement{ 10861, "SimpleContentGL10861", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60861000, 60861001, 60861002, 60861003, 60861004, 60861005, 60861006, 60861007, 60861008, 60861009, 60861010 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1267.727, 52.346, -1033.691, 15.0, 60861011 }, Marker{ 1, 130, 1518.744, 45.803, -1092.344, 15.0, 60861012 }, Marker{ 2, 130, 1272.727, 52.346, -1028.691, 15.0, 60861013 } } },
        Placement{ 10862, "SimpleContentGL10862", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203902 }, std::vector<std::uint32_t>{ 2205602 }, std::vector<std::uint32_t>{ 2205304 }, std::vector<std::uint32_t>{ 2203903 } }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 60862000, 60862001, 60862002 }, std::vector<std::uint32_t>{ 60862003, 60862004, 60862005 }, std::vector<std::uint32_t>{ 60862006, 60862007, 60862008 }, std::vector<std::uint32_t>{ 60862009, 60862010 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1272.694, 54.339, -1017.77, 15.0, 60862011 }, Marker{ 1, 130, 1229.42, 50.03, -1075.316, 15.0, 60862012 }, Marker{ 2, 130, 1228.95, 52.887, -1144.096, 15.0, 60862013 } } },
        Placement{ 10863, "SimpleContentGL10863", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280101, 2280103, 2280105 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60863003, 60863004, 60863005, 60863006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1146.28, 46.116, -753.401, 15.0, 60863000 }, Marker{ 1, 130, 1156.28, 46.116, -753.401, 15.0, 60863001 }, Marker{ 2, 130, 1151.28, 46.116, -748.401, 15.0, 60863002 } } },
        Placement{ 10864, "SimpleContentGL10864", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202709, 2103901, 2203908 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60864003, 60864004, 60864005, 60864006, 60864007, 60864008, 60864009, 60864010, 60864011, 60864012, 60864013, 60864014 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 753.58, 47.403, -791.951, 15.0, 60864000 }, Marker{ 1, 130, 763.58, 47.403, -791.951, 15.0, 60864001 }, Marker{ 2, 130, 758.58, 47.403, -786.951, 15.0, 60864002 } } },
        Placement{ 10865, "SimpleContentGL10865", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2100516 }, std::vector<std::uint32_t>{ 2100516 }, std::vector<std::uint32_t>{ 2100516 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60865000, 60865001 }, std::vector<std::uint32_t>{ 60865002, 60865003 }, std::vector<std::uint32_t>{ 60865006, 60865007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 945.241, 25.962, -1118.883, 15.0, 60865012 }, Marker{ 1, 130, 940.416, 28.647, -1127.501, 15.0, 60865013 }, Marker{ 2, 130, 998.919, 43.146, -1181.75, 15.0, 60865014 } } },
        Placement{ 10866, "SimpleContentGL10866", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60866000, 60866001, 60866002, 60866003, 60866007, 60866008, 60866009, 60866010, 60866011, 60866012 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1291.989, 53.593, -1006.954, 15.0, 60866004 }, Marker{ 1, 130, 1313.113, 56.036, -992.957, 15.0, 60866005 }, Marker{ 2, 130, 1310.608, 55.618, -1005.394, 15.0, 60866006 } } },
        Placement{ 10867, "SimpleContentGL10867", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60867000, 60867001, 60867002, 60867003, 60867007, 60867008, 60867009, 60867010, 60867011, 60867012 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1216.584, 46.048, -1072.273, 15.0, 60867004 }, Marker{ 1, 130, 1203.061, 45.225, -1082.259, 15.0, 60867005 }, Marker{ 2, 130, 1218.354, 44.212, -1058.965, 15.0, 60867006 } } },
        Placement{ 10868, "SimpleContentGL10868", ObjectiveMode::KillAndCollect, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60868000, 60868001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::vector<MixedItemDrop>{ MixedItemDrop{ 0, 60868000, 0, 12000101, 1 } }, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60868002 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60868003 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60868004 } } },
        Placement{ 10869, "SimpleContentGL10869", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60869000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60869001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60869002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60869003 } } },
        Placement{ 10870, "SimpleContentGL10870", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60870000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60870001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60870002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60870003 } } },
        Placement{ 10871, "SimpleContentGL10871", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60871000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60871001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60871002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60871003 } } },
        Placement{ 10872, "SimpleContentGL10872", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60872000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60872001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60872002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60872003 } } },
        Placement{ 10873, "SimpleContentGL10873", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60873000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60873001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60873002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60873003 } } },
        Placement{ 10874, "SimpleContentGL10874", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60874000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60874001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60874002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60874003 } } },
        Placement{ 10875, "SimpleContentGL10875", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2102601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60875000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1118.29, 45.7, -928.69, 15.0, 60875001 }, Marker{ 1, 130, 1128.29, 45.7, -928.69, 15.0, 60875002 }, Marker{ 2, 130, 1123.29, 45.7, -923.69, 15.0, 60875003 } } },
        Placement{ 10941, "SimpleContentGL10941", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205710 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60941000, 60941001, 60941002, 60941003, 60941004, 60941005, 60941006, 60941007, 60941008, 60941009, 60941010, 60941011 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1620.0, 60.3, -452.0, 15.0, 60941012 }, Marker{ 1, 130, 1636.0, 60.3, -452.0, 15.0, 60941013 }, Marker{ 2, 130, 1628.0, 60.3, -441.0, 15.0, 60941014 } } },
        Placement{ 10942, "SimpleContentGL10942", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204210 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10021 }, AimGroups{ std::vector<std::uint32_t>{ 60942000, 60942001, 60942002, 60942003, 60942004, 60942005, 60942006, 60942007, 60942008, 60942009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1620.0, 60.3, -452.0, 15.0, 60942010 }, Marker{ 1, 130, 1636.0, 60.3, -452.0, 15.0, 60942011 }, Marker{ 2, 130, 1628.0, 60.3, -441.0, 15.0, 60942012 } } },
        Placement{ 10943, "SimpleContentGL10943", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204021 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60943000, 60943001, 60943002, 60943003, 60943004, 60943005, 60943006, 60943007, 60943008, 60943009, 60943010 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1620.0, 60.3, -452.0, 15.0, 60943011 }, Marker{ 1, 130, 1636.0, 60.3, -452.0, 15.0, 60943012 }, Marker{ 2, 130, 1628.0, 60.3, -441.0, 15.0, 60943013 } } },
        Placement{ 10945, "SimpleContentGL10945", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60945000, 60945001, 60945002, 60945003, 60945004, 60945005, 60945006, 60945007, 60945008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1624.0, 60.3, -449.0, 15.0, 60945009 }, Marker{ 1, 130, 1632.0, 60.3, -449.0, 15.0, 60945010 }, Marker{ 2, 130, 1628.0, 60.3, -444.0, 15.0, 60945011 } } },
        Placement{ 10946, "SimpleContentGL10946", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60946000, 60946001, 60946002, 60946003, 60946004, 60946005, 60946006, 60946007, 60946008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1624.0, 60.3, -449.0, 15.0, 60946009 }, Marker{ 1, 130, 1632.0, 60.3, -449.0, 15.0, 60946010 }, Marker{ 2, 130, 1628.0, 60.3, -444.0, 15.0, 60946011 } } },
        Placement{ 10947, "SimpleContentGL10947", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60947000, 60947001, 60947002, 60947003, 60947004, 60947005, 60947006, 60947007, 60947008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1624.0, 60.3, -449.0, 15.0, 60947009 }, Marker{ 1, 130, 1632.0, 60.3, -449.0, 15.0, 60947010 }, Marker{ 2, 130, 1628.0, 60.3, -444.0, 15.0, 60947011 } } },
        Placement{ 10948, "SimpleContentGL10948", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60948000, 60948001, 60948002, 60948003, 60948004, 60948005, 60948006, 60948007, 60948008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1624.0, 60.3, -449.0, 15.0, 60948009 }, Marker{ 1, 130, 1632.0, 60.3, -449.0, 15.0, 60948010 }, Marker{ 2, 130, 1628.0, 60.3, -444.0, 15.0, 60948011 } } },
        Placement{ 1102, "SimpleContentGL1102", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280108 }, std::vector<std::uint32_t>{ 2201401 }, std::vector<std::uint32_t>{ 2201402 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1336.45, 46.0, -765.11, 15.0, 64102012 }, Marker{ 1, 130, 1346.45, 46.0, -765.11, 15.0, 64102013 }, Marker{ 2, 130, 1341.45, 46.0, -760.11, 15.0, 64102014 } } },
        Placement{ 11021, "SimpleContentGL11021", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206209 }, std::vector<std::uint32_t>{ 2201704 }, std::vector<std::uint32_t>{ 2103401 }, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61021000, 61021001 }, std::vector<std::uint32_t>{ 61021002, 61021003, 61021004 }, std::vector<std::uint32_t>{ 61021005, 61021006 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1514.0, 1.7, -672.0, 15.0, 61021007 }, Marker{ 1, 130, 1530.0, 1.7, -672.0, 15.0, 61021008 }, Marker{ 2, 130, 1522.0, 1.7, -661.0, 15.0, 61021009 } } },
        Placement{ 11022, "SimpleContentGL11022", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203104 }, std::vector<std::uint32_t>{ 2203302 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61022000, 61022001, 61022002, 61022003 }, std::vector<std::uint32_t>{ 61022004, 61022005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1514.0, 1.7, -672.0, 15.0, 61022006 }, Marker{ 1, 130, 1530.0, 1.7, -672.0, 15.0, 61022007 }, Marker{ 2, 130, 1522.0, 1.7, -661.0, 15.0, 61022008 } } },
        Placement{ 11023, "SimpleContentGL11023", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202608 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61023000, 61023001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1514.0, 1.7, -672.0, 15.0, 61023002 }, Marker{ 1, 130, 1530.0, 1.7, -672.0, 15.0, 61023003 }, Marker{ 2, 130, 1522.0, 1.7, -661.0, 15.0, 61023004 } } },
        Placement{ 11024, "SimpleContentGL11024", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61024000, 61024001, 61024002, 61024003, 61024004, 61024005, 61024006, 61024007, 61024008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1518.0, 1.7, -669.0, 15.0, 61024009 }, Marker{ 1, 130, 1526.0, 1.7, -669.0, 15.0, 61024010 }, Marker{ 2, 130, 1522.0, 1.7, -664.0, 15.0, 61024011 } } },
        Placement{ 11025, "SimpleContentGL11025", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61025000, 61025001, 61025002, 61025003, 61025004, 61025005, 61025006, 61025007, 61025008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1518.0, 1.7, -669.0, 15.0, 61025009 }, Marker{ 1, 130, 1526.0, 1.7, -669.0, 15.0, 61025010 }, Marker{ 2, 130, 1522.0, 1.7, -664.0, 15.0, 61025011 } } },
        Placement{ 11026, "SimpleContentGL11026", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61026000, 61026001, 61026002, 61026003, 61026004, 61026005, 61026006, 61026007, 61026008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1518.0, 1.7, -669.0, 15.0, 61026009 }, Marker{ 1, 130, 1526.0, 1.7, -669.0, 15.0, 61026010 }, Marker{ 2, 130, 1522.0, 1.7, -664.0, 15.0, 61026011 } } },
        Placement{ 11027, "SimpleContentGL11027", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61027000, 61027001, 61027002, 61027003, 61027004, 61027005, 61027006, 61027007, 61027008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1518.0, 1.7, -669.0, 15.0, 61027009 }, Marker{ 1, 130, 1526.0, 1.7, -669.0, 15.0, 61027010 }, Marker{ 2, 130, 1522.0, 1.7, -664.0, 15.0, 61027011 } } },
        Placement{ 11028, "SimpleContentGL11028", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61028000, 61028001, 61028002, 61028003, 61028004, 61028005, 61028006, 61028007, 61028008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1518.0, 1.7, -669.0, 15.0, 61028009 }, Marker{ 1, 130, 1526.0, 1.7, -669.0, 15.0, 61028010 }, Marker{ 2, 130, 1522.0, 1.7, -664.0, 15.0, 61028011 } } },
        Placement{ 1111, "SimpleContentGL1111", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 64111000, 64111001, 64111002, 64111003, 64111004, 64111005, 64111006, 64111007, 64111008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1256.16, 0.98, -757.83, 15.0, 64111009 }, Marker{ 1, 130, 1266.16, 0.98, -757.83, 15.0, 64111010 }, Marker{ 2, 130, 1261.16, 0.98, -752.83, 15.0, 64111011 } } },
        Placement{ 1112, "SimpleContentGL1112", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202707 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 64112000, 64112001, 64112002, 64112003, 64112004, 64112005, 64112006, 64112007, 64112008, 64112012, 64112013, 64112014, 64112015, 64112016, 64112017, 64112018, 64112019, 64112020, 64112021, 64112022 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1110.16, 46.73, -711.68, 15.0, 64112009 }, Marker{ 1, 130, 1120.16, 46.73, -711.68, 15.0, 64112010 }, Marker{ 2, 130, 1115.16, 46.73, -706.68, 15.0, 64112011 } } },
        Placement{ 1113, "SimpleContentGL1113", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280111 }, std::vector<std::uint32_t>{ 2200801 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, AimGroups{ std::vector<std::uint32_t>{ 64113001 }, std::vector<std::uint32_t>{ 64113000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1170.152, 51.775, -1132.258, 15.0, 64113002 }, Marker{ 1, 130, 1175.642, 50.003, -1124.164, 15.0, 64113003 }, Marker{ 2, 130, 1166.351, 53.056, -1136.235, 15.0, 64113004 } } },
        Placement{ 1114, "SimpleContentGL1114", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203505 }, std::vector<std::uint32_t>{ 2203504 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12010 }, AimGroups{ std::vector<std::uint32_t>{ 64114000, 64114001, 64114002, 64114003, 64114004 }, std::vector<std::uint32_t>{ 64114005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1581.543, 39.955, -665.514, 15.0, 64114006 }, Marker{ 1, 130, 1578.568, 40.798, -664.651, 15.0, 64114007 }, Marker{ 2, 130, 1585.261, 43.953, -648.319, 15.0, 64114008 } } },
        Placement{ 1116, "SimpleContentGL1116", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280195 }, std::vector<std::uint32_t>{ 2280194 }, std::vector<std::uint32_t>{ 2203203 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12009 }, AimGroups{ std::vector<std::uint32_t>{ 64116000, 64116001, 64116002, 64116003, 64116004, 64116005 }, std::vector<std::uint32_t>{ 64116006 }, std::vector<std::uint32_t>{ 64116007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1469.884, 45.444, -591.88, 15.0, 64116008 }, Marker{ 1, 130, 1463.246, 45.525, -576.76, 15.0, 64116009 }, Marker{ 2, 130, 1474.884, 45.444, -586.88, 15.0, 64116010 } } },
        Placement{ 3232, "SimpleContentGL3232", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2942, 1200052, 3, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53232011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53232012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53232013 } } },
        Placement{ 3235, "SimpleContentGL3235", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2943, 1200052, 0, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53235011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53235012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53235013 } } },
        Placement{ 3432, "SimpleContentGL3432", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2944, 1200054, 3, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53432011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53432012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53432013 } } },
        Placement{ 3435, "SimpleContentGL3435", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2945, 1200054, 0, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53435011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53435012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53435013 } } },
        Placement{ 3632, "SimpleContentGL3632", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2946, 1200057, 3, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53632011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53632012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53632013 } } },
        Placement{ 3635, "SimpleContentGL3635", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2947, 1200057, 0, 1122.79, 45.7, -928.69, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 130, 1122.79, 45.7, -928.69, 4.0, 53635011 }, Marker{ 1, 130, 1130.79, 45.7, -928.69, 4.0, 53635012 }, Marker{ 2, 130, 1122.79, 45.7, -920.69, 4.0, 53635013 } } },
        Placement{ 11641, "SimpleContentGL11641", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205501 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61641000, 61641001, 61641002, 61641003, 61641004, 61641005, 61641006, 61641007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1275.201, 295.894, -698.232, 15.0, 61641008 }, Marker{ 1, 171, 1228.292, 280.293, -829.839, 15.0, 61641009 }, Marker{ 2, 171, 1287.45, 279.409, -940.275, 15.0, 61641010 } } },
        Placement{ 11642, "SimpleContentGL11642", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205308 }, std::vector<std::uint32_t>{ 2205304 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61642000, 61642001, 61642002, 61642003, 61642004, 61642005 }, std::vector<std::uint32_t>{ 61642006, 61642007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1087.545, 251.833, -701.186, 15.0, 61642008 }, Marker{ 1, 171, 1091.53, 248.221, -702.436, 15.0, 61642009 }, Marker{ 2, 171, 1092.535, 248.612, -680.192, 15.0, 61642010 } } },
        Placement{ 11643, "SimpleContentGL11643", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202102, 2206201 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61643003, 61643004, 61643005, 61643006, 61643007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61643000 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61643001 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61643002 } } },
        Placement{ 11644, "SimpleContentGL11644", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205501 }, std::vector<std::uint32_t>{ 2205501 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61644000, 61644001, 61644002, 61644003, 61644004, 61644005 }, std::vector<std::uint32_t>{ 61644006, 61644007, 61644008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1338.23, 265.806, -488.707, 15.0, 61644015 }, Marker{ 1, 171, 1392.577, 264.118, -506.173, 15.0, 61644016 }, Marker{ 2, 171, 1349.969, 264.446, -468.283, 15.0, 61644017 } } },
        Placement{ 11645, "SimpleContentGL11645", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206202 }, std::vector<std::uint32_t>{ 2206202 }, std::vector<std::uint32_t>{ 2206202 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61645000, 61645001, 61645002, 61645003 }, std::vector<std::uint32_t>{ 61645004, 61645005 }, std::vector<std::uint32_t>{ 61645010, 61645011 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1137.149, 263.372, -630.389, 15.0, 61645018 }, Marker{ 1, 171, 1179.017, 263.828, -606.543, 15.0, 61645019 }, Marker{ 2, 171, 1187.135, 263.783, -592.912, 15.0, 61645020 } } },
        Placement{ 11646, "SimpleContentGL11646", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204009 }, std::vector<std::uint32_t>{ 2205704 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61646000, 61646001, 61646002, 61646003, 61646004, 61646005 }, std::vector<std::uint32_t>{ 61646006, 61646007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1159.237, 279.457, -526.473, 15.0, 61646008 }, Marker{ 1, 171, 1089.487, 279.705, -440.848, 15.0, 61646009 }, Marker{ 2, 171, 1135.948, 279.893, -491.796, 15.0, 61646010 } } },
        Placement{ 11647, "SimpleContentGL11647", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202102 }, std::vector<std::uint32_t>{ 2202102 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61647000, 61647001, 61647002, 61647003, 61647004, 61647005 }, std::vector<std::uint32_t>{ 61647006, 61647007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1301.236, 267.432, -481.364, 15.0, 61647014 }, Marker{ 1, 171, 1403.447, 264.657, -490.081, 15.0, 61647015 }, Marker{ 2, 171, 1319.751, 266.712, -476.671, 15.0, 61647016 } } },
        Placement{ 11648, "SimpleContentGL11648", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202001 }, std::vector<std::uint32_t>{ 2202001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61648000, 61648001, 61648002, 61648003, 61648004, 61648005 }, std::vector<std::uint32_t>{ 61648006, 61648007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1268.297, 295.285, -711.81, 15.0, 61648014 }, Marker{ 1, 171, 1236.743, 281.553, -782.287, 15.0, 61648015 }, Marker{ 2, 171, 1273.297, 295.285, -706.81, 15.0, 61648016 } } },
        Placement{ 11649, "SimpleContentGL11649", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61649000, 61649001, 61649002, 61649003, 61649004, 61649005, 61649006, 61649007, 61649008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61649009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61649010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61649011 } } },
        Placement{ 11650, "SimpleContentGL11650", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61650000, 61650001, 61650002, 61650003, 61650004, 61650005, 61650006, 61650007, 61650008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61650009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61650010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61650011 } } },
        Placement{ 11651, "SimpleContentGL11651", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61651000, 61651001, 61651002, 61651003, 61651004, 61651005, 61651006, 61651007, 61651008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61651009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61651010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61651011 } } },
        Placement{ 11652, "SimpleContentGL11652", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61652000, 61652001, 61652002, 61652003, 61652004, 61652005, 61652006, 61652007, 61652008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61652009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61652010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61652011 } } },
        Placement{ 11653, "SimpleContentGL11653", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61653000, 61653001, 61653002, 61653003, 61653004, 61653005, 61653006, 61653007, 61653008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61653009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61653010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61653011 } } },
        Placement{ 11654, "SimpleContentGL11654", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61654000, 61654001, 61654002, 61654003, 61654004, 61654005, 61654006, 61654007, 61654008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61654009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61654010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61654011 } } },
        Placement{ 11655, "SimpleContentGL11655", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280033 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61655000, 61655001, 61655002, 61655003, 61655004, 61655005, 61655006, 61655007, 61655008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1245.9, 264.0, -544.2, 15.0, 61655009 }, Marker{ 1, 171, 1255.9, 264.0, -544.2, 15.0, 61655010 }, Marker{ 2, 171, 1250.9, 264.0, -539.2, 15.0, 61655011 } } },
        Placement{ 11701, "SimpleContentGL11701", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1255.355, 257.886, -160.777, 15.0, 61701005 }, Marker{ 1, 171, 1265.355, 257.886, -160.777, 15.0, 61701006 }, Marker{ 2, 171, 1260.355, 257.886, -155.777, 15.0, 61701007 } } },
        Placement{ 11702, "SimpleContentGL11702", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201414 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61702000, 61702001, 61702002, 61702003, 61702004, 61702005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1268.814, 262.399, -365.561, 15.0, 61702006 }, Marker{ 1, 171, 1259.416, 256.645, -185.186, 15.0, 61702007 }, Marker{ 2, 171, 1449.833, 254.379, -367.746, 15.0, 61702008 } } },
        Placement{ 11703, "SimpleContentGL11703", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280117, 2280120 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61703000, 61703001, 61703002, 61703003, 61703004, 61703005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1677.058, 250.013, 98.539, 15.0, 61703006 }, Marker{ 1, 171, 1507.32, 259.622, 36.611, 15.0, 61703007 }, Marker{ 2, 171, 1832.34, 249.013, 11.078, 15.0, 61703008 } } },
        Placement{ 11704, "SimpleContentGL11704", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61704000, 61704001, 61704002 }, std::vector<std::uint32_t>{ 61704003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1803.065, 287.868, -642.699, 15.0, 61704004 }, Marker{ 1, 171, 1793.04, 272.077, -698.376, 15.0, 61704005 }, Marker{ 2, 171, 1832.108, 287.851, -633.256, 15.0, 61704006 } } },
        Placement{ 11705, "SimpleContentGL11705", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2204802 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61705000, 61705002, 61705004, 61705006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 61705001, 61705003, 61705005, 61705007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1548.8, 256.38, -1.954, 15.0, 61705008 }, Marker{ 1, 171, 1299.362, 259.544, -76.093, 15.0, 61705009 }, Marker{ 2, 171, 1526.473, 256.409, -7.006, 15.0, 61705010 } } },
        Placement{ 11706, "SimpleContentGL11706", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1388.88, 296.567, -579.847, 15.0, 61706000 }, Marker{ 1, 171, 1340.375, 263.912, -760.331, 15.0, 61706001 }, Marker{ 2, 171, 1468.13, 276.327, -802.6, 15.0, 61706002 } } },
        Placement{ 11707, "SimpleContentGL11707", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 61707000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1526.416, 255.657, -0.204, 15.0, 61707001 }, Marker{ 1, 171, 1419.94, 257.978, -96.681, 15.0, 61707002 }, Marker{ 2, 171, 1353.052, 256.503, -270.958, 15.0, 61707003 } } },
        Placement{ 11708, "SimpleContentGL11708", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201803 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 61708000, 61708001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1452.007, 257.324, -213.026, 15.0, 61708002 }, Marker{ 1, 171, 1474.568, 256.657, -22.72, 15.0, 61708003 }, Marker{ 2, 171, 1440.592, 253.409, -374.442, 15.0, 61708004 } } },
        Placement{ 11709, "SimpleContentGL11709", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205607 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10071 }, AimGroups{ std::vector<std::uint32_t>{ 61709000, 61709001, 61709002, 61709003, 61709004, 61709005, 61709006, 61709007, 61709008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1095.514, 248.267, -270.389, 15.0, 61709009 }, Marker{ 1, 171, 1264.211, 256.809, -182.886, 15.0, 61709010 }, Marker{ 2, 171, 1121.053, 251.457, -51.079, 15.0, 61709011 } } },
        Placement{ 4016, "SimpleContentGL4016", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 985, 1200052, 3, 1286.614, 264.857, -517.485, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1286.614, 264.857, -517.485, 4.0, 54016011 }, Marker{ 1, 171, 1294.614, 264.857, -517.485, 4.0, 54016012 }, Marker{ 2, 171, 1286.614, 264.857, -509.485, 4.0, 54016013 } } },
        Placement{ 4019, "SimpleContentGL4019", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 985, 1200052, 0, 1286.614, 264.857, -517.485, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1286.614, 264.857, -517.485, 4.0, 54019011 }, Marker{ 1, 171, 1294.614, 264.857, -517.485, 4.0, 54019012 }, Marker{ 2, 171, 1286.614, 264.857, -509.485, 4.0, 54019013 } } },
        Placement{ 4064, "SimpleContentGL4064", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1010, 1200052, 3, 1447.241, 254.859, -373.562, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1447.241, 254.859, -373.562, 4.0, 54064011 }, Marker{ 1, 171, 1455.241, 254.859, -373.562, 4.0, 54064012 }, Marker{ 2, 171, 1447.241, 254.859, -365.562, 4.0, 54064013 } } },
        Placement{ 4066, "SimpleContentGL4066", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1010, 1200052, 0, 1447.241, 254.859, -373.562, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1447.241, 254.859, -373.562, 4.0, 54066011 }, Marker{ 1, 171, 1455.241, 254.859, -373.562, 4.0, 54066012 }, Marker{ 2, 171, 1447.241, 254.859, -365.562, 4.0, 54066013 } } },
        Placement{ 4216, "SimpleContentGL4216", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 982, 1200054, 3, 1223.188, 265.37, -531.562, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1223.188, 265.37, -531.562, 4.0, 54216011 }, Marker{ 1, 171, 1231.188, 265.37, -531.562, 4.0, 54216012 }, Marker{ 2, 171, 1223.188, 265.37, -523.562, 4.0, 54216013 } } },
        Placement{ 4219, "SimpleContentGL4219", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 982, 1200054, 0, 1223.188, 265.37, -531.562, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1223.188, 265.37, -531.562, 4.0, 54219011 }, Marker{ 1, 171, 1231.188, 265.37, -531.562, 4.0, 54219012 }, Marker{ 2, 171, 1223.188, 265.37, -523.562, 4.0, 54219013 } } },
        Placement{ 4264, "SimpleContentGL4264", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1013, 1200054, 3, 1500.13, 256.478, -403.402, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1500.13, 256.478, -403.402, 4.0, 54264011 }, Marker{ 1, 171, 1508.13, 256.478, -403.402, 4.0, 54264012 }, Marker{ 2, 171, 1500.13, 256.478, -395.402, 4.0, 54264013 } } },
        Placement{ 4266, "SimpleContentGL4266", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1013, 1200054, 0, 1500.13, 256.478, -403.402, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1500.13, 256.478, -403.402, 4.0, 54266011 }, Marker{ 1, 171, 1508.13, 256.478, -403.402, 4.0, 54266012 }, Marker{ 2, 171, 1500.13, 256.478, -395.402, 4.0, 54266013 } } },
        Placement{ 4416, "SimpleContentGL4416", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1251, 1200057, 3, 1030.394, 250.55, -264.527, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1030.394, 250.55, -264.527, 4.0, 54416011 }, Marker{ 1, 171, 1038.394, 250.55, -264.527, 4.0, 54416012 }, Marker{ 2, 171, 1030.394, 250.55, -256.527, 4.0, 54416013 } } },
        Placement{ 4419, "SimpleContentGL4419", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1251, 1200057, 0, 1030.394, 250.55, -264.527, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1030.394, 250.55, -264.527, 4.0, 54419011 }, Marker{ 1, 171, 1038.394, 250.55, -264.527, 4.0, 54419012 }, Marker{ 2, 171, 1030.394, 250.55, -256.527, 4.0, 54419013 } } },
        Placement{ 4432, "SimpleContentGL4432", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1187, 1200057, 3, 1479.379, 258.602, 56.666, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1479.379, 258.602, 56.666, 4.0, 54432011 }, Marker{ 1, 171, 1487.379, 258.602, 56.666, 4.0, 54432012 }, Marker{ 2, 171, 1479.379, 258.602, 64.666, 4.0, 54432013 } } },
        Placement{ 4435, "SimpleContentGL4435", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1187, 1200057, 0, 1479.379, 258.602, 56.666, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 171, 1479.379, 258.602, 56.666, 4.0, 54435011 }, Marker{ 1, 171, 1487.379, 258.602, 56.666, 4.0, 54435012 }, Marker{ 2, 171, 1479.379, 258.602, 64.666, 4.0, 54435013 } } },
        Placement{ 10, "SimpleContentGL10", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50010000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50010001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50010002 } } },
        Placement{ 1004, "SimpleContentGL1004", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 633.24, 42.18, -157.13, 15.0, 64004012 }, Marker{ 1, 128, 643.24, 42.18, -157.13, 15.0, 64004013 }, Marker{ 2, 128, 638.24, 42.18, -152.13, 15.0, 64004014 } } },
        Placement{ 1006, "SimpleContentGL1006", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280203 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 64006000, 64006001, 64006002, 64006003, 64006004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 663.97, 60.19, 129.09, 15.0, 64006005 }, Marker{ 1, 128, 673.97, 60.19, 129.09, 15.0, 64006006 }, Marker{ 2, 128, 668.97, 60.19, 134.09, 15.0, 64006007 } } },
        Placement{ 10801, "SimpleContentGL10801", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 44.906, 43.487, 74.174, 15.0, 60801003 }, Marker{ 1, 128, 54.906, 43.487, 74.174, 15.0, 60801004 }, Marker{ 2, 128, 49.906, 43.487, 79.174, 15.0, 60801005 } } },
        Placement{ 10802, "SimpleContentGL10802", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60802003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60802004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60802005 } } },
        Placement{ 10821, "SimpleContentGL10821", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205701 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60821000, 60821001, 60821002, 60821003, 60821004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 80.455, 40.825, -20.387, 15.0, 60821005 }, Marker{ 1, 128, 90.455, 40.825, -20.387, 15.0, 60821006 }, Marker{ 2, 128, 85.455, 40.825, -15.387, 15.0, 60821007 } } },
        Placement{ 10822, "SimpleContentGL10822", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2206002 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60822000, 60822001, 60822002, 60822003, 60822004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -159.664, 60.453, 37.521, 15.0, 60822005 }, Marker{ 1, 128, -79.835, 53.309, 18.115, 15.0, 60822006 }, Marker{ 2, 128, -154.664, 60.453, 42.521, 15.0, 60822007 } } },
        Placement{ 10823, "SimpleContentGL10823", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60823000, 60823001, 60823002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60823003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60823004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60823005 } } },
        Placement{ 10824, "SimpleContentGL10824", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2206201 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60824000, 60824001, 60824002, 60824003, 60824004, 60824005, 60824006, 60824007, 60824008, 60824009, 60824010, 60824011, 60824012, 60824013, 60824014, 60824015, 60824016, 60824017, 60824018, 60824019 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 18.97, 45.83, -41.47, 15.0, 60824020 }, Marker{ 1, 128, 34.97, 45.83, -41.47, 15.0, 60824021 }, Marker{ 2, 128, 26.97, 45.83, -28.47, 15.0, 60824022 } } },
        Placement{ 10825, "SimpleContentGL10825", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204001 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60825000, 60825001, 60825002, 60825003, 60825004, 60825005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -158.487, 24.591, -113.493, 15.0, 60825006 }, Marker{ 1, 128, -148.487, 24.591, -113.493, 15.0, 60825007 }, Marker{ 2, 128, -153.487, 24.591, -108.493, 15.0, 60825008 } } },
        Placement{ 10826, "SimpleContentGL10826", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2203901 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60826000, 60826001, 60826002, 60826003, 60826004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -158.487, 24.591, -113.493, 15.0, 60826005 }, Marker{ 1, 128, -148.487, 24.591, -113.493, 15.0, 60826006 }, Marker{ 2, 128, -153.487, 24.591, -108.493, 15.0, 60826007 } } },
        Placement{ 10827, "SimpleContentGL10827", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 60827000, 60827001, 60827002, 60827003, 60827004, 60827005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 23.332, 40.57, 90.87, 15.0, 60827006 }, Marker{ 1, 128, 70.979, 45.758, 179.169, 15.0, 60827007 }, Marker{ 2, 128, 28.332, 40.57, 95.87, 15.0, 60827008 } } },
        Placement{ 10828, "SimpleContentGL10828", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60828000, 60828001, 60828002, 60828003, 60828004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 95.371, 38.904, 4.418, 15.0, 60828005 }, Marker{ 1, 128, 105.371, 38.904, 4.418, 15.0, 60828006 }, Marker{ 2, 128, 100.371, 38.904, 9.418, 15.0, 60828007 } } },
        Placement{ 10829, "SimpleContentGL10829", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60829003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60829004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60829005 } } },
        Placement{ 10830, "SimpleContentGL10830", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60830003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60830004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60830005 } } },
        Placement{ 10831, "SimpleContentGL10831", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60831003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60831004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60831005 } } },
        Placement{ 10832, "SimpleContentGL10832", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60832003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60832004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60832005 } } },
        Placement{ 10833, "SimpleContentGL10833", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60833003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60833004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60833005 } } },
        Placement{ 10834, "SimpleContentGL10834", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60834003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60834004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60834005 } } },
        Placement{ 10835, "SimpleContentGL10835", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2204101 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 60835003 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 60835004 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 60835005 } } },
        Placement{ 10841, "SimpleContentGL10841", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202304 }, std::vector<std::uint32_t>{ 2202301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 434.858, 46.531, 317.729, 15.0, 60841012 }, Marker{ 1, 128, 444.858, 46.531, 317.729, 15.0, 60841013 }, Marker{ 2, 128, 439.858, 46.531, 322.729, 15.0, 60841014 } } },
        Placement{ 10842, "SimpleContentGL10842", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205507 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60842000, 60842001, 60842002, 60842003, 60842004, 60842005, 60842006, 60842007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 682.269, 42.863, -171.021, 15.0, 60842008 }, Marker{ 1, 128, 519.305, 52.317, -149.215, 15.0, 60842009 }, Marker{ 2, 128, 427.884, 56.378, 43.077, 15.0, 60842010 } } },
        Placement{ 10843, "SimpleContentGL10843", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202305 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60843000, 60843001, 60843002, 60843003, 60843004, 60843005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 641.159, 37.513, -222.453, 15.0, 60843006 }, Marker{ 1, 128, 519.305, 52.317, -149.215, 15.0, 60843007 }, Marker{ 2, 128, 427.884, 56.378, 43.077, 15.0, 60843008 } } },
        Placement{ 10844, "SimpleContentGL10844", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201601 }, std::vector<std::uint32_t>{ 2104601 }, std::vector<std::uint32_t>{ 2104601 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60844000, 60844001, 60844002, 60844003, 60844004, 60844005 }, std::vector<std::uint32_t>{ 60844006, 60844007 }, std::vector<std::uint32_t>{ 60844008, 60844009, 60844010, 60844011 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 521.805, 44.239, -209.1, 15.0, 60844012 }, Marker{ 1, 128, 540.969, 37.892, -244.636, 15.0, 60844013 }, Marker{ 2, 128, 518.637, 27.664, -286.239, 15.0, 60844014 } } },
        Placement{ 10845, "SimpleContentGL10845", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60845000, 60845001, 60845002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 642.482, 43.18, -150.469, 15.0, 60845003 }, Marker{ 1, 128, 510.454, 46.032, -202.576, 15.0, 60845004 }, Marker{ 2, 128, 779.518, 52.489, -223.387, 15.0, 60845005 } } },
        Placement{ 10846, "SimpleContentGL10846", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 682.269, 42.863, -171.021, 15.0, 60846000 }, Marker{ 1, 128, 519.305, 52.317, -149.215, 15.0, 60846001 }, Marker{ 2, 128, 540.872, 32.805, -289.538, 15.0, 60846002 } } },
        Placement{ 10847, "SimpleContentGL10847", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 597.495, 41.688, -216.76, 15.0, 60847000 }, Marker{ 1, 128, 740.597, 48.028, -213.787, 15.0, 60847001 }, Marker{ 2, 128, 427.884, 56.378, 43.077, 15.0, 60847002 } } },
        Placement{ 10848, "SimpleContentGL10848", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2100601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60848000, 60848001, 60848002, 60848003, 60848004, 60848005, 60848006, 60848007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 677.744, 41.964, -216.696, 15.0, 60848008 }, Marker{ 1, 128, 519.305, 52.317, -149.215, 15.0, 60848009 }, Marker{ 2, 128, 532.982, 30.986, -291.45, 15.0, 60848010 } } },
        Placement{ 10849, "SimpleContentGL10849", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60849000, 60849001, 60849002 }, std::vector<std::uint32_t>{ 60849003, 60849004, 60849005, 60849006, 60849007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60849008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60849009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60849010 } } },
        Placement{ 10850, "SimpleContentGL10850", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60850000, 60850001, 60850002 }, std::vector<std::uint32_t>{ 60850003, 60850004, 60850005, 60850006, 60850007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60850008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60850009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60850010 } } },
        Placement{ 10851, "SimpleContentGL10851", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60851000, 60851001, 60851002 }, std::vector<std::uint32_t>{ 60851003, 60851004, 60851005, 60851006, 60851007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60851008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60851009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60851010 } } },
        Placement{ 10852, "SimpleContentGL10852", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60852000, 60852001, 60852002 }, std::vector<std::uint32_t>{ 60852003, 60852004, 60852005, 60852006, 60852007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60852008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60852009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60852010 } } },
        Placement{ 10853, "SimpleContentGL10853", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60853000, 60853001, 60853002 }, std::vector<std::uint32_t>{ 60853003, 60853004, 60853005, 60853006, 60853007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60853008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60853009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60853010 } } },
        Placement{ 10854, "SimpleContentGL10854", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60854000, 60854001, 60854002 }, std::vector<std::uint32_t>{ 60854003, 60854004, 60854005, 60854006, 60854007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60854008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60854009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60854010 } } },
        Placement{ 10855, "SimpleContentGL10855", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60855000, 60855001, 60855002 }, std::vector<std::uint32_t>{ 60855003, 60855004, 60855005, 60855006, 60855007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 577.47, 54.52, -1.2, 15.0, 60855008 }, Marker{ 1, 128, 587.47, 54.52, -1.2, 15.0, 60855009 }, Marker{ 2, 128, 582.47, 54.52, 3.8, 15.0, 60855010 } } },
        Placement{ 10961, "SimpleContentGL10961", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202205 }, std::vector<std::uint32_t>{ 2200112 }, std::vector<std::uint32_t>{ 2205005 }, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60961000, 60961001 }, std::vector<std::uint32_t>{ 60961002, 60961003, 60961004, 60961005 }, std::vector<std::uint32_t>{ 60961006, 60961007, 60961008, 60961009 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 954.836, 46.507, 829.206, 15.0, 60961010 }, Marker{ 1, 128, 970.836, 46.507, 829.206, 15.0, 60961011 }, Marker{ 2, 128, 962.836, 46.507, 840.206, 15.0, 60961012 } } },
        Placement{ 10962, "SimpleContentGL10962", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200602 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10021 }, AimGroups{ std::vector<std::uint32_t>{ 60962000, 60962001, 60962002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 954.836, 46.507, 829.206, 15.0, 60962003 }, Marker{ 1, 128, 970.836, 46.507, 829.206, 15.0, 60962004 }, Marker{ 2, 128, 962.836, 46.507, 840.206, 15.0, 60962005 } } },
        Placement{ 10963, "SimpleContentGL10963", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2207601 }, std::vector<std::uint32_t>{ 2207604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60963000, 60963001, 60963002, 60963003, 60963004, 60963005 }, std::vector<std::uint32_t>{ 60963006, 60963007, 60963008, 60963009, 60963010, 60963011 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 954.836, 46.507, 829.206, 15.0, 60963012 }, Marker{ 1, 128, 970.836, 46.507, 829.206, 15.0, 60963013 }, Marker{ 2, 128, 962.836, 46.507, 840.206, 15.0, 60963014 } } },
        Placement{ 10965, "SimpleContentGL10965", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60965000, 60965001, 60965002, 60965003, 60965004, 60965005, 60965006, 60965007, 60965008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 958.836, 46.507, 832.206, 15.0, 60965009 }, Marker{ 1, 128, 966.836, 46.507, 832.206, 15.0, 60965010 }, Marker{ 2, 128, 962.836, 46.507, 837.206, 15.0, 60965011 } } },
        Placement{ 10966, "SimpleContentGL10966", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60966000, 60966001, 60966002, 60966003, 60966004, 60966005, 60966006, 60966007, 60966008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 958.836, 46.507, 832.206, 15.0, 60966009 }, Marker{ 1, 128, 966.836, 46.507, 832.206, 15.0, 60966010 }, Marker{ 2, 128, 962.836, 46.507, 837.206, 15.0, 60966011 } } },
        Placement{ 10967, "SimpleContentGL10967", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60967000, 60967001, 60967002, 60967003, 60967004, 60967005, 60967006, 60967007, 60967008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 958.836, 46.507, 832.206, 15.0, 60967009 }, Marker{ 1, 128, 966.836, 46.507, 832.206, 15.0, 60967010 }, Marker{ 2, 128, 962.836, 46.507, 837.206, 15.0, 60967011 } } },
        Placement{ 10968, "SimpleContentGL10968", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60968000, 60968001, 60968002, 60968003, 60968004, 60968005, 60968006, 60968007, 60968008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 958.836, 46.507, 832.206, 15.0, 60968009 }, Marker{ 1, 128, 966.836, 46.507, 832.206, 15.0, 60968010 }, Marker{ 2, 128, 962.836, 46.507, 837.206, 15.0, 60968011 } } },
        Placement{ 11, "SimpleContentGL11", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_11_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_11_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_11_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50011000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50011001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50011002 } } },
        Placement{ 1106, "SimpleContentGL1106", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280110 }, std::vector<std::uint32_t>{ 2201403 }, std::vector<std::uint32_t>{ 2206010 }, std::vector<std::uint32_t>{ 2206009 } }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 832.08, 62.0, 258.82, 15.0, 64106012 }, Marker{ 1, 128, 842.08, 62.0, 258.82, 15.0, 64106013 }, Marker{ 2, 128, 837.08, 62.0, 263.82, 15.0, 64106014 } } },
        Placement{ 1119, "SimpleContentGL1119", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2209003 }, std::vector<std::uint32_t>{ 2209004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2290097 } }, std::vector<std::uint32_t>{ 12012 }, AimGroups{ std::vector<std::uint32_t>{ 64119000 }, std::vector<std::uint32_t>{ 64119001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 64119002 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -39.407, 51.84, -244.362, 15.0, 64119003 }, Marker{ 1, 128, -29.407, 51.84, -244.362, 15.0, 64119004 }, Marker{ 2, 128, -34.407, 51.84, -239.362, 15.0, 64119005 } } },
        Placement{ 2, "SimpleContentGL2", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 24.97, 45.83, -35.47, 15.0, 50002009 }, Marker{ 1, 128, 34.97, 45.83, -35.47, 15.0, 50002010 }, Marker{ 2, 128, 29.97, 45.83, -30.47, 15.0, 50002011 } } },
        Placement{ 3, "SimpleContentGL3", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10021 }, AimGroups{ std::vector<std::uint32_t>{ 50003000, 50003001, 50003002 }, std::vector<std::uint32_t>{ 50003003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50003004 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50003005 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50003006 } } },
        Placement{ 3200, "SimpleContentGL3200", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2179, 1200052, 0, 97.737, 48.394, -69.143, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 97.737, 48.394, -69.143, 4.0, 53200011 }, Marker{ 1, 128, 105.737, 48.394, -69.143, 4.0, 53200012 }, Marker{ 2, 128, 97.737, 48.394, -61.143, 4.0, 53200013 } } },
        Placement{ 3201, "SimpleContentGL3201", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2179, 1200052, 3, 97.737, 48.394, -69.143, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 97.737, 48.394, -69.143, 4.0, 53201011 }, Marker{ 1, 128, 105.737, 48.394, -69.143, 4.0, 53201012 }, Marker{ 2, 128, 97.737, 48.394, -61.143, 4.0, 53201013 } } },
        Placement{ 3203, "SimpleContentGL3203", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2179, 1200052, 0, 97.737, 48.394, -69.143, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 97.737, 48.394, -69.143, 4.0, 53203011 }, Marker{ 1, 128, 105.737, 48.394, -69.143, 4.0, 53203012 }, Marker{ 2, 128, 97.737, 48.394, -61.143, 4.0, 53203013 } } },
        Placement{ 3248, "SimpleContentGL3248", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2179, 1200052, 3, 97.737, 48.394, -69.143, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 97.737, 48.394, -69.143, 4.0, 53248011 }, Marker{ 1, 128, 105.737, 48.394, -69.143, 4.0, 53248012 }, Marker{ 2, 128, 97.737, 48.394, -61.143, 4.0, 53248013 } } },
        Placement{ 3251, "SimpleContentGL3251", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2179, 1200052, 0, 97.737, 48.394, -69.143, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 97.737, 48.394, -69.143, 4.0, 53251011 }, Marker{ 1, 128, 105.737, 48.394, -69.143, 4.0, 53251012 }, Marker{ 2, 128, 97.737, 48.394, -61.143, 4.0, 53251013 } } },
        Placement{ 3400, "SimpleContentGL3400", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2175, 1200054, 0, 45.732, 46.637, -45.452, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 45.732, 46.637, -45.452, 4.0, 53400011 }, Marker{ 1, 128, 53.732, 46.637, -45.452, 4.0, 53400012 }, Marker{ 2, 128, 45.732, 46.637, -37.452, 4.0, 53400013 } } },
        Placement{ 3401, "SimpleContentGL3401", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2175, 1200054, 3, 45.732, 46.637, -45.452, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 45.732, 46.637, -45.452, 4.0, 53401011 }, Marker{ 1, 128, 53.732, 46.637, -45.452, 4.0, 53401012 }, Marker{ 2, 128, 45.732, 46.637, -37.452, 4.0, 53401013 } } },
        Placement{ 3403, "SimpleContentGL3403", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2175, 1200054, 0, 45.732, 46.637, -45.452, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 45.732, 46.637, -45.452, 4.0, 53403011 }, Marker{ 1, 128, 53.732, 46.637, -45.452, 4.0, 53403012 }, Marker{ 2, 128, 45.732, 46.637, -37.452, 4.0, 53403013 } } },
        Placement{ 3448, "SimpleContentGL3448", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2175, 1200054, 3, 45.732, 46.637, -45.452, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 45.732, 46.637, -45.452, 4.0, 53448011 }, Marker{ 1, 128, 53.732, 46.637, -45.452, 4.0, 53448012 }, Marker{ 2, 128, 45.732, 46.637, -37.452, 4.0, 53448013 } } },
        Placement{ 3451, "SimpleContentGL3451", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2175, 1200054, 0, 45.732, 46.637, -45.452, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 45.732, 46.637, -45.452, 4.0, 53451011 }, Marker{ 1, 128, 53.732, 46.637, -45.452, 4.0, 53451012 }, Marker{ 2, 128, 45.732, 46.637, -37.452, 4.0, 53451013 } } },
        Placement{ 3600, "SimpleContentGL3600", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2326, 1200057, 0, -288.234, 19.193, -82.129, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -288.234, 19.193, -82.129, 4.0, 53600011 }, Marker{ 1, 128, -280.234, 19.193, -82.129, 4.0, 53600012 }, Marker{ 2, 128, -288.234, 19.193, -74.129, 4.0, 53600013 } } },
        Placement{ 3601, "SimpleContentGL3601", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2326, 1200057, 3, -288.234, 19.193, -82.129, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -288.234, 19.193, -82.129, 4.0, 53601011 }, Marker{ 1, 128, -280.234, 19.193, -82.129, 4.0, 53601012 }, Marker{ 2, 128, -288.234, 19.193, -74.129, 4.0, 53601013 } } },
        Placement{ 3603, "SimpleContentGL3603", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2326, 1200057, 0, -288.234, 19.193, -82.129, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -288.234, 19.193, -82.129, 4.0, 53603011 }, Marker{ 1, 128, -280.234, 19.193, -82.129, 4.0, 53603012 }, Marker{ 2, 128, -288.234, 19.193, -74.129, 4.0, 53603013 } } },
        Placement{ 3648, "SimpleContentGL3648", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2326, 1200057, 3, -288.234, 19.193, -82.129, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -288.234, 19.193, -82.129, 4.0, 53648011 }, Marker{ 1, 128, -280.234, 19.193, -82.129, 4.0, 53648012 }, Marker{ 2, 128, -288.234, 19.193, -74.129, 4.0, 53648013 } } },
        Placement{ 3651, "SimpleContentGL3651", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2326, 1200057, 0, -288.234, 19.193, -82.129, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, -288.234, 19.193, -82.129, 4.0, 53651011 }, Marker{ 1, 128, -280.234, 19.193, -82.129, 4.0, 53651012 }, Marker{ 2, 128, -288.234, 19.193, -74.129, 4.0, 53651013 } } },
        Placement{ 4, "SimpleContentGL4", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 50004000, 50004001, 50004002 }, std::vector<std::uint32_t>{ 50004003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50004004 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50004005 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50004006 } } },
        Placement{ 5, "SimpleContentGL5", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_5_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_5_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_5_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50005000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50005001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50005002 } } },
        Placement{ 6, "SimpleContentGL6", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_6_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_6_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_6_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50006000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50006001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50006002 } } },
        Placement{ 7, "SimpleContentGL7", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_7_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_7_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_7_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50007000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50007001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50007002 } } },
        Placement{ 8, "SimpleContentGL8", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_8_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_8_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_8_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50008000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50008001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50008002 } } },
        Placement{ 9, "SimpleContentGL9", ObjectiveMode::Tutorial, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_9_evidence_00", 0, 255, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_9_evidence_01", 1, 255, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_9_evidence_02", 2, 255, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 128, 27.97, 45.83, -35.47, 15.0, 50009000 }, Marker{ 1, 128, 31.97, 45.83, -35.47, 15.0, 50009001 }, Marker{ 2, 128, 29.97, 45.83, -39.47, 15.0, 50009002 } } },
        Placement{ 1115, "SimpleContentGL1115", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203408 }, std::vector<std::uint32_t>{ 2203406 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12008 }, AimGroups{ std::vector<std::uint32_t>{ 64115000, 64115001, 64115002 }, std::vector<std::uint32_t>{ 64115003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1950.014, -23.893, -1588.553, 15.0, 64115004 }, Marker{ 1, 131, -1940.014, -23.893, -1588.553, 15.0, 64115005 }, Marker{ 2, 131, -1945.014, -23.893, -1583.553, 15.0, 64115006 } } },
        Placement{ 11441, "SimpleContentGL11441", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61441000, 61441001, 61441002, 61441003, 61441004, 61441005, 61441006, 61441007, 61441008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61441009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61441010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61441011 } } },
        Placement{ 11442, "SimpleContentGL11442", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61442000, 61442001, 61442002, 61442003, 61442004, 61442005, 61442006, 61442007, 61442008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61442009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61442010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61442011 } } },
        Placement{ 11443, "SimpleContentGL11443", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61443000, 61443001, 61443002, 61443003, 61443004, 61443005, 61443006, 61443007, 61443008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61443009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61443010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61443011 } } },
        Placement{ 11444, "SimpleContentGL11444", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61444000, 61444001, 61444002, 61444003, 61444004, 61444005, 61444006, 61444007, 61444008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61444009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61444010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61444011 } } },
        Placement{ 11445, "SimpleContentGL11445", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61445000, 61445001, 61445002, 61445003, 61445004, 61445005, 61445006, 61445007, 61445008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61445009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61445010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61445011 } } },
        Placement{ 11446, "SimpleContentGL11446", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61446000, 61446001, 61446002, 61446003, 61446004, 61446005, 61446006, 61446007, 61446008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61446009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61446010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61446011 } } },
        Placement{ 11447, "SimpleContentGL11447", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61447000, 61447001, 61447002, 61447003, 61447004, 61447005, 61447006, 61447007, 61447008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61447009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61447010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61447011 } } },
        Placement{ 11448, "SimpleContentGL11448", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61448000, 61448001, 61448002, 61448003, 61448004, 61448005, 61448006, 61448007, 61448008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61448009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61448010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61448011 } } },
        Placement{ 11449, "SimpleContentGL11449", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61449000, 61449001, 61449002, 61449003, 61449004, 61449005, 61449006, 61449007, 61449008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61449009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61449010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61449011 } } },
        Placement{ 11450, "SimpleContentGL11450", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61450000, 61450001, 61450002, 61450003, 61450004, 61450005, 61450006, 61450007, 61450008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61450009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61450010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61450011 } } },
        Placement{ 11451, "SimpleContentGL11451", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61451000, 61451001, 61451002, 61451003, 61451004, 61451005, 61451006, 61451007, 61451008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61451009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61451010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61451011 } } },
        Placement{ 11452, "SimpleContentGL11452", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61452000, 61452001, 61452002, 61452003, 61452004, 61452005, 61452006, 61452007, 61452008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61452009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61452010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61452011 } } },
        Placement{ 11453, "SimpleContentGL11453", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61453000, 61453001, 61453002, 61453003, 61453004, 61453005, 61453006, 61453007, 61453008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61453009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61453010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61453011 } } },
        Placement{ 11454, "SimpleContentGL11454", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61454000, 61454001, 61454002, 61454003, 61454004, 61454005, 61454006, 61454007, 61454008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61454009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61454010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61454011 } } },
        Placement{ 11455, "SimpleContentGL11455", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61455000, 61455001, 61455002, 61455003, 61455004, 61455005, 61455006, 61455007, 61455008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 131, -1698.5, -19.9, -1534.0, 15.0, 61455009 }, Marker{ 1, 131, -1690.5, -19.9, -1534.0, 15.0, 61455010 }, Marker{ 2, 131, -1694.5, -19.9, -1529.0, 15.0, 61455011 } } },
        Placement{ 12221, "SimpleContentGL12221", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200104 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 111.676, 168.133, -1553.496, 15.0, 62221010 }, Marker{ 1, 176, 121.676, 168.133, -1553.496, 15.0, 62221011 }, Marker{ 2, 176, 116.676, 168.133, -1548.496, 15.0, 62221012 } } },
        Placement{ 12222, "SimpleContentGL12222", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62222000, 62222001, 62222002, 62222003, 62222004, 62222005, 62222006, 62222007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 262.684, 168.483, -1301.815, 15.0, 62222008 }, Marker{ 1, 176, 196.532, 167.865, -1133.142, 15.0, 62222009 }, Marker{ 2, 176, 79.685, 167.375, -1382.029, 15.0, 62222010 } } },
        Placement{ 12223, "SimpleContentGL12223", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204601, 2209902 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62223000, 62223001, 62223002, 62223003, 62223004, 62223005, 62223006, 62223007, 62223008, 62223009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, -10.592, 168.212, -1423.494, 15.0, 62223010 }, Marker{ 1, 176, 116.676, 168.133, -1553.496, 15.0, 62223011 }, Marker{ 2, 176, 91.001, 168.043, -1166.998, 15.0, 62223012 } } },
        Placement{ 12224, "SimpleContentGL12224", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2209902 }, std::vector<std::uint32_t>{ 2209902 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62224000, 62224001, 62224002, 62224003, 62224004, 62224005 }, std::vector<std::uint32_t>{ 62224006, 62224007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 81.675, 167.607, -1371.738, 15.0, 62224008 }, Marker{ 1, 176, 2.139, 167.722, -1391.747, 15.0, 62224009 }, Marker{ 2, 176, 94.57, 167.801, -1549.748, 15.0, 62224010 } } },
        Placement{ 12225, "SimpleContentGL12225", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203001 }, std::vector<std::uint32_t>{ 2203001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62225000, 62225001, 62225002, 62225003, 62225004, 62225005 }, std::vector<std::uint32_t>{ 62225006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, -99.313, 167.475, -1270.683, 15.0, 62225007 }, Marker{ 1, 176, -21.592, 168.341, -1269.113, 15.0, 62225008 }, Marker{ 2, 176, -4.497, 168.245, -1424.896, 15.0, 62225009 } } },
        Placement{ 12226, "SimpleContentGL12226", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62226000, 62226001, 62226002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 47.834, 167.704, -1505.742, 15.0, 62226003 }, Marker{ 1, 176, 52.563, 168.449, -1486.963, 15.0, 62226004 }, Marker{ 2, 176, 86.338, 167.825, -1269.368, 15.0, 62226005 } } },
        Placement{ 12227, "SimpleContentGL12227", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 26.584, 167.882, -1390.94, 15.0, 62227000 }, Marker{ 1, 176, 116.676, 168.133, -1553.496, 15.0, 62227001 }, Marker{ 2, 176, 91.001, 168.043, -1166.998, 15.0, 62227002 } } },
        Placement{ 12228, "SimpleContentGL12228", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202102 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62228000, 62228001, 62228002, 62228003, 62228004, 62228005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 176, 104.703, 178.421, -1106.772, 15.0, 62228006 }, Marker{ 1, 176, 81.675, 167.607, -1371.738, 15.0, 62228007 }, Marker{ 2, 176, 72.123, 167.722, -1512.529, 15.0, 62228008 } } },
        Placement{ 1014, "SimpleContentGL1014", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201405 }, std::vector<std::uint32_t>{ 2201406 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, AimGroups{ std::vector<std::uint32_t>{ 64014000, 64014003, 64014006 }, std::vector<std::uint32_t>{ 64014001, 64014002, 64014004, 64014005, 64014007, 64014008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1108.235, 21.165, -2198.592, 15.0, 64014009 }, Marker{ 1, 152, -918.285, 5.25, -2474.761, 15.0, 64014010 }, Marker{ 2, 152, -1227.027, 22.154, -2105.486, 15.0, 64014011 } } },
        Placement{ 1015, "SimpleContentGL1015", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201405 }, std::vector<std::uint32_t>{ 2201405 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2206403 } }, std::vector<std::uint32_t>{ 12006 }, AimGroups{ std::vector<std::uint32_t>{ 64015000, 64015001, 64015002 }, std::vector<std::uint32_t>{ 64015003, 64015004, 64015005, 64015006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 64015007 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1021.402, 16.021, -2375.262, 15.0, 64015008 }, Marker{ 1, 152, -1149.055, 21.772, -2370.466, 15.0, 64015009 }, Marker{ 2, 152, -1016.402, 16.021, -2370.262, 15.0, 64015010 } } },
        Placement{ 1016, "SimpleContentGL1016", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206402 }, std::vector<std::uint32_t>{ 2201404 }, std::vector<std::uint32_t>{ 2206403 }, std::vector<std::uint32_t>{ 2201405 } }, std::vector<std::uint32_t>{ 12001 }, AimGroups{ std::vector<std::uint32_t>{ 64016006 }, std::vector<std::uint32_t>{ 64016007 }, std::vector<std::uint32_t>{ 64016000, 64016002, 64016004 }, std::vector<std::uint32_t>{ 64016001, 64016003, 64016005, 64016008 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -798.618, 18.634, -1964.94, 15.0, 64016009 }, Marker{ 1, 152, -635.731, 16.199, -2055.04, 15.0, 64016010 }, Marker{ 2, 152, -1132.253, 32.297, -1854.206, 15.0, 64016011 } } },
        Placement{ 12441, "SimpleContentGL12441", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2100516 }, std::vector<std::uint32_t>{ 2205602 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 62441000, 62441001, 62441002, 62441003 }, std::vector<std::uint32_t>{ 62441004, 62441005, 62441006, 62441007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1346.523, 32.086, -1697.034, 15.0, 62441008 }, Marker{ 1, 152, -1333.795, 31.315, -1784.072, 15.0, 62441009 }, Marker{ 2, 152, -1341.523, 32.086, -1692.034, 15.0, 62441010 } } },
        Placement{ 12442, "SimpleContentGL12442", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205501 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62442000, 62442001, 62442002, 62442003, 62442004, 62442005, 62442006, 62442007, 62442008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1136.293, 22.442, -1971.496, 15.0, 62442009 }, Marker{ 1, 152, -1110.192, 20.0, -1952.778, 15.0, 62442010 }, Marker{ 2, 152, -1115.192, 20.0, -1947.778, 15.0, 62442011 } } },
        Placement{ 12443, "SimpleContentGL12443", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2206202 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62443000, 62443001, 62443002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1762.0, 15.0, 62443003 }, Marker{ 1, 152, -1041.0, 20.0, -1762.0, 15.0, 62443004 }, Marker{ 2, 152, -1049.0, 20.0, -1749.0, 15.0, 62443005 } } },
        Placement{ 12444, "SimpleContentGL12444", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205902 }, std::vector<std::uint32_t>{ 2205902 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62444000, 62444001, 62444002, 62444003, 62444004, 62444005 }, std::vector<std::uint32_t>{ 62444006, 62444007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -963.328, 22.208, -1862.735, 15.0, 62444014 }, Marker{ 1, 152, -807.467, 20.453, -1875.263, 15.0, 62444015 }, Marker{ 2, 152, -958.328, 22.208, -1857.735, 15.0, 62444016 } } },
        Placement{ 12445, "SimpleContentGL12445", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205602 }, std::vector<std::uint32_t>{ 2205602 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62445000, 62445001, 62445002, 62445003, 62445004 }, std::vector<std::uint32_t>{ 62445005, 62445006, 62445007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1481.082, 26.34, -1670.25, 15.0, 62445013 }, Marker{ 1, 152, -1549.602, 31.855, -1728.268, 15.0, 62445014 }, Marker{ 2, 152, -1476.082, 26.34, -1665.25, 15.0, 62445015 } } },
        Placement{ 12446, "SimpleContentGL12446", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202601 }, std::vector<std::uint32_t>{ 2205801 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62446000, 62446001, 62446002, 62446003 }, std::vector<std::uint32_t>{ 62446004, 62446005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1199.48, 19.553, -1724.968, 15.0, 62446006 }, Marker{ 1, 152, -1419.42, 20.615, -1749.429, 15.0, 62446007 }, Marker{ 2, 152, -1194.48, 19.553, -1719.968, 15.0, 62446008 } } },
        Placement{ 12447, "SimpleContentGL12447", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205704 }, std::vector<std::uint32_t>{ 2205704 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62447000, 62447001, 62447002, 62447003 }, std::vector<std::uint32_t>{ 62447004, 62447005, 62447006, 62447007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1403.354, 30.71, -1794.062, 15.0, 62447012 }, Marker{ 1, 152, -1478.715, 31.495, -1860.416, 15.0, 62447013 }, Marker{ 2, 152, -1398.354, 30.71, -1789.062, 15.0, 62447014 } } },
        Placement{ 12448, "SimpleContentGL12448", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205302 }, std::vector<std::uint32_t>{ 2205302 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2202702 } }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62448000, 62448001, 62448002, 62448003, 62448004, 62448005 }, std::vector<std::uint32_t>{ 62448006, 62448007, 62448008, 62448009, 62448010, 62448011, 62448012 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 62448013 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1471.17, 31.956, -1702.235, 15.0, 62448014 }, Marker{ 1, 152, -1532.489, 31.662, -1732.867, 15.0, 62448015 }, Marker{ 2, 152, -1466.17, 31.956, -1697.235, 15.0, 62448016 } } },
        Placement{ 12449, "SimpleContentGL12449", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62449000, 62449001, 62449002, 62449003, 62449004, 62449005, 62449006, 62449007, 62449008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62449009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62449010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62449011 } } },
        Placement{ 12450, "SimpleContentGL12450", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62450000, 62450001, 62450002, 62450003, 62450004, 62450005, 62450006, 62450007, 62450008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62450009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62450010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62450011 } } },
        Placement{ 12451, "SimpleContentGL12451", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62451000, 62451001, 62451002, 62451003, 62451004, 62451005, 62451006, 62451007, 62451008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62451009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62451010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62451011 } } },
        Placement{ 12452, "SimpleContentGL12452", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62452000, 62452001, 62452002, 62452003, 62452004, 62452005, 62452006, 62452007, 62452008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62452009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62452010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62452011 } } },
        Placement{ 12453, "SimpleContentGL12453", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62453000, 62453001, 62453002, 62453003, 62453004, 62453005, 62453006, 62453007, 62453008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62453009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62453010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62453011 } } },
        Placement{ 12454, "SimpleContentGL12454", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62454000, 62454001, 62454002, 62454003, 62454004, 62454005, 62454006, 62454007, 62454008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62454009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62454010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62454011 } } },
        Placement{ 12455, "SimpleContentGL12455", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280064 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62455000, 62455001, 62455002, 62455003, 62455004, 62455005, 62455006, 62455007, 62455008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1057.0, 20.0, -1760.0, 15.0, 62455009 }, Marker{ 1, 152, -1047.0, 20.0, -1760.0, 15.0, 62455010 }, Marker{ 2, 152, -1052.0, 20.0, -1755.0, 15.0, 62455011 } } },
        Placement{ 12521, "SimpleContentGL12521", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -909.187, 16.211, -1839.164, 15.0, 62521005 }, Marker{ 1, 152, -899.187, 16.211, -1839.164, 15.0, 62521006 }, Marker{ 2, 152, -904.187, 16.211, -1834.164, 15.0, 62521007 } } },
        Placement{ 12522, "SimpleContentGL12522", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200504 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62522000, 62522001, 62522002, 62522003, 62522004, 62522005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1253.86, 32.482, -2172.189, 15.0, 62522006 }, Marker{ 1, 152, -1269.222, 31.243, -1988.946, 15.0, 62522007 }, Marker{ 2, 152, -1431.334, 32.131, -2114.095, 15.0, 62522008 } } },
        Placement{ 12523, "SimpleContentGL12523", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204902, 2205710 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62523000, 62523001, 62523002, 62523003, 62523004, 62523005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -633.967, 19.87, -2006.799, 15.0, 62523006 }, Marker{ 1, 152, -777.366, 20.896, -1879.154, 15.0, 62523007 }, Marker{ 2, 152, -638.828, 20.78, -2156.489, 15.0, 62523008 } } },
        Placement{ 12524, "SimpleContentGL12524", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62524000, 62524001, 62524002, 62524003 }, std::vector<std::uint32_t>{ 62524004 }, std::vector<std::uint32_t>{ 62524005 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1063.61, 20.239, -2175.601, 15.0, 62524006 }, Marker{ 1, 152, -1150.797, 23.79, -2174.572, 15.0, 62524007 }, Marker{ 2, 152, -1226.231, 21.721, -2108.997, 15.0, 62524008 } } },
        Placement{ 12525, "SimpleContentGL12525", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62525000, 62525001, 62525002, 62525003, 62525004, 62525005, 62525006, 62525007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1001.251, 4.312, -2432.672, 15.0, 62525008 }, Marker{ 1, 152, -884.551, 4.414, -2430.382, 15.0, 62525009 }, Marker{ 2, 152, -1276.725, 32.474, -2196.975, 15.0, 62525010 } } },
        Placement{ 12526, "SimpleContentGL12526", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62526000, 62526001, 62526002, 62526003, 62526004, 62526005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1107.462, 21.131, -1731.853, 15.0, 62526006 }, Marker{ 1, 152, -1209.755, 32.025, -1901.154, 15.0, 62526007 }, Marker{ 2, 152, -904.187, 16.211, -1839.164, 15.0, 62526008 } } },
        Placement{ 12527, "SimpleContentGL12527", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1049.571, 32.117, -2245.193, 15.0, 62527000 }, Marker{ 1, 152, -1039.571, 32.117, -2245.193, 15.0, 62527001 }, Marker{ 2, 152, -1044.571, 32.117, -2240.193, 15.0, 62527002 } } },
        Placement{ 12528, "SimpleContentGL12528", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201303 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{ 62528000, 62528001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1041.529, 31.5, -2246.254, 15.0, 62528002 }, Marker{ 1, 152, -1031.529, 31.5, -2246.254, 15.0, 62528003 }, Marker{ 2, 152, -1036.529, 31.5, -2241.254, 15.0, 62528004 } } },
        Placement{ 12529, "SimpleContentGL12529", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280125 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 62529000, 62529001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -823.516, 4.985, -2335.847, 15.0, 62529002 }, Marker{ 1, 152, -1011.385, 3.744, -2435.404, 15.0, 62529003 }, Marker{ 2, 152, -637.67, 19.713, -2117.901, 15.0, 62529004 } } },
        Placement{ 4816, "SimpleContentGL4816", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1637, 1200052, 3, -1090.261, 28.305, -2244.83, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.261, 28.305, -2244.83, 4.0, 54816011 }, Marker{ 1, 152, -1082.261, 28.305, -2244.83, 4.0, 54816012 }, Marker{ 2, 152, -1090.261, 28.305, -2236.83, 4.0, 54816013 } } },
        Placement{ 4819, "SimpleContentGL4819", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1637, 1200052, 0, -1090.261, 28.305, -2244.83, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.261, 28.305, -2244.83, 4.0, 54819011 }, Marker{ 1, 152, -1082.261, 28.305, -2244.83, 4.0, 54819012 }, Marker{ 2, 152, -1090.261, 28.305, -2236.83, 4.0, 54819013 } } },
        Placement{ 4864, "SimpleContentGL4864", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1637, 1200052, 3, -1090.261, 28.305, -2244.83, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.261, 28.305, -2244.83, 4.0, 54864011 }, Marker{ 1, 152, -1082.261, 28.305, -2244.83, 4.0, 54864012 }, Marker{ 2, 152, -1090.261, 28.305, -2236.83, 4.0, 54864013 } } },
        Placement{ 4866, "SimpleContentGL4866", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1637, 1200052, 0, -1090.261, 28.305, -2244.83, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.261, 28.305, -2244.83, 4.0, 54866011 }, Marker{ 1, 152, -1082.261, 28.305, -2244.83, 4.0, 54866012 }, Marker{ 2, 152, -1090.261, 28.305, -2236.83, 4.0, 54866013 } } },
        Placement{ 5016, "SimpleContentGL5016", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1640, 1200054, 3, -1090.16, 22.594, -2197.428, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.16, 22.594, -2197.428, 4.0, 55016011 }, Marker{ 1, 152, -1082.16, 22.594, -2197.428, 4.0, 55016012 }, Marker{ 2, 152, -1090.16, 22.594, -2189.428, 4.0, 55016013 } } },
        Placement{ 5019, "SimpleContentGL5019", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1640, 1200054, 0, -1090.16, 22.594, -2197.428, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.16, 22.594, -2197.428, 4.0, 55019011 }, Marker{ 1, 152, -1082.16, 22.594, -2197.428, 4.0, 55019012 }, Marker{ 2, 152, -1090.16, 22.594, -2189.428, 4.0, 55019013 } } },
        Placement{ 5064, "SimpleContentGL5064", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1640, 1200054, 3, -1090.16, 22.594, -2197.428, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.16, 22.594, -2197.428, 4.0, 55064011 }, Marker{ 1, 152, -1082.16, 22.594, -2197.428, 4.0, 55064012 }, Marker{ 2, 152, -1090.16, 22.594, -2189.428, 4.0, 55064013 } } },
        Placement{ 5066, "SimpleContentGL5066", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1640, 1200054, 0, -1090.16, 22.594, -2197.428, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1090.16, 22.594, -2197.428, 4.0, 55066011 }, Marker{ 1, 152, -1082.16, 22.594, -2197.428, 4.0, 55066012 }, Marker{ 2, 152, -1090.16, 22.594, -2189.428, 4.0, 55066013 } } },
        Placement{ 5216, "SimpleContentGL5216", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1751, 1200057, 3, -1170.986, 15.277, -2044.092, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1170.986, 15.277, -2044.092, 4.0, 55216011 }, Marker{ 1, 152, -1162.986, 15.277, -2044.092, 4.0, 55216012 }, Marker{ 2, 152, -1170.986, 15.277, -2036.092, 4.0, 55216013 } } },
        Placement{ 5219, "SimpleContentGL5219", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 1751, 1200057, 0, -1170.986, 15.277, -2044.092, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 152, -1170.986, 15.277, -2044.092, 4.0, 55219011 }, Marker{ 1, 152, -1162.986, 15.277, -2044.092, 4.0, 55219012 }, Marker{ 2, 152, -1170.986, 15.277, -2036.092, 4.0, 55219013 } } },
        Placement{ 1003, "SimpleContentGL1003", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206701 }, std::vector<std::uint32_t>{ 2206702 }, std::vector<std::uint32_t>{ 2206703 }, std::vector<std::uint32_t>{ 2206704 } }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 609.38, -11.42, 1069.59, 15.0, 64003008 }, Marker{ 1, 154, 619.38, -11.42, 1069.59, 15.0, 64003009 }, Marker{ 2, 154, 614.38, -11.42, 1074.59, 15.0, 64003010 } } },
        Placement{ 1103, "SimpleContentGL1103", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280131 }, std::vector<std::uint32_t>{ 2200502 }, std::vector<std::uint32_t>{ 2200501 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 668.51, -12.0, 797.0, 15.0, 64103010 }, Marker{ 1, 154, 678.51, -12.0, 797.0, 15.0, 64103011 }, Marker{ 2, 154, 673.51, -12.0, 802.0, 15.0, 64103012 } } },
        Placement{ 12461, "SimpleContentGL12461", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204006 }, std::vector<std::uint32_t>{ 2204009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 628.75, -10.871, 1040.51, 15.0, 62461009 }, Marker{ 1, 154, 547.53, -11.632, 1071.384, 15.0, 62461010 }, Marker{ 2, 154, 633.75, -10.871, 1045.51, 15.0, 62461011 } } },
        Placement{ 12462, "SimpleContentGL12462", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62462000, 62462001, 62462002, 62462003, 62462004, 62462005, 62462006, 62462007, 62462008, 62462009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 995.728, -0.141, 998.431, 15.0, 62462010 }, Marker{ 1, 154, 1005.728, -0.141, 998.431, 15.0, 62462011 }, Marker{ 2, 154, 966.909, -0.44, 999.146, 15.0, 62462012 } } },
        Placement{ 12463, "SimpleContentGL12463", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2200105 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62463000, 62463001, 62463002, 62463003, 62463004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 726.0, -12.0, 1124.0, 15.0, 62463005 }, Marker{ 1, 154, 742.0, -12.0, 1124.0, 15.0, 62463006 }, Marker{ 2, 154, 734.0, -12.0, 1137.0, 15.0, 62463007 } } },
        Placement{ 12464, "SimpleContentGL12464", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2205303 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62464000, 62464001, 62464002, 62464003, 62464004, 62464005, 62464006, 62464007, 62464008, 62464009, 62464010, 62464011, 62464012, 62464013, 62464014, 62464015, 62464016, 62464017, 62464018, 62464019, 62464020, 62464021, 62464022, 62464023, 62464024, 62464025, 62464026, 62464027, 62464028, 62464029, 62464030, 62464031 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1120.0, 15.0, 62464032 }, Marker{ 1, 154, 745.0, -12.0, 1120.0, 15.0, 62464033 }, Marker{ 2, 154, 737.0, -12.0, 1133.0, 15.0, 62464034 } } },
        Placement{ 12465, "SimpleContentGL12465", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2207601 }, std::vector<std::uint32_t>{ 2207601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 62465000, 62465001, 62465002, 62465003, 62465004, 62465005, 62465006, 62465007 }, std::vector<std::uint32_t>{ 62465008, 62465009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 898.8, -24.889, 1020.365, 15.0, 62465018 }, Marker{ 1, 154, 828.48, -0.453, 1133.012, 15.0, 62465019 }, Marker{ 2, 154, 895.717, -12.876, 1081.74, 15.0, 62465020 } } },
        Placement{ 12466, "SimpleContentGL12466", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62466000, 62466001, 62466002, 62466003, 62466007, 62466008, 62466009, 62466010, 62466011, 62466012 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 739.821, -0.24, 1242.312, 15.0, 62466004 }, Marker{ 1, 154, 700.616, -0.273, 1272.341, 15.0, 62466005 }, Marker{ 2, 154, 775.055, -0.499, 1293.747, 15.0, 62466006 } } },
        Placement{ 12467, "SimpleContentGL12467", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2205801 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 62467000, 62467001, 62467007, 62467008, 62467009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 62467002, 62467003, 62467010, 62467011, 62467012 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 970.948, -0.353, 969.393, 15.0, 62467004 }, Marker{ 1, 154, 1125.95, 0.176, 1149.502, 15.0, 62467005 }, Marker{ 2, 154, 1095.272, -0.681, 1077.226, 15.0, 62467006 } } },
        Placement{ 12468, "SimpleContentGL12468", ObjectiveMode::KillAndCollect, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 62468000, 62468001, 62468002, 62468003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::vector<MixedItemDrop>{ MixedItemDrop{ 0, 62468000, 0, 12000101, 1 } }, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62468004 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62468005 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62468006 } } },
        Placement{ 12469, "SimpleContentGL12469", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62469000, 62469001, 62469002, 62469003, 62469004, 62469005, 62469006, 62469007, 62469008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62469009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62469010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62469011 } } },
        Placement{ 12470, "SimpleContentGL12470", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62470000, 62470001, 62470002, 62470003, 62470004, 62470005, 62470006, 62470007, 62470008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62470009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62470010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62470011 } } },
        Placement{ 12471, "SimpleContentGL12471", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62471000, 62471001, 62471002, 62471003, 62471004, 62471005, 62471006, 62471007, 62471008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62471009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62471010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62471011 } } },
        Placement{ 12472, "SimpleContentGL12472", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62472000, 62472001, 62472002, 62472003, 62472004, 62472005, 62472006, 62472007, 62472008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62472009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62472010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62472011 } } },
        Placement{ 12473, "SimpleContentGL12473", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62473000, 62473001, 62473002, 62473003, 62473004, 62473005, 62473006, 62473007, 62473008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62473009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62473010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62473011 } } },
        Placement{ 12474, "SimpleContentGL12474", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62474000, 62474001, 62474002, 62474003, 62474004, 62474005, 62474006, 62474007, 62474008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62474009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62474010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62474011 } } },
        Placement{ 12475, "SimpleContentGL12475", ObjectiveMode::KillAll, std::nullopt, std::uint32_t{ 1280066 }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 9111237 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 62475000, 62475001, 62475002, 62475003, 62475004, 62475005, 62475006, 62475007, 62475008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 729.0, -12.0, 1126.0, 15.0, 62475009 }, Marker{ 1, 154, 739.0, -12.0, 1126.0, 15.0, 62475010 }, Marker{ 2, 154, 734.0, -12.0, 1131.0, 15.0, 62475011 } } },
        Placement{ 4832, "SimpleContentGL4832", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2954, 1200052, 3, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 54832011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 54832012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 54832013 } } },
        Placement{ 4835, "SimpleContentGL4835", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2955, 1200052, 0, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 54835011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 54835012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 54835013 } } },
        Placement{ 5032, "SimpleContentGL5032", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2956, 1200054, 3, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 55032011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 55032012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 55032013 } } },
        Placement{ 5035, "SimpleContentGL5035", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2957, 1200054, 0, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 55035011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 55035012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 55035013 } } },
        Placement{ 5264, "SimpleContentGL5264", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2958, 1200057, 3, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 55264011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 55264012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 55264013 } } },
        Placement{ 5266, "SimpleContentGL5266", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2959, 1200057, 0, 733.5, -12.0, 1126.0, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 154, 733.5, -12.0, 1126.0, 4.0, 55266011 }, Marker{ 1, 154, 741.5, -12.0, 1126.0, 4.0, 55266012 }, Marker{ 2, 154, 733.5, -12.0, 1134.0, 4.0, 55266013 } } },
        Placement{ 1007, "SimpleContentGL1007", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206501 }, std::vector<std::uint32_t>{ 2206505 }, std::vector<std::uint32_t>{ 2206509 }, std::vector<std::uint32_t>{ 2206514 } }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1787.49, 280.0, 1084.62, 15.0, 64007008 }, Marker{ 1, 174, 1797.49, 280.0, 1084.62, 15.0, 64007009 }, Marker{ 2, 174, 1792.49, 280.0, 1089.62, 15.0, 64007010 } } },
        Placement{ 1008, "SimpleContentGL1008", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206501 }, std::vector<std::uint32_t>{ 2206505 }, std::vector<std::uint32_t>{ 2206514 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1911.11, 263.85, 1053.07, 15.0, 64008012 }, Marker{ 1, 174, 1921.11, 263.85, 1053.07, 15.0, 64008013 }, Marker{ 2, 174, 1916.11, 263.85, 1058.07, 15.0, 64008014 } } },
        Placement{ 1011, "SimpleContentGL1011", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202201 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 64011000, 64011001, 64011002, 64011003, 64011004, 64011005, 64011006, 64011007, 64011008, 64011009, 64011010, 64011011, 64011012, 64011013, 64011014, 64011015, 64011016, 64011017, 64011018, 64011019, 64011020, 64011021 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1562.485, 303.239, 810.756, 15.0, 64011022 }, Marker{ 1, 174, 1927.181, 295.666, 838.806, 15.0, 64011023 }, Marker{ 2, 174, 1337.335, 312.052, 991.183, 15.0, 64011024 } } },
        Placement{ 1012, "SimpleContentGL1012", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206507 }, std::vector<std::uint32_t>{ 2202202 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, AimGroups{ std::vector<std::uint32_t>{ 64012000, 64012003, 64012006 }, std::vector<std::uint32_t>{ 64012001, 64012002, 64012004, 64012005, 64012007, 64012008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1537.336, 296.0, 1151.64, 15.0, 64012009 }, Marker{ 1, 174, 1871.82, 263.528, 1206.777, 15.0, 64012010 }, Marker{ 2, 174, 2029.924, 296.441, 1020.27, 15.0, 64012011 } } },
        Placement{ 1013, "SimpleContentGL1013", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206515 }, std::vector<std::uint32_t>{ 2202201 }, std::vector<std::uint32_t>{ 2206507 }, std::vector<std::uint32_t>{ 2202202 } }, std::vector<std::uint32_t>{ 12001 }, AimGroups{ std::vector<std::uint32_t>{ 64013004 }, std::vector<std::uint32_t>{ 64013005 }, std::vector<std::uint32_t>{ 64013000, 64013002 }, std::vector<std::uint32_t>{ 64013001, 64013003, 64013006, 64013007 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1775.279, 279.405, 892.887, 15.0, 64013008 }, Marker{ 1, 174, 1654.983, 295.652, 711.975, 15.0, 64013009 }, Marker{ 2, 174, 1389.811, 325.594, 869.735, 15.0, 64013010 } } },
        Placement{ 1018, "SimpleContentGL1018", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206542 }, std::vector<std::uint32_t>{ 2206543 }, std::vector<std::uint32_t>{ 2202209 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12006 }, AimGroups{ std::vector<std::uint32_t>{ 64018000 }, std::vector<std::uint32_t>{ 64018001 }, std::vector<std::uint32_t>{ 64018002 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1051.699, 273.763, 1583.73, 15.0, 64018003 }, Marker{ 1, 174, 1061.699, 273.763, 1583.73, 15.0, 64018004 }, Marker{ 2, 174, 1056.699, 273.763, 1588.73, 15.0, 64018005 } } },
        Placement{ 1107, "SimpleContentGL1107", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280121 }, std::vector<std::uint32_t>{ 2205306 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2200602 } }, std::vector<std::uint32_t>{ 12006 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1794.52, 264.42, 1194.67, 15.0, 64107010 }, Marker{ 1, 174, 1804.52, 264.42, 1194.67, 15.0, 64107011 }, Marker{ 2, 174, 1799.52, 264.42, 1199.67, 15.0, 64107012 } } },
        Placement{ 11721, "SimpleContentGL11721", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202302 }, std::vector<std::uint32_t>{ 2202004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1517.716, 299.966, 1166.331, 15.0, 61721008 }, Marker{ 1, 174, 1527.716, 299.966, 1166.331, 15.0, 61721009 }, Marker{ 2, 174, 1522.716, 299.966, 1171.331, 15.0, 61721010 } } },
        Placement{ 11722, "SimpleContentGL11722", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205706 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61722000, 61722001, 61722002, 61722003, 61722004, 61722005, 61722006, 61722007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1430.551, 303.814, 558.483, 15.0, 61722008 }, Marker{ 1, 174, 1512.066, 301.779, 1179.364, 15.0, 61722009 }, Marker{ 2, 174, 1435.551, 303.814, 563.483, 15.0, 61722010 } } },
        Placement{ 11723, "SimpleContentGL11723", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61723000, 61723001, 61723002, 61723003, 61723004, 61723005, 61723006, 61723007, 61723008, 61723009, 61723010, 61723011, 61723012, 61723013, 61723014, 61723015, 61723016, 61723017, 61723018, 61723019, 61723020, 61723021, 61723022, 61723023, 61723024, 61723025, 61723026, 61723027, 61723028, 61723029, 61723030, 61723031, 61723032, 61723033, 61723034, 61723035 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1262.872, 281.244, 1382.235, 15.0, 61723036 }, Marker{ 1, 174, 1522.716, 299.966, 1166.331, 15.0, 61723037 }, Marker{ 2, 174, 1428.717, 307.479, 580.749, 15.0, 61723038 } } },
        Placement{ 11724, "SimpleContentGL11724", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200602 }, std::vector<std::uint32_t>{ 2200602 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61724000, 61724001, 61724002, 61724003, 61724004, 61724005 }, std::vector<std::uint32_t>{ 61724006, 61724007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.045, 296.001, 988.136, 15.0, 61724008 }, Marker{ 1, 174, 1689.6, 296.349, 1027.224, 15.0, 61724009 }, Marker{ 2, 174, 1688.045, 296.001, 993.136, 15.0, 61724010 } } },
        Placement{ 11725, "SimpleContentGL11725", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2201701 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61725000, 61725002, 61725004, 61725006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 61725001, 61725003, 61725005, 61725007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1518.847, 300.531, 1166.707, 15.0, 61725008 }, Marker{ 1, 174, 1259.911, 284.097, 1372.576, 15.0, 61725009 }, Marker{ 2, 174, 1512.066, 301.779, 1179.364, 15.0, 61725010 } } },
        Placement{ 11726, "SimpleContentGL11726", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200107 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61726000, 61726001, 61726002, 61726003, 61726004, 61726005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1522.716, 299.966, 1166.331, 15.0, 61726006 }, Marker{ 1, 174, 1262.872, 281.244, 1382.235, 15.0, 61726007 }, Marker{ 2, 174, 1428.717, 307.479, 580.749, 15.0, 61726008 } } },
        Placement{ 11727, "SimpleContentGL11727", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 61727000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1431.149, 303.964, 562.743, 15.0, 61727001 }, Marker{ 1, 174, 1532.195, 295.832, 1144.372, 15.0, 61727002 }, Marker{ 2, 174, 1262.927, 280.216, 1398.497, 15.0, 61727003 } } },
        Placement{ 11728, "SimpleContentGL11728", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201414 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10081 }, AimGroups{ std::vector<std::uint32_t>{ 61728000, 61728001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1429.22, 304.882, 564.589, 15.0, 61728002 }, Marker{ 1, 174, 1532.195, 295.832, 1144.372, 15.0, 61728003 }, Marker{ 2, 174, 1262.927, 280.216, 1398.497, 15.0, 61728004 } } },
        Placement{ 11729, "SimpleContentGL11729", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10071 }, AimGroups{ std::vector<std::uint32_t>{ 61729000, 61729001, 61729002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1262.927, 280.216, 1398.497, 15.0, 61729003 }, Marker{ 1, 174, 1532.195, 295.832, 1144.372, 15.0, 61729004 }, Marker{ 2, 174, 1431.149, 303.964, 562.743, 15.0, 61729005 } } },
        Placement{ 11730, "SimpleContentGL11730", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61730000, 61730001, 61730002, 61730003, 61730004, 61730005, 61730006, 61730007, 61730008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61730009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61730010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61730011 } } },
        Placement{ 11731, "SimpleContentGL11731", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61731000, 61731001, 61731002, 61731003, 61731004, 61731005, 61731006, 61731007, 61731008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61731009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61731010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61731011 } } },
        Placement{ 11732, "SimpleContentGL11732", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61732000, 61732001, 61732002, 61732003, 61732004, 61732005, 61732006, 61732007, 61732008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61732009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61732010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61732011 } } },
        Placement{ 11733, "SimpleContentGL11733", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61733000, 61733001, 61733002, 61733003, 61733004, 61733005, 61733006, 61733007, 61733008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61733009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61733010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61733011 } } },
        Placement{ 11734, "SimpleContentGL11734", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61734000, 61734001, 61734002, 61734003, 61734004, 61734005, 61734006, 61734007, 61734008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61734009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61734010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61734011 } } },
        Placement{ 11735, "SimpleContentGL11735", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61735000, 61735001, 61735002, 61735003, 61735004, 61735005, 61735006, 61735007, 61735008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 174, 1683.64, 296.002, 992.283, 15.0, 61735009 }, Marker{ 1, 174, 1691.64, 296.002, 992.283, 15.0, 61735010 }, Marker{ 2, 174, 1687.64, 296.002, 997.283, 15.0, 61735011 } } },
        Placement{ 13021, "SimpleContentGL13021", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200104 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -894.709, -16.953, -2065.039, 15.0, 63021008 }, Marker{ 1, 157, -884.709, -16.953, -2065.039, 15.0, 63021009 }, Marker{ 2, 157, -889.709, -16.953, -2060.039, 15.0, 63021010 } } },
        Placement{ 13022, "SimpleContentGL13022", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 63022000, 63022001, 63022002, 63022003, 63022004, 63022005, 63022006, 63022007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -701.191, 10.436, -1964.291, 15.0, 63022008 }, Marker{ 1, 157, -763.535, -23.952, -2131.749, 15.0, 63022009 }, Marker{ 2, 157, -889.709, -16.953, -2065.039, 15.0, 63022010 } } },
        Placement{ 13023, "SimpleContentGL13023", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204901 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 63023000, 63023001, 63023002, 63023003, 63023004, 63023005, 63023006, 63023007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -784.926, -23.987, -2271.045, 15.0, 63023008 }, Marker{ 1, 157, -817.013, -23.335, -2094.209, 15.0, 63023009 }, Marker{ 2, 157, -1008.504, -15.671, -2189.606, 15.0, 63023010 } } },
        Placement{ 13024, "SimpleContentGL13024", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201403 }, std::vector<std::uint32_t>{ 2201403 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 63024000, 63024001, 63024002 }, std::vector<std::uint32_t>{ 63024003, 63024004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -753.232, -23.387, -2132.357, 15.0, 63024005 }, Marker{ 1, 157, -908.632, -35.706, -2217.083, 15.0, 63024006 }, Marker{ 2, 157, -701.191, 10.436, -1964.291, 15.0, 63024007 } } },
        Placement{ 13025, "SimpleContentGL13025", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2207604 }, std::vector<std::uint32_t>{ 2207604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 63025000 }, std::vector<std::uint32_t>{ 63025001, 63025002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -784.828, -23.094, -2265.965, 15.0, 63025003 }, Marker{ 1, 157, -904.36, -33.296, -2159.759, 15.0, 63025004 }, Marker{ 2, 157, -937.873, -15.359, -2351.395, 15.0, 63025005 } } },
        Placement{ 13026, "SimpleContentGL13026", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 63026000, 63026001, 63026002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -701.191, 10.436, -1964.291, 15.0, 63026003 }, Marker{ 1, 157, -822.858, -23.518, -2096.186, 15.0, 63026004 }, Marker{ 2, 157, -972.641, -19.704, -2091.683, 15.0, 63026005 } } },
        Placement{ 13027, "SimpleContentGL13027", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -839.491, -15.85, -2031.993, 15.0, 63027000 }, Marker{ 1, 157, -817.927, -36.362, -2210.079, 15.0, 63027001 }, Marker{ 2, 157, -1000.795, -16.098, -2130.073, 15.0, 63027002 } } },
        Placement{ 13028, "SimpleContentGL13028", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201403 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 63028000, 63028001, 63028002, 63028003, 63028004, 63028005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 157, -974.878, -19.332, -2101.695, 15.0, 63028006 }, Marker{ 1, 157, -843.355, -15.709, -2035.035, 15.0, 63028007 }, Marker{ 2, 157, -1011.279, -16.963, -2277.8, 15.0, 63028008 } } },
        Placement{ 1019, "SimpleContentGL1019", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206625 }, std::vector<std::uint32_t>{ 2206623 }, std::vector<std::uint32_t>{ 2206624 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12009 }, AimGroups{ std::vector<std::uint32_t>{ 64019000, 64019001, 64019002, 64019003, 64019004, 64019005 }, std::vector<std::uint32_t>{ 64019006 }, std::vector<std::uint32_t>{ 64019007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -484.951, 71.793, -2188.51, 15.0, 64019008 }, Marker{ 1, 135, -474.951, 71.793, -2188.51, 15.0, 64019009 }, Marker{ 2, 135, -479.951, 71.793, -2183.51, 15.0, 64019010 } } },
        Placement{ 1020, "SimpleContentGL1020", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2210701 }, std::vector<std::uint32_t>{ 2210702 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, AimGroups{ std::vector<std::uint32_t>{ 64020000 }, std::vector<std::uint32_t>{ 64020001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -501.838, 70.041, -2324.509, 15.0, 64020002 }, Marker{ 1, 135, 1.544, 62.5, -2239.507, 15.0, 64020003 }, Marker{ 2, 135, -496.838, 70.041, -2319.509, 15.0, 64020004 } } },
        Placement{ 10921, "SimpleContentGL10921", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205404 }, std::vector<std::uint32_t>{ 2205402 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -40.276, 76.674, -2511.759, 15.0, 60921012 }, Marker{ 1, 135, -30.276, 76.674, -2511.759, 15.0, 60921013 }, Marker{ 2, 135, -35.276, 76.674, -2506.759, 15.0, 60921014 } } },
        Placement{ 10922, "SimpleContentGL10922", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200602 }, std::vector<std::uint32_t>{ 2201301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60922000, 60922001, 60922002, 60922003, 60922004, 60922005, 60922006 }, std::vector<std::uint32_t>{ 60922007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -452.83, 71.146, -2566.802, 15.0, 60922008 }, Marker{ 1, 135, -511.909, 69.547, -2374.933, 15.0, 60922009 }, Marker{ 2, 135, -447.83, 71.146, -2561.802, 15.0, 60922010 } } },
        Placement{ 10923, "SimpleContentGL10923", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201413 }, std::vector<std::uint32_t>{ 2202302 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60923000, 60923001, 60923003, 60923004 }, std::vector<std::uint32_t>{ 60923002, 60923005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, 72.409, 59.971, -2214.085, 15.0, 60923006 }, Marker{ 1, 135, 73.541, 69.51, -2393.446, 15.0, 60923007 }, Marker{ 2, 135, 210.193, 41.957, -2335.624, 15.0, 60923008 } } },
        Placement{ 10924, "SimpleContentGL10924", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201413 }, std::vector<std::uint32_t>{ 2201413 }, std::vector<std::uint32_t>{ 2201413 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60924000, 60924001, 60924002, 60924003, 60924004, 60924005 }, std::vector<std::uint32_t>{ 60924006, 60924007 }, std::vector<std::uint32_t>{ 60924008, 60924009 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -512.071, 74.325, -2051.444, 15.0, 60924010 }, Marker{ 1, 135, -445.556, 69.639, -2197.602, 15.0, 60924011 }, Marker{ 2, 135, -507.567, 69.22, -2136.382, 15.0, 60924012 } } },
        Placement{ 10925, "SimpleContentGL10925", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60925000, 60925001, 60925002, 60925003, 60925004, 60925005, 60925006, 60925007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -77.946, 76.447, -2485.363, 15.0, 60925008 }, Marker{ 1, 135, 92.008, 70.359, -2317.231, 15.0, 60925009 }, Marker{ 2, 135, -76.952, 76.937, -2467.332, 15.0, 60925010 } } },
        Placement{ 10926, "SimpleContentGL10926", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -509.246, 69.137, -2286.618, 15.0, 60926000 }, Marker{ 1, 135, -488.424, 79.652, -2456.741, 15.0, 60926001 }, Marker{ 2, 135, -90.912, 60.519, -2242.374, 15.0, 60926002 } } },
        Placement{ 10927, "SimpleContentGL10927", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205404 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{ 60927000, 60927001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -430.219, 71.976, -2313.039, 15.0, 60927002 }, Marker{ 1, 135, -420.219, 71.976, -2313.039, 15.0, 60927003 }, Marker{ 2, 135, -425.219, 71.976, -2308.039, 15.0, 60927004 } } },
        Placement{ 10928, "SimpleContentGL10928", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, 143.227, 68.465, -2546.948, 15.0, 60928000 }, Marker{ 1, 135, 153.227, 68.465, -2546.948, 15.0, 60928001 }, Marker{ 2, 135, 148.227, 68.465, -2541.948, 15.0, 60928002 } } },
        Placement{ 10929, "SimpleContentGL10929", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10071 }, AimGroups{ std::vector<std::uint32_t>{ 60929000, 60929001, 60929002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -571.122, 70.346, -2422.551, 15.0, 60929003 }, Marker{ 1, 135, -436.726, 72.78, -2509.269, 15.0, 60929004 }, Marker{ 2, 135, -411.335, 73.794, -2311.637, 15.0, 60929005 } } },
        Placement{ 10930, "SimpleContentGL10930", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60930000, 60930001, 60930002, 60930003, 60930004, 60930005, 60930006, 60930007, 60930008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60930009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60930010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60930011 } } },
        Placement{ 10931, "SimpleContentGL10931", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60931000, 60931001, 60931002, 60931003, 60931004, 60931005, 60931006, 60931007, 60931008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60931009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60931010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60931011 } } },
        Placement{ 10932, "SimpleContentGL10932", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60932000, 60932001, 60932002, 60932003, 60932004, 60932005, 60932006, 60932007, 60932008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60932009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60932010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60932011 } } },
        Placement{ 10933, "SimpleContentGL10933", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60933000, 60933001, 60933002, 60933003, 60933004, 60933005, 60933006, 60933007, 60933008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60933009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60933010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60933011 } } },
        Placement{ 10934, "SimpleContentGL10934", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60934000, 60934001, 60934002, 60934003, 60934004, 60934005, 60934006, 60934007, 60934008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60934009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60934010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60934011 } } },
        Placement{ 10935, "SimpleContentGL10935", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60935000, 60935001, 60935002, 60935003, 60935004, 60935005, 60935006, 60935007, 60935008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -282.181, 77.63, -2260.79, 15.0, 60935009 }, Marker{ 1, 135, -274.181, 77.63, -2260.79, 15.0, 60935010 }, Marker{ 2, 135, -278.181, 77.63, -2255.79, 15.0, 60935011 } } },
        Placement{ 10981, "SimpleContentGL10981", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60981000, 60981001, 60981002, 60981003, 60981004, 60981005, 60981006, 60981007, 60981008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60981009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60981010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60981011 } } },
        Placement{ 10982, "SimpleContentGL10982", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60982000, 60982001, 60982002, 60982003, 60982004, 60982005, 60982006, 60982007, 60982008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60982009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60982010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60982011 } } },
        Placement{ 10983, "SimpleContentGL10983", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60983000, 60983001, 60983002, 60983003, 60983004, 60983005, 60983006, 60983007, 60983008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60983009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60983010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60983011 } } },
        Placement{ 10984, "SimpleContentGL10984", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60984000, 60984001, 60984002, 60984003, 60984004, 60984005, 60984006, 60984007, 60984008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60984009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60984010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60984011 } } },
        Placement{ 10985, "SimpleContentGL10985", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60985000, 60985001, 60985002, 60985003, 60985004, 60985005, 60985006, 60985007, 60985008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60985009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60985010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60985011 } } },
        Placement{ 10986, "SimpleContentGL10986", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60986000, 60986001, 60986002, 60986003, 60986004, 60986005, 60986006, 60986007, 60986008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60986009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60986010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60986011 } } },
        Placement{ 10987, "SimpleContentGL10987", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60987000, 60987001, 60987002, 60987003, 60987004, 60987005, 60987006, 60987007, 60987008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60987009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60987010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60987011 } } },
        Placement{ 10988, "SimpleContentGL10988", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60988000, 60988001, 60988002, 60988003, 60988004, 60988005, 60988006, 60988007, 60988008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -127.315, 60.061, -1438.8, 15.0, 60988009 }, Marker{ 1, 135, -119.315, 60.061, -1438.8, 15.0, 60988010 }, Marker{ 2, 135, -123.315, 60.061, -1433.8, 15.0, 60988011 } } },
        Placement{ 11041, "SimpleContentGL11041", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61041000, 61041001, 61041002, 61041003, 61041004, 61041005, 61041006, 61041007, 61041008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61041009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61041010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61041011 } } },
        Placement{ 11042, "SimpleContentGL11042", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61042000, 61042001, 61042002, 61042003, 61042004, 61042005, 61042006, 61042007, 61042008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61042009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61042010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61042011 } } },
        Placement{ 11043, "SimpleContentGL11043", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61043000, 61043001, 61043002, 61043003, 61043004, 61043005, 61043006, 61043007, 61043008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61043009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61043010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61043011 } } },
        Placement{ 11044, "SimpleContentGL11044", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61044000, 61044001, 61044002, 61044003, 61044004, 61044005, 61044006, 61044007, 61044008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61044009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61044010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61044011 } } },
        Placement{ 11045, "SimpleContentGL11045", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61045000, 61045001, 61045002, 61045003, 61045004, 61045005, 61045006, 61045007, 61045008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61045009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61045010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61045011 } } },
        Placement{ 11046, "SimpleContentGL11046", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61046000, 61046001, 61046002, 61046003, 61046004, 61046005, 61046006, 61046007, 61046008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61046009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61046010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61046011 } } },
        Placement{ 11047, "SimpleContentGL11047", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61047000, 61047001, 61047002, 61047003, 61047004, 61047005, 61047006, 61047007, 61047008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61047009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61047010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61047011 } } },
        Placement{ 11048, "SimpleContentGL11048", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61048000, 61048001, 61048002, 61048003, 61048004, 61048005, 61048006, 61048007, 61048008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -324.322, 52.835, -1823.68, 15.0, 61048009 }, Marker{ 1, 135, -316.322, 52.835, -1823.68, 15.0, 61048010 }, Marker{ 2, 135, -320.322, 52.835, -1818.68, 15.0, 61048011 } } },
        Placement{ 3264, "SimpleContentGL3264", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2948, 1200052, 3, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53264011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53264012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53264013 } } },
        Placement{ 3266, "SimpleContentGL3266", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2949, 1200052, 0, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53266011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53266012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53266013 } } },
        Placement{ 3464, "SimpleContentGL3464", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2950, 1200054, 3, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53464011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53464012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53464013 } } },
        Placement{ 3466, "SimpleContentGL3466", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2951, 1200054, 0, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53466011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53466012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53466013 } } },
        Placement{ 3664, "SimpleContentGL3664", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2952, 1200057, 3, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53664011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53664012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53664013 } } },
        Placement{ 3666, "SimpleContentGL3666", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2953, 1200057, 0, -278.181, 77.63, -2260.79, 4.0, std::array<std::uint8_t, 5>{ 4, 5, 6, 7, 8 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 135, -278.181, 77.63, -2260.79, 4.0, 53666011 }, Marker{ 1, 135, -270.181, 77.63, -2260.79, 4.0, 53666012 }, Marker{ 2, 135, -278.181, 77.63, -2252.79, 4.0, 53666013 } } },
        Placement{ 1001, "SimpleContentGL1001", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280203 }, std::vector<std::uint32_t>{ 2280207 }, std::vector<std::uint32_t>{ 2280211 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12001 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1345.99, 45.27, -725.38, 15.0, 64001010 }, Marker{ 1, 129, -1335.99, 45.27, -725.38, 15.0, 64001011 }, Marker{ 2, 129, -1340.99, 45.27, -720.38, 15.0, 64001012 } } },
        Placement{ 10881, "SimpleContentGL10881", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205602 }, std::vector<std::uint32_t>{ 2204102 }, std::vector<std::uint32_t>{ 2204305 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 60881000, 60881001, 60881002 }, std::vector<std::uint32_t>{ 60881003, 60881004, 60881005, 60881006 }, std::vector<std::uint32_t>{ 60881007 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1081.944, 46.376, -894.745, 15.0, 60881008 }, Marker{ 1, 129, -1250.364, 44.891, -817.529, 15.0, 60881009 }, Marker{ 2, 129, -1133.099, 45.639, -836.226, 15.0, 60881010 } } },
        Placement{ 10882, "SimpleContentGL10882", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200101 }, std::vector<std::uint32_t>{ 2202701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10012 }, AimGroups{ std::vector<std::uint32_t>{ 60882000, 60882001, 60882002, 60882003 }, std::vector<std::uint32_t>{ 60882004, 60882005, 60882006, 60882007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1178.746, 41.779, -993.674, 15.0, 60882008 }, Marker{ 1, 129, -1121.607, 24.837, -1048.474, 15.0, 60882009 }, Marker{ 2, 129, -1173.746, 41.779, -988.674, 15.0, 60882010 } } },
        Placement{ 10883, "SimpleContentGL10883", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200101 }, std::vector<std::uint32_t>{ 2204102 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60883000, 60883001 }, std::vector<std::uint32_t>{ 60883002, 60883003 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -996.88, 61.71, -1122.79, 15.0, 60883004 }, Marker{ 1, 129, -980.88, 61.71, -1122.79, 15.0, 60883005 }, Marker{ 2, 129, -988.88, 61.71, -1109.79, 15.0, 60883006 } } },
        Placement{ 10884, "SimpleContentGL10884", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202601 }, std::vector<std::uint32_t>{ 2201401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60884000 }, std::vector<std::uint32_t>{ 60884001, 60884002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1194.79, 41.85, -816.911, 15.0, 60884003 }, Marker{ 1, 129, -1254.007, 48.225, -881.461, 15.0, 60884004 }, Marker{ 2, 129, -1189.79, 41.85, -811.911, 15.0, 60884005 } } },
        Placement{ 10885, "SimpleContentGL10885", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205304 }, std::vector<std::uint32_t>{ 2205304 }, std::vector<std::uint32_t>{ 2205304 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60885000, 60885001, 60885002, 60885003 }, std::vector<std::uint32_t>{ 60885004, 60885005 }, std::vector<std::uint32_t>{ 60885010, 60885011 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1184.769, 52.373, -949.264, 15.0, 60885018 }, Marker{ 1, 129, -1206.646, 46.009, -860.531, 15.0, 60885019 }, Marker{ 2, 129, -1210.898, 45.742, -854.597, 15.0, 60885020 } } },
        Placement{ 10886, "SimpleContentGL10886", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2204002 }, std::vector<std::uint32_t>{ 2200101 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60886000, 60886001, 60886002, 60886003, 60886004, 60886005 }, std::vector<std::uint32_t>{ 60886006, 60886007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1118.104, 51.492, -1001.145, 15.0, 60886008 }, Marker{ 1, 129, -1186.654, 50.17, -939.561, 15.0, 60886009 }, Marker{ 2, 129, -1113.104, 51.492, -996.145, 15.0, 60886010 } } },
        Placement{ 10887, "SimpleContentGL10887", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202001 }, std::vector<std::uint32_t>{ 2202001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60887000, 60887001, 60887002, 60887003, 60887004, 60887005 }, std::vector<std::uint32_t>{ 60887006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1058.463, 54.789, -1113.502, 15.0, 60887013 }, Marker{ 1, 129, -1103.79, 54.617, -1036.407, 15.0, 60887014 }, Marker{ 2, 129, -1053.463, 54.789, -1108.502, 15.0, 60887015 } } },
        Placement{ 10888, "SimpleContentGL10888", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{ 2205401 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60888000, 60888001, 60888002, 60888003, 60888004, 60888005 }, std::vector<std::uint32_t>{ 60888006, 60888007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1418.947, 52.019, -811.793, 15.0, 60888014 }, Marker{ 1, 129, -1318.653, 44.288, -824.276, 15.0, 60888015 }, Marker{ 2, 129, -1413.947, 52.019, -806.793, 15.0, 60888016 } } },
        Placement{ 10889, "SimpleContentGL10889", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10889_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10889_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10889_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10889_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10889_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60889000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60889001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60889002 } } },
        Placement{ 10890, "SimpleContentGL10890", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10890_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10890_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10890_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10890_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10890_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60890000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60890001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60890002 } } },
        Placement{ 10891, "SimpleContentGL10891", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10891_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10891_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10891_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10891_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10891_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60891000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60891001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60891002 } } },
        Placement{ 10892, "SimpleContentGL10892", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10892_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10892_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10892_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10892_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10892_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60892000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60892001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60892002 } } },
        Placement{ 10893, "SimpleContentGL10893", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10893_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10893_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10893_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10893_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10893_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60893000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60893001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60893002 } } },
        Placement{ 10894, "SimpleContentGL10894", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10894_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10894_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10894_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10894_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10894_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60894000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60894001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60894002 } } },
        Placement{ 10895, "SimpleContentGL10895", ObjectiveMode::Interact, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<InteractionSource>{ InteractionSource{ 0, 1000001, "guildleve_10895_evidence_00", 0, 0, 0, 0 }, InteractionSource{ 1, 1000001, "guildleve_10895_evidence_01", 1, 0, 0, 0 }, InteractionSource{ 2, 1000001, "guildleve_10895_evidence_02", 2, 0, 0, 0 }, InteractionSource{ 3, 1000001, "guildleve_10895_evidence_03", 0, 0, 0, 0 }, InteractionSource{ 4, 1000001, "guildleve_10895_evidence_04", 1, 0, 0, 0 } }, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -991.88, 61.71, -1120.79, 15.0, 60895000 }, Marker{ 1, 129, -983.88, 61.71, -1120.79, 15.0, 60895001 }, Marker{ 2, 129, -987.88, 61.71, -1114.79, 15.0, 60895002 } } },
        Placement{ 10901, "SimpleContentGL10901", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60901000, 60901001, 60901002, 60901003, 60901004, 60901005, 60901006, 60901007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1825.493, 43.819, -1718.368, 15.0, 60901008 }, Marker{ 1, 129, -1813.918, 50.364, -1557.259, 15.0, 60901009 }, Marker{ 2, 129, -1901.238, 50.873, -1901.363, 15.0, 60901010 } } },
        Placement{ 10902, "SimpleContentGL10902", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202705 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60902000, 60902001, 60902002, 60902003, 60902004, 60902005, 60902006, 60902007, 60902008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1534.325, 52.128, -1314.046, 15.0, 60902009 }, Marker{ 1, 129, -1399.002, 51.168, -1194.023, 15.0, 60902010 }, Marker{ 2, 129, -1529.325, 52.128, -1309.046, 15.0, 60902011 } } },
        Placement{ 10903, "SimpleContentGL10903", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 60903000, 60903001, 60903002, 60903003, 60903004, 60903005, 60903006, 60903007, 60903008, 60903009, 60903010, 60903011, 60903012, 60903013, 60903014, 60903015, 60903016, 60903017, 60903018, 60903019 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1663.929, 47.209, -1312.226, 15.0, 60903020 }, Marker{ 1, 129, -1905.442, 46.211, -1213.638, 15.0, 60903021 }, Marker{ 2, 129, -1699.124, 44.05, -1602.214, 15.0, 60903022 } } },
        Placement{ 10904, "SimpleContentGL10904", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202003 }, std::vector<std::uint32_t>{ 2206004 }, std::vector<std::uint32_t>{ 2201413 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 60904000, 60904001, 60904002 }, std::vector<std::uint32_t>{ 60904003, 60904004, 60904005, 60904006 }, std::vector<std::uint32_t>{ 60904007, 60904008 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1913.354, 46.382, -1098.29, 15.0, 60904009 }, Marker{ 1, 129, -1923.238, 46.471, -1149.616, 15.0, 60904010 }, Marker{ 2, 129, -1905.203, 46.016, -1214.195, 15.0, 60904011 } } },
        Placement{ 10905, "SimpleContentGL10905", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 60905000, 60905001, 60905002, 60905003, 60905004, 60905005, 60905006, 60905007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1762.504, 10.367, -1646.609, 15.0, 60905008 }, Marker{ 1, 129, -1715.206, 44.925, -1328.417, 15.0, 60905009 }, Marker{ 2, 129, -1900.987, 45.688, -1218.889, 15.0, 60905010 } } },
        Placement{ 10906, "SimpleContentGL10906", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1968.996, 46.25, -1146.19, 15.0, 60906000 }, Marker{ 1, 129, -1958.996, 46.25, -1146.19, 15.0, 60906001 }, Marker{ 2, 129, -1963.996, 46.25, -1141.19, 15.0, 60906002 } } },
        Placement{ 10907, "SimpleContentGL10907", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203101 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{ 60907000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1905.442, 46.211, -1213.638, 15.0, 60907001 }, Marker{ 1, 129, -1895.442, 46.211, -1213.638, 15.0, 60907002 }, Marker{ 2, 129, -1900.442, 46.211, -1208.638, 15.0, 60907003 } } },
        Placement{ 10908, "SimpleContentGL10908", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10061 }, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1990.534, 43.643, -1842.947, 15.0, 60908000 }, Marker{ 1, 129, -1980.534, 43.643, -1842.947, 15.0, 60908001 }, Marker{ 2, 129, -1985.534, 43.643, -1837.947, 15.0, 60908002 } } },
        Placement{ 10909, "SimpleContentGL10909", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10071 }, AimGroups{ std::vector<std::uint32_t>{ 60909000, 60909001, 60909002 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1958.332, 21.023, -899.47, 15.0, 60909003 }, Marker{ 1, 129, -1848.576, 54.53, -1022.208, 15.0, 60909004 }, Marker{ 2, 129, -1973.504, 44.911, -1073.143, 15.0, 60909005 } } },
        Placement{ 10910, "SimpleContentGL10910", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60910000, 60910001, 60910002, 60910003, 60910004, 60910005, 60910006, 60910007, 60910008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60910009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60910010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60910011 } } },
        Placement{ 10911, "SimpleContentGL10911", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60911000, 60911001, 60911002, 60911003, 60911004, 60911005, 60911006, 60911007, 60911008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60911009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60911010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60911011 } } },
        Placement{ 10912, "SimpleContentGL10912", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60912000, 60912001, 60912002, 60912003, 60912004, 60912005, 60912006, 60912007, 60912008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60912009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60912010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60912011 } } },
        Placement{ 10913, "SimpleContentGL10913", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60913000, 60913001, 60913002, 60913003, 60913004, 60913005, 60913006, 60913007, 60913008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60913009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60913010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60913011 } } },
        Placement{ 10914, "SimpleContentGL10914", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60914000, 60914001, 60914002, 60914003, 60914004, 60914005, 60914006, 60914007, 60914008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60914009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60914010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60914011 } } },
        Placement{ 10915, "SimpleContentGL10915", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 60915000, 60915001, 60915002, 60915003, 60915004, 60915005, 60915006, 60915007, 60915008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1887.47, 53.77, -1372.68, 15.0, 60915009 }, Marker{ 1, 129, -1879.47, 53.77, -1372.68, 15.0, 60915010 }, Marker{ 2, 129, -1883.47, 53.77, -1367.68, 15.0, 60915011 } } },
        Placement{ 11001, "SimpleContentGL11001", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2101701 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61001000, 61001001, 61001002, 61001003, 61001004, 61001005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -644.0, 48.8, -1290.0, 15.0, 61001006 }, Marker{ 1, 129, -628.0, 48.8, -1290.0, 15.0, 61001007 }, Marker{ 2, 129, -636.0, 48.8, -1279.0, 15.0, 61001008 } } },
        Placement{ 11002, "SimpleContentGL11002", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2103401 }, std::vector<std::uint32_t>{ 2101701 }, std::vector<std::uint32_t>{ 2200602 }, std::vector<std::uint32_t>{ 2201307 } }, std::vector<std::uint32_t>{ 10021 }, AimGroups{ std::vector<std::uint32_t>{ 61002000 }, std::vector<std::uint32_t>{ 61002001 }, std::vector<std::uint32_t>{ 61002002 }, std::vector<std::uint32_t>{ 61002003 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -644.0, 48.8, -1290.0, 15.0, 61002004 }, Marker{ 1, 129, -628.0, 48.8, -1290.0, 15.0, 61002005 }, Marker{ 2, 129, -636.0, 48.8, -1279.0, 15.0, 61002006 } } },
        Placement{ 11003, "SimpleContentGL11003", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2201704 }, std::vector<std::uint32_t>{ 2102605 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61003000, 61003001, 61003002, 61003003, 61003004, 61003005 }, std::vector<std::uint32_t>{ 61003006, 61003007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -644.0, 48.8, -1290.0, 15.0, 61003008 }, Marker{ 1, 129, -628.0, 48.8, -1290.0, 15.0, 61003009 }, Marker{ 2, 129, -636.0, 48.8, -1279.0, 15.0, 61003010 } } },
        Placement{ 11005, "SimpleContentGL11005", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61005000, 61005001, 61005002, 61005003, 61005004, 61005005, 61005006, 61005007, 61005008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -640.0, 48.8, -1287.0, 15.0, 61005009 }, Marker{ 1, 129, -632.0, 48.8, -1287.0, 15.0, 61005010 }, Marker{ 2, 129, -636.0, 48.8, -1282.0, 15.0, 61005011 } } },
        Placement{ 11006, "SimpleContentGL11006", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61006000, 61006001, 61006002, 61006003, 61006004, 61006005, 61006006, 61006007, 61006008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -640.0, 48.8, -1287.0, 15.0, 61006009 }, Marker{ 1, 129, -632.0, 48.8, -1287.0, 15.0, 61006010 }, Marker{ 2, 129, -636.0, 48.8, -1282.0, 15.0, 61006011 } } },
        Placement{ 11007, "SimpleContentGL11007", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61007000, 61007001, 61007002, 61007003, 61007004, 61007005, 61007006, 61007007, 61007008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -640.0, 48.8, -1287.0, 15.0, 61007009 }, Marker{ 1, 129, -632.0, 48.8, -1287.0, 15.0, 61007010 }, Marker{ 2, 129, -636.0, 48.8, -1282.0, 15.0, 61007011 } } },
        Placement{ 11008, "SimpleContentGL11008", ObjectiveMode::KillAll, std::uint16_t{ 50 }, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61008000, 61008001, 61008002, 61008003, 61008004, 61008005, 61008006, 61008007, 61008008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -640.0, 48.8, -1287.0, 15.0, 61008009 }, Marker{ 1, 129, -632.0, 48.8, -1287.0, 15.0, 61008010 }, Marker{ 2, 129, -636.0, 48.8, -1282.0, 15.0, 61008011 } } },
        Placement{ 1101, "SimpleContentGL1101", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280107 }, std::vector<std::uint32_t>{ 2204001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12002 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1223.3, 44.72, -613.93, 15.0, 64101012 }, Marker{ 1, 129, -1213.3, 44.72, -613.93, 15.0, 64101013 }, Marker{ 2, 129, -1218.3, 44.72, -608.93, 15.0, 64101014 } } },
        Placement{ 1118, "SimpleContentGL1118", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2289044 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2290097 } }, std::vector<std::uint32_t>{ 12011 }, AimGroups{ std::vector<std::uint32_t>{ 64118000 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 64118001 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1063.678, 53.805, -1098.92, 15.0, 64118002 }, Marker{ 1, 129, -1053.678, 53.805, -1098.92, 15.0, 64118003 }, Marker{ 2, 129, -1058.678, 53.805, -1093.92, 15.0, 64118004 } } },
        Placement{ 3216, "SimpleContentGL3216", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2392, 1200052, 3, -1102.521, 59.384, -1101.946, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1102.521, 59.384, -1101.946, 4.0, 53216011 }, Marker{ 1, 129, -1094.521, 59.384, -1101.946, 4.0, 53216012 }, Marker{ 2, 129, -1102.521, 59.384, -1093.946, 4.0, 53216013 } } },
        Placement{ 3219, "SimpleContentGL3219", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2392, 1200052, 0, -1102.521, 59.384, -1101.946, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1102.521, 59.384, -1101.946, 4.0, 53219011 }, Marker{ 1, 129, -1094.521, 59.384, -1101.946, 4.0, 53219012 }, Marker{ 2, 129, -1102.521, 59.384, -1093.946, 4.0, 53219013 } } },
        Placement{ 3416, "SimpleContentGL3416", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2401, 1200054, 3, -1084.399, 63.5, -1150.489, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1084.399, 63.5, -1150.489, 4.0, 53416011 }, Marker{ 1, 129, -1076.399, 63.5, -1150.489, 4.0, 53416012 }, Marker{ 2, 129, -1084.399, 63.5, -1142.489, 4.0, 53416013 } } },
        Placement{ 3419, "SimpleContentGL3419", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2401, 1200054, 0, -1084.399, 63.5, -1150.489, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1084.399, 63.5, -1150.489, 4.0, 53419011 }, Marker{ 1, 129, -1076.399, 63.5, -1150.489, 4.0, 53419012 }, Marker{ 2, 129, -1084.399, 63.5, -1142.489, 4.0, 53419013 } } },
        Placement{ 3616, "SimpleContentGL3616", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2537, 1200057, 3, -1034.946, 42.542, -545.079, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1034.946, 42.542, -545.079, 4.0, 53616011 }, Marker{ 1, 129, -1026.946, 42.542, -545.079, 4.0, 53616012 }, Marker{ 2, 129, -1034.946, 42.542, -537.079, 4.0, 53616013 } } },
        Placement{ 3619, "SimpleContentGL3619", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 2537, 1200057, 0, -1034.946, 42.542, -545.079, 4.0, std::array<std::uint8_t, 5>{ 1, 2, 3, 4, 5 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 129, -1034.946, 42.542, -545.079, 4.0, 53619011 }, Marker{ 1, 129, -1026.946, 42.542, -545.079, 4.0, 53619012 }, Marker{ 2, 129, -1034.946, 42.542, -537.079, 4.0, 53619013 } } },
        Placement{ 1005, "SimpleContentGL1005", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2206301 }, std::vector<std::uint32_t>{ 2206301 }, std::vector<std::uint32_t>{ 2206301 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 12006 }, AimGroups{ std::vector<std::uint32_t>{ 64005000, 64005001, 64005002, 64005003 }, std::vector<std::uint32_t>{ 64005004, 64005005, 64005006, 64005007, 64005008, 64005009 }, std::vector<std::uint32_t>{ 64005010, 64005011, 64005012, 64005013, 64005014, 64005015, 64005016, 64005017, 64005018 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -877.39, 86.56, 529.68, 15.0, 64005019 }, Marker{ 1, 172, -867.39, 86.56, 529.68, 15.0, 64005020 }, Marker{ 2, 172, -872.39, 86.56, 534.68, 15.0, 64005021 } } },
        Placement{ 1104, "SimpleContentGL1104", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280121 }, std::vector<std::uint32_t>{ 2203902 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2203904 } }, std::vector<std::uint32_t>{ 12006 }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1043.91, 92.02, 299.4, 15.0, 64104012 }, Marker{ 1, 172, -1033.91, 92.02, 299.4, 15.0, 64104013 }, Marker{ 2, 172, -1038.91, 92.02, 304.4, 15.0, 64104014 } } },
        Placement{ 11661, "SimpleContentGL11661", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280101 }, std::vector<std::uint32_t>{ 2280105 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1302.078, 55.421, -286.467, 15.0, 61661010 }, Marker{ 1, 172, -1364.585, 51.292, -337.837, 15.0, 61661011 }, Marker{ 2, 172, -1385.449, 53.006, -470.528, 15.0, 61661012 } } },
        Placement{ 11662, "SimpleContentGL11662", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200901 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61662000, 61662001, 61662002, 61662003, 61662004, 61662005, 61662006, 61662007, 61662008, 61662009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1577.864, 61.52, -335.504, 15.0, 61662010 }, Marker{ 1, 172, -1567.864, 61.52, -335.504, 15.0, 61662011 }, Marker{ 2, 172, -1572.864, 61.52, -330.504, 15.0, 61662012 } } },
        Placement{ 11663, "SimpleContentGL11663", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2200901 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61663000, 61663001, 61663002, 61663003, 61663004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1318.91, 56.023, -147.597, 15.0, 61663005 }, Marker{ 1, 172, -1302.91, 56.023, -147.597, 15.0, 61663006 }, Marker{ 2, 172, -1310.91, 56.023, -134.597, 15.0, 61663007 } } },
        Placement{ 11664, "SimpleContentGL11664", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 2201901 }, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61664000, 61664001, 61664002, 61664003, 61664004, 61664005, 61664006, 61664007, 61664008, 61664009, 61664010, 61664011, 61664012, 61664013, 61664014, 61664015, 61664016, 61664017, 61664018, 61664019 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1324.91, 56.023, -151.597, 15.0, 61664020 }, Marker{ 1, 172, -1308.91, 56.023, -151.597, 15.0, 61664021 }, Marker{ 2, 172, -1316.91, 56.023, -138.597, 15.0, 61664022 } } },
        Placement{ 11665, "SimpleContentGL11665", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2280117 }, std::vector<std::uint32_t>{ 2280114 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2280120 } }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61665000, 61665001, 61665002, 61665003, 61665004, 61665005 }, std::vector<std::uint32_t>{ 61665006 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 61665007 } }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1222.528, 88.453, -307.57, 15.0, 61665008 }, Marker{ 1, 172, -965.987, 88.475, -280.501, 15.0, 61665009 }, Marker{ 2, 172, -1217.528, 88.453, -302.57, 15.0, 61665010 } } },
        Placement{ 11666, "SimpleContentGL11666", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2209901 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61666000, 61666001, 61666007, 61666008, 61666009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 61666002, 61666003, 61666010, 61666011, 61666012 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1530.05, 56.139, -236.752, 15.0, 61666004 }, Marker{ 1, 172, -1699.837, 55.875, -245.746, 15.0, 61666005 }, Marker{ 2, 172, -1496.416, 50.245, -206.782, 15.0, 61666006 } } },
        Placement{ 11667, "SimpleContentGL11667", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2203903 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10042 }, AimGroups{ std::vector<std::uint32_t>{ 61667000, 61667001, 61667002, 61667003, 61667007, 61667008, 61667009, 61667010, 61667011, 61667012 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1218.267, 58.408, 115.966, 15.0, 61667004 }, Marker{ 1, 172, -1161.769, 56.797, -94.91, 15.0, 61667005 }, Marker{ 2, 172, -1151.827, 56.312, -68.511, 15.0, 61667006 } } },
        Placement{ 11668, "SimpleContentGL11668", ObjectiveMode::KillAndCollect, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202603 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61668000, 61668001 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::vector<MixedItemDrop>{ MixedItemDrop{ 0, 61668000, 0, 12000117, 1 } }, std::array<Marker, 3>{ Marker{ 0, 172, -1318.91, 56.023, -145.597, 15.0, 61668002 }, Marker{ 1, 172, -1308.91, 56.023, -145.597, 15.0, 61668003 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61668004 } } },
        Placement{ 11669, "SimpleContentGL11669", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61669000, 61669001, 61669002, 61669003, 61669004, 61669005, 61669006, 61669007, 61669008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61669009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61669010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61669011 } } },
        Placement{ 11670, "SimpleContentGL11670", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61670000, 61670001, 61670002, 61670003, 61670004, 61670005, 61670006, 61670007, 61670008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61670009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61670010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61670011 } } },
        Placement{ 11671, "SimpleContentGL11671", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61671000, 61671001, 61671002, 61671003, 61671004, 61671005, 61671006, 61671007, 61671008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61671009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61671010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61671011 } } },
        Placement{ 11672, "SimpleContentGL11672", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61672000, 61672001, 61672002, 61672003, 61672004, 61672005, 61672006, 61672007, 61672008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61672009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61672010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61672011 } } },
        Placement{ 11673, "SimpleContentGL11673", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61673000, 61673001, 61673002, 61673003, 61673004, 61673005, 61673006, 61673007, 61673008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61673009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61673010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61673011 } } },
        Placement{ 11674, "SimpleContentGL11674", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61674000, 61674001, 61674002, 61674003, 61674004, 61674005, 61674006, 61674007, 61674008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61674009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61674010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61674011 } } },
        Placement{ 11675, "SimpleContentGL11675", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::vector<std::uint32_t>{ 9111237 }, std::nullopt, std::vector<std::uint32_t>{ 0 }, AimGroups{ std::vector<std::uint32_t>{ 61675000, 61675001, 61675002, 61675003, 61675004, 61675005, 61675006, 61675007, 61675008 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1317.91, 56.023, -145.597, 15.0, 61675009 }, Marker{ 1, 172, -1309.91, 56.023, -145.597, 15.0, 61675010 }, Marker{ 2, 172, -1313.91, 56.023, -140.597, 15.0, 61675011 } } },
        Placement{ 11681, "SimpleContentGL11681", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2200601 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61681000, 61681001, 61681002, 61681003, 61681004, 61681005, 61681006, 61681007, 61681008, 61681009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -785.877, 88.424, 189.031, 15.0, 61681010 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61681011 }, Marker{ 2, 172, -780.877, 88.424, 194.031, 15.0, 61681012 } } },
        Placement{ 11682, "SimpleContentGL11682", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202003 }, std::vector<std::uint32_t>{ 2204801 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61682000, 61682001, 61682002, 61682003, 61682004, 61682005, 61682006, 61682007, 61682008 }, std::vector<std::uint32_t>{ 61682009 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -770.904, 88.278, 187.162, 15.0, 61682010 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61682011 }, Marker{ 2, 172, -745.486, 88.393, 194.901, 15.0, 61682012 } } },
        Placement{ 11683, "SimpleContentGL11683", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2205606 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61683000, 61683001, 61683002, 61683003, 61683004, 61683005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -766.605, 88.957, 183.42, 15.0, 61683006 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61683007 }, Marker{ 2, 172, -1061.436, 88.175, 443.71, 15.0, 61683008 } } },
        Placement{ 11684, "SimpleContentGL11684", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202003 }, std::vector<std::uint32_t>{ 2202305 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10031 }, AimGroups{ std::vector<std::uint32_t>{ 61684000, 61684001, 61684002, 61684003, 61684004, 61684005 }, std::vector<std::uint32_t>{ 61684006, 61684007 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1009.737, 90.489, 222.743, 15.0, 61684008 }, Marker{ 1, 172, -968.16, 88.866, 201.677, 15.0, 61684009 }, Marker{ 2, 172, -785.877, 88.424, 189.031, 15.0, 61684010 } } },
        Placement{ 11685, "SimpleContentGL11685", ObjectiveMode::KillAll, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202604 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 2204601 }, std::vector<std::uint32_t>{} }, std::vector<std::uint32_t>{ 10041 }, AimGroups{ std::vector<std::uint32_t>{ 61685000, 61685002, 61685004 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{ 61685001, 61685003, 61685005 }, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -773.03, 87.925, 189.561, 15.0, 61685006 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61685007 }, Marker{ 2, 172, -1061.436, 88.175, 443.71, 15.0, 61685008 } } },
        Placement{ 11686, "SimpleContentGL11686", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -750.486, 88.393, 189.901, 15.0, 61686000 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61686001 }, Marker{ 2, 172, -1061.436, 88.175, 443.71, 15.0, 61686002 } } },
        Placement{ 11687, "SimpleContentGL11687", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -785.877, 88.424, 189.031, 15.0, 61687000 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61687001 }, Marker{ 2, 172, -1061.436, 88.175, 443.71, 15.0, 61687002 } } },
        Placement{ 11688, "SimpleContentGL11688", ObjectiveMode::KillForItems, std::nullopt, std::nullopt, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 2202301 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, AimGroups{ std::vector<std::uint32_t>{ 61688000, 61688001, 61688002, 61688003, 61688004, 61688005 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} }, std::nullopt, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -766.605, 88.957, 183.42, 15.0, 61688006 }, Marker{ 1, 172, -1081.28, 88.342, 292.546, 15.0, 61688007 }, Marker{ 2, 172, -1061.436, 88.175, 443.71, 15.0, 61688008 } } },
        Placement{ 4032, "SimpleContentGL4032", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 668, 1200052, 3, -862.121, 120.92, -314.417, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -862.121, 120.92, -314.417, 4.0, 54032011 }, Marker{ 1, 172, -854.121, 120.92, -314.417, 4.0, 54032012 }, Marker{ 2, 172, -862.121, 120.92, -306.417, 4.0, 54032013 } } },
        Placement{ 4035, "SimpleContentGL4035", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 668, 1200052, 0, -862.121, 120.92, -314.417, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -862.121, 120.92, -314.417, 4.0, 54035011 }, Marker{ 1, 172, -854.121, 120.92, -314.417, 4.0, 54035012 }, Marker{ 2, 172, -862.121, 120.92, -306.417, 4.0, 54035013 } } },
        Placement{ 4048, "SimpleContentGL4048", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 826, 1200052, 3, -893.002, 57.597, 70.501, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -893.002, 57.597, 70.501, 4.0, 54048011 }, Marker{ 1, 172, -885.002, 57.597, 70.501, 4.0, 54048012 }, Marker{ 2, 172, -893.002, 57.597, 78.501, 4.0, 54048013 } } },
        Placement{ 4051, "SimpleContentGL4051", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 826, 1200052, 0, -893.002, 57.597, 70.501, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -893.002, 57.597, 70.501, 4.0, 54051011 }, Marker{ 1, 172, -885.002, 57.597, 70.501, 4.0, 54051012 }, Marker{ 2, 172, -893.002, 57.597, 78.501, 4.0, 54051013 } } },
        Placement{ 4232, "SimpleContentGL4232", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 670, 1200054, 3, -915.558, 117.51, -272.32, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -915.558, 117.51, -272.32, 4.0, 54232011 }, Marker{ 1, 172, -907.558, 117.51, -272.32, 4.0, 54232012 }, Marker{ 2, 172, -915.558, 117.51, -264.32, 4.0, 54232013 } } },
        Placement{ 4235, "SimpleContentGL4235", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 670, 1200054, 0, -915.558, 117.51, -272.32, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -915.558, 117.51, -272.32, 4.0, 54235011 }, Marker{ 1, 172, -907.558, 117.51, -272.32, 4.0, 54235012 }, Marker{ 2, 172, -915.558, 117.51, -264.32, 4.0, 54235013 } } },
        Placement{ 4248, "SimpleContentGL4248", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 836, 1200054, 3, -966.422, 88.927, 146.384, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -966.422, 88.927, 146.384, 4.0, 54248011 }, Marker{ 1, 172, -958.422, 88.927, 146.384, 4.0, 54248012 }, Marker{ 2, 172, -966.422, 88.927, 154.384, 4.0, 54248013 } } },
        Placement{ 4251, "SimpleContentGL4251", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 836, 1200054, 0, -966.422, 88.927, 146.384, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -966.422, 88.927, 146.384, 4.0, 54251011 }, Marker{ 1, 172, -958.422, 88.927, 146.384, 4.0, 54251012 }, Marker{ 2, 172, -966.422, 88.927, 154.384, 4.0, 54251013 } } },
        Placement{ 4448, "SimpleContentGL4448", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 737, 1200057, 3, -1121.611, 52.56, -289.429, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1121.611, 52.56, -289.429, 4.0, 54448011 }, Marker{ 1, 172, -1113.611, 52.56, -289.429, 4.0, 54448012 }, Marker{ 2, 172, -1121.611, 52.56, -281.429, 4.0, 54448013 } } },
        Placement{ 4451, "SimpleContentGL4451", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 737, 1200057, 0, -1121.611, 52.56, -289.429, 4.0, std::array<std::uint8_t, 5>{ 3, 4, 5, 6, 7 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1121.611, 52.56, -289.429, 4.0, 54451011 }, Marker{ 1, 172, -1113.611, 52.56, -289.429, 4.0, 54451012 }, Marker{ 2, 172, -1121.611, 52.56, -281.429, 4.0, 54451013 } } },
        Placement{ 4464, "SimpleContentGL4464", ObjectiveMode::GatherPoints, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 737, 1200057, 3, -1121.611, 52.56, -289.429, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1121.611, 52.56, -289.429, 4.0, 54464011 }, Marker{ 1, 172, -1113.611, 52.56, -289.429, 4.0, 54464012 }, Marker{ 2, 172, -1121.611, 52.56, -281.429, 4.0, 54464013 } } },
        Placement{ 4467, "SimpleContentGL4467", ObjectiveMode::GatherItems, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::vector<GatheringSource>{ GatheringSource{ 737, 1200057, 0, -1121.611, 52.56, -289.429, 4.0, std::array<std::uint8_t, 5>{ 2, 3, 4, 5, 6 } } }, std::nullopt, std::nullopt, std::array<Marker, 3>{ Marker{ 0, 172, -1121.611, 52.56, -289.429, 4.0, 54467011 }, Marker{ 1, 172, -1113.611, 52.56, -289.429, 4.0, 54467012 }, Marker{ 2, 172, -1121.611, 52.56, -281.429, 4.0, 54467013 } } },
    };
}

struct NativePlacementInputs
{
    GuildlevesResult                  catalog      = QueryGuildleves{}.GetGuildleves();
    ItemsResult                       items        = QueryItems{}.GetItems();
    data::Population                  population   = data::LoadMobPopulation(items.entries);
    AetheryteSpawnsResult             camps        = QueryAetheryteSpawns{}.GetAetheryteSpawns();
    AetheryteSpawnRegistryBuildResult campRegistry = BuildAetheryteSpawnRegistry(camps.spawns);

    ValidationContext Context() const
    {
        return { catalog.entries, items.entries, population.actorClasses, *campRegistry.registry };
    }

    void RequireValid() const
    {
        REQUIRE(catalog.Succeeded());
        REQUIRE(items.Succeeded());
        REQUIRE(camps.Succeeded());
        REQUIRE(campRegistry.Succeeded());
        REQUIRE(campRegistry.registry);
    }
};

// Read once per process; each case mutates its own copy.
NativePlacementInputs LoadedNativePlacementInputs()
{
    static const NativePlacementInputs loaded;
    return loaded;
}

auto LoadedPlacementRecords()
{
    static const auto loaded = data::LoadGuildlevePlacementFiles();
    return loaded;
}

void CheckDouble(double actual, double expected)
{
    CHECK(std::bit_cast<std::uint64_t>(actual) == std::bit_cast<std::uint64_t>(expected));
}

void RequireFreezeFailure(std::vector<Record> records, const ValidationContext& context, std::string_view field)
{
    std::shared_ptr<const Snapshot> published;
    try
    {
        published = Freeze(std::move(records), context);
        FAIL("invalid definition unexpectedly published");
    }
    catch (const std::runtime_error& error)
    {
        CHECK(std::string(error.what()).find(field) != std::string::npos);
        CHECK(std::string(error.what()).find("guildleve") != std::string::npos);
    }
    CHECK_FALSE(published);
}

} // namespace

TEST_CASE("Guildleve faction credit loads a full uint16 and rejects NULL and overflow", "[map][guildleve][guildleves]")
{
    SECTION("append preserves every consumed field and accepts full uint16")
    {
        ScopedFakeDatabase fake;
        auto               row = MakeGuildleveRow();
        row[26]                = std::int64_t{ 65535 };
        fake.db.enqueueSelect(kColumns, { row });
        auto result = QueryGuildleves{}.GetGuildleves();
        REQUIRE(result.Succeeded());
        REQUIRE(result.entries.size() == 1);
        CHECK(result.entries[0].factionCreditRequired == 65535);
        CHECK_FALSE(result.entries[0].placement);
        CHECK(result.entries[0].mob4 == 0);
    }
    SECTION("NULL fails without partial entries")
    {
        ScopedFakeDatabase fake;
        auto               row = MakeGuildleveRow();
        row[26]                = Cell{};
        fake.db.enqueueSelect(kColumns, { MakeGuildleveRow(), row });
        auto result = QueryGuildleves{}.GetGuildleves();
        CHECK_FALSE(result.Succeeded());
        CHECK(result.entries.empty());
        CHECK(result.dbStatus.message.find("index 1, id 12487") != std::string::npos);
    }
    SECTION("overflow fails without partial entries")
    {
        ScopedFakeDatabase fake;
        auto               row = MakeGuildleveRow();
        row[26]                = std::int64_t{ 65536 };
        fake.db.enqueueSelect(kColumns, { row });
        auto result = QueryGuildleves{}.GetGuildleves();
        CHECK_FALSE(result.Succeeded());
        CHECK(result.entries.empty());
    }
}

TEST_CASE("Guildleve definitions preserve all 482 typed source records", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    const auto records  = LoadedPlacementRecords();
    const auto expected = ExpectedPlacements();
    REQUIRE(records.size() == expected.size());
    REQUIRE(expected.size() == 482);
    const auto frozen = Freeze(records, native.Context());
    REQUIRE(frozen->placements.size() == expected.size());
    std::set<ObjectiveMode> modes;
    std::size_t             overrides = 0, level100 = 0;
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        INFO(records[index].file);
        INFO(expected[index].guildleveId);
        CHECK(WithoutDirectorBlocks(records[index].placement) == expected[index]);
        CHECK(WithoutDirectorBlocks(frozen->placements[index]) == expected[index]);
        const auto& actual = frozen->placements[index];
        modes.insert(actual.objectiveMode);
        overrides += actual.campOverride.has_value();
        level100 += actual.encounterLevel.has_value();
        for (std::size_t marker = 0; marker < 3; ++marker)
        {
            const auto& a = actual.markers[marker];
            const auto& e = expected[index].markers[marker];
            CheckDouble(a.x, e.x);
            CheckDouble(a.y, e.y);
            CheckDouble(a.z, e.z);
            CheckDouble(a.radius, e.radius);
        }
        if (actual.gatheringSources)
        {
            for (std::size_t source = 0; source < actual.gatheringSources->size(); ++source)
            {
                const auto& a = (*actual.gatheringSources)[source];
                const auto& e = (*expected[index].gatheringSources)[source];
                CheckDouble(a.x, e.x);
                CheckDouble(a.y, e.y);
                CheckDouble(a.z, e.z);
                CheckDouble(a.radius, e.radius);
            }
        }
    }
    // The collect mode has no shipped leve.
    CHECK(modes.size() == 7);
    // Faction blocks are pinned by id to the faction of the catalog authority.
    // Horn and Hand has none.
    std::map<std::uint32_t, std::uint8_t> factions;
    for (const auto& actual : frozen->placements)
    {
        if (actual.faction)
        {
            factions.emplace(actual.guildleveId, actual.faction->id);
            CHECK(actual.faction->creditReward == 10);
        }
    }
    CHECK(factions.size() == 39);
    for (const std::uint32_t id : { 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020 })
    {
        CHECK(factions[id] == 1);
    }
    for (const std::uint32_t id : { 1101, 1102, 1103, 1104, 1105, 1106, 1107, 1108, 1109, 1110, 1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1119 })
    {
        CHECK(factions[id] == 2);
    }
    CHECK(overrides == 37);
    CHECK(level100 == 45);
    const auto displayReference   = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [](const auto& entry)
                                                 {
                                                   return entry.guildleveId == 12421;
                                                 });
    const auto referencePlacement = std::find_if(frozen->placements.begin(), frozen->placements.end(), [](const auto& placement)
                                                 {
                                                     return placement.guildleveId == 12421;
                                                 });
    REQUIRE(displayReference != native.catalog.entries.end());
    REQUIRE(referencePlacement != frozen->placements.end());
    CHECK(displayReference->aim3 == 0);
    CHECK(displayReference->mob3 == 3205901);
    REQUIRE(referencePlacement->targetActorClassesByAim);
    REQUIRE(referencePlacement->targetBattleNpcIdsByAim);
    CHECK((*referencePlacement->targetActorClassesByAim)[2].empty());
    CHECK((*referencePlacement->targetBattleNpcIdsByAim)[2].empty());
    std::shared_ptr<const Placement> retained;
    std::weak_ptr<const Snapshot>    owner;
    {
        auto snapshot = Freeze(records, native.Context());
        owner         = snapshot;
        retained      = std::shared_ptr<const Placement>(snapshot, &snapshot->placements.front());
    }
    CHECK_FALSE(owner.expired());
    CHECK(WithoutDirectorBlocks(*retained) == expected.front());
    retained.reset();
    CHECK(owner.expired());
}

TEST_CASE("Guildleve definition decoder rejects causal field corruptions", "[map][guildleve][guildleves]")
{
    const auto path     = std::filesystem::path("data/guildleves/cassiopeia_hollow/11421.yaml");
    const auto original = data::ReadFile(path);
    const auto reject   = [&](std::string text, std::string_view field)
    {
        try
        {
            static_cast<void>(Decode(text));
            FAIL("invalid definition decoded");
        }
        catch (const std::exception& error)
        {
            CHECK(std::string(error.what()).find(field) != std::string::npos);
        }
    };
    const auto changed = [&](std::string_view before, std::string_view after)
    {
        std::string result = original;
        const auto  at     = result.find(before);
        REQUIRE(at != std::string::npos);
        result.replace(at, before.size(), after);
        return result;
    };
    SECTION("unknown field")
    {
        reject(original + "unknown: 1\n", "unknown");
    }
    SECTION("duplicate YAML field")
    {
        reject(original + "guildleve_id: 11421\n", "duplicate");
    }
    SECTION("removed source field")
    {
        reject(original + "source: retail\n", "source");
    }
    SECTION("unknown objective mode")
    {
        reject(changed("kill_all", "unknown_mode"), "objective_mode");
    }
    SECTION("uint32 overflow")
    {
        reject(changed("guildleve_id: 11421", "guildleve_id: 4294967296"), "guildleve_id");
    }
    SECTION("nonfinite coordinate")
    {
        reject(changed("x: 987.711", "x: .inf"), "x");
    }
    SECTION("nonpositive radius")
    {
        reject(changed("radius: 15.0", "radius: 0"), "radius");
    }
    SECTION("quoted integer is not an integer")
    {
        reject(changed("anchor_battle_npc_id: 61421011", "anchor_battle_npc_id: '61421011'"), "anchor_battle_npc_id");
    }
    SECTION("retired enabled flag")
    {
        reject(original + "enabled: true\n", "unknown YAML field: enabled");
    }
    SECTION("marker index mismatch")
    {
        reject(changed("index: 0", "index: 3"), "markers[0]");
    }
    SECTION("retired difficulty curve")
    {
        reject(original + "difficulty_mob_stat_percent: [100, 125, 150, 175, 200]\n", "unknown YAML field: difficulty_mob_stat_percent");
    }
    SECTION("retired reward quote")
    {
        reject(original + "rewards:\n  gil: 240\n  exp: 1650\n", "unknown YAML field: rewards");
    }
    SECTION("wrong stage order")
    {
        auto       text = data::ReadFile("src/test/tests/data/guildleves/collect_10863.yaml");
        const auto at   = text.find("stage_index: 0");
        REQUIRE(at != std::string::npos);
        text.replace(at, 14, "stage_index: 1");
        reject(text, "interaction_sources[0]");
    }
}

TEST_CASE("Guildleve full-set validation refuses mismatches before publication", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    auto records = LoadedPlacementRecords();
    REQUIRE(records.size() == 482);
    SECTION("duplicate definition")
    {
        records.push_back(records[0]);
        RequireFreezeFailure(std::move(records), native.Context(), "guildleve_id");
    }
    SECTION("duplicate area")
    {
        records[1].placement.contentAreaName = records[0].placement.contentAreaName;
        RequireFreezeFailure(std::move(records), native.Context(), "content_area_name");
    }
    SECTION("missing native catalog row")
    {
        const auto id = records[0].placement.guildleveId;
        std::erase_if(native.catalog.entries, [id](const auto& entry)
                      {
                          return entry.guildleveId == id;
                      });
        RequireFreezeFailure(std::move(records), native.Context(), "missing native catalog row");
    }
    SECTION("catalog objective mismatch")
    {
        const auto id    = records[0].placement.guildleveId;
        auto       entry = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [id](const auto& row)
                                        {
                                      return row.guildleveId == id;
                                        });
        REQUIRE(entry != native.catalog.entries.end());
        entry->objective = 10021;
        RequireFreezeFailure(std::move(records), native.Context(), "kill_objective_codes");
    }
    SECTION("wrong camp")
    {
        records[0].placement.campOverride = 0xffffffffU;
        RequireFreezeFailure(std::move(records), native.Context(), "camp_override");
    }
    SECTION("wrong native camp zone")
    {
        records[0].placement.markers[0].zoneId = 155;
        RequireFreezeFailure(std::move(records), native.Context(), "markers.zone_id");
    }
    SECTION("duplicate projection assignment")
    {
        auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                   {
                                       return row.placement.guildleveId == 11424;
                                   });
        REQUIRE(record != records.end());
        REQUIRE(record->placement.targetBattleNpcIdsByAim);
        auto& groups = *record->placement.targetBattleNpcIdsByAim;
        REQUIRE(!groups[0].empty());
        REQUIRE(!groups[1].empty());
        groups[1][0] = groups[0][0];
        RequireFreezeFailure(std::move(records), native.Context(), "projection assigned more than once");
    }
    SECTION("wrong projection count")
    {
        auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                   {
                                       return row.placement.guildleveId == 11424;
                                   });
        REQUIRE(record != records.end());
        REQUIRE(record->placement.targetBattleNpcIdsByAim);
        auto& groups = *record->placement.targetBattleNpcIdsByAim;
        groups[0].pop_back();
        RequireFreezeFailure(std::move(records), native.Context(), "count does not match catalog aim");
    }
    SECTION("active roster aim still requires a display target")
    {
        auto entry = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [](const auto& row)
                                  {
                                      return row.guildleveId == 12421;
                                  });
        REQUIRE(entry != native.catalog.entries.end());
        REQUIRE(entry->aim1 > 0);
        entry->mob1 = 0;
        RequireFreezeFailure(std::move(records), native.Context(), "catalog.mob");
    }
    SECTION("inactive display reference cannot add an actor class")
    {
        auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                   {
                                       return row.placement.guildleveId == 12421;
                                   });
        REQUIRE(record != records.end());
        REQUIRE(record->placement.targetActorClassesByAim);
        (*record->placement.targetActorClassesByAim)[2].push_back(2105901);
        RequireFreezeFailure(std::move(records), native.Context(), "target_actor_classes_by_aim[2]");
    }
    SECTION("inactive display reference cannot add an objective projection")
    {
        auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                   {
                                       return row.placement.guildleveId == 12421;
                                   });
        REQUIRE(record != records.end());
        REQUIRE(record->placement.targetBattleNpcIdsByAim);
        (*record->placement.targetBattleNpcIdsByAim)[2].push_back(62421009);
        RequireFreezeFailure(std::move(records), native.Context(), "count does not match catalog aim");
    }
    SECTION("unknown native item")
    {
        auto entry = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [&](const auto& row)
                                  {
                                      return row.guildleveId == records[0].placement.guildleveId;
                                  });
        REQUIRE(entry != native.catalog.entries.end());
        entry->item1 = 0xffffffffU;
        RequireFreezeFailure(std::move(records), native.Context(), "catalog.item");
    }
    SECTION("missing native actor class")
    {
        const auto id = (*records[0].placement.targetActorClassesByAim)[0][0];
        native.population.actorClasses.erase(id);
        RequireFreezeFailure(std::move(records), native.Context(), "actor_class_id");
    }
}

TEST_CASE("Guildleve add rules set the count of the item row they credit", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    const auto source = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [](const auto& row)
                                     {
                                         return row.guildleveId == 12487;
                                     });
    REQUIRE(source != native.catalog.entries.end());
    auto       records = LoadedPlacementRecords();
    const auto record  = std::find_if(records.begin(), records.end(), [](const auto& row)
                                      {
                                         return row.placement.guildleveId == 12487;
                                      });
    REQUIRE(record != records.end());
    REQUIRE(record->placement.adds);
    CHECK_NOTHROW(Freeze(records, native.Context()));

    auto entry      = *source;
    entry.placement = std::make_shared<const Placement>(record->placement);
    ApplyAimCredits(entry);
    CHECK(entry.aim1 == 3);
    CHECK(entry.aim2 == 3);
    CHECK(entry.aim3 == 0);
    CHECK(entry.aim4 == 2);

    // A row without a catalog item has nothing to label the count.
    (*record->placement.adds)[0].creditAim = std::uint8_t{ 2 };
    RequireFreezeFailure(records, native.Context(), "credit_aim");
}

TEST_CASE("Guildleve credit award follows the faction block and the faction authorities", "[map][guildleve][guildleves]")
{
    MapLuaGuildleveEntry entry;
    entry.guildleveId = 12487;
    SECTION("a regional leve matched by authority awards the calibration credits to that faction")
    {
        for (const auto& [authority, faction] : std::initializer_list<std::pair<std::uint32_t, std::uint8_t>>{
                 { 40001U, 1 }, { 40065U, 1 }, { 40003U, 2 }, { 40066U, 2 }, { 40004U, 3 }, { 40067U, 3 } })
        {
            entry.authority   = authority;
            const auto reward = FactionCreditAward(entry);
            CHECK(reward.id == faction);
            CHECK(reward.creditReward == kRegionalFactionCredit);
        }
    }
    SECTION("a regional leve matched by objective awards the calibration credits to that faction")
    {
        for (const auto& [objective, faction] : std::initializer_list<std::pair<std::uint32_t, std::uint8_t>>{
                 { 13001U, 1 }, { 13003U, 3 }, { 10012U, 1 }, { 10081U, 2 }, { 10031U, 3 } })
        {
            entry.objective   = objective;
            const auto reward = FactionCreditAward(entry);
            CHECK(reward.id == faction);
            CHECK(reward.creditReward == kRegionalFactionCredit);
        }
    }
    SECTION("the objective 13001 to 13003 outranks the authority and the authority outranks other objectives")
    {
        entry.objective = 13002;
        entry.authority = 40001;
        CHECK(FactionCreditAward(entry).id == 2);
        entry.objective = 10031;
        CHECK(FactionCreditAward(entry).id == 1);
    }
    SECTION("an unmatched leve awards an explicit zero")
    {
        for (const std::uint32_t authority : { 0U, 40002U, 40018U, 40068U })
        {
            entry.authority   = authority;
            const auto reward = FactionCreditAward(entry);
            CHECK(reward.id == 0);
            CHECK(reward.creditReward == 0);
        }
    }
    SECTION("a faction block wins over the authority")
    {
        entry.authority    = 40019;
        auto placement     = std::make_shared<Placement>();
        placement->faction = FactionRules{ 2, 25, std::nullopt };
        entry.placement    = placement;
        const auto reward  = FactionCreditAward(entry);
        CHECK(reward.id == 2);
        CHECK(reward.creditReward == 25);
    }
}

namespace
{

// Globals are installed per hook call, so a test without a hook installs the
// production lookup itself and fails here instead of calling a nil global.
sol::function InstallGuildleveDataLookup(bahamut::lua::LuaHost& host, const std::vector<MapLuaGuildleveEntry>& entries)
{
    REQUIRE(host.SetGlobalCallbackFunction(bahamut::map::MakeGetGuildleveDataFunction(entries)).Succeeded());
    sol::state_view state(host.RawState());
    sol::function   lookup = state["getGuildleveData"];
    REQUIRE(lookup.valid());
    return lookup;
}

void CheckGuildleveBattleSourceJoins(bool itemRoster)
{
    struct CampIdentity
    {
        std::uint32_t zoneId;
        std::uint32_t campId;
        std::uint32_t gateId;
        const char*   campName;
        const char*   gateName;
    };

    constexpr std::array<CampIdentity, 9> camps{
        CampIdentity{ 128, 1280002, 1280007, "Camp_Beardedrock_Aetheryte", "Cedarwood_Aetherytegate" },
        CampIdentity{ 129, 1280003, 1280010, "Camp_Skullvalley_Aetheryte", "Woadwhisper_Aetherytegate" },
        CampIdentity{ 130, 1280005, 1280012, "Camp_Bloodshore_Aetheryte", "Tigerhelm_Aetherytegate" },
        CampIdentity{ 170, 1280032, 1280037, "Camp_Blackbrush_Aetheryte", "Cactusbasin_Aetherytegate" },
        CampIdentity{ 171, 1280033, 1280041, "Camp_Drybone_Aetheryte", "Sandgate_Aetherytegate" },
        CampIdentity{ 172, 1280034, 1280042, "Camp_Horizon_Aetheryte", "Nophicaswells_Aetherytegate" },
        CampIdentity{ 150, 1280062, 1280067, "Camp_Bentbranch_Aetheryte", "Humblehearth_Aetherytegate" },
        CampIdentity{ 152, 1280064, 1280073, "Camp_Emeraldmoss_Aetheryte", "Treespeak_Aetherytegate" },
        CampIdentity{ 154, 1280066, 1280079, "Camp_Tranquil_Aetheryte", "Silentarbor_Aetherytegate" },
    };
    const auto& data       = *bahamut::test::ProductionMapStaticData();
    const auto  aetherytes = QueryAetheryteSpawns{}.GetAetheryteSpawns();
    REQUIRE(aetherytes.Succeeded());
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    const auto            spawnPoints = data.mobSpawnPoints.SpawnPoints();
    LuaHostMapRuntime     runtime(host, {}, {}, data.items, {}, {}, std::vector<MapContentBattleSpawnPoint>(spawnPoints.begin(), spawnPoints.end()), data.guildleves);
    sol::state_view       state(host.RawState());
    const sol::function   getGuildleveData = InstallGuildleveDataLookup(host, data.guildleves);
    for (const auto& camp : camps)
    {
        CHECK(std::find(AetheryteGatePairs().begin(), AetheryteGatePairs().end(), std::pair{ camp.campId, camp.gateId }) != AetheryteGatePairs().end());
        const auto actors = bahamut::test::ProductionActorSpawnDefinitions(camp.zoneId);
        for (const auto& [id, name] : { std::pair{ camp.campId, camp.campName }, std::pair{ camp.gateId, camp.gateName } })
        {
            const auto actor = std::find_if(actors.begin(), actors.end(), [&](const auto& entry)
                                            {
                                                return entry.uniqueId == name && entry.privateAreaName.empty();
                                            });
            REQUIRE(actor != actors.end());
            CHECK(actor->actorClassId == id);
            CHECK(actor->zoneId == camp.zoneId);
            CHECK_FALSE(actor->isPrivateArea);
            const auto native = std::find_if(aetherytes.spawns.begin(), aetherytes.spawns.end(), [id](const auto& entry)
                                             {
                                                 return entry.aetheryteId == id;
                                             });
            REQUIRE(native != aetherytes.spawns.end());
            CHECK(native->zoneId == camp.zoneId);
        }
    }
    std::size_t joined = 0;
    for (const auto& expected : ExpectedPlacements())
    {
        const bool acquisition = expected.objectiveMode == ObjectiveMode::KillForItems || expected.objectiveMode == ObjectiveMode::KillAndCollect;
        if (itemRoster ? !acquisition : expected.objectiveMode != ObjectiveMode::KillAll)
        {
            continue;
        }
        ++joined;
        INFO(expected.guildleveId);
        const auto definition = runtime.FindGuildleveDefinition(static_cast<std::uint16_t>(expected.guildleveId));
        REQUIRE(definition);
        REQUIRE(definition->catalog.placement);
        const auto& routed = *definition->catalog.placement;
        // A pure item hunt takes the Director whose rows are labelled by item.
        const bool hunt = routed.objectiveMode == ObjectiveMode::KillForItems;
        CHECK(definition->directorPath == (routed.allies                             ? "Guildleve/PrivateGLBattleSweepEscort"
                                           : routed.clearCreditAim                   ? "Guildleve/PrivateGLBattleSweepEpicInTime"
                                           : routed.survive                          ? "Guildleve/PrivateGLBattleSurviveNormal"
                                           : routed.supply && routed.supply->command ? "Guildleve/PrivateGLBattleDetectNormal"
                                           : routed.supply                           ? "Guildleve/PrivateGLBattleHuntNormal"
                                           : definition->catalog.objective == 10081  ? "Guildleve/PrivateGLBattleRoundNormal"
                                           : !hunt                                   ? "Guildleve/PrivateGLBattleSweepNormal"
                                           : definition->catalog.objective == 10051  ? "Guildleve/PrivateGLBattleOrbNormal"
                                                                                     : "Guildleve/PrivateGLBattleGatherNormal"));
        CHECK(definition->contentScript == "content/Battlecraft");
        CHECK(WithoutDirectorBlocks(*definition->catalog.placement) == expected);
        CHECK(routed.heldBack == UsesLeveDodoClass(expected));
        sol::table        leaf       = state["bahamut"]["guildleve"]["_byId"][expected.guildleveId];
        const sol::object sourceFile = leaf["_source"];
        REQUIRE(sourceFile.get_type() == sol::type::string);
        CHECK(sourceFile.as<std::string>() == "scripts/guildleves/regional.lua");
        // An absent field probes as type none, not nil.
        CHECK(leaf["spawnIds"].get_type() == sol::type::none);
        CHECK(leaf["markerIds"].get_type() == sol::type::none);
        const sol::table published = getGuildleveData(expected.guildleveId);
        const sol::table spawnIds  = published["spawnIds"].get_type() == sol::type::table ? published.get<sol::table>("spawnIds") : state.create_table();
        const sol::table markerIds = published["markerIds"];
        const auto&      catalog   = definition->catalog;
        AimGroups        sources;
        if (expected.targetBattleNpcIdsByAim)
        {
            sources = *expected.targetBattleNpcIdsByAim;
        }
        else
        {
            // The first circle anchor follows the contiguous private target IDs.
            const auto firstMarker = expected.markers[0].anchorBattleNpcId;
            for (auto id = firstMarker - firstMarker % 1000U; id < firstMarker; ++id)
            {
                sources[0].push_back(id);
            }
        }
        std::vector<std::uint32_t> expectedIds;
        const auto&                placed = *definition->catalog.placement;
        const auto                 isAlly = [&](const std::uint32_t id)
        {
            return placed.allies && std::any_of(placed.allies->begin(), placed.allies->end(), [id](const auto& ally)
                                                {
                                                    return ally.battleNpcId == id;
                                                });
        };
        const auto isCalled = [&](const std::uint32_t id)
        {
            const auto listed = [id](const auto& ids)
            {
                return std::find(ids.begin(), ids.end(), id) != ids.end();
            };
            return (placed.adds && std::any_of(placed.adds->begin(), placed.adds->end(), [&](const auto& add)
                                               {
                                                   return listed(add.ids);
                                               })) ||
                   (placed.points && std::any_of(placed.points->begin(), placed.points->end(), [&](const auto& point)
                                                 {
                                                     return listed(point.ids);
                                                 })) ||
                   (placed.survive && listed(placed.survive->finalIds));
        };
        REQUIRE((expected.targetActorClassesByAim || expected.targetActorClasses));
        for (std::size_t aim = 0; aim < sources.size(); ++aim)
        {
            std::vector<std::uint32_t> classes;
            if (expected.targetActorClasses)
            {
                classes = *expected.targetActorClasses;
            }
            else if (expected.targetBattleNpcIdsByAim)
            {
                classes = (*expected.targetActorClassesByAim)[aim];
            }
            else
            {
                for (const auto& group : *expected.targetActorClassesByAim)
                {
                    classes.insert(classes.end(), group.begin(), group.end());
                }
            }
            for (const auto id : sources[aim])
            {
                expectedIds.push_back(id);
                const auto* source = data.mobSpawnPoints.Find(expected.markers[0].zoneId, expected.contentAreaName, id);
                REQUIRE(source);
                CHECK(source->isHostile != isAlly(id));
                CHECK(std::find(classes.begin(), classes.end(), source->actorClassId) != classes.end());
                CHECK(data.population.actorClasses.contains(source->actorClassId));
            }
        }
        // Staged rosters start with their first stage and reveal rosters start with the decoys.
        // Called adds, point finds, the final attack and allies spawn from the content script.
        std::erase_if(expectedIds, [&](const auto id)
                      {
                          return isAlly(id) || isCalled(id);
                      });
        const auto& director = placed;
        if (director.stages)
        {
            expectedIds = director.stages->front();
        }
        else if (director.reveal)
        {
            std::erase_if(expectedIds, [&](const auto id)
                          {
                              return std::any_of(director.reveal->pairs.begin(), director.reveal->pairs.end(), [id](const auto& pair)
                                                 {
                                                     return std::find(pair.revealed.begin(), pair.revealed.end(), id) != pair.revealed.end();
                                                 });
                          });
        }
        if (director.reveal)
        {
            for (const auto& pair : director.reveal->pairs)
            {
                for (const auto id : pair.decoys)
                {
                    expectedIds.push_back(id);
                    const auto* decoy = data.mobSpawnPoints.Find(expected.markers[0].zoneId, expected.contentAreaName, id);
                    REQUIRE(decoy);
                    CHECK(decoy->isHostile);
                }
            }
        }
        std::vector<std::uint32_t> actualIds;
        for (std::size_t index = 1; index <= spawnIds.size(); ++index)
        {
            actualIds.push_back(spawnIds.get<std::uint32_t>(index));
        }
        // The published roster keeps the authored spawn order.
        CHECK(actualIds == expectedIds);
        REQUIRE(markerIds.size() == expected.markers.size());
        for (std::size_t index = 0; index < expected.markers.size(); ++index)
        {
            const auto& marker = expected.markers[index];
            CHECK(markerIds.get<std::uint32_t>(index + 1) == marker.anchorBattleNpcId);
            const auto* source = data.mobSpawnPoints.Find(marker.zoneId, expected.contentAreaName, marker.anchorBattleNpcId);
            REQUIRE(source);
            CHECK_FALSE(source->isHostile);
            CHECK(source->actorClassId == 1290003);
            // Spawn decoding projects coordinates to float before storing them as doubles.
            CheckDouble(source->position.x, static_cast<float>(marker.x));
            CheckDouble(source->position.y, static_cast<float>(marker.y));
            CheckDouble(source->position.z, static_cast<float>(marker.z));
        }
        // The nine camps above are checked against their spawned actors. Every other effective
        // camp is checked against the native Aetheryte registry. Level 30 and 40 and faction
        // leves use more camps.
        const auto campId = expected.campOverride.value_or(catalog.aetheryte);
        const auto camp   = std::find_if(aetherytes.spawns.begin(), aetherytes.spawns.end(), [&](const auto& entry)
                                         {
                                           return entry.aetheryteId == campId;
                                         });
        REQUIRE(camp != aetherytes.spawns.end());
        CHECK(camp->zoneId == expected.markers[0].zoneId);
    }
    CHECK(joined == (itemRoster ? 59U : 310U));
}

struct LeveHeadCount
{
    std::uint16_t guildleveId;
    std::size_t   count;
};

} // namespace

TEST_CASE("Guildleve reinforcement leves publish only their first wave", "[map][guildleve][lua][database][guildleves]")
{
    const auto&           data = *bahamut::test::ProductionMapStaticData();
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    const auto            spawnPoints = data.mobSpawnPoints.SpawnPoints();
    LuaHostMapRuntime     runtime(host, {}, {}, data.items, {}, {}, std::vector<MapContentBattleSpawnPoint>(spawnPoints.begin(), spawnPoints.end()), data.guildleves);
    const sol::function   getGuildleveData = InstallGuildleveDataLookup(host, data.guildleves);
    for (const LeveHeadCount& wave : { LeveHeadCount{ 10821, 3 }, LeveHeadCount{ 10825, 2 }, LeveHeadCount{ 10826, 2 }, LeveHeadCount{ 10828, 4 }, LeveHeadCount{ 11621, 2 }, LeveHeadCount{ 11622, 2 }, LeveHeadCount{ 11662, 7 }, LeveHeadCount{ 12421, 2 } })
    {
        INFO(wave.guildleveId);
        const sol::table published = getGuildleveData(wave.guildleveId);
        CHECK(published.get<sol::table>("spawnIds").size() == wave.count);
    }
}

TEST_CASE("Guildleve kill-for-item leves field their enemy parties", "[map][guildleve][database][guildleves]")
{
    const auto& data = *bahamut::test::ProductionMapStaticData();
    for (const LeveHeadCount& party : { LeveHeadCount{ 10863, 4 }, LeveHeadCount{ 10864, 12 }, LeveHeadCount{ 11643, 5 } })
    {
        INFO(party.guildleveId);
        const auto entry = std::find_if(data.guildleves.begin(), data.guildleves.end(), [id = party.guildleveId](const auto& row)
                                        {
                                            return row.guildleveId == id;
                                        });
        REQUIRE(entry != data.guildleves.end());
        REQUIRE(entry->placement);
        CHECK(entry->placement->objectiveMode == ObjectiveMode::KillForItems);
        CHECK_FALSE(entry->placement->interactionSources);
        REQUIRE(entry->placement->targetBattleNpcIdsByAim);
        CHECK((*entry->placement->targetBattleNpcIdsByAim)[0].size() == party.count);
    }
}

TEST_CASE("Guildleve data publishes rosters by objective", "[map][guildleve][lua][database][guildleves]")
{
    const auto&           data = *bahamut::test::ProductionMapStaticData();
    bahamut::lua::LuaHost host(std::filesystem::path("scripts"));
    const auto            spawnPoints = data.mobSpawnPoints.SpawnPoints();
    LuaHostMapRuntime     runtime(host, {}, {}, data.items, {}, {}, std::vector<MapContentBattleSpawnPoint>(spawnPoints.begin(), spawnPoints.end()), data.guildleves);
    const sol::function   getGuildleveData = InstallGuildleveDataLookup(host, data.guildleves);
    std::size_t           battle = 0, markersOnly = 0, none = 0;
    for (const auto& entry : data.guildleves)
    {
        if (!entry.placement)
        {
            continue;
        }
        INFO(entry.guildleveId);
        const auto&      placement  = *entry.placement;
        const sol::table published  = getGuildleveData(entry.guildleveId);
        const bool       hasMarkers = published["markerIds"].get_type() == sol::type::table;
        const bool       hasSpawns  = published["spawnIds"].get_type() == sol::type::table;
        const auto       mode       = placement.objectiveMode;
        const bool       kill       = mode == ObjectiveMode::KillAll || mode == ObjectiveMode::KillForItems || mode == ObjectiveMode::KillAndCollect;
        const bool       gather     = mode == ObjectiveMode::GatherItems || mode == ObjectiveMode::GatherPoints;
        if (kill)
        {
            ++battle;
            // A search or a defense may start with nothing on the field.
            if (!placement.points && !placement.survive)
            {
                REQUIRE(hasSpawns);
            }
            if (hasSpawns)
            {
                CHECK(published.get<sol::table>("spawnIds").size() > 0);
            }
        }
        else
        {
            CHECK_FALSE(hasSpawns);
        }
        if (kill || gather)
        {
            if (gather)
            {
                ++markersOnly;
            }
            REQUIRE(hasMarkers);
            const sol::table markerIds = published["markerIds"];
            REQUIRE(markerIds.size() == placement.markers.size());
            for (std::size_t index = 0; index < placement.markers.size(); ++index)
            {
                CHECK(markerIds.get<std::uint32_t>(index + 1) == placement.markers[index].anchorBattleNpcId);
            }
        }
        else
        {
            ++none;
            CHECK_FALSE(hasMarkers);
        }
    }
    CHECK(battle > 0);
    CHECK(markersOnly > 0);
    CHECK(none > 0);
}

TEST_CASE("Guildleve camp joins every clear source and public entry", "[map][guildleve][lua][database][guildleves]")
{
    CheckGuildleveBattleSourceJoins(false);
}

TEST_CASE("Guildleve item joins every acquisition source and public entry", "[map][guildleve][lua][database][guildleves]")
{
    CheckGuildleveBattleSourceJoins(true);
}

TEST_CASE("Guildleve capability requires an explicit canonical leaf", "[map][guildleve][lua][guildleves]")
{
    const std::uint16_t                guildleveId  = GENERATE(std::uint16_t{ 2 }, std::uint16_t{ 3 }, std::uint16_t{ 4 }, std::uint16_t{ 10801 }, std::uint16_t{ 10802 }, std::uint16_t{ 10821 }, std::uint16_t{ 10822 }, std::uint16_t{ 10825 }, std::uint16_t{ 10826 }, std::uint16_t{ 10827 }, std::uint16_t{ 10828 }, std::uint16_t{ 10829 }, std::uint16_t{ 10830 }, std::uint16_t{ 10831 }, std::uint16_t{ 10832 }, std::uint16_t{ 10833 }, std::uint16_t{ 10834 }, std::uint16_t{ 10835 }, std::uint16_t{ 10824 }, std::uint16_t{ 11601 }, std::uint16_t{ 11621 }, std::uint16_t{ 11622 }, std::uint16_t{ 11623 }, std::uint16_t{ 11624 }, std::uint16_t{ 11625 }, std::uint16_t{ 11626 }, std::uint16_t{ 11627 }, std::uint16_t{ 11628 }, std::uint16_t{ 11602 }, std::uint16_t{ 11629 }, std::uint16_t{ 11630 }, std::uint16_t{ 11631 }, std::uint16_t{ 11632 }, std::uint16_t{ 11633 }, std::uint16_t{ 11634 }, std::uint16_t{ 11635 }, std::uint16_t{ 12401 }, std::uint16_t{ 12402 }, std::uint16_t{ 12421 }, std::uint16_t{ 12422 }, std::uint16_t{ 12423 }, std::uint16_t{ 12424 }, std::uint16_t{ 12425 }, std::uint16_t{ 12426 }, std::uint16_t{ 12427 }, std::uint16_t{ 12428 }, std::uint16_t{ 12429 }, std::uint16_t{ 12430 }, std::uint16_t{ 12431 }, std::uint16_t{ 12432 }, std::uint16_t{ 12433 }, std::uint16_t{ 12434 }, std::uint16_t{ 12435 }, std::uint16_t{ 10881 }, std::uint16_t{ 10882 }, std::uint16_t{ 10883 }, std::uint16_t{ 10884 }, std::uint16_t{ 10885 }, std::uint16_t{ 10886 }, std::uint16_t{ 10887 }, std::uint16_t{ 10888 }, std::uint16_t{ 10889 }, std::uint16_t{ 10890 }, std::uint16_t{ 10891 }, std::uint16_t{ 10892 }, std::uint16_t{ 10893 }, std::uint16_t{ 10894 }, std::uint16_t{ 10895 }, std::uint16_t{ 6 }, std::uint16_t{ 7 }, std::uint16_t{ 8 }, std::uint16_t{ 9 }, std::uint16_t{ 10 }, std::uint16_t{ 11 }, std::uint16_t{ 11661 }, std::uint16_t{ 11662 }, std::uint16_t{ 11663 }, std::uint16_t{ 11664 }, std::uint16_t{ 11665 }, std::uint16_t{ 11666 }, std::uint16_t{ 11667 }, std::uint16_t{ 11668 }, std::uint16_t{ 11669 }, std::uint16_t{ 11670 }, std::uint16_t{ 11671 }, std::uint16_t{ 11672 }, std::uint16_t{ 11673 }, std::uint16_t{ 11674 }, std::uint16_t{ 11675 }, std::uint16_t{ 11641 }, std::uint16_t{ 11642 }, std::uint16_t{ 11643 }, std::uint16_t{ 11644 }, std::uint16_t{ 11645 }, std::uint16_t{ 11646 }, std::uint16_t{ 11647 }, std::uint16_t{ 11648 }, std::uint16_t{ 11649 }, std::uint16_t{ 11650 }, std::uint16_t{ 11651 }, std::uint16_t{ 11652 }, std::uint16_t{ 11653 }, std::uint16_t{ 11654 }, std::uint16_t{ 11655 }, std::uint16_t{ 12441 }, std::uint16_t{ 12442 }, std::uint16_t{ 12443 }, std::uint16_t{ 12444 }, std::uint16_t{ 12445 }, std::uint16_t{ 12446 }, std::uint16_t{ 12447 }, std::uint16_t{ 12448 }, std::uint16_t{ 12449 }, std::uint16_t{ 12450 }, std::uint16_t{ 12451 }, std::uint16_t{ 12452 }, std::uint16_t{ 12453 }, std::uint16_t{ 12454 }, std::uint16_t{ 12455 }, std::uint16_t{ 10861 }, std::uint16_t{ 10862 }, std::uint16_t{ 10864 }, std::uint16_t{ 10865 }, std::uint16_t{ 10866 }, std::uint16_t{ 10867 }, std::uint16_t{ 10869 }, std::uint16_t{ 10870 }, std::uint16_t{ 10871 }, std::uint16_t{ 10872 }, std::uint16_t{ 10873 }, std::uint16_t{ 10874 }, std::uint16_t{ 10875 }, std::uint16_t{ 12461 }, std::uint16_t{ 12462 }, std::uint16_t{ 12463 }, std::uint16_t{ 12464 }, std::uint16_t{ 12465 }, std::uint16_t{ 12466 }, std::uint16_t{ 12467 }, std::uint16_t{ 12468 }, std::uint16_t{ 12469 }, std::uint16_t{ 12470 }, std::uint16_t{ 12471 }, std::uint16_t{ 12472 }, std::uint16_t{ 12473 }, std::uint16_t{ 12474 }, std::uint16_t{ 12475 });
    const bool                         bloodshore   = guildleveId >= 10861 && guildleveId <= 10875;
    const bool                         campTranquil = guildleveId >= 12461 && guildleveId <= 12475;
    const bool                         emeraldMoss  = guildleveId >= 12441 && guildleveId <= 12455;
    const bool                         tutorial     = guildleveId >= 6 && guildleveId <= 11;
    const bool                         skullValley  = guildleveId >= 10881 && guildleveId <= 10895;
    const bool                         horizon      = guildleveId >= 11661 && guildleveId <= 11675;
    const bool                         drybone      = guildleveId >= 11641 && guildleveId <= 11655;
    const bool                         blackBrush   = guildleveId >= 11601 && guildleveId <= 11635;
    const bool                         bentbranch   = guildleveId >= 12401 && guildleveId <= 12435;
    bahamut::lua::LuaHost              host(std::filesystem::path("scripts"));
    bahamut::map::MapLuaGuildleveEntry pilot;
    pilot.guildleveId                               = guildleveId;
    pilot.placement                                 = std::make_shared<const Placement>(Decode(data::ReadFile(
        std::filesystem::path("data/guildleves/" + std::string(campTranquil ? "south_shroud/" : bloodshore ? "eastern_la_noscea/"
                                                                                            : emeraldMoss  ? "north_shroud/"
                                                                                            : drybone      ? "eastern_thanalan/"
                                                                                            : horizon      ? "western_thanalan/"
                                                                                            : skullValley  ? "western_la_noscea/"
                                                                                            : bentbranch   ? "central_shroud/"
                                                                                            : blackBrush   ? "central_thanalan/"
                                                                                                           : "lower_la_noscea/") +
                              std::to_string(guildleveId) + ".yaml"))));
    const auto                         mode         = pilot.placement->objectiveMode;
    const std::string                  contentRoute = mode == ObjectiveMode::KillAll || mode == ObjectiveMode::KillForItems || mode == ObjectiveMode::KillAndCollect ? "content/Battlecraft"
                                                      : mode == ObjectiveMode::GatherItems || mode == ObjectiveMode::GatherPoints                                    ? "content/Fieldcraft"
                                                                                                                                                                     : "content/Stages";
    bahamut::map::MapLuaGuildleveEntry inherited;
    inherited.guildleveId = 12487;
    bahamut::map::MapLuaGuildleveEntry metadata;
    metadata.guildleveId = 60000;
    metadata.placement   = pilot.placement;
    bahamut::map::LuaHostMapRuntime runtime(host, {}, {}, {}, {}, {}, {}, { pilot, inherited, metadata });
    const auto                      definition = runtime.FindGuildleveDefinition(guildleveId);
    REQUIRE(definition);
    const bool itemHunt = mode == ObjectiveMode::Collect || mode == ObjectiveMode::KillForItems || (skullValley && guildleveId >= 10889);
    CHECK(definition->directorPath == (tutorial ? "Guildleve/PrivateGLBattleTutorial" : itemHunt ? "Guildleve/PrivateGLBattleGatherNormal"
                                                                                                 : "Guildleve/PrivateGLBattleSweepNormal"));
    CHECK(definition->contentScript == contentRoute);
    // A content row whose entry carries no placement is refused.
    CHECK_FALSE(runtime.FindGuildleveDefinition(12487));
    CHECK_FALSE(runtime.FindGuildleveDefinition(60000));
    sol::state_view   state(host.RawState());
    sol::table        leaf   = state["bahamut"]["guildleve"]["_byId"][guildleveId];
    const sol::object source = leaf["_source"];
    REQUIRE(source.get_type() == sol::type::string);
    CHECK(source.as<std::string>() == "scripts/guildleves/regional.lua");
    leaf["_source"] = sol::nil;
    CHECK_FALSE(runtime.FindGuildleveDefinition(guildleveId));
    leaf["_source"]       = source;
    leaf["contentScript"] = "../content/Battlecraft";
    CHECK_FALSE(runtime.FindGuildleveDefinition(guildleveId));
    leaf["contentScript"] = contentRoute;
    REQUIRE(runtime.FindGuildleveDefinition(guildleveId));
}

namespace
{

using Aims = std::array<std::uint8_t, 4>;

// A minimal decodable roster of two aims with two mobs each.
// Extra YAML follows the required fields.
std::string DirectorYaml(std::string_view extra, std::string_view mode = "kill_all", bool projections = true)
{
    std::string text = "guildleve_id: 90001\nobjective_mode: " + std::string(mode) +
                       "\ncontent_area_name: SimpleContentGL90001\n"
                       "target_actor_classes_by_aim:\n  - [2104009]\n  - [2105901]\n  - []\n  - []\n";
    if (projections)
    {
        text += "target_battle_npc_ids_by_aim:\n  - [90001000, 90001001]\n  - [90001002, 90001003]\n  - []\n  - []\n";
    }
    text += "markers:\n"
            "  - {index: 0, zone_id: 150, x: 1.0, y: 2.0, z: 3.0, radius: 15.0, anchor_battle_npc_id: 90001006}\n"
            "  - {index: 1, zone_id: 150, x: 1.0, y: 2.0, z: 3.0, radius: 15.0, anchor_battle_npc_id: 90001007}\n"
            "  - {index: 2, zone_id: 150, x: 1.0, y: 2.0, z: 3.0, radius: 15.0, anchor_battle_npc_id: 90001008}\n";
    return text + std::string(extra);
}

// Stage zero holds both aim-one mobs and one aim-two mob. The runner is that aim-two mob.
const std::string kStagesYaml = "stages:\n  - [90001000, 90001001, 90001002]\n  - [90001003]\n";
const std::string kRunnerYaml = "runner:\n  battle_npc_id: 90001002\n  flee_at: 2\n  hp_at_most: 50\n  speed_multiplier: 3.5\n"
                                "  path:\n    - {x: 1.0, y: 2.0, z: 3.0}\n    - {x: 4.0, y: 5.0, z: 6.0}\n  stage: 1\n  marker: 2\n";
const std::string kRevealYaml = "reveal:\n  real_pairs: 1\n  pairs:\n"
                                "    - {decoys: [90001010], revealed: [90001002]}\n"
                                "    - {decoys: [90001011], revealed: [90001003]}\n";
const std::string kDropsYaml  = "drops:\n  - {aim_slot: 0, chance: 70, min: 1, max: 3}\n";
// Three stages released by two runners in turn, each stage with its own circle.
const std::string kRunnersYaml = "stages:\n  - [90001000, 90001001]\n  - [90001002]\n  - [90001003]\nstage_markers: [0, 2, 1]\nrunners:\n"
                                 "  - battle_npc_id: 90001001\n    flee_at: 1\n    path:\n      - {x: 1, y: 2, z: 3}\n      - {x: 4, y: 5, z: 6}\n    stage: 1\n    marker: 0\n"
                                 "  - battle_npc_id: 90001002\n    flee_at: 2\n    hp_at_most: 40\n    path:\n      - {x: 1, y: 2, z: 3}\n      - {x: 4, y: 5, z: 6}\n    stage: 2\n    marker: 2\n";
// An aim member called at half health or on death, and an ambient wave on a cooldown after
// the first kill.
const std::string kAddsYaml   = "adds:\n"
                                "  - {ids: [90001003], on: health, watch: 90001000, hp_at_most: 50, on_death: true}\n"
                                "  - {ids: [90001020], repeat_ids: [90001021], on: kills, aim_slot: 0, at_least: 1, cooldown: 30}\n";
const std::string kAlliesYaml = "allies:\n  - {battle_npc_id: 90001002, fail_on_death: true}\n";
const std::string kHoldYaml   = "adds:\n  - {ids: [90001030, 90001031], on: aims, hold_completion: true}\n";
// A search that can miss into a trap and credits aim three, then a guarded find that needs
// the bait.
const std::string kPointsYaml  = "points:\n"
                                 "  - {x: 1, y: 2, z: 3, trigger: examine, chance: 60, credit: 2, trap_ids: [90001040]}\n"
                                 "  - {x: 4, y: 5, z: 6, trigger: proximity, radius: 3.5, ids: [90001041], after: 0, needs_supply: true, protect: true}\n"
                                 "supply:\n  ids: [90001042]\n  maximum: 1\n"
                                 "adds:\n  - {ids: [90001043], on: aim, aim_slot: 2, hold_completion: true}\n  - {ids: [90001044], on: point, point: 1}\n";
const std::string kDetectYaml  = "supply:\n  ids: [90001042]\n  maximum: 6\n  command: 40002\n";
const std::string kSurviveYaml = "survive:\n  seconds: 300\n  radius: 30\n  x: 1\n  y: 2\n  z: 3\n  waves:\n"
                                 "    - {at: 0, choices: [[90001050], [90001051, 90001052]]}\n    - {at: 60, choices: [[90001053]]}\n"
                                 "  final: [90001000, 90001001, 90001002, 90001003]\n";

void RequireDecodeFailure(const std::string& text, std::string_view field)
{
    try
    {
        static_cast<void>(Decode(text));
        FAIL("invalid definition decoded");
    }
    catch (const std::exception& error)
    {
        CHECK(std::string(error.what()).find(field) != std::string::npos);
    }
}

std::vector<std::uint32_t> TableIds(const sol::table& table)
{
    std::vector<std::uint32_t> ids;
    for (std::size_t index = 1; index <= table.size(); ++index)
    {
        ids.push_back(table.get<std::uint32_t>(index));
    }
    return ids;
}

} // namespace

TEST_CASE("Guildleve director blocks decode and reject malformed fields", "[map][guildleve][guildleves]")
{
    using Ids = std::vector<std::uint32_t>;
    SECTION("a record without the blocks carries none")
    {
        const auto placement = Decode(DirectorYaml(""));
        CHECK_FALSE(placement.aimIncludesEarlier);
        CHECK_FALSE(placement.stages);
        CHECK_FALSE(placement.runner);
        CHECK_FALSE(placement.reveal);
        CHECK_FALSE(placement.drops);
        CHECK_FALSE(placement.stageMarkers);
        CHECK_FALSE(placement.runners);
        CHECK_FALSE(placement.adds);
        CHECK_FALSE(placement.allies);
        CHECK_FALSE(placement.points);
        CHECK_FALSE(placement.supply);
        CHECK_FALSE(placement.survive);
        CHECK_FALSE(IsPointAim(placement, 0));
        CHECK_FALSE(DefersRoster(placement));
        CHECK_FALSE(HoldsCompletion(placement));
        CHECK_FALSE(IsRevealDecoy(placement, 90001010));
    }
    SECTION("stages and runner decode with every field")
    {
        const auto placement = Decode(DirectorYaml(kStagesYaml + kRunnerYaml));
        REQUIRE(placement.stages);
        REQUIRE(placement.stages->size() == 2);
        CHECK((*placement.stages)[0] == Ids{ 90001000, 90001001, 90001002 });
        CHECK((*placement.stages)[1] == Ids{ 90001003 });
        REQUIRE(placement.runner);
        CHECK(placement.runner->battleNpcId == 90001002);
        CHECK(placement.runner->fleeAt == 2);
        REQUIRE(placement.runner->hpAtMost);
        CHECK(*placement.runner->hpAtMost == 50);
        CHECK(placement.runner->speedMultiplier == 3.5);
        REQUIRE(placement.runner->path.size() == 2);
        CHECK(placement.runner->path[1].z == 6.0);
        CHECK(placement.runner->stage == 1);
        CHECK(placement.runner->marker == 2);
        CHECK(DefersRoster(placement));
    }
    SECTION("a runner without optional fields walks at the ordinary speed and has no HP trigger")
    {
        const auto placement = Decode(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 1\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 0\n"));
        REQUIRE(placement.runner);
        CHECK(placement.runner->speedMultiplier == 1.0);
        CHECK_FALSE(placement.runner->hpAtMost);
    }
    SECTION("a lone runner with no defeat count flees on HP alone")
    {
        const auto placement = Decode(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 0\n  hp_at_most: 50\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 0\n"));
        REQUIRE(placement.runner);
        CHECK(placement.runner->fleeAt == 0);
        REQUIRE(placement.runner->hpAtMost);
        CHECK(*placement.runner->hpAtMost == 50);
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 0\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 0\n"), "zero requires hp_at_most");
    }
    SECTION("stage markers and a runner list decode in order")
    {
        const auto placement = Decode(DirectorYaml(kRunnersYaml));
        REQUIRE(placement.stageMarkers);
        CHECK((*placement.stageMarkers == std::vector<std::uint8_t>{ 0, 2, 1 }));
        CHECK_FALSE(placement.runner);
        REQUIRE(placement.runners);
        REQUIRE(placement.runners->size() == 2);
        const auto& early = (*placement.runners)[0];
        const auto& late  = (*placement.runners)[1];
        CHECK(early.battleNpcId == 90001001);
        CHECK(early.stage == 1);
        CHECK_FALSE(early.hpAtMost);
        CHECK(late.battleNpcId == 90001002);
        CHECK(late.fleeAt == 2);
        REQUIRE(late.hpAtMost);
        CHECK(*late.hpAtMost == 40);
        CHECK(late.marker == 2);
    }
    SECTION("add rules and allies decode with their triggers")
    {
        const auto placement = Decode(DirectorYaml(kAddsYaml + kAlliesYaml));
        REQUIRE(placement.adds);
        REQUIRE(placement.adds->size() == 2);
        const auto& health = (*placement.adds)[0];
        CHECK(health.trigger == AddTrigger::Health);
        CHECK((health.ids == Ids{ 90001003 }));
        CHECK(health.watch == 90001000);
        CHECK(health.hpAtMost == 50);
        CHECK(health.onDeath);
        CHECK(health.cooldown == 0);
        const auto& kills = (*placement.adds)[1];
        CHECK(kills.trigger == AddTrigger::Kills);
        CHECK((kills.repeatIds == Ids{ 90001021 }));
        CHECK(kills.aimSlot == 0);
        CHECK(kills.atLeast == 1);
        CHECK(kills.cooldown == 30);
        CHECK_FALSE(kills.holdsCompletion);
        REQUIRE(placement.allies);
        REQUIRE(placement.allies->size() == 1);
        CHECK((placement.allies->front() == AllyRule{ 90001002, true }));
        CHECK(DefersRoster(placement));
        CHECK_FALSE(HoldsCompletion(placement));
        CHECK(IsAmbientHostile(placement, 90001020));
        CHECK(IsAmbientHostile(placement, 90001021));
        CHECK_FALSE(IsAmbientHostile(placement, 90001003));
    }
    SECTION("an item roster takes waves and a held summon")
    {
        const auto placement = Decode(DirectorYaml(kStagesYaml + kHoldYaml + kDropsYaml, "kill_for_items"));
        REQUIRE(placement.stages);
        REQUIRE(placement.adds);
        CHECK(placement.adds->front().trigger == AddTrigger::Aims);
        CHECK(HoldsCompletion(placement));
        CHECK(IsAmbientHostile(placement, 90001031));
    }
    SECTION("reveal pairs decode")
    {
        const auto placement = Decode(DirectorYaml(kRevealYaml));
        REQUIRE(placement.reveal);
        CHECK(placement.reveal->realPairs == 1);
        REQUIRE(placement.reveal->pairs.size() == 2);
        CHECK((placement.reveal->pairs[1].decoys == Ids{ 90001011 }));
        CHECK((placement.reveal->pairs[1].revealed == Ids{ 90001003 }));
        CHECK(IsRevealDecoy(placement, 90001010));
        CHECK_FALSE(IsRevealDecoy(placement, 90001002));
        CHECK(DefersRoster(placement));
    }
    SECTION("points, their supply and the point and aim add rules decode")
    {
        const auto placement = Decode(DirectorYaml(kPointsYaml));
        REQUIRE(placement.points);
        REQUIRE(placement.points->size() == 2);
        const auto& search = (*placement.points)[0];
        CHECK_FALSE(search.proximity);
        CHECK(search.chance == 60);
        REQUIRE(search.credit);
        CHECK(*search.credit == 2);
        CHECK((search.trapIds == Ids{ 90001040 }));
        CHECK_FALSE(search.after);
        const auto& guarded = (*placement.points)[1];
        CHECK(guarded.proximity);
        CHECK(guarded.radius == 3.5);
        CHECK(guarded.chance == 100);
        CHECK_FALSE(guarded.credit);
        CHECK((guarded.ids == Ids{ 90001041 }));
        REQUIRE(guarded.after);
        CHECK(*guarded.after == 0);
        CHECK(guarded.needsSupply);
        CHECK(guarded.protect);
        REQUIRE(placement.supply);
        CHECK((placement.supply->ids == Ids{ 90001042 }));
        CHECK(placement.supply->maximum == 1);
        CHECK_FALSE(placement.supply->command);
        REQUIRE(placement.adds);
        CHECK(placement.adds->front().trigger == AddTrigger::Aim);
        CHECK(placement.adds->front().aimSlot == 2);
        CHECK(placement.adds->back().trigger == AddTrigger::Point);
        CHECK(placement.adds->back().point == 1);
        CHECK(IsPointAim(placement, 2));
        CHECK_FALSE(IsPointAim(placement, 0));
        CHECK(DefersRoster(placement));
        CHECK(HoldsCompletion(placement));
        for (const std::uint32_t id : { 90001040U, 90001041U, 90001042U, 90001043U, 90001044U })
        {
            CHECK(IsAmbientHostile(placement, id));
        }
        CHECK_FALSE(IsAmbientHostile(placement, 90001000));
    }
    SECTION("a content command supply and a defense decode")
    {
        const auto detect = Decode(DirectorYaml(kRevealYaml + kDetectYaml));
        REQUIRE(detect.supply);
        CHECK(detect.supply->maximum == 6);
        REQUIRE(detect.supply->command);
        CHECK(*detect.supply->command == 40002);
        CHECK(IsAmbientHostile(detect, 90001042));
        const auto defense = Decode(DirectorYaml(kSurviveYaml));
        REQUIRE(defense.survive);
        CHECK(defense.survive->seconds == 300);
        CHECK(defense.survive->radius == 30.0);
        CHECK(defense.survive->z == 3.0);
        REQUIRE(defense.survive->waves.size() == 2);
        CHECK(defense.survive->waves[1].at == 60);
        CHECK((defense.survive->waves[0].choices[1] == Ids{ 90001051, 90001052 }));
        CHECK((defense.survive->finalIds == Ids{ 90001000, 90001001, 90001002, 90001003 }));
        CHECK(DefersRoster(defense));
        CHECK(IsAmbientHostile(defense, 90001052));
        CHECK_FALSE(IsAmbientHostile(defense, 90001000));
    }
    SECTION("cumulative aims and hunt drops decode")
    {
        CHECK(Decode(DirectorYaml("aim_includes_earlier: true\n")).aimIncludesEarlier);
        const auto placement = Decode(DirectorYaml(kDropsYaml, "kill_for_items"));
        REQUIRE(placement.drops);
        REQUIRE(placement.drops->size() == 1);
        CHECK((placement.drops->front() == HuntDrop{ 0, 70, 1, 3 }));
    }
    SECTION("held back decodes as a Boolean that defaults to false")
    {
        CHECK(Decode(DirectorYaml("held_back: true\n")).heldBack);
        CHECK_FALSE(Decode(DirectorYaml("held_back: false\n")).heldBack);
        CHECK_FALSE(Decode(DirectorYaml("")).heldBack);
        RequireDecodeFailure(DirectorYaml("held_back: 'true'\n"), "held_back");
        RequireDecodeFailure(DirectorYaml("held_back: 1\n"), "held_back");
    }
    SECTION("malformed fields fail closed")
    {
        RequireDecodeFailure(DirectorYaml(kStagesYaml + kRunnerYaml + "  bogus: 1\n"), "bogus");
        RequireDecodeFailure(DirectorYaml("stages:\n  - [90001000]\n"), "stages");
        RequireDecodeFailure(DirectorYaml("stages:\n  - [90001000]\n  - [90001000]\n"), "stages");
        RequireDecodeFailure(DirectorYaml("stages:\n  - [90001000]\n  - []\n"), "stages");
        RequireDecodeFailure(DirectorYaml(kRunnerYaml), "runner");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 1\n  path:\n    - {x: 1, y: 2, z: 3}\n  stage: 1\n  marker: 0\n"), "path");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 1\n  speed_multiplier: 7\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 0\n"), "speed_multiplier");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 1\n  hp_at_most: 100\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 0\n"), "hp_at_most");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runner:\n  battle_npc_id: 90001002\n  flee_at: 1\n  path:\n    - {x: 1, y: 2, z: 3}\n    - {x: 4, y: 5, z: 6}\n  stage: 1\n  marker: 3\n"), "marker");
        RequireDecodeFailure(DirectorYaml("reveal:\n  real_pairs: 3\n  pairs:\n    - {decoys: [90001010], revealed: [90001002]}\n"), "real_pairs");
        RequireDecodeFailure(DirectorYaml("reveal:\n  real_pairs: 1\n  pairs:\n    - {decoys: [90001010, 90001011], revealed: [90001002]}\n"), "differ in size");
        RequireDecodeFailure(DirectorYaml("reveal:\n  real_pairs: 1\n  pairs:\n    - {decoys: [90001010], revealed: [90001002]}\n    - {decoys: [90001010], revealed: [90001003]}\n"), "duplicate");
        RequireDecodeFailure(DirectorYaml("aim_includes_earlier: 'true'\n"), "aim_includes_earlier");
        RequireDecodeFailure(DirectorYaml("aim_includes_earlier: true\n" + kRevealYaml), "aim_includes_earlier");
        RequireDecodeFailure(DirectorYaml(kDropsYaml), "drops");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + kRunnerYaml, "kill_for_items"), "director blocks");
        RequireDecodeFailure(DirectorYaml(kAlliesYaml + kDropsYaml, "kill_for_items"), "director blocks");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "stage_markers: [0]\n"), "one marker per stage");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "stage_markers: [0, 3]\n"), "stage_markers");
        RequireDecodeFailure(DirectorYaml("stage_markers: [0, 1]\n"), "one marker per stage");
        RequireDecodeFailure(DirectorYaml(kRunnersYaml + kRunnerYaml), "cannot combine");
        RequireDecodeFailure(DirectorYaml(kStagesYaml + "runners:\n  - battle_npc_id: 90001002\n    flee_at: 1\n    path:\n      - {x: 1, y: 2, z: 3}\n      - {x: 4, y: 5, z: 6}\n    stage: 1\n    marker: 0\n"), "at least two runners");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: spawn}\n"), "health, kills, aims, aim or point");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: aim, aim_slot: 4}\n"), "aim_slot");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: aim, aim_slot: 0, watch: 90001000}\n"), "aim_slot");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: point, point: 0, aim_slot: 0}\n"), "point takes only its point index");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: aims, point: 0}\n"), "only valid for a point rule");
        RequireDecodeFailure(DirectorYaml("points: []\n"), "1 to 255 points");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: walk}\n"), "examine or proximity");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: proximity}\n"), "radius");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, radius: 3}\n"), "radius");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, chance: 101, trap_ids: [90001040]}\n"), "chance");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, chance: 60}\n"), "trap_ids");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, trap_ids: [90001040]}\n"), "trap_ids");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, credit: 4}\n"), "credit");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, after: 0}\n"), "after");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, protect: true}\n"), "protect");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine, needs_supply: true}\n"), "supply");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine}\nsupply:\n  ids: [90001042]\n  maximum: 1\n"), "supply");
        RequireDecodeFailure(DirectorYaml("points:\n  - {x: 1, y: 2, z: 3, trigger: examine}\naim_includes_earlier: true\n"), "aim_includes_earlier");
        RequireDecodeFailure(DirectorYaml(kRevealYaml + "supply:\n  ids: [90001042]\n  maximum: 6\n  command: 30000\n"), "supply.command");
        RequireDecodeFailure(DirectorYaml(kDetectYaml), "requires reveal");
        RequireDecodeFailure(DirectorYaml(kSurviveYaml, "kill_for_items"), "only valid for roster clear");
        RequireDecodeFailure(DirectorYaml("survive:\n  seconds: 300\n  radius: 30\n  x: 1\n  y: 2\n  z: 3\n  waves:\n    - {at: 300, choices: [[90001050]]}\n"), "rising times");
        RequireDecodeFailure(DirectorYaml("survive:\n  seconds: 300\n  radius: 30\n  x: 1\n  y: 2\n  z: 3\n  waves:\n    - {at: 60, choices: [[90001050]]}\n    - {at: 60, choices: [[90001051]]}\n"), "rising times");
        RequireDecodeFailure(DirectorYaml("survive:\n  seconds: 300\n  radius: 30\n  x: 1\n  y: 2\n  z: 3\n  waves:\n    - {at: 0, choices: []}\n"), "choices");
        RequireDecodeFailure(DirectorYaml("survive:\n  seconds: 300\n  radius: 30\n  x: 1\n  y: 2\n  z: 3\n  waves: []\n"), "at least one wave");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: health, watch: 90001000, hp_at_most: 100}\n"), "hp_at_most");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: kills, aim_slot: 0, at_least: 1, on_death: true}\n"), "aim_slot");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001003], on: aims, watch: 90001000}\n"), "no trigger fields");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [90001020], repeat_ids: [90001021], on: aims}\n"), "repeat_ids");
        RequireDecodeFailure(DirectorYaml("adds:\n  - {ids: [], on: aims}\n"), "ids");
        RequireDecodeFailure(DirectorYaml("allies:\n  - {battle_npc_id: 90001002, bogus: 1}\n"), "bogus");
        RequireDecodeFailure(DirectorYaml("aim_includes_earlier: true\n" + kAlliesYaml), "cannot combine with aim_includes_earlier");
        RequireDecodeFailure(DirectorYaml(kAddsYaml, "kill_all", false), "target_battle_npc_ids_by_aim");
        RequireDecodeFailure(DirectorYaml(kStagesYaml, "kill_all", false), "target_battle_npc_ids_by_aim");
        RequireDecodeFailure(DirectorYaml("drops:\n  - {aim_slot: 0, chance: 101, min: 1, max: 1}\n", "kill_for_items"), "drops");
        RequireDecodeFailure(DirectorYaml("drops:\n  - {aim_slot: 0, chance: 70, min: 3, max: 2}\n", "kill_for_items"), "drops");
        RequireDecodeFailure(DirectorYaml("drops:\n  - {aim_slot: 0, chance: 70, min: 1, max: 1}\n  - {aim_slot: 0, chance: 70, min: 1, max: 1}\n", "kill_for_items"), "drops");
    }
}

TEST_CASE("Guildleve faction block decodes and rejects malformed fields", "[map][guildleve][guildleves]")
{
    SECTION("a record without the block carries no faction")
    {
        CHECK_FALSE(Decode(DirectorYaml("")).faction);
    }
    SECTION("the block decodes with its defaults and overrides")
    {
        const auto plain = Decode(DirectorYaml("faction:\n  id: 2\n"));
        REQUIRE(plain.faction);
        CHECK(plain.faction->id == 2);
        CHECK(plain.faction->creditReward == 10);
        CHECK_FALSE(plain.faction->creditCost);
        const auto explicitRules = Decode(DirectorYaml("faction:\n  id: 3\n  credit_reward: 25\n  credit_cost: 40\n", "kill_for_items", true));
        REQUIRE(explicitRules.faction);
        CHECK(explicitRules.faction->creditReward == 25);
        REQUIRE(explicitRules.faction->creditCost);
        CHECK(*explicitRules.faction->creditCost == 40);
    }
    SECTION("the cost is the explicit value, else the catalog requirement from level 50")
    {
        MapLuaGuildleveEntry catalog;
        catalog.factionCreditRequired = 120;
        catalog.level                 = 40;
        FactionRules rules;
        CHECK(FactionCreditCost(rules, catalog) == 0);
        catalog.level = 50;
        CHECK(FactionCreditCost(rules, catalog) == 120);
        rules.creditCost = 5;
        CHECK(FactionCreditCost(rules, catalog) == 5);
    }
    SECTION("malformed fields fail closed")
    {
        RequireDecodeFailure(DirectorYaml("faction:\n  id: 4\n"), "faction");
        RequireDecodeFailure(DirectorYaml("faction:\n  credit_reward: 10\n"), "id");
        RequireDecodeFailure(DirectorYaml("faction:\n  id: 1\n  bogus: 1\n"), "bogus");
        RequireDecodeFailure(DirectorYaml("faction:\n  id: 1\n  credit_reward: 10000\n"), "faction");
        RequireDecodeFailure(DirectorYaml("faction:\n  id: 1\n  credit_cost: 10000\n"), "faction");
    }
}

TEST_CASE("Guildleve level 30 and faction rows validate against the catalog", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    auto       records = LoadedPlacementRecords();
    const auto record  = std::find_if(records.begin(), records.end(), [](const auto& row)
                                      {
                                         return row.placement.guildleveId == 12421;
                                      });
    const auto entry   = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [](const auto& row)
                                      {
                                        return row.guildleveId == 12421;
                                      });
    REQUIRE(record != records.end());
    REQUIRE(entry != native.catalog.entries.end());
    entry->factionCreditRequired = 0;
    SECTION("a regional row of level 30 or 40 loads and level 50 stays out")
    {
        entry->level = 30;
        CHECK_NOTHROW(Freeze(records, native.Context()));
        entry->level = 40;
        CHECK_NOTHROW(Freeze(records, native.Context()));
        entry->level = 50;
        RequireFreezeFailure(records, native.Context(), "catalog");
    }
    SECTION("a level-100 regional row loads only with an encounter level")
    {
        entry->level = 100;
        RequireFreezeFailure(records, native.Context(), "catalog");
        record->placement.encounterLevel = std::uint16_t{ 50 };
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
    SECTION("a regional row that needs credits still fails without a faction block")
    {
        entry->level                 = 30;
        entry->factionCreditRequired = 50;
        RequireFreezeFailure(records, native.Context(), "catalog");
    }
    SECTION("a faction block admits a credit row of its own faction")
    {
        entry->level                 = 50;
        entry->factionCreditRequired = 50;
        entry->authority             = 40019;
        record->placement.faction    = FactionRules{ 1 };
        CHECK_NOTHROW(Freeze(records, native.Context()));
        entry->level = 30;
        CHECK_NOTHROW(Freeze(records, native.Context()));
        entry->level = 25;
        RequireFreezeFailure(records, native.Context(), "faction");
        entry->level              = 30;
        record->placement.faction = FactionRules{ 2 };
        RequireFreezeFailure(records, native.Context(), "faction");
        record->placement.faction = FactionRules{ 1 };
        entry->timeLimit          = 0;
        RequireFreezeFailure(records, native.Context(), "faction");
    }
}

TEST_CASE("Guildleve director blocks validate against the catalog", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    auto records = LoadedPlacementRecords();
    // 12421 has two aims of three mobs each. Its shipped waves are cleared here.
    const auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                     {
                                         return row.placement.guildleveId == 12421;
                                     });
    const auto entry  = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [](const auto& row)
                                     {
                                        return row.guildleveId == 12421;
                                     });
    REQUIRE(record != records.end());
    REQUIRE(entry != native.catalog.entries.end());
    auto& placement = record->placement;
    placement.stages.reset();
    placement.stageMarkers.reset();
    REQUIRE(placement.targetBattleNpcIdsByAim);
    REQUIRE(entry->aim1 == 3);
    REQUIRE(entry->aim2 == 3);
    const auto first  = (*placement.targetBattleNpcIdsByAim)[0];
    const auto second = (*placement.targetBattleNpcIdsByAim)[1];
    using Stages      = std::vector<std::vector<std::uint32_t>>;
    SECTION("stages that partition the roster publish")
    {
        placement.stages = Stages{ first, second };
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
    SECTION("a stage cannot leave a roster mob out")
    {
        placement.stages = Stages{ { first[0], first[1] }, second };
        RequireFreezeFailure(std::move(records), native.Context(), "in no stage");
    }
    SECTION("a stage cannot hold a foreign or repeated mob")
    {
        placement.stages = Stages{ { first[0], first[1], first[2], 91000001 }, second };
        RequireFreezeFailure(std::move(records), native.Context(), "stages");
    }
    SECTION("a runner flees from an earlier stage into a later one")
    {
        placement.stages = Stages{ first, second };
        RunnerRule rule;
        rule.battleNpcId = first[2];
        rule.fleeAt      = 3;
        rule.path        = { RoutePoint{ 1, 2, 3 }, RoutePoint{ 4, 5, 6 } };
        rule.stage       = 1;
        rule.marker      = 1;
        placement.runner = rule;
        CHECK_NOTHROW(Freeze(records, native.Context()));
        SECTION("from the stage it releases")
        {
            placement.runner->battleNpcId = second[0];
            RequireFreezeFailure(std::move(records), native.Context(), "runner");
        }
        SECTION("past the last stage")
        {
            placement.runner->stage = 2;
            RequireFreezeFailure(std::move(records), native.Context(), "runner");
        }
        SECTION("beyond the aim totals")
        {
            placement.runner->fleeAt = 7;
            RequireFreezeFailure(std::move(records), native.Context(), "runner");
        }
    }
    SECTION("an aim member called on health and an ambient wave on a cooldown publish")
    {
        AddRule called;
        called.ids      = { second[2] };
        called.watch    = first[0];
        called.hpAtMost = 50;
        AddRule wave;
        wave.ids       = { 91000020 };
        wave.repeatIds = { 91000021 };
        wave.trigger   = AddTrigger::Kills;
        wave.aimSlot   = 0;
        wave.atLeast   = 2;
        wave.cooldown  = 30;
        placement.adds = std::vector<AddRule>{ called, wave };
        CHECK_NOTHROW(Freeze(records, native.Context()));
        SECTION("an aim member cannot repeat without ambient repeat IDs")
        {
            (*placement.adds)[0].cooldown = 30;
            RequireFreezeFailure(std::move(records), native.Context(), "cooldown");
        }
        SECTION("the watched member must be on the roster")
        {
            (*placement.adds)[0].watch = 91000099;
            RequireFreezeFailure(std::move(records), native.Context(), "watch");
        }
        SECTION("a kill count cannot exceed its aim")
        {
            (*placement.adds)[1].atLeast = 4;
            RequireFreezeFailure(std::move(records), native.Context(), "aim_slot");
        }
        SECTION("repeat IDs belong to no aim")
        {
            (*placement.adds)[1].repeatIds = { first[1] };
            RequireFreezeFailure(std::move(records), native.Context(), "repeat_ids");
        }
        SECTION("only a one-time ambient summon on the aims holds the completion")
        {
            (*placement.adds)[0].holdsCompletion = true;
            RequireFreezeFailure(std::move(records), native.Context(), "hold_completion");
        }
        SECTION("an add cannot be a marker anchor")
        {
            (*placement.adds)[1].ids = { placement.markers[0].anchorBattleNpcId };
            RequireFreezeFailure(std::move(records), native.Context(), "adds");
        }
    }
    SECTION("an aim holding an ally holds only allies")
    {
        placement.allies = std::vector<AllyRule>{ AllyRule{ second[0], true } };
        RequireFreezeFailure(records, native.Context(), "allies");
        placement.allies = std::vector<AllyRule>{ AllyRule{ second[0], true }, AllyRule{ second[1], false }, AllyRule{ second[2], false } };
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
    SECTION("cumulative aims need the summed catalog counts")
    {
        placement.aimIncludesEarlier = true;
        RequireFreezeFailure(records, native.Context(), "count does not match catalog aim");
        entry->aim2 = 6;
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
    SECTION("reveal counts only the real pairs against the catalog")
    {
        RevealRules rules;
        rules.realPairs  = 1;
        rules.pairs      = { RevealPair{ { 91000010 }, { second[0] } }, RevealPair{ { 91000011 }, { second[1] } }, RevealPair{ { 91000012 }, { second[2] } } };
        placement.reveal = rules;
        RequireFreezeFailure(records, native.Context(), "count does not match catalog aim");
        entry->aim2 = 1;
        CHECK_NOTHROW(Freeze(records, native.Context()));
        SECTION("a decoy cannot be a roster mob")
        {
            placement.reveal->pairs[0].decoys = { first[0] };
            RequireFreezeFailure(std::move(records), native.Context(), "decoy");
        }
        SECTION("a decoy cannot be a marker anchor")
        {
            placement.reveal->pairs[0].decoys = { placement.markers[0].anchorBattleNpcId };
            RequireFreezeFailure(std::move(records), native.Context(), "decoy");
        }
        SECTION("a revealed mob must be a roster mob")
        {
            placement.reveal->pairs[0].revealed = { 91000099 };
            RequireFreezeFailure(std::move(records), native.Context(), "not a roster member");
        }
        SECTION("every pair reveals the same composition")
        {
            placement.reveal->pairs[0].revealed = { first[0] };
            RequireFreezeFailure(std::move(records), native.Context(), "composition");
        }
        SECTION("a decoy is unique across the whole set")
        {
            const auto other = std::find_if(records.begin(), records.end(), [](const auto& row)
                                            {
                                                return row.placement.guildleveId != 12421 && row.placement.targetBattleNpcIdsByAim && !(*row.placement.targetBattleNpcIdsByAim)[0].empty();
                                            });
            REQUIRE(other != records.end());
            placement.reveal->pairs[0].decoys = { (*other->placement.targetBattleNpcIdsByAim)[0][0] };
            RequireFreezeFailure(std::move(records), native.Context(), "set-wide");
        }
    }
}

TEST_CASE("Guildleve point, supply and defense blocks validate against the catalog", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    auto       records  = LoadedPlacementRecords();
    const auto recordOf = [&](std::uint32_t id)
    {
        const auto found = std::find_if(records.begin(), records.end(), [id](const auto& row)
                                        {
                                            return row.placement.guildleveId == id;
                                        });
        REQUIRE(found != records.end());
        return found;
    };
    CHECK_NOTHROW(Freeze(records, native.Context()));
    SECTION("three searches credit the three finds of 10846 and a held summon waits on that aim")
    {
        auto& placement = recordOf(10846)->placement;
        REQUIRE(placement.points);
        REQUIRE(placement.points->size() == 3);
        REQUIRE(placement.adds);
        CHECK(IsPointAim(placement, 0));
        SECTION("every crediting point counts toward the catalog aim")
        {
            (*placement.points)[0].credit.reset();
            RequireFreezeFailure(std::move(records), native.Context(), "crediting points do not match");
        }
        SECTION("a trap cannot be a marker anchor")
        {
            (*placement.points)[0].trapIds = { placement.markers[0].anchorBattleNpcId };
            RequireFreezeFailure(std::move(records), native.Context(), "points[0].trap_ids");
        }
        SECTION("a trap belongs to one point")
        {
            (*placement.points)[1].trapIds = (*placement.points)[0].trapIds;
            RequireFreezeFailure(std::move(records), native.Context(), "points[1].trap_ids");
        }
        SECTION("an aim rule waits on a point aim")
        {
            placement.adds->front().aimSlot = 1;
            RequireFreezeFailure(std::move(records), native.Context(), "aim_slot");
        }
        SECTION("a point rule names an existing point")
        {
            // The rule keeps its held completion, which objective 10051 requires.
            // The point check comes first.
            placement.adds->front().trigger = AddTrigger::Point;
            placement.adds->front().point   = 3;
            RequireFreezeFailure(std::move(records), native.Context(), "requires a point index");
        }
    }
    SECTION("the protected ambush find of 11727 needs the health rule that releases it")
    {
        auto& placement = recordOf(11727)->placement;
        REQUIRE(placement.points);
        REQUIRE(placement.points->back().protect);
        placement.adds.reset();
        RequireFreezeFailure(std::move(records), native.Context(), "requires a health rule watching its IDs");
    }
    SECTION("the detect supply of 10905 belongs to no aim")
    {
        auto& placement = recordOf(10905)->placement;
        REQUIRE(placement.supply);
        REQUIRE(placement.supply->command);
        REQUIRE(placement.targetBattleNpcIdsByAim);
        placement.supply->ids.push_back((*placement.targetBattleNpcIdsByAim)[0][0]);
        RequireFreezeFailure(std::move(records), native.Context(), "supply.ids");
    }
    SECTION("the defense of 10907 ends with its whole roster")
    {
        auto& placement = recordOf(10907)->placement;
        REQUIRE(placement.survive);
        REQUIRE(placement.targetBattleNpcIdsByAim);
        const auto target = (*placement.targetBattleNpcIdsByAim)[0][0];
        SECTION("every roster member joins the final attack")
        {
            placement.survive->finalIds.clear();
            RequireFreezeFailure(std::move(records), native.Context(), "is not in the final attack");
        }
        SECTION("a wave member belongs to no aim")
        {
            placement.survive->waves[1].choices[0].push_back(target);
            RequireFreezeFailure(std::move(records), native.Context(), "survive.waves");
        }
    }
}

TEST_CASE("Guildleve hunt drop rules validate against an item roster", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    NativePlacementInputs native = LoadedNativePlacementInputs();
    native.RequireValid();
    auto records = LoadedPlacementRecords();
    // Unstaged, so the sections below can shrink the roster without orphaning a stage id.
    const auto record = std::find_if(records.begin(), records.end(), [](const auto& row)
                                     {
                                         return row.placement.objectiveMode == ObjectiveMode::KillForItems && row.placement.targetBattleNpcIdsByAim && !row.placement.stages && !row.placement.points;
                                     });
    REQUIRE(record != records.end());
    auto&      placement = record->placement;
    const auto id        = placement.guildleveId;
    const auto entry     = std::find_if(native.catalog.entries.begin(), native.catalog.entries.end(), [id](const auto& row)
                                        {
                                        return row.guildleveId == id;
                                        });
    REQUIRE(entry != native.catalog.entries.end());
    const std::array<int, 4> aims{ entry->aim1, entry->aim2, entry->aim3, entry->aim4 };
    const auto               slot = static_cast<std::uint8_t>(std::find_if(aims.begin(), aims.end(), [](int aim)
                                                                           {
                                                                 return aim > 0;
                                                                           }) -
                                                              aims.begin());
    REQUIRE(slot < 4);
    SECTION("a rule on an item aim publishes")
    {
        placement.drops = std::vector<HuntDrop>{ HuntDrop{ slot, 70, 1, 1 } };
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
    SECTION("a rule cannot target an aim without an item")
    {
        placement.drops = std::vector<HuntDrop>{ HuntDrop{ 3, 70, 1, 1 } };
        RequireFreezeFailure(std::move(records), native.Context(), "drops");
    }
    SECTION("a roster that cannot reach the aim is refused")
    {
        placement.drops = std::vector<HuntDrop>{ HuntDrop{ slot, 70, 1, 1 } };
        switch (slot)
        {
            case 0:
                entry->aim1 = static_cast<std::int8_t>(entry->aim1 + 20);
                break;
            case 1:
                entry->aim2 = static_cast<std::int8_t>(entry->aim2 + 20);
                break;
            case 2:
                entry->aim3 = static_cast<std::int8_t>(entry->aim3 + 20);
                break;
            default:
                entry->aim4 = static_cast<std::int8_t>(entry->aim4 + 20);
                break;
        }
        RequireFreezeFailure(std::move(records), native.Context(), "count does not match catalog aim");
    }
    SECTION("a larger per-kill maximum lets a smaller roster reach the aim")
    {
        auto& ids = (*placement.targetBattleNpcIdsByAim)[slot];
        REQUIRE(ids.size() >= 2);
        ids.pop_back();
        placement.drops = std::vector<HuntDrop>{ HuntDrop{ slot, 100, 1, 2 } };
        CHECK_NOTHROW(Freeze(records, native.Context()));
    }
}

TEST_CASE("Guildleve director blocks publish to Lua", "[map][guildleve][lua][guildleves]")
{
    bahamut::lua::LuaHost                           host(std::filesystem::path("scripts"));
    std::vector<bahamut::map::MapLuaGuildleveEntry> entries;
    const std::array<std::string, 9>                yaml{
        DirectorYaml(kStagesYaml + kRunnerYaml),
        DirectorYaml(kRevealYaml),
        DirectorYaml(kDropsYaml, "kill_for_items"),
        DirectorYaml("aim_includes_earlier: true\n"),
        DirectorYaml(kRunnersYaml),
        DirectorYaml(kAddsYaml + kAlliesYaml),
        DirectorYaml(kPointsYaml),
        DirectorYaml(kRevealYaml + kDetectYaml),
        DirectorYaml(kSurviveYaml),
    };
    for (std::size_t index = 0; index < yaml.size(); ++index)
    {
        bahamut::map::MapLuaGuildleveEntry entry;
        entry.guildleveId = static_cast<std::uint32_t>(90001 + index);
        entry.placement   = std::make_shared<const Placement>(Decode(yaml[index]));
        entries.push_back(std::move(entry));
    }
    const sol::function lookup = InstallGuildleveDataLookup(host, entries);
    using Ids                  = std::vector<std::uint32_t>;
    const Ids markers{ 90001006, 90001007, 90001008 };
    SECTION("stages publish with the first stage as the start roster and 1-based runner indices")
    {
        const sol::table published = lookup(90001);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001, 90001002 }));
        CHECK(TableIds(published["markerIds"]) == markers);
        const sol::table stages = published["stages"];
        REQUIRE(stages.size() == 2);
        CHECK((TableIds(stages.get<sol::table>(2)) == Ids{ 90001003 }));
        const sol::table runner = published["runner"];
        CHECK(runner.get<std::uint32_t>("battleNpcId") == 90001002);
        CHECK(runner.get<int>("fleeAt") == 2);
        CHECK(runner.get<int>("hpAtMost") == 50);
        CHECK(runner.get<double>("speedMultiplier") == 3.5);
        CHECK(runner.get<int>("stage") == 2);
        CHECK(runner.get<int>("marker") == 3);
        const sol::table path = runner["path"];
        REQUIRE(path.size() == 2);
        CHECK(path.get<sol::table>(2).get<double>("z") == 6.0);
        CHECK(published["reveal"].get_type() != sol::type::table);
        CHECK(published["drops"].get_type() != sol::type::table);
        CHECK(published["aimIncludesEarlier"].get_type() != sol::type::boolean);
    }
    SECTION("reveal withholds the revealed mobs and adds the decoys to the start roster")
    {
        const sol::table published = lookup(90002);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001, 90001010, 90001011 }));
        const sol::table reveal = published["reveal"];
        CHECK(reveal.get<int>("realPairs") == 1);
        const sol::table pairs = reveal["pairs"];
        REQUIRE(pairs.size() == 2);
        CHECK((TableIds(pairs.get<sol::table>(2).get<sol::table>("decoys")) == Ids{ 90001011 }));
        CHECK((TableIds(pairs.get<sol::table>(2).get<sol::table>("revealed")) == Ids{ 90001003 }));
        CHECK(published["stages"].get_type() != sol::type::table);
    }
    SECTION("hunt drops publish with a 1-based aim and keep the full roster")
    {
        const sol::table published = lookup(90003);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001, 90001002, 90001003 }));
        const sol::table drops = published["drops"];
        REQUIRE(drops.size() == 1);
        const sol::table rule = drops.get<sol::table>(1);
        CHECK(rule.get<int>("aim") == 1);
        CHECK(rule.get<int>("chance") == 70);
        CHECK(rule.get<int>("min") == 1);
        CHECK(rule.get<int>("max") == 3);
    }
    SECTION("cumulative aims publish a flag and an unchanged roster")
    {
        const sol::table published = lookup(90004);
        CHECK(published.get<bool>("aimIncludesEarlier"));
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001, 90001002, 90001003 }));
    }
    SECTION("stage markers and runners publish with 1-based stages and circles")
    {
        const sol::table published = lookup(90005);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001 }));
        CHECK((TableIds(published["stageMarkers"]) == Ids{ 1, 3, 2 }));
        CHECK(published["runner"].get_type() != sol::type::table);
        const sol::table runners = published["runners"];
        REQUIRE(runners.size() == 2);
        const sol::table early = runners.get<sol::table>(1);
        const sol::table late  = runners.get<sol::table>(2);
        CHECK(early.get<std::uint32_t>("battleNpcId") == 90001001);
        CHECK(early.get<int>("stage") == 2);
        CHECK(early.get<double>("speedMultiplier") == 1.0);
        CHECK_FALSE(early["hpAtMost"].valid());
        CHECK(late.get<int>("stage") == 3);
        CHECK(late.get<int>("marker") == 3);
        CHECK(late.get<int>("hpAtMost") == 40);
    }
    SECTION("adds and allies publish and their members leave the start roster")
    {
        const sol::table published = lookup(90006);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001 }));
        const sol::table adds = published["adds"];
        REQUIRE(adds.size() == 2);
        const sol::table health = adds.get<sol::table>(1);
        CHECK(health.get<std::string>("on") == "health");
        CHECK((TableIds(health["ids"]) == Ids{ 90001003 }));
        CHECK(health.get<std::uint32_t>("watch") == 90001000);
        CHECK(health.get<int>("hpAtMost") == 50);
        CHECK(health.get<bool>("onDeath"));
        CHECK_FALSE(health.get<bool>("holdCompletion"));
        const sol::table kills = adds.get<sol::table>(2);
        CHECK(kills.get<std::string>("on") == "kills");
        CHECK(kills.get<int>("aim") == 1);
        CHECK(kills.get<int>("atLeast") == 1);
        CHECK(kills.get<int>("cooldown") == 30);
        CHECK((TableIds(kills["repeatIds"]) == Ids{ 90001021 }));
        CHECK((TableIds(kills["countIds"]) == Ids{ 90001000, 90001001 }));
        const sol::table allies = published["allies"];
        REQUIRE(allies.size() == 1);
        const sol::table ally = allies.get<sol::table>(1);
        CHECK(ally.get<std::uint32_t>("battleNpcId") == 90001002);
        CHECK(ally.get<bool>("failOnDeath"));
        CHECK(ally.get<int>("aim") == 2);
        CHECK((TableIds(ally["creditAfter"]) == Ids{ 90001000, 90001001 }));
    }
    SECTION("points, their supply and their add rules publish with 1-based indices")
    {
        const sol::table published = lookup(90007);
        CHECK((TableIds(published["spawnIds"]) == Ids{ 90001000, 90001001, 90001002, 90001003 }));
        const sol::table points = published["points"];
        REQUIRE(points.size() == 2);
        const sol::table search = points.get<sol::table>(1);
        CHECK(search.get<std::string>("trigger") == "examine");
        CHECK(search.get<int>("chance") == 60);
        CHECK(search.get<int>("credit") == 3);
        CHECK(search.get<double>("z") == 3.0);
        CHECK((TableIds(search["trapIds"]) == Ids{ 90001040 }));
        CHECK_FALSE(search["after"].valid());
        CHECK_FALSE(search.get<bool>("needsSupply"));
        const sol::table guarded = points.get<sol::table>(2);
        CHECK(guarded.get<std::string>("trigger") == "proximity");
        CHECK(guarded.get<double>("radius") == 3.5);
        CHECK(guarded.get<int>("after") == 1);
        CHECK_FALSE(guarded["credit"].valid());
        CHECK((TableIds(guarded["ids"]) == Ids{ 90001041 }));
        CHECK(guarded.get<bool>("needsSupply"));
        CHECK(guarded.get<bool>("protect"));
        const sol::table supply = published["supply"];
        CHECK((TableIds(supply["ids"]) == Ids{ 90001042 }));
        CHECK(supply.get<int>("maximum") == 1);
        CHECK_FALSE(supply["command"].valid());
        const sol::table adds = published["adds"];
        REQUIRE(adds.size() == 2);
        CHECK(adds.get<sol::table>(1).get<std::string>("on") == "aim");
        CHECK(adds.get<sol::table>(1).get<int>("aim") == 3);
        CHECK(adds.get<sol::table>(1).get<bool>("holdCompletion"));
        CHECK(adds.get<sol::table>(2).get<std::string>("on") == "point");
        CHECK(adds.get<sol::table>(2).get<int>("point") == 2);
    }
    SECTION("a content command supply publishes its variation")
    {
        const sol::table published = lookup(90008);
        const sol::table supply    = published["supply"];
        CHECK(supply.get<int>("maximum") == 6);
        CHECK(supply.get<std::uint32_t>("command") == 40002);
    }
    SECTION("a defense publishes its waves and withholds the final attack from the start roster")
    {
        const sol::table published = lookup(90009);
        CHECK(published["spawnIds"].get_type() != sol::type::table);
        const sol::table survive = published["survive"];
        CHECK(survive.get<int>("seconds") == 300);
        CHECK(survive.get<double>("radius") == 30.0);
        CHECK(survive.get<double>("x") == 1.0);
        const sol::table waves = survive["waves"];
        REQUIRE(waves.size() == 2);
        CHECK(waves.get<sol::table>(2).get<int>("at") == 60);
        const sol::table choices = waves.get<sol::table>(1).get<sol::table>("choices");
        REQUIRE(choices.size() == 2);
        CHECK((TableIds(choices.get<sol::table>(2)) == Ids{ 90001051, 90001052 }));
        CHECK((TableIds(survive["final"]) == Ids{ 90001000, 90001001, 90001002, 90001003 }));
    }
}

TEST_CASE("Guildleve staged roster clears only after every released stage dies", "[map][guildleve][guildleves]")
{
    // Aim one holds mobs 0 and 1, aim two holds mobs 2 and 3. Mob 3 arrives with the second stage.
    const auto staged = Decode(DirectorYaml(kStagesYaml + kRunnerYaml));
    const Aims targets{ 2, 2, 0, 0 };
    const auto evaluate = [&](const Placement& placement, const Aims& current, const std::vector<RosterMember>& members)
    {
        return EvaluateRoster(placement, targets, current, members);
    };
    const Aims none{};
    SECTION("the first stage alone is a valid partial roster")
    {
        const auto start = evaluate(staged, none, { { 0, false }, { 0, false }, { 1, false } });
        CHECK(start.valid);
        CHECK((start.progress == none));
        CHECK_FALSE(start.complete);
        const Aims firstKills{ 2, 0, 0, 0 };
        const auto afterKills = evaluate(staged, none, { { 0, true }, { 0, true }, { 1, false } });
        CHECK(afterKills.valid);
        CHECK((afterKills.progress == firstKills));
    }
    SECTION("a plain roster must be fully present to count a kill")
    {
        const auto plain   = Decode(DirectorYaml(""));
        const auto partial = evaluate(plain, none, { { 0, true }, { 0, false }, { 1, false } });
        CHECK_FALSE(partial.valid);
        const auto full = evaluate(plain, none, { { 0, true }, { 0, false }, { 1, false }, { 1, false } });
        CHECK(full.valid);
    }
    SECTION("the run completes after the runner and the released stage die")
    {
        const Aims afterFlee{ 2, 0, 0, 0 };
        // Mob 2 is the fled runner and mob 3 the spawned second stage.
        const auto released = evaluate(staged, afterFlee, { { 0, true }, { 0, true }, { 1, false }, { 1, false } });
        CHECK(released.valid);
        CHECK_FALSE(released.complete);
        const Aims lastStage{ 2, 1, 0, 0 };
        const auto stageDead = evaluate(staged, afterFlee, { { 0, true }, { 0, true }, { 1, false }, { 1, true } });
        CHECK(stageDead.valid);
        CHECK((stageDead.progress == lastStage));
        CHECK_FALSE(stageDead.complete);
        const auto runnerDead = evaluate(staged, lastStage, { { 0, true }, { 0, true }, { 1, true }, { 1, true } });
        CHECK(runnerDead.valid);
        CHECK(runnerDead.complete);
    }
    SECTION("a runner that never dies leaves the aim unmet and progress cannot fall back")
    {
        const Aims reached{ 2, 1, 0, 0 };
        const auto stalled = evaluate(staged, reached, { { 0, true }, { 0, true }, { 1, false }, { 1, true } });
        CHECK(stalled.valid);
        CHECK_FALSE(stalled.complete);
        const auto fewer = evaluate(staged, reached, { { 0, true }, { 0, true }, { 1, false }, { 1, false } });
        CHECK_FALSE(fewer.valid);
    }
    SECTION("an aim cannot hold more mobs than its share")
    {
        const auto crowded = evaluate(staged, none, { { 0, false }, { 0, false }, { 0, false } });
        CHECK_FALSE(crowded.valid);
    }
}

TEST_CASE("Guildleve reveal roster never counts decoys or surplus reveals", "[map][guildleve][guildleves]")
{
    Placement reveal;
    reveal.targetBattleNpcIdsByAim = AimGroups{ std::vector<std::uint32_t>{ 1, 2, 3 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} };
    RevealRules rules;
    rules.realPairs = 1;
    rules.pairs     = { RevealPair{ { 11 }, { 1 } }, RevealPair{ { 12 }, { 2 } }, RevealPair{ { 13 }, { 3 } } };
    reveal.reveal   = rules;
    const Aims targets{ 1, 0, 0, 0 };
    const Aims none{};
    CHECK(IsRevealDecoy(reveal, 12));
    CHECK_FALSE(IsRevealDecoy(reveal, 2));
    SECTION("nothing is revealed yet")
    {
        const std::vector<RosterMember> noMembers;
        const auto                      start = EvaluateRoster(reveal, targets, none, noMembers);
        CHECK(start.valid);
        CHECK_FALSE(start.complete);
    }
    SECTION("the one real pair reveals and dies")
    {
        const std::vector<RosterMember> aliveOne{ { 0, false } };
        const std::vector<RosterMember> deadOne{ { 0, true } };
        const auto                      revealed = EvaluateRoster(reveal, targets, none, aliveOne);
        CHECK(revealed.valid);
        CHECK_FALSE(revealed.complete);
        const auto dead = EvaluateRoster(reveal, targets, none, deadOne);
        CHECK(dead.valid);
        CHECK(dead.complete);
    }
    SECTION("a second reveal beyond the real pairs is refused")
    {
        const std::vector<RosterMember> two{ { 0, true }, { 0, false } };
        const auto                      extra = EvaluateRoster(reveal, targets, none, two);
        CHECK_FALSE(extra.valid);
    }
}

TEST_CASE("Guildleve ally aims and ambient adds stay out of native accounting", "[map][guildleve][guildleves]")
{
    Placement placement;
    placement.targetBattleNpcIdsByAim = AimGroups{ std::vector<std::uint32_t>{ 1, 2 }, std::vector<std::uint32_t>{ 3 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} };
    placement.allies                  = std::vector<AllyRule>{ AllyRule{ 3, true } };
    AddRule summon;
    summon.ids             = { 9 };
    summon.trigger         = AddTrigger::Aims;
    summon.holdsCompletion = true;
    placement.adds         = std::vector<AddRule>{ summon };
    const Aims targets{ 2, 1, 0, 0 };
    const Aims none{};
    CHECK_FALSE(IsAllyAim(placement, 0));
    CHECK(IsAllyAim(placement, 1));
    CHECK_FALSE(IsAllyAim(placement, 2));
    CHECK(IsAmbientHostile(placement, 9));
    CHECK_FALSE(IsAmbientHostile(placement, 1));
    CHECK_FALSE(IsAmbientHostile(placement, 3));
    CHECK(HoldsCompletion(placement));
    CHECK(DefersRoster(placement));
    SECTION("hostile kills advance their aim and leave the ally aim to the script")
    {
        const std::vector<RosterMember> members{ { 0, true }, { 0, true }, { 1, false } };
        const auto                      kills = EvaluateRoster(placement, targets, none, members);
        CHECK(kills.valid);
        CHECK((kills.progress == Aims{ 2, 0, 0, 0 }));
        CHECK_FALSE(kills.complete);
        const auto credited = EvaluateRoster(placement, targets, Aims{ 2, 1, 0, 0 }, members);
        CHECK(credited.valid);
        CHECK(credited.complete);
    }
    SECTION("a dead ally never credits its aim")
    {
        const std::vector<RosterMember> members{ { 0, true }, { 0, true }, { 1, true } };
        const auto                      fallen = EvaluateRoster(placement, targets, none, members);
        CHECK(fallen.valid);
        CHECK((fallen.progress == Aims{ 2, 0, 0, 0 }));
    }
    SECTION("an add rule that does not hold leaves the completion to the native clear")
    {
        placement.adds->front().holdsCompletion = false;
        CHECK_FALSE(HoldsCompletion(placement));
    }
}

TEST_CASE("Guildleve point aims advance only through the content script", "[map][guildleve][guildleves]")
{
    Placement placement;
    placement.targetBattleNpcIdsByAim = AimGroups{ std::vector<std::uint32_t>{ 1, 2 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} };
    PointRule find;
    find.credit       = std::uint8_t{ 1 };
    PointRule trapped = find;
    trapped.chance    = 50;
    trapped.trapIds   = { 7 };
    placement.points  = std::vector<PointRule>{ find, trapped };
    const Aims                      targets{ 2, 2, 0, 0 };
    const std::vector<RosterMember> members{ { 0, true }, { 0, true } };
    CHECK(IsPointAim(placement, 1));
    CHECK(IsAmbientHostile(placement, 7));
    CHECK(DefersRoster(placement));
    const auto found = EvaluateRoster(placement, targets, Aims{ 0, 1, 0, 0 }, members);
    CHECK(found.valid);
    CHECK((found.progress == Aims{ 2, 1, 0, 0 }));
    CHECK_FALSE(found.complete);
    const auto finished = EvaluateRoster(placement, targets, Aims{ 2, 2, 0, 0 }, members);
    CHECK(finished.valid);
    CHECK(finished.complete);
}

TEST_CASE("Guildleve clear-credited aim counts when the last enemy falls", "[map][guildleve][guildleves]")
{
    Placement placement;
    placement.stages                  = std::vector<std::vector<std::uint32_t>>{ { 1 }, { 2 } };
    placement.targetBattleNpcIdsByAim = AimGroups{ std::vector<std::uint32_t>{ 1 }, std::vector<std::uint32_t>{ 2 }, std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{} };
    placement.clearCreditAim          = std::uint8_t{ 3 };
    const Aims targets{ 1, 1, 0, 1 };
    const auto early = EvaluateRoster(placement, targets, Aims{}, std::vector<RosterMember>{ { 0, true }, { 1, false } });
    CHECK(early.valid);
    CHECK((early.progress == Aims{ 1, 0, 0, 0 }));
    CHECK_FALSE(early.complete);
    const auto last = EvaluateRoster(placement, targets, Aims{ 1, 0, 0, 0 }, std::vector<RosterMember>{ { 0, true }, { 1, true } });
    CHECK(last.valid);
    CHECK(last.complete);
    CHECK((last.progress == targets));
}

TEST_CASE("Guildleve repeat waves are fresh aim rows that count again", "[map][guildleve][database][guildleves]")
{
    GuildleveSettingsScope settings;
    bahamut::settings::Init(std::filesystem::current_path());
    const auto records  = LoadedPlacementRecords();
    const auto placeFor = [&](std::uint32_t id)
    {
        const auto record = std::find_if(records.begin(), records.end(), [id](const auto& row)
                                         {
                                             return row.placement.guildleveId == id;
                                         });
        REQUIRE(record != records.end());
        return record->placement;
    };
    SECTION("each wave of 12483 is a distinct set of aim rows on a cycling circle")
    {
        const auto placement = placeFor(12483);
        REQUIRE(placement.objectiveMode == ObjectiveMode::KillForItems);
        REQUIRE(placement.stages);
        REQUIRE(placement.stageMarkers);
        CHECK((*placement.stageMarkers == std::vector<std::uint8_t>{ 0, 1, 2, 0 }));
        const auto&             aim = (*placement.targetBattleNpcIdsByAim)[0];
        std::set<std::uint32_t> seen;
        std::size_t             rows = 0;
        for (const auto& wave : *placement.stages)
        {
            CHECK(wave.size() == 2);
            for (const auto id : wave)
            {
                ++rows;
                CHECK(seen.insert(id).second);
                CHECK(std::find(aim.begin(), aim.end(), id) != aim.end());
                CHECK_FALSE(IsAmbientHostile(placement, id));
            }
        }
        CHECK(rows == aim.size());
        CHECK(DefersRoster(placement));
        CHECK_FALSE(HoldsCompletion(placement));
    }
    SECTION("a summon hunt holds its completion for ambient summons")
    {
        const auto placement = placeFor(12488);
        REQUIRE(placement.adds);
        CHECK(HoldsCompletion(placement));
        for (const auto id : placement.adds->front().ids)
        {
            CHECK(IsAmbientHostile(placement, id));
        }
    }
    SECTION("1117 fails when its ally falls and credits the ally aim from the script")
    {
        const auto placement = placeFor(1117);
        REQUIRE(placement.allies);
        CHECK((placement.allies->front() == AllyRule{ 64117001, true }));
        CHECK(IsAllyAim(placement, 3));
        CHECK_FALSE(IsAllyAim(placement, 0));
    }
}

TEST_CASE("Guildleve cumulative aims advance together and finish only at the full count", "[map][guildleve][guildleves]")
{
    Placement cumulative;
    cumulative.aimIncludesEarlier      = true;
    cumulative.targetBattleNpcIdsByAim = AimGroups{ std::vector<std::uint32_t>{ 1, 2 }, std::vector<std::uint32_t>{ 3, 4 }, std::vector<std::uint32_t>{ 5, 6 }, std::vector<std::uint32_t>{} };
    const Aims targets{ 2, 4, 6, 0 };
    const Aims none{};
    const auto direct = DirectTargets(cumulative, targets);
    CHECK((direct == std::array<std::uint16_t, 4>{ 2, 2, 2, 0 }));
    const std::vector<RosterMember> alive{ { 0, false }, { 0, false }, { 1, false }, { 1, false }, { 2, false }, { 2, false } };
    SECTION("a kill in an early aim also advances the later aims")
    {
        auto members    = alive;
        members[0].dead = true;
        const Aims oneKill{ 1, 1, 1, 0 };
        const auto first = EvaluateRoster(cumulative, targets, none, members);
        CHECK(first.valid);
        CHECK((first.progress == oneKill));
    }
    SECTION("the last aim reaches its total only when every mob dies")
    {
        auto members = alive;
        for (std::size_t index = 0; index < 5; ++index)
        {
            members[index].dead = true;
        }
        const Aims almost{ 2, 4, 5, 0 };
        const auto partial = EvaluateRoster(cumulative, targets, none, members);
        CHECK((partial.progress == almost));
        CHECK_FALSE(partial.complete);
        members[5].dead = true;
        const auto all  = EvaluateRoster(cumulative, targets, none, members);
        CHECK(all.complete);
        CHECK((all.progress == targets));
    }
}

TEST_CASE("Guildleve plain records keep their roster accounting", "[map][guildleve][database][guildleves]")
{
    const auto& data  = *bahamut::test::ProductionMapStaticData();
    std::size_t plain = 0;
    for (const auto& entry : data.guildleves)
    {
        if (!entry.placement)
        {
            continue;
        }
        const auto& placement = *entry.placement;
        if (placement.aimIncludesEarlier || placement.stages || placement.runner || placement.runners || placement.reveal || placement.drops || placement.adds || placement.allies || placement.points || placement.supply || placement.survive)
        {
            continue;
        }
        INFO(entry.guildleveId);
        ++plain;
        const Aims targets{ static_cast<std::uint8_t>(std::max<int>(entry.aim1, 0)), static_cast<std::uint8_t>(std::max<int>(entry.aim2, 0)), static_cast<std::uint8_t>(std::max<int>(entry.aim3, 0)), static_cast<std::uint8_t>(std::max<int>(entry.aim4, 0)) };
        CHECK_FALSE(DefersRoster(placement));
        const std::array<std::uint16_t, 4> direct = DirectTargets(placement, targets);
        CHECK((direct == std::array<std::uint16_t, 4>{ targets[0], targets[1], targets[2], targets[3] }));
        CHECK((JournalProgress(placement, targets, targets) == targets));
        CHECK_FALSE(IsRevealDecoy(placement, placement.markers[0].anchorBattleNpcId));
    }
    CHECK(plain > 100);
}

TEST_CASE("Guildleve hunt drops roll repeatably and always finish the aim", "[map][guildleve][guildleves]")
{
    SECTION("a retried kill rolls the same")
    {
        const HuntDrop odds{ 0, 70, 1, 3 };
        const auto     seed = HuntDropSeed(1700000000, 10823, 2, 60823001);
        CHECK(seed == HuntDropSeed(1700000000, 10823, 2, 60823001));
        CHECK(seed != HuntDropSeed(1700000000, 10823, 2, 60823002));
        CHECK(seed != HuntDropSeed(1700000000, 10823, 3, 60823001));
        CHECK(RollHuntDrop(odds, seed, 5, 4) == RollHuntDrop(odds, seed, 5, 4));
    }
    SECTION("a kill never yields more than the missing count")
    {
        const HuntDrop odds{ 0, 100, 2, 4 };
        CHECK(RollHuntDrop(odds, 12345, 1, 9) == 1);
        CHECK(RollHuntDrop(odds, 12345, 0, 9) == 0);
    }
    SECTION("every roster of enough mobs finishes the aim whatever the rolls")
    {
        struct Case
        {
            HuntDrop      odds;
            std::uint32_t need;
            std::uint32_t mobs;
        };

        for (const Case& item : { Case{ { 0, 70, 1, 1 }, 3, 5 }, Case{ { 0, 1, 1, 1 }, 4, 4 }, Case{ { 0, 100, 2, 4 }, 20, 11 }, Case{ { 0, 85, 1, 1 }, 5, 10 } })
        {
            for (std::uint32_t start = 0; start < 200; ++start)
            {
                INFO(start);
                auto need = item.need;
                for (std::uint32_t kill = 0; kill < item.mobs; ++kill)
                {
                    const auto quantity = RollHuntDrop(item.odds, HuntDropSeed(start, 10823, 1, 60823000 + kill), need, item.mobs - kill - 1);
                    REQUIRE(quantity <= need);
                    need -= quantity;
                }
                CHECK(need == 0);
            }
        }
    }
    SECTION("a roster too small for the maximum cannot finish")
    {
        const HuntDrop odds{ 0, 100, 1, 1 };
        auto           need = 3U;
        for (std::uint32_t kill = 0; kill < 2; ++kill)
        {
            need -= RollHuntDrop(odds, HuntDropSeed(1, 10823, 1, 60823000 + kill), need, 1 - kill);
        }
        CHECK(need == 1);
    }
}

TEST_CASE("Guildleve rewards follow the star, early finish, link and share formula", "[map][guildleve][guildleves]")
{
    using namespace bahamut::map::data::guildleves;
    bahamut::map::MapLuaGuildleveEntry catalog;
    catalog.guildleveId = 9;
    catalog.level       = 20;
    catalog.timeLimit   = 10;
    catalog.aim1        = 3;
    catalog.mob2        = 5;
    // Level 20 with four objectives: 2400 + 9 * 115 + 4 * 69 levequest gil, 3580 EXP at one star.
    CHECK(OfferGil(catalog, nullptr) == 3711);
    const auto one = CompletionReward(catalog, nullptr, 1, 0, RewardShare::Full, 0);
    CHECK(one.levequestGil == 3711);
    CHECK(one.completionGil == 90);
    CHECK(one.difficultyBonusGil == 0);
    CHECK(one.factionBonusGil == 0);
    CHECK(one.exp == 3580);
    CHECK(one.TotalGil() == 3801);
    const std::array<std::uint32_t, 5> exp{ 3580, 4117, 4654, 5191, 5728 };
    const std::array<std::uint32_t, 5> gil{ 90, 98, 106, 114, 122 };
    for (std::uint8_t stars = 1; stars <= 5; ++stars)
    {
        const auto reward = CompletionReward(catalog, nullptr, stars, 0, RewardShare::Full, 0);
        CHECK(reward.exp == exp[stars - 1]);
        CHECK(reward.completionGil == gil[stars - 1]);
        CHECK(reward.levequestGil == 3711);
    }
    // Half the limit left adds six percent EXP and 12.5 completion gil, rounded to even.
    const auto early = CompletionReward(catalog, nullptr, 1, 300, RewardShare::Full, 0);
    CHECK(early.exp == 3795);
    CHECK(early.completionGil == 102);
    CHECK(CompletionReward(catalog, nullptr, 1, 900, RewardShare::Full, 0).exp == 3580);
    // Two linked members add ten percent to every part of a full share.
    const auto linked = CompletionReward(catalog, nullptr, 1, 0, RewardShare::Full, 2);
    CHECK(linked.exp == 3938);
    CHECK(linked.completionGil == 99);
    CHECK(linked.levequestGil == 4082);
    // A helper earns only the completion gil and EXP, without the link bonus.
    const auto helper = CompletionReward(catalog, nullptr, 1, 0, RewardShare::Helper, 2);
    CHECK(helper.exp == 3580);
    CHECK(helper.completionGil == 90);
    CHECK(helper.levequestGil == 0);
    CHECK(helper.TotalGil() == 90);
    // A per-leve row replaces the levequest, completion and faction gil. EXP keeps the formula.
    RewardRow row;
    row.guildleveId       = 9;
    row.levequestGil      = 984;
    row.completionGil     = 1410;
    row.factionBonusGil   = 875;
    const auto overridden = CompletionReward(catalog, &row, 3, 300, RewardShare::Full, 0);
    CHECK(OfferGil(catalog, &row) == 984);
    CHECK(overridden.levequestGil == 984);
    CHECK(overridden.completionGil == 1410);
    CHECK(overridden.factionBonusGil == 875);
    CHECK(overridden.exp == 4933);
    CHECK(overridden.TotalGil() == 3269);
    // A regional leve paying faction credits earns the formula faction bonus.
    catalog.authority = 40001;
    CHECK(CompletionReward(catalog, nullptr, 3, 300, RewardShare::Full, 0).factionBonusGil == 25);
}

TEST_CASE("Guildleve stars raise enemy levels and faction battlefields scale with the party", "[map][guildleve][guildleves]")
{
    using namespace bahamut::map::data::guildleves;
    bahamut::map::MapLuaGuildleveEntry regional;
    regional.guildleveId = 12401;
    CHECK_FALSE(HasFixedDifficulty(regional));
    CHECK(MobLevelBonus(regional, 0) == 0);
    CHECK(MobLevelBonus(regional, 2) == 6);
    CHECK(MobLevelBonus(regional, 4) == 12);
    bahamut::map::MapLuaGuildleveEntry faction;
    faction.guildleveId = 1001;
    faction.objective   = 13001;
    faction.level       = 20;
    CHECK(HasFixedDifficulty(faction));
    CHECK(MobLevelBonus(faction, 0) == 3);
    CHECK(MobLevelBonus(faction, 4) == 3);
    // A fixed leve pays one star and takes no link bonus.
    CHECK(CompletionReward(faction, nullptr, 5, 0, RewardShare::Full, 2).exp == CompletionReward(faction, nullptr, 1, 0, RewardShare::Full, 0).exp);
    CHECK(PartyScalingPercent(1001, 1) == std::pair<std::uint32_t, std::uint32_t>{ 100, 100 });
    CHECK(PartyScalingPercent(1001, 2) == std::pair<std::uint32_t, std::uint32_t>{ 100, 100 });
    CHECK(PartyScalingPercent(1213, 4) == std::pair<std::uint32_t, std::uint32_t>{ 116, 106 });
    CHECK(PartyScalingPercent(1011, 4) == std::pair<std::uint32_t, std::uint32_t>{ 100, 100 });
    CHECK(PartyScalingPercent(12401, 4) == std::pair<std::uint32_t, std::uint32_t>{ 100, 100 });
}

TEST_CASE("Guildleve reward table loads every leve and fails closed", "[map][guildleve][guildleves]")
{
    using namespace bahamut::map::data::guildleves;
    const auto& table = LoadRewardTable();
    CHECK(table.rows.size() == 481);
    const auto* row = FindRewardRow(table, 2);
    REQUIRE(row);
    CHECK(row->levequestGil == 984);
    CHECK(row->completionGil == std::optional<std::uint32_t>{ 1410 });
    CHECK(row->factionBonusGil == std::optional<std::uint32_t>{ 875 });
    CHECK_FALSE(FindRewardRow(table, 99999));
    CHECK_THROWS(DecodeRewardTable("rewards:\n  - {guildleve_id: 2, levequest_gil: 1}\n  - {guildleve_id: 2, levequest_gil: 2}\n"));
    CHECK_THROWS(DecodeRewardTable("rewards:\n  - {guildleve_id: 2, levequest_gil: 0}\n"));
    CHECK_THROWS(DecodeRewardTable("rewards:\n  - {guildleve_id: 2, levequest_gil: 5, bonus: 1}\n"));
}
