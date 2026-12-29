#include "map_runtime.h"

#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "data/enums/class_name.h"
#include "data/enums/command.h"
#include "db/database.h"
#include "gathering/gathering_session.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::BazaarSignFlags;
using runtime_detail::PlayerRepairData;
using runtime_detail::RepairListingCatalog;

namespace runtime_detail
{

BazaarListingCatalog RepairListingCatalog(const MapLuaItemEntry& entry)
{
    return { entry.itemId, entry.itemId == kGilItemId && entry.maxStack == 0 ? std::numeric_limits<std::uint32_t>::max() : entry.maxStack, entry.isRare, entry.isExclusive, entry.category.starts_with("Normal/") };
}

PlayerRepairCatalog PlayerRepairData(const MapLuaItemEntry& entry)
{
    PlayerRepairCatalog catalog;
    catalog.item           = RepairListingCatalog(entry);
    catalog.isRepairable   = entry.isEquipment && entry.isRepairable;
    catalog.durability     = entry.durability;
    catalog.equipmentLevel = entry.equipmentLevel;
    if (entry.repairSkill >= static_cast<std::uint8_t>(ClassId::Crp) && entry.repairSkill <= static_cast<std::uint8_t>(ClassId::Cul) && entry.repairLevel >= 0 && entry.repairLevel <= 65535)
    {
        catalog.repairSkill = ClassIdFromValue(static_cast<std::uint8_t>(entry.repairSkill));
        catalog.repairLevel = static_cast<std::uint16_t>(entry.repairLevel);
    }
    catalog.materialItemId = entry.repairItem;
    // One dark matter when the catalog count is absent.
    catalog.materialQuantity = std::max(1U, entry.repairItemQuantity);
    return catalog;
}

} // namespace runtime_detail

namespace
{

// Message 40125 reports an NPC repair: item id, item quality and percent of condition restored.
constexpr std::uint16_t kNpcRepairRestoredTextId = 40125;

// Repair EXP increases by 100 per ten repair levels, capped at 500.
[[nodiscard]] std::uint32_t repairExperienceAmount(int repairLevel)
{
    return 100U * static_cast<std::uint32_t>(std::clamp((std::max(repairLevel, 1) - 1) / 10 + 1, 1, 5));
}

} // namespace

