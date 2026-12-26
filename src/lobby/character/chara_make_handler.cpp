#include "character/chara_make_handler.h"

#include "character/character_creator_utils.h"
#include "data/lobby_data.h"
#include "db/transaction.h"
#include "log/log.h"
#include "settings.h"
#include "social/linkshell_rank.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::lobby
{
namespace
{

constexpr unsigned int kDuplicateKeyErrorNumber = 1062; // MySQL/MariaDB ER_DUP_ENTRY.

[[nodiscard]] std::optional<LobbyCharaMakeWorld> MakeWorld(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("is_active"))
    {
        return std::nullopt;
    }

    return LobbyCharaMakeWorld{
        rset.Get<std::uint32_t>("id"),
        ResolveWorldName(rset.Get<std::uint32_t>("id"), rset.Get<std::string>("name")),
        rset.Get<bool>("is_active")
    };
}

[[nodiscard]] std::optional<LobbyCharaMakeCharacter> MakeCharacterWorld(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("server_id") || rset.IsNull("name"))
    {
        return std::nullopt;
    }

    return LobbyCharaMakeCharacter{
        rset.Get<std::uint32_t>("id"),
        rset.Get<std::uint16_t>("server_id"),
        rset.Get<std::string>("name")
    };
}

[[nodiscard]] LobbyCharacterSimpleMutationResult MakeSimpleMutationFailure(
    LobbyCharaMakeQueryError error,
    db::DbStatus             status)
{
    LobbyCharacterSimpleMutationResult result;
    result.error    = error;
    result.dbStatus = std::move(status);
    return result;
}

[[nodiscard]] LobbyCharacterReserveResult MakeReserveFailure(
    LobbyCharaMakeQueryError error,
    db::DbStatus             status)
{
    LobbyCharacterReserveResult result;
    result.error    = error;
    result.dbStatus = std::move(status);
    return result;
}

[[nodiscard]] LobbyCharaMakeResult MakeCharacterFailure(
    LobbyCharaMakeQueryError error,
    db::DbStatus             status)
{
    LobbyCharaMakeResult result;
    result.error    = error;
    result.dbStatus = std::move(status);
    return result;
}

// A unique (server_id, name) violation means a concurrent process reserved
// or renamed to the same name between our check and our write; report a name
// conflict rather than a generic failure. DbError::DuplicateKey is raised for
// ANY unique/PK violation, so only apply this to writes whose sole reachable
// unique constraint is (server_id, name): the reserve insert/update and the
// rename update (chara.id is AUTO_INCREMENT and never supplied).
[[nodiscard]] db::DbStatus MakeNameWriteFailureStatus(std::string_view context)
{
    if (db::LastErrorNumber() == kDuplicateKeyErrorNumber)
    {
        return { db::DbError::DuplicateKey, "duplicate character name" };
    }
    return { db::DbError::QueryFailed, std::string(context) };
}

[[nodiscard]] LobbyCharaMakeQueryError NameWriteError(const db::DbStatus& status)
{
    return status.error == db::DbError::DuplicateKey
               ? LobbyCharaMakeQueryError::NameTaken
               : LobbyCharaMakeQueryError::QueryFailed;
}

[[nodiscard]] std::string MakeCharacterClassLevelSql(std::string_view className)
{
    std::string sql = "INSERT INTO chara_class_levels(character_id, ";
    sql += className;
    sql += ") VALUES(?, 1)";
    return sql;
}

// Runs a make-character row write, accumulating rowsAffected on success.
// Returns false (leaving rowsAffected untouched) if the write failed.
[[nodiscard]] bool RunMakeCharacterWrite(
    std::unique_ptr<db::ResultSet> result,
    std::uint64_t&                 rowsAffected)
{
    if (result == nullptr)
    {
        return false;
    }

    rowsAffected += result->RowsAffected();
    return true;
}

