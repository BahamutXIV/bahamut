// Trust brain end to end: the brain, the runtime adapter and the walker driven through
// TickCombat on a seeded runtime. Nothing here may write the database.

#include "ability.h"
#include "actor/character_persistence.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut;
using namespace bahamut::map;

constexpr std::uint32_t kLeaderId     = 0x100;
constexpr std::uint32_t kPeerId       = 0x200;
constexpr std::uint32_t kTemplateId   = 0x300;
constexpr std::uint32_t kMobId        = 0x550;
constexpr std::uint32_t kPartyGroupId = 0x1000;
constexpr const char*   kTemplateName = "Template Trust";
constexpr std::uint32_t kFastBlade    = 27150U;
constexpr std::uint32_t kCure         = 27346U;
constexpr std::uint64_t kTickMillis   = 333U;
constexpr std::uint64_t kWorkMillis   = 1000U;
constexpr std::uint64_t kAppearDelay  = 5000U;

// Callees such as EngagePlayer stamp the wall clock, so the fake clock starts there.
std::uint64_t WallClockMillis()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

std::size_t WriteCount(const bahamut::tests::harness::CharacterInterfaceDatabase& db)
{
    return static_cast<std::size_t>(std::count_if(
        db.calls().begin(),
        db.calls().end(),
        [](const auto& call)
        {
            const std::string& query = call.query;
            return query.rfind("INSERT", 0) == 0 || query.rfind("UPDATE", 0) == 0 || query.rfind("DELETE", 0) == 0 ||
                   query.rfind("REPLACE", 0) == 0;
        }));
}

TrustLoadout MakeLoadout(const ClassId classId, const std::uint8_t level)
{
    TrustLoadout loadout;
    loadout.classId = ClassIdValue<std::uint8_t>(classId);
    loadout.jobId   = 0U; // class only: a job must belong to the class
    loadout.level   = level;
    return loadout;
}

// Records every command the runtime dispatches. Hostile targets take damage; friendly targets
// receive healAmount through the heal path when the command is a healing one.
class RecordingLua final : public IMapLuaRuntime
{
public:
    struct Dispatch
    {
        std::uint32_t casterId  = 0U;
        std::uint32_t commandId = 0U;
        std::uint32_t targetId  = 0U;
    };

    FakeMapLuaRuntime       metadata;
    std::vector<Dispatch>   dispatched;
    std::set<std::uint32_t> hostileTargets;
    std::uint16_t           healAmount = 0U;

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
        dispatched.push_back({ session.sessionId, request.commandId, request.targetActorId });
        MapLuaRuntimeStatus status;
        status.hook         = MapLuaHookKind::BattleCommand;
        status.sessionId    = session.sessionId;
        status.characterId  = session.ActorId();
        status.zoneId       = zoneId;
        status.zoneName     = std::string(zoneName);
        status.functionName = "onBattleCommand";
        status.executed     = true;
        if (hostileTargets.contains(request.targetActorId))
        {
            MapLuaRuntimeAction row;
            row.kind          = MapLuaRuntimeActionKind::PushActionResult;
            row.targetActorId = request.targetActorId;
            row.actionAmount  = 50U;
            status.runtimeActions.push_back(row);
        }
        else if (healAmount != 0U && request.targetActorId != 0U)
        {
            MapLuaRuntimeAction row;
            row.kind          = MapLuaRuntimeActionKind::PushActionResult;
            row.targetActorId = request.targetActorId;
            row.actionAmount  = healAmount;
            status.runtimeActions.push_back(row);
        }
        return status;
    }

    [[nodiscard]] std::size_t Count(const std::uint32_t casterId, const std::uint32_t commandId, const std::uint32_t targetId) const
    {
        return static_cast<std::size_t>(std::count_if(
            dispatched.begin(),
            dispatched.end(),
            [&](const Dispatch& entry)
            {
                return entry.casterId == casterId && entry.commandId == commandId && entry.targetId == targetId;
            }));
    }

    [[nodiscard]] std::size_t CountBy(const std::uint32_t casterId, const std::uint32_t targetId) const
    {
        return static_cast<std::size_t>(std::count_if(
            dispatched.begin(),
            dispatched.end(),
            [&](const Dispatch& entry)
            {
                return entry.casterId == casterId && entry.targetId == targetId;
            }));
    }
};

