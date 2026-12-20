#include "client_session.h"

#include "client_session_admission.h"
#include "client_session_internal.h"
#include "log/log.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01c3_start_recruiting_request.h"
#include "protocol/game/c2s/0x01c4_end_recruiting_request.h"
#include "protocol/game/c2s/0x01c6_recruiting_accepted.h"
#include "protocol/game/c2s/0x01c7_recruitment_search_request.h"
#include "protocol/game/c2s/0x01c8_recruitment_details_request.h"
#include "protocol/game/c2s/0x01c9_add_blacklist.h"
#include "protocol/opcodes.h"
#include "protocol/packet_route.h"
#include "route/character_zone.h"
#include "settings.h"
#include "world_session_key.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

// Five failures per 60 seconds cap each source at 7,200 guesses/day. Against
// the 32-bit credential carrier, an average hit takes about 596,000 days.
// These bounds derive from Bahamut's expiry contract.
inline constexpr std::uint32_t        kAdmissionFailureLimit = 5;
inline constexpr std::chrono::seconds kAdmissionFailureWindow{ 60 };
// A replacement socket waits at most 30 seconds for the old save.
inline constexpr std::chrono::seconds kReplacementSaveWait{ 30 };

inline constexpr std::size_t kSessionIdOffset = 0x04;
inline constexpr std::size_t kSessionIdLength = 12;

std::optional<std::uint32_t> ParseDecimalSessionId(std::span<const std::uint8_t> bytes)
{
    std::uint32_t value      = 0;
    bool          sawDigit   = false;
    bool          sawPadding = false;

    for (std::uint8_t byte : bytes)
    {
        if (byte == 0)
        {
            sawPadding = true;
            continue;
        }

        if (sawPadding)
        {
            return std::nullopt;
        }

        if (byte < static_cast<std::uint8_t>('0') || byte > static_cast<std::uint8_t>('9'))
        {
            return std::nullopt;
        }

        sawDigit            = true;
        std::uint32_t digit = static_cast<std::uint32_t>(byte - static_cast<std::uint8_t>('0'));
        if (value > (std::numeric_limits<std::uint32_t>::max() - digit) / 10)
        {
            return std::nullopt;
        }

        value = value * 10 + digit;
    }

    if (!sawDigit)
    {
        return std::nullopt;
    }

    return value;
}

std::vector<WorldClientSendIntent> MakeSessionFrameClientSends()
{
    return {
        WorldClientSendIntent::SessionReady,
        WorldClientSendIntent::WorldHandshake
    };
}

[[nodiscard]] std::string_view ToString(WorldClientSessionError error)
{
    switch (error)
    {
        case WorldClientSessionError::None:
            return "none";
        case WorldClientSessionError::InvalidPacket:
            return "invalid-packet";
        case WorldClientSessionError::UnsupportedConnectionType:
            return "unsupported-connection-type";
        case WorldClientSessionError::MissingRoute:
            return "missing-route";
        case WorldClientSessionError::AdmissionRejected:
            return "admission-rejected";
        case WorldClientSessionError::AdmissionThrottled:
            return "admission-throttled";
        case WorldClientSessionError::RepositoryFailure:
            return "repository-failure";
        case WorldClientSessionError::AlreadyActive:
            return "already-active";
        case WorldClientSessionError::MapUnavailable:
            return "map-unavailable";
    }

    return "unknown";
}

} // namespace

bool ClientSessionIdParseResult::Succeeded() const
{
    return sessionId.has_value() && error == protocol::PacketParseError::None;
}

ClientSessionIdParseResult ParseClientSessionId(const protocol::SubPacket& subPacket)
{
    if (subPacket.header.type != static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId) || subPacket.IsGameMessage())
    {
        return { std::nullopt, protocol::PacketParseError::InvalidOpcode };
    }

    if (subPacket.payload.size() < kSessionIdOffset + kSessionIdLength)
    {
        return { std::nullopt, protocol::PacketParseError::Incomplete };
    }

    std::span<const std::uint8_t> sessionBytes = std::span<const std::uint8_t>(subPacket.payload)
                                                     .subspan(kSessionIdOffset, kSessionIdLength);
    std::optional<std::uint32_t>  sessionId    = ParseDecimalSessionId(sessionBytes);
    if (!sessionId.has_value())
    {
        return { std::nullopt, protocol::PacketParseError::InvalidPayload };
    }

    return { sessionId, protocol::PacketParseError::None };
}

