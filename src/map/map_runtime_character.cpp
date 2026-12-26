#include "map_runtime.h"

#include "actor/achievement_category.h"
#include "actor/achievement_data.h"
#include "db/database.h"
#include "grand_company.h"
#include "hash/murmur2.h"
#include "inventory/armoire.h"
#include "inventory/item_operations.h"
#include "inventory/item_persistence.h"
#include "lua/map_lua_item_data.h"
#include "map_runtime_internal.h"
#include "map_settings.h"
#include "player_title_selection.h"
#include "protocol/game/s2c/0x0194_set_grand_company.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "protocol/game/s2c/0x019a_set_completed_achievements.h"
#include "protocol/game/s2c/0x019b_set_latest_achievements.h"
#include "protocol/game/s2c/0x019c_set_achievement_points.h"
#include "protocol/game/s2c/0x019d_set_player_title.h"
#include "protocol/game/s2c/0x019e_achievement_earned.h"
#include "protocol/game/s2c/0x01a3_set_cutscene_book.h"
#include "protocol/game/s2c/0x01a5_set_player_item_storage.h"
#include "protocol/game/s2c/0x01a7_set_player_dream.h"
#include "protocol/game/support/group_wire.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

[[nodiscard]] bool SessionKnowsActor(const MapSession& viewer, const std::uint32_t actorId)
{
    return viewer.ActorId() == actorId ||
           std::ranges::find(viewer.knownPlayerActorIds, actorId) != viewer.knownPlayerActorIds.end() ||
           std::ranges::find(viewer.streamedActorIds, actorId) != viewer.streamedActorIds.end();
}

} // namespace

EventRuntimeResult MapRuntime::SetGrandCompany(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  currentAllegiance,
    std::uint8_t  rankLimsa,
    std::uint8_t  rankGridania,
    std::uint8_t  rankUldah)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetGrandCompanyPacket(
            actorId,
            currentAllegiance,
            rankLimsa,
            rankGridania,
            rankUldah);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetPlayerTitle(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t titleId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    MapSession* owner = sessions_.FindSessionByCharacterId(actorId);
    if (owner == nullptr || !owner->character)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }
    const auto selected = SelectPlayerTitle(*owner, titleId);
    if (!selected.currentTitle)
    {
        // Held or unsaved: nothing changed, and reload owns the eventual correction.
        result.error = EventRuntimeError::CharacterRepositoryFailed;
        return result;
    }
    if (selected.status == PlayerTitleSelectionStatus::Applied)
    {
        result = PublishPlayerTitle(*owner, *selected.currentTitle);
    }
    else if (auto correction = protocol::map::BuildSetPlayerTitlePacket(actorId, *selected.currentTitle))
    {
        result.clientSends.push_back(std::move(*correction));
    }
    else
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }
    if (owner->sessionId != sessionId)
    {
        AppendPendingSessionSends(owner->sessionId, std::exchange(result.clientSends, {}));
    }
    return result;
}

EventRuntimeResult MapRuntime::PublishPlayerTitle(MapSession& session, std::uint32_t titleId)
{
    EventRuntimeResult result;
    const auto         actorId = session.character->id;
    auto               packet  = protocol::map::BuildSetPlayerTitlePacket(actorId, titleId);
    if (!runtime_detail::AppendEventPacket(result, std::move(packet)))
    {
        return result;
    }
    for (const auto peerSessionId : CollectPlayerVisibilityPeers(session))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr || !peer->zoneInComplete || peer->updatesLocked ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), actorId) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { result.clientSends.begin(), result.clientSends.end() });
    }
    return result;
}

bool MapRuntime::ApplyPlayerTitlePublication(MapRuntimeResult& result, const MapPacketProcessorEvent& event)
{
    if (event.action != MapSessionAction::PlayerTitleRequested)
    {
        return true;
    }
    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr || !session->character)
    {
        return true;
    }
    auto publication = PublishPlayerTitle(*session, session->character->currentTitle);
    if (!publication.Succeeded())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    result.clientSends.insert(result.clientSends.end(), publication.clientSends.begin(), publication.clientSends.end());
    return true;
}

