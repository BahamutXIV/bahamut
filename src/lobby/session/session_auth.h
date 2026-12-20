#pragma once

#include "db/database.h"
#include "packets/c2s/0x0005_session.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{

inline constexpr std::uint32_t    kInvalidAccountId        = 0;
inline constexpr std::uint32_t    kDefaultLobbyAccountId   = 1;
inline constexpr std::string_view kDefaultLobbyAccountName = "FINAL FANTASY XIV";
// Same fixed 1.x lobby error text-id 13001 as kWorldUnavailableErrorCode in
// data/lobby_data_response.h, reused here for the expired-session message.
inline constexpr std::uint32_t    kExpiredSessionErrorCode = 13001;
inline constexpr std::string_view kExpiredSessionErrorMessage =
    "Your session has expired, please login again.";

enum class SessionLookupError
{
    None,
    MissingOrExpiredSession,
    QueryFailed
};

enum class SessionAcknowledgementError
{
    None,
    EmptySessionToken,
    MissingOrExpiredSession,
    QueryFailed
};

enum class SessionAcknowledgementAction
{
    None,
    SendAccountList,
    SendExpiredSessionError,
    ReportDatabaseFailure
};

struct SessionLookupResult
{
    SessionLookupError error = SessionLookupError::None;
    db::DbStatus       dbStatus;
    std::uint32_t      userId = kInvalidAccountId;

    [[nodiscard]] bool Succeeded() const;
};

// Resolves an account session id to its user id.
[[nodiscard]] SessionLookupResult GetUserIdFromSession(std::string_view sessionId);

struct LobbyAccountSummary
{
    std::uint32_t id = 0;
    std::string   name;
};

struct SessionAcknowledgementRequest
{
    std::uint64_t sequence = 0;
    std::string   session;
    std::string   version;
};

struct SessionAcknowledgementPlan
{
    SessionAcknowledgementAction     action = SessionAcknowledgementAction::None;
    SessionAcknowledgementError      error  = SessionAcknowledgementError::None;
    db::DbStatus                     dbStatus;
    std::uint64_t                    sequence      = 0;
    std::uint32_t                    currentUserId = kInvalidAccountId;
    std::string                      currentSessionToken;
    std::string                      clientVersion;
    std::uint32_t                    clientErrorCode = 0;
    std::string                      clientErrorMessage;
    std::vector<LobbyAccountSummary> accounts;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SessionAcknowledgementPlan PlanSessionAcknowledgement(
    const SessionAcknowledgementRequest& request);

[[nodiscard]] SessionAcknowledgementPlan PlanSessionAcknowledgement(
    const protocol::lobby::SessionPacket& packet);

} // namespace bahamut::lobby
