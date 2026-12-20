// opcodes: 0x0152,0x0153,0x0154,0x0155,0x0156
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kInventoryRemoveSlotRecordSize = 0x02;
inline constexpr std::size_t kInventoryRemoveX01PayloadSize = 0x08;
inline constexpr std::size_t kInventoryRemoveX08Capacity    = 8;
inline constexpr std::size_t kInventoryRemoveX16Capacity    = 16;
inline constexpr std::size_t kInventoryRemoveX32Capacity    = 32;
inline constexpr std::size_t kInventoryRemoveX64Capacity    = 64;
inline constexpr std::size_t kInventoryRemoveX08CountOffset = 0x10;
inline constexpr std::size_t kInventoryRemoveX08PayloadSize = 0x18;
inline constexpr std::size_t kInventoryRemoveX16PayloadSize = 0x20;
inline constexpr std::size_t kInventoryRemoveX32PayloadSize = 0x40;
inline constexpr std::size_t kInventoryRemoveX64PayloadSize = 0x80;

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemoveX01Packet(
    std::uint32_t sourceActorId,
    std::uint16_t slot,
    std::uint32_t timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemoveX08Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemoveX16Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemoveX32Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildInventoryRemoveX64Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint16_t> slots,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

} // namespace bahamut::protocol::map
