#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include "auth/validation.h"
#include "harness/require.h"

namespace
{

void AssertUsernameAccepts(std::string_view username, std::string_view what)
{
    bahamut::auth::ValidationResult result = bahamut::auth::ValidateUsername(username);
    BAHAMUT_REQUIRE(result.Succeeded(), what);
}

void AssertUsernameRejects(
    std::string_view                 username,
    bahamut::auth::ValidationOutcome expected,
    std::string_view                 what)
{
    bahamut::auth::ValidationResult result = bahamut::auth::ValidateUsername(username);
    BAHAMUT_REQUIRE(!result.Succeeded(), what);
    BAHAMUT_REQUIRE(result.outcome == expected, "username rejection should report the right outcome");
}

void AssertPasswordAccepts(std::string_view password, std::string_view what)
{
    bahamut::auth::ValidationResult result = bahamut::auth::ValidatePassword(password);
    BAHAMUT_REQUIRE(result.Succeeded(), what);
}

void AssertPasswordRejects(
    std::string_view                 password,
    bahamut::auth::ValidationOutcome expected,
    std::string_view                 what)
{
    bahamut::auth::ValidationResult result = bahamut::auth::ValidatePassword(password);
    BAHAMUT_REQUIRE(!result.Succeeded(), what);
    BAHAMUT_REQUIRE(result.outcome == expected, "password rejection should report the right outcome");
}

TEST_CASE("Username validation accepts the contract cases", "[auth][validation]")
{
    AssertUsernameAccepts("alice", "alphabetic should accept");
    AssertUsernameAccepts("abc", "3-char boundary should accept");
    AssertUsernameAccepts(std::string_view(std::string(32, 'a')), "32-char boundary should accept");
    AssertUsernameAccepts("user_01", "underscores and digits should accept");
    AssertUsernameAccepts("hyphen-name", "hyphens should accept per contract");
    AssertUsernameAccepts("MixedCase_42-x", "mixed case with - and _ should accept");
}

TEST_CASE("Username validation rejects lengths outside the boundaries", "[auth][validation]")
{
    AssertUsernameRejects("", bahamut::auth::ValidationOutcome::UsernameEmpty, "empty username should reject");
    AssertUsernameRejects("ab", bahamut::auth::ValidationOutcome::UsernameTooShort, "2-char username should reject (below 3)");
    AssertUsernameRejects(std::string_view(std::string(33, 'a')), bahamut::auth::ValidationOutcome::UsernameTooLong, "33-char username should reject (above 32)");
}

TEST_CASE("Username validation rejects forbidden characters", "[auth][validation]")
{
    AssertUsernameRejects("user@host", bahamut::auth::ValidationOutcome::UsernameBadCharacter, "at-sign should reject");
    AssertUsernameRejects("user name", bahamut::auth::ValidationOutcome::UsernameBadCharacter, "space should reject");
    AssertUsernameRejects("user;DROP", bahamut::auth::ValidationOutcome::UsernameBadCharacter, "semicolon should reject");
    AssertUsernameRejects("user.name", bahamut::auth::ValidationOutcome::UsernameBadCharacter, "period should reject");
}

TEST_CASE("Username validation rejects non-ASCII bytes", "[auth][validation]")
{
    const std::string nonAscii = std::string("user") + "\xC3\xA9";
    AssertUsernameRejects(nonAscii, bahamut::auth::ValidationOutcome::UsernameBadCharacter, "non-ASCII UTF-8 should reject");
}

TEST_CASE("Password validation accepts the byte length boundaries", "[auth][validation]")
{
    AssertPasswordAccepts(std::string_view(std::string(8, 'p')), "8-byte boundary should accept");
    AssertPasswordAccepts(std::string_view(std::string(128, 'p')), "128-byte boundary should accept");
    AssertPasswordAccepts("passphrase", "typical passphrase should accept");
}

TEST_CASE("Password validation rejects lengths just outside the byte boundaries", "[auth][validation]")
{
    AssertPasswordRejects(std::string_view(std::string(7, 'p')), bahamut::auth::ValidationOutcome::PasswordTooShort, "7-byte password should reject");
    AssertPasswordRejects(std::string_view(std::string(129, 'p')), bahamut::auth::ValidationOutcome::PasswordTooLong, "129-byte password should reject");
}

TEST_CASE("Password validation counts bytes rather than characters", "[auth][validation]")
{
    const std::string threeMultiByte = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E";
    AssertPasswordAccepts(threeMultiByte, "9-byte multi-byte UTF-8 should accept (byte-length not char-length)");

    const std::string twoMultiByte = "\xE6\x97\xA5\xE6\x9C\xAC";
    AssertPasswordRejects(twoMultiByte, bahamut::auth::ValidationOutcome::PasswordTooShort, "6-byte multi-byte UTF-8 should reject (byte-length not char-length)");
}

} // namespace
