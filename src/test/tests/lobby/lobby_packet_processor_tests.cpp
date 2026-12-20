#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "auth/account_session_lookup.h"
#include "character/chara_make_handler.h"
#include "common/db/keyed_fake_database.h"
#include "crypto/lobby_secure_crypto.h"
#include "data/lobby_data.h"
#include "data/world_session_key.h"
#include "harness/require.h"
#include "lobby_packet_processor.h"
#include "packets/c2s/0x0004_select_character.h"
#include "packets/c2s/0x0005_session.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/secure_handshake_packet.h"
#include "packets/support/chara_info.h"
#include "protocol/base_packet.h"
#include "protocol/byte_buffer.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "session/session_auth.h"

namespace
{

using bahamut::db::testing::Cell;
using bahamut::db::testing::KeyedFakeDatabase;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

[[nodiscard]] std::size_t CountCalls(const KeyedFakeDatabase& db, std::string_view query)
{
    return static_cast<std::size_t>(std::count_if(
        db.calls.begin(),
        db.calls.end(),
        [&](const KeyedFakeDatabase::RecordedCall& call)
        {
            return call.query == query;
        }));
}

[[nodiscard]] const KeyedFakeDatabase::RecordedCall* FindCall(const KeyedFakeDatabase& db, std::string_view query)
{
    for (const KeyedFakeDatabase::RecordedCall& call : db.calls)
    {
        if (call.query == query)
        {
            return &call;
        }
    }
    return nullptr;
}

void SeedActiveSession(ScopedKeyedFakeDatabase& fake, std::uint32_t userId)
{
    fake.db.onSelect(
        std::string(bahamut::auth::kSelectAccountIdFromSessionSql),
        { "account_id" },
        { Row{ static_cast<std::int64_t>(userId) } });
}

void SeedLobbyData(ScopedKeyedFakeDatabase& fake, std::uint32_t worldCount = 1)
{
    std::vector<Row> worldRows;
    for (std::uint32_t id = 1; id <= worldCount; ++id)
    {
        worldRows.push_back(Row{
            static_cast<std::int64_t>(id),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54994),
            static_cast<std::int64_t>(id),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(1) });
    }
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetActiveWorldsSql),
        { "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active" },
        worldRows);

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetCharactersForUserSql),
        { "id", "slot", "server_id", "name", "is_legacy", "rename_required", "current_zone_id", "guardian", "birth_month", "birth_day", "initial_town", "tribe", "main_skill", "main_skill_level", "size" },
        { Row{
            static_cast<std::int64_t>(100),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(1),
            std::string("Aldric"),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(23001),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(1),
            static_cast<std::int64_t>(3),
            static_cast<std::int64_t>(1),
            Cell{} } });

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetReservedNamesForUserSql),
        { "name" },
        { Row{ std::string("Aldric") } });

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetRetainersForUserSql),
        { "character_id", "id", "name", "rename_required" },
        {});

    fake.db.onSelect(
        std::string(bahamut::lobby::kGetSelectedWorldEndpointSql),
        { "id", "server_id", "name", "address", "port" },
        { Row{
            static_cast<std::int64_t>(100),
            static_cast<std::int64_t>(1),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54994) } });
    fake.db.onUpdate(std::string(bahamut::lobby::kDeletePendingWorldSessionKeysSql), 0);
    fake.db.onUpdate(std::string(bahamut::lobby::kInsertWorldSessionKeysSql), 2);
}

void SeedCharacterModifyWorld(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(
        std::string(bahamut::lobby::kGetCharaMakeWorldSql),
        { "id", "name", "is_active" },
        { Row{ static_cast<std::int64_t>(9), std::string("Rabanastre"), static_cast<std::int64_t>(1) } });
}

