#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

namespace bahamut::crypto
{

using IpcNonce = std::array<std::uint8_t, 16>;

class IpcNonceGenerator
{
public:
    using EntropyOperation = std::function<bool(std::span<std::uint8_t>)>;

    IpcNonceGenerator();
    explicit IpcNonceGenerator(EntropyOperation entropy);
    [[nodiscard]] std::optional<IpcNonce> Generate();

private:
    EntropyOperation entropy_;
};

} // namespace bahamut::crypto
