#include "party_manager.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <utility>

namespace bahamut::world
{

WorldPartyManager::WorldPartyManager(
    std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator,
    Now                                    now)
: groupIdAllocator_(std::move(groupIdAllocator))
, now_(std::move(now))
{
    if (groupIdAllocator_ == nullptr)
    {
        groupIdAllocator_ = std::make_shared<WorldGroupIdAllocator>();
    }
}

bool WorldPartyResult::Succeeded() const
{
    return error == WorldPartyError::None;
}

WorldPartyResult WorldPartyManager::RegisterSession(std::uint32_t sessionId, std::uint64_t registrationGeneration)
{
    const bool wasRegistered = HasSession(sessionId);
    if (registrationGeneration != 0)
    {
        registrationGenerations_[sessionId] = registrationGeneration;
    }
    else if (!wasRegistered)
    {
        registrationGenerations_[sessionId] = nextRegistrationGeneration_++;
    }
    Party& party = EnsurePartyForSession(sessionId);
    if (wasRegistered)
    {
        return { WorldPartyOperation::None, WorldPartyError::None, sessionId, 0, {} };
    }

    auto name = sessionNames_.find(sessionId);
    if (name != sessionNames_.end())
    {
        sessionIdsByName_[name->second] = sessionId;
    }
    if (!HasSession(party.leaderActorId))
    {
        party.leaderActorId = sessionId;
        ++party.leadershipGeneration;
    }
    return { WorldPartyOperation::None, WorldPartyError::None, sessionId, 0, { Snapshot(party) } };
}

WorldPartyResult WorldPartyManager::UnregisterSession(std::uint32_t sessionId)
{
    WorldPartyResult result{ WorldPartyOperation::None, WorldPartyError::None, sessionId, 0, {} };
    if (registrationGenerations_.erase(sessionId) == 0)
    {
        return result;
    }
    EndRecruitment(sessionId);
    recruitmentJoins_.erase(sessionId);
    auto name = sessionNames_.find(sessionId);
    if (name != sessionNames_.end())
    {
        auto liveName = sessionIdsByName_.find(name->second);
        if (liveName != sessionIdsByName_.end() && liveName->second == sessionId)
        {
            sessionIdsByName_.erase(liveName);
        }
    }

    std::erase_if(
        pendingPartyInvites_,
        [sessionId](const auto& entry)
        {
            return entry.first == sessionId || entry.second.inviterActorId == sessionId;
        });

    ReleaseTrustsOf(sessionId);
    Party* party = FindPartyForMember(sessionId);
    if (party != nullptr)
    {
        if (party->leaderActorId == sessionId)
        {
            const auto successor = FindConnectedMember(*party);
            if (successor.has_value())
            {
                party->leaderActorId = *successor;
                ++party->leadershipGeneration;
            }
        }
        result.dirtyParties.push_back(Snapshot(*party));
    }
    return result;
}

void WorldPartyManager::SetSessionName(std::uint32_t sessionId, std::string_view name)
{
    RegisterSession(sessionId);

    auto oldName = sessionNames_.find(sessionId);
    if (oldName != sessionNames_.end())
    {
        auto liveName = sessionIdsByName_.find(oldName->second);
        if (liveName != sessionIdsByName_.end() && liveName->second == sessionId)
        {
            sessionIdsByName_.erase(liveName);
        }
    }

    std::string storedName(name);
    sessionIdsByName_[storedName] = sessionId;
    sessionNames_[sessionId]      = std::move(storedName);
}

bool WorldPartyManager::HasSession(std::uint32_t sessionId) const
{
    return registrationGenerations_.contains(sessionId);
}

std::optional<std::string> WorldPartyManager::GetSessionName(std::uint32_t sessionId) const
{
    auto found = sessionNames_.find(sessionId);
    if (found == sessionNames_.end())
    {
        return std::nullopt;
    }

    return found->second;
}

std::optional<std::uint32_t> WorldPartyManager::FindSessionByName(std::string_view name) const
{
    auto found = sessionIdsByName_.find(std::string(name));
    if (found == sessionIdsByName_.end())
    {
        return std::nullopt;
    }

    return found->second;
}

std::optional<WorldPartySnapshot> WorldPartyManager::GetPartySnapshot(std::uint32_t sessionId) const
{
    const Party* party = FindPartyForMember(sessionId);
    if (party == nullptr)
    {
        return std::nullopt;
    }

    return Snapshot(*party);
}

std::optional<WorldPartySnapshot> WorldPartyManager::GetPartySnapshotByGroupId(
    std::uint64_t groupId) const
{
    auto found = parties_.find(groupId);
    if (found == parties_.end())
    {
        return std::nullopt;
    }

    return Snapshot(found->second);
}

WorldPartyInviteRelation WorldPartyManager::MakeInviteRelation(
    std::uint32_t             inviteeActorId,
    const PendingPartyInvite& pending)
{
    return WorldPartyInviteRelation{
        pending.relationGroupId,
        pending.inviterActorId,
        inviteeActorId
    };
}

std::optional<WorldPartyInviteRelation> WorldPartyManager::GetInviteRelation(
    std::uint32_t actorId) const
{
    for (const auto& [inviteeActorId, pending] : pendingPartyInvites_)
    {
        if (inviteeActorId == actorId || pending.inviterActorId == actorId)
        {
            return MakeInviteRelation(inviteeActorId, pending);
        }
    }

    return std::nullopt;
}

std::vector<WorldPartyInviteRelation> WorldPartyManager::GetInviteRelations(
    std::uint32_t actorId) const
{
    std::vector<WorldPartyInviteRelation> relations;
    for (const auto& [inviteeActorId, pending] : pendingPartyInvites_)
    {
        if (inviteeActorId == actorId || pending.inviterActorId == actorId)
        {
            relations.push_back(MakeInviteRelation(inviteeActorId, pending));
        }
    }

    return relations;
}

std::optional<WorldPartyInviteRelation> WorldPartyManager::GetInviteRelationByGroupId(
    std::uint64_t groupId) const
{
    const auto now = now_();
    for (const auto& [inviteeActorId, pending] : pendingPartyInvites_)
    {
        if (now < pending.expiresAt && pending.relationGroupId == groupId)
        {
            return MakeInviteRelation(inviteeActorId, pending);
        }
    }

    return std::nullopt;
}

std::vector<WorldPartyInviteRelation> WorldPartyManager::ExpireInvites(
    std::uint32_t actorId, std::uint32_t otherActorId)
{
    const auto                            now = now_();
    std::vector<WorldPartyInviteRelation> expired;
    for (auto invite = pendingPartyInvites_.begin(); invite != pendingPartyInvites_.end();)
    {
        const bool involvesActor = invite->first == actorId || invite->second.inviterActorId == actorId ||
                                   invite->first == otherActorId || invite->second.inviterActorId == otherActorId;
        if (involvesActor && now >= invite->second.expiresAt)
        {
            expired.push_back(MakeInviteRelation(invite->first, invite->second));
            invite = pendingPartyInvites_.erase(invite);
        }
        else
        {
            ++invite;
        }
    }
    return expired;
}

WorldPartyResult WorldPartyManager::InviteByName(
    std::uint32_t    inviterActorId,
    std::string_view inviteeName)
{
    std::optional<std::uint32_t> inviteeActorId = FindSessionByName(inviteeName);
    if (!inviteeActorId.has_value())
    {
        WorldPartyResult result = MissingSessionResult(WorldPartyOperation::PartyInviteByName, inviterActorId);
        result.targetName       = inviteeName;
        return result;
    }

    WorldPartyResult result = InviteByActorId(inviterActorId, *inviteeActorId);
    if (result.Succeeded())
    {
        result.operation = WorldPartyOperation::PartyInviteByName;
    }

    return result;
}

WorldPartyResult WorldPartyManager::InviteByActorId(
    std::uint32_t inviterActorId,
    std::uint32_t inviteeActorId)
{
    if (!HasSession(inviterActorId) || !HasSession(inviteeActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyInviteByActorId, inviterActorId, inviteeActorId);
    }

    Party& party = EnsurePartyForSession(inviterActorId);

    // Server policy default (leader-only invites), not confirmed retail behavior:
    // a solo player is always their own party's leader, so this only restricts
    // non-leader members of an existing multi-member party.
    if (party.memberActorIds.size() > 1 && party.leaderActorId != inviterActorId)
    {
        return { WorldPartyOperation::PartyInviteByActorId, WorldPartyError::NotLeader, inviterActorId, inviteeActorId, {} };
    }

    if (inviterActorId == inviteeActorId)
    {
        return { WorldPartyOperation::PartyInviteByActorId, WorldPartyError::InvalidOperation, inviterActorId, inviteeActorId, {} };
    }

    if (party.memberActorIds.size() >= kPartyMemberLimit)
    {
        return { WorldPartyOperation::PartyInviteByActorId, WorldPartyError::PartyFull, inviterActorId, inviteeActorId, {} };
    }

    // A leader may have several invites out; a character can hold only one incoming invite,
    // and can't send one while answering another.
    auto expired = ExpireInvites(inviterActorId, inviteeActorId);
    if (pendingPartyInvites_.contains(inviteeActorId) || pendingPartyInvites_.contains(inviterActorId) ||
        GetInviteRelation(inviteeActorId).has_value())
    {
        WorldPartyResult result{ WorldPartyOperation::PartyInviteByActorId, WorldPartyError::PendingInvite, inviterActorId, inviteeActorId, {} };
        result.expiredInviteRelations = std::move(expired);
        return result;
    }

    // Open invites hold a seat, so members plus invites can't pass the party limit.
    const auto openInvites = std::count_if(pendingPartyInvites_.begin(), pendingPartyInvites_.end(), [&party](const auto& invite)
                                           {
                                               return invite.second.partyGroupId == party.groupId;
                                           });
    if (party.memberActorIds.size() + static_cast<std::size_t>(openInvites) >= kPartyMemberLimit)
    {
        WorldPartyResult result{ WorldPartyOperation::PartyInviteByActorId, WorldPartyError::PartyFull, inviterActorId, inviteeActorId, {} };
        result.expiredInviteRelations = std::move(expired);
        return result;
    }

    const PendingPartyInvite pending{
        inviterActorId,
        party.groupId,
        groupIdAllocator_->Allocate(),
        registrationGenerations_.at(inviterActorId),
        registrationGenerations_.at(inviteeActorId),
        FindPartyForMember(inviteeActorId)->groupId,
        party.leadershipGeneration,
        now_() + kPartyInviteLifetime
    };
    pendingPartyInvites_[inviteeActorId] = pending;

    WorldPartyResult result{
        WorldPartyOperation::PartyInviteByActorId,
        WorldPartyError::None,
        inviterActorId,
        inviteeActorId,
        {}
    };
    result.inviteRelation         = MakeInviteRelation(inviteeActorId, pending);
    result.expiredInviteRelations = std::move(expired);
    return result;
}

WorldPartyResult WorldPartyManager::HandleInviteResult(
    std::uint32_t inviteeActorId,
    std::uint32_t groupType,
    std::uint32_t resultCode)
{
    if (groupType != protocol::game::support::GROUP_TYPE_PARTY)
    {
        return {
            WorldPartyOperation::None,
            WorldPartyError::InvalidGroupType,
            inviteeActorId,
            0,
            {}
        };
    }

    auto expired = ExpireInvites(inviteeActorId, inviteeActorId);
    auto invite  = pendingPartyInvites_.find(inviteeActorId);
    if (invite == pendingPartyInvites_.end())
    {
        const bool inviteExpired = std::any_of(
            expired.begin(),
            expired.end(),
            [inviteeActorId](const WorldPartyInviteRelation& relation)
            {
                return relation.inviteeActorId == inviteeActorId;
            });

        WorldPartyResult result{
            inviteExpired ? WorldPartyOperation::PartyInviteRejected : WorldPartyOperation::None,
            inviteExpired ? WorldPartyError::InviteExpired : WorldPartyError::MissingPendingInvite,
            inviteeActorId,
            0,
            {}
        };
        result.expiredInviteRelations = std::move(expired);
        return result;
    }

    PendingPartyInvite pending = invite->second;
    pendingPartyInvites_.erase(invite);

    WorldPartyResult result       = ResolveInviteResult(inviteeActorId, pending, resultCode);
    result.inviteRelation         = MakeInviteRelation(inviteeActorId, pending);
    result.expiredInviteRelations = std::move(expired);
    return result;
}

WorldPartyResult WorldPartyManager::ResolveInviteResult(
    std::uint32_t             inviteeActorId,
    const PendingPartyInvite& pending,
    std::uint32_t             resultCode)
{
    if (resultCode != 1)
    {
        return {
            WorldPartyOperation::PartyInviteRejected,
            WorldPartyError::None,
            inviteeActorId,
            pending.inviterActorId,
            {}
        };
    }

    if (!HasSession(inviteeActorId) || !HasSession(pending.inviterActorId))
    {
        return MissingSessionResult(
            WorldPartyOperation::PartyInviteAccepted,
            inviteeActorId,
            pending.inviterActorId);
    }

    Party* oldParty = FindPartyForMember(inviteeActorId);
    Party* newParty = FindPartyForMember(pending.inviterActorId);
    if (oldParty == nullptr || newParty == nullptr)
    {
        return {
            WorldPartyOperation::PartyInviteAccepted,
            WorldPartyError::MissingParty,
            inviteeActorId,
            pending.inviterActorId,
            {}
        };
    }

    if (newParty->groupId != pending.partyGroupId ||
        oldParty->groupId != pending.inviteePartyGroupId ||
        newParty->leaderActorId != pending.inviterActorId ||
        newParty->leadershipGeneration != pending.leadershipGeneration ||
        registrationGenerations_.at(pending.inviterActorId) != pending.inviterGeneration ||
        registrationGenerations_.at(inviteeActorId) != pending.inviteeGeneration)
    {
        return { WorldPartyOperation::PartyInviteAccepted, WorldPartyError::InvalidOperation, inviteeActorId, pending.inviterActorId, {} };
    }
    if (oldParty->groupId == newParty->groupId)
    {
        return {
            WorldPartyOperation::PartyInviteAccepted,
            WorldPartyError::None,
            inviteeActorId,
            pending.inviterActorId,
            {}
        };
    }

    if (oldParty->memberActorIds.size() != 1)
    {
        return {
            WorldPartyOperation::PartyInviteAccepted,
            WorldPartyError::InvalidOperation,
            inviteeActorId,
            pending.inviterActorId,
            {}
        };
    }

    if (newParty->memberActorIds.size() >= kPartyMemberLimit)
    {
        return { WorldPartyOperation::PartyInviteAccepted, WorldPartyError::PartyFull, inviteeActorId, pending.inviterActorId, {} };
    }

    std::uint64_t oldGroupId = oldParty->groupId;
    DeleteParty(oldGroupId);
    newParty = FindPartyForMember(pending.inviterActorId);
    if (newParty == nullptr)
    {
        return {
            WorldPartyOperation::PartyInviteAccepted,
            WorldPartyError::MissingParty,
            inviteeActorId,
            pending.inviterActorId,
            {}
        };
    }

    newParty->memberActorIds.push_back(inviteeActorId);
    playerPartyLookup_[inviteeActorId] = newParty->groupId;

    return {
        WorldPartyOperation::PartyInviteAccepted,
        WorldPartyError::None,
        inviteeActorId,
        pending.inviterActorId,
        { Snapshot(*newParty) }
    };
}

WorldPartyResult WorldPartyManager::PromoteByName(
    std::uint32_t    requesterActorId,
    std::string_view targetName)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyLeaderPromoted, requesterActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::MissingParty, requesterActorId, 0, {} };
    }

    std::optional<std::uint32_t> targetActorId = FindPartyMemberByName(*party, targetName);
    if (!targetActorId.has_value())
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::NotMember, requesterActorId, 0, {} };
    }

    return PromoteByActorId(requesterActorId, *targetActorId);
}

