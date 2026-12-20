#pragma once

#include "crypto/world_session_key.h"
#include "db/database.h"

#include <chrono>
#include <cstdint>
#include <string_view>

namespace bahamut::lobby
{

inline constexpr std::string_view kDeletePendingWorldSessionKeysSql =
    "DELETE FROM world_admission_credentials WHERE character_id = ? AND server_id = ?";
inline constexpr std::string_view kInsertWorldSessionKeysSql =
    "INSERT INTO world_admission_credentials "
    "(session_key_hash, account_id, character_id, server_id, channel, issued_at, expires_at) "
    "VALUES (?, ?, ?, ?, 1, CURRENT_TIMESTAMP(6), TIMESTAMPADD(SECOND, ?, CURRENT_TIMESTAMP(6))), "
    "(?, ?, ?, ?, 2, CURRENT_TIMESTAMP(6), TIMESTAMPADD(SECOND, ?, CURRENT_TIMESTAMP(6)))";

enum class WorldSessionKeyIssueError
{
    None,
    RandomSourceUnavailable,
    DigestFailed,
    QueryFailed,
    TransactionFailed
};

struct WorldSessionKeyIssueResult
{
    WorldSessionKeyIssueError error = WorldSessionKeyIssueError::None;
    db::DbStatus              dbStatus;
    std::uint32_t             credential = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] WorldSessionKeyIssueResult IssueWorldSessionKey(
    crypto::IWorldSessionKeyGenerator& generator,
    std::uint32_t                      accountId,
    std::uint32_t                      characterId,
    std::uint16_t                      serverId,
    std::chrono::seconds               expiry);

[[nodiscard]] WorldSessionKeyIssueResult IssueWorldSessionKey(
    std::uint32_t        accountId,
    std::uint32_t        characterId,
    std::uint16_t        serverId,
    std::chrono::seconds expiry);

} // namespace bahamut::lobby
