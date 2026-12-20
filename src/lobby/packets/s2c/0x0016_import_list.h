#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::protocol::lobby
{

inline constexpr std::uint16_t kImportListMaxPerPacket = 12;
inline constexpr std::size_t   kImportListPayloadSize  = 0x210;
inline constexpr std::size_t   kLobbyImportNameSize    = 0x20;

[[nodiscard]] std::optional<std::vector<SubPacket>> BuildImportListPackets(
    std::uint64_t                sequence,
    std::span<const std::string> names,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::protocol::lobby
