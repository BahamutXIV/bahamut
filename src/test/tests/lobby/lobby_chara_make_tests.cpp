#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include "character/chara_make_handler.h"
#include "common/db/fake_database.h"
#include "fixtures/log_capture.h"
#include "harness/require.h"
#include "settings.h"
#include "social/linkshell_rank.h"

namespace
{

using bahamut::db::BoundValue;
using bahamut::db::testing::Cell;
using bahamut::db::testing::FakeDatabase;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

struct ScopedCharacterGmLevelSettingReset
{
    explicit ScopedCharacterGmLevelSettingReset(bool enabled)
    {
        bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", enabled);
    }

    ~ScopedCharacterGmLevelSettingReset()
    {
        bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    }
};

struct ScopedSharedLinkshellSetting
{
    explicit ScopedSharedLinkshellSetting(bool enabled)
    {
        bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", enabled);
        bahamut::settings::Set("lobby.SHARED_LINKSHELL_KEY", std::string("bahamut-community"));
        bahamut::settings::Set("lobby.SHARED_LINKSHELL_NAME", std::string("Bahamut"));
    }

    ~ScopedSharedLinkshellSetting()
    {
        bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    }
};

void EnqueueTransactionControl(ScopedFakeDatabase& fake)
{
    fake.db.enqueueUpdate(0);
}

// The logger is asynchronous, so the captured text is read only after
// ShutdownLog flushes it.
std::string CaptureLog(const std::function<void()>& action)
{
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    std::error_code             errorCode;
    const std::filesystem::path logDir = std::filesystem::temp_directory_path() / "bahamut_lobby_chara_make_tests";
    std::filesystem::create_directories(logDir, errorCode);
    bahamut::common::InitializeLog("lobbycharamaketests", (logDir / "lobby-chara-make-tests.log").string());

    std::optional<bahamut::test::LogCapture> capture;
    capture.emplace();
    action();
    bahamut::common::ShutdownLog();
    std::string text = capture->Text();
    capture.reset();
    return text;
}

bahamut::protocol::lobby::CharaInfo MakeCharaInfo()
{
    bahamut::protocol::lobby::CharaInfo charaInfo;
    charaInfo.tribe                           = 12;
    charaInfo.initialTown                     = 2;
    charaInfo.currentClass                    = 23;
    charaInfo.zoneId                          = 166;
    charaInfo.x                               = 369.543F;
    charaInfo.y                               = 4.210F;
    charaInfo.z                               = -706.107F;
    charaInfo.rot                             = -1.267F;
    charaInfo.guardian                        = 15;
    charaInfo.birthMonth                      = 6;
    charaInfo.birthDay                        = 21;
    charaInfo.appearance.size                 = 80;
    charaInfo.appearance.voice                = 14;
    charaInfo.appearance.skinColor            = 0x0678;
    charaInfo.appearance.hairStyle            = 0x1234;
    charaInfo.appearance.hairColor            = 0x0456;
    charaInfo.appearance.hairHighlightColor   = 5;
    charaInfo.appearance.hairVariation        = 6;
    charaInfo.appearance.eyeColor             = 0x09AB;
    charaInfo.appearance.faceType             = 7;
    charaInfo.appearance.faceEyebrows         = 10;
    charaInfo.appearance.faceEyeShape         = 11;
    charaInfo.appearance.faceIrisSize         = 1;
    charaInfo.appearance.faceNose             = 12;
    charaInfo.appearance.faceMouth            = 2;
    charaInfo.appearance.faceFeatures         = 13;
    charaInfo.appearance.ears                 = 3;
    charaInfo.appearance.characteristics      = 8;
    charaInfo.appearance.characteristicsColor = 9;
    charaInfo.weapon1                         = 347079700;
    charaInfo.weapon2                         = 0;
    charaInfo.head                            = 0;
    charaInfo.body                            = 4448;
    charaInfo.hands                           = 1024;
    charaInfo.legs                            = 2240;
    charaInfo.feet                            = 4416;
    charaInfo.belt                            = 4096;
    return charaInfo;
}

void EnqueueSuccessfulBaseWrites(ScopedFakeDatabase& fake)
{
    fake.db.enqueueUpdate(1); // core
    fake.db.enqueueUpdate(1); // appearance
    fake.db.enqueueUpdate(1); // class level
    fake.db.enqueueUpdate(1); // class exp
    fake.db.enqueueUpdate(1); // parameter save
}

void ExpectMakeCharacterRollback(
    ScopedFakeDatabase&                      fake,
    std::size_t                              expectedCalls,
    bahamut::lobby::LobbyCharaMakeQueryError expectedError)
{
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(!result.Succeeded(), "make-character failure should not succeed");
    BAHAMUT_REQUIRE(result.error == expectedError, "make-character failure should report the expected error");
    BAHAMUT_REQUIRE(fake.db.calls.size() == expectedCalls, "make-character failure should stop at the expected call count");
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "make-character failure should begin a transaction");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "make-character failure should roll back");
}

TEST_CASE("Chara make world lookup maps the server row to a world name", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id", "name", "is_active" }, { Row{ static_cast<std::int64_t>(9), std::string("Rabanastre"), static_cast<std::int64_t>(1) } });

    bahamut::lobby::LobbyCharaMakeWorldResult result = bahamut::lobby::GetWorld(9);

    BAHAMUT_REQUIRE(result.Succeeded(), "character modify world query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "world query should run once");

    const FakeDatabase::RecordedCall& query   = fake.db.calls[0];
    const std::uint32_t               worldId = ParamAs<std::uint32_t>(query.params[0]);

    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetCharaMakeWorldSql, "world query should use server lookup SQL");
    BAHAMUT_REQUIRE(query.params.size() == 1, "world query should bind one parameter");
    BAHAMUT_REQUIRE(worldId == 9, "world query should bind world id");
    BAHAMUT_REQUIRE(result.world.id == 9, "world query should map id");
    BAHAMUT_REQUIRE(result.world.name == "Rabanastre", "world query should map name");
    BAHAMUT_REQUIRE(result.world.isActive, "world query should map active flag");
}

