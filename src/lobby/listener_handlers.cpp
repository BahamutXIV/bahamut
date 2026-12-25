#include "listener_handlers.h"

#include "first_packet.h"
#include "lobby_packet_processor.h"
#include "log/log.h"
#include "net/base_packet_frame.h"
#include "protocol/packet_diagnostics.h"
#include "session/secure_acknowledgement.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <utility>

namespace bahamut::lobby
{
namespace
{

using bahamut::protocol::diagnostics::WordListSummary;

inline constexpr std::size_t kLobbyFirstReadLimit    = 1024;
inline constexpr std::size_t kLobbyFollowUpReadLimit = 2048;
// packetSize is a uint16, so a single base packet frame never exceeds this.
inline constexpr std::size_t kLobbyFrameBufferByteLimit = 0x10000;

[[nodiscard]] std::string HexPreview(std::span<const std::uint8_t> bytes)
{
    constexpr std::size_t kMaxPreviewBytes = 32;

    std::ostringstream output;
    output << std::hex << std::setfill('0');

    std::size_t count = std::min(bytes.size(), kMaxPreviewBytes);
    for (std::size_t index = 0; index < count; ++index)
    {
        if (index != 0)
        {
            output << ' ';
        }

        output << std::setw(2) << static_cast<unsigned int>(bytes[index]);
    }

    if (bytes.size() > kMaxPreviewBytes)
    {
        output << " ...";
    }

    return output.str();
}

[[nodiscard]] std::string_view ToString(LobbyError error)
{
    switch (error)
    {
        case LobbyError::None:
            return "none";
        case LobbyError::InvalidBasePacket:
            return "invalid-base-packet";
        case LobbyError::UnsupportedCompressedPacket:
            return "unsupported-compressed-packet";
        case LobbyError::UnsupportedPacket:
            return "unsupported-packet";
        case LobbyError::CryptoError:
            return "crypto-error";
        case LobbyError::InvalidPacket:
            return "invalid-packet";
        case LobbyError::MissingAuthenticatedSession:
            return "missing-authenticated-session";
        case LobbyError::QueryFailed:
            return "query-failed";
        case LobbyError::PacketBuildFailed:
            return "packet-build-failed";
    }

    return "unknown";
}

[[nodiscard]] std::string ResponseOpcodeSummary(
    std::span<const bahamut::protocol::BasePacket> packets)
{
    std::ostringstream output;
    output << std::hex << std::setfill('0');

    bool first = true;
    for (const bahamut::protocol::BasePacket& packet : packets)
    {
        for (const bahamut::protocol::SubPacket& subPacket : packet.subPackets)
        {
            std::optional<std::uint16_t> opcode = subPacket.GameOpcode();
            if (!opcode.has_value())
            {
                continue;
            }

            if (!first)
            {
                output << ',';
            }

            output << "0x" << std::setw(4) << static_cast<unsigned int>(*opcode);
            first = false;
        }
    }

    if (first)
    {
        return "none";
    }

    return output.str();
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> SerializeResponsePackets(
    std::span<const bahamut::protocol::BasePacket> packets)
{
    std::vector<std::uint8_t> bytes;
    for (const bahamut::protocol::BasePacket& packet : packets)
    {
        std::optional<std::vector<std::uint8_t>> serialized =
            bahamut::protocol::SerializeBasePacket(packet);
        if (!serialized.has_value())
        {
            return std::nullopt;
        }

        bytes.insert(bytes.end(), serialized->begin(), serialized->end());
    }

    return bytes;
}

void RememberLobbySession(
    LobbySessionStore&                                       store,
    const bahamut::net::TcpPeer&                             peer,
    const bahamut::protocol::lobby::SecurityHandshakePacket& packet)
{
    LobbyClientSession& session = store.sessions[bahamut::net::FormatTcpPeer(peer)];
    session.AcceptSecureHandshake(packet);
}

[[nodiscard]] bool IsIgnoredControlPacket(
    const LobbyPacketProcessorResult& processed)
{
    return processed.error == LobbyError::UnsupportedPacket && processed.requestOpcodes.empty() && !processed.requestSubpacketTypes.empty();
}

} // namespace

void ForgetLobbySessionOnTerminalEvent(
    LobbySessionStore&                    store,
    const bahamut::net::TcpListenerEvent& event)
{
    if (event.kind != bahamut::net::TcpListenerEventKind::ClientDisconnected && event.kind != bahamut::net::TcpListenerEventKind::Error)
    {
        return;
    }

    store.sessions.erase(bahamut::net::FormatTcpPeer(event.peer));
}

std::optional<std::vector<std::uint8_t>> BuildLobbyFirstReadResponse(
    const bahamut::net::TcpPeer&  peer,
    std::span<const std::uint8_t> bytes,
    LobbySessionStore&            sessionStore)
{
    LobbyFirstPacketDecodeResult decoded = DecodeLobbyFirstPacket(bytes);
    if (!decoded.Succeeded())
    {
        ShowErrorFmt(
            "session: first packet decode failed: {} parseError={} bytesRead={}",
            ToString(decoded.status),
            ToString(decoded.parseError),
            decoded.bytesRead);
        return std::nullopt;
    }

    const bahamut::protocol::lobby::SecurityHandshakePacket& packet = *decoded.secureHandshake;

    LobbySecureAcknowledgementBuildResult acknowledgement =
        BuildSecureConnectionAcknowledgement(packet);
    if (!acknowledgement.Succeeded())
    {
        // The key size is only recorded once key derivation succeeds.
        if (acknowledgement.cryptoKeySize == 0)
        {
            ShowErrorFmt(
                "session: secure handshake key derivation failed: cryptoStatus={}",
                bahamut::crypto::ToString(acknowledgement.cryptoStatus));
        }
        else
        {
            ShowErrorFmt(
                "session: secure acknowledgement encryption failed: buildStatus={} cryptoStatus={}",
                ToString(acknowledgement.status),
                bahamut::crypto::ToString(acknowledgement.cryptoStatus));
        }
        return std::nullopt;
    }

    DebugSessionsFmt(
        "session: decoded secure handshake: packetSize={} numSubpackets={} timestamp={} "
        "clientNumber={} ticketPhraseLength={} cryptoKeySize={} ackPacketSize={} encryptedPayloadBytes={}",
        packet.header.packetSize,
        packet.header.numSubpackets,
        packet.header.timestamp,
        packet.clientNumber,
        packet.ticketPhrase.size(),
        acknowledgement.cryptoKeySize,
        acknowledgement.bytes.size(),
        acknowledgement.encryptedPayloadBytes);

    RememberLobbySession(sessionStore, peer, packet);
    return std::move(acknowledgement.bytes);
}

std::optional<std::vector<std::uint8_t>> BuildLobbyFollowUpResponse(
    const bahamut::net::TcpPeer&  peer,
    std::span<const std::uint8_t> bytes,
    LobbySessionStore&            sessionStore)
{
    auto session = sessionStore.sessions.find(bahamut::net::FormatTcpPeer(peer));
    if (session == sessionStore.sessions.end())
    {
        ShowWarningFmt(
            "session: continuation missing session for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    LobbyPacketProcessorResult processed = ProcessLobbyBasePacket(
        bytes,
        session->second,
        0);
    if (!processed.Succeeded() && processed.packets.empty())
    {
        if (IsIgnoredControlPacket(processed))
        {
            DebugSessionsFmt(
                "session: ignored continuation control packet from {}: requestBytes={} requestTypes={}",
                bahamut::net::FormatTcpPeer(peer),
                bytes.size(),
                WordListSummary(processed.requestSubpacketTypes));
            return std::nullopt;
        }

        ShowErrorFmt(
            "session: continuation failed for {}: error={} parseError={} cryptoStatus={} bytesRead={} requestTypes={} requestOpcodes={}",
            bahamut::net::FormatTcpPeer(peer),
            ToString(processed.error),
            ToString(processed.parseError),
            bahamut::crypto::ToString(processed.cryptoStatus),
            processed.bytesRead,
            WordListSummary(processed.requestSubpacketTypes),
            WordListSummary(processed.requestOpcodes));
        return std::nullopt;
    }

    std::optional<std::vector<std::uint8_t>> response =
        SerializeResponsePackets(processed.packets);
    if (!response.has_value())
    {
        ShowErrorFmt(
            "session: continuation response serialization failed for {}",
            bahamut::net::FormatTcpPeer(peer));
        return std::nullopt;
    }

    DebugSessionsFmt(
        "session: processed encrypted continuation from {}: requestBytes={} responsePackets={} responseBytes={} "
        "requestTypes={} requestOpcodes={} responseOpcodes={} authenticated={}",
        bahamut::net::FormatTcpPeer(peer),
        bytes.size(),
        processed.packets.size(),
        response->size(),
        WordListSummary(processed.requestSubpacketTypes),
        WordListSummary(processed.requestOpcodes),
        ResponseOpcodeSummary(processed.packets),
        session->second.Context().IsAuthenticated() ? "yes" : "no");

    return response;
}

void LogLobbyListenerEvent(const bahamut::net::TcpListenerEvent& event)
{
    switch (event.kind)
    {
        case bahamut::net::TcpListenerEventKind::Listening:
            ShowInfoFmt("lobby listener ready: {}", bahamut::net::FormatTcpPeer(event.peer));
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
            // A routine peer-initiated disconnect (connection reset/aborted,
            // or eof reaching the Error path) is expected traffic, not a
            // listener fault; only an unrecognized error stays error level.
            if (event.errorCode == bahamut::net::kTcpListenerErrorConnectionReset ||
                event.errorCode == bahamut::net::kTcpListenerErrorConnectionAborted ||
                event.errorCode == bahamut::net::kTcpListenerErrorEof)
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

bahamut::net::TcpListenerConfig BuildLobbyListenerConfig(
    std::string        address,
    std::uint16_t      port,
    LobbySessionStore& sessionStore)
{
    bahamut::net::TcpListenerConfig listenerConfig;
    listenerConfig.address               = std::move(address);
    listenerConfig.port                  = port;
    listenerConfig.firstReadByteLimit    = kLobbyFirstReadLimit;
    listenerConfig.followUpReadByteLimit = kLobbyFollowUpReadLimit;
    listenerConfig.maxFollowUpReads      = kLobbyUnlimitedFollowUpReads;
    listenerConfig.onEvent =
        [&sessionStore](const bahamut::net::TcpListenerEvent& event)
    {
        ForgetLobbySessionOnTerminalEvent(sessionStore, event);
        LogLobbyListenerEvent(event);
    };

    // TCP reads can coalesce or split base packets, so buffer to packet
    // boundaries and dispatch each once, in order.
    listenerConfig.frameDecoder         = bahamut::net::MeasureBasePacketTcpFrame;
    listenerConfig.frameBufferByteLimit = kLobbyFrameBufferByteLimit;

    listenerConfig.firstReadResponder =
        [&sessionStore](
            const bahamut::net::TcpPeer&  peer,
            std::span<const std::uint8_t> bytes)
        -> std::optional<std::vector<std::uint8_t>>
    {
        return BuildLobbyFirstReadResponse(peer, bytes, sessionStore);
    };
    listenerConfig.followUpResponder =
        [&sessionStore](
            const bahamut::net::TcpPeer&  peer,
            std::span<const std::uint8_t> bytes) -> std::optional<std::vector<std::uint8_t>>
    {
        return BuildLobbyFollowUpResponse(peer, bytes, sessionStore);
    };

    return listenerConfig;
}

} // namespace bahamut::lobby
