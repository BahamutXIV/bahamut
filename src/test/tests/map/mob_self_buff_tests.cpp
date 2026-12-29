#include "actor/status_effect_catalog.h"
#include "battle/combat_status.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "mob/mob_skill_list.h"
#include "mobskill.h"
#include "zone/zone_in.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <vector>

namespace luaFixtures = bahamut::test::map_lua_runtime;

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kBuffPlayerId = 0x100U;
constexpr std::uint32_t kBuffMobId    = 0x902U;
constexpr std::uint32_t kMobBerserkId = 223160U;

// Records the weapon multiplier every mob dispatch prices its damage with.
class MultiplierRuntime final : public IMapLuaRuntime
{
public:
    MapLuaRuntimeStatus CallPlayerHook(
        MapLuaHookKind hook, MapSession& session, std::uint32_t zoneId, std::string_view) override
    {
        MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.ActorId();
        status.zoneId      = zoneId;
        status.executed    = true;
        return status;
    }

    MapLuaRuntimeStatus FireMobBattleCommand(
        const MobState& source, std::uint32_t zoneId, std::string_view, const BattleCommandRequest& request, const BattleCommandDispatchStats& stats) override
    {
        multipliers.push_back(stats.sourceCombatDamageMultiplier);
        MapLuaRuntimeStatus status;
        status.hook        = MapLuaHookKind::BattleCommand;
        status.characterId = source.actorId;
        status.zoneId      = zoneId;
        status.executed    = true;
        MapLuaRuntimeAction action;
        action.kind          = MapLuaRuntimeActionKind::PushActionResult;
        action.targetActorId = request.targetActorId;
        action.actionAmount  = 1U;
        status.runtimeActions.push_back(action);
        return status;
    }

    std::vector<double> multipliers;
};

} // namespace

TEST_CASE("A monster's Berserk raises its swing Attack by 30 percent until it ends", "[map][mob][status][mob-self-buff]")
{
    bahamut::test::TestChar character = bahamut::test::TestChar::Create(MakeCharacter());
    ZoneRegistry            zones     = MakeZoneRegistry();
    MultiplierRuntime       lua;
    SeededMapRuntime        runtime{ zones, lua };
    auto                    catalog = LoadStatusEffectCatalog();
    REQUIRE(catalog.Succeeded());
    // Bit 0 is LOSE_ON_DEATH and bit 3 is LOSE_ON_DISPEL.
    CHECK((catalog.catalog.FindFlags(kMobBerserkId) & 9U) == 9U);
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(kBuffPlayerId);
    REQUIRE(player != nullptr);
    player->character->parameters.hp = player->character->parameters.hpMax = 20000U;

    MobState& mob = runtime.Mobs().GetOrCreate(kBuffMobId);
    mob.actorId   = kBuffMobId;
    mob.zoneId    = player->zoneId;
    mob.level     = 30;
    mob.hp = mob.hpMax = 5000;
    mob.position = mob.homePosition = { 2.0, 0.0, 0.0, 0.0 };
    mob.combatDelayMs               = 4200U;
    mob.combatDamageMultiplier      = 2.0;
    mob.isHostile                   = true;
    mob.currentAIState              = MobAIState::Engaged;
    mob.enmity.AddEnmity(kBuffPlayerId, 100.0);
    mob.lastTickMillis = 2900;

    const auto swing = [&](const std::uint64_t nowMillis)
    {
        const std::size_t before = lua.multipliers.size();
        REQUIRE(runtime.TickMobAt(kBuffMobId, nowMillis).Succeeded());
        REQUIRE(lua.multipliers.size() == before + 1U);
        return lua.multipliers.back();
    };
    const auto hold = [&](const std::uint64_t appliedAt, const std::uint32_t durationMs)
    {
        StatusEffect effect;
        effect.id         = ToEffectId(kMobBerserkId);
        effect.appliedAt  = appliedAt;
        effect.durationMs = durationMs;
        mob.statusEffects.Add(effect);
    };

    CHECK(swing(4200U) == 2.0);
    hold(4300U, 30000U);
    CHECK(swing(8400U) == Catch::Approx(2.6));
    hold(8500U, 30000U);
    CHECK(swing(12600U) == Catch::Approx(2.6));
    REQUIRE(mob.statusEffects.Remove(ToEffectId(kMobBerserkId)));
    CHECK(swing(16800U) == 2.0);
    hold(17000U, 1000U);
    CHECK(swing(21000U) == 2.0);
}

