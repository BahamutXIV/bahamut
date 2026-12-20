// opcodes: 0x0148,0x0149,0x014a,0x014b,0x014c
#pragma once

#include "protocol/game/support/item_records.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

namespace support = bahamut::protocol::game::support;

inline constexpr std::size_t  kInventoryItemRecordSize   = 0x70;
inline constexpr std::uint8_t kInventoryItemTagNone      = 0;
inline constexpr std::uint8_t kInventoryItemTagExclusive = 0x03;
inline constexpr std::uint8_t kInventoryItemTagDealing   = 0xC9;
inline constexpr std::uint8_t kInventoryItemTagAttached  = 0xCA;

struct InventoryItemPacketData
{
    std::uint64_t                                           serverItemId     = 0;
    std::uint32_t                                           quantity         = 0;
    std::uint32_t                                           itemId           = 0;
    std::uint16_t                                           slot             = 0;
    std::uint8_t                                            dealingValue     = 0;
    std::uint8_t                                            dealingMode      = 0;
    std::uint32_t                                           dealingAttached1 = 0;
    std::uint32_t                                           dealingAttached2 = 0;
    std::uint32_t                                           dealingAttached3 = 0;
    std::array<std::uint8_t, 4>                             tags{};
    std::array<std::uint8_t, 4>                             tagValues{};
    std::uint8_t                                            quality = 0;
    std::optional<support::InventoryItemModifierPacketData> modifiers;
};

[[nodiscard]] std::optional<SubPacket> BuildInventoryListX01Packet(
    std::uint32_t                  sourceActorId,
    const InventoryItemPacketData& item,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryListX08Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryListX16Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryListX32Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryListX64Packet(
    std::uint32_t                            sourceActorId,
    std::span<const InventoryItemPacketData> items,
    std::uint32_t                            timestamp = 0);

} // namespace bahamut::protocol::map
