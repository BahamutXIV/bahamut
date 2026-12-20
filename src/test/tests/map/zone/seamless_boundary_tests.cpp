#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "zone/seamless_boundary.h"

namespace
{

bahamut::map::SeamlessBoundary MakeBoundary()
{
    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 7;
    boundary.regionId = 101;
    boundary.zoneId1  = 133;
    boundary.zoneId2  = 230;
    boundary.zone1Box = { -20.000, 10.000, -10.000, 20.000 };
    boundary.zone2Box = { 30.000, 40.000, 20.000, 30.000 };
    boundary.mergeBox = { 0.000, 0.000, 10.000, 10.000 };
    return boundary;
}

bahamut::map::SeamlessBoundary MakeZephyrGateBoundary()
{
    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 5;
    boundary.regionId = 101;
    boundary.zoneId1  = 133;
    boundary.zoneId2  = 128;
    boundary.zone1Box = { -85.000, 165.000, -79.000, 185.000 };
    boundary.zone2Box = { -51.000, 149.000, -47.000, 167.000 };
    boundary.mergeBox = { -71.000, 160.000, -69.000, 174.000 };
    return boundary;
}

TEST_CASE("Zephyr Gate round trip fires both seamless flips", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeZephyrGateBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "Zephyr Gate registry should build");

    bahamut::map::SeamlessBoundaryAction outbound =
        build.registry->Evaluate(101, 133, -49.8, 157.8, 0.0, true, -51.2, 158.5);
    bahamut::map::SeamlessBoundaryAction inbound =
        build.registry->Evaluate(101, 128, -82.0, 178.0, 0.0, true, -76.0, 176.0);

    BAHAMUT_REQUIRE(outbound.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "the outbound Zephyr Gate crossing should flip");
    BAHAMUT_REQUIRE(outbound.zoneId == 128, "the outbound crossing should select the far zone");
    BAHAMUT_REQUIRE(inbound.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "the return Zephyr Gate crossing should flip too");
    BAHAMUT_REQUIRE(inbound.zoneId == 133, "the return crossing should select the origin zone");
    BAHAMUT_REQUIRE(inbound.boundaryId == 5, "the return crossing should report the same boundary row");
}

bool HoldsSeamPosition(const bahamut::map::SeamlessBoundaryRegistryBuildResult& build, std::uint32_t zoneId, double x, double z)
{
    for (int sample = 0; sample < 4; ++sample)
    {
        if (build.registry->Evaluate(101, zoneId, x, z, 0.0, true, x, z).kind != bahamut::map::SeamlessBoundaryActionKind::None)
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Standing still at the Zephyr Gate seam does not ping-pong", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeZephyrGateBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "Zephyr Gate ping-pong registry should build");

    const bool settled = HoldsSeamPosition(build, 128, -49.0, 158.2) && HoldsSeamPosition(build, 133, -82.0, 178.0) && HoldsSeamPosition(build, 128, -70.0, 167.0) && HoldsSeamPosition(build, 133, -70.0, 167.0);

    bahamut::map::SeamlessBoundaryAction returnFlip =
        build.registry->Evaluate(101, 128, -82.0, 178.0, 0.0, true, -76.0, 176.0);

    BAHAMUT_REQUIRE(settled, "standing on the Zephyr Gate seam should never re-fire a flip");
    BAHAMUT_REQUIRE((returnFlip.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && returnFlip.zoneId == 133), "a session still in 128 inside the return box should flip once");
}

TEST_CASE("Seamless bounds accept reversed ranges and keep strict edges", "[map][seamless-boundary]")
{
    BAHAMUT_REQUIRE(bahamut::map::IsPointInSeamlessBounds(5.0, 5.0, { 10.000, 10.000, 0.000, 0.000 }), "seamless bounds should accept reversed ranges");
    BAHAMUT_REQUIRE(!bahamut::map::IsPointInSeamlessBounds(10.0, 5.0, { 10.000, 10.000, 0.000, 0.000 }), "seamless bounds should keep strict edge behavior");
    BAHAMUT_REQUIRE(!bahamut::map::IsPointInSeamlessBounds(5.0, 11.0, { 10.000, 10.000, 0.000, 0.000 }), "seamless bounds should reject points outside y range");
}

TEST_CASE("Seamless registry flips in the other zone box and treats the merge strip as neutral", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "seamless boundary registry should build");
    BAHAMUT_REQUIRE(build.registry->BoundaryCount() == 1, "seamless boundary registry should retain boundary");

    bahamut::map::SeamlessBoundaryAction sameZone =
        build.registry->Evaluate(101, 133, -15.0, 15.0, 0.0, false, 0.0, 0.0);
    bahamut::map::SeamlessBoundaryAction zoneChange =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 0.0, false, 0.0, 0.0);
    bahamut::map::SeamlessBoundaryAction mergeStrip =
        build.registry->Evaluate(101, 133, 5.0, 5.0, 0.0, false, 0.0, 0.0);
    bahamut::map::SeamlessBoundaryAction missingRegion =
        build.registry->Evaluate(999, 133, 25.0, 35.0, 0.0, false, 0.0, 0.0);

    BAHAMUT_REQUIRE(sameZone.kind == bahamut::map::SeamlessBoundaryActionKind::None, "seamless boundary should ignore the player's own zone box");
    BAHAMUT_REQUIRE(zoneChange.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "seamless boundary should request zone change in the other zone box");
    BAHAMUT_REQUIRE(zoneChange.zoneId == 230, "seamless boundary should select destination zone");
    BAHAMUT_REQUIRE(zoneChange.boundaryId == 7, "seamless boundary should preserve source row id");
    BAHAMUT_REQUIRE(mergeStrip.kind == bahamut::map::SeamlessBoundaryActionKind::None, "the merge strip is neutral ground and resolves to nothing");
    BAHAMUT_REQUIRE(missingRegion.kind == bahamut::map::SeamlessBoundaryActionKind::None, "seamless boundary should ignore missing regions");
}

