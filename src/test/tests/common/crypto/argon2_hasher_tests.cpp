#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include "crypto/argon2_hasher.h"
#include "harness/require.h"

namespace
{

TEST_CASE("Argon2 hash produces an argon2id PHC string", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult result = hasher.HashPassword("hunter2hunter");

    BAHAMUT_REQUIRE(result.Succeeded(), "hash should succeed");
    BAHAMUT_REQUIRE(result.phc.rfind("$argon2id$v=19$", 0) == 0, "hash should start with argon2id v=19 prefix");
    BAHAMUT_REQUIRE(result.phc.find("m=65536") != std::string::npos, "hash should encode 64 MiB memory cost");
    BAHAMUT_REQUIRE(result.phc.find("t=3") != std::string::npos, "hash should encode 3 iterations");
    BAHAMUT_REQUIRE(result.phc.find("p=1") != std::string::npos, "hash should encode parallelism 1");
}

TEST_CASE("Argon2 hash fits in a VARCHAR(255) column", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult result = hasher.HashPassword("hunter2hunter");

    BAHAMUT_REQUIRE(result.Succeeded(), "hash should succeed");
    BAHAMUT_REQUIRE(result.phc.size() <= bahamut::crypto::kArgon2idPhcStringMaxLength, "hash should fit within VARCHAR(255)");
}

TEST_CASE("Argon2 verify accepts the original password", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult result = hasher.HashPassword("hunter2hunter");

    BAHAMUT_REQUIRE(result.Succeeded(), "hash should succeed");
    BAHAMUT_REQUIRE(hasher.VerifyPassword("hunter2hunter", result.phc), "verify should accept the original plaintext");
}

TEST_CASE("Argon2 verify rejects a wrong password", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult result = hasher.HashPassword("hunter2hunter");

    BAHAMUT_REQUIRE(result.Succeeded(), "hash should succeed");
    BAHAMUT_REQUIRE(!hasher.VerifyPassword("hunter3hunter", result.phc), "verify should reject a different plaintext");
}

TEST_CASE("Argon2 hash uses a random salt", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher     hasher;
    bahamut::crypto::Argon2HashResult first  = hasher.HashPassword("hunter2hunter");
    bahamut::crypto::Argon2HashResult second = hasher.HashPassword("hunter2hunter");

    BAHAMUT_REQUIRE((first.Succeeded() && second.Succeeded()), "both hashes should succeed");
    BAHAMUT_REQUIRE(first.phc != second.phc, "two hashes of the same plaintext should differ (random salt)");
}

TEST_CASE("Argon2 verify rejects a malformed PHC string", "[common][argon2-hasher]")
{
    bahamut::crypto::Argon2Hasher hasher;

    BAHAMUT_REQUIRE(!hasher.VerifyPassword("hunter2hunter", "not-a-valid-phc"), "verify should reject a clearly malformed PHC string");
    BAHAMUT_REQUIRE(!hasher.VerifyPassword("hunter2hunter", ""), "verify should reject an empty PHC string");
    BAHAMUT_REQUIRE(!hasher.VerifyPassword("hunter2hunter", "$argon2id$broken"), "verify should reject a truncated PHC string");
}

} // namespace