TEST_CASE("Rage of the Deep and Alpine Fury give the monster Berserk and hurt no one", "[map][lua][mob][status][mob-self-buff]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kActorId = 0x902U;
    constexpr std::uint32_t kBerserk = 223160U;
    const std::uint16_t     skillId  = GENERATE(std::uint16_t{ 23061 }, std::uint16_t{ 23092 });
    CAPTURE(skillId);

    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    auto                                                      statuses = LoadStatusEffectCatalog();
    REQUIRE(statuses.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(statuses.catalog));
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
    player->character->position                                            = { 3.0, 0.0, 0.0, 0.0 };
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());

    auto       rows  = LoadMobSkillsList();
    const auto skill = std::find_if(rows.begin(), rows.end(), [skillId](const MobSkill& row)
                                    {
                                        return row.id == skillId;
                                    });
    REQUIRE(skill != rows.end());
    REQUIRE(runtime.BattleCommands().Register(skillId, skill->battle));
    MobSkillListCatalog lists;
    lists.Add(5044U, skillId);
    runtime.SetMobSkillLists(std::move(lists));

    MobState& mob = runtime.Mobs().GetOrCreate(kActorId);
    mob.actorId   = kActorId;
    mob.zoneId    = player->zoneId;
    mob.level     = 30;
    mob.hp = mob.hpMax = 5000;
    mob.position = mob.homePosition = { 0.0, 0.0, 0.0, 0.0 };
    mob.isHostile                   = true;
    mob.skillListId                 = 5044U;
    mob.tp                          = 1000U;
    mob.combatDelayMs               = 100000U;
    mob.currentAIState              = MobAIState::Engaged;
    mob.activeBattleCommand.MarkAttacked(1000U);
    mob.enmity.AddEnmity(player->ActorId(), 100.0);

    REQUIRE(runtime.TickMobAt(kActorId, 1000U).Succeeded());
    REQUIRE(mob.activeSkillRequest);
    CHECK(mob.activeSkillRequest->targetActorId == kActorId);
    const auto resolved = runtime.TickMobAt(kActorId, mob.skillResolveMillis);
    REQUIRE(resolved.Succeeded());

    CHECK(player->character->parameters.hp == 20000U);
    CHECK(FindCombatStatus(player->statusEffects, kBerserk) == nullptr);
    const StatusEffect* held = FindCombatStatus(mob.statusEffects, kBerserk);
    REQUIRE(held != nullptr);
    CHECK(held->durationMs == 30000U);

    std::size_t results = 0;
    for (const auto& packet : resolved.clientSends)
    {
        using namespace bahamut::protocol::map;
        if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) ||
            ReadUInt16At(packet.payload, kCommandResultCommandIdOffset) != skillId ||
            ReadUInt32At(packet.payload, kCommandResultCountOffset) != 1U ||
            ReadUInt16At(packet.payload, kCommandResultX01TextIdOffset) != 30328U)
        {
            continue;
        }
        ++results;
        CHECK(ReadUInt32At(packet.payload, kCommandResultX01TargetIdOffset) == kActorId);
        CHECK(ReadUInt32At(packet.payload, kCommandResultX01EffectIdOffset) == (0x20000000U | kBerserk));
        CHECK(ReadUInt16At(packet.payload, kCommandResultX01AmountOffset) == 0U);
    }
    CHECK(results == 1U);
}

