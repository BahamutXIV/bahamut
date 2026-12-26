#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct ZoneInCompletePacket
{
    std::uint32_t timestamp    = 0;
    std::int32_t  arrivalValue = 0;
};

struct ZoneInCompletePacketParseResult
{
    std::optional<ZoneInCompletePacket> packet;
    PacketParseError                    error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ZoneInCompletePacketParseResult ParseZoneInCompletePacket(const SubPacket& subPacket);

// 0xFFFFFFFF ends an arrival; every other value reports a loading stage. That the
// server completes on the end record alone is INFERRED from the client's emitters.
// xivl-decomp:docs/net/seam-layout-staging.md, "arrival records on the wire"
// xivl-captures:studies/seam-self-position-block/README.md
inline constexpr std::int32_t kZoneInArrivalEndRecord = -1;

// Client-side round-trip fixture for ParseZoneInCompletePacket.
[[nodiscard]] std::optional<SubPacket> BuildZoneInCompletePacket(
    std::uint32_t sessionId,
    std::uint32_t payloadTimestamp,
    std::int32_t  payloadArrivalValue = kZoneInArrivalEndRecord,
    std::uint32_t timestamp           = 0);

} // namespace bahamut::protocol::map
