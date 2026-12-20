#include "ability.h"
#include "actor/status_effect_catalog.h"
#include "battle/combat_status.h"
#include "command/command_acquisition.h"
#include "data/loader.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "map_static_data.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "protocol/game/s2c/command_results.h"
#include "spell.h"
#include "zone/zone_in.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>

namespace luaFixtures = bahamut::test::map_lua_runtime;

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kPlayerId        = 0x100U;
constexpr std::uint32_t kMissTextId      = 30311U;
constexpr std::uint32_t kHitTextId       = 30301U;
constexpr std::uint32_t kLossTextId      = 30331U;
constexpr std::uint32_t kDecoyId         = 223108U;
constexpr std::uint32_t kDecoy2Id        = 223238U;
constexpr std::uint32_t kStubMobId       = 0x902U;
constexpr std::uint16_t kStubHitAmount   = 688U;
constexpr std::uint16_t kStubSpellAmount = 24U;

struct Row
{
    std::uint32_t sourceActorId;
    std::uint16_t commandId;
    std::uint32_t targetActorId;
    std::uint16_t amount;
    std::uint16_t textId;
    std::uint32_t effectId;
};

std::vector<Row> ReadRows(const std::vector<bahamut::protocol::SubPacket>& packets)
{
    using namespace bahamut::protocol::map;
    std::vector<Row> rows;
    for (const auto& packet : packets)
    {
        const bool x01 = HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
        const bool x10 = HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX10);
        if (!x01 && !x10)
        {
            continue;
        }
        const auto count = ReadUInt32At(packet.payload, kCommandResultCountOffset);
        for (std::uint32_t i = 0U; i < count; ++i)
        {
            const auto targetOffset = x01 ? kCommandResultX01TargetIdOffset : kCommandResultX10TargetIdsOffset + i * 4U;
            const auto amountOffset = x01 ? kCommandResultX01AmountOffset : kCommandResultX10AmountsOffset + i * 2U;
            const auto textOffset   = x01 ? kCommandResultX01TextIdOffset : kCommandResultX10TextIdsOffset + i * 2U;
            const auto effectOffset = x01 ? kCommandResultX01EffectIdOffset : kCommandResultX10EffectIdsOffset + i * 4U;
            rows.push_back({ ReadUInt32At(packet.payload, kCommandResultSourceActorOffset),
                             ReadUInt16At(packet.payload, kCommandResultCommandIdOffset),
                             ReadUInt32At(packet.payload, targetOffset),
                             ReadUInt16At(packet.payload, amountOffset),
                             ReadUInt16At(packet.payload, textOffset),
                             ReadUInt32At(packet.payload, effectOffset) });
        }
    }
    return rows;
}

std::size_t CountRows(const std::vector<Row>& rows, const std::uint32_t target, const std::uint32_t text)
{
    return static_cast<std::size_t>(std::count_if(rows.begin(), rows.end(), [&](const Row& row)
                                                  {
                                                      return row.targetActorId == target && row.textId == text;
                                                  }));
}

bool HoldsCharacterStatus(const MapSession& session, const std::uint32_t statusId)
{
    return std::any_of(session.character->statusEffects.begin(), session.character->statusEffects.end(), [&](const auto& row)
                       {
                           return row.statusId == statusId;
                       });
}

bool Holds(const MapSession& session, const std::uint32_t statusId)
{
    return HoldsCharacterStatus(session, statusId) && FindCombatStatus(session.statusEffects, statusId) != nullptr;
}