LobbyCharaMakeAction ToAction(std::uint8_t command)
{
    switch (command)
    {
        case protocol::lobby::kCharacterModifyCommandReserve:
            return LobbyCharaMakeAction::Reserve;
        case protocol::lobby::kCharacterModifyCommandMake:
            return LobbyCharaMakeAction::Make;
        case protocol::lobby::kCharacterModifyCommandRename:
            return LobbyCharaMakeAction::Rename;
        case protocol::lobby::kCharacterModifyCommandDelete:
            return LobbyCharaMakeAction::Delete;
        case protocol::lobby::kCharacterModifyCommandRenameRetainer:
            return LobbyCharaMakeAction::RenameRetainer;
        default:
            return LobbyCharaMakeAction::Unknown;
    }
}

[[nodiscard]] bool IsNameLetter(char value)
{
    return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
}

[[nodiscard]] bool IsValidNamePart(std::string_view part)
{
    return part.size() >= 3 && part.size() <= 15 && std::all_of(part.begin(), part.end(), IsNameLetter);
}

} // namespace

bool LobbyCharaMakeWorldResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded();
}

bool LobbyCharaMakeCharacterResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded();
}

bool LobbyReservedCharacterResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded();
}

bool LobbyCharacterReserveResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded() && characterId != 0;
}

bool LobbyCharacterSimpleMutationResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded();
}

bool LobbyCharaMakeResult::Succeeded() const
{
    return error == LobbyCharaMakeQueryError::None && dbStatus.Succeeded();
}

LobbyCharaMakeWorldResult GetWorld(std::uint32_t worldId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetCharaMakeWorldSql), worldId);
    if (rset == nullptr)
    {
        return { LobbyCharaMakeQueryError::QueryFailed, { db::DbError::QueryFailed, "character modify world query failed" }, {} };
    }

    if (!rset->Next())
    {
        return { LobbyCharaMakeQueryError::NotFound, {}, {} };
    }

    std::optional<LobbyCharaMakeWorld> world = MakeWorld(*rset);
    if (!world.has_value())
    {
        return { LobbyCharaMakeQueryError::InvalidRow,
                 { db::DbError::QueryFailed, "character modify world query returned an invalid row" },
                 {} };
    }

    return { LobbyCharaMakeQueryError::None, {}, *world };
}

LobbyCharaMakeCharacterResult GetCharacterWorld(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetCharaMakeCharacterWorldSql), characterId);
    if (rset == nullptr)
    {
        return { LobbyCharaMakeQueryError::QueryFailed, { db::DbError::QueryFailed, "character modify character query failed" }, {} };
    }

    if (!rset->Next())
    {
        return { LobbyCharaMakeQueryError::NotFound, {}, {} };
    }

    std::optional<LobbyCharaMakeCharacter> character = MakeCharacterWorld(*rset);
    if (!character.has_value())
    {
        return { LobbyCharaMakeQueryError::InvalidRow,
                 { db::DbError::QueryFailed, "character modify character query returned an invalid row" },
                 {} };
    }

    return { LobbyCharaMakeQueryError::None, {}, *character };
}

LobbyReservedCharacterResult GetReservedCharacter(
    std::uint32_t userId,
    std::uint32_t characterId)
{
    LobbyReservedCharacterResult result;

    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetReservedCharacterByIdSql), characterId, userId);
    if (rset == nullptr)
    {
        result.error    = LobbyCharaMakeQueryError::QueryFailed;
        result.dbStatus = { db::DbError::QueryFailed, "reserved character lookup failed" };
        return result;
    }

    if (!rset->Next())
    {
        result.error = LobbyCharaMakeQueryError::NotFound;
        return result;
    }

    if (rset->IsNull("id") || rset->IsNull("slot") || rset->IsNull("server_id") || rset->IsNull("name"))
    {
        result.error    = LobbyCharaMakeQueryError::InvalidRow;
        result.dbStatus = { db::DbError::QueryFailed, "reserved character lookup returned an invalid row" };
        return result;
    }

    result.characterId = rset->Get<std::uint32_t>("id");
    result.slot        = static_cast<std::uint8_t>(rset->Get<std::uint16_t>("slot"));
    result.worldId     = rset->Get<std::uint32_t>("server_id");
    result.name        = rset->Get<std::string>("name");
    return result;
}

