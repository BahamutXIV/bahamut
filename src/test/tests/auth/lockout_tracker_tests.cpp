#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

#include "auth/clock.h"
#include "auth/lockout_tracker.h"
#include "harness/require.h"

namespace
{

bahamut::auth::SteadyTimePoint BaseTime()
{
    using namespace std::chrono;
    constexpr std::int64_t kEpochSeconds = 1779046524LL;
    return steady_clock::time_point(seconds(kEpochSeconds));
}

TEST_CASE("Lockout tracker stays unlocked below the threshold", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    bahamut::auth::LockoutState state = tracker.IsLocked("alice", t0);

    BAHAMUT_REQUIRE(!state.locked, "two failures below threshold should not lock");
}

TEST_CASE("Lockout tracker locks at the threshold", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    bahamut::auth::LockoutState state = tracker.IsLocked("alice", t0);

    BAHAMUT_REQUIRE(state.locked, "reaching threshold should lock");
    BAHAMUT_REQUIRE(state.retryAfter.count() > 0, "locked state should report positive retryAfter");
}

TEST_CASE("Lockout tracker success clears the failure counter", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordSuccess("alice");
    tracker.RecordFailure("alice", t0);
    bahamut::auth::LockoutState state = tracker.IsLocked("alice", t0);

    BAHAMUT_REQUIRE(!state.locked, "success between failures should reset the count so threshold is not hit");
}

TEST_CASE("Lockout tracker admission reserves an entry and releases it when unused", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        2,
        std::chrono::seconds(60),
        std::chrono::seconds(300));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    BAHAMUT_REQUIRE(tracker.AdmitAttempt("alice", t0) == bahamut::auth::LockoutTracker::AdmissionResult::Admitted, "an available key should be admitted before credential verification");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 1, "admission should reserve a bounded tracker entry");

    tracker.ReleaseUnusedAdmission("alice");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "an unused admission should release its placeholder");

    BAHAMUT_REQUIRE(tracker.AdmitAttempt("alice", t0) == bahamut::auth::LockoutTracker::AdmissionResult::Admitted, "a released key should be admissible again");
    BAHAMUT_REQUIRE(tracker.RecordFailure("alice", t0), "a failed credential should be recorded against its reservation");

    tracker.RecordSuccess("alice");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "successful authentication should clear its reservation and failure state");
}

TEST_CASE("Lockout tracker lockout expires after the window", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(60));
    const bahamut::auth::SteadyTimePoint t0     = BaseTime();
    const bahamut::auth::SteadyTimePoint tAfter = t0 + std::chrono::seconds(61);

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);

    bahamut::auth::LockoutState during = tracker.IsLocked("alice", t0);
    bahamut::auth::LockoutState after  = tracker.IsLocked("alice", tAfter);

    BAHAMUT_REQUIRE(during.locked, "should be locked during the lockout window");
    BAHAMUT_REQUIRE(!after.locked, "should unlock after the lockout window expires");
}

TEST_CASE("Lockout tracker reset clears the lockout immediately", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.Reset("alice");
    bahamut::auth::LockoutState state = tracker.IsLocked("alice", t0);

    BAHAMUT_REQUIRE(!state.locked, "Reset should clear lockout immediately");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "Reset should remove the per-username entry");
}

TEST_CASE("Lockout tracker failures outside the failure window do not accumulate", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(60),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0         = BaseTime();
    const bahamut::auth::SteadyTimePoint tWindowEnd = t0 + std::chrono::seconds(61);

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", tWindowEnd);

    bahamut::auth::LockoutState state = tracker.IsLocked("alice", tWindowEnd);

    BAHAMUT_REQUIRE(!state.locked, "failures outside the failure-window should not accumulate toward lockout");
}

TEST_CASE("Lockout tracker with threshold one locks on the first failure", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        1,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    bahamut::auth::LockoutState state = tracker.IsLocked("alice", t0);

    BAHAMUT_REQUIRE(state.locked, "with threshold=1, the very first failure should lock immediately");
}

TEST_CASE("Lockout tracker keeps usernames independent", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        2,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);
    bahamut::auth::LockoutState alice = tracker.IsLocked("alice", t0);
    bahamut::auth::LockoutState bob   = tracker.IsLocked("bob", t0);

    BAHAMUT_REQUIRE(alice.locked, "alice should lock after threshold");
    BAHAMUT_REQUIRE(!bob.locked, "bob should not be locked (independent username)");
}

