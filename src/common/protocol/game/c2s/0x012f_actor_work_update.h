#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kActorWorkUpdateNameLimit = 0x20;

// A 0x09 byte where the path would start marks a bitfield request: the client
// asks for one window of a bit array and the reply must echo that window back.
inline constexpr std::uint8_t kActorWorkUpdateBitfieldMarker     = 0x09;
inline constexpr std::size_t  kActorWorkUpdateBitfieldHeaderSize = 0x09;

struct ActorWorkUpdatePacket
{
    std::uint32_t actorId = 0;
    std::string   paramName;
    bool          isBitfield = false;
    std::uint16_t bitFrom    = 0;
    std::uint16_t bitTo      = 0;
};

struct ActorWorkUpdatePacketParseResult
{
    std::optional<ActorWorkUpdatePacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ActorWorkUpdatePacketParseResult ParseActorWorkUpdatePacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
