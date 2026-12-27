#pragma once

#include "gathering_point.h"
#include "land_gathering.h"
#include "session_token.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map::gathering
{

inline constexpr std::chrono::seconds kGatheringSessionTtl{ 120 };

// Swings a fresh Quarry or Harvest point holds. Each command spends one, hit or miss.
inline constexpr int kSecondaryGatheringAttempts = 6;

struct LandAttemptOutcome
{
    bool          success    = false;
    std::uint32_t itemId     = 0;
    int           quantity   = 0;
    int           quality    = 1;
    int           nodeDamage = 0;
};

struct LandStepResult
{
    StepError                error     = StepError::None;
    std::uint64_t            sessionId = 0;
    StepToken                consumedToken;
    std::optional<StepToken> nextToken;
    std::optional<StepToken> awardToken;
    std::optional<StepToken> depletionToken;
    bool                     completedAttempt  = false;
    bool                     success           = false;
    bool                     terminal          = false;
    bool                     depleted          = false;
    bool                     cancelled         = false;
    std::uint32_t            itemId            = 0;
    int                      quantity          = 0;
    int                      quality           = 1;
    int                      nodeHp            = 0;
    int                      attemptsRemaining = 0;
};

// One logging swing: its hidden target angle and how far the last reading fell from it.
struct LogSwing
{
    int                   targetAngle = 0;
    std::optional<double> lastDistance;
};

class LandGatheringSession
{
public:
    [[nodiscard]] static std::optional<LandGatheringSession> Begin(
        std::uint64_t             sessionId,
        std::uint32_t             characterId,
        const GatheringPoint&     point,
        const LandGatheringPool&  pool,
        std::uint32_t             sourceActorId,
        const LandGatheringStats& stats,
        SessionClock::time_point  now               = SessionClock::now(),
        int                       secondaryAttempts = kSecondaryGatheringAttempts)
    {
        if (sessionId == 0 || characterId == 0 || sourceActorId == 0 ||
            point.id == 0 || point.itemPoolId != pool.id ||
            point.placeId != pool.placeId || point.commandId != pool.actionCommand ||
            stats.rank < std::max(point.minLevel, pool.minLevel) ||
            NormalizeGatheringType(point.gatheringType) != NormalizeGatheringType(pool.gatheringType) ||
            point.classId != GatheringClassForType(point.gatheringType) ||
            !CommandMatchesType(point.commandId, point.gatheringType) ||
            (!IsMainHandCommand(point.commandId) && !IsSecondaryCommand(point.commandId)))
        {
            return std::nullopt;
        }

        // A secondary command is one full-bar strike against the point's remaining attempts.
        const int  startHp    = LandStartingBar(stats);
        const bool secondary  = IsSecondaryCommand(point.commandId);
        const int  strikeCost = secondary ? startHp : LandStrikeCost(stats, point.grade);
        const int  attempts   = secondary ? std::clamp(secondaryAttempts, 1, kSecondaryGatheringAttempts)
                                          : (startHp + strikeCost - 1) / strikeCost;

        return LandGatheringSession(
            sessionId, characterId, point, pool.id, sourceActorId, attempts, startHp, strikeCost, now + kGatheringSessionTtl);
    }

    [[nodiscard]] StepToken CurrentToken() const
    {
        return tokenState_.Current();
    }

    [[nodiscard]] std::uint64_t SessionId() const
    {
        return tokenState_.Current().sessionId;
    }

    [[nodiscard]] std::uint32_t CharacterId() const
    {
        return characterId_;
    }

    [[nodiscard]] const GatheringPoint& Point() const
    {
        return point_;
    }

    [[nodiscard]] std::uint32_t PoolId() const
    {
        return poolId_;
    }

    [[nodiscard]] std::uint32_t SourceActorId() const
    {
        return tokenState_.SourceActorId();
    }

    [[nodiscard]] int AttemptsRemaining() const
    {
        return attemptsRemaining_;
    }

    [[nodiscard]] int NodeHp() const
    {
        return nodeHp_;
    }

    [[nodiscard]] int StrikeCost() const
    {
        return strikeCost_;
    }

    [[nodiscard]] bool IsTerminal() const
    {
        return tokenState_.IsTerminal();
    }

    // Empty until the first strike of a swing. A successful strike ends the swing.
    [[nodiscard]] std::optional<LogSwing>& Swing()
    {
        return swing_;
    }

    [[nodiscard]] LandStepResult Advance(
        StepToken                 token,
        std::uint32_t             sourceActorId,
        const LandAttemptOutcome& outcome,
        SessionClock::time_point  now = SessionClock::now())
    {
        LandStepResult result = Snapshot();
        result.error          = ValidateOutcome(outcome);
        if (result.error != StepError::None)
        {
            return result;
        }
        result.error = tokenState_.Consume(token, sourceActorId, now);
        if (result.error != StepError::None)
        {
            result.terminal = tokenState_.IsTerminal();
            return result;
        }

        result.consumedToken    = token;
        result.completedAttempt = true;
        result.success          = outcome.success;
        if (outcome.success)
        {
            result.itemId     = outcome.itemId;
            result.quantity   = outcome.quantity;
            result.quality    = outcome.quality;
            result.awardToken = token;
            swing_.reset();
        }

        --attemptsRemaining_;
        nodeHp_              = std::max(0, nodeHp_ - std::max(strikeCost_, outcome.nodeDamage));
        const bool secondary = IsSecondaryCommand(point_.commandId);
        const bool spent     = attemptsRemaining_ <= 0 || (!secondary && nodeHp_ <= 0);
        if (spent || secondary)
        {
            tokenState_.Finish();
            result.terminal = true;
            result.depleted = spent;
            if (spent)
            {
                result.depletionToken = token;
            }
        }
        else
        {
            result.nextToken = tokenState_.IssueNext();
            result.terminal  = tokenState_.IsTerminal();
        }
        result.nodeHp            = nodeHp_;
        result.attemptsRemaining = attemptsRemaining_;
        return result;
    }

    [[nodiscard]] LandStepResult Cancel(
        StepToken                token,
        std::uint32_t            sourceActorId,
        SessionClock::time_point now = SessionClock::now())
    {
        LandStepResult result = Snapshot();
        result.error          = tokenState_.Consume(token, sourceActorId, now);
        if (result.error != StepError::None)
        {
            result.terminal = tokenState_.IsTerminal();
            return result;
        }
        result.consumedToken = token;
        result.cancelled     = true;
        result.terminal      = true;
        tokenState_.Finish();
        return result;
    }

private:
    LandGatheringSession(
        std::uint64_t            sessionId,
        std::uint32_t            characterId,
        GatheringPoint           point,
        std::uint32_t            poolId,
        std::uint32_t            sourceActorId,
        int                      attemptsRemaining,
        int                      startHp,
        int                      strikeCost,
        SessionClock::time_point expiresAt)
    : tokenState_(sessionId, sourceActorId, expiresAt)
    , characterId_(characterId)
    , point_(std::move(point))
    , poolId_(poolId)
    , attemptsRemaining_(std::max(1, attemptsRemaining))
    , nodeHp_(std::max(1, startHp))
    , strikeCost_(std::max(1, strikeCost))
    {
    }

    [[nodiscard]] LandStepResult Snapshot() const
    {
        LandStepResult result;
        result.sessionId         = SessionId();
        result.nodeHp            = nodeHp_;
        result.attemptsRemaining = attemptsRemaining_;
        result.terminal          = tokenState_.IsTerminal();
        return result;
    }

    [[nodiscard]] static StepError ValidateOutcome(const LandAttemptOutcome& outcome)
    {
        if (outcome.nodeDamage < 0 || outcome.nodeDamage > 100)
        {
            return StepError::InvalidAction;
        }
        if (outcome.success)
        {
            if (outcome.itemId == 0 || outcome.quantity < 1 || outcome.quantity > 99 ||
                outcome.quality < 1 || outcome.quality > 4)
            {
                return StepError::InvalidAction;
            }
        }
        else if (outcome.itemId != 0 || outcome.quantity != 0)
        {
            return StepError::InvalidAction;
        }
        return StepError::None;
    }

    StepTokenState tokenState_;
    std::uint32_t  characterId_ = 0;
    GatheringPoint point_;
    std::uint32_t  poolId_            = 0;
    int            attemptsRemaining_ = 0;
    int            nodeHp_            = 100;
    int            strikeCost_        = 100;

    std::optional<LogSwing> swing_;
};

} // namespace bahamut::map::gathering
