#include "auth/validation.h"

namespace bahamut::auth
{
namespace
{

[[nodiscard]] bool IsAllowedUsernameByte(char c)
{
    if (c >= 'A' && c <= 'Z')
    {
        return true;
    }
    if (c >= 'a' && c <= 'z')
    {
        return true;
    }
    if (c >= '0' && c <= '9')
    {
        return true;
    }
    if (c == '_')
    {
        return true;
    }
    if (c == '-')
    {
        return true;
    }
    return false;
}

} // namespace

ValidationResult ValidateUsername(std::string_view username)
{
    if (username.empty())
    {
        return { ValidationOutcome::UsernameEmpty, "username must not be empty" };
    }
    if (username.size() < kUsernameMinLength)
    {
        return {
            ValidationOutcome::UsernameTooShort,
            "username must be at least 3 characters",
        };
    }
    if (username.size() > kUsernameMaxLength)
    {
        return {
            ValidationOutcome::UsernameTooLong,
            "username must be at most 32 characters",
        };
    }
    for (char c : username)
    {
        if (!IsAllowedUsernameByte(c))
        {
            return {
                ValidationOutcome::UsernameBadCharacter,
                "username may only contain ASCII letters, digits, underscore, and hyphen",
            };
        }
    }
    return { ValidationOutcome::Ok, "" };
}

ValidationResult ValidatePassword(std::string_view password)
{
    if (password.size() < kPasswordMinBytes)
    {
        return {
            ValidationOutcome::PasswordTooShort,
            "password must be at least 8 bytes",
        };
    }
    if (password.size() > kPasswordMaxBytes)
    {
        return {
            ValidationOutcome::PasswordTooLong,
            "password must be at most 128 bytes",
        };
    }
    return { ValidationOutcome::Ok, "" };
}

} // namespace bahamut::auth
