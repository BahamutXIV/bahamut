#include "actor/status_effect_catalog.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "mobskill.h"
#include "protocol/game/s2c/command_results.h"
#include "spell.h"
#include "zone/zone_in.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <vector>

namespace luaFixtures = bahamut::test::map_lua_runtime;

namespace
{

using namespace bahamut::map;

constexpr std::uint32_t kCommandPlayerId = 0x100U;
constexpr std::uint32_t kCommandMobId    = 0x902U;

// Lands one point on the target of every mob skill dispatch.
class SkillRecorderRuntime final : public IMapLuaRuntime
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
        const MobState& source, std::uint32_t zoneId, std::string_view, const BattleCommandRequest& request, const BattleCommandDispatchStats&) override
    {
        ++dispatches;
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

    std::size_t dispatches = 0U;
};

std::vector<bahamut::test::TestChar> OneCharacter()
{
    std::vector<bahamut::test::TestChar> characters;
    characters.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    return characters;
}

// An engaged list mob two yalms from the player, with the seeded skill rows.
struct SeededSkillFixture
{
    std::vector<bahamut::test::TestChar> characters = OneCharacter();
    ZoneRegistry                         zones      = MakeZoneRegistry();
    SkillRecorderRuntime                 lua;
    SeededMapRuntime                     runtime{ zones, lua };
    MobState*                            mob = nullptr;

    explicit SeededSkillFixture(std::initializer_list<std::uint32_t> skillIds)
    {
        PrimeLoggedInRuntime(runtime);
        auto* player = runtime.Sessions().GetSession(kCommandPlayerId);
        REQUIRE(player != nullptr);
        player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
        player->character->position                                            = { 0.0, 0.0, 0.0, 0.0 };

        const auto          rows = LoadMobSkillsList();
        MobSkillListCatalog lists;
        for (const std::uint32_t id : skillIds)
        {
            const auto row = std::find_if(rows.begin(), rows.end(), [id](const MobSkill& entry)
                                          {
                                              return entry.id == id;
                                          });
            REQUIRE(row != rows.end());
            REQUIRE(runtime.BattleCommands().Register(id, row->battle));
            lists.Add(5044U, id);
        }
        runtime.SetMobSkillLists(std::move(lists));

        mob          = &runtime.Mobs().GetOrCreate(kCommandMobId);
        mob->actorId = kCommandMobId;
        mob->zoneId  = player->zoneId;
        mob->level   = 30;
        mob->hp = mob->hpMax = 5000;
        mob->position = mob->homePosition = { 2.0, 0.0, 0.0, 0.0 };
        mob->isHostile                    = true;
        mob->noAutoAttack                 = true;
        mob->skillListId                  = 5044U;
        mob->currentAIState               = MobAIState::Engaged;
        mob->enmity.AddEnmity(kCommandPlayerId, 100.0);
    }
};

std::size_t CommandRows(const std::vector<bahamut::protocol::SubPacket>& packets, std::uint16_t commandId)
{
    using namespace bahamut::protocol::map;
    return static_cast<std::size_t>(std::count_if(packets.begin(), packets.end(), [commandId](const auto& packet)
                                                  {
                                                      return (HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX00) ||
                                                              HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01)) &&
                                                             ReadUInt16At(packet.payload, kCommandResultCommandIdOffset) == commandId;
                                                  }));
}

std::vector<std::uint32_t> ResultTargets(const std::vector<bahamut::protocol::SubPacket>& packets, std::uint16_t commandId)
{
    using namespace bahamut::protocol::map;
    std::vector<std::uint32_t> targets;
    for (const auto& packet : packets)
    {
        const bool x01 = HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX01);
        const bool x10 = HasOpcode(packet, bahamut::protocol::MapServerOpcode::CommandResultX10);
        if ((!x01 && !x10) || ReadUInt16At(packet.payload, kCommandResultCommandIdOffset) != commandId)
        {
            continue;
        }
        const std::uint32_t count = ReadUInt32At(packet.payload, kCommandResultCountOffset);
        for (std::uint32_t index = 0U; index < count; ++index)
        {
            targets.push_back(ReadUInt32At(packet.payload, x01 ? kCommandResultX01TargetIdOffset : kCommandResultX10TargetIdsOffset + index * 4U));
        }
    }
    std::sort(targets.begin(), targets.end());
    return targets;
}

