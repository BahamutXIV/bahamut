#include "map_runtime.h"

#include "actor/achievement_data.h"
#include "actor/character_persistence.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_entity.h"
#include "db/database.h"
#include "grand_company.h"
#include "hash/murmur2.h"
#include "inventory/item_operations.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "quest_journal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

constexpr std::string_view kCaravanAreaName = "SimpleContentCaravan";

// Step values: xivl-client-scripts:docs/director-duty-presentation.md, Caravan escort steps.
constexpr std::uint8_t kCaravanStepCommence = 40;
constexpr std::uint8_t kCaravanStepEscort   = 70;
constexpr std::uint8_t kCaravanStepFailure  = 90;

// Counts the saved payments, so a retry after a lost reply pays nothing twice.
constexpr std::string_view kCaravanClaimVar = "caravan.claim";
constexpr std::uint32_t    kGysahlGreensId  = 3011317U;

[[nodiscard]] std::optional<protocol::SubPacket> buildCaravanStepPacket(
    const std::uint32_t directorActorId, const std::uint32_t finishTime, const std::uint8_t step, const std::uint32_t sessionId)
{
    using namespace protocol::map;
    const std::vector<SetActorPropertyValue> values{
        MakeSetActorPropertyUInt32(hash::MurmurHash2("work.finishTime"), finishTime),
        MakeSetActorPropertyByte(hash::MurmurHash2("work.step"), step)
    };
    auto packet = BuildSetActorPropertyValuesPacket(directorActorId, "work/step", values);
    if (packet)
    {
        packet->header.targetId = sessionId;
    }
    return packet;
}

} // namespace

