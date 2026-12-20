// Trust formation end to end: the formation, the runtime adapter, the brain and the walker driven
// through TickCombat on a seeded runtime. Nothing here may write the database.

#include "actor/character_persistence.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"
#include "navigation/navmesh_loader.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut;
using namespace bahamut::map;

constexpr std::uint32_t kLeaderId         = 0x100;
constexpr std::uint32_t kPeerId           = 0x200;
constexpr std::uint32_t kTemplateId       = 0x300;
constexpr std::uint32_t kMobId            = 0x550;
constexpr std::uint32_t kPartyGroupId     = 0x1000;
constexpr const char*   kTemplateName     = "Template Trust";
constexpr std::uint32_t kFastBlade        = 27150U;
constexpr std::uint64_t kTickMillis       = 333U;
constexpr std::uint64_t kWorkMillis       = 1000U;
constexpr std::uint64_t kAppearDelay      = 5000U;
constexpr std::uint64_t kMaxCatchUpMillis = 3U * kTickMillis;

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

// A straight corridor along z: walkable within halfWidth of centerX, open ground outside it (as a
// ray that starts off the mesh is open). Every other query answers as a flat floor.
class CorridorNavmesh final : public NavmeshProvider
{
public:
    CorridorNavmesh(const double centerX, const double halfWidth)
    : centerX_(centerX)
    , halfWidth_(halfWidth)
    {
    }

    [[nodiscard]] bool HasNavmesh() const override
    {
        return true;
    }

    [[nodiscard]] double Clearance(const CharacterPosition& origin, const double dirX, const double dirZ, const double maxDist) const override
    {
        const double length = std::hypot(dirX, dirZ);
        if (length < 1e-9 || std::abs(origin.x - centerX_) > halfWidth_)
        {
            return maxDist;
        }
        const double ux = dirX / length;
        if (std::abs(ux) < 1e-9)
        {
            return maxDist;
        }
        const double wall = centerX_ + (ux > 0.0 ? halfWidth_ : -halfWidth_);
        return std::clamp((wall - origin.x) / ux, 0.0, maxDist);
    }

    [[nodiscard]] std::optional<CharacterPosition> MoveAlongSurface(
        const CharacterPosition&, const CharacterPosition& end) const override
    {
        return end;
    }

    [[nodiscard]] std::vector<CharacterPosition> GetPath(
        const CharacterPosition&, const CharacterPosition& end, double, std::size_t maxPoints) const override
    {
        return maxPoints == 0U ? std::vector<CharacterPosition>{} : std::vector<CharacterPosition>{ end };
    }

    [[nodiscard]] std::optional<CharacterPosition> SnapToGround(const CharacterPosition& position) const override
    {
        return position;
    }

private:
    double centerX_;
    double halfWidth_;
};

class CorridorNavmeshLoader final : public NavmeshLoader
{
public:
    CorridorNavmeshLoader(const double centerX, const double halfWidth)
    : centerX_(centerX)
    , halfWidth_(halfWidth)
    {
    }

    [[nodiscard]] NavmeshLoadResult Load(std::string_view zoneName) const override
    {
        NavmeshHandle handle;
        handle.zoneName = zoneName;
        return { std::move(handle), {} };
    }

    [[nodiscard]] std::unique_ptr<NavmeshProvider> Provider(const NavmeshHandle&) const override
    {
        return std::make_unique<CorridorNavmesh>(centerX_, halfWidth_);
    }

private:
    double centerX_;
    double halfWidth_;
};

ZoneRegistry MakeZones(const bool loadNavMesh)
{
    auto zone        = MakeZone(23001U);
    zone.loadNavMesh = loadNavMesh;
    ZoneRegistry zones;
    REQUIRE(zones.AddZone(std::move(zone)) == ZoneRegistryError::None);
    return zones;
}

