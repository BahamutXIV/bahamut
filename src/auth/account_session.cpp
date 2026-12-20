#include "auth/account_session.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include <openssl/rand.h>

namespace bahamut::auth
{
namespace
{

constexpr char kHexAlphabet[] = "0123456789abcdef";

std::string HexEncode(const std::uint8_t* bytes, std::size_t length)
{
    std::string output;
    output.resize(length * 2);
    for (std::size_t index = 0; index < length; ++index)
    {
        output[(index * 2) + 0] = kHexAlphabet[(bytes[index] >> 4) & 0x0F];
        output[(index * 2) + 1] = kHexAlphabet[bytes[index] & 0x0F];
    }
    return output;
}

} // namespace

std::string OpenSslSessionIdGenerator::Generate()
{
    std::array<std::uint8_t, kAccountSessionIdRandomBytes> buffer{};
    if (RAND_bytes(buffer.data(), static_cast<int>(buffer.size())) != 1)
    {
        return {};
    }
    return HexEncode(buffer.data(), buffer.size());
}

AccountSessionCreateResult CreateAccountSession(
    ISessionIdGenerator& generator,
    std::uint32_t        accountId,
    std::chrono::seconds ttl)
{
    AccountSessionCreateResult result;
    result.ttl = ttl;

    std::string sessionId = generator.Generate();
    if (sessionId.size() != kAccountSessionIdLength)
    {
        result.error = AccountSessionQueryError::RandomSourceUnavailable;
        return result;
    }

    // BoundValue has no 64-bit slot. A session ttl fits comfortably under
    // 2^32 seconds.
    const std::uint32_t ttlSeconds = static_cast<std::uint32_t>(ttl.count());

    std::unique_ptr<db::ResultSet> insertResult = db::PreparedStmt(
        std::string(kInsertAccountSessionSql),
        sessionId,
        accountId,
        ttlSeconds);
    if (insertResult == nullptr)
    {
        result.error = AccountSessionQueryError::QueryFailed;
        return result;
    }

    result.sessionId = std::move(sessionId);
    return result;
}

} // namespace bahamut::auth
