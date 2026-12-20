#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "client_session.h"
#include "group/group_relation_manager.h"
#include "group/world_group_cache.h"
#include "group/world_group_id_allocator.h"
#include "harness/require.h"
#include "harness/world_linkshell_harness.h"
#include "hash/murmur2.h"
#include "linkshell/linkshell_manager.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "zone/zone_record.h"

namespace
{

bahamut::ipc::SessionEndConfirm ConfirmWithRequest(
    const bahamut::world::WorldClientSessionRegistry& registry, bahamut::ipc::SessionEndConfirm confirm)
{
    const auto* session = registry.GetZoneSession(confirm.sessionId);
    if (!session)
    {
        session = registry.GetRetiringMapOwner(confirm.sessionId);
    }
    if (session)
    {
        confirm.requestId = session->pendingZoneRequest ? session->pendingZoneRequest->requestId : session->arrivingZoneRequest ? session->arrivingZoneRequest->requestId
                                                                                                                                : session->currentZoneRequestId;
    }
    return confirm;
}

bahamut::ipc::WorldRequestZoneChange IdentifiedZoneRequest(const bahamut::world::WorldClientSessionRegistry& registry, bahamut::ipc::WorldRequestZoneChange request)
{
    static std::uint64_t nextId = 1;
    request.requestId           = { 1, nextId++ };
    if (const auto* session = registry.GetZoneSession(request.sessionId))
    {
        request.worldRegistrationGeneration = session->registrationGeneration;
    }
    return request;
}

constexpr std::uint32_t kMasterCharacterId      = 0x101;
constexpr std::uint32_t kGuestCharacterId       = 0x102;
constexpr std::uint32_t kSecondGuestCharacterId = 0x103;
constexpr std::uint32_t kLocationCode           = 23001;

struct LinkshellComposedSetup
{
    bahamut::tests::harness::ScopedLinkshellFakeDatabase   fake;
    std::shared_ptr<bahamut::world::WorldGroupIdAllocator> allocator;
    bahamut::world::WorldLinkshellManager                  manager;
    bahamut::world::WorldGroupRelationManager              relationManager;

