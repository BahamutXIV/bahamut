#pragma once

#include "crypto/world_session_key.h"
#include "db/database.h"
#include "protocol/opcodes.h"

#include <cstdint>
#include <string_view>

namespace bahamut::world
{

inline constexpr std::string_view kFindWorldSessionKeySql =
    "SELECT character_id FROM world_admission_credentials "
    "WHERE session_key_hash = ? AND server_id = ? AND channel = ? "
    "AND expires_at > CURRENT_TIMESTAMP(6) LIMIT 1";
inline constexpr std::string_view kConsumeWorldSessionKeySql =
    "DELETE FROM world_admission_credentials WHERE session_key_hash = ? AND character_id = ? "
    "AND server_id = ? AND channel = ? AND expires_at > CURRENT_TIMESTAMP(6)";

enum class WorldSessionKeyConsumeError
{
    None,
    MissingOrExpired,
    QueryFailed,
    DigestFailed
};

struct WorldSessionKeyLookupResult
{
    WorldSessionKeyConsumeError error = WorldSessionKeyConsumeError::None;
    db::DbStatus                dbStatus;
    std::uint32_t               characterId = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] WorldSessionKeyLookupResult FindWorldSessionKey(
    std::uint32_t            credential,
    std::uint16_t            serverId,
    protocol::ConnectionType channel);

[[nodiscard]] WorldSessionKeyConsumeError ConsumeWorldSessionKey(
    std::uint32_t            credential,
    std::uint32_t            characterId,
    std::uint16_t            serverId,
    protocol::ConnectionType channel,
    db::DbStatus&            dbStatus);

} // namespace bahamut::world
