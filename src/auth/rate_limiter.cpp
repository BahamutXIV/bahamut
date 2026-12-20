#include "auth/rate_limiter.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace bahamut::auth
{

FixedWindowRateLimiter::FixedWindowRateLimiter(
    std::uint32_t        maxAttempts,
    std::chrono::seconds window)
: maxAttempts_(maxAttempts)
, window_(window)
{
}

RateLimitDecision FixedWindowRateLimiter::CheckAndConsume(
    std::string_view bucketKey,
    SteadyTimePoint  now)
{
    std::lock_guard<std::mutex> lock(mutex_);

    auto it = buckets_.find(bucketKey);
    if (it == buckets_.end())
    {
        if (buckets_.size() >= kMaxEntries)
        {
            PruneExpired(now);
            if (buckets_.size() >= kMaxEntries)
            {
                return { RateLimitStatus::CapacityReached, std::chrono::seconds(0) };
            }
        }

        BucketState fresh;
        fresh.count       = 1;
        fresh.windowStart = now;
        buckets_.emplace(std::string(bucketKey), fresh);
        return { RateLimitStatus::Allowed, std::chrono::seconds(0) };
    }

    BucketState&          state     = it->second;
    const SteadyTimePoint windowEnd = state.windowStart + window_;
    if (now >= windowEnd)
    {
        state.count       = 1;
        state.windowStart = now;
        return { RateLimitStatus::Allowed, std::chrono::seconds(0) };
    }

    if (state.count < maxAttempts_)
    {
        state.count += 1;
        return { RateLimitStatus::Allowed, std::chrono::seconds(0) };
    }

    // Already at the cap inside the window. Compute remaining seconds
    // until the window closes; ceil to at least one second so a Retry-After
    // header tells the caller to back off for some non-zero duration.
    const auto                 remaining = std::chrono::duration_cast<std::chrono::seconds>(windowEnd - now);
    const std::chrono::seconds retry     = remaining.count() <= 0 ? std::chrono::seconds(1) : remaining;
    return { RateLimitStatus::Limited, retry };
}

std::size_t FixedWindowRateLimiter::EntryCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return buckets_.size();
}

void FixedWindowRateLimiter::PruneExpired(SteadyTimePoint now)
{
    // Caller holds mutex_.
    std::erase_if(
        buckets_,
        [this, now](const auto& bucket)
        {
            return now >= bucket.second.windowStart + window_;
        });
}

} // namespace bahamut::auth
