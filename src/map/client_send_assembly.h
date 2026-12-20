#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

struct MapRuntimeResult;

// Shared with the ipc transport (src/map/ipc_client.cpp), which assembles
// the client byte stream from a MapRuntimeResult with these.

[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeSubPackets(
    std::span<const bahamut::protocol::SubPacket> packets);
[[nodiscard]] std::vector<bahamut::protocol::SubPacket> OrderedClientSends(MapRuntimeResult& result);
void                                                    StampGameMessageTimestamps(std::vector<bahamut::protocol::SubPacket>& packets);

} // namespace bahamut::map
