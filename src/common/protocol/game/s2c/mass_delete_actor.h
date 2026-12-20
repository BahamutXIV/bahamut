// opcodes: 0x0008,0x0009,0x000a,0x000b
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kMassDeleteActorX11PayloadSize  = 0x30;
inline constexpr std::size_t kMassDeleteActorX11Capacity     = 11;
inline constexpr std::size_t kMassDeleteActorX16PayloadSize  = 0x50;
inline constexpr std::size_t kMassDeleteActorX16Capacity     = 16;
inline constexpr std::size_t kMassDeleteActorX32PayloadSize  = 0xA0;
inline constexpr std::size_t kMassDeleteActorX32Capacity     = 32;
inline constexpr std::size_t kMassDeleteActorX64PayloadSize  = 0x140;
inline constexpr std::size_t kMassDeleteActorX64Capacity     = 64;
inline constexpr std::size_t kMassDeleteActorX11CountOffset  = 0x00;
inline constexpr std::size_t kMassDeleteActorX11ActorsOffset = 0x04;

[[nodiscard]] std::optional<SubPacket> BuildMassDeleteActorX11Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildMassDeleteActorX16Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildMassDeleteActorX32Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildMassDeleteActorX64Packet(
    std::uint32_t                  sourceActorId,
    std::span<const std::uint32_t> exemptActorIds,
    std::uint32_t                  timestamp = 0);

} // namespace bahamut::protocol::map
