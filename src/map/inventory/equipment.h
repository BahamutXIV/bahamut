#pragma once

#include "actor/character_state.h"
#include "protocol/game/s2c/linked_item_list.h"
#include "protocol/game/support/item_records.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

enum class EquipmentUpdateError
{
    None,
    TooManyEntries,
    InvalidEntry,
    PacketBuildFailed
};

enum class EquipmentUpdateEntryKind
{
    InventorySetBeginPacket,
    LinkedItemListPacket,
    InventoryRemovePacket,
    InventorySetEndPacket
};

struct EquipmentUpdateEntry
{
    EquipmentUpdateEntryKind           kind      = EquipmentUpdateEntryKind::InventorySetBeginPacket;
    std::uint16_t                      firstSlot = 0;
    std::uint16_t                      itemCount = 0;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct EquipmentUpdatePlan
{
    EquipmentUpdateError              error = EquipmentUpdateError::None;
    std::vector<EquipmentUpdateEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::optional<protocol::map::LinkedItemPacketData> BuildEquipmentLinkPacketData(
    const CharacterEquipmentEntry& entry);

// Resolve the wire source slot from the live normal package.  The equipment
// entry's serverItemId is the saved identity; normalItemIndex is only a
// cached projection and may be stale after vector compaction.
[[nodiscard]] std::optional<protocol::map::LinkedItemPacketData> BuildEquipmentLinkPacketData(
    const CharacterEquipmentEntry& entry,
    const CharacterItemPackage&    normalItems);

[[nodiscard]] EquipmentUpdatePlan BuildFullEquipmentUpdatePlan(
    std::uint32_t             actorId,
    const CharacterEquipment& equipment);

[[nodiscard]] EquipmentUpdatePlan BuildFullEquipmentUpdatePlan(
    std::uint32_t               actorId,
    const CharacterEquipment&   equipment,
    const CharacterItemPackage& normalItems);

[[nodiscard]] EquipmentUpdatePlan BuildEquipmentChangeUpdatePlan(
    std::uint32_t                            actorId,
    std::span<const CharacterEquipmentEntry> changedEntries);

[[nodiscard]] EquipmentUpdatePlan BuildEquipmentChangeUpdatePlan(
    std::uint32_t                            actorId,
    std::span<const CharacterEquipmentEntry> changedEntries,
    const CharacterItemPackage&              normalItems);

} // namespace bahamut::map
