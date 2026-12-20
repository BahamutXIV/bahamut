#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "harness/require.h"
#include "packets/support/wire_util.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "session/session_response.h"

namespace
{

bahamut::lobby::SessionAcknowledgementPlan MakeAccountListPlan()
{
    bahamut::lobby::SessionAcknowledgementPlan plan;
    plan.action        = bahamut::lobby::SessionAcknowledgementAction::SendAccountList;
    plan.sequence      = 7;
    plan.currentUserId = 42;
    plan.accounts.push_back(
        { bahamut::lobby::kDefaultLobbyAccountId, std::string(bahamut::lobby::kDefaultLobbyAccountName) });
    return plan;
}

bahamut::lobby::SessionAcknowledgementPlan MakeExpiredSessionPlan()
{
    bahamut::lobby::SessionAcknowledgementPlan plan;
    plan.action             = bahamut::lobby::SessionAcknowledgementAction::SendExpiredSessionError;
    plan.error              = bahamut::lobby::SessionAcknowledgementError::MissingOrExpiredSession;
    plan.sequence           = 7;
    plan.clientErrorCode    = bahamut::lobby::kExpiredSessionErrorCode;
    plan.clientErrorMessage = std::string(bahamut::lobby::kExpiredSessionErrorMessage);
    return plan;
}

TEST_CASE("Lobby response plan builds an account list packet", "[lobby][lobby-response]")
{
    bahamut::lobby::SessionResponseBuildResult result =
        bahamut::lobby::BuildSessionAcknowledgementResponses(MakeAccountListPlan(), 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "account list response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "default account list should build one packet");

    const bahamut::protocol::SubPacket& packet = result.packets[0];
    bahamut::protocol::ByteReader       reader(packet.payload);
    std::optional<std::uint64_t>        sequence     = reader.ReadUInt64();
    std::optional<std::uint8_t>         listTracker  = reader.ReadUInt8();
    std::optional<std::uint32_t>        accountCount = reader.ReadUInt32();

    BAHAMUT_REQUIRE(packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "account list response should use account list opcode");
    BAHAMUT_REQUIRE(packet.header.sourceId == bahamut::protocol::lobby::kLobbyActorId, "account list response should use lobby source actor");
    BAHAMUT_REQUIRE(packet.header.targetId == bahamut::protocol::lobby::kLobbyActorId, "account list response should use lobby target actor");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 99, "account list response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "account list response should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "account list response should mark final chunk");
    BAHAMUT_REQUIRE(accountCount == 1, "account list response should include default account");
}

TEST_CASE("Lobby response plan builds an error packet for an expired session", "[lobby][lobby-response]")
{
    bahamut::lobby::SessionResponseBuildResult result =
        bahamut::lobby::BuildSessionAcknowledgementResponses(MakeExpiredSessionPlan(), 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "expired session response should build");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "expired session should build one error packet");

    const bahamut::protocol::SubPacket&      packet = result.packets[0];
    bahamut::protocol::ByteReader            reader(packet.payload);
    std::optional<std::uint64_t>             sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>             errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>             statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>             textId     = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> message =
        reader.ReadBytes(std::string_view(bahamut::lobby::kExpiredSessionErrorMessage).size());
    std::string_view messageView(reinterpret_cast<const char*>(message->data()), message->size());

    BAHAMUT_REQUIRE(packet.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "expired session response should use error opcode");
    BAHAMUT_REQUIRE(packet.header.sourceId == bahamut::protocol::lobby::kLobbyActorId, "expired session response should use lobby source actor");
    BAHAMUT_REQUIRE(packet.header.targetId == bahamut::protocol::lobby::kLobbyActorId, "expired session response should use lobby target actor");
    BAHAMUT_REQUIRE(packet.gameMessage->timestamp == 99, "expired session response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "expired session response should preserve sequence");
    BAHAMUT_REQUIRE(errorCode == 0, "expired session response should use zero error code");
    BAHAMUT_REQUIRE(statusCode == 0, "expired session response should use zero status code");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kExpiredSessionErrorCode, "expired session response should preserve text id");
    BAHAMUT_REQUIRE(messageView == bahamut::lobby::kExpiredSessionErrorMessage, "expired session response should preserve message");
}

TEST_CASE("A database failure does not build a client packet", "[lobby][lobby-response]")
{
    bahamut::lobby::SessionAcknowledgementPlan plan;
    plan.action   = bahamut::lobby::SessionAcknowledgementAction::ReportDatabaseFailure;
    plan.error    = bahamut::lobby::SessionAcknowledgementError::QueryFailed;
    plan.sequence = 7;

    bahamut::lobby::SessionResponseBuildResult result =
        bahamut::lobby::BuildSessionAcknowledgementResponses(plan);

    BAHAMUT_REQUIRE(!result.Succeeded(), "database failure should not build a client packet");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionResponseError::UnsupportedAction, "database failure should stay a service/runtime concern");
    BAHAMUT_REQUIRE(result.packets.empty(), "database failure should not return packets");
}

TEST_CASE("A packet build failure propagates through the lobby response", "[lobby][lobby-response]")
{
    bahamut::lobby::SessionAcknowledgementPlan plan = MakeAccountListPlan();
    plan.accounts[0].name                           = std::string(0x41, 'x');

    bahamut::lobby::SessionResponseBuildResult result =
        bahamut::lobby::BuildSessionAcknowledgementResponses(plan);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid account name should fail response build");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionResponseError::PacketBuildFailed, "invalid account name should report packet build failure");
    BAHAMUT_REQUIRE(result.packets.empty(), "packet build failure should not return packets");
}

TEST_CASE("No action does not build a lobby packet", "[lobby][lobby-response]")
{
    bahamut::lobby::SessionAcknowledgementPlan plan;

    bahamut::lobby::SessionResponseBuildResult result =
        bahamut::lobby::BuildSessionAcknowledgementResponses(plan);

    BAHAMUT_REQUIRE(!result.Succeeded(), "none action should not build response");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::SessionResponseError::UnsupportedAction, "none action should report unsupported action");
    BAHAMUT_REQUIRE(result.packets.empty(), "none action should not return packets");
}

} // namespace
