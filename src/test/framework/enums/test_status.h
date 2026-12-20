#pragma once

#include <cstdint>

namespace bahamut::test
{

enum class TestStatus : std::uint8_t
{
    Passed,
    Failed,
    Skipped,
};

} // namespace bahamut::test
