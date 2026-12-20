#include "item_package.h"
#include "retainer_storage.h"

#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"

#include <algorithm>
#include <limits>
#include <span>
#include <utility>

namespace bahamut::map
{
namespace
{

inline constexpr std::uint16_t kNormalPackageCapacity           = 200;
inline constexpr std::uint16_t kCurrencyCrystalsPackageCapacity = 320;
inline constexpr std::uint16_t kKeyItemsPackageCapacity         = 500;
inline constexpr std::uint16_t kLootPackageCapacity             = 10;
inline constexpr std::uint16_t kMeldRequestPackageCapacity      = 4;
inline constexpr std::uint16_t kBazaarPackageCapacity           = 10;
inline constexpr std::uint16_t kEquipmentPackageCapacity        = 35;

inline constexpr std::uint16_t kRetainerNormalPackageCapacity           = 150;
inline constexpr std::uint16_t kRetainerCurrencyCrystalsPackageCapacity = 320;
inline constexpr std::uint16_t kRetainerBazaarPackageCapacity           = 10;

// Retail records carry the modifier block from this catalog id up and none below it,
// and the block's four quality bytes repeat the record quality.
// xivl-captures:studies/item-record-quality/derived/accounting.json
inline constexpr std::uint32_t kFirstModifierBlockItemId = 3'000'000;

[[nodiscard]] std::uint8_t MateriaType(std::uint16_t materia)
{
    return static_cast<std::uint8_t>(materia & 0xFF);
}

[[nodiscard]] std::uint8_t MateriaGrade(std::uint16_t materia)
{
    return static_cast<std::uint8_t>((materia >> 8) & 0xFF);
}

[[nodiscard]] protocol::game::support::InventoryItemModifierPacketData buildModifierPacketData(
    const CharacterItemModifiers& modifiers)
{
    protocol::game::support::InventoryItemModifierPacketData packetData;
    packetData.durability  = modifiers.durability;
    packetData.mainQuality = modifiers.mainQuality;
    packetData.subQuality  = modifiers.subQuality;
    packetData.param1      = modifiers.param1;
    packetData.param2      = modifiers.param2;
    packetData.param3      = modifiers.param3;
    packetData.spiritbind  = modifiers.spiritbind;

    for (std::size_t index = 0; index < modifiers.materia.size(); ++index)
    {
        packetData.materiaType[index]  = MateriaType(modifiers.materia[index]);
        packetData.materiaGrade[index] = MateriaGrade(modifiers.materia[index]);
    }

    return packetData;
}

[[nodiscard]] bool addPacketEntry(
    ItemPackagePlan&                   plan,
    ItemPackageEntryKind               kind,
    std::uint16_t                      packageId,
    std::uint16_t                      firstSlot,
    std::uint16_t                      itemCount,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        plan.entries.clear();
        plan.error = ItemPackageError::PacketBuildFailed;
        return false;
    }

