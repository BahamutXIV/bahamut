#pragma once

#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::protocol::map
{

inline constexpr std::uint8_t kEventStartDiagnosticEventType = 0x7F;

struct EventStartPacket
{
    std::uint32_t             triggerActorId = 0;
    std::uint32_t             ownerActorId   = 0;
    std::uint32_t             serverCodes    = 0;
    std::uint32_t             unknown        = 0;
    std::uint8_t              eventType      = 0;
    std::string               eventName;
    std::vector<std::uint8_t> encodedLuaParams;
    std::vector<std::uint8_t> diagnosticPayload;
};

struct EventStartPacketParseResult
{
    std::optional<EventStartPacket> packet;
    PacketParseError                error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] EventStartPacketParseResult ParseEventStartPacket(const SubPacket& subPacket);
[[nodiscard]] std::optional<std::string>  ExtractEventStartDiagnosticText(
    const EventStartPacket& packet);

} // namespace bahamut::protocol::map
