#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>

#include "ability.h"
#include "battle/battle_command_registry.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_command_target_policy.h"
#include "battle/battle_entity.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "mobskill.h"
#include "spell.h"
#include "weapon_skill.h"

namespace
{

TEST_CASE("Battle target policy resolves Second Wind to Self", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 31U;
    spec.validTarget = 16415U;
    const auto policy =
        bahamut::map::ResolveBattleCommandTargetPolicy(spec);
    BAHAMUT_REQUIRE(policy == bahamut::map::BattleCommandTargetPolicy::Self, "Second Wind (main_target 31) should resolve Self");
}

TEST_CASE("Battle target policy resolves Cure to FriendlyAlive", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 53U;
    spec.validTarget = 16393U;
    const auto policy =
        bahamut::map::ResolveBattleCommandTargetPolicy(spec);
    BAHAMUT_REQUIRE(policy == bahamut::map::BattleCommandTargetPolicy::FriendlyAlive, "Cure (valid_target party bits) should resolve FriendlyAlive");
}

TEST_CASE("Battle target policy resolves Raise to FriendlyKO", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 12340U;
    spec.validTarget = 28724U;
    const auto policy =
        bahamut::map::ResolveBattleCommandTargetPolicy(spec);
    BAHAMUT_REQUIRE(policy == bahamut::map::BattleCommandTargetPolicy::FriendlyKO, "Raise should resolve FriendlyKO");
}

TEST_CASE("Battle target policy defaults Fast Blade to HostileAlive", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget = 768U;
    const auto policy =
        bahamut::map::ResolveBattleCommandTargetPolicy(spec);
    BAHAMUT_REQUIRE(policy == bahamut::map::BattleCommandTargetPolicy::HostileAlive, "Fast Blade should default to HostileAlive");
}

TEST_CASE("Battle target policy fans a song out to allies", "[map][battle-target-policy]")
{
    // Ballad of Magi: self-cast circle, valid self/party/party-only/ally.
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 31U;
    spec.validTarget = 0x403DU;
    spec.aoeType     = 1U;
    spec.aoeTarget   = 1U;
    spec.aoeRange    = 20U;
    BAHAMUT_REQUIRE(bahamut::map::ResolveBattleCommandTargetPolicy(spec) ==
                        bahamut::map::BattleCommandTargetPolicy::Self,
                    "a song resolves against the caster");
    BAHAMUT_REQUIRE(bahamut::map::IsFriendlyAoe(spec), "a song's circle reaches allies");
}

TEST_CASE("Battle target policy keeps a self circle with enemy bits hostile", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 31U;
    spec.validTarget = 0x0301U;
    spec.aoeType     = 1U;
    spec.aoeTarget   = 1U;
    spec.aoeRange    = 8U;
    BAHAMUT_REQUIRE(!bahamut::map::IsFriendlyAoe(spec), "a self circle that names enemies hits enemies");
}

TEST_CASE("Battle target policy treats the Protect circle as a friendly AoE", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 53U;
    spec.validTarget = 0xC035U;
    spec.aoeType     = 1U;
    spec.aoeRange    = 20U;
    BAHAMUT_REQUIRE(bahamut::map::IsFriendlyAoe(spec), "Protect's circle reaches allies");
}

TEST_CASE("Battle target policy keeps main target 31 on the caster unless the action declares a policy", "[map][battle-target-policy]")
{
    // Benediction's catalog row: main_target 31, party valid targets, a circle.
    bahamut::map::BattleCommandSpec spec;
    spec.mainTarget  = 31U;
    spec.validTarget = 16445U;
    spec.aoeType     = 1U;
    spec.aoeRange    = 20U;
    BAHAMUT_REQUIRE(bahamut::map::ResolveBattleCommandTargetPolicy(spec) == bahamut::map::BattleCommandTargetPolicy::Self, "an undeclared self-target row should resolve Self");
    spec.targetPolicy = bahamut::map::BattleCommandTargetPolicy::FriendlyAlive;
    BAHAMUT_REQUIRE(bahamut::map::ResolveBattleCommandTargetPolicy(spec) == bahamut::map::BattleCommandTargetPolicy::FriendlyAlive, "a declared policy should win over main_target 31");
    BAHAMUT_REQUIRE(bahamut::map::IsFriendlyAoe(spec), "a declared friendly policy should fan the circle out to allies");
}

TEST_CASE("Leaf scripts declare the action metadata the native catalog reads", "[map][battle-target-policy][action-metadata]")
{
    using namespace bahamut::map;

    // Each row covers one declared field: a target policy that overrides a self-target row, a
    // corpse policy, an AoE relation, area conversion, weapon-timed recast and own-class MP.
    struct Declared
    {
        std::optional<BattleCommandTargetPolicy> targetPolicy;
        AoeRelation                              aoeRelation              = AoeRelation::Hostile;
        bool                                     areaConversion           = false;
        bool                                     recastFollowsWeaponDelay = false;
        bool                                     ownClassScaledMp         = false;
    };

    const std::map<std::uint32_t, Declared> expected = {
        { 27345U, { BattleCommandTargetPolicy::Self } },
        { 27349U, { BattleCommandTargetPolicy::FriendlyKO } },
        { 23061U, { BattleCommandTargetPolicy::Self } },
        { 23092U, { BattleCommandTargetPolicy::Self } },
        { 23224U, { std::nullopt, AoeRelation::AllCombatants } },
        { 27346U, { BattleCommandTargetPolicy::FriendlyAlive, AoeRelation::Hostile, true } },
        { 27347U, { std::nullopt, AoeRelation::Hostile, true } },
        { 27358U, { BattleCommandTargetPolicy::FriendlyAlive, AoeRelation::Hostile, true } },
        { 27100U, { BattleCommandTargetPolicy::Self } },
        { 29027U, { BattleCommandTargetPolicy::Self } },
        { 27357U, { std::nullopt, AoeRelation::Hostile, true } },
        { 27350U, { std::nullopt, AoeRelation::Hostile, true } },
        { 27307U, { std::nullopt, AoeRelation::Hostile, true } },
        { 27259U, { std::nullopt, AoeRelation::Hostile, false, true } },
        { 27222U, { std::nullopt, AoeRelation::Hostile, false, false, true } },
    };
    std::map<std::uint32_t, BattleCommandSpec> specs;
    const auto                                 collect = [&specs](const auto& rows)
    {
        for (const auto& row : rows)
        {
            specs[row.id] = row.battle;
        }
    };
    collect(LoadAbilitiesList());
    collect(LoadSpellList());
    collect(LoadWeaponSkillsList());
    collect(LoadMobSkillsList());
    for (const auto& entry : specs)
    {
        const std::uint32_t      id   = entry.first;
        const BattleCommandSpec& spec = entry.second;
        CAPTURE(id);
        const auto     found = expected.find(id);
        const Declared want  = found == expected.end() ? Declared{} : found->second;
        CHECK(spec.targetPolicy == want.targetPolicy);
        CHECK(spec.aoeRelation == want.aoeRelation);
        CHECK(spec.areaConversion == want.areaConversion);
        CHECK(spec.recastFollowsWeaponDelay == want.recastFollowsWeaponDelay);
        CHECK(spec.ownClassScaledMp == want.ownClassScaledMp);
    }
    for (const auto& entry : expected)
    {
        CAPTURE(entry.first);
        CHECK(specs.contains(entry.first));
    }
}

TEST_CASE("Starter registry specs carry the declared metadata when no database row loads", "[map][battle-target-policy][action-metadata]")
{
    using namespace bahamut::map;
    // The starter specs hold only a route and a type, so the leaf declarations decide the policy.
    const BattleCommandRegistry registry = MakeStarterBattleCommandRegistry();
    const auto                  policyOf = [&registry](std::uint32_t id)
    {
        const auto spec = registry.Lookup(id);
        REQUIRE(spec.has_value());
        return ResolveBattleCommandTargetPolicy(*spec);
    };
    CHECK(policyOf(27100U) == BattleCommandTargetPolicy::Self);
    CHECK(policyOf(27346U) == BattleCommandTargetPolicy::FriendlyAlive);
    CHECK(policyOf(27358U) == BattleCommandTargetPolicy::FriendlyAlive);
    CHECK(policyOf(27345U) == BattleCommandTargetPolicy::Self);
    CHECK(policyOf(27349U) == BattleCommandTargetPolicy::FriendlyKO);
    CHECK(policyOf(27150U) == BattleCommandTargetPolicy::HostileAlive);
    CHECK(registry.Lookup(27346U)->areaConversion);
}

TEST_CASE("Hostile mob spell leaves leave the shared spell catalog unchanged", "[map][battle-target-policy][action-metadata]")
{
    using namespace bahamut::map;
    // The Absorb spells keep their shared leaves. The rest are hostile mob only.
    const std::map<std::uint32_t, std::string_view> shared = {
        { 28645U, "actions/spells/absorb_atk" },
        { 28651U, "actions/spells/absorb_acc" },
        { 28654U, "actions/spells/absorb_eva" },
    };
    const std::map<std::uint32_t, std::string_view> mobOnly = {
        { 28593U, "actions/spells/scourge_ii" },
        { 28622U, "actions/spells/shadowsear" },
        { 28630U, "actions/spells/slow" },
        { 28632U, "actions/spells/gravity" },
        { 28634U, "actions/spells/bind" },
        { 28636U, "actions/spells/silence" },
        { 28638U, "actions/spells/paralyze" },
        { 28640U, "actions/spells/blind" },
        { 28663U, "actions/spells/siphon_tp" },
        { 28933U, "actions/spells/fire_ii" },
        { 28938U, "actions/spells/blizzard_ii" },
        { 28953U, "actions/spells/thunder_ii" },
        { 28963U, "actions/spells/burn_ii" },
        { 28967U, "actions/spells/frost_ii" },
        { 28978U, "actions/spells/shock" },
        { 28979U, "actions/spells/shock_ii" },
    };
    std::map<std::uint32_t, BattleCommandSpec> specs;
    for (const auto& row : LoadSpellList())
    {
        specs[row.id] = row.battle;
    }
    const BattleCommandRegistry declared = MakeDeclaredBattleCommandRegistry();
    for (const auto& [id, route] : shared)
    {
        CAPTURE(id);
        REQUIRE(specs.contains(id));
        CHECK(specs.at(id).scriptName == route);
        CHECK_FALSE(specs.at(id).targetPolicy.has_value());
        // Main target 31 keeps a player's cast on the caster.
        CHECK(ResolveBattleCommandTargetPolicy(specs.at(id)) == BattleCommandTargetPolicy::Self);
        CHECK(FindHostileMobSpellScript(id) == route);
    }
    for (const auto& [id, route] : mobOnly)
    {
        CAPTURE(id);
        REQUIRE(specs.contains(id));
        CHECK(specs.at(id).scriptName.empty());
        CHECK_FALSE(specs.at(id).targetPolicy.has_value());
        // Shock carries its raw row potency of 50.
        CHECK(specs.at(id).basePotency == (id == 28978U ? 50U : 100U));
        CHECK_FALSE(declared.IsRegistered(id));
        CHECK(FindHostileMobSpellScript(id) == route);
    }
    CHECK(ResolveBattleCommandTargetPolicy(specs.at(28634U)) == BattleCommandTargetPolicy::HostileAlive);
    CHECK(ResolveBattleCommandTargetPolicy(specs.at(28933U)) == BattleCommandTargetPolicy::Self);
    CHECK(FindHostileMobSpellScript(27310U).empty());
}

TEST_CASE("Battle command state machine applies a per-command cast duration", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::Magic;
    request.commandId   = 27346U;
    if (machine.QueueWithTimings(request, 0U, 2000U, 1000U, 1250U) !=
        bahamut::map::BattleCommandQueueResult::Accepted)
    {
        BAHAMUT_REQUIRE(false, "QueueWithTimings should accept when idle");
    }
    BAHAMUT_REQUIRE(machine.CastDurationMs() == 2000U, "per-command cast should set the cast duration");
    // Before cast end: no transitions.
    const auto early = machine.UpdateWithTransitions(1999U);
    BAHAMUT_REQUIRE((!early.Any() && machine.CurrentState() == bahamut::map::BattleCommandState::Casting), "tick before cast end should stay Casting with no transitions");
    BAHAMUT_REQUIRE(true, "per-command cast timing held");
}

TEST_CASE("Battle command state machine resolves a large time jump once", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId   = 27150U;
    static_cast<void>(machine.QueueWithTimings(request, 0U, 0U, 1500U, 1250U));
    // Animate 1500 + recast 1250 = 2750 to Idle. One large jump crosses
    // Animating->Recasting->Idle; actionDue must still fire exactly once.
    const auto jumped = machine.UpdateWithTransitions(10000U);
    BAHAMUT_REQUIRE(jumped.actionDue, "large jump should still report actionDue");
    BAHAMUT_REQUIRE(machine.CurrentState() == bahamut::map::BattleCommandState::Idle, "large jump should end Idle");
}

TEST_CASE("Force cast prefers a nonzero override and scales by a nonzero multiplier", "[map][battle-target-policy]")
{
    using bahamut::map::ApplyForceCast;
    BAHAMUT_REQUIRE(ApplyForceCast(2000U, 500U, 0.5) == 500U, "nonzero override should win over the multiplier");
    BAHAMUT_REQUIRE(ApplyForceCast(2000U, 0U, 0.5) == 1000U, "nonzero multiplier should scale the base");
    BAHAMUT_REQUIRE(ApplyForceCast(2000U, 0U, 1.0) == 2000U, "unit multiplier should pass the base through");
    BAHAMUT_REQUIRE(ApplyForceCast(2000U, 0U, 0.0) == 2000U, "zero multiplier should leave the base alone");
}

TEST_CASE("Queue with timings honors a catalog animate override", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId   = 27150U;
    if (machine.QueueWithTimings(request, 0U, 0U, 777U, 1250U) !=
        bahamut::map::BattleCommandQueueResult::Accepted)
    {
        BAHAMUT_REQUIRE(false, "QueueWithTimings should accept when idle");
    }
    // Animate override 777: not yet done at 776, done at 777.
    static_cast<void>(machine.UpdateWithTransitions(776U));
    BAHAMUT_REQUIRE(machine.CurrentState() == bahamut::map::BattleCommandState::Animating, "catalog animate override should still be Animating at 776");
    const auto done = machine.UpdateWithTransitions(777U);
    BAHAMUT_REQUIRE(done.actionDue, "catalog animate override should fire actionDue at 777");
}

} // namespace

