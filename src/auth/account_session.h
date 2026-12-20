#pragma once

#include "auth/account_session_lookup.h"
#include "db/database.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace bahamut::auth
{

inline constexpr std::size_t kAccountSessionIdRandomBytes = 28;
// The id is the random bytes rendered as hex, two characters per byte.
inline constexpr std::size_t          kAccountSessionIdLength = kAccountSessionIdRandomBytes * 2;
inline constexpr std::chrono::seconds kAccountSessionDefaultTtl{ 60 * 60 * 24 };

inline constexpr std::string_view kInsertAccountSessionSql =
    "INSERT INTO accounts_sessions (id, account_id, expires_at) "
    "VALUES (?, ?, DATE_ADD(NOW(), INTERVAL ? SECOND))";

struct AccountSessionCreateResult
{
    AccountSessionQueryError error = AccountSessionQueryError::None;
    std::string              sessionId;
    std::chrono::seconds     ttl{ 0 };

    [[nodiscard]] bool Succeeded() const
    {
        return error == AccountSessionQueryError::None && !sessionId.empty();
    }
};

class ISessionIdGenerator
{
public:
    virtual ~ISessionIdGenerator() = default;

    [[nodiscard]] virtual std::string Generate() = 0;
};

class OpenSslSessionIdGenerator final : public ISessionIdGenerator
{
public:
    [[nodiscard]] std::string Generate() override;
};

// Generates a fresh session id and inserts the account session row.
[[nodiscard]] AccountSessionCreateResult CreateAccountSession(
    ISessionIdGenerator& generator,
    std::uint32_t        accountId,
    std::chrono::seconds ttl);

} // namespace bahamut::auth