TEST_CASE("Seamless registry sweeps a tunneling segment across zone boxes", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "tunneling registry should build");

    bahamut::map::SeamlessBoundaryAction zoneChange =
        build.registry->Evaluate(101, 133, 35.0, 35.0, 0.0, true, 15.0, 35.0);
    bahamut::map::SeamlessBoundaryAction mergeStrip =
        build.registry->Evaluate(101, 133, 15.0, 5.0, 0.0, true, -5.0, 5.0);

    BAHAMUT_REQUIRE(zoneChange.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "a tunneling segment through zone2Box should still fire a zone change");
    BAHAMUT_REQUIRE(zoneChange.zoneId == 230, "a tunneling zone2Box crossing should select the destination zone");
    BAHAMUT_REQUIRE(mergeStrip.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a tunneling segment through the merge strip resolves to nothing");
}

TEST_CASE("Seamless registry sweep skips teleport-sized jumps", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "teleport-cap registry should build");

    bahamut::map::SeamlessBoundaryAction action =
        build.registry->Evaluate(101, 133, 15.0, 5.0, 0.0, true, -200.0, 5.0);

    BAHAMUT_REQUIRE(action.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a teleport-sized jump should not sweep across a boundary box");
}

TEST_CASE("Seamless registry sweep excludes an edge-only graze", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "edge-graze registry should build");

    bahamut::map::SeamlessBoundaryAction action =
        build.registry->Evaluate(101, 133, 0.0, 15.0, 0.0, true, 0.0, -5.0);

    BAHAMUT_REQUIRE(action.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a segment that only touches a box edge should not be a hit");
}

TEST_CASE("Seamless registry sweep of a zero-length segment acts as a point test", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "degenerate-segment registry should build");

    bahamut::map::SeamlessBoundaryAction action =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 0.0, true, 25.0, 35.0);

    BAHAMUT_REQUIRE(action.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "previous == current inside a box should behave like the point test");
    BAHAMUT_REQUIRE(action.zoneId == 230, "the degenerate-segment point test should select the destination zone");
}

