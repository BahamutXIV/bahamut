#include "retainer_roster.h"

#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <memory>

namespace bahamut::map
{

namespace
{

constexpr std::array<RetainerManagerCity, 3> kManagerCities = { {
    { kRetainerManagerLimsa, 3001101, 133 },
    { kRetainerManagerUldah, 3002101, 175 },
    { kRetainerManagerGridania, 3003101, 155 },
} };

constexpr std::string_view kCountRetainersSql =
    "SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?";

// Retainer names are unique across all owners and compared without case.
// FOR UPDATE locks the scanned rows and gaps, so a second hire of the same name
// waits for this transaction instead of inserting beside it.
constexpr std::string_view kSelectRetainerNameSql =
    "SELECT id FROM retainers WHERE LOWER(name) = ? FOR UPDATE";

constexpr std::string_view kInsertRetainerSql =
    "INSERT INTO retainers (name, actor_class_id, cd_id_offset, place_name, conditions, level) "
    "VALUES (?, ?, 0, ?, 0, 1)";

constexpr std::string_view kSelectInsertedIdSql = "SELECT LAST_INSERT_ID() AS id";

constexpr std::string_view kInsertCharaRetainerSql =
    "INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)";

constexpr std::string_view kLockCharaRetainerSql =
    "SELECT retainer_id FROM chara_retainers WHERE character_id = ? AND retainer_id = ? FOR UPDATE";

// Other characters linked to the same retainer. The rows stay locked so the
// last owner cannot be released twice at once.
constexpr std::string_view kLockOtherOwnersSql =
    "SELECT character_id FROM chara_retainers WHERE retainer_id = ? AND character_id <> ? FOR UPDATE";

constexpr std::string_view kDeleteRetainerInventorySql = "DELETE FROM retainer_inventory WHERE retainer_id = ?";

constexpr std::string_view kDeleteCharaRetainerSql =
    "DELETE FROM chara_retainers WHERE character_id = ? AND retainer_id = ?";

constexpr std::string_view kDeleteRetainerSql = "DELETE FROM retainers WHERE id = ?";

constexpr std::string_view kSelectBazaarModelingSql =
    "SELECT bazaar_modeling FROM retainers "
    "INNER JOIN chara_retainers ON chara_retainers.retainer_id = retainers.id "
    "WHERE chara_retainers.character_id = ? AND retainers.id = ?";

constexpr std::string_view kUpdateBazaarModelingSql =
    "UPDATE retainers SET bazaar_modeling = ? WHERE id = ? AND id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?)";

[[nodiscard]] RetainerRosterResultCode toRosterResultCode(const InventoryTransactionDetail& detail)
{
    switch (InventoryResultCode(detail))
    {
        case InventorySaveResult::Saved:
            return RetainerRosterResultCode::Saved;
        case InventorySaveResult::Unknown:
            return RetainerRosterResultCode::Unknown;
        case InventorySaveResult::NotSaved:
            break;
    }
    return RetainerRosterResultCode::NotSaved;
}

[[nodiscard]] bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

[[nodiscard]] bool isAsciiLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

[[nodiscard]] std::string asciiLower(std::string_view text)
{
    std::string lowered(text);
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](char c)
                   {
                       return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
                   });
    return lowered;
}

[[nodiscard]] bool writeAffectedOne(std::unique_ptr<db::ResultSet> rows)
{
    return rows != nullptr && rows->RowsAffected() == 1;
}

} // namespace

std::optional<RetainerManagerCity> FindRetainerManagerCity(std::uint32_t managerClassId)
{
    const auto found = std::find_if(kManagerCities.begin(), kManagerCities.end(), [&](const RetainerManagerCity& city)
                                    {
                                        return city.managerClassId == managerClassId;
                                    });
    if (found == kManagerCities.end())
    {
        return std::nullopt;
    }
    return *found;
}

RetainerNameCheck CheckRetainerName(std::string_view raw)
{
    std::size_t first = 0;
    std::size_t last  = raw.size();
    while (first < last && isAsciiSpace(raw[first]))
    {
        ++first;
    }
    while (last > first && isAsciiSpace(raw[last - 1]))
    {
        --last;
    }
    const std::string_view trimmed = raw.substr(first, last - first);

    if (trimmed.empty())
    {
        return { RetainerNameError::Empty, {} };
    }
    if (trimmed.size() > kMaxRetainerNameLength)
    {
        return { RetainerNameError::TooLong, {} };
    }
    if (!std::all_of(trimmed.begin(), trimmed.end(), isAsciiLetter))
    {
        return { RetainerNameError::NotLetters, {} };
    }
    return { RetainerNameError::None, std::string(trimmed) };
}

