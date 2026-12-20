#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "harness/require.h"
#include "mob/enmity_container.h"

namespace
{

TEST_CASE("Empty enmity container reports no top target and size zero", "[map][enmity-container]")
{
    bahamut::map::EnmityContainer container;
    BAHAMUT_REQUIRE(!container.TopTarget().has_value(), "empty container should report no top target");
    BAHAMUT_REQUIRE(container.Size() == 0U, "empty container should have size 0");
}

TEST_CASE("Adding enmity makes the entity the top target", "[map][enmity-container]")
{
    bahamut::map::EnmityContainer container;
    container.AddEnmity(42U, 100.0);

    const std::optional<std::uint32_t> top    = container.TopTarget();
    const std::optional<double>        enmity = container.EnmityForEntity(42U);

    BAHAMUT_REQUIRE((top.has_value() && *top == 42U), "AddEnmity should make the entity the top target");
    BAHAMUT_REQUIRE((enmity.has_value() && *enmity == 100.0), "AddEnmity should set the enmity value for the entity");
    BAHAMUT_REQUIRE(container.Size() == 1U, "container should hold exactly one entry after AddEnmity");
}

TEST_CASE("Highest enmity resolves the top target among several entries", "[map][enmity-container]")
{
    bahamut::map::EnmityContainer container;
    container.AddEnmity(42U, 100.0);
    container.AddEnmity(43U, 250.0);
    container.AddEnmity(44U, 75.0);

    std::optional<std::uint32_t> top = container.TopTarget();
    BAHAMUT_REQUIRE((top.has_value() && *top == 43U), "highest enmity should be top: expected entity 43");

    container.AddEnmity(44U, 500.0);
    top = container.TopTarget();
    BAHAMUT_REQUIRE((top.has_value() && *top == 44U), "after re-stacking, entity 44 (575) should overtake 43 (250)");
    BAHAMUT_REQUIRE(container.Size() == 3U, "container should still hold three distinct entities");
}

} // namespace

TEST_CASE("enmity reductions clamp existing entries without insertion", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 900.0);
    enmity.AddEnmity(43U, 300.0);
    enmity.ReduceEnmity(42U, 720U);
    REQUIRE(enmity.EnmityForEntity(42U).has_value());
    CHECK(enmity.EnmityForEntity(42U).value() == 180.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 300.0);
    CHECK(enmity.TopTarget().value() == 43U);
    CHECK(enmity.Size() == 2U);

    enmity.ReduceEnmity(42U, 720U);
    REQUIRE(enmity.EnmityForEntity(42U).has_value());
    CHECK(enmity.EnmityForEntity(42U).value() == 0.0);
    CHECK(enmity.Size() == 2U);
    enmity.ReduceEnmity(44U, 720U);
    CHECK_FALSE(enmity.EnmityForEntity(44U).has_value());
    CHECK(enmity.Size() == 2U);
    CHECK(enmity.EnmityForEntity(43U).value() == 300.0);

    enmity.AddEnmity(42U, 7.0);
    enmity.AddEnmity(42U, 0.0);
    enmity.AddEnmity(42U, -720.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 7.0);
    enmity.ReduceEnmity(42U, 0U);
    CHECK(enmity.EnmityForEntity(42U).value() == 7.0);
}