TEST_CASE("Seamless registry settles inside overlapping own and merge boxes", "[map][seamless-boundary]")
{
    bahamut::map::SeamlessBoundary boundary = MakeBoundary();
    boundary.zone1Box                       = { 0.000, 0.000, 10.000, 10.000 };
    boundary.mergeBox                       = { 5.000, 5.000, 15.000, 15.000 };

    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ boundary };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "overlap registry should build");

    bahamut::map::SeamlessBoundaryAction settled =
        build.registry->Evaluate(101, 133, 7.0, 7.0, 0.0, false, 0.0, 0.0);
    bahamut::map::SeamlessBoundaryAction settledSwept =
        build.registry->Evaluate(101, 133, 7.0, 7.0, 0.0, true, 7.0, 7.0);
    bahamut::map::SeamlessBoundary stripOnly = MakeBoundary();
    stripOnly.zone1Box                       = { -40.000, -40.000, -30.000, -30.000 };
    stripOnly.mergeBox                       = { 5.000, 5.000, 15.000, 15.000 };
    std::vector<bahamut::map::SeamlessBoundary>       stripBoundaries{ stripOnly };
    bahamut::map::SeamlessBoundaryRegistryBuildResult stripBuild =
        bahamut::map::BuildSeamlessBoundaryRegistry(stripBoundaries);
    bahamut::map::SeamlessBoundaryAction stripHit =
        stripBuild.Succeeded()
            ? stripBuild.registry->Evaluate(101, 133, 7.0, 7.0, 0.0, false, 0.0, 0.0)
            : bahamut::map::SeamlessBoundaryAction{};

    BAHAMUT_REQUIRE(settled.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a sample in the own-box/merge-strip overlap should settle");
    BAHAMUT_REQUIRE(settledSwept.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a stationary swept sample in the overlap should settle");
    BAHAMUT_REQUIRE((stripBuild.Succeeded() && stripHit.kind == bahamut::map::SeamlessBoundaryActionKind::None), "the merge strip on its own should also settle, so the overlap cannot "
                                                                                                                 "oscillate from either side");
}

TEST_CASE("Seamless registry sweep resolves the last entered box", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "last-entered registry should build");

    bahamut::map::SeamlessBoundaryAction unmergedReturn =
        build.registry->Evaluate(101, 133, -22.0, 17.0, 0.0, true, 12.0, 5.0);
    bahamut::map::SeamlessBoundaryAction farZoneReturn =
        build.registry->Evaluate(101, 230, -22.0, 17.0, 0.0, true, 12.0, 5.0);

    BAHAMUT_REQUIRE(unmergedReturn.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a return across merge strip and own box should settle");
    BAHAMUT_REQUIRE((farZoneReturn.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && farZoneReturn.zoneId == 133), "the same segment walked from the far zone resolves the own box, not the "
                                                                                                                                 "merge strip");
}

// Row 29 of sql/seamless_zone_change_bounds.sql: the Royal Sunway east out of
// Ul'dah, Central Thanalan 170 to Eastern Thanalan 171.
bahamut::map::SeamlessBoundary MakeRoyalSunwayBoundary()
{
    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 29;
    boundary.regionId = 104;
    boundary.zoneId1  = 170;
    boundary.zoneId2  = 171;
    boundary.zone1Box = { 749.700, -585.000, 732.000, -568.700 };
    boundary.zone2Box = { 931.500, -624.500, 914.500, -599.900 };
    boundary.mergeBox = { 877.000, -595.500, 874.300, -629.900 };
    return boundary;
}

// Row 14: the Lumberline north to Gridania, Central Shroud 150 to South Shroud
// 154, with the 150 box widened west across the corridor.
bahamut::map::SeamlessBoundary MakeLumberlineBoundary()
{
    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 14;
    boundary.regionId = 103;
    boundary.zoneId1  = 150;
    boundary.zoneId2  = 154;
    boundary.zone1Box = { 452.500, 119.200, 375.300, 108.100 };
    boundary.zone2Box = { 380.500, 410.500, 388.500, 421.800 };
    boundary.mergeBox = { 375.300, 215.200, 387.500, 228.000 };
    return boundary;
}

// Row 13: Central Shroud 150 to East Shroud 151, the Camp Nine Ivies approach.
bahamut::map::SeamlessBoundary MakeNineIviesBoundary()
{
    bahamut::map::SeamlessBoundary boundary;
    boundary.id       = 13;
    boundary.regionId = 103;
    boundary.zoneId1  = 150;
    boundary.zoneId2  = 151;
    boundary.zone1Box = { 922.500, -700.500, 933.500, -707.500 };
    boundary.zone2Box = { 1194.300, -946.500, 1189.400, -966.800 };
    boundary.mergeBox = { 1100.400, -831.000, 1075.000, -838.200 };
    return boundary;
}

void ExpectRoundTrip(
    const bahamut::map::SeamlessBoundary& boundary,
    double                                zone2BoxX,
    double                                zone2BoxZ,
    double                                zone1BoxX,
    double                                zone1BoxZ,
    std::string_view                      label)
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ boundary };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), label);

    bahamut::map::SeamlessBoundaryAction outbound =
        build.registry->Evaluate(boundary.regionId, boundary.zoneId1, zone2BoxX, zone2BoxZ, 0.0);
    bahamut::map::SeamlessBoundaryAction inbound =
        build.registry->Evaluate(boundary.regionId, boundary.zoneId2, zone1BoxX, zone1BoxZ, 0.0);

    BAHAMUT_REQUIRE((outbound.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && outbound.zoneId == boundary.zoneId2), label);
    BAHAMUT_REQUIRE((inbound.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && inbound.zoneId == boundary.zoneId1), label);
    BAHAMUT_REQUIRE(inbound.boundaryId == boundary.id, label);
}

