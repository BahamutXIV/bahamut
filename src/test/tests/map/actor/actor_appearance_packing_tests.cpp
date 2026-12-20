#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "actor/appearance_packing.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace
{

bahamut::map::ActorAppearanceColumns YdaColumns()
{
    bahamut::map::ActorAppearanceColumns columns;
    columns.base      = 2;
    columns.size      = 2;
    columns.hairStyle = 1;
    columns.faceType  = 32;
    columns.hairColor = 25;
    columns.skinColor = 2;
    columns.eyeColor  = 10;
    columns.mainHand  = 58723339;
    columns.offHand   = 59771915;
    columns.head      = 10529;
    columns.body      = 10532;
    columns.legs      = 1664;
    columns.hands     = 10528;
    columns.feet      = 3234;
    return columns;
}

TEST_CASE("Yda appearance packs to the validated array", "[map][actor-appearance-packing]")
{
    const bahamut::map::CharacterAppearance appearance =
        bahamut::map::MakeActorAppearance(YdaColumns());

    BAHAMUT_REQUIRE(appearance.baseId == 2, "Yda baseId is the model base");
    BAHAMUT_REQUIRE(appearance.modelId == 2, "Yda modelId is the model base");

    const std::array<std::uint32_t, bahamut::map::kCharacterAppearanceIdCount> expected = {
        2, 10511362, 8192, 1024, 0, 58723339, 59771915, 0, 0, 0, 0, 0, 10529, 10532, 1664, 10528, 3234, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    };

    BAHAMUT_REQUIRE(appearance.appearanceIds == expected, "Yda appearance slots match the validated packed array");
}

TEST_CASE("Color and face packing produce the expected packed values", "[map][actor-appearance-packing]")
{
    BAHAMUT_REQUIRE(bahamut::map::PackColorInfo(2, 25, 10) == 10511362, "PackColorInfo(2,25,10)");
    BAHAMUT_REQUIRE(bahamut::map::PackFaceInfo(0, 0, 32, 0, 0, 0, 0, 0, 0, 0) == 8192, "PackFaceInfo faceType 32");
    BAHAMUT_REQUIRE(bahamut::map::PackHighlightHair(0, 0, 1) == 1024, "PackHighlightHair style 1");
}

TEST_CASE("Mask bits at 32 bits or wider returns the value unmasked", "[map][actor-appearance-packing]")
{
    volatile std::uint8_t fullWidth = 32;
    volatile std::uint8_t wider     = 40;
    volatile std::uint8_t narrow    = 3;
    BAHAMUT_REQUIRE(bahamut::map::MaskBits(0xDEADBEEFu, fullWidth) == 0xDEADBEEFu, "MaskBits at 32 bits returns the value unmasked");
    BAHAMUT_REQUIRE(bahamut::map::MaskBits(0xDEADBEEFu, wider) == 0xDEADBEEFu, "MaskBits past 32 bits returns the value unmasked");
    BAHAMUT_REQUIRE(bahamut::map::MaskBits(0xFFu, narrow) == 0x7u, "MaskBits still masks a normal field width");
}

TEST_CASE("Over-range appearance components do not bleed into neighbouring fields", "[map][actor-appearance-packing]")
{
    BAHAMUT_REQUIRE(bahamut::map::PackColorInfo(0x400, 0, 0) == 0, "skinColor past its 10-bit field masks to 0, not bit 10 of hairColor");
    BAHAMUT_REQUIRE(bahamut::map::PackColorInfo(0, 0x400, 0) == 0, "hairColor past its 10-bit field masks to 0, not bit 20 of eyeColor");
    BAHAMUT_REQUIRE(bahamut::map::PackColorInfo(0x3FF, 0x3FF, 0x3FF) == 0x3FFFFFFF, "each 10-bit color component fills exactly its field");
    BAHAMUT_REQUIRE(bahamut::map::PackHighlightHair(0x20, 0, 0) == 0, "highlight past its 5-bit field masks to 0, not bit 5 of variation");
    BAHAMUT_REQUIRE(bahamut::map::PackHighlightHair(0, 0x20, 0) == 0, "variation past its 5-bit field masks to 0, not bit 10 of style");
}

} // namespace
