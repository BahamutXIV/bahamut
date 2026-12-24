// Trust encounter plumbing end to end: a trust in a private content area, the hints its area
// holds and the telegraphs of mob casts, read into the brain's view. Nothing here may write the
// database.

#include "actor/character_persistence.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

// Reaches the private encounter fill the brain's view is built with.
struct MapRuntimeTrustEncounterTestAccess
{
    static trust::View Fill(MapRuntime& runtime, const MapSession& trust, const std::uint64_t nowMillis)
    {
        trust::View view;
        runtime.FillTrustEncounter(trust, view, nowMillis);
        return view;
    }
};

} // namespace bahamut::map

namespace
{

using namespace bahamut;
using namespace bahamut::map;

constexpr std::uint32_t kLeaderId     = 0x100;
constexpr std::uint32_t kPeerId       = 0x200;
constexpr std::uint32_t kTemplateId   = 0x300;
constexpr std::uint32_t kPartyGroupId = 0x1000;
constexpr const char*   kTemplateName = "Template Trust";
constexpr const char*   kAreaName     = "PrivateAreaMasterTest";
constexpr std::uint32_t kAreaId       = 7U;
constexpr std::uint32_t kFastBlade    = 27150U;
constexpr std::uint64_t kTickMillis   = 333U;
constexpr std::uint64_t kWorkMillis   = 1000U;
constexpr std::uint64_t kAppearDelay  = 5000U;
// Catalog rows registered for the cast tests; no real action uses these ids.
constexpr std::uint32_t kCircleSkillId = 60001U;
constexpr std::uint32_t kBoxSkillId    = 60002U;
constexpr std::uint32_t kBlastSkillId  = 60003U;
constexpr std::uint32_t kSpellId       = 60004U;

// Callees such as EngagePlayer stamp the wall clock, so the fake clock starts there.
std::uint64_t WallClockMillis()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

TrustLoadout MakeLoadout(const ClassId classId, const std::uint8_t level)
{
    TrustLoadout loadout;
    loadout.classId = ClassIdValue<std::uint8_t>(classId);
    loadout.jobId   = 0U; // class only: a job must belong to the class
    loadout.level   = level;
    return loadout;
}

// Dispatches nothing; the runtime needs a script host to tick.
class QuietLua final : public IMapLuaRuntime
{
public:
    FakeMapLuaRuntime metadata;

    [[nodiscard]] DamageTakenOutcome RunDamageTakenHook(
        std::uint32_t fullStatusId, const bahamut::map::StatusEffect& effect, const DamageTakenHit& hit) override
    {
        return metadata.RunDamageTakenHook(fullStatusId, effect, hit);
    }

    [[nodiscard]] MobModifierOutcome RunMobModifierHook(
        std::uint32_t fullStatusId, const MobState& mob, const bahamut::map::StatusEffect& effect, bool gain) override
    {
        return metadata.RunMobModifierHook(fullStatusId, mob, effect, gain);
    }

    std::optional<PlayerEquipmentBonuses> CalculateEquipmentBonuses(const CharacterCore&) override
    {
        return PlayerEquipmentBonuses{};
    }

    std::optional<MapLuaItemEntry> FindItemData(std::uint32_t itemId) const override
    {
        return metadata.FindItemData(itemId);
    }

    MapLuaRuntimeStatus CallPlayerHook(
        MapLuaHookKind hook, MapSession& session, std::uint32_t zoneId, std::string_view zoneName) override
    {
        return metadata.CallPlayerHook(hook, session, zoneId, zoneName);
    }

    MapLuaRuntimeStatus FireBattleCommand(
        const MapSession&           session,
        std::uint32_t               zoneId,
        std::string_view            zoneName,
        const BattleCommandRequest& request,
        const BattleCommandDispatchStats&) override
    {
        MapLuaRuntimeStatus status;
        status.hook         = MapLuaHookKind::BattleCommand;
        status.sessionId    = session.sessionId;
        status.characterId  = session.ActorId();
        status.zoneId       = zoneId;
        status.zoneName     = std::string(zoneName);
        status.functionName = "onBattleCommand";
        status.executed     = true;
        static_cast<void>(request);
        return status;
    }
};

// A leader and a bystander through ZoneInComplete, an unlogged template row and one gladiator
// trust in the leader's party. Time is driven by the test through Advance.
struct EncounterWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    ZoneRegistry                                              zones = MakeZoneRegistry();
    QuietLua                                                  lua;
    SeededMapRuntime                                          runtime;
    std::uint64_t                                             clock    = WallClockMillis();
    std::uint64_t                                             lastWork = 0U;
    std::uint32_t                                             trustId  = 0U;

