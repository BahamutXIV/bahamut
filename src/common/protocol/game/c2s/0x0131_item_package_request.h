#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct ItemPackageRequestPacket
{
    std::uint32_t actorId = 0;
    // The u8 the client writes at +0x04; the bytes after it are ignored.
    std::uint32_t packageId = 0;
};

struct ItemPackageRequestPacketParseResult
{
    std::optional<ItemPackageRequestPacket> packet;
    PacketParseError                        error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] ItemPackageRequestPacketParseResult ParseItemPackageRequestPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
