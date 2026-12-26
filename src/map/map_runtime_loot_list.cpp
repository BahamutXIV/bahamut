#include "map_runtime.h"

#include "inventory/item_operations.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/support/lua_params.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <limits>
#include <memory>
#include <random>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

using protocol::game::support::AppendLuaActor;
using protocol::game::support::AppendLuaEnd;
using protocol::game::support::AppendLuaItem;
using runtime_detail::EncodeThreeNumberLuaParams;
using runtime_detail::LootDestinationPackage;

// An unclaimed loot-list item is auto-sorted this long after it arrives [DESIGN].
constexpr std::uint64_t kLootListHoldMillis = 2U * 60U * 1000U;

constexpr std::uint16_t kGivesItemTo     = 25024; // "{obj2} give(s) {item} to {obj3}."
constexpr std::uint16_t kUnableToObtain  = 25028; // "{obj3} was unable to obtain {item}."
constexpr std::uint16_t kYouUnableObtain = 25060; // "You are unable to obtain {item}."
constexpr std::uint16_t kYouObtain       = 25047; // "You obtain <qty> <item>."
constexpr std::uint16_t kBagFull         = 25108; // "Your bag is full."
constexpr std::uint16_t kItemDiscarded   = 25026;

// The client addresses the loot list as package 5; the backend keeps it in package 4.
constexpr std::uint8_t kLootClientPackage = 5U;

std::vector<std::uint8_t> itemParams(std::uint32_t itemId, std::uint32_t quantity, std::uint8_t quality)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaItem(bytes, itemId, quantity, quality);
    AppendLuaEnd(bytes);
    return bytes;
}

std::vector<std::uint8_t> actorItemParams(std::uint32_t actorId, std::uint32_t itemId, std::uint32_t quantity, std::uint8_t quality)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaActor(bytes, actorId);
    AppendLuaItem(bytes, itemId, quantity, quality);
    AppendLuaEnd(bytes);
    return bytes;
}

// Drops the owner's entries that are not awards: unfrozen ones, and frozen ones whose item
// is still listed. A frozen entry whose item left the package keeps its pending award.
template <typename List>
void eraseOwnerLootEntries(List& list, std::uint32_t characterId, const CharacterItemPackage* loot)
{
    std::erase_if(list, [&](const auto& entry)
                  {
                      return !entry->award && entry->ownerCharacterId == characterId &&
                             (entry->recipientId == 0U || (loot && std::any_of(loot->items.begin(), loot->items.end(), [&](const auto& held)
                                                                               {
                                                                                   return held.serverItemId == entry->serverItemId;
                                                                               })));
                  });
}

InventoryOperation lootSlotRemoval(std::size_t slot, const CharacterInventoryItem& item)
{
    InventoryOperation removal;
    removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
    removal.packageId    = kCharacterItemPackageLoot;
    removal.slot         = static_cast<std::uint16_t>(slot);
    removal.serverItemId = item.serverItemId;
    removal.itemId       = item.itemId;
    removal.quality      = item.quality;
    removal.quantity     = item.quantity;
    return removal;
}

} // namespace

void MapRuntime::SetLootListRecipientDraw(std::function<std::size_t(std::size_t)> draw)
{
    lootListRecipientDraw_ = std::move(draw);
}

std::size_t MapRuntime::PendingLootListCount() const noexcept
{
    return lootList_.size();
}

bool MapRuntime::InLootListArea(const MapSession& session, const LootListArea& area) const
{
    return session.character && session.zoneId == area.zoneId && session.character->currentPrivateArea == area.privateArea &&
           session.character->currentPrivateAreaType == area.privateAreaType &&
           session.character->currentContentInstanceId == area.contentInstanceId;
}