// A leader and a bystander through ZoneInComplete, an unlogged template row and `trustCount` trusts of
// one class in the leader's party. Time is driven by the test through Advance.
struct FormationWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    ZoneRegistry                                              zones;
    FakeMapLuaRuntime                                         lua;
    std::unique_ptr<SeededMapRuntime>                         runtimeOwner;
    SeededMapRuntime&                                         runtime;
    std::uint64_t                                             clock           = WallClockMillis();
    bool                                                      followWallClock = false;
    std::uint64_t                                             lastWork        = 0U;
    std::vector<std::uint32_t>                                trustIds;
    std::size_t                                               baselineWrites = 0U;

    static std::unique_ptr<SeededMapRuntime> MakeRuntime(
        const ZoneRegistry& zones, FakeMapLuaRuntime& lua, std::unique_ptr<NavmeshLoader> loader)
    {
        if (loader != nullptr)
        {
            return std::make_unique<SeededMapRuntime>(zones, std::move(loader));
        }
        return std::make_unique<SeededMapRuntime>(zones, lua);
    }

    FormationWorld(const ClassId classId, const std::size_t trustCount, std::unique_ptr<NavmeshLoader> loader = nullptr)
    : zones(MakeZones(loader != nullptr))
    , runtimeOwner(MakeRuntime(zones, lua, std::move(loader)))
    , runtime(*runtimeOwner)
    {
        CharacterCore row = dbInterface.db.character();
        row.id            = kTemplateId;
        row.name          = kTemplateName;
        dbInterface.db.AddCharacter(std::move(row));

        runtime.SetSeamlessPeerRetentionClock([this]()
                                              {
                                                  return clock;
                                              });
        runtime.Commands().levelIndex.Add(classId, 1U, kFastBlade);
        runtime.Commands().availabilityIndex.Add(classId, 1U, kFastBlade);

        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));

        // The leader zoned in long ago, so the trusts are visible from the start.
        clock    = clock + kAppearDelay;
        lastWork = clock;
        std::vector<std::uint32_t> members{ kLeaderId };
        for (std::size_t i = 0; i < trustCount; ++i)
        {
            const TrustLoadout loadout = MakeLoadout(classId, 20U);
            const auto         spawned = runtime.SpawnTrust(kLeaderId, kTemplateId, clock, &loadout);
            REQUIRE(spawned.has_value());
            trustIds.push_back(*spawned);
            members.push_back(*spawned);
        }
        REQUIRE(runtime.Social().ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, members }).Succeeded());
        runtime.TickTrusts(clock);

        // The seeded leader row carries no pools; a living leader at full health.
        MapSession& leader                 = Leader();
        leader.character->parameters.hpMax = 1000U;
        leader.character->parameters.hp    = 1000U;
        for (const std::uint32_t trustId : trustIds)
        {
            MapSession& trust              = Trust(trustId);
            trust.character->parameters.hp = trust.character->parameters.hpMax;
            trust.character->parameters.mp = trust.character->parameters.mpMax;
            trust.character->parameters.tp = 3000U;
        }
        static_cast<void>(runtime.ProcessDrainPendingSends(kLeaderId));
        static_cast<void>(runtime.ProcessDrainPendingSends(kPeerId));
        baselineWrites = WriteCount(dbInterface.db);
    }

    [[nodiscard]] MapSession& Trust(const std::uint32_t trustId)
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
        return mob;
    }

    // One combat tick, with the once-per-second work when due. The hook runs before the tick so a
    // test can move the leader.
    template <typename Hook>
    void Step(Hook&& beforeTick)
    {
        clock += kTickMillis;
        if (followWallClock)
        {
            // Combat callees stamp the wall clock: catch up with it, but never leap further than a few ticks.
            clock = std::max(clock, std::min(WallClockMillis(), clock + kMaxCatchUpMillis));
        }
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

    [[nodiscard]] double LeaderDistance(const std::uint32_t trustId)
    {
        const CharacterPosition trust  = Trust(trustId).character->position;
        const CharacterPosition leader = Leader().character->position;
        return std::hypot(trust.x - leader.x, trust.z - leader.z);
    }
};

double AngleAround(const CharacterPosition& around, const CharacterPosition& point)
{
    return std::atan2(point.x - around.x, point.z - around.z);
}

} // namespace

