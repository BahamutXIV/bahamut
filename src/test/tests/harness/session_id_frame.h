#pragma once

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::tests::harness
{

// Writes sessionId as 12 zero-padded ASCII digits at payload offset 0x04.
[[nodiscard]] inline std::optional<bahamut::protocol::SubPacket> BuildSessionIdFrame(std::uint32_t sessionId)
{
    constexpr std::size_t kSessionIdOffset = 0x04;
    constexpr std::size_t kSessionIdLength = 12;
    constexpr std::size_t kPayloadSize     = 0x20;

    std::string digits = std::to_string(sessionId);
    digits.insert(digits.begin(), kSessionIdLength - digits.size(), '0');

    std::vector<std::uint8_t> payload(kPayloadSize, 0);
    std::copy(
        digits.begin(),
        digits.end(),
        payload.begin() + static_cast<std::ptrdiff_t>(kSessionIdOffset));

    return bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
        0,
        payload);
}

} // namespace bahamut::tests::harness
