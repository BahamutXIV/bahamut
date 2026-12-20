#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "zone/zone_entrance.h"
#include "zone/zone_entrance_defaults.h"

namespace
{

bahamut::map::ZoneEntrance MakeEntrance(
    std::uint32_t                     id,
    std::uint32_t                     zoneId,
    const std::optional<std::string>& privateAreaName = std::nullopt)
{
    bahamut::map::ZoneEntrance entrance;
    entrance.id              = id;
    entrance.zoneId          = zoneId;
    entrance.privateAreaName = privateAreaName;
    entrance.spawnType       = 15;
    entrance.position        = { 0.000, 0.000, 0.000, 0.000 };
    return entrance;
}

TEST_CASE("Zone entrance defaults prefer the lowest public entrance", "[map][zone-entrance-defaults]")
{
    // The lowest public entrance must win over an earlier private entrance.
    std::vector<bahamut::map::ZoneEntrance> entrances = {
        MakeEntrance(1, 155, std::string("Inn")),
        MakeEntrance(2, 155),
        MakeEntrance(3, 155)
    };

    bahamut::map::ZoneEntranceRegistryBuildResult buildResult =
        bahamut::map::BuildZoneEntranceRegistry(entrances);
    BAHAMUT_REQUIRE(buildResult.Succeeded(), "zone entrance registry should build");
    BAHAMUT_REQUIRE(buildResult.registry.has_value(), "zone entrance registry should return registry");

    std::vector<std::int32_t> defaults =
        bahamut::map::MakeZoneEntranceDefaultsFromRegistry(*buildResult.registry);

    BAHAMUT_REQUIRE(defaults.size() > 155, "zone entrance defaults should cover zone 155");
    BAHAMUT_REQUIRE(defaults[155] == 2, "zone entrance defaults should prefer the lowest public entrance over a lower-id private entrance");
}

TEST_CASE("Zone entrance defaults fall back to the lowest entrance when all are private", "[map][zone-entrance-defaults]")
{
    std::vector<bahamut::map::ZoneEntrance> entrances = {
        MakeEntrance(5, 200, std::string("Inn")),
        MakeEntrance(4, 200, std::string("Barracks"))
    };

    bahamut::map::ZoneEntranceRegistryBuildResult buildResult =
        bahamut::map::BuildZoneEntranceRegistry(entrances);
    BAHAMUT_REQUIRE(buildResult.Succeeded(), "zone entrance registry should build");
    BAHAMUT_REQUIRE(buildResult.registry.has_value(), "zone entrance registry should return registry");

    std::vector<std::int32_t> defaults =
        bahamut::map::MakeZoneEntranceDefaultsFromRegistry(*buildResult.registry);

    BAHAMUT_REQUIRE(defaults.size() > 200, "zone entrance defaults should cover zone 200");
    BAHAMUT_REQUIRE(defaults[200] == 4, "zone entrance defaults should fall back to the lowest entrance when every entrance is private");
}

} // namespace