TEST_CASE("Weapon draw gate holds resolution until the draw completes", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId   = 27150U;
    static_cast<void>(machine.QueueWithTimings(request, 0U, 0U, 1500U, 1250U));
    machine.SetWeaponDrawReadyAt(750U);
    // Draw window open: no transitions fire even though time advances.
    const auto held = machine.UpdateWithTransitions(749U);
    BAHAMUT_REQUIRE((!held.Any() && machine.CurrentState() == bahamut::map::BattleCommandState::Animating), "resolution should hold inside the draw window");
    // Animate ends at 1500; the window shut at 750, so this fires actionDue.
    const auto released = machine.UpdateWithTransitions(1600U);
    BAHAMUT_REQUIRE(released.actionDue, "resolution should fire once the draw completes");
}

TEST_CASE("Immediate resolve respects the weapon draw gate", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::WeaponSkill;
    request.commandId   = 27150U;
    static_cast<void>(machine.QueueWithTimings(request, 0U, 0U, 1500U, 1250U));
    machine.SetWeaponDrawReadyAt(750U);
    // The press-time fast-forward must not jump the draw window.
    BAHAMUT_REQUIRE((!machine.ResolveAnimatingImmediately(0U) && machine.CurrentState() == bahamut::map::BattleCommandState::Animating), "immediate resolve should hold inside the draw window");
    BAHAMUT_REQUIRE(!machine.UpdateWithTransitions(749U).Any(), "nothing fires before the draw completes");
    // Resolution follows the draw, not the full animate window.
    BAHAMUT_REQUIRE(machine.UpdateWithTransitions(750U).actionDue, "resolution should fire when the draw completes");
}