void SeedReserveCharacterSuccess(ScopedKeyedFakeDatabase& fake)
{
    fake.db.onSelect(std::string(bahamut::lobby::kFindReserveCharacterNameConflictSql), { "id" }, {});
    fake.db.onSelect(std::string(bahamut::lobby::kGetReservedCharacterForUserSql), { "id" }, {});
    fake.db.onSelect(
        std::string(bahamut::lobby::kCountUserCharactersSql),
        { "count" },
        { Row{ static_cast<std::int64_t>(0) } });
    fake.db.onUpdate(std::string(bahamut::lobby::kInsertReservedCharacterSql), 1);
    fake.db.onSelect(
        std::string(bahamut::lobby::kSelectLastInsertIdSql),
        { "id" },
        { Row{ static_cast<std::int64_t>(0x200) } });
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

std::optional<bahamut::protocol::SubPacket> MakeGetCharactersSubPacket()
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::GetCharacters),
        0,
        {});
}

std::optional<bahamut::protocol::SubPacket> MakeSelectCharacterSubPacket()
{
    bahamut::protocol::ByteWriter writer(bahamut::protocol::lobby::kSelectCharacterPacketPayloadSize);
    if (!writer.WriteUInt64(17) || !writer.WriteUInt32(100) || !writer.WriteUInt32(0) || !writer.WriteUInt64(123456789))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacter),
        0,
        writer.Bytes());
}

std::optional<bahamut::protocol::SubPacket> MakeCharacterModifySubPacket(
    std::uint8_t command = bahamut::protocol::lobby::kCharacterModifyCommandReserve)
{
    bahamut::protocol::ByteWriter writer(
        bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize);
    if (!writer.WriteUInt64(0x0102030405060708ULL) || !writer.WriteUInt32(0x100) || !writer.WriteUInt32(2) || !writer.WriteUInt8(3) || !writer.WriteUInt8(command) || !writer.WriteUInt16(9))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> name(
        bahamut::protocol::lobby::kCharacterModifyPacketNameSize,
        0);
    std::vector<std::uint8_t> characterInfo(
        bahamut::protocol::lobby::kCharacterModifyPacketInfoSize,
        0);
    WritePaddedAscii(name, "Aldric Prime");
    WritePaddedAscii(characterInfo, "encoded-appearance");

    if (!writer.WriteBytes(name) || !writer.WriteBytes(characterInfo))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterModify),
        0,
        writer.Bytes());
}

std::optional<std::vector<std::uint8_t>> MakeRequestBytes(
    const std::vector<bahamut::protocol::SubPacket>& subPackets)
{
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        11);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*packet);
}

