#include "map_runtime.h"

#include "crafting/crafting_facility.h"
#include "crafting/synthesis_actions.h"
#include "crafting/synthesis_formulas.h"
#include "crafting/synthesis_persistence.h"
#include "crafting/synthesis_session.h"
#include "data/enums/command.h"
#include "guildleve_journal.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "quest_journal.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace runtime_detail
{

[[nodiscard]] std::string CraftInventoryOperationErrorCode(
    const InventoryOperationError error)
{
    switch (error)
    {
        case InventoryOperationError::Full:
            return "inventoryFull";
        case InventoryOperationError::InsufficientResource:
            return "insufficientResource";
        case InventoryOperationError::AlreadyHasUnique:
            return "alreadyHasUnique";
        case InventoryOperationError::None:
            return {};
        case InventoryOperationError::MissingItemPackage:
        case InventoryOperationError::UnknownPackage:
        case InventoryOperationError::InvalidOperation:
        case InventoryOperationError::InvalidQuality:
        case InventoryOperationError::InvalidRepairTarget:
        case InventoryOperationError::StaleRepairTarget:
        case InventoryOperationError::PacketBuildFailed:
            return "invalidOperation";
    }
    return "invalidOperation";
}

} // namespace runtime_detail

using runtime_detail::CraftInventoryOperationErrorCode;

[[nodiscard]] std::string PrepareCraftInventoryOperations(
    const CharacterCore&                           character,
    std::uint32_t                                  actorId,
    std::span<const MapLuaCraftInventoryOperation> craftOperations,
    IMapLuaRuntime&                                luaRuntime,
    std::vector<InventoryOperation>&               operations)
{
    if (actorId != character.id || craftOperations.empty() || craftOperations.size() > 32)
    {
        return "invalidOperation";
    }

    for (const MapLuaCraftInventoryOperation& craftOperation : craftOperations)
    {
        if (!craftOperation.sourceItem.has_value())
        {
            continue;
        }

        const MapLuaCraftInventorySourceItem& source = *craftOperation.sourceItem;
        const CharacterItemPackage*           sourcePackage =
            FindCharacterItemPackage(character, source.packageId);
        if (craftOperation.kind != MapLuaCraftInventoryOperationKind::AddItem ||
            craftOperation.packageId != kCharacterItemPackageNormal ||
            source.packageId != kCharacterItemPackageNormal ||
            craftOperation.quantity != 1 || source.serverItemId == 0 ||
            sourcePackage == nullptr || source.slot >= sourcePackage->items.size())
        {
            return "invalidOperation";
        }

        const CharacterInventoryItem& sourceItem = sourcePackage->items[source.slot];
        const bool                    exactSourceExists =
            sourceItem.serverItemId == source.serverItemId &&
            sourceItem.itemId == source.itemId && sourceItem.quantity == 1;
        const std::size_t matchingDebits  = static_cast<std::size_t>(std::count_if(
            craftOperations.begin(), craftOperations.end(), [&source](const MapLuaCraftInventoryOperation& candidate)
            {
                return candidate.kind == MapLuaCraftInventoryOperationKind::RemoveItemAtSlot &&
                       candidate.packageId == source.packageId &&
                       candidate.slot == source.slot &&
                       candidate.serverItemId == source.serverItemId &&
                       candidate.itemId == source.itemId && candidate.quantity == 1;
            }));
        const std::size_t matchingOutputs = static_cast<std::size_t>(std::count_if(
            craftOperations.begin(), craftOperations.end(), [&source](const MapLuaCraftInventoryOperation& candidate)
            {
                return candidate.kind == MapLuaCraftInventoryOperationKind::AddItem &&
                       candidate.sourceItem.has_value() &&
                       candidate.sourceItem->packageId == source.packageId &&
                       candidate.sourceItem->slot == source.slot &&
                       candidate.sourceItem->serverItemId == source.serverItemId &&
                       candidate.sourceItem->itemId == source.itemId;
            }));
        if (!exactSourceExists || matchingDebits != 1 || matchingOutputs != 1)
        {
            return "invalidOperation";
        }
    }

    operations.reserve(craftOperations.size());
    for (const MapLuaCraftInventoryOperation& craftOperation : craftOperations)
    {
        std::uint16_t quality = craftOperation.quality;
        if (craftOperation.kind == MapLuaCraftInventoryOperationKind::RemoveItemAtSlot &&
            !craftOperation.hasQuality)
        {
            const auto package = std::find_if(
                character.itemPackages.begin(), character.itemPackages.end(), [&craftOperation](const CharacterItemPackage& candidate)
                {
                    return candidate.packageId == craftOperation.packageId;
                });
            if (package != character.itemPackages.end() &&
                craftOperation.slot < package->items.size())
            {
                const CharacterInventoryItem& source = package->items[craftOperation.slot];
                if (source.serverItemId == craftOperation.serverItemId &&
                    source.itemId == craftOperation.itemId)
                {
                    quality = source.quality;
                }
            }
        }

        InventoryOperation operation;
        operation.packageId    = craftOperation.packageId;
        operation.itemId       = craftOperation.itemId;
        operation.quantity     = craftOperation.quantity;
        operation.quality      = quality;
        operation.slot         = craftOperation.slot;
        operation.serverItemId = craftOperation.serverItemId;
        switch (craftOperation.kind)
        {
            case MapLuaCraftInventoryOperationKind::AddItem:
                if (craftOperation.packageId != kCharacterItemPackageNormal)
                {
                    return "invalidOperation";
                }
                operation.kind = InventoryOperationKind::AddItem;
                if (const std::optional<MapLuaItemEntry> item =
                        luaRuntime.FindItemData(craftOperation.itemId))
                {
                    operation.maxStack    = item->maxStack;
                    operation.isRare      = item->isRare;
                    operation.isExclusive = item->isExclusive;
                    if (item->durability > 0)
                    {
                        CharacterItemModifiers modifiers;
                        modifiers.durability = item->durability;
                        operation.modifiers  = modifiers;
                    }

                    if (craftOperation.sourceItem.has_value())
                    {
                        const MapLuaCraftInventorySourceItem& source =
                            *craftOperation.sourceItem;
                        const CharacterItemPackage* sourcePackage =
                            FindCharacterItemPackage(character, source.packageId);
                        if (sourcePackage == nullptr || source.slot >= sourcePackage->items.size())
                        {
                            return "invalidOperation";
                        }
                        operation.modifiers = sourcePackage->items[source.slot].modifiers;
                    }
                }
                else
                {
                    return "invalidOperation";
                }
                break;
            case MapLuaCraftInventoryOperationKind::RemoveItem:
                operation.kind = InventoryOperationKind::RemoveItem;
                break;
            case MapLuaCraftInventoryOperationKind::RemoveItemAtSlot:
                operation.kind = InventoryOperationKind::RemoveItemAtSlot;
                break;
        }
        operations.push_back(std::move(operation));
    }

    return {};
}

