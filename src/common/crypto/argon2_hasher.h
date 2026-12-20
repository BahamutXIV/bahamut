#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace bahamut::crypto
{

inline constexpr std::uint32_t kArgon2idTimeCost           = 3;
inline constexpr std::uint32_t kArgon2idMemoryCostKiB      = 65536;
inline constexpr std::uint32_t kArgon2idParallelism        = 1;
inline constexpr std::uint32_t kArgon2idHashLength         = 32;
inline constexpr std::uint32_t kArgon2idSaltLength         = 16;
inline constexpr std::size_t   kArgon2idPhcStringMaxLength = 255;

enum class Argon2Error
{
    None,
    HashFailed
};

struct Argon2HashResult
{
    Argon2Error error = Argon2Error::None;
    std::string phc;

    [[nodiscard]] bool Succeeded() const
    {
        return error == Argon2Error::None && !phc.empty();
    }
};

class Argon2Hasher
{
public:
    Argon2Hasher() = default;

    [[nodiscard]] Argon2HashResult HashPassword(std::string_view plaintext) const;
    [[nodiscard]] bool             VerifyPassword(std::string_view plaintext, std::string_view phc) const;
};

} // namespace bahamut::crypto
