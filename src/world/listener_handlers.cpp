#include "listener_handlers.h"

#include "ipc.h"
#include "ipc_server.h"
#include "log/log.h"
#include "protocol/base_packet.h"
#include "protocol/opcodes.h"
#include "protocol/packet_diagnostics.h"
#include "session_response.h"
#include "world_packet_processor.h"
#include "zone/zone_record.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::world
{
namespace
{

using bahamut::protocol::diagnostics::HexPreview;
using bahamut::protocol::diagnostics::HexWord;
using bahamut::protocol::diagnostics::PacketOpcodes;
using bahamut::protocol::diagnostics::ReadUInt64;
using bahamut::protocol::diagnostics::WordListSummary;

[[nodiscard]] std::uint32_t UnixSecondsNow()
{
    using namespace std::chrono;
    return static_cast<std::uint32_t>(
        duration_cast<seconds>(system_clock::now().time_since_epoch()).count());
}

[[nodiscard]] std::uint64_t UnixMillisecondsNow()
{
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

[[nodiscard]] std::string_view ToString(WorldPacketProcessorError error)
{
    switch (error)
    {
        case WorldPacketProcessorError::None:
            return "none";
        case WorldPacketProcessorError::InvalidBasePacket:
            return "invalid-base-packet";
        case WorldPacketProcessorError::UnsupportedCompressedPacket:
            return "unsupported-compressed-packet";
        case WorldPacketProcessorError::UnsupportedPacket:
            return "unsupported-packet";
        case WorldPacketProcessorError::InvalidPacket:
            return "invalid-packet";
        case WorldPacketProcessorError::UnsupportedConnectionType:
            return "unsupported-connection-type";
        case WorldPacketProcessorError::MissingSession:
            return "missing-session";
        case WorldPacketProcessorError::MissingRoute:
            return "missing-route";
        case WorldPacketProcessorError::RepositoryFailure:
            return "repository-failure";
        case WorldPacketProcessorError::SessionIdentityMismatch:
            return "session-identity-mismatch";
    }

    return "unknown";
}

[[nodiscard]] std::optional<bahamut::protocol::BasePacket> WrapSingleSubPacket(
    const bahamut::protocol::SubPacket& subPacket,
    std::uint64_t                       baseTimestamp)
{
    return bahamut::protocol::MakeBasePacket(
        bahamut::protocol::ConnectionType::Unknown,
        true,
        std::span<const bahamut::protocol::SubPacket>(&subPacket, 1),
        baseTimestamp);
}

[[nodiscard]] std::vector<std::uint16_t> SubpacketTypes(
    const bahamut::protocol::BasePacket& packet)
{
    std::vector<std::uint16_t> types;
    types.reserve(packet.subPackets.size());
    for (const bahamut::protocol::SubPacket& subPacket : packet.subPackets)
    {
        types.push_back(subPacket.header.type);
    }

    return types;
}

[[nodiscard]] std::optional<std::uint32_t> PacketSessionHint(
    const bahamut::protocol::SubPacket& subPacket)
{
    if (subPacket.header.targetId != 0)
    {
        return subPacket.header.targetId;
    }

    if (subPacket.header.sourceId != 0)
    {
        return subPacket.header.sourceId;
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> TryBuildSessionReadyFollowUp(
    const bahamut::net::TcpPeer&                          peer,
    std::span<const std::uint8_t>                         bytes,
    const std::unordered_map<std::string, std::uint32_t>& peerSessions,
    std::optional<std::uint32_t>*                         readySessionId)
{
    bahamut::protocol::BasePacketParseResult parsed = bahamut::protocol::ParseBasePacket(bytes);
    if (!parsed.Succeeded())
    {
        return std::nullopt;
    }

    std::optional<std::uint32_t> sessionId;
    bool                         sawSessionReady = false;
    bool                         sawWorldPing    = false;
    bool                         sawGameTraffic  = false;
    for (const bahamut::protocol::SubPacket& subPacket : parsed.packet->subPackets)
    {
        if (subPacket.header.type == static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldSessionReady))
        {
            sawSessionReady = true;
            sessionId       = PacketSessionHint(subPacket);
        }
        else if (subPacket.header.type == static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::WorldPing))
        {
            sawWorldPing = true;
        }
        else
        {
            sawGameTraffic = true;
        }
    }

    // Mixed keepalive bundles must retain their gameplay packets.
    if (sawSessionReady && sawGameTraffic)
    {
        return std::nullopt;
    }

    if (!sawSessionReady)
    {
        if (sawWorldPing)
        {
            DebugSessionsFmt(
                "session: observed client 0x0008 wait response from {}",
                bahamut::net::FormatTcpPeer(peer));
        }

        return std::nullopt;
    }

    auto remembered = peerSessions.find(bahamut::net::FormatTcpPeer(peer));
    if (remembered != peerSessions.end())
    {
        sessionId = remembered->second;
    }

    if (!sessionId.has_value())
    {
        ShowWarningFmt(
            "session: ready follow-up has no session for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    if (readySessionId != nullptr)
    {
        *readySessionId = *sessionId;
    }

    std::optional<bahamut::protocol::SubPacket> ping =
        BuildWorldPingPacket(*sessionId, UnixSecondsNow());
    if (!ping.has_value())
    {
        return std::nullopt;
    }

    std::optional<bahamut::protocol::BasePacket> packet =
        WrapSingleSubPacket(*ping, UnixMillisecondsNow());
    if (!packet.has_value())
    {
        return std::nullopt;
    }

    std::vector<bahamut::protocol::BasePacket> packets;
    packets.push_back(std::move(*packet));

    DebugSessionsFmt(
        "session: processed ready follow-up from {}: sessionId={} responseTypes=0x0008",
        bahamut::net::FormatTcpPeer(peer),
        *sessionId);

    return SerializeWorldResponsePackets(packets);
}

[[nodiscard]] bool AppendClientPacketSends(
    std::vector<bahamut::protocol::BasePacket>& packets,
    const std::vector<WorldClientPacketSend>&   sends,
    std::uint32_t                               peerSessionId,
    WorldClientChannel                          peerChannel,
    std::uint64_t                               baseTimestamp,
    const WorldClientSessionRegistry&           registry)
{
    for (const WorldClientPacketSend& send : sends)
    {
        if (!IsWorldClientPacketSendAuthorized(send, registry) ||
            send.targetSessionId != peerSessionId || send.targetChannel != peerChannel)
        {
            DebugSessionsFmt(
                "session: deferred cross-session client packet targetSessionId={} peerSessionId={}",
                send.targetSessionId,
                peerSessionId);
            continue;
        }

        bahamut::protocol::SubPacket packet = send.packet;
        packet.header.targetId              = send.targetSessionId;
        std::optional<bahamut::protocol::BasePacket> basePacket =
            WrapSingleSubPacket(packet, baseTimestamp);
        if (!basePacket.has_value())
        {
            return false;
        }

        packets.push_back(std::move(*basePacket));
    }

    return true;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> BuildBackendClientResponseBytes(
    const bahamut::net::TcpPeer&                  peer,
    std::span<const bahamut::protocol::SubPacket> backendClientSends)
{
    if (backendClientSends.empty())
    {
        return std::nullopt;
    }

    const std::uint64_t                        baseTimestamp = UnixMillisecondsNow();
    std::vector<bahamut::protocol::BasePacket> packets;
    packets.reserve(backendClientSends.size());
    for (const bahamut::protocol::SubPacket& packet : backendClientSends)
    {
        std::optional<bahamut::protocol::BasePacket> basePacket =
            WrapSingleSubPacket(packet, baseTimestamp);
        if (!basePacket.has_value())
        {
            ShowErrorFmt(
                "ipc: client response serialization failed for {}",
                bahamut::net::FormatTcpPeer(peer));
            return std::nullopt;
        }

        packets.push_back(std::move(*basePacket));
    }

    std::optional<std::vector<std::uint8_t>> response = SerializeWorldResponsePackets(packets);
    if (!response.has_value())
    {
        ShowErrorFmt(
            "ipc: client response serialization failed for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    return response;
}

void NoteTradeRosterDeleteSerialized(
    WorldClientSessionRegistry& registry,
    const protocol::SubPacket&  packet)
{
    if (packet.GameOpcode() != static_cast<std::uint16_t>(protocol::MapServerOpcode::DeleteGroup) ||
        ReadUInt64(packet, 0x00) != 3)
    {
        return;
    }
    const auto groupId = ReadUInt64(packet, 0x08);
    if (groupId && ReadUInt64(packet, 0x18) == groupId)
    {
        registry.NoteTradeRosterDeleteSerialized(packet.header.targetId, *groupId);
    }
}

} // namespace

void QueueCrossPeerWorldClientPackets(
    std::string_view                                         currentPeerKey,
    std::span<const WorldClientPacketSend>                   sends,
    const std::unordered_map<std::string, WorldPeerChannel>& peerChannels,
    PendingWorldClientPackets&                               pendingWorldClientPackets,
    std::size_t                                              byteLimit,
    const WorldClientSessionRegistry*                        registry)
{
    for (const WorldClientPacketSend& send : sends)
    {
        if (send.scope.kind == bahamut::ipc::MessageScope::Session &&
            (registry == nullptr || !IsWorldClientPacketSendAuthorized(send, *registry)))
        {
            continue;
        }
        for (const auto& [targetPeerKey, targetChannel] : peerChannels)
        {
            if (targetPeerKey == currentPeerKey ||
                targetChannel.ownedSessionId != send.targetSessionId ||
                targetChannel.channel != send.targetChannel)
            {
                continue;
            }

            const std::size_t heldBytes =
                sizeof(protocol::SubPacket) + send.packet.payload.size();
            const auto        existing = pendingWorldClientPackets.find(targetPeerKey);
            const std::size_t pendingBytes =
                existing == pendingWorldClientPackets.end()
                    ? 0
                    : existing->second.heldBytes;
            if (heldBytes > byteLimit || pendingBytes > byteLimit - heldBytes)
            {
                ShowWarningFmt(
                    "listener: pending world client packet bytes for {} exceeded cap: heldBytes={} packetBytes={} limit={}; dropping packet",
                    targetPeerKey,
                    pendingBytes,
                    heldBytes,
                    byteLimit);
                break;
            }

            PendingWorldClientPacketBatch& pending =
                pendingWorldClientPackets[targetPeerKey];
            WorldClientPacketSend queued  = send;
            queued.packet.header.targetId = send.targetSessionId;
            pending.sends.push_back(std::move(queued));
            pending.heldBytes += heldBytes;
            break;
        }
    }
}

std::optional<std::vector<std::uint8_t>> BuildPendingWorldClientResponse(
    const bahamut::net::TcpPeer&                                          peer,
    PendingWorldClientPackets&                                            pendingWorldClientPackets,
    WorldClientSessionRegistry&                                           registry,
    const std::unordered_map<std::string, WorldPeerChannel>*              peerChannels,
    const std::unordered_map<std::string, DeferredBackendClientResponse>* pendingBackendResponses)
{
    const std::string peerKey = bahamut::net::FormatTcpPeer(peer);
    auto              pending = pendingWorldClientPackets.find(peerKey);
    if (pending == pendingWorldClientPackets.end())
    {
        return std::nullopt;
    }

    const std::uint64_t                        baseTimestamp = UnixMillisecondsNow();
    std::vector<bahamut::protocol::BasePacket> packets;
    packets.reserve(pending->second.sends.size());
    PendingWorldClientPacketBatch deferred;
    const bool                    waitingForProjection = pendingBackendResponses != nullptr &&
                                                         pendingBackendResponses->contains(peerKey);
    for (const WorldClientPacketSend& send : pending->second.sends)
    {
        const bool peerMatches = (send.scope.kind != bahamut::ipc::MessageScope::Session &&
                                  !send.tellAuthorization.has_value() && !send.selectedGroupAuthorization.has_value()) ||
                                 (peerChannels != nullptr && peerChannels->contains(peerKey) &&
                                  peerChannels->at(peerKey).ownedSessionId == send.targetSessionId &&
                                  peerChannels->at(peerKey).channel == send.targetChannel &&
                                  registry.IsCurrentPeer(peerChannels->at(peerKey)));
        if (!peerMatches || !IsWorldClientPacketSendAuthorized(send, registry))
        {
            continue;
        }
        if (waitingForProjection && send.selectedGroupAuthorization.has_value() &&
            send.selectedGroupAuthorization->kind == WorldClientPacketSend::SelectedGroupAuthorization::Kind::PlayerLinkshell)
        {
            deferred.sends.push_back(send);
            deferred.heldBytes += sizeof(protocol::SubPacket) + send.packet.payload.size();
            continue;
        }
        std::optional<protocol::BasePacket> basePacket =
            WrapSingleSubPacket(send.packet, baseTimestamp);
        if (!basePacket.has_value())
        {
            return std::nullopt;
        }
        packets.push_back(std::move(*basePacket));
    }

    std::optional<std::vector<std::uint8_t>> response =
        packets.empty() ? std::nullopt : SerializeWorldResponsePackets(packets);
    if (deferred.sends.empty())
    {
        pendingWorldClientPackets.erase(pending);
    }
    else
    {
        pending->second = std::move(deferred);
    }
    if (response.has_value())
    {
        for (const auto& packet : packets)
        {
            NoteTradeRosterDeleteSerialized(registry, packet.subPackets.front());
        }
        return response;
    }
    return std::nullopt;
}

void ReleasePendingBackendResponseGateForWorldGroupInit(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::uint32_t                                                   sessionId,
    std::span<const WorldClientPacketSend>                          sends)
{
    for (auto& [peerKey, pendingResponse] : pendingBackendResponses)
    {
        if (pendingResponse.sessionId != sessionId)
        {
            continue;
        }
        std::vector<WorldClientPacketSend> scopedSends;
        if (pendingResponse.scope.kind == bahamut::ipc::MessageScope::Session)
        {
            std::copy_if(sends.begin(), sends.end(), std::back_inserter(scopedSends), [&](const auto& send)
                         {
                             return send.targetSessionId == sessionId && send.scope == pendingResponse.scope;
                         });
        }
        const auto matchingSends = pendingResponse.scope.kind == bahamut::ipc::MessageScope::Session
                                       ? std::span<const WorldClientPacketSend>(scopedSends)
                                       : sends;
        // Initial login can include /_init before the deferred roster arms its wait.
        if (const auto group = FindPartyGroupHeaderGroupId(matchingSends);
            group && ContainsWorldGroupInitResponse(matchingSends, *group))
        {
            MarkInitializedWorldGroup(pendingResponse, *group);
        }
        if (!ReleaseDeferredBackendResponseAfterWorldGroupInit(pendingResponse, matchingSends))
        {
            continue;
        }

        DebugIpcFmt(
            "ipc: released deferred response for {}: sessionId={} worldGroupInit={} reason=group-init",
            peerKey,
            pendingResponse.sessionId,
            HexWord(pendingResponse.waitForWorldGroupInitGroupId));
    }
}

void RecordDispatchedBackendSends(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    const std::string&                                              peerKey,
    std::uint32_t                                                   sessionId,
    std::size_t                                                     backendSendCount,
    std::size_t                                                     dispatchedReplyCount,
    std::optional<std::uint64_t>                                    worldPartyGroupId,
    bool                                                            worldPartyGroupInitialized,
    const bahamut::ipc::IpcScope&                                   scope)
{
    if (dispatchedReplyCount == 0)
    {
        return;
    }

    auto existingPending = pendingBackendResponses.find(peerKey);
    if (scope.kind == bahamut::ipc::MessageScope::Session && existingPending != pendingBackendResponses.end() &&
        existingPending->second.scope != scope)
    {
        pendingBackendResponses.erase(existingPending);
        existingPending = pendingBackendResponses.end();
    }
    if (existingPending != pendingBackendResponses.end())
    {
        existingPending->second.backendSendCount += backendSendCount;
        existingPending->second.pendingBurstReplies += static_cast<std::uint32_t>(dispatchedReplyCount);

        if (worldPartyGroupId.has_value() && worldPartyGroupInitialized &&
            std::find(
                existingPending->second.initializedWorldGroupIds.begin(),
                existingPending->second.initializedWorldGroupIds.end(),
                *worldPartyGroupId) == existingPending->second.initializedWorldGroupIds.end())
        {
            existingPending->second.initializedWorldGroupIds.push_back(*worldPartyGroupId);
        }

        return;
    }

    DeferredBackendClientResponse pendingResponse;
    pendingResponse.sessionId                    = sessionId;
    pendingResponse.scope                        = scope;
    pendingResponse.backendSendCount             = backendSendCount;
    pendingResponse.pendingBurstReplies          = static_cast<std::uint32_t>(dispatchedReplyCount);
    pendingResponse.waitForWorldGroupInit        = worldPartyGroupId.has_value() && !worldPartyGroupInitialized;
    pendingResponse.waitForWorldGroupInitGroupId = worldPartyGroupId.value_or(0);
    if (worldPartyGroupId.has_value() && worldPartyGroupInitialized)
    {
        pendingResponse.initializedWorldGroupIds.push_back(*worldPartyGroupId);
    }

    pendingBackendResponses.insert_or_assign(peerKey, std::move(pendingResponse));
}

std::optional<BackendSend> BuildPendingSendDrainBackendSend(
    std::uint32_t       ownerSessionId,
    const WorldSession* ownerSession,
    bool                peerIsZoneChannel)
{
    if (!peerIsZoneChannel || ownerSessionId == 0 || ownerSession == nullptr || !ownerSession->currentRoute.has_value())
    {
        return std::nullopt;
    }

    return BackendSend{ *ownerSession->currentRoute, bahamut::ipc::MapDrainPendingSends{ ownerSessionId }, ownerSession->attachmentScope };
}

std::optional<std::vector<std::uint8_t>> BuildPendingBackendResponse(
    const bahamut::net::TcpPeer&                                    peer,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    WorldClientSessionRegistry*                                     registry,
    const std::unordered_map<std::string, WorldPeerChannel>*        peerChannels)
{
    const std::string peerKey = bahamut::net::FormatTcpPeer(peer);
    auto              pending = pendingBackendResponses.find(peerKey);
    if (pending == pendingBackendResponses.end())
    {
        return std::nullopt;
    }

    DeferredBackendClientResponse& pendingResponse = pending->second;
    if ((pendingResponse.scope.kind == bahamut::ipc::MessageScope::Session ||
         (registry != nullptr && registry->CaptureIpcScope(pendingResponse.sessionId).kind == bahamut::ipc::MessageScope::Session)) &&
        (registry == nullptr || !registry->MatchesIpcScope(pendingResponse.scope) || peerChannels == nullptr ||
         !peerChannels->contains(peerKey) || peerChannels->at(peerKey).ownedSessionId != pendingResponse.scope.sessionId ||
         !registry->IsCurrentPeer(peerChannels->at(peerKey))))
    {
        pendingBackendResponses.erase(pending);
        return std::nullopt;
    }
    DeferredBackendClientSendResult nextSend =
        TakeNextDeferredBackendClientSend(pendingResponse);

    while (nextSend.authorization.has_value() &&
           (registry == nullptr || !IsWorldClientPacketSendAuthorized(*nextSend.authorization, *registry) ||
            ((nextSend.authorization->tellAuthorization.has_value() ||
              nextSend.authorization->selectedGroupAuthorization.has_value()) &&
             (peerChannels == nullptr || !peerChannels->contains(peerKey) ||
              peerChannels->at(peerKey).ownedSessionId != nextSend.authorization->targetSessionId ||
              peerChannels->at(peerKey).channel != nextSend.authorization->targetChannel))))
    {
        nextSend = TakeNextDeferredBackendClientSend(pendingResponse);
    }

    if (nextSend.status == DeferredBackendClientSendStatus::WaitingForWorldGroupInit)
    {
        if (!pendingResponse.waitLogged)
        {
            DebugIpcFmt(
                "ipc: held deferred response for {}: sessionId={} waitForWorldGroupInit={} backendSends={} backendClientSends={}",
                peerKey,
                pendingResponse.sessionId,
                HexWord(pendingResponse.waitForWorldGroupInitGroupId),
                pendingResponse.backendSendCount,
                pendingResponse.backendClientSends.size());
            pendingResponse.waitLogged = true;
        }

        return std::nullopt;
    }

    if (nextSend.status == DeferredBackendClientSendStatus::AwaitingBurst)
    {
        if (!pendingResponse.waitLogged)
        {
            DebugIpcFmt(
                "ipc: held deferred response for {} pending an async backend burst: sessionId={} backendSends={}",
                peerKey,
                pendingResponse.sessionId,
                pendingResponse.backendSendCount);
            pendingResponse.waitLogged = true;
        }

        return std::nullopt;
    }

    if (nextSend.status == DeferredBackendClientSendStatus::Complete || !nextSend.packet.has_value())
    {
        DebugIpcFmt(
            "ipc: completed deferred response for {}: sessionId={} backendSends={} backendClientSends={}",
            peerKey,
            pendingResponse.sessionId,
            pendingResponse.backendSendCount,
            pendingResponse.backendClientSends.size());
        pendingBackendResponses.erase(pending);
        return std::nullopt;
    }

    if (!pendingResponse.summaryLogged)
    {
        std::vector<std::uint16_t> responseTypes =
            PacketOpcodes(pendingResponse.backendClientSends);
        DebugIpcFmt(
            "ipc: flushed deferred response for {}: sessionId={} responsePackets={} responseMode=per-subpacket clientOpcodes={} backendSends={} backendClientSends={}",
            peerKey,
            pendingResponse.sessionId,
            pendingResponse.backendClientSends.size(),
            WordListSummary(responseTypes),
            pendingResponse.backendSendCount,
            pendingResponse.backendClientSends.size());
        pendingResponse.summaryLogged = true;
    }

    std::optional<std::vector<std::uint8_t>> response =
        BuildBackendClientResponseBytes(
            peer,
            std::span<const bahamut::protocol::SubPacket>(&*nextSend.packet, 1));
    if (!response.has_value())
    {
        pendingBackendResponses.erase(peerKey);
        return std::nullopt;
    }

    if (registry != nullptr && nextSend.packet->header.targetId == pendingResponse.sessionId)
    {
        NoteTradeRosterDeleteSerialized(*registry, *nextSend.packet);
    }

    if (nextSend.heldAfterSend)
    {
        DebugIpcFmt(
            "ipc: paused deferred response after party group header for {}: sessionId={} waitForWorldGroupInit={} nextPacket={} backendClientSends={}",
            peerKey,
            pendingResponse.sessionId,
            HexWord(nextSend.waitForWorldGroupInitGroupId),
            pendingResponse.nextBackendClientSend,
            pendingResponse.backendClientSends.size());
    }

    if (IsDeferredBackendResponseComplete(pendingResponse))
    {
        pendingBackendResponses.erase(peerKey);
    }

    return response;
}

std::size_t PendingBackendResponseHeldBytes(const DeferredBackendClientResponse& response)
{
    std::size_t heldBytes = 0;
    for (const bahamut::protocol::SubPacket& packet : response.backendClientSends)
    {
        heldBytes += sizeof(bahamut::protocol::SubPacket) + packet.payload.size();
    }

    return heldBytes;
}

std::vector<WorldPendingResponseLimitExceeded> SweepPendingBackendResponseLimits(
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    const std::unordered_map<std::string, WorldPeerActivity>&       peerActivity,
    std::size_t                                                     byteLimit)
{
    std::vector<WorldPendingResponseLimitExceeded> breaches;
    for (auto entry = pendingBackendResponses.begin(); entry != pendingBackendResponses.end();)
    {
        const std::size_t heldBytes = PendingBackendResponseHeldBytes(entry->second);
        if (heldBytes <= byteLimit)
        {
            ++entry;
            continue;
        }

        WorldPendingResponseLimitExceeded breach;
        breach.peerKey   = entry->first;
        breach.heldBytes = heldBytes;
        if (const auto activityEntry = peerActivity.find(entry->first); activityEntry != peerActivity.end())
        {
            breach.peer = activityEntry->second.peer;
        }
        breaches.push_back(std::move(breach));

        entry = pendingBackendResponses.erase(entry);
    }

    return breaches;
}

std::optional<std::vector<std::uint8_t>> BuildWorldResponse(
    const bahamut::net::TcpPeer&                                    peer,
    std::span<const std::uint8_t>                                   bytes,
    WorldClientSessionRegistry&                                     registry,
    const RouteTable&                                               routeTable,
    std::uint32_t                                                   currentZoneId,
    std::unordered_map<std::string, std::uint32_t>&                 peerSessions,
    std::unordered_map<std::string, WorldPeerChannel>&              peerChannels,
    PendingWorldClientPackets&                                      pendingWorldClientPackets,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    std::unordered_map<std::string, WorldPeerActivity>&             peerActivity,
    IpcServer&                                                      ipcServer,
    bool*                                                           closePeer)
{
    WorldIpcContext   ipcContext{ registry, routeTable, peerSessions, peerChannels, pendingBackendResponses };
    const std::string peerKey = bahamut::net::FormatTcpPeer(peer);
    if (const auto identity = peerChannels.find(peerKey); identity != peerChannels.end())
    {
        if (!registry.IsCurrentPeer(identity->second))
        {
            if (closePeer != nullptr)
            {
                *closePeer = true;
            }
            return std::nullopt;
        }
    }
    std::optional<BackendSend> clearSend = RefreshWorldPeerActivity(
        peerActivity, peerKey, peer, SteadyMillisecondsNow(), peerChannels, peerSessions, registry);
    if (clearSend.has_value())
    {
        static_cast<void>(ipcServer.DispatchScopedBackendSends(ipcContext, std::vector<BackendSend>{ *clearSend }));
    }
    if (const auto identity = peerChannels.find(peerKey); identity != peerChannels.end())
    {
        if (registry.IsWaitingForSave(identity->second))
        {
            return std::nullopt;
        }
        registry.NoteClientPacket(identity->second, std::chrono::steady_clock::now());
    }

    std::optional<std::uint32_t> readySessionId;
    if (std::optional<std::vector<std::uint8_t>> followUp =
            TryBuildSessionReadyFollowUp(peer, bytes, peerSessions, &readySessionId);
        followUp.has_value())
    {
        return followUp;
    }

    WorldRequestZoneResolveResult zoneResolution =
        ResolveWorldRequestCurrentZoneId(
            bytes,
            currentZoneId,
            false);

    std::optional<WorldPeerChannel> connectionIdentity;
    if (const auto identityEntry = peerChannels.find(peerKey); identityEntry != peerChannels.end())
    {
        connectionIdentity = identityEntry->second;
    }

    WorldPacketProcessorResult processed =
        ProcessWorldClientBasePacket(
            bytes,
            registry,
            routeTable,
            zoneResolution.zoneId,
            connectionIdentity,
            peer.address);
    if (!processed.Succeeded())
    {
        if (closePeer != nullptr && !connectionIdentity.has_value())
        {
            *closePeer = true;
        }
        ShowErrorFmt(
            "packet: processing failed for {}: error={} parseError={} bytesRead={} sessionId={}",
            bahamut::net::FormatTcpPeer(peer),
            ToString(processed.error),
            ToString(processed.parseError),
            processed.bytesRead,
            processed.sessionId);

        // Preserve a session-ID frame established before a later subpacket failed.
        if (processed.establishedIdentity.has_value())
        {
            peerChannels[peerKey] = *processed.establishedIdentity;
            peerSessions[peerKey] = processed.establishedIdentity->ownedSessionId;
        }

        return std::nullopt;
    }

    if (processed.sessionId != 0)
    {
        peerSessions[peerKey] = processed.sessionId;
    }

    // Bind future attribution and drains to the identity asserted by this peer's session-ID frame.
    if (processed.establishedIdentity.has_value())
    {
        peerChannels[peerKey] = *processed.establishedIdentity;
    }

    if (processed.sessionId != 0)
    {
        ReleasePendingBackendResponseGateForWorldGroupInit(
            pendingBackendResponses,
            processed.sessionId,
            processed.clientPacketSends);
    }

    // Never drain a session id named by a later, spoofable packet.
    std::uint32_t      drainOwnerSessionId = 0;
    bool               peerIsZoneChannel   = false;
    WorldClientChannel peerClientChannel   = WorldClientChannel::Zone;
    if (const auto peerChannel = peerChannels.find(peerKey);
        peerChannel != peerChannels.end())
    {
        drainOwnerSessionId = peerChannel->second.ownedSessionId;
        peerIsZoneChannel   = peerChannel->second.channel == WorldClientChannel::Zone;
        peerClientChannel   = peerChannel->second.channel;
    }
    if (std::optional<BackendSend> drainSend =
            BuildPendingSendDrainBackendSend(
                drainOwnerSessionId,
                registry.GetZoneSession(drainOwnerSessionId),
                peerIsZoneChannel);
        drainSend.has_value())
    {
        processed.backendSends.push_back(std::move(*drainSend));
    }

    const std::size_t        backendSendCount = processed.backendSends.size();
    const std::uint32_t      unixTimestamp    = UnixSecondsNow();
    const std::uint64_t      baseTimestamp    = UnixMillisecondsNow();
    WorldResponseBuildResult intentPackets =
        BuildWorldResponsePackets(
            processed.clientSends,
            processed.sessionId,
            unixTimestamp,
            baseTimestamp);
    if (!processed.clientSends.empty() && !intentPackets.Succeeded())
    {
        ShowErrorFmt(
            "packet: intent response serialization failed for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    std::vector<bahamut::protocol::BasePacket> packets = std::move(intentPackets.packets);
    QueueCrossPeerWorldClientPackets(
        peerKey,
        processed.clientPacketSends,
        peerChannels,
        pendingWorldClientPackets,
        kWorldPendingClientPacketByteLimit,
        &registry);
    if (!AppendClientPacketSends(
            packets,
            processed.clientPacketSends,
            processed.sessionId,
            peerClientChannel,
            baseTimestamp,
            registry))
    {
        ShowErrorFmt(
            "packet: client-packet response serialization failed for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    const auto group       = FindPartyGroupHeaderGroupId(processed.clientPacketSends);
    const bool initialized = group && ContainsWorldGroupInitResponse(processed.clientPacketSends, *group);
    for (const auto& send : processed.backendSends)
    {
        // Only the requester's reply row may wait on its own group init.
        const bool requester = send.scope.sessionId == processed.sessionId;
        static_cast<void>(ipcServer.DispatchScopedBackendSends(
            ipcContext, std::span<const BackendSend>(&send, 1), requester ? group : decltype(group){}, requester && initialized));
    }
    if (packets.empty())
    {
        DebugIpcFmt(
            "ipc: processed packet from {} with no response: sessionId={} backendSends={}",
            bahamut::net::FormatTcpPeer(peer),
            processed.sessionId,
            backendSendCount);
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> response = SerializeWorldResponsePackets(packets);
    if (!response.has_value())
    {
        ShowErrorFmt(
            "packet: response serialization failed for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    std::vector<std::uint16_t> responseTypes;
    for (const bahamut::protocol::BasePacket& packet : packets)
    {
        for (std::uint16_t type : SubpacketTypes(packet))
        {
            responseTypes.push_back(type);
        }
    }

    DebugIpcFmt(
        "ipc: processed packet from {}: sessionId={} responsePackets={} responseBytes={} responseTypes={} backendSends={}",
        bahamut::net::FormatTcpPeer(peer),
        processed.sessionId,
        packets.size(),
        response->size(),
        WordListSummary(responseTypes),
        backendSendCount);

    return response;
}

std::optional<std::vector<std::uint8_t>> BuildWaitingWorldAdmissionResponse(
    const bahamut::net::TcpPeer&                                    peer,
    const WorldPeerChannel&                                         identity,
    WorldClientSessionRegistry&                                     registry,
    const RouteTable&                                               routeTable,
    std::unordered_map<std::string, DeferredBackendClientResponse>& pendingBackendResponses,
    IpcServer&                                                      ipcServer,
    WorldIpcContext&                                                ipcContext,
    bool&                                                           closePeer)
{
    const WorldClientSessionPlan plan = registry.ResumeWaitingAdmission(identity, routeTable);
    if (plan.action == WorldClientSessionAction::WaitingForSave)
    {
        if (plan.backendSend.has_value())
        {
            static_cast<void>(ipcServer.DispatchScopedBackendSends(ipcContext, std::span<const BackendSend>(&*plan.backendSend, 1)));
        }
        static_cast<void>(ipcServer.DispatchScopedBackendSends(ipcContext, plan.backendSends));
        return std::nullopt;
    }
    const std::string peerKey = bahamut::net::FormatTcpPeer(peer);
    pendingBackendResponses.erase(peerKey);
    if (!plan.Succeeded())
    {
        closePeer = true;
        return std::nullopt;
    }
    const WorldResponseBuildResult response = BuildWorldResponsePackets(
        plan.clientSends, plan.sessionId, UnixSecondsNow(), UnixMillisecondsNow());
    if (!response.Succeeded())
    {
        closePeer = true;
        return std::nullopt;
    }
    const auto serialized = SerializeWorldResponsePackets(response.packets);
    if (!serialized.has_value())
    {
        closePeer = true;
        return std::nullopt;
    }
    if (plan.backendSend.has_value())
    {
        static_cast<void>(ipcServer.DispatchScopedBackendSends(ipcContext, std::span<const BackendSend>(&*plan.backendSend, 1)));
    }
    return serialized;
}

void LogWorldListenerEvent(const bahamut::net::TcpListenerEvent& event)
{
    switch (event.kind)
    {
        case bahamut::net::TcpListenerEventKind::Listening:
            ShowInfoFmt("world listener ready: {}", bahamut::net::FormatTcpPeer(event.peer));
            break;

        case bahamut::net::TcpListenerEventKind::Accepted:
            DebugSocketsFmt("socket: accepted {}", bahamut::net::FormatTcpPeer(event.peer));
            break;

        case bahamut::net::TcpListenerEventKind::FirstBytesReceived:
            DebugPacketsFmt(
                "packet: captured first bytes from {} ({} bytes): {}",
                bahamut::net::FormatTcpPeer(event.peer),
                event.bytes.size(),
                HexPreview(event.bytes));
            break;

        case bahamut::net::TcpListenerEventKind::ResponseSent:
            DebugPacketsFmt(
                "packet: sent response bytes to {} ({} bytes): {}",
                bahamut::net::FormatTcpPeer(event.peer),
                event.bytes.size(),
                HexPreview(event.bytes));
            break;

        case bahamut::net::TcpListenerEventKind::FollowUpBytesReceived:
            DebugPacketsFmt(
                "packet: captured follow-up bytes from {} ({} bytes): {}",
                bahamut::net::FormatTcpPeer(event.peer),
                event.bytes.size(),
                HexPreview(event.bytes));
            break;

        case bahamut::net::TcpListenerEventKind::ClientDisconnected:
            DebugSocketsFmt(
                "socket: disconnected: {} {}",
                bahamut::net::FormatTcpPeer(event.peer),
                event.message);
            break;

        case bahamut::net::TcpListenerEventKind::Error:
            if (event.errorCode == bahamut::net::kTcpListenerErrorConnectionReset ||
                event.errorCode == bahamut::net::kTcpListenerErrorConnectionAborted ||
                event.errorCode == bahamut::net::kTcpListenerErrorEof ||
                event.errorCode == bahamut::net::kTcpListenerErrorClosedHandle)
            {
                DebugSocketsFmt(
                    "socket: error: {} {}",
                    bahamut::net::FormatTcpPeer(event.peer),
                    event.message);
            }
            else
            {
                ShowErrorFmt(
                    "socket: error: {} {}",
                    bahamut::net::FormatTcpPeer(event.peer),
                    event.message);
            }
            break;

        case bahamut::net::TcpListenerEventKind::Stopped:
            ShowInfoFmt("listener: stopped: {}", bahamut::net::FormatTcpPeer(event.peer));
            break;
    }
}

} // namespace bahamut::world
