#pragma once

#include <cstdint>

namespace bahamut::world
{

inline constexpr std::uint64_t kWorldGroupIdHighBit = 0x8000000000000000ULL;

class WorldGroupIdAllocator
{
public:
    [[nodiscard]] std::uint64_t Allocate()
    {
        return kWorldGroupIdHighBit | nextGroupIndex_++;
    }

private:
    std::uint64_t nextGroupIndex_ = 1;
};

} // namespace bahamut::world
