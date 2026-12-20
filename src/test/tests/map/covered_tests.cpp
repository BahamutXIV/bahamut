#include "ability.h"
#include "actor/status_effect_catalog.h"
#include "battle/combat_status.h"
#include "command/command_acquisition.h"
#include "data/loader.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/command_results.h"
#include "spell.h"
#include "zone/zone_in.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace luaFixtures = bahamut::test::map_lua_runtime;

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kMemberId      = 0x100U;
constexpr std::uint32_t kCoverId       = 0x200U;
constexpr std::uint32_t kMobId         = 0x902U;
constexpr std::uint32_t kCoveredId     = 223173U;
constexpr std::uint32_t kCoverStatusId = 223063U;
constexpr std::uint32_t kDecoy2Id      = 223238U;
constexpr std::uint32_t kMissTextId    = 30311U;
constexpr std::uint32_t kHitTextId     = 30301U;
constexpr std::uint32_t kLossTextId    = 30331U;
constexpr std::uint16_t kStubHitAmount = 688U;
constexpr std::uint16_t kSkillId       = 23285U;
constexpr std::uint32_t kStartingHp    = 2000U;

struct Row
{
    std::uint32_t targetActorId;
    std::uint16_t amount;
    std::uint16_t textId;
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
            rows.push_back({ ReadUInt32At(packet.payload, targetOffset),
                             ReadUInt16At(packet.payload, amountOffset),
                             ReadUInt16At(packet.payload, textOffset) });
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

bool Holds(const MapSession& session, const std::uint32_t statusId)
{
    return FindCombatStatus(session.statusEffects, statusId) != nullptr;
}

// Records every mob dispatch with the actor it was aimed at and answers with
// one row for that actor: zero when the forced-miss flag was set.
class CoveredDispatchRuntime final : public IMapLuaRuntime
{
public:
    DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t fullStatusId, const StatusEffect& effect, const DamageTakenHit& hit) override
    {
        return damageTakenHooks.Run(fullStatusId, effect, hit);
    }

    ProductionDamageTakenHooks damageTakenHooks;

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
        dispatchedTargets.push_back(request.targetActorId);
        dispatches.push_back(stats);
        MapLuaRuntimeStatus status;
        status.hook        = MapLuaHookKind::BattleCommand;
        status.characterId = source.actorId;
        status.zoneId      = zoneId;
        status.executed    = true;
        MapLuaRuntimeAction action;
        action.kind          = MapLuaRuntimeActionKind::PushActionResult;
        action.targetActorId = request.targetActorId;
        action.actionAmount  = stats.targetForcedMiss ? 0U : kStubHitAmount;
        status.runtimeActions.push_back(action);
        return status;
    }

    std::vector<std::uint32_t>              dispatchedTargets;
    std::vector<BattleCommandDispatchStats> dispatches;
};

// Two players in one zone: kMemberId is the Covered member, kCoverId the Cover
// user. The mob starts at x = 2 with its enmity on the member alone.
struct StubFixture
{
    std::vector<bahamut::test::TestChar> characters;
    ZoneRegistry                         zones = MakeZoneRegistry();
    CoveredDispatchRuntime               lua;
    SeededMapRuntime                     runtime{ zones, lua };
    MapSession*                          member = nullptr;
    MapSession*                          cover  = nullptr;

    StubFixture()
    {
        characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
        auto catalog = LoadStatusEffectCatalog();
        REQUIRE(catalog.Succeeded());
        runtime.SetStatusEffectCatalog(std::move(catalog.catalog));
        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(characters, runtime, kCoverId);
        member = runtime.Sessions().GetSession(kMemberId);
        cover  = runtime.Sessions().GetSession(kCoverId);
        REQUIRE(member != nullptr);
        REQUIRE(cover != nullptr);
        for (MapSession* session : { member, cover })
        {
            session->character->parameters.hp             = kStartingHp;
            session->character->parameters.hpMax          = kStartingHp;
            session->character->parameters.mpMax          = 1000U;
            session->character->parameters.mp             = 0U;
            session->character->parameters.mainSkillLevel = 30U;
        }
        member->character->position = { 0.0, 0.0, 0.0, 0.0 };
        cover->character->position  = { 5.0, 0.0, 0.0, 0.0 };
        REQUIRE(runtime.AddActorStatusEffect(member->sessionId, kMemberId, kCoveredId, 0U, 0U, 15U, 0U, kCoverId).Succeeded());
        REQUIRE(Holds(*member, kCoveredId));
        REQUIRE(runtime.AddActorStatusEffect(cover->sessionId, kCoverId, kCoverStatusId, 1U, 0U, 15U, 0U).Succeeded());
        REQUIRE(Holds(*cover, kCoverStatusId));
    }