WorldClientSessionPlan WorldClientSessionRegistry::ApplySessionId(
    const protocol::SubPacket&      subPacket,
    protocol::ConnectionType        connectionType,
    std::uint32_t                   currentZoneId,
    const RouteTable&               routeTable,
    std::string_view                sourceAddress,
    std::optional<WorldPeerChannel> existingIdentity)
{
    ClientSessionIdParseResult parsed = ParseClientSessionId(subPacket);
    if (!parsed.Succeeded())
    {
        return {
            WorldClientSessionAction::None,
            WorldClientSessionError::InvalidPacket,
            WorldClientChannel::Zone,
            0,
            {},
            std::nullopt
        };
    }

    const std::uint32_t credential = *parsed.sessionId;
    // A zero session id can never name a real actor. Letting it through would
    // mint an identity whose ownedSessionId matches the zero id fields of a
    // forged header, so the source validator would accept unattributed packets.
    if (credential == 0)
    {
        return {
            WorldClientSessionAction::None,
            WorldClientSessionError::InvalidPacket,
            WorldClientChannel::Zone,
            0,
            {},
            std::nullopt
        };
    }

    if (connectionType != protocol::ConnectionType::Zone &&
        connectionType != protocol::ConnectionType::Chat)
    {
        return {
            WorldClientSessionAction::None,
            WorldClientSessionError::UnsupportedConnectionType,
            WorldClientChannel::Zone,
            credential,
            {},
            std::nullopt
        };
    }

    const WorldClientChannel channel              = connectionType == protocol::ConnectionType::Zone
                                                        ? WorldClientChannel::Zone
                                                        : WorldClientChannel::Chat;
    std::uint32_t            sessionId            = credential;
    bool                     freshAdmission       = false;
    const std::uint64_t      connectionGeneration = existingIdentity.has_value()
                                                        ? existingIdentity->connectionGeneration
                                                        : nextConnectionGeneration_;

    const auto logAdmissionRejection = [&](WorldClientSessionError error)
    {
        ShowWarningFmt(
            "admission: rejected reason={} channel={} source={}",
            ToString(error),
            channel == WorldClientChannel::Zone ? "zone" : "chat",
            sourceAddress);
    };

    if (existingIdentity.has_value())
    {
        const std::uint32_t expectedCredential =
            existingIdentity->admissionCredential != 0
                ? existingIdentity->admissionCredential
                : existingIdentity->ownedSessionId;
        if (existingIdentity->channel != channel ||
            expectedCredential != credential)
        {
            logAdmissionRejection(WorldClientSessionError::AdmissionRejected);
            return {
                WorldClientSessionAction::None,
                WorldClientSessionError::AdmissionRejected,
                channel,
                0,
                {},
                std::nullopt
            };
        }
        sessionId = existingIdentity->ownedSessionId;
        if (!IsCurrentPeer(*existingIdentity))
        {
            return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected, channel, sessionId };
        }
        if (!IsWaitingForSave(*existingIdentity) || retiringMapOwners_.contains(sessionId) ||
            (admissionBarriers_.contains(sessionId) && !admissionBarriers_.at(sessionId).complete))
        {
            WorldClientSessionPlan plan;
            plan.action               = IsWaitingForSave(*existingIdentity)
                                            ? WorldClientSessionAction::WaitingForSave
                                            : WorldClientSessionAction::SessionStarted;
            plan.channel              = channel;
            plan.sessionId            = sessionId;
            plan.admissionCredential  = credential;
            plan.connectionGeneration = connectionGeneration;
            if (plan.action == WorldClientSessionAction::SessionStarted)
            {
                plan.clientSends = MakeSessionFrameClientSends();
            }
            else
            {
                plan.backendSend = RetryRetiringMapOwner(sessionId, std::chrono::steady_clock::now());
            }
            return plan;
        }
    }
    else if (admissionConfig_.required)
    {
        if (sourceAddress.empty() || AdmissionThrottled(sourceAddress))
        {
            logAdmissionRejection(WorldClientSessionError::AdmissionThrottled);
            return {
                WorldClientSessionAction::None,
                WorldClientSessionError::AdmissionThrottled,
                channel,
                0,
                {},
                std::nullopt
            };
        }

        const protocol::ConnectionType admissionChannel =
            channel == WorldClientChannel::Zone
                ? protocol::ConnectionType::Zone
                : protocol::ConnectionType::Chat;
        WorldSessionKeyLookupResult admission = FindWorldSessionKey(
            credential,
            admissionConfig_.serverId,
            admissionChannel);
        if (!admission.Succeeded())
        {
            RecordAdmissionFailure(sourceAddress);
            const WorldClientSessionError admissionError =
                admission.error == WorldSessionKeyConsumeError::QueryFailed
                    ? WorldClientSessionError::RepositoryFailure
                    : WorldClientSessionError::AdmissionRejected;
            logAdmissionRejection(admissionError);
            return {
                WorldClientSessionAction::None,
                admissionError,
                channel,
                0,
                {},
                std::nullopt
            };
        }
        sessionId      = admission.characterId;
        freshAdmission = true;
    }

    const auto waiting = waitingAdmissions_.find(sessionId);
    if (!existingIdentity.has_value() && waiting != waitingAdmissions_.end() &&
        (channel == WorldClientChannel::Zone || waiting->second.identity.admissionCredential != credential))
    {
        logAdmissionRejection(WorldClientSessionError::AlreadyActive);
        return {
            WorldClientSessionAction::None,
            WorldClientSessionError::AlreadyActive,
            channel,
            sessionId,
            {},
            std::nullopt
        };
    }

    // Only a fresh login whose Pending airship claim or refund needs it waits for
    // the barrier. Every other login keeps the normal admission path.
    const bool barrierRequired = channel == WorldClientChannel::Zone && !existingIdentity.has_value() &&
                                 admissionBarrierPredicate_ && admissionBarrierPredicate_(sessionId);
    if (channel == WorldClientChannel::Zone && !existingIdentity.has_value() && !barrierRequired)
    {
        ReleaseAdmissionBarrier(sessionId);
    }

    if (channel == WorldClientChannel::Zone && !existingIdentity.has_value() &&
        (barrierRequired || zoneSessions_.contains(sessionId) || retiringMapOwners_.contains(sessionId)))
    {
        if (freshAdmission)
        {
            db::DbStatus                      consumeStatus;
            const WorldSessionKeyConsumeError consumed = ConsumeWorldSessionKey(
                credential, sessionId, admissionConfig_.serverId, protocol::ConnectionType::Zone, consumeStatus);
            if (consumed != WorldSessionKeyConsumeError::None)
            {
                RecordAdmissionFailure(sourceAddress);
                return { WorldClientSessionAction::None,
                         consumed == WorldSessionKeyConsumeError::QueryFailed
                             ? WorldClientSessionError::RepositoryFailure
                             : WorldClientSessionError::AdmissionRejected,
                         channel,
                         sessionId };
            }
            ClearAdmissionFailures(sourceAddress);
        }

        // The companion chat connection can arrive first with the replacement credential.
        const auto              chat           = chatSessions_.find(sessionId);
        const auto              chatCredential = chatCredentials_.find(sessionId);
        const bool              keepChat       = chat != chatSessions_.end() && chatCredential != chatCredentials_.end() &&
                                                 chatCredential->second == credential;
        const std::uint64_t     chatGeneration = keepChat ? chat->second : 0;
        WorldBackendSessionPlan departure      = ApplyClientDisconnect(sessionId);
        if (!departure.backendSend.has_value())
        {
            departure.backendSend = RetryRetiringMapOwner(sessionId, std::chrono::steady_clock::now());
        }
        if (keepChat)
        {
            chatSessions_.insert_or_assign(sessionId, chatGeneration);
            chatCredentials_.insert_or_assign(sessionId, credential);
        }
        const auto waitDeadline = std::chrono::steady_clock::now() + kReplacementSaveWait;
        waitingAdmissions_.emplace(
            sessionId,
            WaitingAdmission{ WorldPeerChannel{ channel, sessionId, credential, connectionGeneration },
                              subPacket,
                              currentZoneId,
                              waitDeadline,
                              barrierRequired });
        if (barrierRequired)
        {
            StartAdmissionBarrier(sessionId, routeTable, waitDeadline);
        }
        ++nextConnectionGeneration_;
        WorldClientSessionPlan plan;
        plan.action               = WorldClientSessionAction::WaitingForSave;
        plan.channel              = channel;
        plan.sessionId            = sessionId;
        plan.admissionCredential  = credential;
        plan.connectionGeneration = connectionGeneration;
        plan.backendSend          = std::move(departure.backendSend);
        plan.backendSends         = std::move(departure.backendSends);
        plan.clientPacketSends    = std::move(departure.clientPacketSends);
        if (barrierRequired)
        {
            auto sends = RetryAdmissionBarriers(std::chrono::steady_clock::now());
            plan.backendSends.insert(plan.backendSends.end(), sends.begin(), sends.end());
        }
        return plan;
    }

    std::optional<CharacterZoneRecord> characterProfile;
    if (channel == WorldClientChannel::Zone && admissionConfig_.resolveCharacterZone)
    {
        CharacterZoneLoadResult loaded = LoadCharacterZone(sessionId);
        if (!loaded.Succeeded())
        {
            if (freshAdmission)
            {
                RecordAdmissionFailure(sourceAddress);
            }
            logAdmissionRejection(WorldClientSessionError::RepositoryFailure);
            return {
                WorldClientSessionAction::None,
                WorldClientSessionError::RepositoryFailure,
                channel,
                sessionId,
                {},
                std::nullopt
            };
        }
        characterProfile = *loaded.zone;
        currentZoneId    = loaded.zone->jailed ? 177U : loaded.zone->EffectiveZoneId();
    }

    // Only the routed Map gates this login; it is not the client's failure,
    // and no credential has been consumed, so the client may simply retry.
    if (channel == WorldClientChannel::Zone && admissionConfig_.requireEstablishedMap)
    {
        const ZoneServer* routed = routeTable.GetZoneServer(currentZoneId);
        if (routed != nullptr && CaptureIpcPeerScope(routed->Endpoint()).kind != bahamut::ipc::MessageScope::Peer)
        {
            logAdmissionRejection(WorldClientSessionError::MapUnavailable);
            return { WorldClientSessionAction::None, WorldClientSessionError::MapUnavailable, channel, sessionId };
        }
    }

    WorldSession session{ sessionId, currentZoneId };
    session.ipcAssociations  = ipcAssociations_;
    session.lastClientPacket = std::chrono::steady_clock::now();
    if (characterProfile.has_value())
    {
        session.activeLinkshellName = characterProfile->activeLinkshellName;
    }
    std::optional<SessionHandoffPlan> handoff;
    if (channel == WorldClientChannel::Zone)
    {
        if (nextRegistrationGeneration_ == 0)
        {
            return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected, channel, sessionId };
        }
        // Reserve on the candidate before Begin copies it; rejected admission
        // never publishes or consumes this registration identity.
        session.registrationGeneration = nextRegistrationGeneration_;
        if (const auto barrier = admissionBarriers_.find(sessionId); barrier != admissionBarriers_.end())
        {
            if (!barrier->second.complete)
            {
                return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected, channel, sessionId };
            }
            for (const auto& member : barrier->second.members)
            {
                session.mapGrants.push_back({ member.endpoint, { member.incarnation, member.grant, session.registrationGeneration }, barrier->second.id, member.scope });
            }
        }
        // A resumed admission claimed the row before it got here. A busy row
        // is refused before the admission credential is consumed, so the
        // client's next login retries it without counting as a failure.
        CharacterSessionClaim claimed = CharacterSessionClaim::Claimed;
        if (admissionConfig_.claimCharacterSessions && !existingIdentity.has_value())
        {
            const CharacterSessionClaimResult claim = ClaimCharacterSession(sessionId);
            claimed                                 = claim.result;
            session.sessionKey                      = claim.key;
        }
        if (claimed != CharacterSessionClaim::Claimed)
        {
            if (freshAdmission && claimed == CharacterSessionClaim::Failed)
            {
                RecordAdmissionFailure(sourceAddress);
            }
            logAdmissionRejection(WorldClientSessionError::RepositoryFailure);
            return { WorldClientSessionAction::None, WorldClientSessionError::RepositoryFailure, channel, sessionId };
        }
        handoff = PlanInitialSessionBegin(session, routeTable, true);
        if (!handoff->Succeeded() || !handoff->send.has_value())
        {
            if (freshAdmission)
            {
                RecordAdmissionFailure(sourceAddress);
            }
            logAdmissionRejection(WorldClientSessionError::MissingRoute);
            return {
                WorldClientSessionAction::None,
                WorldClientSessionError::MissingRoute,
                WorldClientChannel::Zone,
                sessionId,
                {},
                std::nullopt
            };
        }
    }

    if (freshAdmission)
    {
        db::DbStatus                      consumeStatus;
        const WorldSessionKeyConsumeError consumed = ConsumeWorldSessionKey(
            credential,
            sessionId,
            admissionConfig_.serverId,
            channel == WorldClientChannel::Zone
                ? protocol::ConnectionType::Zone
                : protocol::ConnectionType::Chat,
            consumeStatus);
        if (consumed != WorldSessionKeyConsumeError::None)
        {
            RecordAdmissionFailure(sourceAddress);
            const WorldClientSessionError consumeError =
                consumed == WorldSessionKeyConsumeError::QueryFailed
                    ? WorldClientSessionError::RepositoryFailure
                    : WorldClientSessionError::AdmissionRejected;
            logAdmissionRejection(consumeError);
            return {
                WorldClientSessionAction::None,
                consumeError,
                channel,
                sessionId,
                {},
                std::nullopt
            };
        }
        ClearAdmissionFailures(sourceAddress);
        ShowInfoFmt(
            "session-key: consumed characterId={} channel={}",
            sessionId,
            channel == WorldClientChannel::Zone ? "zone" : "chat");
    }

    if (channel == WorldClientChannel::Chat)
    {
        chatSessions_.insert_or_assign(sessionId, connectionGeneration);
        chatCredentials_.insert_or_assign(sessionId, credential);
    }
    else
    {
        if (freshAdmission)
        {
            zoneSessions_.emplace(sessionId, session);
        }
        else
        {
            zoneSessions_.insert_or_assign(sessionId, session);
        }
        ++nextRegistrationGeneration_;
        zonePeerGenerations_.insert_or_assign(sessionId, connectionGeneration);
        admissionBarriers_.erase(sessionId);
        partyManager_.RegisterSession(sessionId, session.registrationGeneration);
        if (characterProfile.has_value())
        {
            SetSessionName(sessionId, characterProfile->name);
        }
    }

    WorldClientSessionPlan plan = {
        WorldClientSessionAction::SessionStarted,
        WorldClientSessionError::None,
        channel,
        sessionId,
        MakeSessionFrameClientSends(),
        handoff.has_value() ? std::move(handoff->send) : std::nullopt
    };
    plan.connectionGeneration = connectionGeneration;
    if (!existingIdentity.has_value())
    {
        ++nextConnectionGeneration_;
    }
    plan.admissionCredential = credential;
    return plan;
}