// Adds a player beside the command player and one outside the area, all at full health.
void AddAreaBystanders(MapRuntime& runtime, std::vector<bahamut::test::TestChar>& characters, double nearX, double farX)
{
    for (const auto& [sessionId, x] : { std::pair{ 0x200U, nearX }, std::pair{ 0x300U, farX } })
    {
        PrimeSecondSession(characters, runtime, sessionId);
        auto* player = runtime.Sessions().GetSession(sessionId);
        REQUIRE(player != nullptr);
        player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
        player->character->position                                            = { x, 0.0, 0.0, 0.0 };
    }
}

} // namespace

TEST_CASE("Goblin bombs wait for 1000 TP and spend it", "[map][mob][mob-command-data]")
{
    SeededSkillFixture fixture({ 23311U, 23312U, 23315U });
    MobState&          mob = *fixture.mob;

    mob.tp = 999U;
    REQUIRE(fixture.runtime.TickMobAt(kCommandMobId, 1000U).Succeeded());
    CHECK_FALSE(mob.activeSkillRequest);

    mob.tp = 1000U;
    REQUIRE(fixture.runtime.TickMobAt(kCommandMobId, 2000U).Succeeded());
    REQUIRE(mob.activeSkillRequest);
    REQUIRE(fixture.runtime.TickMobAt(kCommandMobId, mob.skillResolveMillis).Succeeded());
    CHECK(fixture.lua.dispatches == 1U);
    CHECK(mob.tp == 0U);
}

TEST_CASE("An instant mob skill sends no readies line and resolves on the next tick", "[map][mob][mob-command-data]")
{
    constexpr std::uint16_t kSlumberSpores = 23250U;
    SeededSkillFixture      fixture({ kSlumberSpores });
    MobState&               mob = *fixture.mob;

    const auto queued = fixture.runtime.TickMobAt(kCommandMobId, 1000U);
    REQUIRE(queued.Succeeded());
    REQUIRE(mob.activeSkillRequest);
    CHECK_FALSE(mob.readyingSkill);
    CHECK(CommandRows(queued.clientSends, kSlumberSpores) == 0U);

    const auto resolved = fixture.runtime.TickMobAt(kCommandMobId, 1001U);
    REQUIRE(resolved.Succeeded());
    CHECK(fixture.lua.dispatches == 1U);
    CHECK(CommandRows(resolved.clientSends, kSlumberSpores) == 1U);
}