WorldPartyResult WorldPartyManager::PromoteByActorId(
    std::uint32_t requesterActorId,
    std::uint32_t targetActorId)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyLeaderPromoted, requesterActorId, targetActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::MissingParty, requesterActorId, targetActorId, {} };
    }

    if (party->leaderActorId != requesterActorId)
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::NotLeader, requesterActorId, targetActorId, {} };
    }

    if (!ContainsMember(*party, targetActorId))
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::NotMember, requesterActorId, targetActorId, {} };
    }

    if (IsTrust(targetActorId))
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::InvalidOperation, requesterActorId, targetActorId, {} };
    }

    if (party->leaderActorId == targetActorId)
    {
        return { WorldPartyOperation::PartyLeaderPromoted, WorldPartyError::None, requesterActorId, targetActorId, {} };
    }

    RemovePartyRecruitment(party->groupId);
    party->leaderActorId = targetActorId;
    ++party->leadershipGeneration;
    return {
        WorldPartyOperation::PartyLeaderPromoted,
        WorldPartyError::None,
        requesterActorId,
        targetActorId,
        { Snapshot(*party) }
    };
}

WorldPartyResult WorldPartyManager::OustByName(
    std::uint32_t    requesterActorId,
    std::string_view targetName)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyMemberOusted, requesterActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::MissingParty, requesterActorId, 0, {} };
    }

    std::optional<std::uint32_t> targetActorId = FindPartyMemberByName(*party, targetName);
    if (!targetActorId.has_value())
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::NotMember, requesterActorId, 0, {} };
    }

    return OustByActorId(requesterActorId, *targetActorId);
}