TEST_CASE("enmity additions cap every entry at the updated lowest plus 27000", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;

    SECTION("raising an existing entry drops excess enmity")
    {
        enmity.AddEnmity(42U, 1.0);
        enmity.ReduceEnmity(42U, 1U);
        enmity.AddEnmity(43U, 1.0);
        enmity.AddEnmity(43U, 29999.0);
        CHECK(enmity.EnmityForEntity(42U).value() == 0.0);
        CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
        CHECK(enmity.TopTarget().value() == 43U);

        enmity.AddEnmity(42U, 1000.0);
        CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
        enmity.AddEnmity(43U, 3000.0);
        CHECK(enmity.EnmityForEntity(42U).value() == 1000.0);
        CHECK(enmity.EnmityForEntity(43U).value() == 28000.0);
    }

    SECTION("inserting a high entry includes it in the cap")
    {
        enmity.AddEnmity(42U, 1.0);
        enmity.ReduceEnmity(42U, 1U);
        enmity.AddEnmity(43U, 30000.0);
        CHECK(enmity.EnmityForEntity(42U).value() == 0.0);
        CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
        CHECK(enmity.Size() == 2U);
    }

    SECTION("inserting a lower entry caps existing entries")
    {
        enmity.AddEnmity(42U, 60000.0);
        enmity.AddEnmity(43U, 70000.0);
        enmity.AddEnmity(44U, 10.5);
        CHECK(enmity.EnmityForEntity(42U).value() == 27010.5);
        CHECK(enmity.EnmityForEntity(43U).value() == 27010.5);
        CHECK(enmity.EnmityForEntity(44U).value() == 10.5);
        CHECK(enmity.TopTarget().value() == 42U);
        CHECK(enmity.Size() == 3U);
    }
}

TEST_CASE("enmity spread uses the lowest value after an entry overtakes the leader", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 1.0);
    enmity.ReduceEnmity(42U, 1U);
    enmity.AddEnmity(43U, 30000.0);
    enmity.AddEnmity(42U, 30000.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 30000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
    CHECK(enmity.TopTarget().value() == 42U);

    enmity.AddEnmity(42U, 30000.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 54000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
}

TEST_CASE("enmity reductions lower the spread ceiling for every entry", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 10000.0);
    enmity.AddEnmity(43U, 37000.0);
    enmity.AddEnmity(44U, 36000.0);
    enmity.ReduceEnmity(42U, 720U);
    CHECK(enmity.EnmityForEntity(42U).value() == 9280.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 36280.0);
    CHECK(enmity.EnmityForEntity(44U).value() == 36000.0);
    CHECK(enmity.TopTarget().value() == 43U);

    enmity.ReduceEnmity(42U, 10000U);
    CHECK(enmity.EnmityForEntity(42U).value() == 0.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
    CHECK(enmity.EnmityForEntity(44U).value() == 27000.0);
    CHECK(enmity.Size() == 3U);
}

TEST_CASE("single enmity entries have no spread ceiling and removals preserve enmity", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 60000.0);
    enmity.AddEnmity(42U, 10000.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 70000.0);
    enmity.ReduceEnmity(42U, 720U);
    CHECK(enmity.EnmityForEntity(42U).value() == 69280.0);

    enmity.AddEnmity(43U, 10000.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 37000.0);
    enmity.RemoveEntity(43U);
    CHECK(enmity.EnmityForEntity(42U).value() == 37000.0);
    CHECK(enmity.Size() == 1U);
    enmity.AddEnmity(42U, 30000.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 67000.0);
    enmity.RemoveEntity(42U);
    CHECK(enmity.Size() == 0U);
    CHECK_FALSE(enmity.TopTarget().has_value());
}

TEST_CASE("top plus one enmity can switch targets within the spread ceiling", "[map][enmity][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 30000.0);
    enmity.AddEnmity(43U, 10000.0);
    const double topEnmity = enmity.EnmityForEntity(enmity.TopTarget().value()).value();
    enmity.AddEnmity(43U, topEnmity + 1.0 - enmity.EnmityForEntity(43U).value());
    CHECK(enmity.EnmityForEntity(43U).value() == 30001.0);
    CHECK(enmity.TopTarget().value() == 43U);

    enmity.AddEnmity(44U, 1.0);
    enmity.ReduceEnmity(44U, 1U);
    CHECK(enmity.EnmityForEntity(42U).value() == 27000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
    CHECK(enmity.TopTarget().value() == 42U);
    enmity.AddEnmity(43U, 1.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27000.0);
    CHECK(enmity.TopTarget().value() == 42U);
}

TEST_CASE("Taunt padding bypasses the spread cap without raising its baseline", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 10.0);
    enmity.AddEnmity(43U, 30000.0);
    enmity.LockEnmity(42U);
    CHECK(enmity.EnmityForEntity(42U).value() == 27011.0);
    CHECK(enmity.TopTarget() == 42U);
    enmity.AddEnmity(43U, 10000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27010.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 27011.0);

    enmity.AddEnmity(42U, 90.0);
    enmity.AddEnmity(43U, 10000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 27100.0);
    enmity.ReduceEnmity(42U, 50U);
    CHECK(enmity.EnmityForEntity(43U).value() == 27050.0);
    enmity.RefreshEnmityLock();
    CHECK(enmity.EnmityForEntity(42U).value() == 27051.0);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(42U).value() == 50.0);
    CHECK(enmity.TopTarget() == 43U);
}