TEST_CASE("Chara make character world lookup maps the character row to a world name", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id", "server_id", "name" }, { Row{ static_cast<std::int64_t>(100), static_cast<std::int64_t>(9), std::string("Aldric") } });

    bahamut::lobby::LobbyCharaMakeCharacterResult result = bahamut::lobby::GetCharacterWorld(100);

    BAHAMUT_REQUIRE(result.Succeeded(), "character world query should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "character world query should run once");

    const FakeDatabase::RecordedCall& query       = fake.db.calls[0];
    const std::uint32_t               characterId = ParamAs<std::uint32_t>(query.params[0]);

    BAHAMUT_REQUIRE(query.query == bahamut::lobby::kGetCharaMakeCharacterWorldSql, "character world query should use character lookup SQL");
    BAHAMUT_REQUIRE(query.params.size() == 1, "character world query should bind one parameter");
    BAHAMUT_REQUIRE(characterId == 100, "character world query should bind character id");
    BAHAMUT_REQUIRE(result.character.serverId == 9, "character world query should map server id");
    BAHAMUT_REQUIRE(result.character.name == "Aldric", "character world query should map name");
}

TEST_CASE("Reserving a character inserts a new reservation", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);                                             // START TRANSACTION
    fake.db.enqueueSelect({ "id" }, {});                                         // name conflict: none
    fake.db.enqueueSelect({ "id" }, {});                                         // existing reservation: none
    fake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } }); // character count
    fake.db.enqueueUpdate(1);                                                    // insert
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(777) } });  // last insert id
    EnqueueTransactionControl(fake);                                             // COMMIT

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(result.Succeeded(), "new character reservation should succeed");
    BAHAMUT_REQUIRE(result.characterId == 777, "new reservation should return last insert id");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 7, "reserve should run start, conflict, existing, count, insert, last-id, commit");
    BAHAMUT_REQUIRE((fake.db.calls.front().query == "START TRANSACTION" && fake.db.calls.back().query == "COMMIT"), "reserve insert should commit one transaction");

    const FakeDatabase::RecordedCall& conflict = fake.db.calls[1];
    const FakeDatabase::RecordedCall& count    = fake.db.calls[3];
    const FakeDatabase::RecordedCall& insert   = fake.db.calls[4];

    BAHAMUT_REQUIRE(conflict.query == bahamut::lobby::kFindReserveCharacterNameConflictSql, "reserve should use name-conflict SQL");
    BAHAMUT_REQUIRE(count.query == bahamut::lobby::kCountUserCharactersSql, "reserve should count the account's characters before inserting");
    BAHAMUT_REQUIRE((count.params.size() == 1 && ParamAs<std::uint32_t>(count.params[0]) == 42), "reserve count should bind the user id");
    BAHAMUT_REQUIRE(insert.query == bahamut::lobby::kInsertReservedCharacterSql, "reserve should use insert SQL");
    BAHAMUT_REQUIRE(insert.params.size() == 4, "reserve insert should bind four values");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(insert.params[0]) == 42, "reserve insert should bind user id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(insert.params[1]) == 3, "reserve insert should bind slot");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(insert.params[2]) == 9, "reserve insert should bind server id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(insert.params[3]) == "Aldric", "reserve insert should bind name");
    BAHAMUT_REQUIRE(fake.db.calls[5].query == bahamut::lobby::kSelectLastInsertIdSql, "reserve insert should read last insert id");
}

TEST_CASE("Reserving a character rejects an account at the character limit", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(bahamut::lobby::kMaxCharactersPerAccount) } });
    EnqueueTransactionControl(fake); // commits the empty (read-only) transaction

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "reservation at the character limit should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::CharacterLimitReached, "reservation at the limit should report character limit reached");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "reservation at the limit should stop after the count query");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "reservation at the limit commits an empty transaction");
}

TEST_CASE("Reserving a character updates an existing reservation", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(444) } });
    fake.db.enqueueUpdate(1);
    EnqueueTransactionControl(fake);

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(result.Succeeded(), "existing character reservation should update");
    BAHAMUT_REQUIRE(result.characterId == 444, "existing reservation should preserve reserved id");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "existing reservation should run start, conflict, existing, update, commit");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "reserve update should commit one transaction");

    const FakeDatabase::RecordedCall& update = fake.db.calls[3];

    BAHAMUT_REQUIRE(update.query == bahamut::lobby::kUpdateReservedCharacterSql, "existing reservation should use update SQL");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(update.params[0]) == 9, "existing reservation should bind server id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(update.params[1]) == "Aldric", "existing reservation should bind name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(update.params[2]) == 444, "existing reservation should bind reserved character id");
}

TEST_CASE("Reserving a character with a name conflict returns name taken", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(100) } });
    EnqueueTransactionControl(fake); // commits the empty (read-only) transaction

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "name conflict reservation should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "name conflict reservation should report name taken");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "name conflict should not execute mutation");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "name conflict reservation commits an empty read-only transaction");
}

