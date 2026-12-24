#include "ability.h"
#include "command/command_acquisition.h"
#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_internal.h"
#include "map_runtime_tests_common.h"
#include "mob/mob_command_position.h"
#include "utils/charutils.h"
#include "weapon_skill.h"
#include "zone/zone_in.h"

#include <catch2/catch_test_macros.hpp>

namespace luaFixtures = bahamut::test::map_lua_runtime;

// The player auto-attack and weaponskill stat ratio read the live dispatch:
// class, attributes, weapon damage and delay, and the mob's defense.
TEST_CASE("a Lv27 GLA with a 2.5 s sword hits a Lv30 mob inside the joined bands", "[map][lua][physical][physical-dispatch]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t kSwordItemId    = 4030010U;
    constexpr std::uint64_t kSwordServerId  = 9001U;
    constexpr std::uint16_t kFastBlade      = 27150U;
    constexpr std::uint32_t kMobId          = 0x40001001U;
    constexpr std::uint32_t kMobHp          = 100000U;
    constexpr std::uint16_t kGladiatorClass = 3U;
    constexpr std::uint16_t kSwordDamage    = 23U;
    constexpr std::uint32_t kSwordDelayMs   = 2500U;
    constexpr std::uint16_t kMobLevel       = 30U;
    constexpr std::uint16_t kMobEvasion     = 14U + 4U * kMobLevel;
    constexpr std::uint16_t kMobDefense     = 16U + 4U * kMobLevel;
    constexpr std::uint16_t kMobVitality    = 12U + 3U * kMobLevel + kMobLevel / 5U;

    auto seed = luaFixtures::MakeSession();
    seed.character->statusEffects.clear();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(*seed.character);
    auto                                                      zones = luaFixtures::MakeZoneRegistry();
    bahamut::lua::LuaHost                                     host(luaFixtures::ProjectScriptsRoot());

    MapLuaItemEntry sword;
    sword.itemId            = kSwordItemId;
    sword.name              = "Test Sword";
    sword.category          = "Sword";
    sword.maxStack          = 1U;
    sword.mainSkill         = kGladiatorClass;
    sword.weaponDamagePower = kSwordDamage;
    sword.damageIntervalMs  = kSwordDelayMs;
    LuaHostMapRuntime lua(host, {}, {}, { sword });
    SeededMapRuntime  runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ seed.sessionId, true }).Succeeded());
    auto* player = runtime.Sessions().GetSession(seed.sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    auto& character                     = *player->character;
    character.parameters.mainSkill      = bahamut::ClassIdFromValue(kGladiatorClass);
    character.parameters.mainSkillLevel = 27U;
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(kGladiatorClass), 27U));
    character.currentJob    = bahamut::kNoClassId;
    character.parameters.hp = character.parameters.hpMax = 1000U;
    character.parameters.mp = character.parameters.mpMax = 100U;
    character.parameters.tp                              = 3000U;
    character.actorState                                 = bahamut::protocol::map::kSetActorStateActive;
    character.position                                   = {};
    character.acquiredCommands                           = { kFastBlade };
    character.hotbar.classId                             = bahamut::ClassIdFromValue(kGladiatorClass);
    character.hotbar.entries                             = { { 0U, kFastBlade, 0U } };
    player->statusEffects.RemoveAll();
    character.statusEffects.clear();
    runtime.Commands() = LoadCommandAcquisition();
    for (const auto& skill : LoadWeaponSkillsList())
    {
        REQUIRE(runtime.BattleCommands().Register(skill.id, skill.battle));
    }
    const auto login = PlanLoginZoneIn(*player, zones);
    REQUIRE(login.Succeeded());
    REQUIRE(runtime.Players().AddOrMovePlayer(*player, login).Succeeded());

    // Own the sword and hold it in the main hand.
    CharacterItemPackage* normal = nullptr;
    for (CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            normal = &package;
        }
    }
    if (normal == nullptr)
    {
        character.itemPackages.push_back({ kCharacterItemPackageNormal, {} });
        normal = &character.itemPackages.back();
    }
    normal->items.push_back({ kSwordServerId, kSwordItemId, 1U, 1U, std::nullopt, std::nullopt });
    character.activeEquipment.entries.clear();
    character.activeEquipment.entries.push_back({ 0U, kSwordServerId, kSwordItemId, normal->items.size() - 1U });
    // Spend the 22 bonus points of Lv27 as the expected GLA does: STR and MND to the cap of 11.
    character.attributeAllocation.strength = 11U;
    character.attributeAllocation.mind     = 11U;
    // The login projected Lv1 parameters; project the Lv27 ones the swing reads.
    REQUIRE(RecalculatePlayerParameters(character));
    CopyPlayerParametersToBattleEntity(character.parameters, *player);

    auto& mob              = runtime.Mobs().GetOrCreate(kMobId);
    mob.zoneId             = player->zoneId;
    mob.hp                 = kMobHp;
    mob.hpMax              = kMobHp;
    mob.level              = kMobLevel;
    mob.defense            = kMobDefense;
    mob.vitality           = kMobVitality;
    mob.evasion            = kMobEvasion;
    mob.criticalHitEvasion = 0U;
    mob.position           = { 0.0, 0.0, 0.0, 0.0 };
    mob.homePosition       = mob.position;
    mob.isHostile          = true;
    mob.noExperience       = true;
    mob.currentAIState     = MobAIState::Engaged;

    // Each swing draws a hit, an even variance roll and no crit, in that order.
    sol::state_view state(host.RawState());
    state.script(
        "local draws, index = { 0.1, 0.5, 0.9 }, 0 "
        "math.random = function() index = index % #draws + 1 return draws[index] end");
    CAPTURE(player->accuracy, player->strength, player->vitality, player->dexterity, player->attack, player->defense);

    player->isAutoAttackEnabled    = true;
    player->attackTarget           = kMobId;
    const std::uint32_t beforeAuto = mob.hp;
    REQUIRE(runtime.TickBattleCommandsAt(player->sessionId, kSwordDelayMs).Succeeded());
    const std::uint32_t autoDamage = beforeAuto - mob.hp;
    player->isAutoAttackEnabled    = false;
    // A12 holds Fast Blade at 56-65 and A09 holds the Lv27 GLA autos at 18-23.
    CHECK(autoDamage >= 18U);
    CHECK(autoDamage <= 23U);

    // Fast Blade carries a positional bonus; the joined band is the plain hit,
    // so stand on a side the bonus does not name. Sides: front, right, rear, left.
    const auto spec = runtime.BattleCommands().Lookup(kFastBlade);
    REQUIRE(spec.has_value());
    const CharacterPosition sides[4] = { { 0.0, 0.0, -2.0, 0.0 }, { -2.0, 0.0, 0.0, 0.0 }, { 0.0, 0.0, 2.0, 0.0 }, { 2.0, 0.0, 0.0, 0.0 } };
    for (std::size_t side = 0U; side < 4U; ++side)
    {
        if ((NormalMobPositionMask(spec->positionBonus) & (1U << side)) == 0U)
        {
            mob.position = sides[side];
            break;
        }
    }
    const std::uint32_t beforeSkill = mob.hp;
    const auto          started     = runtime.ProcessCommandRequest(player->sessionId, kFastBlade, kMobId, 20000U);
    INFO(ToString(started.error));
    REQUIRE(started.Succeeded());
    // The result lands at the press plus the fixed weaponskill animate time.
    REQUIRE(runtime.TickBattleCommandsAt(player->sessionId, 20000U + spec->castTimeMs + 3000U).Succeeded());
    const std::uint32_t skillDamage = beforeSkill - mob.hp;
    CHECK(skillDamage >= 56U);
    CHECK(skillDamage <= 65U);
}