    LinkshellComposedSetup()
    : allocator(std::make_shared<bahamut::world::WorldGroupIdAllocator>())
    , manager(allocator)
    , relationManager(bahamut::world::kLinkshellInviteRelationKind, allocator)
    {
        manager.SetCharacterName(kMasterCharacterId, "Aldric");
        manager.SetCharacterName(kGuestCharacterId, "Bahamut");
    }
};

TEST_CASE("Linkshell create invite accept and message flow composes end to end", "[world][world-linkshell-behavior]")
{
    LinkshellComposedSetup setup;

    bahamut::world::WorldLinkshellMutationResult created =
        setup.manager.CreateLinkshell("Bahamut Shell", 0x1234, kMasterCharacterId);

    BAHAMUT_REQUIRE(created.Succeeded(), "composed flow: create should succeed");
    BAHAMUT_REQUIRE(created.linkshell.has_value(), "composed flow: create should return snapshot");

    const std::uint64_t linkshellGroupId = created.linkshell->groupId;

    bahamut::world::WorldGroupRelationResult invite =
        setup.relationManager.Create(
            kMasterCharacterId, kGuestCharacterId, linkshellGroupId);

    BAHAMUT_REQUIRE((invite.Succeeded() && invite.relation.has_value()), "composed flow: invite should succeed");

    bahamut::world::WorldLinkshellMutationResult accepted =
        setup.manager.AddMemberToLinkshell(
            kGuestCharacterId, "Bahamut Shell", bahamut::social::kLinkshellRankMember);
    const bool relationCleared =
        setup.relationManager.Delete(invite.relation->groupId);

    BAHAMUT_REQUIRE(accepted.Succeeded(), "composed flow: accept should succeed");
    BAHAMUT_REQUIRE(relationCleared, "composed flow: accept should clear invite relation");

    std::optional<bahamut::world::WorldLinkshellCache> cache =
        setup.manager.BuildLinkshellCache(
            kMasterCharacterId, kLocationCode, linkshellGroupId);

    BAHAMUT_REQUIRE(cache.has_value(), "composed flow: master cache should build");

    std::optional<std::vector<bahamut::protocol::SubPacket>> rosterPackets =
        bahamut::world::BuildWorldGroupRosterPackets(cache->roster, 100);

    BAHAMUT_REQUIRE(invite.relation->groupId != linkshellGroupId, "composed flow: invite relation should get a distinct world group id");
    BAHAMUT_REQUIRE(invite.relation->topicGroupId == linkshellGroupId, "composed flow: invite relation should reference linkshell as topic");
    BAHAMUT_REQUIRE((invite.relation->hostActorId == kMasterCharacterId && invite.relation->otherActorId == kGuestCharacterId), "composed flow: invite relation should carry both participants");
    BAHAMUT_REQUIRE(invite.relation->command == bahamut::world::kLinkshellInviteRelationCommand, "composed flow: invite relation should use the linkshell invite command");
    BAHAMUT_REQUIRE((setup.fake.db.createRequests.size() == 1 && setup.fake.db.createRequests[0].name == "Bahamut Shell" && setup.fake.db.createRequests[0].crestIcon == 0x1234 && setup.fake.db.createRequests[0].masterCharacterId == kMasterCharacterId), "composed flow: create should persist master record");
    BAHAMUT_REQUIRE((setup.fake.db.addRequests.size() == 1 && setup.fake.db.addRequests[0].characterId == kGuestCharacterId && setup.fake.db.addRequests[0].rank == bahamut::social::kLinkshellRankMember), "composed flow: accept should persist guest membership");
    BAHAMUT_REQUIRE(setup.relationManager.Count() == 0, "composed flow: accept should leave no pending relations");
    BAHAMUT_REQUIRE((!setup.relationManager.Get(kMasterCharacterId).has_value() && !setup.relationManager.Get(kGuestCharacterId).has_value()), "composed flow: accept should clear both participant relation indexes");
    BAHAMUT_REQUIRE(cache->roster.group.groupId == linkshellGroupId, "composed flow: master cache should target linkshell world group");
    BAHAMUT_REQUIRE(cache->roster.group.typeId == bahamut::world::kLinkshellGroupType, "composed flow: master cache should preserve the linkshell group type");
    BAHAMUT_REQUIRE(cache->roster.group.groupName == "Bahamut Shell", "composed flow: master cache should preserve linkshell name");
    BAHAMUT_REQUIRE(cache->roster.group.memberCount == 2, "composed flow: master cache should see both members");
    BAHAMUT_REQUIRE((cache->roster.members.size() == 2 && cache->roster.members[0].name == "Aldric" && cache->roster.members[1].name == "Bahamut"), "composed flow: master cache should sort roster by character name");
    BAHAMUT_REQUIRE((rosterPackets.has_value() && rosterPackets->size() == 4), "composed flow: master cache should build full roster packet sequence");
}

TEST_CASE("Linkshell second invite is allowed after the first is accepted", "[world][world-linkshell-behavior]")
{
    LinkshellComposedSetup setup;
    setup.manager.SetCharacterName(kSecondGuestCharacterId, "Cid");

    BAHAMUT_REQUIRE(setup.manager.CreateLinkshell("Bahamut Shell", 0x1234, kMasterCharacterId).Succeeded(), "second invite: create should succeed");

    std::optional<bahamut::world::WorldLinkshellSnapshot> snapshot =
        setup.manager.GetLinkshellByName("Bahamut Shell");
    BAHAMUT_REQUIRE(snapshot.has_value(), "second invite: linkshell snapshot should exist after create");

    bahamut::world::WorldGroupRelationResult firstInvite =
        setup.relationManager.Create(
            kMasterCharacterId, kGuestCharacterId, snapshot->groupId);

    BAHAMUT_REQUIRE(firstInvite.Succeeded(), "second invite: first invite should succeed");

    BAHAMUT_REQUIRE(setup.manager.AddMemberToLinkshell(kGuestCharacterId, "Bahamut Shell", bahamut::social::kLinkshellRankMember).Succeeded(), "second invite: first guest accept should succeed");
    BAHAMUT_REQUIRE(setup.relationManager.Delete(firstInvite.relation->groupId), "second invite: first relation should clear after accept");

    bahamut::world::WorldGroupRelationResult secondInvite =
        setup.relationManager.Create(
            kMasterCharacterId, kSecondGuestCharacterId, snapshot->groupId);

    BAHAMUT_REQUIRE(secondInvite.Succeeded(), "second invite: post-accept master should be free for another invite");
    BAHAMUT_REQUIRE((secondInvite.relation.has_value() && secondInvite.relation->otherActorId == kSecondGuestCharacterId), "second invite: second invite should reference the new guest");
    BAHAMUT_REQUIRE(secondInvite.relation->groupId != firstInvite.relation->groupId, "second invite: second invite should allocate a distinct relation group id");
    BAHAMUT_REQUIRE(setup.relationManager.Get(kMasterCharacterId).has_value(), "second invite: master should be indexed under the new relation");
    BAHAMUT_REQUIRE(setup.relationManager.Get(kSecondGuestCharacterId).has_value(), "second invite: new guest should be indexed under the new relation");
    BAHAMUT_REQUIRE(setup.relationManager.Count() == 1, "second invite: only the active relation should remain after accept");
}

bahamut::world::RouteTable MakeRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } },
        { 184, bahamut::ZoneEndpoint{ "127.0.0.2", 1989 } }
    };

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

