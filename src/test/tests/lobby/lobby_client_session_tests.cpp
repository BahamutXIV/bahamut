#include "common/settings.h"
#include "harness/require.h"
#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "auth/account_session_lookup.h"
#include "character/chara_make_handler.h"
#include "common/db/keyed_fake_database.h"
#include "data/lobby_data.h"
#include "data/lobby_data_response.h"
#include "data/world_session_key.h"
#include "lobby_client_session.h"
#include "packets/c2s/0x0004_select_character.h"
#include "packets/c2s/0x0005_session.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/s2c/0x0002_error.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/s2c/0x000f_select_character_confirm.h"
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

const KeyedFakeDatabase::RecordedCall* FindCall(
    const std::vector<KeyedFakeDatabase::RecordedCall>& calls,
    std::string_view                                    query)
{
    for (const auto& call : calls)
    {
        if (call.query == query)
        {
            return &call;
        }
    }
    return nullptr;
}

std::size_t CountCalls(
    const std::vector<KeyedFakeDatabase::RecordedCall>& calls,
    std::string_view                                    query)
{
    std::size_t count = 0;
    for (const auto& call : calls)
    {
        if (call.query == query)
        {
            ++count;
        }
    }
    return count;
}

void RegisterActiveSession(KeyedFakeDatabase& db, std::uint32_t userId)
{
    db.onSelect(
        std::string(bahamut::auth::kSelectAccountIdFromSessionSql),
        { "account_id" },
        { Row{ static_cast<std::int64_t>(userId) } });
}

void RegisterMissingOrExpiredSession(KeyedFakeDatabase& db)
{
    db.onSelect(std::string(bahamut::auth::kSelectAccountIdFromSessionSql), { "account_id" }, {});
}

void RegisterLobbyDataQueries(KeyedFakeDatabase& db)
{
    db.onSelect(
        std::string(bahamut::lobby::kGetActiveWorldsSql),
        { "id", "name", "address", "port", "list_position", "character_count", "max_characters", "is_active" },
        { Row{
            static_cast<std::int64_t>(1),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54994),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(1) } });

    db.onSelect(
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
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            static_cast<std::int64_t>(0),
            Cell{} } });

    db.onSelect(
        std::string(bahamut::lobby::kGetReservedNamesForUserSql),
        { "name" },
        { Row{ std::string("Aldric") } });

    db.onSelect(
        std::string(bahamut::lobby::kGetRetainersForUserSql),
        { "character_id", "id", "name", "rename_required" },
        {});

    db.onSelect(
        std::string(bahamut::lobby::kGetSelectedWorldEndpointSql),
        { "id", "server_id", "name", "address", "port" },
        { Row{
            static_cast<std::int64_t>(100),
            static_cast<std::int64_t>(1),
            std::string("Rabanastre"),
            std::string("127.0.0.1"),
            static_cast<std::int64_t>(54994) } });
    db.onUpdate(std::string(bahamut::lobby::kDeletePendingWorldSessionKeysSql), 0);
    db.onUpdate(std::string(bahamut::lobby::kInsertWorldSessionKeysSql), 2);
}

void RegisterCharacterModifyWorld(
    KeyedFakeDatabase& db,
    std::uint32_t      id       = 9,
    std::string_view   name     = "Rabanastre",
    bool               isActive = true)
{
    db.onSelect(
        std::string(bahamut::lobby::kGetCharaMakeWorldSql),
        { "id", "name", "is_active" },
        { Row{
            static_cast<std::int64_t>(id),
            std::string(name),
            static_cast<std::int64_t>(isActive ? 1 : 0) } });
}

void RegisterCharacterModifyCharacterWorld(
    KeyedFakeDatabase& db,
    std::uint32_t      id,
    std::uint16_t      serverId,
    std::string_view   name)
{
    db.onSelect(
        std::string(bahamut::lobby::kGetCharaMakeCharacterWorldSql),
        { "id", "server_id", "name" },
        { Row{
            static_cast<std::int64_t>(id),
            static_cast<std::int64_t>(serverId),
            std::string(name) } });
}

void RegisterReserveCharacterSuccess(KeyedFakeDatabase& db, std::uint32_t insertedCharacterId = 0x200)
{
    db.onSelect(std::string(bahamut::lobby::kFindReserveCharacterNameConflictSql), { "id" }, {});
    db.onSelect(std::string(bahamut::lobby::kGetReservedCharacterForUserSql), { "id" }, {});
    db.onSelect(std::string(bahamut::lobby::kCountUserCharactersSql), { "count" }, { Row{ static_cast<std::int64_t>(0) } });
    db.onUpdate(std::string(bahamut::lobby::kInsertReservedCharacterSql), 1);
    db.onSelect(std::string(bahamut::lobby::kSelectLastInsertIdSql), { "id" }, { Row{ static_cast<std::int64_t>(insertedCharacterId) } });
}

void RegisterRenameCharacterSuccess(KeyedFakeDatabase& db)
{
    db.onSelect(std::string(bahamut::lobby::kFindRenameCharacterNameConflictSql), { "id" }, {});
    db.onUpdate(std::string(bahamut::lobby::kRenameCharacterSql), 1);
}

void RegisterDeleteCharacterSuccess(KeyedFakeDatabase& db)
{
    db.onSelect(std::string(bahamut::lobby::kLockOwnedCharacterSql), { "id" }, { Row{ static_cast<std::int64_t>(0x100) } });
    for (const std::string_view sql : bahamut::lobby::kDeleteCharacterDependentSql)
    {
        db.onUpdate(std::string(sql), 0);
    }
    db.onUpdate(std::string(bahamut::lobby::kDeleteCharacterSql), 1);
}

void RegisterMakeCharacterSuccess(KeyedFakeDatabase& db)
{
    db.onUpdate(std::string(bahamut::lobby::kMakeCharacterCoreSql), 1);
    db.onUpdate(std::string(bahamut::lobby::kInsertMakeCharacterAppearanceSql), 1);
    db.onUpdate("INSERT INTO chara_class_levels(character_id, cnj) VALUES(?, 1)", 1);
    db.onUpdate(std::string(bahamut::lobby::kInsertMakeCharacterClassExpSql), 1);
    db.onUpdate(std::string(bahamut::lobby::kInsertMakeCharacterParameterSaveSql), 1);
    db.onSelect(std::string(bahamut::lobby::kGetMakeCharacterDefaultActionsSql), { "id" }, {});
    db.onUpdate(std::string(bahamut::lobby::kInsertMakeCharacterHotbarSql), 1);
}