// Records every mob dispatch and answers with one result row for the target:
// zero when the flag was honored, the configured damage otherwise.
class DecoyDispatchRuntime final : public IMapLuaRuntime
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
        dispatches.push_back(stats);
        if (duringDispatch)
        {
            duringDispatch();
        }
        MapLuaRuntimeStatus status;
        status.hook        = MapLuaHookKind::BattleCommand;
        status.characterId = source.actorId;
        status.zoneId      = zoneId;
        status.executed    = true;
        MapLuaRuntimeAction action;
        action.kind          = MapLuaRuntimeActionKind::PushActionResult;
        action.targetActorId = request.targetActorId;
        action.actionAmount  = stats.targetForcedMiss ? 0U : damage;
        status.runtimeActions.push_back(action);
        return status;
    }

    std::vector<BattleCommandDispatchStats> dispatches;
    std::uint16_t                           damage = kStubHitAmount;
    std::function<void()>                   duringDispatch;
};

struct StubFixture
{
    bahamut::test::TestChar character = bahamut::test::TestChar::Create(MakeCharacter());
    ZoneRegistry            zones     = MakeZoneRegistry();
    DecoyDispatchRuntime    lua;
    SeededMapRuntime        runtime{ zones, lua };
    MapSession*             player = nullptr;

    StubFixture()
    {
        auto catalog = LoadStatusEffectCatalog();
        REQUIRE(catalog.Succeeded());
        runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
        PrimeLoggedInRuntime(runtime);
        player = runtime.Sessions().GetSession(kPlayerId);
        REQUIRE(player != nullptr);
        REQUIRE(player->character.has_value());
        player->character->parameters.hp             = 2000U;
        player->character->parameters.hpMax          = 2000U;
        player->character->parameters.mainSkillLevel = 30U;
    }

    void Hold(const std::uint32_t statusId)
    {
        REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), statusId, 0U, 0U, 300U, 0U).Succeeded());
        REQUIRE(Holds(*player, statusId));
    }

    MobState& MakeMob(const double x)
    {
        MobState& mob      = runtime.Mobs().GetOrCreate(kStubMobId);
        mob.actorId        = kStubMobId;
        mob.classId        = 2201407;
        mob.zoneId         = 23001;
        mob.level          = 30;
        mob.hpMax          = 5000;
        mob.hp             = 5000;
        mob.position       = { x, 0.0, 0.0, 0.0 };
        mob.homePosition   = mob.position;
        mob.combatDelayMs  = 4200U;
        mob.isHostile      = true;
        mob.currentAIState = MobAIState::Engaged;
        mob.enmity.AddEnmity(kPlayerId, 100.0);
        mob.lastTickMillis = 2900;
        return mob;
    }
};

} // namespace

TEST_CASE("Enhanced Decoy forces a mob auto-attack to miss and is spent once", "[map][mob][decoy]")
{
    StubFixture fixture;
    fixture.MakeMob(2.0);
    fixture.Hold(kDecoy2Id);

    const auto first = fixture.runtime.TickMobAt(kStubMobId, 4200U);
    REQUIRE(first.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 1U);
    CHECK(fixture.lua.dispatches.back().targetForcedMiss);
    CHECK(fixture.player->character->parameters.hp == 2000U);
    CHECK_FALSE(Holds(*fixture.player, kDecoy2Id));
    const auto rows = ReadRows(first.clientSends);
    CHECK(CountRows(rows, kPlayerId, kMissTextId) == 1U);
    CHECK(CountRows(rows, kPlayerId, kLossTextId) == 1U);

    const auto second = fixture.runtime.TickMobAt(kStubMobId, 8400U);
    REQUIRE(second.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 2U);
    CHECK_FALSE(fixture.lua.dispatches.back().targetForcedMiss);
    CHECK(fixture.player->character->parameters.hp == 2000U - kStubHitAmount);
    CHECK(CountRows(ReadRows(second.clientSends), kPlayerId, kLossTextId) == 0U);
}

TEST_CASE("Plain Decoy leaves a mob auto-attack alone", "[map][mob][decoy]")
{
    StubFixture fixture;
    fixture.MakeMob(2.0);
    fixture.Hold(kDecoyId);

    const auto tick = fixture.runtime.TickMobAt(kStubMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 1U);
    CHECK_FALSE(fixture.lua.dispatches.back().targetForcedMiss);
    CHECK(fixture.player->character->parameters.hp == 2000U - kStubHitAmount);
    CHECK(Holds(*fixture.player, kDecoyId));
    CHECK(CountRows(ReadRows(tick.clientSends), kPlayerId, kLossTextId) == 0U);
}