    EncounterWorld()
    : runtime(zones, lua)
    {
        CharacterCore row = dbInterface.db.character();
        row.id            = kTemplateId;
        row.name          = kTemplateName;
        dbInterface.db.AddCharacter(std::move(row));

        runtime.SetSeamlessPeerRetentionClock([this]()
                                              {
                                                  return clock;
                                              });
        runtime.Commands().levelIndex.Add(ClassId::Gla, 1U, kFastBlade);
        runtime.Commands().availabilityIndex.Add(ClassId::Gla, 1U, kFastBlade);

        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));

        clock                      = clock + kAppearDelay;
        lastWork                   = clock;
        const TrustLoadout loadout = MakeLoadout(ClassId::Gla, 20U);
        const auto         spawned = runtime.SpawnTrust(kLeaderId, kTemplateId, clock, &loadout);
        REQUIRE(spawned.has_value());
        trustId = *spawned;
        REQUIRE(runtime
                    .Social()
                    .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, trustId } })
                    .Succeeded());
        runtime.TickTrusts(clock);

        MapSession& leader                 = Leader();
        leader.character->parameters.hpMax = 1000U;
        leader.character->parameters.hp    = 1000U;
        MapSession& trust                  = Trust();
        trust.character->parameters.hp     = trust.character->parameters.hpMax;
        trust.character->parameters.mp     = trust.character->parameters.mpMax;
        trust.character->parameters.tp     = 3000U;
    }

    [[nodiscard]] MapSession& Trust()
    {
        MapSession* trust = runtime.Sessions().GetSession(trustId);
        REQUIRE(trust != nullptr);
        return *trust;
    }

    [[nodiscard]] MapSession& Leader()
    {
        MapSession* leader = runtime.Sessions().GetSession(kLeaderId);
        REQUIRE(leader != nullptr);
        return *leader;
    }

    void Advance(const std::uint64_t millis)
    {
        const std::uint64_t until = clock + millis;
        while (clock < until)
        {
            // Callees stamp the wall clock, so the test clock never falls behind it.
            clock = std::max(clock + kTickMillis, WallClockMillis());
            runtime.TickCombat(clock);
            if (clock - lastWork >= kWorkMillis)
            {
                lastWork = clock;
                runtime.TickTrusts(clock);
            }
        }
    }

    // The leader starts a private content area it owns; the trust follows it in.
    [[nodiscard]] MapContentAreaState& EnterContentArea()
    {
        MapSession&         leader = Leader();
        MapContentAreaState area;
        area.contentAreaId   = kAreaId;
        area.ownerSessionId  = leader.sessionId;
        area.parentZoneId    = leader.zoneId;
        area.areaName        = kAreaName;
        area.privateAreaType = 1U;
        area.directorActorId = 0x123U;
        leader.RegisterContentArea(area);
        leader.contentAreas.push_back(area);

        CharacterCore& character           = *leader.character;
        character.currentPrivateArea       = area.areaName;
        character.currentPrivateAreaType   = area.privateAreaType;
        character.currentContentInstanceId = ContentInstanceIdOf(area);
        Advance(3000U);
        return leader.contentAreas.back();
    }

    // A living hostile mob of the leader's content area, a little way from the leader.
    MobState& AddAreaMob(const std::uint32_t actorId, const std::uint32_t hpMax, const double offsetZ)
    {
        MapSession& leader = Leader();
        MobState&   mob    = runtime.Mobs().GetOrCreate(actorId);
        mob.actorId        = actorId;
        mob.classId        = 2100509U;
        mob.level          = 5U;
        mob.zoneId         = leader.zoneId;
        mob.isHostile      = true;
        mob.noAutoAttack   = true;
        mob.allegiance     = kEnemyTargetingAllegiance;
        mob.hpMax = mob.hp = hpMax;
        mob.position       = leader.character->position;
        mob.position.z += offsetZ;
        mob.owningSessionId     = leader.sessionId;
        mob.owningContentAreaId = kAreaId;
        return mob;
    }

    [[nodiscard]] trust::View TrustView()
    {
        return MapRuntimeTrustEncounterTestAccess::Fill(runtime, Trust(), clock);
    }
};