    MobState& MakeMob()
    {
        MobState& mob      = runtime.Mobs().GetOrCreate(kMobId);
        mob.actorId        = kMobId;
        mob.classId        = 2201407;
        mob.zoneId         = 23001;
        mob.level          = 30;
        mob.hpMax          = 5000;
        mob.hp             = 5000;
        mob.position       = { 2.0, 0.0, 0.0, 0.0 };
        mob.homePosition   = mob.position;
        mob.combatDelayMs  = 4200U;
        mob.poolId         = 139008U;
        mob.battleNpcId    = 135278U;
        mob.currentJob     = 2U;
        mob.skillListId    = 5027U;
        mob.isHostile      = true;
        mob.currentAIState = MobAIState::Engaged;
        mob.enmity.AddEnmity(kMemberId, 100.0);
        mob.lastTickMillis = 2900;
        return mob;
    }

    // Arms a resolving weaponskill aimed at the member.
    void ArmSkill(MobState& mob, const std::uint8_t actionType, const bool ranged, const bool area)
    {
        mob.position = { 0.0, 0.0, 0.0, 0.0 };
        BattleCommandSpec spec;
        spec.commandType   = BattleCommandType::WeaponSkill;
        spec.scriptName    = "actions/mobskills/default";
        spec.animationId   = 0x13004000U;
        spec.recastSeconds = 3U;
        spec.range         = 20U;
        spec.rangeHeight   = 10U;
        spec.isRanged      = ranged;
        spec.actionType    = actionType;
        if (area)
        {
            spec.aoeType  = 1U;
            spec.aoeRange = 8U;
        }
        REQUIRE(runtime.BattleCommands().Register(kSkillId, spec));
        TargetFind           find(runtime.Sessions(), runtime.Mobs(), kMobId);
        BattleCommandRequest request;
        request.sourceActorId       = kMobId;
        request.targetActorId       = kMemberId;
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
        request.validCasterHandle   = find.FindSingleTarget(kMobId, { TargetRelation::Self, TargetLife::Alive });
        request.validTargetFilter   = { TargetRelation::Hostile, TargetLife::Alive };
        request.validTargetHandle   = find.FindSingleTarget(kMemberId, request.validTargetFilter);
        REQUIRE(request.validCasterHandle.has_value());
        REQUIRE(request.validTargetHandle.has_value());
        mob.activeSkillRequest = request;
        mob.skillResolveMillis = 1000U;
    }
};

} // namespace

TEST_CASE("A mob auto-attack on a Covered member lands on the Cover user", "[map][mob][covered]")
{
    StubFixture fixture;
    MobState&   mob = fixture.MakeMob();

    const auto tick = fixture.runtime.TickMobAt(kMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == kCoverId);
    CHECK(fixture.cover->character->parameters.hp == kStartingHp - kStubHitAmount);
    CHECK(fixture.member->character->parameters.hp == kStartingHp);
    const auto rows = ReadRows(tick.clientSends);
    CHECK(CountRows(rows, kCoverId, kHitTextId) == 1U);
    CHECK(CountRows(rows, kMemberId, kHitTextId) == 0U);
    // Covered lasts its duration and enmity stays on the member.
    CHECK(Holds(*fixture.member, kCoveredId));
    REQUIRE(mob.enmity.TopTarget().has_value());
    CHECK(*mob.enmity.TopTarget() == kMemberId);
}

TEST_CASE("A Covered member's auto-attack stays put unless the Cover user can take it", "[map][mob][covered]")
{
    struct Case
    {
        double distance;
        double height;
        bool   knockedOut;
        bool   redirected;
    };

    const Case scenario = GENERATE(
        Case{ 8.0, 0.0, false, true },
        Case{ 8.5, 0.0, false, false },
        Case{ 6.0, 6.0, false, false },
        Case{ 5.0, 0.0, true, false });
    CAPTURE(scenario.distance, scenario.height, scenario.knockedOut);

    StubFixture fixture;
    fixture.MakeMob();
    fixture.cover->character->position = { scenario.distance, scenario.height, 0.0, 0.0 };
    if (scenario.knockedOut)
    {
        fixture.cover->playerState              = PlayerLifeState::KO;
        fixture.cover->character->parameters.hp = 0U;
    }

    const auto tick = fixture.runtime.TickMobAt(kMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == (scenario.redirected ? kCoverId : kMemberId));
    CHECK(fixture.member->character->parameters.hp == (scenario.redirected ? kStartingHp : kStartingHp - kStubHitAmount));
    if (!scenario.knockedOut)
    {
        CHECK(fixture.cover->character->parameters.hp == (scenario.redirected ? kStartingHp - kStubHitAmount : kStartingHp));
    }
}