TEST_CASE("A mob caster's spell at a Decoy holder is a forced miss that spends Decoy", "[map][mob][decoy]")
{
    constexpr std::uint16_t kStone = 27355U;
    StubFixture             fixture;
    for (const auto& row : LoadSpellList())
    {
        REQUIRE(fixture.runtime.BattleCommands().Register(row.id, row.battle));
    }
    const auto spec = fixture.runtime.BattleCommands().Lookup(kStone);
    REQUIRE(spec.has_value());
    MobSpellListCatalog spells;
    spells.Add(3U, kStone);
    fixture.runtime.SetMobSpellLists(std::move(spells));
    fixture.Hold(kDecoyId);
    fixture.lua.damage = kStubSpellAmount;

    MobState& mob = fixture.MakeMob(15.0);
    mob.level     = 20U;
    mob.mp = mob.mpMax     = 500U;
    mob.isCaster           = true;
    mob.spellListId        = 3U;
    mob.noAutoAttack       = true;
    mob.lastTickMillis     = 0;
    mob.combatDecisionDraw = []
    {
        return 0.0;
    };

    static_cast<void>(fixture.runtime.TickMobAt(kStubMobId, 100U));
    REQUIRE(mob.casting);
    const auto completed = fixture.runtime.TickMobAt(kStubMobId, 100U + spec->castTimeMs);
    REQUIRE(completed.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 1U);
    CHECK(fixture.lua.dispatches.back().targetForcedMiss);
    CHECK(fixture.player->character->parameters.hp == 2000U);
    CHECK_FALSE(Holds(*fixture.player, kDecoyId));
    const auto rows = ReadRows(completed.clientSends);
    CHECK(CountRows(rows, kPlayerId, kMissTextId) == 1U);
    CHECK(CountRows(rows, kPlayerId, kLossTextId) == 1U);
}

