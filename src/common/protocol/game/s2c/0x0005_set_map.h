#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

// All 12 retail s2c 0x0005 samples carry 0x28 at payload offset 8.
// xivl-captures:derived/payload_samples.json, s2c "0x0005".
inline constexpr std::uint32_t kSetMapFixedValue = 0x28;

[[nodiscard]] std::optional<SubPacket> BuildSetMapPacket(
    std::uint32_t playerActorId,
    std::uint32_t regionId,
    std::uint32_t zoneId,
    std::uint32_t timestamp = 0);

struct SetMapEvidence
{
    // Wire layout: region at offset 0 and zone at offset 4.
    std::uint32_t regionValue = 0;
    std::uint32_t zoneId      = 0;
};

struct SetMapEvidenceParseResult
{
    std::optional<SetMapEvidence> packet;
    PacketParseError              error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SetMapEvidenceParseResult ParseSetMapEvidence(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
