#include <catch2/catch_test_macros.hpp>

#include "actor/character_persistence.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_movement.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace
{

constexpr std::uint32_t kLeaderId      = 0x100;
constexpr std::uint32_t kPeerId        = 0x200;
constexpr std::uint32_t kTemplateId    = 0x300;
constexpr std::uint32_t kFirstTrustId  = bahamut::map::kTrustActorIdFirst + kLeaderId * bahamut::map::kTrustSlotsPerLeader;
constexpr std::uint64_t kStartMillis   = 100000;
constexpr std::uint64_t kAppearDelay   = 5000;
constexpr std::uint64_t kAppearStagger = 1000;
constexpr const char*   kTemplateName  = "Template Trust";
constexpr std::uint32_t kPartyGroupId  = 0x1000;
constexpr std::uint32_t kUnreadyId     = 0x400;

// A leader and one bystander in the same zone, both through ZoneInComplete, plus an
// unlogged template row. The visibility clock is driven by the test.
struct TrustWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    bahamut::map::ZoneRegistry                                zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime{ zones };
    std::uint64_t                                             clock = kStartMillis;

    TrustWorld()
    {
        bahamut::map::CharacterCore row = dbInterface.db.character();
        row.id                          = kTemplateId;
        row.name                        = kTemplateName;
        dbInterface.db.AddCharacter(std::move(row));

        runtime.SetSeamlessPeerRetentionClock([this]()
                                              {
                                                  return clock;
                                              });
        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));
    }

    std::uint32_t Spawn()
    {
        const std::optional<std::uint32_t> trustId = runtime.SpawnTrust(kLeaderId, kTemplateId, clock);
        REQUIRE(trustId.has_value());
        return *trustId;
    }

    void TickAt(std::uint64_t elapsedMillis)
    {
        clock = kStartMillis + elapsedMillis;
        runtime.TickTrusts(clock);
    }

    [[nodiscard]] bool Knows(std::uint32_t viewerId, std::uint32_t actorId) const
    {
        const bahamut::map::MapSession* viewer = runtime.Sessions().GetSession(viewerId);
        return viewer != nullptr &&
               std::find(viewer->knownPlayerActorIds.begin(), viewer->knownPlayerActorIds.end(), actorId) !=
                   viewer->knownPlayerActorIds.end();
    }
};

template <typename Message>
std::size_t CountBackend(const bahamut::map::MapRuntimeResult& result)
{
    return static_cast<std::size_t>(std::count_if(
        result.backendSends.begin(),
        result.backendSends.end(),
        [](const bahamut::ipc::AnyMessage& message)
        {
            return std::holds_alternative<Message>(message);
        }));
}

