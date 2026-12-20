#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "client_session.h"
#include "deferred_backend_response.h"
#include "harness/packet_opcode.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/session_id_frame.h"
#include "harness/sub_packet_read.h"
#include "ipc.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "route/route_table.h"
#include "world_peer.h"
#include "zone/zone_record.h"

namespace
{

constexpr std::uint32_t kTrustA = 90000001;
constexpr std::uint32_t kTrustB = 90000002;

bahamut::world::RouteTable MakeRoutes()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };
    auto result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

void StartSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routes,
    std::uint32_t                               sessionId,
    std::uint32_t                               zoneId)
{
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routes);
    const auto frame = bahamut::tests::harness::BuildSessionIdFrame(sessionId);
    REQUIRE(frame.has_value());
    const auto plan = registry.ApplySessionId(*frame, bahamut::protocol::ConnectionType::Zone, zoneId, routes);
    REQUIRE(plan.Succeeded());
}

void JoinParty(bahamut::world::WorldClientSessionRegistry& registry, std::uint32_t inviter, std::uint32_t invitee)
{
    REQUIRE(registry.ApplyBackendPartyInvite({ inviter, bahamut::ipc::kPartyInviteByActorIdCommand, "", invitee }).Succeeded());
    const bahamut::ipc::GroupInviteResult accept{ invitee, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 };
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, accept).Succeeded());
}

bahamut::world::WorldBackendSessionPlan AddTrust(
    bahamut::world::WorldClientSessionRegistry& registry, std::uint32_t leader, std::uint32_t trust, std::string name = "Trust")
{
    return registry.ApplyBackendTrustAdd({ leader, trust, std::move(name) });
}

std::vector<std::uint32_t> Members(bahamut::world::WorldClientSessionRegistry& registry, std::uint32_t actorId)
{
    const auto party = registry.GetPartySnapshot(actorId);
    REQUIRE(party.has_value());
    return party->memberActorIds;
}

bool Contains(const std::vector<std::uint32_t>& ids, std::uint32_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

std::vector<const bahamut::ipc::PartySync*> PartySyncs(const bahamut::world::WorldBackendSessionPlan& plan)
{
    std::vector<const bahamut::ipc::PartySync*> syncs;
    for (const auto& send : plan.backendSends)
    {
        if (const auto* sync = std::get_if<bahamut::ipc::PartySync>(&send.message))
        {
            syncs.push_back(sync);
        }
    }
    return syncs;
}

const bahamut::world::WorldClientPacketSend* FindSend(
    const bahamut::world::WorldBackendSessionPlan& plan, std::uint32_t target, bahamut::protocol::MapServerOpcode opcode)
{
    for (const auto& send : plan.clientPacketSends)
    {
        if (send.targetSessionId == target && HasOpcode(send.packet, opcode))
        {
            return &send;
        }
    }
    return nullptr;
}

// Roster rows start at payload 0x10 with a 0x30 stride: id, online byte at +0x0D, name at +0x0E.
std::string RosterName(const bahamut::protocol::SubPacket& packet, std::size_t row)
{
    std::string text;
    for (std::size_t offset = 0x10 + row * 0x30 + 0x0E; offset < packet.payload.size() && packet.payload[offset] != 0; ++offset)
    {
        text.push_back(static_cast<char>(packet.payload[offset]));
    }
    return text;
}

} // namespace

TEST_CASE("trust joins as an online named member and syncs to the owner's endpoint", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    StartSession(registry, routes, 4300, 184);
    JoinParty(registry, 4200, 4300);

    const auto plan = AddTrust(registry, 4200, kTrustA, "Alpha");
    REQUIRE(plan.Succeeded());
    CHECK(Members(registry, 4200) == std::vector<std::uint32_t>{ 4200, 4300, kTrustA });
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4200);
    CHECK(registry.GetSessionName(kTrustA) == "Alpha");
    CHECK(registry.GetZoneSession(kTrustA) == nullptr);
    CHECK_FALSE(registry.FindOnlineSessionByName("Alpha").has_value());

    for (const std::uint32_t target : { 4200U, 4300U })
    {
        const auto* roster = FindSend(plan, target, bahamut::protocol::MapServerOpcode::GroupMembersX08);
        REQUIRE(roster != nullptr);
        CHECK(ReadUInt32At(roster->packet, 0x70) == kTrustA);
        CHECK(roster->packet.payload[0x7D] == 1);
        CHECK(RosterName(roster->packet, 2) == "Alpha");
    }

    const auto syncs = PartySyncs(plan);
    REQUIRE(syncs.size() == 2);
    for (const auto* sync : syncs)
    {
        CHECK(sync->sessionId != kTrustA);
        CHECK(Contains(sync->memberActorIds, kTrustA));
        CHECK(sync->ownerActorId == 4200);
    }
    CHECK(std::any_of(plan.backendSends.begin(), plan.backendSends.end(), [](const auto& send)
                      {
                          return send.target == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 };
                      }));
}

