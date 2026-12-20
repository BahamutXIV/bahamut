#pragma once

#include "actor/character_persistence.h"
#include "crypto/world_session_key.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace bahamut::map
{

// World writes a fresh key into chara_sessions for every new zone
// registration and deletes the row when the login ends. A Map writes a
// character only while the row still holds the key it loaded, so every writer
// retained from an older login is rejected once a newer one starts.
inline constexpr std::string_view kLockCharacterSessionKeySql =
    "SELECT session_key FROM chara_sessions WHERE character_id = ? FOR UPDATE";
inline constexpr std::string_view kReadCharacterSessionKeySql =
    "SELECT session_key FROM chara_sessions WHERE character_id = ?";

using crypto::CharacterSessionKey;

enum class CharacterSessionOwnership
{
    Owned,
    Superseded,
    Unavailable
};

// The session key each character was loaded under by one Map runtime. A later
// load replaces it; nothing else removes it.
class CharacterSessionKeys
{
public:
    // A missing key forgets the character, so its writers go unchecked.
    void                                             Record(std::uint32_t characterId, const std::optional<CharacterSessionKey>& key);
    [[nodiscard]] std::optional<CharacterSessionKey> Expected(std::uint32_t characterId) const;

private:
    friend class SuspendCharacterSessionOwnership;
    friend class AdmissionCharacterSessionKey;

    std::unordered_map<std::uint32_t, CharacterSessionKey> keys_;
    bool                                                   suspended_ = false;
};

// Makes a runtime's keys the ones this thread's writers check, for the scope's
// lifetime; null disables the check. Scopes nest and restore the previous set.
class ActiveCharacterSessionKeys
{
public:
    explicit ActiveCharacterSessionKeys(CharacterSessionKeys* keys);
    ~ActiveCharacterSessionKeys();

    ActiveCharacterSessionKeys(const ActiveCharacterSessionKeys&)            = delete;
    ActiveCharacterSessionKeys& operator=(const ActiveCharacterSessionKeys&) = delete;

private:
    CharacterSessionKeys* previous_ = nullptr;
};

// Lifts the active ownership check for the scope's lifetime, or with false
// enforces it again inside a lifted scope; the previous state returns
// afterwards. Lifted where a newer login acts for a character: its admission
// load, and the settlement of reload transactions an older login left on
// this Map (an owner exception to rejecting retained writers), so their
// saved outcome is kept and both logins can proceed. New progress inside a
// settlement, such as an EXP award, enforces it again.
class SuspendCharacterSessionOwnership
{
public:
    explicit SuspendCharacterSessionOwnership(bool suspended = true);
    ~SuspendCharacterSessionOwnership();

    SuspendCharacterSessionOwnership(const SuspendCharacterSessionOwnership&)            = delete;
    SuspendCharacterSessionOwnership& operator=(const SuspendCharacterSessionOwnership&) = delete;

private:
    CharacterSessionKeys* keys_     = nullptr;
    bool                  previous_ = false;
};

[[nodiscard]] bool                               CharacterSessionOwnershipActive();
[[nodiscard]] std::optional<CharacterSessionKey> ActiveCharacterSessionKey(std::uint32_t characterId);

// Inside an open transaction: locks the row and compares its key with the
// active expectation; a missing row is Superseded. Owned without an
// expectation, issuing no query.
[[nodiscard]] CharacterSessionOwnership LockCharacterSessionOwnership(std::uint32_t characterId);

// Outside a transaction: an unlocked comparison, for discarding retained work.
// Keys are never reused, so a Superseded answer stays true.
[[nodiscard]] CharacterSessionOwnership ReadCharacterSessionOwnership(std::uint32_t characterId);

// Inside the admission load transaction: locks the row and reads the key the
// new registration writes under, if World wrote one. Nothing is applied yet.
[[nodiscard]] CharacterRepositoryError ReadAdmissionSessionKey(
    std::uint32_t                       characterId,
    std::optional<CharacterSessionKey>& key);

// Checks an admission's own writes, such as title normalization, against its
// key for the scope's lifetime; the older expectation returns afterwards, so
// the older login's teardown writes stay rejected.
class AdmissionCharacterSessionKey
{
public:
    AdmissionCharacterSessionKey(std::uint32_t characterId, const std::optional<CharacterSessionKey>& key);
    ~AdmissionCharacterSessionKey();

    AdmissionCharacterSessionKey(const AdmissionCharacterSessionKey&)            = delete;
    AdmissionCharacterSessionKey& operator=(const AdmissionCharacterSessionKey&) = delete;

private:
    CharacterSessionKeys*              keys_        = nullptr;
    std::uint32_t                      characterId_ = 0;
    std::optional<CharacterSessionKey> previous_;
};

// Applies an admission's key as the active expectation once its session
// replaces any older one, so a failed Begin leaves the old one intact.
void ApplyCharacterSessionKey(std::uint32_t characterId, const std::optional<CharacterSessionKey>& key);

// Runs a single-statement character save in one transaction under the
// ownership check. Without an active expectation it runs the save unchanged.
[[nodiscard]] CharacterSaveResult RunOwnedCharacterSave(
    std::uint32_t                               characterId,
    const std::function<CharacterSaveResult()>& save);

} // namespace bahamut::map