LobbyCharacterReserveResult ReserveCharacter(
    std::uint32_t    userId,
    std::uint8_t     slot,
    std::uint32_t    worldId,
    std::string_view name)
{
    // Hold the connection across the name-conflict check and the reserve write so
    // the check-then-write is atomic on this connection; the (server_id, name)
    // unique index is what stops a concurrent process from racing in between (the
    // losing write fails with a duplicate key, mapped to NameTaken below).
    LobbyCharacterReserveResult workResult;
    const bool                  committed = db::RunTransaction(
        [&]()
        {
            std::unique_ptr<db::ResultSet> conflict = db::PreparedStmt(
                std::string(kFindReserveCharacterNameConflictSql), std::string(name), worldId, userId);
            if (conflict == nullptr)
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "reserve name-conflict query failed" });
                throw db::TransactionAbort{};
            }

            if (conflict->Next())
            {
                // Business rejection after read-only work: record NameTaken and let
                // the (empty) transaction commit; the disambiguator below returns it.
                workResult = MakeReserveFailure(LobbyCharaMakeQueryError::NameTaken, {});
                return;
            }

            std::unique_ptr<db::ResultSet> reserved = db::PreparedStmt(
                std::string(kGetReservedCharacterForUserSql), userId);
            if (reserved == nullptr)
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "reserved character query failed" });
                throw db::TransactionAbort{};
            }

            if (reserved->Next())
            {
                const std::uint32_t reservedCharacterId = reserved->Get<std::uint32_t>("id");

                std::unique_ptr<db::ResultSet> updated = db::PreparedStmt(
                    std::string(kUpdateReservedCharacterSql), worldId, std::string(name), reservedCharacterId);
                if (updated == nullptr)
                {
                    const db::DbStatus status = MakeNameWriteFailureStatus("reserve update failed");
                    workResult                = MakeReserveFailure(NameWriteError(status), status);
                    throw db::TransactionAbort{};
                }

                workResult = {
                    LobbyCharaMakeQueryError::None, {}, reservedCharacterId
                };
                return;
            }

            // Fresh-insert path only: reusing an existing reservation (handled above)
            // does not add a character, so the per-account cap is checked here, right
            // before minting a new row. A rejection commits the empty transaction; the
            // disambiguator below returns CharacterLimitReached. The count and the
            // insert share this transaction's held connection, so they are atomic
            // against other reservations in-process; a pooled or multi-process
            // deployment would additionally need a FOR UPDATE account lock, since no
            // declarative constraint caps rows per account.
            std::unique_ptr<db::ResultSet> count = db::PreparedStmt(std::string(kCountUserCharactersSql), userId);
            if (count == nullptr)
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "character count query failed" });
                throw db::TransactionAbort{};
            }

            if (!count->Next())
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::InvalidRow,
                    { db::DbError::QueryFailed, "character count query returned no value" });
                throw db::TransactionAbort{};
            }

            const std::uint32_t characterCount = count->Get<std::uint32_t>(0);
            if (characterCount >= kMaxCharactersPerAccount)
            {
                workResult = MakeReserveFailure(LobbyCharaMakeQueryError::CharacterLimitReached, {});
                return;
            }

            std::unique_ptr<db::ResultSet> insertResult = db::PreparedStmt(
                std::string(kInsertReservedCharacterSql), userId, slot, worldId, std::string(name));
            if (insertResult == nullptr)
            {
                const db::DbStatus status = MakeNameWriteFailureStatus("reserve insert failed");
                workResult                = MakeReserveFailure(NameWriteError(status), status);
                throw db::TransactionAbort{};
            }

            // Run the insert and its connection-scoped LAST_INSERT_ID() read under one
            // transaction so a concurrent insert on another thread's own connection
            // cannot change the id this read returns between the two statements.
            std::unique_ptr<db::ResultSet> lastId = db::PreparedStmt(std::string(kSelectLastInsertIdSql));
            if (lastId == nullptr || !lastId->Next())
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "last insert id query failed" });
                throw db::TransactionAbort{};
            }

            const std::uint32_t characterId = lastId->Get<std::uint32_t>(0);
            if (characterId == 0)
            {
                workResult = MakeReserveFailure(
                    LobbyCharaMakeQueryError::InvalidRow,
                    { db::DbError::QueryFailed, "last insert id query returned an invalid id" });
                throw db::TransactionAbort{};
            }

            workResult = {
                LobbyCharaMakeQueryError::None, {}, characterId
            };
        });

    // A recorded work outcome (error set, or a captured success) is authoritative;
    // only a begin/commit failure with nothing recorded maps to TransactionFailed.
    if (workResult.error != LobbyCharaMakeQueryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return MakeReserveFailure(
            LobbyCharaMakeQueryError::TransactionFailed,
            { db::DbError::TransactionFailed, "reserve character transaction failed" });
    }

    return workResult;
}