TEST_CASE("Reserve character maps query failures and an invalid last id to errors with a rollback", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase conflictFailedFake;
    EnqueueTransactionControl(conflictFailedFake);
    conflictFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(conflictFailedFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult conflictFailed =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    ScopedFakeDatabase updateFailedFake;
    EnqueueTransactionControl(updateFailedFake);
    updateFailedFake.db.enqueueSelect({ "id" }, {});
    updateFailedFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(444) } });
    updateFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(updateFailedFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult updateFailed =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    ScopedFakeDatabase insertFailedFake;
    EnqueueTransactionControl(insertFailedFake);
    insertFailedFake.db.enqueueSelect({ "id" }, {});
    insertFailedFake.db.enqueueSelect({ "id" }, {});
    insertFailedFake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } });
    insertFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(insertFailedFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult insertFailed =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    ScopedFakeDatabase lastIdFailedFake;
    EnqueueTransactionControl(lastIdFailedFake);
    lastIdFailedFake.db.enqueueSelect({ "id" }, {});
    lastIdFailedFake.db.enqueueSelect({ "id" }, {});
    lastIdFailedFake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } });
    lastIdFailedFake.db.enqueueUpdate(1);
    lastIdFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(lastIdFailedFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult lastIdFailed =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    ScopedFakeDatabase invalidLastIdFake;
    EnqueueTransactionControl(invalidLastIdFake);
    invalidLastIdFake.db.enqueueSelect({ "id" }, {});
    invalidLastIdFake.db.enqueueSelect({ "id" }, {});
    invalidLastIdFake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } });
    invalidLastIdFake.db.enqueueUpdate(1);
    invalidLastIdFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0) } });
    EnqueueTransactionControl(invalidLastIdFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult invalidLastId =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!conflictFailed.Succeeded(), "reserve conflict query failure should not succeed");
    BAHAMUT_REQUIRE(conflictFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "reserve conflict query failure should report query failed");
    BAHAMUT_REQUIRE(conflictFailedFake.db.calls.back().query == "ROLLBACK", "reserve conflict query failure should roll back");
    BAHAMUT_REQUIRE(!updateFailed.Succeeded(), "reserve update failure should not succeed");
    BAHAMUT_REQUIRE(updateFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "reserve update failure should report query failed");
    BAHAMUT_REQUIRE(!insertFailed.Succeeded(), "reserve insert failure should not succeed");
    BAHAMUT_REQUIRE(insertFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "reserve insert failure should report query failed");
    BAHAMUT_REQUIRE(!lastIdFailed.Succeeded(), "reserve last-id query failure should not succeed");
    BAHAMUT_REQUIRE(lastIdFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "reserve last-id query failure should report query failed");
    BAHAMUT_REQUIRE(!invalidLastId.Succeeded(), "reserve invalid last id should not succeed");
    BAHAMUT_REQUIRE(invalidLastId.error == bahamut::lobby::LobbyCharaMakeQueryError::InvalidRow, "reserve invalid last id should report invalid row");
    BAHAMUT_REQUIRE((updateFailedFake.db.calls.back().query == "ROLLBACK" && insertFailedFake.db.calls.back().query == "ROLLBACK" && lastIdFailedFake.db.calls.back().query == "ROLLBACK" && invalidLastIdFake.db.calls.back().query == "ROLLBACK"), "reserve failure paths should roll back the transaction");
}

TEST_CASE("Reserving a character with a duplicate key returns name taken", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase insertFake;
    EnqueueTransactionControl(insertFake);
    insertFake.db.enqueueSelect({ "id" }, {});
    insertFake.db.enqueueSelect({ "id" }, {});
    insertFake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } });
    insertFake.db.enqueueFailure(1062);
    EnqueueTransactionControl(insertFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult insertResult =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    ScopedFakeDatabase updateFake;
    EnqueueTransactionControl(updateFake);
    updateFake.db.enqueueSelect({ "id" }, {});
    updateFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(444) } });
    updateFake.db.enqueueFailure(1062);
    EnqueueTransactionControl(updateFake); // ROLLBACK
    bahamut::lobby::LobbyCharacterReserveResult updateResult =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!insertResult.Succeeded(), "duplicate-key insert should not succeed");
    BAHAMUT_REQUIRE(insertResult.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "duplicate-key insert should report name taken");
    BAHAMUT_REQUIRE(insertFake.db.calls.back().query == "ROLLBACK", "duplicate-key insert should roll back");
    BAHAMUT_REQUIRE(updateResult.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "duplicate-key update should report name taken");
    BAHAMUT_REQUIRE(updateFake.db.calls.back().query == "ROLLBACK", "duplicate-key update should roll back");
}

TEST_CASE("Reserve character reports a begin transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // START TRANSACTION fails

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "reserve should fail when transaction begin fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "reserve begin failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "reserve begin failure should run no statements beyond the failed begin");
}

TEST_CASE("Reserve character reports a commit transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueSelect({ "count" }, { Row{ static_cast<std::int64_t>(0) } });
    fake.db.enqueueUpdate(1);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(777) } });
    fake.db.enqueueFailure(0);       // COMMIT fails
    EnqueueTransactionControl(fake); // ROLLBACK after the failed commit

    bahamut::lobby::LobbyCharacterReserveResult result =
        bahamut::lobby::ReserveCharacter(42, 3, 9, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "reserve should fail when commit fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "reserve commit failure should report transaction failed");
    BAHAMUT_REQUIRE(result.characterId == 0, "reserve commit failure should not surface the uncommitted character id");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "reserve commit failure should roll back after the failed commit");
}

TEST_CASE("Rename character checks for a name conflict then updates with bound parameters", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1);

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    BAHAMUT_REQUIRE(result.Succeeded(), "rename should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 2, "rename should check name conflict then execute update");

    const FakeDatabase::RecordedCall& conflict = fake.db.calls[0];
    const FakeDatabase::RecordedCall& update   = fake.db.calls[1];

    BAHAMUT_REQUIRE(conflict.query == bahamut::lobby::kFindRenameCharacterNameConflictSql, "rename should use conflict SQL");
    BAHAMUT_REQUIRE(update.query == bahamut::lobby::kRenameCharacterSql, "rename should use update SQL");
    BAHAMUT_REQUIRE(ParamAs<std::string>(update.params[0]) == "Aldric Prime", "rename should bind new name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(update.params[1]) == 100, "rename should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(update.params[2]) == 42, "rename should bind user id");
}

