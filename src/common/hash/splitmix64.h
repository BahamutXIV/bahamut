#pragma once

#include <cstdint>

namespace bahamut::hash
{

// SplitMix64 finalizer: a fixed, platform-independent mix for seeded draws.
[[nodiscard]] inline std::uint64_t SplitMix64(std::uint64_t value) noexcept
{
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

} // namespace bahamut::hash
