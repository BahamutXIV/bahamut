#pragma once

#include "ipc.h"
#include "ipc/ipc_envelope.h"
#include "protocol/sub_packet.h"
#include "session/session_plan.h"
#include "session_lifecycle.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::map
{

// Synthetic character and actor ids of trusts. They fit the eight-digit
// `_pc%08d` actor name and sit above every chara row id in practice. A leader owns
// the id block kTrustActorIdFirst + leaderSessionId * kTrustSlotsPerLeader, so
// ids stay unique across Map processes (session ids are global).
inline constexpr std::uint32_t kTrustActorIdFirst   = 90000000U;
inline constexpr std::uint32_t kTrustActorIdLast    = 99999999U;
inline constexpr std::uint32_t kTrustSlotsPerLeader = 7U;
// Highest leader session id whose id block fits the range.
inline constexpr std::uint32_t kTrustLeaderSessionIdMax =
    (kTrustActorIdLast - kTrustActorIdFirst + 1U) / kTrustSlotsPerLeader - 1U;
// Bounds on a trust loadout, shared by the script binding and the runtime.
inline constexpr std::uint32_t kTrustMaxLevel     = 50U;
inline constexpr std::size_t   kTrustMaxGearItems = 24U;

class MapSessionContainer
{
public:
    [[nodiscard]] bool              Contains(std::uint32_t sessionId) const;
    [[nodiscard]] std::size_t       Count() const;
    [[nodiscard]] MapSession*       GetSession(std::uint32_t sessionId);
    [[nodiscard]] const MapSession* GetSession(std::uint32_t sessionId) const;

    // Cross-session lookup by character actor id; returns null when no session owns it.
    [[nodiscard]] MapSession*       FindSessionByCharacterId(std::uint32_t actorId);
    [[nodiscard]] const MapSession* FindSessionByCharacterId(std::uint32_t actorId) const;

    [[nodiscard]] MapSessionPlan ApplySessionBegin(
        const bahamut::ipc::SessionBegin& message,
        const ZoneRegistry&               zoneRegistry,
        const MapSessionEndCallback&      beforeReplace = {},
        bahamut::ipc::IpcScope            scope         = {});
    [[nodiscard]] MapSessionPlan                     ApplySocialPresenceResult(const bahamut::ipc::SocialPresenceResult& message);
    [[nodiscard]] MapSessionPlan                     ApplyPlayerSearchProfile(const protocol::SubPacket& packet);
    [[nodiscard]] MapSessionPlan                     ApplyPlayerSearchRequest(const protocol::SubPacket& packet);
    [[nodiscard]] MapSessionPlan                     ApplyPlayerSearchResult(const bahamut::ipc::SocialPresenceResult& message);
    [[nodiscard]] bahamut::ipc::SocialPresenceResult CollectPlayerSearchRows(const bahamut::ipc::SocialPresenceRequest& message);
    [[nodiscard]] MapSessionPlan                     ApplyPartySync(const bahamut::ipc::PartySync& message);
    [[nodiscard]] MapSessionPlan                     ApplyPing(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyUnknown0x02(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyChat(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyLogin(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyZoneInComplete(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyPositionUpdate(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplySetTarget(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyLockTarget(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyUnknown0xCE(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyCountdownRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyEventStart(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyEventUpdate(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyActorWorkUpdate(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyGroupWorkUpdate(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan                     ApplyAchievementRateRequest(
        const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyStartRecruitingRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyEndRecruitingRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRecruiterStateRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRecruitingAccepted(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRecruitmentSearchRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRecruitmentDetailsRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyAddBlacklist(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRemoveBlacklist(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyBlacklistRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyAddFriendlist(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyRemoveFriendlist(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyFriendlistRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyFriendStatusRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyFaqListRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyFaqBodyRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyGMTicketIssuesRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyStartGMTicketRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyGMTicketRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyGMSupportTicket(
        const protocol::SubPacket& subPacket,
        bool                       persistTicket = false);
    [[nodiscard]] MapSessionPlan ApplyEndGMTicketRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplyItemPackageRequest(const protocol::SubPacket& subPacket);
    [[nodiscard]] MapSessionPlan ApplySessionEnd(
        const bahamut::ipc::SessionEnd& message,
        const MapSessionEndCallback&    beforeErase = {},
        bahamut::ipc::IpcScope          scope       = {});

    [[nodiscard]] bool RemoveExact(std::uint32_t sessionId, std::uint64_t generation, const bahamut::ipc::AdmissionStatus& admissionStatus);

    // The lowest free id of the leader's block (kTrustActorIdFirst + leaderSessionId * 7 + slot);
    // empty when the leader's id does not fit the range or the block is full. Ids in excludedIds
    // are skipped (removed trusts World has not yet confirmed gone).
    [[nodiscard]] std::optional<std::uint32_t> AllocateClientlessSessionId(
        std::uint32_t                  leaderSessionId,
        std::span<const std::uint32_t> excludedIds = {}) const;
    // Adds a ready, client-less session for an already loaded character under sessionId, which
    // becomes the character id. Null when sessionId is in use or outside the trust range.
    [[nodiscard]] MapSession* AddClientlessSession(
        std::uint32_t sessionId,
        CharacterCore character,
        std::uint32_t leaderSessionId);
    // Erases a client-less session; false for any other session.
    [[nodiscard]] bool RemoveClientlessSession(std::uint32_t sessionId);

    void TickStatusEffects(std::uint64_t nowMillis);

    [[nodiscard]] std::vector<std::uint32_t> SessionIds() const;

private:
    std::unordered_map<std::uint32_t, MapSession> sessions_;
    std::uint64_t                                 nextRegistrationGeneration_ = 1;
};

[[nodiscard]] inline bahamut::ipc::IpcScope CaptureMapSessionScope(const MapSessionContainer& sessions, std::uint32_t sessionId)
{
    const auto* session = sessions.GetSession(sessionId);
    return session ? session->ipcScope : bahamut::ipc::IpcScope{};
}

[[nodiscard]] inline bahamut::ipc::IpcScope CaptureMapActionScope(const MapSessionContainer& sessions, std::uint32_t sessionId, std::uint64_t generation)
{
    const auto* session = sessions.GetSession(sessionId);
    return session && session->registrationGeneration == generation ? session->ipcScope : bahamut::ipc::IpcScope{};
}

template <typename Result, typename Message>
void AppendMapBackendSend(Result& result, const bahamut::ipc::IpcScope& scope, Message message)
{
    result.scopedBackendSends.push_back({ scope, message });
    result.backendSends.push_back(std::move(message));
}

template <typename Result, typename Message>
void PrependMapBackendSend(Result& result, const bahamut::ipc::IpcScope& scope, Message message)
{
    result.scopedBackendSends.insert(result.scopedBackendSends.begin(), bahamut::ipc::IpcEnvelope{ scope, message });
    result.backendSends.insert(result.backendSends.begin(), std::move(message));
}

template <typename Destination, typename Source>
void AppendMapScopedBackendSends(Destination& destination, const Source& source)
{
    destination.scopedBackendSends.insert(destination.scopedBackendSends.end(),
                                          source.scopedBackendSends.begin(),
                                          source.scopedBackendSends.end());
    if constexpr (requires { destination.recipientScopes; source.recipientScopes; })
    {
        destination.recipientScopes.insert(source.recipientScopes.begin(), source.recipientScopes.end());
    }
    if constexpr (requires { destination.scopedClientSends; source.scopedClientSends; })
    {
        destination.scopedClientSends.insert(destination.scopedClientSends.end(), source.scopedClientSends.begin(), source.scopedClientSends.end());
    }
}

} // namespace bahamut::map
