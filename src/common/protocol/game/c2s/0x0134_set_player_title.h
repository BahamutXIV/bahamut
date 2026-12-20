#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kSetPlayerTitleRequestPayloadSize = 0x18;

// xivl-decomp:docs/script/player-achievement-titles.md: Native request and incoming state.
struct SetPlayerTitleRequestPacket
{
    std::uint32_t                titleId = 0;
    std::array<std::uint8_t, 20> opaque{};
};

struct SetPlayerTitleRequestPacketParseResult
{
    std::optional<SetPlayerTitleRequestPacket> packet;
    PacketParseError                           error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SetPlayerTitleRequestPacketParseResult ParseSetPlayerTitleRequestPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::map