    plan.entries.push_back({ kind, packageId, firstSlot, itemCount, std::move(packet) });
    return true;
}

[[nodiscard]] bool addListPacketEntry(
    ItemPackagePlan&                                        plan,
    std::uint32_t                                           actorId,
    std::uint16_t                                           packageId,
    std::span<const protocol::map::InventoryItemPacketData> items,
    std::uint16_t                                           firstSlot)
{
    std::uint16_t                      itemCount = 0;
    std::optional<protocol::SubPacket> packet;
    if (items.size() >= 64)
    {
        itemCount = 64;
        packet    = protocol::map::BuildInventoryListX64Packet(actorId, items.first(64));
    }
    else if (items.size() >= 32)
    {
        itemCount = 32;
        packet    = protocol::map::BuildInventoryListX32Packet(actorId, items.first(32));
    }
    else if (items.size() >= 16)
    {
        itemCount = 16;
        packet    = protocol::map::BuildInventoryListX16Packet(actorId, items.first(16));
    }
    else if (items.size() > 1)
    {
        const std::size_t chunkSize = items.size() > 8 ? 8 : items.size();
        itemCount                   = static_cast<std::uint16_t>(chunkSize);
        packet                      = protocol::map::BuildInventoryListX08Packet(actorId, items.first(chunkSize));
    }
    else if (items.size() == 1)
    {
        itemCount = 1;
        packet    = protocol::map::BuildInventoryListX01Packet(actorId, items.front());
    }
    else
    {
        return true;
    }

    return addPacketEntry(
        plan,
        ItemPackageEntryKind::InventoryListPacket,
        packageId,
        firstSlot,
        itemCount,
        std::move(packet));
}

[[nodiscard]] ItemPackagePlan buildItemRecordPackagePlan(
    std::uint32_t                                           actorId,
    std::uint16_t                                           packageId,
    std::uint16_t                                           capacity,
    std::span<const protocol::map::InventoryItemPacketData> items)
{
    ItemPackagePlan plan;
    if (!addPacketEntry(
            plan,
            ItemPackageEntryKind::InventorySetBeginPacket,
            packageId,
            0,
            0,
            protocol::map::BuildInventorySetBeginPacket(actorId, capacity, packageId)))
    {
        return plan;
    }

    std::span<const protocol::map::InventoryItemPacketData> remaining = items;
    std::uint16_t                                           firstSlot = 0;
    while (!remaining.empty())
    {
        const std::size_t oldSize = remaining.size();
        if (!addListPacketEntry(plan, actorId, packageId, remaining, firstSlot))
        {
            return plan;
        }

        const std::uint16_t itemCount = plan.entries.back().itemCount;
        if (itemCount == 0 || itemCount > oldSize)
        {
            plan.entries.clear();
            plan.error = ItemPackageError::PacketBuildFailed;
            return plan;
        }

        firstSlot = static_cast<std::uint16_t>(firstSlot + itemCount);
        remaining = remaining.subspan(itemCount);
    }

    // A failed build clears the entries and records the error on the plan.
    static_cast<void>(addPacketEntry(
        plan,
        ItemPackageEntryKind::InventorySetEndPacket,
        packageId,
        0,
        0,
        protocol::map::BuildInventorySetEndPacket(actorId)));
    return plan;
}

} // namespace

bool ItemPackageEntry::HasPacket() const
{
    return packet.has_value();
}

bool ItemPackagePlan::Succeeded() const
{
    return error == ItemPackageError::None;
}

std::optional<std::uint16_t> GetCharacterItemPackageCapacity(std::uint16_t packageId)
{
    switch (packageId)
    {
        case kCharacterItemPackageNormal:
            return kNormalPackageCapacity;
        case kCharacterItemPackageCurrencyCrystals:
            return kCurrencyCrystalsPackageCapacity;
        case kCharacterItemPackageKeyItems:
            return kKeyItemsPackageCapacity;
        case kCharacterItemPackageLoot:
            return kLootPackageCapacity;
        case kCharacterItemPackageMeldRequest:
            return kMeldRequestPackageCapacity;
        case kCharacterItemPackageBazaar:
            return kBazaarPackageCapacity;
        case kCharacterItemPackageEquipment:
            return kEquipmentPackageCapacity;
    }

    return std::nullopt;
}

std::optional<std::uint16_t> GetRetainerItemPackageCapacity(std::uint16_t packageId)
{
    switch (packageId)
    {
        case kCharacterItemPackageNormal:
            return kRetainerNormalPackageCapacity;
        case kCharacterItemPackageCurrencyCrystals:
            return kRetainerCurrencyCrystalsPackageCapacity;
        case kCharacterItemPackageBazaar:
            return kRetainerBazaarPackageCapacity;
    }

    return std::nullopt;
}

