#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "zone/zone_entrance.h"

namespace
{

bahamut::map::ZoneEntrance MakeEntrance(
    std::uint32_t id,
    std::uint32_t zoneId,
    double        x)
{
    bahamut::map::ZoneEntrance entrance;
    entrance.id        = id;
    entrance.zoneId    = zoneId;
    entrance.spawnType = 15;
    entrance.position  = { x, 2.000, 3.000, 4.000 };
    return entrance;
}

TEST_CASE("Zone entrance registry builds an id lookup", "[map][zone-entrance]")
{
    std::vector<bahamut::map::ZoneEntrance> entrances = {
        MakeEntrance(1, 155, 58.92),
        MakeEntrance(2, 133, -444.266)
    };

    bahamut::map::ZoneEntranceRegistryBuildResult result =
        bahamut::map::BuildZoneEntranceRegistry(entrances);
    BAHAMUT_REQUIRE(result.Succeeded(), "zone entrance registry should build from unique ids");
    BAHAMUT_REQUIRE(result.registry.has_value(), "zone entrance registry should return registry");

    const bahamut::map::ZoneEntranceRegistry& registry = *result.registry;
    const bahamut::map::ZoneEntrance*         entrance = registry.GetEntrance(2);

    BAHAMUT_REQUIRE(registry.EntranceCount() == 2, "zone entrance registry should keep entrance count");
    BAHAMUT_REQUIRE(registry.Entrances().size() == 2, "zone entrance registry should expose ordered entrances");
    BAHAMUT_REQUIRE(registry.Entrances()[0].id == 1, "zone entrance registry should preserve insertion order");
    BAHAMUT_REQUIRE(entrance != nullptr, "zone entrance registry should find existing entrance");
    BAHAMUT_REQUIRE((entrance != nullptr && entrance->zoneId == 133), "zone entrance registry should preserve zone id");
    BAHAMUT_REQUIRE((entrance != nullptr && entrance->position.x == -444.266), "zone entrance registry should preserve position");
    BAHAMUT_REQUIRE(registry.GetEntrance(999) == nullptr, "zone entrance registry should return null for missing entrance");
}

TEST_CASE("Zone entrance registry rejects duplicate ids", "[map][zone-entrance]")
{
    std::vector<bahamut::map::ZoneEntrance> entrances = {
        MakeEntrance(1, 155, 58.92),
        MakeEntrance(1, 133, -444.266)
    };

    bahamut::map::ZoneEntranceRegistryBuildResult result =
        bahamut::map::BuildZoneEntranceRegistry(entrances);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone entrance registry should reject duplicate ids");
    BAHAMUT_REQUIRE(!result.registry.has_value(), "duplicate zone entrance registry should not return registry");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZoneEntranceRegistryError::DuplicateEntranceId, "duplicate zone entrance registry should report duplicate entrance id");
    BAHAMUT_REQUIRE(result.entranceId == 1, "duplicate zone entrance registry should report duplicate id");
}

TEST_CASE("Zone entrance registry accepts an empty list", "[map][zone-entrance]")
{
    std::vector<bahamut::map::ZoneEntrance> entrances;

    bahamut::map::ZoneEntranceRegistryBuildResult result =
        bahamut::map::BuildZoneEntranceRegistry(entrances);

    BAHAMUT_REQUIRE(result.Succeeded(), "zone entrance registry should allow empty list");
    BAHAMUT_REQUIRE(result.registry.has_value(), "empty zone entrance registry should return registry");
    BAHAMUT_REQUIRE(result.registry->EntranceCount() == 0, "empty zone entrance registry should have no entrances");
}

} // namespace