TEST_CASE("A mob skill forces a miss by Decoy class - ranged for Decoy and melee too for Enhanced Decoy", "[map][mob][decoy]")
{
    struct Case
    {
        std::uint32_t statusId;
        bool          ranged;
        std::uint8_t  actionType;
        bool          forced;
    };

    const Case scenario = GENERATE(
        Case{ kDecoyId, true, 1U, true },
        Case{ kDecoyId, false, 2U, true },
        Case{ kDecoyId, false, 1U, false },
        Case{ kDecoy2Id, false, 1U, true },
        Case{ 0U, true, 2U, false });
    CAPTURE(scenario.statusId, scenario.ranged, scenario.actionType);

    StubFixture fixture;
    if (scenario.statusId != 0U)
    {
        fixture.Hold(scenario.statusId);
    }
    fixture.player->character->position = { 10.0, 0.0, 0.0, 0.0 };
    MobState& mob                       = fixture.MakeMob(0.0);
    mob.poolId                          = 139008U;
    mob.battleNpcId                     = 135278U;
    mob.currentJob                      = 2U;
    mob.skillListId                     = 5027U;
    BattleCommandSpec spec;
    spec.commandType                 = BattleCommandType::WeaponSkill;
    spec.scriptName                  = "actions/mobskills/default";
    spec.animationId                 = 0x13004000U;
    spec.recastSeconds               = 3U;
    spec.range                       = 20U;
    spec.rangeHeight                 = 10U;
    spec.isRanged                    = scenario.ranged;
    spec.actionType                  = scenario.actionType;
    constexpr std::uint16_t kSkillId = 23285U;
    REQUIRE(fixture.runtime.BattleCommands().Register(kSkillId, spec));

    TargetFind           find(fixture.runtime.Sessions(), fixture.runtime.Mobs(), kStubMobId);
    BattleCommandRequest request;
    request.sourceActorId       = kStubMobId;
    request.targetActorId       = kPlayerId;
    request.commandType         = BattleCommandType::WeaponSkill;
    request.commandId           = kSkillId;
    request.scriptName          = spec.scriptName;
    request.validMobPoolId      = mob.poolId;
    request.validMobBattleNpcId = mob.battleNpcId;
    request.validMobClassId     = mob.classId;
    request.validJob            = mob.currentJob;
    request.validLevel          = mob.level;
    request.nominalTpQuote      = spec.tpCost;
    request.effectiveMpQuote    = spec.mpCost;
    request.validCasterHandle   = find.FindSingleTarget(kStubMobId, { TargetRelation::Self, TargetLife::Alive });
    request.validTargetFilter   = { TargetRelation::Hostile, TargetLife::Alive };
    request.validTargetHandle   = find.FindSingleTarget(kPlayerId, request.validTargetFilter);
    REQUIRE(request.validCasterHandle.has_value());
    REQUIRE(request.validTargetHandle.has_value());
    mob.activeSkillRequest = request;
    mob.skillResolveMillis = 1000U;

    fixture.lua.damage = 100U;
    const auto tick    = fixture.runtime.TickMobAt(kStubMobId, 1000U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 1U);
    CHECK(fixture.lua.dispatches.back().targetForcedMiss == scenario.forced);
    CHECK(fixture.player->character->parameters.hp == (scenario.forced ? 2000U : 1900U));
    const auto rows = ReadRows(tick.clientSends);
    CHECK(CountRows(rows, kPlayerId, kMissTextId) == (scenario.forced ? 1U : 0U));
    CHECK(CountRows(rows, kPlayerId, kLossTextId) == (scenario.forced ? 1U : 0U));
    if (scenario.statusId != 0U)
    {
        CHECK(Holds(*fixture.player, scenario.statusId) == !scenario.forced);
    }
}

TEST_CASE("real Lua: Enhanced Decoy turns a mob auto-attack into a Miss row with no damage", "[map][lua][decoy]")
{
    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    auto                                                      catalog = LoadStatusEffectCatalog();
    REQUIRE(catalog.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp = player->character->parameters.hpMax = 5000U;
    player->character->position                                            = {};
    player->character->parameters.mainSkillLevel                           = 30U;
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());
    // Every roll draws zero: an unflagged swing always hits.
    sol::state_view(host.RawState()).script("math.random = function() return 0.0 end");

    const std::uint32_t statusId = GENERATE(kDecoyId, kDecoy2Id);
    CAPTURE(statusId);
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), statusId, 0U, 0U, 300U, 0U).Succeeded());

    MobState& mob      = runtime.Mobs().GetOrCreate(kStubMobId);
    mob.actorId        = kStubMobId;
    mob.classId        = 2201407;
    mob.zoneId         = player->zoneId;
    mob.level          = 30;
    mob.hpMax          = 5000;
    mob.hp             = 5000;
    mob.position       = { 2.0, 0.0, 0.0, 0.0 };
    mob.homePosition   = mob.position;
    mob.combatDelayMs  = 4200U;
    mob.isHostile      = true;
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(player->ActorId(), 100.0);
    mob.lastTickMillis = 2900;

    const auto tick = runtime.TickMobAt(kStubMobId, 4200U);
    REQUIRE(tick.Succeeded());
    const auto rows = ReadRows(tick.clientSends);
    if (statusId == kDecoy2Id)
    {
        CHECK(player->character->parameters.hp == 5000U);
        CHECK(CountRows(rows, player->ActorId(), kMissTextId) == 1U);
        CHECK(CountRows(rows, player->ActorId(), kHitTextId) == 0U);
        CHECK(CountRows(rows, player->ActorId(), kLossTextId) == 1U);
        CHECK_FALSE(Holds(*player, kDecoy2Id));
    }
    else
    {
        // Plain Decoy does not cover melee.
        CHECK(player->character->parameters.hp < 5000U);
        CHECK(CountRows(rows, player->ActorId(), kMissTextId) == 0U);
        CHECK(CountRows(rows, player->ActorId(), kLossTextId) == 0U);
        CHECK(Holds(*player, kDecoyId));
    }
}