CharacterItemPackageRules GetCharacterItemPackageRules(std::uint16_t packageId)
{
    CharacterItemPackageRules rules;
    rules.capacity = GetCharacterItemPackageCapacity(packageId).value_or(0);
    switch (packageId)
    {
        case kCharacterItemPackageCurrencyCrystals:
            rules.accumulatesByKey = true;
            break;
        case kCharacterItemPackageKeyItems:
            rules.idempotentByItemId = true;
            break;
    }
    return rules;
}

bool HasJobStone(
    const CharacterItemPackage& itemPackage,
    JobStone                    stone)
{
    if (itemPackage.packageId != kCharacterItemPackageKeyItems)
    {
        return false;
    }

    return std::ranges::any_of(
        itemPackage.items,
        [stone](const CharacterInventoryItem& item)
        {
            return item.itemId == static_cast<std::uint32_t>(stone) && item.quantity > 0;
        });
}

protocol::map::InventoryItemPacketData BuildInventoryItemPacketData(
    const CharacterInventoryItem& item,
    std::uint16_t                 slot)
{
    protocol::map::InventoryItemPacketData packetData;
    packetData.serverItemId = item.serverItemId;
    packetData.quantity     = item.quantity;
    packetData.itemId       = item.itemId;
    packetData.slot         = slot;
    packetData.quality      = item.quality;

    if (item.exclusive)
    {
        packetData.tags[1] = protocol::map::kInventoryItemTagExclusive;
    }

    if (item.dealing.has_value())
    {
        packetData.dealingValue     = item.dealing->dealingValue;
        packetData.dealingMode      = item.dealing->dealingMode;
        packetData.dealingAttached1 = item.dealing->dealingAttached1;
        packetData.dealingAttached2 = item.dealing->dealingAttached2;
        packetData.dealingAttached3 = item.dealing->dealingAttached3;
        packetData.tags[0]          = item.dealing->dealingTag;
        packetData.tagValues[0]     = item.dealing->bazaarMode;
    }

    if (item.modifiers.has_value())
    {
        packetData.modifiers = buildModifierPacketData(*item.modifiers);
    }

    if (item.itemId >= kFirstModifierBlockItemId)
    {
        if (!packetData.modifiers.has_value())
        {
            packetData.modifiers.emplace();
        }
        packetData.modifiers->mainQuality = item.quality;
        packetData.modifiers->subQuality.fill(item.quality);
    }

    return packetData;
}

static protocol::map::InventoryItemPacketData BuildInventoryItemPacketData(
    const CharacterItemPackage&                 package,
    std::uint16_t                               slot,
    std::span<const CharacterItemTradeQuantity> tradeQuantities)
{
    const auto& item  = package.items.at(slot);
    auto        row   = BuildInventoryItemPacketData(item, slot);
    const auto  offer = std::find_if(tradeQuantities.begin(), tradeQuantities.end(), [slot, &item](const auto& quantity)
                                     {
                                        return quantity.slot == slot && quantity.serverItemId == item.serverItemId;
                                     });
    if (offer != tradeQuantities.end() && !item.dealing && offer->count <= item.quantity)
    {
        row.dealingAttached3 = offer->count;
    }
    return row;
}

protocol::map::InventoryItemPacketData BuildInventoryItemPacketData(
    const CharacterItemPackage& package,
    std::uint16_t               slot)
{
    return BuildInventoryItemPacketData(package, slot, package.tradeQuantities);
}

ItemPackagePlan BuildFullItemPackagePlan(
    std::uint32_t               actorId,
    const CharacterItemPackage& itemPackage)
{
    return BuildFullItemPackagePlan(actorId, itemPackage, itemPackage.tradeQuantities);
}

