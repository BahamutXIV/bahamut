#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "auth/account_session_lookup.h"
#include "common/db/fake_database.h"
#include "harness/require.h"
#include "packets/c2s/0x0005_session.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "session/session_auth.h"
#include "session/session_handler.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void WritePaddedAscii(std::vector<std::uint8_t>& destination, std::string_view value)
{
    for (std::size_t index = 0; index < value.size() && index < destination.size(); ++index)
    {
        destination[index] = static_cast<std::uint8_t>(value[index]);
    }
}

std::optional<bahamut::protocol::SubPacket> MakeSessionSubPacket(
    std::string_view session  = "session-token",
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

TEST_CASE("An active session flow builds an account list", "[lobby][lobby-session-flow]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(42) } });

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "active flow session packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "active flow should succeed");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "active flow should build one response packet");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "active flow should execute one query");

    const bahamut::db::testing::FakeDatabase::RecordedCall& query    = fake.db.calls[0];
    const bahamut::protocol::SubPacket&                     response = result.response.packets[0];
    bahamut::protocol::ByteReader                           reader(response.payload);
    std::optional<std::uint64_t>                            sequence     = reader.ReadUInt64();
    std::optional<std::uint8_t>                             listTracker  = reader.ReadUInt8();
    std::optional<std::uint32_t>                            accountCount = reader.ReadUInt32();

    const std::string* queryToken = std::get_if<std::string>(&query.params[0]);

    BAHAMUT_REQUIRE(result.acknowledgement.currentUserId == 42, "active flow should set current user id");
    BAHAMUT_REQUIRE(result.acknowledgement.currentSessionToken == "session-token", "active flow should preserve parsed session token");
    BAHAMUT_REQUIRE(result.acknowledgement.clientVersion == "1.23b", "active flow should preserve parsed client version");
    BAHAMUT_REQUIRE(query.query == bahamut::auth::kSelectAccountIdFromSessionSql, "active flow should use session SQL");
    BAHAMUT_REQUIRE((queryToken != nullptr && *queryToken == "session-token"), "active flow should bind parsed token");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "active flow should produce account list");
    BAHAMUT_REQUIRE(response.gameMessage->timestamp == 99, "active flow response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "active flow response should preserve sequence");
    BAHAMUT_REQUIRE(listTracker == 1, "active flow account list should mark final chunk");
    BAHAMUT_REQUIRE(accountCount == 1, "active flow account list should include default account");
}

TEST_CASE("A missing session flow builds an expired session error", "[lobby][lobby-session-flow]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, {});

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "missing flow session packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing flow should succeed with client error response");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "missing flow should build one response packet");

    const bahamut::protocol::SubPacket& response = result.response.packets[0];
    bahamut::protocol::ByteReader       reader(response.payload);
    std::optional<std::uint64_t>        sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>        errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>        statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>        textId     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(result.acknowledgement.error == bahamut::lobby::SessionAcknowledgementError::MissingOrExpiredSession, "missing flow should preserve missing or expired auth result");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "missing flow should execute one query");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "missing flow should produce error packet");
    BAHAMUT_REQUIRE(response.gameMessage->timestamp == 99, "missing flow response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 7, "missing flow error should preserve sequence");
    BAHAMUT_REQUIRE((errorCode == 0 && statusCode == 0), "missing flow error should preserve zero codes");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kExpiredSessionErrorCode, "missing flow error should preserve text id");
}

TEST_CASE("A query failure flow stops before a response", "[lobby][lobby-session-flow]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "query failure flow session packet should build");

    bahamut::lobby::SessionHandlerResult result =
        bahamut::lobby::HandleSessionAcknowledgementPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "query failure flow should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::QueryFailed, "query failure flow should report query failure");
    BAHAMUT_REQUIRE(result.acknowledgement.error == bahamut::lobby::SessionAcknowledgementError::QueryFailed, "query failure flow should preserve acknowledgement query failure");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "query failure flow should execute one query");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "query failure flow should not build response packets");
}

} // namespace