[[nodiscard]] std::string ApplyCraftInventoryBatchWithPersistence(
    MapSession&                                      session,
    std::span<const MapLuaCraftInventoryOperation>   craftOperations,
    IMapLuaRuntime&                                  luaRuntime,
    const std::function<void(const CharacterCore&)>& requireInventoryReload)
{
    CharacterCore                   copy = *session.character;
    std::vector<InventoryOperation> operations;
    const auto                      error = PrepareCraftInventoryOperations(copy, copy.id, craftOperations, luaRuntime, operations);
    if (!error.empty())
    {
        return error;
    }
    InventoryOperationResult transaction =
        ApplyCraftInventoryOperations(copy, copy.id, operations);
    if (!transaction.Succeeded())
    {
        return CraftInventoryOperationErrorCode(transaction.error);
    }

    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]()
        {
            return WriteItemChangesInCurrentTransaction(copy.id, transaction.stateChanges);
        });
    if (saved.outcome != InventorySaveResult::Saved)
    {
        // A lost save reply is not a rollback; reload applies the saved rows
        // without discarding the live event's coroutine waits.
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            requireInventoryReload(copy);
        }
        return "persistenceFailed";
    }
    ApplyAirshipInventory(*session.character, copy, 0);

    session.pendingClientSends.insert(
        session.pendingClientSends.end(),
        std::make_move_iterator(transaction.clientSends.begin()),
        std::make_move_iterator(transaction.clientSends.end()));
    return {};
}

[[nodiscard]] MapLuaCraftInventoryBatchHandler MakeCraftInventoryBatchHandler(
    IMapLuaRuntime*                           runtime,
    MapSession&                               session,
    std::uint64_t                             eventOwner,
    std::function<bool()>                     refuseTransaction,
    std::function<void(const CharacterCore&)> requireInventoryReload)
{
    if (runtime == nullptr)
    {
        return {};
    }
    return [runtime, &session, eventOwner, refuseTransaction = std::move(refuseTransaction), requireInventoryReload = std::move(requireInventoryReload)](
               std::span<const MapLuaCraftInventoryOperation> operations)
    {
        if (!session.character.has_value() ||
            eventOwner > std::numeric_limits<std::uint32_t>::max() ||
            !IsCraftCommandOwner(static_cast<std::uint32_t>(eventOwner)))
        {
            return std::string("unavailable");
        }
        if (session.synthesisTransaction)
        {
            return std::string("activeSynthesis");
        }
        if ((refuseTransaction && refuseTransaction()) || !AirshipInventoryReady(session))
        {
            return std::string("persistenceFailed");
        }
        std::string error = ApplyCraftInventoryBatchWithPersistence(session, operations, *runtime, requireInventoryReload);
        ShowInfoFmt(
            "diag craft inventory batch owner={} actor={} operations={} error={}",
            eventOwner,
            session.character->id,
            operations.size(),
            error);
        DebugEventsFmt(
            "trace-craft-inventory-batch actor={} owner={} operations={} error={}",
            session.character->id,
            eventOwner,
            operations.size(),
            error);
        return error;
    };
}

namespace
{

struct SynthesisSaveResult
{
    std::string         error;
    InventorySaveResult resultCode     = InventorySaveResult::NotSaved;
    std::uint32_t       paidExperience = 0;
};

} // namespace

MapLuaCraftInventoryBatchHandler MapRuntimeInventory::MakeCraftInventoryBatchHandlerForSession(
    MapSession&         session,
    const std::uint64_t eventOwner)
{
    return MakeCraftInventoryBatchHandler(
        runtime_.luaRuntime_,
        session,
        eventOwner,
        [this]
        {
            return runtime_.outerGenericVars_.has_value();
        },
        [this, &session](const CharacterCore& pending)
        {
            RequireInventoryReloadForCraftEvent(session, pending);
        });
}