WorldPartyResult WorldPartyManager::OustByActorId(
    std::uint32_t requesterActorId,
    std::uint32_t targetActorId)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyMemberOusted, requesterActorId, targetActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::MissingParty, requesterActorId, targetActorId, {} };
    }

    if (party->leaderActorId != requesterActorId)
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::NotLeader, requesterActorId, targetActorId, {} };
    }

    if (!ContainsMember(*party, targetActorId))
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::NotMember, requesterActorId, targetActorId, {} };
    }

    if (IsTrust(targetActorId))
    {
        ReleaseTrust(targetActorId);
        return {
            WorldPartyOperation::PartyMemberOusted,
            WorldPartyError::None,
            requesterActorId,
            targetActorId,
            { Snapshot(*party) }
        };
    }

    ReleaseTrustsOf(targetActorId);
    RemoveMemberFromParty(*party, targetActorId);
    std::vector<WorldPartySnapshot> dirtyParties;
    if (!party->memberActorIds.empty())
    {
        dirtyParties.push_back(Snapshot(*party));
    }

    Party& oustedParty = EnsurePartyForSession(targetActorId);
    dirtyParties.push_back(Snapshot(oustedParty));

    return {
        WorldPartyOperation::PartyMemberOusted,
        WorldPartyError::None,
        requesterActorId,
        targetActorId,
        std::move(dirtyParties)
    };
}

WorldPartyResult WorldPartyManager::Leave(std::uint32_t requesterActorId)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyLeft, requesterActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyLeft, WorldPartyError::MissingParty, requesterActorId, 0, {} };
    }

    if (!ContainsMember(*party, requesterActorId))
    {
        return { WorldPartyOperation::PartyLeft, WorldPartyError::NotMember, requesterActorId, 0, {} };
    }

    const bool wasLeader = party->leaderActorId == requesterActorId;
    ReleaseTrustsOf(requesterActorId);
    RemoveMemberFromParty(*party, requesterActorId);
    std::vector<WorldPartySnapshot> dirtyParties;
    if (!party->memberActorIds.empty())
    {
        dirtyParties.push_back(Snapshot(*party));
    }

    Party& newParty = EnsurePartyForSession(requesterActorId);
    dirtyParties.push_back(Snapshot(newParty));

    // targetActorId names the successor when the leaver held leadership.
    const std::uint32_t successorActorId = wasLeader && !party->memberActorIds.empty() ? party->leaderActorId : 0;
    return {
        WorldPartyOperation::PartyLeft,
        WorldPartyError::None,
        requesterActorId,
        successorActorId,
        std::move(dirtyParties)
    };
}