[[nodiscard]] const trust::Hazard* HazardFrom(const trust::View& view, const std::uint32_t sourceActorId)
{
    const auto found = std::find_if(view.hazards.begin(), view.hazards.end(), [sourceActorId](const trust::Hazard& hazard)
                                    {
                                        return hazard.sourceActorId == sourceActorId;
                                    });
    return found != view.hazards.end() ? &*found : nullptr;
}

void RegisterCastSpecs(EncounterWorld& world)
{
    BattleCommandSpec skill;
    skill.commandType = BattleCommandType::WeaponSkill;
    skill.scriptName  = "actions/mobskills/default";
    skill.range       = 30U;
    skill.rangeHeight = 20U;

    BattleCommandSpec circle = skill;
    circle.aoeType           = 1U;
    circle.aoeRange          = 7U;
    circle.aoeTarget         = 1U; // centred on the caster
    REQUIRE(world.runtime.BattleCommands().Register(kCircleSkillId, circle));

    BattleCommandSpec box = skill;
    box.aoeType           = 3U;
    box.aoeRange          = 20U;
    box.aoeMinRange       = 2.0F;
    box.rangeWidth        = 6U;
    box.aoeTarget         = 1U;
    REQUIRE(world.runtime.BattleCommands().Register(kBoxSkillId, box));

    BattleCommandSpec blast = skill;
    blast.aoeType           = 1U;
    blast.aoeRange          = 5U;
    REQUIRE(world.runtime.BattleCommands().Register(kBlastSkillId, blast));

    BattleCommandSpec spell;
    spell.commandType = BattleCommandType::Magic;
    spell.scriptName  = "actions/spells/default";
    spell.range       = 30U;
    spell.rangeHeight = 20U;
    spell.aoeType     = 1U;
    spell.aoeRange    = 6U; // centred on the target
    REQUIRE(world.runtime.BattleCommands().Register(kSpellId, spell));
}

} // namespace

TEST_CASE("A trust follows its leader into a private content area", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;
    const auto&    area = world.EnterContentArea();

    const MapSession* trust = world.runtime.Sessions().GetSession(world.trustId);
    REQUIRE(trust != nullptr);
    REQUIRE(trust->character.has_value());
    const CharacterCore& leader = *world.Leader().character;
    CHECK(trust->character->currentPrivateArea == std::optional<std::string>(kAreaName));
    CHECK(trust->character->currentPrivateAreaType == 1U);
    CHECK(trust->character->currentContentInstanceId == ContentInstanceIdOf(area));
    CHECK(trust->character->currentContentInstanceId == leader.currentContentInstanceId);
    CHECK(std::hypot(trust->character->position.x - leader.position.x, trust->character->position.z - leader.position.z) < 10.0);
}

TEST_CASE("A trust outside a content area has no encounter and no hazards", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;

    const trust::View view = world.TrustView();

    CHECK_FALSE(view.encounter.active);
    CHECK(view.hazards.empty());
}

