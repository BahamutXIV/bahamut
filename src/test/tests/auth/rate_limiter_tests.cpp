#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include "auth/clock.h"
#include "auth/rate_limiter.h"
#include "harness/require.h"

namespace
{

bahamut::auth::SteadyTimePoint BaseTime()
{
    using namespace std::chrono;
    constexpr std::int64_t kEpochSeconds = 1779046524LL;
    return steady_clock::time_point(seconds(kEpochSeconds));
}

TEST_CASE("Rate limiter allows attempts up to the cap", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(3, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();

    bahamut::auth::RateLimitDecision d1 = limiter.CheckAndConsume("1.1.1.1", t0);
    bahamut::auth::RateLimitDecision d2 = limiter.CheckAndConsume("1.1.1.1", t0);
    bahamut::auth::RateLimitDecision d3 = limiter.CheckAndConsume("1.1.1.1", t0);

    BAHAMUT_REQUIRE(d1.status == bahamut::auth::RateLimitStatus::Allowed, "1st attempt should be allowed");
    BAHAMUT_REQUIRE(d2.status == bahamut::auth::RateLimitStatus::Allowed, "2nd attempt should be allowed");
    BAHAMUT_REQUIRE(d3.status == bahamut::auth::RateLimitStatus::Allowed, "3rd attempt at cap should be allowed");
}

TEST_CASE("Rate limiter rejects attempts above the cap", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(3, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();

    (void)limiter.CheckAndConsume("1.1.1.1", t0);
    (void)limiter.CheckAndConsume("1.1.1.1", t0);
    (void)limiter.CheckAndConsume("1.1.1.1", t0);
    bahamut::auth::RateLimitDecision d4 = limiter.CheckAndConsume("1.1.1.1", t0);

    BAHAMUT_REQUIRE(d4.status == bahamut::auth::RateLimitStatus::Limited, "4th attempt over cap should be denied");
    BAHAMUT_REQUIRE(d4.retryAfter.count() > 0, "denied attempt should return a positive retryAfter");
}

TEST_CASE("Rate limiter window resets after its duration", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(2, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();
    const bahamut::auth::SteadyTimePoint  t1 = t0 + std::chrono::seconds(61);

    (void)limiter.CheckAndConsume("k", t0);
    (void)limiter.CheckAndConsume("k", t0);
    bahamut::auth::RateLimitDecision d3a = limiter.CheckAndConsume("k", t0);
    bahamut::auth::RateLimitDecision d3b = limiter.CheckAndConsume("k", t1);

    BAHAMUT_REQUIRE(d3a.status == bahamut::auth::RateLimitStatus::Limited, "above cap at t0 should reject");
    BAHAMUT_REQUIRE(d3b.status == bahamut::auth::RateLimitStatus::Allowed, "first attempt after window reset should be allowed");
}

TEST_CASE("Rate limiter retry-after shrinks as time advances", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(1, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();

    (void)limiter.CheckAndConsume("k", t0);
    bahamut::auth::RateLimitDecision dEarly = limiter.CheckAndConsume("k", t0);
    bahamut::auth::RateLimitDecision dLate  = limiter.CheckAndConsume(
        "k",
        t0 + std::chrono::seconds(45));

    BAHAMUT_REQUIRE(dEarly.status == bahamut::auth::RateLimitStatus::Limited, "second attempt at t0 should reject");
    BAHAMUT_REQUIRE(dLate.status == bahamut::auth::RateLimitStatus::Limited, "still denied at t0+45s");
    BAHAMUT_REQUIRE(dEarly.retryAfter > dLate.retryAfter, "retryAfter should decrease as time advances inside the window");
}

TEST_CASE("Rate limiter keeps keys independent", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(1, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();

    bahamut::auth::RateLimitDecision a1 = limiter.CheckAndConsume("alpha", t0);
    bahamut::auth::RateLimitDecision b1 = limiter.CheckAndConsume("beta", t0);
    bahamut::auth::RateLimitDecision a2 = limiter.CheckAndConsume("alpha", t0);

    BAHAMUT_REQUIRE(a1.status == bahamut::auth::RateLimitStatus::Allowed, "alpha 1st should be allowed");
    BAHAMUT_REQUIRE(b1.status == bahamut::auth::RateLimitStatus::Allowed, "beta 1st should be allowed (independent key)");
    BAHAMUT_REQUIRE(a2.status == bahamut::auth::RateLimitStatus::Limited, "alpha 2nd should be denied (independent of beta)");
    BAHAMUT_REQUIRE(limiter.EntryCount() == 2, "two distinct keys should produce two entries");
}

TEST_CASE("Rate limiter at capacity rejects new keys and recovers after expiry", "[auth][rate-limiter]")
{
    bahamut::auth::FixedWindowRateLimiter limiter(1, std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint  t0 = BaseTime();

    for (std::size_t i = 0; i < bahamut::auth::FixedWindowRateLimiter::kMaxEntries + 20; ++i)
    {
        const auto result   = limiter.CheckAndConsume("flood-" + std::to_string(i), t0);
        const auto expected = i < bahamut::auth::FixedWindowRateLimiter::kMaxEntries
                                  ? bahamut::auth::RateLimitStatus::Allowed
                                  : bahamut::auth::RateLimitStatus::CapacityReached;
        BAHAMUT_REQUIRE(result.status == expected, "unique-key admission should stop at the hard entry cap");
    }

    BAHAMUT_REQUIRE(limiter.EntryCount() == bahamut::auth::FixedWindowRateLimiter::kMaxEntries, "unique-key flood must not grow the bucket map beyond its hard cap");

    const auto existing = limiter.CheckAndConsume("flood-0", t0);
    BAHAMUT_REQUIRE(existing.status == bahamut::auth::RateLimitStatus::Limited, "an existing key must retain its rate limit at capacity");
    BAHAMUT_REQUIRE(limiter.EntryCount() == bahamut::auth::FixedWindowRateLimiter::kMaxEntries, "enforcing an existing key must not evict any tracked bucket");

    const auto recovered = limiter.CheckAndConsume("late", t0 + std::chrono::seconds(61));

    BAHAMUT_REQUIRE(recovered.status == bahamut::auth::RateLimitStatus::Allowed, "a new key should recover admission after an expired bucket is reclaimed");
    BAHAMUT_REQUIRE(limiter.EntryCount() == 1, "recovery should reclaim every expired bucket before admitting the new bucket");
}

} // namespace