TEST_CASE("Royal Sunway round trip fires both seamless flips", "[map][seamless-boundary]")
{
    ExpectRoundTrip(MakeRoyalSunwayBoundary(), 923.0, -612.0, 740.0, -577.0, "the Royal Sunway row should flip in both directions");
}

TEST_CASE("Lumberline round trip fires both seamless flips", "[map][seamless-boundary]")
{
    ExpectRoundTrip(
        MakeLumberlineBoundary(),
        384.5,
        416.0,
        420.0,
        113.5,
        "the Lumberline row should flip in both directions");

    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeLumberlineBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "the Lumberline northbound registry should build");

    // The corridor the merge and 154 boxes describe runs near x 382, west of
    // the unwidened 150 box, so the widened box is what catches a northbound
    // walk.
    bahamut::map::SeamlessBoundaryAction northbound =
        build.registry->Evaluate(103, 154, 382.0, 112.0, 0.0);

    BAHAMUT_REQUIRE((northbound.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && northbound.zoneId == 150), "a northbound walk on the Lumberline track should flip into Central Shroud");
}

TEST_CASE("Nine Ivies round trip fires both seamless flips", "[map][seamless-boundary]")
{
    ExpectRoundTrip(MakeNineIviesBoundary(), 1191.0, -955.0, 928.0, -704.0, "the Nine Ivies row should flip in both directions");
}

TEST_CASE("Seamless height band treats a NULL bound as no band", "[map][seamless-boundary]")
{
    bahamut::map::SeamlessBoundaryBox banded   = { 0.000, 0.000, 10.000, 10.000 };
    banded.heightMin                           = 30.0;
    banded.heightMax                           = -10.0;
    bahamut::map::SeamlessBoundaryBox halfBand = banded;
    halfBand.heightMax.reset();
    const bahamut::map::SeamlessBoundaryBox noBand = { 0.000, 0.000, 10.000, 10.000 };

    BAHAMUT_REQUIRE((bahamut::map::IsHeightInSeamlessBand(-10.0, banded) && bahamut::map::IsHeightInSeamlessBand(30.0, banded) && bahamut::map::IsHeightInSeamlessBand(0.0, banded)), "a seamless band should be inclusive and accept reversed bounds");
    BAHAMUT_REQUIRE((!bahamut::map::IsHeightInSeamlessBand(-10.5, banded) && !bahamut::map::IsHeightInSeamlessBand(30.5, banded)), "a seamless band should reject heights outside it");
    BAHAMUT_REQUIRE((bahamut::map::IsHeightInSeamlessBand(-1000.0, halfBand) && bahamut::map::IsHeightInSeamlessBand(1000.0, halfBand)), "a box with one bound has no band");
    BAHAMUT_REQUIRE((bahamut::map::IsHeightInSeamlessBand(-1000.0, noBand) && bahamut::map::IsHeightInSeamlessBand(1000.0, noBand)), "a box with no bounds accepts any height");
}