LobbyCharacterSimpleMutationResult RenameCharacter(
    std::uint32_t    userId,
    std::uint32_t    characterId,
    std::uint32_t    worldId,
    std::string_view name)
{
    std::unique_ptr<db::ResultSet> conflict = db::PreparedStmt(
        std::string(kFindRenameCharacterNameConflictSql), std::string(name), worldId);
    if (conflict == nullptr)
    {
        return MakeSimpleMutationFailure(
            LobbyCharaMakeQueryError::QueryFailed,
            { db::DbError::QueryFailed, "rename name-conflict query failed" });
    }

    if (conflict->Next())
    {
        return MakeSimpleMutationFailure(LobbyCharaMakeQueryError::NameTaken, {});
    }

    std::unique_ptr<db::ResultSet> updated = db::PreparedStmt(
        std::string(kRenameCharacterSql), std::string(name), characterId, userId);
    if (updated == nullptr)
    {
        // The (server_id, name) unique index rejects a rename that races another
        // process onto the same name; surface that as NameTaken, not QueryFailed.
        const db::DbStatus status = MakeNameWriteFailureStatus("rename update failed");
        return MakeSimpleMutationFailure(NameWriteError(status), status);
    }

    if (updated->RowsAffected() == 0)
    {
        // No row matched the (id, account_id) pair: the character is not this
        // account's or does not exist. Report NotFound instead of a success
        // echo, mirroring DeleteCharacter. Renaming to the current name never
        // reaches here; the conflict precheck answers NameTaken first.
        return MakeSimpleMutationFailure(LobbyCharaMakeQueryError::NotFound, {});
    }

    LobbyCharacterSimpleMutationResult result;
    result.rowsAffected = updated->RowsAffected();
    return result;
}

LobbyCharacterSimpleMutationResult DeleteCharacter(
    std::uint32_t    userId,
    std::uint32_t    characterId,
    std::string_view name)
{
    // One transaction: ownership lock, dependents, then the chara row. The lock select
    // scopes the delete to the authenticated account and keeps dependent deletes from
    // running for a character this account does not own. Bind order follows the SQL (id, name,
    // account_id).
    LobbyCharacterSimpleMutationResult workResult;
    const bool                         committed = db::RunTransaction(
        [&]()
        {
            std::unique_ptr<db::ResultSet> owned = db::PreparedStmt(
                std::string(kLockOwnedCharacterSql), characterId, std::string(name), userId);
            if (owned == nullptr)
            {
                workResult = MakeSimpleMutationFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "delete character ownership query failed" });
                throw db::TransactionAbort{};
            }

            if (!owned->Next())
            {
                // No row matched the (id, name, account_id) triple: the character is not
                // this account's or does not exist. Report NotFound instead of a success
                // echo so the client is not told a no-op delete succeeded.
                workResult = MakeSimpleMutationFailure(LobbyCharaMakeQueryError::NotFound, {});
                return;
            }

            for (const std::string_view sql : kDeleteCharacterDependentSql)
            {
                // Every placeholder in a dependent statement is the character id.
                const std::size_t                 placeholders = static_cast<std::size_t>(std::count(sql.begin(), sql.end(), '?'));
                const std::vector<db::BoundValue> params(placeholders, db::BoundValue{ characterId });
                std::unique_ptr<db::ResultSet>    removed = db::GetDatabase().Execute(std::string(sql), params);
                if (removed == nullptr)
                {
                    workResult = MakeSimpleMutationFailure(
                        LobbyCharaMakeQueryError::QueryFailed,
                        { db::DbError::QueryFailed, "delete character dependent rows failed" });
                    throw db::TransactionAbort{};
                }
            }

            std::unique_ptr<db::ResultSet> deleted = db::PreparedStmt(
                std::string(kDeleteCharacterSql), characterId, std::string(name), userId);
            if (deleted == nullptr)
            {
                workResult = MakeSimpleMutationFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "delete character failed" });
                throw db::TransactionAbort{};
            }

            if (deleted->RowsAffected() == 0)
            {
                // The locked row vanished: nothing to commit, undo the dependent deletes.
                workResult = MakeSimpleMutationFailure(LobbyCharaMakeQueryError::NotFound, {});
                throw db::TransactionAbort{};
            }

            workResult.rowsAffected = deleted->RowsAffected();
        });

    if (workResult.error != LobbyCharaMakeQueryError::None)
    {
        return workResult;
    }

    if (!committed)
    {
        return MakeSimpleMutationFailure(
            LobbyCharaMakeQueryError::TransactionFailed,
            { db::DbError::TransactionFailed, "delete character transaction failed" });
    }

    return workResult;
}

