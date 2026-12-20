#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "client_session.h"
#include "harness/world_linkshell_harness.h"
#include "linkshell/linkshell_manager.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/route_table.h"
#include "zone/zone_record.h"

namespace
{

constexpr std::uint32_t kFounderSessionId = 4200;
constexpr std::uint16_t kCrestIcon        = 4;

const bahamut::ZoneEndpoint kMapEndpoint{ "127.0.0.1", 1989 };

bahamut::world::RouteTable MakeRouteTable()
{
    std::vector<bahamut::ServerZoneRecord> records = {
        { 193, kMapEndpoint }
    };

    bahamut::world::RouteTableBuildResult result = bahamut::world::BuildRouteTable(records);
    return std::move(*result.table);
}

bool StartZoneSession(
    bahamut::world::WorldClientSessionRegistry& registry,
    const bahamut::world::RouteTable&           routeTable,
    std::uint32_t                               sessionId)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(sessionId);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);
    std::optional<bahamut::protocol::SubPacket> sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
    return sessionFrame.has_value() &&
           registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routeTable).Succeeded();
}

bool IsOpcode(const bahamut::protocol::SubPacket& packet, bahamut::protocol::MapServerOpcode opcode)
{
    return packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
}

std::uint64_t ReadUInt64(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8 && offset + index < packet.payload.size(); ++index)
    {
        value |= static_cast<std::uint64_t>(packet.payload[offset + index]) << (8 * index);
    }
    return value;
}

std::uint32_t ReadUInt32(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    return static_cast<std::uint32_t>(ReadUInt64(packet, offset) & 0xFFFFFFFFULL);
}

bool PayloadHas(const bahamut::protocol::SubPacket& packet, std::size_t offset, const std::vector<std::uint8_t>& bytes)
{
    return offset + bytes.size() <= packet.payload.size() &&
           std::equal(bytes.begin(), bytes.end(), packet.payload.begin() + static_cast<std::ptrdiff_t>(offset));
}

bool PayloadHasString(const bahamut::protocol::SubPacket& packet, std::size_t offset, std::string_view text)
{
    return PayloadHas(packet, offset, std::vector<std::uint8_t>(text.begin(), text.end()));
}

template <typename MessageT>
const MessageT* AsMessage(const bahamut::world::BackendSend& send)
{
    return std::get_if<MessageT>(&send.message);
}

} // namespace