TEST_CASE("trust add refuses an unregistered leader, a session id, a non-leader and a seated trust", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    StartSession(registry, routes, 4300, 193);
    StartSession(registry, routes, 4500, 193);
    JoinParty(registry, 4200, 4300);

    CHECK_FALSE(AddTrust(registry, 4999, kTrustA).Succeeded());
    CHECK_FALSE(AddTrust(registry, 4200, 4500).Succeeded());
    CHECK_FALSE(AddTrust(registry, 4200, 0).Succeeded());
    CHECK_FALSE(AddTrust(registry, 4300, kTrustA).Succeeded());
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());
    CHECK(Members(registry, 4200) == std::vector<std::uint32_t>{ 4200, 4300 });

    REQUIRE(AddTrust(registry, 4200, kTrustA, "Alpha").Succeeded());
    CHECK_FALSE(AddTrust(registry, 4200, kTrustA, "Again").Succeeded());
    CHECK_FALSE(AddTrust(registry, 4500, kTrustA, "Thief").Succeeded());
    CHECK(registry.GetSessionName(kTrustA) == "Alpha");
    CHECK(Members(registry, 4500) == std::vector<std::uint32_t>{ 4500 });
    CHECK(Contains(Members(registry, kTrustA), 4200));
}

TEST_CASE("trust add counts open invitations against the party limit", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    StartSession(registry, routes, 4300, 193);
    StartSession(registry, routes, 4500, 193);

    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, bahamut::ipc::kPartyInviteByActorIdCommand, "", 4300 }).Succeeded());
    for (std::uint32_t index = 0; index < 6; ++index)
    {
        REQUIRE(AddTrust(registry, 4200, kTrustA + index).Succeeded());
    }
    CHECK_FALSE(AddTrust(registry, 4200, kTrustA + 6).Succeeded());
    CHECK(Members(registry, 4200).size() == 7);

    for (std::uint32_t index = 0; index < 7; ++index)
    {
        REQUIRE(AddTrust(registry, 4500, kTrustA + 10 + index).Succeeded());
    }
    CHECK_FALSE(AddTrust(registry, 4500, kTrustA + 17).Succeeded());
    CHECK(Members(registry, 4500).size() == 8);
}

TEST_CASE("a trust is never leader and cannot be promoted", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    StartSession(registry, routes, 4300, 184);
    JoinParty(registry, 4200, 4300);
    REQUIRE(AddTrust(registry, 4200, kTrustA, "Alpha").Succeeded());

    CHECK_FALSE(registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyPromoteByActorIdCommand, "", kTrustA }).Succeeded());
    CHECK_FALSE(registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyPromoteByNameCommand, "Alpha", 0 }).Succeeded());
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4200);

    const auto departure = registry.ApplyClientDisconnect(4200);
    REQUIRE(departure.Succeeded());
    const auto party = registry.GetPartySnapshot(4300);
    REQUIRE(party.has_value());
    CHECK(party->leaderActorId == 4300);
    CHECK(party->memberActorIds == std::vector<std::uint32_t>{ 4200, 4300 });
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());
    for (const auto* sync : PartySyncs(departure))
    {
        CHECK_FALSE(Contains(sync->memberActorIds, kTrustA));
    }
}

TEST_CASE("ousting a trust removes it without a solo party", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    REQUIRE(AddTrust(registry, 4200, kTrustA, "Alpha").Succeeded());
    const auto groupId = registry.GetPartySnapshot(4200)->groupId;

    const auto byId = registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyOustByActorIdCommand, "", kTrustA });
    REQUIRE(byId.Succeeded());
    CHECK(Members(registry, 4200) == std::vector<std::uint32_t>{ 4200 });
    CHECK(registry.GetPartySnapshot(4200)->groupId == groupId);
    CHECK_FALSE(registry.GetPartySnapshot(kTrustA).has_value());
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());
    CHECK(FindSend(byId, 4200, bahamut::protocol::MapServerOpcode::GroupHeader) != nullptr);
    const auto syncs = PartySyncs(byId);
    REQUIRE(syncs.size() == 1);
    CHECK(syncs[0]->memberActorIds == std::vector<std::uint32_t>{ 4200 });

    REQUIRE(AddTrust(registry, 4200, kTrustB, "Bravo").Succeeded());
    REQUIRE(registry.ApplyBackendPartyModify({ 4200, bahamut::ipc::kPartyOustByNameCommand, "Bravo", 0 }).Succeeded());
    CHECK_FALSE(registry.GetPartySnapshot(kTrustB).has_value());
}

