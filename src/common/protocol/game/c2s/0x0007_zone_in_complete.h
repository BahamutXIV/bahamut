#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct ZoneInCompletePacket
{
    std::uint32_t timestamp = 0;
    std::int32_t  unknown   = 0;
};

struct ZoneInCompletePacketParseResult
{
    std::optional<ZoneInCompletePacket> packet;
    PacketParseError                    error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneInCompletePacketParseResult ParseZoneInCompletePacket(const SubPacket& subPacket);

// Eight of 12 retail c2s 0x0007 samples carry 0xffffffff in this field.
// xivl-captures:derived/payload_samples.json, c2s "0x0007".
inline constexpr std::int32_t kZoneInCompleteRetailUnknown = -1;

// Client-side round-trip fixture for ParseZoneInCompletePacket.
[[nodiscard]] std::optional<SubPacket> BuildZoneInCompletePacket(
    std::uint32_t sessionId,
    std::uint32_t payloadTimestamp,
    std::int32_t  payloadUnknown = kZoneInCompleteRetailUnknown,
    std::uint32_t timestamp      = 0);

} // namespace bahamut::protocol::map
