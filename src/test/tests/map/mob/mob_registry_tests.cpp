#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "mob/mob_registry.h"

namespace
{

TEST_CASE("Mob registry returns null for a missing mob", "[map][mob-registry]")
{
    bahamut::map::MobRegistry registry;
    BAHAMUT_REQUIRE(registry.Get(7001U) == nullptr, "Get should return nullptr for unknown mob actorId");
    BAHAMUT_REQUIRE(registry.Size() == 0U, "registry should start empty");
}

TEST_CASE("Mob registry GetOrCreate inserts a default state with the actor id", "[map][mob-registry]")
{
    bahamut::map::MobRegistry registry;
    bahamut::map::MobState&   state = registry.GetOrCreate(7001U);
    BAHAMUT_REQUIRE(state.actorId == 7001U, "GetOrCreate should set actorId on insert");
    BAHAMUT_REQUIRE(state.currentAIState == bahamut::map::MobAIState::Idle, "fresh state should default to MobAIState::Idle");
    BAHAMUT_REQUIRE(state.hp == 0U, "fresh state should default hp to 0");
    BAHAMUT_REQUIRE(state.hpMax == 0U, "fresh state should default hpMax to 0");
    BAHAMUT_REQUIRE(state.classId == 0U, "fresh state should default classId to 0");
    BAHAMUT_REQUIRE(registry.Size() == 1U, "registry size should be 1 after one insert");
}

TEST_CASE("Mob registry GetOrCreate returns the same state without overwriting it", "[map][mob-registry]")
{
    bahamut::map::MobRegistry registry;
    bahamut::map::MobState&   first = registry.GetOrCreate(7002U);
    first.hp                        = 250U;
    first.hpMax                     = 400U;
    first.classId                   = 1003U;
    first.currentAIState            = bahamut::map::MobAIState::Aggro;

    bahamut::map::MobState& second = registry.GetOrCreate(7002U);
    BAHAMUT_REQUIRE(&first == &second, "GetOrCreate should return the same reference for the same actorId");
    BAHAMUT_REQUIRE(second.hp == 250U, "GetOrCreate should not overwrite existing hp");
    BAHAMUT_REQUIRE(second.hpMax == 400U, "GetOrCreate should not overwrite existing hpMax");
    BAHAMUT_REQUIRE(second.classId == 1003U, "GetOrCreate should not overwrite existing classId");
    BAHAMUT_REQUIRE(second.currentAIState == bahamut::map::MobAIState::Aggro, "GetOrCreate should not overwrite existing AI state");
    BAHAMUT_REQUIRE(registry.Size() == 1U, "registry size should still be 1 after idempotent call");
}

TEST_CASE("Mob registry returns the inserted state with later changes", "[map][mob-registry]")
{
    bahamut::map::MobRegistry registry;
    bahamut::map::MobState&   inserted = registry.GetOrCreate(7003U);
    inserted.classId                   = 1023U;
    inserted.hp                        = 180U;
    inserted.hpMax                     = 180U;
    inserted.position                  = bahamut::map::CharacterPosition{ 12.500, 0.000, -34.750, 1.571 };
    inserted.currentAIState            = bahamut::map::MobAIState::Roam;

    const bahamut::map::MobState* state = registry.Get(7003U);
    BAHAMUT_REQUIRE(state != nullptr, "Get should find inserted mob");
    BAHAMUT_REQUIRE(state->actorId == 7003U, "Get should return state with correct actorId");
    BAHAMUT_REQUIRE(state->classId == 1023U, "Get should reflect operations to classId");
    BAHAMUT_REQUIRE(state->hp == 180U, "Get should reflect operations to hp");
    BAHAMUT_REQUIRE(state->position.x == 12.5, "Get should reflect position.x operation");
    BAHAMUT_REQUIRE(state->currentAIState == bahamut::map::MobAIState::Roam, "Get should reflect AI state operation");
}

TEST_CASE("Mob registry ids contain every inserted mob", "[map][mob-registry]")
{
    bahamut::map::MobRegistry registry;
    static_cast<void>(registry.GetOrCreate(7001U));
    static_cast<void>(registry.GetOrCreate(7002U));
    static_cast<void>(registry.GetOrCreate(7003U));

    std::vector<std::uint32_t> ids = registry.MobIds();
    std::sort(ids.begin(), ids.end());

    BAHAMUT_REQUIRE(ids.size() == 3U, "MobIds should report three mobs");
    BAHAMUT_REQUIRE(ids[0] == 7001U, "MobIds should include mob 7001");
    BAHAMUT_REQUIRE(ids[1] == 7002U, "MobIds should include mob 7002");
    BAHAMUT_REQUIRE(ids[2] == 7003U, "MobIds should include mob 7003");
}

TEST_CASE("Mob registry ids are empty for an empty registry", "[map][mob-registry]")
{
    bahamut::map::MobRegistry  registry;
    std::vector<std::uint32_t> ids = registry.MobIds();
    BAHAMUT_REQUIRE(ids.empty(), "MobIds should return empty vector for empty registry");
}

} // namespace
