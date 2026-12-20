#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "harness/require.h"
#include "timer_resolution.h"

namespace
{

TEST_CASE("Raising timer resolution reports the platform result", "[common][timer-resolution]")
{
    const bool raised = bahamut::common::RaiseTimerResolution();
    bahamut::common::RestoreTimerResolution(raised);

#ifdef _WIN32
    BAHAMUT_REQUIRE(raised, "on Windows the 1ms timer resolution must raise");
#else
    BAHAMUT_REQUIRE(!raised, "off Windows RaiseTimerResolution must report no raise");
#endif
}

TEST_CASE("Timer resolution raise result is stable across balanced restore calls", "[common][timer-resolution]")
{
    bahamut::common::RestoreTimerResolution(false);

    const bool raised = bahamut::common::RaiseTimerResolution();
    bahamut::common::RestoreTimerResolution(raised);
    const bool raisedAgain = bahamut::common::RaiseTimerResolution();
    bahamut::common::RestoreTimerResolution(raisedAgain);

    BAHAMUT_REQUIRE(raised == raisedAgain, "the raise result must be stable across balanced calls");
}

} // namespace