TEST_CASE("Rename character maps conflicts and failures to name taken query failed and not found", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase conflictFake;
    conflictFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(100) } });
    bahamut::lobby::LobbyCharacterSimpleMutationResult conflict =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    ScopedFakeDatabase queryFailedFake;
    queryFailedFake.db.enqueueFailure(0);
    bahamut::lobby::LobbyCharacterSimpleMutationResult queryFailed =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    ScopedFakeDatabase updateFailedFake;
    updateFailedFake.db.enqueueSelect({ "id" }, {});
    updateFailedFake.db.enqueueFailure(0);
    bahamut::lobby::LobbyCharacterSimpleMutationResult updateFailed =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    ScopedFakeDatabase duplicateFake;
    duplicateFake.db.enqueueSelect({ "id" }, {});
    duplicateFake.db.enqueueFailure(1062);
    bahamut::lobby::LobbyCharacterSimpleMutationResult duplicate =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    ScopedFakeDatabase missingFake;
    missingFake.db.enqueueSelect({ "id" }, {});
    missingFake.db.enqueueUpdate(0);
    bahamut::lobby::LobbyCharacterSimpleMutationResult missing =
        bahamut::lobby::RenameCharacter(42, 100, 9, "Aldric Prime");

    BAHAMUT_REQUIRE(!conflict.Succeeded(), "rename conflict should not succeed");
    BAHAMUT_REQUIRE(conflict.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "rename conflict should report name taken");
    BAHAMUT_REQUIRE(conflictFake.db.calls.size() == 1, "rename conflict should not execute update");
    BAHAMUT_REQUIRE(!queryFailed.Succeeded(), "rename conflict query failure should not succeed");
    BAHAMUT_REQUIRE(queryFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "rename conflict query failure should report query failed");
    BAHAMUT_REQUIRE(queryFailedFake.db.calls.size() == 1, "rename conflict query failure should not execute update");
    BAHAMUT_REQUIRE(!updateFailed.Succeeded(), "rename update failure should not succeed");
    BAHAMUT_REQUIRE(updateFailed.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "rename update failure should report query failed");
    BAHAMUT_REQUIRE(duplicate.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "rename onto a duplicate name should report name taken");
    BAHAMUT_REQUIRE(!missing.Succeeded(), "rename of a missing character should not succeed");
    BAHAMUT_REQUIRE(missing.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "rename of a missing character should report not found");
}

constexpr std::size_t kDeleteDependentCount = std::size(bahamut::lobby::kDeleteCharacterDependentSql);

std::size_t CountPlaceholders(std::string_view sql)
{
    return static_cast<std::size_t>(std::count(sql.begin(), sql.end(), '?'));
}

// START TRANSACTION, the ownership select, n dependent deletes. The caller queues the rest.
void EnqueueOwnedDeleteStart(ScopedFakeDatabase& fake, std::size_t dependentsToQueue)
{
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(100) } });
    for (std::size_t index = 0; index < dependentsToQueue; ++index)
    {
        fake.db.enqueueUpdate(0);
    }
}

TEST_CASE("Delete character removes the dependent rows before the character row", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueOwnedDeleteStart(fake, kDeleteDependentCount);
    fake.db.enqueueUpdate(1);        // DELETE FROM chara
    EnqueueTransactionControl(fake); // COMMIT

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    // START TRANSACTION, lock, dependents, chara delete, COMMIT.
    BAHAMUT_REQUIRE(result.Succeeded(), "delete should succeed");
    BAHAMUT_REQUIRE(result.rowsAffected == 1, "delete should report the chara row");
    BAHAMUT_REQUIRE(fake.db.calls.size() == kDeleteDependentCount + 4, "delete should run begin, lock, dependents, chara delete and commit");

    const FakeDatabase::RecordedCall& lock = fake.db.calls[1];
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "delete should begin a transaction");
    BAHAMUT_REQUIRE(lock.query == bahamut::lobby::kLockOwnedCharacterSql, "delete should lock the owned character first");
    BAHAMUT_REQUIRE(lock.params.size() == 3, "lock should bind id, name, and user id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(lock.params[0]) == 100, "lock should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(lock.params[1]) == "Aldric", "lock should bind character name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(lock.params[2]) == 42, "lock should bind authenticated user id");

    for (std::size_t index = 0; index < kDeleteDependentCount; ++index)
    {
        const FakeDatabase::RecordedCall& call = fake.db.calls[2 + index];
        BAHAMUT_REQUIRE(call.query == bahamut::lobby::kDeleteCharacterDependentSql[index], "dependent deletes should run in list order");
        BAHAMUT_REQUIRE(call.params.size() == CountPlaceholders(call.query), "dependent delete should bind every placeholder");
        for (const BoundValue& param : call.params)
        {
            BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(param) == 100, "dependent delete should bind only the character id");
        }
    }

    const FakeDatabase::RecordedCall& charaDelete = fake.db.calls[2 + kDeleteDependentCount];
    BAHAMUT_REQUIRE(charaDelete.query == bahamut::lobby::kDeleteCharacterSql, "chara row should be deleted after its dependents");
    BAHAMUT_REQUIRE(charaDelete.params.size() == 3, "chara delete should bind id, name, and user id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(charaDelete.params[0]) == 100, "chara delete should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::string>(charaDelete.params[1]) == "Aldric", "chara delete should bind character name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(charaDelete.params[2]) == 42, "chara delete should bind authenticated user id");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "delete should commit last");
}

TEST_CASE("Deleting an unowned character reports not found", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, {}); // no (id, name, account_id) match
    EnqueueTransactionControl(fake);     // COMMIT of the empty transaction

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    bool noDelete = true;
    for (const FakeDatabase::RecordedCall& call : fake.db.calls)
    {
        noDelete = noDelete && call.query.rfind("DELETE", 0) != 0 && call.query.rfind("UPDATE", 0) != 0;
    }

    BAHAMUT_REQUIRE(!result.Succeeded(), "unowned delete should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "unowned delete should report not found");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "unowned delete should only begin, lock and commit");
    BAHAMUT_REQUIRE(noDelete, "unowned delete should not remove any row");
}