MapLuaBazaarPurchaseHandler MapRuntimeInventory::MakePlayerRepairHandlerForSession(MapSession& source, std::uint32_t owner)
{
    using Operation            = MapLuaBazaarPurchaseRequest::Operation;
    using Type                 = MapLuaRuntimeActionArgumentType;
    const auto sessionId       = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    const auto params          = source.currentEventLuaParams;
    const auto characterId     = source.character ? source.character->id : 0U;
    auto       retained        = std::make_shared<std::optional<MapLuaBazaarPurchasePreparation>>();
    auto       running         = std::make_shared<bool>(false);
    return [this, sessionId, generation, worldGeneration, eventName, eventType, params, characterId, owner, retained, running](const MapLuaBazaarPurchaseRequest& request)
    {
        MapLuaBazaarPurchasePreparation refused;
        refused.request      = request;
        refused.error        = "invalid_input";
        const auto sameEvent = [&](const MapSession* session)
        {
            return session && session->character && session->character->id == characterId &&
                   session->registrationGeneration == generation && session->worldRegistrationGeneration == worldGeneration &&
                   session->currentEventOwner == owner && session->currentEventName == eventName &&
                   session->currentEventType == eventType && session->currentEventLuaParams == params;
        };
        auto*      session = runtime_.sessions_.GetSession(sessionId);
        const auto command = request.operation == Operation::RepairOrder ? 24243U : request.operation == Operation::RepairDeal   ? static_cast<std::uint32_t>(bahamut::Command::BazaarDeal)
                                                                                : request.operation == Operation::RepairUndeal   ? static_cast<std::uint32_t>(bahamut::Command::BazaarUndeal)
                                                                                : request.operation == Operation::Repair         ? 22012U
                                                                                : request.operation == Operation::RepairEquipped ? 24244U
                                                                                                                                 : 0U;
        if (!command || owner != (kStaticActorIdBase | command) || !sameEvent(session) || *running || runtime_.outerGenericVars_ || !runtime_.luaRuntime_)
        {
            return refused;
        }
        if (*retained)
        {
            return (*retained)->request == request ? **retained : refused;
        }
        *running = true;
        GenericVarScopeExit scope{ [running]
                                   {
                                       *running = false;
                                   } };
        const auto remember = [&](bool applied, std::string error = {})
        {
            auto outcome    = refused;
            outcome.applied = applied;
            outcome.pending = applied;
            outcome.error   = std::move(error);
            *retained       = outcome;
            return outcome;
        };
        auto input = DecodeLuaParams(params);
        if (!input.Succeeded() || input.arguments.size() < 9 || input.arguments.size() > 10)
        {
            return remember(false, "invalid_input");
        }
        auto& args = input.arguments;
        // Tag 08 coalesces the two consecutive item operands and reserves a
        // synthetic nil. Restore their logical positions before validation.
        if (args[0].type == Type::ItemOffer)
        {
            const auto list = args[0];
            if (list.offerReferences.size() != 2 || args[1].type != Type::Nil ||
                list.offerReferences[0].slot > 255 || list.offerReferences[1].slot > 255)
            {
                return remember(false, "invalid_input");
            }
            for (std::size_t i = 0; i != 2; ++i)
            {
                args[i]                  = {};
                args[i].type             = Type::ItemRef;
                args[i].actorId          = list.actorId;
                args[i].itemRefPackageId = list.offerReferences[i].packageId;
                args[i].itemRefSlot      = static_cast<std::uint8_t>(list.offerReferences[i].slot);
            }
        }
        const auto nil = [&](std::size_t i)
        {
            return args[i].type == Type::Nil;
        };
        const auto number = [&](std::size_t i) -> std::optional<std::uint32_t>
        {
            if (args[i].type != Type::Number || !std::isfinite(args[i].numberValue) || args[i].numberValue < 0 ||
                args[i].numberValue > std::numeric_limits<std::uint32_t>::max() || std::floor(args[i].numberValue) != args[i].numberValue)
            {
                return std::nullopt;
            }
            return static_cast<std::uint32_t>(args[i].numberValue);
        };
        const auto actor = [&](std::size_t i) -> std::optional<std::uint32_t>
        {
            return args[i].type == Type::ActorId ? std::optional(args[i].actorId) : number(i);
        };
        const auto saveListing = [&](const BazaarListingPlan& plan)
        {
            if (!plan.Succeeded() || !sameEvent(session) ||
                (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(plan.copy)))
            {
                return remember(false, plan.error.empty() ? "unavailable" : plan.error);
            }
            session->bazaarPurchaseSaving = true;
            InventorySaveResult resultCode;
            const auto          saved = SaveBazaarListing(plan, resultCode);
            session                   = runtime_.sessions_.GetSession(sessionId);
            if (!session || !session->character || session->registrationGeneration != generation || session->worldRegistrationGeneration != worldGeneration)
            {
                return remember(false, "stale_event");
            }
            session->bazaarPurchaseSaving = false;
            if (resultCode == InventorySaveResult::Unknown ||
                (resultCode == InventorySaveResult::Saved && !sameEvent(session)))
            {
                RequireInventoryReload(*session, plan.copy);
                session->bazaarListingResync = true;
                return remember(false, "purchase_unknown");
            }
            if (!saved.Succeeded() || resultCode != InventorySaveResult::Saved)
            {
                return remember(false, "not_saved");
            }
            const auto                       signs = BazaarSignFlags(*session->character);
            std::vector<protocol::SubPacket> sends;
            const bool                       built = BuildBazaarInventoryPublication(session->ActorId(), plan.copy, *session->character, sends);
            ApplyAirshipInventory(*session->character, plan.copy, 0);
            if (built)
            {
                runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
            }
            else
            {
                session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
            }
            PublishBazaarSign(*session, signs);
            return remember(true);
        };
        const bool cancel = request.operation == Operation::RepairOrder && request.mode == 0;
        if (!nil(3) || !nil(7) || !nil(8) || (!cancel && (!AirshipInventoryReady(*session) || session->activeTradeTransaction)) || session->character->parameters.hp == 0)
        {
            return remember(false, "unavailable");
        }
        if (request.operation == Operation::RepairEquipped)
        {
            // xivl-client-structs:docs/direct-gear-repair-fulfillment.md: slot, then the requester actor.
            if (args.size() != 9 || !number(0) || !nil(1) || !nil(2) || !nil(5) || !nil(6) || !actor(4))
            {
                return remember(false, "invalid_input");
            }
            auto       error   = RepairRequestedEquipment(*session, *actor(4), *number(0));
            const bool applied = error.empty();
            return remember(applied, std::move(error));
        }
        if (request.operation == Operation::RepairOrder)
        {
            if (args.size() != 9 || !number(0) || *number(0) > 3 || *number(0) != request.mode ||
                !nil(1) || !nil(2) || !nil(5) || !nil(6) || (!nil(4) && actor(4) != session->currentTarget))
            {
                return remember(false, "invalid_input");
            }
            auto& character = *session->character;
            if (character.bazaar.repairType == request.mode)
            {
                return remember(false, "duplicate_request");
            }
            // Posting requires one fundable damaged item in the selected category.
            bool       fundable = request.mode == 0;
            const auto normal   = FindCharacterItemPackage(character, kCharacterItemPackageNormal);
            const auto has      = [&](std::uint16_t package, std::uint32_t itemId, std::uint32_t quantity)
            {
                const auto*   pack  = FindCharacterItemPackage(character, package);
                std::uint64_t count = 0;
                if (pack)
                {
                    for (const auto& item : pack->items)
                    {
                        count += item.itemId == itemId && item.quality == 1 && !item.dealing ? item.quantity : 0U;
                    }
                }
                return count >= quantity;
            };
            for (const auto& equipped : character.activeEquipment.entries)
            {
                const bool weapon = equipped.equipSlot <= 1;
                if (fundable || !normal || (request.mode == 1 && !weapon) || (request.mode == 2 && weapon))
                {
                    continue;
                }
                const auto found = std::find_if(normal->items.begin(), normal->items.end(), [&](const auto& item)
                                                {
                                                    return item.serverItemId == equipped.serverItemId;
                                                });
                const auto entry = found == normal->items.end() ? std::nullopt : runtime_.luaRuntime_->FindItemData(found->itemId);
                if (entry && entry->isEquipment && entry->isRepairable && found->modifiers && found->modifiers->durability < entry->durability &&
                    IsItemCompatibleWithClassJob(character, character.parameters.mainSkill, character.currentJob, *entry) &&
                    IsItemCompatibleWithEquipmentSlot(equipped.equipSlot, *entry))
                {
                    const auto catalog = PlayerRepairData(*entry);
                    fundable           = catalog.repairSkill != kNoClassId && catalog.materialItemId != 0 &&
                                         has(kCharacterItemPackageNormal, catalog.materialItemId, catalog.materialQuantity) &&
                                         has(kCharacterItemPackageCurrencyCrystals, kGilItemId, PlayerRepairCommission(catalog));
                }
            }
            if (!fundable || !sameEvent(runtime_.sessions_.GetSession(sessionId)))
            {
                return remember(false, "unfunded_request");
            }
            // Generic work publication and session lifetime. No timer or
            // payment runs here; Operate 0 explicitly clears the mode.
            const std::array values = { protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("charaWork.eventSave.repairType"), static_cast<std::uint8_t>(request.mode)) };
            const auto       packet = protocol::map::BuildSetActorPropertyValuesPacket(session->ActorId(), "charaWork/bazaar", values);
            if (!packet)
            {
                return remember(false, "packet_failed");
            }
            character.bazaar.repairType = static_cast<std::uint8_t>(request.mode);
            runtime_.AppendPendingSessionSends(sessionId, { *packet });
            runtime_.BroadcastToZone(character.EffectiveZoneId(), { *packet }, sessionId, character.position, runtime_.SessionBroadcastScope(*session));
            return remember(true);
        }
        if (args.size() != 10 || args.back().type != Type::Type9 || args.back().type9Item1 == 0 || !actor(4))
        {
            return remember(false, "invalid_input");
        }
        const auto resolve = [&](const MapLuaRuntimeActionArgument& ref, const CharacterCore& character, std::uint64_t identity) -> const CharacterInventoryItem*
        {
            const auto* package = FindCharacterItemPackage(character, ref.itemRefPackageId);
            return ref.type == Type::ItemRef && ref.actorId == character.id && package && ref.itemRefSlot < package->items.size() &&
                           package->items[ref.itemRefSlot].serverItemId == identity
                       ? &package->items[ref.itemRefSlot]
                       : nullptr;
        };
        if (request.operation == Operation::RepairDeal)
        {
            const bool gil    = number(0) == kGilItemId;
            const auto target = resolve(args[1], *session->character, gil ? args.back().type9Item1 : args.back().type9Item2);
            const auto reward = gil ? nullptr : resolve(args[0], *session->character, args.back().type9Item1);
            if (actor(4) != characterId || number(2) != kBazaarModeRepair || !number(5) || !number(6) || *number(6) != 1 ||
                args[1].itemRefPackageId != kCharacterItemPackageNormal || !target || (!gil && !reward) ||
                (gil && args.back().type9Item2 != 0))
            {
                return remember(false, "invalid_input");
            }
            const auto                   targetData = runtime_.luaRuntime_->FindItemData(target->itemId);
            const auto                   rewardData = runtime_.luaRuntime_->FindItemData(gil ? kGilItemId : reward->itemId);
            const auto*                  currency   = FindCharacterItemPackage(*session->character, kCharacterItemPackageCurrencyCrystals);
            std::optional<std::uint16_t> rewardSlot;
            if (gil && currency)
            {
                for (std::size_t i = 0; i < currency->items.size(); ++i)
                {
                    if (currency->items[i].itemId == kGilItemId && currency->items[i].quantity >= *number(5) && !currency->items[i].dealing)
                    {
                        rewardSlot = static_cast<std::uint16_t>(i);
                        break;
                    }
                }
            }
            else if (reward)
            {
                rewardSlot = args[0].itemRefSlot;
            }
            if (!targetData || !rewardData || !rewardSlot || !sameEvent(session))
            {
                return remember(false, gil && !rewardSlot ? "insufficient_gil" : "invalid_item");
            }
            const auto plan = PlanBazaarRepairDeal(*session->character, args[1].itemRefSlot, gil ? kCharacterItemPackageCurrencyCrystals : args[0].itemRefPackageId, *rewardSlot, *number(5), PlayerRepairData(*targetData), RepairListingCatalog(*rewardData));
            if (!plan.Succeeded() || (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(plan.copy)))
            {
                return remember(false, plan.error.empty() ? "unavailable" : plan.error);
            }
            return saveListing(plan);
        }
        auto* requester = request.operation == Operation::RepairUndeal ? session : runtime_.sessions_.FindSessionByCharacterId(*actor(4));
        if (!requester || !requester->character || requester->zoneId != session->zoneId || !AirshipInventoryReady(*requester) || requester->activeTradeTransaction ||
            requester->character->parameters.hp == 0 || requester->character->currentPrivateArea != session->character->currentPrivateArea ||
            requester->character->currentPrivateAreaType != session->character->currentPrivateAreaType)
        {
            return remember(false, "unavailable");
        }
        const auto  reward  = resolve(args[0], *requester->character, args.back().type9Item1);
        const auto* package = FindCharacterItemPackage(*requester->character, kCharacterItemPackageBazaar);
        if (!reward || args[0].itemRefPackageId != kCharacterItemPackageBazaar || !reward->dealing ||
            reward->dealing->bazaarMode != kBazaarModeRepair || reward->dealing->dealingMode != 1 ||
            (reward->dealing->dealingAttached1 >> 16) != kCharacterItemPackageBazaar || !package ||
            (reward->dealing->dealingAttached1 & 0xffff) >= package->items.size())
        {
            return remember(false, "stale_listing");
        }
        const auto targetSlot = static_cast<std::uint16_t>(reward->dealing->dealingAttached1 & 0xffff);
        const auto target     = package->items[targetSlot];
        const auto targetData = runtime_.luaRuntime_->FindItemData(target.itemId);
        const auto rewardData = runtime_.luaRuntime_->FindItemData(reward->itemId);
        if (!targetData || !rewardData)
        {
            return remember(false, "invalid_item");
        }
        if (request.operation == Operation::RepairUndeal)
        {
            if (actor(4) != characterId || !nil(1) || number(2) != kBazaarModeRepair || number(5) != reward->quantity || number(6) != target.quantity || args.back().type9Item2 != 0)
            {
                return remember(false, "invalid_input");
            }
            const auto plan = PlanBazaarRepairUndeal(*session->character, args[0].itemRefSlot, RepairListingCatalog(*targetData), RepairListingCatalog(*rewardData));
            if (!plan.Succeeded())
            {
                return remember(false, plan.error);
            }
            return saveListing(plan);
        }
        // Accepting repairs requires two living players within 5 yalms.
        const auto dx = session->character->position.x - requester->character->position.x;
        const auto dz = session->character->position.z - requester->character->position.z;
        if (requester == session || dx * dx + dz * dz > 25.0F || session->isAutoAttackEnabled || number(2) != 0 || !nil(5) || !nil(6) ||
            !resolve(args[1], *requester->character, args.back().type9Item2) ||
            args[1].itemRefPackageId != kCharacterItemPackageBazaar || args[1].itemRefSlot != targetSlot)
        {
            return remember(false, "invalid_input");
        }
        auto plan = PlanBazaarRepairPurchase(*requester->character, *session->character, args[0].itemRefSlot, PlayerRepairData(*targetData), RepairListingCatalog(*rewardData));
        if (!plan.Succeeded() || (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(plan.transaction.buyerAfter)) ||
            (requester->synthesisTransaction && !requester->synthesisTransaction->transaction.PreservesClaims(plan.transaction.sellerAfter)))
        {
            return remember(false, plan.error.empty() ? "unavailable" : plan.error);
        }
        auto& bazaarTransaction = plan.transaction;
        // The award saves with the purchase, so a lost save reply resolves both
        // through the same resync and never awards twice.
        PendingPlayerExperience      pending;
        std::optional<CharacterCore> leveled;
        bool                         awardExperience = false;
        const bool                   awardBlocked    = session->tonicMedicineRaisePending || session->guildleveGatherSaving ||
                                                       session->pendingGuildleveGatherAction;
        if (!awardBlocked)
        {
            const std::uint32_t expAmount = repairExperienceAmount(bazaarTransaction.repairLevel);
            awardExperience               = PreparePlayerExperience(*session->character, expAmount, runtime_.levelGrowth_ ? &*runtime_.levelGrowth_ : nullptr, false, pending) ==
                                                PlayerExperienceError::None &&
                                            runtime_.PrepareLeveledCharacter(*session->character, pending, leveled);
        }
        bazaarTransaction.repairExperience                   = awardExperience ? &pending.progress : nullptr;
        const auto reserved                                  = std::max(bazaarTransaction.buyerAfter.nextGeneratedServerItemIdFloor, bazaarTransaction.sellerAfter.nextGeneratedServerItemIdFloor);
        session->character->nextGeneratedServerItemIdFloor   = std::max(session->character->nextGeneratedServerItemIdFloor, reserved);
        requester->character->nextGeneratedServerItemIdFloor = std::max(requester->character->nextGeneratedServerItemIdFloor, reserved);
        MapLuaBazaarPurchasePreparation seed;
        seed.request       = request;
        seed.pending       = true;
        const auto settled = SettleBazaar(bazaarTransaction,
                                          { sessionId, generation, worldGeneration },
                                          { requester->sessionId, requester->registrationGeneration, requester->worldRegistrationGeneration },
                                          seed);
        *retained          = settled;
        auto* repairer     = runtime_.sessions_.GetSession(sessionId);
        if (settled.applied && awardExperience && repairer && repairer->character && repairer->character->id == characterId &&
            repairer->registrationGeneration == generation && repairer->worldRegistrationGeneration == worldGeneration)
        {
            MapRuntimeResult    experienceResult;
            MapLuaRuntimeStatus status;
            status.sessionId   = sessionId;
            status.characterId = characterId;
            status.zoneId      = repairer->character->EffectiveZoneId();
            if (runtime_.PublishPlayerExperience(experienceResult, status, *repairer, pending, leveled))
            {
                runtime_.AppendPendingSessionSends(sessionId, std::move(experienceResult.clientSends));
            }
            else
            {
                ShowWarningFmt("Player repair EXP publication failed for character {}", characterId);
            }
        }
        return settled;
    };
}

