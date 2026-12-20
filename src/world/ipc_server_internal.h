#pragma once

// Helpers shared by the ipc_server*.cpp files. Not part of the public
// interface; include only from those files.

#include "ipc_server.h"

#include "listener_handlers.h"
#include "log/log.h"
#include "zone/zone_record.h"

#include <optional>
#include <string>
#include <string_view>

namespace bahamut::world
{

[[nodiscard]] inline std::optional<bahamut::ipc::Ipp> ToIpp(const bahamut::ZoneEndpoint& endpoint)
{
    const std::optional<std::uint32_t> ip = bahamut::ipc::ParseIp(endpoint.serverIp);
    if (!ip.has_value())
    {
        return std::nullopt;
    }

    return bahamut::ipc::Ipp(*ip, endpoint.serverPort);
}

// Only currentRoute may send for a session; a pending handoff grants no authority.
[[nodiscard]] inline std::optional<bahamut::ipc::Ipp> ResolveExpectedMapSenderIpp(
    const WorldIpcContext& context,
    std::uint32_t          sessionId,
    bool                   allowRetiringOwner)
{
    const WorldSession* session = context.registry.GetZoneSession(sessionId);
    if (session == nullptr && allowRetiringOwner)
    {
        session = context.registry.GetRetiringMapOwner(sessionId);
    }
    if (session == nullptr || !session->currentRoute.has_value())
    {
        return std::nullopt;
    }

    return ToIpp(*session->currentRoute);
}

[[nodiscard]] inline bool AuthorizeMapSource(
    const WorldIpcContext&   context,
    std::uint32_t            sessionId,
    const bahamut::ipc::Ipp& sourceIpp,
    std::string_view         messageType,
    bool                     allowRetiringOwner = false)
{
    const std::optional<bahamut::ipc::Ipp> expected = ResolveExpectedMapSenderIpp(context, sessionId, allowRetiringOwner);
    if (expected.has_value() && *expected == sourceIpp)
    {
        return true;
    }

    if (!expected.has_value())
    {
        DebugIpcFmt(
            "ipc: {} for session {} with no owning route (source {}); dropping",
            messageType,
            sessionId,
            sourceIpp.ToString());
        return false;
    }

    ShowWarningFmt(
        "ipc: {} for session {} from unauthorized source {} (expected {}); dropping",
        messageType,
        sessionId,
        sourceIpp.ToString(),
        expected->ToString());
    return false;
}

[[nodiscard]] inline std::string_view ToString(WorldBackendSessionError error)
{
    switch (error)
    {
        case WorldBackendSessionError::None:
            return "none";
        case WorldBackendSessionError::InvalidPacket:
            return "invalid-packet";
        case WorldBackendSessionError::UnsupportedPacket:
            return "unsupported-packet";
        case WorldBackendSessionError::MissingSession:
            return "missing-session";
        case WorldBackendSessionError::MissingRoute:
            return "missing-route";
        case WorldBackendSessionError::SessionMismatch:
            return "session-mismatch";
        case WorldBackendSessionError::RepositoryFailure:
            return "repository-failure";
    }

    return "unknown";
}

[[nodiscard]] inline std::optional<std::string> ResolveZonePeerKeyForSession(
    WorldIpcContext& context,
    std::uint32_t    sessionId)
{
    for (const auto& [peerKey, channel] : context.peerChannels)
    {
        if (channel.channel == WorldClientChannel::Zone && channel.ownedSessionId == sessionId && context.registry.IsCurrentPeer(channel))
        {
            return peerKey;
        }
    }

    if (context.registry.CaptureIpcScope(sessionId).kind == bahamut::ipc::MessageScope::Session)
    {
        return std::nullopt;
    }
    for (const auto& [peerKey, ownedSessionId] : context.peerSessions)
    {
        if (ownedSessionId == sessionId)
        {
            return peerKey;
        }
    }

    return std::nullopt;
}

} // namespace bahamut::world