TEST_CASE("real Lua: a mob spell at a Decoy holder misses without damage and spends Decoy", "[map][lua][decoy]")
{
    constexpr std::uint16_t kFire  = 27310U;
    const bool              decoy2 = GENERATE(false, true);
    CAPTURE(decoy2);
    auto seed                     = luaFixtures::MakeSession();
    seed.character->currentZoneId = 174U;
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    ZoneRegistry                                              zones;
    ZoneDefinition                                            zone;
    zone.id        = 174U;
    zone.zoneName  = "wil0Field05";
    zone.classPath = "/Area/Zone/ZoneMasterWilW0";
    REQUIRE(zones.AddZone(std::move(zone)) == ZoneRegistryError::None);
    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host);
    SeededMapRuntime      runtime(zones, lua);
    auto                  catalog = LoadStatusEffectCatalog();
    REQUIRE(catalog.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp = player->character->parameters.hpMax = 10000U;
    player->character->position                                            = { 0.0, 0.0, 0.0, 0.0 };
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), decoy2 ? kDecoy2Id : kDecoyId, 0U, 0U, 300U, 0U).Succeeded());

    data::Population population;
    population.pools            = data::pools::Dataset::Decode(data::ReadFile("data/mob_pools.yaml"));
    const auto& productionZones = bahamut::test::ProductionMapStaticData()->population.zones;
    const auto  zonePlacements  = std::find_if(productionZones.begin(), productionZones.end(), [](const auto& entry)
                                               {
                                                 return entry.zoneId == 174U;
                                               });
    REQUIRE(zonePlacements != productionZones.end());
    auto placements = *zonePlacements;
    std::erase_if(placements.spawns, [](const auto& spawn)
                  {
                      return spawn.id != 174398U;
                  });
    population.zones.push_back(std::move(placements));
    population.actorClasses.emplace(2162056U, data::ActorClass{});
    const auto loaded = QueryAmbientMobs{ population }.GetAmbientMobRows();
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.rows.size() == 1U);
    auto spawns = BuildAmbientMobSpawns(loaded.rows, {}, zones);
    REQUIRE(spawns.size() == 1U);
    const auto actor              = spawns.front().spawn.actorId;
    spawns.front().spawn.position = { 15.0, 0.0, 0.0, 0.0 };
    spawns.front().roams          = false;
    runtime.SetAmbientMobSpawns(std::move(spawns));
    auto& caster = runtime.Mobs().GetOrCreate(actor);
    REQUIRE(InProductionMobBehavior(caster, "thaumaturge"));
    caster.combatDecisionDraw = []
    {
        return 0.0;
    };
    caster.tp             = 1000U;
    caster.currentAIState = MobAIState::Engaged;
    caster.enmity.AddEnmity(player->ActorId(), 100.0);
    caster.magicAccuracy = 10000U;
    caster.intelligence  = 77U;
    sol::state_view state(host.RawState());
    state.script(R"(
        math.random = function() return 0.5 end
        local priorRun = assert(bahamut.actions.run)
        forcedMissSeen = nil
        bahamut.actions.run = function(commandModule, source, target, command)
            forcedMissSeen = command.targetForcedMiss
            return priorRun(commandModule, source, target, command)
        end
    )");
    runtime.Commands() = LoadCommandAcquisition();
    for (const auto& row : LoadAbilitiesList())
    {
        REQUIRE(runtime.BattleCommands().Register(row.id, row.battle));
    }
    for (const auto& row : LoadSpellList())
    {
        REQUIRE(runtime.BattleCommands().Register(row.id, row.battle));
    }
    const auto spec = runtime.BattleCommands().Lookup(kFire);
    REQUIRE(spec);
    runtime.SetMobSkillLists({});
    MobSpellListCatalog spells;
    spells.Add(2U, kFire);
    runtime.SetMobSpellLists(std::move(spells));

    REQUIRE(runtime.TickMobAt(actor, 1000U).Succeeded());
    REQUIRE(caster.activeSpellRequest);
    const auto completed = runtime.TickMobAt(actor, 1000U + spec->castTimeMs);
    REQUIRE(completed.Succeeded());
    CHECK_FALSE(caster.casting);

    CHECK(state["forcedMissSeen"].get<double>() == 1.0);
    CHECK(player->Hp() == 10000U);
    CHECK_FALSE(Holds(*player, decoy2 ? kDecoy2Id : kDecoyId));
    const auto rows = ReadRows(completed.clientSends);
    CHECK(CountRows(rows, player->ActorId(), kMissTextId) == 1U);
    CHECK(CountRows(rows, player->ActorId(), kHitTextId) == 0U);
    CHECK(CountRows(rows, player->ActorId(), kLossTextId) == 1U);
}