TEST_CASE("Deleting a vanished character row rolls back the dependent deletes", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueOwnedDeleteStart(fake, kDeleteDependentCount);
    fake.db.enqueueUpdate(0);        // DELETE FROM chara matched nothing
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "vanished-row delete should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "vanished-row delete should report not found");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "vanished-row delete should roll back the dependent deletes");
}

TEST_CASE("Delete character rolls back when the ownership query fails", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueFailure(0);       // lock select fails
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "delete should fail when the ownership query fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "ownership failure should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "ownership failure should preserve db status");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "ownership failure should stop before any delete");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "ownership failure should roll back");
}

TEST_CASE("Delete character rolls back when a middle dependent statement fails", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(100) } });
    fake.db.enqueueUpdate(0);        // first dependent
    fake.db.enqueueUpdate(0);        // second dependent
    fake.db.enqueueFailure(0);       // third dependent fails
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    bool charaDeleted = false;
    for (const FakeDatabase::RecordedCall& call : fake.db.calls)
    {
        charaDeleted = charaDeleted || call.query == bahamut::lobby::kDeleteCharacterSql;
    }

    BAHAMUT_REQUIRE(!result.Succeeded(), "delete should fail when a dependent delete fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "dependent failure should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "dependent failure should preserve db status");
    BAHAMUT_REQUIRE(!charaDeleted, "dependent failure should not reach the chara delete");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 6, "dependent failure should stop at the failed statement");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "dependent failure should roll back");
}

TEST_CASE("Delete character rolls back when the character row delete fails", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueOwnedDeleteStart(fake, kDeleteDependentCount);
    fake.db.enqueueFailure(0);       // DELETE FROM chara fails
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "delete should fail when the chara delete fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "chara delete failure should report query failed");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "chara delete failure should roll back the dependents");
}

TEST_CASE("Delete character reports a begin transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // START TRANSACTION fails

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "delete should fail when transaction begin fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "delete begin failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "delete begin failure should run no statements beyond the failed begin");
}

TEST_CASE("Delete character reports a commit transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueOwnedDeleteStart(fake, kDeleteDependentCount);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueFailure(0);       // COMMIT fails
    EnqueueTransactionControl(fake); // ROLLBACK after the failed commit

    bahamut::lobby::LobbyCharacterSimpleMutationResult result =
        bahamut::lobby::DeleteCharacter(42, 100, "Aldric");

    BAHAMUT_REQUIRE(!result.Succeeded(), "delete should fail when commit fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "delete commit failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "delete commit failure should roll back after the failed commit");
}

// Names of every table in sql/ that has a column naming a character id.
// allTables receives every table sql/ creates.
std::set<std::string> ReadCharacterKeyedTables(bool& readable, std::set<std::string>& allTables)
{
    std::set<std::string>       tables;
    const std::filesystem::path root = std::filesystem::current_path() / "sql";
    readable                         = std::filesystem::is_directory(root);
    if (!readable)
    {
        return tables;
    }

    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(root))
    {
        if (entry.path().extension() != ".sql")
        {
            continue;
        }

        std::ifstream file(entry.path());
        std::string   line;
        std::string   table;
        while (std::getline(file, line))
        {
            const std::size_t first = line.find_first_not_of(" \t");
            if (first == std::string::npos)
            {
                continue;
            }

            const std::string_view text(line.data() + first, line.size() - first);
            if (text.rfind("CREATE TABLE", 0) == 0)
            {
                const std::size_t open  = text.find('`');
                const std::size_t close = open == std::string_view::npos ? open : text.find('`', open + 1);
                table                   = close == std::string_view::npos ? std::string() : std::string(text.substr(open + 1, close - open - 1));
                if (!table.empty())
                {
                    allTables.insert(table);
                }
            }
            else if (text.front() == ')')
            {
                table.clear();
            }
            else if (!table.empty() && text.front() == '`')
            {
                const std::size_t      close  = text.find('`', 1);
                const std::string_view column = text.substr(1, close - 1);
                if (column == "character_id" || column == "target_character_id")
                {
                    tables.insert(table);
                }
            }
        }
    }

    return tables;
}

// The table each dependent statement removes rows from or resets.
std::set<std::string> DeleteListTables()
{
    std::set<std::string> tables;
    for (const std::string_view sql : bahamut::lobby::kDeleteCharacterDependentSql)
    {
        for (const std::string_view prefix : { std::string_view("DELETE FROM "), std::string_view("UPDATE ") })
        {
            if (sql.rfind(prefix, 0) == 0)
            {
                const std::string_view rest = sql.substr(prefix.size());
                tables.insert(std::string(rest.substr(0, rest.find(' '))));
            }
        }
    }
    return tables;
}

std::vector<std::string> UncoveredTables(const std::set<std::string>& needed, const std::set<std::string>& covered)
{
    std::vector<std::string> missing;
    for (const std::string& table : needed)
    {
        if (covered.count(table) == 0)
        {
            missing.push_back(table);
        }
    }
    return missing;
}

