// opcodes: 0x0157-0x016a
#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t   kGameMessageWithActor1PayloadSize                 = 0x10;
inline constexpr std::size_t   kGameMessageWithActor2PayloadSize                 = 0x18;
inline constexpr std::size_t   kGameMessageWithActor3PayloadSize                 = 0x20;
inline constexpr std::size_t   kGameMessageWithActor4PayloadSize                 = 0x30;
inline constexpr std::size_t   kGameMessageWithActor5PayloadSize                 = 0x50;
inline constexpr std::size_t   kGameMessageWithActorActorOffset                  = 0x00;
inline constexpr std::size_t   kGameMessageWithActorTextOwnerOffset              = 0x04;
inline constexpr std::size_t   kGameMessageWithActorTextIdOffset                 = 0x08;
inline constexpr std::size_t   kGameMessageWithActorLogOffset                    = 0x0A;
inline constexpr std::size_t   kGameMessageWithActorLuaParamsOffset              = 0x0C;
inline constexpr std::size_t   kGameMessageWithActorSmallParamFooterOffset       = 0x14;
inline constexpr std::uint32_t kGameMessageWithActorSmallParamFooterValue        = 0x08;
inline constexpr std::size_t   kGameMessageCustomSender1PayloadSize              = 0x28;
inline constexpr std::size_t   kGameMessageCustomSender2PayloadSize              = 0x38;
inline constexpr std::size_t   kGameMessageCustomSender3PayloadSize              = 0x48;
inline constexpr std::size_t   kGameMessageCustomSender4PayloadSize              = 0x58;
inline constexpr std::size_t   kGameMessageCustomSender5PayloadSize              = 0x78;
inline constexpr std::size_t   kGameMessageCustomSenderTextOwnerOffset           = 0x00;
inline constexpr std::size_t   kGameMessageCustomSenderTextIdOffset              = 0x04;
inline constexpr std::size_t   kGameMessageCustomSenderLogOffset                 = 0x06;
inline constexpr std::size_t   kGameMessageCustomSenderSenderOffset              = 0x08;
inline constexpr std::size_t   kGameMessageCustomSenderSize                      = 0x20;
inline constexpr std::size_t   kGameMessageCustomSenderParamsMaxSize             = 0x40;
inline constexpr std::size_t   kGameMessageCustomSenderSmallParamFooterOffset    = 0x30;
inline constexpr std::uint32_t kGameMessageCustomSenderSmallParamFooterValue     = 0x08;
inline constexpr std::size_t   kGameMessageDisplayIdSender1PayloadSize           = 0x10;
inline constexpr std::size_t   kGameMessageDisplayIdSender2PayloadSize           = 0x18;
inline constexpr std::size_t   kGameMessageDisplayIdSender3PayloadSize           = 0x20;
inline constexpr std::size_t   kGameMessageDisplayIdSender4PayloadSize           = 0x30;
inline constexpr std::size_t   kGameMessageDisplayIdSender5PayloadSize           = 0x50;
inline constexpr std::size_t   kGameMessageDisplayIdSenderDisplayIdOffset        = 0x00;
inline constexpr std::size_t   kGameMessageDisplayIdSenderTextOwnerOffset        = 0x04;
inline constexpr std::size_t   kGameMessageDisplayIdSenderTextIdOffset           = 0x08;
inline constexpr std::size_t   kGameMessageDisplayIdSenderLogOffset              = 0x0A;
inline constexpr std::size_t   kGameMessageDisplayIdSenderLuaParamsOffset        = 0x0C;
inline constexpr std::size_t   kGameMessageDisplayIdSenderParamsMaxSize          = 0x40;
inline constexpr std::size_t   kGameMessageDisplayIdSenderSmallParamFooterOffset = 0x14;
inline constexpr std::uint32_t kGameMessageDisplayIdSenderSmallParamFooterValue  = 0x08;
inline constexpr std::size_t   kGameMessageWithoutActor1PayloadSize              = 0x08;
inline constexpr std::size_t   kGameMessageWithoutActor2PayloadSize              = 0x18;
inline constexpr std::size_t   kGameMessageWithoutActor3PayloadSize              = 0x18;
inline constexpr std::size_t   kGameMessageWithoutActor4PayloadSize              = 0x28;
inline constexpr std::size_t   kGameMessageWithoutActor5PayloadSize              = 0x48;
inline constexpr std::size_t   kGameMessageWithoutActorTextOwnerOffset           = 0x00;
inline constexpr std::size_t   kGameMessageWithoutActorTextIdOffset              = 0x04;
inline constexpr std::size_t   kGameMessageWithoutActorLogOffset                 = 0x06;
inline constexpr std::size_t   kGameMessageWithoutActorLuaParamsOffset           = 0x08;
// Fixed params-region tier marker, not a param byte count: the 1.23b client
// validates u32 = 8 at body 0x10 for the 0x0167 tier and aborts via CRT
// _invalid_parameter when it differs.
inline constexpr std::size_t   kGameMessageWithoutActorSmallParamFooterOffset = 0x10;
inline constexpr std::uint32_t kGameMessageWithoutActorSmallParamFooterValue  = 0x08;

[[nodiscard]] std::optional<SubPacket> BuildGameMessageWithActorPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 actorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

[[nodiscard]] std::optional<SubPacket> BuildGameMessageCustomSenderPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::string_view              sender,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

[[nodiscard]] std::optional<SubPacket> BuildGameMessageDisplayIdSenderPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint32_t                 senderDisplayNameId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

[[nodiscard]] std::optional<SubPacket> BuildGameMessageWithoutActorPacket(
    std::uint32_t                 sourceActorId,
    std::uint32_t                 textOwnerActorId,
    std::uint16_t                 textId,
    std::uint8_t                  log,
    std::span<const std::uint8_t> encodedLuaParams = {},
    std::uint32_t                 timestamp        = 0);

} // namespace bahamut::protocol::map
