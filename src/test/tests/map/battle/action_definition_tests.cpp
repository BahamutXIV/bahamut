#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ability.h"
#include "actor/player_init.h"
#include "battle/battle_action_reader.h"
#include "battle/battle_command_registry.h"
#include "command/parley_actions.h"
#include "common/db/fake_database.h"
#include "crafting/synthesis_actions.h"
#include "gathering/gathering_actions.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "lua/lua_battle_command.h"
#include "mobskill.h"
#include "spell.h"
#include "weapon_skill.h"

#include <sol/sol.hpp>

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

const std::vector<std::string> kColumns = {
    "id", "class_job", "level", "tp_cost", "recast_time", "cast_time", "cast_type", "battle_animation", "animation_duration", "num_hits", "position_bonus", "aoe_type", "aoe_range", "aoe_min_range", "aoe_cone_angle", "aoe_rotate_angle", "aoe_target", "command_type", "action_type", "action_property", "base_potency", "mp_cost", "range", "min_range", "best_range", "range_height", "range_width", "is_ranged", "status_id", "status_duration", "main_target", "valid_target", "status_chance", "accuracy_mod", "combo_id1", "combo_id2", "combo_step", "proc_requirement"
};

Row MakeRow(
    std::uint32_t id,
    std::uint32_t classJob,
    std::uint32_t lvl,
    std::uint32_t tpCost,
    std::uint32_t recastTime,
    std::uint32_t battleAnimation,
    std::uint32_t commandType,
    std::uint32_t basePotency,
    std::uint32_t mpCost,
    std::uint32_t range,
    std::uint32_t minRange,
    std::uint32_t rangeHeight,
    std::uint32_t statusId       = 0,
    std::uint32_t statusDuration = 0,
    std::uint32_t mainTarget     = 768,
    std::uint32_t validTarget    = 0,
    std::uint32_t castTime       = 0,
    std::uint32_t castType       = 0,
    std::uint32_t animDuration   = 0,
    std::uint32_t numHits        = 1,
    std::uint32_t positionBonus  = 0,
    std::uint32_t rangeWidth     = 0,
    std::uint32_t aoeType        = 0,
    std::uint32_t aoeRange       = 0,
    double        aoeMinRange    = 0.0,
    double        aoeConeAngle   = 0.0,
    double        aoeRotateAngle = 0.0,
    std::uint32_t aoeTarget      = 0,
    double        statusChance   = 0.0,
    double        accuracyMod    = 0.0,
    std::uint32_t comboId1       = 0,
    std::uint32_t comboId2       = 0,
    std::uint32_t comboStep      = 0,
    std::uint32_t isRanged       = 0,
    std::uint32_t bestRange      = 0)
{
    Row row{
        static_cast<std::int64_t>(id),
        static_cast<std::int64_t>(classJob),
        static_cast<std::int64_t>(lvl),
        static_cast<std::int64_t>(tpCost),
        static_cast<std::int64_t>(recastTime),
        static_cast<std::int64_t>(castTime),
        static_cast<std::int64_t>(castType),
        static_cast<std::int64_t>(battleAnimation),
        static_cast<std::int64_t>(animDuration),
        static_cast<std::int64_t>(numHits),
        static_cast<std::int64_t>(positionBonus),
        static_cast<std::int64_t>(aoeType),
        static_cast<std::int64_t>(aoeRange),
        aoeMinRange,
        aoeConeAngle,
        aoeRotateAngle,
        static_cast<std::int64_t>(aoeTarget),
        static_cast<std::int64_t>(commandType),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(0),
        static_cast<std::int64_t>(basePotency),
        static_cast<std::int64_t>(mpCost),
        static_cast<std::int64_t>(range),
        static_cast<std::int64_t>(minRange),
        static_cast<std::int64_t>(bestRange),
        static_cast<std::int64_t>(rangeHeight),
        static_cast<std::int64_t>(rangeWidth),
        static_cast<std::int64_t>(isRanged),
        static_cast<std::int64_t>(statusId),
        static_cast<std::int64_t>(statusDuration),
        static_cast<std::int64_t>(mainTarget),
        static_cast<std::int64_t>(validTarget),
        statusChance,
        accuracyMod,
        static_cast<std::int64_t>(comboId1),
        static_cast<std::int64_t>(comboId2),
        static_cast<std::int64_t>(comboStep),
        static_cast<std::int64_t>(0)
    };
    return row;
}

