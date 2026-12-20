#include "world_packet_processor.h"

#include "client_session_admission.h"
#include "ipc.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00c8_tell.h"
#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/c2s/0x0133_group_work_update.h"
#include "protocol/packet_route.h"

#include <optional>
#include <unordered_map>
#include <utility>

namespace bahamut::world
{
namespace
{

WorldPacketProcessorError ToProcessorError(WorldClientSessionError error)
{
    switch (error)
    {
        case WorldClientSessionError::None:
            return WorldPacketProcessorError::None;
        case WorldClientSessionError::InvalidPacket:
            return WorldPacketProcessorError::InvalidPacket;
        case WorldClientSessionError::UnsupportedConnectionType:
            return WorldPacketProcessorError::UnsupportedConnectionType;
        case WorldClientSessionError::MissingRoute:
        case WorldClientSessionError::MapUnavailable:
            return WorldPacketProcessorError::MissingRoute;
        case WorldClientSessionError::AdmissionRejected:
        case WorldClientSessionError::AdmissionThrottled:
        case WorldClientSessionError::AlreadyActive:
            return WorldPacketProcessorError::InvalidPacket;
        case WorldClientSessionError::RepositoryFailure:
            return WorldPacketProcessorError::RepositoryFailure;
    }

    return WorldPacketProcessorError::InvalidPacket;
}

WorldPacketProcessorError ToProcessorError(WorldLoginReplayError error)
{
    switch (error)
    {
        case WorldLoginReplayError::None:
            return WorldPacketProcessorError::None;
        case WorldLoginReplayError::MissingSession:
            return WorldPacketProcessorError::MissingSession;
        case WorldLoginReplayError::MissingRoute:
            return WorldPacketProcessorError::MissingRoute;
        case WorldLoginReplayError::InvalidPacket:
            return WorldPacketProcessorError::InvalidPacket;
        case WorldLoginReplayError::RepositoryFailure:
            return WorldPacketProcessorError::RepositoryFailure;
    }

    return WorldPacketProcessorError::InvalidPacket;
}

WorldPacketProcessorError ToProcessorError(WorldBackendSessionError error)
{
    switch (error)
    {
        case WorldBackendSessionError::None:
            return WorldPacketProcessorError::None;
        case WorldBackendSessionError::InvalidPacket:
            return WorldPacketProcessorError::InvalidPacket;
        case WorldBackendSessionError::UnsupportedPacket:
            return WorldPacketProcessorError::UnsupportedPacket;
        case WorldBackendSessionError::MissingSession:
            return WorldPacketProcessorError::MissingSession;
        case WorldBackendSessionError::MissingRoute:
            return WorldPacketProcessorError::MissingRoute;
        case WorldBackendSessionError::SessionMismatch:
            return WorldPacketProcessorError::InvalidPacket;
        case WorldBackendSessionError::RepositoryFailure:
            return WorldPacketProcessorError::RepositoryFailure;
    }

    return WorldPacketProcessorError::InvalidPacket;
}

std::uint32_t ResolveGameMessageSessionId(const protocol::SubPacket& subPacket)
{
    return subPacket.header.targetId != 0
               ? subPacket.header.targetId
               : subPacket.header.sourceId;
}

// Named source-identity check: a packet asserting a session id must match the
// id its own connection established at
// session-ID frame. Rejects when no identity has been established yet. BOTH header id
// fields are checked, not just the resolved acting id: the subpacket is
// relayed to the map verbatim and the map resolves the actor from sourceId,
// so a foreign sourceId hidden behind a matching targetId must also fail.
bool ValidateWorldPacketSource(
    const protocol::SubPacket&             subPacket,
    const std::optional<WorldPeerChannel>& identity)
{
    if (!identity.has_value() || identity->ownedSessionId == 0)
    {
        return false;
    }

    const std::uint32_t owned = identity->ownedSessionId;
    if (subPacket.header.targetId != 0 && subPacket.header.targetId != owned)
    {
        return false;
    }

    if (subPacket.header.sourceId != 0 && subPacket.header.sourceId != owned)
    {
        return false;
    }

    // A packet asserting no id at all is not attributable to any session.
    return subPacket.header.targetId != 0 || subPacket.header.sourceId != 0;
}

std::optional<std::uint32_t> ResolveDirectSessionId(const protocol::SubPacket& subPacket)
{
    if (subPacket.header.targetId != 0)
    {
        return subPacket.header.targetId;
    }

    if (subPacket.header.sourceId != 0)
    {
        return subPacket.header.sourceId;
    }

    if (subPacket.payload.size() < sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(subPacket.payload[0]) | (static_cast<std::uint32_t>(subPacket.payload[1]) << 8) | (static_cast<std::uint32_t>(subPacket.payload[2]) << 16) | (static_cast<std::uint32_t>(subPacket.payload[3]) << 24);
}

// The client's own wire content forwarded to map rides as an opaque relay:
// world never decodes these client-observable opcodes, only forwards them.
[[nodiscard]] std::optional<bahamut::ipc::AnyMessage> MakeClientPacketRelay(
    std::uint32_t              sessionId,
    const protocol::SubPacket& subPacket)
{
    std::optional<std::vector<std::uint8_t>> stream = protocol::SerializeSubPacket(subPacket);
    if (!stream.has_value())
    {
        return std::nullopt;
    }

    return bahamut::ipc::AnyMessage{ bahamut::ipc::ClientPacketRelay{ sessionId, std::move(*stream) } };
}

struct WorldLoginReplayAuthorizationState
{
    std::optional<std::uint32_t>                     partyEntryToken;
    std::uint64_t                                    partyMembershipGeneration = 0;
    std::uint64_t                                    partyGroupId              = 0;
    std::uint64_t                                    registrationGeneration    = 0;
    std::unordered_map<std::uint64_t, std::uint32_t> playerLinkshellEntryTokens;
    std::unordered_map<std::uint64_t, std::uint64_t> playerLinkshellMembershipGenerations;
    std::vector<std::uint64_t>                       playerLinkshellSlots;
};

class WorldLoginReplayRollback
{
public:
    explicit WorldLoginReplayRollback(WorldClientSessionRegistry& registry)
    : registry_(registry)
    {
    }

    void Capture(std::uint32_t sessionId)
    {
        CaptureSession(sessionId);
        const std::optional<WorldPartySnapshot> party = registry_.GetPartySnapshot(sessionId);
        if (party.has_value() && party->memberActorIds.size() > 1)
        {
            for (std::uint32_t memberActorId : party->memberActorIds)
            {
                CaptureSession(memberActorId);
            }
        }
    }

    void Commit() noexcept
    {
        committed_ = true;
    }

    ~WorldLoginReplayRollback()
    {
        if (committed_)
        {
            return;
        }
        for (const auto& [sessionId, state] : states_)
        {
            const WorldSession* current = registry_.GetZoneSession(sessionId);
            // Rollback must never restore authority onto another registration.
            if (current == nullptr || current->registrationGeneration != state.registrationGeneration)
            {
                continue;
            }
            registry_.RestoreZoneAuthorizationState(
                sessionId,
                state.partyEntryToken,
                state.playerLinkshellEntryTokens,
                state.playerLinkshellMembershipGenerations,
                state.playerLinkshellSlots,
                state.partyMembershipGeneration,
                state.partyGroupId);
        }
    }

private:
    void CaptureSession(std::uint32_t sessionId)
    {
        const WorldSession* current  = registry_.GetZoneSession(sessionId);
        const auto          captured = states_.find(sessionId);
        if (current == nullptr ||
            (captured != states_.end() && captured->second.registrationGeneration == current->registrationGeneration))
        {
            return;
        }
        WorldLoginReplayAuthorizationState state;
        state.partyEntryToken                      = current->partyEntryToken;
        state.partyMembershipGeneration            = current->partyMembershipGeneration;
        state.partyGroupId                         = current->partyGroupId;
        state.registrationGeneration               = current->registrationGeneration;
        state.playerLinkshellEntryTokens           = current->playerLinkshellEntryTokens;
        state.playerLinkshellMembershipGenerations = current->playerLinkshellMembershipGenerations;
        state.playerLinkshellSlots                 = current->playerLinkshellSlots;
        states_.insert_or_assign(sessionId, std::move(state));
    }

    WorldClientSessionRegistry&                                           registry_;
    std::unordered_map<std::uint32_t, WorldLoginReplayAuthorizationState> states_;
    bool                                                                  committed_ = false;
};

} // namespace

bool WorldPacketProcessorResult::Succeeded() const
{
    return error == WorldPacketProcessorError::None && (handledPacket || !clientSends.empty() || !clientPacketSends.empty() || !backendSends.empty());
}

WorldPacketProcessorResult ProcessWorldClientBasePacket(
    std::span<const std::uint8_t>   bytes,
    WorldClientSessionRegistry&     registry,
    const RouteTable&               routeTable,
    std::uint32_t                   currentZoneId,
    std::optional<WorldPeerChannel> connectionIdentity,
    std::string_view                sourceAddress)
{
    protocol::BasePacketParseResult parsed = protocol::ParseBasePacket(bytes);
    if (!parsed.Succeeded())
    {
        WorldPacketProcessorResult result;
        result.error      = parsed.error == protocol::PacketParseError::UnsupportedCompression
                                ? WorldPacketProcessorError::UnsupportedCompressedPacket
                                : WorldPacketProcessorError::InvalidBasePacket;
        result.parseError = parsed.error;
        result.bytesRead  = parsed.bytesRead;
        return result;
    }

    WorldPacketProcessorResult result;
    result.bytesRead = parsed.bytesRead;

    // The identity this connection asserts for itself. Starts as the identity
    // established at an earlier session-ID frame (if any); a session-ID frame within THIS
    // same base packet refreshes it immediately, so a subpacket following that
    // session-ID frame in the same frame validates against the fresh identity rather than
    // the stale one the connection had when the frame arrived.
    std::optional<WorldPeerChannel> workingIdentity = connectionIdentity;
    if (workingIdentity.has_value() && !registry.IsCurrentPeer(*workingIdentity))
    {
        result.sessionId = workingIdentity->ownedSessionId;
        result.error     = workingIdentity->connectionGeneration == 0 &&
                                   !registry.Contains(WorldClientChannel::Zone, result.sessionId) &&
                                   !registry.Contains(WorldClientChannel::Chat, result.sessionId)
                               ? WorldPacketProcessorError::MissingSession
                               : WorldPacketProcessorError::SessionIdentityMismatch;
        return result;
    }
    if (workingIdentity.has_value() && registry.IsWaitingForSave(*workingIdentity))
    {
        result.sessionId     = workingIdentity->ownedSessionId;
        result.handledPacket = true;
        return result;
    }
    WorldLoginReplayRollback loginRollback(registry);

    for (const protocol::SubPacket& subPacket : parsed.packet->subPackets)
    {
        protocol::WorldClientPacketKind kind = protocol::ClassifyWorldClientPacket(subPacket);
        if (kind != protocol::WorldClientPacketKind::SessionId)
        {
            if (kind == protocol::WorldClientPacketKind::PartyChat)
            {
                if (!ValidateWorldPacketSource(subPacket, workingIdentity))
                {
                    result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                    result.sessionId = ResolveGameMessageSessionId(subPacket);
                    return result;
                }

                const std::uint32_t sessionId = workingIdentity->ownedSessionId;
                if (workingIdentity->channel != WorldClientChannel::Chat)
                {
                    result.error     = WorldPacketProcessorError::UnsupportedConnectionType;
                    result.sessionId = sessionId;
                    return result;
                }

                protocol::world::PartyChatMessagePacketParseResult parsedInner =
                    protocol::world::ParsePartyChatMessagePacket(subPacket);
                if (!parsedInner.Succeeded())
                {
                    result.error      = WorldPacketProcessorError::InvalidPacket;
                    result.parseError = parsedInner.error;
                    result.sessionId  = sessionId;
                    return result;
                }

                result.sessionId = sessionId;
                WorldBackendSessionPlan chatPlan =
                    registry.BuildSelectedGroupChatPlan(sessionId, *parsedInner.packet);
                if (!chatPlan.Succeeded())
                {
                    result.error = ToProcessorError(chatPlan.error);
                    return result;
                }

                result.handledPacket = true;
                for (WorldClientPacketSend& send : chatPlan.clientPacketSends)
                {
                    result.clientPacketSends.push_back(std::move(send));
                }
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::Tell)
            {
                if (!ValidateWorldPacketSource(subPacket, workingIdentity))
                {
                    result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                    result.sessionId = ResolveGameMessageSessionId(subPacket);
                    return result;
                }

                // World owns tells on either connection; map never sees them.

                const std::uint32_t                           sessionId = workingIdentity->ownedSessionId;
                protocol::world::TellMessagePacketParseResult parsedInner =
                    protocol::world::ParseTellMessagePacket(subPacket);
                if (!parsedInner.Succeeded())
                {
                    result.error      = WorldPacketProcessorError::InvalidPacket;
                    result.parseError = parsedInner.error;
                    result.sessionId  = sessionId;
                    return result;
                }

                result.sessionId                 = sessionId;
                WorldBackendSessionPlan tellPlan = registry.BuildTellPlan(sessionId, *parsedInner.packet);
                if (!tellPlan.Succeeded())
                {
                    result.error = ToProcessorError(tellPlan.error);
                    return result;
                }

                result.handledPacket = true;
                for (WorldClientPacketSend& send : tellPlan.clientPacketSends)
                {
                    result.clientPacketSends.push_back(std::move(send));
                }
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::Login)
            {
                if (!ValidateWorldPacketSource(subPacket, workingIdentity))
                {
                    result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                    result.sessionId = ResolveGameMessageSessionId(subPacket);
                    return result;
                }

                std::uint32_t sessionId = workingIdentity->ownedSessionId;
                loginRollback.Capture(sessionId);
                WorldLoginReplayPlan replay = registry.BuildLoginReplayPlan(sessionId, subPacket);
                if (!replay.Succeeded())
                {
                    result.error     = ToProcessorError(replay.error);
                    result.sessionId = replay.sessionId;
                    return result;
                }

                result.handledPacket = true;
                result.sessionId     = sessionId;
                for (WorldClientPacketSend& send : replay.clientPacketSends)
                {
                    result.clientPacketSends.push_back(std::move(send));
                }
                for (BackendSend& send : replay.backendSends)
                {
                    result.backendSends.push_back(std::move(send));
                }
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::GroupWorkUpdate)
            {
                if (!ValidateWorldPacketSource(subPacket, workingIdentity))
                {
                    result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                    result.sessionId = ResolveGameMessageSessionId(subPacket);
                    return result;
                }

                std::uint32_t       sessionId = workingIdentity->ownedSessionId;
                const WorldSession* session   = registry.GetZoneSession(sessionId);
                if (session == nullptr)
                {
                    result.error     = WorldPacketProcessorError::MissingSession;
                    result.sessionId = sessionId;
                    return result;
                }

                protocol::map::GroupWorkUpdatePacketParseResult parsedInner =
                    protocol::map::ParseGroupWorkUpdatePacket(subPacket);
                if (!parsedInner.Succeeded())
                {
                    result.error      = WorldPacketProcessorError::InvalidPacket;
                    result.parseError = parsedInner.error;
                    result.sessionId  = sessionId;
                    return result;
                }

                WorldBackendSessionPlan groupPlan =
                    registry.BuildWorldGroupWorkUpdatePlan(sessionId, *parsedInner.packet);
                if (!groupPlan.Succeeded())
                {
                    result.error     = ToProcessorError(groupPlan.error);
                    result.sessionId = sessionId;
                    return result;
                }

                result.sessionId = sessionId;
                const bool isWorldGroup =
                    groupPlan.action == WorldBackendSessionAction::WorldGroupInitialized;
                if (isWorldGroup)
                {
                    result.handledPacket = true;
                    for (WorldClientPacketSend& send : groupPlan.clientPacketSends)
                    {
                        result.clientPacketSends.push_back(std::move(send));
                    }

                    continue;
                }

                if (!session->currentRoute.has_value())
                {
                    result.error     = WorldPacketProcessorError::MissingRoute;
                    result.sessionId = sessionId;
                    return result;
                }

                std::optional<bahamut::ipc::AnyMessage> relay = MakeClientPacketRelay(sessionId, subPacket);
                if (!relay.has_value())
                {
                    result.error     = WorldPacketProcessorError::InvalidPacket;
                    result.sessionId = sessionId;
                    return result;
                }

                result.backendSends.push_back({ *session->currentRoute, std::move(*relay), session->attachmentScope });
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::ForwardToMap)
            {
                if (!ValidateWorldPacketSource(subPacket, workingIdentity))
                {
                    result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                    result.sessionId = ResolveGameMessageSessionId(subPacket);
                    return result;
                }

                std::uint32_t       sessionId = workingIdentity->ownedSessionId;
                const WorldSession* session   = registry.GetZoneSession(sessionId);
                if (session == nullptr)
                {
                    result.error     = WorldPacketProcessorError::MissingSession;
                    result.sessionId = sessionId;
                    return result;
                }

                if (!session->currentRoute.has_value())
                {
                    result.error     = WorldPacketProcessorError::MissingRoute;
                    result.sessionId = sessionId;
                    return result;
                }

                std::optional<bahamut::ipc::AnyMessage> relay = MakeClientPacketRelay(sessionId, subPacket);
                if (!relay.has_value())
                {
                    result.error     = WorldPacketProcessorError::InvalidPacket;
                    result.sessionId = sessionId;
                    return result;
                }

                result.sessionId = sessionId;
                result.backendSends.push_back({ *session->currentRoute, std::move(*relay), session->attachmentScope });
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::SessionReady)
            {
                // A keepalive in a mixed bundle must not abort later packets.
                result.handledPacket = true;
                continue;
            }

            if (kind == protocol::WorldClientPacketKind::Ping)
            {
                result.handledPacket = true;
                if (std::optional<std::uint32_t> sessionId = ResolveDirectSessionId(subPacket);
                    sessionId.has_value())
                {
                    if (workingIdentity.has_value())
                    {
                        // A ping asserting an id against an ESTABLISHED identity
                        // must match it -- otherwise this is a spoofed ping
                        // trying to point the caller's peerSessions entry (which
                        // teardown attributes to this peer) at another session.
                        if (*sessionId != workingIdentity->ownedSessionId)
                        {
                            result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                            result.sessionId = *sessionId;
                            return result;
                        }

                        result.sessionId = *sessionId;
                    }
                    // No identity established yet: leave result.sessionId
                    // untouched rather than let a pre-session-ID ping's self-
                    // asserted id populate the caller's peerSessions entry.
                }

                continue;
            }

            result.error = WorldPacketProcessorError::UnsupportedPacket;
            return result;
        }

        // Identity is immutable per connection once established: a repeated
        // session-ID frame asserting a DIFFERENT session id would rebind workingIdentity
        // and let the rest of this frame relay as the new id, while orphaning
        // the old session's peer state in the caller. Check before ApplySessionId
        // so the rejected session-ID frame cannot mutate the registry either.
        if (workingIdentity.has_value())
        {
            ClientSessionIdParseResult repeatedFrame = ParseClientSessionId(subPacket);
            const std::uint32_t        expectedCredential =
                workingIdentity->admissionCredential != 0
                    ? workingIdentity->admissionCredential
                    : workingIdentity->ownedSessionId;
            if (repeatedFrame.Succeeded() &&
                *repeatedFrame.sessionId != expectedCredential)
            {
                result.error     = WorldPacketProcessorError::SessionIdentityMismatch;
                result.sessionId = *repeatedFrame.sessionId;
                return result;
            }
        }

        WorldClientSessionPlan plan = registry.ApplySessionId(
            subPacket,
            parsed.packet->header.connectionType,
            currentZoneId,
            routeTable,
            sourceAddress,
            workingIdentity);

        if (!plan.Succeeded())
        {
            result.error     = ToProcessorError(plan.error);
            result.sessionId = plan.sessionId;
            return result;
        }

        result.sessionId = plan.sessionId;
        workingIdentity  = WorldPeerChannel{ plan.channel, plan.sessionId, plan.admissionCredential, plan.connectionGeneration };
        // Capture the peer's own session id HERE (plan.sessionId), at the session-ID frame
        // -- not from result.sessionId, which a later subpacket in the same
        // base packet (e.g. a trailing WorldPing naming another session) can
        // overwrite before the loop ends.
        result.establishedIdentity = *workingIdentity;
        result.clientSends.insert(
            result.clientSends.end(),
            plan.clientSends.begin(),
            plan.clientSends.end());

        if (plan.backendSend.has_value())
        {
            result.backendSends.push_back(std::move(*plan.backendSend));
        }
        for (BackendSend& send : plan.backendSends)
        {
            result.backendSends.push_back(std::move(send));
        }
        for (WorldClientPacketSend& send : plan.clientPacketSends)
        {
            result.clientPacketSends.push_back(std::move(send));
        }
        if (plan.action == WorldClientSessionAction::WaitingForSave)
        {
            loginRollback.Commit();
            return result;
        }
    }

    loginRollback.Commit();
    return result;
}

} // namespace bahamut::world
