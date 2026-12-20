#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kSelectCharacterPacketPayloadSize = 0x18;

struct SelectCharacterPacket
{
    std::uint64_t sequence    = 0;
    std::uint32_t characterId = 0;
    std::uint32_t unknownId   = 0;
    std::uint64_t ticket      = 0;
};

struct SelectCharacterPacketParseResult
{
    std::optional<SelectCharacterPacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SelectCharacterPacketParseResult ParseSelectCharacterPacket(const SubPacket& subPacket);

// Builds a client-side SelectCharacter request subpacket (see
// ParseSelectCharacterPacket for the layout this mirrors).
[[nodiscard]] std::optional<SubPacket> BuildSelectCharacterPacket(
    const SelectCharacterPacket& packet,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::lobby
