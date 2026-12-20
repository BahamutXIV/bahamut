#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "map_settings.h"
#include "mob/mob_registry.h"
#include "mob/mob_state_machine.h"

namespace
{

TEST_CASE("Mob state machine keeps an idle mob idle across ticks", "[map][mob-state-machine]")
{
    bahamut::map::MobStateMachine sm;
    bahamut::map::MobState        state;
    state.actorId        = 7001U;
    state.currentAIState = bahamut::map::MobAIState::Idle;

    const bool changed1 = sm.Update(state, 1000U);
    const bool changed2 = sm.Update(state, 2000U);
    const bool changed3 = sm.Update(state, 3000U);

    BAHAMUT_REQUIRE(state.currentAIState == bahamut::map::MobAIState::Idle, "Idle mob should stay Idle across ticks");
    BAHAMUT_REQUIRE(!changed1, "Idle tick should report no change at t=1000");
    BAHAMUT_REQUIRE(!changed2, "Idle tick should report no change at t=2000");
    BAHAMUT_REQUIRE(!changed3, "Idle tick should report no change at t=3000");
}

TEST_CASE("Mob state machine makes no transition for Idle Roam and Dead mobs without enmity", "[map][mob-state-machine]")
{
    bahamut::map::MobStateMachine sm;

    const bahamut::map::MobAIState states[] = {
        bahamut::map::MobAIState::Idle,
        bahamut::map::MobAIState::Roam,
        bahamut::map::MobAIState::Dead,
    };

    for (const bahamut::map::MobAIState initial : states)
    {
        bahamut::map::MobState state;
        state.currentAIState = initial;

        static_cast<void>(sm.Update(state, 1000U));

        BAHAMUT_REQUIRE(state.currentAIState == initial, "Idle/Roam/Dead with no enmity must not transition");
    }
}

TEST_CASE("Mob state machine returns Aggro and Engaged mobs to Idle when enmity is empty", "[map][mob-state-machine]")
{
    bahamut::map::MobStateMachine sm;

    const bahamut::map::MobAIState combatStates[] = {
        bahamut::map::MobAIState::Aggro,
        bahamut::map::MobAIState::Engaged,
    };

    for (const bahamut::map::MobAIState initial : combatStates)
    {
        bahamut::map::MobState state;
        state.currentAIState = initial;

        static_cast<void>(sm.Update(state, 1000U));

        BAHAMUT_REQUIRE(state.currentAIState == bahamut::map::MobAIState::Idle, "8.C.5 leash: Aggro/Engaged with no enmity should return to Idle");
    }
}

TEST_CASE("Mob state machine registry returns null for an unregistered mob", "[map][mob-state-machine]")
{
    bahamut::map::MobRegistry registry;

    const bahamut::map::MobState* missing = registry.Get(9999U);

    BAHAMUT_REQUIRE(missing == nullptr, "registry should return null for an unregistered actorId; "
                                        "TickMobAt relies on this to surface MissingMob");
}

TEST_CASE("Mob state machine ticks every mob in the registry ids", "[map][mob-state-machine]")
{
    bahamut::map::MobRegistry registry;
    static_cast<void>(registry.GetOrCreate(7001U));
    static_cast<void>(registry.GetOrCreate(7002U));
    static_cast<void>(registry.GetOrCreate(7003U));

    bahamut::map::MobStateMachine sm;
    std::size_t                   ticked = 0;
    for (std::uint32_t actorId : registry.MobIds())
    {
        bahamut::map::MobState* state =
            const_cast<bahamut::map::MobState*>(registry.Get(actorId));
        if (state == nullptr)
        {
            continue;
        }
        static_cast<void>(sm.Update(*state, 1000U));
        ++ticked;
    }

    std::vector<std::uint32_t> ids = registry.MobIds();
    std::sort(ids.begin(), ids.end());

    BAHAMUT_REQUIRE(ticked == 3U, "MobIds should drive iteration over all 3 registered mobs");
    BAHAMUT_REQUIRE(ids.size() == 3U, "registry should still hold three mobs");
    BAHAMUT_REQUIRE(ids[0] == 7001U, "registry should still know mob 7001");
    BAHAMUT_REQUIRE(ids[1] == 7002U, "registry should still know mob 7002");
    BAHAMUT_REQUIRE(ids[2] == 7003U, "registry should still know mob 7003");
}

TEST_CASE("Mob roam step index advances at a fixed five second interval", "[map][mob-state-machine]")
{
    BAHAMUT_REQUIRE(bahamut::map::MobRoamStepIndex(4999U) == 0U, "roam step should stay stable before 5 seconds");
    BAHAMUT_REQUIRE(bahamut::map::MobRoamStepIndex(5000U) == 1U, "roam step should advance at 5 seconds");
}

TEST_CASE("Mob roam selection retains a destination within the home radius", "[map][mob-state-machine]")
{
    bahamut::map::MobStateMachine sm;
    bahamut::map::MobState        state;
    state.actorId       = 7001U;
    state.position      = { 4.000, 2.000, -3.000, 0.500 };
    state.homePosition  = state.position;
    state.roamRadius    = 10.0;
    const auto original = state.position;

    const bool selected         = sm.Update(state, 1000U);
    const auto firstDestination = state.roamDestination;
    const bool repeated         = sm.Update(state, 2000U);
    BAHAMUT_REQUIRE((selected && firstDestination.has_value()), "roam should select a destination when its interval opens");
    const double deltaX = firstDestination->x - state.homePosition.x;
    const double deltaZ = firstDestination->z - state.homePosition.z;
    BAHAMUT_REQUIRE((state.position.x == original.x && state.position.y == original.y && state.position.z == original.z), "roam selection should not teleport the mob");
    BAHAMUT_REQUIRE(std::sqrt(deltaX * deltaX + deltaZ * deltaZ) <= state.roamRadius, "roam destination should stay within the home radius");
    BAHAMUT_REQUIRE((!repeated && state.roamDestination.has_value() && state.roamDestination->x == firstDestination->x && state.roamDestination->y == firstDestination->y && state.roamDestination->z == firstDestination->z), "roam should retain one destination across its interval");
}

} // namespace
