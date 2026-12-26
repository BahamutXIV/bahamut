#include "map_runtime.h"

#include "actor/static_actors.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "battle/spiritbond.h"
#include "data/enums/command.h"
#include "data/enums/materia_conversion.h"
#include "inventory/retainer_storage.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::MateriaConversionHostFlag;
using runtime_detail::SameMateriaConversionEvent;

namespace runtime_detail
{

std::uint8_t MateriaConversionHostFlag(const MapLuaItemEntry& item)
{
    switch (item.itemId / 10000U)
    {
        case 402:
            return 7;
        case 403:
            return 8;
        case 404:
            return 9;
        case 408:
            return 10;
        case 407:
            return 11;
        case 410:
            return 12;
        case 503:
            return item.equipPoint == 37 ? 14 : 13;
        case 502:
            return item.equipPoint == 37 ? 16 : 15;
        case 601:
        case 602:
        case 603:
        case 604:
        case 605:
        case 606:
        case 607:
        case 608:
            return static_cast<std::uint8_t>(item.itemId / 10000U - 601U + (item.equipPoint == 40 ? 28U : 17U));
        case 701:
        case 702:
        case 703:
            return static_cast<std::uint8_t>(item.itemId / 10000U - 701U + (item.equipPoint == 40 ? 36U : 25U));
        case 801:
            return 1;
        case 803:
            return 2;
        case 807:
            return 3;
        case 805:
            return 4;
        case 808:
            return 5;
        case 809:
            return 6;
        default:
            return 0;
    }
}

bool SameMateriaConversionEvent(const MapSession& session, std::uint64_t mapGeneration, std::uint64_t worldGeneration, std::uint64_t eventGeneration)
{
    return session.character && session.registrationGeneration == mapGeneration &&
           session.worldRegistrationGeneration == worldGeneration &&
           session.currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemMaterialize)) && session.materiaConversionEventGeneration == eventGeneration &&
           eventGeneration != 0;
}

} // namespace runtime_detail

void MapRuntimeInventory::SetMateriaConversionDraw(std::function<std::uint32_t(std::uint32_t)> draw)
{
    materiaConversionDraw_ = std::move(draw);
}

