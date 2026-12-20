#include "equipment.h"

#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x0147_inventory_set_end.h"
#include "protocol/game/s2c/inventory_remove.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <span>
#include <utility>

namespace bahamut::map
{
namespace
{

[[nodiscard]] bool addPacketEntry(
    EquipmentUpdatePlan&               plan,
    EquipmentUpdateEntryKind           kind,
    std::uint16_t                      firstSlot,
    std::uint16_t                      itemCount,
    std::optional<protocol::SubPacket> packet)
{
    if (!packet.has_value())
    {
        plan.entries.clear();
        plan.error = EquipmentUpdateError::PacketBuildFailed;
        return false;
    }

    plan.entries.push_back({ kind, firstSlot, itemCount, std::move(packet) });
    return true;
}

[[nodiscard]] bool addListPacketEntry(
    EquipmentUpdatePlan&                                 plan,
    std::uint32_t                                        actorId,
    std::span<const protocol::map::LinkedItemPacketData> items,
    std::uint16_t                                        firstSlot)
{
    std::uint16_t                      itemCount = 0;
    std::optional<protocol::SubPacket> packet;
    if (items.size() >= 64)
    {
        itemCount = 64;
        packet    = protocol::map::BuildLinkedItemListX64Packet(actorId, items.first(64));
    }
    else if (items.size() >= 32)
    {
        itemCount = 32;
        packet    = protocol::map::BuildLinkedItemListX32Packet(actorId, items.first(32));
    }
    else if (items.size() >= 16)
    {
        itemCount = 16;
        packet    = protocol::map::BuildLinkedItemListX16Packet(actorId, items.first(16));
    }
    else if (items.size() > 1)
    {
        const std::size_t chunkSize = items.size() > 8 ? 8 : items.size();
        itemCount                   = static_cast<std::uint16_t>(chunkSize);
        packet                      = protocol::map::BuildLinkedItemListX08Packet(actorId, items.first(chunkSize));
    }
    else if (items.size() == 1)
    {
        itemCount = 1;
        packet    = protocol::map::BuildLinkedItemListX01Packet(actorId, items.front());
    }
    else
    {
        return true;
    }

    return addPacketEntry(
        plan,
        EquipmentUpdateEntryKind::LinkedItemListPacket,
        firstSlot,
        itemCount,
        std::move(packet));
}

} // namespace

bool EquipmentUpdateEntry::HasPacket() const
{
    return packet.has_value();
}

bool EquipmentUpdatePlan::Succeeded() const
{
    return error == EquipmentUpdateError::None;
}

std::optional<protocol::map::LinkedItemPacketData> BuildEquipmentLinkPacketData(
    const CharacterEquipmentEntry& entry)
{
    if (entry.serverItemId == 0 || !entry.normalItemIndex.has_value())
    {
        return std::nullopt;
    }

    if (*entry.normalItemIndex > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return protocol::map::LinkedItemPacketData{
        entry.equipSlot,
        static_cast<std::uint16_t>(*entry.normalItemIndex),
        kCharacterItemPackageNormal
    };
}

std::optional<protocol::map::LinkedItemPacketData> BuildEquipmentLinkPacketData(
    const CharacterEquipmentEntry& entry,
    const CharacterItemPackage&    normalItems)
{
    if (entry.serverItemId == 0 || normalItems.packageId != kCharacterItemPackageNormal)
    {
        return std::nullopt;
    }

    const auto found = std::find_if(
        normalItems.items.begin(),
        normalItems.items.end(),
        [&entry](const CharacterInventoryItem& item)
        {
            return item.serverItemId == entry.serverItemId;
        });
    if (found == normalItems.items.end())
    {
        return std::nullopt;
    }

    const std::size_t sourceSlot = static_cast<std::size_t>(
        std::distance(normalItems.items.begin(), found));
    if (sourceSlot > std::numeric_limits<std::uint16_t>::max())
    {
        return std::nullopt;
    }

    return protocol::map::LinkedItemPacketData{
        entry.equipSlot,
        static_cast<std::uint16_t>(sourceSlot),
        kCharacterItemPackageNormal
    };
}

namespace
{

[[nodiscard]] EquipmentUpdatePlan buildFullEquipmentUpdatePlanImpl(
    std::uint32_t               actorId,
    const CharacterEquipment&   equipment,
    const CharacterItemPackage* normalItems)
{
    if (equipment.entries.size() > kCharacterEquipmentCapacity)
    {
        return { EquipmentUpdateError::TooManyEntries, {} };
    }

    EquipmentUpdatePlan plan;
    if (!addPacketEntry(
            plan,
            EquipmentUpdateEntryKind::InventorySetBeginPacket,
            0,
            0,
            protocol::map::BuildInventorySetBeginPacket(
                actorId,
                static_cast<std::uint16_t>(kCharacterEquipmentCapacity),
                kCharacterItemPackageEquipment)))
    {
        return plan;
    }

    std::vector<protocol::map::LinkedItemPacketData> items;
    items.reserve(equipment.entries.size());
    for (const CharacterEquipmentEntry& entry : equipment.entries)
    {
        if (entry.equipSlot >= kCharacterEquipmentCapacity)
        {
            plan.entries.clear();
            plan.error = EquipmentUpdateError::InvalidEntry;
            return plan;
        }

        const std::optional<protocol::map::LinkedItemPacketData> item =
            normalItems == nullptr
                ? BuildEquipmentLinkPacketData(entry)
                : BuildEquipmentLinkPacketData(entry, *normalItems);
        if (normalItems == nullptr && entry.normalItemIndex.has_value() && !item.has_value())
        {
            plan.entries.clear();
            plan.error = EquipmentUpdateError::InvalidEntry;
            return plan;
        }

        if (item.has_value())
        {
            items.push_back(*item);
        }
    }

    std::span<const protocol::map::LinkedItemPacketData> remaining(items.data(), items.size());
    std::uint16_t                                        firstSlot = 0;
    while (!remaining.empty())
    {
        const std::size_t oldSize = remaining.size();
        if (!addListPacketEntry(plan, actorId, remaining, firstSlot))
        {
            return plan;
        }

        const std::uint16_t itemCount = plan.entries.back().itemCount;
        if (itemCount == 0 || itemCount > oldSize)
        {
            plan.entries.clear();
            plan.error = EquipmentUpdateError::PacketBuildFailed;
            return plan;
        }

        firstSlot = static_cast<std::uint16_t>(firstSlot + itemCount);
        remaining = remaining.subspan(itemCount);
    }

    if (!addPacketEntry(
            plan,
            EquipmentUpdateEntryKind::InventorySetEndPacket,
            0,
            0,
            protocol::map::BuildInventorySetEndPacket(actorId)))
    {
        return plan;
    }

    return plan;
}

[[nodiscard]] EquipmentUpdatePlan buildEquipmentChangeUpdatePlanImpl(
    std::uint32_t                            actorId,
    std::span<const CharacterEquipmentEntry> changedEntries,
    const CharacterItemPackage*              normalItems)
{
    EquipmentUpdatePlan plan;
    if (!addPacketEntry(
            plan,
            EquipmentUpdateEntryKind::InventorySetBeginPacket,
            0,
            0,
            protocol::map::BuildInventorySetBeginPacket(
                actorId,
                static_cast<std::uint16_t>(kCharacterEquipmentCapacity),
                kCharacterItemPackageEquipment)))
    {
        return plan;
    }

    for (std::size_t index = 0; index < changedEntries.size(); ++index)
    {
        const CharacterEquipmentEntry&                           entry = changedEntries[index];
        const std::optional<protocol::map::LinkedItemPacketData> item =
            normalItems == nullptr
                ? BuildEquipmentLinkPacketData(entry)
                : BuildEquipmentLinkPacketData(entry, *normalItems);
        const std::optional<protocol::SubPacket> packet = item.has_value()
                                                              ? protocol::map::BuildLinkedItemListX01Packet(actorId, *item)
                                                              : protocol::map::BuildInventoryRemoveX01Packet(actorId, entry.equipSlot);
        if (!addPacketEntry(
                plan,
                item.has_value()
                    ? EquipmentUpdateEntryKind::LinkedItemListPacket
                    : EquipmentUpdateEntryKind::InventoryRemovePacket,
                static_cast<std::uint16_t>(index),
                1,
                packet))
        {
            return plan;
        }
    }

    if (!addPacketEntry(
            plan,
            EquipmentUpdateEntryKind::InventorySetEndPacket,
            0,
            0,
            protocol::map::BuildInventorySetEndPacket(actorId)))
    {
        return plan;
    }

    return plan;
}

} // namespace

EquipmentUpdatePlan BuildFullEquipmentUpdatePlan(
    std::uint32_t             actorId,
    const CharacterEquipment& equipment)
{
    return buildFullEquipmentUpdatePlanImpl(actorId, equipment, nullptr);
}

EquipmentUpdatePlan BuildFullEquipmentUpdatePlan(
    std::uint32_t               actorId,
    const CharacterEquipment&   equipment,
    const CharacterItemPackage& normalItems)
{
    return buildFullEquipmentUpdatePlanImpl(actorId, equipment, &normalItems);
}

EquipmentUpdatePlan BuildEquipmentChangeUpdatePlan(
    std::uint32_t                            actorId,
    std::span<const CharacterEquipmentEntry> changedEntries)
{
    return buildEquipmentChangeUpdatePlanImpl(actorId, changedEntries, nullptr);
}

EquipmentUpdatePlan BuildEquipmentChangeUpdatePlan(
    std::uint32_t                            actorId,
    std::span<const CharacterEquipmentEntry> changedEntries,
    const CharacterItemPackage&              normalItems)
{
    return buildEquipmentChangeUpdatePlanImpl(actorId, changedEntries, &normalItems);
}

} // namespace bahamut::map