std::string MapRuntimeInventory::RepairRequestedEquipment(MapSession& repairerSession, std::uint32_t requesterCharacterId, std::uint32_t selector)
{
    // xivl-client-structs:docs/direct-gear-repair-fulfillment.md: client slots
    // are one above equipment slots, and 27 repairs every listed slot.
    constexpr std::array<std::uint16_t, 13> kRepairSlots = { 1, 2, 9, 11, 13, 14, 15, 16, 17, 18, 20, 22, 23 };
    constexpr std::uint32_t                 kRepairAll   = 27;
    if (selector != kRepairAll && std::find(kRepairSlots.begin(), kRepairSlots.end(), selector) == kRepairSlots.end())
    {
        return "invalid_input";
    }
    // A retained link-dead or zoning registration cannot take part in a repair.
    const auto connected = [](const MapSession& live)
    {
        return live.character && !live.isLinkDead && live.zoneInComplete && !live.updatesLocked &&
               live.character->destinationZoneId == 0 && !live.pendingZoneIn;
    };
    auto* requesterSession = runtime_.sessions_.FindSessionByCharacterId(requesterCharacterId);
    if (!requesterSession || !connected(*requesterSession) || requesterSession == &repairerSession)
    {
        return "requester_unavailable";
    }
    if (!connected(repairerSession))
    {
        return "unavailable";
    }
    auto&      repairer  = *repairerSession.character;
    auto&      requester = *requesterSession->character;
    const auto dx        = repairer.position.x - requester.position.x;
    const auto dz        = repairer.position.z - requester.position.z;
    // Both players stand in the same area within 5 yalms, the requester alive
    // and idle, the repairer not engaged.
    if (requesterSession->zoneId != repairerSession.zoneId || requester.currentPrivateArea != repairer.currentPrivateArea ||
        requester.currentPrivateAreaType != repairer.currentPrivateAreaType || requester.currentContentInstanceId != repairer.currentContentInstanceId ||
        requester.parameters.hp == 0 || requesterSession->activeTradeTransaction || requesterSession->currentEventOwner != 0 ||
        !AirshipInventoryReady(*requesterSession) || requesterSession->bazaarPurchaseSaving || repairerSession.bazaarPurchaseSaving ||
        repairerSession.isAutoAttackEnabled || dx * dx + dz * dz > 25.0F)
    {
        return "unavailable";
    }
    // The posted request type limits the slots: 1 weapons, 2 other gear, 3 all.
    const auto repairType = requester.bazaar.repairType;
    if (repairType < 1 || repairType > 3)
    {
        return "no_request";
    }
    std::vector<EquippedRepairTarget> targets;
    for (const auto slot : kRepairSlots)
    {
        const auto equipSlot = static_cast<std::uint16_t>(slot - 1);
        const bool weapon    = equipSlot <= 1;
        if ((selector != kRepairAll && selector != slot) || (repairType == 1 && !weapon) || (repairType == 2 && weapon))
        {
            continue;
        }
        EquippedRepairTarget target;
        target.equipSlot    = equipSlot;
        const auto* normal  = FindCharacterItemPackage(requester, kCharacterItemPackageNormal);
        const auto& entries = requester.activeEquipment.entries;
        const auto  entry   = std::find_if(entries.begin(), entries.end(), [&](const CharacterEquipmentEntry& candidate)
                                           {
                                            return candidate.equipSlot == equipSlot && candidate.serverItemId != 0;
                                           });
        if (selector == kRepairAll && entry == entries.end())
        {
            continue;
        }
        if (entry != entries.end() && normal)
        {
            const auto worn = std::find_if(normal->items.begin(), normal->items.end(), [&](const CharacterInventoryItem& item)
                                           {
                                               return item.serverItemId == entry->serverItemId;
                                           });
            const auto data = worn == normal->items.end() ? std::nullopt : runtime_.luaRuntime_->FindItemData(worn->itemId);
            if (data)
            {
                target.catalog = PlayerRepairData(*data);
            }
        }
        targets.push_back(std::move(target));
    }
    if (targets.empty())
    {
        return selector == kRepairAll ? "nothing_to_repair" : "slot_not_requested";
    }
    auto plan = PlanEquippedRepair(requester, repairer, targets);
    if (!plan.Succeeded())
    {
        return plan.error;
    }
    if ((repairerSession.synthesisTransaction && !repairerSession.synthesisTransaction->transaction.PreservesClaims(plan.repairerAfter)) ||
        (requesterSession->synthesisTransaction && !requesterSession->synthesisTransaction->transaction.PreservesClaims(plan.requesterAfter)))
    {
        return "unavailable";
    }
    // The award saves with the repair, so a lost save reply resolves both
    // through the same resync and never awards twice.
    PendingPlayerExperience      pending;
    std::optional<CharacterCore> leveled;
    bool                         awardExperience = false;
    const bool                   awardBlocked    = repairerSession.tonicMedicineRaisePending || repairerSession.guildleveGatherSaving ||
                                                   repairerSession.pendingGuildleveGatherAction;
    if (!awardBlocked)
    {
        std::uint32_t expAmount = 0;
        for (const auto level : plan.repairLevels)
        {
            expAmount += repairExperienceAmount(level);
        }
        awardExperience = PreparePlayerExperience(repairer, expAmount, runtime_.levelGrowth_ ? &*runtime_.levelGrowth_ : nullptr, false, pending) ==
                              PlayerExperienceError::None &&
                          runtime_.PrepareLeveledCharacter(repairer, pending, leveled);
    }
    const BazaarParticipant repairerIdentity{ repairerSession.sessionId, repairerSession.registrationGeneration, repairerSession.worldRegistrationGeneration };
    const BazaarParticipant requesterIdentity{ requesterSession->sessionId, requesterSession->registrationGeneration, requesterSession->worldRegistrationGeneration };
    const auto              repairerId       = repairer.id;
    const auto              requesterId      = requester.id;
    const auto              repairerName     = repairer.name;
    const auto              requesterName    = requester.name;
    const auto              reserved         = std::max(plan.requesterAfter.nextGeneratedServerItemIdFloor, plan.repairerAfter.nextGeneratedServerItemIdFloor);
    repairer.nextGeneratedServerItemIdFloor  = std::max(repairer.nextGeneratedServerItemIdFloor, reserved);
    requester.nextGeneratedServerItemIdFloor = std::max(requester.nextGeneratedServerItemIdFloor, reserved);

    const MapRuntime::OperationScope operation(runtime_);
    const auto                       owned = [&](const BazaarParticipant& who, std::uint32_t characterId) -> MapSession*
    {
        auto* live = runtime_.sessions_.GetSession(who.sessionId);
        return live && live->character && live->character->id == characterId && live->registrationGeneration == who.mapGeneration &&
                       live->worldRegistrationGeneration == who.worldGeneration
                   ? live
                   : nullptr;
    };
    repairerSession.bazaarPurchaseSaving   = true;
    requesterSession->bazaarPurchaseSaving = true;
    InventorySaveResult outcome            = InventorySaveResult::NotSaved;
    {
        GenericVarScopeExit scope{ [&]
                                   {
                                       for (auto* live : { owned(repairerIdentity, repairerId), owned(requesterIdentity, requesterId) })
                                       {
                                           if (live)
                                           {
                                               live->bazaarPurchaseSaving = false;
                                           }
                                       }
                                   } };
        outcome = SaveEquippedRepair(plan, awardExperience ? &pending.progress : nullptr);
    }
    auto* liveRepairer  = owned(repairerIdentity, repairerId);
    auto* liveRequester = owned(requesterIdentity, requesterId);
    if (outcome == InventorySaveResult::Unknown)
    {
        // A lost save reply is not a rollback. The reload applies the saved
        // rows, so both players hear the result is pending, not refused.
        for (const auto& [live, after] : { std::pair{ liveRepairer, &plan.repairerAfter }, std::pair{ liveRequester, &plan.requesterAfter } })
        {
            if (!live)
            {
                continue;
            }
            RequireInventoryReload(*live, *after);
            if (auto message = protocol::map::BuildSendMessagePacket(live->ActorId(), protocol::map::kMessageTypeSystem, "[Repair] ", "The repair result is pending. Inventory will refresh once it is confirmed."))
            {
                runtime_.AppendPendingSessionSends(live->sessionId, { std::move(*message) });
            }
        }
        return "repair_unknown";
    }
    if (outcome != InventorySaveResult::Saved)
    {
        return "repair_not_saved";
    }
    // Both players read the repaired count in the system log.
    const auto count   = std::to_string(plan.repairedInstanceIds.size());
    const auto publish = [&](MapSession* live, const CharacterCore& after, const std::string& text, bool restat)
    {
        if (!live)
        {
            return;
        }
        std::vector<protocol::SubPacket> sends;
        if (!BuildBazaarInventoryPublication(live->ActorId(), after, *live->character, sends))
        {
            RequireInventoryReload(*live, after);
            return;
        }
        ApplyAirshipInventory(*live->character, after, 0);
        RefreshEquipmentItemReferences(*live->character);
        // A repaired equipped item contributes its stats again.
        if (restat && runtime_.RecalculatePlayerStats(*live))
        {
            static_cast<void>(runtime_.AppendPlayerStatProperties(sends, *live));
        }
        if (auto message = protocol::map::BuildSendMessagePacket(live->ActorId(), protocol::map::kMessageTypeSystem, "[Repair] ", text))
        {
            sends.push_back(std::move(*message));
        }
        runtime_.AppendPendingSessionSends(live->sessionId, std::move(sends));
    };
    publish(liveRequester, plan.requesterAfter, repairerName + " repaired " + count + " item(s).", true);
    publish(liveRepairer, plan.repairerAfter, "Repaired " + count + " item(s) for " + requesterName + ".", false);
    if (awardExperience && liveRepairer)
    {
        MapRuntimeResult    experienceResult;
        MapLuaRuntimeStatus status;
        status.sessionId   = liveRepairer->sessionId;
        status.characterId = repairerId;
        status.zoneId      = liveRepairer->character->EffectiveZoneId();
        if (runtime_.PublishPlayerExperience(experienceResult, status, *liveRepairer, pending, leveled))
        {
            runtime_.AppendPendingSessionSends(liveRepairer->sessionId, std::move(experienceResult.clientSends));
        }
        else
        {
            ShowWarningFmt("Requested repair EXP publication failed for character {}", repairerId);
        }
    }
    return {};
}