WorldPartyResult WorldPartyManager::Disband(std::uint32_t requesterActorId)
{
    if (!HasSession(requesterActorId))
    {
        return MissingSessionResult(WorldPartyOperation::PartyDisbanded, requesterActorId);
    }

    Party* party = FindPartyForMember(requesterActorId);
    if (party == nullptr)
    {
        return { WorldPartyOperation::PartyDisbanded, WorldPartyError::MissingParty, requesterActorId, 0, {} };
    }

    if (party->leaderActorId != requesterActorId)
    {
        return { WorldPartyOperation::PartyDisbanded, WorldPartyError::NotLeader, requesterActorId, 0, {} };
    }

    // Trusts end with the party; only people get a solo party back.
    std::vector<std::uint32_t> members;
    for (const std::uint32_t memberActorId : party->memberActorIds)
    {
        if (IsTrust(memberActorId))
        {
            trustOwners_.erase(memberActorId);
            sessionNames_.erase(memberActorId);
        }
        else
        {
            members.push_back(memberActorId);
        }
    }
    DeleteParty(party->groupId);

    std::vector<WorldPartySnapshot> dirtyParties;
    dirtyParties.reserve(members.size());
    for (std::uint32_t memberActorId : members)
    {
        Party& newParty = EnsurePartyForSession(memberActorId);
        dirtyParties.push_back(Snapshot(newParty));
    }

    return {
        WorldPartyOperation::PartyDisbanded,
        WorldPartyError::None,
        requesterActorId,
        0,
        std::move(dirtyParties)
    };
}

WorldPartyResult WorldPartyManager::AddTrustMember(
    std::uint32_t    ownerSessionId,
    std::uint32_t    trustActorId,
    std::string_view name)
{
    // The actor id joins as the actor of the result so the join text names the trust.
    const auto refuse = [&](WorldPartyError error)
    {
        return WorldPartyResult{ WorldPartyOperation::PartyInviteAccepted, error, trustActorId, ownerSessionId, {} };
    };

    if (!HasSession(ownerSessionId))
    {
        return refuse(WorldPartyError::MissingSession);
    }
    // An id already seated in any party, trust or person, is refused rather than moved.
    if (trustActorId == 0 || HasSession(trustActorId) || playerPartyLookup_.contains(trustActorId))
    {
        return refuse(WorldPartyError::InvalidOperation);
    }

    Party& party = EnsurePartyForSession(ownerSessionId);
    if (party.memberActorIds.size() > 1 && party.leaderActorId != ownerSessionId)
    {
        return refuse(WorldPartyError::NotLeader);
    }

    const auto now         = now_();
    const auto openInvites = std::count_if(pendingPartyInvites_.begin(), pendingPartyInvites_.end(), [&](const auto& invite)
                                           {
                                               return invite.second.partyGroupId == party.groupId && now < invite.second.expiresAt;
                                           });
    if (party.memberActorIds.size() + static_cast<std::size_t>(openInvites) >= kPartyMemberLimit)
    {
        return refuse(WorldPartyError::PartyFull);
    }

    party.memberActorIds.push_back(trustActorId);
    playerPartyLookup_[trustActorId] = party.groupId;
    trustOwners_[trustActorId]       = ownerSessionId;
    sessionNames_[trustActorId]      = std::string(name);
    return { WorldPartyOperation::PartyInviteAccepted, WorldPartyError::None, trustActorId, ownerSessionId, { Snapshot(party) } };
}

WorldPartyResult WorldPartyManager::RemoveTrustMember(std::uint32_t ownerSessionId, std::uint32_t trustActorId)
{
    const auto owner = GetTrustOwner(trustActorId);
    if (!owner.has_value() || *owner != ownerSessionId)
    {
        return { WorldPartyOperation::PartyMemberOusted, WorldPartyError::NotMember, ownerSessionId, trustActorId, {} };
    }

    Party* party = FindPartyForMember(trustActorId);
    ReleaseTrust(trustActorId);
    WorldPartyResult result{ WorldPartyOperation::PartyMemberOusted, WorldPartyError::None, ownerSessionId, trustActorId, {} };
    if (party != nullptr)
    {
        result.dirtyParties.push_back(Snapshot(*party));
    }
    return result;
}

bool WorldPartyManager::IsTrust(std::uint32_t actorId) const
{
    return trustOwners_.contains(actorId);
}

std::optional<std::uint32_t> WorldPartyManager::GetTrustOwner(std::uint32_t trustActorId) const
{
    const auto found = trustOwners_.find(trustActorId);
    if (found == trustOwners_.end())
    {
        return std::nullopt;
    }
    return found->second;
}

void WorldPartyManager::ReleaseTrust(std::uint32_t trustActorId)
{
    if (Party* party = FindPartyForMember(trustActorId); party != nullptr)
    {
        party->memberActorIds.erase(
            std::remove(party->memberActorIds.begin(), party->memberActorIds.end(), trustActorId),
            party->memberActorIds.end());
    }
    playerPartyLookup_.erase(trustActorId);
    sessionNames_.erase(trustActorId);
    trustOwners_.erase(trustActorId);
}

void WorldPartyManager::ReleaseTrustsOf(std::uint32_t ownerSessionId)
{
    std::vector<std::uint32_t> trusts;
    for (const auto& [trustActorId, owner] : trustOwners_)
    {
        if (owner == ownerSessionId)
        {
            trusts.push_back(trustActorId);
        }
    }
    for (const std::uint32_t trustActorId : trusts)
    {
        ReleaseTrust(trustActorId);
    }
}

