#include "first_packet.h"

#include <utility>

namespace bahamut::lobby
{

bool LobbyFirstPacketDecodeResult::Succeeded() const
{
    return status == LobbyFirstPacketDecodeStatus::SecureHandshake && secureHandshake.has_value() && parseError == protocol::PacketParseError::None;
}

LobbyFirstPacketDecodeResult DecodeLobbyFirstPacket(std::span<const std::uint8_t> bytes)
{
    protocol::lobby::SecurityHandshakePacketParseResult parsed =
        protocol::lobby::ParseSecurityHandshakePacket(bytes);

    LobbyFirstPacketDecodeResult result;
    result.parseError = parsed.error;
    result.bytesRead  = parsed.bytesRead;

    if (parsed.Succeeded())
    {
        result.status          = LobbyFirstPacketDecodeStatus::SecureHandshake;
        result.secureHandshake = std::move(parsed.packet);
        return result;
    }

    switch (parsed.error)
    {
        case protocol::PacketParseError::Incomplete:
            result.status = LobbyFirstPacketDecodeStatus::Incomplete;
            break;

        case protocol::PacketParseError::InvalidSize:
            result.status = LobbyFirstPacketDecodeStatus::UnsupportedPacket;
            break;

        case protocol::PacketParseError::InvalidPayload:
        case protocol::PacketParseError::InvalidOpcode:
        case protocol::PacketParseError::SubPacketCountMismatch:
        case protocol::PacketParseError::InvalidGameMessageHeader:
        case protocol::PacketParseError::None:
            result.status = LobbyFirstPacketDecodeStatus::InvalidPacket;
            break;
    }

    return result;
}

std::string_view ToString(LobbyFirstPacketDecodeStatus status)
{
    switch (status)
    {
        case LobbyFirstPacketDecodeStatus::SecureHandshake:
            return "secure-handshake";
        case LobbyFirstPacketDecodeStatus::Incomplete:
            return "incomplete";
        case LobbyFirstPacketDecodeStatus::UnsupportedPacket:
            return "unsupported-packet";
        case LobbyFirstPacketDecodeStatus::InvalidPacket:
            return "invalid-packet";
    }

    return "unknown";
}

} // namespace bahamut::lobby
