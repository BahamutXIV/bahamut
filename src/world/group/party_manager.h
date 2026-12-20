#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/s2c/0x01c7_recruitment_search_results.h"
#include "protocol/game/s2c/0x01c8_current_recruitment_details.h"
#include "protocol/game/support/group_wire.h"
#include "world_group_id_allocator.h"

namespace bahamut::world
{

inline constexpr std::size_t kPartyMemberLimit = 8;
// Server calibration: unanswered invitations live for 60 seconds.
inline constexpr auto kPartyInviteLifetime = std::chrono::seconds(60);
// Listing and accepted-join lifetimes are server policy.
inline constexpr auto kRecruitmentLifetime     = std::chrono::minutes(60);
inline constexpr auto kRecruitmentJoinLifetime = std::chrono::seconds(15);
using RecruitmentTime                          = std::chrono::steady_clock::time_point;

struct WorldRecruitmentSearch
{
    std::vector<protocol::map::RecruitmentSearchRow> rows;
    std::uint32_t                                    totalCount = 0;
};

// The pending invite is a type 50001 relation group whose variableCommand
// names the party group type.
inline constexpr std::uint32_t kPartyInviteRelationGroupType = 50001;
inline constexpr std::uint32_t kPartyInviteRelationCommand   = protocol::game::support::GROUP_TYPE_PARTY;

enum class WorldPartyError
{
    None,
    MissingSession,
    MissingParty,
    MissingPendingInvite,
    InvalidGroupType,
    NotLeader,
    NotMember,
    InvalidOperation,
    PendingInvite,
    PartyFull,
    InviteExpired
};

enum class WorldPartyOperation
{
    None,
    PartyInviteByName,
    PartyInviteByActorId,
    PartyInviteAccepted,
    PartyInviteRejected,
    PartyLeaderPromoted,
    PartyMemberOusted,
    PartyLeft,
    PartyDisbanded
};

struct WorldPartySnapshot
{
    std::uint64_t              groupId       = 0;
    std::uint32_t              leaderActorId = 0;
    std::vector<std::uint32_t> memberActorIds;
};

struct WorldPartyInviteRelation
{
    std::uint64_t groupId        = 0;
    std::uint32_t inviterActorId = 0;
    std::uint32_t inviteeActorId = 0;
};

struct WorldPartyResult
{
    WorldPartyOperation             operation     = WorldPartyOperation::None;
    WorldPartyError                 error         = WorldPartyError::None;
    std::uint32_t                   actorId       = 0;
    std::uint32_t                   targetActorId = 0;
    std::vector<WorldPartySnapshot> dirtyParties;
    // Set when an invite opens a relation, and when a result consumes one.
    std::optional<WorldPartyInviteRelation> inviteRelation;
    std::vector<WorldPartyInviteRelation>   expiredInviteRelations;
    // The name typed for a by-name invite, kept when no session has it.
    std::string targetName;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldRecruitmentAcceptance
{
    bool accepted = false;
    // Lapsed normal invitations removed before the admission check.
    std::vector<WorldPartyInviteRelation> expiredInviteRelations;
};

struct WorldRecruitmentCandidate
{
    std::uint64_t   decisionId            = 0;
    bool            finalJoin             = false;
    std::uint64_t   listingKey            = 0;
    std::uint32_t   posterActorId         = 0;
    std::uint32_t   applicantActorId      = 0;
    std::uint64_t   posterGeneration      = 0;
    std::uint64_t   applicantGeneration   = 0;
    std::uint64_t   partyGroupId          = 0;
    std::uint64_t   leadershipGeneration  = 0;
    std::uint64_t   applicantPartyGroupId = 0;
    RecruitmentTime deadline;
    bool            partyInvite = false;
};

struct WorldRecruitmentPreparation
{
    std::optional<WorldRecruitmentCandidate> candidate;
    std::vector<WorldPartyInviteRelation>    expiredInviteRelations;
};

class WorldPartyManager
{
public:
    using Clock = std::chrono::steady_clock;
    using Now   = std::function<Clock::time_point()>;

    explicit WorldPartyManager(
        std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator = nullptr,
        Now                                    now              = []
        {
            return Clock::now();
        });

    // Membership survives final unregister; dirty snapshots describe presence/election changes.
    WorldPartyResult RegisterSession(std::uint32_t sessionId, std::uint64_t registrationGeneration = 0);
    WorldPartyResult UnregisterSession(std::uint32_t sessionId);
    void             SetSessionName(std::uint32_t sessionId, std::string_view name);

