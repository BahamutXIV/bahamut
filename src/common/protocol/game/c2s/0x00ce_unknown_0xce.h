#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::protocol::map
{

struct Unknown0xCECommandPacket
{
    std::string                  sceneName;
    std::optional<std::uint32_t> lifecycleSelector;
    // Retain opaque operands without assigning the unbound tail a meaning.
    std::vector<std::uint8_t> operands;
};

struct Unknown0xCECommandPacketParseResult
{
    std::optional<Unknown0xCECommandPacket> packet;
    PacketParseError                        error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] Unknown0xCECommandPacketParseResult ParseUnknown0xCECommandPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
