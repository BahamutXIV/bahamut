#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t   kCharaCreatorPayloadSize        = 0x1F0;
inline constexpr std::size_t   kLobbyCharaCreatorNameSize      = 0x20;
inline constexpr std::size_t   kLobbyCharaCreatorWorldNameSize = 0x20;
inline constexpr std::uint32_t kCharaCreatorType               = 0x400017;

struct CharaCreatorPacket
{
    std::uint64_t sequence = 0;
    std::uint16_t command  = 0;
    std::uint32_t pid      = 0;
    std::uint32_t cid      = 0;
    std::uint32_t ticket   = 1;
    std::string   characterName;
    std::string   worldName;
};

[[nodiscard]] std::optional<SubPacket> BuildCharaCreatorPacket(
    const CharaCreatorPacket& packet,
    std::uint32_t             timestamp = 0);

} // namespace bahamut::protocol::lobby