bahamut::map::SeamlessBoundary MakeBandedBoundary()
{
    bahamut::map::SeamlessBoundary boundary = MakeBoundary();
    boundary.zone2Box.heightMin             = -10.0;
    boundary.zone2Box.heightMax             = 10.0;
    return boundary;
}

TEST_CASE("Seamless banded box rejects a point outside its band", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBandedBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "banded point registry should build");

    bahamut::map::SeamlessBoundaryAction inBand =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 0.0);
    bahamut::map::SeamlessBoundaryAction aboveBand =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 50.0);
    bahamut::map::SeamlessBoundaryAction onCeiling =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 10.0);

    BAHAMUT_REQUIRE((inBand.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && inBand.zoneId == 230), "a point inside a banded box at a height within the band should flip");
    BAHAMUT_REQUIRE(aboveBand.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a point inside a banded box above the band should not flip");
    BAHAMUT_REQUIRE(onCeiling.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange, "a point on the band ceiling should still flip");
}

TEST_CASE("Seamless banded box rejects a sweep outside its band", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBandedBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "banded sweep registry should build");

    bahamut::map::SeamlessBoundaryAction inBand =
        build.registry->Evaluate(101, 133, 35.0, 35.0, 0.0, true, 15.0, 35.0);
    bahamut::map::SeamlessBoundaryAction aboveBand =
        build.registry->Evaluate(101, 133, 35.0, 35.0, 50.0, true, 15.0, 35.0);

    BAHAMUT_REQUIRE((inBand.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && inBand.zoneId == 230), "a sweep through a banded box at a height within the band should flip");
    BAHAMUT_REQUIRE(aboveBand.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a sweep through a banded box tests the band on the current height");
}

TEST_CASE("Seamless pair filter skips rows for other zones", "[map][seamless-boundary]")
{
    bahamut::map::SeamlessBoundary rowB = MakeBoundary();
    rowB.id                             = 8;
    rowB.zoneId1                        = 128;
    rowB.zoneId2                        = 231;
    rowB.zone1Box                       = { 30.000, 40.000, 20.000, 30.000 };
    rowB.zone2Box                       = { 60.000, 60.000, 70.000, 70.000 };
    rowB.mergeBox                       = { 80.000, 80.000, 90.000, 90.000 };

    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeBoundary(), rowB };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "pair filter registry should build");

    bahamut::map::SeamlessBoundaryAction fromRowA =
        build.registry->Evaluate(101, 133, 25.0, 35.0, 0.0);
    bahamut::map::SeamlessBoundaryAction fromRowB =
        build.registry->Evaluate(101, 231, 25.0, 35.0, 0.0);
    bahamut::map::SeamlessBoundaryAction thirdZone =
        build.registry->Evaluate(101, 999, 25.0, 35.0, 0.0);
    bahamut::map::SeamlessBoundaryAction thirdZoneSwept =
        build.registry->Evaluate(101, 999, 35.0, 35.0, 0.0, true, 15.0, 35.0);

    BAHAMUT_REQUIRE((fromRowA.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && fromRowA.zoneId == 230 && fromRowA.boundaryId == 7), "a session in 133 should resolve the stacked box through its own row");
    BAHAMUT_REQUIRE((fromRowB.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && fromRowB.zoneId == 128 && fromRowB.boundaryId == 8), "a session in 231 should resolve the stacked box through its own row");
    BAHAMUT_REQUIRE(thirdZone.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a session in a zone neither row names should not flip from a point hit");
    BAHAMUT_REQUIRE(thirdZoneSwept.kind == bahamut::map::SeamlessBoundaryActionKind::None, "a session in a zone neither row names should not flip from a sweep");
}

