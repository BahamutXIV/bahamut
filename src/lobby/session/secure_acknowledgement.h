#pragma once

#include "crypto/lobby_secure_crypto.h"
#include "packets/secure_handshake_packet.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{

enum class LobbySecureAcknowledgementStatus
{
    Ok,
    CryptoError
};

struct LobbySecureAcknowledgementBuildResult
{
    LobbySecureAcknowledgementStatus status                = LobbySecureAcknowledgementStatus::CryptoError;
    crypto::LobbyCryptoStatus        cryptoStatus          = crypto::LobbyCryptoStatus::OpenSslError;
    std::size_t                      cryptoKeySize         = 0;
    std::size_t                      encryptedPayloadBytes = 0;
    std::vector<std::uint8_t>        bytes;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::span<const std::uint8_t>         SecureConnectionAcknowledgementTemplateBytes();
[[nodiscard]] LobbySecureAcknowledgementBuildResult BuildSecureConnectionAcknowledgement(
    const protocol::lobby::SecurityHandshakePacket& handshake);
[[nodiscard]] std::string_view ToString(LobbySecureAcknowledgementStatus status);

} // namespace bahamut::lobby
