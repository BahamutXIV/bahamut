#include "command/command_acquisition.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_internal.h"
#include "utils/charutils.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>

namespace luaFixtures = bahamut::test::map_lua_runtime;

namespace
{

bahamut::map::CharacterCore CharacterAtLevel(const bahamut::ClassId classId, const std::uint16_t level)
{
    auto character = *luaFixtures::MakeSession().character;
    character.statusEffects.clear();
    character.currentJob           = bahamut::kNoClassId;
    character.parameters.mainSkill = classId;
    REQUIRE(character.classLevels.SetLevelForClassId(classId, level));
    return character;
}

} // namespace

// Values are the trait sheet rows in sql/battle_traits.sql. Auto-refresh (27330,
// 27370) has no field to land in.
TEST_CASE("stat traits sum by active class and level", "[map][traits][database]")
{
    using namespace bahamut;
    using namespace bahamut::map;

    const auto commands = LoadCommandAcquisition();
    const auto collect  = [&commands](const ClassId classId, const std::uint16_t level)
    {
        return CollectPlayerTraitBonuses(CharacterAtLevel(classId, level), commands);
    };

    CHECK(collect(ClassId::Pug, 50) == PlayerTraitBonuses{ .accuracy = 8, .evasion = 8, .attack = 18, .criticalHitAttackPower = 10 });
    CHECK(collect(ClassId::Gla, 50) == PlayerTraitBonuses{ .defense = 30, .criticalHitResilience = 10, .blockRate = 10 });
    CHECK(collect(ClassId::Mrd, 50) == PlayerTraitBonuses{ .attack = 8, .defense = 18, .criticalHitEvasion = 10, .parry = 8 });
    CHECK(collect(ClassId::Arc, 50) == PlayerTraitBonuses{ .accuracy = 18, .evasion = 8, .criticalHitRating = 10, .criticalHitEvasion = 10 });
    CHECK(collect(ClassId::Lnc, 50) == PlayerTraitBonuses{ .attack = 30, .criticalHitRating = 10, .storeTp = 50 });
    CHECK(collect(ClassId::Thm, 50) == PlayerTraitBonuses{ .attackMagicPotency = 18, .enfeeblingMagicPotency = 18, .magicCritPotency = 10 });
    CHECK(collect(ClassId::Cnj, 50) == PlayerTraitBonuses{ .healingMagicPotency = 18, .enhancementMagicPotency = 8, .magicAccuracy = 8 });

    CHECK(collect(ClassId::Gla, 7) == PlayerTraitBonuses{});
    CHECK(collect(ClassId::Gla, 8) == PlayerTraitBonuses{ .defense = 8 });
    CHECK(collect(ClassId::Thm, 31).enfeeblingMagicPotency == 8);
    CHECK(collect(ClassId::Thm, 32).enfeeblingMagicPotency == 18);
    CHECK(collect(ClassId::Cnj, 27).healingMagicPotency == 8);
    CHECK(collect(ClassId::Cnj, 28).healingMagicPotency == 18);

    // A stored id of another class's trait adds nothing.
    auto gladiator             = CharacterAtLevel(ClassId::Gla, 1);
    gladiator.acquiredCommands = { 27290U };
    CHECK(CollectPlayerTraitBonuses(gladiator, commands) == PlayerTraitBonuses{});
}