ItemPackagePlan BuildFullItemPackagePlan(
    std::uint32_t                               actorId,
    const CharacterItemPackage&                 itemPackage,
    std::span<const CharacterItemTradeQuantity> tradeQuantities)
{
    std::optional<std::uint16_t> capacity = GetCharacterItemPackageCapacity(itemPackage.packageId);
    if (!capacity.has_value())
    {
        return { ItemPackageError::UnknownPackage, {} };
    }

    if (itemPackage.items.size() > *capacity || itemPackage.items.size() > std::numeric_limits<std::uint16_t>::max())
    {
        return { ItemPackageError::TooManyItems, {} };
    }

    std::vector<protocol::map::InventoryItemPacketData> items;
    items.reserve(itemPackage.items.size());
    for (std::size_t index = 0; index < itemPackage.items.size(); ++index)
    {
        items.push_back(BuildInventoryItemPacketData(itemPackage, static_cast<std::uint16_t>(index), tradeQuantities));
    }

    return buildItemRecordPackagePlan(actorId, itemPackage.packageId, *capacity, items);
}

ItemPackagePlan BuildFullRetainerItemPackagePlan(
    std::uint32_t               retainerActorId,
    const CharacterItemPackage& itemPackage)
{
    std::optional<std::uint16_t> capacity = GetRetainerItemPackageCapacity(itemPackage.packageId);
    if (!capacity.has_value())
    {
        return { ItemPackageError::UnknownPackage, {} };
    }

    if (itemPackage.items.size() > *capacity)
    {
        return { ItemPackageError::TooManyItems, {} };
    }

    std::vector<protocol::map::InventoryItemPacketData> items;
    items.reserve(itemPackage.items.size());
    for (std::size_t index = 0; index < itemPackage.items.size(); ++index)
    {
        items.push_back(BuildInventoryItemPacketData(
            itemPackage.items[index],
            static_cast<std::uint16_t>(index)));
    }

    return buildItemRecordPackagePlan(retainerActorId, itemPackage.packageId, *capacity, items);
}

std::optional<std::vector<protocol::SubPacket>> BuildOtherPlayerEquipmentPackets(
    std::uint32_t               actorId,
    const CharacterEquipment&   equipment,
    const CharacterItemPackage& normalItems)
{
    std::vector<protocol::map::InventoryItemPacketData> items;
    items.reserve(equipment.entries.size());
    for (const CharacterEquipmentEntry& entry : equipment.entries)
    {
        if (entry.equipSlot >= kItemPackageEquipmentOtherPlayerCapacity)
        {
            return std::nullopt;
        }

        // The saved identity is serverItemId; itemId and normalItemIndex are cached
        // projections that can lag the live package, so the record comes from the package.
        const auto itemIt = entry.serverItemId == 0
                                ? normalItems.items.end()
                                : std::find_if(
                                      normalItems.items.begin(),
                                      normalItems.items.end(),
                                      [&entry](const CharacterInventoryItem& item)
                                      {
                                          return item.serverItemId == entry.serverItemId;
                                      });
        if (itemIt == normalItems.items.end())
        {
            continue;
        }
        items.push_back(BuildInventoryItemPacketData(*itemIt, entry.equipSlot));
    }
    std::stable_sort(
        items.begin(),
        items.end(),
        [](const protocol::map::InventoryItemPacketData& left,
           const protocol::map::InventoryItemPacketData& right)
        {
            return left.slot < right.slot;
        });

    const ItemPackagePlan plan = buildItemRecordPackagePlan(
        actorId,
        kItemPackageEquipmentOtherPlayer,
        kItemPackageEquipmentOtherPlayerCapacity,
        items);
    std::optional<protocol::SubPacket> begin =
        protocol::map::BuildInventoryBeginChangePacket(actorId, true);
    std::optional<protocol::SubPacket> end = protocol::map::BuildInventoryEndChangePacket(actorId);
    if (!plan.Succeeded() || !begin.has_value() || !end.has_value())
    {
        return std::nullopt;
    }

    std::vector<protocol::SubPacket> packets;
    packets.reserve(plan.entries.size() + 2);
    packets.push_back(std::move(*begin));
    for (const ItemPackageEntry& entry : plan.entries)
    {
        packets.push_back(*entry.packet);
    }
    packets.push_back(std::move(*end));
    return packets;
}

} // namespace bahamut::map