void MapRuntime::TrackLootListGrant(const NormalLootRecord& record, const MapSession& owner)
{
    const auto deadline = CurrentMillisecondsUtc() + kLootListHoldMillis;
    for (const auto& change : record.transaction->changes)
    {
        if (change.packageId != kCharacterItemPackageLoot ||
            (change.kind != ItemChangeKind::AddItem && change.kind != ItemChangeKind::UpdateItemQuantity))
        {
            continue;
        }
        // A copy stacked onto a listed item keeps that item's deadline [DESIGN].
        const bool listed = std::any_of(lootList_.begin(), lootList_.end(), [&](const auto& entry)
                                        {
                                            return !entry->award && entry->ownerCharacterId == owner.ActorId() &&
                                                   entry->serverItemId == change.item.serverItemId;
                                        });
        if (listed)
        {
            continue;
        }
        auto entry              = std::make_shared<LootListEntry>();
        entry->ownerCharacterId = owner.ActorId();
        entry->serverItemId     = change.item.serverItemId;
        entry->deadlineMillis   = deadline;
        entry->area             = record.lootListArea;
        entry->candidates       = record.lootListCandidates.empty() ? std::vector<std::uint32_t>{ owner.ActorId() } : record.lootListCandidates;
        entry->itemId           = change.item.itemId;
        entry->quantity         = change.item.quantity;
        entry->quality          = change.item.quality;
        lootList_.push_back(std::move(entry));
    }
}

// The party award grant checks bag space and unique copies against the recipient.
void MapRuntime::StartLootListAward(const std::shared_ptr<LootListEntry>& entry, const MapSession& recipient)
{
    ++partyLootSequence_;
    auto award             = std::make_shared<NormalLootRecord>();
    award->characterId     = entry->recipientId;
    award->sessionId       = recipient.sessionId;
    award->mapGeneration   = recipient.registrationGeneration;
    award->worldGeneration = recipient.worldRegistrationGeneration;
    award->loot            = std::make_shared<const data::mobs::LootDefinition>(
        data::mobs::LootDefinition{ { data::mobs::LootDrop{ entry->itemId, entry->quantity, 100.0 } } });
    award->selected = award->won    = true;
    award->partyAward               = true;
    award->lootListAward            = true;
    award->quality                  = entry->quality;
    award->transaction->characterId = entry->recipientId;
    // Actor zero is never a corpse; party loot shares the sequence.
    award->transaction->markerName = NormalLootReceiptName(0U, partyLootSequence_);
    normalLoot_.emplace(award->transaction->markerName, award);
    entry->award = award;
}

void MapRuntime::AnnounceLootListAward(const LootListEntry& entry)
{
    ShowInfoFmt("Loot list item {} of character {} went to character {}", entry.itemId, entry.ownerCharacterId, entry.recipientId);
    const auto params = actorItemParams(entry.recipientId, entry.itemId, entry.quantity, entry.quality);
    for (const auto id : entry.candidates)
    {
        // The recipient's own 25047 went out with the grant.
        const auto* member = sessions_.FindSessionByCharacterId(id);
        if (id == entry.recipientId || !member || !member->character || !InLootListArea(*member, entry.area))
        {
            continue;
        }
        auto message = SendGameMessageWithActor(member->sessionId, kWorldMasterActorId, entry.ownerCharacterId, kWorldMasterActorId, kGivesItemTo, protocol::map::kMessageTypeSystem, params);
        AppendPendingSessionSends(member->sessionId, std::move(message.clientSends));
    }
}

void MapRuntime::AnnounceLootListLoss(const LootListEntry& entry)
{
    ShowInfoFmt("Loot list item {} of character {} was lost: character {} could not receive it", entry.itemId, entry.ownerCharacterId, entry.recipientId);
    // The client drops a text whose actor it does not know, so a recipient
    // who left falls back to the owner's own text.
    const auto* recipient = sessions_.FindSessionByCharacterId(entry.recipientId);
    if (recipient && recipient->character && InLootListArea(*recipient, entry.area))
    {
        const auto params = actorItemParams(entry.recipientId, entry.itemId, entry.quantity, entry.quality);
        for (const auto id : entry.candidates)
        {
            const auto* member = sessions_.FindSessionByCharacterId(id);
            if (member && member->character && InLootListArea(*member, entry.area))
            {
                auto message = SendGameMessage(member->sessionId, kWorldMasterActorId, kWorldMasterActorId, kUnableToObtain, protocol::map::kMessageTypeSystem, params);
                AppendPendingSessionSends(member->sessionId, std::move(message.clientSends));
            }
        }
        return;
    }
    if (const auto* owner = sessions_.FindSessionByCharacterId(entry.ownerCharacterId); owner && owner->character)
    {
        auto message = SendGameMessage(owner->sessionId, kWorldMasterActorId, kWorldMasterActorId, kYouUnableObtain, protocol::map::kMessageTypeSystem, itemParams(entry.itemId, entry.quantity, entry.quality));
        AppendPendingSessionSends(owner->sessionId, std::move(message.clientSends));
    }
}