TEST_CASE("real Lua: a Decoy-forced mob skill misses with no rider and a free one lands it", "[map][lua][decoy]")
{
    // Magitek Cannon pushes its own result row and never reaches the shared
    // resolution helpers, so it proves the native choke point.
    const bool              cannon     = GENERATE(false, true);
    const std::uint16_t     kBadBreath = cannon ? 23224U : 23285U;
    constexpr std::uint32_t kParalysis = 223005U;
    CAPTURE(cannon);
    const bool decoyed = GENERATE(false, true);
    CAPTURE(decoyed);
    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    auto                                                      catalog = LoadStatusEffectCatalog();
    REQUIRE(catalog.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
    player->character->parameters.mainSkillLevel                           = 30U;
    player->character->position                                            = { 10.0, 0.0, 0.0, 0.0 };
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());
    sol::state_view(host.RawState()).script("math.random = function(a, b) if b then return b end return 0.0 end");
    if (decoyed)
    {
        REQUIRE(runtime.AddActorStatusEffect(player->sessionId, player->ActorId(), kDecoyId, 0U, 0U, 300U, 0U).Succeeded());
    }

    MobState& mob      = runtime.Mobs().GetOrCreate(kStubMobId);
    mob.actorId        = kStubMobId;
    mob.classId        = 2201407;
    mob.zoneId         = player->zoneId;
    mob.level          = 30;
    mob.hpMax          = 5000;
    mob.hp             = 5000;
    mob.position       = { 0.0, 0.0, 0.0, 0.0 };
    mob.homePosition   = mob.position;
    mob.isHostile      = true;
    mob.poolId         = 139008U;
    mob.battleNpcId    = 135278U;
    mob.currentJob     = 2U;
    mob.skillListId    = 5027U;
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(player->ActorId(), 100.0);
    BattleCommandSpec spec;
    spec.commandType   = BattleCommandType::WeaponSkill;
    spec.scriptName    = cannon ? "actions/mobskills/magitek_cannon" : "actions/mobskills/bad_breath";
    spec.animationId   = 0x13004000U;
    spec.recastSeconds = 3U;
    spec.range         = 20U;
    spec.rangeHeight   = 10U;
    spec.basePotency   = 100U;
    spec.isRanged      = true;
    spec.actionType    = 2U;
    if (cannon)
    {
        spec.aoeRelation = AoeRelation::AllCombatants;
    }
    REQUIRE(runtime.BattleCommands().Register(kBadBreath, spec));
    TargetFind           find(runtime.Sessions(), runtime.Mobs(), kStubMobId);
    BattleCommandRequest request;
    request.sourceActorId       = kStubMobId;
    request.targetActorId       = player->ActorId();
    request.commandType         = BattleCommandType::WeaponSkill;
    request.commandId           = kBadBreath;
    request.scriptName          = spec.scriptName;
    request.validMobPoolId      = mob.poolId;
    request.validMobBattleNpcId = mob.battleNpcId;
    request.validMobClassId     = mob.classId;
    request.validJob            = mob.currentJob;
    request.validLevel          = mob.level;
    request.nominalTpQuote      = spec.tpCost;
    request.effectiveMpQuote    = spec.mpCost;
    request.validCasterHandle   = find.FindSingleTarget(kStubMobId, { TargetRelation::Self, TargetLife::Alive });
    request.validTargetFilter   = { TargetRelation::Hostile, TargetLife::Alive };
    request.validTargetHandle   = find.FindSingleTarget(player->ActorId(), request.validTargetFilter);
    REQUIRE(request.validCasterHandle.has_value());
    REQUIRE(request.validTargetHandle.has_value());
    mob.activeSkillRequest = request;
    mob.skillResolveMillis = 1000U;

    const auto tick = runtime.TickMobAt(kStubMobId, 1000U);
    REQUIRE(tick.Succeeded());
    const auto rows = ReadRows(tick.clientSends);
    if (decoyed)
    {
        CHECK(player->character->parameters.hp == 20000U);
        CHECK(FindCombatStatus(player->statusEffects, kParalysis) == nullptr);
        CHECK(CountRows(rows, player->ActorId(), kMissTextId) == 1U);
        CHECK(CountRows(rows, player->ActorId(), kLossTextId) == 1U);
        CHECK_FALSE(Holds(*player, kDecoyId));
    }
    else
    {
        CHECK(player->character->parameters.hp < 20000U);
        CHECK((cannon || FindCombatStatus(player->statusEffects, kParalysis) != nullptr));
        CHECK(CountRows(rows, player->ActorId(), kMissTextId) == 0U);
    }
}