bool WorldClientSessionRegistry::AdmissionThrottled(std::string_view sourceAddress)
{
    const auto found = admissionFailures_.find(std::string(sourceAddress));
    if (found == admissionFailures_.end())
    {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - found->second.startedAt >= kAdmissionFailureWindow)
    {
        admissionFailures_.erase(found);
        return false;
    }
    return found->second.failures >= kAdmissionFailureLimit;
}

void WorldClientSessionRegistry::RecordAdmissionFailure(std::string_view sourceAddress)
{
    if (sourceAddress.empty())
    {
        return;
    }
    const auto              now    = std::chrono::steady_clock::now();
    AdmissionFailureWindow& window = admissionFailures_[std::string(sourceAddress)];
    if (window.failures == 0 || now - window.startedAt >= kAdmissionFailureWindow)
    {
        window.startedAt = now;
        window.failures  = 1;
        return;
    }
    ++window.failures;
}

void WorldClientSessionRegistry::ClearAdmissionFailures(std::string_view sourceAddress)
{
    admissionFailures_.erase(std::string(sourceAddress));
}

bool WorldClientSessionRegistry::IsWaitingForSave(const WorldPeerChannel& identity) const
{
    const auto found = waitingAdmissions_.find(identity.ownedSessionId);
    return identity.channel == WorldClientChannel::Zone && found != waitingAdmissions_.end() &&
           found->second.identity.connectionGeneration == identity.connectionGeneration;
}

