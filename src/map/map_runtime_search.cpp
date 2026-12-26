#include "map_runtime.h"
#include "map_runtime_internal.h"

#include "map_runtime_social.h"
#include "protocol/game/c2s/0x01dd_player_search_request.h"

#include "protocol/game/s2c/0x01d7_item_search_results_begin.h"
#include "protocol/game/s2c/0x01d8_item_search_results_body.h"
#include "protocol/game/s2c/0x01d9_item_search_results_end.h"
#include "protocol/game/s2c/0x01da_retainer_result_end.h"
#include "protocol/game/s2c/0x01db_retainer_result_body.h"
#include "protocol/game/s2c/0x01dc_retainer_result_update.h"
#include "protocol/game/s2c/0x01dd_retainer_search_history.h"
#include "protocol/game/s2c/0x01df_player_search_info_result.h"
#include "protocol/game/s2c/0x01e0_player_search_comment_result.h"
#include "protocol/game/s2c/0x01e1_item_search_close.h"
#include "protocol/game/support/search_types.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

std::uint32_t TakePlayerSearchToken(MapSession& session)
{
    std::uint32_t token = session.nextPlayerSearchToken++;
    if (token == 0)
    {
        token = session.nextPlayerSearchToken++;
    }
    return token;
}

bool AppendPlayerSearchSend(MapSessionPlan& plan, std::optional<protocol::SubPacket> packet)
{
    if (!packet)
    {
        plan.clientSends.clear();
        plan.error = MapSessionError::PacketBuildFailed;
        return false;
    }
    plan.clientSends.push_back(std::move(*packet));
    return true;
}

void AppendPlayerSearchFailure(MapSessionPlan& plan, MapSession& session)
{
    using protocol::game::support::PlayerSearchCompletion;
    const std::uint32_t token = TakePlayerSearchToken(session);
    if (AppendPlayerSearchSend(plan, protocol::map::BuildPlayerSearchInfoResultPacket(session.sessionId, token, PlayerSearchCompletion::Begin, {})))
    {
        AppendPlayerSearchSend(plan, protocol::map::BuildPlayerSearchCommentResultPacket(session.sessionId, token, PlayerSearchCompletion::Error, {}));
    }
}

} // namespace

