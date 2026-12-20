#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/db/keyed_fake_database.h"
#include "data/lobby_data_handler.h"
#include "data/world_session_key.h"
#include "harness/require.h"
#include "packets/c2s/0x0004_select_character.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

bahamut::lobby::LobbyClientContext MakeAuthenticatedContext()
{
    bahamut::lobby::LobbyClientContext context;
    context.currentUserId       = 42;
    context.currentSessionToken = "session-token";
    return context;
}

void SeedGetCharactersFixture(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetActiveWorldsSql),
        { "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active" },
        { Row{ static_cast<std::int64_t>(1), std::string("Rabanastre"), std::string("127.0.0.1"), static_cast<std::int64_t>(54994), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1) } });

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetReservedNamesForUserSql),
        { "name" },
        { Row{ std::string("Aldric") } });

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetRetainersForUserSql),
        { "character_id", "id", "name", "rename_required" },
        { Row{ static_cast<std::int64_t>(100), static_cast<std::int64_t>(0x200), std::string("Bellkeep"), static_cast<std::int64_t>(0) } });

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetCharactersForUserSql),
        { "id", "slot", "server_id", "name", "is_legacy", "rename_required", "current_zone_id", "guardian", "birth_month", "birth_day", "initial_town", "tribe", "main_skill", "main_skill_level", "size" },
        { Row{ static_cast<std::int64_t>(100), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1), std::string("Aldric"), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(23001), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), bahamut::db::testing::Cell{} } });
}

void SeedSelectedWorldEndpointFixture(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetSelectedWorldEndpointSql),
        { "id", "server_id", "name", "address", "port" },
        { Row{ static_cast<std::int64_t>(100), static_cast<std::int64_t>(1), std::string("Rabanastre"), std::string("127.0.0.1"), static_cast<std::int64_t>(54994) } });
    fake.db.onUpdate(std::string(bahamut::lobby::kDeletePendingWorldSessionKeysSql), 0);
    fake.db.onUpdate(std::string(bahamut::lobby::kInsertWorldSessionKeysSql), 2);
}

[[nodiscard]] std::size_t CountCallsTo(const ScopedKeyedFakeDatabase& fake, std::string_view query)
{
    std::size_t count = 0;
    for (const auto& call : fake.db.calls)
    {
        if (call.query == query)
        {
            ++count;
        }
    }
    return count;
}

std::optional<bahamut::protocol::SubPacket> MakeGetCharactersSubPacket()
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
        0,
        {});
}

std::optional<bahamut::protocol::SubPacket> MakeSelectCharacterSubPacket(
    std::uint64_t sequence    = 17,
    std::uint32_t characterId = 100,
    std::uint64_t ticket      = 123456789)
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSelectCharacterPacketPayloadSize);
    if (!writer.WriteUInt64(sequence) || !writer.WriteUInt32(characterId) || !writer.WriteUInt32(0) || !writer.WriteUInt64(ticket))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacter),
        0,
        writer.Bytes());
}

TEST_CASE("Lobby data handler builds the response sequence for an authenticated get-characters", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase fake;
    SeedGetCharactersFixture(fake);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "get characters subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext(), 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "authenticated get characters should succeed");
    BAHAMUT_REQUIRE(result.response.packets.size() == 4, "get characters should build world, import, retainer, and character responses");

    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetActiveWorldsSql) == 1, "get characters should query worlds once");
    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetReservedNamesForUserSql) == 1, "get characters should query reserved names once");
    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetRetainersForUserSql) == 1, "get characters should query retainers once");
    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetCharactersForUserSql) == 1, "get characters should query characters once");
    BAHAMUT_REQUIRE(result.response.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::WorldList), "get characters should send world list first");
    BAHAMUT_REQUIRE(result.response.packets[1].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::ImportList), "get characters should send import list second");
    BAHAMUT_REQUIRE(result.response.packets[2].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::RetainerList), "get characters should send retainer list third");
    BAHAMUT_REQUIRE(result.response.packets[3].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterList), "get characters should send character list last");
    BAHAMUT_REQUIRE(result.response.packets[0].gameMessage->timestamp == 99, "get characters responses should preserve timestamp");
}

