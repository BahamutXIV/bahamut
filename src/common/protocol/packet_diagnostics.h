#pragma once

#include "log/logging_settings.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

// Text and payload-peek helpers shared by the services' packet trace logging.
namespace bahamut::protocol::diagnostics
{

[[nodiscard]] inline std::string HexPreview(std::span<const std::uint8_t> bytes)
{
    constexpr std::size_t kDefaultPreviewBytes = 96;
    constexpr std::size_t kFullPreviewBytes    = 1 << 20;

    const std::size_t maxPreviewBytes =
        bahamut::common::IsFullHexLogEnabled()
            ? kFullPreviewBytes
            : kDefaultPreviewBytes;

    std::ostringstream output;
    output << std::hex << std::setfill('0');

    std::size_t count = std::min(bytes.size(), maxPreviewBytes);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (index != 0)
        {
            output << ' ';
        }

        output << std::setw(2) << static_cast<unsigned int>(bytes[index]);
    }

    if (bytes.size() > maxPreviewBytes)
    {
        output << " ...";
    }

    return output.str();
}

[[nodiscard]] inline std::string WordListSummary(std::span<const std::uint16_t> values)
{
    if (values.empty())
    {
        return "none";
    }

    std::ostringstream output;
    output << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < values.size(); ++index)
    {
        if (index != 0)
        {
            output << ',';
        }

        output << "0x" << std::setw(4) << static_cast<unsigned int>(values[index]);
    }

    return output.str();
}

[[nodiscard]] inline std::string HexWord(std::uint64_t value)
{
    std::ostringstream output;
    output << "0x" << std::hex << std::setfill('0') << value;
    return output.str();
}

[[nodiscard]] inline std::vector<std::uint16_t> PacketOpcodes(
    std::span<const bahamut::protocol::SubPacket> packets)
{
    std::vector<std::uint16_t> opcodes;
    opcodes.reserve(packets.size());
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::uint16_t> opcode = packet.GameOpcode();
        opcodes.push_back(opcode.value_or(packet.header.type));
    }

    return opcodes;
}

[[nodiscard]] inline std::optional<std::uint8_t> ReadUInt8(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset >= packet.payload.size())
    {
        return std::nullopt;
    }

    return packet.payload[offset];
}

[[nodiscard]] inline std::optional<std::uint32_t> ReadUInt32(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || sizeof(std::uint32_t) > packet.payload.size() - offset)
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(packet.payload[offset]) | (static_cast<std::uint32_t>(packet.payload[offset + 1]) << 8) | (static_cast<std::uint32_t>(packet.payload[offset + 2]) << 16) | (static_cast<std::uint32_t>(packet.payload[offset + 3]) << 24);
}

[[nodiscard]] inline std::optional<std::uint64_t> ReadUInt64(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset)
{
    if (offset > packet.payload.size() || sizeof(std::uint64_t) > packet.payload.size() - offset)
    {
        return std::nullopt;
    }

    std::uint64_t value = 0;
    for (std::size_t index = 0; index < sizeof(std::uint64_t); ++index)
    {
        value |= static_cast<std::uint64_t>(packet.payload[offset + index]) << (8 * index);
    }

    return value;
}

} // namespace bahamut::protocol::diagnostics
