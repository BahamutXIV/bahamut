#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <string>
#include <utility>

#include "ai/helpers/mob_detection.h"
#include "data/datasets/mob_pools/dataset.h"
#include "data/enums/status_effect.h"
#include "harness/test_application.h"
#include "mob/ambient_mobs.h"
#include "navigation/navmesh_provider.h"

namespace
{

using namespace bahamut::map;

// The detector matches the first player's level so the level-gap gate stays open.
MobState& AddDetectorMob(MapRuntime& runtime)
{
    MobState& mob = runtime.Mobs().GetOrCreate(0x500U);
    if (const MapSession* player = runtime.Sessions().GetSession(0x100U); player && player->character)
    {
        mob.level = player->character->parameters.mainSkillLevel;
    }
    mob.zoneId        = 131U;
    mob.hp            = 100U;
    mob.hpMax         = 100U;
    mob.isHostile     = true;
    mob.position      = {};
    mob.behaviorFlags = MobBehaviorFlags::Aggressive | MobBehaviorFlags::Sight;
    return mob;
}

class CountingSightNavmesh final : public NavmeshProvider
{
public:
    mutable std::size_t raycasts = 0U;
    bool                visible  = false;

    [[nodiscard]] bool HasNavmesh() const override
    {
        return true;
    }

    [[nodiscard]] bool HasLineOfSight(const CharacterPosition&, const CharacterPosition&) const override
    {
        ++raycasts;
        return visible;
    }

    [[nodiscard]] std::vector<CharacterPosition> GetPath(
        const CharacterPosition&, const CharacterPosition&, double, std::size_t) const override
    {
        return {};
    }

    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(const CharacterPosition&) const override
    {
        return std::nullopt;
    }
};

} // namespace

TEST_CASE("Sight raycasts follow range facing and other passive senses", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob    = AddDetectorMob(runtime);
    auto* player = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    CountingSightNavmesh navmesh;

    player->character->position = { 0.000, 0.000, mob.detectionRangeYalms + 1.0, 0.000 };
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh));
    CHECK(navmesh.raycasts == 0U);
    player->character->position = { 0.000, 0.000, -1.000, 0.000 };
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh));
    CHECK(navmesh.raycasts == 0U);
    player->character->position.z = 1.000;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh));
    CHECK(navmesh.raycasts == 1U);

    mob.behaviorFlags = MobBehaviorFlags::Sight | MobBehaviorFlags::Sound;
    player->moveState = 2U;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh));
    CHECK(navmesh.raycasts == 1U);
    mob.behaviorFlags = MobBehaviorFlags::Sound;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh));
    CHECK(navmesh.raycasts == 1U);
}

TEST_CASE("Sight raycasts skip candidates that cannot improve selection", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec      peer;
    peer.sessionId = 0x101U;
    peer.name      = "DetectionPeer";
    app.RegisterPlayer(peer);
    auto& runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x101U, true }, runtime.Zones()).Succeeded());
    auto&      mob = AddDetectorMob(runtime);
    const auto ids = runtime.Sessions().SessionIds();
    REQUIRE(ids.size() == 2U);
    auto* first  = runtime.Sessions().GetSession(ids[0]);
    auto* second = runtime.Sessions().GetSession(ids[1]);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    REQUIRE(first->character.has_value());
    REQUIRE(second->character.has_value());
    first->character->position     = { 0.0, 0.0, 2.0, 0.0 };
    second->character->position    = { 0.0, 0.0, 3.0, 0.0 };
    std::size_t   expectedRaycasts = 1U;
    std::uint32_t expectedActor    = first->ActorId();
    SECTION("farther candidate skips its ray")
    {
    }
    SECTION("closer candidate still casts")
    {
        second->character->position.z = 1.0;
        expectedRaycasts              = 2U;
        expectedActor                 = second->ActorId();
    }
    SECTION("equal distance still honors the actor id tie break")
    {
        second->character->position.z = 2.0;
        expectedActor                 = std::min(first->ActorId(), second->ActorId());
        expectedRaycasts              = expectedActor == first->ActorId() ? 1U : 2U;
    }
    CountingSightNavmesh navmesh;
    navmesh.visible     = true;
    const auto selected = FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob, &navmesh);
    REQUIRE(selected.has_value());
    CHECK(selected->actorId == expectedActor);
    CHECK(navmesh.raycasts == expectedRaycasts);
}

