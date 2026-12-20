#pragma once

#include "protocol/sub_packet.h"
#include "session/session_auth.h"

#include <cstdint>
#include <vector>

namespace bahamut::lobby
{

enum class SessionResponseError
{
    None,
    UnsupportedAction,
    PacketBuildFailed
};

struct SessionResponseBuildResult
{
    SessionResponseError             error = SessionResponseError::None;
    std::vector<protocol::SubPacket> packets;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SessionResponseBuildResult BuildSessionAcknowledgementResponses(
    const SessionAcknowledgementPlan& plan,
    std::uint32_t                     timestamp = 0);

} // namespace bahamut::lobby