// A leader and a bystander through ZoneInComplete, an unlogged template row and one trust of the
// given class in the leader's party. Time is driven by the test through Advance.
struct BrainWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    ZoneRegistry                                              zones = MakeZoneRegistry();
    RecordingLua                                              lua;
    SeededMapRuntime                                          runtime;
    std::uint64_t                                             clock          = WallClockMillis();
    std::uint64_t                                             lastWork       = 0U;
    std::uint32_t                                             trustId        = 0U;
    std::size_t                                               baselineWrites = 0U;

    BrainWorld(const ClassId classId, const std::uint32_t commandId, const std::uint8_t level = 20U)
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
        runtime.Commands().levelIndex.Add(classId, 1U, commandId);
        runtime.Commands().availabilityIndex.Add(classId, 1U, commandId);

        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));

        // The leader zoned in long ago, so the trust is visible from the start.
        clock                      = clock + kAppearDelay;
        lastWork                   = clock;
        const TrustLoadout loadout = MakeLoadout(classId, level);
        const auto         spawned = runtime.SpawnTrust(kLeaderId, kTemplateId, clock, &loadout);
        REQUIRE(spawned.has_value());
        trustId = *spawned;
        REQUIRE(runtime
                    .Social()
                    .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, trustId } })
                    .Succeeded());
        runtime.TickTrusts(clock);

        // The seeded leader row carries no pools; a living leader at full health.
        MapSession& leader                 = Leader();
        leader.character->parameters.hpMax = 1000U;
        leader.character->parameters.hp    = 1000U;
        MapSession& trust                  = Trust();
        trust.character->parameters.hp     = trust.character->parameters.hpMax;
        trust.character->parameters.mp     = trust.character->parameters.mpMax;
        trust.character->parameters.tp     = 3000U;
        static_cast<void>(runtime.ProcessDrainPendingSends(kLeaderId));
        static_cast<void>(runtime.ProcessDrainPendingSends(kPeerId));
        baselineWrites = WriteCount(dbInterface.db);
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

    MobState& AddHostileMob(const double x, const double z)
    {
        MapSession& leader = Leader();
        MobState&   mob    = runtime.Mobs().GetOrCreate(kMobId);
        mob.actorId        = kMobId;
        mob.classId        = 2100509U;
        mob.level          = 5U;
        mob.zoneId         = leader.zoneId;
        mob.isHostile      = true;
        mob.noAutoAttack   = true;
        mob.allegiance     = kEnemyTargetingAllegiance;
        mob.hpMax = mob.hp = 100000U;
        mob.position       = leader.character->position;
        mob.position.x     = x;
        mob.position.z     = z;
        mob.enmity.AddEnmity(kLeaderId, 100.0);
        lua.hostileTargets.insert(kMobId);
        return mob;
    }

    // One combat tick, with the once-per-second work when due. The hook runs before the tick
    // so a test can move the leader.
    template <typename Hook>
    void Step(Hook&& beforeTick)
    {
        // Callees stamp the wall clock, so the test clock never falls behind it (a slow
        // runner would otherwise hold first swings and windows in the future).
        clock = std::max(clock + kTickMillis, WallClockMillis());
        beforeTick();
        runtime.TickCombat(clock);
        if (clock - lastWork >= kWorkMillis)
        {
            lastWork = clock;
            runtime.TickTrusts(clock);
        }
    }

    void Advance(const std::uint64_t millis)
    {
        const std::uint64_t until = clock + millis;
        while (clock < until)
        {
            Step([]
                 {
                 });
        }
    }

    void MoveLeaderTo(const double x, const double z, const std::uint16_t moveState)
    {
        MapSession& leader           = Leader();
        leader.character->position.x = x;
        leader.character->position.z = z;
        leader.moveState             = moveState;
        static_cast<void>(runtime.Players().UpdatePlayerPosition(leader));
    }

    [[nodiscard]] double TrustLeaderDistance()
    {
        const CharacterPosition trust  = Trust().character->position;
        const CharacterPosition leader = Leader().character->position;
        return std::hypot(trust.x - leader.x, trust.z - leader.z);
    }

    [[nodiscard]] bool ViewerSawMoveFrom(const std::uint32_t actorId)
    {
        const auto sends = runtime.ProcessDrainPendingSends(kPeerId).clientSends;
        return ContainsOpcodeFromSource(sends, bahamut::protocol::MapServerOpcode::MoveActorToPosition, actorId);
    }
};

} // namespace