EventRuntimeResult MapRuntime::SetSpecialEventWork(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetSpecialEventWorkPacket(actorId, ActiveSpecialEventWork());
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

bool MapRuntime::ReconcileSpecialEventWork()
{
    const std::uint16_t work = ActiveSpecialEventWork();
    if (work == publishedSpecialEventWork_)
    {
        return true;
    }
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        const MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || session->isClientless || !session->character)
        {
            continue;
        }
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSetSpecialEventWorkPacket(session->character->id, work);
        if (!packet)
        {
            return false;
        }
        AppendPendingSessionSends(sessionId, { std::move(*packet) });
    }
    publishedSpecialEventWork_ = work;
    return true;
}

bool MapRuntime::SetCalamityMode(const bool enabled)
{
    MapSettings settings  = ActiveMapSettings();
    settings.calamityMode = enabled;
    SetActiveMapSettings(settings);
    return ReconcileSpecialEventWork();
}

EventRuntimeResult MapRuntime::SetAchievementPoints(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t achievementPoints)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == session->character->id)
    {
        session->character->achievementPoints = achievementPoints;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetAchievementPointsPacket(actorId, achievementPoints);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetLatestAchievements(
    std::uint32_t                  sessionId,
    std::uint32_t                  actorId,
    std::span<const std::uint32_t> latestAchievementIds)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetLatestAchievementsPacket(actorId, latestAchievementIds);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetCompletedAchievements(
    std::uint32_t                  sessionId,
    std::uint32_t                  actorId,
    std::span<const std::uint32_t> completedPacketOffsets)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetCompletedAchievementsPacket(actorId, completedPacketOffsets);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

bool MapRuntime::UpdateAchievements(
    MapSession&                                session,
    std::span<const AchievementProgressChange> changes,
    std::vector<protocol::SubPacket>&          sends)
{
    // A trust earns no achievements and has no progress rows.
    if (!achievementLookupEnabled_ || !session.character || session.isClientless || changes.empty())
    {
        return true;
    }
    const auto saved = SaveCharacterAchievementProgress(session.character->id, changes);
    if (!saved.save.Succeeded())
    {
        ShowErrorFmt("achievement progress save failed for character {}", session.character->id);
        return false;
    }
    session.character->achievementPoints = saved.points;
    if (saved.earnedIds.empty())
    {
        return true;
    }
    const auto summary = GetAchievementSummary(session.character->id);
    if (!summary.Succeeded())
    {
        return false;
    }
    return PublishEarnedAchievements(session, saved, *summary.summary, sends);
}

std::optional<bool> MapRuntime::UnlockAchievementCategory(
    MapSession&                       session,
    std::uint32_t                     categoryId,
    std::vector<protocol::SubPacket>& sends)
{
    if (!achievementLookupEnabled_ || !session.character || session.isClientless ||
        std::find(kAchievementCategoryIds.begin(), kAchievementCategoryIds.end(), categoryId) == kAchievementCategoryIds.end() ||
        (categoryId == kGrandCompanyAchievementCategoryId && session.character->gcCurrent == 0))
    {
        return std::nullopt;
    }
    const auto saved = SaveAchievementCategoryUnlock(session.character->id, categoryId);
    if (!saved.save.Succeeded())
    {
        ShowErrorFmt("achievement category unlock failed for character {}", session.character->id);
        return std::nullopt;
    }
    const bool unlocked = !saved.earnedIds.empty();
    if (unlocked)
    {
        session.character->achievementPoints = saved.points;
        const auto summary                   = GetAchievementSummary(session.character->id);
        if (!summary.Succeeded() || !PublishEarnedAchievements(session, saved, *summary.summary, sends))
        {
            ShowErrorFmt("achievement category publication failed for character {}", session.character->id);
        }
    }

    if (categoryId == kItemAchievementCategoryId)
    {
        // Talking while wearing a full set completes it.
        // xivl-client-data:manifests/tables.json xtx_achievement.csv rows 501-503.
        struct WornSet
        {
            std::uint32_t                achievementId;
            std::array<std::uint32_t, 4> itemIds;
        };

        constexpr std::array<WornSet, 3>       sets{ {
            { 501, { 8011709, 8031719, 8081209, 8090807 } },
            { 502, { 8012201, 8030716, 8080817, 8091001 } },
            { 503, { 8011903, 8030817, 8051016, 8090507 } },
        } };
        const auto&                            worn = session.character->activeEquipment.entries;
        std::vector<AchievementProgressChange> changes;
        for (const auto& set : sets)
        {
            if (std::all_of(set.itemIds.begin(), set.itemIds.end(), [&](const auto itemId)
                            {
                                return std::any_of(worn.begin(), worn.end(), [itemId](const auto& entry)
                                                   {
                                                       return entry.itemId == itemId;
                                                   });
                            }))
            {
                changes.push_back({ set.achievementId, 1, 0, 1, false });
            }
        }
        if (!UpdateAchievements(session, changes, sends))
        {
            ShowErrorFmt("achievement set update failed for character {}", session.character->id);
        }
    }
    return unlocked;
}

lua::LuaHandleValue MapRuntime::ClaimAchievementReward(
    MapSession&                       session,
    std::uint32_t                     categoryId,
    std::vector<protocol::SubPacket>& sends)
{
    if (!achievementLookupEnabled_ || !luaRuntime_ || !session.character || session.isClientless)
    {
        return {};
    }
    const auto pending = GetUnclaimedAchievementRewards(session.character->id, categoryId);

    const auto claimTitle = [&]() -> lua::LuaHandleValue
    {
        const auto reward      = *pending.title;
        const auto characterId = session.character->id;
        const auto saved       = RunCharacterTransaction(
            characterId,
            [&]() -> CharacterSaveResult
            {
                auto claimed = bahamut::map::MakeSaveResult(
                    db::PreparedStmt(std::string(kClaimAchievementTitleSql), characterId, reward.achievementId),
                    "achievement title claim failed");
                if (claimed.Succeeded() && claimed.rowsAffected != 1)
                {
                    return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "achievement title already claimed" }, 0 };
                }
                return claimed;
            });
        if (saved.outcome != InventorySaveResult::Saved)
        {
            return {};
        }
        // The client adds a title from a parent id without a popup or log line.
        auto earned = AchievementEarned(session.sessionId, session.ActorId(), reward.parentAchievementId);
        for (auto& packet : earned.clientSends)
        {
            packet.header.targetId = session.sessionId;
            sends.push_back(std::move(packet));
        }
        return lua::LuaHandleValue::Table({ { "achievementId", static_cast<double>(reward.achievementId) },
                                            { "titleId", static_cast<double>(reward.titleId) } });
    };

    // One talk pays one reward, the lowest achievement id first.
    if (pending.title && (!pending.item || pending.title->achievementId < pending.item->achievementId))
    {
        return claimTitle();
    }
    if (!pending.item || !QuestOutcomeAdmissible(session, *session.character))
    {
        return {};
    }
    const auto reward  = *pending.item;
    const auto catalog = luaRuntime_->FindItemData(reward.itemId);
    if (!catalog)
    {
        ShowErrorFmt("achievement {} reward item {} is not in the catalog", reward.achievementId, reward.itemId);
        return {};
    }

    InventoryOperation operation;
    operation.packageId   = kCharacterItemPackageNormal;
    operation.itemId      = reward.itemId;
    operation.quantity    = 1;
    operation.quality     = 1;
    operation.maxStack    = catalog->maxStack;
    operation.isRare      = catalog->isRare;
    operation.isExclusive = catalog->isExclusive;
    if (catalog->durability != 0)
    {
        CharacterItemModifiers modifiers;
        modifiers.durability = catalog->durability;
        operation.modifiers  = modifiers;
    }
    CharacterCore            copy        = *session.character;
    InventoryOperationResult transaction = ApplyInventoryOperations(copy, copy.id, std::span{ &operation, 1 });
    if (!transaction.Succeeded() || !QuestOutcomeAdmissible(session, copy))
    {
        // A refused item does not block a pending title.
        return pending.title ? claimTitle() : lua::LuaHandleValue(false);
    }

    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]() -> CharacterSaveResult
        {
            auto claimed = bahamut::map::MakeSaveResult(
                db::PreparedStmt(std::string(kClaimAchievementRewardSql), copy.id, reward.achievementId),
                "achievement reward claim failed");
            if (!claimed.Succeeded())
            {
                return claimed;
            }
            if (claimed.rowsAffected != 1)
            {
                return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "achievement reward already claimed" }, 0 };
            }
            return WriteItemChangesInCurrentTransaction(copy.id, transaction.stateChanges);
        });
    if (saved.outcome != InventorySaveResult::Saved)
    {
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(session, copy);
        }
        return {};
    }
    ApplyAirshipInventory(*session.character, copy, 0);
    for (auto& packet : transaction.clientSends)
    {
        packet.header.targetId = session.sessionId;
        sends.push_back(std::move(packet));
    }
    return lua::LuaHandleValue::Table({ { "achievementId", static_cast<double>(reward.achievementId) },
                                        { "itemId", static_cast<double>(reward.itemId) } });
}

