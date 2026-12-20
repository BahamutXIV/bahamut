#include "ipc_server.h"
#include "ipc_server_internal.h"

#include "listener_handlers.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <new>
#include <utility>

namespace bahamut::world
{

RecruitmentTime IpcServer::RecruitmentNow() const
{
    return RecruitmentTime{ std::chrono::milliseconds(currentMillis_) };
}

void IpcServer::QueueRecruitmentDecision(const WorldRecruitmentWork& work)
{
    assert(context_ != nullptr);
    // Shutdown discards new work along with its session owners.
    if (stopping_)
    {
        return;
    }
    const auto cancelPartyInvite = [&]
    {
        if (work.partyInvite)
        {
            RecruitmentDecision decision;
            decision.work           = work;
            decision.applicantScope = context_->registry.CaptureIpcScope(work.actorId);
            FinishRecruitmentDecision(decision, false);
        }
    };
    if (!dispatchScope_ || dispatchScope_->kind != bahamut::ipc::MessageScope::Session)
    {
        cancelPartyInvite();
        return;
    }
    const auto binding = sessionScopes_.find(work.actorId);
    if (binding == sessionScopes_.end() || binding->second.second != *dispatchScope_)
    {
        cancelPartyInvite();
        return;
    }
    if (work.partyInvite && std::any_of(recruitmentDecisions_.begin(), recruitmentDecisions_.end(), [&](const auto& pending)
                                        {
                                            return pending.work.partyInvite && pending.work.partyInvite->groupId == work.partyInvite->groupId &&
                                                   pending.applicantScope == *dispatchScope_;
                                        }))
    {
        return;
    }
    if (!dispatchReservation_ || !*dispatchReservation_)
    {
        channel_.Close(binding->second.first, dispatchScope_->peerIncarnation, bahamut::ipc::IpcFaultReason::MissingQueueReservation);
        return;
    }
    try
    {
        RecruitmentDecision decision;
        decision.work           = work;
        decision.peer           = binding->second.first;
        decision.applicantScope = *dispatchScope_;
        decision.deadline       = RecruitmentNow() + kRecruitmentJoinLifetime;
        if (work.partyInvite)
        {
            decision.deadline = std::min(decision.deadline, work.partyInviteExpires);
        }
        decision.reservation = std::move(*dispatchReservation_);
        recruitmentDecisions_.push_back(std::move(decision));
    }
    catch (const std::bad_alloc&)
    {
        channel_.Close(binding->second.first, dispatchScope_->peerIncarnation, bahamut::ipc::IpcFaultReason::AllocationFailure);
        return;
    }
    SweepRecruitmentDecisions();
}

bool IpcServer::RecruitmentScopesMatch(const RecruitmentDecision& decision) const
{
    const auto matches = [&](std::uint32_t actorId, const bahamut::ipc::IpcScope& scope, const bahamut::ipc::Ipp& peer)
    {
        const auto* session     = context_->registry.GetIpcSessionOwner(scope);
        const auto  association = associations_.find(peer);
        // Normal invites follow recruitment's rule: a zone change cancels acceptance.
        return session && session->attachmentConfirmed && !session->pendingRoute && !session->pendingZoneRequest && !session->arrivingZoneRequest &&
               session->currentRoute && ToIpp(*session->currentRoute) == peer &&
               context_->registry.CaptureIpcScope(actorId) == scope && association != associations_.end() &&
               association->second == scope.peerIncarnation;
    };
    if (!matches(decision.work.actorId, decision.applicantScope, decision.peer))
    {
        return false;
    }
    if (!decision.candidate)
    {
        return true;
    }
    const auto poster = std::find_if(decision.targets.begin(), decision.targets.end(), [](const auto& target)
                                     {
                                         return (target.command.targetRoles & bahamut::ipc::kRecruitmentStatusPoster) != 0;
                                     });
    return poster != decision.targets.end() && matches(decision.candidate->posterActorId, decision.posterScope, poster->peer);
}

void IpcServer::FinishRecruitmentDecision(RecruitmentDecision& decision, bool accept, bool posterRestricted, bool applicantRestricted)
{
    // Cancellation or acceptance is irreversible before any Release is published.
    decision.releasing       = true;
    decision.releaseDeadline = RecruitmentNow() + kRecruitmentJoinLifetime;
    WorldRecruitmentCandidate candidate;
    if (decision.candidate)
    {
        candidate = *decision.candidate;
    }
    else
    {
        candidate.applicantActorId = decision.work.actorId;
        candidate.finalJoin        = decision.work.finalJoin;
        if (decision.work.partyInvite)
        {
            candidate.partyInvite         = true;
            candidate.listingKey          = decision.work.partyInvite->groupId;
            candidate.posterActorId       = decision.work.partyInvite->inviterActorId;
            candidate.posterGeneration    = decision.work.partyInviterGeneration;
            candidate.applicantGeneration = decision.applicantScope.worldRegistrationGeneration;
        }
    }
    const auto plan = context_->registry.CompleteRecruitmentDecision(candidate, accept, posterRestricted, applicantRestricted, RecruitmentNow(), decision.applicantScope);
    ApplyWorldBackendSessionPlan("recruitment decision", plan);
    if (decision.operationId == 0)
    {
        decision.targets.clear();
    }
    // The normal final-join plan has already enqueued PartySync on this publisher.
    for (auto& target : decision.targets)
    {
        if (decision.operationId != 0)
        {
            target.command.phase = bahamut::ipc::kRecruitmentStatusRelease;
            if (channel_.Publish(target.peer, { target.scope, target.command }) != bahamut::ipc::PublicationResult::Queued)
            {
                channel_.Close(target.peer, target.scope.peerIncarnation, bahamut::ipc::IpcFaultReason::PeerUnavailable);
            }
        }
    }
}

void IpcServer::SweepRecruitmentDecisions()
{
    assert(context_ != nullptr);
    const auto now = RecruitmentNow();
    for (auto& decision : recruitmentDecisions_)
    {
        if (decision.releasing)
        {
            for (auto& target : decision.targets)
            {
                const auto association = associations_.find(target.peer);
                if (association == associations_.end() || association->second != target.scope.peerIncarnation)
                {
                    target.released = true;
                }
                if (!target.released && now >= decision.releaseDeadline)
                {
                    channel_.Close(target.peer, target.scope.peerIncarnation, bahamut::ipc::IpcFaultReason::PeerUnavailable);
                }
            }
        }
        else if (decision.work.partyInvite && now >= decision.deadline)
        {
            FinishRecruitmentDecision(decision, false);
        }
        else if (decision.operationId != 0 &&
                 (stopping_ || now >= decision.deadline || !RecruitmentScopesMatch(decision) ||
                  !context_->registry.partyManager_.RevalidateRecruitmentDecision(*decision.candidate, now)))
        {
            FinishRecruitmentDecision(decision, false);
        }
    }
    std::erase_if(recruitmentDecisions_, [](const auto& decision)
                  {
                      return decision.releasing && std::all_of(decision.targets.begin(), decision.targets.end(), [](const auto& target)
                                                               {
                                                                   return target.released;
                                                               });
                  });
    std::unordered_set<std::uint32_t> applicants;
    for (auto& decision : recruitmentDecisions_)
    {
        if (!applicants.insert(decision.work.actorId).second || decision.releasing || decision.operationId != 0)
        {
            continue;
        }
        if (stopping_ || !RecruitmentScopesMatch(decision))
        {
            FinishRecruitmentDecision(decision, false);
            continue;
        }
        if (!decision.candidate)
        {
            auto                    prepared = context_->registry.PrepareRecruitmentDecision(decision.work, now);
            WorldBackendSessionPlan expired;
            expired.sessionId = decision.work.actorId;
            for (const auto& relation : prepared.expiredInviteRelations)
            {
                expired.error = context_->registry.AppendPartyInviteRelationDelete(expired, relation);
                if (expired.error != WorldBackendSessionError::None)
                {
                    break;
                }
            }
            ApplyWorldBackendSessionPlan("recruitment invitation expiry", expired);
            decision.candidate = std::move(prepared.candidate);
            if (!decision.candidate || decision.work.contentRestricted || expired.error != WorldBackendSessionError::None)
            {
                FinishRecruitmentDecision(decision, false, false, decision.work.contentRestricted);
                continue;
            }
            decision.deadline     = std::min(decision.deadline, decision.candidate->deadline);
            const auto& candidate = *decision.candidate;
            decision.posterScope  = context_->registry.CaptureIpcScope(candidate.posterActorId);
            const auto* poster    = context_->registry.GetIpcSessionOwner(decision.posterScope);
            if (!poster || !poster->currentRoute || decision.posterScope.kind != bahamut::ipc::MessageScope::Session ||
                decision.posterScope.worldRegistrationGeneration != candidate.posterGeneration ||
                decision.applicantScope.worldRegistrationGeneration != candidate.applicantGeneration)
            {
                FinishRecruitmentDecision(decision, false);
                continue;
            }
            const auto posterPeer = ToIpp(*poster->currentRoute);
            if (!posterPeer)
            {
                FinishRecruitmentDecision(decision, false);
                continue;
            }
            bahamut::ipc::RecruitmentStatusCommand command;
            command.stage       = candidate.partyInvite ? bahamut::ipc::kRecruitmentStatusPartyInvite
                                  : candidate.finalJoin ? bahamut::ipc::kRecruitmentStatusFinalJoin
                                                        : bahamut::ipc::kRecruitmentStatusAcceptance;
            command.listingKey  = candidate.listingKey;
            command.poster      = { candidate.posterActorId, candidate.posterGeneration, decision.posterScope.attachmentGeneration };
            command.applicant   = { candidate.applicantActorId, candidate.applicantGeneration, decision.applicantScope.attachmentGeneration };
            command.phase       = bahamut::ipc::kRecruitmentStatusAcquire;
            command.targetRoles = bahamut::ipc::kRecruitmentStatusPoster;
            decision.targets.push_back({ *posterPeer, { bahamut::ipc::MessageScope::Peer, 0, 0, 0, decision.posterScope.peerIncarnation }, command });
            if (*posterPeer == decision.peer)
            {
                decision.targets.back().command.targetRoles |= bahamut::ipc::kRecruitmentStatusApplicant;
            }
            else
            {
                command.targetRoles = bahamut::ipc::kRecruitmentStatusApplicant;
                decision.targets.push_back({ decision.peer, { bahamut::ipc::MessageScope::Peer, 0, 0, 0, decision.applicantScope.peerIncarnation }, command });
            }
        }
        if (now >= decision.deadline || !RecruitmentScopesMatch(decision) ||
            !context_->registry.partyManager_.RevalidateRecruitmentDecision(*decision.candidate, now) || nextRecruitmentOperationId_ == 0)
        {
            FinishRecruitmentDecision(decision, false);
            continue;
        }
        const bool busy = std::any_of(recruitmentDecisions_.begin(), recruitmentDecisions_.end(), [&](const auto& active)
                                      {
                                          return &active != &decision && active.operationId != 0 &&
                                                 std::any_of(active.targets.begin(), active.targets.end(), [&](const auto& held)
                                                             {
                                                                 return !held.released && std::any_of(decision.targets.begin(), decision.targets.end(), [&](const auto& target)
                                                                                                      {
                                                                                                          return target.peer == held.peer && target.scope == held.scope;
                                                                                                      });
                                                             });
                                      });
        if (busy)
        {
            continue;
        }
        // All associations are reserved together before the first publication.
        decision.operationId = nextRecruitmentOperationId_++;
        bool published       = true;
        for (auto& target : decision.targets)
        {
            target.command.operationId = decision.operationId;
            if (channel_.Publish(target.peer, { target.scope, target.command }) != bahamut::ipc::PublicationResult::Queued)
            {
                published = false;
                channel_.Close(target.peer, target.scope.peerIncarnation, bahamut::ipc::IpcFaultReason::PeerUnavailable);
            }
        }
        if (!published)
        {
            FinishRecruitmentDecision(decision, false);
        }
    }
}

bool IpcServer::HandleRecruitmentStatusResult(const bahamut::ipc::Ipp& peer, const bahamut::ipc::RecruitmentStatusResult& message)
{
    using namespace bahamut::ipc;
    if (!context_ || !dispatchScope_ || !ValidRecruitmentStatusResult(message))
    {
        return false;
    }
    const auto decision = std::find_if(recruitmentDecisions_.begin(), recruitmentDecisions_.end(), [&](const auto& pending)
                                       {
                                           return pending.operationId == message.operationId;
                                       });
    if (decision == recruitmentDecisions_.end())
    {
        return false;
    }
    const auto target = std::find_if(decision->targets.begin(), decision->targets.end(), [&](const auto& pending)
                                     {
                                         return pending.peer == peer && pending.scope == *dispatchScope_ && RecruitmentStatusResultMatchesCommand(message, pending.command);
                                     });
    if (target == decision->targets.end())
    {
        return false;
    }
    if (decision->releasing)
    {
        if (RecruitmentNow() >= decision->releaseDeadline ||
            (message.status == kRecruitmentStatusHeld && target->held && *target->held != message))
        {
            return false;
        }
        if (message.status == kRecruitmentStatusReleased)
        {
            target->released = true;
        }
        return true;
    }
    if (message.status == kRecruitmentStatusReleased)
    {
        return false;
    }
    if (target->held)
    {
        return *target->held == message;
    }
    if (message.status == kRecruitmentStatusRestricted || message.status == kRecruitmentStatusUnavailable)
    {
        FinishRecruitmentDecision(*decision, false, (message.restrictedRoles & kRecruitmentStatusPoster) != 0, (message.restrictedRoles & kRecruitmentStatusApplicant) != 0);
        return true;
    }
    target->held = message;
    if (std::all_of(decision->targets.begin(), decision->targets.end(), [](const auto& pending)
                    {
                        return pending.held.has_value();
                    }))
    {
        const bool accept = RecruitmentNow() < decision->deadline && RecruitmentScopesMatch(*decision) &&
                            context_->registry.partyManager_.RevalidateRecruitmentDecision(*decision->candidate, RecruitmentNow());
        FinishRecruitmentDecision(*decision, accept);
    }
    return true;
}

} // namespace bahamut::world