void WorldClientSessionRegistry::CancelWaitingAdmission(const WorldPeerChannel& identity)
{
    if (IsWaitingForSave(identity))
    {
        if (const auto chat = chatCredentials_.find(identity.ownedSessionId);
            chat != chatCredentials_.end() && chat->second == identity.admissionCredential)
        {
            chatSessions_.erase(identity.ownedSessionId);
            chatCredentials_.erase(chat);
        }
        waitingAdmissions_.erase(identity.ownedSessionId);
        ReleaseAdmissionBarrier(identity.ownedSessionId);
    }
}

WorldClientSessionPlan WorldClientSessionRegistry::ResumeWaitingAdmission(
    const WorldPeerChannel&               identity,
    const RouteTable&                     routeTable,
    std::chrono::steady_clock::time_point now)
{
    const auto found = waitingAdmissions_.find(identity.ownedSessionId);
    if (!IsWaitingForSave(identity))
    {
        return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected };
    }
    const bool barrierRequired = found->second.barrierRequired;
    ReleaseStalledMapOwner(identity.ownedSessionId, now);
    const auto barrier = admissionBarriers_.find(identity.ownedSessionId);
    if (barrierRequired && barrier == admissionBarriers_.end())
    {
        // The incomplete barrier expired with its admission and was erased.
        CancelWaitingAdmission(identity);
        return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected };
    }
    if (retiringMapOwners_.contains(identity.ownedSessionId) || (barrierRequired && !barrier->second.complete))
    {
        if (now >= found->second.deadline)
        {
            CancelWaitingAdmission(identity);
            return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected };
        }
        WorldClientSessionPlan plan{ WorldClientSessionAction::WaitingForSave };
        plan.backendSend  = RetryRetiringMapOwner(identity.ownedSessionId, now);
        plan.backendSends = RetryAdmissionBarriers(now);
        return plan;
    }

    if (barrierRequired)
    {
        const bool sameTopology = barrier->second.members.size() == routeTable.ZoneServers().size() &&
                                  std::all_of(routeTable.ZoneServers().begin(), routeTable.ZoneServers().end(), [&](const auto& server)
                                              {
                                                  return std::any_of(barrier->second.members.begin(), barrier->second.members.end(), [&](const auto& member)
                                                                     {
                                                                         return member.endpoint == server.Endpoint();
                                                                     });
                                              });
        if (!sameTopology)
        {
            CancelWaitingAdmission(identity);
            return { WorldClientSessionAction::None, WorldClientSessionError::AdmissionRejected };
        }
    }

    std::optional<CharacterSessionClaimResult> claim;
    if (admissionConfig_.claimCharacterSessions)
    {
        claim = ClaimCharacterSession(identity.ownedSessionId);
        if (claim->result != CharacterSessionClaim::Claimed)
        {
            // A Map transaction still holds the row; the admission waits until it ends.
            if (now >= found->second.deadline)
            {
                CancelWaitingAdmission(identity);
                return { WorldClientSessionAction::None, WorldClientSessionError::RepositoryFailure };
            }
            WorldClientSessionPlan plan{ WorldClientSessionAction::WaitingForSave };
            plan.backendSends = RetryAdmissionBarriers(now);
            return plan;
        }
    }

    const WaitingAdmission waiting = found->second;
    WorldClientSessionPlan plan    = ApplySessionId(
        waiting.sessionFrame, protocol::ConnectionType::Zone, waiting.zoneId, routeTable, {}, identity);
    if (plan.Succeeded())
    {
        waitingAdmissions_.erase(identity.ownedSessionId);
        if (const auto admitted = zoneSessions_.find(identity.ownedSessionId); claim && admitted != zoneSessions_.end())
        {
            admitted->second.sessionKey = claim->key;
        }
    }
    else
    {
        CancelWaitingAdmission(identity);
    }
    return plan;
}