TEST_CASE("A monster's Silence resolves after its sheet cast time", "[map][lua][mob][mob-command-data]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kActorId   = 0x40001001U;
    constexpr std::uint32_t kSpellList = 6035U;
    constexpr std::uint16_t kSilence   = 28636U;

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
    player->character->position                                            = { 0.0, 0.0, 0.0, 0.0 };
    const auto plan                                                        = PlanLoginZoneIn(*player, zones);
    REQUIRE(plan.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());

    for (const auto& row : LoadSpellList())
    {
        if (row.id == kSilence)
        {
            REQUIRE(runtime.BattleCommands().Register(row.id, row.battle));
        }
    }
    REQUIRE(runtime.BattleCommands().Lookup(kSilence));

    const auto lists = QueryMobSpellLists{}.GetMobSpellLists();
    REQUIRE(lists.Succeeded());
    const auto* spells = lists.catalog.Find(kSpellList);
    REQUIRE(spells != nullptr);
    REQUIRE(std::find(spells->begin(), spells->end(), kSilence) != spells->end());

    MobState& mob = runtime.Mobs().GetOrCreate(kActorId);
    mob.actorId   = kActorId;
    mob.zoneId    = player->zoneId;
    mob.level     = 50U;
    mob.hp = mob.hpMax = 5000U;
    mob.mp = mob.mpMax = 2000U;
    mob.position = mob.homePosition = { 5.0, 0.0, 0.0, 0.0 };
    mob.isHostile                   = true;
    mob.isCaster                    = true;
    mob.spellListId                 = kSpellList;
    // Every other spell on the list is held on cooldown.
    for (const std::uint32_t id : *spells)
    {
        if (id != kSilence)
        {
            mob.spellReadyAt[id] = 1000000U;
        }
    }
    mob.combatDecisionDraw = []
    {
        return 0.0;
    };
    mob.noAutoAttack   = true;
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(player->ActorId(), 100.0);
    runtime.SetMobSpellLists(lists.catalog);

    const auto started = runtime.TickMobAt(kActorId, 10000U);
    REQUIRE(started.Succeeded());
    REQUIRE(mob.casting);
    REQUIRE(mob.spellId == kSilence);
    CHECK(std::any_of(started.clientSends.begin(), started.clientSends.end(), [](const auto& packet)
                      {
                          return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorSubStat);
                      }));

    const auto early = runtime.TickMobAt(kActorId, 10999U);
    REQUIRE(early.Succeeded());
    CHECK(mob.casting);
    CHECK(CommandRows(early.clientSends, kSilence) == 0U);

    const auto completed = runtime.TickMobAt(kActorId, 11000U);
    REQUIRE(completed.Succeeded());
    CHECK_FALSE(mob.casting);
    CHECK(CommandRows(completed.clientSends, kSilence) != 0U);
}

TEST_CASE("A monster skill area is centred on its target", "[map][mob][mob-command-data]")
{
    constexpr std::uint16_t kGerminate = 23087U;
    SeededSkillFixture      fixture({ kGerminate });
    MobState&               mob = *fixture.mob;
    mob.position = mob.homePosition = { 10.0, 0.0, 0.0, 0.0 };
    AddAreaBystanders(fixture.runtime, fixture.characters, -3.0, -12.0);

    mob.tp = 3000U;
    REQUIRE(fixture.runtime.TickMobAt(kCommandMobId, 1000U).Succeeded());
    REQUIRE(mob.activeSkillRequest);
    const auto resolved = fixture.runtime.TickMobAt(kCommandMobId, mob.skillResolveMillis);
    REQUIRE(resolved.Succeeded());
    CHECK(fixture.lua.dispatches == 2U);
    CHECK(ResultTargets(resolved.clientSends, kGerminate) == std::vector<std::uint32_t>{ kCommandPlayerId, 0x200U });
}