void RegisterReservedCharacter(KeyedFakeDatabase& db, const std::vector<Row>& rows)
{
    db.onSelect(
        std::string(bahamut::lobby::kGetReservedCharacterByIdSql),
        { "id", "slot", "server_id", "name" },
        rows);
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

std::optional<bahamut::protocol::SubPacket> MakeCharacterModifySubPacket(
    std::uint8_t     command              = bahamut::protocol::lobby::kCharacterModifyCommandRename,
    std::uint32_t    characterId          = 0x100,
    std::uint16_t    worldId              = 9,
    std::string_view characterInfoEncoded = "encoded-appearance",
    std::string_view characterName        = "Aldric Prime")
{
    bahamut::protocol::ByteWriter writer(
        bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize);
    if (!writer.WriteUInt64(0x0102030405060708ULL) || !writer.WriteUInt32(characterId) || !writer.WriteUInt32(2) || !writer.WriteUInt8(3) || !writer.WriteUInt8(command) || !writer.WriteUInt16(worldId))
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> name(
        bahamut::protocol::lobby::kCharacterModifyPacketNameSize,
        0);
    std::vector<std::uint8_t> characterInfo(
        bahamut::protocol::lobby::kCharacterModifyPacketInfoSize,
        0);
    WritePaddedAscii(name, characterName);
    WritePaddedAscii(characterInfo, characterInfoEncoded);

    if (!writer.WriteBytes(name) || !writer.WriteBytes(characterInfo))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterModify),
        0,
        writer.Bytes());
}

bahamut::lobby::LobbyCharaMakeAction ExpectedCharacterModifyAction(std::uint8_t command)
{
    switch (command)
    {
        case bahamut::protocol::lobby::kCharacterModifyCommandReserve:
            return bahamut::lobby::LobbyCharaMakeAction::Reserve;
        case bahamut::protocol::lobby::kCharacterModifyCommandMake:
            return bahamut::lobby::LobbyCharaMakeAction::Make;
        case bahamut::protocol::lobby::kCharacterModifyCommandRename:
            return bahamut::lobby::LobbyCharaMakeAction::Rename;
        case bahamut::protocol::lobby::kCharacterModifyCommandDelete:
            return bahamut::lobby::LobbyCharaMakeAction::Delete;
        case bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer:
            return bahamut::lobby::LobbyCharaMakeAction::RenameRetainer;
        default:
            return bahamut::lobby::LobbyCharaMakeAction::Unknown;
    }
}

bool AcknowledgeSession(bahamut::lobby::LobbyClientSession& session)
{
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();
    if (!subPacket.has_value())
    {
        return false;
    }

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*subPacket, 99);

    return result.Succeeded() && result.action == bahamut::lobby::LobbyClientSessionAction::SessionAcknowledged;
}

TEST_CASE("Lobby session acknowledgement stores the authenticated context", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "session acknowledgement subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "session acknowledgement should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "session acknowledgement should return one packet");

    BAHAMUT_REQUIRE(result.action == bahamut::lobby::LobbyClientSessionAction::SessionAcknowledged, "active session should report session acknowledged");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::AccountList), "active session should send account list");
    BAHAMUT_REQUIRE(session.Context().IsAuthenticated(), "active session should authenticate context");
    BAHAMUT_REQUIRE(session.Context().currentUserId == 42, "active session should store user id");
    BAHAMUT_REQUIRE(session.Context().currentSessionToken == "active-session-token", "active session should store session token");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::auth::kSelectAccountIdFromSessionSql) == 1, "active session should query session repository once");
}

TEST_CASE("Get characters uses the stored context after a session", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterLobbyDataQueries(fake.db);

    bahamut::lobby::LobbyClientSession session;

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "get characters setup should acknowledge session");

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "get characters subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 77);

    BAHAMUT_REQUIRE(result.Succeeded(), "get characters after session should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 4, "get characters should emit four lobby data packets");

    const KeyedFakeDatabase::RecordedCall* reservedNamesCall = FindCall(fake.db.calls, bahamut::lobby::kGetReservedNamesForUserSql);
    const KeyedFakeDatabase::RecordedCall* charactersCall    = FindCall(fake.db.calls, bahamut::lobby::kGetCharactersForUserSql);

    BAHAMUT_REQUIRE(result.action == bahamut::lobby::LobbyClientSessionAction::SentLobbyData, "get characters should report lobby data response");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kGetActiveWorldsSql) == 1, "get characters should query worlds");
    BAHAMUT_REQUIRE((reservedNamesCall != nullptr && ParamAs<std::uint32_t>(reservedNamesCall->params[0]) == 42), "get characters should use stored user id for reserved names");
    BAHAMUT_REQUIRE((charactersCall != nullptr && ParamAs<std::uint32_t>(charactersCall->params[0]) == 42), "get characters should use stored user id for characters");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::WorldList), "get characters should send world list first");
    BAHAMUT_REQUIRE(result.packets[3].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharacterList), "get characters should send character list last");
}

TEST_CASE("Select character uses the stored session token", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterLobbyDataQueries(fake.db);

    bahamut::lobby::LobbyClientSession session;

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "select character setup should acknowledge session");

    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSelectCharacterSubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "select character subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "select character after session should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "select character should emit one packet");

    bahamut::protocol::ByteReader            reader(result.packets[0].payload);
    std::optional<std::uint64_t>             sequence    = reader.ReadUInt64();
    std::optional<std::uint32_t>             credential  = reader.ReadUInt32();
    std::optional<std::uint32_t>             characterId = reader.ReadUInt32();
    std::optional<std::uint32_t>             reserved    = reader.ReadUInt32();
    std::optional<std::vector<std::uint8_t>> token =
        reader.ReadBytes(bahamut::protocol::lobby::kLobbySessionTokenConfirmSize);

    BAHAMUT_REQUIRE(token.has_value(), "select character response should include session token bytes");

    std::string_view tokenView(
        reinterpret_cast<const char*>(token->data()),
        std::string_view("active-session-token").size());

    const KeyedFakeDatabase::RecordedCall* endpointCall = FindCall(fake.db.calls, bahamut::lobby::kGetSelectedWorldEndpointSql);

    BAHAMUT_REQUIRE(result.action == bahamut::lobby::LobbyClientSessionAction::SentLobbyData, "select character should report lobby data response");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::SelectCharacterConfirm), "select character should send select confirm");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kGetSelectedWorldEndpointSql) == 1, "select character should query selected endpoint once");
    BAHAMUT_REQUIRE((endpointCall != nullptr && ParamAs<std::uint32_t>(endpointCall->params[0]) == 42), "select character should use stored user id");
    BAHAMUT_REQUIRE((endpointCall != nullptr && ParamAs<std::uint32_t>(endpointCall->params[1]) == 100), "select character should use selected character id");
    BAHAMUT_REQUIRE(sequence == 17, "select character response should preserve sequence");
    BAHAMUT_REQUIRE((credential.has_value() && *credential != 0), "select character response should carry admission credential");
    BAHAMUT_REQUIRE((characterId == 100 && reserved == 0), "select character response should preserve character fields");
    BAHAMUT_REQUIRE(tokenView == "active-session-token", "select character response should use stored session token");
}

