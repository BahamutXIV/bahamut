#include "data/world_session_key.h"

#include <memory>
#include <stdexcept>
#include <string>

namespace bahamut::lobby
{
namespace
{

class TransactionAbort final : public std::runtime_error
{
public:
    TransactionAbort()
    : std::runtime_error("world admission transaction aborted")
    {
    }
};

} // namespace

bool WorldSessionKeyIssueResult::Succeeded() const
{
    return error == WorldSessionKeyIssueError::None && dbStatus.Succeeded() && credential != 0;
}

WorldSessionKeyIssueResult IssueWorldSessionKey(
    crypto::IWorldSessionKeyGenerator& generator,
    std::uint32_t                      accountId,
    std::uint32_t                      characterId,
    std::uint16_t                      serverId,
    std::chrono::seconds               expiry)
{
    const std::optional<std::uint32_t> credential = generator.Generate();
    if (!credential.has_value() || *credential == 0)
    {
        return { WorldSessionKeyIssueError::RandomSourceUnavailable, {}, 0 };
    }

    std::optional<crypto::WorldSessionKeyDigest> digest =
        crypto::HashWorldSessionKey(*credential);
    if (!digest.has_value())
    {
        return { WorldSessionKeyIssueError::DigestFailed, {}, 0 };
    }

    WorldSessionKeyIssueResult result;
    const std::uint32_t        expirySeconds = static_cast<std::uint32_t>(expiry.count());
    try
    {
        if (!db::TransactionStart())
        {
            return {
                WorldSessionKeyIssueError::TransactionFailed,
                { db::DbError::TransactionFailed, "world admission transaction start failed" },
                0
            };
        }

        std::unique_ptr<db::ResultSet> deleted = db::PreparedStmt(
            std::string(kDeletePendingWorldSessionKeysSql),
            characterId,
            serverId);
        if (deleted == nullptr)
        {
            throw TransactionAbort();
        }

        crypto::WorldSessionKeyDigest  zoneDigest = *digest;
        crypto::WorldSessionKeyDigest  chatDigest = *digest;
        std::unique_ptr<db::ResultSet> inserted   = db::PreparedStmt(
            std::string(kInsertWorldSessionKeysSql),
            zoneDigest,
            accountId,
            characterId,
            serverId,
            expirySeconds,
            chatDigest,
            accountId,
            characterId,
            serverId,
            expirySeconds);
        if (inserted == nullptr || inserted->RowsAffected() != 2)
        {
            throw TransactionAbort();
        }

        if (!db::TransactionCommit())
        {
            db::TransactionRollback();
            return {
                WorldSessionKeyIssueError::TransactionFailed,
                { db::DbError::TransactionFailed, "world admission transaction commit failed" },
                0
            };
        }
    }
    catch (const TransactionAbort&)
    {
        db::TransactionRollback();
        return {
            WorldSessionKeyIssueError::QueryFailed,
            { db::DbError::QueryFailed, "world admission issue failed" },
            0
        };
    }

    result.credential = *credential;
    return result;
}

WorldSessionKeyIssueResult IssueWorldSessionKey(
    std::uint32_t        accountId,
    std::uint32_t        characterId,
    std::uint16_t        serverId,
    std::chrono::seconds expiry)
{
    crypto::OpenSslWorldSessionKeyGenerator generator;
    return IssueWorldSessionKey(generator, accountId, characterId, serverId, expiry);
}

} // namespace bahamut::lobby