TEST_CASE("Mob pools accept all defined detection bits", "[map][mob_detection][mob-detection]")
{
    const auto        detection = GENERATE(8U, 9U, 15U, 16U, 32U, 63U);
    const std::string yaml =
        "pools:\n  detector:\n    id: 1\n    actor_class_id: 1\n"
        "    combat_delay: 1000\n    detection_type: " +
        std::to_string(detection) + "\n";
    const auto pools = data::pools::Dataset::Decode(yaml);
    REQUIRE(pools.at("detector").detectionType == detection);
}

TEST_CASE("Mob pools reject undefined detection bits", "[map][mob_detection][mob-detection]")
{
    const auto        detection = GENERATE(64U, 255U);
    const std::string yaml =
        "pools:\n  detector:\n    id: 1\n    actor_class_id: 1\n"
        "    combat_delay: 1000\n    detection_type: " +
        std::to_string(detection) + "\n";
    REQUIRE_THROWS(data::pools::Dataset::Decode(yaml));
}

TEST_CASE("Ambient passive senses survive pool loading and engage on tick", "[map][mob_detection][mob-detection]")
{
    const auto       detection = GENERATE(8U, 9U, 32U, 33U);
    const bool       magic     = (detection & 32U) != 0U;
    data::Population population;
    population.pools = data::pools::Dataset::Decode(
        "pools:\n  detector:\n    id: 1\n    actor_class_id: 1\n"
        "    combat_delay: 1000\n    detection_range: 10\n    detection_type: " +
        std::to_string(detection) + "\n");
    population.actorClasses[1U].classPath = "/Chara/Npc/Monster/Lemming/LemmingStandard";
    data::mobs::Records zone;
    zone.zoneId                     = 131U;
    auto& definition                = zone.templates["detector"];
    definition.pool                 = "detector";
    definition.attributes.isAmbient = true;
    data::mobs::Spawn location;
    location.id           = 131001U;
    location.minLevel     = 1U;
    location.maxLevel     = 1U;
    location.templateName = "detector";
    location.roams        = false;
    zone.spawns.push_back(location);
    population.zones.push_back(zone);

    const auto rows = QueryAmbientMobs{ population }.GetAmbientMobRows();
    INFO(rows.dbStatus.message);
    REQUIRE(rows.Succeeded());
    REQUIRE(rows.rows.size() == 1U);
    REQUIRE(HasMobBehaviorFlag(rows.rows.front().behaviorFlags, MobBehaviorFlags::LowHp) == !magic);
    REQUIRE(HasMobBehaviorFlag(rows.rows.front().behaviorFlags, MobBehaviorFlags::Magic) == magic);
    REQUIRE(HasMobBehaviorFlag(rows.rows.front().behaviorFlags, MobBehaviorFlags::Sight) == ((detection & 1U) != 0U));

    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto spawns = BuildAmbientMobSpawns(rows.rows, {}, runtime.Zones());
    REQUIRE(spawns.size() == 1U);
    const auto actorId = spawns.front().spawn.actorId;
    runtime.SetAmbientMobSpawns(std::move(spawns));
    auto* mob = runtime.Mobs().Get(actorId);
    REQUIRE(mob != nullptr);
    REQUIRE(HasMobBehaviorFlag(mob->behaviorFlags, MobBehaviorFlags::LowHp) == !magic);
    REQUIRE(HasMobBehaviorFlag(mob->behaviorFlags, MobBehaviorFlags::Magic) == magic);
    auto* player = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->position                  = { 0.000, 0.000, -5.000, 0.000 };
    player->character->parameters.hpMax          = 400U;
    player->character->parameters.hp             = 300U;
    player->character->parameters.mainSkillLevel = mob->level;
    player->moveState                            = 0U;
    REQUIRE(runtime.TickMobAt(actorId, 1000U).Succeeded());
    REQUIRE(mob->enmity.Size() == 0U);
    player->character->parameters.hp = 299U;
    if (magic)
    {
        BattleCommandRequest request;
        request.commandType = BattleCommandType::Magic;
        REQUIRE(player->activeBattleCommand.QueueWithTimings(request, 1000U, 2000U, 1000U, 1250U) == BattleCommandQueueResult::Accepted);
    }
    REQUIRE(runtime.TickMobAt(actorId, 1100U).Succeeded());
    REQUIRE(mob->enmity.Size() == 1U);
}