MapLuaSynthesisSessionHandler MapRuntimeInventory::MakeSynthesisSessionHandlerForSession(
    MapSession& ownerSession, const std::uint32_t eventOwnerId)
{
    auto saveSynthesis = [this](MapSession& copy, std::span<const MapLuaCraftInventoryOperation> craftOperations, std::uint32_t experience, std::uint32_t qualityBonusPercent, std::vector<protocol::SubPacket>& inventorySends, std::vector<protocol::SubPacket>& experienceSends) -> SynthesisSaveResult
    {
        const auto characterId = copy.character->id;
        auto*      localCraft  = copy.synthesisTransaction && copy.synthesisTransaction->localCraft ? &*copy.synthesisTransaction->localCraft : nullptr;
        if (localCraft)
        {
            localCraft->appraisalMultiplier = ActiveMapSettings().localGuildleveAppraisalMult;
            localCraft->extraRewardDraw     = [this]()
            {
                return std::uniform_int_distribution<std::uint32_t>(0, 99)(runtime_.normalLootRandom_);
            };
        }
        MarkSynthesisReload(copy, localCraft != nullptr);
        LocalCraftSaveScope scope{ runtime_.sessions_, copy.sessionId, copy.registrationGeneration, [this, characterId]()
                                   {
                                       if (const auto found = synthesisReloads_.find(characterId); found != synthesisReloads_.end())
                                       {
                                           found->second.saving = false;
                                       }
                                   } };
        if (localCraft)
        {
            if (auto* live = runtime_.sessions_.FindSessionByCharacterId(characterId))
            {
                live->localGuildleveSaving = true;
            }
        }
        SynthesisSaveResult saved;
        // A local commission credits its receipt and appraisal only; the supplied output never enters inventory.
        std::vector<MapLuaCraftInventoryOperation> debitsOnly;
        if (localCraft)
        {
            std::copy_if(craftOperations.begin(), craftOperations.end(), std::back_inserter(debitsOnly), [](const auto& operation)
                         {
                             return operation.kind != MapLuaCraftInventoryOperationKind::AddItem;
                         });
            craftOperations = debitsOnly;
        }
        bool creditOnly = experience == 0;
        if (!creditOnly)
        {
            std::vector<InventoryOperation> operations;
            if (!localCraft || !craftOperations.empty())
            {
                saved.error = PrepareCraftInventoryOperations(
                    *copy.character, characterId, craftOperations, *runtime_.luaRuntime_, operations);
            }
            if (saved.error.empty())
            {
                MapRuntimeResult    result;
                MapLuaRuntimeStatus status;
                status.sessionId   = copy.sessionId;
                status.characterId = characterId;
                status.zoneId      = copy.character->EffectiveZoneId();
                MapLuaRuntimeAction action;
                action.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
                action.expAmount = experience;
                if (copy.synthesisTransaction)
                {
                    const ClassId classId     = copy.character->parameters.mainSkill;
                    const int     playerLevel = copy.character->classLevels.GetLevelForClassId(classId).value_or(copy.character->parameters.mainSkillLevel);
                    const int     recipeLevel = copy.synthesisTransaction->recipeLevel;
                    const int     baseTwice   = crafting::SynthesisExperience::GetBaseExperienceTwice(playerLevel, recipeLevel != 0 ? recipeLevel : playerLevel);
                    const auto    base        = static_cast<std::uint32_t>(baseTwice) * 50U;
                    const auto    exact       = static_cast<std::uint32_t>(baseTwice) * (100U + qualityBonusPercent) / 2U;
                    // An award that differs from the formula has no known fraction.
                    action.restedActivity = exact / 100U == experience
                                                ? RestedActivity{ base, exact % 100U }
                                                : RestedActivity{ std::min(base, experience * 100U), 0U };
                }
                action.restedActivity.manualStatusId    = static_cast<std::uint32_t>(bahamut::StatusEffect::CraftersGrace);
                action.restedActivity.manualBase        = experience;
                bool                        saveReached = false;
                const ExperienceItemOutcome items{
                    .operations = operations,
                    .crafting   = true,
                    .supplied   = localCraft != nullptr,
                    .save       = [characterId, localCraft, &saveReached](std::span<const ItemChange> changes, const CharacterExperienceProgress& progress)
                    {
                        saveReached = true;
                        return RunCharacterTransaction(characterId, [&]() -> CharacterSaveResult
                                                       {
                                                           if (localCraft)
                                                           {
                                                               CharacterSaveResult craft = SaveLocalGuildleveCraftResultInCurrentTransaction(characterId, *localCraft);
                                                               if (!craft.Succeeded())
                                                               {
                                                                   return craft;
                                                               }
                                                           }
                                                           return WriteItemChangesWithExperienceInCurrentTransaction(characterId, changes, progress);
                                                       });
                    }
                };
                const bool applied = runtime_.ApplyPlayerExperienceWithItems(result, status, action, copy, items, inventorySends, saved.resultCode);
                if (localCraft && !saveReached)
                {
                    // EXP was refused with nothing written, and the spent attempt still earns its credit.
                    creditOnly          = true;
                    const auto& refusal = result.luaRuntimeStatus.message;
                    ShowWarningFmt("local synthesis EXP refused: characterId={} reason={}", characterId, refusal.empty() ? "class experience unavailable" : refusal);
                }
                else if (!applied || result.error != MapRuntimeError::None)
                {
                    saved.error = result.luaRuntimeStatus.message.empty() ? "synthesisReloadRequired" : result.luaRuntimeStatus.message;
                }
                else
                {
                    experienceSends      = std::move(result.clientSends);
                    saved.paidExperience = experience;
                }
            }
        }
        if (creditOnly)
        {
            std::vector<InventoryOperation> operations;
            if (!localCraft || !craftOperations.empty())
            {
                saved.error = PrepareCraftInventoryOperations(
                    *copy.character, characterId, craftOperations, *runtime_.luaRuntime_, operations);
            }
            if (saved.error.empty())
            {
                InventoryOperationResult transaction;
                if (!operations.empty())
                {
                    transaction = ApplyCraftInventoryOperations(
                        *copy.character, characterId, operations, localCraft != nullptr);
                }
                const auto craftChangeCount = transaction.stateChanges.size();
                const auto error            = transaction.Succeeded()
                                                  ? runtime_detail::AppendActivityGearWear(*runtime_.luaRuntime_, copy, *copy.character, transaction)
                                                  : transaction.error;
                if (error != InventoryOperationError::None)
                {
                    saved.error = runtime_detail::CraftInventoryOperationErrorCode(error);
                }
                else
                {
                    const CharacterTransactionResult result = RunCharacterTransaction(
                        characterId,
                        [&]() -> CharacterSaveResult
                        {
                            if (localCraft)
                            {
                                CharacterSaveResult craft = SaveLocalGuildleveCraftResultInCurrentTransaction(characterId, *localCraft);
                                if (!craft.Succeeded())
                                {
                                    return craft;
                                }
                            }
                            return WriteItemChangesInCurrentTransaction(characterId, transaction.stateChanges);
                        });
                    saved.resultCode = result.outcome;
                    if (!result.save.Succeeded())
                    {
                        saved.error = "persistenceFailed";
                    }
                    else
                    {
                        inventorySends = std::move(transaction.clientSends);
                        if (transaction.stateChanges.size() > craftChangeCount && runtime_.RecalculatePlayerStats(copy))
                        {
                            // Activity wear may have broken equipped gear.
                            static_cast<void>(runtime_.AppendPlayerStatProperties(inventorySends, copy));
                        }
                    }
                }
            }
        }
        if (localCraft && saved.resultCode == InventorySaveResult::Saved && saved.error.empty())
        {
            const auto definitions   = runtime_.luaRuntime_->LocalGuildleveDefinitions();
            const auto savedSnapshot = ReadLocalGuildleveCraftSnapshot(characterId, localCraft->receipt.guildleveId, definitions);
            const auto receipt       = std::find_if(savedSnapshot.receipts.begin(), savedSnapshot.receipts.end(), [&](const auto& row)
                                                    {
                                                  return row.guildleveId == localCraft->receipt.guildleveId && row.variant == localCraft->receipt.variant &&
                                                         row.generation == localCraft->receipt.generation && row.sequence == localCraft->receipt.sequence &&
                                                         row.recipeId == localCraft->receipt.recipeId && row.token == localCraft->receipt.token &&
                                                         row.outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded &&
                                                         row.outputQuantity == localCraft->outputQuantity && row.finalQuality == localCraft->finalQuality;
                                                    });
            const auto journal       = std::find_if(copy.character->localGuildleves.begin(), copy.character->localGuildleves.end(), [&](const auto& row)
                                                    {
                                                  return row.slot == localCraft->journal.slot;
                                                    });
            if (!savedSnapshot.applied || !savedSnapshot.appraisalReady || !savedSnapshot.journal.attempt || savedSnapshot.journal.slot != localCraft->journal.slot ||
                savedSnapshot.journal.questId != localCraft->receipt.guildleveId || savedSnapshot.journal.abandoned || savedSnapshot.journal.completed ||
                savedSnapshot.journal.attempt->variant != localCraft->receipt.variant || savedSnapshot.journal.attempt->generation != localCraft->receipt.generation ||
                savedSnapshot.journal.attempt->attemptsRemaining != localCraft->journal.attempt->attemptsRemaining ||
                receipt == savedSnapshot.receipts.end() || journal == copy.character->localGuildleves.end())
            {
                saved.error = "synthesisReloadRequired";
            }
            else
            {
                *journal = savedSnapshot.journal;
            }
        }
        auto& reload               = synthesisReloads_.at(characterId);
        reload.saving              = false;
        reload.reservedItemIdFloor = std::max(reload.reservedItemIdFloor, copy.character->nextGeneratedServerItemIdFloor);
        return saved;
    };
    auto finish = [this](std::uint32_t characterId, bool recover)
    {
        if (!recover)
        {
            synthesisReloads_.erase(characterId);
        }
        if (auto* live = runtime_.sessions_.FindSessionByCharacterId(characterId))
        {
            live->synthesisReloadPending = recover;
        }
    };
    auto refuseTransaction = [this]
    {
        return runtime_.outerGenericVars_.has_value();
    };
    auto reserveLocal = [this](MapSession& owner, const MapLuaSynthesisRequest& request, std::string_view token)
    {
        MarkSynthesisReload(owner, true);
        const auto          characterId = owner.character->id;
        LocalCraftSaveScope scope{ runtime_.sessions_, owner.sessionId, owner.registrationGeneration, [this, characterId]()
                                   {
                                       if (const auto found = synthesisReloads_.find(characterId); found != synthesisReloads_.end())
                                       {
                                           found->second.saving = false;
                                       }
                                   } };
        owner.localGuildleveSaving = true;
        auto saved                 = ReserveLocalGuildleveCraft(characterId, request.localGuildleveId, request.localVariant, request.localGeneration, *request.recipe, token, request.localDefinitions);
        return saved;
    };
    auto closeLocal = [this](MapSession& owner)
    {
        return CloseLocalGuildleveSynthesis(owner);
    };
    const auto sessionId  = ownerSession.sessionId;
    const auto generation = ownerSession.registrationGeneration;
    return [runtime = runtime_.luaRuntime_, &sessions = runtime_.sessions_, sessionId, generation, eventOwner = static_cast<std::uint64_t>(eventOwnerId), saveSynthesis = std::move(saveSynthesis), finish = std::move(finish), refuseTransaction = std::move(refuseTransaction), reserveLocal = std::move(reserveLocal), closeLocal = std::move(closeLocal)](const MapLuaSynthesisRequest& request) -> MapLuaSynthesisResult
    {
        auto* session = sessions.GetSession(sessionId);
        if (!runtime || !session || !session->character ||
            session->registrationGeneration != generation || eventOwner != session->currentEventOwner ||
            eventOwner > std::numeric_limits<std::uint32_t>::max() ||
            !IsCraftCommandOwner(static_cast<std::uint32_t>(eventOwner)))
        {
            return { {}, "staleSynthesis" };
        }
        auto& active = session->synthesisTransaction;
        if (request.operation != MapLuaSynthesisOperation::Begin &&
            (!active || active->sessionGeneration != generation || active->eventOwner != eventOwner ||
             active->eventType != session->currentEventType || active->eventName != session->currentEventName))
        {
            return { {}, "staleSynthesis" };
        }
        if (request.operation == MapLuaSynthesisOperation::Cancel)
        {
            if (active->transaction.Token() != request.token)
            {
                return { {}, "staleSynthesis" };
            }
            if (active->localCraft && !closeLocal(*session))
            {
                return { {}, "synthesisReloadRequired" };
            }
            active->transaction.Cancel();
            active.reset();
            return {};
        }
        if (session->localGuildleveSaving || refuseTransaction() || !AirshipInventoryReady(*session))
        {
            return { {}, "persistenceFailed" };
        }
        std::vector<crafting::SynthesisIngredient> debits;
        const MapLuaCraftInventoryOperation*       output = nullptr;
        for (const auto& operation : request.operations)
        {
            if (operation.sourceItem)
            {
                return { {}, "invalidOperation" };
            }
            if (operation.kind == MapLuaCraftInventoryOperationKind::AddItem)
            {
                if (output || operation.packageId != kCharacterItemPackageNormal)
                {
                    return { {}, "invalidOperation" };
                }
                output = &operation;
            }
            else
            {
                debits.push_back({ operation.kind == MapLuaCraftInventoryOperationKind::RemoveItemAtSlot,
                                   operation.packageId,
                                   operation.itemId,
                                   operation.quantity,
                                   operation.quality,
                                   operation.slot,
                                   operation.serverItemId });
            }
        }
        if (!output)
        {
            return { {}, "invalidOperation" };
        }
        if (request.operation == MapLuaSynthesisOperation::Begin)
        {
            if (active || !request.recipe || !HasUsableSynthesisTool(*session->character, runtime, 0) ||
                !HasUsableSynthesisTool(*session->character, runtime, request.toolSlot) ||
                output->itemId != request.recipe->resultItemId || output->quantity != request.recipe->resultQuantity)
            {
                return { {}, "invalidRecipe" };
            }
            // Native local reservation must save before its token is returned.
            auto craftTransaction = crafting::SynthesisTransaction::Begin(*session->character, *request.recipe, debits, request.toolSlot, request.local);
            if (!craftTransaction)
            {
                return { {}, "insufficientResource" };
            }
            if (session->activeTradeTransaction && std::any_of(
                                                       session->activeTradeTransaction->offeringPackage.slots.begin(),
                                                       session->activeTradeTransaction->offeringPackage.slots.end(),
                                                       [&](const auto& offered)
                                                       {
                                                           return offered && craftTransaction->ClaimsItem(offered->item.serverItemId);
                                                       }))
            {
                return { {}, "invalidOperation" };
            }
            const auto token       = craftTransaction->Token();
            const auto eventType   = session->currentEventType;
            const auto eventName   = session->currentEventName;
            const auto characterId = session->character->id;
            const auto classId     = session->character->parameters.mainSkill;
            active                 = MapSynthesisTransaction{ std::move(*craftTransaction), generation, static_cast<std::uint32_t>(eventOwner), eventType, eventName };
            active->recipeLevel    = static_cast<int>(request.recipe->level);
            if (request.local)
            {
                const auto source = std::find_if(request.localDefinitions.begin(), request.localDefinitions.end(), [&](const auto& entry)
                                                 {
                                                     return entry.guildleveId == request.localGuildleveId;
                                                 });
                if (source == request.localDefinitions.end() || source->recommendedClass != ClassIdValue(classId))
                {
                    active->transaction.Cancel();
                    active.reset();
                    return { {}, "invalidRecipe" };
                }
                const auto saved = reserveLocal(*session, request, token);
                session          = sessions.GetSession(sessionId);
                const bool owned = session && session->character && session->registrationGeneration == generation &&
                                   session->currentEventOwner == eventOwner && session->currentEventType == eventType &&
                                   session->currentEventName == eventName && session->character->parameters.mainSkill == classId &&
                                   session->synthesisTransaction && session->synthesisTransaction->transaction.Token() == token;
                if (!saved.applied || !owned)
                {
                    if (owned)
                    {
                        session->synthesisTransaction->transaction.Cancel();
                        session->synthesisTransaction.reset();
                    }
                    finish(characterId, saved.applied || saved.unknown);
                    return { {}, saved.applied || saved.unknown ? "synthesisReloadRequired" : "persistenceFailed" };
                }
                const auto found = std::find_if(session->character->localGuildleves.begin(), session->character->localGuildleves.end(), [&](const auto& row)
                                                {
                                                    return row.slot == saved.journal.slot;
                                                });
                if (found == session->character->localGuildleves.end() || found->questId != saved.journal.questId || !found->attempt ||
                    found->attempt->variant != saved.journal.attempt->variant || found->attempt->generation != saved.journal.attempt->generation)
                {
                    session->synthesisTransaction->transaction.Cancel();
                    session->synthesisTransaction.reset();
                    finish(characterId, true);
                    return { {}, "synthesisReloadRequired" };
                }
                const bool activated = found->attempt->state != saved.journal.attempt->state;
                *found               = saved.journal;
                if (activated)
                {
                    if (const auto packet = BuildLocalGuildleveStatePacket(characterId, *found))
                    {
                        session->pendingClientSends.push_back(*packet);
                    }
                }
                const auto objectiveSource                = std::find_if(request.localDefinitions.begin(), request.localDefinitions.end(), [&](const auto& entry)
                                                                         {
                                                              return entry.guildleveId == saved.journal.questId;
                                                                         });
                session->synthesisTransaction->localCraft = LocalGuildleveCraftResultUpdate{ saved.journal, saved.receipts.back(), request.recipe->resultQuantity, 0.0, objectiveSource->variants[request.localVariant - 1].objectiveQuantity, source->variants[request.localVariant - 1].rewardItemId, source->variants[request.localVariant - 1].rewardQuantity };
                finish(characterId, false);
            }
            return { token, {} };
        }
        if (request.local != active->localCraft.has_value() ||
            (request.local && (!request.finalQuality || !std::isfinite(*request.finalQuality) || *request.finalQuality < 0 || *request.finalQuality > 1000)))
        {
            return { {}, "invalidOperation" };
        }
        if (active->localCraft)
        {
            const auto source = std::find_if(request.localDefinitions.begin(), request.localDefinitions.end(), [&](const auto& entry)
                                             {
                                                 return entry.guildleveId == active->localCraft->receipt.guildleveId;
                                             });
            if (source == request.localDefinitions.end() || output->itemId != source->variants[active->localCraft->receipt.variant - 1].objectiveItemId ||
                active->localCraft->objectiveQuantity != source->variants[active->localCraft->receipt.variant - 1].objectiveQuantity ||
                output->quantity != active->localCraft->outputQuantity || output->quality != 1)
            {
                return { {}, "invalidOperation" };
            }
            active->localCraft->finalQuality = *request.finalQuality;
        }
        if (!active->transaction.Consume(request.token, *session->character, debits, output->itemId, output->quantity, output->quality, request.experience))
        {
            if (active->transaction.Token() == request.token)
            {
                if (active->localCraft && !closeLocal(*session))
                {
                    return { {}, "synthesisReloadRequired" };
                }
                active->transaction.Cancel();
                active.reset();
            }
            return { {}, "staleSynthesis" };
        }
        const auto                       eventType = active->eventType;
        const auto                       eventName = active->eventName;
        const auto                       terminal  = active->transaction;
        MapSession                       copy      = *session;
        std::vector<protocol::SubPacket> sends;
        std::vector<protocol::SubPacket> experienceSends;
        const auto                       saved = saveSynthesis(copy, request.operations, request.experience, request.qualityBonusPercent, sends, experienceSends);
        // Database callbacks can replace the registration or end this event.
        session              = sessions.GetSession(sessionId);
        const bool ownsEvent = session && session->character && session->registrationGeneration == generation &&
                               session->currentEventOwner == eventOwner && session->currentEventType == eventType &&
                               session->currentEventName == eventName &&
                               session->currentEventServerCodes == copy.currentEventServerCodes &&
                               session->currentEventUnknown == copy.currentEventUnknown && session->synthesisTransaction &&
                               session->synthesisTransaction->transaction.Token() == request.token &&
                               session->character->id == copy.character->id &&
                               session->character->parameters.mainSkill == copy.character->parameters.mainSkill;
        if (saved.resultCode == InventorySaveResult::NotSaved)
        {
            finish(copy.character->id, false);
            if (!ownsEvent)
            {
                return { {}, "staleSynthesis" };
            }
            if (session->synthesisTransaction->localCraft && !closeLocal(*session))
            {
                return { {}, "synthesisReloadRequired" };
            }
            session->synthesisTransaction->transaction.Cancel();
            session->synthesisTransaction.reset();
            return { {}, saved.error };
        }
        if (saved.resultCode == InventorySaveResult::Unknown || !ownsEvent || !saved.error.empty())
        {
            // A saved or uncertain save never returns the normal retry path.
            auto cancelledTerminal = terminal;
            cancelledTerminal.Cancel();
            if (ownsEvent)
            {
                session->synthesisTransaction.reset();
            }
            finish(copy.character->id, true);
            return { {}, "synthesisReloadRequired" };
        }
        auto& character      = *session->character;
        auto& savedCharacter = *copy.character;
        if (request.local)
        {
            // A changed attempt state reaches the client's work array in the same flush.
            const auto before         = std::move(character.localGuildleves);
            character.localGuildleves = std::move(savedCharacter.localGuildleves);
            for (const auto& row : character.localGuildleves)
            {
                const auto state = [](const CharacterLocalGuildleve& entry)
                {
                    return entry.attempt ? static_cast<int>(entry.attempt->state) : -1;
                };
                const auto prior = std::find_if(before.begin(), before.end(), [&](const auto& entry)
                                                {
                                                    return entry.slot == row.slot && entry.questId == row.questId;
                                                });
                if (prior == before.end() || state(*prior) != state(row))
                {
                    if (const auto packet = BuildLocalGuildleveStatePacket(character.id, row))
                    {
                        sends.push_back(*packet);
                    }
                }
            }
        }
        character.itemPackages                   = std::move(savedCharacter.itemPackages);
        character.activeEquipment                = std::move(savedCharacter.activeEquipment);
        character.nextGeneratedServerItemIdFloor = std::max(
            character.nextGeneratedServerItemIdFloor, savedCharacter.nextGeneratedServerItemIdFloor);
        character.classExperience          = savedCharacter.classExperience;
        character.classLevels              = savedCharacter.classLevels;
        character.parameters               = savedCharacter.parameters;
        character.battleTemp               = savedCharacter.battleTemp;
        character.foodBonuses              = savedCharacter.foodBonuses;
        character.attributeMedicineBonuses = savedCharacter.attributeMedicineBonuses;
        character.restBonus                = savedCharacter.restBonus;
        character.restBonusExpRate         = savedCharacter.restBonusExpRate;
        character.attributeAllocation      = savedCharacter.attributeAllocation;
        character.hotbar                   = std::move(savedCharacter.hotbar);
        session->bonusPointBudget          = copy.bonusPointBudget;
        session->bonusPointCap             = copy.bonusPointCap;
        session->charaExperienceStep       = copy.charaExperienceStep;
        session->charaExperiencePosition   = copy.charaExperiencePosition;
        CopyPlayerParametersToBattleEntity(character.parameters, *session);
        finish(character.id, false);
        // Lua emits completion and quality-bonus messages before these EXP packets.
        session->synthesisTransaction->transaction.StageSavedExperience(std::move(experienceSends));
        session->pendingClientSends.insert(session->pendingClientSends.end(),
                                           std::make_move_iterator(sends.begin()),
                                           std::make_move_iterator(sends.end()));
        return { {}, {}, saved.paidExperience };
    };
}