TEST_CASE("broken equipment contributes no derived bonuses", "[map][lua][equipment][durability][physical-dispatch]")
{
    using namespace bahamut::map;
    auto character                      = *luaFixtures::MakeSession().character;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 1U;
    character.itemPackages                                          = { { kCharacterItemPackageNormal, {} } };
    auto* normal                                                    = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    CharacterInventoryItem item;
    item.serverItemId = 9100U;
    item.itemId       = 4030010U;
    item.quantity     = 1U;
    item.quality      = 1U;
    item.modifiers.emplace();
    item.modifiers->durability = 100U;
    normal->items.push_back(item);
    character.activeEquipment.entries = { { 0U, item.serverItemId, item.itemId, normal->items.size() - 1U } };

    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    MapLuaItemEntry catalog;
    catalog.itemId         = item.itemId;
    catalog.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    catalog.equipmentLevel = 1U;
    catalog.durability     = 100U;
    catalog.armorDefense   = 30U;
    LuaHostMapRuntime lua(host, {}, {}, { catalog });
    const auto        intact = lua.CalculateEquipmentBonuses(character);
    REQUIRE(intact.has_value());
    CHECK(intact->defense == 30);
    normal->items.back().modifiers->durability = 0U;
    const auto broken                          = lua.CalculateEquipmentBonuses(character);
    REQUIRE(broken.has_value());
    CHECK(broken->defense == 0);
}

