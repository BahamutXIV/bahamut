#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFaqListRequestPayloadSize = 0x08;

struct FaqListRequestPacket
{
    std::uint32_t languageCode = 0;
    std::uint32_t unknown      = 0;
};

struct FaqListRequestPacketParseResult
{
    std::optional<FaqListRequestPacket> packet;
    PacketParseError                    error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] FaqListRequestPacketParseResult ParseFaqListRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
