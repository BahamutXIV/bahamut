#include "auth/lockout_tracker.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace bahamut::auth
{

LockoutTracker::LockoutTracker(
    std::uint32_t        failureThreshold,
    std::chrono::seconds failureWindow,
    std::chrono::seconds lockoutDuration)
: failureThreshold_(failureThreshold)
, failureWindow_(failureWindow)
, lockoutDuration_(lockoutDuration)
{
}

std::string LockoutTracker::CanonicalKey(std::string_view username)
{
    std::string key(username);
    for (char& c : key)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }

    return key;
}

LockoutTracker::AdmissionResult LockoutTracker::AdmitAttempt(std::string_view username, SteadyTimePoint now)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);

    auto it = entries_.find(key);
    if (it == entries_.end())
    {
        if (entries_.size() >= kMaxEntries)
        {
            PruneExpired(now);
            if (entries_.size() >= kMaxEntries)
            {
                return AdmissionResult::CapacityReached;
            }
        }

        Entry fresh;
        fresh.failureWindowStart = now;
        entries_.emplace(key, fresh);
        return AdmissionResult::Admitted;
    }

    return AdmissionResult::Admitted;
}

bool LockoutTracker::RecordFailure(std::string_view username, SteadyTimePoint now)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);

    auto it = entries_.find(key);
    if (it == entries_.end())
    {
        if (entries_.size() >= kMaxEntries)
        {
            PruneExpired(now);
            if (entries_.size() >= kMaxEntries)
            {
                return false;
            }
        }

        Entry fresh;
        fresh.failureCount       = 1;
        fresh.failureWindowStart = now;
        if (fresh.failureCount >= failureThreshold_)
        {
            fresh.lockedUntil = now + lockoutDuration_;
        }
        entries_.emplace(key, fresh);
        return true;
    }

    Entry&                entry     = it->second;
    const SteadyTimePoint windowEnd = entry.failureWindowStart + failureWindow_;
    if (now >= windowEnd)
    {
        entry.failureCount       = 1;
        entry.failureWindowStart = now;
        entry.lockedUntil        = SteadyTimePoint{};
        if (entry.failureCount >= failureThreshold_)
        {
            entry.lockedUntil = now + lockoutDuration_;
        }
        return true;
    }

    entry.failureCount += 1;
    if (entry.failureCount >= failureThreshold_)
    {
        entry.lockedUntil = now + lockoutDuration_;
    }
    return true;
}

void LockoutTracker::RecordSuccess(std::string_view username)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);
    entries_.erase(key);
}

void LockoutTracker::ReleaseUnusedAdmission(std::string_view username)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);
    auto                        it = entries_.find(key);
    if (it != entries_.end() && it->second.failureCount == 0)
    {
        entries_.erase(it);
    }
}

LockoutState LockoutTracker::IsLocked(std::string_view username, SteadyTimePoint now)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);
    auto                        it = entries_.find(key);
    if (it == entries_.end())
    {
        return { false, std::chrono::seconds(0) };
    }

    Entry& entry = it->second;
    if (entry.lockedUntil <= now)
    {
        // Not locked. If the failure window has also elapsed the entry is dead
        // weight, so drop it rather than let a never-revisited username linger.
        if (now >= entry.failureWindowStart + failureWindow_)
        {
            entries_.erase(it);
        }
        return { false, std::chrono::seconds(0) };
    }

    const auto                 remaining = std::chrono::duration_cast<std::chrono::seconds>(entry.lockedUntil - now);
    const std::chrono::seconds retry     = remaining.count() <= 0 ? std::chrono::seconds(1) : remaining;
    return { true, retry };
}

void LockoutTracker::Reset(std::string_view username)
{
    const std::string key = CanonicalKey(username);

    std::lock_guard<std::mutex> lock(mutex_);
    entries_.erase(key);
}

std::size_t LockoutTracker::EntryCount() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

void LockoutTracker::PruneExpired(SteadyTimePoint now)
{
    // Caller holds mutex_.
    std::erase_if(
        entries_,
        [this, now](const auto& item)
        {
            const Entry& entry        = item.second;
            const bool   locked       = entry.lockedUntil > now;
            const bool   windowActive = now < entry.failureWindowStart + failureWindow_;
            return !locked && !windowActive;
        });
}

} // namespace bahamut::auth
