#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::crypto
{

inline constexpr std::size_t kLobbySecureKeySize              = 16;
inline constexpr std::size_t kLobbySecureKeyMaterialSize      = 0x2C;
inline constexpr std::size_t kLobbySecureTicketPhraseMaxBytes = 0x20;
inline constexpr std::size_t kLobbySecureBlockSize            = 8;

enum class LobbyCryptoStatus
{
    Ok,
    InvalidTicketPhrase,
    InvalidKeySize,
    InvalidBlockSize,
    OpenSslError
};

struct LobbySecureKeyResult
{
    LobbyCryptoStatus                             status = LobbyCryptoStatus::OpenSslError;
    std::array<std::uint8_t, kLobbySecureKeySize> key{};

    [[nodiscard]] bool Succeeded() const;
};

struct LobbySecureBufferResult
{
    LobbyCryptoStatus         status = LobbyCryptoStatus::OpenSslError;
    std::vector<std::uint8_t> bytes;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbySecureKeyResult DeriveLobbySecureBlowfishKey(
    std::string_view ticketPhrase,
    std::uint32_t    clientNumber);
[[nodiscard]] LobbySecureBufferResult EncryptLobbySecureBlocks(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> plaintext);
[[nodiscard]] LobbySecureBufferResult DecryptLobbySecureBlocks(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> ciphertext);
[[nodiscard]] std::string_view ToString(LobbyCryptoStatus status);

} // namespace bahamut::crypto
