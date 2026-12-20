#pragma once

#include "actor/character_state.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

// Server policy, not a binding of RequestDirector.requestId.
inline constexpr std::uint64_t kBehestCycleSeconds  = 30 * 60;
inline constexpr std::uint64_t kBehestEntrySeconds  = 3 * 60;
inline constexpr std::uint64_t kBehestBattleSeconds = 30 * 60;
// The client clock counts down this span, so its start is offset to end with the battle.
inline constexpr std::uint64_t kBehestClientClockSeconds = 20 * 60;
inline constexpr std::uint64_t kBehestRewardSeconds      = 5 * 60;
// Counted from registration and saved in the Behest timer slot.
inline constexpr std::uint64_t kBehestCooldownSeconds = 25 * 60;
// Sign-up for the next cycle opens this long before it starts.
inline constexpr std::uint64_t kBehestEarlySignupSeconds = 5 * 60;
inline constexpr std::uint8_t  kBehestMaxParticipants    = 32;
// A participant must deal this share of the spawned targets' total HP to be paid.
inline constexpr std::uint64_t kBehestContributionPercent = 5;
// The director UI publishes four aim rows.
inline constexpr std::size_t kBehestAimRows = 4;

enum class BehestPhase
{
    Entry,
    Battle,
    Reward,
    Closed
};

struct BehestEndResult
{
    bool rewarded     = false;
    bool returnFailed = false;
};

// Amounts the content script grants on one claim.
struct BehestReward
{
    std::uint32_t gil        = 0;
    std::uint32_t experience = 0;
};

struct BehestParticipant
{
    std::uint32_t sessionId       = 0;
    std::uint64_t generation      = 0;
    std::uint64_t worldGeneration = 0;
    bool          claimed         = false;
    bool          rewardHeld      = false;
    // The saved cooldown endpoint before this registration. A cancel restores it.
    std::uint32_t priorCooldown = 0;
};

// One target species of the run and its total count, as one aim row shows it.
struct BehestObjective
{
    std::uint32_t actorClassId = 0;
    std::uint8_t  count        = 0;
    std::uint8_t  selector     = 16;
};

struct BehestSite
{
    std::uint32_t                  wardenActorId = 0;
    std::uint32_t                  wardenClassId = 0;
    std::uint32_t                  zoneId        = 0;
    CharacterPosition              position;
    CharacterPosition              objectivePosition;
    std::uint32_t                  placeNameId       = 0;
    std::uint32_t                  returnAetheryteId = 0;
    std::uint8_t                   recommendedLevel  = 0;
    std::uint32_t                  achievementId     = 0;
    bool                           wideMarker        = false;
    std::array<std::uint32_t, 16>  requestTargets{};
    std::uint64_t                  contentGroupId = 0;
    std::uint64_t                  cycle          = 0;
    bool                           initialized    = false;
    BehestPhase                    phase          = BehestPhase::Entry;
    std::vector<BehestParticipant> participants;
    // Registered during the early window; they become the next cycle's roster.
    std::vector<BehestParticipant> earlyParticipants;
    // Consecutive cycles that ended without a completion, and whether this one completed.
    std::uint32_t unclearedCycles = 0;
    bool          cycleCompleted  = false;
    std::uint32_t ownerSessionId  = 0;
    std::uint64_t ownerGeneration = 0;
    std::uint32_t contentAreaId   = 0;
    std::uint32_t directorActorId = 0;
    std::uint64_t deadline        = 0;
    std::uint64_t startTime       = 0;
    // Frozen at the start; the reward scales with it.
    std::uint8_t                 startParticipants = 0;
    std::uint64_t                clearSeconds      = 0;
    std::uint8_t                 wave              = 0;
    std::vector<std::uint32_t>   targets;
    std::vector<BehestObjective> objectives;
    // Every target spawned this run with its objective index.
    std::vector<std::pair<std::uint32_t, std::uint8_t>> spawned;
    // Damage each participant actor dealt to the run's targets, against their total HP.
    std::unordered_map<std::uint32_t, std::uint64_t> damage;
    std::uint64_t                                    spawnedHp   = 0;
    bool                                             uiPublished = false;
    BehestPhase                                      uiPhase     = BehestPhase::Closed;
    std::uint8_t                                     uiWave      = 0;
    std::array<std::uint8_t, kBehestAimRows>         uiDead{};
    std::vector<std::uint32_t>                       uiMembers;
    // Set once Reward closes the presentation; later roster changes publish nothing.
    bool uiClosed = false;
    // The owner left inside a warden handler; the next map tick settles the encounter.
    bool ownerDeparturePending = false;
    // The completion warp point standing until the encounter is torn down.
    std::uint32_t warpActorId = 0;
};

// A completion credit not yet saved. It counts once its tier and camp progress landed.
struct PendingBehestCredit
{
    std::uint32_t characterId       = 0;
    std::uint32_t campAchievementId = 0;
    bool          counted           = false;
};

struct BehestVisit
{
    BehestPhase   phase             = BehestPhase::Closed;
    std::uint64_t cycle             = 0;
    std::uint64_t secondsRemaining  = 0;
    std::uint64_t nextRemaining     = 0;
    std::uint32_t participants      = 0;
    std::uint32_t placeNameId       = 0;
    std::uint32_t returnAetheryteId = 0;
    std::uint32_t wardenClassId     = 0;
    std::uint8_t  recommendedLevel  = 0;
    std::uint8_t  siteLevel         = 0;
    std::uint16_t level             = 0;
    std::uint8_t  startParticipants = 0;
    std::uint64_t clearSeconds      = 0;
    std::uint32_t uncleared         = 0;
    bool          valid             = false;
    bool          cooldown          = false;
    bool          full              = false;
    bool          registered        = false;
    bool          earlyRegistered   = false;
    bool          early             = false;
    bool          eligible          = false;
    bool          reward            = false;
};

} // namespace bahamut::map