    [[nodiscard]] bool                              HasSession(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<std::string>        GetSessionName(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<std::uint32_t>      FindSessionByName(std::string_view name) const;
    [[nodiscard]] std::optional<WorldPartySnapshot> GetPartySnapshot(std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<WorldPartySnapshot> GetPartySnapshotByGroupId(std::uint64_t groupId) const;
    // Finds the pending invite relation naming the actor as inviter or invitee.
    [[nodiscard]] std::optional<WorldPartyInviteRelation> GetInviteRelation(std::uint32_t actorId) const;
    // A leader can hold several open invites.
    [[nodiscard]] std::vector<WorldPartyInviteRelation>   GetInviteRelations(std::uint32_t actorId) const;
    [[nodiscard]] std::optional<WorldPartyInviteRelation> GetInviteRelationByGroupId(
        std::uint64_t groupId) const;

    [[nodiscard]] WorldPartyResult InviteByName(std::uint32_t inviterActorId, std::string_view inviteeName);
    [[nodiscard]] WorldPartyResult InviteByActorId(std::uint32_t inviterActorId, std::uint32_t inviteeActorId);
    [[nodiscard]] WorldPartyResult HandleInviteResult(
        std::uint32_t inviteeActorId,
        std::uint32_t groupType,
        std::uint32_t resultCode);

    [[nodiscard]] WorldPartyResult PromoteByName(std::uint32_t requesterActorId, std::string_view targetName);
    [[nodiscard]] WorldPartyResult PromoteByActorId(std::uint32_t requesterActorId, std::uint32_t targetActorId);
    [[nodiscard]] WorldPartyResult OustByName(std::uint32_t requesterActorId, std::string_view targetName);
    [[nodiscard]] WorldPartyResult OustByActorId(std::uint32_t requesterActorId, std::uint32_t targetActorId);
    [[nodiscard]] WorldPartyResult Leave(std::uint32_t requesterActorId);
    [[nodiscard]] WorldPartyResult Disband(std::uint32_t requesterActorId);

    // A trust is a client-less member owned by a registered session. It
    // never registers, never leads, and is dropped when its owner leaves,
    // is ousted, disbands the party, or unregisters.
    [[nodiscard]] WorldPartyResult             AddTrustMember(std::uint32_t ownerSessionId, std::uint32_t trustActorId, std::string_view name);
    [[nodiscard]] WorldPartyResult             RemoveTrustMember(std::uint32_t ownerSessionId, std::uint32_t trustActorId);
    [[nodiscard]] bool                         IsTrust(std::uint32_t actorId) const;
    [[nodiscard]] std::optional<std::uint32_t> GetTrustOwner(std::uint32_t trustActorId) const;

    [[nodiscard]] bool StartRecruitment(
        std::uint32_t                                      actorId,
        const protocol::map::StartRecruitingRequestPacket& request,
        RecruitmentTime                                    now = std::chrono::steady_clock::now());
    void                                     EndRecruitment(std::uint32_t actorId);
    [[nodiscard]] std::vector<std::uint32_t> TakeRecruitmentStateResets(
        RecruitmentTime now = std::chrono::steady_clock::now());
    [[nodiscard]] std::optional<protocol::map::RecruitmentSearchRow> RecruitmentState(
        std::uint32_t actorId, RecruitmentTime now = std::chrono::steady_clock::now());
    [[nodiscard]] WorldRecruitmentSearch SearchRecruitment(
        const protocol::map::RecruitmentSearchRequestPacket& request,
        RecruitmentTime                                      now = std::chrono::steady_clock::now());
    [[nodiscard]] std::optional<protocol::map::CurrentRecruitmentDetailsPacket> RecruitmentDetails(
        std::uint64_t key, RecruitmentTime now = std::chrono::steady_clock::now());
    [[nodiscard]] WorldRecruitmentPreparation PrepareRecruitmentAcceptance(
        std::uint32_t                                  actorId,
        const protocol::map::RecruitingAcceptedPacket& request,
        RecruitmentTime                                now);
    [[nodiscard]] WorldRecruitmentPreparation PrepareRecruitmentJoin(
        std::uint32_t    actorId,
        std::string_view recruiterName,
        RecruitmentTime  now);
    [[nodiscard]] bool                        RevalidateRecruitmentDecision(const WorldRecruitmentCandidate& candidate, RecruitmentTime now);
    [[nodiscard]] WorldRecruitmentPreparation PreparePartyInviteAcceptance(
        std::uint32_t actorId, std::uint64_t invitationKey, RecruitmentTime now);

private:
    friend struct WorldPartyManagerTestAccess;
    friend struct WorldClientSessionRegistryTestAccess;
    friend class WorldClientSessionRegistry;

    [[nodiscard]] WorldPartyResult                         AcceptRecruitmentDecision(const WorldRecruitmentCandidate& candidate, RecruitmentTime now);
    WorldPartyResult                                       CancelRecruitmentDecision(const WorldRecruitmentCandidate& candidate, bool posterRestricted, bool applicantRestricted);
    void                                                   RemoveRecruitmentListing(std::uint64_t key, std::uint64_t ownerGeneration);
    [[nodiscard]] std::optional<WorldRecruitmentCandidate> PrepareRecruitmentCandidate(
        std::uint32_t actorId, std::uint64_t key, RecruitmentTime now, bool finalJoin);

    struct Party
    {
        std::uint64_t              groupId              = 0;
        std::uint32_t              leaderActorId        = 0;
        std::uint64_t              leadershipGeneration = 0;
        std::vector<std::uint32_t> memberActorIds;
    };

    struct PendingPartyInvite
    {
        std::uint32_t     inviterActorId       = 0;
        std::uint64_t     partyGroupId         = 0;
        std::uint64_t     relationGroupId      = 0;
        std::uint64_t     inviterGeneration    = 0;
        std::uint64_t     inviteeGeneration    = 0;
        std::uint64_t     inviteePartyGroupId  = 0;
        std::uint64_t     leadershipGeneration = 0;
        Clock::time_point expiresAt;
    };

    [[nodiscard]] std::vector<WorldPartyInviteRelation> ExpireInvites(
        std::uint32_t actorId, std::uint32_t otherActorId);

    struct RecruitmentListing
    {
        std::uint64_t                                  key                  = 0;
        std::uint32_t                                  ownerActorId         = 0;
        std::uint64_t                                  partyGroupId         = 0;
        std::uint64_t                                  leadershipGeneration = 0;
        std::uint64_t                                  ownerGeneration      = 0;
        std::size_t                                    targetSize           = 0;
        RecruitmentTime                                started;
        protocol::map::CurrentRecruitmentDetailsPacket details;
    };

    struct RecruitmentJoin
    {
        std::uint64_t   key                   = 0;
        std::uint64_t   applicantGeneration   = 0;
        std::uint64_t   applicantPartyGroupId = 0;
        RecruitmentTime expires;
    };

    void                                              PurgeRecruitment(RecruitmentTime now);
    void                                              RemovePartyRecruitment(std::uint64_t groupId);
    void                                              RecordRecruitmentRemoval(const RecruitmentListing& listing);
    [[nodiscard]] protocol::map::RecruitmentSearchRow RecruitmentRow(
        const RecruitmentListing& listing, std::size_t requirementIndex = 0) const;

    [[nodiscard]] static WorldPartyInviteRelation MakeInviteRelation(
        std::uint32_t             inviteeActorId,
        const PendingPartyInvite& pending);
    [[nodiscard]] WorldPartyResult ResolveInviteResult(
        std::uint32_t             inviteeActorId,
        const PendingPartyInvite& pending,
        std::uint32_t             resultCode);

    [[nodiscard]] Party&                       EnsurePartyForSession(std::uint32_t sessionId);
    [[nodiscard]] Party*                       FindPartyForMember(std::uint32_t sessionId);
    [[nodiscard]] const Party*                 FindPartyForMember(std::uint32_t sessionId) const;
    [[nodiscard]] bool                         ContainsMember(const Party& party, std::uint32_t sessionId) const;
    [[nodiscard]] std::optional<std::uint32_t> FindPartyMemberByName(
        const Party&     party,
        std::string_view name) const;
    [[nodiscard]] std::optional<std::uint32_t> FindConnectedMember(const Party& party) const;
    [[nodiscard]] WorldPartySnapshot           Snapshot(const Party& party) const;
    [[nodiscard]] WorldPartyResult             MissingSessionResult(
        WorldPartyOperation operation,
        std::uint32_t       actorId,
        std::uint32_t       targetActorId = 0) const;

    void RemoveMemberFromParty(Party& party, std::uint32_t sessionId);
    void DeleteParty(std::uint64_t groupId);
    // Erases one trust from its party and every trust table; the party is not snapshotted.
    void ReleaseTrust(std::uint32_t trustActorId);
    void ReleaseTrustsOf(std::uint32_t ownerSessionId);

    std::shared_ptr<WorldGroupIdAllocator>           groupIdAllocator_;
    Now                                              now_;
    std::unordered_map<std::uint32_t, std::uint64_t> registrationGenerations_;
    std::uint64_t                                    nextRegistrationGeneration_ = 1;
    // Cached membership names; sessionIdsByName_ indexes live registrations only.
    std::unordered_map<std::uint32_t, std::string> sessionNames_;
    // Trust actor id to the owning session id. Trusts are absent from registrationGenerations_ and sessionIdsByName_.
    std::unordered_map<std::uint32_t, std::uint32_t>      trustOwners_;
    std::unordered_map<std::string, std::uint32_t>        sessionIdsByName_;
    std::unordered_map<std::uint64_t, Party>              parties_;
    std::unordered_map<std::uint32_t, std::uint64_t>      playerPartyLookup_;
    std::unordered_map<std::uint32_t, PendingPartyInvite> pendingPartyInvites_;
    std::unordered_map<std::uint64_t, RecruitmentListing> recruitment_;
    std::unordered_map<std::uint32_t, RecruitmentJoin>    recruitmentJoins_;
    std::vector<std::uint32_t>                            recruitmentStateResets_;
    std::unordered_map<std::uint32_t, std::uint64_t>      recruitmentDecisions_;
    std::uint64_t                                         nextRecruitmentDecisionId_ = 1;
    // Opaque row keys remain exactly representable through client Lua numbers.
    std::uint64_t nextRecruitmentKey_ = 1;
};

} // namespace bahamut::world