TEST_CASE("Passive senses include eight yalms of height and reject beyond", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob         = AddDetectorMob(runtime);
    mob.behaviorFlags = GENERATE(MobBehaviorFlags::Sight, MobBehaviorFlags::Scent, MobBehaviorFlags::Sound, MobBehaviorFlags::LowHp, MobBehaviorFlags::Magic);
    auto* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player);
    REQUIRE(player->character);
    player->character->parameters.hpMax = 400U;
    player->character->parameters.hp    = 299U;
    player->moveState                   = 2U;
    BattleCommandRequest request;
    request.commandType = BattleCommandType::Magic;
    REQUIRE(player->activeBattleCommand.QueueWithTimings(request, 0U, 2000U, 1000U, 1250U) == BattleCommandQueueResult::Accepted);
    const double sign           = GENERATE(-1.0, 1.0);
    player->character->position = { 0.0, sign * 8.0, 1.0, 0.0 };
    REQUIRE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    player->character->position.y = sign * 8.01;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
}

TEST_CASE("Magic detection requires casting strictly inside sight distance", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob         = AddDetectorMob(runtime);
    mob.behaviorFlags = MobBehaviorFlags::Magic;
    auto* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player);
    REQUIRE(player->character);
    player->character->position = { 0.0, 0.0, -14.99, 0.0 };
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    BattleCommandRequest request;
    request.commandType = BattleCommandType::Magic;
    REQUIRE(player->activeBattleCommand.QueueWithTimings(request, 0U, 2000U, 1000U, 1250U) == BattleCommandQueueResult::Accepted);
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    player->character->position.z = -15.0;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    player->activeBattleCommand.Cancel(1000U);
    player->character->position.z = 1.0;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    request.commandType = BattleCommandType::Range;
    REQUIRE(player->activeBattleCommand.QueueWithTimings(request, 1000U, 2000U, 500U, 1250U) == BattleCommandQueueResult::Accepted);
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
}

TEST_CASE("Passive low-HP detection uses a strict HP threshold without sight fallback", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob               = AddDetectorMob(runtime);
    mob.behaviorFlags       = MobBehaviorFlags::LowHp;
    mob.detectionRangeYalms = 10.0;
    auto* player            = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->position         = { 0.000, 0.000, GENERATE(-10.000, 10.000), 0.000 };
    player->moveState                   = 0U;
    player->character->parameters.hpMax = 400U;
    player->character->parameters.hp    = 299U;
    REQUIRE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->character->parameters.hp = 300U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->character->parameters.hp = 301U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
}

TEST_CASE("Passive low-HP detection keeps shared range height and life gates", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob               = AddDetectorMob(runtime);
    mob.behaviorFlags       = MobBehaviorFlags::LowHp;
    mob.detectionRangeYalms = 10.0;
    auto* player            = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->parameters.hpMax = 400U;
    player->character->parameters.hp    = 299U;
    player->moveState                   = 0U;
    player->character->position         = { 0.000, 0.000, -10.000, 0.000 };
    REQUIRE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->character->position.z = -10.010;
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->character->position = { 0.000, 8.010, -5.000, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->character->position = { 0.000, 0.000, -5.000, 0.000 };
    player->playerState         = PlayerLifeState::KO;
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
    player->playerState              = PlayerLifeState::Normal;
    player->character->parameters.hp = 0U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob).has_value());
}

TEST_CASE("Mob detection applies 3D range and forward half-plane", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());

    MobState&   mob    = AddDetectorMob(runtime);
    MapSession* player = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());

    player->character->position = { 0.000, 0.000, 15.000, 0.000 };
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());

    player->character->position = { 0.000, 0.000, -1.000, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());

    player->character->position = { 0.000, 16.000, 0.000, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());

    player->character->position = { 0.000, 8.010, 5.000, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
}

TEST_CASE("Mob detection chooses nearest then lowest actor id", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec      peer;
    peer.sessionId = 0x101U;
    peer.name      = "DetectionPeer";
    app.RegisterPlayer(peer);

    auto& runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x101U, true }, runtime.Zones()).Succeeded());

    MobState&   mob    = AddDetectorMob(runtime);
    MapSession* first  = runtime.Sessions().GetSession(0x100U);
    MapSession* second = runtime.Sessions().GetSession(0x101U);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    REQUIRE(first->character.has_value());
    REQUIRE(second->character.has_value());

    first->character->position  = { 0.000, 0.000, 5.000, 0.000 };
    second->character->position = { 0.000, 0.000, 10.000, 0.000 };
    const auto nearest          = FindPassiveDetectionTarget(
        runtime.Sessions(), runtime.Mobs(), mob);
    REQUIRE(nearest.has_value());
    REQUIRE(nearest->actorId == first->character->id);

    first->character->position  = { 0.000, 0.000, 5.000, 0.000 };
    second->character->position = { 0.000, 0.000, 5.000, 0.000 };
    const auto tie              = FindPassiveDetectionTarget(
        runtime.Sessions(), runtime.Mobs(), mob);
    REQUIRE(tie.has_value());
    REQUIRE(tie->actorId == std::min(first->character->id, second->character->id));

    first->playerState          = PlayerLifeState::KO;
    second->character->position = { 0.000, 0.000, -1.000, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
}