bool MapRuntime::PublishEarnedAchievements(
    const MapSession&                 session,
    const AchievementSaveResult&      saved,
    const AchievementSummary&         summary,
    std::vector<protocol::SubPacket>& sends)
{
    const auto actorId = session.ActorId();
    const auto append  = [&](EventRuntimeResult publication)
    {
        if (!publication.Succeeded())
        {
            return false;
        }
        for (auto& packet : publication.clientSends)
        {
            packet.header.targetId = session.sessionId;
            sends.push_back(std::move(packet));
        }
        return true;
    };
    // Publish saved points and lists before earned notices; rates are request-only.
    if (!append(SetAchievementPoints(session.sessionId, actorId, saved.points)) ||
        !append(SetLatestAchievements(session.sessionId, actorId, summary.latestAchievementIds)) ||
        !append(SetCompletedAchievements(session.sessionId, actorId, summary.completedPacketOffsets)))
    {
        return false;
    }
    for (const auto id : saved.earnedIds)
    {
        if (!append(AchievementEarned(session.sessionId, actorId, id)))
        {
            return false;
        }
    }
    return true;
}

EventRuntimeResult MapRuntime::AchievementEarned(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t achievementId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildAchievementEarnedPacket(actorId, achievementId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

MapLuaGrandCompanyPromotionHandler MapRuntime::MakeGrandCompanyPromotionHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    return [this, &result, id, generation, worldGeneration, characterId, eventOwner, eventName, eventType](
               std::uint32_t actorId, std::uint32_t company, std::uint32_t rank)
    {
        MapLuaGrandCompanyPromotionResult outcome;
        const auto                        sameEvent = [&](const MapSession* live)
        {
            return live && live->character && live->registrationGeneration == generation &&
                   live->worldRegistrationGeneration == worldGeneration && live->character->id == characterId &&
                   live->currentEventOwner == eventOwner && live->currentEventName == eventName && live->currentEventType == eventType;
        };
        auto* session = sessions_.GetSession(id);
        if (!sameEvent(session) || actorId != characterId || eventOwner == 0 || outerGenericVars_ ||
            !AirshipInventoryReady(*session) || session->activeTradeTransaction)
        {
            return outcome;
        }
        const auto* officer        = scriptActorLookup_ ? scriptActorLookup_->FindByActorId(eventOwner) : nullptr;
        const auto  officerCompany = officer == nullptr ? 0U : officer->spawn.actorClassId == 1500199U ? 1U
                                                           : officer->spawn.actorClassId == 1500200U   ? 2U
                                                           : officer->spawn.actorClassId == 1500198U   ? 3U
                                                                                                       : 0U;
        if (officerCompany == 0U || company != officerCompany)
        {
            return outcome;
        }
        CharacterCore copy  = *session->character;
        const auto    quote = QuoteGrandCompanyPromotion(copy, company);
        if (quote.rank != rank)
        {
            outcome.refusal = "stale_state";
            return outcome;
        }
        const auto promoted = PromoteCharacterGrandCompany(copy, company, rank);
        session             = sessions_.GetSession(id);
        if (!session || !session->character || session->registrationGeneration != generation ||
            session->worldRegistrationGeneration != worldGeneration)
        {
            return outcome;
        }
        if (promoted.transaction.outcome == InventorySaveResult::Unknown || (promoted.Succeeded() && !sameEvent(session)))
        {
            RequireInventoryReload(*session, copy);
            grandCompanyPromotionRecoveries_[characterId] = generation;
            outcome.refusal                               = "unknown";
            return outcome;
        }
        if (!promoted.Succeeded())
        {
            switch (promoted.error)
            {
                case GrandCompanyProgressError::InsufficientSeals:
                    outcome.refusal = "insufficient_seals";
                    break;
                case GrandCompanyProgressError::StaleState:
                    outcome.refusal = "stale_state";
                    break;
                case GrandCompanyProgressError::InvalidCompany:
                    outcome.refusal = "invalid_company";
                    break;
                case GrandCompanyProgressError::NotPromotable:
                    outcome.refusal = "not_promotable";
                    break;
                case GrandCompanyProgressError::DutyIncomplete:
                    outcome.refusal = "duty_incomplete";
                    break;
                case GrandCompanyProgressError::PrerequisiteIncomplete:
                    outcome.refusal = "prerequisite_incomplete";
                    break;
                default:
                    outcome.refusal = "not_saved";
                    break;
            }
            return outcome;
        }
        auto packet = protocol::map::BuildSetGrandCompanyPacket(characterId, copy.gcCurrent, copy.gcRankLimsa, copy.gcRankGridania, copy.gcRankUldah);
        if (!packet)
        {
            RequireInventoryReload(*session, copy);
            grandCompanyPromotionRecoveries_[characterId] = generation;
            outcome.refusal                               = "unknown";
            return outcome;
        }
        session->character->itemPackages                   = std::move(copy.itemPackages);
        session->character->nextGeneratedServerItemIdFloor = copy.nextGeneratedServerItemIdFloor;
        session->character->gcCurrent                      = copy.gcCurrent;
        session->character->gcRankLimsa                    = copy.gcRankLimsa;
        session->character->gcRankGridania                 = copy.gcRankGridania;
        session->character->gcRankUldah                    = copy.gcRankUldah;
        result.clientSends.insert(result.clientSends.end(), promoted.inventory.clientSends.begin(), promoted.inventory.clientSends.end());
        auto peerPacket         = *packet;
        packet->header.targetId = id;
        result.clientSends.push_back(std::move(*packet));
        peerPacket.header.targetId = 0;
        BroadcastToZone(session->character->EffectiveZoneId(), { std::move(peerPacket) }, id, session->character->position, SessionBroadcastScope(*session));
        luaPlayersInWorldStale_ = true;
        outcome.applied         = true;
        outcome.refusal.clear();
        outcome.rank    = promoted.rank;
        outcome.balance = promoted.sealBalance;
        return outcome;
    };
}

MapLuaGrandCompanySupplyHandler MapRuntime::MakeGrandCompanySupplyHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto characterId     = source.character ? source.character->id : 0U;
    return [this, &result, id, generation, worldGeneration, characterId, eventOwner](
               std::uint32_t actorId, const MapLuaGrandCompanySupplyArguments& values)
    {
        MapLuaGrandCompanySupplyResult outcome;
        auto*                          session = sessions_.GetSession(id);
        if (!session || !session->character || session->registrationGeneration != generation ||
            session->worldRegistrationGeneration != worldGeneration || session->character->id != characterId ||
            actorId != characterId || eventOwner == 0 || session->currentEventOwner != eventOwner || outerGenericVars_ ||
            !AirshipInventoryReady(*session) || session->activeTradeTransaction)
        {
            return outcome;
        }
        const GrandCompanySupplyRequest request{ values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8] };
        const auto*                     officer        = scriptActorLookup_ ? scriptActorLookup_->FindByActorId(eventOwner) : nullptr;
        const auto                      officerCompany = officer == nullptr ? 0U : officer->spawn.actorClassId == 1500210U ? 1U
                                                                               : officer->spawn.actorClassId == 1500211U   ? 2U
                                                                               : officer->spawn.actorClassId == 1500212U   ? 3U
                                                                                                                           : 0U;
        if (officerCompany == 0U || request.company != officerCompany)
        {
            return outcome;
        }
        CharacterCore copy   = *session->character;
        const auto    now    = static_cast<std::uint32_t>(CurrentSecondsUtc());
        const auto    handIn = DeliverGrandCompanySupply(copy, request, now, NextWeeklyReset(now, ActiveMapSettings().weeklyResetUtcOffsetSeconds));
        session              = sessions_.GetSession(id);
        if (!session || !session->character || session->registrationGeneration != generation ||
            session->worldRegistrationGeneration != worldGeneration)
        {
            return outcome;
        }
        outcome.delivered = handIn.delivered;
        if (handIn.transaction.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*session, copy);
            outcome.refusal = "unknown";
            return outcome;
        }
        if (!handIn.Succeeded())
        {
            switch (handIn.error)
            {
                case GrandCompanyProgressError::QuotaFilled:
                    outcome.refusal = "quota_filled";
                    break;
                case GrandCompanyProgressError::SealCapExceeded:
                    outcome.refusal = "seal_cap";
                    break;
                case GrandCompanyProgressError::ItemUnavailable:
                    outcome.refusal = "item_unavailable";
                    break;
                default:
                    outcome.refusal = "not_saved";
                    break;
            }
            return outcome;
        }
        session->character->itemPackages                   = std::move(copy.itemPackages);
        session->character->activeEquipment                = std::move(copy.activeEquipment);
        session->character->nextGeneratedServerItemIdFloor = copy.nextGeneratedServerItemIdFloor;
        session->character->vars                           = std::move(copy.vars);
        result.clientSends.insert(result.clientSends.end(), handIn.inventory.clientSends.begin(), handIn.inventory.clientSends.end());
        luaPlayersInWorldStale_ = true;
        outcome.applied         = true;
        outcome.refusal.clear();
        outcome.quantity = handIn.quantity;
        outcome.seals    = handIn.sealsPaid;
        return outcome;
    };
}

