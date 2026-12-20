#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/require.h"
#include "zone/zone_registry.h"

namespace
{

bahamut::map::ZoneDefinition MakeZone(std::uint32_t id, std::string zoneName)
{
    bahamut::map::ZoneDefinition zone;
    zone.id             = id;
    zone.zoneName       = std::move(zoneName);
    zone.regionId       = 101;
    zone.classPath      = "/Area/Zone/ZoneMasterSeaS0";
    zone.dayMusic       = 60;
    zone.nightMusic     = 61;
    zone.battleMusic    = 21;
    zone.canRideChocobo = true;
    return zone;
}

TEST_CASE("Zone registry builds a lookup by zone id", "[map][zone-registry]")
{
    std::vector<bahamut::map::ZoneDefinition> zones = {
        MakeZone(128, "sea0Field01"),
        MakeZone(193, "ocn0Battle02")
    };

    bahamut::map::ZoneRegistryBuildResult result = bahamut::map::BuildZoneRegistry(zones);
    BAHAMUT_REQUIRE(result.Succeeded(), "zone registry should build from unique zones");
    BAHAMUT_REQUIRE(result.registry.has_value(), "zone registry should return registry");

    const bahamut::map::ZoneRegistry&   registry = *result.registry;
    const bahamut::map::ZoneDefinition* zone     = registry.GetZone(193);

    BAHAMUT_REQUIRE(registry.ZoneCount() == 2, "zone registry should keep zone count");
    BAHAMUT_REQUIRE(registry.Zones().size() == 2, "zone registry should expose ordered zones");
    BAHAMUT_REQUIRE(registry.Zones()[0].id == 128, "zone registry should preserve insertion order");
    BAHAMUT_REQUIRE(zone != nullptr, "zone registry should find existing zone");
    BAHAMUT_REQUIRE(zone->zoneName == "ocn0Battle02", "zone registry should preserve zone definition data");
    BAHAMUT_REQUIRE(registry.GetZone(999) == nullptr, "zone registry should return null for missing zone");
}

TEST_CASE("Zone registry rejects a duplicate zone id", "[map][zone-registry]")
{
    std::vector<bahamut::map::ZoneDefinition> zones = {
        MakeZone(193, "ocn0Battle02"),
        MakeZone(193, "ocn0Battle02Duplicate")
    };

    bahamut::map::ZoneRegistryBuildResult result = bahamut::map::BuildZoneRegistry(zones);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone registry should reject duplicate zone ids");
    BAHAMUT_REQUIRE(!result.registry.has_value(), "duplicate zone registry should not return registry");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneRegistryError::DuplicateZoneId, "duplicate zone registry should report duplicate zone id");
    BAHAMUT_REQUIRE(result.zoneId == 193, "duplicate zone registry should report duplicate id");
}

TEST_CASE("Zone registry accepts an empty list", "[map][zone-registry]")
{
    std::vector<bahamut::map::ZoneDefinition> zones;

    bahamut::map::ZoneRegistryBuildResult result = bahamut::map::BuildZoneRegistry(zones);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone registry should allow empty list");
    BAHAMUT_REQUIRE(result.registry.has_value(), "empty zone registry should return registry");
    BAHAMUT_REQUIRE(result.registry->ZoneCount() == 0, "empty zone registry should have no zones");
}

} // namespace
