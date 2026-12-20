#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

inline constexpr std::size_t kFaqBodyRequestPayloadSize = 0x08;

struct FaqBodyRequestPacket
{
    std::uint32_t faqIndex     = 0;
    std::uint32_t languageCode = 0;
};

struct FaqBodyRequestPacketParseResult
{
    std::optional<FaqBodyRequestPacket> packet;
    PacketParseError                    error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] FaqBodyRequestPacketParseResult ParseFaqBodyRequestPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