template <typename Message>
std::optional<std::size_t> FindBackend(const bahamut::map::MapRuntimeResult& result, std::size_t start = 0)
{
    for (std::size_t index = start; index < result.backendSends.size(); ++index)
    {
        if (std::holds_alternative<Message>(result.backendSends[index]))
        {
            return index;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("Trust ids are the lowest free slot of the leader block and the template is read only", "[map][map-trust]")
{
    TrustWorld world;

    const std::uint32_t first  = world.Spawn();
    const std::uint32_t second = world.Spawn();
    REQUIRE(first == kFirstTrustId);
    REQUIRE(second == kFirstTrustId + 1);

    const bahamut::map::MapSession* trust = world.runtime.Sessions().GetSession(first);
    REQUIRE(trust != nullptr);
    REQUIRE(trust->isClientless);
    REQUIRE(trust->clientlessLeaderSessionId == kLeaderId);
    REQUIRE(trust->character->id == first);
    REQUIRE(trust->character->name == kTemplateName);
    REQUIRE(world.runtime.Players().Contains(first));
    REQUIRE(world.runtime.Sessions().GetSession(kTemplateId) == nullptr);

    REQUIRE(world.runtime.DespawnTrust(first, kStartMillis));
    REQUIRE(world.Spawn() == first);
    REQUIRE(world.runtime.TrustsOf(kLeaderId) == std::vector<std::uint32_t>{ second, first });

    const auto deleteCalls = world.dbInterface.db.callsMatching(bahamut::map::kDeleteExpiredCharacterVarsSql);
    REQUIRE(std::none_of(deleteCalls.begin(), deleteCalls.end(), [](const auto& call)
                         {
                             return ParamAs<std::uint32_t>(call.params.at(0)) == kTemplateId;
                         }));

    const bahamut::map::MapRuntimeResult drained = world.runtime.ProcessDrainPendingSends(kLeaderId);
    REQUIRE(CountBackend<bahamut::ipc::TrustAdd>(drained) == 3);
    const auto added = FindBackend<bahamut::ipc::TrustAdd>(drained);
    REQUIRE(added.has_value());
    const auto& message = std::get<bahamut::ipc::TrustAdd>(drained.backendSends[*added]);
    REQUIRE(message.leaderSessionId == kLeaderId);
    REQUIRE(message.trustActorId == first);
    REQUIRE(message.displayName == kTemplateName);
}

TEST_CASE("Trust spawn is refused for an unknown leader and past the trust cap", "[map][map-trust]")
{
    TrustWorld world;

    REQUIRE_FALSE(world.runtime.SpawnTrust(kUnreadyId, kTemplateId, kStartMillis).has_value());

    for (int count = 0; count < 7; ++count)
    {
        world.Spawn();
    }
    REQUIRE_FALSE(world.runtime.SpawnTrust(kLeaderId, kTemplateId, kStartMillis).has_value());
    REQUIRE(world.runtime.TrustsOf(kLeaderId).size() == 7);
}

TEST_CASE("Trusts appear a delay after the viewer's zone-in, one second apart", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t first  = world.Spawn();
    const std::uint32_t second = world.Spawn();
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    world.TickAt(kAppearDelay - 1);
    REQUIRE_FALSE(world.Knows(kLeaderId, first));
    REQUIRE_FALSE(world.Knows(kPeerId, first));

    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kLeaderId, first));
    REQUIRE(world.Knows(kPeerId, first));
    REQUIRE_FALSE(world.Knows(kLeaderId, second));
    REQUIRE(ContainsOpcodeFromSource(
        world.runtime.ProcessDrainPendingSends(kLeaderId).clientSends,
        bahamut::protocol::MapServerOpcode::AddActor,
        first));

    world.TickAt(kAppearDelay + kAppearStagger - 1);
    REQUIRE_FALSE(world.Knows(kLeaderId, second));
    world.TickAt(kAppearDelay + kAppearStagger);
    REQUIRE(world.Knows(kLeaderId, second));
    REQUIRE(world.Knows(kPeerId, second));

    // A trust has no client to drain, so nothing queues for it.
    REQUIRE_FALSE(world.runtime.HasPendingSessionSends(first));
    REQUIRE_FALSE(world.runtime.HasPendingSessionSends(second));
}

TEST_CASE("Trust despawn removes the actor and erases its state", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();
    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kLeaderId, trustId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    REQUIRE(world.runtime.DespawnTrust(trustId, kStartMillis));
    REQUIRE_FALSE(world.runtime.DespawnTrust(trustId, kStartMillis));

    REQUIRE(world.runtime.Sessions().GetSession(trustId) == nullptr);
    REQUIRE_FALSE(world.runtime.Players().Contains(trustId));
    REQUIRE_FALSE(world.runtime.HasPendingSessionSends(trustId));
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());
    REQUIRE_FALSE(world.Knows(kLeaderId, trustId));
    REQUIRE_FALSE(world.Knows(kPeerId, trustId));

    const bahamut::map::MapRuntimeResult leader = world.runtime.ProcessDrainPendingSends(kLeaderId);
    REQUIRE(ContainsOpcodeFromSource(leader.clientSends, bahamut::protocol::MapServerOpcode::RemoveActor, trustId));
    REQUIRE(ContainsOpcodeFromSource(
        world.runtime.ProcessDrainPendingSends(kPeerId).clientSends,
        bahamut::protocol::MapServerOpcode::RemoveActor,
        trustId));
    REQUIRE(CountBackend<bahamut::ipc::TrustRemove>(leader) == 1);
}

TEST_CASE("A leader's session end despawns its trusts before the end confirm", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t first  = world.Spawn();
    const std::uint32_t second = world.Spawn();
    world.TickAt(kAppearDelay + kAppearStagger);
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    const bahamut::map::MapRuntimeResult ended =
        world.runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ kLeaderId, MakeDestination(0) });
    REQUIRE(ended.Succeeded());

    REQUIRE(world.runtime.Sessions().GetSession(first) == nullptr);
    REQUIRE(world.runtime.Sessions().GetSession(second) == nullptr);
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());

    REQUIRE(CountBackend<bahamut::ipc::TrustRemove>(ended) == 2);
    const auto confirm = FindBackend<bahamut::ipc::SessionEndConfirm>(ended);
    const auto removal = FindBackend<bahamut::ipc::TrustRemove>(ended);
    REQUIRE(confirm.has_value());
    REQUIRE(removal.has_value());
    REQUIRE(*removal < *confirm);
    REQUIRE(FindBackend<bahamut::ipc::TrustRemove>(ended, *confirm).has_value() == false);

    const auto peer = world.runtime.ProcessDrainPendingSends(kPeerId).clientSends;
    REQUIRE(ContainsOpcodeFromSource(peer, bahamut::protocol::MapServerOpcode::RemoveActor, first));
    REQUIRE(ContainsOpcodeFromSource(peer, bahamut::protocol::MapServerOpcode::RemoveActor, second));
}

