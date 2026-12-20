#include "world_session_key.h"

#include "log/log.h"

#include <memory>
#include <string>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::string_view ToString(protocol::ConnectionType channel)
{
    switch (channel)
    {
        case protocol::ConnectionType::Zone:
            return "zone";
        case protocol::ConnectionType::Chat:
            return "chat";
        case protocol::ConnectionType::Unknown:
            return "unknown";
    }

    return "unknown";
}

} // namespace

bool WorldSessionKeyLookupResult::Succeeded() const
{
    return error == WorldSessionKeyConsumeError::None && dbStatus.Succeeded() && characterId != 0;
}

WorldSessionKeyLookupResult FindWorldSessionKey(
    std::uint32_t            credential,
    std::uint16_t            serverId,
    protocol::ConnectionType channel)
{
    // Unknown never names a real admission row; only Zone/Chat are ever
    // written to world_admission_credentials.channel.
    if (channel == protocol::ConnectionType::Unknown)
    {
        return { WorldSessionKeyConsumeError::MissingOrExpired, {}, 0 };
    }

    std::optional<crypto::WorldSessionKeyDigest> digest =
        crypto::HashWorldSessionKey(credential);
    if (!digest.has_value())
    {
        return { WorldSessionKeyConsumeError::DigestFailed, {}, 0 };
    }

    const auto boundChannel = static_cast<std::uint8_t>(channel);

    crypto::WorldSessionKeyDigest  boundDigest = *digest;
    std::unique_ptr<db::ResultSet> result      = db::PreparedStmt(
        std::string(kFindWorldSessionKeySql),
        boundDigest,
        serverId,
        boundChannel);
    if (result == nullptr)
    {
        ShowErrorFmt(
            "session-key: lookup query failed serverId={} channel={}",
            serverId,
            ToString(channel));
        return {
            WorldSessionKeyConsumeError::QueryFailed,
            { db::DbError::QueryFailed, "world admission lookup failed" },
            0
        };
    }
    if (!result->Next())
    {
        return { WorldSessionKeyConsumeError::MissingOrExpired, {}, 0 };
    }

    const std::uint32_t characterId = result->Get<std::uint32_t>("character_id");
    if (characterId == 0)
    {
        ShowErrorFmt(
            "session-key: lookup returned invalid character serverId={} channel={}",
            serverId,
            ToString(channel));
        return {
            WorldSessionKeyConsumeError::QueryFailed,
            { db::DbError::QueryFailed, "world admission returned invalid character" },
            0
        };
    }
    return { WorldSessionKeyConsumeError::None, {}, characterId };
}

WorldSessionKeyConsumeError ConsumeWorldSessionKey(
    std::uint32_t            credential,
    std::uint32_t            characterId,
    std::uint16_t            serverId,
    protocol::ConnectionType channel,
    db::DbStatus&            dbStatus)
{
    // Unknown never names a real admission row; only Zone/Chat are ever
    // written to world_admission_credentials.channel.
    if (channel == protocol::ConnectionType::Unknown)
    {
        return WorldSessionKeyConsumeError::MissingOrExpired;
    }

    std::optional<crypto::WorldSessionKeyDigest> digest =
        crypto::HashWorldSessionKey(credential);
    if (!digest.has_value())
    {
        return WorldSessionKeyConsumeError::DigestFailed;
    }

    const auto boundChannel = static_cast<std::uint8_t>(channel);

    crypto::WorldSessionKeyDigest  boundDigest = *digest;
    std::unique_ptr<db::ResultSet> result      = db::PreparedStmt(
        std::string(kConsumeWorldSessionKeySql),
        boundDigest,
        characterId,
        serverId,
        boundChannel);
    if (result == nullptr)
    {
        ShowErrorFmt(
            "session-key: consume query failed characterId={} serverId={} channel={}",
            characterId,
            serverId,
            ToString(channel));
        dbStatus = { db::DbError::QueryFailed, "world admission consume failed" };
        return WorldSessionKeyConsumeError::QueryFailed;
    }

    return result->RowsAffected() == 1
               ? WorldSessionKeyConsumeError::None
               : WorldSessionKeyConsumeError::MissingOrExpired;
}

} // namespace bahamut::world