Row MakeRowWithActionMetadata(
    std::uint32_t id,
    std::uint32_t classJob,
    std::uint32_t lvl,
    std::uint32_t tpCost,
    std::uint32_t recastTime,
    std::uint32_t battleAnimation,
    std::uint32_t commandType,
    std::uint32_t basePotency,
    std::uint32_t mpCost,
    std::uint32_t range,
    std::uint32_t minRange,
    std::uint32_t rangeHeight,
    std::uint32_t actionType,
    std::uint32_t actionProperty)
{
    Row row = MakeRow(
        id, classJob, lvl, tpCost, recastTime, battleAnimation, commandType, basePotency, mpCost, range, minRange, rangeHeight);
    row[18] = static_cast<std::int64_t>(actionType);
    row[19] = static_cast<std::int64_t>(actionProperty);
    return row;
}

TEST_CASE("Action definitions map the command type and read the combat data columns", "[map][commands][action-definition]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kColumns, { MakeRow(27313, 22, 1, 0, 6, 16781815, 4, 100, 75, 20, 0, 10) });
    const auto spells = bahamut::map::LoadSpellList();
    fake.db.enqueueSelect(kColumns, { MakeRow(27150, 3, 1, 1000, 10, 301995007, 2, 100, 0, 5, 0, 10, 0, 0, 768, 0, 1000, 3, 1500, 1, 0, 2, 1, 6, 0.0, 0.0, 0.0, 1, 0.75, 12.5, 27151, 27152, 1, 1, 8) });
    const auto weapons = bahamut::map::LoadWeaponSkillsList();
    fake.db.enqueueSelect(kColumns, { MakeRow(27100, 2, 6, 0, 45, 234889735, 3, 0, 0, 0, 0, 10), MakeRow(27142, 3, 2, 0, 60, 234889752, 3, 100, 0, 0, 0, 10, 223064, 60, 31) });
    const auto abilities = bahamut::map::LoadAbilitiesList();
    fake.db.enqueueSelect(kColumns, { MakeRowWithActionMetadata(23144, 0, 1, 0, 0, 0, 2, 100, 0, 5, 0, 10, 2, 7) });
    const auto  mobskills      = bahamut::map::LoadMobSkillsList();
    const auto& magic          = spells.at(0).battle;
    const auto& weaponSkill    = weapons.at(0).battle;
    const auto& ability        = abilities.at(0).battle;
    const auto& selfBuff       = abilities.at(1).battle;
    const auto& actionMetadata = mobskills.at(0).battle;

    BAHAMUT_REQUIRE(spells.at(0).id == 27313, "first registration should carry Thunder's id");
    BAHAMUT_REQUIRE(magic.commandType == bahamut::map::BattleCommandType::Magic, "command_type 4 should map to Magic");
    BAHAMUT_REQUIRE(magic.basePotency == 100, "Thunder row should read base_potency");
    BAHAMUT_REQUIRE(magic.mpCost == 75, "Thunder row should read mp_cost");
    BAHAMUT_REQUIRE((magic.range == 20 && magic.minRange == 0 && magic.rangeHeight == 10), "Thunder row should read range/min_range/range_height");
    BAHAMUT_REQUIRE(weaponSkill.commandType == bahamut::map::BattleCommandType::WeaponSkill, "command_type 2 should map to WeaponSkill");
    BAHAMUT_REQUIRE((weaponSkill.castTimeMs == 1000 && weaponSkill.castType == 3 && weaponSkill.numHits == 1 && weaponSkill.positionBonus == 0 && weaponSkill.rangeWidth == 2 && weaponSkill.isRanged && weaponSkill.aoeType == 1 && weaponSkill.aoeRange == 6 && weaponSkill.aoeTarget == 1), "weapon-skill row should read cast/geometry fields");
    BAHAMUT_REQUIRE((weaponSkill.statusChance == 0.75F && weaponSkill.accuracyModifier == 12.5F), "weapon-skill row should read status_chance and accuracy_mod");
    BAHAMUT_REQUIRE((weaponSkill.comboId1 == 27151 && weaponSkill.comboId2 == 27152 && weaponSkill.comboStep == 1), "weapon-skill row should read combo_id1/combo_id2/combo_step");
    BAHAMUT_REQUIRE((weaponSkill.bestRange == 8 && magic.bestRange == 0), "weapon-skill row should read best_range");
    BAHAMUT_REQUIRE(weaponSkill.basePotency == 100, "Fast Blade row should read base_potency");
    BAHAMUT_REQUIRE(ability.commandType == bahamut::map::BattleCommandType::Ability, "command_type 3 should map to Ability");
    BAHAMUT_REQUIRE((selfBuff.statusId == 223064 && selfBuff.statusDuration == 60 && selfBuff.mainTarget == 31), "a self-buff row should read status_id/status_duration/main_target");
    BAHAMUT_REQUIRE((weaponSkill.statusId == 0 && weaponSkill.mainTarget == 768), "an enemy-target row should keep the enemy main target and no status");
    BAHAMUT_REQUIRE((actionMetadata.actionType == 2 && actionMetadata.actionProperty == 7), "the catalog query should project action_type and action_property");
    BAHAMUT_REQUIRE((!magic.aoeOverride && !weaponSkill.aoeOverride && !selfBuff.aoeOverride), "SQL rows should preserve base geometry before script loading");
}

