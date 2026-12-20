#pragma once

#include "lobby_error.h"
#include "protocol/sub_packet.h"
#include "session/session_auth.h"
#include "session/session_response.h"

#include <cstdint>

namespace bahamut::lobby
{

struct SessionHandlerResult
{
    LobbyError                 error      = LobbyError::None;
    protocol::PacketParseError parseError = protocol::PacketParseError::None;
    SessionAcknowledgementPlan acknowledgement;
    SessionResponseBuildResult response;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SessionHandlerResult HandleSessionAcknowledgementPacket(
    const protocol::SubPacket& subPacket,
    std::uint32_t              timestamp = 0);

} // namespace bahamut::lobby
