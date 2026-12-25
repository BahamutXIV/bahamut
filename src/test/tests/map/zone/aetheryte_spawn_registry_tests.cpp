#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "harness/require.h"
#include "map_settings.h"
#include "zone/aetheryte_spawn.h"

namespace
{

bahamut::map::AetheryteSpawn MakeSpawn(
    std::uint32_t aetheryteId,
    std::uint32_t zoneId,
    double        x,
    double        y,
    double        z)
{
    bahamut::map::AetheryteSpawn spawn;
    spawn.aetheryteId       = aetheryteId;
    spawn.zoneId            = zoneId;
    spawn.position.x        = x;
    spawn.position.y        = y;
    spawn.position.z        = z;
    spawn.position.rotation = 0.000;
    return spawn;
}

TEST_CASE("Aetheryte spawn registry builds from valid spawns", "[map][aetheryte-spawn-registry]")
{
    std::vector<bahamut::map::AetheryteSpawn> spawns = {
        MakeSpawn(1280001U, 230U, -407.0, 42.5, 337.0),
        MakeSpawn(1280002U, 128U, 29.97, 45.83, -35.47),
    };

    bahamut::map::AetheryteSpawnRegistryBuildResult result =
        bahamut::map::BuildAetheryteSpawnRegistry(spawns);

    BAHAMUT_REQUIRE(result.Succeeded(), "registry should build from valid spawns");
    BAHAMUT_REQUIRE(result.registry.has_value(), "build result should carry the registry");
    BAHAMUT_REQUIRE(result.registry->Size() == 2U, "registry should report 2 spawns");
}

TEST_CASE("Aetheryte spawn registry lookup returns the inserted spawn", "[map][aetheryte-spawn-registry]")
{
    std::vector<bahamut::map::AetheryteSpawn> spawns = {
        MakeSpawn(1280001U, 230U, -407.0, 42.5, 337.0),
        MakeSpawn(1280031U, 175U, -235.0, 185.0, -3.9),
    };

    bahamut::map::AetheryteSpawnRegistryBuildResult result =
        bahamut::map::BuildAetheryteSpawnRegistry(spawns);
    BAHAMUT_REQUIRE((result.Succeeded() && result.registry.has_value()), "build failed when it should have succeeded");

    const bahamut::map::AetheryteSpawn* spawn = result.registry->Lookup(1280031U);
    BAHAMUT_REQUIRE(spawn != nullptr, "Lookup(1280031) should return a spawn");
    BAHAMUT_REQUIRE((spawn != nullptr && spawn->aetheryteId == 1280031U), "Lookup should preserve aetheryte id");
    BAHAMUT_REQUIRE((spawn != nullptr && spawn->zoneId == 175U), "Lookup should preserve zone id");
    BAHAMUT_REQUIRE((spawn != nullptr && spawn->position.x == -235.0), "Lookup should preserve position x");
    BAHAMUT_REQUIRE((spawn != nullptr && spawn->position.y == 185.0), "Lookup should preserve position y");
    BAHAMUT_REQUIRE((spawn != nullptr && spawn->position.z == -3.9), "Lookup should preserve position z");
}

TEST_CASE("Aetheryte spawn registry lookup of an unknown id returns null", "[map][aetheryte-spawn-registry]")
{
    bahamut::map::AetheryteSpawnRegistry registry;
    BAHAMUT_REQUIRE(registry.Lookup(9999999U) == nullptr, "Lookup of unknown aetheryte id should return nullptr");
}

TEST_CASE("Aetheryte spawn registry rejects a duplicate aetheryte id", "[map][aetheryte-spawn-registry]")
{
    std::vector<bahamut::map::AetheryteSpawn> spawns = {
        MakeSpawn(1280001U, 230U, -407.0, 42.5, 337.0),
        MakeSpawn(1280001U, 128U, 29.97, 45.83, -35.47),
    };

    bahamut::map::AetheryteSpawnRegistryBuildResult result =
        bahamut::map::BuildAetheryteSpawnRegistry(spawns);

    BAHAMUT_REQUIRE(!result.Succeeded(), "build should reject duplicate aetheryte id");
    BAHAMUT_REQUIRE(result.error == bahamut::map::AetheryteSpawnRegistryError::DuplicateAetheryteId, "error should be DuplicateAetheryteId");
    BAHAMUT_REQUIRE(result.aetheryteId == 1280001U, "error should report the duplicated aetheryte id");
}

TEST_CASE("Anima recovers only for complete offline intervals", "[map][aetheryte-spawn-registry]")
{
    constexpr std::uint32_t start          = 100000U;
    const auto              noTimestamp    = bahamut::map::RecoverCharacterAnima(40U, 0U, start);
    const auto              beforeInterval = bahamut::map::RecoverCharacterAnima(
        40U,
        start,
        start + bahamut::map::kCharacterAnimaRecoveryInterval - 1U);
    const auto exactInterval = bahamut::map::RecoverCharacterAnima(
        40U,
        start,
        start + bahamut::map::kCharacterAnimaRecoveryInterval);
    const auto multipleWithRemainder = bahamut::map::RecoverCharacterAnima(
        40U,
        start,
        start + (3U * bahamut::map::kCharacterAnimaRecoveryInterval) + 137U);

    BAHAMUT_REQUIRE((noTimestamp.anima == 40U && noTimestamp.recoveryTime == 0U), "zero recovery timestamp should not grant anima");
    BAHAMUT_REQUIRE((beforeInterval.anima == 40U && beforeInterval.recoveryTime == start), "less than four offline hours should not grant anima");
    BAHAMUT_REQUIRE((exactInterval.anima == 41U && exactInterval.recoveryTime == start + bahamut::map::kCharacterAnimaRecoveryInterval), "exactly four offline hours should grant one anima");
    BAHAMUT_REQUIRE((multipleWithRemainder.anima == 43U && multipleWithRemainder.recoveryTime == start + (3U * bahamut::map::kCharacterAnimaRecoveryInterval)), "multiple intervals should grant each point and preserve the remainder");
}

TEST_CASE("Anima recovery caps at one hundred", "[map][aetheryte-spawn-registry]")
{
    constexpr std::uint32_t start    = 100000U;
    const auto              recovery = bahamut::map::RecoverCharacterAnima(
        99U,
        start,
        start + (5U * bahamut::map::kCharacterAnimaRecoveryInterval));

    BAHAMUT_REQUIRE(recovery.anima == bahamut::map::kCharacterAnimaCap, "offline recovery should cap anima at one hundred");
    BAHAMUT_REQUIRE(recovery.recoveryTime == start + (5U * bahamut::map::kCharacterAnimaRecoveryInterval), "capped recovery should still carry the completed interval boundary");
}

TEST_CASE("Aetheryte travel costs match the anima contract", "[map][aetheryte-spawn-registry]")
{
    bahamut::map::CharacterCore character;
    character.currentZoneId = 230U;

    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280007U, 1280002U) == 1U, "parent-to-child gate travel should cost one anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280002U, 1280007U) == 1U, "child-to-parent gate travel should cost one anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280002U) == 4U, "same-region teleport should cost four anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280032U) == 6U, "cross-region teleport should cost six anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280001U) == 2U, "same-region city plaza should cost two anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280031U) == 3U, "cross-region city plaza should cost three anima");
    for (const std::uint32_t destination : { 1280035U, 1280094U, 1280095U, 1280121U, 1280122U })
    {
        BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, destination) == 0U, "cross-region teleport to a free camp should cost nothing");
    }
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280092U) == 6U, "a camp outside the free set should keep its price");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280103U, 1280094U) == 1U, "parent-to-child gate travel from a free camp should cost one anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280094U, 1280103U) == 1U, "child-to-parent gate travel into a free camp should cost one anima");

    character.currentZoneId = 143U;
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280094U) == 0U, "same-region teleport to a free camp should cost nothing");
}