TEST_CASE("Starter registry activates the Provoke script", "[map][commands][action-definition]")
{
    const bahamut::map::BattleCommandRegistry registry =
        bahamut::map::MakeStarterBattleCommandRegistry();
    const std::optional<bahamut::map::BattleCommandSpec> provoke =
        registry.Lookup(27180U);
    const std::optional<bahamut::map::BattleCommandSpec> fastBlade =
        registry.Lookup(27150U);
    const std::optional<bahamut::map::BattleCommandSpec> thunder =
        registry.Lookup(27313U);
    const std::optional<bahamut::map::BattleCommandSpec> secondWind =
        registry.Lookup(27100U);

    BAHAMUT_REQUIRE(provoke.has_value(), "starter registry should register Provoke");
    BAHAMUT_REQUIRE(provoke->commandType == bahamut::map::BattleCommandType::Ability, "Provoke should retain its ability command type");
    BAHAMUT_REQUIRE(provoke->scriptName == "actions/abilities/provoke", "Provoke should resolve its explicitly supported Lua script");
    BAHAMUT_REQUIRE((fastBlade.has_value() && fastBlade->scriptName == "actions/weaponskills/fast_blade"), "routed starter weaponskills should name their Lua script");
    BAHAMUT_REQUIRE((thunder.has_value() && thunder->scriptName == "actions/spells/thunder"), "routed starter spells should name their Lua script");
    BAHAMUT_REQUIRE((thunder->basePotency > 0 && thunder->mpCost > 0), "routing must preserve starter tuning for overlapping ids");
    BAHAMUT_REQUIRE((secondWind.has_value() && secondWind->scriptName == "actions/abilities/second_wind"), "routed abilities should name their Lua script");
}

} // namespace

TEST_CASE("Native action AoE encodings match the Lua enums", "[map][commands][lua][action-definition]")
{
    sol::state state;
    state.open_libraries(sol::lib::base);
    REQUIRE(state.safe_script_file("scripts/enum/aoe.lua", sol::script_pass_on_error).valid());
    const sol::table shapes = state["bahamut"]["aoeType"];
    CHECK(shapes.get<std::uint8_t>("NONE") == 0U);
    CHECK(shapes.get<std::uint8_t>("CIRCLE") == 1U);
    CHECK(shapes.get<std::uint8_t>("CONE") == 2U);
    CHECK(shapes.get<std::uint8_t>("BOX") == 3U);
    const sol::table origins = state["bahamut"]["aoeOrigin"];
    CHECK(origins.get<std::uint8_t>("TARGET") == 0U);
    CHECK(origins.get<std::uint8_t>("SELF") == 1U);
}

