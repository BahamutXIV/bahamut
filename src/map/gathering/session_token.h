#pragma once

#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>

namespace bahamut::map::gathering
{

using SessionClock = std::chrono::steady_clock;

struct StepToken
{
    std::uint64_t sessionId = 0;
    std::uint64_t sequence  = 0;

    friend bool operator==(const StepToken&, const StepToken&) = default;
};

enum class StepError
{
    None,
    InvalidToken,
    ActorMismatch,
    StaleToken,
    Expired,
    Terminal,
    InvalidAction
};

// A session accepts only its current token and source actor. Consuming a
// token makes it unusable before any action result can be exposed.
class StepTokenState
{
public:
    StepTokenState(
        std::uint64_t            sessionId,
        std::uint32_t            sourceActorId,
        SessionClock::time_point expiresAt)
    : sessionId_(sessionId)
    , sourceActorId_(sourceActorId)
    , expiresAt_(expiresAt)
    {
    }

    [[nodiscard]] StepToken Current() const
    {
        return { sessionId_, sequence_ };
    }

    [[nodiscard]] std::uint32_t SourceActorId() const
    {
        return sourceActorId_;
    }

    [[nodiscard]] SessionClock::time_point ExpiresAt() const
    {
        return expiresAt_;
    }

    [[nodiscard]] bool IsTerminal() const
    {
        return terminal_;
    }

    [[nodiscard]] bool IsExpired(SessionClock::time_point now) const
    {
        return now >= expiresAt_;
    }

    [[nodiscard]] StepError Consume(
        StepToken                token,
        std::uint32_t            sourceActorId,
        SessionClock::time_point now)
    {
        if (sessionId_ == 0 || sourceActorId_ == 0 || token.sessionId == 0 || token.sequence == 0)
        {
            return StepError::InvalidToken;
        }
        if (terminal_)
        {
            return expired_ ? StepError::Expired : StepError::Terminal;
        }
        if (now >= expiresAt_)
        {
            terminal_  = true;
            expired_   = true;
            tokenLive_ = false;
            return StepError::Expired;
        }
        if (sourceActorId != sourceActorId_)
        {
            return StepError::ActorMismatch;
        }
        if (!tokenLive_ || token != Current())
        {
            return StepError::StaleToken;
        }
        tokenLive_ = false;
        return StepError::None;
    }

    [[nodiscard]] std::optional<StepToken> IssueNext()
    {
        if (terminal_ || tokenLive_ || sequence_ == std::numeric_limits<std::uint64_t>::max())
        {
            terminal_ = true;
            return std::nullopt;
        }
        ++sequence_;
        tokenLive_ = true;
        return Current();
    }

    void Finish()
    {
        terminal_  = true;
        tokenLive_ = false;
    }

private:
    std::uint64_t            sessionId_     = 0;
    std::uint64_t            sequence_      = 1;
    std::uint32_t            sourceActorId_ = 0;
    SessionClock::time_point expiresAt_{};
    bool                     tokenLive_ = true;
    bool                     terminal_  = false;
    bool                     expired_   = false;
};

} // namespace bahamut::map::gathering