WorldPartyManager::Party& WorldPartyManager::EnsurePartyForSession(std::uint32_t sessionId)
{
    auto foundGroupId = playerPartyLookup_.find(sessionId);
    if (foundGroupId != playerPartyLookup_.end())
    {
        auto foundParty = parties_.find(foundGroupId->second);
        if (foundParty != parties_.end())
        {
            return foundParty->second;
        }

        // Stale lookup entry (the party was already deleted): drop it and fall
        // through to allocate a fresh party rather than throwing from at().
        playerPartyLookup_.erase(foundGroupId);
    }

    std::uint64_t groupId = groupIdAllocator_->Allocate() & ~kWorldGroupIdHighBit;
    Party         party;
    party.groupId       = groupId;
    party.leaderActorId = sessionId;
    party.memberActorIds.push_back(sessionId);

    auto inserted                 = parties_.emplace(groupId, std::move(party));
    playerPartyLookup_[sessionId] = groupId;
    return inserted.first->second;
}

WorldPartyManager::Party* WorldPartyManager::FindPartyForMember(std::uint32_t sessionId)
{
    auto foundGroupId = playerPartyLookup_.find(sessionId);
    if (foundGroupId == playerPartyLookup_.end())
    {
        return nullptr;
    }

    auto foundParty = parties_.find(foundGroupId->second);
    if (foundParty == parties_.end())
    {
        return nullptr;
    }

    return &foundParty->second;
}

const WorldPartyManager::Party* WorldPartyManager::FindPartyForMember(std::uint32_t sessionId) const
{
    auto foundGroupId = playerPartyLookup_.find(sessionId);
    if (foundGroupId == playerPartyLookup_.end())
    {
        return nullptr;
    }

    auto foundParty = parties_.find(foundGroupId->second);
    if (foundParty == parties_.end())
    {
        return nullptr;
    }

    return &foundParty->second;
}

bool WorldPartyManager::ContainsMember(const Party& party, std::uint32_t sessionId) const
{
    return std::find(
               party.memberActorIds.begin(),
               party.memberActorIds.end(),
               sessionId) != party.memberActorIds.end();
}

std::optional<std::uint32_t> WorldPartyManager::FindPartyMemberByName(
    const Party&     party,
    std::string_view name) const
{
    for (std::uint32_t memberActorId : party.memberActorIds)
    {
        auto memberName = sessionNames_.find(memberActorId);
        if (memberName != sessionNames_.end() && memberName->second == name)
        {
            return memberActorId;
        }
    }

    return std::nullopt;
}

std::optional<std::uint32_t> WorldPartyManager::FindConnectedMember(const Party& party) const
{
    for (std::uint32_t memberActorId : party.memberActorIds)
    {
        if (HasSession(memberActorId))
        {
            return memberActorId;
        }
    }
    return std::nullopt;
}

WorldPartySnapshot WorldPartyManager::Snapshot(const Party& party) const
{
    return WorldPartySnapshot{ party.groupId, party.leaderActorId, party.memberActorIds };
}

WorldPartyResult WorldPartyManager::MissingSessionResult(
    WorldPartyOperation operation,
    std::uint32_t       actorId,
    std::uint32_t       targetActorId) const
{
    return { operation, WorldPartyError::MissingSession, actorId, targetActorId, {} };
}

void WorldPartyManager::RemoveMemberFromParty(Party& party, std::uint32_t sessionId)
{
    party.memberActorIds.erase(
        std::remove(party.memberActorIds.begin(), party.memberActorIds.end(), sessionId),
        party.memberActorIds.end());
    playerPartyLookup_.erase(sessionId);

    if (party.leaderActorId == sessionId)
    {
        RemovePartyRecruitment(party.groupId);
        party.leaderActorId = FindConnectedMember(party).value_or(0);
        ++party.leadershipGeneration;
    }
}

void WorldPartyManager::DeleteParty(std::uint64_t groupId)
{
    RemovePartyRecruitment(groupId);
    auto found = parties_.find(groupId);
    if (found == parties_.end())
    {
        return;
    }

    for (std::uint32_t memberActorId : found->second.memberActorIds)
    {
        playerPartyLookup_.erase(memberActorId);
    }

    parties_.erase(found);
}

namespace
{

std::string FoldRecruitmentText(std::string_view value)
{
    std::string folded(value);
    std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char ch)
                   {
                       return static_cast<char>(std::tolower(ch));
                   });
    return folded;
}

} // namespace

bool WorldPartyManager::StartRecruitment(std::uint32_t                                      actorId,
                                         const protocol::map::StartRecruitingRequestPacket& request,
                                         RecruitmentTime                                    now)
{
    PurgeRecruitment(now);
    const Party* party         = FindPartyForMember(actorId);
    const auto   recruiterName = GetSessionName(actorId);
    if (!HasSession(actorId) || party == nullptr || party->leaderActorId != actorId ||
        !recruiterName.has_value() || recruiterName->empty())
    {
        return false;
    }
    const std::uint8_t levelCap = request.purposeId == protocol::map::kRecruitmentSeekPartyPurposeId
                                      ? protocol::map::kRecruitmentSeekPartyLevelCap
                                      : 100;
    std::size_t        slots    = 0;
    for (const auto& requirement : request.requirements)
    {
        slots += requirement.num;
        if (requirement.minLvl > levelCap || requirement.maxLvl > levelCap ||
            (requirement.maxLvl != 0 && requirement.minLvl > requirement.maxLvl))
        {
            return false;
        }
    }
    if (slots == 0 || slots + party->memberActorIds.size() > kPartyMemberLimit)
    {
        return false;
    }
    RecruitmentListing listing;
    // Never recycle a key within this process, including across listing replacement.
    if (nextRecruitmentKey_ == 0 || nextRecruitmentKey_ >= (1ULL << 53))
    {
        return false;
    }
    listing.key = nextRecruitmentKey_++;
    EndRecruitment(actorId);
    listing.ownerActorId          = actorId;
    listing.partyGroupId          = party->groupId;
    listing.leadershipGeneration  = party->leadershipGeneration;
    listing.ownerGeneration       = registrationGenerations_.at(actorId);
    listing.targetSize            = party->memberActorIds.size() + slots;
    listing.started               = now;
    listing.details.recruiterName = recruiterName->substr(0, 31);
    listing.details.comment       = request.comment.substr(0, protocol::map::kRecruitmentCommentMaxLength);
    listing.details.purposeId     = request.purposeId;
    listing.details.locationId    = request.locationId;
    listing.details.subTaskId     = request.subTaskId;
    listing.details.requirements  = request.requirements;
    recruitment_.emplace(listing.key, std::move(listing));
    return true;
}

void WorldPartyManager::EndRecruitment(std::uint32_t actorId)
{
    std::vector<std::pair<std::uint64_t, std::uint64_t>> listings;
    for (const auto& [key, listing] : recruitment_)
    {
        if (listing.ownerActorId == actorId)
        {
            listings.emplace_back(key, listing.ownerGeneration);
        }
    }
    for (const auto& [key, generation] : listings)
    {
        RemoveRecruitmentListing(key, generation);
    }
}