[[nodiscard]] std::uint16_t ReadUInt16LittleEndian(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    return static_cast<std::uint16_t>(bytes[offset]) | static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

[[nodiscard]] bool TransformSecurePayload(
    std::span<const std::uint8_t> key,
    std::vector<std::uint8_t>&    payload,
    bool                          encrypt)
{
    std::size_t offset = 0;
    while (offset < payload.size())
    {
        if (offset + bahamut::protocol::kSubPacketHeaderSize > payload.size())
        {
            return false;
        }

        const std::uint16_t subpacketSize = ReadUInt16LittleEndian(payload, offset);
        if (subpacketSize < bahamut::protocol::kSubPacketHeaderSize || offset + subpacketSize > payload.size())
        {
            return false;
        }

        const std::size_t                        bodyOffset  = offset + bahamut::protocol::kSubPacketHeaderSize;
        const std::size_t                        bodySize    = subpacketSize - bahamut::protocol::kSubPacketHeaderSize;
        bahamut::crypto::LobbySecureBufferResult transformed = encrypt
                                                                   ? bahamut::crypto::EncryptLobbySecureBlocks(
                                                                         key,
                                                                         std::span<const std::uint8_t>(payload).subspan(bodyOffset, bodySize))
                                                                   : bahamut::crypto::DecryptLobbySecureBlocks(
                                                                         key,
                                                                         std::span<const std::uint8_t>(payload).subspan(bodyOffset, bodySize));
        if (!transformed.Succeeded())
        {
            return false;
        }

        for (std::size_t index = 0; index < transformed.bytes.size(); ++index)
        {
            payload[bodyOffset + index] = transformed.bytes[index];
        }

        offset += subpacketSize;
    }

    return offset == payload.size();
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> MakeSecureRequestBytes(
    const std::vector<bahamut::protocol::SubPacket>& subPackets,
    std::string_view                                 ticketPhrase = "Test Ticket Phrase",
    std::uint32_t                                    clientNumber = 0x12345678)
{
    std::optional<bahamut::protocol::BasePacket> packet = bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Zone,
        true,
        subPackets,
        11);
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(ticketPhrase, clientNumber);
    if (!key.Succeeded() || !TransformSecurePayload(key.key, packet->payload, true))
    {
        return std::nullopt;
    }

    return bahamut::protocol::SerializeBasePacket(*packet);
}

[[nodiscard]] std::optional<bahamut::protocol::BasePacket> DecryptSecureResponsePacket(
    bahamut::protocol::BasePacket packet,
    std::string_view              ticketPhrase = "Test Ticket Phrase",
    std::uint32_t                 clientNumber = 0x12345678)
{
    bahamut::crypto::LobbySecureKeyResult key =
        bahamut::crypto::DeriveLobbySecureBlowfishKey(ticketPhrase, clientNumber);
    if (!key.Succeeded() || !TransformSecurePayload(key.key, packet.payload, false))
    {
        return std::nullopt;
    }

    packet.subPackets.clear();
    bahamut::protocol::SubPacketStreamParseResult stream =
        bahamut::protocol::ParseSubPacketStream(packet.payload);
    if (!stream.Succeeded() || stream.packets.size() != packet.header.numSubpackets)
    {
        return std::nullopt;
    }

    packet.subPackets = std::move(stream.packets);
    return packet;
}

std::vector<std::uint8_t> MakeSecurityHandshakeBytes(
    std::string_view ticketPhrase = "Test Ticket Phrase",
    std::uint32_t    clientNumber = 0x12345678)
{
    std::vector<std::uint8_t> bytes(
        bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize,
        0);
    bytes[4] = 0x88;
    bytes[5] = 0x02;

    constexpr std::size_t kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    for (std::size_t index = 0;
         index < ticketPhrase.size() && index < bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseSize;
         ++index)
    {
        bytes[kTicketOffset + index] = static_cast<std::uint8_t>(ticketPhrase[index]);
    }

    constexpr std::size_t kClientNumberOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeClientNumberOffset;
    bytes[kClientNumberOffset]                = static_cast<std::uint8_t>(clientNumber & 0xFF);
    bytes[kClientNumberOffset + 1]            = static_cast<std::uint8_t>((clientNumber >> 8) & 0xFF);
    bytes[kClientNumberOffset + 2]            = static_cast<std::uint8_t>((clientNumber >> 16) & 0xFF);
    bytes[kClientNumberOffset + 3]            = static_cast<std::uint8_t>((clientNumber >> 24) & 0xFF);
    return bytes;
}

TEST_CASE("A secure handshake base packet stores envelope metadata", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::vector<std::uint8_t> bytes = MakeSecurityHandshakeBytes(
        "Test Ticket Phrase",
        0x88776655);

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(bytes, session, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "secure handshake base packet should process");
    BAHAMUT_REQUIRE(result.secureHandshake.has_value(), "secure handshake should expose parsed packet");

    BAHAMUT_REQUIRE(result.bytesRead == bahamut::protocol::lobby::kSecurityHandshakeBasePacketSize, "secure handshake should report consumed packet size");
    BAHAMUT_REQUIRE(result.secureHandshake->ticketPhrase == "Test Ticket Phrase", "secure handshake should expose ticket phrase");
    BAHAMUT_REQUIRE(result.secureHandshake->clientNumber == 0x88776655, "secure handshake should expose client number");
    BAHAMUT_REQUIRE(result.packets.empty(), "secure handshake should not emit unencrypted response base packets");
    BAHAMUT_REQUIRE(session.Context().secureHandshakeAccepted, "secure handshake should mark the session as secure-handshake accepted");
    BAHAMUT_REQUIRE(session.Context().RequiresSecureEncryption(), "secure handshake should require encrypted continuation");
    BAHAMUT_REQUIRE(session.Context().secureTicketPhrase == "Test Ticket Phrase", "secure handshake should store ticket phrase on context");
    BAHAMUT_REQUIRE(session.Context().secureClientNumber == 0x88776655, "secure handshake should store client number on context");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::auth::kSelectAccountIdFromSessionSql) == 0, "secure handshake should not query session repository");
}