TEST_CASE("A Decoy replaced during the dispatch keeps the replacement", "[map][mob][decoy]")
{
    StubFixture fixture;
    fixture.MakeMob(2.0);
    fixture.Hold(kDecoy2Id);
    const std::uint64_t original = FindCombatStatus(fixture.player->statusEffects, kDecoy2Id)->instanceGeneration;
    fixture.lua.duringDispatch   = [&]
    {
        REQUIRE(fixture.runtime.RemoveActorStatusEffect(fixture.player->sessionId, kPlayerId, kDecoy2Id).Succeeded());
        REQUIRE(fixture.runtime.AddActorStatusEffect(fixture.player->sessionId, kPlayerId, kDecoy2Id, 0U, 0U, 300U, 0U).Succeeded());
    };

    const auto tick = fixture.runtime.TickMobAt(kStubMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatches.size() == 1U);
    CHECK(fixture.lua.dispatches.back().targetForcedMiss);
    REQUIRE(Holds(*fixture.player, kDecoy2Id));
    CHECK(FindCombatStatus(fixture.player->statusEffects, kDecoy2Id)->instanceGeneration != original);
    CHECK(CountRows(ReadRows(tick.clientSends), kPlayerId, kLossTextId) == 0U);
}

TEST_CASE("In one mob area skill only the Decoy holder misses", "[map][mob][decoy]")
{
    constexpr std::uint32_t              kOtherId = 0x200U;
    constexpr std::uint16_t              kSkillId = 23285U;
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    ZoneRegistry         zones = MakeZoneRegistry();
    DecoyDispatchRuntime lua;
    SeededMapRuntime     runtime{ zones, lua };
    auto                 catalog = LoadStatusEffectCatalog();
    REQUIRE(catalog.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
    PrimeLoggedInRuntime(runtime);
    PrimeSecondSession(characters, runtime, kOtherId);
    MapSession* holder = runtime.Sessions().GetSession(kPlayerId);
    MapSession* other  = runtime.Sessions().GetSession(kOtherId);
    REQUIRE(holder != nullptr);
    REQUIRE(other != nullptr);
    for (MapSession* session : { holder, other })
    {
        session->character->parameters.hp = session->character->parameters.hpMax = 2000U;
    }
    holder->character->position = { 10.0, 0.0, 0.0, 0.0 };
    other->character->position  = { 12.0, 0.0, 0.0, 0.0 };
    REQUIRE(runtime.AddActorStatusEffect(holder->sessionId, kPlayerId, kDecoyId, 0U, 0U, 300U, 0U).Succeeded());

    MobState& mob = runtime.Mobs().GetOrCreate(kStubMobId);
    mob.actorId   = kStubMobId;
    mob.classId   = 2201407;
    mob.zoneId    = 23001;
    mob.level     = 30;
    mob.hpMax = mob.hp = 5000;
    mob.position       = { 0.0, 0.0, 0.0, 0.0 };
    mob.homePosition   = mob.position;
    mob.isHostile      = true;
    mob.poolId         = 139008U;
    mob.battleNpcId    = 135278U;
    mob.currentJob     = 2U;
    mob.skillListId    = 5027U;
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(kPlayerId, 100.0);
    BattleCommandSpec spec;
    spec.commandType   = BattleCommandType::WeaponSkill;
    spec.scriptName    = "actions/mobskills/default";
    spec.animationId   = 0x13004000U;
    spec.recastSeconds = 3U;
    spec.range         = 20U;
    spec.rangeHeight   = 10U;
    spec.aoeType       = 1U;
    spec.aoeRange      = 8U;
    spec.isRanged      = true;
    spec.actionType    = 2U;
    REQUIRE(runtime.BattleCommands().Register(kSkillId, spec));
    TargetFind           find(runtime.Sessions(), runtime.Mobs(), kStubMobId);
    BattleCommandRequest request;
    request.sourceActorId       = kStubMobId;
    request.targetActorId       = kPlayerId;
    request.commandType         = BattleCommandType::WeaponSkill;
    request.commandId           = kSkillId;
    request.scriptName          = spec.scriptName;
    request.validMobPoolId      = mob.poolId;
    request.validMobBattleNpcId = mob.battleNpcId;
    request.validMobClassId     = mob.classId;
    request.validJob            = mob.currentJob;
    request.validLevel          = mob.level;
    request.nominalTpQuote      = spec.tpCost;
    request.effectiveMpQuote    = spec.mpCost;
    request.validCasterHandle   = find.FindSingleTarget(kStubMobId, { TargetRelation::Self, TargetLife::Alive });
    request.validTargetFilter   = { TargetRelation::Hostile, TargetLife::Alive };
    request.validTargetHandle   = find.FindSingleTarget(kPlayerId, request.validTargetFilter);
    REQUIRE(request.validCasterHandle.has_value());
    REQUIRE(request.validTargetHandle.has_value());
    mob.activeSkillRequest = request;
    mob.skillResolveMillis = 1000U;
    lua.damage             = 100U;

    const auto tick = runtime.TickMobAt(kStubMobId, 1000U);
    REQUIRE(tick.Succeeded());
    REQUIRE(lua.dispatches.size() == 2U);
    CHECK(std::count_if(lua.dispatches.begin(), lua.dispatches.end(), [](const auto& stats)
                        {
                            return stats.targetForcedMiss;
                        }) == 1);
    CHECK(holder->character->parameters.hp == 2000U);
    CHECK(other->character->parameters.hp == 1900U);
    CHECK_FALSE(Holds(*holder, kDecoyId));
    const auto rows = ReadRows(tick.clientSends);
    CHECK(CountRows(rows, kPlayerId, kMissTextId) == 1U);
    CHECK(CountRows(rows, kOtherId, kMissTextId) == 0U);
    CHECK(CountRows(rows, kPlayerId, kLossTextId) == 1U);
}
