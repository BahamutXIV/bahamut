#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string_view>

#include "harness/require.h"
#include "scheduler.h"

namespace
{

using namespace std::chrono_literals;

void Pump(bahamut::common::Scheduler& scheduler, const std::chrono::milliseconds window)
{
    scheduler.MainContext().run_for(window);
}

TEST_CASE("Scheduler interval repeats until its token stops it", "[common][scheduler]")
{
    bahamut::common::Scheduler scheduler;

    int count = 0;

    bahamut::common::Scheduler::Token token =
        scheduler.IntervalOnMainThread(5ms, [&count]()
                                       {
                                           ++count;
                                       });

    Pump(scheduler, 120ms);
    BAHAMUT_REQUIRE(count >= 2, "a 5ms interval must fire repeatedly within 120ms");

    token.Stop();

    const int afterStop = count;
    Pump(scheduler, 120ms);

    BAHAMUT_REQUIRE(count == afterStop, "an interval must not fire after its token stops");
}

TEST_CASE("Scheduler token cancels on destruction", "[common][scheduler]")
{
    bahamut::common::Scheduler scheduler;

    int count = 0;

    {
        bahamut::common::Scheduler::Token token =
            scheduler.IntervalOnMainThread(5ms, [&count]()
                                           {
                                               ++count;
                                           });
        Pump(scheduler, 120ms);
    }

    BAHAMUT_REQUIRE(count >= 2, "a 5ms interval must fire repeatedly while its token lives");

    const int afterScope = count;
    Pump(scheduler, 120ms);

    BAHAMUT_REQUIRE(count == afterScope, "an interval must not fire after its token is destroyed");
}

TEST_CASE("Scheduler token move assignment cancels the previous token", "[common][scheduler]")
{
    bahamut::common::Scheduler scheduler;

    int first  = 0;
    int second = 0;

    bahamut::common::Scheduler::Token token =
        scheduler.IntervalOnMainThread(5ms, [&first]()
                                       {
                                           ++first;
                                       });
    Pump(scheduler, 120ms);

    token = scheduler.IntervalOnMainThread(5ms, [&second]()
                                           {
                                               ++second;
                                           });

    const int firstAfterReplace = first;
    Pump(scheduler, 120ms);

    BAHAMUT_REQUIRE(first == firstAfterReplace, "move-assigning a token must cancel the task it replaces");
    BAHAMUT_REQUIRE(second >= 2, "the replacement task must run");
}

TEST_CASE("Scheduler stopping from a task ends the run loop", "[common][scheduler]")
{
    bahamut::common::Scheduler scheduler;

    int count = 0;

    bahamut::common::Scheduler::Token token =
        scheduler.IntervalOnMainThread(5ms, [&scheduler, &count]()
                                       {
                                           if (++count >= 2)
                                           {
                                               scheduler.Stop();
                                           }
                                       });

    scheduler.Run();

    BAHAMUT_REQUIRE(count >= 2, "the interval must run before the stop request");
    BAHAMUT_REQUIRE(scheduler.CloseRequested(), "stopping the scheduler must report a close request");
}

} // namespace