void MapRuntimeInventory::SetSynthesisActions(std::vector<SynthesisAction> definitions)
{
    if (runtime_.luaRuntime_)
    {
        runtime_.luaRuntime_->SetSynthesisActions(std::move(definitions));
    }
}

void MapRuntimeInventory::MarkSynthesisReload(const MapSession& session, bool localCraft)
{
    const auto characterId         = session.character->id;
    synthesisReloads_[characterId] = { true, session.registrationGeneration, session.currentEventOwner, session.currentEventType, session.currentEventName, session.character->nextGeneratedServerItemIdFloor, session.currentEventServerCodes, session.currentEventUnknown, session.eventCoroutineWait ? session.eventCoroutineWait->coroutineId : (session.backgroundCoroutineWait ? session.backgroundCoroutineWait->coroutineId : 0), localCraft };
    if (auto* live = runtime_.sessions_.FindSessionByCharacterId(characterId))
    {
        live->synthesisReloadPending = true;
    }
}

void MapRuntimeInventory::RequireInventoryReloadForCraftEvent(const MapSession& session, const CharacterCore& pending)
{
    MarkSynthesisReload(session, false);
    auto& reload               = synthesisReloads_.at(session.character->id);
    reload.saving              = false;
    reload.reservedItemIdFloor = std::max(reload.reservedItemIdFloor, pending.nextGeneratedServerItemIdFloor);
}

