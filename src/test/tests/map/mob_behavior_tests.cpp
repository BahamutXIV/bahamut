#include <catch2/catch_test_macros.hpp>

#include "lua/lua_host.h"
#include "lua/lua_mob_behaviors.h"
#include "map_runtime_tests_common.h"
#include "mob/mob_behavior.h"

#include <sol/sol.hpp>

#include <filesystem>
#include <string>

using namespace bahamut::map;

namespace
{

struct BehaviorCohortRow
{
    const char*   name;
    std::uint32_t pool;
    std::uint32_t classId;
    std::uint32_t job;
    std::uint32_t skillList;
    std::uint32_t zone;
    std::uint32_t level;
};

// The retail-observed cohorts the declarations in scripts/data/mob_behaviors.lua and
// scripts/globals/mobs/ must keep matching.
constexpr BehaviorCohortRow kCohorts[] = {
    { "gigantoad", 139008U, 2103103U, 2U, 5027U, 135U, 41U },
    { "gladiator", 101067U, 2180214U, 3U, 91U, 129U, 40U },
    { "marauder", 101066U, 2180217U, 4U, 90U, 129U, 43U },
    { "archer", 101044U, 2162004U, 7U, 87U, 172U, 27U },
    { "pugilist", 101043U, 2162022U, 2U, 86U, 172U, 27U },
    { "lancer", 101310U, 2101805U, 8U, 88U, 173U, 39U },
    { "bee", 101119U, 2105313U, 2U, 93U, 152U, 47U },
};

MobState MakeCohortMob(const BehaviorCohortRow& row)
{
    MobState mob;
    mob.poolId      = row.pool;
    mob.classId     = row.classId;
    mob.currentJob  = row.job;
    mob.skillListId = row.skillList;
    mob.zoneId      = row.zone;
    mob.level       = static_cast<std::uint16_t>(row.level);
    return mob;
}

MobBehaviorLoadResult LoadWith(const char* mutation)
{
    bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
    REQUIRE(host.StartupSucceeded());
    if (mutation != nullptr)
    {
        sol::state_view state(host.RawState());
        const auto      ran = state.safe_script(mutation, sol::script_pass_on_error);
        REQUIRE(ran.valid());
    }
    return ReadMobBehaviorCatalog(host);
}

} // namespace

TEST_CASE("Production mob behaviors match the retail cohorts", "[map][mob][mob-behavior]")
{
    const auto catalog = ProductionMobBehaviors();
    REQUIRE(catalog != nullptr);
    CHECK(catalog->Behaviors().size() == 8U);
    for (const BehaviorCohortRow& row : kCohorts)
    {
        CAPTURE(row.name);
        MobState           mob      = MakeCohortMob(row);
        const MobBehavior* behavior = catalog->BehaviorFor(mob);
        REQUIRE(behavior != nullptr);
        CHECK(behavior->name == row.name);
        // One field off the cohort leaves the behavior.
        MobState off = mob;
        ++off.poolId;
        CHECK(catalog->BehaviorFor(off) == nullptr);
        off       = mob;
        off.level = 200U;
        CHECK(catalog->BehaviorFor(off) == nullptr);
        off = mob;
        ++off.zoneId;
        CHECK(catalog->BehaviorFor(off) == nullptr);
        off             = mob;
        off.isNotorious = true;
        CHECK(catalog->BehaviorFor(off) == nullptr);
        off                     = mob;
        off.owningContentAreaId = 1U;
        CHECK(catalog->BehaviorFor(off) == nullptr);
        off                 = mob;
        off.owningSessionId = 0x100U;
        CHECK(catalog->BehaviorFor(off) == nullptr);
    }
}