TEST_CASE("A gladiator trust engages and damages a hostile mob that holds the leader's enmity", "[map][trust][trust-brain-runtime]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    MobState&  mob = world.AddHostileMob(world.Leader().character->position.x, world.Leader().character->position.z + 6.0);

    world.Advance(12000U);

    const MapSession& trust = world.Trust();
    CHECK(trust.isAutoAttackEnabled);
    CHECK(trust.attackTarget == kMobId);
    CHECK(world.lua.CountBy(world.trustId, kMobId) > 0U);
    const MobState* after = world.runtime.Mobs().Get(kMobId);
    REQUIRE(after != nullptr);
    CHECK(after->hp < after->hpMax);
    CHECK(after->enmity.EnmityForEntity(world.trustId).value_or(0.0) > 0.0);
    // The trust closed on the mob instead of staying on its follow slot.
    CHECK(std::hypot(trust.character->position.x - mob.position.x, trust.character->position.z - mob.position.z) < 5.0);
    CHECK(world.ViewerSawMoveFrom(world.trustId));
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("A conjurer trust heals a hurt leader", "[map][trust][trust-brain-runtime]")
{
    BrainWorld  world(ClassId::Cnj, kCure);
    MapSession& leader                 = world.Leader();
    using Hp                           = decltype(leader.character->parameters.hp);
    leader.character->parameters.hpMax = 1000U;
    leader.character->parameters.hp    = static_cast<Hp>(400U);
    world.lua.healAmount               = 300U;
    // The resolution heals only a command marked as a healing action.
    auto cure = world.runtime.BattleCommands().Lookup(static_cast<std::uint16_t>(kCure));
    REQUIRE(cure.has_value());
    cure->actionType = 3U;
    static_cast<void>(world.runtime.BattleCommands().Register(kCure, *cure));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));

    std::vector<bahamut::protocol::SubPacket> leaderSends;
    const std::uint64_t                       until = world.clock + 10000U;
    while (world.clock < until && world.lua.Count(world.trustId, kCure, kLeaderId) == 0U)
    {
        world.Advance(kTickMillis);
    }
    world.Advance(2000U);
    leaderSends = world.runtime.ProcessDrainPendingSends(kLeaderId).clientSends;

    CHECK(world.lua.Count(world.trustId, kCure, kLeaderId) > 0U);
    // The heal lands on the leader, whose own client is told: the trust has no client to show it.
    CHECK(world.Leader().character->parameters.hp > 400U);
    CHECK(ContainsOpcodeFromSource(leaderSends, bahamut::protocol::MapServerOpcode::SetActorProperty, world.Leader().character->id));
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("A trust follows a moving leader and stops on its slot", "[map][trust][trust-brain-runtime]")
{
    BrainWorld       world(ClassId::Gla, kFastBlade);
    const double     startX           = world.Trust().character->position.x;
    constexpr double kLeaderStepYalms = 1.5;

    // The leader runs along +X for about 8 s, then stands still.
    world.Leader().character->position.rotation = std::numbers::pi / 2.0;
    double       x                              = world.Leader().character->position.x;
    const double z                              = world.Leader().character->position.z;
    for (int tick = 0; tick < 24; ++tick)
    {
        world.Step([&]
                   {
                       x += kLeaderStepYalms;
                       world.MoveLeaderTo(x, z, 2U);
                   });
    }
    world.Leader().moveState = 0U;
    world.Advance(6000U);

    const MapSession& trust = world.Trust();
    CHECK(trust.character->position.x > startX + 20.0);
    // Rank 0 idle slot sits 2.3 yalms from the leader.
    CHECK(std::abs(world.TrustLeaderDistance() - 2.3) < 0.8);
    CHECK(trust.moveState == 0U);
    CHECK(world.ViewerSawMoveFrom(world.trustId));
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("A trust more than 40 yalms from the leader warps next to it", "[map][trust][trust-brain-runtime]")
{
    BrainWorld   world(ClassId::Gla, kFastBlade);
    const double leaderX = world.Leader().character->position.x;
    world.MoveLeaderTo(leaderX + 70.0, world.Leader().character->position.z, 0U);
    REQUIRE(world.TrustLeaderDistance() > 60.0);

    world.Advance(2000U);

    CHECK(world.TrustLeaderDistance() < 6.0);
    CHECK(world.Trust().character->position.x > leaderX + 50.0);
    CHECK(world.ViewerSawMoveFrom(world.trustId));
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("A knocked out trust stands up on its own after 20 s when the leader is safe", "[map][trust][trust-brain-runtime]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    MobState&  mob = world.runtime.Mobs().GetOrCreate(kMobId);
    mob.actorId    = kMobId;
    mob.zoneId     = world.Leader().zoneId;
    mob.hpMax = mob.hp = 1000U;
    mob.position       = world.Leader().character->position;

    const std::uint32_t hpMax = world.Trust().character->parameters.hpMax;
    REQUIRE(hpMax > 0U);
    static_cast<void>(world.runtime.DamagePlayer(world.trustId, kMobId, hpMax * 2U, world.clock));
    REQUIRE(world.Trust().IsKO());
    world.baselineWrites = WriteCount(world.dbInterface.db);

    world.Advance(10000U);
    CHECK(world.Trust().IsKO());

    world.Advance(14000U);
    const MapSession& trust = world.Trust();
    CHECK_FALSE(trust.IsKO());
    CHECK(trust.character->parameters.hp == std::max<std::uint32_t>(1U, hpMax / 4U));
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

// Adapter tests

namespace
{

constexpr std::uint32_t kAdapterPhalanx = static_cast<std::uint32_t>(bahamut::Action::Phalanx);

// Leader and trust stand together facing +Z with a hostile mob `gap` yalms ahead. Returns the clock.
std::uint64_t PlaceTrustFacingMob(BrainWorld& world, const double gap)
{
    MapSession& leader                  = world.Leader();
    leader.character->position.rotation = 0.0;
    const CharacterPosition position    = leader.character->position;
    REQUIRE(world.runtime.MoveTrust(world.trustId, position, 0.0F, 0U));
    world.AddHostileMob(position.x, position.z + gap);
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));
    return world.clock;
}

} // namespace

TEST_CASE("A trust's Elusive Jump moves it 15 units back for its viewers", "[map][trust][trust-brain-runtime][trust-adapter][movement]")
{
    constexpr std::uint32_t kElusiveJump = 27267U;
    enum class Behind
    {
        Open,
        Pillar,
        LeaderArea,
    };
    const Behind behind = GENERATE(Behind::Open, Behind::Pillar, Behind::LeaderArea);
    CAPTURE(static_cast<int>(behind));
    BrainWorld          world(ClassId::Lnc, kElusiveJump, 50U);
    const std::uint64_t now     = world.clock;
    TrustLoadout        loadout = MakeLoadout(ClassId::Lnc, 50U);
    loadout.jobId               = ClassIdValue<std::uint8_t>(ClassId::Drg);
    REQUIRE(world.runtime.SetTrustLoadout(world.trustId, loadout, now));
    for (const auto& ability : LoadAbilitiesList())
    {
        if (ability.id == kElusiveJump)
        {
            static_cast<void>(world.runtime.BattleCommands().Register(ability.id, ability.battle));
        }
    }
    MapSession& trust = world.Trust();
    // Rotation pi/2 faces +x, so the jump lands toward -x.
    CharacterPosition start = trust.character->position;
    start.rotation          = std::numbers::pi * 0.5;
    REQUIRE(world.runtime.MoveTrust(world.trustId, start, static_cast<float>(start.rotation), 0U));
    if (behind == Behind::Pillar)
    {
        BattleObjectCollision pillar;
        pillar.id       = 1U;
        pillar.uniqueId = "pillar";
        pillar.zoneId   = trust.zoneId;
        pillar.position = { start.x - 6.0, start.y, start.z, 0.0 };
        pillar.radius   = 1.0;
        pillar.height   = 4.0;
        pillar.enabled  = true;
        world.runtime.SetBattleObjectCollisions({ pillar });
    }
    if (behind == Behind::LeaderArea)
    {
        MapContentAreaState area;
        area.areaName                           = "PrivateAreaMasterTest";
        area.privateAreaType                    = 1U;
        area.battleMovementBoundary.kind        = BattleBoundaryKind::Circle;
        area.battleMovementBoundary.x           = start.x;
        area.battleMovementBoundary.z           = start.z;
        area.battleMovementBoundary.a           = 6.0;
        world.Leader().contentAreas             = { area };
        trust.character->currentPrivateArea     = area.areaName;
        trust.character->currentPrivateAreaType = area.privateAreaType;
    }
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    REQUIRE(world.runtime.UseTrustAction(world.trustId, kElusiveJump, world.trustId, now));
    static_cast<void>(world.runtime.TickBattleCommandsAt(world.trustId, now + 1500U));

    const CharacterPosition landed = world.Trust().character->position;
    CHECK(landed.z == Catch::Approx(start.z).margin(0.001));
    CHECK(landed.rotation == Catch::Approx(start.rotation));
    switch (behind)
    {
        case Behind::Open:
            CHECK(landed.x == Catch::Approx(start.x - 15.0));
            break;
        case Behind::Pillar:
            CHECK(landed.x > start.x - 5.0);
            CHECK(landed.x < start.x);
            break;
        case Behind::LeaderArea:
            CHECK(landed.x > start.x - 6.0);
            CHECK(landed.x < start.x - 5.8);
            break;
    }
    if (behind != Behind::LeaderArea)
    {
        CHECK(world.ViewerSawMoveFrom(world.trustId));
    }
}

TEST_CASE("Probing a trust action changes nothing", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    BrainWorld          world(ClassId::Gla, kFastBlade);
    const std::uint64_t now = PlaceTrustFacingMob(world, 2.0);

    // A weaponskill from the sheathed stance would draw the weapon when used; a probe must not.
    REQUIRE(world.Trust().character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, kMobId, now));
    const MapSession& trust = world.Trust();
    CHECK(trust.character->actorState == bahamut::protocol::map::kSetActorStatePassive);
    CHECK(trust.activeBattleCommand.CurrentState() == BattleCommandState::Idle);
    CHECK_FALSE(trust.activeBattleCommand.HasPendingPlayerCommand());
    CHECK(trust.character->parameters.tp == 3000U);
    CHECK(world.runtime.ProcessDrainPendingSends(kPeerId).clientSends.empty());
    CHECK(world.lua.dispatched.empty());

    // The same check answers the same way twice: nothing was consumed.
    CHECK(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, kMobId, now));
    CHECK(world.Trust().activeBattleCommand.CurrentState() == BattleCommandState::Idle);
}

