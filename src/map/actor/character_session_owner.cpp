#include "character_session_owner.h"

#include "db/database.h"
#include "inventory/item_persistence.h"

#include <algorithm>
#include <string>

namespace bahamut::map
{
namespace
{

thread_local CharacterSessionKeys* activeKeys = nullptr;

enum class StoredKey
{
    Present,
    Missing,
    Failed
};

[[nodiscard]] StoredKey readKey(std::string_view sql, std::uint32_t characterId, CharacterSessionKey& key)
{
    auto rows = db::PreparedStmt(std::string(sql), characterId);
    if (!rows)
    {
        return StoredKey::Failed;
    }
    if (!rows->Next())
    {
        return StoredKey::Missing;
    }
    const std::string bytes = rows->GetBlobBytes("session_key");
    if (bytes.size() != key.size())
    {
        return StoredKey::Failed;
    }
    std::copy(bytes.begin(), bytes.end(), key.begin());
    return StoredKey::Present;
}

[[nodiscard]] CharacterSessionOwnership Compare(std::string_view sql, std::uint32_t characterId, const CharacterSessionKey& expected)
{
    CharacterSessionKey stored{};
    switch (readKey(sql, characterId, stored))
    {
        case StoredKey::Present:
            return stored == expected ? CharacterSessionOwnership::Owned : CharacterSessionOwnership::Superseded;
        case StoredKey::Missing:
            // The login ended; nothing may write for it any more.
            return CharacterSessionOwnership::Superseded;
        case StoredKey::Failed:
            break;
    }
    return CharacterSessionOwnership::Unavailable;
}

} // namespace

void CharacterSessionKeys::Record(std::uint32_t characterId, const std::optional<CharacterSessionKey>& key)
{
    if (key)
    {
        keys_.insert_or_assign(characterId, *key);
    }
    else
    {
        keys_.erase(characterId);
    }
}

std::optional<CharacterSessionKey> CharacterSessionKeys::Expected(std::uint32_t characterId) const
{
    if (suspended_)
    {
        return std::nullopt;
    }
    const auto found = keys_.find(characterId);
    return found == keys_.end() ? std::nullopt : std::optional<CharacterSessionKey>(found->second);
}

ActiveCharacterSessionKeys::ActiveCharacterSessionKeys(CharacterSessionKeys* keys)
: previous_(activeKeys)
{
    activeKeys = keys;
}

ActiveCharacterSessionKeys::~ActiveCharacterSessionKeys()
{
    activeKeys = previous_;
}

SuspendCharacterSessionOwnership::SuspendCharacterSessionOwnership(bool suspended)
: keys_(activeKeys)
{
    if (keys_ != nullptr)
    {
        previous_         = keys_->suspended_;
        keys_->suspended_ = suspended;
    }
}

SuspendCharacterSessionOwnership::~SuspendCharacterSessionOwnership()
{
    if (keys_ != nullptr)
    {
        keys_->suspended_ = previous_;
    }
}

bool CharacterSessionOwnershipActive()
{
    return activeKeys != nullptr;
}

std::optional<CharacterSessionKey> ActiveCharacterSessionKey(std::uint32_t characterId)
{
    return activeKeys == nullptr ? std::nullopt : activeKeys->Expected(characterId);
}

CharacterSessionOwnership LockCharacterSessionOwnership(std::uint32_t characterId)
{
    const auto expected = ActiveCharacterSessionKey(characterId);
    if (!expected)
    {
        return CharacterSessionOwnership::Owned;
    }
    return Compare(kLockCharacterSessionKeySql, characterId, *expected);
}

CharacterSessionOwnership ReadCharacterSessionOwnership(std::uint32_t characterId)
{
    const auto expected = ActiveCharacterSessionKey(characterId);
    if (!expected)
    {
        return CharacterSessionOwnership::Owned;
    }
    return Compare(kReadCharacterSessionKeySql, characterId, *expected);
}

CharacterRepositoryError ReadAdmissionSessionKey(
    std::uint32_t                       characterId,
    std::optional<CharacterSessionKey>& key)
{
    CharacterSessionKey stored{};
    switch (readKey(kLockCharacterSessionKeySql, characterId, stored))
    {
        case StoredKey::Present:
            key = stored;
            return CharacterRepositoryError::None;
        case StoredKey::Missing:
            // No World claim for this login; its writers stay unchecked.
            key.reset();
            return CharacterRepositoryError::None;
        case StoredKey::Failed:
            break;
    }
    return CharacterRepositoryError::QueryFailed;
}

AdmissionCharacterSessionKey::AdmissionCharacterSessionKey(
    std::uint32_t                             characterId,
    const std::optional<CharacterSessionKey>& key)
: keys_(activeKeys)
, characterId_(characterId)
{
    if (keys_ != nullptr)
    {
        const auto found = keys_->keys_.find(characterId);
        if (found != keys_->keys_.end())
        {
            previous_ = found->second;
        }
        keys_->Record(characterId, key);
    }
}

AdmissionCharacterSessionKey::~AdmissionCharacterSessionKey()
{
    if (keys_ != nullptr)
    {
        keys_->Record(characterId_, previous_);
    }
}

void ApplyCharacterSessionKey(std::uint32_t characterId, const std::optional<CharacterSessionKey>& key)
{
    if (activeKeys != nullptr)
    {
        activeKeys->Record(characterId, key);
    }
}

CharacterSaveResult RunOwnedCharacterSave(
    std::uint32_t                               characterId,
    const std::function<CharacterSaveResult()>& save)
{
    if (!ActiveCharacterSessionKey(characterId))
    {
        return save();
    }
    // The row lock orders this save against World's claim; a save after it is rejected.
    return RunCharacterTransaction(characterId, save).save;
}

} // namespace bahamut::map