TEST_CASE("A party sync that no longer holds a trust despawns it without a removal", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();

    const auto sync = [&world](std::vector<std::uint32_t> members)
    {
        return world.runtime.Social().ProcessPartySync(
            bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, std::move(members) });
    };

    REQUIRE(sync({ kLeaderId, trustId }).Succeeded());
    const bahamut::map::MapSession* trust = world.runtime.Sessions().GetSession(trustId);
    REQUIRE(trust != nullptr);
    REQUIRE(trust->currentParty.has_value());
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));

    REQUIRE(sync({ kLeaderId }).Succeeded());
    REQUIRE(world.runtime.Sessions().GetSession(trustId) == nullptr);
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());
    REQUIRE(CountBackend<bahamut::ipc::TrustRemove>(world.runtime.ProcessDrainPendingSends(kLeaderId)) == 0);
}

TEST_CASE("MoveTrust broadcasts the move to viewers without staging persistence", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();
    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kPeerId, trustId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    bahamut::map::CharacterPosition target = world.runtime.Sessions().GetSession(trustId)->character->position;
    target.x += 3.0;
    REQUIRE(world.runtime.MoveTrust(trustId, target, 1.5F, 2));

    const bahamut::map::MapSession* trust = world.runtime.Sessions().GetSession(trustId);
    REQUIRE(trust->character->position.x == target.x);
    REQUIRE(trust->moveState == 2);
    REQUIRE(world.runtime.Players().GetPlayer(trustId)->position.x == target.x);
    REQUIRE(ContainsOpcodeFromSource(
        world.runtime.ProcessDrainPendingSends(kPeerId).clientSends,
        bahamut::protocol::MapServerOpcode::MoveActorToPosition,
        trustId));

    static_cast<void>(world.runtime.Movement().FlushDirtyPositions());
    const std::vector<SavedPositionCall> saved = SavedPositionCalls(world.dbInterface.db);
    REQUIRE(std::none_of(saved.begin(), saved.end(), [trustId](const SavedPositionCall& call)
                         {
                             return call.characterId == trustId;
                         }));
}

TEST_CASE("Trust ids are unique per leader and refused past the id range", "[map][map-trust]")
{
    TrustWorld world;

    const std::uint32_t                leaderTrust = world.Spawn();
    const std::optional<std::uint32_t> peerTrust   = world.runtime.SpawnTrust(kPeerId, kTemplateId, kStartMillis);
    REQUIRE(peerTrust.has_value());
    REQUIRE(leaderTrust == kFirstTrustId);
    REQUIRE(*peerTrust == bahamut::map::kTrustActorIdFirst + kPeerId * bahamut::map::kTrustSlotsPerLeader);

    constexpr std::uint32_t kLastFittingLeader = bahamut::map::kTrustLeaderSessionIdMax;
    REQUIRE(kLastFittingLeader == 1428570U);
    REQUIRE(bahamut::map::kTrustActorIdFirst + kLastFittingLeader * bahamut::map::kTrustSlotsPerLeader +
                (bahamut::map::kTrustSlotsPerLeader - 1U) <=
            bahamut::map::kTrustActorIdLast);

    REQUIRE(world.runtime.Sessions().AllocateClientlessSessionId(kLastFittingLeader).value_or(0U) ==
            bahamut::map::kTrustActorIdFirst + kLastFittingLeader * bahamut::map::kTrustSlotsPerLeader);
    REQUIRE_FALSE(world.runtime.Sessions().AllocateClientlessSessionId(kLastFittingLeader + 1U).has_value());
}