TEST_CASE("A trust reads its content area's script hints into the encounter view", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;
    static_cast<void>(world.EnterContentArea());
    ContentTrustHints& hints = world.Leader().contentAreas.back().trustHints;
    const auto         now   = world.clock;

    hints.hasArena           = true;
    hints.arenaX             = 12.0;
    hints.arenaZ             = -4.0;
    hints.arenaRadius        = 22.0;
    hints.bossRing           = 10.0;
    hints.avoidedCommandIds  = { 27310U, 27311U };
    hints.priorityActorIds   = { 0x602U };
    hints.retreatRadius      = 17.0;
    hints.retreatUntilMillis = now + 5000U;
    hints.gatherUntilMillis  = now + 5000U;
    hints.gatherRecover      = true;
    hints.hazards.push_back({ "erupt1", false, 1.0, 2.0, 1.0, 2.0, 7.5, now + 4000U });
    hints.hazards.push_back({ "cyclone", true, 3.0, 4.0, 9.0, 4.0, 5.0, now + 3000U });
    // Gone off well before now: skipped on read.
    hints.hazards.push_back({ "old", false, 0.0, 0.0, 0.0, 0.0, 7.5, now - 5000U });

    // The boss, a nail marked as priority, a helper nobody can hit and a boss that stays out of play.
    MobState& boss      = world.AddAreaMob(0x601U, 90000U, 6.0);
    boss.currentAIState = MobAIState::Engaged;
    world.AddAreaMob(0x602U, 800U, 8.0);
    MobState& helper                      = world.AddAreaMob(0x603U, 99999U, 9.0);
    helper.isAttackable                   = false;
    MobState& vanished                    = world.AddAreaMob(0x604U, 500U, 10.0);
    vanished.isAttackable                 = false;
    vanished.keepsEnmityWhileUnattackable = true;
    MobState& dead                        = world.AddAreaMob(0x605U, 120000U, 11.0);
    dead.hp                               = 0U;

    const trust::View view = world.TrustView();

    REQUIRE(view.encounter.active);
    CHECK(view.encounter.arenaCenter.x == Catch::Approx(12.0));
    CHECK(view.encounter.arenaCenter.z == Catch::Approx(-4.0));
    CHECK(view.encounter.arenaRadius == Catch::Approx(22.0));
    CHECK(view.encounter.bossRing == Catch::Approx(10.0));
    CHECK(view.encounter.avoidedCommands == std::vector<std::uint32_t>{ 27310U, 27311U });
    CHECK(view.encounter.retreatRadius == Catch::Approx(17.0));
    CHECK(view.encounter.gathering);
    CHECK(view.encounter.gatherRecovery);
    CHECK(view.encounter.bossActorId == 0x601U);
    CHECK(view.encounter.priorityTargets == std::vector<std::uint32_t>{ 0x602U });
    CHECK(view.encounter.fightOn);

    REQUIRE(view.hazards.size() == 2U);
    const auto& circle = *std::find_if(view.hazards.begin(), view.hazards.end(), [](const trust::Hazard& hazard)
                                       {
                                           return hazard.shape == trust::HazardShape::Circle;
                                       });
    CHECK(circle.a.x == Catch::Approx(1.0));
    CHECK(circle.a.z == Catch::Approx(2.0));
    CHECK(circle.radius == Catch::Approx(7.5));
    CHECK(circle.endsAtMillis == now + 4000U);
    const auto& lane = *std::find_if(view.hazards.begin(), view.hazards.end(), [](const trust::Hazard& hazard)
                                     {
                                         return hazard.shape == trust::HazardShape::Line;
                                     });
    CHECK(lane.a.x == Catch::Approx(3.0));
    CHECK(lane.b.x == Catch::Approx(9.0));
    CHECK(lane.b.z == Catch::Approx(4.0));
    CHECK(lane.radius == Catch::Approx(5.0));
    CHECK(lane.endsAtMillis == now + 3000U);

    // Past their end times the retreat, the gather and the hazards fall away.
    world.clock += 6000U;
    const trust::View later = world.TrustView();
    CHECK(later.encounter.active);
    CHECK(later.encounter.retreatRadius == 0.0);
    CHECK_FALSE(later.encounter.gathering);
    CHECK_FALSE(later.encounter.gatherRecovery);
    CHECK(later.hazards.empty());
}

TEST_CASE("A hint area without a trust arena leaves the encounter inactive", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;
    static_cast<void>(world.EnterContentArea());
    ContentTrustHints& hints = world.Leader().contentAreas.back().trustHints;
    hints.hazards.push_back({ "erupt1", false, 1.0, 2.0, 1.0, 2.0, 7.5, world.clock + 4000U });

    const trust::View view = world.TrustView();

    CHECK_FALSE(view.encounter.active);
    CHECK(view.hazards.size() == 1U);
}