TEST_CASE("Passive scent detection is omnidirectional and uses mob range", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());

    MobState& mob           = AddDetectorMob(runtime);
    mob.behaviorFlags       = MobBehaviorFlags::Scent;
    mob.detectionRangeYalms = 10.0;
    MapSession* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());

    player->character->position = { 0.000, 0.000, -10.000, 0.000 };
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());

    player->character->position = { 0.000, 0.000, -10.010, 0.000 };
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
}

TEST_CASE("Passive sound detection requires running or active movement", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());

    MobState& mob           = AddDetectorMob(runtime);
    mob.behaviorFlags       = MobBehaviorFlags::Sound;
    mob.detectionRangeYalms = 12.0;
    MapSession* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->character->position = { 0.000, 0.000, -12.000, 0.000 };

    player->moveState = 0U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
    player->moveState = 1U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());

    player->moveState = 2U;
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());
    player->moveState = 3U;
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());

    player->character->position.z = -12.010;
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
}

TEST_CASE("Passive detection combines senses and sight uses configured range", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());

    MobState& mob           = AddDetectorMob(runtime);
    mob.behaviorFlags       = MobBehaviorFlags::Sight | MobBehaviorFlags::Sound;
    mob.detectionRangeYalms = 8.0;
    MapSession* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());

    player->character->position = { 0.000, 0.000, -8.000, 0.000 };
    player->moveState           = 1U;
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());
    player->moveState = 2U;
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());

    player->moveState             = 0U;
    player->character->position.z = 8.000;
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());
    player->character->position.z = 8.010;
    REQUIRE_FALSE(FindPassiveDetectionTarget(
                      runtime.Sessions(), runtime.Mobs(), mob)
                      .has_value());

    mob.behaviorFlags             = MobBehaviorFlags::Aggressive;
    player->character->position.z = 0.000;
    REQUIRE(FindPassiveDetectionTarget(
                runtime.Sessions(), runtime.Mobs(), mob)
                .has_value());
}

TEST_CASE("Passive senses ignore players more than ten levels above the mob", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob         = AddDetectorMob(runtime);
    mob.behaviorFlags = MobBehaviorFlags::Scent;
    mob.level         = 20U;
    auto* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player);
    REQUIRE(player->character);
    player->character->position                  = { 0.0, 0.0, 1.0, 0.0 };
    player->character->parameters.mainSkillLevel = 1U;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    player->character->parameters.mainSkillLevel = 30U;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    player->character->parameters.mainSkillLevel = 31U;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
}

TEST_CASE("Stealth hides a player from mobs at or under its level cap", "[map][mob_detection][mob-detection]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    auto&                          runtime = app.Runtime();
    REQUIRE(runtime.Sessions().ApplySessionBegin({ 0x100U, true }, runtime.Zones()).Succeeded());
    auto& mob         = AddDetectorMob(runtime);
    mob.behaviorFlags = MobBehaviorFlags::Sight | MobBehaviorFlags::Sound;
    auto* player      = runtime.Sessions().GetSession(0x100U);
    REQUIRE(player);
    REQUIRE(player->character);
    const std::uint32_t tier                     = GENERATE(0U, 1U, 2U, 3U);
    const auto          cap                      = static_cast<std::uint16_t>(20U + tier * 10U);
    const auto          over                     = static_cast<std::uint16_t>(cap + 1U);
    player->character->position                  = { 0.0, 0.0, 1.0, 0.0 };
    player->character->parameters.mainSkillLevel = cap;
    player->character->statusEffects.clear();
    player->moveState = 2U;

    mob.level = cap;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    mob.level = over;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));

    CharacterStatusEffect stealth;
    stealth.statusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Stealth) + tier;
    stealth.duration = UINT32_MAX;
    player->character->statusEffects.push_back(stealth);
    mob.level = cap;
    CHECK_FALSE(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
    mob.level = over;
    CHECK(FindPassiveDetectionTarget(runtime.Sessions(), runtime.Mobs(), mob));
}
