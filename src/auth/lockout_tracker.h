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

struct LockoutState
{
    bool                 locked = false;
    std::chrono::seconds retryAfter{ 0 };
};

class LockoutTracker
{
public:
    enum class AdmissionResult
    {
        Admitted,
        CapacityReached,
    };

    LockoutTracker(
        std::uint32_t        failureThreshold,
        std::chrono::seconds failureWindow,
        std::chrono::seconds lockoutDuration);

    [[nodiscard]] AdmissionResult AdmitAttempt(std::string_view username, SteadyTimePoint now);
    bool                          RecordFailure(std::string_view username, SteadyTimePoint now);
    void                          RecordSuccess(std::string_view username);
    void                          ReleaseUnusedAdmission(std::string_view username);
    [[nodiscard]] LockoutState    IsLocked(std::string_view username, SteadyTimePoint now);
    void                          Reset(std::string_view username);

    [[nodiscard]] std::size_t EntryCount() const;

    // A new key at capacity triggers an expired-entry sweep, then fails
    // admission if the map is still full. Existing keys and active lockouts stay.
    static constexpr std::size_t kMaxEntries = 4096;

private:
    // Usernames are matched case-insensitively by the accounts table
    // (utf8mb4_general_ci), so the entry map must key on the same identity or
    // casing variants of one account get independent failure budgets and an
    // administrative reset misses the bucket the failures landed in. The
    // registration charset is ASCII (validation.cpp), so ASCII lowering is an
    // exact stand-in for that collation over every username that can exist.
    [[nodiscard]] static std::string CanonicalKey(std::string_view username);

    void PruneExpired(SteadyTimePoint now);

    struct Entry
    {
        std::uint32_t   failureCount = 0;
        SteadyTimePoint failureWindowStart{};
        SteadyTimePoint lockedUntil{};
    };

    std::uint32_t                             failureThreshold_;
    std::chrono::seconds                      failureWindow_;
    std::chrono::seconds                      lockoutDuration_;
    mutable std::mutex                        mutex_;
    std::map<std::string, Entry, std::less<>> entries_;
};

} // namespace bahamut::auth
