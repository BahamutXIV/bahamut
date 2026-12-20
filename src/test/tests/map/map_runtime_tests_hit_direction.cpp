#include "map_runtime_tests_common.h"

#include "data/enums/status_effect.h"
#include <catch2/catch_test_macros.hpp>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

namespace
{

constexpr std::uint32_t kPlayerSessionId = 0x100U;
constexpr std::uint32_t kMobActorId      = 0x903U;
constexpr std::uint16_t kSwingDamage     = 300U;
constexpr std::uint32_t kSpikesDamage    = 40U;

// Answers a mob swing with one fixed damage row and records the dispatch the
// Lua damage model would have seen, including the hit direction its parry and
// block rear exemption reads.
class DirectionRecordingRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    [[nodiscard]] bahamut::map::DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t                       fullStatusId,
        const bahamut::map::StatusEffect&   effect,
        const bahamut::map::DamageTakenHit& hit) override
    {
        return damageTakenHooks.Run(fullStatusId, effect, hit);
    }

    ProductionDamageTakenHooks damageTakenHooks;

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override
    {
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.character.has_value() ? session.character->id : 0U;
        status.zoneId      = zoneId;
        status.zoneName    = std::string(zoneName);
        status.executed    = true;
        return status;
    }

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireMobBattleCommand(
        const bahamut::map::MobState&                   mob,
        std::uint32_t                                   zoneId,
        std::string_view                                zoneName,
        const bahamut::map::BattleCommandRequest&       request,
        const bahamut::map::BattleCommandDispatchStats& dispatchStats) override
    {
        dispatched.push_back(dispatchStats);

        bahamut::map::MapLuaRuntimeStatus status;
        status.hook         = bahamut::map::MapLuaHookKind::BattleCommand;
        status.characterId  = mob.actorId;
        status.zoneId       = zoneId;
        status.zoneName     = std::string(zoneName);
        status.functionName = "onMobBattleCommand";
        status.executed     = true;
        bahamut::map::MapLuaRuntimeAction action;
        action.kind          = bahamut::map::MapLuaRuntimeActionKind::PushActionResult;
        action.targetActorId = request.targetActorId;
        action.actionAmount  = kSwingDamage;
        status.runtimeActions.push_back(std::move(action));
        return status;
    }

    std::vector<bahamut::map::BattleCommandDispatchStats> dispatched;
};

struct SwingOutcome
{
    std::uint8_t  dispatchedDirection = 0U;
    std::uint32_t hpBefore            = 0U;
    std::uint32_t hpAfter             = 0U;
};

// One mob auto-attack on a player at the origin facing +z, with the mob at
// (0, 0, mobZ). Dread Spike nullifies a physical hit from any side, so the
// dispatched direction is what tells the sides apart.
[[nodiscard]] SwingOutcome SwingFrom(double mobZ)
{
    PrimedMapRuntime<DirectionRecordingRuntime> primed(MakeCharacter());
    auto& [characterFixture, zoneRegistry, luaRuntime, runtime] = primed;

    bahamut::map::MapSession* player = runtime.Sessions().GetSession(kPlayerSessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp             = 2000;
    player->character->parameters.hpMax          = 2000;
    player->character->parameters.mainSkillLevel = 30;
    player->character->position                  = { 0.000, 0.000, 0.000, 0.000 };
    bahamut::map::StatusEffect dread;
    dread.id = bahamut::map::ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::DreadSpike));
    player->statusEffects.Add(dread);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(kMobActorId);
    mob.actorId                 = kMobActorId;
    mob.classId                 = 2201407;
    mob.zoneId                  = 23001;
    mob.level                   = 30;
    mob.hpMax                   = 5000;
    mob.hp                      = 5000;
    mob.position                = { 0.000, 0.000, mobZ, 0.000 };
    mob.homePosition            = mob.position;
    mob.combatDelayMs           = 4200U;
    mob.currentAIState          = bahamut::map::MobAIState::Engaged;
    mob.enmity.AddEnmity(kPlayerSessionId, 100.0);
    mob.lastTickMillis = 2900;

    SwingOutcome outcome;
    outcome.hpBefore                          = player->character->parameters.hp;
    const bahamut::map::MapMobTickResult tick = runtime.TickMobAt(kMobActorId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(luaRuntime.dispatched.size() == 1U);

    outcome.dispatchedDirection = luaRuntime.dispatched.front().hitDirection;
    outcome.hpAfter             = player->character->parameters.hp;
    return outcome;
}

