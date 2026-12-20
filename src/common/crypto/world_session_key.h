#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace bahamut::crypto
{

inline constexpr std::size_t kWorldSessionKeyDigestSize = 32;
using WorldSessionKeyDigest                             = std::array<std::uint8_t, kWorldSessionKeyDigestSize>;

class IWorldSessionKeyGenerator
{
public:
    virtual ~IWorldSessionKeyGenerator()                          = default;
    [[nodiscard]] virtual std::optional<std::uint32_t> Generate() = 0;
};

class OpenSslWorldSessionKeyGenerator final : public IWorldSessionKeyGenerator
{
public:
    [[nodiscard]] std::optional<std::uint32_t> Generate() override;
};

[[nodiscard]] std::optional<WorldSessionKeyDigest> HashWorldSessionKey(
    std::uint32_t credential);

// One zone registration's ownership of its character in chara_sessions.
inline constexpr std::size_t kCharacterSessionKeySize = 16;
using CharacterSessionKey                             = std::array<std::uint8_t, kCharacterSessionKeySize>;

// A fresh random key; nullopt when the random source fails.
[[nodiscard]] std::optional<CharacterSessionKey> MintCharacterSessionKey();

} // namespace bahamut::crypto
