#include "map_runtime.h"

#include "log/log.h"

#include "actor/static_actors.h"
#include "crafting/recipe_support.h"
#include "inventory/item_package.h"
#include "map_runtime_internal.h"
#include "protocol/game/c2s/0x0003_chat.h"

#include <algorithm>
#include <limits>
#include <random>

namespace bahamut::map
{

namespace
{

// A grant that still owes the loot list its rows.
template <typename Record>
[[nodiscard]] bool awaitsLootList(const Record& record)
{
    return (record.toLootList || record.announcement == Record::Announcement::PartyList) &&
           record.transaction->sharedStatus->status != NormalLootStatus::Terminal;
}

} // namespace

bool MapRuntime::LootListExceedsCapacity(
    const CharacterCore& character, std::uint32_t characterId, const NormalLootRecord* settling, std::size_t incoming) const
{
    const auto* listed = FindCharacterItemPackage(character, kCharacterItemPackageLoot);
    std::size_t rows   = incoming + (listed ? listed->items.size() : 0U);
    for (const auto& [name, record] : normalLoot_)
    {
        static_cast<void>(name);
        if (record.get() != settling && record->characterId == characterId && awaitsLootList(*record))
        {
            rows += record->loot->drops.size();
        }
    }
    return rows > GetCharacterItemPackageCapacity(kCharacterItemPackageLoot).value();
}

bool MapRuntime::LootExclusiveBlocked(std::uint32_t characterId, std::uint32_t itemId) const
{
    const auto* session = sessions_.FindSessionByCharacterId(characterId);
    if (!session || !session->character)
    {
        return true;
    }
    for (const auto& pack : session->character->itemPackages)
    {
        if (std::any_of(pack.items.begin(), pack.items.end(), [itemId](const auto& item)
                        {
                            return item.itemId == itemId && item.quantity != 0U;
                        }))
        {
            return true;
        }
    }
    return std::any_of(normalLoot_.begin(), normalLoot_.end(), [&](const auto& entry)
                       {
                           const auto& record = *entry.second;
                           return record.characterId == characterId && awaitsLootList(record) &&
                                  std::any_of(record.loot->drops.begin(), record.loot->drops.end(), [itemId](const auto& drop)
                                              {
                                                  return drop.itemId == itemId;
                                              });
                       });
}

// Each drop goes straight to one random admitted member's loot list. A shard or
// crystal from a kill goes to every admitted member who fought, at full quantity.
void MapRuntime::CreatePartyLoot(const NormalLootRecord& source)
{
    if (!luaRuntime_)
    {
        return;
    }
    for (const auto& drop : source.loot->drops)
    {
        const auto catalog = luaRuntime_->FindItemData(drop.itemId);
        if (!catalog)
        {
            continue;
        }
        // A coffer has no fighters, so its shards are listed like its other items.
        const bool crystal = !source.toLootList && crafting::IsCrystalIngredient(drop.itemId);
        // Exclusive means untradable in 1.x; stackable items allow more than one copy.
        const bool                 oneCopy = catalog->isRare || (catalog->isExclusive && catalog->maxStack <= 1U);
        std::vector<std::uint32_t> admitted;
        for (const auto id : source.partyCandidates)
        {
            if (crystal && !source.crystalCandidates.contains(id))
            {
                continue;
            }
            const auto* session = sessions_.FindSessionByCharacterId(id);
            if (!session || !session->character || session->isClientless || !session->currentParty ||
                session->currentParty->groupId != source.partyGroupId ||
                (oneCopy && LootExclusiveBlocked(id, drop.itemId)) ||
                (!crystal && LootListExceedsCapacity(*session->character, id, nullptr, 1U)))
            {
                continue;
            }
            admitted.push_back(id);
        }
        if (admitted.empty())
        {
            ShowInfoFmt("Party loot {} skipped: no eligible member of group {:#x}", drop.itemId, source.partyGroupId);
            continue;
        }
        if (!crystal)
        {
            const auto count = admitted.size();
            const auto index = lootListRecipientDraw_ ? lootListRecipientDraw_(count) : std::uniform_int_distribution<std::size_t>(0U, count - 1U)(normalLootRandom_);
            admitted         = { admitted[std::min(index, count - 1U)] };
        }
        for (const auto id : admitted)
        {
            if (partyLootSequence_ == std::numeric_limits<std::uint64_t>::max())
            {
                return;
            }
            const auto* session             = sessions_.FindSessionByCharacterId(id);
            auto        award               = std::make_shared<NormalLootRecord>();
            award->characterId              = id;
            award->loot                     = std::make_shared<const data::mobs::LootDefinition>(data::mobs::LootDefinition{ { drop } });
            award->selected                 = true;
            award->won                      = true;
            award->partyAward               = true;
            award->announcement             = crystal ? NormalLootRecord::Announcement::PartyCrystal : NormalLootRecord::Announcement::PartyList;
            award->creditedActorId          = source.characterId;
            award->partyGroupId             = source.partyGroupId;
            award->transaction->characterId = id;
            if (session && session->character)
            {
                award->sessionId       = session->sessionId;
                award->mapGeneration   = session->registrationGeneration;
                award->worldGeneration = session->worldRegistrationGeneration;
                award->lootListArea    = { session->zoneId, session->character->currentPrivateArea, session->character->currentPrivateAreaType, session->character->currentContentInstanceId };
            }
            // A coffer's item keeps the hold, with its winner as the only candidate.
            if (source.toLootList)
            {
                award->toLootList         = true;
                award->lootListCandidates = { id };
            }
            // Actor zero cannot be a normal corpse receipt identity.
            award->transaction->markerName = NormalLootReceiptName(0U, ++partyLootSequence_);
            normalLoot_.emplace(award->transaction->markerName, award);
            static_cast<void>(RetryNormalLootRecord(award));
        }
    }
}

// 0x015A rows 25033 (loot list) and 25034 (shard or crystal), captured in
// xivl-captures party_battle_leve.pcapng s2c frames 1748 and 1583.
void MapRuntime::AnnouncePartyGrant(const NormalLootRecord& record)
{
    if (record.announcement == NormalLootRecord::Announcement::None)
    {
        return;
    }
    const bool  list  = record.announcement == NormalLootRecord::Announcement::PartyList;
    const auto& drop  = record.loot->drops.front();
    const auto  actor = list ? record.characterId : record.creditedActorId;

    constexpr std::uint16_t kLootListContains = 25033;
    constexpr std::uint16_t kCrystalObtained  = 25034;
    const auto              params            = runtime_detail::EncodeThreeNumberAndActorLuaParams(drop.quantity, drop.itemId, record.quality, actor);
    if (!params)
    {
        return;
    }
    for (const auto sessionId : sessions_.SessionIds())
    {
        const auto* session = sessions_.GetSession(sessionId);
        if (!session || !session->character)
        {
            continue;
        }
        // The list line also reaches the party around the winner, who may have left.
        const bool audience = session->ActorId() == record.characterId ||
                              (list && !session->isClientless && session->currentParty &&
                               session->currentParty->groupId == record.partyGroupId && InLootListArea(*session, record.lootListArea));
        if (!audience)
        {
            continue;
        }
        auto message = SendGameMessageWithActor(sessionId, kWorldMasterActorId, actor, kWorldMasterActorId, list ? kLootListContains : kCrystalObtained, protocol::map::kMessageTypeSystem, *params);
        AppendPendingSessionSends(sessionId, std::move(message.clientSends));
    }
}

} // namespace bahamut::map