void WorldClientSessionRegistry::SetAdmissionBarrierPredicate(AdmissionBarrierPredicate predicate)
{
    admissionBarrierPredicate_ = std::move(predicate);
}

void WorldClientSessionRegistry::StartAdmissionBarrier(std::uint32_t sessionId, const RouteTable& routeTable, std::chrono::steady_clock::time_point deadline)
{
    AdmissionBarrier barrier;
    barrier.deadline = deadline;
    std::random_device random;
    do
    {
        barrier.id = { (static_cast<std::uint64_t>(random()) << 32) | random(), (static_cast<std::uint64_t>(random()) << 32) | random() };
    } while (!barrier.id.Valid());
    for (const auto& server : routeTable.ZoneServers())
    {
        AdmissionBarrierMember member;
        member.endpoint = server.Endpoint();
        member.scope    = CaptureIpcPeerScope(member.endpoint);
        barrier.members.push_back(std::move(member));
    }
    if (const auto old = admissionBarriers_.find(sessionId); old != admissionBarriers_.end())
    {
        for (const auto& member : old->second.members)
        {
            if (std::none_of(barrier.members.begin(), barrier.members.end(), [&](const auto& value)
                             {
                                 return value.endpoint == member.endpoint;
                             }))
            {
                AdmissionBarrierMember retained;
                retained.endpoint = member.endpoint;
                retained.scope    = member.scope;
                barrier.members.push_back(std::move(retained));
            }
        }
    }
    admissionBarriers_.insert_or_assign(sessionId, std::move(barrier));
}