MapLuaMateriaConversionHandler MapRuntimeInventory::MakeMateriaConversionHandlerForSession(MapSession& source, std::uint32_t owner)
{
    const auto sessionId       = source.sessionId;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto mapGeneration   = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto eventGeneration = source.materiaConversionEventGeneration;
    return [this, sessionId, characterId, mapGeneration, worldGeneration, eventGeneration, owner](const MapLuaMateriaConversionRequest& request)
    {
        MapLuaMateriaConversionResult result;
        auto*                         session = runtime_.sessions_.GetSession(sessionId);
        if (owner != (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemMaterialize)) || !session || !SameMateriaConversionEvent(*session, mapGeneration, worldGeneration, eventGeneration) ||
            session->character->id != characterId || request.actorId != session->ActorId() ||
            request.packageId != kCharacterItemPackageNormal || runtime_.outerGenericVars_)
        {
            result.error = "unavailable";
            return result;
        }
        // The opaque ItemRef byte is preserved; it is not a replay nonce.
        const auto input = DecodeLuaParams(session->currentEventLuaParams);
        if (!input.Succeeded() || input.arguments.size() != 1 ||
            input.arguments[0].type != MapLuaRuntimeActionArgumentType::ItemRef ||
            input.arguments[0].actorId != request.actorId || input.arguments[0].itemRefSlot != request.slot ||
            input.arguments[0].itemRefPackageId != request.packageId)
        {
            result.error = "invalid_input";
            return result;
        }
        auto prior = materiaConversions_.find(characterId);
        if (prior != materiaConversions_.end())
        {
            const auto& record = prior->second;
            if (record->sessionId == sessionId && record->mapGeneration == mapGeneration &&
                record->worldGeneration == worldGeneration && record->eventGeneration == eventGeneration)
            {
                if (record->slot != request.slot || record->planning)
                {
                    result.error = "unavailable";
                    return result;
                }
                if (record->transaction.status != MateriaConversionStatus::Terminal)
                {
                    static_cast<void>(RetryMateriaConversionRecord(record));
                }
                result          = record->result;
                result.replayed = record->presentationIssued;
                if (result.applied)
                {
                    record->presentationIssued = true;
                }
                return result;
            }
            if (record->transaction.status != MateriaConversionStatus::Terminal)
            {
                result.error = "unknown";
                return result;
            }
            materiaConversions_.erase(prior);
        }
        if (!AirshipInventoryReady(*session))
        {
            result.error = "unavailable";
            return result;
        }
        const auto package = std::find_if(session->character->itemPackages.begin(), session->character->itemPackages.end(), [](const auto& value)
                                          {
                                              return value.packageId == kCharacterItemPackageNormal;
                                          });
        if (package == session->character->itemPackages.end() || request.slot >= package->items.size())
        {
            result.error = "invalid_input";
            return result;
        }
        const auto              observed  = package->items[request.slot];
        AirshipRepositoryResult recovered = runtime_.Movement().EnsureAirshipRecovered(sessionId);
        runtime_.AppendPendingSessionSends(sessionId, std::move(recovered.clientSends));
        if (!recovered.Succeeded())
        {
            result.error = "unavailable";
            return result;
        }
        session = runtime_.sessions_.GetSession(sessionId);
        if (!session || !SameMateriaConversionEvent(*session, mapGeneration, worldGeneration, eventGeneration) ||
            session->character->id != characterId || !AirshipInventoryReady(*session) || !runtime_.luaRuntime_)
        {
            result.error = "unavailable";
            return result;
        }
        const auto current = std::find_if(session->character->itemPackages.begin(), session->character->itemPackages.end(), [](const auto& value)
                                          {
                                              return value.packageId == kCharacterItemPackageNormal;
                                          });
        if (current == session->character->itemPackages.end() || request.slot >= current->items.size() ||
            current->items[request.slot].serverItemId != observed.serverItemId || observed.serverItemId == 0)
        {
            result.error = "ineligible";
            return result;
        }
        const auto admitted    = current->items[request.slot];
        const auto definition  = runtime_.luaRuntime_->FindItemData(admitted.itemId);
        bool       assimilator = false;
        for (const auto& pack : session->character->itemPackages)
        {
            if (pack.packageId == kCharacterItemPackageKeyItems)
            {
                for (const auto& item : pack.items)
                {
                    assimilator = assimilator || (item.itemId == kMateriaAssimilatorItemId && item.quantity != 0);
                }
            }
        }
        const bool equipped = std::any_of(session->character->activeEquipment.entries.begin(), session->character->activeEquipment.entries.end(), [&](const auto& item)
                                          {
                                              return item.serverItemId == admitted.serverItemId;
                                          });
        if (!definition || !definition->isEquipment || definition->materializeTable <= 0 ||
            definition->equipmentLevel <= 0 || definition->equipmentLevel > std::numeric_limits<std::uint16_t>::max() ||
            admitted.quantity != 1 || !admitted.modifiers || admitted.modifiers->spiritbind != kSpiritbondMax ||
            (admitted.dealing && (admitted.dealing->dealingValue != 0 || admitted.dealing->dealingMode != 0 || admitted.dealing->bazaarMode != 0)) ||
            !assimilator || equipped || session->playerState == PlayerLifeState::KO ||
            session->character->parameters.hp == 0U || session->character->chocobo.mountState != 0U)
        {
            result.error = "ineligible";
            return result;
        }
        auto record                                = std::make_shared<MateriaConversionRecord>();
        record->sessionId                          = sessionId;
        record->characterId                        = characterId;
        record->mapGeneration                      = mapGeneration;
        record->worldGeneration                    = worldGeneration;
        record->eventGeneration                    = eventGeneration;
        record->slot                               = request.slot;
        record->planning                           = true;
        record->transaction.characterId            = characterId;
        record->transaction.sourceServerItemId     = admitted.serverItemId;
        record->transaction.before                 = *session->character;
        materiaConversions_[characterId]           = record;
        session->materiaConversionInventoryUnknown = true;
        session->materiaConversionSaving           = true;
        GenericVarScopeExit saveScope{ [this, sessionId, mapGeneration, worldGeneration]
                                       {
                                           if (auto* live = runtime_.sessions_.GetSession(sessionId); live && live->registrationGeneration == mapGeneration &&
                                                                                                      live->worldRegistrationGeneration == worldGeneration)
                                           {
                                               live->materiaConversionSaving = false;
                                           }
                                       } };
        const auto draw = [&](std::uint32_t count) -> std::optional<std::uint32_t>
        {
            const auto value = materiaConversionDraw_ ? materiaConversionDraw_(count) : std::uniform_int_distribution<std::uint32_t>(0U, count - 1U)(materiaConversionRandom_);
            return value < count ? std::optional(value) : std::nullopt;
        };
        const auto bonus    = static_cast<std::uint8_t>(std::clamp(GetActorModifier(*session, session->ActorId(), 84U), 0, 100));
        const auto tierRoll = draw(100U);
        const auto subgrade = draw(4U);
        // The traditional ladder is the default.
        const auto                                      tier = tierRoll ? MateriaConversionTier(static_cast<std::uint16_t>(definition->equipmentLevel), false, static_cast<std::uint8_t>(*tierRoll + 1U), bonus) : 0U;
        std::vector<const MateriaConversionCatalogRow*> pool;
        const auto                                      valid = [&](const MateriaConversionCatalogRow& row)
        {
            if (tier < 1U || tier > 4U || !runtime_.luaRuntime_)
            {
                return false;
            }
            const auto data = runtime_.luaRuntime_->FindItemData(row.tierItemIds[tier - 1U]);
            return data && data->category == "Normal/MateriaItem" && data->kind == 1007 &&
                   data->materiaRowId == row.itemMateriaRowId && data->maxStack != 0U;
        };
        const auto flag = MateriaConversionHostFlag(*definition);
        for (const auto& row : kMateriaConversionCatalog)
        {
            if (flag != 0U && (row.hostFlags & (1ULL << (flag - 1U))) != 0U && valid(row))
            {
                pool.push_back(&row);
            }
        }
        const MateriaConversionCatalogRow* selected = nullptr;
        if (!pool.empty())
        {
            const auto index = draw(static_cast<std::uint32_t>(pool.size()));
            if (index)
            {
                selected = pool[*index];
            }
        }
        else
        {
            const auto fallback = std::find_if(kMateriaConversionCatalog.begin(), kMateriaConversionCatalog.end(), [&](const auto& row)
                                               {
                                                   return row.rowId == definition->materializeTable && valid(row);
                                               });
            if (fallback != kMateriaConversionCatalog.end())
            {
                selected = &*fallback;
            }
        }
        record->planning  = false;
        const auto refuse = [&](std::string error)
        {
            record->transaction.status = MateriaConversionStatus::Terminal;
            record->result.error       = std::move(error);
            RefreshMateriaConversionHold(characterId);
            return record->result;
        };
        session = runtime_.sessions_.GetSession(sessionId);
        if (!session || !SameMateriaConversionEvent(*session, mapGeneration, worldGeneration, eventGeneration) ||
            session->character->id != characterId || !selected || !subgrade)
        {
            return refuse("unavailable");
        }
        record->transaction.resultItemId  = selected->tierItemIds[tier - 1U];
        record->transaction.resultQuality = static_cast<std::uint8_t>(*subgrade + 1U);
        const auto output                 = runtime_.luaRuntime_->FindItemData(record->transaction.resultItemId);
        if (!output)
        {
            return refuse("unavailable");
        }
        CharacterCore                     copy = record->transaction.before;
        std::array<InventoryOperation, 2> operations;
        operations[0].kind         = InventoryOperationKind::RemoveItemAtSlot;
        operations[0].packageId    = kCharacterItemPackageNormal;
        operations[0].slot         = request.slot;
        operations[0].serverItemId = admitted.serverItemId;
        operations[0].itemId       = admitted.itemId;
        operations[0].quality      = admitted.quality;
        operations[0].quantity     = 1U;
        operations[1].kind         = InventoryOperationKind::AddItem;
        operations[1].packageId    = kCharacterItemPackageNormal;
        operations[1].itemId       = record->transaction.resultItemId;
        operations[1].quantity     = 1U;
        operations[1].quality      = record->transaction.resultQuality;
        operations[1].maxStack     = output->maxStack;
        operations[1].isRare       = output->isRare;
        operations[1].isExclusive  = output->isExclusive;
        const auto plan            = ApplyCraftInventoryOperations(copy, characterId, operations);
        if (!plan.Succeeded() || !plan.Changed())
        {
            return refuse("capacity");
        }
        if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(copy))
        {
            return refuse("unavailable");
        }
        record->transaction.changes             = plan.stateChanges;
        record->transaction.reservedItemIdFloor = copy.nextGeneratedServerItemIdFloor;
        for (const auto& change : record->transaction.changes)
        {
            if (change.kind == ItemChangeKind::AddItem)
            {
                record->transaction.allocatedItemIds.push_back(change.item.serverItemId);
            }
        }
        session->character->nextGeneratedServerItemIdFloor = std::max(session->character->nextGeneratedServerItemIdFloor,
                                                                      record->transaction.reservedItemIdFloor);
        static_cast<void>(RetryMateriaConversionRecord(record));
        result = record->result;
        if (result.applied)
        {
            record->presentationIssued = true;
        }
        return result;
    };
}

