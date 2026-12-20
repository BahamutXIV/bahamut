#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace bahamut::auth
{

inline constexpr std::size_t kUsernameMinLength = 3;
inline constexpr std::size_t kUsernameMaxLength = 32;
inline constexpr std::size_t kPasswordMinBytes  = 8;
inline constexpr std::size_t kPasswordMaxBytes  = 128;

enum class ValidationOutcome
{
    Ok,
    UsernameEmpty,
    UsernameTooShort,
    UsernameTooLong,
    UsernameBadCharacter,
    PasswordTooShort,
    PasswordTooLong
};

struct ValidationResult
{
    ValidationOutcome outcome = ValidationOutcome::Ok;
    std::string       message;

    [[nodiscard]] bool Succeeded() const
    {
        return outcome == ValidationOutcome::Ok;
    }
};

[[nodiscard]] ValidationResult ValidateUsername(std::string_view username);
[[nodiscard]] ValidationResult ValidatePassword(std::string_view password);

} // namespace bahamut::auth