TEST_CASE("A malformed secure handshake base packet is rejected", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::vector<std::uint8_t> bytes         = MakeSecurityHandshakeBytes();
    constexpr std::size_t     kTicketOffset = bahamut::protocol::kBasePacketHeaderSize + bahamut::protocol::lobby::kSecurityHandshakeTicketPhraseOffset;
    bytes[kTicketOffset]                    = 'X';

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(bytes, session);

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed secure handshake should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::InvalidPacket, "malformed secure handshake should report invalid packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::InvalidPayload, "malformed secure handshake should preserve parse error");
    BAHAMUT_REQUIRE(!session.Context().secureHandshakeAccepted, "malformed secure handshake should not update context");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::auth::kSelectAccountIdFromSessionSql) == 0, "malformed secure handshake should not query session repository");
}

TEST_CASE("A secure handshake encrypted continuation processes the session and roster", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake, 7);
    std::vector<std::uint8_t>                   handshakeBytes         = MakeSecurityHandshakeBytes();
    std::optional<bahamut::protocol::SubPacket> sessionSubPacket       = MakeSessionSubPacket();
    std::optional<bahamut::protocol::SubPacket> getCharactersSubPacket = MakeGetCharactersSubPacket();

    BAHAMUT_REQUIRE((sessionSubPacket.has_value() && getCharactersSubPacket.has_value()), "encrypted continuation setup subpackets should build");

    std::optional<std::vector<std::uint8_t>> sessionBytes =
        MakeSecureRequestBytes({ *sessionSubPacket, *getCharactersSubPacket });
    BAHAMUT_REQUIRE(sessionBytes.has_value(), "encrypted continuation base packet should build");

    bahamut::lobby::LobbyPacketProcessorResult handshakeResult =
        bahamut::lobby::ProcessLobbyBasePacket(handshakeBytes, session);
    bahamut::lobby::LobbyPacketProcessorResult continuationResult =
        bahamut::lobby::ProcessLobbyBasePacket(*sessionBytes, session);

    BAHAMUT_REQUIRE(handshakeResult.Succeeded(), "secure handshake setup should process");
    BAHAMUT_REQUIRE(continuationResult.Succeeded(), "post-handshake encrypted continuation should process");
    BAHAMUT_REQUIRE(continuationResult.packets.size() == 5, "encrypted continuation should emit account and character-list replay packets");

    std::optional<bahamut::protocol::BasePacket> decryptedAccount =
        DecryptSecureResponsePacket(continuationResult.packets[0]);
    BAHAMUT_REQUIRE(decryptedAccount.has_value(), "encrypted account response should decrypt back to a base packet");

    std::optional<std::vector<std::uint8_t>> clearAccountPayload =
        bahamut::protocol::SerializeSubPacket(continuationResult.packets[0].subPackets[0]);
    BAHAMUT_REQUIRE(clearAccountPayload.has_value(), "clear account response should serialize");

    BAHAMUT_REQUIRE(continuationResult.bytesRead == sessionBytes->size(), "encrypted processor should report consumed base packet size");
    BAHAMUT_REQUIRE(session.Context().IsAuthenticated(), "encrypted processor should update lobby session context");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::auth::kSelectAccountIdFromSessionSql) == 1, "encrypted processor should query session repository once");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kGetActiveWorldsSql) == 1, "encrypted processor should query worlds once");
    BAHAMUT_REQUIRE(continuationResult.packets[0].payload != *clearAccountPayload, "encrypted processor should encrypt response payload bytes");
    BAHAMUT_REQUIRE(decryptedAccount->subPackets.size() == 1, "decrypted account response should contain one subpacket");
    BAHAMUT_REQUIRE(decryptedAccount->subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "decrypted account response should contain account list");
    BAHAMUT_REQUIRE(continuationResult.packets[1].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::WorldList), "encrypted continuation should retain clear response subpacket metadata for tests");
    BAHAMUT_REQUIRE(continuationResult.packets[4].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterList), "encrypted continuation should emit character list");
}

