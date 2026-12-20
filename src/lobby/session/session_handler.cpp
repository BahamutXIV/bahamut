#include "session/session_handler.h"

#include "packets/c2s/0x0005_session.h"
#include "protocol/packet_route.h"

namespace bahamut::lobby
{

bool SessionHandlerResult::Succeeded() const
{
    return error == LobbyError::None && response.Succeeded();
}

SessionHandlerResult HandleSessionAcknowledgementPacket(
    const protocol::SubPacket& subPacket,
    std::uint32_t              timestamp)
{
    SessionHandlerResult result;

    if (protocol::ClassifyLobbyClientPacket(subPacket) != protocol::LobbyClientPacketKind::SessionAcknowledgement)
    {
        result.error = LobbyError::UnsupportedPacket;
        return result;
    }

    protocol::lobby::SessionPacketParseResult parsed = protocol::lobby::ParseSessionPacket(subPacket);
    if (!parsed.Succeeded())
    {
        result.error      = LobbyError::InvalidPacket;
        result.parseError = parsed.error;
        return result;
    }

    result.acknowledgement = PlanSessionAcknowledgement(*parsed.packet);
    if (result.acknowledgement.action == SessionAcknowledgementAction::ReportDatabaseFailure)
    {
        result.error = LobbyError::QueryFailed;
        return result;
    }

    result.response = BuildSessionAcknowledgementResponses(result.acknowledgement, timestamp);
    if (!result.response.Succeeded())
    {
        result.error = LobbyError::PacketBuildFailed;
        return result;
    }

    return result;
}

} // namespace bahamut::lobby