TEST_CASE("Mob casts under way become hazards that end when they resolve", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;
    static_cast<void>(world.EnterContentArea());
    RegisterCastSpecs(world);
    const MapSession&       leader = world.Leader();
    const CharacterPosition lead   = leader.character->position;
    const std::uint64_t     now    = world.clock;

    const auto queue = [&](MobState& mob, const std::uint32_t commandId, const BattleCommandType type)
    {
        BattleCommandRequest request;
        request.sourceActorId = mob.actorId;
        request.targetActorId = kLeaderId;
        request.commandId     = commandId;
        request.commandType   = type;
        return request;
    };

    // A circle centred on the caster.
    MobState& circleMob          = world.AddAreaMob(0x611U, 5000U, 12.0);
    circleMob.activeSkillRequest = queue(circleMob, kCircleSkillId, BattleCommandType::WeaponSkill);
    circleMob.skillResolveMillis = now + 2000U;

    // A box along the caster's facing (+Z at rotation 0), two yalms out to twenty, six wide.
    MobState& boxMob          = world.AddAreaMob(0x612U, 5000U, 14.0);
    boxMob.position.x         = lead.x - 6.0;
    boxMob.position.rotation  = 0.0;
    boxMob.activeSkillRequest = queue(boxMob, kBoxSkillId, BattleCommandType::WeaponSkill);
    boxMob.skillResolveMillis = now + 3000U;

    // A script's ground blast lands where it was aimed, whoever the caster faces.
    MobState&            blastMob = world.AddAreaMob(0x613U, 5000U, 16.0);
    BattleCommandRequest blast    = queue(blastMob, kBlastSkillId, BattleCommandType::WeaponSkill);
    blast.hasAoeOrigin            = true;
    blast.aoeOriginX              = lead.x + 4.0;
    blast.aoeOriginY              = lead.y;
    blast.aoeOriginZ              = lead.z - 9.0;
    blastMob.activeSkillRequest   = blast;
    blastMob.skillResolveMillis   = now + 2500U;

    // A spell centred on its target, the leader.
    MobState&   spellMob = world.AddAreaMob(0x614U, 5000U, 18.0);
    ActorHandle target;
    target.kind                 = TargetKind::Player;
    target.actorId              = kLeaderId;
    spellMob.casting            = true;
    spellMob.spellId            = static_cast<std::uint16_t>(kSpellId);
    spellMob.castStartMs        = now;
    spellMob.castMs             = 2500U;
    spellMob.castTarget         = target;
    spellMob.activeSpellRequest = queue(spellMob, kSpellId, BattleCommandType::Magic);

    // At its deadline but unresolved: the brain thinks before the mob tick, so it stays.
    MobState& lateMob          = world.AddAreaMob(0x615U, 5000U, 20.0);
    lateMob.activeSkillRequest = queue(lateMob, kCircleSkillId, BattleCommandType::WeaponSkill);
    lateMob.skillResolveMillis = now;

    // A source out of play casts nothing a trust should read.
    MobState& hidden          = world.AddAreaMob(0x618U, 5000U, 21.0);
    hidden.isAttackable       = false;
    hidden.activeSkillRequest = queue(hidden, kCircleSkillId, BattleCommandType::WeaponSkill);
    hidden.skillResolveMillis = now + 2000U;

    // A mob on the party's side and one far out of range warn of nothing.
    MobState& ally             = world.AddAreaMob(0x616U, 5000U, 22.0);
    ally.isHostile             = false;
    ally.allegiance            = kPlayerTargetingAllegiance;
    ally.activeSkillRequest    = queue(ally, kCircleSkillId, BattleCommandType::WeaponSkill);
    ally.skillResolveMillis    = now + 2000U;
    MobState& distant          = world.AddAreaMob(0x617U, 5000U, 60.0);
    distant.activeSkillRequest = queue(distant, kCircleSkillId, BattleCommandType::WeaponSkill);
    distant.skillResolveMillis = now + 2000U;

    const trust::View view = world.TrustView();

    const auto* circle = HazardFrom(view, 0x611U);
    REQUIRE(circle != nullptr);
    CHECK(circle->shape == trust::HazardShape::Circle);
    CHECK(circle->a.x == Catch::Approx(circleMob.position.x));
    CHECK(circle->a.z == Catch::Approx(circleMob.position.z));
    CHECK(circle->radius == Catch::Approx(7.0));
    CHECK(circle->endsAtMillis == now + 2000U);

    const auto* box = HazardFrom(view, 0x612U);
    REQUIRE(box != nullptr);
    CHECK(box->shape == trust::HazardShape::Line);
    CHECK(box->a.x == Catch::Approx(boxMob.position.x));
    CHECK(box->a.z == Catch::Approx(boxMob.position.z + 2.0));
    CHECK(box->b.x == Catch::Approx(boxMob.position.x));
    CHECK(box->b.z == Catch::Approx(boxMob.position.z + 20.0));
    CHECK(box->radius == Catch::Approx(3.0));
    CHECK(box->endsAtMillis == now + 3000U);

    const auto* ground = HazardFrom(view, 0x613U);
    REQUIRE(ground != nullptr);
    CHECK(ground->shape == trust::HazardShape::Circle);
    CHECK(ground->a.x == Catch::Approx(lead.x + 4.0));
    CHECK(ground->a.z == Catch::Approx(lead.z - 9.0));
    CHECK(ground->radius == Catch::Approx(5.0));
    CHECK(ground->endsAtMillis == now + 2500U);

    const auto* spell = HazardFrom(view, 0x614U);
    REQUIRE(spell != nullptr);
    CHECK(spell->shape == trust::HazardShape::Circle);
    CHECK(spell->a.x == Catch::Approx(lead.x));
    CHECK(spell->a.z == Catch::Approx(lead.z));
    CHECK(spell->radius == Catch::Approx(6.0));
    CHECK(spell->endsAtMillis == now + 2500U);

    CHECK(HazardFrom(view, 0x615U) != nullptr);
    CHECK(HazardFrom(view, 0x618U) == nullptr);
    CHECK(circle->heightBand == Catch::Approx(20.0));
    CHECK(HazardFrom(view, 0x616U) == nullptr);
    CHECK(HazardFrom(view, 0x617U) == nullptr);
    CHECK(view.hazards.size() == 5U);
}