TEST_CASE("Session and get characters packets process in order", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake, 7);
    std::optional<bahamut::protocol::SubPacket> sessionSubPacket       = MakeSessionSubPacket();
    std::optional<bahamut::protocol::SubPacket> getCharactersSubPacket = MakeGetCharactersSubPacket();

    BAHAMUT_REQUIRE((sessionSubPacket.has_value() && getCharactersSubPacket.has_value()), "session and get characters subpackets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeRequestBytes({ *sessionSubPacket, *getCharactersSubPacket });
    BAHAMUT_REQUIRE(bytes.has_value(), "session plus get characters base packet should build");

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(*bytes, session, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "session plus get characters should process");
    BAHAMUT_REQUIRE(result.packets.size() == 5, "session plus get characters should emit account, world, import, retainer, and character packets");

    const bahamut::protocol::BasePacket& accountPacket = result.packets[0];
    const bahamut::protocol::BasePacket& worldPacket   = result.packets[1];

    const KeyedFakeDatabase::RecordedCall* reservedNamesCall = FindCall(fake.db, bahamut::lobby::kGetReservedNamesForUserSql);
    const KeyedFakeDatabase::RecordedCall* charactersCall    = FindCall(fake.db, bahamut::lobby::kGetCharactersForUserSql);

    BAHAMUT_REQUIRE(result.bytesRead == bytes->size(), "processor should report consumed base packet size");
    BAHAMUT_REQUIRE(session.Context().IsAuthenticated(), "processor should update lobby session context");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::auth::kSelectAccountIdFromSessionSql) == 1, "processor should query session repository once");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kGetActiveWorldsSql) == 1, "processor should query worlds once");
    BAHAMUT_REQUIRE((CountCalls(fake.db, bahamut::lobby::kGetReservedNamesForUserSql) == 1 && reservedNamesCall != nullptr && ParamAs<std::uint32_t>(reservedNamesCall->params[0]) == 42), "processor should query reserved names with stored user id");
    BAHAMUT_REQUIRE((CountCalls(fake.db, bahamut::lobby::kGetCharactersForUserSql) == 1 && charactersCall != nullptr && ParamAs<std::uint32_t>(charactersCall->params[0]) == 42), "processor should query characters with stored user id");
    BAHAMUT_REQUIRE((accountPacket.header.isAuthenticated && !accountPacket.header.isCompressed), "response base packets should be authenticated and uncompressed");
    BAHAMUT_REQUIRE(accountPacket.header.connectionType == bahamut::protocol::ConnectionType::Unknown, "response base packets should preserve zero connection type");
    BAHAMUT_REQUIRE(accountPacket.subPackets.size() == 1, "account response should contain one subpacket");
    BAHAMUT_REQUIRE(accountPacket.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "first response should be account list");
    BAHAMUT_REQUIRE(worldPacket.subPackets.size() == 2, "world response should group chunked world list subpackets");
    BAHAMUT_REQUIRE(worldPacket.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::WorldList), "second response should be world list");
    BAHAMUT_REQUIRE(result.packets[2].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::ImportList), "third response should be import list");
    BAHAMUT_REQUIRE(result.packets[3].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::RetainerList), "fourth response should be retainer list");
    BAHAMUT_REQUIRE(result.packets[4].subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterList), "fifth response should be character list");
}

