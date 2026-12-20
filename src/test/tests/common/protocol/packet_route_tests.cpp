#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

#include "harness/require.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "protocol/sub_packet.h"

namespace
{

TEST_CASE("Lobby routing requires game message opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> direct =
        bahamut::protocol::MakeDirectSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
            0x100);

    std::optional<bahamut::protocol::SubPacket> game =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
            0x100);

    BAHAMUT_REQUIRE((direct.has_value() && game.has_value()), "lobby route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyLobbyClientPacket(*direct) == bahamut::protocol::LobbyClientPacketKind::Unknown, "lobby direct opcode should not classify as a client command");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyLobbyClientPacket(*game) == bahamut::protocol::LobbyClientPacketKind::GetCharacters, "lobby game opcode should classify as get characters");
}

TEST_CASE("World client routing separates owned and forwarded packets", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> sessionFrame =
        bahamut::protocol::MakeDirectSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
            0x200);

    std::optional<bahamut::protocol::SubPacket> login =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login),
            0x200);

    std::optional<bahamut::protocol::SubPacket> position =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate),
            0x200);

    BAHAMUT_REQUIRE((sessionFrame.has_value() && login.has_value() && position.has_value()), "world client route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*sessionFrame) == bahamut::protocol::WorldClientPacketKind::SessionId, "world direct session-ID frame should classify as session-ID frame");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*login) == bahamut::protocol::WorldClientPacketKind::Login, "world login opcode should stay world-owned");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*position) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should mark map gameplay opcode for forwarding");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*position) == bahamut::protocol::MapClientPacketKind::PositionUpdate, "map should own position update opcode");
}

TEST_CASE("World client routing refuses to forward backend opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> sessionBeginForge =
        bahamut::protocol::MakeGameMessageSubPacket(
            bahamut::protocol::kReservedBackendOpcodeFloor,
            0xDEADBEEF);
    std::optional<bahamut::protocol::SubPacket> partySyncForge =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::kReservedBackendOpcodeFloor + 0x20),
            0xDEADBEEF);
    std::optional<bahamut::protocol::SubPacket> drainForge =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::kReservedBackendOpcodeFloor + 0x03),
            0xDEADBEEF);

    BAHAMUT_REQUIRE((drainForge.has_value() && sessionBeginForge.has_value() && partySyncForge.has_value()), "backend-opcode forge packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*drainForge) != bahamut::protocol::WorldClientPacketKind::ForwardToMap, "client drain-poll forge must not be forwarded to the map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*sessionBeginForge) != bahamut::protocol::WorldClientPacketKind::ForwardToMap, "client session-begin forge must not be forwarded to the map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*partySyncForge) != bahamut::protocol::WorldClientPacketKind::ForwardToMap, "client party-sync forge must not be forwarded to the map");
}

TEST_CASE("Map client routing classifies the first zone-in opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> ping =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Ping),
            0x300);

    std::optional<bahamut::protocol::SubPacket> unknown0x02 =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0x02),
            0x300);

    std::optional<bahamut::protocol::SubPacket> chat =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Chat),
            0x300);

    std::optional<bahamut::protocol::SubPacket> language =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
            0x300);

    std::optional<bahamut::protocol::SubPacket> zoneInComplete =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ZoneInComplete),
            0x300);

    BAHAMUT_REQUIRE((ping.has_value() && unknown0x02.has_value() && chat.has_value() && language.has_value() && zoneInComplete.has_value()), "map client route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*ping) == bahamut::protocol::MapClientPacketKind::Ping, "map should classify ping packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*ping) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward map ping to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*unknown0x02) == bahamut::protocol::MapClientPacketKind::Unknown0x02, "map should classify unknown 0x02 packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*unknown0x02) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward unknown 0x02 to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*chat) == bahamut::protocol::MapClientPacketKind::Chat, "map should classify chat packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*chat) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward chat to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*language) == bahamut::protocol::MapClientPacketKind::Login, "map should classify login-ready language packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*zoneInComplete) == bahamut::protocol::MapClientPacketKind::ZoneInComplete, "map should classify zone-in complete packet");
}

