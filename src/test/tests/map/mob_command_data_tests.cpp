#include "actor/status_effect_catalog.h"
#include "battle/combat_status.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "mob/mob_skill_list.h"
#include "mob/mob_spell_list.h"
#include "mobskill.h"
#include "protocol/game/s2c/command_results.h"
#include "spell.h"
#include "zone/zone_in.h"

#include <array>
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

constexpr std::uint32_t kListMobActorId = 0x40001001U;
constexpr std::uint32_t kSecondPlayerId = 0x101U;
constexpr std::uint16_t kListMobTp      = 3000U;

struct ResultRow
{
    std::uint16_t commandId;
    std::uint32_t targetActorId;
    std::uint16_t amount;
    std::uint16_t textId;
};

std::vector<ResultRow> ResultRows(const std::vector<bahamut::protocol::SubPacket>& packets)
{
    using namespace bahamut::protocol::map;
    std::vector<ResultRow> rows;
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
            rows.push_back({ ReadUInt16At(packet.payload, kCommandResultCommandIdOffset),
                             ReadUInt32At(packet.payload, targetOffset),
                             ReadUInt16At(packet.payload, amountOffset),
                             ReadUInt16At(packet.payload, textOffset) });
        }
    }
    return rows;
}

std::vector<ResultRow> RowsFor(const std::vector<bahamut::protocol::SubPacket>& packets, std::uint16_t commandId)
{
    auto rows = ResultRows(packets);
    std::erase_if(rows, [commandId](const ResultRow& row)
                  {
                      return row.commandId != commandId;
                  });
    return rows;
}

MapSession MakeSkillSeed()
{
    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    return seed;
}

// The seeded skill rows run by the shipped Lua, a list monster two yalms from the player.
struct LuaSkillFixture
{
    MapSession                                                seed = MakeSkillSeed();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ *seed.character };
    ZoneRegistry                                              zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host{ luaFixtures::ProjectScriptsRoot() };
    LuaHostMapRuntime                                         mapLua{ host };
    SeededMapRuntime                                          runtime{ zones, mapLua };
    std::vector<MobSkill>                                     skills = LoadMobSkillsList();
    MobState*                                                 mob    = nullptr;

    LuaSkillFixture()
    {
        auto statuses = LoadStatusEffectCatalog();
        REQUIRE(statuses.Succeeded());
        runtime.SetStatusEffectCatalog(std::move(statuses.catalog));
        AddPlayer(seed.sessionId, { 0.0, 0.0, 0.0, 0.0 });

        mob          = &runtime.Mobs().GetOrCreate(kListMobActorId);
        mob->actorId = kListMobActorId;
        mob->zoneId  = Player().zoneId;
        mob->level   = 30;
        mob->hp = mob->hpMax = 5000;
        mob->position = mob->homePosition = { 2.0, 0.0, 0.0, 0.0 };
        mob->isHostile                    = true;
        mob->noAutoAttack                 = true;
        mob->skillListId                  = 5044U;
        mob->currentAIState               = MobAIState::Engaged;
        mob->enmity.AddEnmity(Player().ActorId(), 100.0);
    }

    MapSession& Player(std::uint32_t sessionId = 0x100U)
    {
        auto* player = runtime.Sessions().GetSession(sessionId);
        REQUIRE(player != nullptr);
        REQUIRE(player->character.has_value());
        return *player;
    }

    void AddPlayer(std::uint32_t sessionId, const CharacterPosition& position)
    {
        REQUIRE(runtime.ProcessSessionBegin({ sessionId, true }).Succeeded());
        MapSession& player                 = Player(sessionId);
        player.character->parameters.hp    = 20000U;
        player.character->parameters.hpMax = 20000U;
        player.character->position         = position;
        const auto plan                    = PlanLoginZoneIn(player, zones);
        REQUIRE(plan.Succeeded());
        REQUIRE(runtime.Players().AddOrMovePlayer(player, plan).Succeeded());
    }

    void AddSecondPlayer(const CharacterPosition& position)
    {
        auto second = *seed.character;
        second.id   = kSecondPlayerId;
        second.name = "Second";
        dbInterface.db.AddCharacter(std::move(second));
        AddPlayer(kSecondPlayerId, position);
    }

    // Puts one skill on the monster's list with TP to use it at once.
    BattleCommandSpec Use(std::uint16_t skillId)
    {
        const auto row = std::find_if(skills.begin(), skills.end(), [skillId](const MobSkill& entry)
                                      {
                                          return entry.id == skillId;
                                      });
        REQUIRE(row != skills.end());
        REQUIRE(runtime.BattleCommands().Register(skillId, row->battle));
        MobSkillListCatalog lists;
        lists.Add(5044U, skillId);
        runtime.SetMobSkillLists(std::move(lists));
        mob->tp              = kListMobTp;
        mob->nextSkillMillis = 0U;
        const auto spec      = runtime.BattleCommands().Lookup(skillId);
        REQUIRE(spec.has_value());
        return *spec;
    }

    // Queues the listed skill, then resolves it when its cast ends.
    std::vector<bahamut::protocol::SubPacket> Resolve(std::uint16_t skillId, std::uint64_t nowMillis)
    {
        REQUIRE(runtime.TickMobAt(kListMobActorId, nowMillis).Succeeded());
        REQUIRE(mob->activeSkillRequest);
        REQUIRE(mob->activeSkillRequest->commandId == skillId);
        auto resolved = runtime.TickMobAt(kListMobActorId, std::max(mob->skillResolveMillis, nowMillis + 1U));
        REQUIRE(resolved.Succeeded());
        return std::move(resolved.clientSends);
    }
};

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