TEST_CASE("Lobby character modify packet parses its shape", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket();
    BAHAMUT_REQUIRE(subPacket.has_value(), "character modify subpacket should build");

    bahamut::protocol::lobby::CharacterModifyPacketParseResult parsed =
        bahamut::protocol::lobby::ParseCharacterModifyPacket(*subPacket);

    BAHAMUT_REQUIRE(subPacket->payload.size() == bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize, "character modify should use payload size");
    BAHAMUT_REQUIRE(parsed.Succeeded(), "character modify packet should parse");
    BAHAMUT_REQUIRE(parsed.packet->sequence == 0x0102030405060708ULL, "character modify should preserve sequence");
    BAHAMUT_REQUIRE(parsed.packet->characterId == 0x100, "character modify should preserve character id");
    BAHAMUT_REQUIRE(parsed.packet->personType == 2, "character modify should preserve person type");
    BAHAMUT_REQUIRE(parsed.packet->slot == 3, "character modify should preserve slot");
    BAHAMUT_REQUIRE(parsed.packet->command == bahamut::protocol::lobby::kCharacterModifyCommandRename, "character modify should preserve command");
    BAHAMUT_REQUIRE(parsed.packet->worldId == 9, "character modify should preserve world id");
    BAHAMUT_REQUIRE(parsed.packet->characterName == "Aldric Prime", "character modify should trim fixed character name");
    BAHAMUT_REQUIRE(parsed.packet->characterInfoEncoded == "encoded-appearance", "character modify should trim fixed character info");
}

TEST_CASE("Character modify routes recognized commands", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    constexpr std::uint8_t kCommands[] = {
        bahamut::protocol::lobby::kCharacterModifyCommandReserve,
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        bahamut::protocol::lobby::kCharacterModifyCommandRename,
        bahamut::protocol::lobby::kCharacterModifyCommandDelete,
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer
    };

    for (std::uint8_t command : kCommands)
    {
        std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(command);
        BAHAMUT_REQUIRE(subPacket.has_value(), "character modify route subpacket should build");

        bahamut::lobby::LobbyCharaMakeHandlerResult result =
            bahamut::lobby::HandleCharacterModifyPacket(*subPacket);
        BAHAMUT_REQUIRE(result.Succeeded(), "character modify should route");

        const bahamut::lobby::LobbyCharaMakeCommand& routed = *result.command;
        BAHAMUT_REQUIRE(routed.action == ExpectedCharacterModifyAction(command), "character modify should map command id");
        BAHAMUT_REQUIRE(routed.packet.command == command, "character modify should preserve routed command id");
        BAHAMUT_REQUIRE(routed.packet.characterId == 0x100, "character modify should preserve routed character id");
        BAHAMUT_REQUIRE(routed.packet.characterName == "Aldric Prime", "character modify should preserve routed name");
    }
}

TEST_CASE("Character modify before a session is rejected", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase                     fake;
    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "unauthenticated character modify subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unauthenticated character modify should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "unauthenticated character modify should report missing session");
    BAHAMUT_REQUIRE(!result.characterModifyCommand.has_value(), "unauthenticated character modify should not expose command");
}

TEST_CASE("The reserve character mutation stores a pending reservation", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "reserve setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "reserve character modify subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "reserve mutation should route");
    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "reserve mutation should expose result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->Succeeded(), "reserve mutation should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "reserve mutation should emit one response packet");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "reserve mutation should emit CharaCreator");

    const KeyedFakeDatabase::RecordedCall* worldCall  = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql);
    const KeyedFakeDatabase::RecordedCall* insertCall = FindCall(fake.db.calls, bahamut::lobby::kInsertReservedCharacterSql);

    BAHAMUT_REQUIRE((worldCall != nullptr && CountCalls(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == 1 && ParamAs<std::uint32_t>(worldCall->params[0]) == 9), "reserve mutation should look up requested world");
    BAHAMUT_REQUIRE(insertCall != nullptr, "reserve mutation should call the reserve insert");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(insertCall->params[0]) == 42, "reserve mutation should use current user");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(insertCall->params[1]) == 3, "reserve mutation should use packet slot");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(insertCall->params[2]) == 9, "reserve mutation should use resolved world");
    BAHAMUT_REQUIRE(ParamAs<std::string>(insertCall->params[3]) == "Aldric Prime", "reserve mutation should use packet name");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterId == 0x200, "reserve mutation should store pending character id");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterSlot == 3, "reserve mutation should store pending slot");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterWorldId == 9, "reserve mutation should store pending world");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterName == "Aldric Prime", "reserve mutation should store pending name");
    BAHAMUT_REQUIRE(result.characterModifyMutation->cid == 0x200, "reserve mutation should expose reserved cid");
    BAHAMUT_REQUIRE(result.characterModifyMutation->worldName == "Rabanastre", "reserve mutation should expose world name");
}

TEST_CASE("The character name mutation rejects an invalid name", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandReserve,
        0x100,
        9,
        "encoded-appearance",
        "Aldric");

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "invalid-name setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "invalid-name subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "invalid-name reserve should expose a mutation result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->error == bahamut::lobby::LobbyCharaMakeMutationError::InvalidName, "invalid-name reserve should report invalid name");
    BAHAMUT_REQUIRE(result.Succeeded(), "invalid-name reserve should succeed as a handled request");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "invalid-name reserve should answer with one error packet");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "invalid-name reserve should answer with a lobby error");
    std::optional<bahamut::protocol::lobby::ErrorPacket> reply =
        bahamut::protocol::lobby::ParseErrorPacket(result.packets[0]).packet;
    BAHAMUT_REQUIRE(reply.has_value(), "invalid-name error should parse");
    BAHAMUT_REQUIRE(reply->textId == bahamut::lobby::kCharacterNameInvalidTextId, "invalid-name error should name text row 13004");
    BAHAMUT_REQUIRE(reply->errorCode == bahamut::lobby::kCharacterNameInvalidErrorCode, "invalid-name error should carry the error code");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kFindReserveCharacterNameConflictSql) == nullptr, "invalid-name reserve should not call the repository");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == nullptr, "invalid-name reserve should not look up a world");
}

TEST_CASE("Character name validation enforces forename and surname letter rules", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    using bahamut::lobby::IsValidCharacterName;

    BAHAMUT_REQUIRE(IsValidCharacterName("Aldric Prime"), "forename surname of letters is valid");
    BAHAMUT_REQUIRE(IsValidCharacterName("Abc Def"), "three-letter parts are valid");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Ab Def"), "a two-letter forename is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Abc De"), "a two-letter surname is rejected");
    BAHAMUT_REQUIRE(IsValidCharacterName("Abcdefghijklmno Pqrst"), "fifteen-letter forename with a five-letter surname is valid");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Aldric"), "a single token is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName(""), "an empty name is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Ae schu Prime"), "three parts are rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("A Prime"), "a one-letter part is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Abcdefghijklmnop Prime"), "a sixteen-letter part is rejected");
    BAHAMUT_REQUIRE(IsValidCharacterName("Abcdefghijklmno Pqrstuvwxyzabcd"), "two fifteen-letter parts are valid");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Aldric Prime "), "a trailing space is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName(" Aldric Prime"), "a leading space is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Aldric  Prime"), "a double space is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("Aldric Prim3"), "a digit is rejected");
    BAHAMUT_REQUIRE(!IsValidCharacterName("O'brian Prime"), "an apostrophe is rejected");
}

