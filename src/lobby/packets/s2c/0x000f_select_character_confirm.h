#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kSelectCharacterConfirmPayloadSize = 0x98;
inline constexpr std::size_t kLobbySessionTokenConfirmSize      = 0x42;
// The client copies at most 0x20 host bytes and needs no terminator at that length.
inline constexpr std::size_t kLobbyWorldAddressSize         = 0x20;
inline constexpr std::size_t kLobbyWorldAddressReservedSize = 0x18;

struct SelectCharacterConfirmPacket
{
    std::uint64_t sequence            = 0;
    std::uint32_t admissionCredential = 0;
    std::uint32_t characterId         = 0;
    std::string   sessionToken;
    std::string   worldAddress;
    std::uint16_t worldPort             = 0;
    std::uint64_t selectCharacterTicket = 0;
};

[[nodiscard]] std::optional<SubPacket> BuildSelectCharacterConfirmPacket(
    const SelectCharacterConfirmPacket& packet,
    std::uint32_t                       timestamp = 0);

struct SelectCharacterConfirmParseResult
{
    std::optional<SelectCharacterConfirmPacket> packet;
    PacketParseError                            error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Parses a SelectCharacterConfirm response subpacket (see
// BuildSelectCharacterConfirmPacket for the layout this mirrors).
[[nodiscard]] SelectCharacterConfirmParseResult ParseSelectCharacterConfirmPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::lobby
