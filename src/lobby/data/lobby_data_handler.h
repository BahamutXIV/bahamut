#pragma once

#include "data/lobby_data.h"
#include "data/lobby_data_response.h"
#include "db/database.h"
#include "lobby_error.h"
#include "protocol/sub_packet.h"
#include "session/session_auth.h"

#include <cstdint>
#include <string>

namespace bahamut::lobby
{

struct LobbyClientContext
{
    std::uint32_t currentUserId = kInvalidAccountId;
    std::string   currentSessionToken;
    std::uint32_t pendingCharacterId      = 0;
    std::uint8_t  pendingCharacterSlot    = 0;
    std::uint32_t pendingCharacterWorldId = 0;
    std::string   pendingCharacterName;
    bool          secureHandshakeAccepted  = false;
    bool          secureEncryptionRequired = false;
    std::string   secureTicketPhrase;
    std::uint32_t secureClientNumber = 0;

    [[nodiscard]] bool IsAuthenticated() const;
    [[nodiscard]] bool RequiresSecureEncryption() const;
};

struct LobbyDataHandlerResult
{
    LobbyError                   error      = LobbyError::None;
    protocol::PacketParseError   parseError = protocol::PacketParseError::None;
    LobbyDataError               dataError  = LobbyDataError::None;
    db::DbStatus                 dbStatus;
    LobbyDataResponseBuildResult response;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbyDataHandlerResult HandleLobbyDataPacket(
    const protocol::SubPacket& subPacket,
    const LobbyClientContext&  context,
    std::uint32_t              timestamp = 0);

} // namespace bahamut::lobby
