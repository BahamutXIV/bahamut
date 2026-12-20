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

inline constexpr std::uint16_t kRetainerListMaxPerPacket  = 9;
inline constexpr std::size_t   kRetainerListPayloadSize   = 0x210;
inline constexpr std::size_t   kLobbyRetainerNameSize     = 0x20;
inline constexpr std::uint16_t kRetainerRenameRequiredBit = 0x04;

struct RetainerListEntry
{
    std::uint32_t id          = 0;
    std::uint32_t characterId = 0;
    std::string   name;
    bool          renameRequired = false;
};

[[nodiscard]] std::optional<std::vector<SubPacket>> BuildRetainerListPackets(
    std::uint64_t                      sequence,
    std::span<const RetainerListEntry> retainers,
    std::uint32_t                      timestamp = 0);

} // namespace bahamut::protocol::lobby
