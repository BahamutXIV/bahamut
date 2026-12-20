#include "session/session_auth.h"

#include "auth/account_session_lookup.h"

#include <string>

namespace bahamut::lobby
{

bool SessionLookupResult::Succeeded() const
{
    return error == SessionLookupError::None && dbStatus.Succeeded() && userId != kInvalidAccountId;
}

bool SessionAcknowledgementPlan::Succeeded() const
{
    return action == SessionAcknowledgementAction::SendAccountList && error == SessionAcknowledgementError::None && currentUserId != kInvalidAccountId;
}

SessionLookupResult GetUserIdFromSession(std::string_view sessionId)
{
    const auth::AccountSessionLookupResult lookup = auth::LookupAccountIdFromSession(sessionId);
    switch (lookup.error)
    {
        case auth::AccountSessionQueryError::None:
            return { SessionLookupError::None, {}, lookup.accountId };
        case auth::AccountSessionQueryError::NotFound:
            return { SessionLookupError::MissingOrExpiredSession, {}, kInvalidAccountId };
        case auth::AccountSessionQueryError::QueryFailed:
            return { SessionLookupError::QueryFailed, lookup.dbStatus, kInvalidAccountId };
        case auth::AccountSessionQueryError::InvalidRow:
        case auth::AccountSessionQueryError::RandomSourceUnavailable:
            break;
    }

    return { SessionLookupError::QueryFailed,
             { db::DbError::QueryFailed, "session lookup returned invalid account_id" },
             kInvalidAccountId };
}

SessionAcknowledgementPlan PlanSessionAcknowledgement(
    const SessionAcknowledgementRequest& request)
{
    SessionAcknowledgementPlan plan;
    plan.sequence      = request.sequence;
    plan.clientVersion = request.version;

    if (request.session.empty())
    {
        plan.action             = SessionAcknowledgementAction::SendExpiredSessionError;
        plan.error              = SessionAcknowledgementError::EmptySessionToken;
        plan.clientErrorCode    = kExpiredSessionErrorCode;
        plan.clientErrorMessage = std::string(kExpiredSessionErrorMessage);
        return plan;
    }

    plan.currentSessionToken = request.session;

    SessionLookupResult lookup = GetUserIdFromSession(request.session);
    plan.dbStatus              = lookup.dbStatus;

    if (!lookup.dbStatus.Succeeded() || lookup.error == SessionLookupError::QueryFailed)
    {
        plan.action = SessionAcknowledgementAction::ReportDatabaseFailure;
        plan.error  = SessionAcknowledgementError::QueryFailed;
        return plan;
    }

    if (!lookup.Succeeded())
    {
        plan.action             = SessionAcknowledgementAction::SendExpiredSessionError;
        plan.error              = SessionAcknowledgementError::MissingOrExpiredSession;
        plan.clientErrorCode    = kExpiredSessionErrorCode;
        plan.clientErrorMessage = std::string(kExpiredSessionErrorMessage);
        return plan;
    }

    plan.action        = SessionAcknowledgementAction::SendAccountList;
    plan.currentUserId = lookup.userId;
    plan.accounts.push_back({ kDefaultLobbyAccountId, std::string(kDefaultLobbyAccountName) });
    return plan;
}

SessionAcknowledgementPlan PlanSessionAcknowledgement(
    const protocol::lobby::SessionPacket& packet)
{
    return PlanSessionAcknowledgement(
        SessionAcknowledgementRequest{ packet.sequence, packet.session, packet.version });
}

} // namespace bahamut::lobby
