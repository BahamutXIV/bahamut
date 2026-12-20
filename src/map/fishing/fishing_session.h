#pragma once

#include "../gathering/gathering_point.h"
#include "../gathering/session_token.h"
#include "fishing_data.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>

namespace bahamut::map::fishing
{

inline constexpr std::chrono::seconds kFishingSessionTtl{ 90 };
inline constexpr int                  kMaximumWaits = 5;
inline constexpr int                  kMaximumJigs  = 8;

enum class FishingAction
{
    SetDepth,
    Wait,
    Jig,
    Spear
};

struct FishingSessionStart
{
    std::uint64_t sessionId   = 0;
    std::uint32_t characterId = 0;
    FishingMode   mode        = FishingMode::Rod;
    FishingArea   area;
    FishingPool   pool;
    std::uint32_t sourceActorId   = 0;
    std::uint32_t sourceCommandId = 0;
    FishingStats  stats;
    double        baitBonus    = 0.0;
    int           maximumWaits = kMaximumWaits;
    int           maximumJigs  = kMaximumJigs;
};

// Directional result of a nonterminal jig, compared with the previous jig's distance.
enum class FishingJigGuidance
{
    None,
    Missed,
    Closer,
    Farther,
    SweetSpot
};

struct FishingActionInput
{
    FishingAction                   action      = FishingAction::Wait;
    double                          depthGauge  = 50.0;
    double                          outcomeRoll = 0.0;
    std::optional<FishingPoolEntry> candidate;
    int                             targetAngle = 50;
    int                             angle       = 50;
    int                             quantity    = 1;
    int                             quality     = 1;
    bool                            loseLure    = false;
    // Character stats at this step; a jig prices tolerance and damage from them, not the begin snapshot.
    std::optional<FishingStats> currentStats;
};

struct FishingStepResult
{
    gathering::StepError                error     = gathering::StepError::None;
    std::uint64_t                       sessionId = 0;
    gathering::StepToken                consumedToken;
    std::optional<gathering::StepToken> nextToken;
    std::optional<gathering::StepToken> awardToken;
    FishingMode                         mode        = FishingMode::Rod;
    FishingPhase                        phase       = FishingPhase::Invalid;
    std::uint8_t                        depth       = 5;
    int                                 fishHp      = 0;
    int                                 waits       = 0;
    int                                 jigs        = 0;
    bool                                terminal    = false;
    bool                                success     = false;
    bool                                bitten      = false;
    bool                                cancelled   = false;
    bool                                rewardReady = false;
    bool                                depleted    = false;
    bool                                loseLure    = false;
    FishingJigGuidance                  jigGuidance = FishingJigGuidance::None;
    std::uint32_t                       itemId      = 0;
    int                                 quantity    = 0;
    int                                 quality     = 1;
    std::optional<gathering::StepToken> depletionToken;
};

class FishingSession
{
public:
    [[nodiscard]] static std::optional<FishingSession> Begin(
        const FishingSessionStart&          start,
        gathering::SessionClock::time_point now = gathering::SessionClock::now())
    {
        const std::uint32_t areaPool      = start.area.PoolIdForMode(start.mode);
        const bool          validMode     = start.mode == FishingMode::Rod || start.mode == FishingMode::Spearfishing;
        const bool          validPoolType = start.mode == FishingMode::Rod
                                                ? start.pool.gatheringType == "fishing"
                                                : start.pool.gatheringType == "spearfishing";
        const bool          validCommand  = start.mode == FishingMode::Rod
                                                ? gathering::kCommandFish == start.sourceCommandId
                                                : gathering::kCommandSpearfish == start.sourceCommandId;
        if (start.sessionId == 0 || start.characterId == 0 || start.sourceActorId == 0 || !validMode ||
            !validCommand || !validPoolType ||
            start.area.id == 0 || start.pool.id == 0 || areaPool != start.pool.id ||
            start.area.placeId != start.pool.placeId || start.pool.grade == 0 ||
            !std::isfinite(start.baitBonus) || start.maximumWaits < 1 || start.maximumJigs < 1)
        {
            return std::nullopt;
        }
        return FishingSession(start, now + kFishingSessionTtl);
    }

    [[nodiscard]] gathering::StepToken CurrentToken() const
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

    [[nodiscard]] std::uint32_t SourceActorId() const
    {
        return tokenState_.SourceActorId();
    }

    [[nodiscard]] FishingPhase Phase() const
    {
        return phase_;
    }

    [[nodiscard]] int FishHp() const
    {
        return fishHp_;
    }