MapSessionPlan MapSessionContainer::ApplyPlayerSearchProfile(const protocol::SubPacket& packet)
{
    MapSessionPlan plan;
    auto           parsed  = protocol::map::ParsePlayerSearchProfilePacket(packet);
    MapSession*    session = GetSession(packet.header.sourceId);
    if (!parsed)
    {
        plan.error = MapSessionError::InvalidPacket;
    }
    else if (!session || !session->character)
    {
        plan.error = session ? MapSessionError::MissingCharacter : MapSessionError::MissingSession;
    }
    else
    {
        session->searchProfile = std::move(*parsed);
        plan.action            = MapSessionAction::PlayerSearchProfileUpdated;
        plan.zoneId            = session->zoneId;
    }
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyPlayerSearchRequest(const protocol::SubPacket& packet)
{
    MapSessionPlan plan;
    const auto     parsed  = protocol::map::ParsePlayerSearchRequestPacket(packet);
    MapSession*    session = GetSession(packet.header.sourceId);
    if (!parsed)
    {
        plan.error = MapSessionError::InvalidPacket;
        return plan;
    }
    if (!session || !session->character)
    {
        plan.error = session ? MapSessionError::MissingCharacter : MapSessionError::MissingSession;
        return plan;
    }
    const auto now = std::chrono::steady_clock::now();
    if (session->pendingPlayerSearchRequestId != 0 && now < session->pendingPlayerSearchStartedAt + kPlayerSearchPendingTimeout)
    {
        return plan;
    }
    if (now < session->nextPlayerSearchAllowedAt)
    {
        // A search with no reply disables the client Search button for 30 seconds.
        // xivl-decomp:docs/net/player-search-request-lifetime.md#admission-of-a-new-request
        plan.scope  = session->ipcScope;
        plan.action = MapSessionAction::PlayerSearchRequested;
        plan.zoneId = session->zoneId;
        AppendPlayerSearchFailure(plan, *session);
        return plan;
    }
    session->nextPlayerSearchAllowedAt = now + kPlayerSearchCooldown;
    bahamut::ipc::SocialPresenceRequest request;
    request.sessionId                     = session->sessionId;
    request.sessionGeneration             = session->registrationGeneration;
    request.requestId                     = session->nextFriendPresenceRequestId++;
    request.playerSearch                  = true;
    request.searchFilters                 = packet.payload;
    session->pendingPlayerSearchRequestId = request.requestId;
    session->pendingPlayerSearchScope     = session->ipcScope;
    plan.scope                            = session->ipcScope;
    session->pendingPlayerSearchStartedAt = now;
    plan.action                           = MapSessionAction::PlayerSearchRequested;
    plan.zoneId                           = session->zoneId;
    AppendMapBackendSend(plan, session->ipcScope, std::move(request));
    return plan;
}

bahamut::ipc::SocialPresenceResult MapSessionContainer::CollectPlayerSearchRows(const bahamut::ipc::SocialPresenceRequest& message)
{
    bahamut::ipc::SocialPresenceResult reply;
    reply.sessionId         = message.sessionId;
    reply.sessionGeneration = message.sessionGeneration;
    reply.requestId         = message.requestId;
    reply.playerSearch      = true;
    const auto query        = protocol::map::ParsePlayerSearchFilters(message.searchFilters);
    if (!query)
    {
        reply.searchFailed = true;
        return reply;
    }
    for (const auto id : message.targetCharacterIds)
    {
        MapSession* candidate = GetSession(id);
        if (!candidate || !candidate->character || !candidate->zoneInComplete || candidate->isLinkDead ||
            IsPlayerSearchBlockedBy(*candidate, message.sessionId, message.requesterName))
        {
            continue;
        }
        const auto&                                 character = *candidate->character;
        protocol::game::support::PlayerSearchResult row;
        row.characterId = character.id;
        // The wire name clamp reserves NUL after 31 bytes and assumes ASCII character names.
        row.name           = character.name;
        row.comment        = candidate->searchProfile.comment;
        row.preferredClass = candidate->searchProfile.preferredClass;
        // Primary Region at row +0x02 uses the session language code.
        row.clientLanguage = static_cast<std::uint8_t>(candidate->languageCode);
        row.regionMask     = candidate->searchProfile.regionMask;
        row.grandCompany   = character.gcCurrent;
        // The Location selector uses the current zone id.
        row.currentZone  = static_cast<std::uint16_t>(candidate->zoneId);
        row.currentClass = ClassIdValue<std::uint8_t>(character.parameters.mainSkill);
        // Profile selectors 3/4 override normal online/party presentation.
        constexpr std::uint16_t onlineStatus      = 1;
        constexpr std::uint16_t partyStatus       = 2;
        constexpr std::uint16_t invitationStatus  = 3;
        constexpr std::uint16_t afkStatus         = protocol::map::kPlayerSearchStatusAfk;
        row.status                                = candidate->searchProfile.status == invitationStatus || candidate->searchProfile.status == afkStatus
                                                        ? candidate->searchProfile.status
                                                    : candidate->currentParty ? partyStatus
                                                                              : onlineStatus;
        constexpr std::array<ClassId, 18> classes = {
            ClassId::Pug, ClassId::Gla, ClassId::Mrd, ClassId::Arc, ClassId::Lnc, ClassId::Thm, ClassId::Cnj, ClassId::Crp, ClassId::Bsm, ClassId::Arm, ClassId::Gsm, ClassId::Ltw, ClassId::Wvr, ClassId::Alc, ClassId::Cul, ClassId::Min, ClassId::Btn, ClassId::Fsh
        };
        std::size_t cursor = 0;
        for (const auto classId : classes)
        {
            const auto level = character.classLevels.GetLevelForClassId(classId).value_or(0);
            if (level != 0)
            {
                row.classLevels[cursor++] = ClassIdValue<std::uint8_t>(classId);
                row.classLevels[cursor++] = static_cast<std::uint8_t>(std::min<std::uint16_t>(level, 255));
            }
        }
        if (CharacterJobMatchesClass(character.parameters.mainSkill, character.currentJob))
        {
            row.currentClass = ClassIdValue<std::uint8_t>(character.currentJob);
            // The first sparse job slot carries the current job.
            row.jobClasses[0]         = row.currentClass;
            const auto level          = character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(0);
            row.classLevels[cursor++] = row.currentClass;
            row.classLevels[cursor++] = static_cast<std::uint8_t>(std::min<std::uint16_t>(level, 255));
            for (std::size_t i = cursor - 2; i >= 2 && row.classLevels[i] < row.classLevels[i - 2]; i -= 2)
            {
                std::swap(row.classLevels[i], row.classLevels[i - 2]);
                std::swap(row.classLevels[i + 1], row.classLevels[i - 1]);
            }
        }
        if (protocol::map::MatchesPlayerSearch(*query, row))
        {
            reply.searchRows.push_back(std::move(row));
        }
    }
    return reply;
}

MapSessionPlan MapSessionContainer::ApplyPlayerSearchResult(const bahamut::ipc::SocialPresenceResult& message)
{
    MapSessionPlan plan;
    MapSession*    session = GetSession(message.sessionId);
    if (!session || !session->character || session->registrationGeneration != message.sessionGeneration ||
        session->pendingPlayerSearchRequestId == 0 || session->pendingPlayerSearchRequestId != message.requestId)
    {
        return plan;
    }
    session->pendingPlayerSearchRequestId = 0;
    plan.scope                            = session->pendingPlayerSearchScope;
    plan.action                           = MapSessionAction::PlayerSearchRequested;
    plan.zoneId                           = session->zoneId;
    if (message.searchFailed)
    {
        AppendPlayerSearchFailure(plan, *session);
        return plan;
    }
    auto rows = message.searchRows;
    std::sort(rows.begin(), rows.end(), [](const auto& left, const auto& right)
              {
                  return left.name < right.name;
              });
    if (rows.size() > protocol::game::support::kPlayerSearchResultLimit)
    {
        rows.resize(protocol::game::support::kPlayerSearchResultLimit);
    }
    std::erase_if(rows, [&](const auto& row)
                  {
                      const auto* local = FindSessionByCharacterId(row.characterId);
                      return (local && local->isLinkDead) || IsPlayerSearchBlockedBy(*session, row.characterId, row.name);
                  });
    const std::uint32_t token  = TakePlayerSearchToken(*session);
    std::size_t         offset = 0;
    do
    {
        if (!AppendPlayerSearchSend(plan, protocol::map::BuildPlayerSearchInfoResultPacket(message.sessionId, token, offset == 0 ? protocol::game::support::PlayerSearchCompletion::Begin : protocol::game::support::PlayerSearchCompletion::None, rows, offset)))
        {
            return plan;
        }
        offset += protocol::map::kPlayerSearchInfoResultCapacity;
    } while (offset < rows.size());
    offset = 0;
    do
    {
        const auto count = protocol::map::PlayerSearchCommentChunkCount(rows, offset);
        const auto flags = offset + count >= rows.size() ? protocol::game::support::PlayerSearchCompletion::Complete
                                                         : protocol::game::support::PlayerSearchCompletion::None;
        if (!AppendPlayerSearchSend(plan, protocol::map::BuildPlayerSearchCommentResultPacket(message.sessionId, token, flags, rows, offset)))
        {
            return plan;
        }
        offset += count;
    } while (offset < rows.size());
    return plan;
}

EventRuntimeResult MapRuntimeSocial::ItemSearchResultsBegin(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildItemSearchResultsBeginPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::ItemSearchResultsEnd(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildItemSearchResultsEndPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::ItemSearchResultsBody(
    std::uint32_t                                    sessionId,
    std::uint32_t                                    actorId,
    std::span<const protocol::map::ItemSearchResult> results,
    std::size_t                                      offset)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildItemSearchResultsBodyPacket(actorId, results, offset);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::ItemSearchResults(
    std::uint32_t                                    sessionId,
    std::uint32_t                                    actorId,
    std::span<const protocol::map::ItemSearchResult> results)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildItemSearchResultsBeginPacket(actorId);
    std::optional<protocol::SubPacket> end =
        protocol::map::BuildItemSearchResultsEndPacket(actorId);
    if (!begin.has_value() || !end.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    result.clientSends.push_back(std::move(*begin));

    std::size_t offset = 0;
    do
    {
        std::optional<protocol::SubPacket> body =
            protocol::map::BuildItemSearchResultsBodyPacket(actorId, results, offset);
        if (!runtime_detail::AppendEventPacket(result, std::move(body)))
        {
            return result;
        }
        offset += protocol::map::kItemSearchResultsBodyCapacity;
    } while (offset < results.size());

    result.clientSends.push_back(std::move(*end));
    return result;
}

EventRuntimeResult MapRuntimeSocial::ItemSearchClose(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildItemSearchClosePacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::RetainerResultBody(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRetainerResultBodyPacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::RetainerResultUpdate(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRetainerResultUpdatePacket(actorId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::RetainerResultEnd(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          isSuccess)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRetainerResultEndPacket(actorId, isSuccess);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::RetainerSearchHistory(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          hasEnded)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRetainerSearchHistoryPacket(actorId, hasEnded);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::PlayerSearchInfoResult(
    std::uint32_t                                                sessionId,
    std::uint32_t                                                actorId,
    std::uint32_t                                                searchSessionId,
    protocol::game::support::PlayerSearchCompletion              completion,
    std::span<const protocol::game::support::PlayerSearchResult> results,
    std::size_t                                                  offset)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildPlayerSearchInfoResultPacket(
            actorId,
            searchSessionId,
            completion,
            results,
            offset);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntimeSocial::PlayerSearchCommentResult(
    std::uint32_t                                                sessionId,
    std::uint32_t                                                actorId,
    std::uint32_t                                                searchSessionId,
    protocol::game::support::PlayerSearchCompletion              completion,
    std::span<const protocol::game::support::PlayerSearchResult> results,
    std::size_t                                                  offset)
{
    EventRuntimeResult result;
    MapSession*        session = runtime_.ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildPlayerSearchCommentResultPacket(
            actorId,
            searchSessionId,
            completion,
            results,
            offset);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

} // namespace bahamut::map