EventRuntimeResult MapRuntime::SetPlayerDream(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  dreamId,
    std::uint8_t  innId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetPlayerDreamPacket(actorId, dreamId, innId);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetPlayerItemStorage(
    std::uint32_t sessionId,
    std::uint32_t actorId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (!session->savedArmoire.has_value())
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetPlayerItemStoragePacket(
            session->character->id,
            BuildArmoireStorageBits(*session->savedArmoire));
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetCutsceneBook(
    std::uint32_t         sessionId,
    std::uint32_t         actorId,
    std::span<const bool> cutsceneFlags,
    std::string_view      companionNpcName,
    std::int16_t          companionSkin,
    std::uint8_t          companionPersonality,
    std::uint8_t          companionCoordinate)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetCutsceneBookPacket(
            actorId,
            cutsceneFlags,
            companionNpcName,
            companionSkin,
            companionPersonality,
            companionCoordinate);
    runtime_detail::AppendEventPacket(result, std::move(packet));
    return result;
}

std::uint64_t MapRuntime::PartyMarkKey(const MapSession& session) const
{
    // Keyed by group, so a promotion keeps the marks and a disband orphans them.
    if (session.currentParty.has_value() && session.currentParty->groupId != 0)
    {
        return session.currentParty->groupId;
    }
    return protocol::game::support::kPlayerWorkGroupFlag | session.ActorId();
}

void MapRuntime::ForgetPartyTargetMarks(const std::uint32_t actorId)
{
    if (const MapSession* player = sessions_.FindSessionByCharacterId(actorId);
        player != nullptr && (!player->currentParty.has_value() || player->currentParty->memberActorIds.size() <= 1))
    {
        partyTargetMarks_.erase(PartyMarkKey(*player));
    }
    for (auto& [key, holders] : partyTargetMarks_)
    {
        std::replace(holders.begin(), holders.end(), actorId, 0U);
    }
}

void MapRuntime::PruneOrphanedPartyTargetMarks()
{
    std::erase_if(partyTargetMarks_, [this](const auto& marks)
                  {
                      const auto ids = sessions_.SessionIds();
                      return std::none_of(ids.begin(), ids.end(), [this, &marks](const std::uint32_t id)
                                          {
                                              const MapSession* member = sessions_.GetSession(id);
                                              return member != nullptr && member->character.has_value() &&
                                                     PartyMarkKey(*member) == marks.first;
                                          });
                  });
}

std::uint32_t MapRuntime::PartySignValue(std::uint64_t partyKey, std::uint32_t actorId) const
{
    // Self sign in the thousands digits, the party's target mark in the millions.
    // xivl-decomp:docs/actor/player-nameplate-icons.md
    const MapSession* player = sessions_.FindSessionByCharacterId(actorId);
    std::uint32_t     value  = player != nullptr ? player->targetSign * 1000U : 0U;
    const auto        marks  = partyTargetMarks_.find(partyKey);
    if (marks != partyTargetMarks_.end())
    {
        for (std::size_t index = 0; index < marks->second.size(); ++index)
        {
            if (marks->second[index] == actorId)
            {
                value += (kFirstTargetMarkId + static_cast<std::uint32_t>(index)) * 1000000U;
            }
        }
    }
    return value;
}

bool MapRuntime::ApplyLuaPlayerSetPartySign(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const std::uint32_t selfActorId = session->character->id;
    const std::uint64_t partyKey    = PartyMarkKey(*session);
    const auto          buildSign   = [this, partyKey](std::uint32_t actorId)
    {
        const std::vector<protocol::map::SetActorPropertyValue> values = {
            protocol::map::MakeSetActorPropertyUInt32(
                hash::MurmurHash2("charaWork.parameterTemp.targetInformation"), PartySignValue(partyKey, actorId))
        };
        return protocol::map::BuildSetActorPropertyValuesPacket(actorId, "charaWork/stateForAll", values);
    };

    if (!action.partySignTargetActorId.has_value())
    {
        session->targetSign = action.partySignId;
        auto packet         = buildSign(selfActorId);
        if (!packet.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        const std::uint32_t plain = action.partySignId * 1000U;
        if (PartySignValue(partyKey, selfActorId) == plain)
        {
            // Nearby viewers get it through the peer mirror of this reply.
            result.clientSends.push_back(std::move(*packet));
            return true;
        }

        // The value carries the party's mark, so the mirror must not see it.
        const std::vector<protocol::map::SetActorPropertyValue> values = {
            protocol::map::MakeSetActorPropertyUInt32(hash::MurmurHash2("charaWork.parameterTemp.targetInformation"), plain)
        };
        const auto strangerPacket =
            protocol::map::BuildSetActorPropertyValuesPacket(selfActorId, "charaWork/stateForAll", values);
        if (!strangerPacket.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        for (const std::uint32_t viewerId : sessions_.SessionIds())
        {
            const MapSession* viewer = sessions_.GetSession(viewerId);
            if (viewer == nullptr || viewer->isClientless || !viewer->character.has_value() ||
                !SessionKnowsActor(*viewer, selfActorId))
            {
                continue;
            }
            AppendPendingSessionSends(viewerId, { PartyMarkKey(*viewer) == partyKey ? *packet : *strangerPacket });
        }
        return true;
    }

    const std::uint32_t target   = *action.partySignTargetActorId;
    auto&               holders  = partyTargetMarks_[partyKey];
    std::uint32_t       previous = 0;
    // The field holds one mark, and each mark has one holder.
    std::replace(holders.begin(), holders.end(), target, 0U);
    if (action.partySignId >= kFirstTargetMarkId && action.partySignId - kFirstTargetMarkId < holders.size())
    {
        previous = std::exchange(holders[action.partySignId - kFirstTargetMarkId], target);
    }

    std::vector<std::uint32_t> recipients = { selfActorId };
    if (session->currentParty.has_value())
    {
        for (const std::uint32_t memberActorId : session->currentParty->memberActorIds)
        {
            if (memberActorId != selfActorId)
            {
                recipients.push_back(memberActorId);
            }
        }
    }
    // Queued rather than replied, so the peer mirror cannot show one party's mark to strangers.
    for (const std::uint32_t changed : { previous, target })
    {
        if (changed == 0U)
        {
            continue;
        }
        const auto packet = buildSign(changed);
        if (!packet.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        for (const std::uint32_t recipient : recipients)
        {
            const MapSession* member = sessions_.FindSessionByCharacterId(recipient);
            if (member != nullptr && member->zoneId == session->zoneId && SessionKnowsActor(*member, changed))
            {
                AppendPendingSessionSends(member->sessionId, { *packet });
            }
        }
    }
    return true;
}

} // namespace bahamut::map