TEST_CASE("Action AoE override loader reads the Lua aoeOverride fields and rejects unknown ones", "[map][commands][lua][action-definition]")
{
    using namespace bahamut::map;
    bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
    REQUIRE(host.StartupSucceeded());
    BattleCommandSpec spec;
    spec.aoeRange     = 8U;
    spec.aoeConeAngle = 90.0F;
    spec.rangeWidth   = 2U;
    spec.scriptName   = "actions/abilities/flash";
    LoadBattleCommandAoeOverride(host, spec);
    REQUIRE(spec.aoeOverride);
    CHECK(spec.aoeOverride->requiredTrait == 27162U);
    CHECK_FALSE(spec.aoeOverride->onCombo);
    CHECK(spec.aoeOverride->shape == 1U);
    CHECK(spec.aoeOverride->origin == 0U);
    CHECK(spec.aoeOverride->audience == BattleAoeTargetContext::Default);
    CHECK(spec.aoeOverride->snapshotAtQueue);
    CHECK(spec.aoeRange == 8U);
    CHECK(spec.aoeConeAngle == 90.0F);
    CHECK(spec.rangeWidth == 2U);

    spec.scriptName = "actions/abilities/rampart";
    LoadBattleCommandAoeOverride(host, spec);
    REQUIRE(spec.aoeOverride);
    CHECK(spec.aoeOverride->requiredTrait == 27163U);
    CHECK(spec.aoeOverride->shape == 1U);
    CHECK(spec.aoeOverride->origin == 1U);
    CHECK(spec.aoeOverride->audience == BattleAoeTargetContext::Party);
    CHECK_FALSE(spec.aoeOverride->snapshotAtQueue);

    spec.scriptName = "actions/weaponskills/quick_nock";
    LoadBattleCommandAoeOverride(host, spec);
    REQUIRE(spec.aoeOverride);
    CHECK(spec.aoeOverride->requiredTrait == 0U);
    CHECK(spec.aoeOverride->onCombo);
    CHECK(spec.aoeOverride->shape == 0U);
    CHECK(spec.aoeOverride->origin == 1U);
    CHECK(spec.aoeOverride->audience == BattleAoeTargetContext::Default);
    CHECK(spec.aoeOverride->snapshotAtQueue);

    spec.scriptName = "actions/abilities/provoke";
    LoadBattleCommandAoeOverride(host, spec);
    CHECK_FALSE(spec.aoeOverride);

    sol::state_view state(host.RawState());
    sol::table      script = state["bahamut"]["scriptCache"]["_byScriptPath"][spec.scriptName];
    for (const auto snapshot : { "nil", "true", "false" })
    {
        CAPTURE(snapshot);
        sol::protected_function_result both = state.safe_script(
            std::string("return {trait = bahamut.trait.ENHANCED_FLASH_II, onCombo = true, ") +
                "shape = bahamut.aoeType.CIRCLE, origin = bahamut.aoeOrigin.TARGET, snapshot = " + snapshot + "}",
            sol::script_pass_on_error);
        REQUIRE(both.valid());
        script["aoeOverride"] = both.get<sol::table>();
        LoadBattleCommandAoeOverride(host, spec);
        REQUIRE(spec.aoeOverride);
        CHECK(spec.aoeOverride->requiredTrait == 27162U);
        CHECK(spec.aoeOverride->onCombo);
        CHECK(spec.aoeOverride->snapshotAtQueue == (std::string_view(snapshot) != "false"));
    }

    for (const auto declaration : {
             "false", "{}", "{trait = 27162, shape = 4, origin = 0}", "{trait = 27162, shape = 1, origin = 2}", "{trait = -1, shape = 1, origin = 0}", "{trait = 0.5, shape = 1, origin = 0}", "{trait = 4294967296, shape = 1, origin = 0}", "{trait = '27162', shape = 1, origin = 0}", "{trait = 27162, shape = 1, origin = 0, onCombo = 1}", "{trait = 27162, shape = 1, origin = 0, snapshot = 1}", "{trait = 27162, shape = 1, origin = 0, live = true}", "{trait = 27162, shape = 1, origin = 0, live = false}", "{trait = 27162, shape = 1, origin = 0, party = 1}", "{trait = 27162, shape = 1, origin = 0, party = true}", "{trait = 0, onCombo = false, shape = 0, origin = 0}", "{trait = 27162, shape = 1, origin = 0, typo = true}" })
    {
        CAPTURE(declaration);
        sol::protected_function_result parsed = state.safe_script(
            std::string("return ") + declaration, sol::script_pass_on_error);
        REQUIRE(parsed.valid());
        script["aoeOverride"] = parsed.get<sol::object>();
        try
        {
            LoadBattleCommandAoeOverride(host, spec);
            FAIL("invalid aoeOverride was accepted");
        }
        catch (const std::runtime_error& error)
        {
            CHECK(std::string(error.what()).find("actions/abilities/provoke.lua: aoeOverride") == 0U);
            if (std::string_view(declaration).find("live =") != std::string_view::npos)
            {
                CHECK(std::string(error.what()) == "actions/abilities/provoke.lua: aoeOverride has unknown field live");
            }
        }
        CHECK_FALSE(spec.aoeOverride);
    }
    spec.scriptName = "actions/abilities/flash";
    spec.aoeRange   = 0U;
    CHECK_THROWS_AS(LoadBattleCommandAoeOverride(host, spec), std::runtime_error);

    spec.scriptName = "actions/abilities/missing_aoe_override_test";
    LoadBattleCommandAoeOverride(host, spec);
    CHECK_FALSE(spec.aoeOverride);
}