std::string NumberedUsername(std::size_t index)
{
    const std::string suffix = std::to_string(index);
    return "user-" + std::string(4 - suffix.size(), '0') + suffix;
}

TEST_CASE("Lockout tracker capacity bounds entries and recovers after expiry", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        1,
        std::chrono::seconds(60),
        std::chrono::seconds(300));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    for (std::size_t i = 0; i < bahamut::auth::LockoutTracker::kMaxEntries; ++i)
    {
        if (!tracker.RecordFailure(NumberedUsername(i), t0))
        {
            BAHAMUT_REQUIRE(false, "a live key should be recorded below the hard cap");
        }
    }

    BAHAMUT_REQUIRE(tracker.EntryCount() == bahamut::auth::LockoutTracker::kMaxEntries, "username flood should fill the entry map to its hard cap");
    BAHAMUT_REQUIRE(tracker.AdmitAttempt("overflow-0", t0) == bahamut::auth::LockoutTracker::AdmissionResult::CapacityReached, "a new key must fail admission when no expired state can be reclaimed");
    BAHAMUT_REQUIRE(tracker.AdmitAttempt(NumberedUsername(0), t0) == bahamut::auth::LockoutTracker::AdmissionResult::Admitted, "an existing identity must remain admissible while the tracker is full");
    BAHAMUT_REQUIRE(tracker.IsLocked(NumberedUsername(0), t0).locked, "saturation must preserve the existing active lockout");

    tracker.RecordSuccess(NumberedUsername(1));
    BAHAMUT_REQUIRE(tracker.RecordFailure(NumberedUsername(bahamut::auth::LockoutTracker::kMaxEntries), t0), "a success-cleared slot should be reusable");

    BAHAMUT_REQUIRE(tracker.AdmitAttempt("overflow-1", t0) == bahamut::auth::LockoutTracker::AdmissionResult::CapacityReached, "a refilled tracker should fail new admissions again");

    tracker.Reset(NumberedUsername(2));
    BAHAMUT_REQUIRE(tracker.RecordFailure(NumberedUsername(bahamut::auth::LockoutTracker::kMaxEntries + 1), t0), "a reset-cleared slot should be reusable");

    const bahamut::auth::SteadyTimePoint tAfter   = t0 + std::chrono::seconds(301);
    const auto                           recovery = tracker.AdmitAttempt("recovered", tAfter);

    BAHAMUT_REQUIRE(recovery == bahamut::auth::LockoutTracker::AdmissionResult::Admitted, "expired state should allow a new login attempt");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 1, "expiry recovery should reclaim every expired entry before admitting the new entry");
}

TEST_CASE("Lockout tracker IsLocked drops an expired entry", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(60),
        std::chrono::seconds(300));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    const bahamut::auth::LockoutState state =
        tracker.IsLocked("alice", t0 + std::chrono::seconds(61));

    BAHAMUT_REQUIRE(!state.locked, "an expired-window entry should read as unlocked");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "IsLocked should drop an entry whose lock and failure window have elapsed");
}

TEST_CASE("Lockout tracker username casing variants share one bucket", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("Alice", t0);
    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("ALICE", t0);

    BAHAMUT_REQUIRE(tracker.IsLocked("alice", t0).locked, "failures across casing variants should lock the account");
    BAHAMUT_REQUIRE(tracker.IsLocked("AlIcE", t0).locked, "an unseen casing variant should read the same lock");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 1, "casing variants should occupy a single entry");
}

TEST_CASE("Lockout tracker reset matches any username casing", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        2,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("alice", t0);
    tracker.RecordFailure("alice", t0);

    tracker.Reset("ALICE");

    BAHAMUT_REQUIRE(!tracker.IsLocked("alice", t0).locked, "Reset should clear the lockout regardless of casing");
    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "Reset should drop the entry regardless of casing");
}

TEST_CASE("Lockout tracker success clears failures recorded under another casing", "[auth][lockout-tracker]")
{
    bahamut::auth::LockoutTracker tracker(
        3,
        std::chrono::seconds(900),
        std::chrono::seconds(900));
    const bahamut::auth::SteadyTimePoint t0 = BaseTime();

    tracker.RecordFailure("Alice", t0);
    tracker.RecordSuccess("alice");

    BAHAMUT_REQUIRE(tracker.EntryCount() == 0, "a success should clear failures recorded under another casing");
}

} // namespace
