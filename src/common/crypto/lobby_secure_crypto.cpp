#include "crypto/lobby_secure_crypto.h"

#include <openssl/blowfish.h>
#include <openssl/evp.h>

#include <algorithm>

namespace bahamut::crypto
{
namespace
{

[[nodiscard]] std::uint32_t ReadUInt32LittleEndian(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) | (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) | (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

void WriteUInt32LittleEndian(
    std::span<std::uint8_t> bytes,
    std::size_t             offset,
    std::uint32_t           value)
{
    bytes[offset]     = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFF);
    bytes[offset + 2] = static_cast<std::uint8_t>((value >> 16) & 0xFF);
    bytes[offset + 3] = static_cast<std::uint8_t>((value >> 24) & 0xFF);
}

[[nodiscard]] bool IsAscii(std::string_view text)
{
    return std::ranges::all_of(text, [](char value)
                               {
                                   return static_cast<unsigned char>(value) <= 0x7F;
                               });
}

[[nodiscard]] std::array<std::uint8_t, kLobbySecureKeySize> NormalizeBlowfishKey(
    std::span<const std::uint8_t> key)
{
    std::array<std::uint8_t, kLobbySecureKeySize> normalized{};

    for (std::size_t offset = 0; offset < key.size(); offset += 4)
    {
        std::uint32_t word = 0;
        for (std::size_t index = 0; index < 4; ++index)
        {
            const auto signedByte = static_cast<std::int8_t>(key[offset + index]);
            word                  = (word << 8) | static_cast<std::uint32_t>(signedByte);
        }

        normalized[offset]     = static_cast<std::uint8_t>((word >> 24) & 0xFF);
        normalized[offset + 1] = static_cast<std::uint8_t>((word >> 16) & 0xFF);
        normalized[offset + 2] = static_cast<std::uint8_t>((word >> 8) & 0xFF);
        normalized[offset + 3] = static_cast<std::uint8_t>(word & 0xFF);
    }

    return normalized;
}

[[nodiscard]] LobbySecureBufferResult TransformLobbySecureBlocks(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> input,
    bool                          encrypt)
{
    if (key.size() != kLobbySecureKeySize)
    {
        return LobbySecureBufferResult{ LobbyCryptoStatus::InvalidKeySize, {} };
    }

    if (input.size() % kLobbySecureBlockSize != 0)
    {
        return LobbySecureBufferResult{ LobbyCryptoStatus::InvalidBlockSize, {} };
    }

    BF_KEY                                        schedule{};
    std::array<std::uint8_t, kLobbySecureKeySize> normalizedKey =
        NormalizeBlowfishKey(key);
    BF_set_key(&schedule, static_cast<int>(normalizedKey.size()), normalizedKey.data());

    LobbySecureBufferResult result;
    result.status = LobbyCryptoStatus::Ok;
    result.bytes.assign(input.begin(), input.end());

    for (std::size_t offset = 0; offset < result.bytes.size(); offset += kLobbySecureBlockSize)
    {
        BF_LONG block[2] = {
            static_cast<BF_LONG>(ReadUInt32LittleEndian(result.bytes, offset)),
            static_cast<BF_LONG>(ReadUInt32LittleEndian(result.bytes, offset + 4))
        };

        if (encrypt)
        {
            BF_encrypt(block, &schedule);
        }
        else
        {
            BF_decrypt(block, &schedule);
        }

        WriteUInt32LittleEndian(result.bytes, offset, static_cast<std::uint32_t>(block[0]));
        WriteUInt32LittleEndian(result.bytes, offset + 4, static_cast<std::uint32_t>(block[1]));
    }

    return result;
}

} // namespace

bool LobbySecureKeyResult::Succeeded() const
{
    return status == LobbyCryptoStatus::Ok;
}

bool LobbySecureBufferResult::Succeeded() const
{
    return status == LobbyCryptoStatus::Ok;
}

LobbySecureKeyResult DeriveLobbySecureBlowfishKey(
    std::string_view ticketPhrase,
    std::uint32_t    clientNumber)
{
    if (!IsAscii(ticketPhrase))
    {
        return LobbySecureKeyResult{ LobbyCryptoStatus::InvalidTicketPhrase, {} };
    }

    // Key-material header, all little-endian: a fixed magic prefix, the
    // client number, then the 1.x game-version constant (1000), before the
    // ticket-phrase bytes fill the remainder.
    constexpr std::uint32_t kLobbyKeyHeaderMagic = 0x12345678;
    constexpr std::uint32_t kLobbyKeyGameVersion = 1000;

    std::array<std::uint8_t, kLobbySecureKeyMaterialSize> keyMaterial{};
    WriteUInt32LittleEndian(keyMaterial, 0, kLobbyKeyHeaderMagic);
    WriteUInt32LittleEndian(keyMaterial, 4, clientNumber);
    WriteUInt32LittleEndian(keyMaterial, 8, kLobbyKeyGameVersion);

    const std::size_t ticketBytes =
        std::min(ticketPhrase.size(), kLobbySecureTicketPhraseMaxBytes);
    for (std::size_t index = 0; index < ticketBytes; ++index)
    {
        keyMaterial[12 + index] = static_cast<std::uint8_t>(ticketPhrase[index]);
    }

    LobbySecureKeyResult result;
    unsigned int         digestLength = 0;
    const int            digestStatus = EVP_Digest(
        keyMaterial.data(),
        keyMaterial.size(),
        result.key.data(),
        &digestLength,
        EVP_md5(),
        nullptr);

    if (digestStatus != 1 || digestLength != result.key.size())
    {
        result.status = LobbyCryptoStatus::OpenSslError;
        result.key    = {};
        return result;
    }

    result.status = LobbyCryptoStatus::Ok;
    return result;
}

LobbySecureBufferResult EncryptLobbySecureBlocks(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> plaintext)
{
    return TransformLobbySecureBlocks(key, plaintext, true);
}

LobbySecureBufferResult DecryptLobbySecureBlocks(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> ciphertext)
{
    return TransformLobbySecureBlocks(key, ciphertext, false);
}

std::string_view ToString(LobbyCryptoStatus status)
{
    switch (status)
    {
        case LobbyCryptoStatus::Ok:
            return "ok";
        case LobbyCryptoStatus::InvalidTicketPhrase:
            return "invalid-ticket-phrase";
        case LobbyCryptoStatus::InvalidKeySize:
            return "invalid-key-size";
        case LobbyCryptoStatus::InvalidBlockSize:
            return "invalid-block-size";
        case LobbyCryptoStatus::OpenSslError:
            return "openssl-error";
    }

    return "unknown";
}

} // namespace bahamut::crypto