    [[nodiscard]] FishingStepResult Advance(
        gathering::StepToken                token,
        std::uint32_t                       sourceActorId,
        const FishingActionInput&           input,
        gathering::SessionClock::time_point now = gathering::SessionClock::now())
    {
        FishingStepResult result = Snapshot();
        result.error             = ValidateInput(input);
        if (result.error != gathering::StepError::None)
        {
            return result;
        }
        result.error = tokenState_.Consume(token, sourceActorId, now);
        if (result.error != gathering::StepError::None)
        {
            if (result.error == gathering::StepError::Expired)
            {
                phase_ = FishingPhase::Expired;
            }
            result.phase    = phase_;
            result.terminal = tokenState_.IsTerminal();
            return result;
        }
        result.consumedToken = token;

        switch (input.action)
        {
            case FishingAction::SetDepth:
                SetDepth(input, result);
                break;
            case FishingAction::Wait:
                Wait(input, result);
                break;
            case FishingAction::Jig:
                Jig(input, result);
                break;
            case FishingAction::Spear:
                Spear(input, result);
                break;
        }

        if (!tokenState_.IsTerminal())
        {
            result.nextToken = tokenState_.IssueNext();
            if (tokenState_.IsTerminal())
            {
                phase_ = FishingPhase::Failed;
            }
        }
        result.phase    = phase_;
        result.terminal = tokenState_.IsTerminal();
        result.fishHp   = fishHp_;
        result.waits    = waitCount_;
        result.jigs     = jigCount_;
        return result;
    }

    [[nodiscard]] FishingStepResult Cancel(
        gathering::StepToken                token,
        std::uint32_t                       sourceActorId,
        gathering::SessionClock::time_point now = gathering::SessionClock::now())
    {
        FishingStepResult result = Snapshot();
        result.error             = tokenState_.Consume(token, sourceActorId, now);
        if (result.error != gathering::StepError::None)
        {
            if (result.error == gathering::StepError::Expired)
            {
                phase_ = FishingPhase::Expired;
            }
            result.phase    = phase_;
            result.terminal = tokenState_.IsTerminal();
            return result;
        }
        result.consumedToken = token;
        phase_               = FishingPhase::Cancelled;
        tokenState_.Finish();
        result.phase     = phase_;
        result.terminal  = true;
        result.cancelled = true;
        return result;
    }

private:
    FishingSession(const FishingSessionStart& start, gathering::SessionClock::time_point expiresAt)
    : tokenState_(start.sessionId, start.sourceActorId, expiresAt)
    , characterId_(start.characterId)
    , mode_(start.mode)
    , area_(start.area)
    , pool_(start.pool)
    , stats_(start.stats)
    , baitBonus_(start.baitBonus)
    , depth_(5)
    , maximumWaits_(start.maximumWaits)
    , maximumJigs_(start.maximumJigs)
    , phase_(start.mode == FishingMode::Rod ? FishingPhase::Depth : FishingPhase::Spear)
    {
    }

    [[nodiscard]] gathering::StepError ValidateInput(const FishingActionInput& input) const
    {
        if (tokenState_.IsTerminal())
        {
            return gathering::StepError::Terminal;
        }
        if (!std::isfinite(input.depthGauge) || !std::isfinite(input.outcomeRoll) ||
            input.outcomeRoll < 0.0 || input.outcomeRoll >= 1.0)
        {
            return gathering::StepError::InvalidAction;
        }
        switch (input.action)
        {
            case FishingAction::SetDepth:
                return phase_ == FishingPhase::Depth ? gathering::StepError::None : gathering::StepError::InvalidAction;
            case FishingAction::Wait:
                if ((phase_ != FishingPhase::Waiting &&
                     !(phase_ == FishingPhase::Jig && jigCount_ == 0)) ||
                    mode_ != FishingMode::Rod)
                {
                    return gathering::StepError::InvalidAction;
                }
                if (input.candidate && !ValidCandidate(*input.candidate))
                {
                    return gathering::StepError::InvalidAction;
                }
                return gathering::StepError::None;
            case FishingAction::Jig:
                if (phase_ != FishingPhase::Jig || input.angle < 0 || input.angle > 100 ||
                    input.quantity < 1 || input.quantity > 99 || input.quality < 1 || input.quality > 4)
                {
                    return gathering::StepError::InvalidAction;
                }
                return gathering::StepError::None;
            case FishingAction::Spear:
                if (phase_ != FishingPhase::Spear || mode_ != FishingMode::Spearfishing ||
                    !input.candidate || !ValidCandidate(*input.candidate) || input.quantity < 1 ||
                    input.quantity > 99 || input.quality < 1 || input.quality > 4)
                {
                    return gathering::StepError::InvalidAction;
                }
                return gathering::StepError::None;
        }
        return gathering::StepError::InvalidAction;
    }

    [[nodiscard]] bool ValidCandidate(const FishingPoolEntry& entry) const
    {
        return entry.itemId != 0 && entry.poolId == pool_.id &&
               stats_.rank >= entry.minRank &&
               (mode_ == FishingMode::Spearfishing || (depth_ >= entry.minDepth && depth_ <= entry.maxDepth)) &&
               entry.weight > 0;
    }