TEST_CASE("The rename character mutation falls back to the character world", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyCharacterWorld(fake.db, 0x100, 12, "Aldric Prime");
    RegisterCharacterModifyWorld(fake.db, 12, "Rabanastre", true);
    RegisterRenameCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandRename,
        0x100,
        0);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "rename setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "rename character modify subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "rename mutation should route");
    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "rename mutation should expose result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->Succeeded(), "rename mutation should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "rename mutation should emit one response packet");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "rename mutation should emit CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kRenameCharacterSql) == 1, "rename mutation should call repository rename");

    const KeyedFakeDatabase::RecordedCall* characterWorldCall = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeCharacterWorldSql);
    const KeyedFakeDatabase::RecordedCall* worldCall          = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql);
    const KeyedFakeDatabase::RecordedCall* conflictCall       = FindCall(fake.db.calls, bahamut::lobby::kFindRenameCharacterNameConflictSql);
    const KeyedFakeDatabase::RecordedCall* updateCall         = FindCall(fake.db.calls, bahamut::lobby::kRenameCharacterSql);

    BAHAMUT_REQUIRE((characterWorldCall != nullptr && CountCalls(fake.db.calls, bahamut::lobby::kGetCharaMakeCharacterWorldSql) == 1 && ParamAs<std::uint32_t>(characterWorldCall->params[0]) == 0x100), "rename mutation should query character world when packet world is zero");
    BAHAMUT_REQUIRE((worldCall != nullptr && CountCalls(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == 1 && ParamAs<std::uint32_t>(worldCall->params[0]) == 12), "rename mutation should look up fallback world");
    BAHAMUT_REQUIRE((updateCall != nullptr && ParamAs<std::uint32_t>(updateCall->params[2]) == 42), "rename mutation should use current user");
    BAHAMUT_REQUIRE((updateCall != nullptr && ParamAs<std::uint32_t>(updateCall->params[1]) == 0x100), "rename mutation should use packet character id");
    BAHAMUT_REQUIRE((conflictCall != nullptr && ParamAs<std::uint32_t>(conflictCall->params[1]) == 12), "rename mutation should use fallback world");
    BAHAMUT_REQUIRE((updateCall != nullptr && ParamAs<std::string>(updateCall->params[0]) == "Aldric Prime"), "rename mutation should use packet name");

    bahamut::protocol::ByteReader reader(result.packets[0].payload);
    BAHAMUT_REQUIRE(reader.ReadBytes(0x10).has_value(), "rename response should include its header");
    std::optional<std::uint32_t> pid   = reader.ReadUInt32();
    std::optional<std::uint32_t> cid   = reader.ReadUInt32();
    std::optional<std::uint8_t>  slot  = reader.ReadUInt8();
    std::optional<std::uint8_t>  flags = reader.ReadUInt8();
    BAHAMUT_REQUIRE((pid == bahamut::protocol::lobby::CharacterSlotKey(3) && slot == 3 && flags == 0), "rename response should name the list record of the request slot");
    BAHAMUT_REQUIRE(cid == 0x100, "rename response should carry character id 0x100");
}

TEST_CASE("The delete character mutation uses the delete contract", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    RegisterDeleteCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandDelete);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "delete setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "delete character modify subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "delete mutation should route");
    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "delete mutation should expose result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->Succeeded(), "delete mutation should succeed");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "delete mutation should emit one response packet");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "delete mutation should emit CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kDeleteCharacterSql) == 1, "delete mutation should call repository delete");

    const KeyedFakeDatabase::RecordedCall* deleteCall = FindCall(fake.db.calls, bahamut::lobby::kDeleteCharacterSql);

    const KeyedFakeDatabase::RecordedCall* lockCall = FindCall(fake.db.calls, bahamut::lobby::kLockOwnedCharacterSql);

    std::size_t dependentCalls = 0;
    for (const std::string_view sql : bahamut::lobby::kDeleteCharacterDependentSql)
    {
        dependentCalls += CountCalls(fake.db.calls, sql);
    }

    BAHAMUT_REQUIRE((lockCall != nullptr && ParamAs<std::uint32_t>(lockCall->params[2]) == 42), "delete mutation should lock the character scoped to the authenticated user");
    BAHAMUT_REQUIRE(dependentCalls == std::size(bahamut::lobby::kDeleteCharacterDependentSql), "delete mutation should run every dependent delete once");

    BAHAMUT_REQUIRE((deleteCall != nullptr && ParamAs<std::uint32_t>(deleteCall->params[2]) == 42), "delete mutation should scope to the authenticated user");
    BAHAMUT_REQUIRE((deleteCall != nullptr && ParamAs<std::uint32_t>(deleteCall->params[0]) == 0x100), "delete mutation should use packet character id");
    BAHAMUT_REQUIRE((deleteCall != nullptr && ParamAs<std::string>(deleteCall->params[1]) == "Aldric Prime"), "delete mutation should use packet name");

    bahamut::protocol::ByteReader reader(result.packets[0].payload);
    BAHAMUT_REQUIRE(reader.ReadBytes(0x10).has_value(), "delete response should include its header");
    std::optional<std::uint32_t> pid   = reader.ReadUInt32();
    std::optional<std::uint32_t> cid   = reader.ReadUInt32();
    std::optional<std::uint8_t>  slot  = reader.ReadUInt8();
    std::optional<std::uint8_t>  flags = reader.ReadUInt8();
    BAHAMUT_REQUIRE((pid == bahamut::protocol::lobby::CharacterSlotKey(3) && slot == 3 && flags == 0), "delete response should name the list record of the request slot");
    BAHAMUT_REQUIRE(cid == 0, "delete response should carry character id 0");
}