TEST_CASE("Select character after a session builds a confirm envelope", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::optional<bahamut::protocol::SubPacket> sessionSubPacket = MakeSessionSubPacket();
    std::optional<bahamut::protocol::SubPacket> selectSubPacket  = MakeSelectCharacterSubPacket();

    BAHAMUT_REQUIRE((sessionSubPacket.has_value() && selectSubPacket.has_value()), "session and select character subpackets should build");

    std::optional<std::vector<std::uint8_t>> sessionBytes = MakeRequestBytes({ *sessionSubPacket });
    std::optional<std::vector<std::uint8_t>> selectBytes  = MakeRequestBytes({ *selectSubPacket });
    BAHAMUT_REQUIRE((sessionBytes.has_value() && selectBytes.has_value()), "session and select character base packets should build");

    bahamut::lobby::LobbyPacketProcessorResult sessionResult =
        bahamut::lobby::ProcessLobbyBasePacket(*sessionBytes, session, 88);
    bahamut::lobby::LobbyPacketProcessorResult selectResult =
        bahamut::lobby::ProcessLobbyBasePacket(*selectBytes, session, 99);

    BAHAMUT_REQUIRE(sessionResult.Succeeded(), "session setup should process");
    BAHAMUT_REQUIRE(selectResult.Succeeded(), "select character should process");
    BAHAMUT_REQUIRE(selectResult.packets.size() == 1, "select character should emit one base packet");

    const bahamut::protocol::BasePacket& packet = selectResult.packets[0];

    const KeyedFakeDatabase::RecordedCall* endpointCall = FindCall(fake.db, bahamut::lobby::kGetSelectedWorldEndpointSql);

    BAHAMUT_REQUIRE(packet.header.timestamp == 99, "select response base packet should preserve timestamp");
    BAHAMUT_REQUIRE(packet.header.connectionType == bahamut::protocol::ConnectionType::Unknown, "select response should preserve zero connection type");
    BAHAMUT_REQUIRE(packet.subPackets.size() == 1, "select response should contain one subpacket");
    BAHAMUT_REQUIRE(packet.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "select response should contain select character confirm");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kGetSelectedWorldEndpointSql) == 1, "select character should query selected endpoint once");
    BAHAMUT_REQUIRE((endpointCall != nullptr && ParamAs<std::uint32_t>(endpointCall->params[0]) == 42), "select character should use stored user id");
}