MapLuaMateriaMeldHandler MapRuntimeInventory::MakeMateriaMeldHandlerForSession(MapSession& source, std::uint32_t owner)
{
    const auto sessionId       = source.sessionId;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto mapGeneration   = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    return [this, sessionId, characterId, mapGeneration, worldGeneration, owner](const MapLuaMateriaMeldRequest& request)
    {
        const auto refused = [](std::string error)
        {
            MapLuaMateriaMeldResult result;
            result.error = std::move(error);
            return result;
        };
        const MapRuntime::OperationScope operation(runtime_);
        constexpr std::uint32_t          kMeldOwner = kStaticActorIdBase | 22014U;
        auto*                            session    = runtime_.sessions_.GetSession(sessionId);
        if (owner != kMeldOwner || !session || !session->character || session->registrationGeneration != mapGeneration ||
            session->worldRegistrationGeneration != worldGeneration || session->currentEventOwner != owner ||
            session->character->id != characterId || request.actorId != session->ActorId() || runtime_.outerGenericVars_ ||
            !runtime_.luaRuntime_ || !AirshipInventoryReady(*session) || session->synthesisTransaction ||
            session->activeTradeTransaction || session->playerState == PlayerLifeState::KO || session->character->parameters.hp == 0U)
        {
            return refused("unavailable");
        }
        const CharacterCore& character = *session->character;
        const auto           package   = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& value)
                                                      {
                                              return value.packageId == kCharacterItemPackageNormal;
                                                      });
        if (package == character.itemPackages.end() || request.equipmentPackageId != kCharacterItemPackageNormal ||
            request.materiaPackageId != kCharacterItemPackageNormal || request.equipmentSlot >= package->items.size() ||
            request.materiaSlot >= package->items.size() || request.equipmentSlot == request.materiaSlot)
        {
            return refused("invalid_input");
        }
        const auto equipment = package->items[request.equipmentSlot];
        const auto materia   = package->items[request.materiaSlot];
        const auto listed    = [](const CharacterInventoryItem& item)
        {
            return item.dealing && (item.dealing->dealingValue != 0 || item.dealing->dealingMode != 0 || item.dealing->bazaarMode != 0);
        };
        const bool equipped            = std::any_of(character.activeEquipment.entries.begin(), character.activeEquipment.entries.end(), [&](const auto& item)
                                                     {
                                              return item.serverItemId == equipment.serverItemId;
                                                     });
        const auto equipmentDefinition = runtime_.luaRuntime_->FindItemData(equipment.itemId);
        const auto materiaDefinition   = runtime_.luaRuntime_->FindItemData(materia.itemId);
        if (equipment.serverItemId == 0 || materia.serverItemId == 0 || equipment.quantity != 1 || materia.quantity == 0 ||
            materia.quality < 1U || materia.quality > 4U || !equipmentDefinition || !equipmentDefinition->isEquipment ||
            !materiaDefinition || materiaDefinition->category != "Normal/MateriaItem" || equipped || listed(equipment) || listed(materia))
        {
            return refused("ineligible");
        }
        const MateriaConversionCatalogRow* family = nullptr;
        std::size_t                        tier   = 0;
        for (const auto& row : kMateriaConversionCatalog)
        {
            const auto found = std::find(row.tierItemIds.begin(), row.tierItemIds.end(), materia.itemId);
            if (found != row.tierItemIds.end())
            {
                family = &row;
                tier   = static_cast<std::size_t>(found - row.tierItemIds.begin());
                break;
            }
        }
        const auto flag = MateriaConversionHostFlag(*equipmentDefinition);
        if (!equipmentDefinition->materiaBindPermission)
        {
            return refused("no_bind");
        }
        if (!family || flag == 0U || (family->hostFlags & (1ULL << (flag - 1U))) == 0U ||
            materiaDefinition->equipmentLevel > equipmentDefinition->equipmentLevel)
        {
            return refused("unfit");
        }
        // Only the guaranteed first slot melds.
        if (equipment.modifiers && std::any_of(equipment.modifiers->materia.begin(), equipment.modifiers->materia.end(), [](std::uint16_t value)
                                               {
                                                   return value != 0U;
                                               }))
        {
            return refused("occupied");
        }
        // The host item's crafting class and level.
        const auto classId = character.parameters.mainSkill;
        if (equipmentDefinition->repairSkill != static_cast<std::int32_t>(ClassIdValue(classId)))
        {
            return refused("class");
        }
        if (equipmentDefinition->equipmentLevel > character.classLevels.GetLevelForClassId(classId).value_or(character.parameters.mainSkillLevel))
        {
            return refused("level");
        }
        const auto catalyst = std::find_if(package->items.begin(), package->items.end(), [&](const auto& item)
                                           {
                                               return item.itemId == materiaDefinition->repairItem && item.quantity != 0 && !listed(item);
                                           });
        if (materiaDefinition->repairItem == 0U || catalyst == package->items.end())
        {
            return refused("catalyst");
        }

        MapLuaMateriaMeldResult result;
        result.ok              = true;
        result.equipmentItemId = equipment.itemId;
        result.materiaItemId   = materia.itemId;
        result.polishMax       = equipment.modifiers && equipment.modifiers->spiritbind == kSpiritbondMax;
        if (!request.commit)
        {
            materiaMeldOffers_[characterId] = { equipment.serverItemId, materia.serverItemId };
            return result;
        }
        const auto offer = materiaMeldOffers_.extract(characterId);
        if (offer.empty() || offer.mapped().equipmentServerItemId != equipment.serverItemId ||
            offer.mapped().materiaServerItemId != materia.serverItemId)
        {
            return refused("ineligible");
        }

        const auto debit = [](const CharacterInventoryItem& item, std::size_t slot)
        {
            InventoryOperation removal;
            removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
            removal.packageId    = kCharacterItemPackageNormal;
            removal.slot         = static_cast<std::uint16_t>(slot);
            removal.serverItemId = item.serverItemId;
            removal.itemId       = item.itemId;
            removal.quality      = item.quality;
            removal.quantity     = 1U;
            return removal;
        };
        const std::array<InventoryOperation, 2> operations{
            debit(materia, request.materiaSlot),
            debit(*catalyst, static_cast<std::size_t>(catalyst - package->items.begin())),
        };
        CharacterCore copy = character;
        const auto    plan = ApplyCraftInventoryOperations(copy, characterId, operations, true);
        if (!plan.Succeeded())
        {
            return refused("ineligible");
        }
        CharacterItemModifiers melded = equipment.modifiers.value_or(CharacterItemModifiers{});
        if (!equipment.modifiers)
        {
            melded.durability = equipmentDefinition->durability;
        }
        // Low byte is the materia sheet row, high byte the grade: four per item tier.
        melded.materia[0] = static_cast<std::uint16_t>(family->rowId | ((tier * 4U + materia.quality - 1U) << 8U));
        for (auto& pack : copy.itemPackages)
        {
            for (auto& item : pack.items)
            {
                if (item.serverItemId == equipment.serverItemId)
                {
                    item.modifiers = melded;
                }
            }
        }
        const auto saved = SaveMateriaMeldInventory(characterId, equipment.serverItemId, melded, plan.stateChanges);
        if (saved.outcome != InventorySaveResult::Saved)
        {
            // A lost save reply is not a rollback; reload applies the saved rows.
            if (saved.outcome == InventorySaveResult::Unknown)
            {
                RequireInventoryReloadForCraftEvent(*session, copy);
            }
            return refused("persistenceFailed");
        }
        std::vector<protocol::SubPacket> sends;
        if (!BuildInventoryResync(session->ActorId(), copy, *session->character, sends))
        {
            RequireInventoryReloadForCraftEvent(*session, copy);
            return refused("persistenceFailed");
        }
        ApplyAirshipInventory(*session->character, copy, 0);
        runtime_.AppendPendingSessionSends(sessionId, std::move(sends));
        return result;
    };
}