EventRuntimeResult MapRuntimeInventory::ItemPackageRepairItem(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t packageId,
    std::uint16_t slot)
{
    EventRuntimeResult result;
    MapSession*        session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (session == nullptr || !session->character.has_value())
    {
        result.error = EventRuntimeError::MissingCharacter;
        return result;
    }
    if (!AirshipInventoryReady(*session))
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    CharacterCore&        character = *session->character;
    CharacterItemPackage* packages  = FindCharacterItemPackage(character, packageId);
    if (packages == nullptr || slot >= packages->items.size())
    {
        result.error = EventRuntimeError::MissingItemPackage;
        return result;
    }
    const CharacterInventoryItem& stack = packages->items[slot];
    if (stack.serverItemId == 0 || !stack.modifiers.has_value())
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    const std::optional<MapLuaItemEntry> catalog =
        runtime_.luaRuntime_ != nullptr ? runtime_.luaRuntime_->FindItemData(stack.itemId) : std::nullopt;
    if (!catalog.has_value() || !catalog->isRepairable || catalog->durability <= 0)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    const std::uint32_t maxDurability = catalog->durability;
    if (stack.modifiers->durability >= maxDurability)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    // Repairs require the configured class level and materials.
    if (catalog->repairSkill > 0)
    {
        if (catalog->repairSkill > 255 || catalog->repairLevel < 0)
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
        // The repair class must be the active class, not merely a leveled one.
        if (character.parameters.mainSkill != ClassIdFromValue(static_cast<std::uint8_t>(catalog->repairSkill)))
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
        const std::uint16_t repairLevel =
            character.classLevels
                .GetLevelForClassId(ClassIdFromValue(static_cast<std::uint8_t>(catalog->repairSkill)))
                .value_or(0);
        if (repairLevel < static_cast<std::uint16_t>(catalog->repairLevel))
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
    }
    // Materials resolve server-side from the normal package; the client does
    // not select them.
    if (catalog->repairItem == 0 || catalog->repairItemQuantity == 0)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }

    // The catalog material is normal quality, independent of the target's quality.
    InventoryRepairRequest request;
    request.targetPackageId    = packageId;
    request.targetSlot         = slot;
    request.targetServerItemId = stack.serverItemId;
    request.targetItemId       = stack.itemId;
    request.expectedDurability = stack.modifiers->durability;
    request.targetDurability   = maxDurability;
    request.resourcePackageId  = kCharacterItemPackageNormal;
    request.resourceItemId     = catalog->repairItem;
    request.resourceQuality    = 1;
    request.resourceQuantity   = catalog->repairItemQuantity;

    CharacterCore            copy = character;
    InventoryOperationResult transaction =
        ApplyInventoryRepairTransaction(copy, actorId, request);
    if (!transaction.Succeeded())
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    // The award saves with the repair, so a lost save reply resolves both
    // through the same fenced resync and never awards twice.
    PendingPlayerExperience      pending;
    std::optional<CharacterCore> leveled;
    bool                         awardExperience = false;
    const bool                   awardBlocked    = session->tonicMedicineRaisePending || session->guildleveGatherSaving ||
                                                   session->pendingGuildleveGatherAction;
    if (!awardBlocked)
    {
        const std::uint32_t expAmount = repairExperienceAmount(catalog->repairLevel);
        awardExperience               = PreparePlayerExperience(character, expAmount, runtime_.levelGrowth_ ? &*runtime_.levelGrowth_ : nullptr, false, pending) ==
                                            PlayerExperienceError::None &&
                                        runtime_.PrepareLeveledCharacter(character, pending, leveled);
    }
    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]()
        {
            CharacterSaveResult written = WriteItemChangesInCurrentTransaction(copy.id, transaction.stateChanges);
            if (!written.Succeeded() || !awardExperience)
            {
                return written;
            }
            CharacterSaveResult experience = SaveExperienceProgressInCurrentTransaction(std::span{ &pending.progress, std::size_t{ 1 } });
            experience.rowsAffected += written.rowsAffected;
            return experience;
        });
    session = owner.Find(runtime_.sessions_);
    if (session == nullptr)
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    if (saved.outcome != InventorySaveResult::Saved)
    {
        // A lost save reply leaves repair and material ownership uncertain.
        // The existing fenced resync must resolve them before another write.
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*session, copy);
        }
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.save.error == CharacterRepositoryError::None
                                              ? CharacterRepositoryError::TransactionFailed
                                              : saved.save.error;
        return result;
    }
    ApplyAirshipInventory(*session->character, copy, 0);
    result.clientSends = std::move(transaction.clientSends);
    // A repaired equipped item contributes its stats again.
    if (runtime_.RecalculatePlayerStats(*session))
    {
        static_cast<void>(runtime_.AppendPlayerStatProperties(result.clientSends, *session));
    }
    if (awardExperience)
    {
        MapRuntimeResult    experienceResult;
        MapLuaRuntimeStatus status;
        status.sessionId   = sessionId;
        status.characterId = actorId;
        status.zoneId      = session->character->EffectiveZoneId();
        if (runtime_.PublishPlayerExperience(experienceResult, status, *session, pending, leveled))
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(experienceResult.clientSends.begin()),
                std::make_move_iterator(experienceResult.clientSends.end()));
        }
        else
        {
            ShowWarningFmt("Self-repair EXP publication failed for character {}", actorId);
        }
    }
    return result;
}