TEST_CASE("A Covered member is no longer redirected once the Cover user loses Cover", "[map][mob][covered]")
{
    StubFixture fixture;
    fixture.MakeMob();
    REQUIRE(fixture.runtime.RemoveActorStatusEffect(fixture.cover->sessionId, kCoverId, kCoverStatusId).Succeeded());
    REQUIRE_FALSE(Holds(*fixture.cover, kCoverStatusId));
    REQUIRE(Holds(*fixture.member, kCoveredId));

    const auto tick = fixture.runtime.TickMobAt(kMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == kMemberId);
    CHECK(fixture.member->character->parameters.hp == kStartingHp - kStubHitAmount);
    CHECK(fixture.cover->character->parameters.hp == kStartingHp);
}

TEST_CASE("Only a non-ranged physical mob skill is redirected to the Cover user", "[map][mob][covered]")
{
    struct Case
    {
        std::uint8_t actionType;
        bool         ranged;
        bool         redirected;
    };

    const Case scenario = GENERATE(
        Case{ 1U, false, true },
        Case{ 1U, true, false },
        Case{ 2U, false, false },
        Case{ 2U, true, false });
    CAPTURE(scenario.actionType, scenario.ranged);

    StubFixture fixture;
    MobState&   mob = fixture.MakeMob();
    fixture.ArmSkill(mob, scenario.actionType, scenario.ranged, false);

    const auto tick = fixture.runtime.TickMobAt(kMobId, 1000U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == (scenario.redirected ? kCoverId : kMemberId));
    CHECK(fixture.cover->character->parameters.hp == (scenario.redirected ? kStartingHp - kStubHitAmount : kStartingHp));
    CHECK(fixture.member->character->parameters.hp == (scenario.redirected ? kStartingHp : kStartingHp - kStubHitAmount));
}

TEST_CASE("A mob area skill hits the Cover user once and the Covered member not at all", "[map][mob][covered]")
{
    StubFixture fixture;
    MobState&   mob = fixture.MakeMob();
    fixture.ArmSkill(mob, 1U, false, true);

    const auto tick = fixture.runtime.TickMobAt(kMobId, 1000U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == kCoverId);
    CHECK(fixture.cover->character->parameters.hp == kStartingHp - kStubHitAmount);
    CHECK(fixture.member->character->parameters.hp == kStartingHp);
    const auto rows = ReadRows(tick.clientSends);
    CHECK(CountRows(rows, kCoverId, kHitTextId) == 1U);
    CHECK(CountRows(rows, kMemberId, kHitTextId) == 0U);
}

TEST_CASE("Tier 2 Cover returns a quarter of a redirected hit as MP", "[map][mob][covered]")
{
    const std::uint8_t tier = GENERATE(std::uint8_t{ 1U }, std::uint8_t{ 2U });
    CAPTURE(tier);
    StubFixture fixture;
    fixture.MakeMob();
    REQUIRE(fixture.runtime.AddActorStatusEffect(fixture.cover->sessionId, kCoverId, kCoverStatusId, tier, 0U, 15U, 0U).Succeeded());

    const auto tick = fixture.runtime.TickMobAt(kMobId, 4200U);
    REQUIRE(tick.Succeeded());
    REQUIRE(fixture.lua.dispatchedTargets.size() == 1U);
    CHECK(fixture.lua.dispatchedTargets.back() == kCoverId);
    const std::uint32_t lost = kStartingHp - fixture.cover->character->parameters.hp;
    REQUIRE(lost > 0U);
    CHECK(fixture.cover->character->parameters.mp == (tier == 2U ? lost / 4U : 0U));
    CHECK(fixture.member->character->parameters.mp == 0U);
}