TEST_CASE("A probe refuses what admission would refuse and never queues behind a running command", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    BrainWorld          world(ClassId::Gla, kFastBlade);
    const std::uint64_t now = PlaceTrustFacingMob(world, 2.0);

    CHECK_FALSE(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, 0x9999U, now));
    CHECK_FALSE(world.runtime.ProbeTrustAction(kLeaderId, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.ProbeTrustAction(0xDEADU, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.ProbeTrustAction(world.trustId, 0x1FFFFU, kMobId, now));

    REQUIRE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    // The result floor now holds the slot: the probe says no and does not buffer a press.
    CHECK_FALSE(world.runtime.ProbeTrustAction(world.trustId, kAdapterPhalanx, kMobId, now));
    CHECK_FALSE(world.Trust().activeBattleCommand.HasPendingPlayerCommand());
}

TEST_CASE("Using a trust action admits it, draws the weapon, mirrors to viewers and resolves it once", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    BrainWorld          world(ClassId::Gla, kFastBlade);
    const std::uint64_t now = PlaceTrustFacingMob(world, 2.0);

    REQUIRE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    const MapSession& trust = world.Trust();
    CHECK(trust.character->actorState == bahamut::protocol::map::kSetActorStateActive);
    CHECK_FALSE(world.runtime.ProcessDrainPendingSends(kPeerId).clientSends.empty());
    // The draw from a sheathed stance holds the result for its gate; the battle tick resolves it once.
    static_cast<void>(world.runtime.TickBattleCommandsAt(world.trustId, now + 1500U));
    static_cast<void>(world.runtime.TickBattleCommandsAt(world.trustId, now + 3000U));
    CHECK(world.lua.Count(world.trustId, kFastBlade, kMobId) == 1U);
    // A trust has no hotbar and no database row to write.
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("Using a trust action reports whether admission took it", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    BrainWorld          world(ClassId::Gla, kFastBlade);
    const std::uint64_t now   = PlaceTrustFacingMob(world, 2.0);
    MapSession&         trust = world.Trust();

    CHECK_FALSE(world.runtime.UseTrustAction(kLeaderId, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.UseTrustAction(0xDEADU, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kFastBlade, 0x9999U, now));
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, 0x7777U, kMobId, now));
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, 0x1FFFFU, kMobId, now));

    trust.character->parameters.tp = 0U;
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    trust.character->parameters.tp = 3000U;

    // Facing away from the mob.
    REQUIRE(world.runtime.MoveTrust(world.trustId, trust.character->position, static_cast<float>(std::numbers::pi), 0U));
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    REQUIRE(world.runtime.MoveTrust(world.trustId, trust.character->position, 0.0F, 0U));

    // The mob steps out of reach (the weaponskill range is five yalms).
    MobState& mob = world.runtime.Mobs().GetOrCreate(kMobId);
    mob.position.z += 30.0;
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    mob.position.z -= 30.0;

    // A running recast refuses the action and ends at its time.
    trust.battleCommandReadyAt[static_cast<std::uint16_t>(kFastBlade)] = now + 500U;
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, kMobId, now));
    CHECK(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, kMobId, now + 500U));
    trust.battleCommandReadyAt.clear();

    // A second action behind the result floor of the first.
    REQUIRE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kAdapterPhalanx, kMobId, now));

    trust.playerState = PlayerLifeState::KO;
    CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kAdapterPhalanx, kMobId, now + 5000U));
}

