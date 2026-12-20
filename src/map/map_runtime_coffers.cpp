#include "map_runtime.h"

#include "actor/system_actor_spawn.h"
#include "db/database.h"
#include "inventory/item_persistence.h"
#include "map_runtime_internal.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <random>
#include <utility>
#include <vector>

namespace bahamut::map
{

void MapRuntime::SetOpenWorldCoffers(
    std::vector<data::OpenWorldCoffer>      coffers,
    std::vector<ScriptActorSpawnDefinition> actors)
{
    for (auto& actor : actors)
    {
        const auto found = std::find_if(coffers.begin(), coffers.end(), [&](const auto& entry)
                                        {
                                            return actor.uniqueId == "coffer_" + entry.id && actor.zoneId == entry.zoneId;
                                        });
        if (found == coffers.end())
        {
            continue;
        }
        actor.position               = found->positions.front().position;
        actor.registrationGeneration = nextGmActorRegistrationGeneration_++;
        forcedInstanceActorSpawn_.push_back(actor);
        openWorldCoffers_.push_back({ *found, std::move(actor), 0, true });
    }
}

EventRuntimeResult MapRuntime::OpenWorldCoffer(
    std::uint32_t sessionId, std::uint32_t actorId, std::uint64_t nowMillis)
{
    MapSession*             session        = sessions_.GetSession(sessionId);
    constexpr std::uint16_t kCofferRefused = 25084; // M25_UNABLE_COMPLETE_TRANSACTION_25084.
    constexpr std::uint16_t kCofferTooFar  = 25081; // M25_TOO_FAR_AWAY in scripts/enum/game_message.lua.
    constexpr std::uint16_t kInventoryFull = 60022; // INVENTORY_FULL in scripts/enum/game_message.lua.
    const auto              refuse         = [&](std::uint16_t message)
    {
        return SendGameMessage(sessionId, kWorldMasterActorId, kWorldMasterActorId, message, protocol::map::kMessageTypeSystem);
    };
    const auto found = std::find_if(openWorldCoffers_.begin(), openWorldCoffers_.end(), [actorId](const auto& state)
                                    {
                                        return state.actor.actorId == actorId;
                                    });
    // The map engine holds its single-writer lock through grant and despawn.
    if (session == nullptr || !session->character || found == openWorldCoffers_.end() || !found->available ||
        session->currentEventOwner != actorId || session->currentEventName != "talkDefault" || outerGenericVars_ || !AirshipInventoryReady(*session) || session->activeTradeTransaction ||
        session->character->currentPrivateArea.has_value() || session->character->currentPrivateAreaType != 0 || session->character->EffectiveZoneId() != found->actor.zoneId ||
        std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actorId) == session->streamedActorIds.end())
    {
        return refuse(kCofferRefused);
    }
    const auto& playerPosition = session->character->position;
    const auto& cofferPosition = found->actor.position;
    // Public coffer interaction range is six yalms.
    const auto distance = std::hypot(playerPosition.x - cofferPosition.x, playerPosition.z - cofferPosition.z);
    if (!std::isfinite(distance) || distance > 6.0)
    {
        return refuse(kCofferTooFar);
    }
    const auto* normal = FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
    if (normal == nullptr)
    {
        return refuse(kCofferRefused);
    }
    const auto key = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                  {
                                      return item.itemId == found->definition.keyItemId && item.quantity > 0 && item.serverItemId != 0 && !item.dealing;
                                  });
    if (key == normal->items.end() || luaRuntime_ == nullptr)
    {
        return refuse(kCofferRefused);
    }
    std::vector<InventoryOperation>      eligible;
    std::vector<const data::CofferLoot*> eligibleLoot;
    std::vector<double>                  weights;
    for (const auto& entry : found->definition.loot)
    {
        const auto item = luaRuntime_->FindItemData(entry.itemId);
        if (!item)
        {
            continue;
        }
        InventoryOperation grant;
        grant.packageId   = kCharacterItemPackageNormal;
        grant.itemId      = entry.itemId;
        grant.quantity    = 1;
        grant.quality     = 1;
        grant.maxStack    = item->maxStack;
        grant.isRare      = item->isRare;
        grant.isExclusive = item->isExclusive;
        // The planner's rare rule for a plain Normal-package add: one held copy refuses it.
        if (item->isRare && std::any_of(normal->items.begin(), normal->items.end(), [&](const auto& held)
                                        {
                                            return held.itemId == entry.itemId;
                                        }))
        {
            continue;
        }
        eligible.push_back(grant);
        eligibleLoot.push_back(&entry);
        weights.push_back(entry.weight);
    }
    if (!protocol::map::BuildRemoveActorPacket(actorId))
    {
        return refuse(kCofferRefused);
    }
    std::vector<InventoryOperation> operations;
    if (!eligible.empty())
    {
        const auto  roll   = std::discrete_distribution<std::size_t>(weights.begin(), weights.end())(normalLootRandom_);
        auto        grant  = eligible[roll];
        const auto& reward = *eligibleLoot[roll];
        grant.quantity     = std::uniform_int_distribution<std::uint32_t>(reward.minQuantity, reward.quantity)(normalLootRandom_);
        if (grant.quantity != 0)
        {
            operations.push_back(grant);
        }
    }
    if (found->definition.gilMax != 0)
    {
        const auto gil = luaRuntime_->FindItemData(kGilItemId);
        if (!gil)
        {
            return refuse(kCofferRefused);
        }
        InventoryOperation currency;
        currency.packageId = kCharacterItemPackageCurrencyCrystals;
        currency.itemId    = gil->itemId;
        currency.quantity  = std::uniform_int_distribution<std::uint32_t>(found->definition.gilMin, found->definition.gilMax)(normalLootRandom_);
        currency.quality   = 1;
        currency.maxStack  = gil->maxStack;
        if (currency.quantity != 0)
        {
            operations.push_back(currency);
        }
    }
    if (operations.empty())
    {
        return refuse(kCofferRefused);
    }
    InventoryOperation payment;
    payment.kind         = InventoryOperationKind::RemoveItemAtSlot;
    payment.packageId    = kCharacterItemPackageNormal;
    payment.itemId       = key->itemId;
    payment.quantity     = 1;
    payment.quality      = key->quality;
    payment.slot         = static_cast<std::uint16_t>(std::distance(normal->items.begin(), key));
    payment.serverItemId = key->serverItemId;
    // Capacity is checked before the key can free a slot; both changes save together.
    operations.push_back(payment);
    CharacterCore copy        = *session->character;
    auto          transaction = ApplyInventoryOperations(copy, copy.id, operations);
    if (!transaction.Succeeded() || (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy)))
    {
        return refuse(transaction.error == InventoryOperationError::Full ? kInventoryFull : kCofferRefused);
    }
    auto record                 = std::make_shared<NormalLootRecord>();
    record->sessionId           = sessionId;
    record->characterId         = session->character->id;
    record->mapGeneration       = session->registrationGeneration;
    record->worldGeneration     = session->worldRegistrationGeneration;
    record->selected            = true;
    record->won                 = true;
    record->planPending         = true;
    auto& lootTransaction       = *record->transaction;
    lootTransaction.characterId = record->characterId;
    lootTransaction.markerName  = NormalLootReceiptName(actorId, found->actor.registrationGeneration);
    FreezeNormalLootPlan(lootTransaction, *session->character, std::move(transaction.stateChanges), copy.nextGeneratedServerItemIdFloor);
    if (!normalLoot_.emplace(lootTransaction.markerName, record).second)
    {
        return refuse(kCofferRefused);
    }
    found->available = false;
    found->pending   = record;
    if (!RetryNormalLootRecord(record))
    {
        if (lootTransaction.sharedStatus->status == NormalLootStatus::Unissued ||
            (lootTransaction.sharedStatus->status == NormalLootStatus::Conflict && !lootTransaction.sharedStatus->mayHaveIssued) ||
            (lootTransaction.sharedStatus->status == NormalLootStatus::Terminal && !lootTransaction.sharedStatus->saved))
        {
            normalLoot_.erase(lootTransaction.markerName);
            lootTransaction.sharedStatus->status = NormalLootStatus::Terminal;
            found->pending.reset();
            found->available = true;
            RefreshNormalLootHold(record->characterId);
        }
        return refuse(kCofferRefused);
    }
    EventRuntimeResult result;
    result.clientSends = DrainPendingSessionSends(sessionId);
    DespawnOpenWorldCoffer(*found, nowMillis == 0 ? CurrentMillisecondsUtc() : nowMillis, sessionId, &result.clientSends);
    return result;
}