TEST_CASE("Non-damaging monster skills leave the player's HP alone", "[map][lua][mob][mob-command-data]")
{
    constexpr std::array<std::uint16_t, 28> kSkillIds{
        23011U, 23023U, 23034U, 23062U, 23081U, 23094U, 23097U, 23119U, 23140U, 23143U, 23156U, 23157U, 23160U, 23161U, 23162U, 23163U, 23164U, 23165U, 23189U, 23190U, 23196U, 23229U, 23236U, 23259U, 23306U, 23380U, 23396U, 23560U
    };
    LuaSkillFixture fixture;
    std::uint64_t   nowMillis = 10000U;
    for (const std::uint16_t skillId : kSkillIds)
    {
        CAPTURE(skillId);
        const auto spec  = fixture.Use(skillId);
        const auto sends = fixture.Resolve(skillId, nowMillis);
        CHECK(fixture.Player().character->parameters.hp == 20000U);
        const auto rows = RowsFor(sends, skillId);
        REQUIRE(rows.size() == 1U);
        CHECK(rows.front().targetActorId == fixture.Player().ActorId());
        CHECK(rows.front().amount == 0U);
        CHECK_FALSE(fixture.mob->activeSkillRequest);
        CHECK(fixture.mob->tp == kListMobTp - spec.tpCost);
        nowMillis += 20000U;
    }

    // The Gigantoad commands never start on a monster outside that cohort.
    constexpr std::array<std::uint16_t, 2> kCohortIds{ 23264U, 23269U };
    for (const std::uint16_t skillId : kCohortIds)
    {
        CAPTURE(skillId);
        static_cast<void>(fixture.Use(skillId));
        REQUIRE(fixture.runtime.TickMobAt(kListMobActorId, nowMillis).Succeeded());
        CHECK_FALSE(fixture.mob->activeSkillRequest);
        nowMillis += 20000U;
    }
}

TEST_CASE("A monster uses a non-damaging skill again after its recast", "[map][lua][mob][mob-command-data]")
{
    constexpr std::uint16_t kShriek = 23081U;
    LuaSkillFixture         fixture;
    const auto              spec = fixture.Use(kShriek);
    static_cast<void>(fixture.Resolve(kShriek, 10000U));
    CHECK_FALSE(fixture.mob->activeSkillRequest);

    fixture.mob->tp               = kListMobTp;
    const std::uint64_t readyAtMs = 10000U + spec.castTimeMs + static_cast<std::uint64_t>(spec.recastSeconds) * 1000U;
    REQUIRE(fixture.runtime.TickMobAt(kListMobActorId, readyAtMs - 1U).Succeeded());
    CHECK_FALSE(fixture.mob->activeSkillRequest);
    REQUIRE(fixture.runtime.TickMobAt(kListMobActorId, readyAtMs).Succeeded());
    REQUIRE(fixture.mob->activeSkillRequest);
    CHECK(fixture.mob->activeSkillRequest->commandId == kShriek);
}