TEST_CASE("A disband that gives the owner a new solo party despawns the trust without a removal", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();

    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, trustId } })
                .Succeeded());
    REQUIRE(world.runtime.Sessions().GetSession(trustId)->currentParty.has_value());
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));

    // An unrelated party's sync leaves the trust alone.
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kPeerId, kPartyGroupId + 1, kPeerId, { kPeerId } })
                .Succeeded());
    REQUIRE(world.runtime.Sessions().GetSession(trustId) != nullptr);

    // World never syncs the old group: the trust keeps its stale snapshot, the owner gets a solo party.
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId + 2, kLeaderId, { kLeaderId } })
                .Succeeded());
    REQUIRE(world.runtime.Sessions().GetSession(trustId) == nullptr);
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());
    REQUIRE(CountBackend<bahamut::ipc::TrustRemove>(world.runtime.ProcessDrainPendingSends(kLeaderId)) == 0);
}

TEST_CASE("A departing trust passes its claim to the leader or releases it", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t first         = world.Spawn();
    const std::uint32_t second        = world.Spawn();
    const std::uint32_t zoneId        = world.runtime.Sessions().GetSession(kLeaderId)->zoneId;
    const std::uint32_t leaderActorId = world.runtime.Sessions().GetSession(kLeaderId)->character->id;

    constexpr std::uint32_t kHeldMobId     = 0x7001;
    constexpr std::uint32_t kReleasedMobId = 0x7002;
    bahamut::map::MobState& held           = world.runtime.Mobs().GetOrCreate(kHeldMobId);
    held.zoneId                            = zoneId;
    held.claim                             = bahamut::map::MobClaim{ first, 0U, { leaderActorId, first }, {} };
    bahamut::map::MobState& released       = world.runtime.Mobs().GetOrCreate(kReleasedMobId);
    released.zoneId                        = zoneId;
    released.claim                         = bahamut::map::MobClaim{ first, 0U, { first }, {} };

    REQUIRE(world.runtime.DespawnTrust(first, kStartMillis));

    const bahamut::map::MobState* heldAfter = world.runtime.Mobs().Get(kHeldMobId);
    REQUIRE((heldAfter != nullptr && heldAfter->claim.has_value()));
    REQUIRE(heldAfter->claim->holderActorId == leaderActorId);
    REQUIRE(heldAfter->claim->memberActorIds == std::vector<std::uint32_t>{ leaderActorId });
    REQUIRE_FALSE(world.runtime.Mobs().Get(kReleasedMobId)->claim.has_value());

    // A claim the other trust does not hold stays.
    world.runtime.Mobs().GetOrCreate(kHeldMobId).claim->holderActorId = leaderActorId;
    REQUIRE(world.runtime.DespawnTrust(second, kStartMillis));
    REQUIRE(world.runtime.Mobs().Get(kHeldMobId)->claim.has_value());
}

TEST_CASE("Every human party member that knows a trust gets the roster once", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, kPeerId, trustId } })
                .Succeeded());
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kLeaderId, trustId));
    REQUIRE(world.Knows(kPeerId, trustId));
    const auto announced = [&world](const std::uint32_t viewerId)
    {
        return ContainsOpcode(world.runtime.ProcessDrainPendingSends(viewerId), bahamut::protocol::MapServerOpcode::PartyMapMarkerUpdate);
    };
    REQUIRE(announced(kLeaderId));
    REQUIRE(announced(kPeerId));

    // Marked viewers are not announced again.
    world.TickAt(kAppearDelay + 1000);
    REQUIRE_FALSE(announced(kLeaderId));
    REQUIRE_FALSE(announced(kPeerId));
    REQUIRE(world.runtime.Sessions().GetSession(trustId)->clientlessRosterAnnouncedTo.size() == 2);
}

TEST_CASE("A trust summoned long after zone-in still appears one second after the trust before it", "[map][map-trust]")
{
    TrustWorld world;
    world.clock                = kStartMillis + 60000;
    const std::uint32_t first  = world.Spawn();
    const std::uint32_t second = world.Spawn();

    REQUIRE(world.Knows(kLeaderId, first));
    REQUIRE_FALSE(world.Knows(kLeaderId, second));
    world.TickAt(60000 + kAppearStagger - 1);
    REQUIRE_FALSE(world.Knows(kLeaderId, second));
    REQUIRE_FALSE(world.Knows(kPeerId, second));
    world.TickAt(60000 + kAppearStagger);
    REQUIRE(world.Knows(kLeaderId, second));
    REQUIRE(world.Knows(kPeerId, second));
}