struct SpikesOutcome
{
    std::uint32_t hpBefore = 0U;
    std::uint32_t hpAfter  = 0U;
};

// A player at the origin facing +z strikes a mob with Spikes standing at
// (0, 0, mobZ). The Spikes return hit comes from the mob's side of the
// player; Dread Spike nullifies it from any side.
[[nodiscard]] SpikesOutcome SpikesReturnFrom(double mobZ)
{
    PrimedMapRuntime<DirectionRecordingRuntime> primed(MakeCharacter());
    bahamut::map::MapRuntime&                   runtime = primed.runtime;

    bahamut::map::MapSession* player = runtime.Sessions().GetSession(kPlayerSessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp             = 2000;
    player->character->parameters.hpMax          = 2000;
    player->character->parameters.mainSkillLevel = 30;
    player->character->position                  = { 0.000, 0.000, 0.000, 0.000 };
    bahamut::map::StatusEffect dread;
    dread.id = bahamut::map::ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::DreadSpike));
    player->statusEffects.Add(dread);

    bahamut::map::MobState& mob = runtime.Mobs().GetOrCreate(kMobActorId);
    mob.actorId                 = kMobActorId;
    mob.classId                 = 2201407;
    mob.zoneId                  = 23001;
    mob.level                   = 30;
    mob.hpMax                   = 5000;
    mob.hp                      = 5000;
    mob.position                = { 0.000, 0.000, mobZ, 0.000 };
    mob.homePosition            = mob.position;
    mob.mobModifiers[52U]       = static_cast<std::int32_t>(kSpikesDamage);

    SpikesOutcome outcome;
    outcome.hpBefore = player->character->parameters.hp;
    // The player's blow lands on the mob's front, so the mob retaliates.
    const bahamut::map::MapMobDamageResult hit =
        runtime.DamageMob(kMobActorId, player->character->id, 100U, bahamut::map::DamageActionType::AutoAttack, false, 1U);
    REQUIRE(hit.actualDamageTaken == 100U);

    outcome.hpAfter = player->character->parameters.hp;
    return outcome;
}

} // namespace

TEST_CASE("A mob swing from in front of a player carries the front hit direction", "[map][mob][hit-direction][map-runtime-hit-direction]")
{
    const SwingOutcome outcome = SwingFrom(2.0);

    CHECK(outcome.dispatchedDirection == 1U);
    // Dread Spike nullifies the front hit, so the swing costs no HP.
    CHECK(outcome.hpAfter == outcome.hpBefore);
}

TEST_CASE("A mob swing from behind a player carries the rear hit direction", "[map][mob][hit-direction][map-runtime-hit-direction]")
{
    const SwingOutcome outcome = SwingFrom(-2.0);

    // Direction 4 is the bit the Lua parry and block roll skips. Dread Spike
    // still nullifies the rear hit.
    CHECK(outcome.dispatchedDirection == 4U);
    CHECK(outcome.hpAfter == outcome.hpBefore);
}

TEST_CASE("A mob's Spikes return hit on a player in front of it is nullified by Dread Spike", "[map][mob][hit-direction][map-runtime-hit-direction]")
{
    const SpikesOutcome outcome = SpikesReturnFrom(2.0);

    // Dread Spike nullifies the front return hit.
    CHECK(outcome.hpAfter == outcome.hpBefore);
}

TEST_CASE("A mob's Spikes return hit on a player facing away is still nullified by Dread Spike", "[map][mob][hit-direction][map-runtime-hit-direction]")
{
    const SpikesOutcome outcome = SpikesReturnFrom(-2.0);

    // Direction does not gate Dread Spike, so the rear return hit costs no HP.
    CHECK(outcome.hpAfter == outcome.hpBefore);
}