void WorldPartyManager::RemovePartyRecruitment(std::uint64_t groupId)
{
    std::erase_if(recruitment_, [this, groupId](const auto& entry)
                  {
                      if (entry.second.partyGroupId != groupId)
                      {
                          return false;
                      }
                      RecordRecruitmentRemoval(entry.second);
                      return true;
                  });
    std::erase_if(recruitmentJoins_, [this](const auto& entry)
                  {
                      return !recruitment_.contains(entry.second.key);
                  });
}

void WorldPartyManager::PurgeRecruitment(RecruitmentTime now)
{
    std::erase_if(recruitment_, [this, now](const auto& entry)
                  {
                      const auto&  listing = entry.second;
                      const Party* party   = FindPartyForMember(listing.ownerActorId);
                      const bool   removed = now - listing.started >= kRecruitmentLifetime ||
                                             !HasSession(listing.ownerActorId) || party == nullptr ||
                                             registrationGenerations_.at(listing.ownerActorId) != listing.ownerGeneration ||
                                             party->groupId != listing.partyGroupId ||
                                             party->leaderActorId != listing.ownerActorId ||
                                             party->leadershipGeneration != listing.leadershipGeneration ||
                                             party->memberActorIds.size() >= listing.targetSize ||
                                             party->memberActorIds.size() >= kPartyMemberLimit;
                      if (removed)
                      {
                          RecordRecruitmentRemoval(listing);
                      }
                      return removed;
                  });
    std::erase_if(recruitmentJoins_, [this, now](const auto& entry)
                  {
                      return entry.second.expires <= now || !recruitment_.contains(entry.second.key);
                  });
}

void WorldPartyManager::RecordRecruitmentRemoval(const RecruitmentListing& listing)
{
    recruitmentStateResets_.push_back(listing.ownerActorId);
    const auto party = parties_.find(listing.partyGroupId);
    if (party != parties_.end())
    {
        recruitmentStateResets_.insert(recruitmentStateResets_.end(),
                                       party->second.memberActorIds.begin(),
                                       party->second.memberActorIds.end());
    }
}

std::vector<std::uint32_t> WorldPartyManager::TakeRecruitmentStateResets(RecruitmentTime now)
{
    PurgeRecruitment(now);
    auto resets = std::exchange(recruitmentStateResets_, {});
    std::sort(resets.begin(), resets.end());
    resets.erase(std::unique(resets.begin(), resets.end()), resets.end());
    // A replacement listing or a new recruiting party supersedes the queued reset.
    std::erase_if(resets, [this](std::uint32_t actorId)
                  {
                      const Party* party = FindPartyForMember(actorId);
                      return std::any_of(recruitment_.begin(), recruitment_.end(), [party](const auto& entry)
                                         {
                                             return party != nullptr && party->groupId == entry.second.partyGroupId;
                                         });
                  });
    return resets;
}

protocol::map::RecruitmentSearchRow WorldPartyManager::RecruitmentRow(
    const RecruitmentListing& listing, std::size_t requirementIndex) const
{
    const Party*                        party       = FindPartyForMember(listing.ownerActorId);
    const auto&                         requirement = listing.details.requirements[requirementIndex];
    protocol::map::RecruitmentSearchRow row;
    // The native client echoes these five words verbatim; their contents are server-owned.
    // xivl-client-structs:docs/search-recruitment-wire-contract.md#recruitment-list-and-answer
    row.key           = { static_cast<std::uint32_t>(listing.key), static_cast<std::uint32_t>(listing.key >> 32), listing.ownerActorId, static_cast<std::uint32_t>(listing.partyGroupId), static_cast<std::uint32_t>(listing.partyGroupId >> 32) };
    row.purposeId     = listing.details.purposeId;
    row.locationId    = listing.details.subTaskId != 0 ? listing.details.subTaskId : listing.details.locationId;
    row.discipleId    = requirement.discipleId;
    row.classjobId    = requirement.classjobId;
    row.demand        = static_cast<std::uint8_t>(listing.targetSize);
    row.current       = static_cast<std::uint8_t>(party->memberActorIds.size());
    row.recruiterName = listing.details.recruiterName;
    return row;
}

std::optional<protocol::map::RecruitmentSearchRow> WorldPartyManager::RecruitmentState(
    std::uint32_t actorId, RecruitmentTime now)
{
    PurgeRecruitment(now);
    const Party* party = FindPartyForMember(actorId);
    for (const auto& [key, listing] : recruitment_)
    {
        if (party != nullptr && party->groupId == listing.partyGroupId)
        {
            return RecruitmentRow(listing);
        }
    }
    return std::nullopt;
}

WorldRecruitmentSearch WorldPartyManager::SearchRecruitment(
    const protocol::map::RecruitmentSearchRequestPacket& request, RecruitmentTime now)
{
    PurgeRecruitment(now);
    std::vector<const RecruitmentListing*> listings;
    for (const auto& [key, listing] : recruitment_)
    {
        listings.push_back(&listing);
    }
    std::sort(listings.begin(), listings.end(), [](const auto* left, const auto* right)
              {
                  return left->key > right->key;
              });
    WorldRecruitmentSearch result;
    auto                   text        = FoldRecruitmentText(request.text);
    const auto             first       = text.find_first_not_of(" \t\r\n");
    text                               = first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    const bool          categoryOnly   = request.classMode == protocol::map::kRecruitmentSearchCategoryMode;
    const bool          noSelection    = categoryOnly && request.discipleId == protocol::map::kRecruitmentSearchNoSelection &&
                                         request.classjobId == protocol::map::kRecruitmentSearchNoSelection;
    const std::uint32_t wantedCategory = noSelection ? 0 : request.discipleId;
    const std::uint32_t wantedClass    = categoryOnly ? 0 : request.classjobId;
    const bool          filterLevel    = request.classMode == protocol::map::kRecruitmentSearchClassMode &&
                                         request.level > 0 && request.level < protocol::map::kRecruitmentSearchAnyLevel;
    for (const auto* listing : listings)
    {
        const auto& details = listing->details;
        if ((request.purposeId != 0 && request.purposeId != details.purposeId) ||
            (request.locationId != 0 && request.locationId != details.locationId && request.locationId != details.subTaskId) ||
            (!text.empty() && FoldRecruitmentText(details.recruiterName).find(text) == std::string::npos &&
             FoldRecruitmentText(details.comment).find(text) == std::string::npos))
        {
            continue;
        }
        // A slot takes a class and level as the client's join check does:
        // xivl-client-scripts:docs/party-recruitment-search-filters.md#join-check
        int         bestScore = -1;
        std::size_t bestIndex = 0;
        for (std::size_t index = 0; index < details.requirements.size(); ++index)
        {
            const auto& requirement = details.requirements[index];
            if (requirement.num == 0 ||
                (wantedCategory != 0 && requirement.discipleId != 0 && requirement.discipleId != wantedCategory) ||
                (wantedClass != 0 && requirement.classjobId != 0 && requirement.classjobId != wantedClass))
            {
                continue;
            }
            if (filterLevel &&
                ((requirement.minLvl != 0 && request.level < requirement.minLvl) ||
                 (requirement.maxLvl != 0 && request.level > requirement.maxLvl)))
            {
                continue;
            }
            const int score = (wantedClass != 0 && wantedClass == requirement.classjobId ? 2 : 0) +
                              (wantedCategory != 0 && wantedCategory == requirement.discipleId ? 1 : 0);
            if (score > bestScore)
            {
                bestScore = score;
                bestIndex = index;
            }
        }
        if (bestScore < 0)
        {
            continue;
        }
        ++result.totalCount;
        if (result.rows.size() < protocol::map::kRecruitmentSearchCapacity)
        {
            result.rows.push_back(RecruitmentRow(*listing, bestIndex));
        }
    }
    return result;
}

