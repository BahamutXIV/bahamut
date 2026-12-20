#pragma once

#include "protocol/base_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kSecurityHandshakeBasePacketSize = 0x288;
inline constexpr std::size_t kSecurityHandshakePayloadSize =
    kSecurityHandshakeBasePacketSize - kBasePacketHeaderSize;
inline constexpr std::size_t kSecurityHandshakeTicketPhraseOffset = 0x34;
inline constexpr std::size_t kSecurityHandshakeTicketPhraseSize   = 0x40;
inline constexpr std::size_t kSecurityHandshakeClientNumberOffset =
    kSecurityHandshakeTicketPhraseOffset + kSecurityHandshakeTicketPhraseSize;
inline constexpr std::uint8_t kSecurityHandshakeTicketMarker = 'T';

inline constexpr std::size_t   kSecureConnectionAcknowledgementPacketSize     = 0x2A0;
inline constexpr std::uint16_t kSecureConnectionAcknowledgementSubpacketCount = 1;

struct SecurityHandshakePacket
{
    BasePacketHeader header;
    std::string      ticketPhrase;
    std::uint32_t    clientNumber = 0;
};

struct SecurityHandshakePacketParseResult
{
    std::optional<SecurityHandshakePacket> packet;
    PacketParseError                       error     = PacketParseError::None;
    std::size_t                            bytesRead = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] bool                               HasSecurityHandshakePacketSize(std::span<const std::uint8_t> bytes);
[[nodiscard]] SecurityHandshakePacketParseResult ParseSecurityHandshakePacket(
    std::span<const std::uint8_t> bytes);

} // namespace bahamut::protocol::lobby