TEST_CASE("Map client routing classifies target opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> lockTarget =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::LockTarget),
            0x300);

    std::optional<bahamut::protocol::SubPacket> setTarget =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::SetTarget),
            0x300);

    BAHAMUT_REQUIRE((lockTarget.has_value() && setTarget.has_value()), "map target route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*lockTarget) == bahamut::protocol::MapClientPacketKind::LockTarget, "map should classify lock target packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*setTarget) == bahamut::protocol::MapClientPacketKind::SetTarget, "map should classify set target packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*setTarget) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward set target to map");
}

TEST_CASE("Map client routing classifies the countdown request", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> unknown0xCE =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Unknown0xCE),
            0x300);

    std::optional<bahamut::protocol::SubPacket> countdown =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::CountdownRequest),
            0x300);

    BAHAMUT_REQUIRE((unknown0xCE.has_value() && countdown.has_value()), "map control route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*unknown0xCE) == bahamut::protocol::MapClientPacketKind::Unknown0xCE, "map should classify unknown 0xCE packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*unknown0xCE) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward unknown 0xCE to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*countdown) == bahamut::protocol::MapClientPacketKind::CountdownRequest, "map should classify countdown request packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*countdown) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward countdown request to map");
}

TEST_CASE("Map client routing classifies event opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> eventStart =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventStart),
            0x300);

    std::optional<bahamut::protocol::SubPacket> eventUpdate =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventUpdate),
            0x300);

    BAHAMUT_REQUIRE((eventStart.has_value() && eventUpdate.has_value()), "map event route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*eventStart) == bahamut::protocol::MapClientPacketKind::EventStart, "map should classify event start packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*eventUpdate) == bahamut::protocol::MapClientPacketKind::EventUpdate, "map should classify event update packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*eventStart) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward event start to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*eventUpdate) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward event update to map");
}

TEST_CASE("Map client routing classifies the actor work update", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> parameterRequest =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ActorWorkUpdate),
            0x300);

    BAHAMUT_REQUIRE(parameterRequest.has_value(), "map parameter route packet should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*parameterRequest) == bahamut::protocol::MapClientPacketKind::ActorWorkUpdate, "map should classify parameter data request packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*parameterRequest) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward parameter data request to map");
}

TEST_CASE("Map client routing classifies the group work update", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> groupCreated =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate),
            0x300);

    BAHAMUT_REQUIRE(groupCreated.has_value(), "map group created route packet should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*groupCreated) == bahamut::protocol::MapClientPacketKind::GroupWorkUpdate, "map should classify group created packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*groupCreated) == bahamut::protocol::WorldClientPacketKind::GroupWorkUpdate, "world should intercept group created before map fallback");
}

TEST_CASE("Map client routing classifies the achievement rate request", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> request =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AchievementRateRequest),
            0x300);

    BAHAMUT_REQUIRE(request.has_value(), "map binding subscribe route packet should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*request) == bahamut::protocol::MapClientPacketKind::AchievementRateRequest, "map should classify binding subscribe request packet");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*request) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward binding subscribe request to map");
}

TEST_CASE("Map client routing classifies recruitment opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> start =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::StartRecruitingRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> end =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EndRecruitingRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> state =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruiterStateRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> accepted =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitingAccepted),
            0x300);

    std::optional<bahamut::protocol::SubPacket> search =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentSearchRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> details =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RecruitmentDetailsRequest),
            0x300);

    BAHAMUT_REQUIRE((start.has_value() && end.has_value() && state.has_value() && accepted.has_value() && search.has_value() && details.has_value()), "map recruitment route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*start) == bahamut::protocol::MapClientPacketKind::StartRecruitingRequest, "map should classify start recruiting request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*end) == bahamut::protocol::MapClientPacketKind::EndRecruitingRequest, "map should classify end recruiting request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*state) == bahamut::protocol::MapClientPacketKind::RecruiterStateRequest, "map should classify recruiter state request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*accepted) == bahamut::protocol::MapClientPacketKind::RecruitingAccepted, "map should classify recruiting accepted");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*search) == bahamut::protocol::MapClientPacketKind::RecruitmentSearchRequest, "map should classify recruitment search request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*details) == bahamut::protocol::MapClientPacketKind::RecruitmentDetailsRequest, "map should classify recruitment details request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*start) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward start recruiting request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*end) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward end recruiting request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*state) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward recruiter state request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*accepted) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward recruiting accepted to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*search) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward recruitment search request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*details) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward recruitment details request to map");
}