LobbyCharaMakeResult MakeCharacter(
    std::uint32_t                     userId,
    std::uint32_t                     characterId,
    const protocol::lobby::CharaInfo& charaInfo)
{
    std::optional<std::string_view> className = GetClassNameForId(ClassIdFromValue(charaInfo.currentClass));
    if (!className.has_value())
    {
        return MakeCharacterFailure(
            LobbyCharaMakeQueryError::InvalidRow,
            { db::DbError::QueryFailed, "make-character received an unsupported class id" });
    }

    std::uint64_t        rowsAffected = 0;
    LobbyCharaMakeResult workFailure;
    const bool           committed = db::RunTransaction(
        [&]()
        {
            const protocol::lobby::CharaInfoAppearance& appearance = charaInfo.appearance;

            const bool                     grantGmLevel5 = settings::Get<bool>("lobby.NEW_CHARACTER_GM_LEVEL_5");
            std::unique_ptr<db::ResultSet> core;
            if (grantGmLevel5)
            {
                core = db::PreparedStmt(
                    std::string(kMakeCharacterCoreWithGmLevelSql),
                    std::uint16_t{ 5 },
                    charaInfo.zoneId,
                    charaInfo.x,
                    charaInfo.y,
                    charaInfo.z,
                    charaInfo.rot,
                    charaInfo.guardian,
                    charaInfo.birthDay,
                    charaInfo.birthMonth,
                    charaInfo.initialTown,
                    charaInfo.tribe,
                    userId,
                    characterId);
            }
            else
            {
                core = db::PreparedStmt(
                    std::string(kMakeCharacterCoreSql),
                    charaInfo.zoneId,
                    charaInfo.x,
                    charaInfo.y,
                    charaInfo.z,
                    charaInfo.rot,
                    charaInfo.guardian,
                    charaInfo.birthDay,
                    charaInfo.birthMonth,
                    charaInfo.initialTown,
                    charaInfo.tribe,
                    userId,
                    characterId);
            }
            if (core == nullptr)
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character core write failed" });
                throw db::TransactionAbort{};
            }

            // The core update's (account_id, id, state) WHERE is the sole existence-and-ownership
            // gate on this make. If it changes no row the reservation is gone (deleted or
            // already finalized), so the dependent inserts below would write orphaned
            // appearance/class/hotbar rows against a character that no longer exists for
            // this account. Require the one reserved row; the failing status rolls back.
            if (core->RowsAffected() != 1)
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::NotFound,
                    { db::DbError::QueryFailed, "make-character found no reserved character to finalize" });
                throw db::TransactionAbort{};
            }
            rowsAffected += core->RowsAffected();

            if (!RunMakeCharacterWrite(
                    db::PreparedStmt(
                        std::string(kInsertMakeCharacterAppearanceSql),
                        characterId,
                        appearance.size,
                        appearance.voice,
                        appearance.skinColor,
                        appearance.hairStyle,
                        appearance.hairColor,
                        appearance.hairHighlightColor,
                        appearance.hairVariation,
                        appearance.eyeColor,
                        appearance.faceType,
                        appearance.faceEyebrows,
                        appearance.faceEyeShape,
                        appearance.faceIrisSize,
                        appearance.faceNose,
                        appearance.faceMouth,
                        appearance.faceFeatures,
                        appearance.ears,
                        appearance.characteristics,
                        appearance.characteristicsColor,
                        charaInfo.weapon1,
                        charaInfo.weapon2,
                        charaInfo.head,
                        charaInfo.body,
                        charaInfo.hands,
                        charaInfo.legs,
                        charaInfo.feet,
                        charaInfo.belt),
                    rowsAffected))
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character appearance write failed" });
                throw db::TransactionAbort{};
            }

            if (!RunMakeCharacterWrite(
                    db::PreparedStmt(MakeCharacterClassLevelSql(*className), characterId),
                    rowsAffected))
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character class level write failed" });
                throw db::TransactionAbort{};
            }

            if (!RunMakeCharacterWrite(
                    db::PreparedStmt(std::string(kInsertMakeCharacterClassExpSql), characterId),
                    rowsAffected))
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character class exp write failed" });
                throw db::TransactionAbort{};
            }

            if (!RunMakeCharacterWrite(
                    db::PreparedStmt(std::string(kInsertMakeCharacterParameterSaveSql), characterId, charaInfo.currentClass),
                    rowsAffected))
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character parameter save write failed" });
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> actionRows = db::PreparedStmt(
                std::string(kGetMakeCharacterDefaultActionsSql), charaInfo.currentClass);
            if (actionRows == nullptr)
            {
                workFailure = MakeCharacterFailure(
                    LobbyCharaMakeQueryError::QueryFailed,
                    { db::DbError::QueryFailed, "make-character default action query failed" });
                throw db::TransactionAbort{};
            }

            std::vector<std::uint32_t> actionIds;
            while (actionRows->Next())
            {
                if (actionRows->IsNull("id"))
                {
                    workFailure = MakeCharacterFailure(
                        LobbyCharaMakeQueryError::InvalidRow,
                        { db::DbError::QueryFailed, "make-character default action query returned an invalid row" });
                    throw db::TransactionAbort{};
                }

                actionIds.push_back(actionRows->Get<std::uint32_t>("id"));
            }

            if (actionIds.empty())
            {
                actionIds = GetLevelOneDefaultActionIdsForClass(charaInfo.currentClass);
            }

            // After the class's own commands: the opening battle lesson has these classes attack with it.
            if (IsDiscipleOfHandOrLand(ClassIdFromValue(charaInfo.currentClass)))
            {
                actionIds.push_back(kStoneThrowCommandId);
            }

            for (std::size_t index = 0; index < actionIds.size(); ++index)
            {
                if (!RunMakeCharacterWrite(
                        db::PreparedStmt(
                            std::string(kInsertMakeCharacterHotbarSql),
                            characterId,
                            charaInfo.currentClass,
                            static_cast<std::uint32_t>(index),
                            actionIds[index]),
                        rowsAffected))
                {
                    workFailure = MakeCharacterFailure(
                        LobbyCharaMakeQueryError::QueryFailed,
                        { db::DbError::QueryFailed, "make-character hotbar write failed" });
                    throw db::TransactionAbort{};
                }
            }

            constexpr std::string_view kSharedLinkshellEnabledKey =
                "lobby.SHARED_LINKSHELL_ENABLED";
            if (settings::Contains(kSharedLinkshellEnabledKey) &&
                settings::Get<bool>(kSharedLinkshellEnabledKey))
            {
                const auto failSharedLinkshell = [&workFailure](std::string_view message)
                {
                    workFailure = MakeCharacterFailure(
                        LobbyCharaMakeQueryError::QueryFailed,
                        { db::DbError::QueryFailed, std::string(message) });
                    throw db::TransactionAbort{};
                };

                const std::string policyKey =
                    settings::Get<std::string>("lobby.SHARED_LINKSHELL_KEY");
                const std::string displayName =
                    settings::Get<std::string>("lobby.SHARED_LINKSHELL_NAME");
                if (policyKey.empty() || displayName.empty())
                {
                    failSharedLinkshell("make-character shared linkshell setting is empty");
                }

                if (db::PreparedStmt(
                        std::string(kEnsureSharedLinkshellSql),
                        policyKey,
                        displayName,
                        social::kLinkshellRankMember) == nullptr)
                {
                    failSharedLinkshell("make-character shared linkshell ensure failed");
                }

                std::unique_ptr<db::ResultSet> lastId =
                    db::PreparedStmt(std::string(kSelectLastInsertIdSql));
                if (lastId == nullptr || !lastId->Next() || lastId->Get<std::uint64_t>(0) == 0)
                {
                    failSharedLinkshell("make-character shared linkshell id query failed");
                }
                const std::uint64_t linkshellId = lastId->Get<std::uint64_t>(0);

                std::unique_ptr<db::ResultSet> count = db::PreparedStmt(
                    std::string(kCountSharedLinkshellMembersSql), linkshellId);
                if (count == nullptr || !count->Next() || count->IsNull("member_count"))
                {
                    failSharedLinkshell("make-character shared linkshell member count failed");
                }

                // A full shared linkshell must not block character creation.
                if (count->Get<std::uint64_t>("member_count") >= social::kLinkshellMaxMembers)
                {
                    ShowWarningFmt(
                        "make-character: shared linkshell '{}' is full; character {} created without membership",
                        policyKey,
                        characterId);
                }
                else if (!RunMakeCharacterWrite(
                             db::PreparedStmt(
                                 std::string(kInsertSharedLinkshellMemberSql),
                                 characterId,
                                 linkshellId,
                                 social::kLinkshellRankMember),
                             rowsAffected))
                {
                    failSharedLinkshell("make-character shared linkshell membership write failed");
                }
            }
        });

    // A recorded work failure (error set) takes precedence and was already
    // rolled back; only a begin/commit failure maps to TransactionFailed here.
    if (workFailure.error != LobbyCharaMakeQueryError::None)
    {
        return workFailure;
    }
    if (!committed)
    {
        return MakeCharacterFailure(
            LobbyCharaMakeQueryError::TransactionFailed,
            { db::DbError::TransactionFailed, "make-character transaction failed" });
    }

    LobbyCharaMakeResult result;
    result.rowsAffected = rowsAffected;
    return result;
}