void WorldClientSessionRegistry::ReleaseAdmissionBarrier(std::uint32_t sessionId)
{
    const auto found = admissionBarriers_.find(sessionId);
    if (found == admissionBarriers_.end())
    {
        return;
    }
    for (const auto& member : found->second.members)
    {
        if (member.incarnation.Valid())
        {
            pendingBarrierReleases_.push_back({ member.endpoint, bahamut::ipc::MapAdmissionRelease{ sessionId, found->second.id, member.incarnation }, member.scope });
        }
    }
    admissionBarriers_.erase(found);
}

std::vector<BackendSend> WorldClientSessionRegistry::ExpireAdmissionBarriers(std::chrono::steady_clock::time_point now)
{
    // An incomplete barrier stops retrying when its admission expires. The
    // waiting claim then fails like any other timed-out admission.
    std::vector<std::uint32_t> expired;
    for (const auto& [sessionId, barrier] : admissionBarriers_)
    {
        if (now >= barrier.deadline)
        {
            expired.push_back(sessionId);
        }
    }
    for (const auto sessionId : expired)
    {
        if (const auto waiting = waitingAdmissions_.find(sessionId); waiting != waitingAdmissions_.end())
        {
            const WorldPeerChannel identity = waiting->second.identity;
            CancelWaitingAdmission(identity);
        }
        ReleaseAdmissionBarrier(sessionId);
    }
    return std::exchange(pendingBarrierReleases_, {});
}

