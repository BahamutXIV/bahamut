// opcodes: 0x014d,0x014e,0x014f,0x0150,0x0151
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kLinkedItemRecordSize = 0x06;

struct LinkedItemPacketData
{
    std::uint16_t linkedSlot      = 0;
    std::uint16_t sourceSlot      = 0;
    std::uint16_t sourcePackageId = 0;
};

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListX01Packet(
    std::uint32_t               sourceActorId,
    const LinkedItemPacketData& item,
    std::uint32_t               timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListX08Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListX16Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListX32Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildLinkedItemListX64Packet(
    std::uint32_t                         sourceActorId,
    std::span<const LinkedItemPacketData> items,
    std::uint32_t                         timestamp = 0);

} // namespace bahamut::protocol::map