TEST_CASE("Typed action owners resolve ids and recast times at their boundaries", "[map][commands][action-definition]")
{
    using namespace bahamut::map;
    BattleCommandRegistry registry;
    const auto            check = [&](const auto& records, ActionOwner owner)
    {
        for (const auto& row : records)
        {
            CAPTURE(row.id);
            CHECK(FindActionOwner(row.id) == owner);
            CHECK(registry.Register(row.id, {}) == IsBattleActionOwner(owner));
        }
    };
    check(GetAbilities(), ActionOwner::Ability);
    check(GetSpells(), ActionOwner::Spell);
    check(GetWeaponSkills(), ActionOwner::WeaponSkill);
    check(GetMobSkills(), ActionOwner::MobSkill);
    check(GetGatheringActions(), ActionOwner::GatheringAction);
    check(GetSynthesisActions(), ActionOwner::SynthesisAction);
    check(GetParleyActions(), ActionOwner::ParleyAction);
    for (std::uint32_t id = 23465U; id <= 23475U; ++id)
    {
        CAPTURE(id);
        CHECK(FindActionOwner(id) == ActionOwner::MobTransition);
        CHECK_FALSE(registry.Register(id, {}));
    }
    CHECK(FindActionOwner(65535) == ActionOwner::Unknown);
    const auto starter = MakeStarterCommandAcquisition();
    CHECK(FindActionOwner(28929) != ActionOwner::Unknown);
    CHECK_FALSE(starter.IsRegistered(28929));
    CHECK_FALSE(starter.IsCataloged(28929));
    CHECK_FALSE(MakeStarterBattleCommandRegistry().IsRegistered(28929));
    CHECK(starter.Lookup(27150)->recastSeconds == 10);
    CHECK(starter.Lookup(27158)->recastSeconds == 5);
    CHECK(starter.Lookup(27190)->recastSeconds == 10);
    CHECK(starter.Lookup(27313)->recastSeconds == 6);
    CHECK(IsPlayerBattleAction(27313));
    CHECK(IsMobBattleAction(27313, false));
    // The spells of seeded mob lists 1-6 are hostile-usable; other class spells are not.
    for (const std::uint32_t listSpell : { 27308U, 27309U, 27310U, 27313U, 27314U, 27346U, 27350U, 27353U, 27355U, 27356U })
    {
        CHECK(IsMobBattleAction(listSpell, true));
    }
    CHECK_FALSE(IsMobBattleAction(27311, true));
    CHECK_FALSE(IsMobBattleAction(27347, true));
    CHECK(IsMobBattleAction(27150, false));
    CHECK(IsMobBattleAction(27100, true));
    CHECK_FALSE(IsMobBattleAction(29702, true));
    CHECK_FALSE(IsMobBattleAction(65535, true));
    CHECK_FALSE(IsPlayerBattleAction(23144));
}