TEST_CASE("A mob's catalog cone warns a trust without a behavior area", "[map][trust][trust-encounter-runtime]")
{
    EncounterWorld world;
    static_cast<void>(world.EnterContentArea());
    constexpr std::uint32_t kConeSkillId = 60005U;
    BattleCommandSpec       cone;
    cone.commandType    = BattleCommandType::WeaponSkill;
    cone.scriptName     = "actions/mobskills/default";
    cone.range          = 30U;
    cone.rangeHeight    = 20U;
    cone.aoeType        = 2U;
    cone.aoeRange       = 12U;
    cone.aoeConeAngle   = 0.5F;
    cone.aoeRotateAngle = 1.0F; // behind the mob
    REQUIRE(world.runtime.BattleCommands().Register(kConeSkillId, cone));

    MobState&            mob = world.AddAreaMob(0x621U, 5000U, 6.0);
    BattleCommandRequest request;
    request.sourceActorId  = mob.actorId;
    request.targetActorId  = kLeaderId;
    request.commandId      = kConeSkillId;
    request.commandType    = BattleCommandType::WeaponSkill;
    mob.activeSkillRequest = request;
    mob.skillResolveMillis = world.clock + 2000U;

    const trust::View view   = world.TrustView();
    const auto*       hazard = HazardFrom(view, 0x621U);
    REQUIRE(hazard != nullptr);
    const CharacterPosition lead = world.Leader().character->position;
    CHECK(hazard->shape == trust::HazardShape::Cone);
    CHECK(hazard->radius == Catch::Approx(12.0));
    CHECK(hazard->halfAngle == Catch::Approx(std::numbers::pi / 4.0));
    CHECK(std::cos(hazard->facing - std::atan2(lead.x - mob.position.x, lead.z - mob.position.z)) == Catch::Approx(-1.0));
}