    void SetDepth(const FishingActionInput& input, FishingStepResult& result)
    {
        depth_       = static_cast<std::uint8_t>(QuantizeDepth(input.depthGauge));
        phase_       = FishingPhase::Waiting;
        result.depth = depth_;
    }

    void Wait(const FishingActionInput& input, FishingStepResult& result)
    {
        ++waitCount_;
        const double chance = BiteChance(stats_, pool_.grade, baitBonus_);
        if (input.candidate && input.outcomeRoll < chance)
        {
            // A further biting Wait keeps the fish already hooked; only a no-bite clears it.
            if (selectedFish_.itemId == 0)
            {
                selectedFish_ = *input.candidate;
                targetAngle_  = std::clamp(input.targetAngle, 0, 100);
                fishHp_       = InitialFishHp(stats_.rank, selectedFish_.difficulty, pool_.grade);
            }
            phase_        = FishingPhase::Jig;
            result.bitten = true;
        }
        else
        {
            selectedFish_ = {};
            fishHp_       = 0;
            phase_        = FishingPhase::Waiting;
            if (waitCount_ >= maximumWaits_)
            {
                phase_          = FishingPhase::Failed;
                result.loseLure = input.loseLure;
                tokenState_.Finish();
            }
        }
        result.depth = depth_;
    }

    void Jig(const FishingActionInput& input, FishingStepResult& result)
    {
        ++jigCount_;
        const FishingStats& stats     = input.currentStats ? *input.currentStats : stats_;
        const int           distance  = std::abs(input.angle - targetAngle_);
        const int           tolerance = JigTolerance(stats, stats.rank, selectedFish_.difficulty);
        const int           damage    = JigDamage(stats, distance, tolerance);
        fishHp_                       = std::max(0, fishHp_ - damage);
        if (distance <= tolerance)
        {
            result.jigGuidance = FishingJigGuidance::SweetSpot;
        }
        else if (lastDistance_ >= 0 && distance != lastDistance_)
        {
            result.jigGuidance = distance < lastDistance_ ? FishingJigGuidance::Closer : FishingJigGuidance::Farther;
        }
        else
        {
            result.jigGuidance = damage > 0 ? FishingJigGuidance::None : FishingJigGuidance::Missed;
        }
        lastDistance_ = distance;
        if (fishHp_ == 0)
        {
            phase_ = FishingPhase::Caught;
            tokenState_.Finish();
            result.rewardReady    = true;
            result.awardToken     = result.consumedToken;
            result.depleted       = true;
            result.depletionToken = result.consumedToken;
            result.itemId         = selectedFish_.itemId;
            result.quantity       = input.quantity;
            result.quality        = input.quality;
            result.success        = true;
            result.loseLure       = input.loseLure;
        }
        else if (jigCount_ >= maximumJigs_)
        {
            phase_ = FishingPhase::Failed;
            tokenState_.Finish();
            result.loseLure = input.loseLure;
        }
    }

    void Spear(const FishingActionInput& input, FishingStepResult& result)
    {
        const FishingPoolEntry& candidate = *input.candidate;
        const double            chance    = SpearfishingSuccessChance(stats_, candidate.difficulty);
        phase_                            = input.outcomeRoll < chance ? FishingPhase::Caught : FishingPhase::Failed;
        tokenState_.Finish();
        // Every completed spear attempt spends the point, whether or not it caught.
        result.depleted       = true;
        result.depletionToken = result.consumedToken;
        if (phase_ == FishingPhase::Caught)
        {
            result.rewardReady = true;
            result.awardToken  = result.consumedToken;
            result.itemId      = candidate.itemId;
            result.quantity    = input.quantity;
            result.quality     = input.quality;
            result.success     = true;
        }
        result.loseLure = phase_ == FishingPhase::Failed && input.loseLure;
    }

    [[nodiscard]] FishingStepResult Snapshot() const
    {
        FishingStepResult result;
        result.sessionId = tokenState_.Current().sessionId;
        result.mode      = mode_;
        result.phase     = phase_;
        result.depth     = depth_;
        result.fishHp    = fishHp_;
        result.waits     = waitCount_;
        result.jigs      = jigCount_;
        result.terminal  = tokenState_.IsTerminal();
        return result;
    }

    gathering::StepTokenState tokenState_;
    std::uint32_t             characterId_ = 0;
    FishingMode               mode_        = FishingMode::Rod;
    FishingArea               area_;
    FishingPool               pool_;
    FishingStats              stats_;
    double                    baitBonus_    = 0.0;
    std::uint8_t              depth_        = 5;
    int                       maximumWaits_ = kMaximumWaits;
    int                       maximumJigs_  = kMaximumJigs;
    FishingPhase              phase_        = FishingPhase::Invalid;
    int                       waitCount_    = 0;
    int                       jigCount_     = 0;
    FishingPoolEntry          selectedFish_;
    int                       targetAngle_  = 50;
    int                       lastDistance_ = -1;
    int                       fishHp_       = 0;
};

} // namespace bahamut::map::fishing
