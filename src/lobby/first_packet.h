#pragma once

#include "packets/secure_handshake_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace bahamut::lobby
{

enum class LobbyFirstPacketDecodeStatus
{
    SecureHandshake,
    Incomplete,
    UnsupportedPacket,
    InvalidPacket
};

struct LobbyFirstPacketDecodeResult
{
    LobbyFirstPacketDecodeStatus                            status     = LobbyFirstPacketDecodeStatus::InvalidPacket;
    protocol::PacketParseError                              parseError = protocol::PacketParseError::None;
    std::size_t                                             bytesRead  = 0;
    std::optional<protocol::lobby::SecurityHandshakePacket> secureHandshake;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbyFirstPacketDecodeResult DecodeLobbyFirstPacket(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::string_view             ToString(LobbyFirstPacketDecodeStatus status);

} // namespace bahamut::lobby