void MapRuntimeInventory::RequireInventoryReloadForLiveEvent(const MapSession& session)
{
    RequireInventoryReloadForCraftEvent(session, *session.character);
    auto& reload = synthesisReloads_.at(session.character->id);
    // A write that is not a craft attempt must leave the live event and its coroutine waits to their own script.
    reload.eventOwner = 0;
    reload.eventType  = 0;
    reload.eventName.clear();
}

bool MapRuntimeInventory::CloseLocalGuildleveSynthesis(MapSession& session)
{
    if (!session.synthesisTransaction || !session.synthesisTransaction->localCraft)
    {
        return true;
    }
    if (session.localGuildleveSaving || runtime_.outerGenericVars_)
    {
        return false;
    }
    const auto binding     = *session.synthesisTransaction->localCraft;
    const auto characterId = session.character->id;
    session.synthesisTransaction->transaction.Cancel();
    const bool alreadyRecovering = synthesisReloads_.contains(characterId);
    if (alreadyRecovering)
    {
        synthesisReloads_.at(characterId).saving = true;
    }
    else
    {
        MarkSynthesisReload(session, true);
        // EventStart can already name the replacement while the craft wait remains parked.
        auto& reload       = synthesisReloads_.at(characterId);
        reload.eventOwner  = session.synthesisTransaction->eventOwner;
        reload.eventType   = session.synthesisTransaction->eventType;
        reload.eventName   = session.synthesisTransaction->eventName;
        reload.coroutineId = 0;
        for (const auto* wait : { &session.eventCoroutineWait, &session.backgroundCoroutineWait })
        {
            if (*wait && (*wait)->eventOwner == reload.eventOwner && (*wait)->eventType == reload.eventType && (*wait)->eventName == reload.eventName)
            {
                reload.coroutineId  = (*wait)->coroutineId;
                reload.serverCodes  = (*wait)->eventServerCodes;
                reload.eventUnknown = (*wait)->eventUnknown;
                break;
            }
        }
    }
    const auto          sessionId  = session.sessionId;
    const auto          generation = session.registrationGeneration;
    LocalCraftSaveScope scope{ runtime_.sessions_, sessionId, generation, [this, characterId]()
                               {
                                   if (const auto found = synthesisReloads_.find(characterId); found != synthesisReloads_.end())
                                   {
                                       found->second.saving = false;
                                   }
                               } };
    session.localGuildleveSaving             = true;
    const auto saved                         = CloseLocalGuildleveCraft(characterId, binding.receipt);
    synthesisReloads_.at(characterId).saving = false;
    auto* live                               = runtime_.sessions_.GetSession(sessionId);
    if (!saved.applied || !live || live->registrationGeneration != generation || !live->character || live->character->id != characterId)
    {
        return false;
    }
    const auto closed = std::find_if(saved.receipts.begin(), saved.receipts.end(), [&](const auto& receipt)
                                     {
                                         return receipt.guildleveId == binding.receipt.guildleveId && receipt.variant == binding.receipt.variant &&
                                                receipt.generation == binding.receipt.generation && receipt.sequence == binding.receipt.sequence;
                                     });
    if (closed != saved.receipts.end() && closed->outcome == LocalGuildleveCraftReceipt::Outcome::Closed)
    {
        for (auto& row : live->character->localGuildleves)
        {
            if (row.questId == binding.receipt.guildleveId && row.attempt && row.attempt->variant == binding.receipt.variant &&
                row.attempt->generation == binding.receipt.generation && row.attempt->attemptsRemaining == 0)
            {
                row.attempt->state = CharacterLocalGuildleveAttempt::State::Failed;
                if (const auto packet = BuildLocalGuildleveStatePacket(characterId, row))
                {
                    live->pendingClientSends.push_back(*packet);
                }
            }
        }
    }
    // A close cannot discard a prior uncertain inventory/EXP outcome or its
    // allocated-item floor. The existing reload owner still reloads both.
    if (!alreadyRecovering)
    {
        synthesisReloads_.erase(characterId);
        live->synthesisReloadPending = false;
    }
    return true;
}

