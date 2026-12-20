#pragma once

#include "auth/clock.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace bahamut::auth
{

enum class RateLimitStatus
{
    Allowed,
    Limited,
    CapacityReached,
};

struct RateLimitDecision
{
    RateLimitStatus      status = RateLimitStatus::Allowed;
    std::chrono::seconds retryAfter{ 0 };
};

class FixedWindowRateLimiter
{
public:
    FixedWindowRateLimiter(std::uint32_t maxAttempts, std::chrono::seconds window);

    [[nodiscard]] RateLimitDecision CheckAndConsume(
        std::string_view bucketKey,
        SteadyTimePoint  now);

    // For tests: how many entries are currently tracked.
    [[nodiscard]] std::size_t EntryCount() const;

    // A new key at capacity triggers an expired-entry sweep, then fails
    // admission if the map is still full. Existing keys remain enforceable.
    static constexpr std::size_t kMaxEntries = 4096;

private:
    void PruneExpired(SteadyTimePoint now);

    struct BucketState
    {
        std::uint32_t   count = 0;
        SteadyTimePoint windowStart{};
    };

    std::uint32_t                                   maxAttempts_;
    std::chrono::seconds                            window_;
    mutable std::mutex                              mutex_;
    std::map<std::string, BucketState, std::less<>> buckets_;
};

} // namespace bahamut::auth
