#pragma once

#include "protocol/game/support/search_types.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bahamut::ipc
{

// These payloads generate MessageType and serialization support in ipc_stubs.h.
struct EmptyStruct
{
};

using PeerNonce = std::array<std::uint8_t, 16>;

struct PeerHello
{
    PeerNonce mapNonce{};
};

struct PeerChallenge
{
    PeerNonce mapNonce{};
    PeerNonce peerIncarnation{};
};

struct PeerReady
{
    PeerNonce mapNonce{};
    PeerNonce peerIncarnation{};
};

struct PeerEstablished
{
    PeerNonce mapNonce{};
    PeerNonce peerIncarnation{};
};

struct ZoneTransferDestination
{
    std::uint32_t destinationZoneId    = 0;
    std::uint16_t destinationSpawnType = 0;
    float         destinationX         = 0.000F;
    float         destinationY         = 0.000F;
    float         destinationZ         = 0.000F;
    float         destinationRot       = 0.000F;
};

// An all-zero context means none. The serializer cannot count std::optional or
// std::array members in an aggregate, so the context is always present and its
// 128-bit IDs are scalar words.
struct AirshipTransferContext
{
    std::uint32_t characterId             = 0;
    std::uint64_t bookingIdWord0          = 0;
    std::uint64_t bookingIdWord1          = 0;
    std::uint64_t pendingVersion          = 0;
    std::uint64_t pendingOperationIdWord0 = 0;
    std::uint64_t pendingOperationIdWord1 = 0;

    bool operator==(const AirshipTransferContext&) const = default;
};

[[nodiscard]] inline bool ValidAirshipTransferContext(const AirshipTransferContext& context, std::uint32_t sessionId)
{
    return context.characterId == sessionId &&
           (context.bookingIdWord0 != 0 || context.bookingIdWord1 != 0) &&
           context.pendingVersion != 0 &&
           (context.pendingOperationIdWord0 != 0 || context.pendingOperationIdWord1 != 0);
}

[[nodiscard]] inline bool HasAirshipTransferContext(const AirshipTransferContext& context)
{
    return context != AirshipTransferContext{};
}

// Zero is reserved for login/logout; request-produced lifecycle traffic carries a nonzero ID.
struct ZoneRequestId
{
    std::uint64_t word0 = 0;
    std::uint64_t word1 = 0;

    [[nodiscard]] bool Valid() const
    {
        return word0 != 0 || word1 != 0;
    }

    bool operator==(const ZoneRequestId&) const = default;
};

// Native authority is independent of request and domain transaction identity.
struct AdmissionId
{
    std::uint64_t word0 = 0;
    std::uint64_t word1 = 0;

    [[nodiscard]] bool Valid() const
    {
        return word0 != 0 || word1 != 0;
    }

    bool operator==(const AdmissionId&) const = default;
};

struct AdmissionStatus
{
    AdmissionId   incarnation;
    AdmissionId   grant;
    std::uint64_t worldRegistrationGeneration = 0;
    std::uint64_t mapRegistrationGeneration   = 0;

    [[nodiscard]] bool Valid() const
    {
        return incarnation.Valid() && grant.Valid();
    }

    bool operator==(const AdmissionStatus&) const = default;
};

struct MapAdmissionQuery
{
    std::uint32_t sessionId = 0;
    AdmissionId   barrier;
};

struct MapAdmissionChallenge
{
    std::uint32_t sessionId = 0;
    AdmissionId   barrier;
    AdmissionId   incarnation;
    AdmissionId   challenge;
};

struct MapAdmissionConfirm
{
    std::uint32_t sessionId = 0;
    AdmissionId   barrier;
    AdmissionId   incarnation;
    AdmissionId   challenge;
    // The confirming World process. A Map that later hears a different World
    // ends the grants this one issued.
    AdmissionId worldIncarnation;
};

struct SessionBegin
{
    std::uint32_t          sessionId                   = 0;
    bool                   isLogin                     = false;
    std::uint16_t          activeLinkshellCrest        = 0;
    std::uint64_t          worldRegistrationGeneration = 0;
    AirshipTransferContext airshipTransfer;
    ZoneRequestId          requestId{};
    AdmissionStatus        admissionStatus;
    AdmissionStatus        sourceAdmissionStatus;
};

struct SessionBeginConfirm
{
    std::uint32_t          sessionId = 0;
    std::uint16_t          errorCode = 0;
    AirshipTransferContext airshipTransfer;
    ZoneRequestId          requestId{};
    AdmissionStatus        admissionStatus;
    AdmissionStatus        sourceAdmissionStatus;
    bool                   reloadOnly = false;
};

struct SessionEnd
{
    std::uint32_t           sessionId = 0;
    ZoneTransferDestination destination;
    std::uint64_t           worldRegistrationGeneration = 0;
    AirshipTransferContext  airshipTransfer;
    ZoneRequestId           requestId{};
    AdmissionStatus         admissionStatus;
    AdmissionStatus         destinationAdmissionStatus;
};

struct SessionEndConfirm
{
    std::uint32_t          sessionId                   = 0;
    std::uint16_t          errorCode                   = 0;
    std::uint32_t          destinationZone             = 0;
    std::uint64_t          worldRegistrationGeneration = 0;
    AirshipTransferContext airshipTransfer;
    ZoneRequestId          requestId{};
    AdmissionStatus        admissionStatus;
    AdmissionStatus        destinationAdmissionStatus;
};

struct WorldRequestZoneChange
{
    std::uint32_t           sessionId = 0;
    ZoneTransferDestination destination;
    // The requesting map's session registration generation, echoed in any WorldError.
    std::uint64_t          sessionGeneration = 0;
    AirshipTransferContext airshipTransfer;
    ZoneRequestId          requestId{};
    std::uint64_t          worldRegistrationGeneration = 0;
    AdmissionStatus        admissionStatus;
    AdmissionStatus        destinationAdmissionStatus;
};

struct MapAdmissionState
{
    std::uint32_t                       sessionId = 0;
    AdmissionId                         barrier;
    AdmissionId                         incarnation;
    bool                                accepted = false;
    bool                                ready    = false;
    AdmissionId                         grant;
    std::vector<WorldRequestZoneChange> publishedRequests;
};

struct MapAdmissionClosePublished
{
    std::uint32_t                       sessionId = 0;
    AdmissionId                         barrier;
    AdmissionId                         incarnation;
    std::vector<WorldRequestZoneChange> requests;
};

// World ends a barrier without admitting. The Map drops that barrier's grant
// unless a session already used it.
struct MapAdmissionRelease
{
    std::uint32_t sessionId = 0;
    AdmissionId   barrier;
    AdmissionId   incarnation;
};

struct MapDrainPendingSends
{
    std::uint32_t sessionId = 0;
};

struct WorldError
{
    std::uint32_t          sessionId         = 0;
    std::uint32_t          errorCode         = 0;
    std::uint64_t          sessionGeneration = 0;
    AirshipTransferContext airshipTransfer;
    ZoneRequestId          requestId{};
    AdmissionStatus        admissionStatus;
    AdmissionStatus        destinationAdmissionStatus;
    AdmissionStatus        sourceAdmissionStatus;
};

// Exact terminal request results; zero acknowledges completed admission or same-endpoint success.
inline constexpr std::uint32_t kWorldZoneChangeSucceeded               = 0;
inline constexpr std::uint32_t kWorldErrorZoneChangeBusy               = 5;
inline constexpr std::uint32_t kWorldErrorZoneChangeMissingRoute       = 1;
inline constexpr std::uint32_t kWorldErrorZoneChangeInvalidDestination = 2;
inline constexpr std::uint32_t kWorldErrorZoneChangeAirshipRefused     = 3;
// No handoff was installed, and this prepared identity cannot be retried in this ownership lifetime.
inline constexpr std::uint32_t kWorldErrorZoneChangeAirshipRejected = 4;

// Party request command encoding shared by the map sender and world handler.
// Party modification actor forms use offsets 2 and 3; invite-by-actor uses 1.
// Invite command 2 means join-by-recruitment.
inline constexpr std::uint16_t kPartyInviteByNameCommand     = 0;
inline constexpr std::uint16_t kPartyInviteByActorIdCommand  = 1;
inline constexpr std::uint16_t kPartyJoinRecruitmentCommand  = 2;
inline constexpr std::uint16_t kPartyPromoteByNameCommand    = 0;
inline constexpr std::uint16_t kPartyOustByNameCommand       = 1;
inline constexpr std::uint16_t kPartyPromoteByActorIdCommand = 2;
inline constexpr std::uint16_t kPartyOustByActorIdCommand    = 3;

struct PartyInvite
{
    std::uint32_t sessionId = 0;
    std::uint16_t command   = 0;
    std::string   name;
    std::uint32_t actorId                      = 0;
    bool          recruitmentContentRestricted = false;
};

struct PartyModify
{
    std::uint32_t sessionId = 0;
    std::uint16_t command   = 0;
    std::string   name;
    std::uint32_t actorId = 0;
};

struct PartyLeave
{
    std::uint32_t sessionId = 0;
    bool          isDisband = false;
};

// Client-less trust membership, sent under the leader's session scope.
struct TrustAdd
{
    std::uint32_t leaderSessionId = 0;
    std::uint32_t trustActorId    = 0;
    std::string   displayName;
};

struct TrustRemove
{
    std::uint32_t leaderSessionId = 0;
    std::uint32_t trustActorId    = 0;
};

struct PartySync
{
    std::uint32_t              sessionId    = 0;
    std::uint64_t              partyGroupId = 0;
    std::uint32_t              ownerActorId = 0;
    std::vector<std::uint32_t> memberActorIds;
};

struct GroupInviteResult
{
    std::uint32_t sessionId = 0;
    std::uint32_t groupType = 0;
    std::uint32_t result    = 0;
};

struct SocialPresenceRequest
{
    std::uint32_t              sessionId         = 0;
    std::uint64_t              sessionGeneration = 0;
    std::uint64_t              requestId         = 0;
    std::vector<std::uint32_t> targetCharacterIds;
    bool                       playerSearch = false;
    std::vector<std::uint8_t>  searchFilters;
    std::string                requesterName;
};

struct SocialPresenceResult
{
    std::uint32_t                                            sessionId         = 0;
    std::uint64_t                                            sessionGeneration = 0;
    std::uint64_t                                            requestId         = 0;
    std::vector<std::uint8_t>                                online;
    bool                                                     playerSearch = false;
    bool                                                     searchFailed = false;
    std::vector<protocol::game::support::PlayerSearchResult> searchRows;
};

struct SocialBlacklistChanged
{
    std::uint32_t sessionId = 0;
};

struct PlayerSearchPeerCollectRequest
{
    std::uint32_t              sessionId = 0;
    std::uint64_t              queryId   = 0;
    std::vector<std::uint32_t> targetCharacterIds;
    std::vector<std::uint8_t>  searchFilters;
    std::string                requesterName;
};

struct PlayerSearchPeerCollectResult
{
    std::uint32_t                                            sessionId    = 0;
    std::uint64_t                                            queryId      = 0;
    bool                                                     searchFailed = false;
    std::vector<protocol::game::support::PlayerSearchResult> searchRows;
};

inline constexpr std::uint8_t kRecruitmentStatusAcceptance  = 1;
inline constexpr std::uint8_t kRecruitmentStatusFinalJoin   = 2;
inline constexpr std::uint8_t kRecruitmentStatusPartyInvite = 3;
inline constexpr std::uint8_t kRecruitmentStatusPoster      = 1;
inline constexpr std::uint8_t kRecruitmentStatusApplicant   = 2;
inline constexpr std::uint8_t kRecruitmentStatusAcquire     = 1;
inline constexpr std::uint8_t kRecruitmentStatusRelease     = 2;
inline constexpr std::uint8_t kRecruitmentStatusHeld        = 1;
inline constexpr std::uint8_t kRecruitmentStatusRestricted  = 2;
inline constexpr std::uint8_t kRecruitmentStatusUnavailable = 3;
inline constexpr std::uint8_t kRecruitmentStatusReleased    = 4;

struct RecruitmentStatusBinding
{
    std::uint32_t sessionId                   = 0;
    std::uint64_t worldRegistrationGeneration = 0;
    std::uint64_t attachmentGeneration        = 0;

    bool operator==(const RecruitmentStatusBinding&) const = default;
};

struct RecruitmentStatusCommand
{
    std::uint64_t            operationId = 0;
    std::uint8_t             stage       = 0;
    std::uint64_t            listingKey  = 0;
    std::uint8_t             targetRoles = 0;
    RecruitmentStatusBinding poster;
    RecruitmentStatusBinding applicant;
    std::uint8_t             phase = 0;

    bool operator==(const RecruitmentStatusCommand&) const = default;
};

struct RecruitmentStatusResult
{
    std::uint64_t            operationId = 0;
    std::uint8_t             stage       = 0;
    std::uint64_t            listingKey  = 0;
    std::uint8_t             targetRoles = 0;
    RecruitmentStatusBinding poster;
    RecruitmentStatusBinding applicant;
    std::uint8_t             status                   = 0;
    std::uint8_t             restrictedRoles          = 0;
    std::uint64_t            posterLocalGeneration    = 0;
    std::uint64_t            applicantLocalGeneration = 0;

    bool operator==(const RecruitmentStatusResult&) const = default;
};

// Map to world: the session's retainer rows changed in the database. World
// reloads the owner's roster group 80001 and republishes it to the client.
struct RetainerRosterChanged
{
    std::uint32_t sessionId = 0;
};

struct CreateLinkshell
{
    std::uint32_t sessionId = 0;
    std::string   name;
    std::uint16_t crestId           = 0;
    std::uint32_t master            = 0;
    std::uint64_t operationId       = 0;
    std::uint64_t sessionGeneration = 0;
};

struct ModifyLinkshell
{
    std::uint32_t sessionId = 0;
    std::string   currentName;
    std::uint16_t argCode = 0;
    std::string   name;
    std::uint16_t crestId           = 0;
    std::uint32_t master            = 0;
    std::uint64_t operationId       = 0;
    std::uint64_t sessionGeneration = 0;
};

struct DeleteLinkshell
{
    std::uint32_t sessionId = 0;
    std::string   name;
    std::uint64_t operationId       = 0;
    std::uint64_t sessionGeneration = 0;
};

struct LinkshellChange
{
    std::uint32_t sessionId = 0;
    std::string   lsName;
};

struct LinkshellInvite
{
    std::uint32_t sessionId = 0;
    std::uint32_t actorId   = 0;
    std::string   lsName;
    std::string   inviteeName;
};

struct LinkshellInviteCancel
{
    std::uint32_t sessionId = 0;
};

struct LinkshellLeave
{
    std::uint32_t sessionId = 0;
    bool          isKicked  = false;
    std::string   lsName;
    std::string   kickedName;
};

struct LinkshellRankChange
{
    std::uint32_t sessionId = 0;
    std::string   name;
    std::string   lsName;
    std::uint8_t  rank = 0;
};

struct LinkshellResult
{
    std::uint32_t sessionId         = 0;
    std::int32_t  result            = 0;
    std::uint64_t operationId       = 0;
    std::uint64_t sessionGeneration = 0;
};

// Relay envelopes preserve client wire bytes. Map-to-world queries admit only
// recruitment opcodes; world-to-map traffic follows the normal client route.
struct ClientPacketRelay
{
    std::uint32_t             sessionId = 0;
    std::vector<std::uint8_t> stream;
    bool                      recruitmentContentRestricted = false;
};

struct ClientBoundPackets
{
    std::uint32_t             sessionId = 0;
    std::vector<std::uint8_t> stream;
    // Set on a PartySync reply. World delivers the packets without settling
    // an owed reply, since World never counts a PartySync as owing one.
    bool unsolicited = false;
};

// Any traffic counts as liveness; Heartbeat guarantees idle-period traffic.
struct Heartbeat
{
    // World names its process so a Map can tell a restarted World from the one
    // that issued its grants. Map names its boot so World can drop grants a
    // restarted Map no longer honors. Each side leaves the other's field empty.
    AdmissionId worldIncarnation;
    AdmissionId mapIncarnation;
};

// Presentation-only 0x0145 Disconnecting marker; it does not change session state.
struct SessionLinkDead
{
    std::uint32_t sessionId = 0;
    bool          linkDead  = false;
};

struct TradeOffer
{
    std::uint32_t sessionId = 0;
    std::string   name;
    std::uint32_t actorId = 0;
};

struct TradeCancel
{
    std::uint32_t sessionId = 0;
    // Zero means a player-requested cancel of the current relation. A map-side
    // start rollback names the rejected relation to avoid canceling a newer one.
    std::uint64_t relationGroupId = 0;
};

// World-owned relation synchronization. A nonzero relation starts both
// participants; zero closes the map-local actor named by sessionId.
struct TradeSync
{
    std::uint64_t relationGroupId = 0;
    std::uint32_t sessionId       = 0;
    std::uint32_t otherActorId    = 0;
    bool          cancel          = false;
};

// The invitee accepted the pending relation. World opens the trade widget.
struct TradeAccept
{
    std::uint32_t sessionId       = 0;
    std::uint64_t relationGroupId = 0;
};

// World to map: the crest of the session's active linkshell, 0 for none.

struct LinkshellPlate
{
    std::uint32_t sessionId = 0;
    std::uint16_t crestIcon = 0;
};

} // namespace bahamut::ipc