TEST_CASE("A non-damaging area skill gives each target its own empty row", "[map][lua][mob][mob-command-data]")
{
    LuaSkillFixture fixture;

    SECTION("a circle reaches both players")
    {
        constexpr std::uint16_t kBellowingGrunt = 23157U;
        fixture.AddSecondPlayer({ 2.0, 0.0, 8.0, 0.0 });
        static_cast<void>(fixture.Use(kBellowingGrunt));
        const auto rows = RowsFor(fixture.Resolve(kBellowingGrunt, 10000U), kBellowingGrunt);
        REQUIRE(rows.size() == 2U);
        CHECK(rows[0].targetActorId != rows[1].targetActorId);
        CHECK(rows[0].amount == 0U);
        CHECK(rows[1].amount == 0U);
        CHECK(fixture.Player().character->parameters.hp == 20000U);
        CHECK(fixture.Player(kSecondPlayerId).character->parameters.hp == 20000U);
    }

    SECTION("a cone leaves out the player behind the monster")
    {
        constexpr std::uint16_t kStoneGaze = 23023U;
        fixture.AddSecondPlayer({ 5.0, 0.0, 0.0, 0.0 });
        static_cast<void>(fixture.Use(kStoneGaze));
        const auto rows = RowsFor(fixture.Resolve(kStoneGaze, 10000U), kStoneGaze);
        REQUIRE(rows.size() == 1U);
        CHECK(rows.front().targetActorId == fixture.Player().ActorId());
        CHECK(rows.front().amount == 0U);
        CHECK(fixture.Player().character->parameters.hp == 20000U);
        CHECK(fixture.Player(kSecondPlayerId).character->parameters.hp == 20000U);
    }
}

TEST_CASE("Decoy answers a non-damaging ranged monster skill once", "[map][lua][mob][mob-command-data][decoy]")
{
    constexpr std::uint16_t kBrainSpike = 23140U;
    constexpr std::uint32_t kDecoyId    = 223108U;
    constexpr std::uint16_t kLossTextId = 30331U;
    LuaSkillFixture         fixture;
    REQUIRE(fixture.runtime.AddActorStatusEffect(fixture.Player().sessionId, fixture.Player().ActorId(), kDecoyId, 0U, 0U, 300U, 0U).Succeeded());
    REQUIRE(FindCombatStatus(fixture.Player().statusEffects, kDecoyId) != nullptr);
    const auto losses = [](const std::vector<ResultRow>& rows)
    {
        return std::count_if(rows.begin(), rows.end(), [](const ResultRow& row)
                             {
                                 return row.textId == kLossTextId;
                             });
    };

    static_cast<void>(fixture.Use(kBrainSpike));
    CHECK(losses(ResultRows(fixture.Resolve(kBrainSpike, 10000U))) == 1);
    CHECK(fixture.Player().character->parameters.hp == 20000U);
    CHECK(FindCombatStatus(fixture.Player().statusEffects, kDecoyId) == nullptr);

    static_cast<void>(fixture.Use(kBrainSpike));
    CHECK(losses(ResultRows(fixture.Resolve(kBrainSpike, 30000U))) == 0);
    CHECK(fixture.Player().character->parameters.hp == 20000U);
}

TEST_CASE("A damaging monster skill beside them still hurts", "[map][lua][mob][mob-command-data]")
{
    constexpr std::uint16_t kWingClipper = 23394U;
    LuaSkillFixture         fixture;
    // No resist and no critical hit.
    sol::state_view(fixture.host.RawState()).script("math.random = function() return 0.99 end");
    static_cast<void>(fixture.Use(kWingClipper));
    const auto rows = RowsFor(fixture.Resolve(kWingClipper, 10000U), kWingClipper);
    REQUIRE(rows.size() == 1U);
    CHECK(rows.front().amount > 0U);
    CHECK(fixture.Player().character->parameters.hp < 20000U);
}