TEST_CASE("Seamless scan continues past a neutral box", "[map][seamless-boundary]")
{
    bahamut::map::SeamlessBoundary rowA = MakeBoundary();
    rowA.zone1Box                       = { 0.000, 0.000, 10.000, 10.000 };
    rowA.mergeBox                       = { 50.000, 50.000, 60.000, 60.000 };
    bahamut::map::SeamlessBoundary rowB = MakeBoundary();
    rowB.id                             = 9;
    rowB.zoneId2                        = 206;
    rowB.zone2Box                       = { 0.000, 0.000, 10.000, 10.000 };
    rowB.mergeBox                       = { 70.000, 70.000, 80.000, 80.000 };

    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ rowA, rowB };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    // The own-only copy also carries a zone2 box the sweep would enter last, so a
    // settled point that still swept would flip and fail the second expectation.
    bahamut::map::SeamlessBoundary rowOwn = rowA;
    rowOwn.zone2Box                       = { 4.000, 4.000, 14.000, 14.000 };
    std::vector<bahamut::map::SeamlessBoundary>       ownOnly{ rowOwn };
    bahamut::map::SeamlessBoundaryRegistryBuildResult ownBuild =
        bahamut::map::BuildSeamlessBoundaryRegistry(ownOnly);
    BAHAMUT_REQUIRE((build.Succeeded() && ownBuild.Succeeded()), "continue-scan registries should build");

    bahamut::map::SeamlessBoundaryAction stacked =
        build.registry->Evaluate(101, 133, 5.0, 5.0, 0.0);
    bahamut::map::SeamlessBoundaryAction ownBox =
        ownBuild.registry->Evaluate(101, 133, 5.0, 5.0, 0.0, true, -5.0, 5.0);

    BAHAMUT_REQUIRE((stacked.kind == bahamut::map::SeamlessBoundaryActionKind::ZoneChange && stacked.zoneId == 206 && stacked.boundaryId == 9), "an own-zone box hit should let a later row's box on the same ground flip");
    BAHAMUT_REQUIRE(ownBox.kind == bahamut::map::SeamlessBoundaryActionKind::None, "an own-zone box hit with no other row should settle without sweeping");
}

} // namespace

TEST_CASE("Seamless registry resolves the owning zone of a saved seam position", "[map][seamless-boundary]")
{
    std::vector<bahamut::map::SeamlessBoundary>       boundaries{ MakeZephyrGateBoundary() };
    bahamut::map::SeamlessBoundaryRegistryBuildResult build =
        bahamut::map::BuildSeamlessBoundaryRegistry(boundaries);
    BAHAMUT_REQUIRE(build.Succeeded(), "owning zone registry should build");

    const auto savedInLimsaBox = build.registry->ResolveOwningZone(101, 128, -82.0, 178.0, 0.0);
    BAHAMUT_REQUIRE((savedInLimsaBox.has_value() && *savedInLimsaBox == 133), "a 128 save inside the 133 box should log into 133");
    const auto savedInOwnBox = build.registry->ResolveOwningZone(101, 133, -82.0, 178.0, 0.0);
    BAHAMUT_REQUIRE(!savedInOwnBox.has_value(), "a save inside its own zone box should stay");
    const auto savedInFarBox = build.registry->ResolveOwningZone(101, 133, -49.0, 158.2, 0.0);
    BAHAMUT_REQUIRE((savedInFarBox.has_value() && *savedInFarBox == 128), "a 133 save inside the 128 box should log into 128");
    const auto savedInMerge = build.registry->ResolveOwningZone(101, 128, -70.0, 173.0, 0.0);
    BAHAMUT_REQUIRE((savedInMerge.has_value() && *savedInMerge == 133), "a merge strip save nearer the 133 box should log into 133");
    const auto savedElsewhere = build.registry->ResolveOwningZone(101, 128, 500.0, 500.0, 0.0);
    BAHAMUT_REQUIRE(!savedElsewhere.has_value(), "a position outside every box should stay");
    const auto otherRegion = build.registry->ResolveOwningZone(102, 128, -82.0, 178.0, 0.0);
    BAHAMUT_REQUIRE(!otherRegion.has_value(), "a region without rows should stay");
}