bool MapRuntimeInventory::MatchesNpcRepairEvent(std::uint32_t sessionId, const NpcRepairEventContext& context) const
{
    const auto* session = runtime_.sessions_.GetSession(sessionId);
    return session && session->character && context.generation != 0 && context.owner != 0 && context.coroutineId != 0 &&
           session->registrationGeneration == context.generation && session->currentEventOwner == context.owner &&
           session->currentEventType == context.type && session->currentEventName == context.name &&
           (!session->eventCoroutineWait || session->eventCoroutineWait->coroutineId == context.coroutineId);
}

EventRuntimeResult MapRuntimeInventory::ItemPackageRepairItemNpc(
    std::uint32_t sessionId, std::uint32_t actorId, std::span<const NpcRepairQuote> quotes, NpcRepairEventContext* context)
{
    EventRuntimeResult result;
    auto*              session = MapRuntime::ResolveEventTargetSession(runtime_.sessions_, sessionId, actorId, result);
    if (!session || !session->character || quotes.empty() || !context ||
        !MatchesNpcRepairEvent(sessionId, *context) || !AirshipInventoryReady(*session))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    std::vector<NpcRepairCatalog> selected;
    for (const NpcRepairQuote& quote : quotes)
    {
        const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->FindItemData(quote.itemId) : std::nullopt;
        if (!catalog || !MatchesNpcRepairQuote(*session->character, quote) ||
            (session->synthesisTransaction && session->synthesisTransaction->transaction.ClaimsItem(quote.serverItemId)))
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
        selected.push_back({ catalog->itemId, catalog->isRepairable, catalog->durability, catalog->equipmentLevel });
    }
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.IsTerminal())
    {
        CharacterCore copy    = *session->character;
        const auto    pending = ApplyNpcRepairTransaction(copy, actorId, quotes);
        if (!pending.Succeeded() || !session->synthesisTransaction->transaction.PreservesClaims(copy))
        {
            result.error = EventRuntimeError::InvalidArgument;
            return result;
        }
    }
    auto saved = SaveNpcRepairForGil(session->character->id, actorId, quotes, selected);
    // SQL callbacks may replace the registration. Every result is owned
    // by the captured event, including quarantine and failure cleanup.
    if (!MatchesNpcRepairEvent(sessionId, *context))
    {
        result.error = EventRuntimeError::InvalidArgument;
        return result;
    }
    session = runtime_.sessions_.GetSession(sessionId);
    if (saved.resultCode == InventorySaveResult::Saved && saved.character)
    {
        ApplyAirshipInventory(*session->character, *saved.character, 0);
        result.clientSends = std::move(saved.clientSends);
        for (const NpcRepairQuote& quote : quotes)
        {
            // CALIBRATION: the prior condition rounds down, matching the repair menu.
            const auto                restored = 100 - static_cast<std::int32_t>(std::uint64_t{ quote.expectedDurability } * 100U / quote.targetDurability);
            std::vector<std::uint8_t> params;
            protocol::game::support::AppendLuaInt32(params, static_cast<std::int32_t>(quote.itemId));
            protocol::game::support::AppendLuaInt32(params, quote.quality);
            protocol::game::support::AppendLuaInt32(params, restored);
            protocol::game::support::AppendLuaEnd(params);
            auto sent = runtime_.SendGameMessage(sessionId, actorId, kWorldMasterActorId, kNpcRepairRestoredTextId, protocol::map::kMessageTypeSystem, params);
            if (sent.error == EventRuntimeError::None)
            {
                result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sent.clientSends.begin()), std::make_move_iterator(sent.clientSends.end()));
            }
        }
        // A repaired equipped item contributes its stats again.
        if (runtime_.RecalculatePlayerStats(*session))
        {
            static_cast<void>(runtime_.AppendPlayerStatProperties(result.clientSends, *session));
        }
        return result;
    }
    if (saved.resultCode == InventorySaveResult::Unknown)
    {
        session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
        context->unknown                = true;
    }
    result.error                    = saved.repositoryError == CharacterRepositoryError::None ? EventRuntimeError::InvalidArgument : EventRuntimeError::CharacterRepositoryFailed;
    result.characterRepositoryError = saved.repositoryError;
    return result;
}

} // namespace bahamut::map