TEST_CASE("Two trusts take different melee slots around the same mob", "[map][trust][trust-formation-runtime]")
{
    FormationWorld world(ClassId::Gla, 2U);
    world.followWallClock = true; // engaging stamps the wall clock
    MobState& mob         = world.AddHostileMob(world.Leader().character->position.x, world.Leader().character->position.z + 6.0);

    world.Advance(14000U);

    REQUIRE(world.trustIds.size() == 2U);
    const MapSession& first  = world.Trust(world.trustIds[0]);
    const MapSession& second = world.Trust(world.trustIds[1]);
    CHECK(first.attackTarget == kMobId);
    CHECK(second.attackTarget == kMobId);
    const double firstGap  = std::hypot(first.character->position.x - mob.position.x, first.character->position.z - mob.position.z);
    const double secondGap = std::hypot(second.character->position.x - mob.position.x, second.character->position.z - mob.position.z);
    CHECK(firstGap < 5.0);
    CHECK(secondGap < 5.0);
    // Standing on one spot would put both at the same angle.
    const double apart = std::abs(std::remainder(
        AngleAround(mob.position, first.character->position) - AngleAround(mob.position, second.character->position),
        2.0 * std::numbers::pi));
    CHECK(apart > 0.8);
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("Trusts settle on idle arcs facing about the leader's way", "[map][trust][trust-formation-runtime]")
{
    FormationWorld world(ClassId::Gla, 2U);
    world.Leader().character->position.rotation = 1.0;
    world.Advance(10000U);

    for (const std::uint32_t trustId : world.trustIds)
    {
        INFO("trust " << trustId);
        const MapSession& trust = world.Trust(trustId);
        CHECK(world.LeaderDistance(trustId) > 1.5);
        CHECK(world.LeaderDistance(trustId) < 5.5);
        CHECK(trust.moveState == 0U);
        CHECK(std::abs(std::remainder(trust.character->position.rotation - 1.0, 2.0 * std::numbers::pi)) < 0.7);
    }
    // The two trusts do not stand on top of each other.
    const CharacterPosition a = world.Trust(world.trustIds[0]).character->position;
    const CharacterPosition b = world.Trust(world.trustIds[1]).character->position;
    CHECK(std::hypot(a.x - b.x, a.z - b.z) >= 1.0);
    CHECK(WriteCount(world.dbInterface.db) == world.baselineWrites);
}

TEST_CASE("Trusts file in a column along a narrow corridor", "[map][trust][trust-formation-runtime]")
{
    // The ground is as wide as a doorway around the leader's start, so the formation is single file.
    const double   startX = MakeCharacter().position.x;
    FormationWorld world(ClassId::Gla, 2U, std::make_unique<CorridorNavmeshLoader>(startX, 0.8));

    world.Leader().character->position.rotation = 0.0;
    double           z                          = world.Leader().character->position.z;
    constexpr double kStepYalms                 = 1.5; // 4.5 yalms per second: a run
    for (int tick = 0; tick < 36; ++tick)
    {
        world.Step([&]
                   {
                       z += kStepYalms;
                       world.MoveLeaderTo(startX, z, 2U);
                   });
    }

    const CharacterPosition leader = world.Leader().character->position;
    for (const std::uint32_t trustId : world.trustIds)
    {
        INFO("trust " << trustId);
        const CharacterPosition trust = world.Trust(trustId).character->position;
        CHECK(std::abs(trust.x - startX) < 0.6);
        CHECK(trust.z < leader.z - 1.0);
        CHECK(trust.z > leader.z - 12.0);
    }
    // One behind the other, not side by side.
    const CharacterPosition a = world.Trust(world.trustIds[0]).character->position;
    const CharacterPosition b = world.Trust(world.trustIds[1]).character->position;
    CHECK(std::abs(a.z - b.z) > 0.8);
}

TEST_CASE("A leader keeps ticking after its last trust leaves", "[map][trust][trust-formation-runtime]")
{
    FormationWorld world(ClassId::Gla, 1U);
    world.Advance(2000U);
    REQUIRE(world.runtime.DespawnTrust(world.trustIds[0], world.clock));
    // Nothing is left to steer: ticking must neither crash nor bring the trust back.
    world.Advance(3000U);
    CHECK(world.runtime.TrustsOf(kLeaderId).empty());
}