TEST_CASE("Auto-attack hold keeps the latest deadline", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    machine.HoldAutoAttack(3000U);
    machine.HoldAutoAttack(1000U);
    BAHAMUT_REQUIRE((machine.AutoAttackHeld(2999U) && !machine.AutoAttackHeld(3000U)), "auto-attack hold keeps the latest deadline");
}

TEST_CASE("Facing target cone includes targets ahead and at the widest swing angle", "[map][battle-target-policy]")
{
    bahamut::map::CharacterPosition source;
    source.rotation = 0.0F; // facing +Z
    bahamut::map::CharacterPosition ahead;
    ahead.z = 3.0F;
    bahamut::map::CharacterPosition side;
    side.x = 3.0F;
    side.z = 0.5F;
    bahamut::map::CharacterPosition behind;
    behind.z = -3.0F;
    bahamut::map::CharacterPosition wideRetailHit; // 76.5 degrees off still swung [RCAP]
    wideRetailHit.x                        = 3.0F * std::sin(1.335);
    wideRetailHit.z                        = 3.0F * std::cos(1.335);
    bahamut::map::CharacterPosition turned = source;
    turned.rotation                        = 3.14159265F; // facing -Z
    BAHAMUT_REQUIRE(bahamut::map::battle::IsFacingTarget(source, ahead), "target ahead is in front");
    BAHAMUT_REQUIRE(bahamut::map::battle::IsFacingTarget(source, side), "target at 80 degrees is in front");
    BAHAMUT_REQUIRE(bahamut::map::battle::IsFacingTarget(source, wideRetailHit), "retail's widest swing angle is in front");
    BAHAMUT_REQUIRE(!bahamut::map::battle::IsFacingTarget(source, behind), "target behind is not in front");
    BAHAMUT_REQUIRE(bahamut::map::battle::IsFacingTarget(turned, behind), "turning around faces the target");
}

