#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol
{

inline constexpr std::size_t   kSubPacketHeaderSize      = 0x10;
inline constexpr std::size_t   kGameMessageHeaderSize    = 0x10;
inline constexpr std::uint16_t kGameMessageSubPacketType = 0x0003;

enum class PacketParseError
{
    None,
    Incomplete,
    InvalidSize,
    InvalidOpcode,
    InvalidPayload,
    SubPacketCountMismatch,
    InvalidGameMessageHeader,
    UnsupportedCompression
};

[[nodiscard]] std::string_view ToString(PacketParseError error);

struct SubPacketHeader
{
    std::uint16_t subpacketSize = 0;
    std::uint16_t type          = 0;
    std::uint32_t sourceId      = 0;
    std::uint32_t targetId      = 0;
    std::uint32_t unknown1      = 0;
};

struct GameMessageHeader
{
    std::uint16_t magic     = 0x14;
    std::uint16_t opcode    = 0;
    std::uint32_t unknown5  = 0;
    std::uint32_t timestamp = 0;
    std::uint32_t unknown6  = 0;
};

struct SubPacket
{
    SubPacketHeader                  header;
    std::optional<GameMessageHeader> gameMessage;
    std::vector<std::uint8_t>        payload;

    [[nodiscard]] bool                         IsGameMessage() const;
    [[nodiscard]] std::optional<std::uint16_t> GameOpcode() const;
};

struct SubPacketParseResult
{
    std::optional<SubPacket> packet;
    PacketParseError         error     = PacketParseError::None;
    std::size_t              bytesRead = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct SubPacketStreamParseResult
{
    std::vector<SubPacket> packets;
    PacketParseError       error     = PacketParseError::None;
    std::size_t            bytesRead = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::optional<SubPacket> MakeDirectSubPacket(
    std::uint16_t                 type,
    std::uint32_t                 sourceId,
    std::span<const std::uint8_t> payload = {});

[[nodiscard]] std::optional<SubPacket> MakeGameMessageSubPacket(
    std::uint16_t                 opcode,
    std::uint32_t                 sourceId,
    std::span<const std::uint8_t> payload   = {},
    std::uint32_t                 timestamp = 0);

[[nodiscard]] SubPacketParseResult                     ParseSubPacket(std::span<const std::uint8_t> bytes);
[[nodiscard]] SubPacketStreamParseResult               ParseSubPacketStream(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeSubPacket(const SubPacket& packet);

} // namespace bahamut::protocol