bool StartZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::string_view                            name)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(sessionId);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
    if (!sessionFrame.has_value() ||
        !registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routeTable).Succeeded())
    {
        return false;
    }

    registry.SetSessionName(sessionId, name);
    return true;
}

bool StartLoggedInSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId,
    std::string_view                            name,
    bahamut::world::WorldLoginReplayPlan*       replay = nullptr)
{
    const auto login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
        sessionId,
        std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    if (!login.has_value() || !StartZoneSession(registry, routeTable, sessionId, name))
    {
        return false;
    }
    // Login replay loads the shell and retains the member's roster token.
    auto       plan      = registry.BuildLoginReplayPlan(sessionId, *login);
    const bool succeeded = plan.Succeeded();
    if (replay != nullptr)
    {
        *replay = std::move(plan);
    }
    return succeeded;
}

// Online flag of the actor's row in any member chunk sent to the target.
std::optional<bool> RosterOnlineFlag(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    std::uint32_t                                             actorId)
{
    constexpr std::size_t kEntriesOffset = 0x10;
    constexpr std::size_t kEntryStride   = 0x30;
    constexpr std::size_t kOnlineOffset  = 0x0D;
    for (const bahamut::world::WorldClientPacketSend& send : sends)
    {
        if (send.targetSessionId != targetSessionId ||
            send.packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupMembersX08))
        {
            continue;
        }

        for (std::size_t offset = kEntriesOffset; offset + kEntryStride <= send.packet.payload.size(); offset += kEntryStride)
        {
            const std::uint32_t rowActorId =
                static_cast<std::uint32_t>(send.packet.payload[offset]) |
                (static_cast<std::uint32_t>(send.packet.payload[offset + 1]) << 8) |
                (static_cast<std::uint32_t>(send.packet.payload[offset + 2]) << 16) |
                (static_cast<std::uint32_t>(send.packet.payload[offset + 3]) << 24);
            if (rowActorId == actorId)
            {
                return send.packet.payload[offset + kOnlineOffset] != 0;
            }
        }
    }

    return std::nullopt;
}

std::size_t CountTargetOpcode(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    bahamut::protocol::MapServerOpcode                        opcode)
{
    return static_cast<std::size_t>(std::count_if(
        sends.begin(),
        sends.end(),
        [targetSessionId, opcode](const bahamut::world::WorldClientPacketSend& send)
        {
            return send.targetSessionId == targetSessionId &&
                   send.packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
        }));
}