void MapRuntime::SettleCaravanPayment(MapSession& session, const bool greensOnly, std::vector<protocol::SubPacket>& sends)
{
    if (!session.pendingCaravanResult || !session.character)
    {
        return;
    }
    if (!QuestOutcomeAdmissible(session, *session.character) || session.activeTradeTransaction)
    {
        ShowWarningFmt("caravan payment held, player busy: sessionId={}", session.sessionId);
        return;
    }
    auto&               pending = *session.pendingCaravanResult;
    const std::uint32_t id      = session.character->id;
    const std::string   claimName{ kCaravanClaimVar };
    const std::uint32_t nowUtc = CurrentSecondsUtc();

    const auto clearClaim = [&pending]
    {
        pending.claimSequence.reset();
        pending.claimCargo  = 0;
        pending.claimSeals  = 0;
        pending.claimGreens = 0;
    };
    const auto takeClaimedParts = [&pending]
    {
        pending.cargo -= pending.claimCargo;
        pending.seals -= pending.claimSeals;
        pending.greens -= pending.claimGreens;
    };
    // A try that was not saved is repeated with its own parts before anything added since.
    bool          retrying    = false;
    std::uint32_t retryCargo  = 0;
    std::uint32_t retrySeals  = 0;
    std::uint32_t retryGreens = 0;
    if (pending.claimSequence)
    {
        std::optional<std::int32_t> stored;
        const auto                  read = RunCharacterTransaction(id, [&]
                                                                   {
                                                      return ReadQuestVarInCurrentTransaction(id, claimName, nowUtc, stored);
                                                                   });
        if (read.outcome != InventorySaveResult::Saved)
        {
            ShowWarningFmt("caravan payment held, claim unreadable: characterId={}", id);
            return;
        }
        if (stored.value_or(0) >= *pending.claimSequence)
        {
            takeClaimedParts();
        }
        else
        {
            retrying    = true;
            retryCargo  = pending.claimCargo;
            retrySeals  = pending.claimSeals;
            retryGreens = pending.claimGreens;
        }
        clearClaim();
    }

    const std::uint32_t company = session.character->gcCurrent;
    // Seals go to the player's own company. A player with none is paid cargo progress only.
    if (!greensOnly && company == 0U)
    {
        pending.seals = 0;
    }

    const std::uint32_t dueCargo  = retrying ? retryCargo : pending.cargo;
    const std::uint32_t dueSeals  = retrying ? std::min(retrySeals, pending.seals) : pending.seals;
    const std::uint32_t dueGreens = retrying ? retryGreens : pending.greens;

    const auto accepts = [&session, id](const InventoryOperation& operation)
    {
        CharacterCore trial = *session.character;
        return ApplyInventoryOperations(trial, id, std::span{ &operation, std::size_t{ 1 } }).Succeeded();
    };
    std::vector<InventoryOperation> operations;
    std::uint32_t                   sealItemId    = 0;
    std::uint32_t                   seals         = 0;
    std::uint32_t                   greens        = 0;
    bool                            greensRefused = false;
    const auto                      sealItem      = GrandCompanySealItemId(company);
    const auto                      sealCap       = GrandCompanySealCap(GrandCompanyRank(*session.character, company));
    if (!greensOnly && dueSeals > 0 && sealItem && sealCap &&
        GrandCompanySealBalance(*session.character, company) + dueSeals <= *sealCap)
    {
        InventoryOperation operation;
        operation.packageId = kCharacterItemPackageCurrencyCrystals;
        operation.itemId    = *sealItem;
        operation.quantity  = dueSeals;
        operation.quality   = 1U;
        if (accepts(operation))
        {
            sealItemId = *sealItem;
            seals      = dueSeals;
            operations.push_back(operation);
        }
    }
    if (dueGreens > 0)
    {
        const auto catalog = luaRuntime_ ? luaRuntime_->FindItemData(kGysahlGreensId) : std::nullopt;
        if (catalog)
        {
            InventoryOperation operation;
            operation.packageId = kCharacterItemPackageNormal;
            operation.itemId    = kGysahlGreensId;
            operation.quantity  = dueGreens;
            operation.quality   = 1U;
            operation.maxStack  = catalog->maxStack;
            if (accepts(operation))
            {
                greens = dueGreens;
                operations.push_back(operation);
            }
            else
            {
                greensRefused = true;
            }
        }
    }
    const std::uint32_t cargo = greensOnly || !achievementLookupEnabled_ ? 0U : dueCargo;

    const auto append = [&session, &sends](std::vector<protocol::SubPacket>&& packets)
    {
        for (auto& packet : packets)
        {
            packet.header.targetId = session.sessionId;
            sends.push_back(std::move(packet));
        }
    };
    const auto message = [&](const std::uint16_t textId, std::span<const std::uint8_t> params)
    {
        auto sent = SendGameMessage(session.sessionId, kWorldMasterActorId, kWorldMasterActorId, textId, protocol::map::kMessageTypeSystem, params);
        append(std::move(sent.clientSends));
    };
    const auto reportFullBag = [&]
    {
        if (greensRefused)
        {
            // INVENTORY_FULL in scripts/enum/game_message.lua.
            constexpr std::uint16_t kInventoryFullTextId = 60022;
            message(kInventoryFullTextId, {});
        }
    };
    const auto dropIfSettled = [&session]
    {
        const auto& owed = *session.pendingCaravanResult;
        if (!owed.claimSequence && owed.cargo == 0 && owed.seals == 0 && owed.greens == 0)
        {
            session.pendingCaravanResult.reset();
        }
    };
    if (cargo == 0 && operations.empty())
    {
        if (retrying)
        {
            SettleCaravanPayment(session, greensOnly, sends);
            return;
        }
        reportFullBag();
        dropIfSettled();
        return;
    }

    CharacterCore            copy = *session.character;
    InventoryOperationResult inventory;
    if (!operations.empty())
    {
        inventory = ApplyInventoryOperations(copy, id, operations);
        if (!inventory.Succeeded())
        {
            ShowWarningFmt("caravan payment held, items refused: characterId={}", id);
            return;
        }
        for (ItemChange& change : inventory.stateChanges)
        {
            change.guardItemIdentity = true;
        }
    }
    std::vector<AchievementProgressChange> achievements;
    if (cargo > 0)
    {
        // Protected cargo thresholds for Handle with Care I-IV and Chocobo Shrugged.
        constexpr std::array<std::uint32_t, 5> thresholds{ 100, 500, 1000, 5000, 10000 };
        // Five consecutive achievement ids, one per threshold.
        constexpr std::uint32_t firstAchievementId = 1558;
        for (std::size_t index = 0; index < thresholds.size(); ++index)
        {
            achievements.push_back({ firstAchievementId + static_cast<std::uint32_t>(index), cargo, 0, thresholds[index], true });
        }
    }

    pending.claimCargo  = cargo;
    pending.claimSeals  = seals;
    pending.claimGreens = greens;
    AchievementSaveResult achieved;
    const auto            work = [&]() -> CharacterSaveResult
    {
        std::optional<std::int32_t> stored;
        auto                        saved = ReadQuestVarInCurrentTransaction(id, claimName, nowUtc, stored);
        if (!saved.Succeeded())
        {
            return saved;
        }
        pending.claimSequence = stored.value_or(0) + 1;
        saved                 = WriteItemChangesInCurrentTransaction(id, inventory.stateChanges);
        if (!saved.Succeeded())
        {
            return saved;
        }
        if (!achievements.empty())
        {
            saved = SaveCharacterAchievementProgressInCurrentTransaction(id, achievements, achieved);
            if (!saved.Succeeded())
            {
                return saved;
            }
        }
        GenericVarTransactionContext context{ true, false };
        const auto                   counted = ApplyGenericCharacterVar(
            id, claimName, GenericVarOperation::Set, *pending.claimSequence, 0, &context);
        if (!counted.Pending())
        {
            return { CharacterRepositoryError::QueryFailed, { db::DbError::QueryFailed, "save caravan claim failed" }, 0 };
        }
        return saved;
    };
    const auto saved = RunCharacterTransaction(id, work);
    if (saved.outcome == InventorySaveResult::Unknown)
    {
        ShowWarningFmt("caravan payment unconfirmed: characterId={}", id);
        RequireInventoryReload(session, copy);
        return;
    }
    if (saved.outcome != InventorySaveResult::Saved)
    {
        ShowWarningFmt("caravan payment not saved: characterId={}", id);
        clearClaim();
        return;
    }
    const std::int32_t sequence = *pending.claimSequence;
    takeClaimedParts();
    clearClaim();

    CharacterCore& live                 = *session.character;
    live.itemPackages                   = std::move(copy.itemPackages);
    live.activeEquipment                = std::move(copy.activeEquipment);
    live.nextGeneratedServerItemIdFloor = std::max(live.nextGeneratedServerItemIdFloor, copy.nextGeneratedServerItemIdFloor);
    std::erase_if(live.vars, [&claimName](const auto& var)
                  {
                      return var.name == claimName;
                  });
    live.vars.push_back({ claimName, sequence, 0 });
    luaPlayersInWorldStale_ = true;

    append(std::move(inventory.clientSends));
    for (const auto& [itemId, amount] : { std::pair{ sealItemId, seals }, std::pair{ kGysahlGreensId, greens } })
    {
        const auto params = runtime_detail::EncodeTwoNumberLuaParams(itemId, amount);
        if (amount > 0 && params)
        {
            // OBTAIN_ITEM in scripts/enum/game_message.lua.
            constexpr std::uint16_t kObtainItemTextId = 25246;
            message(kObtainItemTextId, *params);
        }
    }
    if (!retrying)
    {
        reportFullBag();
    }
    dropIfSettled();

    if (cargo > 0)
    {
        live.achievementPoints = achieved.points;
        if (!achieved.earnedIds.empty())
        {
            const auto summary = GetAchievementSummary(session.ActorId());
            if (!summary.Succeeded() || !PublishEarnedAchievements(session, achieved, *summary.summary, sends))
            {
                ShowWarningFmt("caravan achievement publication failed: characterId={}", id);
            }
        }
    }
    // What was added since the repeated try is paid under a fresh sequence.
    if (retrying)
    {
        SettleCaravanPayment(session, greensOnly, sends);
    }
}

