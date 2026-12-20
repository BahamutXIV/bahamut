#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::protocol::world
{

inline constexpr std::uint32_t kPartyChatSelector        = 10;
inline constexpr std::size_t   kPartyChatMessageTextSize = 0x200;
inline constexpr std::size_t   kPartyChatOpaqueTailSize  = 4;
inline constexpr std::size_t   kPartyChatPayloadSize =
    sizeof(std::uint32_t) + kPartyChatMessageTextSize + kPartyChatOpaqueTailSize;

// The generic subpacket decoder consumes the observed selector and reserved
// words as header fields. The remaining payload is a client-local selected
// Group entry token, text, and an opaque tail. The token is not an actor,
// sender, party, linkshell, or global group id.

struct SelectedGroupChatMessagePacket
{
    std::uint32_t                                      selectedGroupEntryToken = 0;
    std::string                                        message;
    std::array<std::uint8_t, kPartyChatOpaqueTailSize> opaqueTail{};
};

struct PartyChatMessagePacketParseResult
{
    std::optional<SelectedGroupChatMessagePacket> packet;
    PacketParseError                              error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] PartyChatMessagePacketParseResult ParsePartyChatMessagePacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::world