bool MapRuntime::ClearLootList(std::uint32_t characterId)
{
    auto* session = sessions_.FindSessionByCharacterId(characterId);
    if (!session || !session->character)
    {
        return true;
    }
    const auto* loot = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot);
    if (loot && !loot->items.empty())
    {
        if (outerGenericVars_ || !AirshipInventoryReady(*session) || !luaRuntime_)
        {
            return false;
        }
        // A frozen entry whose removal rolled back is settled with the rest of the list.
        eraseOwnerLootEntries(lootList_, characterId, loot);
        const std::vector<CharacterInventoryItem> listed = loot->items;

        // A removed instance keeps its row, so its id must not be issued again.
        for (const auto& item : listed)
        {
            auto& nextId = session->character->nextGeneratedServerItemIdFloor;
            nextId       = std::max(nextId, item.serverItemId + 1U);
        }

        enum class Outcome
        {
            Kept,
            Moved,
            Full,
            Unique,
        };
        std::vector<Outcome>            outcomes(listed.size(), Outcome::Kept);
        std::vector<InventoryOperation> additions;
        CharacterCore                   trial = *session->character;
        for (std::size_t slot = 0U; slot < listed.size(); ++slot)
        {
            const auto& item    = listed[slot];
            const auto  catalog = luaRuntime_->FindItemData(item.itemId);
            if (!catalog)
            {
                ShowWarningFmt("Loot list item {} of character {} has no catalog row and stays listed", item.itemId, characterId);
                continue;
            }
            const bool limitedCopy = catalog->isRare || (catalog->isExclusive && catalog->maxStack <= 1U);
            const bool held        = std::any_of(trial.itemPackages.begin(), trial.itemPackages.end(), [&](const auto& package)
                                                 {
                                              return package.packageId != kCharacterItemPackageLoot &&
                                                     std::any_of(package.items.begin(), package.items.end(), [&](const auto& other)
                                                                 {
                                                                     return other.itemId == item.itemId && other.quantity != 0U;
                                                                 });
                                                 });
            if (limitedCopy && held)
            {
                outcomes[slot] = Outcome::Unique;
                continue;
            }

            InventoryOperation addition;
            addition.kind        = InventoryOperationKind::AddItem;
            addition.packageId   = LootDestinationPackage(item.itemId);
            addition.itemId      = item.itemId;
            addition.quantity    = item.quantity;
            addition.quality     = item.quality;
            addition.maxStack    = catalog->maxStack;
            addition.isRare      = catalog->isRare;
            addition.isExclusive = catalog->isExclusive;
            addition.modifiers   = item.modifiers;
            // An unstackable bag item moves as the same instance.
            if (catalog->maxStack <= 1U && addition.packageId == kCharacterItemPackageNormal)
            {
                addition.exactItem = item;
            }
            const auto added = ApplyInventoryOperations(trial, characterId, std::span(&addition, 1U));
            if (added.Succeeded())
            {
                outcomes[slot] = Outcome::Moved;
                additions.push_back(std::move(addition));
            }
            else if (added.error == InventoryOperationError::Full)
            {
                outcomes[slot] = Outcome::Full;
            }
            else if (added.error == InventoryOperationError::AlreadyHasUnique)
            {
                outcomes[slot] = Outcome::Unique;
            }
            else
            {
                ShowWarningFmt("Loot list item {} of character {} cannot be added and stays listed", item.itemId, characterId);
            }
        }

        std::vector<InventoryOperation> operations;
        // Erasing compacts the package, so remove from the last slot down.
        for (std::size_t slot = listed.size(); slot-- > 0U;)
        {
            if (outcomes[slot] != Outcome::Kept)
            {
                operations.push_back(lootSlotRemoval(slot, listed[slot]));
            }
        }
        operations.insert(operations.end(), std::make_move_iterator(additions.begin()), std::make_move_iterator(additions.end()));

        if (!operations.empty())
        {
            const NormalInventoryOwner owner(*session);
            auto                       saved = ApplyInventoryOperationsWithPersistence(sessions_, *session, characterId, operations);
            session                          = owner.Find(sessions_);
            if (!saved.Succeeded() || !session)
            {
                ShowWarningFmt("Loot list of character {} not settled on zone-in; retrying", characterId);
                return false;
            }
            AppendPendingSessionSends(session->sessionId, std::move(saved.clientSends));
        }

        const auto say = [&](std::uint16_t textId, std::span<const std::uint8_t> params)
        {
            auto message = SendGameMessage(session->sessionId, kWorldMasterActorId, kWorldMasterActorId, textId, protocol::map::kMessageTypeSystem, params);
            AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
        };
        for (std::size_t slot = 0U; slot < listed.size(); ++slot)
        {
            const auto& item = listed[slot];
            if (outcomes[slot] == Outcome::Moved)
            {
                if (const auto params = EncodeThreeNumberLuaParams(item.quantity, item.itemId, item.quality))
                {
                    say(kYouObtain, *params);
                }
                continue;
            }
            if (outcomes[slot] == Outcome::Kept)
            {
                continue;
            }
            if (outcomes[slot] == Outcome::Full)
            {
                say(kBagFull, {});
            }
            say(kItemDiscarded, itemParams(item.itemId, item.quantity, item.quality));
            ShowInfoFmt("Loot list item {} of character {} was lost on zone-in", item.itemId, characterId);
        }
    }
    eraseOwnerLootEntries(lootList_, characterId, session->character ? FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot) : nullptr);
    return true;
}

