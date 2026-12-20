#pragma once

#include "character/chara_make_handler.h"
#include "data/lobby_data_handler.h"
#include "db/database.h"
#include "lobby_error.h"
#include "packets/secure_handshake_packet.h"
#include "protocol/sub_packet.h"
#include "session/session_handler.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::lobby
{

enum class LobbyClientSessionAction
{
    None,
    SessionAcknowledged,
    SessionRejected,
    SentLobbyData,
    RoutedCharaMake
};

struct LobbyClientSessionResult
{
    LobbyClientSessionAction                    action     = LobbyClientSessionAction::None;
    LobbyError                                  error      = LobbyError::None;
    protocol::PacketParseError                  parseError = protocol::PacketParseError::None;
    LobbyDataError                              dataError  = LobbyDataError::None;
    db::DbStatus                                dbStatus;
    std::optional<LobbyCharaMakeCommand>        characterModifyCommand;
    std::optional<LobbyCharaMakeMutationResult> characterModifyMutation;
    std::vector<protocol::SubPacket>            packets;

    [[nodiscard]] bool Succeeded() const;
};

class LobbyClientSession
{
public:
    [[nodiscard]] const LobbyClientContext& Context() const;

    void AcceptSecureHandshake(const protocol::lobby::SecurityHandshakePacket& packet);

    [[nodiscard]] LobbyClientSessionResult ApplyPacket(
        const protocol::SubPacket& subPacket,
        std::uint32_t              timestamp = 0);

private:
    LobbyClientContext context_;
};

} // namespace bahamut::lobby