std::optional<protocol::map::CurrentRecruitmentDetailsPacket> WorldPartyManager::RecruitmentDetails(
    std::uint64_t key, RecruitmentTime now)
{
    PurgeRecruitment(now);
    const auto listing = recruitment_.find(key);
    if (listing == recruitment_.end())
    {
        return std::nullopt;
    }
    auto details             = listing->second.details;
    details.remainingSeconds = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::seconds>(kRecruitmentLifetime - (now - listing->second.started)).count());
    // Members who joined since the listing started fill the slots in order,
    // each up to its requested count. The leader and earlier members are not
    // slot openings; the search row's party total counts them.
    std::size_t openings = 0;
    for (const auto& requirement : details.requirements)
    {
        openings += requirement.num;
    }
    const Party*      party   = FindPartyForMember(listing->second.ownerActorId);
    const std::size_t members = party != nullptr ? party->memberActorIds.size() : 0;
    const std::size_t before  = listing->second.targetSize - std::min(openings, listing->second.targetSize);
    std::size_t       joined  = members > before ? members - before : 0;
    for (std::size_t index = 0; index < details.requirements.size(); ++index)
    {
        const std::size_t filled     = std::min<std::size_t>(joined, details.requirements[index].num);
        details.currentCounts[index] = static_cast<std::uint8_t>(filled);
        joined -= filled;
    }
    return details;
}

WorldRecruitmentPreparation WorldPartyManager::PrepareRecruitmentAcceptance(
    std::uint32_t actorId, const protocol::map::RecruitingAcceptedPacket& request, RecruitmentTime now)
{
    PurgeRecruitment(now);
    WorldRecruitmentPreparation result;
    result.expiredInviteRelations = ExpireInvites(actorId, actorId);
    const auto key                = static_cast<std::uint64_t>(request.key[0]) | (static_cast<std::uint64_t>(request.key[1]) << 32);
    const auto listing            = recruitment_.find(key);
    if (listing != recruitment_.end() && RecruitmentRow(listing->second).key == request.key)
    {
        result.candidate = PrepareRecruitmentCandidate(actorId, key, now, false);
    }
    return result;
}

WorldRecruitmentPreparation WorldPartyManager::PrepareRecruitmentJoin(
    std::uint32_t actorId, std::string_view recruiterName, RecruitmentTime now)
{
    PurgeRecruitment(now);
    WorldRecruitmentPreparation result;
    const auto                  found = recruitmentJoins_.find(actorId);
    if (found == recruitmentJoins_.end())
    {
        return result;
    }
    const auto authorization = found->second;
    recruitmentJoins_.erase(found);
    const auto listing = recruitment_.find(authorization.key);
    if (listing == recruitment_.end() || !HasSession(actorId) ||
        authorization.applicantGeneration != registrationGenerations_.at(actorId) ||
        FoldRecruitmentText(recruiterName) != FoldRecruitmentText(listing->second.details.recruiterName))
    {
        return result;
    }
    result.candidate = PrepareRecruitmentCandidate(actorId, authorization.key, now, true);
    if (result.candidate)
    {
        if (result.candidate->applicantPartyGroupId != authorization.applicantPartyGroupId)
        {
            CancelRecruitmentDecision(*result.candidate, false, false);
            result.candidate.reset();
        }
        else
        {
            result.candidate->deadline = std::min(result.candidate->deadline, authorization.expires);
        }
    }
    return result;
}

std::optional<WorldRecruitmentCandidate> WorldPartyManager::PrepareRecruitmentCandidate(
    std::uint32_t actorId, std::uint64_t key, RecruitmentTime now, bool finalJoin)
{
    const auto   found     = recruitment_.find(key);
    const Party* applicant = FindPartyForMember(actorId);
    if (found == recruitment_.end() || !HasSession(actorId) || applicant == nullptr ||
        applicant->memberActorIds.size() != 1 || found->second.ownerActorId == actorId ||
        GetInviteRelation(actorId).has_value() || nextRecruitmentDecisionId_ == 0)
    {
        return std::nullopt;
    }
    const auto&               listing = found->second;
    WorldRecruitmentCandidate candidate{
        nextRecruitmentDecisionId_++, finalJoin, key, listing.ownerActorId, actorId, listing.ownerGeneration, registrationGenerations_.at(actorId), listing.partyGroupId, listing.leadershipGeneration, applicant->groupId, std::min(now + kRecruitmentJoinLifetime, listing.started + kRecruitmentLifetime)
    };
    recruitmentDecisions_[actorId] = candidate.decisionId;
    return candidate;
}

WorldRecruitmentPreparation WorldPartyManager::PreparePartyInviteAcceptance(
    std::uint32_t actorId, std::uint64_t invitationKey, RecruitmentTime now)
{
    WorldRecruitmentPreparation result;
    const auto                  invite = pendingPartyInvites_.find(actorId);
    if (invite == pendingPartyInvites_.end() || invite->second.relationGroupId != invitationKey || nextRecruitmentDecisionId_ == 0)
    {
        return result;
    }
    const auto& pending = invite->second;
    result.candidate    = WorldRecruitmentCandidate{
        nextRecruitmentDecisionId_++, true, invitationKey, pending.inviterActorId, actorId, pending.inviterGeneration, pending.inviteeGeneration, pending.partyGroupId, pending.leadershipGeneration, pending.inviteePartyGroupId, std::min(now + kRecruitmentJoinLifetime, pending.expiresAt), true
    };
    recruitmentDecisions_[actorId] = result.candidate->decisionId;
    return result;
}

