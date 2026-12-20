#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kAchievementRateRequestPayloadPrefixSize = 0x04;

// xivl-decomp:docs/net/wire-protocol.md: 0x0135 sends one achievement key.
struct AchievementRateRequestPacket
{
    std::uint32_t achievementId = 0;
};

struct AchievementRateRequestPacketParseResult
{
    std::optional<AchievementRateRequestPacket> packet;
    PacketParseError                            error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] AchievementRateRequestPacketParseResult ParseAchievementRateRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
