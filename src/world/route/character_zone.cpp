#include "character_zone.h"

#include "client_session_admission.h"
#include "log/log.h"
#include "protocol/base_packet.h"
#include "protocol/opcodes.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::optional<CharacterZoneRecord> MakeCharacterZone(const db::ResultSet& rset)
{
    if (rset.IsNull("current_zone_id") || rset.IsNull("destination_zone_id") ||
        rset.IsNull("name") || rset.IsNull("current_active_linkshell"))
    {
        return std::nullopt;
    }

    return CharacterZoneRecord{
        rset.Get<std::uint32_t>("current_zone_id"),
        rset.Get<std::uint32_t>("destination_zone_id"),
        rset.Get<std::string>("name"),
        rset.Get<std::string>("current_active_linkshell"),
        false
    };
}

[[nodiscard]] std::optional<std::uint32_t> FindClientSessionId(std::span<const std::uint8_t> bytes)
{
    protocol::BasePacketParseResult parsed = protocol::ParseBasePacket(bytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    for (const protocol::SubPacket& subPacket : parsed.packet->subPackets)
    {
        if (subPacket.header.type != static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId) || subPacket.IsGameMessage())
        {
            continue;
        }

        ClientSessionIdParseResult sessionFrame = ParseClientSessionId(subPacket);
        if (!sessionFrame.Succeeded())
        {
            return std::nullopt;
        }

        return *sessionFrame.sessionId;
    }

    return std::nullopt;
}

} // namespace

std::uint32_t CharacterZoneRecord::EffectiveZoneId() const
{
    return destinationZoneId != 0 ? destinationZoneId : currentZoneId;
}

bool CharacterZoneLoadResult::Succeeded() const
{
    return error == CharacterZoneRepositoryError::None && dbStatus.Succeeded() && zone.has_value();
}

bool WorldRequestZoneResolveResult::Resolved() const
{
    return status == WorldRequestZoneResolveStatus::Resolved;
}

CharacterZoneLoadResult LoadCharacterZone(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadCharacterZoneSql), characterId);
    if (rset == nullptr)
    {
        return { CharacterZoneRepositoryError::QueryFailed, { db::DbError::QueryFailed, "character zone query failed" }, std::nullopt };
    }

    if (!rset->Next())
    {
        return { CharacterZoneRepositoryError::NotFound, {}, std::nullopt };
    }

    std::optional<CharacterZoneRecord> zone = MakeCharacterZone(*rset);
    if (!zone.has_value())
    {
        return {
            CharacterZoneRepositoryError::InvalidRow,
            { db::DbError::QueryFailed, "character zone row has invalid current or destination zone" },
            std::nullopt
        };
    }

    std::unique_ptr<db::ResultSet> jailRset =
        db::PreparedStmt(std::string(kLoadCharacterJailSql), characterId);
    if (jailRset == nullptr)
    {
        return { CharacterZoneRepositoryError::QueryFailed,
                 { db::DbError::QueryFailed, "character jail query failed" },
                 std::nullopt };
    }
    if (jailRset->Next())
    {
        zone->jailed = true;
    }

    return { CharacterZoneRepositoryError::None, {}, std::move(zone) };
}

CharacterSessionClaimResult ClaimCharacterSession(std::uint32_t characterId)
{
    CharacterSessionClaimResult claim;
    const auto                  key = crypto::MintCharacterSessionKey();
    if (!key)
    {
        return claim;
    }
    claim.key = *key;

    std::unique_ptr<db::ResultSet> timeout = db::PreparedStmt(std::string(kReadLockWaitTimeoutSql));
    if (timeout == nullptr || !timeout->Next())
    {
        return claim;
    }
    const auto previous = timeout->Get<std::uint32_t>("lock_wait_timeout");
    if (db::PreparedStmt(std::string(kSetLockWaitTimeoutSql), 0U) == nullptr)
    {
        return claim;
    }
    std::unique_ptr<db::ResultSet> claimed = db::PreparedStmt(std::string(kClaimCharacterSessionSql), characterId, claim.key);
    const unsigned int             error   = claimed == nullptr ? db::LastErrorNumber() : 0;
    if (db::PreparedStmt(std::string(kSetLockWaitTimeoutSql), previous) == nullptr)
    {
        ShowWarningFmt("character session: lock wait timeout not restored after claim characterId={}", characterId);
    }
    if (claimed != nullptr)
    {
        claim.result = CharacterSessionClaim::Claimed;
    }
    // 1205 is the lock-wait refusal; a zero wait reports it at once.
    else if (error == 1205)
    {
        claim.result = CharacterSessionClaim::Busy;
    }
    return claim;
}

void ReleaseCharacterSession(std::uint32_t characterId, const crypto::CharacterSessionKey& key)
{
    // The blob binding needs a mutable source.
    crypto::CharacterSessionKey bound = key;
    if (db::PreparedStmt(std::string(kReleaseCharacterSessionSql), characterId, bound) == nullptr)
    {
        // The next login overwrites the row; the ended login has no writer left.
        ShowWarningFmt("character session: ended row not removed characterId={}", characterId);
    }
}

WorldRequestZoneResolveResult ResolveWorldRequestCurrentZoneId(
    std::span<const std::uint8_t> bytes,
    std::uint32_t                 fallbackZoneId,
    bool                          characterZoneResolverAvailable)
{
    WorldRequestZoneResolveResult result;
    result.zoneId = fallbackZoneId;

    std::optional<std::uint32_t> sessionId = FindClientSessionId(bytes);
    if (!sessionId.has_value())
    {
        result.status = WorldRequestZoneResolveStatus::FallbackNoSessionId;
        return result;
    }

    result.sessionId = *sessionId;
    if (!characterZoneResolverAvailable)
    {
        result.status = WorldRequestZoneResolveStatus::FallbackNoRepository;
        return result;
    }

    CharacterZoneLoadResult loaded = LoadCharacterZone(*sessionId);
    if (!loaded.Succeeded())
    {
        result.status          = WorldRequestZoneResolveStatus::FallbackLoadFailed;
        result.repositoryError = loaded.error;
        result.dbStatus        = std::move(loaded.dbStatus);
        return result;
    }

    const std::uint32_t zoneId = loaded.zone->jailed ? 177U : loaded.zone->EffectiveZoneId();
    if (zoneId == 0)
    {
        result.status          = WorldRequestZoneResolveStatus::FallbackLoadFailed;
        result.repositoryError = CharacterZoneRepositoryError::InvalidRow;
        result.dbStatus        = { db::DbError::QueryFailed, "character effective zone is zero" };
        return result;
    }

    result.status = WorldRequestZoneResolveStatus::Resolved;
    result.zoneId = zoneId;
    return result;
}

} // namespace bahamut::world