// A table added to sql/ with a character_id column must join the delete list,
// and a table removed from sql/ must leave it.
TEST_CASE("The character delete list covers every character-keyed table", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    bool                        readable = false;
    std::set<std::string>       allTables;
    const std::set<std::string> needed  = ReadCharacterKeyedTables(readable, allTables);
    const std::set<std::string> covered = DeleteListTables();
    BAHAMUT_REQUIRE(readable, "sql/ should be readable from the repo root");
    BAHAMUT_REQUIRE(needed.size() >= 25, "sql/ scan should find the character-keyed tables");

    std::ostringstream             diagnostics;
    const std::vector<std::string> missing = UncoveredTables(needed, covered);
    for (const std::string& table : missing)
    {
        diagnostics << "kDeleteCharacterDependentSql does not cover " << table << '\n';
    }

    std::vector<std::string> stale;
    for (const std::string& table : covered)
    {
        if (allTables.count(table) == 0)
        {
            stale.push_back(table);
            diagnostics << "kDeleteCharacterDependentSql names a table missing from sql/: " << table << '\n';
        }
    }

    // The check must report a table dropped from the list.
    std::set<std::string> withoutOne = covered;
    withoutOne.erase("chara_vars");
    const std::vector<std::string> detected = UncoveredTables(needed, withoutOne);

    INFO(diagnostics.str());
    BAHAMUT_REQUIRE(missing.empty(), "delete list should cover every table keyed by character id");
    BAHAMUT_REQUIRE(stale.empty(), "delete list should name only tables that sql/ creates");
    BAHAMUT_REQUIRE((detected.size() == 1 && detected[0] == "chara_vars"), "drift check should report a table missing from the delete list");
    BAHAMUT_REQUIRE((needed.count("chara_vars") == 1 && needed.count("chara_friend_list") == 1 && needed.count("world_admission_credentials") == 1), "sql/ scan should see tables with character_id and target_character_id columns");
}

TEST_CASE("Make character writes its row groups between begin and commit", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedCharacterGmLevelSettingReset settingReset(false);

    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake); // START TRANSACTION
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {}); // no default actions: fall back to sourced defaults
    fake.db.enqueueUpdate(1);            // fallback hotbar row
    EnqueueTransactionControl(fake);     // COMMIT

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(result.Succeeded(), "make-character row groups should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 9, "make-character should execute base rows and fallback hotbar rows");
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "make-character should begin before row writes");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "make-character should commit after row writes");

    const FakeDatabase::RecordedCall& core           = fake.db.calls[1];
    const FakeDatabase::RecordedCall& appearance     = fake.db.calls[2];
    const FakeDatabase::RecordedCall& classLevel     = fake.db.calls[3];
    const FakeDatabase::RecordedCall& classExp       = fake.db.calls[4];
    const FakeDatabase::RecordedCall& parameterSave  = fake.db.calls[5];
    const FakeDatabase::RecordedCall& actions        = fake.db.calls[6];
    const FakeDatabase::RecordedCall& fallbackHotbar = fake.db.calls[7];

    BAHAMUT_REQUIRE(parameterSave.query.find("hp_max") == std::string::npos, "make-character parameter save should not write derived hp");
    BAHAMUT_REQUIRE(parameterSave.query.find("mp_max") == std::string::npos, "make-character parameter save should not write derived mp");
    BAHAMUT_REQUIRE(parameterSave.query.find("main_skill_level") == std::string::npos, "make-character parameter save should not write derived skill level");
    BAHAMUT_REQUIRE(parameterSave.params.size() == 2, "make-character parameter save should bind only character id and main skill");

    BAHAMUT_REQUIRE(core.query == bahamut::lobby::kMakeCharacterCoreSql, "make-character should use sourced core character SQL");
    BAHAMUT_REQUIRE(core.params.size() == 12, "make-character core should bind twelve values");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(core.params[0]) == 166, "make-character core should bind initial zone");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[5]) == 15, "make-character core should bind guardian");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[6]) == 21, "make-character core should bind birth day before birth month like SQL");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[7]) == 6, "make-character core should bind birth month");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[10]) == 42, "make-character core should bind account id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[11]) == 0x200, "make-character core should bind reserved character id");
    BAHAMUT_REQUIRE(appearance.query == bahamut::lobby::kInsertMakeCharacterAppearanceSql, "make-character should use sourced appearance SQL");
    BAHAMUT_REQUIRE(appearance.params.size() == 27, "make-character appearance should bind decoded appearance and equipment values");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(appearance.params[0]) == 0x200, "make-character appearance should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(appearance.params[19]) == 347079700, "make-character appearance should bind initial mainhand");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(appearance.params[22]) == 4448, "make-character appearance should bind initial body");
    BAHAMUT_REQUIRE(classLevel.query == "INSERT INTO chara_class_levels(character_id, cnj) VALUES(?, 1)", "make-character should insert current class level into class column");
    BAHAMUT_REQUIRE(classExp.query == bahamut::lobby::kInsertMakeCharacterClassExpSql, "make-character should insert class exp row");
    BAHAMUT_REQUIRE(parameterSave.query == bahamut::lobby::kInsertMakeCharacterParameterSaveSql, "make-character should insert parameter save row");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(parameterSave.params[1]) == 23, "make-character parameter save should bind main skill");
    BAHAMUT_REQUIRE(actions.query == bahamut::lobby::kGetMakeCharacterDefaultActionsSql, "make-character should query default hotbar actions");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(actions.params[0]) == 23, "make-character default action query should bind current class");
    BAHAMUT_REQUIRE(fallbackHotbar.query == bahamut::lobby::kInsertMakeCharacterHotbarSql, "make-character should fall back to sourced starter actions");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fallbackHotbar.params[2]) == 0, "fallback hotbar should bind slot zero");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(fallbackHotbar.params[3]) == 27355, "fallback hotbar should bind CNJ level-one command");
}

TEST_CASE("Make character writes the GM level when enabled", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedCharacterGmLevelSettingReset settingReset(true);

    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake); // START TRANSACTION
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {}); // no default actions: fall back to sourced defaults
    fake.db.enqueueUpdate(1);            // fallback hotbar row
    EnqueueTransactionControl(fake);     // COMMIT

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(result.Succeeded(), "enabled make-character row groups should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 9, "enabled make-character should execute base rows and fallback hotbar rows");

    const FakeDatabase::RecordedCall& core = fake.db.calls[1];
    BAHAMUT_REQUIRE(core.query == bahamut::lobby::kMakeCharacterCoreWithGmLevelSql, "enabled make-character should use GM-level core SQL");
    BAHAMUT_REQUIRE(core.query.ends_with("AND state = 0"), "enabled make-character should finalize only a pending reservation");
    BAHAMUT_REQUIRE(core.params.size() == 13, "enabled make-character core should bind GM level plus twelve values");

    BAHAMUT_REQUIRE(std::holds_alternative<std::uint16_t>(core.params[0]), "enabled make-character should bind GM level as uint16");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(core.params[0]) == 5, "enabled make-character should bind GM level five");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(core.params[1]) == 166, "enabled make-character core should bind initial zone after GM level");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[11]) == 42, "enabled make-character core should bind account id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(core.params[12]) == 0x200, "enabled make-character core should bind reserved character id");
}