TEST_CASE("an owner who leaves, is ousted or disbands drops its trusts", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    for (const std::uint32_t id : { 4200U, 4300U, 4500U, 4600U, 4700U, 4800U })
    {
        StartSession(registry, routes, id, 193);
    }

    JoinParty(registry, 4200, 4300);
    REQUIRE(AddTrust(registry, 4200, kTrustA, "Alpha").Succeeded());
    REQUIRE(registry.ApplyBackendPartyLeave({ 4200, false }).Succeeded());
    CHECK(Members(registry, 4300) == std::vector<std::uint32_t>{ 4300 });
    CHECK(Members(registry, 4200) == std::vector<std::uint32_t>{ 4200 });
    CHECK_FALSE(registry.GetPartySnapshot(kTrustA).has_value());
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());

    JoinParty(registry, 4500, 4600);
    REQUIRE(AddTrust(registry, 4500, kTrustB, "Bravo").Succeeded());
    REQUIRE(registry.ApplyBackendPartyModify({ 4500, bahamut::ipc::kPartyPromoteByActorIdCommand, "", 4600 }).Succeeded());
    REQUIRE(registry.ApplyBackendPartyModify({ 4600, bahamut::ipc::kPartyOustByActorIdCommand, "", 4500 }).Succeeded());
    CHECK(Members(registry, 4600) == std::vector<std::uint32_t>{ 4600 });
    CHECK(Members(registry, 4500) == std::vector<std::uint32_t>{ 4500 });
    CHECK_FALSE(registry.GetPartySnapshot(kTrustB).has_value());

    JoinParty(registry, 4700, 4800);
    REQUIRE(AddTrust(registry, 4700, kTrustA, "Alpha").Succeeded());
    const auto disband = registry.ApplyBackendPartyLeave({ 4700, true });
    REQUIRE(disband.Succeeded());
    CHECK(Members(registry, 4700) == std::vector<std::uint32_t>{ 4700 });
    CHECK(Members(registry, 4800) == std::vector<std::uint32_t>{ 4800 });
    CHECK_FALSE(registry.GetPartySnapshot(kTrustA).has_value());
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());
}

TEST_CASE("losing the owner's map drops its trusts", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4300, 184);
    StartSession(registry, routes, 4200, 193);
    JoinParty(registry, 4300, 4200);
    REQUIRE(AddTrust(registry, 4300, kTrustA, "Alpha").Succeeded());

    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              channels;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
    static_cast<void>(bahamut::world::HandleDeadMapSessionDisconnect(4300, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 }, registry, channels, pending));

    const auto party = registry.GetPartySnapshot(4200);
    REQUIRE(party.has_value());
    CHECK_FALSE(Contains(party->memberActorIds, kTrustA));
    CHECK(party->leaderActorId == 4200);
    CHECK_FALSE(registry.GetSessionName(kTrustA).has_value());
}

TEST_CASE("trust remove is idempotent and owner checked", "[world][party][trust]")
{
    const auto                                 routes = MakeRoutes();
    bahamut::world::WorldClientSessionRegistry registry;
    StartSession(registry, routes, 4200, 193);
    StartSession(registry, routes, 4500, 193);
    REQUIRE(AddTrust(registry, 4200, kTrustA, "Alpha").Succeeded());

    CHECK_FALSE(registry.ApplyBackendTrustRemove({ 4500, kTrustA }).Succeeded());
    CHECK(Contains(Members(registry, 4200), kTrustA));

    const auto removed = registry.ApplyBackendTrustRemove({ 4200, kTrustA });
    REQUIRE(removed.Succeeded());
    CHECK(Members(registry, 4200) == std::vector<std::uint32_t>{ 4200 });
    CHECK(PartySyncs(removed).size() == 1);

    const auto again = registry.ApplyBackendTrustRemove({ 4200, kTrustA });
    CHECK(again.Succeeded());
    CHECK(again.backendSends.empty());
    CHECK(again.clientPacketSends.empty());
}

TEST_CASE("trust messages round-trip", "[world][party][trust]")
{
    const bahamut::ipc::TrustAdd add{ 4200, kTrustA, "Alpha" };
    const auto                   decodedAdd = bahamut::ipc::FromBytesWithHeader<bahamut::ipc::TrustAdd>(bahamut::ipc::ToBytesWithHeader(add));
    REQUIRE(decodedAdd.has_value());
    CHECK(decodedAdd->leaderSessionId == 4200);
    CHECK(decodedAdd->trustActorId == kTrustA);
    CHECK(decodedAdd->displayName == "Alpha");

    const auto decodedRemove = bahamut::ipc::FromBytesWithHeader<bahamut::ipc::TrustRemove>(bahamut::ipc::ToBytesWithHeader(bahamut::ipc::TrustRemove{ 4200, kTrustA }));
    REQUIRE(decodedRemove.has_value());
    CHECK(decodedRemove->leaderSessionId == 4200);
    CHECK(decodedRemove->trustActorId == kTrustA);
}
