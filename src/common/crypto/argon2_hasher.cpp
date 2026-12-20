#include "crypto/argon2_hasher.h"

#include <array>
#include <cstring>
#include <vector>

extern "C"
{
#include "argon2.h"
}

#include <openssl/rand.h>

namespace bahamut::crypto
{
namespace
{

bool FillRandomBytes(std::uint8_t* buffer, std::size_t length)
{
    return RAND_bytes(buffer, static_cast<int>(length)) == 1;
}

} // namespace

Argon2HashResult Argon2Hasher::HashPassword(std::string_view plaintext) const
{
    Argon2HashResult result;

    std::array<std::uint8_t, kArgon2idSaltLength> salt{};
    if (!FillRandomBytes(salt.data(), salt.size()))
    {
        result.error = Argon2Error::HashFailed;
        return result;
    }

    const std::size_t encodedLength = argon2_encodedlen(
        kArgon2idTimeCost,
        kArgon2idMemoryCostKiB,
        kArgon2idParallelism,
        kArgon2idSaltLength,
        kArgon2idHashLength,
        Argon2_id);

    std::vector<char> encoded(encodedLength, '\0');

    const int status = argon2id_hash_encoded(
        kArgon2idTimeCost,
        kArgon2idMemoryCostKiB,
        kArgon2idParallelism,
        plaintext.data(),
        plaintext.size(),
        salt.data(),
        salt.size(),
        kArgon2idHashLength,
        encoded.data(),
        encoded.size());

    if (status != ARGON2_OK)
    {
        result.error = Argon2Error::HashFailed;
        return result;
    }

    result.phc.assign(encoded.data(), std::strlen(encoded.data()));
    return result;
}

bool Argon2Hasher::VerifyPassword(std::string_view plaintext, std::string_view phc) const
{
    if (phc.empty())
    {
        return false;
    }

    std::string phcNullTerminated(phc);
    const int   status = argon2id_verify(
        phcNullTerminated.c_str(),
        plaintext.data(),
        plaintext.size());

    return status == ARGON2_OK;
}

} // namespace bahamut::crypto