TEST_CASE("A monster's Berserk raises its weaponskill Attack by 30 percent", "[map][mob][status][mob-self-buff]")
{
    constexpr std::uint16_t kSkillId = 23285U;
    const bool              held     = GENERATE(false, true);
    CAPTURE(held);

    bahamut::test::TestChar character = bahamut::test::TestChar::Create(MakeCharacter());
    ZoneRegistry            zones     = MakeZoneRegistry();
    MultiplierRuntime       lua;
    SeededMapRuntime        runtime{ zones, lua };
    PrimeLoggedInRuntime(runtime);
    auto* player = runtime.Sessions().GetSession(kBuffPlayerId);
    REQUIRE(player != nullptr);
    player->character->parameters.hp = player->character->parameters.hpMax = 20000U;

    BattleCommandSpec spec;
    spec.commandType = BattleCommandType::WeaponSkill;
    spec.scriptName  = "actions/mobskills/default";
    spec.range       = 20U;
    spec.rangeHeight = 10U;
    spec.actionType  = 1U;
    spec.animationId = 0x13004000U;
    REQUIRE(runtime.BattleCommands().Register(kSkillId, spec));
    MobSkillListCatalog lists;
    lists.Add(5044U, kSkillId);
    runtime.SetMobSkillLists(std::move(lists));

    MobState& mob = runtime.Mobs().GetOrCreate(kBuffMobId);
    mob.actorId   = kBuffMobId;
    mob.zoneId    = player->zoneId;
    mob.level     = 30;
    mob.hp = mob.hpMax = 5000;
    mob.position = mob.homePosition = { 2.0, 0.0, 0.0, 0.0 };
    mob.combatDelayMs               = 100000U;
    mob.combatDamageMultiplier      = 2.0;
    mob.isHostile                   = true;
    mob.skillListId                 = 5044U;
    mob.tp                          = 1000U;
    mob.currentAIState              = MobAIState::Engaged;
    mob.activeBattleCommand.MarkAttacked(1000U);
    mob.enmity.AddEnmity(kBuffPlayerId, 100.0);
    if (held)
    {
        StatusEffect effect;
        effect.id         = ToEffectId(kMobBerserkId);
        effect.appliedAt  = 500U;
        effect.durationMs = 30000U;
        mob.statusEffects.Add(effect);
    }

    REQUIRE(runtime.TickMobAt(kBuffMobId, 1000U).Succeeded());
    REQUIRE(mob.activeSkillRequest);
    REQUIRE(runtime.TickMobAt(kBuffMobId, mob.skillResolveMillis).Succeeded());
    REQUIRE(lua.multipliers.size() == 1U);
    CHECK(lua.multipliers.back() == Catch::Approx(held ? 2.6 : 2.0));
}

TEST_CASE("The runagate imps fail Impish Incantations with the client's line", "[map][lua][mob][mob-self-buff]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kActorId = 0x902U;
    constexpr std::uint16_t kSkillId = 23116U;
    const bool              duty     = GENERATE(true, false);
    CAPTURE(duty);

    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
    player->character->position                                            = { 3.0, 0.0, 0.0, 0.0 };
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());

    auto       rows  = LoadMobSkillsList();
    const auto skill = std::find_if(rows.begin(), rows.end(), [](const MobSkill& row)
                                    {
                                        return row.id == kSkillId;
                                    });
    REQUIRE(skill != rows.end());
    REQUIRE(runtime.BattleCommands().Register(kSkillId, skill->battle));
    MobSkillListCatalog lists;
    lists.Add(99U, kSkillId);
    runtime.SetMobSkillLists(std::move(lists));

    MobState& mob = runtime.Mobs().GetOrCreate(kActorId);
    mob.actorId   = kActorId;
    mob.zoneId    = player->zoneId;
    mob.level     = 35;
    mob.hp = mob.hpMax = 4050;
    mob.battleNpcId    = duty ? 171905U : 0U;
    mob.position = mob.homePosition = { 0.0, 0.0, 0.0, 0.0 };
    mob.isHostile                   = true;
    mob.skillListId                 = 99U;
    mob.tp                          = 1000U;
    mob.combatDelayMs               = 100000U;
    mob.currentAIState              = MobAIState::Engaged;
    mob.activeBattleCommand.MarkAttacked(1000U);
    mob.enmity.AddEnmity(player->ActorId(), 100.0);

    REQUIRE(runtime.TickMobAt(kActorId, 1000U).Succeeded());
    REQUIRE(mob.activeSkillRequest);
    const auto resolved = runtime.TickMobAt(kActorId, mob.skillResolveMillis);
    REQUIRE(resolved.Succeeded());

    std::size_t failures = 0;
    for (const auto& packet : resolved.clientSends)
    {
        using namespace bahamut::protocol::map;
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01) &&
            ReadUInt16At(packet.payload, kCommandResultCommandIdOffset) == kSkillId &&
            ReadUInt16At(packet.payload, kCommandResultX01TextIdOffset) == 30208U)
        {
            ++failures;
            CHECK(ReadUInt32At(packet.payload, kCommandResultX01TargetIdOffset) == player->ActorId());
            CHECK(ReadUInt16At(packet.payload, kCommandResultX01AmountOffset) == 0U);
        }
    }
    // Outside the duty the same skill lands as before.
    CHECK(failures == (duty ? 1U : 0U));
    CHECK((player->character->parameters.hp == 20000U) == duty);
}