bool MapRuntimeInventory::CloseLocalGuildleveSynthesisForTransfer(MapSession& session, std::string_view reason)
{
    if (!session.synthesisTransaction || !session.synthesisTransaction->localCraft)
    {
        return true;
    }
    const auto eventOwner = session.synthesisTransaction->eventOwner;
    const auto eventType  = session.synthesisTransaction->eventType;
    const auto eventName  = session.synthesisTransaction->eventName;
    if (!CloseLocalGuildleveSynthesis(session))
    {
        ShowWarningFmt("local synthesis transfer close failed: sessionId={} reason={}", session.sessionId, reason);
        return false;
    }
    session.synthesisTransaction->transaction.Cancel();
    session.synthesisTransaction.reset();
    for (const MapCoroutineWaitSlot slot : { MapCoroutineWaitSlot::Foreground, MapCoroutineWaitSlot::Background })
    {
        const auto& wait = slot == MapCoroutineWaitSlot::Foreground ? session.eventCoroutineWait : session.backgroundCoroutineWait;
        if (wait && wait->eventOwner == eventOwner && wait->eventType == eventType && wait->eventName == eventName)
        {
            runtime_.ClearLuaEventCoroutineWait(session, slot, reason);
        }
    }
    if (session.currentEventOwner == eventOwner && session.currentEventType == eventType && session.currentEventName == eventName)
    {
        ClearCurrentEvent(session);
    }
    return true;
}

