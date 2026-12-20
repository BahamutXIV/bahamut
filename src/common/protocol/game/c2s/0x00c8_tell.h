#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <optional>
#include <string>

namespace bahamut::protocol::world
{

// Target name char[32] at +0x00, message char[512] at +0x20.

inline constexpr std::size_t kTellTargetNameSize  = 0x20;
inline constexpr std::size_t kTellMessageTextSize = 0x200;
inline constexpr std::size_t kTellPayloadSize     = kTellTargetNameSize + kTellMessageTextSize;

struct TellMessagePacket
{
    std::string targetName;
    std::string message;
};

struct TellMessagePacketParseResult
{
    std::optional<TellMessagePacket> packet;
    PacketParseError                 error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] TellMessagePacketParseResult ParseTellMessagePacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::world
