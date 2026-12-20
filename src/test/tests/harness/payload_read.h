#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

// Unchecked little-endian reads; the caller guarantees the payload is long enough.
inline std::uint16_t ReadUInt16At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint16_t>(payload[offset]) | static_cast<std::uint16_t>(payload[offset + 1] << 8);
}

inline std::uint32_t ReadUInt32At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint32_t>(payload[offset]) | (static_cast<std::uint32_t>(payload[offset + 1]) << 8) | (static_cast<std::uint32_t>(payload[offset + 2]) << 16) | (static_cast<std::uint32_t>(payload[offset + 3]) << 24);
}
