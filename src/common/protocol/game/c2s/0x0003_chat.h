#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kChatMessagePrefixSize = 0x1C;
inline constexpr std::size_t kChatMessageTextSize   = 0x200;

inline constexpr std::uint32_t kMessageTypeNone        = 0;
inline constexpr std::uint32_t kMessageTypeSay         = 1;
inline constexpr std::uint32_t kMessageTypeShout       = 2;
inline constexpr std::uint32_t kMessageTypeTell        = 3;
inline constexpr std::uint32_t kMessageTypeParty       = 4;
inline constexpr std::uint32_t kMessageTypeCustomEmote = 25;
inline constexpr std::uint32_t kMessageTypeGeneralInfo = 29;
inline constexpr std::uint32_t kMessageTypeSystem      = 32;
inline constexpr std::uint32_t kMessageTypeSystemError = 33;

struct ChatMessagePacket
{
    std::uint64_t unknown  = 0;
    float         x        = 0.000F;
    float         y        = 0.000F;
    float         z        = 0.000F;
    float         rotation = 0.000F;
    std::uint32_t logType  = 0;
    std::string   message;
};

struct ChatMessagePacketParseResult
{
    std::optional<ChatMessagePacket> packet;
    PacketParseError                 error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ChatMessagePacketParseResult ParseChatMessagePacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
