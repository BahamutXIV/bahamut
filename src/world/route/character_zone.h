#pragma once

#include "crypto/world_session_key.h"
#include "db/database.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::world
{

inline constexpr std::string_view kLoadCharacterZoneSql =
    "SELECT current_zone_id, destination_zone_id, name, current_active_linkshell "
    "FROM chara WHERE id = ? AND state = 2 LIMIT 1";
inline constexpr std::string_view kLoadCharacterJailSql =
    "SELECT zone_id FROM chara_jail WHERE character_id = ? LIMIT 1";
// A zero lock wait keeps World's loop from queueing behind a Map writer that
// still holds the row, or the gap where a closed login's row was; the
// waiting admission retries instead.
inline constexpr std::string_view kReadLockWaitTimeoutSql =
    "SELECT @@SESSION.innodb_lock_wait_timeout AS lock_wait_timeout";
inline constexpr std::string_view kSetLockWaitTimeoutSql =
    "SET SESSION innodb_lock_wait_timeout = ?";
inline constexpr std::string_view kClaimCharacterSessionSql =
    "INSERT INTO chara_sessions (character_id, session_key) VALUES (?, ?) "
    "ON DUPLICATE KEY UPDATE session_key = VALUES(session_key)";
inline constexpr std::string_view kReleaseCharacterSessionSql =
    "DELETE FROM chara_sessions WHERE character_id = ? AND session_key = ?";

enum class CharacterZoneRepositoryError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow
};

enum class WorldRequestZoneResolveStatus
{
    Resolved,
    FallbackNoRepository,
    FallbackNoSessionId,
    FallbackLoadFailed
};

struct CharacterZoneRecord
{
    std::uint32_t currentZoneId     = 0;
    std::uint32_t destinationZoneId = 0;
    std::string   name;
    std::string   activeLinkshellName;
    bool          jailed = false;

    [[nodiscard]] std::uint32_t EffectiveZoneId() const;
};

struct CharacterZoneLoadResult
{
    CharacterZoneRepositoryError       error = CharacterZoneRepositoryError::None;
    db::DbStatus                       dbStatus;
    std::optional<CharacterZoneRecord> zone;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldRequestZoneResolveResult
{
    WorldRequestZoneResolveStatus status          = WorldRequestZoneResolveStatus::FallbackNoRepository;
    std::uint32_t                 sessionId       = 0;
    std::uint32_t                 zoneId          = 0;
    CharacterZoneRepositoryError  repositoryError = CharacterZoneRepositoryError::None;
    db::DbStatus                  dbStatus;

    [[nodiscard]] bool Resolved() const;
};

[[nodiscard]] CharacterZoneLoadResult LoadCharacterZone(std::uint32_t characterId);

enum class CharacterSessionClaim
{
    Claimed,
    Busy,
    Failed
};

struct CharacterSessionClaimResult
{
    CharacterSessionClaim       result = CharacterSessionClaim::Failed;
    crypto::CharacterSessionKey key{};
};

// Every new zone registration writes a fresh key into chara_sessions, so Map
// writers retained from an older login are rejected from then on.
[[nodiscard]] CharacterSessionClaimResult ClaimCharacterSession(std::uint32_t characterId);

// A closed login removes its row; a newer login's key is never removed.
void ReleaseCharacterSession(std::uint32_t characterId, const crypto::CharacterSessionKey& key);

[[nodiscard]] WorldRequestZoneResolveResult ResolveWorldRequestCurrentZoneId(
    std::span<const std::uint8_t> bytes,
    std::uint32_t                 fallbackZoneId,
    bool                          characterZoneResolverAvailable);

} // namespace bahamut::world