TEST_CASE("Favored camps cost half the anima", "[map][aetheryte-spawn-registry]")
{
    bahamut::map::CharacterCore character;
    character.currentZoneId = 230U;
    character.vars          = {
        { "favoredAetheryte1", 1280002, 0U },
        { "favoredAetheryte2", 1280032, 0U },
        { "favoredAetheryte3", 1280121, 0U },
        { "unrelated", 1280003, 0U },
    };

    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280002U) == 2U, "a favored same-region camp should cost two anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280032U) == 3U, "a favored cross-region camp should cost three anima");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280121U) == 0U, "a favored free camp should stay free");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280003U) == 4U, "another variable should not favor a camp");
    BAHAMUT_REQUIRE(bahamut::map::GetAetheryteTravelCost(character, 1280002U, 1280007U) == 1U, "gate travel into a favored camp should still cost one anima");
}

TEST_CASE("Calamity mode frees five more camps", "[map][aetheryte-spawn-registry]")
{
    const bahamut::map::MapSettings prior    = bahamut::map::ActiveMapSettings();
    bahamut::map::MapSettings       settings = prior;
    bahamut::map::CharacterCore     character;
    character.currentZoneId = 230U;
    character.vars          = { { "favoredAetheryte1", 1280032, 0U } };

    settings.calamityMode = true;
    bahamut::map::SetActiveMapSettings(settings);
    for (const std::uint32_t destination : { 1280032U, 1280034U, 1280064U, 1280065U, 1280092U, 1280035U, 1280094U, 1280095U, 1280121U, 1280122U })
    {
        CHECK(bahamut::map::GetAetheryteTravelCost(character, destination) == 0U);
    }
    CHECK(bahamut::map::GetAetheryteTravelCost(character, 1280002U) == 4U);
    CHECK(bahamut::map::GetAetheryteTravelCost(character, 1280031U) == 3U);
    CHECK(bahamut::map::GetAetheryteTravelCost(character, 1280002U, 1280007U) == 1U);

    settings.calamityMode = false;
    bahamut::map::SetActiveMapSettings(settings);
    CHECK(bahamut::map::GetAetheryteTravelCost(character, 1280032U) == 3U);
    for (const std::uint32_t destination : { 1280034U, 1280064U, 1280065U, 1280092U })
    {
        CHECK(bahamut::map::GetAetheryteTravelCost(character, destination) == 6U);
    }
    CHECK(bahamut::map::GetAetheryteTravelCost(character, 1280094U) == 0U);
    bahamut::map::SetActiveMapSettings(prior);
}

} // namespace