TEST_CASE("Map client routing classifies blacklist opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> add =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AddBlacklist),
            0x300);

    std::optional<bahamut::protocol::SubPacket> remove =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RemoveBlacklist),
            0x300);

    std::optional<bahamut::protocol::SubPacket> request =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::BlacklistRequest),
            0x300);

    BAHAMUT_REQUIRE((add.has_value() && remove.has_value() && request.has_value()), "map blacklist route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*add) == bahamut::protocol::MapClientPacketKind::AddBlacklist, "map should classify add blacklist");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*remove) == bahamut::protocol::MapClientPacketKind::RemoveBlacklist, "map should classify remove blacklist");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*request) == bahamut::protocol::MapClientPacketKind::BlacklistRequest, "map should classify blacklist request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*add) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward add blacklist to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*remove) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward remove blacklist to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*request) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward blacklist request to map");
}

TEST_CASE("Map client routing classifies friendlist opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> add =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::AddFriendlist),
            0x300);

    std::optional<bahamut::protocol::SubPacket> remove =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::RemoveFriendlist),
            0x300);

    std::optional<bahamut::protocol::SubPacket> request =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendlistRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> status =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendStatusRequest),
            0x300);

    BAHAMUT_REQUIRE((add.has_value() && remove.has_value() && request.has_value() && status.has_value()), "map friendlist route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*add) == bahamut::protocol::MapClientPacketKind::AddFriendlist, "map should classify add friendlist");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*remove) == bahamut::protocol::MapClientPacketKind::RemoveFriendlist, "map should classify remove friendlist");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*request) == bahamut::protocol::MapClientPacketKind::FriendlistRequest, "map should classify friendlist request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*status) == bahamut::protocol::MapClientPacketKind::FriendStatusRequest, "map should classify friend status request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*add) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward add friendlist to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*remove) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward remove friendlist to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*request) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward friendlist request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*status) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward friend status request to map");
}

TEST_CASE("Map client routing classifies support desk opcodes", "[common][packet-route]")
{
    std::optional<bahamut::protocol::SubPacket> faqList =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FaqListRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> faqBody =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FaqBodyRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> issues =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GMTicketIssuesRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> start =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::StartGMTicketRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> gmTicket =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GMTicketRequest),
            0x300);

    std::optional<bahamut::protocol::SubPacket> gmSupportTicket =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GMSupportTicket),
            0x300);

    std::optional<bahamut::protocol::SubPacket> endGmTicket =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EndGMTicketRequest),
            0x300);

    BAHAMUT_REQUIRE((faqList.has_value() && faqBody.has_value() && issues.has_value() && start.has_value() && gmTicket.has_value() && gmSupportTicket.has_value() && endGmTicket.has_value()), "map support desk route packets should build");

    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*faqList) == bahamut::protocol::MapClientPacketKind::FaqListRequest, "map should classify FAQ list request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*faqBody) == bahamut::protocol::MapClientPacketKind::FaqBodyRequest, "map should classify FAQ body request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*issues) == bahamut::protocol::MapClientPacketKind::GMTicketIssuesRequest, "map should classify GM ticket issues request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*start) == bahamut::protocol::MapClientPacketKind::StartGMTicketRequest, "map should classify start GM ticket request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*gmTicket) == bahamut::protocol::MapClientPacketKind::GMTicketRequest, "map should classify GM ticket request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*gmSupportTicket) == bahamut::protocol::MapClientPacketKind::GMSupportTicket, "map should classify GM support ticket");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyMapClientPacket(*endGmTicket) == bahamut::protocol::MapClientPacketKind::EndGMTicketRequest, "map should classify end GM ticket request");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*faqList) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward FAQ list request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*faqBody) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward FAQ body request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*issues) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward GM ticket issues request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*start) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward start GM ticket request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*gmTicket) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward GM ticket request to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*gmSupportTicket) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward GM support ticket to map");
    BAHAMUT_REQUIRE(bahamut::protocol::ClassifyWorldClientPacket(*endGmTicket) == bahamut::protocol::WorldClientPacketKind::ForwardToMap, "world should forward end GM ticket request to map");
}

} // namespace