TEST_CASE("Lobby data handler get-characters requires an authenticated context", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase                     fake;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "unauthenticated get characters subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, {});

    BAHAMUT_REQUIRE(!result.Succeeded(), "unauthenticated get characters should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "unauthenticated get characters should report missing authenticated session");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "unauthenticated get characters should not query the database");
}

TEST_CASE("Lobby data handler select-character builds a confirm response", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase fake;
    SeedSelectedWorldEndpointFixture(fake);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSelectCharacterSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "select character subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext(), 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "select character should succeed");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "select character should build one response packet");

    const bahamut::protocol::SubPacket& response = result.response.packets[0];
    bahamut::protocol::ByteReader       reader(response.payload);
    std::optional<std::uint64_t>        sequence    = reader.ReadUInt64();
    std::optional<std::uint32_t>        credential  = reader.ReadUInt32();
    std::optional<std::uint32_t>        characterId = reader.ReadUInt32();

    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetSelectedWorldEndpointSql) == 1, "select character should query selected endpoint once");

    const std::uint32_t boundUserId      = bahamut::db::testing::ParamAs<std::uint32_t>(fake.db.calls[0].params[0]);
    const std::uint32_t boundCharacterId = bahamut::db::testing::ParamAs<std::uint32_t>(fake.db.calls[0].params[1]);

    BAHAMUT_REQUIRE(boundUserId == 42, "select character should bind current user id");
    BAHAMUT_REQUIRE(boundCharacterId == 100, "select character should bind selected character id");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "select character should send select confirm response");
    BAHAMUT_REQUIRE(response.gameMessage->timestamp == 44, "select character response should preserve timestamp");
    BAHAMUT_REQUIRE(sequence == 17, "select character response should preserve request sequence");
    BAHAMUT_REQUIRE((credential.has_value() && *credential != 0), "select character response should carry admission credential");
    BAHAMUT_REQUIRE(characterId == 100, "select character response should preserve selected character id");
}

TEST_CASE("Lobby data handler select-character with an unknown character builds an error response", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetSelectedWorldEndpointSql),
        { "id", "server_id", "name", "address", "port" },
        {});

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSelectCharacterSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "missing select character subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext(), 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "missing select character should succeed with client error");
    BAHAMUT_REQUIRE(result.response.packets.size() == 1, "missing select character should build one error packet");

    const bahamut::protocol::SubPacket& response = result.response.packets[0];
    bahamut::protocol::ByteReader       reader(response.payload);
    std::optional<std::uint64_t>        sequence   = reader.ReadUInt64();
    std::optional<std::uint32_t>        errorCode  = reader.ReadUInt32();
    std::optional<std::uint32_t>        statusCode = reader.ReadUInt32();
    std::optional<std::uint32_t>        textId     = reader.ReadUInt32();

    BAHAMUT_REQUIRE(result.dataError == bahamut::lobby::LobbyDataError::NotFound, "missing select character should preserve not found data error");
    BAHAMUT_REQUIRE(response.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "missing select character should send error response");
    BAHAMUT_REQUIRE(sequence == 17, "missing select error should preserve request sequence");
    BAHAMUT_REQUIRE((errorCode == 0 && statusCode == 0), "missing select error should preserve zero error codes");
    BAHAMUT_REQUIRE(textId == bahamut::lobby::kWorldUnavailableErrorCode, "missing select error should preserve world unavailable code");
}

TEST_CASE("Lobby data handler select-character rejects a malformed packet", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase   fake;
    std::vector<std::uint8_t> shortPayload(
        bahamut::protocol::lobby::kSelectCharacterPacketPayloadSize - 1,
        0);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacter),
        0,
        shortPayload);

    BAHAMUT_REQUIRE(subPacket.has_value(), "malformed select character subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext());

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed select character should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::InvalidPacket, "malformed select character should report invalid packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::Incomplete, "malformed select character should preserve parse error");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "malformed select character should not query selected endpoint");
}

TEST_CASE("Lobby data handler query failure stops before the response", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onFailure(std::string(bahamut::lobby::kGetActiveWorldsSql), 0);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "query failure get characters subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext());

    BAHAMUT_REQUIRE(!result.Succeeded(), "query failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::QueryFailed, "query failure should report query failed");
    BAHAMUT_REQUIRE(result.dataError == bahamut::lobby::LobbyDataError::QueryFailed, "query failure should preserve data error");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "query failure should preserve db status");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "query failure should not build response packets");
}

TEST_CASE("Lobby data handler retainer query failure stops before the character query", "[lobby][lobby-data-handler]")
{
    ScopedKeyedFakeDatabase fake;
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetActiveWorldsSql),
        { "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active" },
        { Row{ static_cast<std::int64_t>(1), std::string("Rabanastre"), std::string("127.0.0.1"), static_cast<std::int64_t>(54994), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(0), static_cast<std::int64_t>(1) } });
    fake.db.onSelect(std::string(bahamut::lobby::kGetReservedNamesForUserSql), { "name" }, {});
    fake.db.onFailure(std::string(bahamut::lobby::kGetRetainersForUserSql), 0);

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "retainer failure get characters subpacket should build");

    bahamut::lobby::LobbyDataHandlerResult result =
        bahamut::lobby::HandleLobbyDataPacket(*subPacket, MakeAuthenticatedContext());

    BAHAMUT_REQUIRE(!result.Succeeded(), "retainer query failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::QueryFailed, "retainer query failure should report query failed");
    BAHAMUT_REQUIRE(result.dataError == bahamut::lobby::LobbyDataError::QueryFailed, "retainer query failure should preserve data error");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "retainer query failure should preserve db status");
    BAHAMUT_REQUIRE(CountCallsTo(fake, bahamut::lobby::kGetCharactersForUserSql) == 0, "retainer query failure should stop before character query");
    BAHAMUT_REQUIRE(result.response.packets.empty(), "retainer query failure should not build response packets");
}

} // namespace
