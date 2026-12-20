#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::protocol::lobby
{

inline constexpr std::size_t kSessionPacketPayloadSize = 0x70;
inline constexpr std::size_t kSessionPacketTokenSize   = 0x40;
inline constexpr std::size_t kSessionPacketVersionSize = 0x20;

struct SessionPacket
{
    std::uint64_t sequence = 0;
    std::string   session;
    std::string   version;
};

struct SessionPacketParseResult
{
    std::optional<SessionPacket> packet;
    PacketParseError             error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SessionPacketParseResult ParseSessionPacket(const SubPacket& subPacket);

// Builds a client-side Session request subpacket (see ParseSessionPacket for
// the layout this mirrors). Fails if session/version are not ASCII or exceed
// kSessionPacketTokenSize/kSessionPacketVersionSize bytes.
[[nodiscard]] std::optional<SubPacket> BuildSessionPacket(
    std::uint64_t    sequence,
    std::string_view session,
    std::string_view version,
    std::uint32_t    timestamp = 0);

} // namespace bahamut::protocol::lobby