TEST_CASE("Rename and delete ignore the world of an unfinished reservation", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);

    for (const std::uint8_t command : { bahamut::protocol::lobby::kCharacterModifyCommandRename, bahamut::protocol::lobby::kCharacterModifyCommandDelete })
    {
        ScopedKeyedFakeDatabase fake;
        RegisterActiveSession(fake.db, 42);
        RegisterCharacterModifyWorld(fake.db);
        RegisterReserveCharacterSuccess(fake.db);
        RegisterCharacterModifyCharacterWorld(fake.db, 0x100, 12, "Aldric Prime");
        RegisterRenameCharacterSuccess(fake.db);
        RegisterDeleteCharacterSuccess(fake.db);

        bahamut::lobby::LobbyClientSession          session;
        std::optional<bahamut::protocol::SubPacket> reserve =
            MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
        std::optional<bahamut::protocol::SubPacket> modify = MakeCharacterModifySubPacket(command, 0x100, 0);
        BAHAMUT_REQUIRE((AcknowledgeSession(session) && reserve.has_value() && modify.has_value()), "stale reservation setup should build");
        BAHAMUT_REQUIRE(session.ApplyPacket(*reserve, 44).Succeeded(), "reserve before modify should succeed");
        BAHAMUT_REQUIRE(session.Context().pendingCharacterWorldId == 9, "reserve should leave a pending world");

        fake.db.calls.clear();
        RegisterCharacterModifyWorld(fake.db, 12, "Limberry");
        bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*modify, 45);

        BAHAMUT_REQUIRE((result.Succeeded() && result.characterModifyMutation.has_value() && result.characterModifyMutation->Succeeded()), "modify after reserve should succeed");

        const KeyedFakeDatabase::RecordedCall* characterWorldCall = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeCharacterWorldSql);
        const KeyedFakeDatabase::RecordedCall* worldCall          = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql);
        BAHAMUT_REQUIRE((characterWorldCall != nullptr && ParamAs<std::uint32_t>(characterWorldCall->params[0]) == 0x100), "modify should query the world of the requested character");
        BAHAMUT_REQUIRE((worldCall != nullptr && ParamAs<std::uint32_t>(worldCall->params[0]) == 12), "modify should look up the world of the character");
        BAHAMUT_REQUIRE(result.characterModifyMutation->worldName == "Limberry", "modify response should name the world of the character");

        if (command == bahamut::protocol::lobby::kCharacterModifyCommandRename)
        {
            const KeyedFakeDatabase::RecordedCall* conflictCall = FindCall(fake.db.calls, bahamut::lobby::kFindRenameCharacterNameConflictSql);
            BAHAMUT_REQUIRE((conflictCall != nullptr && ParamAs<std::uint32_t>(conflictCall->params[1]) == 12), "rename should check name conflicts on the world of the character");
        }
    }
}

TEST_CASE("A retainer rename emits a no-mutation chara creator response", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "retainer rename setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "retainer rename character modify subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "retainer rename no-mutation branch should route");
    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "retainer rename should expose no-mutation result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->Succeeded(), "retainer rename no-mutation result should be successful");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "retainer rename should emit the shared CharaCreator response");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "retainer rename should emit CharaCreator");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kFindReserveCharacterNameConflictSql) == nullptr, "retainer rename should not reserve");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kRenameCharacterSql) == nullptr, "retainer rename should not rename");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kDeleteCharacterSql) == nullptr, "retainer rename should not delete");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == nullptr, "retainer rename should not make");

    bahamut::protocol::ByteReader reader(result.packets[0].payload);
    std::optional<std::uint64_t>  sequence = reader.ReadUInt64();
    std::optional<std::uint8_t>   status0  = reader.ReadUInt8();
    std::optional<std::uint8_t>   status1  = reader.ReadUInt8();
    std::optional<std::uint16_t>  command  = reader.ReadUInt16();
    std::optional<std::uint32_t>  reserved = reader.ReadUInt32();
    std::optional<std::uint32_t>  pid      = reader.ReadUInt32();
    std::optional<std::uint32_t>  cid      = reader.ReadUInt32();

    const KeyedFakeDatabase::RecordedCall* worldCall = FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql);

    BAHAMUT_REQUIRE((worldCall != nullptr && CountCalls(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == 1 && ParamAs<std::uint32_t>(worldCall->params[0]) == 9), "retainer rename should still resolve the requested world");
    BAHAMUT_REQUIRE(result.characterModifyMutation->name == "Aldric Prime", "retainer rename should preserve packet name for response");
    BAHAMUT_REQUIRE(result.characterModifyMutation->worldName == "Rabanastre", "retainer rename should preserve resolved world name for response");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "retainer rename response should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "retainer rename response should preserve CharaCreator status bytes");
    BAHAMUT_REQUIRE(command == bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer, "retainer rename response should use command 0x06");
    BAHAMUT_REQUIRE((reserved == 0 && pid == 0 && cid == 0), "retainer rename response should use no-mutation zero ids");
}

TEST_CASE("A retainer rename before a session is rejected", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer);

    BAHAMUT_REQUIRE(subPacket.has_value(), "unauthenticated retainer rename subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unauthenticated retainer rename should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "unauthenticated retainer rename should report missing session");
    BAHAMUT_REQUIRE(!result.characterModifyCommand.has_value(), "unauthenticated retainer rename should not expose command");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "unauthenticated retainer rename should not query character repository");
}

TEST_CASE("A malformed retainer rename is rejected after a session", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandRenameRetainer);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "malformed retainer rename setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "malformed retainer rename subpacket should build");

    subPacket->payload.resize(bahamut::protocol::lobby::kCharacterModifyPacketPayloadSize - 1);

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(!result.Succeeded(), "malformed retainer rename should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::InvalidPacket, "malformed retainer rename should report invalid packet");
    BAHAMUT_REQUIRE(result.parseError == bahamut::protocol::PacketParseError::Incomplete, "malformed retainer rename should preserve parser error");
    BAHAMUT_REQUIRE(!result.characterModifyCommand.has_value(), "malformed retainer rename should not expose command");
    BAHAMUT_REQUIRE(!result.characterModifyMutation.has_value(), "malformed retainer rename should not expose mutation result");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == nullptr, "malformed retainer rename should not query character repository");
}

TEST_CASE("Make character requires a pending reservation", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    constexpr std::string_view kEncodedCharaInfo =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0,
        0,
        kEncodedCharaInfo);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "make without reservation setup should acknowledge session");
    BAHAMUT_REQUIRE(subPacket.has_value(), "make without reservation subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 44);

    BAHAMUT_REQUIRE(result.Succeeded(), "make without reservation should still route");
    BAHAMUT_REQUIRE(result.characterModifyMutation.has_value(), "make without reservation should expose mutation result");
    BAHAMUT_REQUIRE(result.characterModifyMutation->error == bahamut::lobby::LobbyCharaMakeMutationError::MissingReservation, "make without reservation should report a named missing-reservation error");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == nullptr, "make without reservation should not write repository rows");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kGetCharaMakeWorldSql) == nullptr, "make without reservation should stop before world lookup");
    BAHAMUT_REQUIRE(result.packets.empty(), "make without reservation should not emit CharaCreator");
}