TEST_CASE("A trust action behind the result floor is refused whatever the priority input setting", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    for (const bool enabled : { true, false })
    {
        CAPTURE(enabled);
        BrainWorld          world(ClassId::Gla, kFastBlade);
        const std::uint64_t now                     = PlaceTrustFacingMob(world, 2.0);
        world.Trust().character->actionQueueEnabled = enabled;

        REQUIRE(world.runtime.UseTrustAction(world.trustId, kFastBlade, kMobId, now));
        CHECK_FALSE(world.runtime.UseTrustAction(world.trustId, kAdapterPhalanx, kMobId, now));
        CHECK_FALSE(world.Trust().activeBattleCommand.HasPendingPlayerCommand());
    }
}

TEST_CASE("A trust probe leaves client admission alone", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    BrainWorld          world(ClassId::Gla, kFastBlade);
    const std::uint64_t now = PlaceTrustFacingMob(world, 2.0);

    MapSession& leader              = world.Leader();
    leader.character->parameters.tp = 3000U;
    REQUIRE(leader.character->actorState == bahamut::protocol::map::kSetActorStatePassive);

    // The probe flag must not outlive the probe: the leader's own press still draws and queues,
    // and a second press while the first runs still waits in the pending slot.
    REQUIRE(world.runtime.ProbeTrustAction(world.trustId, kFastBlade, kMobId, now));
    const MapCastBattleCommandResult first = world.runtime.ProcessCommandRequest(kLeaderId, kAdapterPhalanx, kMobId, now);
    REQUIRE(first.Succeeded());
    CHECK(first.admission == MapBattleCommandAdmission::Started);
    CHECK(leader.character->actorState == bahamut::protocol::map::kSetActorStateActive);
    CHECK(leader.activeBattleCommand.CurrentState() != BattleCommandState::Idle);

    const MapCastBattleCommandResult second = world.runtime.ProcessCommandRequest(kLeaderId, kAdapterPhalanx, kMobId, now);
    INFO("second press error " << static_cast<int>(second.error));
    REQUIRE(second.Succeeded());
    CHECK(second.admission == MapBattleCommandAdmission::Buffered);
    CHECK(leader.activeBattleCommand.HasPendingPlayerCommand());
}

