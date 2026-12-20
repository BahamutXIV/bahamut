#include <catch2/catch_test_macros.hpp>

#include "actor/character_persistence.h"
#include "harness/character_interface_database.h"
#include "harness/require.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "map/map_runtime_social.h"
#include "map_runtime_tests_common.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

namespace
{

constexpr std::uint32_t kLeaderId    = 0x100;
constexpr std::uint32_t kPeerId      = 0x200;
constexpr std::uint32_t kTemplateId  = 0x300;
constexpr std::uint64_t kStartMillis = 100000;

// A ready leader and bystander plus an unlogged template row, with a fake Lua runtime
// so an event start can emit a backend send.
struct TrustWorld
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    bahamut::map::ZoneRegistry                                zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    bahamut::map::SeededMapRuntime                            runtime{ zones, lua };

    TrustWorld()
    {
        bahamut::map::CharacterCore row = dbInterface.db.character();
        row.id                          = kTemplateId;
        row.name                        = "Template Trust";
        dbInterface.db.AddCharacter(std::move(row));

        PrimeLoggedInRuntime(runtime);
        PrimeSecondSession(dbInterface.db, runtime, kPeerId);
        REQUIRE(EstablishPeerVisibilityPair(runtime, kLeaderId, kPeerId));
    }

    std::uint32_t Spawn()
    {
        const std::optional<std::uint32_t> trustId = runtime.SpawnTrust(kLeaderId, kTemplateId, kStartMillis);
        REQUIRE(trustId.has_value());
        return *trustId;
    }
};

template <typename Message>
std::vector<std::size_t> IndicesOf(const std::vector<bahamut::ipc::IpcEnvelope>& published)
{
    std::vector<std::size_t> indices;
    for (std::size_t index = 0; index < published.size(); ++index)
    {
        if (std::holds_alternative<Message>(published[index].message))
        {
            indices.push_back(index);
        }
    }
    return indices;
}

} // namespace

TEST_CASE("A leader's session end publishes its trust removals before the confirm after the session is erased", "[map][map-trust][ipc]")
{
    TrustWorld                                 world;
    bahamut::tests::harness::ScopedMapEndpoint endpoint(world.runtime);
    const auto                                 scope = endpoint.Attach(kLeaderId);

    const std::uint32_t first  = world.Spawn();
    const std::uint32_t second = world.Spawn();
    // A removal still queued for the leader goes out first, once.
    REQUIRE(world.runtime.DespawnTrust(first, kStartMillis));

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kLeaderId;
    end.worldRegistrationGeneration = scope.worldRegistrationGeneration;
    end.admissionStatus             = world.runtime.Sessions().GetSession(kLeaderId)->admissionStatus;
    endpoint.Pump(scope, end);

    REQUIRE(world.runtime.Sessions().GetSession(kLeaderId) == nullptr);
    REQUIRE(world.runtime.TrustsOf(kLeaderId).empty());
    REQUIRE(world.runtime.Sessions().GetSession(second) == nullptr);

    const auto published = endpoint.TakePublished();
    const auto removals  = IndicesOf<bahamut::ipc::TrustRemove>(published);
    const auto confirms  = IndicesOf<bahamut::ipc::SessionEndConfirm>(published);
    REQUIRE(removals.size() == 2);
    REQUIRE(confirms.size() == 1);
    CHECK(std::get<bahamut::ipc::TrustRemove>(published[removals[0]].message).trustActorId == first);
    CHECK(std::get<bahamut::ipc::TrustRemove>(published[removals[1]].message).trustActorId == second);
    CHECK(removals.back() < confirms.front());
    for (const std::size_t index : removals)
    {
        CHECK(published[index].scope == scope);
    }
}

TEST_CASE("A queued trust add precedes a later backend send of the same packet", "[map][map-trust][ipc]")
{
    TrustWorld                                 world;
    bahamut::tests::harness::ScopedMapEndpoint endpoint(world.runtime);
    const auto                                 scope = endpoint.Attach(kLeaderId);

    static_cast<void>(world.Spawn());
    REQUIRE_FALSE(world.runtime.TrustsOf(kLeaderId).empty());

    bahamut::map::MapLuaRuntimeAction cancel;
    cancel.kind                   = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestLinkshellCancelInvite;
    world.lua.eventRuntimeActions = { cancel };
    // A self-owned event runs the fake Lua hook, which applies the action under the leader's scope.
    const auto start = BuildEventStartPacket(kLeaderId, kLeaderId, kLeaderId, 0, 0, 2, "partyEvent", { 0x0F });
    REQUIRE(start.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*start);
    REQUIRE(bytes.has_value());
    endpoint.Pump(scope, bahamut::ipc::ClientPacketRelay{ kLeaderId, *bytes });

    const auto published = endpoint.TakePublished();
    const auto adds      = IndicesOf<bahamut::ipc::TrustAdd>(published);
    const auto cancels   = IndicesOf<bahamut::ipc::LinkshellInviteCancel>(published);
    REQUIRE(adds.size() == 1);
    REQUIRE(cancels.size() == 1);
    CHECK(adds.front() < cancels.front());
}

TEST_CASE("A queued trust removal still publishes when the next client packet fails", "[map][map-trust][ipc]")
{
    TrustWorld                                 world;
    bahamut::tests::harness::ScopedMapEndpoint endpoint(world.runtime);
    const auto                                 scope = endpoint.Attach(kLeaderId);

    const std::uint32_t trustId = world.Spawn();
    REQUIRE(world.runtime.DespawnTrust(trustId, kStartMillis));
    static_cast<void>(endpoint.TakePublished());

    // A suspended session refuses every packet with a runtime error.
    world.runtime.Sessions().GetSession(kLeaderId)->guildleveSessionSuspended = true;
    const auto start                                                          = BuildEventStartPacket(kLeaderId, kLeaderId, kEventOwnerActorId, 0x410, 0x510, 2, "talkDefault", { 0x0F });
    REQUIRE(start.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*start);
    REQUIRE(bytes.has_value());
    endpoint.Pump(scope, bahamut::ipc::ClientPacketRelay{ kLeaderId, *bytes });

    const auto published = endpoint.TakePublished();
    const auto removals  = IndicesOf<bahamut::ipc::TrustRemove>(published);
    REQUIRE(removals.size() == 1);
    CHECK(std::get<bahamut::ipc::TrustRemove>(published[removals.front()].message).trustActorId == trustId);
}

TEST_CASE("Peer loss tears a trust down without any persistence write for it", "[map][map-trust]")
{
    TrustWorld          world;
    const std::uint32_t trustId = world.Spawn();
    const auto          before  = world.dbInterface.db.calls().size();
    REQUIRE(world.runtime.Sessions().GetSession(trustId) != nullptr);

    world.runtime.EndAllSessionsForPeerLoss();

    CHECK(world.runtime.Sessions().GetSession(trustId) == nullptr);
    CHECK(world.runtime.TrustsOf(kLeaderId).empty());
    CHECK_FALSE(world.runtime.Players().Contains(trustId));
    CHECK_FALSE(world.runtime.HasOwedSessionEnds());
    CHECK(world.runtime.Sessions().Count() == 0);

    const auto& calls = world.dbInterface.db.calls();
    for (std::size_t index = before; index < calls.size(); ++index)
    {
        const auto& call = calls[index];
        if (call.query != bahamut::map::kSavePlayerPositionSql || call.params.empty())
        {
            continue;
        }
        CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint32_t>(call, call.params.size() - 1) != trustId);
    }
}