TEST_CASE("Make character uses the pending reservation context", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    constexpr std::string_view kEncodedCharaInfo =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);
    RegisterMakeCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> reserveSubPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    std::optional<bahamut::protocol::SubPacket> makeSubPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0,
        0,
        kEncodedCharaInfo);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "make context setup should acknowledge session");
    BAHAMUT_REQUIRE(reserveSubPacket.has_value(), "reserve setup subpacket should build");
    BAHAMUT_REQUIRE(makeSubPacket.has_value(), "make context subpacket should build");

    bahamut::lobby::LobbyClientSessionResult reserveResult =
        session.ApplyPacket(*reserveSubPacket, 44);
    BAHAMUT_REQUIRE(reserveResult.Succeeded(), "reserve before make should succeed");

    bahamut::lobby::LobbyClientSessionResult makeResult =
        session.ApplyPacket(*makeSubPacket, 45);

    BAHAMUT_REQUIRE(makeResult.Succeeded(), "make with reservation should route");
    BAHAMUT_REQUIRE(makeResult.characterModifyMutation.has_value(), "make with reservation should expose mutation result");
    BAHAMUT_REQUIRE(makeResult.characterModifyMutation->Succeeded(), "make with reservation should produce a successful mutation");
    BAHAMUT_REQUIRE(makeResult.packets.size() == 1, "make with reservation should emit one response packet");
    BAHAMUT_REQUIRE(makeResult.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "make with reservation should emit CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == 1, "make with reservation should write through repository contract");

    const KeyedFakeDatabase::RecordedCall* coreCall          = FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql);
    const KeyedFakeDatabase::RecordedCall* appearanceCall    = FindCall(fake.db.calls, bahamut::lobby::kInsertMakeCharacterAppearanceSql);
    const KeyedFakeDatabase::RecordedCall* parameterSaveCall = FindCall(fake.db.calls, bahamut::lobby::kInsertMakeCharacterParameterSaveSql);

    bahamut::protocol::ByteReader reader(makeResult.packets[0].payload);
    std::optional<std::uint64_t>  sequence = reader.ReadUInt64();
    std::optional<std::uint8_t>   status0  = reader.ReadUInt8();
    std::optional<std::uint8_t>   status1  = reader.ReadUInt8();
    std::optional<std::uint16_t>  command  = reader.ReadUInt16();
    std::optional<std::uint32_t>  reserved = reader.ReadUInt32();
    std::optional<std::uint32_t>  pid      = reader.ReadUInt32();
    std::optional<std::uint32_t>  cid      = reader.ReadUInt32();
    std::optional<std::uint8_t>   slot     = reader.ReadUInt8();

    BAHAMUT_REQUIRE((coreCall != nullptr && ParamAs<std::uint32_t>(coreCall->params[10]) == 42), "make should use current user id");
    BAHAMUT_REQUIRE((coreCall != nullptr && ParamAs<std::uint32_t>(coreCall->params[11]) == 0x200), "make should use pending reserved character id");
    BAHAMUT_REQUIRE((parameterSaveCall != nullptr && ParamAs<std::uint32_t>(parameterSaveCall->params[1]) == 23), "make should decode current class");
    BAHAMUT_REQUIRE((coreCall != nullptr && ParamAs<std::uint16_t>(coreCall->params[0]) == 166), "make should apply initial town zone");
    BAHAMUT_REQUIRE((appearanceCall != nullptr && ParamAs<std::uint32_t>(appearanceCall->params[19]) == 347079700), "make should apply initial class weapon");
    BAHAMUT_REQUIRE((appearanceCall != nullptr && ParamAs<std::uint32_t>(appearanceCall->params[22]) == 4448), "make should apply initial equipment body");
    BAHAMUT_REQUIRE(makeResult.characterModifyMutation->cid == 0x200, "make mutation should preserve pending cid for later response");
    BAHAMUT_REQUIRE(makeResult.characterModifyMutation->name == "Aldric Prime", "make mutation should preserve pending name for response");
    BAHAMUT_REQUIRE(sequence == 0x0102030405060708ULL, "make response should preserve sequence");
    BAHAMUT_REQUIRE((status0 == 1 && status1 == 1), "make response should preserve CharaCreator status bytes");
    BAHAMUT_REQUIRE(command == bahamut::protocol::lobby::kCharacterModifyCommandMake, "make response should use command 0x02");
    BAHAMUT_REQUIRE((reserved == 0 && pid == bahamut::protocol::lobby::CharacterSlotKey(3) && slot == 3), "make response should name the list record of the request slot");
    BAHAMUT_REQUIRE(cid == 0x200, "make response should use reserved character id");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterId == 0, "make success should clear pending character id");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterWorldId == 0, "make success should clear pending world id");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterName.empty(), "make success should clear pending name");
}

TEST_CASE("Make character resumes the reservation on a new connection", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    constexpr std::string_view kEncodedCharaInfo =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);
    RegisterMakeCharacterSuccess(fake.db);
    RegisterReservedCharacter(fake.db, { Row{ static_cast<std::int64_t>(0x200), static_cast<std::int64_t>(3), static_cast<std::int64_t>(9), std::string("Aldric Prime") } });

    bahamut::lobby::LobbyClientSession          firstSession;
    bahamut::lobby::LobbyClientSession          secondSession;
    std::optional<bahamut::protocol::SubPacket> reserve =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    std::optional<bahamut::protocol::SubPacket> make = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0x200,
        0,
        kEncodedCharaInfo,
        "");

    BAHAMUT_REQUIRE(AcknowledgeSession(firstSession), "resume setup should acknowledge the first session");
    BAHAMUT_REQUIRE((reserve.has_value() && make.has_value()), "resume subpackets should build");
    BAHAMUT_REQUIRE(firstSession.ApplyPacket(*reserve, 44).Succeeded(), "reserve on the first session should succeed");
    BAHAMUT_REQUIRE(AcknowledgeSession(secondSession), "resume setup should acknowledge the second session");

    bahamut::lobby::LobbyClientSessionResult result = secondSession.ApplyPacket(*make, 45);

    BAHAMUT_REQUIRE((result.characterModifyMutation.has_value() && result.characterModifyMutation->Succeeded()), "resumed make should succeed");
    BAHAMUT_REQUIRE(result.characterModifyMutation->cid == 0x200, "resumed make should report the reserved id");
    BAHAMUT_REQUIRE(result.characterModifyMutation->name == "Aldric Prime", "resumed make should report the stored name");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "resumed make should emit one response packet");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::CharaCreator), "resumed make should emit CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == 1, "resumed make should write once");

    const KeyedFakeDatabase::RecordedCall* lookup = FindCall(fake.db.calls, bahamut::lobby::kGetReservedCharacterByIdSql);
    const KeyedFakeDatabase::RecordedCall* core   = FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql);
    BAHAMUT_REQUIRE((lookup != nullptr && ParamAs<std::uint32_t>(lookup->params[0]) == 0x200 && ParamAs<std::uint32_t>(lookup->params[1]) == 42), "lookup should bind the character and account");
    BAHAMUT_REQUIRE((core != nullptr && ParamAs<std::uint32_t>(core->params[10]) == 42 && ParamAs<std::uint32_t>(core->params[11]) == 0x200), "core write should bind the account and reserved id");
    BAHAMUT_REQUIRE((secondSession.Context().pendingCharacterId == 0 && secondSession.Context().pendingCharacterWorldId == 0 && secondSession.Context().pendingCharacterName.empty()), "resumed make should clear the pending reservation");
}