TEST_CASE("linkshell create sends the founder roster and init and created text and active shell", "[world][linkshell][world-linkshell-create]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::world::WorldClientSessionRegistry           registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    REQUIRE(StartZoneSession(registry, routeTable, kFounderSessionId));
    registry.SetSessionName(kFounderSessionId, "Cutewhmgirl Sixseven");

    const bahamut::world::WorldBackendSessionPlan plan = registry.ApplyBackendCreateLinkshell(
        bahamut::ipc::CreateLinkshell{ kFounderSessionId, "Bahamut", kCrestIcon, kFounderSessionId, 0xD0, 0x456 });
    const std::optional<bahamut::world::WorldLinkshellSnapshot> created =
        registry.GetLinkshellByName("Bahamut");

    REQUIRE(plan.Succeeded());
    REQUIRE(created.has_value());
    CHECK(plan.action == bahamut::world::WorldBackendSessionAction::LinkshellCreateHandled);

    // GroupHeader, members begin, member chunk, members end, /_init, created
    // text, then the active shell, all to the founder.
    REQUIRE(plan.clientPacketSends.size() == 7);
    for (const bahamut::world::WorldClientPacketSend& send : plan.clientPacketSends)
    {
        CHECK(send.targetSessionId == kFounderSessionId);
    }

    const bahamut::protocol::SubPacket& header = plan.clientPacketSends[0].packet;
    CHECK(IsOpcode(header, bahamut::protocol::MapServerOpcode::GroupHeader));
    CHECK(ReadUInt64(header, 0x18) == created->groupId);
    CHECK(ReadUInt32(header, 0x30) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL);
    CHECK(PayloadHasString(header, 0x44, "Bahamut"));
    CHECK(ReadUInt32(header, 0x74) == 1);
    CHECK(IsOpcode(plan.clientPacketSends[1].packet, bahamut::protocol::MapServerOpcode::GroupMembersBegin));
    CHECK(ReadUInt32(plan.clientPacketSends[2].packet, 0x10) == kFounderSessionId);
    CHECK(IsOpcode(plan.clientPacketSends[3].packet, bahamut::protocol::MapServerOpcode::GroupMembersEnd));

    const bahamut::protocol::SubPacket& init = plan.clientPacketSends[4].packet;
    CHECK(IsOpcode(init, bahamut::protocol::MapServerOpcode::SynchGroupWorkValues));
    CHECK(ReadUInt64(init, 0x00) == created->groupId);

    // Text 25123 from the world master with (int 1, "Bahamut").
    const bahamut::protocol::SubPacket& createdText = plan.clientPacketSends[5].packet;
    CHECK(createdText.header.sourceId == 0x5FF80001U);
    CHECK(PayloadHas(
        createdText,
        0x00,
        { 0x01, 0x00, 0xF8, 0x5F, 0x23, 0x62, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 'B', 'a', 'h', 'a', 'm', 'u', 't', 0x00, 0x0F }));

    const bahamut::protocol::SubPacket& active = plan.clientPacketSends[6].packet;
    CHECK(IsOpcode(active, bahamut::protocol::MapServerOpcode::Unknown0x18A));
    CHECK(ReadUInt64(active, 0x00) == created->groupId);
    CHECK(ReadUInt32(active, 0x40) == bahamut::protocol::game::support::GROUP_TYPE_LINKSHELL);
    CHECK(ReadUInt32(active, 0x60) == 1);

    // The crest plate reaches the map before the result resumes the script.
    REQUIRE(plan.backendSends.size() == 2);
    const bahamut::ipc::LinkshellPlate*  plate  = AsMessage<bahamut::ipc::LinkshellPlate>(plan.backendSends[0]);
    const bahamut::ipc::LinkshellResult* result = AsMessage<bahamut::ipc::LinkshellResult>(plan.backendSends[1]);
    REQUIRE(plate != nullptr);
    REQUIRE(result != nullptr);
    CHECK(plan.backendSends[0].target == kMapEndpoint);
    CHECK(plan.backendSends[1].target == kMapEndpoint);
    CHECK(plate->sessionId == kFounderSessionId);
    CHECK(plate->crestIcon == kCrestIcon);
    CHECK(result->sessionId == kFounderSessionId);
    CHECK(result->result == bahamut::world::kLinkshellCreateResultSuccess);

    const bahamut::world::WorldSession* session = registry.GetZoneSession(kFounderSessionId);
    REQUIRE(session != nullptr);
    CHECK(session->activeLinkshellName == "Bahamut");
    CHECK(session->activeLinkshellGroupId == created->groupId);
    REQUIRE(repository.db.activeRequests.size() == 1);
    CHECK(repository.db.activeRequests[0].characterId == kFounderSessionId);
    CHECK(repository.db.activeRequests[0].name == "Bahamut");
}

TEST_CASE("linkshell create failure sends only the result code", "[world][linkshell][world-linkshell-create]")
{
    bahamut::world::RouteTable                           routeTable = MakeRouteTable();
    bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
    bahamut::tests::harness::AddLinkshell(
        repository.db,
        { 0x200, "Bahamut", kCrestIcon, 4300 },
        { { 4300, 0x200, bahamut::social::kLinkshellRankMaster } });
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
    REQUIRE(StartZoneSession(registry, routeTable, kFounderSessionId));

    const bahamut::world::WorldBackendSessionPlan plan = registry.ApplyBackendCreateLinkshell(
        bahamut::ipc::CreateLinkshell{ kFounderSessionId, "Bahamut", kCrestIcon, kFounderSessionId, 0xD0, 0x456 });

    REQUIRE(plan.Succeeded());
    CHECK(plan.clientPacketSends.empty());
    REQUIRE(plan.backendSends.size() == 1);
    const bahamut::ipc::LinkshellResult* result = AsMessage<bahamut::ipc::LinkshellResult>(plan.backendSends[0]);
    REQUIRE(result != nullptr);
    CHECK(result->result == bahamut::world::kLinkshellCreateResultAlreadyExists);
    CHECK(result->operationId == 0xD0);
    CHECK(result->sessionGeneration == 0x456);
    CHECK(repository.db.createRequests.empty());
    CHECK(repository.db.activeRequests.empty());
    const bahamut::world::WorldSession* session = registry.GetZoneSession(kFounderSessionId);
    REQUIRE(session != nullptr);
    CHECK(session->activeLinkshellName.empty());
}