TEST_CASE("real Lua: Cover on a party member gives the caster Cover and the member Covered", "[map][lua][covered]")
{
    constexpr std::uint16_t kCover = 27146U;
    auto                    seed   = luaFixtures::MakeSession();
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
    PrimeSecondSession(dbInterface.db, runtime, kCoverId);
    auto* caster = runtime.Sessions().GetSession(seed.sessionId);
    auto* member = runtime.Sessions().GetSession(kCoverId);
    REQUIRE(caster != nullptr);
    REQUIRE(member != nullptr);
    REQUIRE(caster->character.has_value());
    REQUIRE(member->character.has_value());
    auto& character                     = *caster->character;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 30U;
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Gla, 30U));
    character.currentJob    = bahamut::ClassId::Pld;
    character.parameters.hp = character.parameters.hpMax = 1000U;
    character.actorState                                 = bahamut::protocol::map::kSetActorStateActive;
    character.acquiredCommands                           = { kCover };
    character.hotbar.classId                             = bahamut::ClassId::Gla;
    character.hotbar.entries                             = { { 0U, kCover, 0U } };
    character.position                                   = {};
    member->character->position                          = { 3.0, 0.0, 0.0, 0.0 };
    member->character->parameters.hp = member->character->parameters.hpMax = 1000U;
    caster->statusEffects.RemoveAll();
    character.statusEffects.clear();
    runtime.Commands() = LoadCommandAcquisition();
    for (const auto& ability : LoadAbilitiesList())
    {
        REQUIRE(runtime.BattleCommands().Register(ability.id, ability.battle));
    }
    for (MapSession* session : { caster, member })
    {
        const auto login = PlanLoginZoneIn(*session, zones);
        REQUIRE(login.Succeeded());
        REQUIRE(runtime.Players().AddOrMovePlayer(*session, login).Succeeded());
    }
    sol::state_view(host.RawState()).script("math.random = function() return 0.5 end");

    const auto started = runtime.ProcessCommandRequest(caster->sessionId, kCover, member->ActorId(), 1000U);
    INFO(ToString(started.error));
    REQUIRE(started.Succeeded());
    REQUIRE(runtime.TickBattleCommandsAt(caster->sessionId, 10000U).Succeeded());

    REQUIRE(Holds(*caster, kCoverStatusId));
    CHECK_FALSE(Holds(*caster, kCoveredId));
    const StatusEffect* covered = FindCombatStatus(member->statusEffects, kCoveredId);
    REQUIRE(covered != nullptr);
    CHECK(covered->sourceActorId == caster->ActorId());
    CHECK(covered->durationMs == 15000U);
    CHECK(covered->tier == 0U);
}

TEST_CASE("real Lua: a redirected hit is a forced miss on a Cover user holding Enhanced Decoy", "[map][lua][covered][decoy]")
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
    PrimeSecondSession(dbInterface.db, runtime, kCoverId);
    auto* member = runtime.Sessions().GetSession(seed.sessionId);
    auto* cover  = runtime.Sessions().GetSession(kCoverId);
    REQUIRE(member != nullptr);
    REQUIRE(cover != nullptr);
    for (MapSession* session : { member, cover })
    {
        REQUIRE(session->character.has_value());
        session->character->parameters.hp = session->character->parameters.hpMax = 5000U;
        session->character->parameters.mainSkillLevel                            = 30U;
        const auto plan                                                          = PlanLoginZoneIn(*session, zones);
        REQUIRE(plan.Succeeded());
        REQUIRE(runtime.Players().AddOrMovePlayer(*session, plan).Succeeded());
    }
    member->character->position = {};
    cover->character->position  = { 4.0, 0.0, 0.0, 0.0 };
    // Every roll draws zero: an unflagged swing always hits.
    sol::state_view(host.RawState()).script("math.random = function() return 0.0 end");
    REQUIRE(runtime.AddActorStatusEffect(member->sessionId, member->ActorId(), kCoveredId, 0U, 0U, 15U, 0U, cover->ActorId()).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(cover->sessionId, cover->ActorId(), kDecoy2Id, 0U, 0U, 300U, 0U).Succeeded());
    REQUIRE(runtime.AddActorStatusEffect(cover->sessionId, cover->ActorId(), kCoverStatusId, 1U, 0U, 300U, 0U).Succeeded());

    MobState& mob      = runtime.Mobs().GetOrCreate(kMobId);
    mob.actorId        = kMobId;
    mob.classId        = 2201407;
    mob.zoneId         = member->zoneId;
    mob.level          = 30;
    mob.hpMax          = 5000;
    mob.hp             = 5000;
    mob.position       = { 2.0, 0.0, 0.0, 0.0 };
    mob.homePosition   = mob.position;
    mob.combatDelayMs  = 4200U;
    mob.isHostile      = true;
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(member->ActorId(), 100.0);
    mob.lastTickMillis = 2900;

    const auto tick = runtime.TickMobAt(kMobId, 4200U);
    REQUIRE(tick.Succeeded());
    const auto rows = ReadRows(tick.clientSends);
    CHECK(cover->character->parameters.hp == 5000U);
    CHECK(member->character->parameters.hp == 5000U);
    CHECK(CountRows(rows, cover->ActorId(), kMissTextId) == 1U);
    CHECK(CountRows(rows, cover->ActorId(), kHitTextId) == 0U);
    CHECK(CountRows(rows, cover->ActorId(), kLossTextId) == 1U);
    CHECK(CountRows(rows, member->ActorId(), kMissTextId) == 0U);
    CHECK_FALSE(Holds(*cover, kDecoy2Id));
    CHECK(Holds(*member, kCoveredId));
}