TEST_CASE("Make character writes hotbar rows for the default actions", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(900) }, Row{ static_cast<std::int64_t>(800) } });
    fake.db.enqueueUpdate(1); // first hotbar row
    fake.db.enqueueUpdate(1); // second hotbar row
    EnqueueTransactionControl(fake);

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(result.Succeeded(), "make-character hotbar rows should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 10, "make-character should execute five row groups, the action query, and two hotbar rows");

    const FakeDatabase::RecordedCall& firstHotbar  = fake.db.calls[7];
    const FakeDatabase::RecordedCall& secondHotbar = fake.db.calls[8];

    BAHAMUT_REQUIRE(firstHotbar.query == bahamut::lobby::kInsertMakeCharacterHotbarSql, "make-character should use sourced hotbar insert SQL");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(firstHotbar.params[0]) == 0x200, "first hotbar row should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(firstHotbar.params[1]) == 23, "first hotbar row should bind class id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(firstHotbar.params[2]) == 0, "first hotbar row should bind slot zero");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(firstHotbar.params[3]) == 900, "first hotbar row should bind first command id");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(secondHotbar.params[2]) == 1, "second hotbar row should bind slot one");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(secondHotbar.params[3]) == 800, "second hotbar row should bind second command id");
}

TEST_CASE("Make character adds Stone Throw for Disciples of the Hand and Land", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    // A crafter has no level-one action row; a gatherer has its survey skill.
    const bool          gatherer = GENERATE(false, true);
    const std::uint16_t classId  = gatherer ? 39U : 29U;
    ScopedFakeDatabase  fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    if (gatherer)
    {
        fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(29801) } });
        fake.db.enqueueUpdate(1); // survey skill row
    }
    else
    {
        fake.db.enqueueSelect({ "id" }, {});
    }
    fake.db.enqueueUpdate(1); // Stone Throw row
    EnqueueTransactionControl(fake);

    auto charaInfo         = MakeCharaInfo();
    charaInfo.currentClass = classId;
    const auto result      = bahamut::lobby::MakeCharacter(42, 0x200, charaInfo);

    BAHAMUT_REQUIRE(result.Succeeded(), "crafter and gatherer creation should succeed");
    const std::size_t stoneThrow = gatherer ? 8U : 7U;
    BAHAMUT_REQUIRE(fake.db.calls.size() == stoneThrow + 2U, "Stone Throw should be the last hotbar row before the commit");
    const FakeDatabase::RecordedCall& row = fake.db.calls[stoneThrow];
    BAHAMUT_REQUIRE(row.query == bahamut::lobby::kInsertMakeCharacterHotbarSql, "Stone Throw should be a hotbar row");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(row.params[1]) == classId, "Stone Throw should bind the class");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(row.params[2]) == (gatherer ? 1U : 0U), "Stone Throw should follow the class's own commands");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(row.params[3]) == 22114U, "the row should hold Stone Throw");
}

// Enqueues the shared linkshell ensure, id read and member count. The id is 0x300.
void EnqueueSharedLinkshellLookup(ScopedFakeDatabase& fake, std::uint64_t memberCount)
{
    fake.db.enqueueUpdate(1); // ensure shared linkshell
    fake.db.enqueueSelect({ "LAST_INSERT_ID()" }, { Row{ static_cast<std::int64_t>(0x300) } });
    fake.db.enqueueSelect({ "member_count" }, { Row{ static_cast<std::int64_t>(memberCount) } });
}

TEST_CASE("Make character enrolls the shared linkshell", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedSharedLinkshellSetting setting(true);
    ScopedFakeDatabase           fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1); // fallback hotbar row
    EnqueueSharedLinkshellLookup(fake, 1);
    fake.db.enqueueUpdate(1); // membership
    EnqueueTransactionControl(fake);

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(result.Succeeded(), "make-character shared linkshell enrollment should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 13, "shared linkshell enrollment should run inside the creation transaction");

    const FakeDatabase::RecordedCall& ensure     = fake.db.calls[8];
    const FakeDatabase::RecordedCall& lastId     = fake.db.calls[9];
    const FakeDatabase::RecordedCall& count      = fake.db.calls[10];
    const FakeDatabase::RecordedCall& membership = fake.db.calls[11];
    BAHAMUT_REQUIRE(ensure.query == bahamut::lobby::kEnsureSharedLinkshellSql, "make-character should ensure the shared linkshell by policy key");
    BAHAMUT_REQUIRE((ParamAs<std::string>(ensure.params[0]) == "bahamut-community" && ParamAs<std::string>(ensure.params[1]) == "Bahamut"), "shared linkshell ensure should bind the configured key and name");
    BAHAMUT_REQUIRE(lastId.query == bahamut::lobby::kSelectLastInsertIdSql, "make-character should read the ensured linkshell id");
    BAHAMUT_REQUIRE((count.query == bahamut::lobby::kCountSharedLinkshellMembersSql && ParamAs<std::uint64_t>(count.params[0]) == 0x300), "make-character should count the shared linkshell members");
    BAHAMUT_REQUIRE(membership.query == bahamut::lobby::kInsertSharedLinkshellMemberSql, "make-character should insert the shared linkshell membership");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(membership.params[0]) == 0x200 && ParamAs<std::uint64_t>(membership.params[1]) == 0x300), "shared linkshell membership should bind character and linkshell ids");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(membership.params[2]) == bahamut::social::kLinkshellRankMember, "shared linkshell membership should use the default member rank");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "shared linkshell membership should commit with character creation");
}

