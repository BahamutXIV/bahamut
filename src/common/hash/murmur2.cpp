#include "hash/murmur2.h"

#include <cstddef>
#include <vector>

namespace bahamut::hash
{

std::uint32_t MurmurHash2(std::string_view key, std::uint32_t seed)
{
    constexpr std::uint32_t kMix    = 0x5BD1E995;
    constexpr int           kRotate = 24;

    std::vector<std::uint8_t> data(key.begin(), key.end());
    std::size_t               remaining = data.size();
    std::uint32_t             hash      = seed ^ static_cast<std::uint32_t>(remaining);

    std::ptrdiff_t dataIndex = static_cast<std::ptrdiff_t>(remaining) - 4;
    while (remaining >= 4)
    {
        hash *= kMix;

        std::size_t   index = static_cast<std::size_t>(dataIndex);
        std::uint32_t littleEndian =
            static_cast<std::uint32_t>(data[index]) | (static_cast<std::uint32_t>(data[index + 1]) << 8) | (static_cast<std::uint32_t>(data[index + 2]) << 16) | (static_cast<std::uint32_t>(data[index + 3]) << 24);

        std::uint32_t value =
            ((littleEndian >> 24) & 0xFF) | ((littleEndian << 8) & 0xFF0000) | ((littleEndian >> 8) & 0xFF00) | ((littleEndian << 24) & 0xFF000000);

        value *= kMix;
        value ^= value >> kRotate;
        value *= kMix;

        hash ^= value;
        dataIndex -= 4;
        remaining -= 4;
    }

    switch (remaining)
    {
        case 3:
            hash ^= static_cast<std::uint32_t>(data[0]) << 16;
            [[fallthrough]];
        case 2:
            hash ^= static_cast<std::uint32_t>(data[remaining - 2]) << 8;
            [[fallthrough]];
        case 1:
            hash ^= data[remaining - 1];
            hash *= kMix;
            break;
        default:
            break;
    }

    hash ^= hash >> 13;
    hash *= kMix;
    hash ^= hash >> 15;
    return hash;
}

} // namespace bahamut::hash