TEST_CASE("worn gear follows quality, level, compatibility and tribe", "[map][lua][equipment][physical-dispatch]")
{
    using namespace bahamut::map;
    auto character                      = *luaFixtures::MakeSession().character;
    character.tribe                     = 1U;
    character.currentJob                = bahamut::kNoClassId;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 18U;
    character.itemPackages                                          = { { kCharacterItemPackageNormal, {} } };
    auto* normal                                                    = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    CharacterInventoryItem armor;
    armor.serverItemId = 9100U;
    armor.itemId       = 8011608U;
    armor.quantity     = 1U;
    armor.quality      = 1U;
    armor.modifiers.emplace();
    armor.modifiers->durability       = 100U;
    CharacterInventoryItem shield     = armor;
    shield.serverItemId               = 9101U;
    shield.itemId                     = 4100502U;
    normal->items                     = { armor, shield };
    character.activeEquipment.entries = {
        { 8U, armor.serverItemId, armor.itemId, std::size_t{ 0 } },
        { 1U, shield.serverItemId, shield.itemId, std::size_t{ 1 } },
    };

    MapLuaItemEntry armorData;
    armorData.itemId                 = armor.itemId;
    armorData.equipmentLevel         = 1;
    armorData.durability             = 100U;
    armorData.armorDefense           = 30;
    armorData.wornParameterIds[0]    = 15001;
    armorData.wornParameterValues[0] = 20;
    armorData.hqParameterId          = 15001;
    armorData.hqParameterValue       = 4;
    MapLuaItemEntry shieldData;
    shieldData.itemId          = shield.itemId;
    shieldData.mainSkill       = 10;
    shieldData.equipmentLevel  = 1;
    shieldData.durability      = 100U;
    shieldData.effectRate      = 50;
    shieldData.effectMagnitude = 30;

    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    const auto check = [&](std::int32_t hp, std::int32_t defense, std::int32_t blockRate, std::int32_t blockStrength)
    {
        LuaHostMapRuntime lua(host, {}, {}, { armorData, shieldData });
        const auto        bonuses = lua.CalculateEquipmentBonuses(character);
        REQUIRE(bonuses.has_value());
        CHECK(bonuses->hp == hp);
        CHECK(bonuses->defense == defense);
        const auto block = runtime_detail::FindEquippedShield(character, &lua);
        REQUIRE(block.has_value());
        CHECK(block->blockRate == blockRate);
        CHECK(block->blockStrength == blockStrength);
    };

    check(20, 30, 50, 30);

    for (CharacterInventoryItem& item : normal->items)
    {
        item.quality = 2U;
    }
    check(24, 32, 52, 31);
    for (CharacterInventoryItem& item : normal->items)
    {
        item.quality = 1U;
    }

    // Two levels short in the 11-30 band keeps 80 percent and no bonus rows.
    armorData.equipmentLevel = shieldData.equipmentLevel = 20;
    check(0, 24, 40, 24);
    armorData.equipmentLevel = shieldData.equipmentLevel = 1;

    // Matrix key 3 holds a Gladiator cell below 100.
    armorData.compatibility = shieldData.compatibility = 3;
    check(20, 18, 30, 18);
    armorData.compatibility = shieldData.compatibility = 0;

    armorData.equipTribe = shieldData.equipTribe = 2;
    check(0, 0, 0, 0);
    CHECK_FALSE(IsItemCompatibleWithClassJob(character, bahamut::ClassId::Gla, bahamut::kNoClassId, armorData));
}

