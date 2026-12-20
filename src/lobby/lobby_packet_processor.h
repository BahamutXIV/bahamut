#pragma once

#include "crypto/lobby_secure_crypto.h"
#include "data/lobby_data.h"
#include "db/database.h"
#include "lobby_client_session.h"
#include "lobby_error.h"
#include "packets/secure_handshake_packet.h"
#include "protocol/base_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::lobby
{

struct LobbyPacketProcessorResult
{
    LobbyError                                              error        = LobbyError::None;
    protocol::PacketParseError                              parseError   = protocol::PacketParseError::None;
    crypto::LobbyCryptoStatus                               cryptoStatus = crypto::LobbyCryptoStatus::Ok;
    LobbyDataError                                          dataError    = LobbyDataError::None;
    db::DbStatus                                            dbStatus;
    std::size_t                                             bytesRead = 0;
    std::optional<protocol::lobby::SecurityHandshakePacket> secureHandshake;
    std::vector<LobbyCharaMakeCommand>                      charaMakeCommands;
    std::vector<LobbyCharaMakeMutationResult>               characterModifyMutations;
    std::vector<std::uint16_t>                              requestSubpacketTypes;
    std::vector<std::uint16_t>                              requestOpcodes;
    std::vector<protocol::BasePacket>                       packets;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbyPacketProcessorResult ProcessLobbyBasePacket(
    std::span<const std::uint8_t> bytes,
    LobbyClientSession&           session,
    std::uint32_t                 timestamp = 0);

} // namespace bahamut::lobby
