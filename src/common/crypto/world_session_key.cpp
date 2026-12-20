#include "crypto/world_session_key.h"

#include <array>

#include <openssl/evp.h>
#include <openssl/rand.h>

namespace bahamut::crypto
{

std::optional<std::uint32_t> OpenSslWorldSessionKeyGenerator::Generate()
{
    std::uint32_t credential = 0;
    do
    {
        if (RAND_bytes(
                reinterpret_cast<unsigned char*>(&credential),
                static_cast<int>(sizeof(credential))) != 1)
        {
            return std::nullopt;
        }
    } while (credential == 0);

    return credential;
}

std::optional<CharacterSessionKey> MintCharacterSessionKey()
{
    CharacterSessionKey key{};
    if (RAND_bytes(key.data(), static_cast<int>(key.size())) != 1)
    {
        return std::nullopt;
    }
    return key;
}

std::optional<WorldSessionKeyDigest> HashWorldSessionKey(
    std::uint32_t credential)
{
    const std::array<std::uint8_t, 4> encoded = {
        static_cast<std::uint8_t>(credential & 0xFF),
        static_cast<std::uint8_t>((credential >> 8) & 0xFF),
        static_cast<std::uint8_t>((credential >> 16) & 0xFF),
        static_cast<std::uint8_t>((credential >> 24) & 0xFF)
    };

    WorldSessionKeyDigest digest{};
    unsigned int          digestLength = 0;
    if (EVP_Digest(
            encoded.data(),
            encoded.size(),
            digest.data(),
            &digestLength,
            EVP_sha256(),
            nullptr) != 1 ||
        digestLength != digest.size())
    {
        return std::nullopt;
    }

    return digest;
}

} // namespace bahamut::crypto
