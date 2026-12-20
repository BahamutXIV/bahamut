#include "session/session_response.h"

#include "packets/s2c/0x0002_error.h"
#include "packets/s2c/0x000c_account_list.h"

#include <optional>
#include <utility>

namespace bahamut::lobby
{

bool SessionResponseBuildResult::Succeeded() const
{
    return error == SessionResponseError::None && !packets.empty();
}

SessionResponseBuildResult BuildSessionAcknowledgementResponses(
    const SessionAcknowledgementPlan& plan,
    std::uint32_t                     timestamp)
{
    if (plan.action == SessionAcknowledgementAction::SendAccountList)
    {
        std::vector<protocol::lobby::AccountListEntry> accounts;
        accounts.reserve(plan.accounts.size());

        for (const LobbyAccountSummary& account : plan.accounts)
        {
            accounts.push_back({ account.id, account.name });
        }

        std::optional<std::vector<protocol::SubPacket>> packets =
            protocol::lobby::BuildAccountListPackets(plan.sequence, accounts, timestamp);
        if (!packets.has_value())
        {
            return { SessionResponseError::PacketBuildFailed, {} };
        }

        return { SessionResponseError::None, std::move(*packets) };
    }

    if (plan.action == SessionAcknowledgementAction::SendExpiredSessionError)
    {
        protocol::lobby::ErrorPacket errorPacket;
        errorPacket.sequence = plan.sequence;
        errorPacket.textId   = plan.clientErrorCode;
        errorPacket.message  = plan.clientErrorMessage;

        std::optional<protocol::SubPacket> packet =
            protocol::lobby::BuildErrorPacket(errorPacket, timestamp);
        if (!packet.has_value())
        {
            return { SessionResponseError::PacketBuildFailed, {} };
        }

        return { SessionResponseError::None, { *packet } };
    }

    return { SessionResponseError::UnsupportedAction, {} };
}

} // namespace bahamut::lobby