void MapRuntime::DespawnOpenWorldCoffer(OpenWorldCofferState& state, std::uint64_t nowMillis, std::uint32_t callerSessionId, std::vector<protocol::SubPacket>* sends)
{
    const auto actorId = state.actor.actorId;
    const auto remove  = protocol::map::BuildRemoveActorPacket(actorId);
    if (!remove)
    {
        return;
    }
    // The normal grant already queued one OBTAIN_ITEM notice per gain at save.
    state.pending.reset();
    state.available = false;
    state.respawnAt = nowMillis + state.definition.respawnSeconds * 1000ULL;
    std::erase_if(forcedInstanceActorSpawn_, [actorId](const auto& actor)
                  {
                      return actor.actorId == actorId;
                  });
    RemoveActorFromStreams(actorId, &*remove, callerSessionId, sends);
}

void MapRuntime::ReconcileOpenWorldCoffers(std::uint64_t nowMillis)
{
    for (auto& state : openWorldCoffers_)
    {
        if (state.pending)
        {
            auto& sharedStatus = *state.pending->transaction->sharedStatus;
            if (sharedStatus.status == NormalLootStatus::Terminal && sharedStatus.saved)
            {
                DespawnOpenWorldCoffer(state, nowMillis, 0, nullptr);
            }
            else if (!sharedStatus.saved && (sharedStatus.status == NormalLootStatus::Terminal ||
                                             sharedStatus.status == NormalLootStatus::Unissued ||
                                             (sharedStatus.status == NormalLootStatus::Conflict && !sharedStatus.mayHaveIssued)))
            {
                const auto record = state.pending;
                normalLoot_.erase(record->transaction->markerName);
                sharedStatus.status = NormalLootStatus::Terminal;
                state.pending.reset();
                state.available = true;
                RefreshNormalLootHold(record->characterId);
            }
            continue;
        }
        if (state.available)
        {
            continue;
        }
        // A clock stepped backward must not stretch the respawn wait.
        state.respawnAt = std::min<std::uint64_t>(state.respawnAt, nowMillis + state.definition.respawnSeconds * 1000ULL);
        if (nowMillis < state.respawnAt)
        {
            continue;
        }
        state.actor.registrationGeneration = nextGmActorRegistrationGeneration_++;
        forcedInstanceActorSpawn_.push_back(state.actor);
        state.available = true;
        for (const auto sessionId : players_.SessionsInZone(state.actor.zoneId))
        {
            if (auto* session = sessions_.GetSession(sessionId))
            {
                MapRuntimeResult stream;
                if (StreamNearbyZoneActors(stream, *session))
                {
                    AppendPendingSessionSends(sessionId, std::move(stream.clientSends));
                }
                else
                {
                    ShowErrorFmt("coffer: actor streaming failed: actor={} session={} error={}", state.actor.actorId, sessionId, static_cast<int>(stream.error));
                }
            }
        }
    }
}

} // namespace bahamut::map