void MapRuntime::TickLootList(std::uint64_t nowMillis)
{
    if (outerGenericVars_)
    {
        return;
    }
    const auto settle = [this](const std::shared_ptr<LootListEntry>& entry)
    {
        if (entry->award->transaction->sharedStatus->status != NormalLootStatus::Terminal)
        {
            return false;
        }
        if (entry->award->capacityRefused)
        {
            AnnounceLootListLoss(*entry);
        }
        else
        {
            AnnounceLootListAward(*entry);
        }
        return true;
    };
    const auto drop = [this](const std::shared_ptr<LootListEntry>& entry)
    {
        std::erase(lootList_, entry);
    };
    // The item already left the owner's loot package, so the award is owed.
    const auto release = [this, &settle, &drop](const std::shared_ptr<LootListEntry>& entry)
    {
        const auto* recipient = sessions_.FindSessionByCharacterId(entry->recipientId);
        const bool  isOwner   = entry->recipientId == entry->ownerCharacterId;
        if (!recipient || !recipient->character || partyLootSequence_ == std::numeric_limits<std::uint64_t>::max() ||
            (!isOwner && (!recipient->zoneInComplete || !InLootListArea(*recipient, entry->area))))
        {
            AnnounceLootListLoss(*entry);
            drop(entry);
            return;
        }
        StartLootListAward(entry, *recipient);
        static_cast<void>(RetryNormalLootRecord(entry->award));
        if (settle(entry))
        {
            drop(entry);
        }
    };

    // An entry whose removal lost its save reply waits here for inventory reload,
    // before the clears below can erase it.
    const auto frozen = lootList_;
    for (const auto& entry : frozen)
    {
        if (entry->award || entry->recipientId == 0U)
        {
            continue;
        }
        const auto* owner = sessions_.FindSessionByCharacterId(entry->ownerCharacterId);
        if (!owner || !owner->character)
        {
            // Nothing has proved the removal; the next login's rows decide.
            continue;
        }
        if (!AirshipInventoryReady(*owner))
        {
            continue;
        }
        const auto* loot = FindCharacterItemPackage(*owner->character, kCharacterItemPackageLoot);
        if (loot && std::any_of(loot->items.begin(), loot->items.end(), [&](const auto& held)
                                {
                                    return held.serverItemId == entry->serverItemId;
                                }))
        {
            // The removal rolled back; the item is drawn again.
            entry->recipientId = 0U;
            continue;
        }
        release(entry);
    }

    const std::vector<std::uint32_t> clears(lootListClearPending_.begin(), lootListClearPending_.end());
    for (const auto id : clears)
    {
        if (ClearLootList(id))
        {
            lootListClearPending_.erase(id);
        }
    }

    const auto pending = lootList_;
    for (const auto& entry : pending)
    {
        if (entry->award)
        {
            // RetryNormalLoot keeps an unsaved grant moving.
            if (settle(entry))
            {
                drop(entry);
            }
            continue;
        }
        if (entry->recipientId != 0U)
        {
            continue;
        }
        auto*                         owner = sessions_.FindSessionByCharacterId(entry->ownerCharacterId);
        const auto*                   loot  = owner && owner->character ? FindCharacterItemPackage(*owner->character, kCharacterItemPackageLoot) : nullptr;
        const CharacterInventoryItem* item  = nullptr;
        std::size_t                   slot  = 0U;
        for (; loot && slot < loot->items.size(); ++slot)
        {
            if (loot->items[slot].serverItemId == entry->serverItemId)
            {
                item = &loot->items[slot];
                break;
            }
        }
        // Taken, cleared, or the owner left: the zone-in clear owns what remains.
        if (!item)
        {
            drop(entry);
            continue;
        }
        if (nowMillis < entry->deadlineMillis || !owner->zoneInComplete || !InLootListArea(*owner, entry->area) ||
            lootListClearPending_.contains(entry->ownerCharacterId) || !AirshipInventoryReady(*owner))
        {
            continue;
        }
        entry->itemId   = item->itemId;
        entry->quantity = item->quantity;
        entry->quality  = item->quality;

        // One draw among the members present at release; a refusal loses the item [DESIGN].
        const auto count   = entry->candidates.size();
        const auto index   = lootListRecipientDraw_ ? lootListRecipientDraw_(count) : std::uniform_int_distribution<std::size_t>(0U, count - 1U)(normalLootRandom_);
        entry->recipientId = entry->candidates[std::min(index, count - 1U)];

        const auto                 removal = lootSlotRemoval(slot, *item);
        const NormalInventoryOwner guard(*owner);
        auto                       removed = ApplyInventoryOperationsWithPersistence(sessions_, *owner, entry->ownerCharacterId, std::span(&removal, 1U));
        owner                              = guard.Find(sessions_);
        if (!removed.Succeeded())
        {
            if (owner && AirshipInventoryReady(*owner))
            {
                entry->recipientId = 0U;
            }
            // Otherwise a lost save reply holds the owner, or the owner is gone; the frozen entry settles from the rows.
            continue;
        }
        if (owner)
        {
            AppendPendingSessionSends(owner->sessionId, std::move(removed.clientSends));
        }
        release(entry);
    }
}