std::optional<std::uint8_t> MemberRankWork(
    const std::vector<bahamut::world::WorldClientPacketSend>& sends,
    std::uint32_t                                             targetSessionId,
    std::size_t                                               memberIndex)
{
    const auto propertyId = bahamut::hash::MurmurHash2(
        "work._memberSave[" + std::to_string(memberIndex) + "].rank");
    for (const auto& send : sends)
    {
        if (send.targetSessionId != targetSessionId ||
            send.packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues))
        {
            continue;
        }
        const auto&       payload = send.packet.payload;
        const std::size_t end     = 9 + payload[8];
        for (std::size_t offset = 9; offset + 5 < end;)
        {
            const std::size_t width = payload[offset];
            if (width != 1 && width != 2 && width != 4 && width != 8)
            {
                break;
            }
            const std::uint32_t id =
                static_cast<std::uint32_t>(payload[offset + 1]) |
                (static_cast<std::uint32_t>(payload[offset + 2]) << 8) |
                (static_cast<std::uint32_t>(payload[offset + 3]) << 16) |
                (static_cast<std::uint32_t>(payload[offset + 4]) << 24);
            if (id == propertyId && width == 1)
            {
                return payload[offset + 5];
            }
            offset += 5 + width;
        }
    }
    return std::nullopt;
}

struct LinkshellPresenceSetup
{
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::world::RouteTable                           routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry           registry{
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{}
    };

    LinkshellPresenceSetup()
    {
        bahamut::tests::harness::AddLinkshell(
            repository.db,
            { 0x200, "Bahamut Shell", 0x1234, 4200 },
            { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
              { 4300, 0x200, bahamut::social::kLinkshellRankMember },
              { 4400, 0x200, bahamut::social::kLinkshellRankMember },
              { 4500, 0x200, bahamut::social::kLinkshellRankMember } });
        registry.SetSessionName(4200, "A Host");
        registry.SetSessionName(4300, "B Guest");
        registry.SetSessionName(4400, "C Third");
        registry.SetSessionName(4500, "D Offline");
    }

    void LoginMembers()
    {
        REQUIRE(StartLoggedInSession(registry, routes, 4200, "A Host"));
        REQUIRE(StartLoggedInSession(registry, routes, 4300, "B Guest"));
        REQUIRE(StartLoggedInSession(registry, routes, 4400, "C Third"));
    }
};

} // namespace