TEST_CASE("A stay order keeps a trust on its spot while the leader leaves", "[map][trust][trust-brain-runtime][trust-order]")
{
    BrainWorld              world(ClassId::Gla, kFastBlade);
    const CharacterPosition spot = world.Trust().character->position;
    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Stay, 0U, 0.0F));
    world.Advance(1000U);

    world.MoveLeaderTo(spot.x + 70.0, spot.z, 0U);
    world.Advance(3000U);

    const CharacterPosition after = world.Trust().character->position;
    CHECK(std::hypot(after.x - spot.x, after.z - spot.z) < 3.0);
    CHECK(world.TrustLeaderDistance() > 60.0);

    // Released, the trust is carried to the leader again.
    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Release, 0U, 0.0F));
    world.Advance(3000U);
    CHECK(world.TrustLeaderDistance() < 6.0);
}

TEST_CASE("An attack order engages a mob the party is not fighting", "[map][trust][trust-brain-runtime][trust-order]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    MobState&  mob = world.AddHostileMob(world.Leader().character->position.x, world.Leader().character->position.z + 6.0);
    mob.enmity.RemoveEntity(kLeaderId);

    world.Advance(6000U);
    CHECK_FALSE(world.Trust().isAutoAttackEnabled);

    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Attack, kMobId, 0.0F));
    world.Advance(6000U);
    CHECK(world.Trust().isAutoAttackEnabled);
    CHECK(world.Trust().attackTarget == kMobId);
}