TEST_CASE("Weapon draw gate clears on cancel", "[map][battle-target-policy]")
{
    bahamut::map::BattleCommandStateMachine machine;
    bahamut::map::BattleCommandRequest      request;
    request.commandType = bahamut::map::BattleCommandType::Ability;
    request.commandId   = 27100U;
    static_cast<void>(machine.QueueWithTimings(request, 0U, 0U, 2000U, 1250U));
    machine.SetWeaponDrawReadyAt(750U);
    machine.Cancel(100U);
    BAHAMUT_REQUIRE(machine.CurrentState() == bahamut::map::BattleCommandState::Idle, "cancel should clear a pending draw gate");
}

TEST_CASE("Player execution readiness is separate from visual recovery", "[map][battle][pending-input][battle-target-policy]")
{
    using namespace bahamut::map;
    BattleCommandStateMachine machine;
    BattleCommandRequest      first;
    first.commandType = BattleCommandType::Magic;
    first.commandId   = 27313U;
    REQUIRE(machine.QueuePlayerCommandWithTimings(first, 1000U, 2000U, 1000U, 1250U) ==
            BattleCommandQueueResult::Accepted);
    const auto epoch = machine.ExecutionEpoch();
    REQUIRE(machine.UpdateWithTransitions(3000U).castCompleted);
    REQUIRE(machine.BeginResolution(epoch));
    CHECK(machine.IsExecuting());
    CHECK(machine.CurrentState() == BattleCommandState::Animating);
    for (const auto type : { BattleCommandType::Ability, BattleCommandType::Magic, BattleCommandType::WeaponSkill })
    {
        PendingPlayerBattleCommand input;
        input.commandId   = 27355U;
        input.commandType = type;
        REQUIRE(machine.ReplacePendingPlayerCommand(input));
    }
    machine.EndResolution(epoch);
    CHECK_FALSE(machine.IsExecuting());
    CHECK(machine.IsBusy());
    REQUIRE(machine.BeginPendingDrain());
    const auto input = machine.TakePendingPlayerCommand();
    REQUIRE(input.has_value());
    CHECK(input->commandType == BattleCommandType::WeaponSkill);
    CHECK_FALSE(machine.HasPendingPlayerCommand());
    CHECK_FALSE(machine.BeginPendingDrain());
    BattleCommandRequest next;
    next.commandType = input->commandType;
    next.commandId   = input->commandId;
    REQUIRE(machine.QueuePlayerCommandWithTimings(next, 3000U, 0U, 1500U, 1250U) ==
            BattleCommandQueueResult::Accepted);
    const auto nextEpoch = machine.ExecutionEpoch();
    CHECK(nextEpoch != epoch);
    REQUIRE(machine.BeginResolution(nextEpoch));
    PendingPlayerBattleCommand waiting;
    waiting.commandType = BattleCommandType::Magic;
    REQUIRE(machine.ReplacePendingPlayerCommand(waiting));
    machine.Interrupt(3001U);
    CHECK_FALSE(machine.HasPendingPlayerCommand());
    CHECK(machine.IsExecuting());
    machine.EndResolution(nextEpoch);
    CHECK_FALSE(machine.IsExecuting());
    machine.EndPendingDrain();
    CHECK(machine.CurrentState() == BattleCommandState::Idle);
}
