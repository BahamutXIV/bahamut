#pragma once

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSocialNameSize = 0x20;

struct AddRemoveSocialPacket
{
    std::string name;
};

struct AddRemoveSocialPacketParseResult
{
    std::optional<AddRemoveSocialPacket> packet;
    PacketParseError                     error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Shared by the add and remove parsers of both social lists.
[[nodiscard]] AddRemoveSocialPacketParseResult ParseAddRemoveSocialPacket(
    const SubPacket& subPacket,
    MapClientOpcode  expectedOpcode);

[[nodiscard]] AddRemoveSocialPacketParseResult ParseAddBlacklistPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