TEST_CASE("A guard trust fights a mob in its radius that the party ignores", "[map][trust][trust-brain-runtime][trust-order]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    MobState&  mob = world.AddHostileMob(world.Leader().character->position.x, world.Leader().character->position.z + 6.0);
    mob.enmity.RemoveEntity(kLeaderId);

    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Guard, 0U, 14.0F));
    world.Advance(6000U);
    CHECK(world.Trust().isAutoAttackEnabled);
    CHECK(world.Trust().attackTarget == kMobId);
}

TEST_CASE("A guard request after a stay order takes over the post", "[map][trust][trust-brain-runtime][trust-order]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    MobState&  mob = world.AddHostileMob(world.Leader().character->position.x, world.Leader().character->position.z + 6.0);
    mob.enmity.RemoveEntity(kLeaderId);

    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Stay, 0U, 0.0F));
    world.Advance(1000U);
    CHECK_FALSE(world.Trust().isAutoAttackEnabled);

    REQUIRE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Guard, 0U, 14.0F));
    world.Advance(6000U);
    CHECK(world.Trust().isAutoAttackEnabled);
    CHECK(world.Trust().attackTarget == kMobId);
}

TEST_CASE("Trust orders refuse what is not a trust or has no target", "[map][trust][trust-brain-runtime][trust-order]")
{
    BrainWorld world(ClassId::Gla, kFastBlade);
    CHECK_FALSE(world.runtime.OrderTrust(kLeaderId, TrustOrderKind::Stay, 0U, 0.0F));
    CHECK_FALSE(world.runtime.OrderTrust(world.trustId + 999U, TrustOrderKind::Stay, 0U, 0.0F));
    CHECK_FALSE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Attack, 0U, 0.0F));
    CHECK_FALSE(world.runtime.OrderTrust(world.trustId, TrustOrderKind::Guard, 0U, -1.0F));
}