std::vector<BackendSend> WorldClientSessionRegistry::RetryAdmissionBarriers(std::chrono::steady_clock::time_point now)
{
    std::vector<BackendSend> sends = ExpireAdmissionBarriers(now);
    for (auto& [sessionId, barrier] : admissionBarriers_)
    {
        if (barrier.complete || now < barrier.nextRetry)
        {
            continue;
        }
        barrier.nextRetry      = now + kRetiringMapEndRetryInterval;
        const bool allAccepted = !barrier.members.empty() && std::all_of(barrier.members.begin(), barrier.members.end(), [](const auto& member)
                                                                         {
                                                                             return member.accepted;
                                                                         });
        for (const auto& member : barrier.members)
        {
            if (member.ready)
            {
                continue;
            }
            if (!member.challenge.Valid())
            {
                sends.push_back({ member.endpoint, bahamut::ipc::MapAdmissionQuery{ sessionId, barrier.id }, member.scope });
            }
            else
            {
                if (allAccepted && !member.publishedRequests.empty())
                {
                    sends.push_back({ member.endpoint, bahamut::ipc::MapAdmissionClosePublished{ sessionId, barrier.id, member.incarnation, member.publishedRequests }, member.scope });
                }
                sends.push_back({ member.endpoint, bahamut::ipc::MapAdmissionConfirm{ sessionId, barrier.id, member.incarnation, member.challenge, worldIncarnation_ }, member.scope });
                // A restarted endpoint has no record of this confirm. A harmless query discovers its new boot.
                sends.push_back({ member.endpoint, bahamut::ipc::MapAdmissionQuery{ sessionId, barrier.id }, member.scope });
            }
        }
    }
    return sends;
}

std::vector<BackendSend> WorldClientSessionRegistry::ApplyAdmissionChallenge(const ZoneEndpoint& endpoint, const bahamut::ipc::MapAdmissionChallenge& message)
{
    const auto found = admissionBarriers_.find(message.sessionId);
    if (found == admissionBarriers_.end() || found->second.id != message.barrier ||
        !message.incarnation.Valid() || !message.challenge.Valid() || found->second.complete)
    {
        return {};
    }
    auto&      barrier = found->second;
    const auto member  = std::find_if(barrier.members.begin(), barrier.members.end(), [&](const auto& value)
                                      {
                                         return value.endpoint == endpoint;
                                      });
    if (member == barrier.members.end() || member->scope != CaptureIpcPeerScope(endpoint) || (member->incarnation == message.incarnation && member->challenge == message.challenge))
    {
        return {};
    }
    const bool changedBoot = member->incarnation.Valid() && member->incarnation != message.incarnation;
    if (changedBoot)
    {
        for (auto& value : barrier.members)
        {
            value.accepted = false;
            value.ready    = false;
            value.grant    = {};
        }
    }
    member->incarnation = message.incarnation;
    member->challenge   = message.challenge;
    barrier.nextRetry   = changedBoot ? std::chrono::steady_clock::time_point{} : std::chrono::steady_clock::now() + kRetiringMapEndRetryInterval;
    return { { endpoint, bahamut::ipc::MapAdmissionConfirm{ message.sessionId, message.barrier, message.incarnation, message.challenge, worldIncarnation_ }, member->scope } };
}