TEST_CASE("Character modify after a session builds a chara creator envelope", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedCharacterModifyWorld(fake);
    SeedReserveCharacterSuccess(fake);
    std::optional<bahamut::protocol::SubPacket> sessionSubPacket = MakeSessionSubPacket();
    std::optional<bahamut::protocol::SubPacket> modifySubPacket  = MakeCharacterModifySubPacket();

    BAHAMUT_REQUIRE((sessionSubPacket.has_value() && modifySubPacket.has_value()), "session and character modify response subpackets should build");

    std::optional<std::vector<std::uint8_t>> sessionBytes = MakeRequestBytes({ *sessionSubPacket });
    std::optional<std::vector<std::uint8_t>> modifyBytes  = MakeRequestBytes({ *modifySubPacket });
    BAHAMUT_REQUIRE((sessionBytes.has_value() && modifyBytes.has_value()), "session and character modify response base packets should build");

    bahamut::lobby::LobbyPacketProcessorResult sessionResult =
        bahamut::lobby::ProcessLobbyBasePacket(*sessionBytes, session, 88);
    bahamut::lobby::LobbyPacketProcessorResult modifyResult =
        bahamut::lobby::ProcessLobbyBasePacket(*modifyBytes, session, 99);

    BAHAMUT_REQUIRE(sessionResult.Succeeded(), "session setup should process");
    BAHAMUT_REQUIRE(modifyResult.Succeeded(), "character modify response should process");
    BAHAMUT_REQUIRE(modifyResult.packets.size() == 1, "character modify response should emit one base packet");
    BAHAMUT_REQUIRE(modifyResult.charaMakeCommands.size() == 1, "character modify response should expose routed command");
    BAHAMUT_REQUIRE(modifyResult.characterModifyMutations.size() == 1, "character modify response should expose mutation result");
    BAHAMUT_REQUIRE(modifyResult.bytesRead == modifyBytes->size(), "character modify processor should report consumed base packet size");

    const bahamut::lobby::LobbyCharaMakeCommand& command = modifyResult.charaMakeCommands[0];
    BAHAMUT_REQUIRE(command.action == bahamut::lobby::LobbyCharaMakeAction::Reserve, "character modify processor should map reserve command");
    BAHAMUT_REQUIRE(command.packet.sequence == 0x0102030405060708ULL, "character modify processor should preserve sequence");
    BAHAMUT_REQUIRE(command.packet.characterName == "Aldric Prime", "character modify processor should preserve name");

    const bahamut::protocol::BasePacket& packet = modifyResult.packets[0];

    BAHAMUT_REQUIRE(packet.header.timestamp == 99, "character modify response envelope should preserve timestamp");
    BAHAMUT_REQUIRE(packet.subPackets.size() == 1, "character modify response envelope should contain one subpacket");
    BAHAMUT_REQUIRE(packet.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "character modify response envelope should contain CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kInsertReservedCharacterSql) == 1, "character modify response should reserve through repository");
}

TEST_CASE("A retainer rename mutation builds a no-mutation envelope", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedCharacterModifyWorld(fake);
    std::optional<bahamut::protocol::SubPacket> sessionSubPacket = MakeSessionSubPacket();
    std::optional<bahamut::protocol::SubPacket> modifySubPacket  = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer);

    BAHAMUT_REQUIRE((sessionSubPacket.has_value() && modifySubPacket.has_value()), "retainer rename setup subpackets should build");

    std::optional<std::vector<std::uint8_t>> sessionBytes = MakeRequestBytes({ *sessionSubPacket });
    std::optional<std::vector<std::uint8_t>> modifyBytes  = MakeRequestBytes({ *modifySubPacket });
    BAHAMUT_REQUIRE((sessionBytes.has_value() && modifyBytes.has_value()), "retainer rename base packets should build");

    bahamut::lobby::LobbyPacketProcessorResult sessionResult =
        bahamut::lobby::ProcessLobbyBasePacket(*sessionBytes, session, 88);
    bahamut::lobby::LobbyPacketProcessorResult modifyResult =
        bahamut::lobby::ProcessLobbyBasePacket(*modifyBytes, session, 99);

    BAHAMUT_REQUIRE(sessionResult.Succeeded(), "retainer rename session setup should process");
    BAHAMUT_REQUIRE(modifyResult.Succeeded(), "retainer rename should route through processor");
    BAHAMUT_REQUIRE(modifyResult.packets.size() == 1, "retainer rename should emit a no-mutation response envelope");
    BAHAMUT_REQUIRE(modifyResult.charaMakeCommands.size() == 1, "retainer rename should expose one routed command");
    BAHAMUT_REQUIRE(modifyResult.characterModifyMutations.size() == 1, "retainer rename should expose one mutation result");

    const bahamut::lobby::LobbyCharaMakeCommand& command =
        modifyResult.charaMakeCommands.front();
    const bahamut::lobby::LobbyCharaMakeMutationResult& mutation =
        modifyResult.characterModifyMutations.front();
    const bahamut::protocol::BasePacket& packet = modifyResult.packets.front();

    BAHAMUT_REQUIRE(packet.subPackets.size() == 1, "retainer rename response envelope should contain one subpacket");
    BAHAMUT_REQUIRE(packet.subPackets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "retainer rename response envelope should contain CharaCreator");

    bahamut::protocol::ByteReader reader(packet.subPackets[0].payload);
    std::optional<std::uint64_t>  sequence        = reader.ReadUInt64();
    std::optional<std::uint8_t>   status0         = reader.ReadUInt8();
    std::optional<std::uint8_t>   status1         = reader.ReadUInt8();
    std::optional<std::uint16_t>  responseCommand = reader.ReadUInt16();
    std::optional<std::uint32_t>  reserved        = reader.ReadUInt32();
    std::optional<std::uint32_t>  pid             = reader.ReadUInt32();
    std::optional<std::uint32_t>  cid             = reader.ReadUInt32();

    BAHAMUT_REQUIRE(command.action == bahamut::lobby::LobbyCharaMakeAction::RenameRetainer, "retainer rename command should keep the command action");
    BAHAMUT_REQUIRE(mutation.Succeeded(), "retainer rename mutation should be successful no-op");
    BAHAMUT_REQUIRE(mutation.name == "Aldric Prime", "retainer rename mutation should preserve packet name");
    BAHAMUT_REQUIRE(mutation.worldName == "Rabanastre", "retainer rename mutation should preserve resolved world name");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kGetCharaMakeWorldSql) == 1, "retainer rename should still resolve the requested world before response");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kFindReserveCharacterNameConflictSql) == 0, "retainer rename should not reserve a character");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kRenameCharacterSql) == 0, "retainer rename should not rename a character");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kDeleteCharacterSql) == 0, "retainer rename should not delete a character");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kMakeCharacterCoreSql) == 0, "retainer rename should not make a character");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "retainer rename response should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "retainer rename response should preserve status bytes");
    BAHAMUT_REQUIRE(responseCommand == bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer, "retainer rename response should use command 0x06");
    BAHAMUT_REQUIRE((reserved == 0 && pid == 0 && cid == 0), "retainer rename response should use no-mutation zero ids");
}