TEST_CASE("A trust judges a follow-up's cone by the shape its combo override leaves", "[map][trust][trust-brain-runtime][trust-adapter]")
{
    // Ids with no declared script metadata, so each spec is exactly what is registered here.
    constexpr std::uint32_t kOpener   = 60001U;
    constexpr std::uint32_t kFollowUp = 60002U;
    const bool              dropsCone = GENERATE(true, false);
    CAPTURE(dropsCone);
    BrainWorld world(ClassId::Arc, kOpener);
    world.runtime.Commands().levelIndex.Add(ClassId::Arc, 1U, kFollowUp);
    world.runtime.Commands().availabilityIndex.Add(ClassId::Arc, 1U, kFollowUp);
    world.Trust().character->acquiredCommands = { kOpener, kFollowUp };

    BattleCommandSpec opener;
    opener.commandType = BattleCommandType::WeaponSkill;
    opener.tpCost      = 1000U;
    opener.range       = 20U;
    opener.rangeHeight = 10U;
    opener.comboStep   = 1U;
    opener.comboId1    = kFollowUp;
    opener.scriptName  = "fixture"; // the recorder sees scripted commands
    static_cast<void>(world.runtime.BattleCommands().Register(kOpener, opener));
    BattleCommandSpec followUp = opener;
    followUp.comboStep         = 2U;
    followUp.comboId1          = 0U;
    followUp.range             = 20U;
    followUp.aoeType           = 2U;
    followUp.aoeRange          = 5U;
    followUp.aoeConeAngle      = 0.5F;
    if (dropsCone)
    {
        BattleAoeOverride single;
        single.onCombo       = true;
        followUp.aoeOverride = single;
    }
    static_cast<void>(world.runtime.BattleCommands().Register(kFollowUp, followUp));

    // The archer stands inside the command range and beyond the cone.
    static_cast<void>(PlaceTrustFacingMob(world, 11.0));
    world.runtime.Mobs().GetOrCreate(kMobId).noMove = true;
    MapSession& trust                               = world.Trust();
    trust.lastBattleCommandId                       = kOpener;
    // Admission reads the wall clock, which the fake clock runs ahead of.
    trust.lastBattleCommandAtMs = WallClockMillis();
    constexpr auto kCombo       = static_cast<std::uint32_t>(bahamut::StatusEffect::Combo);
    REQUIRE(world.runtime.AddActorStatusEffect(world.trustId, trust.ActorId(), kCombo, 1U, 0U, 12U, 0U).Succeeded());

    // The archer takes its spot and draws its weapon before the first result, inside the combo window.
    world.Advance(6000U);

    CHECK((world.lua.Count(world.trustId, kFollowUp, kMobId) > 0U) == dropsCone);
    // A skipped follow-up leaves the trust free to use the rest of its bar.
    if (!dropsCone)
    {
        CHECK(world.lua.Count(world.trustId, kOpener, kMobId) > 0U);
    }
}