TEST_CASE("Make character skips a full shared linkshell", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedSharedLinkshellSetting         setting(true);
    ScopedFakeDatabase                   fake;
    bahamut::lobby::LobbyCharaMakeResult result;
    const std::string                    log = CaptureLog(
        [&]()
        {
            EnqueueTransactionControl(fake);
            EnqueueSuccessfulBaseWrites(fake);
            fake.db.enqueueSelect({ "id" }, {});
            fake.db.enqueueUpdate(1); // fallback hotbar row
            EnqueueSharedLinkshellLookup(fake, bahamut::social::kLinkshellMaxMembers);
            EnqueueTransactionControl(fake);

            result = bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());
        });

    std::size_t fullLines = 0;
    for (std::size_t at = log.find("is full"); at != std::string::npos; at = log.find("is full", at + 1))
    {
        ++fullLines;
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "a full shared linkshell should not refuse character creation");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 12 && fake.db.calls.back().query == "COMMIT"), "a full shared linkshell should commit without a membership insert");
    BAHAMUT_REQUIRE((fullLines == 1 && log.find("bahamut-community") != std::string::npos), "a full shared linkshell should log one line naming the policy key");
}

TEST_CASE("Make character without a shared linkshell writes no membership", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedSharedLinkshellSetting setting(false);
    ScopedFakeDatabase           fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1); // fallback hotbar row
    EnqueueTransactionControl(fake);

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    const bool touchedLinkshells = std::any_of(
        fake.db.calls.begin(),
        fake.db.calls.end(),
        [](const FakeDatabase::RecordedCall& call)
        {
            return call.query.find("linkshell") != std::string::npos;
        });
    BAHAMUT_REQUIRE(result.Succeeded(), "disabled shared linkshell creation should succeed");
    BAHAMUT_REQUIRE((fake.db.calls.size() == 9 && !touchedLinkshells), "disabled shared linkshell setting should issue no linkshell statements");
}

TEST_CASE("Make character rolls back a failed shared linkshell membership", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedSharedLinkshellSetting setting(true);
    ScopedFakeDatabase           fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1); // fallback hotbar row
    EnqueueSharedLinkshellLookup(fake, 1);
    fake.db.enqueueFailure(0); // membership

    ExpectMakeCharacterRollback(fake, 13, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character stops after a failed core write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueFailure(0);       // core write fails
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(!result.Succeeded(), "make-character should fail when core write fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed, "make-character core failure should report query failure");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 3, "make-character should stop before appearance write after core failure");
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "make-character core failure should begin a transaction");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "make-character core failure should roll back");
}

TEST_CASE("Make character fails when no reserved row is finalized", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(0); // core write, zero rows affected

    ExpectMakeCharacterRollback(fake, 3, bahamut::lobby::LobbyCharaMakeQueryError::NotFound);
}

TEST_CASE("Make character rolls back a failed appearance write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1);  // core
    fake.db.enqueueFailure(0); // appearance write fails

    ExpectMakeCharacterRollback(fake, 4, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character rolls back a failed class level write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1);  // core
    fake.db.enqueueUpdate(1);  // appearance
    fake.db.enqueueFailure(0); // class level write fails

    ExpectMakeCharacterRollback(fake, 5, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character rolls back a failed class exp write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1);  // core
    fake.db.enqueueUpdate(1);  // appearance
    fake.db.enqueueUpdate(1);  // class level
    fake.db.enqueueFailure(0); // class exp write fails

    ExpectMakeCharacterRollback(fake, 6, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character rolls back a failed parameter save write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1);  // core
    fake.db.enqueueUpdate(1);  // appearance
    fake.db.enqueueUpdate(1);  // class level
    fake.db.enqueueUpdate(1);  // class exp
    fake.db.enqueueFailure(0); // parameter save write fails

    ExpectMakeCharacterRollback(fake, 7, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character rolls back a failed default action query", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueFailure(0); // default action query fails

    ExpectMakeCharacterRollback(fake, 8, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character rolls back an invalid default action row", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ Cell{} } }); // a null id: a malformed default action row

    ExpectMakeCharacterRollback(fake, 8, bahamut::lobby::LobbyCharaMakeQueryError::InvalidRow);
}

TEST_CASE("Make character rolls back a failed hotbar write", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(900) } });
    fake.db.enqueueFailure(0); // hotbar write fails

    ExpectMakeCharacterRollback(fake, 9, bahamut::lobby::LobbyCharaMakeQueryError::QueryFailed);
}

TEST_CASE("Make character reports a begin transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0); // START TRANSACTION fails

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(!result.Succeeded(), "make-character should fail when transaction begin fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "make-character begin failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "make-character begin failure should run no row writes beyond the failed begin");
}

TEST_CASE("Make character reports a commit transaction failure", "[lobby][lobby-chara-make]")
{
    bahamut::settings::Set("lobby.SHARED_LINKSHELL_ENABLED", false);
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    EnqueueSuccessfulBaseWrites(fake);
    fake.db.enqueueSelect({ "id" }, {});
    fake.db.enqueueUpdate(1);        // fallback hotbar row
    fake.db.enqueueFailure(0);       // COMMIT fails
    EnqueueTransactionControl(fake); // ROLLBACK after the failed commit

    bahamut::lobby::LobbyCharaMakeResult result =
        bahamut::lobby::MakeCharacter(42, 0x200, MakeCharaInfo());

    BAHAMUT_REQUIRE(!result.Succeeded(), "make-character should fail when transaction commit fails");
    BAHAMUT_REQUIRE(result.error == bahamut::lobby::LobbyCharaMakeQueryError::TransactionFailed, "make-character commit failure should report transaction failed");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "ROLLBACK", "make-character commit failure should roll back after the failed commit");
}

} // namespace
