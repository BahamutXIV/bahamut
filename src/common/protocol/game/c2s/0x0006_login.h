#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct LanguageCodePacket
{
    std::uint32_t unknown      = 0;
    std::uint32_t languageCode = 0;
};

struct LanguageCodePacketParseResult
{
    std::optional<LanguageCodePacket> packet;
    PacketParseError                  error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LanguageCodePacketParseResult ParseLanguageCodePacket(const SubPacket& subPacket);

// Fixture builder stamps source and target with sessionId like the client.
[[nodiscard]] std::optional<SubPacket> BuildLoginPacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode,
    std::uint32_t timestamp = 0);

} // namespace bahamut::protocol::map