TEST_CASE("Production mob behaviors keep the Gigantoad command declarations", "[map][mob][mob-behavior]")
{
    const auto         catalog  = ProductionMobBehaviors();
    MobState           mob      = MakeCohortMob(kCohorts[0]);
    const MobBehavior* behavior = catalog->BehaviorFor(mob);
    REQUIRE(behavior != nullptr);
    REQUIRE(behavior->commands.size() == 6U);
    const MobBehaviorCommand* tongue = catalog->AdmittedCommand(mob, 23262U);
    REQUIRE(tongue != nullptr);
    CHECK(tongue->drawIn);
    CHECK(tongue->queuedOrigin);
    CHECK(tongue->leafFlag == MobBehaviorLeafFlag::GigantoadBehavior);
    CHECK(behavior->drawInImmunityModifier.has_value());
    const MobBehaviorCommand* secretion = catalog->AdmittedCommand(mob, 23264U);
    REQUIRE(secretion != nullptr);
    CHECK(secretion->target == MobBehaviorTarget::Self);
    CHECK_FALSE(secretion->faceTarget);
    const MobBehaviorCommand* stare = catalog->AdmittedCommand(mob, 23263U);
    REQUIRE(stare != nullptr);
    CHECK(stare->area.shape == MobBehaviorAreaShape::RadialCone);
    CHECK(stare->area.radius == 10.0);
    const MobBehaviorCommand* press = catalog->AdmittedCommand(mob, 23266U);
    REQUIRE(press != nullptr);
    CHECK(press->area.shape == MobBehaviorAreaShape::TargetCircle);
    CHECK(press->area.radius == 8.0);
    const MobBehaviorCommand* lap = catalog->AdmittedCommand(mob, 23265U);
    REQUIRE(lap != nullptr);
    CHECK(lap->area.shape == MobBehaviorAreaShape::RadialCone);
    CHECK(lap->area.radius == 12.0);
    const MobBehaviorCommand* glare = catalog->AdmittedCommand(mob, 23269U);
    REQUIRE(glare != nullptr);
    CHECK(glare->area.shape == MobBehaviorAreaShape::RadialCone);
    CHECK(glare->area.radius == 12.0);
    // A mob outside the cohort is refused the behavior's command.
    const MobState other = MakeCohortMob(kCohorts[1]);
    CHECK(catalog->AdmittedCommand(other, 23262U) == nullptr);
    CHECK(catalog->CohortRefuses(other, 23262U));
    CHECK_FALSE(catalog->CohortRefuses(mob, 23262U));
}

TEST_CASE("Production mob behaviors keep the ordinary selection and the caster loop", "[map][mob][mob-behavior]")
{
    const auto catalog = ProductionMobBehaviors();
    for (const BehaviorCohortRow& row : kCohorts)
    {
        const MobBehavior* behavior = catalog->BehaviorFor(MakeCohortMob(row));
        REQUIRE(behavior != nullptr);
        CHECK(behavior->selection.checkMs == 1000U);
        CHECK(behavior->selection.minTp == 1000U);
        CHECK(behavior->selection.chance == 0.35);
    }
    MobState caster;
    caster.poolId               = 139804U;
    caster.classId              = 2162056U;
    caster.currentJob           = 22U;
    caster.zoneId               = 174U;
    caster.level                = 55U;
    caster.skillListId          = 89U;
    caster.spellListId          = 2U;
    caster.isCaster             = true;
    const MobBehavior* behavior = catalog->CasterBehaviorFor(caster);
    REQUIRE(behavior != nullptr);
    CHECK(behavior->casting->intervalMs == 8000U);
    CHECK(behavior->casting->chance == 0.40);
    CHECK(behavior->casting->abilityDelayMs == 8000U);
    CHECK(behavior->casting->rangeStatusScale == 1.25);
    CHECK(behavior->prevention == MobBehaviorPrevention::Ability);
    CHECK(catalog->CanUseSpell(caster, 27310U));
    CHECK(catalog->CanUseSpell(caster, 27313U));
    CHECK_FALSE(catalog->CanUseSpell(caster, 27308U));
    // Gladiators are stopped by command type, not by the ability flag.
    CHECK(catalog->BehaviorFor(MakeCohortMob(kCohorts[1]))->prevention == MobBehaviorPrevention::CommandType);
}

TEST_CASE("Production companions resolve a weapon family to a class", "[map][mob][mob-behavior]")
{
    const auto catalog = ProductionMobBehaviors();
    CHECK(catalog->Companions().listBase == 7000U);
    const MobBehaviorCompanion* pugilist = catalog->ResolveCompanion(56U << 20U);
    REQUIRE(pugilist != nullptr);
    CHECK(pugilist->classJob == 2U);
    CHECK_FALSE(pugilist->caster);
    const MobBehaviorCompanion* conjurer = catalog->ResolveCompanion(316U << 20U);
    REQUIRE(conjurer != nullptr);
    CHECK(conjurer->classJob == 23U);
    CHECK(conjurer->caster);

    struct Family
    {
        std::uint32_t family;
        std::uint32_t classJob;
        bool          caster;
    };

    for (const Family& expected : { Family{ 76U, 3U, false }, Family{ 161U, 8U, false }, Family{ 201U, 7U, false }, Family{ 281U, 22U, true } })
    {
        CAPTURE(expected.family);
        const MobBehaviorCompanion* found = catalog->ResolveCompanion(expected.family << 20U);
        REQUIRE(found != nullptr);
        CHECK(found->classJob == expected.classJob);
        CHECK(found->caster == expected.caster);
    }
    CHECK(catalog->ResolveCompanion(1U << 20U) == nullptr);
}