TEST_CASE("linkshell rank changes publish memberRank to loaded members", "[world][linkshell][world-linkshell-behavior]")
{
    LinkshellPresenceSetup setup;
    setup.LoginMembers();
    const auto shell = setup.registry.GetLinkshellByName("Bahamut Shell");
    REQUIRE(shell.has_value());
    const auto generation = setup.registry.GetPlayerLinkshellMembershipGeneration(4300, shell->groupId);

    const auto changed = setup.registry.ApplyBackendLinkshellRankChange(
        { 4200, "B Guest", "Bahamut Shell", bahamut::social::kLinkshellRankLeader });
    REQUIRE(changed.Succeeded());
    for (const std::uint32_t member : { 4200U, 4300U, 4400U })
    {
        CHECK(CountTargetOpcode(changed.clientPacketSends, member, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
        CHECK(CountTargetOpcode(changed.clientPacketSends, member, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 1);
        CHECK(MemberRankWork(changed.clientPacketSends, member, 1) == bahamut::social::kLinkshellRankLeader);
        const auto notified = std::find_if(changed.clientPacketSends.begin(), changed.clientPacketSends.end(), [member](const auto& send)
                                           {
                                               if (send.targetSessionId != member || send.packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues))
                                               {
                                                   return false;
                                               }
                                               const auto&                payload = send.packet.payload;
                                               constexpr std::string_view target  = "/memberRank";
                                               const auto                 end     = payload.begin() + 9 + payload[8];
                                               return std::equal(target.rbegin(), target.rend(), std::make_reverse_iterator(end));
                                           });
        CHECK(notified != changed.clientPacketSends.end());
    }
    CHECK(changed.clientPacketSends.size() == 3);
    CHECK(setup.registry.GetPlayerLinkshellMembershipGeneration(4300, shell->groupId) == generation);

    setup.repository.db.rankError = true;
    const auto failed             = setup.registry.ApplyBackendLinkshellRankChange(
        { 4200, "B Guest", "Bahamut Shell", bahamut::social::kLinkshellRankMember });
    CHECK_FALSE(failed.Succeeded());
    CHECK(failed.clientPacketSends.empty());
}

TEST_CASE("linkshell updates skip sessions awaiting login replay", "[world][linkshell][world-linkshell-behavior]")
{
    LinkshellPresenceSetup setup;
    setup.LoginMembers();
    REQUIRE(StartZoneSession(setup.registry, setup.routes, 4500, "D Waiting"));
    const auto shell = setup.registry.GetLinkshellByName("Bahamut Shell");
    REQUIRE(shell.has_value());
    REQUIRE_FALSE(setup.registry.GetPlayerLinkshellEntryToken(4500, shell->groupId).has_value());

    bahamut::world::WorldBackendSessionPlan update;
    SECTION("rank change")
    {
        update = setup.registry.ApplyBackendLinkshellRankChange(
            { 4200, "B Guest", "Bahamut Shell", bahamut::social::kLinkshellRankLeader });
    }
    SECTION("member leave")
    {
        update = setup.registry.ApplyBackendLinkshellLeave({ 4300, false, "Bahamut Shell", "" });
    }
    REQUIRE(update.Succeeded());
    CHECK(std::none_of(update.clientPacketSends.begin(), update.clientPacketSends.end(), [](const auto& send)
                       {
                           return send.targetSessionId == 4500;
                       }));
    CHECK_FALSE(setup.registry.GetPlayerLinkshellEntryToken(4500, shell->groupId).has_value());
    CHECK_FALSE(setup.registry.GetPlayerLinkshellMembershipGeneration(4500, shell->groupId).has_value());
    CHECK_FALSE(setup.registry.GetPlayerLinkshellSlot(4500, shell->groupId).has_value());
}

TEST_CASE("linkshell removal refreshes survivors and revokes chat delivery", "[world][linkshell][world-linkshell-behavior]")
{
    for (const bool kicked : { false, true })
    {
        INFO(kicked);
        LinkshellPresenceSetup setup;
        setup.LoginMembers();
        const auto shell = setup.registry.GetLinkshellByName("Bahamut Shell");
        REQUIRE(shell.has_value());
        REQUIRE(setup.registry.ApplyBackendLinkshellChange({ 4200, "Bahamut Shell" }).Succeeded());
        const auto token = setup.registry.GetPlayerLinkshellEntryToken(4200, shell->groupId);
        REQUIRE(token.has_value());
        const auto queued = setup.registry.BuildSelectedGroupChatPlan(4200, { *token, "before removal" });
        REQUIRE(queued.Succeeded());
        REQUIRE(queued.clientPacketSends.size() == 2);

        const auto removed = setup.registry.ApplyBackendLinkshellLeave(
            { kicked ? 4200U : 4300U, kicked, "Bahamut Shell", kicked ? "B Guest" : "" });
        REQUIRE(removed.Succeeded());
        for (const std::uint32_t survivor : { 4200U, 4400U })
        {
            CHECK(CountTargetOpcode(removed.clientPacketSends, survivor, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
            CHECK_FALSE(RosterOnlineFlag(removed.clientPacketSends, survivor, 4300).has_value());
            CHECK(RosterOnlineFlag(removed.clientPacketSends, survivor, 4400) == true);
            CHECK(MemberRankWork(removed.clientPacketSends, survivor, 1) == bahamut::social::kLinkshellRankMember);
        }
        CHECK(CountTargetOpcode(removed.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::DeleteGroup) == 1);
        CHECK_FALSE(setup.registry.GetPlayerLinkshellEntryToken(4300, shell->groupId).has_value());
        for (const auto& send : queued.clientPacketSends)
        {
            CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(send, setup.registry) == (send.targetSessionId != 4300));
        }
        const auto later = setup.registry.BuildSelectedGroupChatPlan(4200, { *token, "after removal" });
        REQUIRE(later.Succeeded());
        REQUIRE(later.clientPacketSends.size() == 1);
        CHECK(later.clientPacketSends.front().targetSessionId == 4400);
    }
}

TEST_CASE("linkshell arrival refreshes peers and replays the arriving roster", "[world][linkshell][world-linkshell-behavior]")
{
    LinkshellPresenceSetup setup;
    bahamut::tests::harness::AddLinkshell(
        setup.repository.db, { 0x201, "Other Shell", 0x1234, 4600 }, { { 4600, 0x201, bahamut::social::kLinkshellRankMaster } });
    REQUIRE(StartLoggedInSession(setup.registry, setup.routes, 4600, "Other Host"));
    REQUIRE(StartLoggedInSession(setup.registry, setup.routes, 4200, "A Host"));
    bahamut::world::WorldLoginReplayPlan arrival;
    REQUIRE(StartLoggedInSession(setup.registry, setup.routes, 4300, "B Guest", &arrival));
    CHECK(CountTargetOpcode(arrival.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
    CHECK(CountTargetOpcode(arrival.clientPacketSends, 4600, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    CHECK(MemberRankWork(arrival.clientPacketSends, 4200, 1) == bahamut::social::kLinkshellRankMember);
    for (const std::uint32_t member : { 4200U, 4300U })
    {
        CHECK(RosterOnlineFlag(arrival.clientPacketSends, member, 4200) == true);
        CHECK(RosterOnlineFlag(arrival.clientPacketSends, member, 4300) == true);
        CHECK(RosterOnlineFlag(arrival.clientPacketSends, member, 4400) == false);
    }
    const auto shell = setup.registry.GetLinkshellByName("Bahamut Shell");
    REQUIRE(shell.has_value());
    const auto initialized = setup.registry.BuildWorldGroupWorkUpdatePlan(4300, { shell->groupId, "/_init" });
    REQUIRE(initialized.Succeeded());
    CHECK(MemberRankWork(initialized.clientPacketSends, 4300, 0) == bahamut::social::kLinkshellRankMaster);

    const auto token                = setup.registry.GetPlayerLinkshellEntryToken(4300, shell->groupId);
    const auto membershipGeneration = setup.registry.GetPlayerLinkshellMembershipGeneration(4300, shell->groupId);
    REQUIRE(token.has_value());
    REQUIRE(membershipGeneration.has_value());
    bahamut::ipc::ZoneTransferDestination destination;
    destination.destinationZoneId = 184;
    REQUIRE(setup.registry.ApplyBackendWorldRequestZoneChange(IdentifiedZoneRequest(setup.registry, { 4300, destination }), setup.routes).Succeeded());
    const auto generation = setup.registry.GetZoneSession(4300)->registrationGeneration;
    REQUIRE(setup.registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(setup.registry, { 4300, 0, 184, generation }), setup.routes).Succeeded());
    const auto zoneLogin = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
        4300,
        std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(zoneLogin.has_value());
    arrival = setup.registry.BuildLoginReplayPlan(4300, *zoneLogin);
    REQUIRE(arrival.Succeeded());
    CHECK(setup.registry.GetZoneSession(4300)->currentZoneId == 184);
    CHECK(std::all_of(arrival.clientPacketSends.begin(), arrival.clientPacketSends.end(), [](const auto& send)
                      {
                          return send.targetSessionId == 4300;
                      }));
    CHECK(RosterOnlineFlag(arrival.clientPacketSends, 4300, 4200) == true);
    CHECK(setup.registry.GetPlayerLinkshellEntryToken(4300, shell->groupId) == token);
    CHECK(setup.registry.GetPlayerLinkshellMembershipGeneration(4300, shell->groupId) == membershipGeneration);

    const auto departed = setup.registry.ApplyClientDisconnect(4300);
    REQUIRE(departed.Succeeded());
    REQUIRE(departed.backendSend.has_value());
    const auto& end = std::get<bahamut::ipc::SessionEnd>(departed.backendSend->message);
    REQUIRE(setup.registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(setup.registry, { end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration }), setup.routes)
                .Succeeded());
    REQUIRE(StartLoggedInSession(setup.registry, setup.routes, 4300, "B Guest", &arrival));
    CHECK(CountTargetOpcode(arrival.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
    CHECK(RosterOnlineFlag(arrival.clientPacketSends, 4200, 4300) == true);

    REQUIRE(setup.registry.ApplyBackendLinkshellLeave({ 4200, true, "Bahamut Shell", "B Guest" }).Succeeded());
    REQUIRE(StartLoggedInSession(setup.registry, setup.routes, 4400, "C Third", &arrival));
    CHECK(CountTargetOpcode(arrival.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    CHECK_FALSE(RosterOnlineFlag(arrival.clientPacketSends, 4200, 4300).has_value());
    CHECK(RosterOnlineFlag(arrival.clientPacketSends, 4200, 4400) == true);
}

TEST_CASE("linkshell roster rows take their online flag from the predicate", "[world][linkshell][world-linkshell-behavior]")
{
    LinkshellComposedSetup setup;
    REQUIRE(setup.manager.CreateLinkshell("Bahamut Shell", 0x1234, kMasterCharacterId).Succeeded());
    REQUIRE(setup.manager.AddMemberToLinkshell(kGuestCharacterId, "Bahamut Shell", bahamut::social::kLinkshellRankMember).Succeeded());
    const std::uint64_t groupId = setup.manager.GetLinkshellByName("Bahamut Shell")->groupId;

    const std::optional<bahamut::world::WorldLinkshellCache> partial =
        setup.manager.BuildLinkshellCache(
            kMasterCharacterId,
            kLocationCode,
            groupId,
            [](std::uint32_t actorId)
            {
                return actorId == kMasterCharacterId;
            });
    const std::optional<bahamut::world::WorldLinkshellCache> unconstrained =
        setup.manager.BuildLinkshellCache(kMasterCharacterId, kLocationCode, groupId);
    REQUIRE(partial.has_value());
    REQUIRE(unconstrained.has_value());

    for (const bahamut::protocol::map::GroupMember& member : partial->roster.members)
    {
        CHECK(member.isOnline == (member.actorId == kMasterCharacterId));
    }
    for (const bahamut::protocol::map::GroupMember& member : unconstrained->roster.members)
    {
        CHECK(member.isOnline);
    }
}

TEST_CASE("linkshell members get a refreshed roster when a member leaves the world", "[world][linkshell][world-linkshell-behavior]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut Shell", 0x1234, 4200 },
        { { 4200, 0x200, bahamut::social::kLinkshellRankMaster },
          { 4300, 0x200, bahamut::social::kLinkshellRankMember },
          { 4400, 0x200, bahamut::social::kLinkshellRankMember } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    REQUIRE(StartLoggedInSession(registry, routeTable, 4200, "Bahamut Host"));
    REQUIRE(StartLoggedInSession(registry, routeTable, 4300, "Bahamut Guest"));
    REQUIRE(StartLoggedInSession(registry, routeTable, 4400, "Bahamut Third"));

    const bahamut::world::WorldBackendSessionPlan disconnect = registry.ApplyClientDisconnect(4300);
    REQUIRE(disconnect.Succeeded());
    CHECK(disconnect.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd);
    CHECK(CountTargetOpcode(disconnect.clientPacketSends, 4300, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    for (std::uint32_t remaining : { 4200U, 4400U })
    {
        CHECK(CountTargetOpcode(disconnect.clientPacketSends, remaining, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
        CHECK(CountTargetOpcode(disconnect.clientPacketSends, remaining, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues) == 1);
        CHECK(RosterOnlineFlag(disconnect.clientPacketSends, remaining, 4300) == false);
        CHECK(RosterOnlineFlag(disconnect.clientPacketSends, remaining, 4200) == true);
        CHECK(RosterOnlineFlag(disconnect.clientPacketSends, remaining, 4400) == true);
    }

    // Final disconnect publishes presence before its eventual Map confirmation.
    const auto logout = registry.ApplyClientDisconnect(4400);
    REQUIRE(logout.backendSend.has_value());
    const auto& end  = std::get<bahamut::ipc::SessionEnd>(logout.backendSend->message);
    const auto  late = registry.ApplyBackendSessionEndConfirm(ConfirmWithRequest(registry, { end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration }), routeTable);
    CHECK(late.action == bahamut::world::WorldBackendSessionAction::None);
    CHECK((late.backendSends.empty() && late.clientPacketSends.empty()));
    REQUIRE(logout.Succeeded());
    CHECK(logout.action == bahamut::world::WorldBackendSessionAction::SendSessionEnd);
    CHECK(CountTargetOpcode(logout.clientPacketSends, 4400, bahamut::protocol::MapServerOpcode::GroupHeader) == 0);
    CHECK(CountTargetOpcode(logout.clientPacketSends, 4200, bahamut::protocol::MapServerOpcode::GroupHeader) == 1);
    CHECK(RosterOnlineFlag(logout.clientPacketSends, 4200, 4400) == false);
    CHECK(RosterOnlineFlag(logout.clientPacketSends, 4200, 4300) == false);
    CHECK(RosterOnlineFlag(logout.clientPacketSends, 4200, 4200) == true);
}
