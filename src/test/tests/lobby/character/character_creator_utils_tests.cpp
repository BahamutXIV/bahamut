#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include "character/character_creator_utils.h"
#include "harness/require.h"
#include "harness/test_application.h"

namespace
{

struct ExpectedStarterTown
{
    std::uint8_t     initialTown = 0;
    std::uint32_t    zoneId      = 0;
    std::string_view zoneName;
    std::uint16_t    regionId = 0;
    std::string_view classPath;
    std::uint16_t    dayMusic = 0;
    double           x        = 0.000;
    double           y        = 0.000;
    double           z        = 0.000;
    double           rotation = 0.000;
};

constexpr std::array<ExpectedStarterTown, 3> kStarterTowns = {
    ExpectedStarterTown{
        1,
        193,
        "ocn0Battle02",
        111,
        "/Area/Zone/ZoneMasterBattleOcnO0",
        7,
        0.016,
        10.350,
        -36.910,
        0.025 },
    ExpectedStarterTown{
        2,
        166,
        "fst0Battle03",
        106,
        "/Area/Zone/ZoneMasterBattleFstF0",
        0,
        369.543,
        4.210,
        -706.107,
        -1.267 },
    ExpectedStarterTown{
        3,
        184,
        "wil0Battle01",
        107,
        "/Area/Zone/ZoneMasterBattleWilW0",
        0,
        5.364,
        196.000,
        133.656,
        -2.849 }
};

bool AlmostEqual(double left, double right)
{
    return std::abs(left - right) <= 0.0001;
}

bahamut::protocol::lobby::CharaInfo MakeCharaInfo(
    std::uint32_t currentClass,
    std::uint32_t initialTown)
{
    bahamut::protocol::lobby::CharaInfo charaInfo;
    charaInfo.currentClass     = currentClass;
    charaInfo.initialTown      = initialTown;
    charaInfo.tribe            = 5;
    charaInfo.guardian         = 1;
    charaInfo.birthMonth       = 1;
    charaInfo.birthDay         = 1;
    charaInfo.appearance.size  = 2;
    charaInfo.appearance.voice = 1;
    return charaInfo;
}

void TestStarterTownsMatchProductionZones()
{
    const bahamut::map::ZoneRegistry& registry = bahamut::test::ProductionZoneRegistry();

    for (const ExpectedStarterTown& expected : kStarterTowns)
    {
        const bahamut::map::ZoneDefinition*                      zone = registry.GetZone(expected.zoneId);
        const std::optional<bahamut::protocol::lobby::CharaInfo> created =
            bahamut::lobby::ApplyInitialCharacterCreateState(
                MakeCharaInfo(2, expected.initialTown));

        BAHAMUT_REQUIRE(zone != nullptr, "starter zone should exist in production data");
        BAHAMUT_REQUIRE((zone != nullptr && zone->zoneName == expected.zoneName), "starter zone should keep its production name");
        BAHAMUT_REQUIRE((zone != nullptr && zone->regionId == expected.regionId), "starter zone should keep its production region");
        BAHAMUT_REQUIRE((zone != nullptr && zone->classPath == expected.classPath), "starter zone should keep its production class path");
        BAHAMUT_REQUIRE((zone != nullptr && zone->dayMusic == expected.dayMusic), "starter zone should keep its production day music");
        BAHAMUT_REQUIRE(created.has_value(), "starter town should produce character state");
        BAHAMUT_REQUIRE((created.has_value() && created->zoneId == expected.zoneId), "starter town should map to its production zone");
        BAHAMUT_REQUIRE((created.has_value() && AlmostEqual(created->x, expected.x)), "starter town should map its x position");
        BAHAMUT_REQUIRE((created.has_value() && AlmostEqual(created->y, expected.y)), "starter town should map its y position");
        BAHAMUT_REQUIRE((created.has_value() && AlmostEqual(created->z, expected.z)), "starter town should map its z position");
        BAHAMUT_REQUIRE((created.has_value() && AlmostEqual(created->rot, expected.rotation)), "starter town should map its rotation");
    }
}

void TestCharacterCreateStateCoversEverySupportedClassAndTown()
{
    constexpr std::array<std::uint32_t, 18> kSupportedClasses = {
        2, 3, 4, 7, 8, 22, 23, 29, 30, 31, 32, 33, 34, 35, 36, 39, 40, 41
    };

    for (const ExpectedStarterTown& expected : kStarterTowns)
    {
        for (std::uint32_t classId : kSupportedClasses)
        {
            const std::optional<bahamut::protocol::lobby::CharaInfo> actual =
                bahamut::lobby::ApplyInitialCharacterCreateState(
                    MakeCharaInfo(classId, expected.initialTown));

            BAHAMUT_REQUIRE(actual.has_value(), "character create state should support every class and town");
            BAHAMUT_REQUIRE((actual.has_value() && actual->currentClass == classId), "character create state should preserve class id");
            BAHAMUT_REQUIRE((actual.has_value() && actual->zoneId == expected.zoneId), "character create state should map town to zone");
            BAHAMUT_REQUIRE((actual.has_value() && AlmostEqual(actual->x, expected.x)), "character create state should map town x position");
            BAHAMUT_REQUIRE((actual.has_value() && AlmostEqual(actual->y, expected.y)), "character create state should map town y position");
            BAHAMUT_REQUIRE((actual.has_value() && AlmostEqual(actual->z, expected.z)), "character create state should map town z position");
            BAHAMUT_REQUIRE((actual.has_value() && AlmostEqual(actual->rot, expected.rotation)), "character create state should map town rotation");
            BAHAMUT_REQUIRE((actual.has_value() && actual->weapon1 != 0), "character create state should seed a class main hand");
            BAHAMUT_REQUIRE((actual.has_value() && actual->body != 0), "character create state should seed body or tribe undershirt");
            BAHAMUT_REQUIRE((actual.has_value() && actual->appearance.mainHand == actual->weapon1), "character create appearance should mirror main hand");
            BAHAMUT_REQUIRE((actual.has_value() && actual->appearance.offHand == actual->weapon2), "character create appearance should mirror off hand");
            BAHAMUT_REQUIRE((actual.has_value() && actual->appearance.body == actual->body), "character create appearance should mirror body");
            BAHAMUT_REQUIRE((actual.has_value() && actual->appearance.waist == actual->belt), "character create appearance should mirror belt");
        }
    }

    BAHAMUT_REQUIRE(!bahamut::lobby::ApplyInitialCharacterCreateState(MakeCharaInfo(999, 2)).has_value(), "character create state should reject unsupported classes");
    BAHAMUT_REQUIRE(!bahamut::lobby::ApplyInitialCharacterCreateState(MakeCharaInfo(2, 99)).has_value(), "character create state should reject unsupported towns");
}

void TestCreationEquipmentMatchesClientData()
{
    const std::optional<bahamut::protocol::lobby::CharaInfo> pug =
        bahamut::lobby::ApplyInitialCharacterCreateState(MakeCharaInfo(2, 1));
    BAHAMUT_REQUIRE((pug.has_value() && pug->weapon2 == 61867008), "pugilist creation offhand should be the distinct fist 61867008");

    constexpr std::array<std::uint32_t, 5> kUndershirtClasses = { 4, 29, 30, 39, 41 };
    for (std::uint32_t classId : kUndershirtClasses)
    {
        const std::optional<bahamut::protocol::lobby::CharaInfo> chara =
            bahamut::lobby::ApplyInitialCharacterCreateState(MakeCharaInfo(classId, 1));
        BAHAMUT_REQUIRE((chara.has_value() && chara->body == 1024), "undershirt class should resolve body to the tribe-5 undershirt 1024");
    }
}

} // namespace

TEST_CASE("Character creator utils cover starter towns and create state and creation equipment", "[core][lobby][character-creator-utils]")
{
    TestStarterTownsMatchProductionZones();
    TestCharacterCreateStateCoversEverySupportedClassAndTown();
    TestCreationEquipmentMatchesClientData();
}
