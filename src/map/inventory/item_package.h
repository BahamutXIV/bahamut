#pragma once

#include "actor/character_state.h"
#include "data/enums/job_stone.h"
#include "protocol/game/s2c/inventory_list.h"
#include "protocol/game/support/item_records.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

enum class ItemPackageError
{
    None,
    UnknownPackage,
    TooManyItems,
    PacketBuildFailed
};

enum class ItemPackageEntryKind
{
    InventorySetBeginPacket,
    InventoryListPacket,
    InventorySetEndPacket
};

struct ItemPackageEntry
{
    ItemPackageEntryKind               kind      = ItemPackageEntryKind::InventorySetBeginPacket;
    std::uint16_t                      packageId = 0;
    std::uint16_t                      firstSlot = 0;
    std::uint16_t                      itemCount = 0;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct ItemPackagePlan
{
    ItemPackageError              error = ItemPackageError::None;
    std::vector<ItemPackageEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::optional<std::uint16_t> GetCharacterItemPackageCapacity(std::uint16_t packageId);

struct CharacterItemPackageRules
{
    std::uint16_t capacity           = 0;
    bool          accumulatesByKey   = false;
    bool          idempotentByItemId = false;
};

[[nodiscard]] CharacterItemPackageRules GetCharacterItemPackageRules(std::uint16_t packageId);

// Positive matching stacks in server package 100 satisfy client package 101 possession.
// xivl-decomp:docs/actor/job-soulstone-state.md#base-class-active-job-and-stone
[[nodiscard]] bool HasJobStone(
    const CharacterItemPackage& itemPackage,
    JobStone                    stone);

[[nodiscard]] protocol::map::InventoryItemPacketData BuildInventoryItemPacketData(
    const CharacterInventoryItem& item,
    std::uint16_t                 slot);

[[nodiscard]] protocol::map::InventoryItemPacketData BuildInventoryItemPacketData(
    const CharacterItemPackage& package,
    std::uint16_t               slot);

[[nodiscard]] ItemPackagePlan BuildFullItemPackagePlan(
    std::uint32_t               actorId,
    const CharacterItemPackage& itemPackage);

[[nodiscard]] ItemPackagePlan BuildFullItemPackagePlan(
    std::uint32_t                               actorId,
    const CharacterItemPackage&                 itemPackage,
    std::span<const CharacterItemTradeQuantity> tradeQuantities);

// The same package view for a retainer, sized by the retainer capacities and
// addressed to the retainer actor. UnknownPackage for a package it does not own.
[[nodiscard]] ItemPackagePlan BuildFullRetainerItemPackagePlan(
    std::uint32_t               retainerActorId,
    const CharacterItemPackage& itemPackage);

// Wire-only package an examining client receives for another player's gear.
inline constexpr std::uint16_t kItemPackageEquipmentOtherPlayer         = 0x00F9;
inline constexpr std::uint16_t kItemPackageEquipmentOtherPlayerCapacity = 0x23;

// The examined actor has no local item package in the receiving client.
// Full item records keyed by equip slot, wrapped in BeginChange(clear) and
// EndChange, owned by the examined actor. nullopt when a packet fails to build
// or an entry has an out-of-range equip slot.
[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildOtherPlayerEquipmentPackets(
    std::uint32_t               actorId,
    const CharacterEquipment&   equipment,
    const CharacterItemPackage& normalItems);

} // namespace bahamut::map
