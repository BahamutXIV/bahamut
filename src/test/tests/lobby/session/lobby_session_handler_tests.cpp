#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "packets/c2s/0x0005_session.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "session/session_handler.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void SeedActiveSession(ScopedFakeDatabase& fake, std::uint32_t userId)
{
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(userId) } });
}

void SeedMissingOrExpiredSession(ScopedFakeDatabase& fake)
{
    fake.db.enqueueSelect({ "account_id" }, {});
}

void SeedQueryFailure(ScopedFakeDatabase& fake)
{
    fake.db.enqueueFailure(0);
}

void WritePaddedAscii(std::vector<std::uint8_t>& destination, std::string_view value)
{
    for (std::size_t index = 0; index < value.size() && index < destination.size(); ++index)
    {
        destination[index] = static_cast<std::uint8_t>(value[index]);
    }
}

std::optional<bahamut::protocol::SubPacket> MakeSessionSubPacket(
    std::string_view session  = "active-session-token",
    std::string_view version  = "1.23b",
    std::uint64_t    sequence = 7)
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSessionPacketPayloadSize);
    if (!writer.WriteUInt64(sequence) || !writer.WriteUInt32(0) || !writer.WriteUInt32(0))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> sessionBytes(bahamut::protocol::lobby::kSessionPacketTokenSize, 0);
    std::vector<std::uint8_t> versionBytes(bahamut::protocol::lobby::kSessionPacketVersionSize, 0);
    WritePaddedAscii(sessionBytes, session);
    WritePaddedAscii(versionBytes, version);

    if (!writer.WriteBytes(sessionBytes) || !writer.WriteBytes(versionBytes))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        writer.Bytes());
}

TEST_CASE("An active session builds an account list response", "[lobby][lobby-session-handler]")
{
    ScopedFakeDatabase fake;
    SeedActiveSession(fake, 42);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "active session subpacket should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "active session handler should succeed");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "active session should return one response packet");

    const bahamut::protocol::SubPacket& response = result.response.packets[0];

    BAHAMUT_REQUIRE(result.acknowledgement.currentUserId == 42, "active session should set current user id");
    BAHAMUT_REQUIRE(result.acknowledgement.currentSessionToken == "active-session-token", "active session should preserve token");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "active session should query the database once");
    BAHAMUT_REQUIRE(std::get<std::string>(fake.db.calls[0].params[0]) == "active-session-token", "active session should query with the parsed token");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "active session should produce account list response");
    BAHAMUT_REQUIRE(response.gameMessage->timestamp == 99, "active session response should preserve timestamp");
}

TEST_CASE("An expired session builds an error response", "[lobby][lobby-session-handler]")
{
    ScopedFakeDatabase fake;
    SeedMissingOrExpiredSession(fake);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "expired session subpacket should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "expired session handler should succeed with client error response");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "expired session should return one response packet");

    const bahamut::protocol::SubPacket& response = result.response.packets[0];
    bahamut::protocol::ByteReader       reader(response.payload);
    std::optional<std::uint64_t>        sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>        errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>        statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>        textId     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(result.acknowledgement.error == bahamut::lobby::SessionAcknowledgementError::MissingOrExpiredSession, "expired session should preserve acknowledgement error");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "expired session should produce error response");
    BAHAMUT_REQUIRE(response.gameMessage->timestamp == 99, "expired session response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "expired session error should preserve sequence");
    BAHAMUT_REQUIRE((errorCode == 0 && statusCode == 0), "expired session error should use zero codes");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kExpiredSessionErrorCode, "expired session error should preserve text id");
}

TEST_CASE("The session handler treats a wrong lobby packet as unsupported", "[lobby][lobby-session-handler]")
{
    ScopedFakeDatabase                          fake;
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
        0,
        {});

    BAHAMUT_REQUIRE(subPacket.has_value(), "wrong lobby packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "wrong lobby packet should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::UnsupportedPacket, "wrong lobby packet should report unsupported");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "wrong lobby packet should not query the database");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "wrong lobby packet should not build response");
}

TEST_CASE("The session handler treats a malformed session packet as invalid", "[lobby][lobby-session-handler]")
{
    ScopedFakeDatabase                          fake;
    std::vector<std::uint8_t>                   shortPayload(bahamut::protocol::lobby::kSessionPacketPayloadSize - 1, 0);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Session),
        0,
        shortPayload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "malformed session packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed session packet should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::InvalidPacket, "malformed session packet should report invalid packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::Incomplete, "malformed session packet should preserve parse error");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "malformed session packet should not query the database");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "malformed session packet should not build response");
}

TEST_CASE("A database failure stops the session handler before the client response", "[lobby][lobby-session-handler]")
{
    ScopedFakeDatabase fake;
    SeedQueryFailure(fake);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "db failure session packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "db failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::QueryFailed, "db failure should report query failure");
    BAHAMUT_REQUIRE(result.acknowledgement.error == bahamut::lobby::SessionAcknowledgementError::QueryFailed, "db failure should preserve acknowledgement query error");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "db failure should still query the database once");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "db failure should not build client response");
}

} // namespace