bool MapRuntimeInventory::RecoverSynthesis(std::uint32_t characterId)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto                             found = synthesisReloads_.find(characterId);
    if (found == synthesisReloads_.end())
    {
        return true;
    }
    if (found->second.saving || runtime_.outerGenericVars_)
    {
        return false;
    }
    const auto reload = found->second;
    auto*      live   = runtime_.sessions_.FindSessionByCharacterId(characterId);
    if (live)
    {
        live->synthesisReloadPending = true;
        if (live->registrationGeneration == reload.generation &&
            live->currentEventOwner == reload.eventOwner && live->currentEventType == reload.eventType &&
            live->currentEventName == reload.eventName &&
            live->currentEventServerCodes == reload.serverCodes && live->currentEventUnknown == reload.eventUnknown &&
            (!live->eventCoroutineWait || live->eventCoroutineWait->coroutineId == reload.coroutineId) &&
            (!live->backgroundCoroutineWait || live->backgroundCoroutineWait->eventOwner != reload.eventOwner ||
             live->backgroundCoroutineWait->coroutineId == reload.coroutineId))
        {
            const auto sessionId = live->sessionId;
            auto       ended     = runtime_.EndCurrentEvent(sessionId);
            // An award captured outside any event has nothing to end and still needs the reload.
            const bool noEvent = ended.error == EventRuntimeError::MissingCurrentEvent;
            if (!ended.Succeeded() && !noEvent)
            {
                return false;
            }
            live = runtime_.sessions_.FindSessionByCharacterId(characterId);
            if (!noEvent && live && live->registrationGeneration == reload.generation)
            {
                runtime_.MirrorPeerVisibleSends(sessionId, ended.clientSends);
                runtime_.AppendPendingSessionSends(sessionId, std::move(ended.clientSends));
            }
        }
    }
    live = runtime_.sessions_.FindSessionByCharacterId(characterId);
    if (reload.localCraft && live && live->registrationGeneration == reload.generation && live->synthesisTransaction &&
        live->synthesisTransaction->eventOwner == reload.eventOwner && live->synthesisTransaction->eventType == reload.eventType &&
        live->synthesisTransaction->eventName == reload.eventName)
    {
        if (!CloseLocalGuildleveSynthesisForTransfer(*live, "local-synthesis-reload"))
        {
            return false;
        }
    }
    const auto generation = live ? live->registrationGeneration : 0;
    // Reentrant admission remains held while the existing row fence is read.
    synthesisReloads_.at(characterId).saving = true;
    if (reload.localCraft && !CloseLocalGuildleveCraftsForAdmission(characterId))
    {
        synthesisReloads_.at(characterId).saving = false;
        return false;
    }
    auto loaded                              = LoadSynthesisCharacterFenced(characterId);
    synthesisReloads_.at(characterId).saving = false;
    live                                     = runtime_.sessions_.FindSessionByCharacterId(characterId);
    if (!loaded.Succeeded() || (live && live->registrationGeneration != generation))
    {
        if (live)
        {
            live->synthesisReloadPending = true;
        }
        return false;
    }
    if (live)
    {
        const ClassId       classId    = live->character->parameters.mainSkill;
        const std::uint16_t priorLevel = std::max<std::uint16_t>(live->character->classLevels.GetLevelForClassId(classId).value_or(1), 1);
        MapSession          copy       = *live;
        ApplyAirshipInventory(*copy.character, *loaded.character, reload.reservedItemIdFloor);
        copy.character->localGuildleves = loaded.character->localGuildleves;
        copy.character->classExperience = loaded.character->classExperience;
        copy.character->classLevels     = loaded.character->classLevels;
        // The rested pool is saved with the EXP it boosted, so both reload together.
        copy.character->restBonus           = loaded.character->restBonus;
        copy.character->restBonusCheckpoint = loaded.character->restBonusCheckpoint;
        copy.character->hotbar              = loaded.character->hotbar;
        if (!runtime_.RecalculateCharacterStats(*copy.character))
        {
            return false;
        }
        runtime_.RefreshRestedExperienceRate(*copy.character);
        runtime_.RefreshBonusPointPolicy(copy);
        std::vector<protocol::SubPacket> sends;
        if (!BuildInventoryResync(copy.ActorId(), *copy.character, *live->character, sends) ||
            !AppendCharaExperienceRefresh(sends, *copy.character) ||
            !runtime_detail::AppendExpSkillPointUpdate(sends, copy.ActorId(), classId, copy.character->classExperience.GetExperienceForClassId(classId).value_or(0)) ||
            !runtime_.AppendPlayerStatProperties(sends, copy))
        {
            return false;
        }
        for (const auto& previous : live->character->localGuildleves)
        {
            if (previous.slot >= 8)
            {
                continue;
            }
            const auto present = std::find_if(copy.character->localGuildleves.begin(), copy.character->localGuildleves.end(), [&](const auto& row)
                                              {
                                                  return row.slot == previous.slot;
                                              });
            const auto gone    = present == copy.character->localGuildleves.end();
            const auto packed  = gone ? 0U : present->PackedQuestId();
            const auto state   = [](const CharacterLocalGuildleve& row)
            {
                return row.attempt ? static_cast<int>(row.attempt->state) : -1;
            };
            if (packed == previous.PackedQuestId() && (gone || state(*present) == state(previous)))
            {
                continue;
            }
            // A removed row clears the id, the work array and the done bit together.
            const auto packet = gone ? BuildLocalGuildleveClearPacket(copy.ActorId(), previous.slot) : BuildLocalGuildleveStatePacket(copy.ActorId(), *present);
            if (!packet)
            {
                return false;
            }
            sends.push_back(*packet);
        }
        auto& current                          = *live->character;
        auto& saved                            = *copy.character;
        current.itemPackages                   = std::move(saved.itemPackages);
        current.activeEquipment                = std::move(saved.activeEquipment);
        current.nextGeneratedServerItemIdFloor = saved.nextGeneratedServerItemIdFloor;
        current.localGuildleves                = saved.localGuildleves;
        current.classExperience                = saved.classExperience;
        current.classLevels                    = saved.classLevels;
        current.parameters                     = saved.parameters;
        current.battleTemp                     = saved.battleTemp;
        current.foodBonuses                    = saved.foodBonuses;
        current.attributeMedicineBonuses       = saved.attributeMedicineBonuses;
        current.restBonus                      = saved.restBonus;
        current.restBonusCheckpoint            = saved.restBonusCheckpoint;
        current.restBonusExpRate               = saved.restBonusExpRate;
        current.hotbar                         = std::move(saved.hotbar);
        live->bonusPointBudget                 = copy.bonusPointBudget;
        live->bonusPointCap                    = copy.bonusPointCap;
        live->charaExperienceStep              = 0;
        live->charaExperiencePosition          = 0;
        CopyPlayerParametersToBattleEntity(current.parameters, *live);
        live->synthesisReloadPending = false;
        const auto sessionId         = live->sessionId;
        runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
        const std::uint16_t newLevel = std::max<std::uint16_t>(live->character->classLevels.GetLevelForClassId(classId).value_or(1), 1);
        // Publication below can save rows and start a later reload, which must survive.
        synthesisReloads_.erase(characterId);
        if (newLevel != priorLevel)
        {
            // The rows are already applied, so a presentation failure is only logged.
            MapRuntimeResult levelUps;
            if (newLevel > priorLevel && !runtime_.AppendRecoveredLevelUp(levelUps, *live, classId, priorLevel, newLevel))
            {
                ShowWarningFmt("synthesis reload level-up publication failed: sessionId={}", sessionId);
            }
            runtime_.AppendPendingSessionSends(sessionId, std::move(levelUps.clientSends));
            // Command placement saves hotbar rows; the session may have ended after one.
            live = runtime_.sessions_.FindSessionByCharacterId(characterId);
            if (live)
            {
                runtime_.PublishPlayerLevelToPeers(*live);
                runtime_.ReconcilePartyBonus(*live, true);
            }
        }
        return true;
    }
    synthesisReloads_.erase(characterId);
    return true;
}

