#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/require.h"
#include "zone/zone_private_area.h"

namespace
{

bahamut::map::ZonePrivateArea MakePrivateArea(
    std::uint32_t id,
    std::uint32_t parentZoneId,
    std::string   privateAreaName,
    std::uint32_t privateAreaType)
{
    bahamut::map::ZonePrivateArea privateArea;
    privateArea.id              = id;
    privateArea.parentZoneId    = parentZoneId;
    privateArea.classPath       = "/Area/PrivateArea/PrivateAreaMasterPast";
    privateArea.privateAreaName = std::move(privateAreaName);
    privateArea.privateAreaType = privateAreaType;
    privateArea.dayMusic        = 66;
    return privateArea;
}

TEST_CASE("Zone private area registry builds lookups by key and by id", "[map][zone-private-area]")
{
    std::vector<bahamut::map::ZonePrivateArea> privateAreas = {
        MakePrivateArea(1, 184, "PrivateAreaMasterPast", 1),
        MakePrivateArea(8, 175, "PrivateAreaMasterPast", 3),
        MakePrivateArea(10, 180, "PrivateAreaMasterMarket", 102)
    };

    bahamut::map::ZonePrivateAreaRegistryBuildResult result =
        bahamut::map::BuildZonePrivateAreaRegistry(privateAreas);
    BAHAMUT_REQUIRE(result.Succeeded(), "zone private area registry should build");
    BAHAMUT_REQUIRE(result.registry.has_value(), "zone private area registry should return registry");

    const bahamut::map::ZonePrivateAreaRegistry& registry = *result.registry;
    const bahamut::map::ZonePrivateArea*         privateArea =
        registry.GetPrivateArea(175, "PrivateAreaMasterPast", 3);
    const bahamut::map::ZonePrivateArea* byId = registry.GetPrivateArea(10);

    BAHAMUT_REQUIRE(registry.GetPrivateArea(1) != nullptr, "zone private area registry should keep the first private area");
    BAHAMUT_REQUIRE(privateArea != nullptr, "zone private area registry should find existing private area by key");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->id == 8), "zone private area registry should preserve private area id");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->parentZoneId == 175), "zone private area registry should preserve parent zone");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->classPath == "/Area/PrivateArea/PrivateAreaMasterPast"), "zone private area registry should preserve class path");
    BAHAMUT_REQUIRE((privateArea != nullptr && privateArea->dayMusic == 66), "zone private area registry should preserve day music");
    BAHAMUT_REQUIRE((byId != nullptr && byId->privateAreaName == "PrivateAreaMasterMarket"), "zone private area registry should find existing private area by id");
    BAHAMUT_REQUIRE(registry.GetPrivateArea(175, "PrivateAreaMasterPast", 4) == nullptr, "zone private area registry should return null for missing type");
    BAHAMUT_REQUIRE(registry.GetPrivateArea(999) == nullptr, "zone private area registry should return null for missing id");
}

TEST_CASE("Zone private area registry rejects duplicate ids", "[map][zone-private-area]")
{
    std::vector<bahamut::map::ZonePrivateArea> privateAreas = {
        MakePrivateArea(1, 184, "PrivateAreaMasterPast", 1),
        MakePrivateArea(1, 175, "PrivateAreaMasterPast", 3)
    };

    bahamut::map::ZonePrivateAreaRegistryBuildResult result =
        bahamut::map::BuildZonePrivateAreaRegistry(privateAreas);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone private area registry should reject duplicate ids");
    BAHAMUT_REQUIRE(!result.registry.has_value(), "duplicate private area id should not return registry");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZonePrivateAreaRegistryError::DuplicatePrivateAreaId, "duplicate private area id should report duplicate id");
    BAHAMUT_REQUIRE(result.privateAreaId == 1, "duplicate private area id should report private area id");
}

TEST_CASE("Zone private area registry rejects duplicate lookup keys", "[map][zone-private-area]")
{
    std::vector<bahamut::map::ZonePrivateArea> privateAreas = {
        MakePrivateArea(1, 184, "PrivateAreaMasterPast", 1),
        MakePrivateArea(2, 184, "PrivateAreaMasterPast", 1)
    };

    bahamut::map::ZonePrivateAreaRegistryBuildResult result =
        bahamut::map::BuildZonePrivateAreaRegistry(privateAreas);

    BAHAMUT_REQUIRE(!result.Succeeded(), "zone private area registry should reject duplicate lookup keys");
    BAHAMUT_REQUIRE(!result.registry.has_value(), "duplicate private area key should not return registry");
    BAHAMUT_REQUIRE(result.error == bahamut::map::ZonePrivateAreaRegistryError::DuplicatePrivateAreaKey, "duplicate private area key should report duplicate key");
    BAHAMUT_REQUIRE(result.parentZoneId == 184, "duplicate private area key should preserve parent zone");
    BAHAMUT_REQUIRE(result.privateAreaName == "PrivateAreaMasterPast", "duplicate private area key should preserve name");
    BAHAMUT_REQUIRE(result.privateAreaType == 1, "duplicate private area key should preserve type");
}

TEST_CASE("Zone private area registry accepts an empty list", "[map][zone-private-area]")
{
    std::vector<bahamut::map::ZonePrivateArea> privateAreas;

    bahamut::map::ZonePrivateAreaRegistryBuildResult result =
        bahamut::map::BuildZonePrivateAreaRegistry(privateAreas);

    BAHAMUT_REQUIRE(result.Succeeded(), "empty zone private area registry should build");
    BAHAMUT_REQUIRE(result.registry.has_value(), "empty zone private area registry should return registry");
    BAHAMUT_REQUIRE(result.registry->GetPrivateArea(1) == nullptr, "empty zone private area registry should have no private areas");
}

} // namespace