TEST_CASE("Typed action metadata and acquisition indexes unlock commands by level", "[map][commands][action-definition]")
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "status_id", "status_duration", "status_chance" },
                          { Row{ std::int64_t(29702), std::int64_t(39), std::int64_t(1), std::int64_t(40), std::int64_t(230101), std::int64_t(60), 0.75 } });
    const auto gathering = LoadGatheringActionsList();
    REQUIRE(gathering.size() == 1);
    CHECK(gathering[0].statusId == 230101);
    CHECK(gathering[0].statusDuration == 60);
    CHECK(gathering[0].statusChance == 0.75F);
    CHECK(gathering[0].recastSeconds == 40);
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "requirements" },
                          { Row{ std::int64_t(29502), std::int64_t(29), std::int64_t(1), std::int64_t(0), std::int64_t(0) },
                            Row{ std::int64_t(29702), std::int64_t(39), std::int64_t(1), std::int64_t(40), std::int64_t(0) },
                            Row{ std::int64_t(27225), std::int64_t(7), std::int64_t(14), std::int64_t(10), std::int64_t(64) } });
    fake.db.enqueueSelect({ "id", "class_job", "level", "modifier", "bonus" },
                          { Row{ std::int64_t(27120), std::int64_t(2), std::int64_t(20), std::int64_t(0), std::int64_t(0) },
                            Row{ std::int64_t(27121), std::int64_t(2), std::int64_t(24), std::int64_t(0), std::int64_t(0) } });
    const auto view = LoadCommandAcquisition();
    CHECK(view.traitLevelIndex.CommandsUnlockedThrough(bahamut::ClassId::Pug, 19).empty());
    CHECK(view.traitLevelIndex.CommandsUnlockedThrough(bahamut::ClassId::Pug, 20) == std::vector<std::uint32_t>{ 27120 });
    CHECK(view.traitLevelIndex.CommandsUnlockedThrough(bahamut::ClassId::Pug, 24) == std::vector<std::uint32_t>{ 27120, 27121 });
    CHECK(view.traitLevelIndex.CommandsUnlockedThrough(bahamut::ClassId::Gla, 50).empty());
    CHECK_FALSE(view.IsCataloged(27120));
    CHECK(view.levelIndex.CommandsUnlockedAt(bahamut::ClassId::Crp, 1) == std::vector<std::uint32_t>{ 29502 });
    CHECK(view.availabilityIndex.IsAvailable(bahamut::ClassId::Min, 1, 29702));
    CHECK_FALSE(view.availabilityIndex.IsAvailable(bahamut::ClassId::Crp, 1, 29702));
    CHECK(view.Lookup(29502)->recastSeconds == 0);
    CHECK(view.Lookup(29702)->recastSeconds == 40);
    CHECK(view.availabilityIndex.RequirementFor(29502)->additionalRequirements == 0);
    CHECK(view.availabilityIndex.RequirementFor(27225)->additionalRequirements == 64);
    CharacterCore gla;
    gla.parameters.mainSkill = bahamut::ClassId::Gla;
    CHECK_FALSE(IsActionSourceCompatible(gla, view, 27225));
    fake.db.enqueueSelect(kColumns, { MakeRow(29502, 29, 1, 0, 0, 0, 2, 0, 0, 0, 0, 0) });
    CHECK_THROWS(LoadWeaponSkillsList());
}

TEST_CASE("Obsolete command identities stay unknown while Curaga is registered and acquirable", "[map][commands][action-definition]")
{
    using namespace bahamut::map;
    const auto view     = MakeStarterCommandAcquisition();
    const auto registry = MakeStarterBattleCommandRegistry();
    for (const std::uint32_t id : { 27120U, 29493U, 29901U })
    {
        CHECK(FindActionOwner(id) == ActionOwner::Unknown);
        CHECK_FALSE(IsUnknownAcquirableCommand(id));
        CHECK_FALSE(view.IsCataloged(id));
        CHECK_FALSE(registry.IsRegistered(id));
    }
    for (std::uint32_t id = 29902; id <= 29918; ++id)
    {
        CAPTURE(id);
        CHECK(FindActionOwner(id) == ActionOwner::Unknown);
        CHECK(IsUnknownAcquirableCommand(id));
        CHECK(IsUnknownAcquirableCommand(0xA0F00000U | id));
        CHECK_FALSE(view.IsRegistered(id));
        CHECK_FALSE(view.availabilityIndex.IsAvailable(bahamut::ClassId::Crp, 50, id));
    }
    for (const auto& action : GetSynthesisActions())
    {
        CHECK_FALSE(IsUnknownAcquirableCommand(action.id));
        CHECK(view.IsRegistered(action.id));
        CHECK_FALSE(view.IsCataloged(action.id));
    }
}