bool LobbyCharaMakeHandlerResult::Succeeded() const
{
    return error == LobbyError::None && command.has_value();
}

bool LobbyCharaMakeMutationResult::Succeeded() const
{
    return error == LobbyCharaMakeMutationError::None && dbStatus.Succeeded();
}

LobbyCharaMakeHandlerResult HandleCharacterModifyPacket(
    const protocol::SubPacket& subPacket)
{
    protocol::lobby::CharacterModifyPacketParseResult parsed =
        protocol::lobby::ParseCharacterModifyPacket(subPacket);
    if (!parsed.Succeeded())
    {
        LobbyCharaMakeHandlerResult result;
        result.error      = LobbyError::InvalidPacket;
        result.parseError = parsed.error;
        return result;
    }

    LobbyCharaMakeCommand command;
    command.action = ToAction(parsed.packet->command);
    command.packet = *parsed.packet;

    LobbyCharaMakeHandlerResult result;
    result.command = std::move(command);
    return result;
}

bool IsValidCharacterName(std::string_view name)
{
    const std::size_t space = name.find(' ');
    if (space == std::string_view::npos)
    {
        return false;
    }

    const std::string_view forename = name.substr(0, space);
    const std::string_view surname  = name.substr(space + 1);

    // find matched the first space; any second space stays inside surname, where the
    // letter-only check rejects it. That pins a valid name to exactly two parts.
    return IsValidNamePart(forename) && IsValidNamePart(surname);
}

} // namespace bahamut::lobby