std::vector<BackendSend> WorldClientSessionRegistry::ApplyAdmissionState(const ZoneEndpoint& endpoint, const bahamut::ipc::MapAdmissionState& message)
{
    const auto found = admissionBarriers_.find(message.sessionId);
    if (found == admissionBarriers_.end())
    {
        // A Map reports a hold this World no longer backs: its release was lost
        // or never sent. A live session that holds the grant keeps it; a retiring
        // owner keeps only the grant of the Map whose End it still awaits, since
        // its other grants were released when it ended.
        const auto held = [&](const WorldSession* session, bool retiring)
        {
            return session && (!retiring || session->currentRoute == endpoint) && std::any_of(session->mapGrants.begin(), session->mapGrants.end(), [&](const auto& grant)
                                                                                              {
                                                                                                  return grant.endpoint == endpoint && grant.admissionStatus.incarnation == message.incarnation &&
                                                                                                         grant.admissionStatus.grant == message.grant;
                                                                                              });
        };
        if (!message.accepted || !message.incarnation.Valid() || held(GetZoneSession(message.sessionId), false) ||
            held(GetRetiringMapOwner(message.sessionId), true))
        {
            return {};
        }
        return { { endpoint, bahamut::ipc::MapAdmissionRelease{ message.sessionId, message.barrier, message.incarnation }, CaptureIpcPeerScope(endpoint) } };
    }
    if (found->second.id != message.barrier || found->second.complete)
    {
        return {};
    }
    auto&      barrier = found->second;
    const auto member  = std::find_if(barrier.members.begin(), barrier.members.end(), [&](const auto& value)
                                      {
                                         return value.endpoint == endpoint;
                                      });
    if (member == barrier.members.end() || member->scope != CaptureIpcPeerScope(endpoint) || !member->incarnation.Valid() || member->incarnation != message.incarnation)
    {
        return {};
    }
    const bool allAcceptedBefore = !barrier.members.empty() && std::all_of(barrier.members.begin(), barrier.members.end(), [](const auto& value)
                                                                           {
                                                                               return value.accepted;
                                                                           });
    const bool newPublishedWork  = member->publishedRequests.size() != message.publishedRequests.size() ||
                                   !std::equal(member->publishedRequests.begin(), member->publishedRequests.end(), message.publishedRequests.begin(), message.publishedRequests.end(), [](const auto& left, const auto& right)
                                               {
                                                  return bahamut::ipc::ToBytes(left) == bahamut::ipc::ToBytes(right);
                                               });
    if (!message.accepted)
    {
        member->challenge = {};
        member->accepted  = false;
        member->ready     = false;
        member->grant     = {};
        return {};
    }
    member->accepted          = true;
    member->publishedRequests = message.publishedRequests;
    member->ready             = message.ready && message.grant.Valid();
    member->grant             = member->ready ? message.grant : bahamut::ipc::AdmissionId{};
    barrier.complete          = !barrier.members.empty() && std::all_of(barrier.members.begin(), barrier.members.end(), [](const auto& value)
                                                                        {
                                                                   return value.accepted && value.ready;
                                                                        });
    if (barrier.complete)
    {
        retiringMapOwners_.erase(message.sessionId);
        return {};
    }
    const bool               allAccepted = !barrier.members.empty() && std::all_of(barrier.members.begin(), barrier.members.end(), [](const auto& value)
                                                                                   {
                                                                         return value.accepted;
                                                                                   });
    std::vector<BackendSend> sends;
    if (allAccepted && (!allAcceptedBefore || (newPublishedWork && !member->publishedRequests.empty())))
    {
        for (const auto& value : barrier.members)
        {
            if (!value.ready && !value.publishedRequests.empty())
            {
                sends.push_back({ value.endpoint, bahamut::ipc::MapAdmissionClosePublished{ message.sessionId, barrier.id, value.incarnation, value.publishedRequests }, value.scope });
                sends.push_back({ value.endpoint, bahamut::ipc::MapAdmissionConfirm{ message.sessionId, barrier.id, value.incarnation, value.challenge, worldIncarnation_ }, value.scope });
            }
        }
        barrier.nextRetry = std::chrono::steady_clock::now() + kRetiringMapEndRetryInterval;
    }
    return sends;
}

bahamut::ipc::AdmissionStatus WorldClientSessionRegistry::AdmissionStatusFor(std::uint32_t sessionId, const ZoneEndpoint& endpoint) const
{
    const auto* session = GetZoneSession(sessionId);
    if (!session)
    {
        session = GetRetiringMapOwner(sessionId);
    }
    if (!session)
    {
        return {};
    }
    const auto found = std::find_if(session->mapGrants.begin(), session->mapGrants.end(), [&](const auto& value)
                                    {
                                        return value.endpoint == endpoint;
                                    });
    return found == session->mapGrants.end() ? bahamut::ipc::AdmissionStatus{} : found->admissionStatus;
}

bool WorldClientSessionRegistry::AuthorizeAdmissionTraffic(std::uint32_t sessionId, const ZoneEndpoint& endpoint, const bahamut::ipc::AdmissionStatus& admissionStatus) const
{
    const auto expected = AdmissionStatusFor(sessionId, endpoint);
    if (!expected.Valid())
    {
        return !admissionStatus.Valid();
    }
    return admissionStatus.Valid() && admissionStatus.mapRegistrationGeneration != 0 && expected == admissionStatus;
}

} // namespace bahamut::world