TEST_CASE("A monster spell area is centred on its target", "[map][lua][mob][mob-command-data]")
{
    constexpr std::uint32_t kSpellList = 6001U;
    constexpr std::uint16_t kSilence   = 28636U;
    constexpr std::uint16_t kBlizzard  = 28938U;

    auto                  characters = OneCharacter();
    ZoneRegistry          zones      = MakeZoneRegistry();
    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime     lua(host);
    SeededMapRuntime      runtime(zones, lua);
    auto                  statuses = LoadStatusEffectCatalog();
    REQUIRE(statuses.Succeeded());
    runtime.SetStatusEffectCatalog(std::move(statuses.catalog));
    // The harness login helper does not run against the production Lua host.
    const auto join = [&](std::uint32_t sessionId, double x)
    {
        if (sessionId != kCommandPlayerId)
        {
            CharacterCore other = MakeCharacter();
            other.id            = sessionId;
            characters.push_back(bahamut::test::TestChar::Create(std::move(other)));
        }
        REQUIRE(runtime.ProcessSessionBegin({ sessionId, true }).Succeeded());
        auto* player = runtime.Sessions().GetSession(sessionId);
        REQUIRE(player != nullptr);
        player->character->parameters.hp = player->character->parameters.hpMax = 20000U;
        player->character->position                                            = { x, 0.0, 0.0, 0.0 };
        const auto plan                                                        = PlanLoginZoneIn(*player, zones);
        REQUIRE(plan.Succeeded());
        REQUIRE(runtime.Players().AddOrMovePlayer(*player, plan).Succeeded());
    };
    join(kCommandPlayerId, 0.0);
    join(0x200U, -3.0);
    join(0x300U, -9.0);

    const bool          deals    = GENERATE(false, true);
    const std::uint16_t spellId  = deals ? kBlizzard : kSilence;
    std::uint32_t       statusId = 0U;
    for (const auto& row : LoadSpellList())
    {
        if (row.id == spellId)
        {
            statusId = row.battle.statusId;
            REQUIRE(runtime.BattleCommands().Register(row.id, row.battle));
        }
    }
    REQUIRE(runtime.BattleCommands().Lookup(spellId));
    MobSpellListCatalog lists;
    lists.Add(kSpellList, spellId);
    runtime.SetMobSpellLists(std::move(lists));

    const std::uint32_t mobActorId = MakeContentNpcActorId(23001U, 14U);
    MobState&           mob        = runtime.Mobs().GetOrCreate(mobActorId);
    mob.actorId                    = mobActorId;
    mob.zoneId                     = 23001U;
    mob.level                      = 20U;
    mob.hp = mob.hpMax = 5000U;
    mob.mp = mob.mpMax = 2000U;
    mob.magicAccuracy  = 1000U;
    mob.position = mob.homePosition = { 10.0, 0.0, 0.0, 0.0 };
    mob.isHostile                   = true;
    mob.isCaster                    = true;
    mob.isNotorious                 = true;
    mob.noAutoAttack                = true;
    mob.spellListId                 = kSpellList;
    mob.combatDecisionDraw          = []
    {
        return 0.0;
    };
    mob.currentAIState = MobAIState::Engaged;
    mob.enmity.AddEnmity(kCommandPlayerId, 100.0);

    // A high draw passes the resist roll, a low one lands the status (rolled per target).
    sol::state_view state(host.RawState());
    const char*     draws = deals ? "math.random = function() return 0.99 end"
                                  : "local i = 0; math.random = function() i = i + 1; return i % 2 == 1 and 0.99 or 0.0 end";
    REQUIRE(state.safe_script(draws, sol::script_pass_on_error).valid());

    REQUIRE(runtime.TickMobAt(mobActorId, 10000U).Succeeded());
    REQUIRE(mob.casting);
    const auto completed = runtime.TickMobAt(mobActorId, 14000U);
    REQUIRE(completed.Succeeded());
    CHECK_FALSE(mob.casting);

    const auto* nearby  = runtime.Sessions().GetSession(0x200U);
    const auto* outside = runtime.Sessions().GetSession(0x300U);
    const auto* primary = runtime.Sessions().GetSession(kCommandPlayerId);
    REQUIRE((primary != nullptr && nearby != nullptr && outside != nullptr));
    if (deals)
    {
        CHECK(primary->character->parameters.hp < 20000U);
        CHECK(nearby->character->parameters.hp < 20000U);
        CHECK(outside->character->parameters.hp == 20000U);
        CHECK(ResultTargets(completed.clientSends, spellId) == std::vector<std::uint32_t>{ kCommandPlayerId, 0x200U });
    }
    else
    {
        REQUIRE(statusId != 0U);
        CHECK(primary->statusEffects.HasActiveStatus(statusId, 14000U));
        CHECK(nearby->statusEffects.HasActiveStatus(statusId, 14000U));
        CHECK_FALSE(outside->statusEffects.HasActiveStatus(statusId, 14000U));
    }
}