TEST_CASE("Make character cannot resume a row the account has not reserved", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterReservedCharacter(fake.db, {});

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> make = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0x200,
        0);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "refused resume setup should acknowledge session");
    BAHAMUT_REQUIRE(make.has_value(), "refused resume subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*make, 44);

    BAHAMUT_REQUIRE((result.characterModifyMutation.has_value() && result.characterModifyMutation->error == bahamut::lobby::LobbyCharaMakeMutationError::MissingReservation), "refused resume should report a missing reservation");
    BAHAMUT_REQUIRE(result.packets.empty(), "refused resume should not reply");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == nullptr, "refused resume should not write");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterId == 0, "refused resume should hold no reservation");

    const KeyedFakeDatabase::RecordedCall* lookup = FindCall(fake.db.calls, bahamut::lobby::kGetReservedCharacterByIdSql);
    BAHAMUT_REQUIRE((lookup != nullptr && ParamAs<std::uint32_t>(lookup->params[1]) == 42), "lookup should bind the authenticated account");
}

TEST_CASE("Make character resume needs an authenticated session", "[lobby][lobby-client-session]")
{
    ScopedKeyedFakeDatabase fake;

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> make = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0x200,
        0);

    BAHAMUT_REQUIRE(make.has_value(), "unauthenticated make subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*make, 44);

    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "unauthenticated make should be refused");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "unauthenticated make should not query");
}

TEST_CASE("A failed reservation lookup does not emit a chara creator response", "[lobby][lobby-client-session]")
{
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    fake.db.onFailure(std::string(bahamut::lobby::kGetReservedCharacterByIdSql), 0);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> make = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0x200,
        0);

    BAHAMUT_REQUIRE((AcknowledgeSession(session) && make.has_value()), "lookup failure setup should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*make, 44);

    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::QueryFailed, "failed lookup should report query failure");
    BAHAMUT_REQUIRE(result.packets.empty(), "failed lookup should not reply");
    BAHAMUT_REQUIRE(FindCall(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == nullptr, "failed lookup should not write");
}

TEST_CASE("A failed make character does not emit a chara creator response", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    constexpr std::string_view kEncodedCharaInfo =
        "wAQAAOonIyMMUDQSBQYHCAndzLuqCgELDA0CA1YERDMiEXgGqwkODAYVFwBAMCAQgHBgUMCwoJAAAAAAAAAAAAAAAAAAAAAAAg==";

    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);
    fake.db.onFailure(std::string(bahamut::lobby::kMakeCharacterCoreSql), 0);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> reserveSubPacket =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    std::optional<bahamut::protocol::SubPacket> makeSubPacket = MakeCharacterModifySubPacket(
        bahamut::protocol::lobby::kCharacterModifyCommandMake,
        0,
        0,
        kEncodedCharaInfo);

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "make failure setup should acknowledge session");
    BAHAMUT_REQUIRE(reserveSubPacket.has_value(), "make failure reserve subpacket should build");
    BAHAMUT_REQUIRE(makeSubPacket.has_value(), "make failure subpacket should build");

    bahamut::lobby::LobbyClientSessionResult reserveResult =
        session.ApplyPacket(*reserveSubPacket, 44);
    BAHAMUT_REQUIRE(reserveResult.Succeeded(), "reserve before make failure should succeed");

    bahamut::lobby::LobbyClientSessionResult makeResult =
        session.ApplyPacket(*makeSubPacket, 45);

    BAHAMUT_REQUIRE(!makeResult.Succeeded(), "failed make should not succeed");
    BAHAMUT_REQUIRE(makeResult.error == bahamut::lobby::LobbyError::QueryFailed, "failed make should report query failure");
    BAHAMUT_REQUIRE((makeResult.characterModifyMutation.has_value() && makeResult.characterModifyMutation->error == bahamut::lobby::LobbyCharaMakeMutationError::QueryFailed), "failed make should preserve explicit mutation query failure");
    BAHAMUT_REQUIRE(makeResult.packets.empty(), "failed make should not emit CharaCreator");
    BAHAMUT_REQUIRE(CountCalls(fake.db.calls, bahamut::lobby::kMakeCharacterCoreSql) == 1, "failed make should stop at repository failure");
}

TEST_CASE("Character modify save failures do not emit a chara creator response", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterCharacterModifyWorld(fake.db);
    fake.db.onFailure(std::string(bahamut::lobby::kFindReserveCharacterNameConflictSql), 0);
    fake.db.onFailure(std::string(bahamut::lobby::kFindRenameCharacterNameConflictSql), 0);
    fake.db.onFailure(std::string(bahamut::lobby::kLockOwnedCharacterSql), 0);

    bahamut::lobby::LobbyClientSession          reserveSession;
    std::optional<bahamut::protocol::SubPacket> reserve =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    BAHAMUT_REQUIRE((AcknowledgeSession(reserveSession) && reserve.has_value()), "reserve failure setup should build");

    bahamut::lobby::LobbyClientSessionResult reserveResult =
        reserveSession.ApplyPacket(*reserve, 45);

    bahamut::lobby::LobbyClientSession          renameSession;
    std::optional<bahamut::protocol::SubPacket> rename =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandRename);
    BAHAMUT_REQUIRE((AcknowledgeSession(renameSession) && rename.has_value()), "rename failure setup should build");

    bahamut::lobby::LobbyClientSessionResult renameResult =
        renameSession.ApplyPacket(*rename, 46);

    bahamut::lobby::LobbyClientSession          deleteSession;
    std::optional<bahamut::protocol::SubPacket> deletion =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandDelete);
    BAHAMUT_REQUIRE((AcknowledgeSession(deleteSession) && deletion.has_value()), "delete failure setup should build");

    bahamut::lobby::LobbyClientSessionResult deleteResult =
        deleteSession.ApplyPacket(*deletion, 47);

    BAHAMUT_REQUIRE(!reserveResult.Succeeded(), "failed reserve should not succeed");
    BAHAMUT_REQUIRE(reserveResult.error == bahamut::lobby::LobbyError::QueryFailed, "failed reserve should report query failure");
    BAHAMUT_REQUIRE(reserveResult.packets.empty(), "failed reserve should not emit CharaCreator");
    BAHAMUT_REQUIRE(!renameResult.Succeeded(), "failed rename should not succeed");
    BAHAMUT_REQUIRE(renameResult.error == bahamut::lobby::LobbyError::QueryFailed, "failed rename should report query failure");
    BAHAMUT_REQUIRE(renameResult.packets.empty(), "failed rename should not emit CharaCreator");
    BAHAMUT_REQUIRE(!deleteResult.Succeeded(), "failed delete should not succeed");
    BAHAMUT_REQUIRE(deleteResult.error == bahamut::lobby::LobbyError::QueryFailed, "failed delete should report query failure");
    BAHAMUT_REQUIRE(deleteResult.packets.empty(), "failed delete should not emit CharaCreator");
}