TEST_CASE("The lobby packet processor rejects a compressed base packet", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "compressed test subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeRequestBytes({ *subPacket });
    BAHAMUT_REQUIRE(bytes.has_value(), "compressed test base packet should build");

    (*bytes)[1] = 1;

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(*bytes, session);

    BAHAMUT_REQUIRE(!result.Succeeded(), "compressed base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::UnsupportedCompressedPacket, "compressed base packet should report unsupported compression");
    BAHAMUT_REQUIRE(CountCalls(fake.db, bahamut::lobby::kGetActiveWorldsSql) == 0, "compressed base packet should stop before lobby data queries");
}

TEST_CASE("The lobby packet processor rejects a malformed base packet", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::vector<std::uint8_t> bytes(1, 0);

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(bytes, session);

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::InvalidBasePacket, "malformed base packet should report invalid base packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::Incomplete, "malformed base packet should preserve parse error");
}

TEST_CASE("The lobby packet processor rejects an unsupported lobby subpacket", "[lobby][lobby-packet-processor]")
{
    bahamut::lobby::LobbyClientSession session;
    ScopedKeyedFakeDatabase            fake;
    SeedActiveSession(fake, 42);
    SeedLobbyData(fake);
    std::optional<bahamut::protocol::SubPacket> subPacket = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error),
        0,
        {});

    BAHAMUT_REQUIRE(subPacket.has_value(), "unsupported lobby subpacket should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeRequestBytes({ *subPacket });
    BAHAMUT_REQUIRE(bytes.has_value(), "unsupported lobby base packet should build");

    bahamut::lobby::LobbyPacketProcessorResult result =
        bahamut::lobby::ProcessLobbyBasePacket(*bytes, session);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unsupported lobby base packet should not process");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::UnsupportedPacket, "unsupported lobby base packet should report unsupported packet");
    BAHAMUT_REQUIRE(result.bytesRead == bytes->size(), "unsupported lobby base packet should report consumed packet size");
}

} // namespace