void MapRuntimeInventory::RefreshMateriaConversionHold(std::uint32_t characterId)
{
    const auto found = materiaConversions_.find(characterId);
    const bool held  = found != materiaConversions_.end() && found->second->transaction.status != MateriaConversionStatus::Terminal;
    if (auto* session = runtime_.sessions_.FindSessionByCharacterId(characterId); session && session->character)
    {
        session->materiaConversionInventoryUnknown = held;
    }
}

bool MapRuntimeInventory::RetryMateriaConversionRecord(const std::shared_ptr<MateriaConversionRecord>& record)
{
    const MapRuntime::OperationScope operation(runtime_);
    if (!record || record->planning || runtime_.outerGenericVars_)
    {
        return false;
    }
    auto&      transaction = record->transaction;
    const auto status      = transaction.status;
    if (status == MateriaConversionStatus::Terminal)
    {
        return true;
    }
    if (status == MateriaConversionStatus::Saving || status == MateriaConversionStatus::Conflict)
    {
        return false;
    }
    if (auto* live = runtime_.sessions_.GetSession(record->sessionId); live && live->registrationGeneration == record->mapGeneration &&
                                                                       live->worldRegistrationGeneration == record->worldGeneration)
    {
        live->materiaConversionSaving = true;
    }
    GenericVarScopeExit saveScope{ [this, record]
                                   {
                                       if (auto* live = runtime_.sessions_.GetSession(record->sessionId); live && live->registrationGeneration == record->mapGeneration &&
                                                                                                          live->worldRegistrationGeneration == record->worldGeneration)
                                       {
                                           live->materiaConversionSaving = false;
                                       }
                                   } };
    MateriaConversionRepositoryResult saved;
    if (status == MateriaConversionStatus::Unknown || status == MateriaConversionStatus::Saved)
    {
        saved = ReadMateriaConversionOutcomeFenced(transaction);
    }
    else
    {
        saved = SaveMateriaConversionInventory(transaction);
    }
    record->result.error = "unknown";
    if (!saved.Succeeded())
    {
        return false;
    }
    auto* session = runtime_.sessions_.GetSession(record->sessionId);
    if (session && session->character && session->character->id == record->characterId &&
        session->registrationGeneration == record->mapGeneration && session->worldRegistrationGeneration == record->worldGeneration)
    {
        std::vector<protocol::SubPacket> sends;
        if (!BuildInventoryResync(session->ActorId(), *saved.character, *session->character, sends))
        {
            return false;
        }
        ApplyAirshipInventory(*session->character, *saved.character, transaction.reservedItemIdFloor);
        runtime_.AppendPendingSessionSends(session->sessionId, std::move(sends));
    }
    record->result     = { true, false, transaction.resultItemId, transaction.resultQuality, {} };
    transaction.status = MateriaConversionStatus::Terminal;
    RefreshMateriaConversionHold(record->characterId);
    return true;
}

void MapRuntimeInventory::RetryMateriaConversions()
{
    std::vector<std::shared_ptr<MateriaConversionRecord>> pending;
    for (const auto& [characterId, record] : materiaConversions_)
    {
        static_cast<void>(characterId);
        if (record->transaction.status != MateriaConversionStatus::Terminal)
        {
            pending.push_back(record);
        }
    }
    for (const auto& record : pending)
    {
        static_cast<void>(RetryMateriaConversionRecord(record));
    }
}

bool MapRuntimeInventory::SettleMateriaConversionForAdmission(std::uint32_t characterId)
{
    const MapRuntime::OperationScope operation(runtime_);
    const auto                       found = materiaConversions_.find(characterId);
    return found == materiaConversions_.end() || RetryMateriaConversionRecord(found->second);
}

} // namespace bahamut::map