std::string_view ToString(RetainerRosterResultCode resultCode) noexcept
{
    switch (resultCode)
    {
        case RetainerRosterResultCode::NotSaved:
            return "not_saved";
        case RetainerRosterResultCode::Saved:
            return "saved";
        case RetainerRosterResultCode::Unknown:
            return "unknown";
    }
    return "unknown";
}

std::string_view ToString(RetainerHireError error) noexcept
{
    switch (error)
    {
        case RetainerHireError::None:
            return "";
        case RetainerHireError::InvalidRequest:
            return "invalid_request";
        case RetainerHireError::UnknownManager:
            return "unknown_manager";
        case RetainerHireError::CandidateOutOfRange:
            return "candidate_out_of_range";
        case RetainerHireError::InvalidName:
            return "invalid_name";
        case RetainerHireError::LimitReached:
            return "limit_reached";
        case RetainerHireError::NameTaken:
            return "name_taken";
        case RetainerHireError::RepositoryFailed:
            return "repository_failed";
    }
    return "repository_failed";
}

std::string_view ToString(RetainerReleaseError error) noexcept
{
    switch (error)
    {
        case RetainerReleaseError::None:
            return "";
        case RetainerReleaseError::InvalidRequest:
            return "invalid_request";
        case RetainerReleaseError::NotOwned:
            return "not_owned";
        case RetainerReleaseError::NotEmpty:
            return "not_empty";
        case RetainerReleaseError::RepositoryFailed:
            return "repository_failed";
    }
    return "repository_failed";
}

RetainerHireResult HireRetainer(const RetainerHireRequest& request)
{
    RetainerHireResult result;
    if (request.characterId == 0)
    {
        result.error = RetainerHireError::InvalidRequest;
        return result;
    }
    const std::optional<RetainerManagerCity> city = FindRetainerManagerCity(request.managerClassId);
    if (!city.has_value())
    {
        result.error = RetainerHireError::UnknownManager;
        return result;
    }
    if (request.candidateClassId < city->firstCandidate ||
        request.candidateClassId >= city->firstCandidate + kRetainerCandidatesPerCity)
    {
        result.error = RetainerHireError::CandidateOutOfRange;
        return result;
    }
    RetainerNameCheck name = CheckRetainerName(request.name);
    if (name.error != RetainerNameError::None)
    {
        result.error     = RetainerHireError::InvalidName;
        result.nameError = name.error;
        return result;
    }

    // The count and the name are checked again under the character row lock and
    // the name scan lock, so a concurrent hire cannot pass the same checks.
    std::uint32_t              retainerId = 0;
    InventoryTransactionDetail detail;
    static_cast<void>(RunTransaction(
        [&]()
        {
            const auto fail = [&](RetainerHireError error)
            {
                result.error = error;
                throw TransactionAbort{};
            };

            const CharacterRepositoryError characterLock = LockCharacterRow(request.characterId);
            if (characterLock != CharacterRepositoryError::None)
            {
                fail(characterLock == CharacterRepositoryError::NotFound ? RetainerHireError::InvalidRequest : RetainerHireError::RepositoryFailed);
            }

            auto count = db::PreparedStmt(std::string(kCountRetainersSql), request.characterId);
            if (count == nullptr || !count->Next())
            {
                fail(RetainerHireError::RepositoryFailed);
            }
            if (count->Get<std::uint64_t>("total") >= kMaxRetainersPerCharacter)
            {
                fail(RetainerHireError::LimitReached);
            }

            auto taken = db::PreparedStmt(std::string(kSelectRetainerNameSql), asciiLower(name.name));
            if (taken == nullptr)
            {
                fail(RetainerHireError::RepositoryFailed);
            }
            if (taken->Next())
            {
                fail(RetainerHireError::NameTaken);
            }

            if (!writeAffectedOne(db::PreparedStmt(
                    std::string(kInsertRetainerSql), name.name, request.candidateClassId, static_cast<std::uint32_t>(city->placeName))))
            {
                fail(RetainerHireError::RepositoryFailed);
            }
            auto inserted = db::PreparedStmt(std::string(kSelectInsertedIdSql));
            if (inserted == nullptr || !inserted->Next())
            {
                fail(RetainerHireError::RepositoryFailed);
            }
            retainerId = inserted->Get<std::uint32_t>("id");
            if (retainerId == 0 ||
                !writeAffectedOne(db::PreparedStmt(std::string(kInsertCharaRetainerSql), request.characterId, retainerId)))
            {
                fail(RetainerHireError::RepositoryFailed);
            }
        },
        &detail));

    result.resultCode = toRosterResultCode(detail);
    if (result.resultCode == RetainerRosterResultCode::Saved)
    {
        result.error      = RetainerHireError::None;
        result.retainerId = retainerId;
        result.name       = std::move(name.name);
        return result;
    }
    // A refusal keeps its own error; any other failed transaction is a repository failure.
    if (result.error == RetainerHireError::None)
    {
        result.error = RetainerHireError::RepositoryFailed;
    }
    return result;
}

