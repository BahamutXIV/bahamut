#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "zone/zone_line.h"

namespace
{

bahamut::map::ZoneLine MakeSpreadLine()
{
    bahamut::map::ZoneLine line;
    line.id                  = 1;
    line.sourceZoneId        = 171;
    line.sourceBox           = { 2000.000, -1240.000, 2056.000, -1190.000 };
    line.destinationZoneId   = 154;
    line.spawnType           = 15;
    line.destinationX        = 766.608;
    line.destinationY        = -11.949;
    line.destinationZ        = 1762.506;
    line.destinationRotation = 0.000;
    line.lateralSpread       = 4.0;
    return line;
}

bool NearlyEquals(double left, double right)
{
    return std::fabs(left - right) < 1e-9;
}

TEST_CASE("Zone line landing applies lateral spread", "[map][zone-line]")
{
    const bahamut::map::ZoneLine line = MakeSpreadLine();

    const bahamut::map::CharacterPosition left   = bahamut::map::ZoneLineLanding(line, -1.0);
    const bahamut::map::CharacterPosition centre = bahamut::map::ZoneLineLanding(line, 0.0);
    const bahamut::map::CharacterPosition right  = bahamut::map::ZoneLineLanding(line, 1.0);

    BAHAMUT_REQUIRE(NearlyEquals(left.x, line.destinationX - 4.0), "a sample of -1 should shift the landing four yalms one way");
    BAHAMUT_REQUIRE(NearlyEquals(centre.x, line.destinationX), "a sample of 0 should land on the row's x");
    BAHAMUT_REQUIRE(NearlyEquals(right.x, line.destinationX + 4.0), "a sample of +1 should shift the landing four yalms the other way");
    BAHAMUT_REQUIRE((NearlyEquals(left.z, line.destinationZ) && NearlyEquals(right.z, line.destinationZ)), "a spread along a zero rotation should not move z");
    BAHAMUT_REQUIRE((NearlyEquals(left.y, line.destinationY) && NearlyEquals(centre.y, line.destinationY) && NearlyEquals(right.y, line.destinationY)), "a lateral spread should never move the landing height");
    BAHAMUT_REQUIRE(NearlyEquals(right.rotation, line.destinationRotation), "a lateral spread should preserve the row's facing");
}

TEST_CASE("Zone line height band treats a NULL bound as no band", "[map][zone-line]")
{
    bahamut::map::ZoneLine banded = MakeSpreadLine();
    banded.heightMin              = 265.0;
    banded.heightMax              = 295.0;

    bahamut::map::ZoneLine unbanded = MakeSpreadLine();

    bahamut::map::ZoneLine halfBanded = MakeSpreadLine();
    halfBanded.heightMin              = 265.0;

    BAHAMUT_REQUIRE(bahamut::map::IsHeightInZoneLineBand(280.0, banded), "a height inside the band should pass");
    BAHAMUT_REQUIRE(!bahamut::map::IsHeightInZoneLineBand(0.0, banded), "a height below the band should fail");
    BAHAMUT_REQUIRE((bahamut::map::IsHeightInZoneLineBand(265.0, banded) && bahamut::map::IsHeightInZoneLineBand(295.0, banded)), "a band should be inclusive at both ends");
    BAHAMUT_REQUIRE(bahamut::map::IsHeightInZoneLineBand(-1000.0, unbanded), "a row with no band should accept any height");
    BAHAMUT_REQUIRE(bahamut::map::IsHeightInZoneLineBand(-1000.0, halfBanded), "a row missing one bound should accept any height");
}

TEST_CASE("Zone line bounds accept reversed ranges and keep strict edges", "[map][zone-line]")
{
    BAHAMUT_REQUIRE(bahamut::map::IsPointInZoneLineBounds(5.0, 5.0, { 10.000, 10.000, 0.000, 0.000 }), "zone-line bounds should accept reversed corners");
    BAHAMUT_REQUIRE(!bahamut::map::IsPointInZoneLineBounds(10.0, 5.0, { 10.000, 10.000, 0.000, 0.000 }), "a sample exactly on an edge should not fire");
}

TEST_CASE("Zone line registry keys lines by source zone and honors the height band", "[map][zone-line]")
{
    bahamut::map::ZoneLine outbound;
    outbound.id                = 1;
    outbound.sourceZoneId      = 154;
    outbound.sourceBox         = { 755.000, 1795.000, 800.000, 1852.000 };
    outbound.heightMin         = -25.0;
    outbound.heightMax         = 5.0;
    outbound.destinationZoneId = 171;
    outbound.spawnType         = 15;

    bahamut::map::ZoneLineRegistryBuildResult build =
        bahamut::map::BuildZoneLineRegistry(std::vector<bahamut::map::ZoneLine>{ outbound });
    BAHAMUT_REQUIRE(build.Succeeded(), "the zone-line registry should build");
    BAHAMUT_REQUIRE(build.registry->LineCount() == 1, "the zone-line registry should keep the row");

    const bahamut::map::ZoneLineAction hit =
        build.registry->Evaluate(154, 777.0, 1820.0, 0.0);
    const bahamut::map::ZoneLineAction wrongSource =
        build.registry->Evaluate(171, 777.0, 1820.0, 0.0);
    const bahamut::map::ZoneLineAction bandMiss =
        build.registry->Evaluate(154, 777.0, 1820.0, 280.0);
    // A jump wider than the sweep cap is a teleport, not a walk.
    const bahamut::map::ZoneLineAction teleport =
        build.registry->Evaluate(154, 1200.0, 1820.0, 0.0, true, 300.0, 1820.0);
    const bahamut::map::ZoneLineAction tunnel =
        build.registry->Evaluate(154, 820.0, 1820.0, 0.0, true, 740.0, 1820.0);
    // The band is tested on the current sample, so the same segment 280 yalms
    // above the road is a bridge crossing and not a road crossing.
    const bahamut::map::ZoneLineAction tunnelAboveBand =
        build.registry->Evaluate(154, 820.0, 1820.0, 280.0, true, 740.0, 1820.0);

    BAHAMUT_REQUIRE((hit.kind == bahamut::map::ZoneLineActionKind::ZoneChange && hit.destinationZoneId == 171), "a sample inside the box should resolve the row's destination");
    BAHAMUT_REQUIRE(hit.spawnType == 15, "a hit should carry the row's spawn type");
    BAHAMUT_REQUIRE(wrongSource.kind == bahamut::map::ZoneLineActionKind::None, "a row should not fire for another source zone");
    BAHAMUT_REQUIRE(bandMiss.kind == bahamut::map::ZoneLineActionKind::None, "a sample outside the height band should not fire");
    BAHAMUT_REQUIRE(teleport.kind == bahamut::map::ZoneLineActionKind::None, "a teleport-sized jump should not sweep the box");
    BAHAMUT_REQUIRE((tunnel.kind == bahamut::map::ZoneLineActionKind::ZoneChange && tunnel.lineId == 1), "a segment crossing the box between samples should fire");
    BAHAMUT_REQUIRE(tunnelAboveBand.kind == bahamut::map::ZoneLineActionKind::None, "a segment crossing the box outside the height band should not fire");
}

} // namespace