TEST_CASE("linkshell create failure and cap return the current operation result", "[world][linkshell][world-linkshell-create]")
{
    for (const int failure : { 0, 1, 2, 3, 4, 5 })
    {
        INFO(failure);
        auto                                                 routes = MakeRouteTable();
        bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
        bahamut::world::WorldClientSessionRegistry           registry(
            bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        REQUIRE(StartZoneSession(registry, routes, kFounderSessionId));
        if (failure == 0)
        {
            for (std::uint64_t i = 0; i < 8; ++i)
            {
                bahamut::tests::harness::AddLinkshell(repository.db,
                                                      { 0x500 + i, "Existing" + std::to_string(i), 4, kFounderSessionId },
                                                      { { kFounderSessionId, 0x500 + i, bahamut::social::kLinkshellRankMaster } });
            }
        }
        repository.db.playerMembershipError = failure == 1;
        repository.db.createBeginError      = failure == 2;
        repository.db.createInsertError     = failure == 3;
        repository.db.activeError           = failure == 4;
        repository.db.createCommitError     = failure == 5;
        const auto plan                     = registry.ApplyBackendCreateLinkshell(
            { kFounderSessionId, "NewShell", kCrestIcon, kFounderSessionId, 0xABC, 0x123 });
        CHECK_FALSE(plan.Succeeded());
        CHECK(plan.clientPacketSends.empty());
        REQUIRE(plan.backendSends.size() == 1);
        const auto* result = AsMessage<bahamut::ipc::LinkshellResult>(plan.backendSends[0]);
        REQUIRE(result != nullptr);
        CHECK(result->result == 3);
        CHECK(result->operationId == 0xABC);
        CHECK(result->sessionGeneration == 0x123);
        CHECK(registry.GetZoneSession(kFounderSessionId)->activeLinkshellName.empty());
        CHECK_FALSE(repository.db.recordsByName.contains("NewShell"));
    }
}

TEST_CASE("linkshell crest save precedes projection and active removal sends zero", "[world][linkshell][world-linkshell-create]")
{
    for (const bool kicked : { false, true })
    {
        auto                                                 routes = MakeRouteTable();
        bahamut::tests::harness::ScopedLinkshellFakeDatabase repository;
        constexpr std::uint32_t                              guest = 4300;
        bahamut::tests::harness::AddLinkshell(repository.db,
                                              { 0x200, "Bahamut", 4, kFounderSessionId },
                                              { { kFounderSessionId, 0x200, bahamut::social::kLinkshellRankMaster },
                                                { guest, 0x200, bahamut::social::kLinkshellRankMember } });
        bahamut::world::WorldClientSessionRegistry registry(
            bahamut::world::WorldClientSessionRegistry::WithLinkshellManager{});
        REQUIRE(StartZoneSession(registry, routes, kFounderSessionId));
        REQUIRE(StartZoneSession(registry, routes, guest));
        registry.SetSessionName(kFounderSessionId, "Founder");
        registry.SetSessionName(guest, "Guest");
        REQUIRE(registry.ApplyBackendLinkshellChange({ guest, "Bahamut" }).Succeeded());
        repository.db.crestError = true;
        const auto failed        = registry.ApplyBackendModifyLinkshell(
            { kFounderSessionId, "Bahamut", 1, "", 7, 0, 0xABD, 0x123 });
        CHECK_FALSE(failed.Succeeded());
        CHECK(failed.clientPacketSends.empty());
        REQUIRE(failed.backendSends.size() == 1);
        CHECK(AsMessage<bahamut::ipc::LinkshellResult>(failed.backendSends[0])->result == 3);
        CHECK(registry.GetLinkshellByName("Bahamut")->crestIcon == 4);
        repository.db.crestError = false;
        const auto changed       = registry.ApplyBackendModifyLinkshell(
            { kFounderSessionId, "Bahamut", 1, "", 7, 0, 0xABE, 0x123 });
        REQUIRE(changed.Succeeded());
        CHECK_FALSE(changed.clientPacketSends.empty());
        REQUIRE(changed.backendSends.size() == 2);
        CHECK(AsMessage<bahamut::ipc::LinkshellPlate>(changed.backendSends[0])->crestIcon == 7);
        CHECK(AsMessage<bahamut::ipc::LinkshellResult>(changed.backendSends[1])->operationId == 0xABE);
        CHECK(registry.GetLinkshellByName("Bahamut")->crestIcon == 7);
        const auto removed = registry.ApplyBackendLinkshellLeave(
            { kicked ? kFounderSessionId : guest, kicked, "Bahamut", kicked ? "Guest" : "" });
        REQUIRE(removed.Succeeded());
        REQUIRE(removed.backendSends.size() == 1);
        const auto* plate = AsMessage<bahamut::ipc::LinkshellPlate>(removed.backendSends[0]);
        REQUIRE(plate != nullptr);
        CHECK(plate->sessionId == guest);
        CHECK(plate->crestIcon == 0);
        CHECK(registry.GetZoneSession(guest)->activeLinkshellGroupId == 0);
    }
}