bool MapRuntime::ApplyLuaCaravan(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (action.kind == MapLuaRuntimeActionKind::PlayerClaimCaravanReward)
    {
        if (session == nullptr || !session->character || action.actorId != session->ActorId() || !HasCurrentEvent(*session))
        {
            return FailLuaAction(result, status, "Caravan claim ownership");
        }
        SettleCaravanPayment(*session, action.caravanGreensOnly, result.clientSends);
        return true;
    }
    MapDirectorState*    director = session != nullptr ? FindDirector(*session, action.actorId) : nullptr;
    MapContentAreaState* area     = nullptr;
    if (session != nullptr)
    {
        for (MapContentAreaState& candidate : session->contentAreas)
        {
            if (!candidate.isFinished && candidate.directorActorId == action.actorId && candidate.areaName == kCaravanAreaName)
            {
                area = &candidate;
                break;
            }
        }
    }
    if (director == nullptr || area == nullptr || director->scriptPath != "CaravanGuard/CaravanGuardDirector")
    {
        return FailLuaAction(result, status, "Caravan Director ownership");
    }
    const auto isLoadedMember = [this, area](const MapContentParticipant& participant)
    {
        const MapSession* member = sessions_.GetSession(participant.sessionId);
        return member != nullptr && member->registrationGeneration == participant.registrationGeneration &&
               member->zoneInComplete && ResolveParticipantArea(*member) == area;
    };
    if (action.kind == MapLuaRuntimeActionKind::DirectorSetCaravanStep)
    {
        const std::uint8_t step = action.caravanStep;
        if (status.hook != MapLuaHookKind::Content || area->caravanFinishTime == 0 ||
            (step != kCaravanStepCommence && step != kCaravanStepEscort && step != kCaravanStepSuccess && step != kCaravanStepFailure))
        {
            return FailLuaAction(result, status, "Caravan step");
        }
        // Steps only advance and an outcome is final, so a repeated close reopens no banner.
        if (step <= area->caravanStep || area->caravanStep >= kCaravanStepSuccess)
        {
            return true;
        }
        if (session->zoneInComplete)
        {
            auto packet = buildCaravanStepPacket(action.actorId, area->caravanFinishTime, step, session->sessionId);
            if (!packet)
            {
                return FailLuaAction(result, status, "Caravan step packet");
            }
            result.clientSends.push_back(std::move(*packet));
        }
        // Finishing the area returns the members before the beat's broadcast, so each gets its own copy.
        for (MapContentParticipant& participant : area->participants)
        {
            // A member still loading takes the opening steps from a later update.
            if (!isLoadedMember(participant))
            {
                continue;
            }
            auto packet = buildCaravanStepPacket(action.actorId, area->caravanFinishTime, step, participant.sessionId);
            if (!packet)
            {
                return FailLuaAction(result, status, "Caravan step packet");
            }
            participant.caravanStepSent = true;
            AppendPendingSessionSends(participant.sessionId, { std::move(*packet) });
        }
        area->caravanStep = step;
        return true;
    }
    if (action.kind == MapLuaRuntimeActionKind::DirectorCompleteCaravan)
    {
        // The shared route's arrival, timeout and one-escort/four-attacker gates.
        if (status.hook != MapLuaHookKind::Content || !area->warpComplete || area->ownerLeft ||
            area->caravanProgress < 98 || area->runElapsedMillis >= 300000 || session->Hp() == 0 ||
            area->caravanFailed || action.caravanCargo > 9 || action.caravanSeals < 1 || action.caravanSeals > 150 ||
            action.caravanCompany < 1 || action.caravanCompany > 3 || action.caravanNameOffset > 3)
        {
            return FailLuaAction(result, status, "Caravan completion");
        }
        std::size_t attackers = 0;
        std::size_t escorts   = 0;
        for (const MapContentActorState& actor : area->spawnedActors)
        {
            if (!actor.isBattleNpc)
            {
                continue;
            }
            actor.isHostile ? ++attackers : ++escorts;
            const MobState* mob = mobs_.Get(actor.actorId);
            if ((actor.isHostile && !actor.isDefeated && (mob == nullptr || mob->Hp() > 0)) ||
                (!actor.isHostile && (mob == nullptr || mob->Hp() == 0)))
            {
                return FailLuaAction(result, status, "Caravan encounter remains active");
            }
        }
        if (attackers != 4 || escorts != 1)
        {
            return FailLuaAction(result, status, "Caravan roster incomplete");
        }
        const std::uint32_t        areaId = area->contentAreaId;
        std::vector<std::uint32_t> recipients{ session->sessionId };
        for (const MapContentParticipant& participant : area->participants)
        {
            const MapSession* member = sessions_.GetSession(participant.sessionId);
            if (member != nullptr && member->registrationGeneration == participant.registrationGeneration &&
                ResolveParticipantArea(*member, true) == area && member->Hp() > 0)
            {
                recipients.push_back(member->sessionId);
            }
        }
        for (const std::uint32_t recipient : recipients)
        {
            area = FindContentArea(*session, areaId);
            if (std::find(area->caravanCompletedActorIds.begin(), area->caravanCompletedActorIds.end(), recipient) != area->caravanCompletedActorIds.end())
            {
                continue;
            }
            MapSession* member = sessions_.GetSession(recipient);
            if (!member->pendingCaravanResult)
            {
                member->pendingCaravanResult.emplace();
            }
            MapCaravanResult& owed = *member->pendingCaravanResult;
            owed.cargo += action.caravanCargo;
            owed.seals += action.caravanSeals;
            owed.runCargo   = action.caravanCargo;
            owed.company    = action.caravanCompany;
            owed.nameOffset = action.caravanNameOffset;
            owed.killCount  = static_cast<std::uint32_t>(attackers);
            area->caravanCompletedActorIds.push_back(recipient);
        }
        return true;
    }
    if (action.kind == MapLuaRuntimeActionKind::DirectorFailCaravan)
    {
        if (status.hook != MapLuaHookKind::Content || !area->warpComplete || area->ownerLeft ||
            action.caravanGreens < 1 || action.caravanGreens > 12 ||
            (!area->caravanFailed && !area->caravanCompletedActorIds.empty()))
        {
            return FailLuaAction(result, status, "Caravan failure");
        }
        area->caravanFailed = true;
        // Downed members are paid too.
        std::vector<std::uint32_t> recipients{ session->sessionId };
        for (const MapContentParticipant& participant : area->participants)
        {
            if (isLoadedMember(participant))
            {
                recipients.push_back(participant.sessionId);
            }
        }
        // A payment that cannot be made never fails the action: the area must still close.
        for (const std::uint32_t recipient : recipients)
        {
            if (std::find(area->caravanCompletedActorIds.begin(), area->caravanCompletedActorIds.end(), recipient) != area->caravanCompletedActorIds.end())
            {
                continue;
            }
            MapSession* member = sessions_.GetSession(recipient);
            if (!member->pendingCaravanResult)
            {
                member->pendingCaravanResult.emplace();
            }
            member->pendingCaravanResult->greens += action.caravanGreens;
            area->caravanCompletedActorIds.push_back(recipient);
            std::vector<protocol::SubPacket> sends;
            SettleCaravanPayment(*member, true, sends);
            if (recipient == status.sessionId)
            {
                result.clientSends.insert(result.clientSends.end(), sends.begin(), sends.end());
            }
            else
            {
                AppendPendingSessionSends(recipient, std::move(sends));
            }
        }
        return true;
    }
    const CharacterPosition& marker = action.destinationPosition;
    if (action.caravanFinishTime == 0 || action.caravanProgress > 100 ||
        action.caravanStatus < 1 || action.caravanStatus > 5 || action.caravanHpStatus < 1 || action.caravanHpStatus > 3 ||
        !std::isfinite(marker.x) || !std::isfinite(marker.y) || !std::isfinite(marker.z) ||
        (area->caravanFinishTime != 0 && area->caravanFinishTime != action.caravanFinishTime) ||
        action.caravanProgress < area->caravanProgress)
    {
        return FailLuaAction(result, status, "Caravan presentation fields");
    }
    // Client fields and marker lane: xivl-client-scripts:docs/content-director-ui-contracts.md,
    // xivl-decomp:docs/actor/map-marker-lanes.md. Walking status does not draw an escaped marker.
    using namespace protocol::map;
    std::vector<std::pair<std::string, std::vector<SetActorPropertyValue>>> updates;
    updates.push_back({ "work/progress", { MakeSetActorPropertyByte(hash::MurmurHash2("work.progressPer"), action.caravanProgress) } });
    std::vector<SetActorPropertyValue> movement;
    std::vector<SetActorPropertyValue> health;
    for (std::uint32_t index = 0; index < 3; ++index)
    {
        const std::string suffix = "[" + std::to_string(index) + "]";
        movement.push_back(MakeSetActorPropertyByte(hash::MurmurHash2("work.chocoboStatus" + suffix), action.caravanStatus));
        health.push_back(MakeSetActorPropertyByte(hash::MurmurHash2("work.chocoboHPStatus" + suffix), action.caravanHpStatus));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerX" + suffix), static_cast<float>(marker.x)));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerY" + suffix), static_cast<float>(marker.y)));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerZ" + suffix), static_cast<float>(marker.z)));
    }
    updates.push_back({ "work/status", std::move(movement) });
    updates.push_back({ "work/hp", std::move(health) });
    for (MapContentParticipant& participant : area->participants)
    {
        if (area->caravanStep != kCaravanStepEscort || participant.caravanStepSent || !isLoadedMember(participant))
        {
            continue;
        }
        std::vector<protocol::SubPacket> opening;
        for (const std::uint8_t step : { kCaravanStepCommence, kCaravanStepEscort })
        {
            auto packet = buildCaravanStepPacket(action.actorId, area->caravanFinishTime, step, participant.sessionId);
            if (!packet)
            {
                return FailLuaAction(result, status, "Caravan step packet");
            }
            opening.push_back(std::move(*packet));
        }
        participant.caravanStepSent = true;
        AppendPendingSessionSends(participant.sessionId, std::move(opening));
    }
    for (const auto& [target, values] : updates)
    {
        auto packet = BuildSetActorPropertyValuesPacket(action.actorId, target, values);
        if (!packet)
        {
            return FailLuaAction(result, status, "Caravan presentation packet");
        }
        result.clientSends.push_back(std::move(*packet));
    }
    area->caravanFinishTime = action.caravanFinishTime;
    area->caravanProgress   = action.caravanProgress;
    return true;
}

} // namespace bahamut::map
