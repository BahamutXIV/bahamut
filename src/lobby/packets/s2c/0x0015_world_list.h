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

inline constexpr std::uint16_t kWorldListMaxPerPacket = 6;
inline constexpr std::size_t   kWorldListPayloadSize  = 0x210;
inline constexpr std::size_t   kLobbyWorldNameSize    = 0x40;

struct WorldListEntry
{
    std::uint32_t id           = 0;
    std::uint16_t listPosition = 0;
    std::uint32_t population   = 0;
    std::string   name;
};

[[nodiscard]] std::optional<std::vector<SubPacket>> BuildWorldListPackets(
    std::uint64_t                   sequence,
    std::span<const WorldListEntry> worlds,
    std::uint32_t                   timestamp = 0);

} // namespace bahamut::protocol::lobby