std::optional<bool> CanHireRetainer(std::uint32_t characterId)
{
    // Advisory only: no lock and no transaction; HireRetainer rechecks under the row lock.
    auto count = db::PreparedStmt(std::string(kCountRetainersSql), characterId);
    if (count == nullptr || !count->Next())
    {
        return std::nullopt;
    }
    return count->Get<std::uint64_t>("total") < kMaxRetainersPerCharacter;
}

std::optional<bool> GetRetainerBazaarModeling(std::uint32_t characterId, std::uint32_t retainerId)
{
    auto row = db::PreparedStmt(std::string(kSelectBazaarModelingSql), characterId, retainerId);
    if (row == nullptr || !row->Next())
    {
        return std::nullopt;
    }
    return row->Get<bool>("bazaar_modeling");
}

bool SetRetainerBazaarModeling(std::uint32_t characterId, std::uint32_t retainerId, bool enabled)
{
    return db::PreparedStmt(std::string(kUpdateBazaarModelingSql), static_cast<std::uint32_t>(enabled ? 1U : 0U), retainerId, characterId) != nullptr;
}

RetainerReleaseResult ReleaseRetainer(std::uint32_t characterId, std::uint32_t retainerId)
{
    RetainerReleaseResult result;
    if (characterId == 0 || retainerId == 0)
    {
        result.error = RetainerReleaseError::InvalidRequest;
        return result;
    }

    InventoryTransactionDetail detail;
    static_cast<void>(RunTransaction(
        [&]()
        {
            const auto fail = [&](RetainerReleaseError error)
            {
                result.error = error;
                throw TransactionAbort{};
            };

            // Same lock order as a transfer: character, then retainer, so a
            // concurrent entrust either lands before the check or waits.
            const CharacterRepositoryError characterLock = LockCharacterRow(characterId);
            if (characterLock != CharacterRepositoryError::None)
            {
                fail(characterLock == CharacterRepositoryError::NotFound ? RetainerReleaseError::InvalidRequest : RetainerReleaseError::RepositoryFailed);
            }
            auto link = db::PreparedStmt(std::string(kLockCharaRetainerSql), characterId, retainerId);
            if (link == nullptr)
            {
                fail(RetainerReleaseError::RepositoryFailed);
            }
            if (!link->Next())
            {
                fail(RetainerReleaseError::NotOwned);
            }
            auto retainerRow = db::PreparedStmt(std::string(kLockRetainerRowSql), retainerId);
            if (retainerRow == nullptr || !retainerRow->Next())
            {
                fail(RetainerReleaseError::RepositoryFailed);
            }

            auto otherOwners = db::PreparedStmt(std::string(kLockOtherOwnersSql), retainerId, characterId);
            if (otherOwners == nullptr)
            {
                fail(RetainerReleaseError::RepositoryFailed);
            }
            const bool shared = otherOwners->Next();

            // Gil is an item of the crystals-and-gil package, so one row in any
            // package covers items and gil.
            for (const std::uint16_t packageId : kRetainerLoadedItemPackages)
            {
                auto held = db::PreparedStmt(std::string(kGetRetainerPackageImageSql), retainerId, packageId);
                if (held == nullptr)
                {
                    fail(RetainerReleaseError::RepositoryFailed);
                }
                if (held->Next())
                {
                    fail(RetainerReleaseError::NotEmpty);
                }
            }

            // A retainer another character is still linked to keeps its row; only
            // the final owner's release deletes it.
            if (!writeAffectedOne(db::PreparedStmt(std::string(kDeleteCharaRetainerSql), characterId, retainerId)))
            {
                fail(RetainerReleaseError::RepositoryFailed);
            }
            if (shared)
            {
                return;
            }
            if (db::PreparedStmt(std::string(kDeleteRetainerInventorySql), retainerId) == nullptr ||
                !writeAffectedOne(db::PreparedStmt(std::string(kDeleteRetainerSql), retainerId)))
            {
                fail(RetainerReleaseError::RepositoryFailed);
            }
        },
        &detail));

    result.resultCode = toRosterResultCode(detail);
    if (result.resultCode == RetainerRosterResultCode::Saved)
    {
        result.error = RetainerReleaseError::None;
        return result;
    }
    if (result.error == RetainerReleaseError::None)
    {
        result.error = RetainerReleaseError::RepositoryFailed;
    }
    return result;
}

} // namespace bahamut::map