bool WorldPartyManager::RevalidateRecruitmentDecision(const WorldRecruitmentCandidate& candidate, RecruitmentTime now)
{
    if (candidate.partyInvite)
    {
        const auto   decision  = recruitmentDecisions_.find(candidate.applicantActorId);
        const auto   invite    = pendingPartyInvites_.find(candidate.applicantActorId);
        const Party* poster    = FindPartyForMember(candidate.posterActorId);
        const Party* applicant = FindPartyForMember(candidate.applicantActorId);
        return now < candidate.deadline && decision != recruitmentDecisions_.end() && decision->second == candidate.decisionId &&
               invite != pendingPartyInvites_.end() && invite->second.relationGroupId == candidate.listingKey && now < invite->second.expiresAt &&
               HasSession(candidate.posterActorId) && HasSession(candidate.applicantActorId) &&
               registrationGenerations_.at(candidate.posterActorId) == candidate.posterGeneration &&
               registrationGenerations_.at(candidate.applicantActorId) == candidate.applicantGeneration &&
               poster != nullptr && poster->groupId == candidate.partyGroupId && poster->leaderActorId == candidate.posterActorId &&
               poster->leadershipGeneration == candidate.leadershipGeneration &&
               applicant != nullptr && applicant->groupId == candidate.applicantPartyGroupId &&
               (applicant->groupId == poster->groupId || (applicant->memberActorIds.size() == 1 && poster->memberActorIds.size() < kPartyMemberLimit));
    }
    PurgeRecruitment(now);
    const auto   decision  = recruitmentDecisions_.find(candidate.applicantActorId);
    const auto   listing   = recruitment_.find(candidate.listingKey);
    const Party* applicant = FindPartyForMember(candidate.applicantActorId);
    return now < candidate.deadline && decision != recruitmentDecisions_.end() && decision->second == candidate.decisionId &&
           listing != recruitment_.end() && listing->second.ownerActorId == candidate.posterActorId &&
           listing->second.ownerGeneration == candidate.posterGeneration && listing->second.partyGroupId == candidate.partyGroupId &&
           listing->second.leadershipGeneration == candidate.leadershipGeneration &&
           HasSession(candidate.applicantActorId) && registrationGenerations_.at(candidate.applicantActorId) == candidate.applicantGeneration &&
           applicant != nullptr && applicant->groupId == candidate.applicantPartyGroupId && applicant->memberActorIds.size() == 1 &&
           !GetInviteRelation(candidate.applicantActorId).has_value();
}

WorldPartyResult WorldPartyManager::AcceptRecruitmentDecision(const WorldRecruitmentCandidate& candidate, RecruitmentTime now)
{
    WorldPartyResult refused{ WorldPartyOperation::PartyInviteAccepted, WorldPartyError::InvalidOperation, candidate.applicantActorId, 0, {} };
    if (!RevalidateRecruitmentDecision(candidate, now))
    {
        auto canceled = CancelRecruitmentDecision(candidate, false, false);
        return candidate.partyInvite ? canceled : refused;
    }
    recruitmentDecisions_.erase(candidate.applicantActorId);
    if (candidate.partyInvite)
    {
        const auto pending = pendingPartyInvites_.at(candidate.applicantActorId);
        pendingPartyInvites_.erase(candidate.applicantActorId);
        auto result           = ResolveInviteResult(candidate.applicantActorId, pending, 1);
        result.inviteRelation = MakeInviteRelation(candidate.applicantActorId, pending);
        return result;
    }
    if (!candidate.finalJoin)
    {
        recruitmentJoins_[candidate.applicantActorId] = {
            candidate.listingKey, candidate.applicantGeneration, candidate.applicantPartyGroupId, now + kRecruitmentJoinLifetime
        };
        return { WorldPartyOperation::None, WorldPartyError::None, candidate.applicantActorId, candidate.posterActorId, {} };
    }
    const PendingPartyInvite pending{
        candidate.posterActorId, candidate.partyGroupId, 0, candidate.posterGeneration, candidate.applicantGeneration, candidate.applicantPartyGroupId, candidate.leadershipGeneration
    };
    auto result = ResolveInviteResult(candidate.applicantActorId, pending, 1);
    PurgeRecruitment(now);
    return result;
}

WorldPartyResult WorldPartyManager::CancelRecruitmentDecision(const WorldRecruitmentCandidate& candidate, bool posterRestricted, bool applicantRestricted)
{
    WorldPartyResult result{ WorldPartyOperation::PartyInviteAccepted, WorldPartyError::InvalidOperation, candidate.applicantActorId, 0, {} };
    if (candidate.partyInvite)
    {
        const auto invite = pendingPartyInvites_.find(candidate.applicantActorId);
        if (invite != pendingPartyInvites_.end() && invite->second.relationGroupId == candidate.listingKey)
        {
            result.inviteRelation  = MakeInviteRelation(candidate.applicantActorId, invite->second);
            const Party* poster    = FindPartyForMember(candidate.posterActorId);
            const Party* applicant = FindPartyForMember(candidate.applicantActorId);
            if (poster && poster->groupId == candidate.partyGroupId && poster->memberActorIds.size() >= kPartyMemberLimit &&
                applicant && applicant->groupId != poster->groupId)
            {
                result.error = WorldPartyError::PartyFull;
            }
            pendingPartyInvites_.erase(invite);
        }
    }
    const auto decision = recruitmentDecisions_.find(candidate.applicantActorId);
    if (decision != recruitmentDecisions_.end() && decision->second == candidate.decisionId)
    {
        recruitmentDecisions_.erase(decision);
        if (applicantRestricted && !candidate.partyInvite)
        {
            recruitmentJoins_.erase(candidate.applicantActorId);
        }
    }
    if (posterRestricted && !candidate.partyInvite)
    {
        RemoveRecruitmentListing(candidate.listingKey, candidate.posterGeneration);
    }
    return result;
}

void WorldPartyManager::RemoveRecruitmentListing(std::uint64_t key, std::uint64_t ownerGeneration)
{
    const auto listing = recruitment_.find(key);
    if (listing == recruitment_.end() || listing->second.ownerGeneration != ownerGeneration)
    {
        return;
    }
    RecordRecruitmentRemoval(listing->second);
    recruitment_.erase(listing);
    std::erase_if(recruitmentJoins_, [key](const auto& entry)
                  {
                      return entry.second.key == key;
                  });
}

} // namespace bahamut::world