TEST_CASE("A trust's mirrored packets reach only viewers that know the trust", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();
    world.TickAt(kAppearDelay);
    REQUIRE(world.Knows(kLeaderId, trustId));
    REQUIRE(world.Knows(kPeerId, trustId));

    auto* peer = world.runtime.Sessions().GetSession(kPeerId);
    std::erase(peer->knownPlayerActorIds, trustId);
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kPeerId));

    std::optional<bahamut::protocol::SubPacket> state = bahamut::protocol::map::BuildSetActorStatePacket(trustId, 2U, 0U);
    REQUIRE(state.has_value());
    const std::vector<bahamut::protocol::SubPacket> sends{ *state };
    world.runtime.MirrorPeerVisibleSends(trustId, sends);

    REQUIRE(ContainsOpcodeFromSource(
        world.runtime.ProcessDrainPendingSends(kLeaderId).clientSends,
        bahamut::protocol::MapServerOpcode::SetActorState,
        trustId));
    REQUIRE_FALSE(ContainsOpcodeFromSource(
        world.runtime.ProcessDrainPendingSends(kPeerId).clientSends,
        bahamut::protocol::MapServerOpcode::SetActorState,
        trustId));
}

TEST_CASE("A removed trust's pending death credit passes to its leader", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();

    constexpr std::uint32_t kMobId                                     = 0x7101;
    constexpr std::uint32_t kOtherMobId                                = 0x7102;
    bahamut::map::MobState& mob                                        = world.runtime.Mobs().GetOrCreate(kMobId);
    mob.pendingDeathKillerId                                           = trustId;
    mob.lastNormalAttacker                                             = bahamut::map::ActorHandle{ bahamut::map::TargetKind::Player, trustId, 1U };
    mob.lastNormalAttackerWorldGeneration                              = 1U;
    world.runtime.Mobs().GetOrCreate(kOtherMobId).pendingDeathKillerId = kPeerId;

    REQUIRE(world.runtime.DespawnTrust(trustId, kStartMillis));

    const bahamut::map::MobState* after = world.runtime.Mobs().Get(kMobId);
    REQUIRE(after != nullptr);
    REQUIRE(after->pendingDeathKillerId == kLeaderId);
    REQUIRE_FALSE(after->lastNormalAttacker.has_value());
    REQUIRE(world.runtime.Mobs().Get(kOtherMobId)->pendingDeathKillerId == kPeerId);
}

TEST_CASE("A World disband despawns a trust whose owner party is a local content boundary", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();

    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, trustId } })
                .Succeeded());
    bahamut::map::MapSession* leader = world.runtime.Sessions().GetSession(kLeaderId);
    REQUIRE((leader != nullptr && leader->currentParty.has_value()));
    leader->currentParty->isLocalContentBoundary = true;
    leader->currentParty->memberActorIds         = { kLeaderId, trustId };
    static_cast<void>(world.runtime.ProcessDrainPendingSends(kLeaderId));

    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId } })
                .Succeeded());
    REQUIRE(world.runtime.Sessions().GetSession(trustId) == nullptr);
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());
    REQUIRE(CountBackend<bahamut::ipc::TrustRemove>(world.runtime.ProcessDrainPendingSends(kLeaderId)) == 0);
}

TEST_CASE("A removed trust's id is not reused until World's removal is observed", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t first = world.Spawn();
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, first } })
                .Succeeded());

    REQUIRE(world.runtime.DespawnTrust(first, kStartMillis));
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId) == std::vector<std::uint32_t>{ first });
    const std::uint32_t second = world.Spawn();
    REQUIRE(second != first);

    // A delayed sync that still lists the old trust keeps the id retired.
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, first } })
                .Succeeded());
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId) == std::vector<std::uint32_t>{ first });

    // The removal sync frees it.
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId } })
                .Succeeded());
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId).empty());
    REQUIRE(world.Spawn() == first);
}

TEST_CASE("A retired trust id is freed after the timeout and a trust that never reached a party is not retired", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t unconfirmed = world.Spawn();
    REQUIRE(world.runtime.DespawnTrust(unconfirmed, kStartMillis));
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId).empty());

    const std::uint32_t confirmed = world.Spawn();
    REQUIRE(world.runtime.Social()
                .ProcessPartySync(bahamut::ipc::PartySync{ kLeaderId, kPartyGroupId, kLeaderId, { kLeaderId, confirmed } })
                .Succeeded());
    REQUIRE(world.runtime.DespawnTrust(confirmed, kStartMillis));
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId).size() == 1);

    world.TickAt(30000 - 1);
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId).size() == 1);
    world.TickAt(30000);
    REQUIRE(world.runtime.RetiredTrustIdsOf(kLeaderId).empty());
}
