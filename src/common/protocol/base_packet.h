#pragma once

#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::protocol
{

inline constexpr std::size_t kBasePacketHeaderSize = 0x10;

struct BasePacketHeader
{
    bool           isAuthenticated = false;
    bool           isCompressed    = false;
    ConnectionType connectionType  = ConnectionType::Unknown;
    std::uint16_t  packetSize      = 0;
    std::uint16_t  numSubpackets   = 0;
    std::uint64_t  timestamp       = 0;
};

struct BasePacket
{
    BasePacketHeader          header;
    std::vector<std::uint8_t> payload;
    std::vector<SubPacket>    subPackets;
};

struct BasePacketParseResult
{
    std::optional<BasePacket> packet;
    PacketParseError          error     = PacketParseError::None;
    std::size_t               bytesRead = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::optional<BasePacket> MakeBasePacket(
    ConnectionType             connectionType,
    bool                       isAuthenticated,
    std::span<const SubPacket> subPackets,
    std::uint64_t              timestamp = 0);

// Returns nullopt when fewer than kBasePacketHeaderSize bytes are present.
[[nodiscard]] std::optional<BasePacketHeader>          ReadBasePacketHeader(std::span<const std::uint8_t> bytes);
[[nodiscard]] BasePacketParseResult                    ParseBasePacket(std::span<const std::uint8_t> bytes);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeBasePacket(const BasePacket& packet);

enum class BasePacketFrameMeasure
{
    NeedMoreBytes,
    Frame,
    Invalid
};

struct BasePacketFrameMeasureResult
{
    BasePacketFrameMeasure kind      = BasePacketFrameMeasure::NeedMoreBytes;
    std::size_t            frameSize = 0;
};

// Reads only enough header state to classify one stream frame.
[[nodiscard]] BasePacketFrameMeasureResult MeasureBasePacketFrame(std::span<const std::uint8_t> bytes);

} // namespace bahamut::protocol