TEST_CASE("stat traits reach player parameters and combat dispatch", "[map][lua][traits][database]")
{
    using namespace bahamut;
    using namespace bahamut::map;

    auto                                                      seed = luaFixtures::MakeSession();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());
    LuaHostMapRuntime                                         lua(host);
    SeededMapRuntime                                          runtime(zones, lua);
    const auto                                                loaded = LoadCommandAcquisition();

    for (const ClassId classId : std::array{ ClassId::Gla, ClassId::Lnc, ClassId::Cnj })
    {
        CAPTURE(static_cast<std::uint32_t>(ClassIdValue<std::uint8_t>(classId)));
        auto untraited     = CharacterAtLevel(classId, 50);
        auto traited       = untraited;
        runtime.Commands() = MakeDeclaredCommandAcquisition();
        REQUIRE(runtime.RecalculateCharacterStats(untraited));
        runtime.Commands() = loaded;
        REQUIRE(runtime.RecalculateCharacterStats(traited));
        const auto  bonus = CollectPlayerTraitBonuses(traited, loaded);
        const auto& was   = untraited.parameters;
        const auto& now   = traited.parameters;
        CHECK(now.attack == was.attack + bonus.attack);
        CHECK(now.defense == was.defense + bonus.defense);
        CHECK(now.accuracy == was.accuracy + bonus.accuracy);
        CHECK(now.magicAccuracy == was.magicAccuracy + bonus.magicAccuracy);
        CHECK(now.healingMagicPotency == was.healingMagicPotency + bonus.healingMagicPotency);
        CHECK(now.enhancementMagicPotency == was.enhancementMagicPotency + bonus.enhancementMagicPotency);
        CHECK(now.criticalHitResilience == bonus.criticalHitResilience);
        CHECK(now.blockRate == bonus.blockRate);
        CHECK(now.storeTp == bonus.storeTp);
        CHECK(traited.battleTemp.generalParameters[17] == now.attack);
    }

    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    const auto actorId = player->character->id;

    const auto become = [&](const ClassId classId)
    {
        *player->character = CharacterAtLevel(classId, 50);
        runtime.Commands() = loaded;
        REQUIRE(runtime.RecalculatePlayerStats(*player));
    };
    const auto dispatch = [&](const std::uint32_t source, const std::uint32_t target, const BattleCommandType type)
    {
        BattleCommandDispatchStats stats;
        ApplyCombatStatModifiers(stats, runtime.Sessions(), runtime.Mobs(), source, target, type);
        return stats;
    };
    constexpr std::uint32_t kNoActor = 0x40009999U;

    become(ClassId::Arc);
    CHECK(dispatch(actorId, kNoActor, BattleCommandType::WeaponSkill).sourceCritRating == 10U);
    CHECK(dispatch(actorId, kNoActor, BattleCommandType::Magic).sourceCritRating == 0U);
    CHECK(dispatch(kNoActor, actorId, BattleCommandType::AutoAttack).targetCritEvasion == 10U);
    CHECK(dispatch(kNoActor, actorId, BattleCommandType::Magic).targetCritEvasion == 0U);

    become(ClassId::Thm);
    CHECK(dispatch(actorId, kNoActor, BattleCommandType::Magic).sourceCritPower == 10U);
    CHECK(dispatch(actorId, kNoActor, BattleCommandType::WeaponSkill).sourceCritPower == 0U);

    become(ClassId::Gla);
    CHECK(player->criticalHitResilience == 10U);
}

TEST_CASE("Minuet of Rigor raises the dispatched magic accuracy", "[map][lua][effects][traits][database]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    constexpr std::uint32_t kMinuetStatus = 223256U;
    constexpr std::uint32_t kNoActor      = 0x40009999U;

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
    REQUIRE(player->character.has_value());
    const auto actorId = player->character->id;
    *player->character = CharacterAtLevel(ClassId::Cnj, 50);
    runtime.Commands() = LoadCommandAcquisition();
    REQUIRE(runtime.RecalculatePlayerStats(*player));

    const auto filled = [&]
    {
        BattleCommandDispatchStats stats;
        FillMagicDispatchStats(stats, *player, *player);
        return stats;
    };
    const auto dispatched = [&]
    {
        auto stats = filled();
        ApplyCombatStatModifiers(stats, runtime.Sessions(), runtime.Mobs(), actorId, kNoActor, BattleCommandType::Magic);
        return stats.sourceMagicAccuracy;
    };

    // The trait is already in the base value, so it is not added again.
    const auto base = filled().sourceMagicAccuracy;
    CHECK(dispatched() == base);

    REQUIRE(runtime.AddActorStatusEffect(seed.sessionId, actorId, kMinuetStatus, 1U, 35U, 180U, 0U).Succeeded());
    CHECK(dispatched() == base + 35);

    REQUIRE(runtime.RemoveActorStatusEffect(seed.sessionId, actorId, kMinuetStatus).Succeeded());
    CHECK(dispatched() == base);
}
