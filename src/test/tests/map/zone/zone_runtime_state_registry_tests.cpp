#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string_view>

#include "harness/require.h"
#include "zone/zone_runtime_state_registry.h"

namespace
{

TEST_CASE("Zone runtime state registry returns null for a missing zone", "[map][zone-runtime-state-registry]")
{
    bahamut::map::ZoneRuntimeStateRegistry registry;
    BAHAMUT_REQUIRE(registry.Get(128U) == nullptr, "Get should return nullptr for unknown zone");
}

TEST_CASE("Zone runtime state registry creates state with the zone id on first request", "[map][zone-runtime-state-registry]")
{
    bahamut::map::ZoneRuntimeStateRegistry registry;
    bahamut::map::ZoneRuntimeState&        state = registry.GetOrCreate(128U);
    BAHAMUT_REQUIRE(state.zoneId == 128U, "GetOrCreate should set zoneId on insert");
}

TEST_CASE("Zone runtime state registry returns the same state for a repeated request", "[map][zone-runtime-state-registry]")
{
    bahamut::map::ZoneRuntimeStateRegistry registry;
    bahamut::map::ZoneRuntimeState&        first = registry.GetOrCreate(193U);

    bahamut::map::ZoneRuntimeState& second = registry.GetOrCreate(193U);
    BAHAMUT_REQUIRE(&first == &second, "GetOrCreate should return the same reference for the same zoneId");
}

TEST_CASE("Zone runtime state registry returns a previously created state", "[map][zone-runtime-state-registry]")
{
    bahamut::map::ZoneRuntimeStateRegistry registry;
    static_cast<void>(registry.GetOrCreate(101U));

    const bahamut::map::ZoneRuntimeState* state = registry.Get(101U);
    BAHAMUT_REQUIRE(state != nullptr, "Get should find inserted zone");
    BAHAMUT_REQUIRE(state->zoneId == 101U, "Get should return state with correct zoneId");
}

} // namespace