EventRuntimeResult MapRuntimeInventory::SetCraftingOrb(
    std::uint32_t sessionId,
    std::uint8_t  chantId)
{
    EventRuntimeResult result;
    const MapSession*  session = MapRuntime::ResolveSessionCharacter(runtime_.sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    const std::uint32_t         actorId = session->character->id;
    protocol::map::ActorSubStat subStat;
    subStat.chantId = chantId;
    result          = runtime_.SetActorSubStat(sessionId, actorId, subStat);
    if (!result.Succeeded())
    {
        return result;
    }
    protocol::map::CommandResult row;
    row.targetId             = actorId;
    row.effectId             = 1U;
    row.hitNum               = 1U;
    EventRuntimeResult latch = runtime_.SendBattleActionResult(
        sessionId, actorId, 22506U, 0x7C000062U, std::span<const protocol::map::CommandResult>{ &row, 1 });
    if (!latch.Succeeded())
    {
        return latch;
    }
    // Publish the orb and neutral action together in client order.
    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(latch.clientSends.begin()),
        std::make_move_iterator(latch.clientSends.end()));
    return result;
}

bool MapRuntime::ApplyLuaCraftingStepResult(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    protocol::map::CommandResult row;
    row.targetId = status.characterId;
    row.effectId = action.itemId;
    row.hitNum   = 1U;
    return AppendLuaActionResult(
        result,
        status,
        SendBattleActionResult(
            status.sessionId,
            status.characterId,
            static_cast<std::uint16_t>(action.animationId),
            0,
            std::span<const protocol::map::CommandResult>{ &row, 1 }),
        "CraftingStepResult");
}

bool MapRuntime::ApplyLuaCraftingCompletion(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    protocol::map::CommandResult row;
    row.targetId = status.characterId;
    row.effectId = action.itemId;
    row.hitNum   = 1U;
    return AppendLuaActionResult(
        result,
        status,
        SendBattleActionResult(
            status.sessionId,
            status.characterId,
            22503,
            action.animationId,
            std::span<const protocol::map::CommandResult>{ &row, 1 }),
        "CraftingCompletion");
}

bool MapRuntime::ApplyLuaCraftingFacilityPurchase(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "missing crafting facility purchaser");
        return false;
    }
    if (!AirshipInventoryReady(*session) || session->cleanseMedicineSaving || session->cleanseMedicinePending)
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    const auto generation                  = session->registrationGeneration;
    session->craftingFacilityReloadPending = true;
    session->craftingFacilitySaving        = true;
    InventorySaveResult resultCode         = InventorySaveResult::NotSaved;
    auto                packets            = crafting::PurchaseCraftingFacility(*session->character, session->statusEffects, action.contentActorClassId, action.statusTier, CurrentMillisecondsUtc(), session->synthesisTransaction ? &session->synthesisTransaction->transaction : nullptr, &resultCode);
    session                                = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || session->registrationGeneration != generation)
    {
        SetLuaActionFailure(result, status, "stale crafting facility purchaser");
        return false;
    }
    session->craftingFacilitySaving        = false;
    session->craftingFacilityReloadPending = resultCode == InventorySaveResult::Unknown;
    if (!packets.has_value())
    {
        SetLuaActionFailure(result, status, "crafting facility purchase was not saved");
        return false;
    }
    FanStatusToParty(status.characterId, packets->statusSends);
    result.clientSends.insert(result.clientSends.end(),
                              std::make_move_iterator(packets->clientSends.begin()),
                              std::make_move_iterator(packets->clientSends.end()));
    return true;
}

bool MapRuntime::ApplyLuaSynthesisExperiencePresentation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character || !session->synthesisTransaction ||
        status.characterId != session->character->id ||
        status.sessionGeneration != session->registrationGeneration)
    {
        SetLuaActionFailure(result, status, "stale synthesis experience presentation");
        return false;
    }
    auto& active = *session->synthesisTransaction;
    if (active.sessionGeneration != session->registrationGeneration ||
        active.eventOwner != session->currentEventOwner || active.eventType != session->currentEventType ||
        active.eventName != session->currentEventName)
    {
        SetLuaActionFailure(result, status, "stale synthesis experience event");
        return false;
    }
    auto packets = active.transaction.TakeSavedExperience(action.synthesisToken, *session->character);
    if (!packets)
    {
        SetLuaActionFailure(result, status, "stale synthesis experience token");
        return false;
    }
    session->synthesisTransaction.reset();
    result.clientSends.insert(result.clientSends.end(),
                              std::make_move_iterator(packets->begin()),
                              std::make_move_iterator(packets->end()));
    return true;
}

} // namespace bahamut::map
