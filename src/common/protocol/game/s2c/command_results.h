// opcodes: 0x0139,0x013a,0x013b
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kCommandResultX10Capacity = 10;
inline constexpr std::size_t kCommandResultX18Capacity = 18;

inline constexpr std::size_t kCommandResultX01PayloadSize = 0x38;
inline constexpr std::size_t kCommandResultX10PayloadSize = 0xB8;
inline constexpr std::size_t kCommandResultX18PayloadSize = 0x128;

inline constexpr std::size_t kCommandResultSourceActorOffset = 0x00;
inline constexpr std::size_t kCommandResultAnimationOffset   = 0x04;
inline constexpr std::size_t kCommandResultCountOffset       = 0x20;
inline constexpr std::size_t kCommandResultCommandIdOffset   = 0x24;
inline constexpr std::size_t kCommandResultFooterOffset      = 0x26;

inline constexpr std::uint16_t kCommandResultX10Footer = 0x0810;
inline constexpr std::uint16_t kCommandResultX18Footer = 0x0818;

inline constexpr std::size_t kCommandResultX01TargetIdOffset = 0x28;
inline constexpr std::size_t kCommandResultX01AmountOffset   = 0x2C;
inline constexpr std::size_t kCommandResultX01TextIdOffset   = 0x2E;
inline constexpr std::size_t kCommandResultX01EffectIdOffset = 0x30;
inline constexpr std::size_t kCommandResultX01ParamOffset    = 0x34;
inline constexpr std::size_t kCommandResultX01HitNumOffset   = 0x35;

inline constexpr std::size_t kCommandResultX10TargetIdsOffset = 0x28;
inline constexpr std::size_t kCommandResultX10AmountsOffset   = 0x50;
inline constexpr std::size_t kCommandResultX10TextIdsOffset   = 0x64;
inline constexpr std::size_t kCommandResultX10EffectIdsOffset = 0x78;
inline constexpr std::size_t kCommandResultX10ParamsOffset    = 0xA0;
inline constexpr std::size_t kCommandResultX10HitNumsOffset   = 0xAA;

inline constexpr std::size_t kCommandResultX18TargetIdsOffset = 0x28;
inline constexpr std::size_t kCommandResultX18AmountsOffset   = 0x70;
inline constexpr std::size_t kCommandResultX18TextIdsOffset   = 0x94;
inline constexpr std::size_t kCommandResultX18EffectIdsOffset = 0xB8;
inline constexpr std::size_t kCommandResultX18ParamsOffset    = 0x100;
inline constexpr std::size_t kCommandResultX18HitNumsOffset   = 0x112;

struct CommandResult
{
    std::uint32_t targetId          = 0;
    std::uint16_t amount            = 0;
    std::uint16_t worldMasterTextId = 0;
    std::uint32_t effectId          = 0;
    std::uint8_t  param             = 0;
    std::uint8_t  hitNum            = 1;
};

[[nodiscard]] std::optional<SubPacket> BuildCommandResultX01Packet(
    std::uint32_t sourceActorId,
    std::uint32_t animationId,
    std::uint16_t commandId,
    CommandResult action,
    std::uint32_t timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildCommandResultX10Packet(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  animationId,
    std::uint16_t                  commandId,
    std::span<const CommandResult> actions,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

[[nodiscard]] std::optional<SubPacket> BuildCommandResultX18Packet(
    std::uint32_t                  sourceActorId,
    std::uint32_t                  animationId,
    std::uint16_t                  commandId,
    std::span<const CommandResult> actions,
    std::size_t                    offset    = 0,
    std::uint32_t                  timestamp = 0);

} // namespace bahamut::protocol::map