TEST_CASE("Stoneskin dispatch floors absorb with Enhanced Stoneskin", "[map][lua][action-values][physical-dispatch]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua(host);
    auto              session = luaFixtures::MakeSession();
    session.character->statusEffects.clear();
    session.actorModifiers = { { session.ActorId(), 25U, 398 } };
    BattleCommandRequest request;
    request.sourceActorId = session.ActorId();
    request.targetActorId = session.ActorId();
    request.commandType   = BattleCommandType::Magic;
    request.commandId     = 27350U;
    request.scriptName    = "actions/spells/stoneskin";
    BattleCommandDispatchStats stats;
    stats.skillStatusId       = 223133U;
    stats.skillStatusDuration = 300U;
    stats.skillStatusChance   = 1.0F;
    for (const bool traited : { false, true })
    {
        CAPTURE(traited);
        session.character->acquiredCommands = traited ? std::vector<std::uint32_t>{ 27364U } : std::vector<std::uint32_t>{};
        const auto status                   = lua.FireBattleCommand(session, 23001U, "sea0Field01", request, stats);
        INFO(status.message);
        REQUIRE(status.Succeeded());
        REQUIRE(status.executed);
        const auto effect = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                         {
                                             return action.kind == MapLuaRuntimeActionKind::StatusEffectAdd && action.statusEffectId == 223133U;
                                         });
        REQUIRE(effect != status.runtimeActions.end());
        CHECK(effect->actorId == session.ActorId());
        CHECK(effect->statusMagnitude == (traited ? 781U : 624U));
        CHECK(effect->statusDuration == 300U);
    }
}

TEST_CASE("Regen dispatch checks Healers Boots in slot 14", "[map][lua][action-values][physical-dispatch]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua(host);
    auto              session = luaFixtures::MakeSession();
    session.character->statusEffects.clear();
    session.actorModifiers = { { session.ActorId(), 25U, 398 } };
    BattleCommandRequest request;
    request.sourceActorId = session.ActorId();
    request.targetActorId = session.ActorId();
    request.commandType   = BattleCommandType::Magic;
    request.commandId     = 27358U;
    request.scriptName    = "actions/spells/regen";
    BattleCommandDispatchStats stats;
    stats.skillStatusId       = 223180U;
    stats.skillStatusDuration = 60U;
    stats.skillStatusChance   = 1.0F;

    struct Row
    {
        std::uint32_t itemId;
        std::uint16_t slot;
        std::uint64_t expected;
    };

    for (const Row row : { Row{ 0U, 14U, 140U }, Row{ 8051406U, 14U, 140U }, Row{ 8081806U, 12U, 140U }, Row{ 8081806U, 14U, 175U } })
    {
        CAPTURE(row.itemId, row.slot);
        session.character->activeEquipment.entries = { { row.slot, 9101U, row.itemId, 0U } };
        const auto status                          = lua.FireBattleCommand(session, 23001U, "sea0Field01", request, stats);
        INFO(status.message);
        REQUIRE(status.Succeeded());
        REQUIRE(status.executed);
        const auto effect = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                         {
                                             return action.kind == MapLuaRuntimeActionKind::StatusEffectAdd && action.statusEffectId == 223180U;
                                         });
        REQUIRE(effect != status.runtimeActions.end());
        CHECK(effect->actorId == session.ActorId());
        CHECK(effect->statusMagnitude == row.expected);
        CHECK(effect->statusDuration == 60U);
        CHECK(effect->statusTick == 3U);
    }
}

TEST_CASE("Battle Voice dispatch grants HP Boost to each target", "[map][lua][action-values][physical-dispatch]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(luaFixtures::ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime lua(host);
    auto              session = luaFixtures::MakeSession();
    session.character->statusEffects.clear();
    BattleCommandRequest request;
    request.sourceActorId = session.ActorId();
    request.commandType   = BattleCommandType::Ability;
    request.commandId     = 27227U;
    request.scriptName    = "actions/abilities/battle_voice";
    for (const std::uint32_t target : { session.ActorId(), session.ActorId() + 1U, session.ActorId() + 2U })
    {
        CAPTURE(target);
        request.targetActorId = target;
        const auto status     = lua.FireBattleCommand(session, 23001U, "sea0Field01", request, BattleCommandDispatchStats{});
        INFO(status.message);
        REQUIRE(status.Succeeded());
        REQUIRE(status.executed);
        std::size_t boosts = 0;
        std::size_t songs  = 0;
        for (const auto& action : status.runtimeActions)
        {
            if (action.kind != MapLuaRuntimeActionKind::StatusEffectAdd)
            {
                continue;
            }
            CHECK(action.statusTier == 1U);
            CHECK(action.statusMagnitude == 0U);
            CHECK(action.statusTick == 0U);
            if (action.statusEffectId == 223029U)
            {
                ++boosts;
                CHECK(action.actorId == target);
                CHECK(action.statusDuration == 60U);
            }
            else
            {
                ++songs;
                CHECK(action.statusEffectId == 223253U);
                CHECK(action.actorId == session.ActorId());
                CHECK(action.statusDuration == 30U);
            }
        }
        CHECK(boosts == 1);
        CHECK(songs == (target == session.ActorId() ? 1U : 0U));
    }
}