TEST_CASE("Taunt re-pads after top plus one enmity and keeps only earned enmity on loss", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 100.0);
    enmity.AddEnmity(43U, 10.0);
    enmity.LockEnmity(43U);
    CHECK(enmity.EnmityForEntity(43U).value() == 101.0);
    enmity.AddEnmity(43U, 20.0);
    enmity.AddEnmity(42U, enmity.EnmityForEntity(43U).value() + 1.0 - enmity.EnmityForEntity(42U).value());
    CHECK(enmity.TopTarget() == 42U);
    CHECK(enmity.EnmityForEntity(42U).value() == 122.0);
    enmity.RefreshEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 123.0);
    CHECK(enmity.TopTarget() == 43U);
    enmity.RefreshEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 123.0);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 30.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 122.0);
}

TEST_CASE("Taunt replacement and enmity removal discard padding without reviving a lock", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 100.0);
    enmity.LockEnmity(43U);
    CHECK(enmity.EnmityForEntity(43U).value() == 101.0);
    enmity.LockEnmity(43U);
    CHECK(enmity.EnmityForEntity(43U).value() == 101.0);
    enmity.LockEnmity(44U);
    CHECK(enmity.EnmityForEntity(43U).value() == 1.0);
    CHECK(enmity.EnmityForEntity(44U).value() == 101.0);
    enmity.RemoveEntity(44U);
    enmity.RefreshEnmityLock();
    CHECK_FALSE(enmity.EnmityLockTarget());
    CHECK_FALSE(enmity.EnmityForEntity(44U));
    CHECK(enmity.TopTarget() == 42U);
    enmity.LockEnmity(43U);
    enmity.Reset();
    enmity.RefreshEnmityLock();
    CHECK_FALSE(enmity.EnmityLockTarget());
    CHECK(enmity.Size() == 0U);
}

TEST_CASE("Taunt gain preserves the current leader before the next earned enmity update", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 60000.0);
    enmity.LockEnmity(43U);
    CHECK(enmity.EnmityForEntity(42U).value() == 60000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 60001.0);
    enmity.AddEnmity(42U, 1.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 27000.0);
    CHECK(enmity.EnmityForEntity(43U).value() == 60001.0);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 1.0);
}

TEST_CASE("Taunt on an empty enmity list starts one point ahead", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.LockEnmity(43U);
    CHECK(enmity.EnmityForEntity(43U).value() == 1.0);
    enmity.AddEnmity(42U, 0.6);
    CHECK(enmity.TopTarget() == 43U);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 1.0);
}

TEST_CASE("Taunt loss floors unearned and fractional enmity at one", "[map][enmity][taunt][enmity-container]")
{
    bahamut::map::EnmityContainer enmity;
    enmity.AddEnmity(42U, 100.0);
    SECTION("no earned enmity")
    {
        enmity.LockEnmity(43U);
    }
    SECTION("fractional earned enmity")
    {
        enmity.AddEnmity(43U, 0.5);
        enmity.LockEnmity(43U);
    }
    SECTION("earned enmity reduced to zero during the lock")
    {
        enmity.AddEnmity(43U, 10.0);
        enmity.LockEnmity(43U);
        enmity.ReduceEnmity(43U, 10U);
        enmity.RefreshEnmityLock();
    }
    CHECK(enmity.EnmityForEntity(43U).value() == 101.0);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 1.0);
    CHECK(enmity.EnmityForEntity(42U).value() == 100.0);
    CHECK_FALSE(enmity.EnmityLockTarget());
    enmity.ReduceEnmity(43U, 1U);
    enmity.ClearEnmityLock();
    CHECK(enmity.EnmityForEntity(43U).value() == 0.0);
}