namespace
{

void TestRetiredCuragaAcquisitionKeepsRoutes()
{
    using namespace bahamut::map;
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id", "class_job", "level", "recast_time", "requirements" },
                          { Row{ std::int64_t(29046), static_cast<std::int64_t>(bahamut::ClassId::Cnj), std::int64_t(16), std::int64_t(10), std::int64_t(512) },
                            Row{ std::int64_t(29047), static_cast<std::int64_t>(bahamut::ClassId::Cnj), std::int64_t(30), std::int64_t(10), std::int64_t(512) },
                            Row{ std::int64_t(27348), static_cast<std::int64_t>(bahamut::ClassId::Cnj), std::int64_t(46), std::int64_t(10), std::int64_t(512) } });
    fake.db.enqueueSelect({ "id", "class_job", "level", "modifier", "bonus" }, {});
    const auto    acquisition = LoadCommandAcquisition();
    auto          registry    = MakeStarterBattleCommandRegistry();
    CharacterCore character;
    character.parameters.mainSkill = bahamut::ClassId::Cnj;
    character.classLevels.cnj      = 50;
    for (const auto id : { 29046U, 29047U })
    {
        CAPTURE(id);
        CHECK(FindActionOwner(id) == ActionOwner::Spell);
        REQUIRE(FindSpell(id) != nullptr);
        CHECK(registry.Register(id, FindSpell(id)->battle));
        CHECK(registry.IsRegistered(id));
        CHECK(acquisition.IsRegistered(id));
        REQUIRE(acquisition.Lookup(id).has_value());
        CHECK(acquisition.Lookup(id)->recastSeconds == 10U);
        CHECK_FALSE(acquisition.IsCataloged(id));
        CHECK(IsUnknownAcquirableCommand(id));
        CHECK(IsUnknownAcquirableCommand(kCharacterHotbarCommandPrefix | id));
        CHECK_FALSE(acquisition.availabilityIndex.IsAvailable(bahamut::ClassId::Cnj, 50, id));
        CHECK_FALSE(IsActionAcquired(character, acquisition, id));
    }
    CHECK(acquisition.levelIndex.CommandsUnlockedThrough(bahamut::ClassId::Cnj, 50) == std::vector<std::uint32_t>{ 27348U });
    CHECK(acquisition.IsCataloged(27348U));
    CHECK(acquisition.IsRegistered(27348U));
    CHECK(registry.IsRegistered(27348U));
    CHECK_FALSE(IsUnknownAcquirableCommand(27348U));
    CHECK(acquisition.availabilityIndex.IsAvailable(bahamut::ClassId::Cnj, 50, 27348U));
    CHECK(IsActionAcquired(character, acquisition, 27348U));
}

void TestRetiredCuragaPublicationIsRefused()
{
    using namespace bahamut::map;
    CharacterCore character;
    character.id                   = 0x100;
    character.parameters.mainSkill = bahamut::ClassId::Cnj;
    for (const auto id : { 29046U, 29047U })
    {
        for (const auto prefix : { 0U, kCharacterHotbarCommandPrefix })
        {
            CAPTURE(id, prefix);
            character.hotbar.entries = { { 0, prefix | id, 0 } };
            const auto hotbarPlan    = BuildInitialPlayerInitPlan(character);
            CHECK(hotbarPlan.error == PlayerInitError::InvalidCommandId);
            CHECK(hotbarPlan.entries.empty());
            character.hotbar.entries.clear();
            PlayerInitSessionFacts facts;
            facts.learnedCommandIds = { prefix | id };
            const auto learnedPlan  = BuildInitialPlayerInitPlan(character, 0, facts);
            CHECK(learnedPlan.error == PlayerInitError::InvalidCommandId);
            CHECK(learnedPlan.entries.empty());
            CHECK_FALSE(CommandAcquiredIndex(prefix | id).has_value());
        }
    }
    character.hotbar.entries = { { 0, 27348U, 0 } };
    PlayerInitSessionFacts facts;
    facts.learnedCommandIds = { 27348U };
    CHECK(BuildInitialPlayerInitPlan(character, 0, facts).Succeeded());
    REQUIRE(CommandAcquiredIndex(27348U).has_value());
    CHECK(*CommandAcquiredIndex(27348U) == 27348U - kCommandAcquiredBase);
}

} // namespace

TEST_CASE("Retired Curaga acquisition keeps its routes", "[map][commands][hotbar][action-definition]")
{
    TestRetiredCuragaAcquisitionKeepsRoutes();
}

TEST_CASE("Retired Curaga publication is refused", "[map][commands][hotbar][action-definition]")
{
    TestRetiredCuragaPublicationIsRefused();
}