TEST_CASE("Malformed mob behavior data is refused at load", "[map][mob][mob-behavior]")
{
    CHECK(LoadWith(nullptr).catalog != nullptr);
    const char* const mutations[] = {
        "bahamut.mobBehaviors.behaviors.pugilist.bogus = 1",
        "bahamut.mobBehaviors.behaviors.pugilist.cohort.pool = 'x'",
        "bahamut.mobBehaviors.behaviors.lancer.cohort.pool = 101043",
        "bahamut.mobBehaviors.behaviors.lancer.commands[1].id = bahamut.mobBehaviors.behaviors.pugilist.commands[1].id",
        "bahamut.mobBehaviors.behaviors.lancer.commands[1].id = 1",
        "bahamut.mobBehaviors.ordinarySelection = nil",
        "bahamut.mobBehaviors.behaviors = {}",
    };
    for (const char* mutation : mutations)
    {
        CAPTURE(mutation);
        const MobBehaviorLoadResult loaded = LoadWith(mutation);
        CHECK(loaded.catalog == nullptr);
        CHECK_FALSE(loaded.error.empty());
    }
}

TEST_CASE("Mob behavior cohorts are checked against the pool rows", "[map][mob][mob-behavior]")
{
    const auto                                  catalog = ProductionMobBehaviors();
    bahamut::map::data::pools::Dataset::Records pools;
    for (const MobBehavior& behavior : catalog->Behaviors())
    {
        bahamut::map::data::pools::Pool pool;
        pool.name            = behavior.name;
        pool.id              = behavior.cohort.poolId;
        pool.actorClassId    = behavior.cohort.classId;
        pool.currentJob      = behavior.cohort.job;
        pool.skillListId     = behavior.cohort.skillListId;
        pool.spellListId     = behavior.cohort.spellListId.value_or(0U);
        pools[behavior.name] = pool;
    }
    CHECK(ValidateMobBehaviorPools(*catalog, pools).empty());
    pools["lancer"].skillListId += 1U;
    CHECK_FALSE(ValidateMobBehaviorPools(*catalog, pools).empty());
    pools["lancer"].skillListId -= 1U;
    // A behavior whose pool row is absent is skipped.
    pools.erase("bee");
    CHECK(ValidateMobBehaviorPools(*catalog, pools).empty());
}

TEST_CASE("Mob behavior lists tolerate absent lists and refuse disagreeing ones", "[map][mob][mob-behavior]")
{
    const auto catalog = ProductionMobBehaviors();

    // No lists loaded: every behavior is skipped and startup proceeds.
    CHECK(ValidateMobBehaviorLists(*catalog, MobSkillListCatalog{}, MobSpellListCatalog{}).empty());

    // Lists that carry every declared command and spell pass.
    MobSkillListCatalog skills;
    MobSpellListCatalog spells;
    for (const MobBehavior& behavior : catalog->Behaviors())
    {
        for (const MobBehaviorCommand& command : behavior.commands)
        {
            skills.Add(behavior.cohort.skillListId, command.id);
        }
        for (const std::uint32_t spellId : behavior.spells)
        {
            spells.Add(*behavior.cohort.spellListId, spellId);
        }
    }
    CHECK(ValidateMobBehaviorLists(*catalog, skills, spells).empty());

    // A loaded skill list that lacks a declared command is refused.
    MobSkillListCatalog partial;
    partial.Add(86U, 27110U);
    partial.Add(86U, 27111U);
    CHECK_FALSE(ValidateMobBehaviorLists(*catalog, partial, MobSpellListCatalog{}).empty());

    // A loaded spell list that lacks a declared spell is refused.
    MobSpellListCatalog thinSpells;
    thinSpells.Add(2U, 27310U);
    CHECK_FALSE(ValidateMobBehaviorLists(*catalog, skills, thinSpells).empty());
}

TEST_CASE("Mob behavior startup refuses a tier effect script without onHit", "[map][mob][mob-behavior]")
{
    bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
    REQUIRE(host.StartupSucceeded());
    bahamut::map::data::pools::Dataset::Records pools;
    CHECK(ValidateMobBehaviors(host, pools).Succeeded());
    sol::state_view state(host.RawState());
    REQUIRE(state.safe_script("bahamut.mobBehaviors.behaviors.archer.tierStatus.effectScript = 'effects/no_such_effect'", sol::script_pass_on_error).valid());
    CHECK_FALSE(ValidateMobBehaviors(host, pools).Succeeded());
}