bool MapRuntime::ApplyLootListTransfer(MapRuntimeResult& result, MapSession& session, const MapLuaRuntimeParamDecodeResult& input)
{
    const auto sessionId = session.sessionId;
    const auto senderId  = session.ActorId();
    const auto finish    = [&](std::string_view refusal)
    {
        if (!refusal.empty())
        {
            auto sent = SendMessage(sessionId, senderId, protocol::map::kMessageTypeSystem, "", refusal);
            AppendPendingSessionSends(sessionId, std::move(sent.clientSends));
        }
        const auto ended = EndCurrentEvent(sessionId);
        result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
        return ended.Succeeded();
    };
    const auto isLootPackage = [](const MapLuaRuntimeActionArgument& argument)
    {
        return argument.type == MapLuaRuntimeActionArgumentType::Number &&
               (argument.numberValue == static_cast<double>(kCharacterItemPackageLoot) || argument.numberValue == static_cast<double>(kLootClientPackage));
    };
    constexpr std::string_view kRefused = "Unable to give loot to that party member.";
    constexpr std::string_view kFull    = "Unable to give loot. That player's loot list is full.";
    constexpr std::string_view kUnique  = "Unable to give loot. That player already possesses the unique item.";

    // Tuple: (item, targetPackage, sourcePackage, nil, targetActor, nil, nil, nil, nil, type-9 echo).
    // xivl-client-scripts:docs/loot-item-ui-contract.md
    if (input.arguments.size() != 10U || !isLootPackage(input.arguments[1]) || !isLootPackage(input.arguments[2]) ||
        input.arguments[0].actorId != senderId || input.arguments[4].type != MapLuaRuntimeActionArgumentType::ActorId || !session.character)
    {
        return finish({});
    }
    const auto recipientId = input.arguments[4].actorId;
    auto*      recipient   = sessions_.FindSessionByCharacterId(recipientId);
    const auto holds       = [](const MapSession& member, std::uint32_t id)
    {
        return member.currentParty && std::find(member.currentParty->memberActorIds.begin(), member.currentParty->memberActorIds.end(), id) != member.currentParty->memberActorIds.end();
    };
    const LootListArea area{ session.zoneId, session.character->currentPrivateArea, session.character->currentPrivateAreaType, session.character->currentContentInstanceId };
    if (outerGenericVars_ || recipientId == senderId || !recipient || !recipient->character || !recipient->zoneInComplete ||
        !holds(session, senderId) || !holds(session, recipientId) || !holds(*recipient, senderId) || !holds(*recipient, recipientId) ||
        session.currentParty->groupId != recipient->currentParty->groupId || !InLootListArea(session, area) || !InLootListArea(*recipient, area) ||
        !AirshipInventoryReady(session) || !AirshipInventoryReady(*recipient))
    {
        return finish(kRefused);
    }

    const auto* loot = FindCharacterItemPackage(*session.character, kCharacterItemPackageLoot);
    const auto  slot = input.arguments[0].itemRefSlot;
    const auto& echo = input.arguments[9];
    // The finalizer echoes the item's identity; require it so a delayed or repeated
    // reply cannot address whichever item has since moved into that slot.
    // xivl-client-structs:manifests/player_command_wire_contract.json (finalizer)
    if (!loot || slot >= loot->items.size() || echo.type != MapLuaRuntimeActionArgumentType::Type9 ||
        echo.type9Item1 != loot->items[slot].serverItemId || echo.type9Item2 != 0U)
    {
        return finish(kRefused);
    }
    const CharacterInventoryItem         item   = loot->items[slot];
    const auto                           listed = std::find_if(lootList_.begin(), lootList_.end(), [&](const auto& entry)
                                                               {
                                         return !entry->award && entry->serverItemId == item.serverItemId && entry->ownerCharacterId == senderId;
                                                               });
    const std::shared_ptr<LootListEntry> entry  = listed == lootList_.end() ? nullptr : *listed;
    // A frozen entry is already drawn for release; moving its item could award it twice.
    if (entry && entry->recipientId != 0U)
    {
        return finish(kRefused);
    }

    const auto catalog = luaRuntime_ ? luaRuntime_->FindItemData(item.itemId) : std::nullopt;
    // The one-copy rule for Rare and single-stack Exclusive items.
    if (catalog && (catalog->isRare || (catalog->isExclusive && catalog->maxStack <= 1U)) && LootExclusiveBlocked(recipientId, item.itemId))
    {
        return finish(kUnique);
    }

    const auto removal = lootSlotRemoval(slot, item);
    // The exact instance moves, so its identity and rolled state survive the gift.
    InventoryOperation addition;
    addition.kind      = InventoryOperationKind::AddItem;
    addition.packageId = kCharacterItemPackageLoot;
    addition.itemId    = item.itemId;
    addition.quantity  = item.quantity;
    addition.quality   = item.quality;
    addition.modifiers = item.modifiers;
    addition.exactItem = item;
    if (catalog)
    {
        addition.maxStack    = catalog->maxStack;
        addition.isRare      = catalog->isRare;
        addition.isExclusive = catalog->isExclusive;
    }

    CharacterCore ownCopy        = *session.character;
    CharacterCore recipientCopy  = *recipient->character;
    auto          ownTransaction = ApplyInventoryOperations(ownCopy, senderId, std::span(&removal, 1U));
    if (!ownTransaction.Succeeded())
    {
        return finish(kRefused);
    }
    auto recipientTransaction = ApplyInventoryOperations(recipientCopy, recipientId, std::span(&addition, 1U));
    if (!recipientTransaction.Succeeded())
    {
        if (recipientTransaction.error == InventoryOperationError::Full)
        {
            return finish(kFull);
        }
        return finish(recipientTransaction.error == InventoryOperationError::AlreadyHasUnique ? kUnique : kRefused);
    }
    if (LootListExceedsCapacity(recipientCopy, recipientId, nullptr))
    {
        return finish(kFull);
    }

    const NormalInventoryOwner       senderOwner(session);
    const NormalInventoryOwner       recipientOwner(*recipient);
    const CharacterTransactionResult saved = RunTwoCharacterTransaction(
        senderId,
        recipientId,
        [&]()
        {
            return WriteItemTransferInCurrentTransaction(
                { senderId, ownTransaction.stateChanges }, { recipientId, recipientTransaction.stateChanges });
        });
    MapSession* liveSender    = senderOwner.Find(sessions_);
    MapSession* liveRecipient = recipientOwner.Find(sessions_);
    if (!saved.save.Succeeded())
    {
        // A lost save reply is not a rollback; inventory reload reloads both characters.
        if (saved.outcome != InventorySaveResult::NotSaved)
        {
            if (liveSender)
            {
                RequireInventoryReload(*liveSender, ownCopy);
            }
            if (liveRecipient)
            {
                RequireInventoryReload(*liveRecipient, recipientCopy);
            }
        }
        ShowWarningFmt("Loot list item {} of character {} not given to character {}", item.itemId, senderId, recipientId);
        return finish(kRefused);
    }

    if (liveSender)
    {
        ApplyAirshipInventory(*liveSender->character, ownCopy, 0);
    }
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(ownTransaction.clientSends.begin()), std::make_move_iterator(ownTransaction.clientSends.end()));
    if (liveRecipient)
    {
        ApplyAirshipInventory(*liveRecipient->character, recipientCopy, 0);
        AppendPendingSessionSends(liveRecipient->sessionId, std::move(recipientTransaction.clientSends));
    }

    // The gift keeps the item's hold deadline, and the hold then sorts it to its new owner.
    if (entry)
    {
        entry->ownerCharacterId = recipientId;
        entry->candidates       = { recipientId };
    }
    ShowInfoFmt("Loot list item {} of character {} given to character {}", item.itemId, senderId, recipientId);

    if (liveSender)
    {
        const auto params = actorItemParams(recipientId, item.itemId, item.quantity, item.quality);
        for (const auto id : liveSender->currentParty->memberActorIds)
        {
            const auto* member = sessions_.FindSessionByCharacterId(id);
            if (!member || !member->character || !InLootListArea(*member, area))
            {
                continue;
            }
            auto message = SendGameMessageWithActor(member->sessionId, kWorldMasterActorId, senderId, kWorldMasterActorId, kGivesItemTo, protocol::map::kMessageTypeSystem, params);
            AppendPendingSessionSends(member->sessionId, std::move(message.clientSends));
        }
    }
    return finish({});
}

} // namespace bahamut::map