TEST_CASE("Get characters before a session is rejected", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase                     fake;
    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeGetCharactersSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "unauthenticated get characters subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unauthenticated get characters should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "unauthenticated get characters should report missing session");
    BAHAMUT_REQUIRE(!session.Context().IsAuthenticated(), "unauthenticated get characters should not authenticate context");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "unauthenticated get characters should not query data repository");
}

TEST_CASE("An expired session does not authenticate the lobby context", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterMissingOrExpiredSession(fake.db);

    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket = MakeSessionSubPacket();

    BAHAMUT_REQUIRE(subPacket.has_value(), "expired session subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result =
        session.ApplyPacket(*subPacket, 99);

    BAHAMUT_REQUIRE(result.Succeeded(), "expired session should succeed with client error");
    BAHAMUT_REQUIRE(result.packets.size() == 1, "expired session should emit one error packet");

    BAHAMUT_REQUIRE(result.action == bahamut::lobby::LobbyClientSessionAction::SessionRejected, "expired session should report rejected session");
    BAHAMUT_REQUIRE(result.packets[0].GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error), "expired session should send error packet");
    BAHAMUT_REQUIRE(!session.Context().IsAuthenticated(), "expired session should not authenticate context");
}

TEST_CASE("A rejected reauthentication drops the principal and reservation", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterLobbyDataQueries(fake.db);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession session;

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "reauth setup should acknowledge session");

    std::optional<bahamut::protocol::SubPacket> reserve =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    BAHAMUT_REQUIRE(reserve.has_value(), "reauth reserve subpacket should build");
    bahamut::lobby::LobbyClientSessionResult reserved = session.ApplyPacket(*reserve, 44);
    BAHAMUT_REQUIRE(reserved.Succeeded(), "reauth setup reserve should succeed");
    BAHAMUT_REQUIRE(session.Context().pendingCharacterId == 0x200, "reauth setup should hold a pending reservation");

    RegisterMissingOrExpiredSession(fake.db);
    std::optional<bahamut::protocol::SubPacket> reauth = MakeSessionSubPacket("expired-session-token");
    BAHAMUT_REQUIRE(reauth.has_value(), "reauth session subpacket should build");
    bahamut::lobby::LobbyClientSessionResult rejected = session.ApplyPacket(*reauth, 100);

    BAHAMUT_REQUIRE(rejected.action == bahamut::lobby::LobbyClientSessionAction::SessionRejected, "reauth should be rejected");
    BAHAMUT_REQUIRE(!session.Context().IsAuthenticated(), "rejected reauth should drop the principal");
    BAHAMUT_REQUIRE(session.Context().currentSessionToken.empty(), "rejected reauth should drop the session token");
    BAHAMUT_REQUIRE((session.Context().pendingCharacterId == 0 && session.Context().pendingCharacterWorldId == 0 && session.Context().pendingCharacterName.empty()), "rejected reauth should clear reservation authority");

    fake.db.calls.clear();

    std::optional<bahamut::protocol::SubPacket> list = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(list.has_value(), "reauth get characters subpacket should build");
    bahamut::lobby::LobbyClientSessionResult listResult = session.ApplyPacket(*list, 101);
    BAHAMUT_REQUIRE(listResult.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "get characters after rejected reauth should be refused");

    bahamut::lobby::LobbyClientSessionResult modifyResult = session.ApplyPacket(*reserve, 102);
    BAHAMUT_REQUIRE(modifyResult.error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "mutation after rejected reauth should be refused");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "refused requests should not query data after rejected reauth");
}

TEST_CASE("A malformed reauthentication drops the principal and reservation", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase fake;
    RegisterActiveSession(fake.db, 42);
    RegisterLobbyDataQueries(fake.db);
    RegisterCharacterModifyWorld(fake.db);
    RegisterReserveCharacterSuccess(fake.db);

    bahamut::lobby::LobbyClientSession session;

    BAHAMUT_REQUIRE(AcknowledgeSession(session), "malformed reauth setup should acknowledge session");

    std::optional<bahamut::protocol::SubPacket> reserve =
        MakeCharacterModifySubPacket(bahamut::protocol::lobby::kCharacterModifyCommandReserve);
    BAHAMUT_REQUIRE(reserve.has_value(), "malformed reauth reserve subpacket should build");
    BAHAMUT_REQUIRE(session.ApplyPacket(*reserve, 44).Succeeded(), "malformed reauth setup reserve should succeed");

    std::optional<bahamut::protocol::SubPacket> reauth = MakeSessionSubPacket();
    BAHAMUT_REQUIRE(reauth.has_value(), "malformed reauth session subpacket should build");
    reauth->payload.resize(8);
    bahamut::lobby::LobbyClientSessionResult failed = session.ApplyPacket(*reauth, 100);

    BAHAMUT_REQUIRE(failed.error != bahamut::lobby::LobbyError::None, "truncated session packet should fail");
    BAHAMUT_REQUIRE(!session.Context().IsAuthenticated(), "failed reauth should drop the principal");
    BAHAMUT_REQUIRE((session.Context().pendingCharacterId == 0 && session.Context().pendingCharacterName.empty()), "failed reauth should clear reservation authority");

    fake.db.calls.clear();
    std::optional<bahamut::protocol::SubPacket> list = MakeGetCharactersSubPacket();
    BAHAMUT_REQUIRE(list.has_value(), "malformed reauth get characters subpacket should build");
    BAHAMUT_REQUIRE(session.ApplyPacket(*list, 101).error == bahamut::lobby::LobbyError::MissingAuthenticatedSession, "get characters after failed reauth should be refused");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "refused request should not query data after failed reauth");
}

TEST_CASE("The lobby client session rejects an unsupported packet", "[lobby][lobby-client-session]")
{
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedKeyedFakeDatabase                     fake;
    bahamut::lobby::LobbyClientSession          session;
    std::optional<bahamut::protocol::SubPacket> subPacket =
        bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::LobbyOpcode::Error),
            0,
            {});

    BAHAMUT_REQUIRE(subPacket.has_value(), "unsupported lobby subpacket should build");

    bahamut::lobby::LobbyClientSessionResult result = session.ApplyPacket(*subPacket);

    BAHAMUT_REQUIRE(!result.Succeeded(), "unsupported packet should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyError::UnsupportedPacket, "unsupported packet should report unsupported");
    BAHAMUT_REQUIRE(result.packets.empty(), "unsupported packet should not build response packets");
}

} // namespace
