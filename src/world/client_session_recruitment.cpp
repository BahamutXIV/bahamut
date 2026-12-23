#include "client_session.h"
#include "client_session_internal.h"

#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/game/s2c/0x0143_delete_group.h"
#include "protocol/game/s2c/0x01c5_recruiter_state.h"
#include "protocol/game/s2c/0x01c6_recruitment_acceptance_answer.h"
#include "route/character_zone.h"
#include "settings.h"

#include <cstdint>

namespace bahamut::world
{
namespace
{

inline constexpr std::uint16_t kRecruitmentJoinContentRefusedTextId = 30548;

} // namespace

WorldRecruitmentPreparation WorldClientSessionRegistry::PrepareRecruitmentDecision(const WorldRecruitmentWork& work, RecruitmentTime now)
{
    if (work.partyInvite)
    {
        return partyManager_.PreparePartyInviteAcceptance(work.actorId, work.partyInvite->groupId, now);
    }
    auto prepared = work.finalJoin ? partyManager_.PrepareRecruitmentJoin(work.actorId, work.recruiterName, now)
                                   : partyManager_.PrepareRecruitmentAcceptance(work.actorId, work.acceptance, now);
    if (work.contentRestricted)
    {
        partyManager_.recruitmentJoins_.erase(work.actorId);
    }
    return prepared;
}

WorldBackendSessionPlan WorldClientSessionRegistry::CompleteRecruitmentDecision(
    const WorldRecruitmentCandidate& candidate, bool accept, bool posterRestricted, bool applicantRestricted, RecruitmentTime now, const bahamut::ipc::IpcScope& applicantScope)
{
    WorldPartyResult result{ WorldPartyOperation::PartyInviteAccepted, WorldPartyError::InvalidOperation, candidate.applicantActorId, 0, {} };
    if (accept)
    {
        result = partyManager_.AcceptRecruitmentDecision(candidate, now);
    }
    else
    {
        result = partyManager_.CancelRecruitmentDecision(candidate, posterRestricted, applicantRestricted);
    }
    if (candidate.partyInvite)
    {
        if (result.Succeeded())
        {
            return BuildPartyBackendPlan(candidate.applicantActorId, result, now);
        }
        WorldBackendSessionPlan plan;
        plan.sessionId = candidate.applicantActorId;
        plan.action    = WorldBackendSessionAction::PartyInviteResultHandled;
        plan.error     = AppendRecruitmentStateResets(plan, now);
        if (plan.error != WorldBackendSessionError::None || !result.inviteRelation)
        {
            return plan;
        }
        // Only this cancellation's packets are fenced to the captured registrations.
        for (const auto targetId : { candidate.posterActorId, candidate.applicantActorId })
        {
            const auto  generation = targetId == candidate.posterActorId ? candidate.posterGeneration : candidate.applicantGeneration;
            const auto* session    = GetZoneSession(targetId);
            if (!session || session->registrationGeneration != generation)
            {
                continue;
            }
            auto error = AppendClientPacket(*this, plan, targetId, BuildWorldGameMessage(result.error == WorldPartyError::PartyFull ? kPartyJoinFullTextId : kPartyInviteUnavailableTextId));
            if (error == WorldBackendSessionError::None)
            {
                error = AppendClientPacket(*this, plan, targetId, protocol::map::BuildDeleteGroupPacket(targetId, result.inviteRelation->groupId));
            }
            if (error != WorldBackendSessionError::None)
            {
                return MakeBackendError(error, plan.sessionId);
            }
        }
        return plan;
    }
    if (!MatchesIpcScope(applicantScope))
    {
        return {};
    }
    if (candidate.finalJoin && result.Succeeded())
    {
        return BuildPartyBackendPlan(candidate.applicantActorId, result, now);
    }
    WorldBackendSessionPlan plan;
    plan.sessionId = candidate.applicantActorId;
    plan.action    = candidate.finalJoin ? WorldBackendSessionAction::PartyRecruitmentJoinRefused : WorldBackendSessionAction::None;
    auto error     = candidate.finalJoin ? WorldBackendSessionError::None
                                         : AppendClientPacket(*this, plan, plan.sessionId, protocol::map::BuildRecruitmentAcceptanceAnswerPacket(plan.sessionId, result.Succeeded()));
    if (error == WorldBackendSessionError::None && applicantRestricted)
    {
        error = AppendClientPacket(*this, plan, plan.sessionId, BuildWorldGameMessage(kRecruitmentJoinContentRefusedTextId));
    }
    if (error == WorldBackendSessionError::None)
    {
        error = AppendRecruitmentStateResets(plan, now);
    }
    return error == WorldBackendSessionError::None ? plan : MakeBackendError(error, plan.sessionId);
}

WorldBackendSessionError WorldClientSessionRegistry::AppendRecruitmentStateResets(WorldBackendSessionPlan& plan, RecruitmentTime now, std::uint32_t excludedActorId)
{
    for (std::uint32_t actorId : partyManager_.TakeRecruitmentStateResets(now))
    {
        if (actorId == excludedActorId || !zoneSessions_.contains(actorId))
        {
            continue;
        }
        const auto error = AppendClientPacket(*this, plan, actorId, protocol::map::BuildRecruiterStatePacket(actorId, false, false, 0));
        if (error != WorldBackendSessionError::None)
        {
            return error;
        }
    }
    return WorldBackendSessionError::None;
}

} // namespace bahamut::world
