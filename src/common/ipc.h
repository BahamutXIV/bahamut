#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <system_error>
#include <vector>

namespace bahamut::ipc
{

template <typename T>
auto ToBytes(const T& object) -> std::vector<std::uint8_t>;

template <typename T>
auto ToBytesWithHeader(const T& object) -> std::vector<std::uint8_t>;

template <typename T>
auto FromBytes(std::span<const std::uint8_t> message) -> std::optional<T>;

template <typename T>
auto FromBytesWithHeader(std::span<const std::uint8_t> message) -> std::optional<T>;

} // namespace bahamut::ipc

#include "ipc_structs.h"
#include "ipc_stubs.h"

#include <alpaca/alpaca.h>

namespace bahamut::ipc
{

template <typename T>
auto ToBytes(const T& object) -> std::vector<std::uint8_t>
{
    auto bytes = std::vector<std::uint8_t>();
    alpaca::serialize(object, bytes);
    return bytes;
}

template <typename T>
auto ToBytesWithHeader(const T& object) -> std::vector<std::uint8_t>
{
    auto bytes = std::vector<std::uint8_t>();
    alpaca::serialize(object, bytes);

    std::vector<std::uint8_t> message;
    message.reserve(1 + bytes.size());
    message.push_back(static_cast<std::uint8_t>(kMessageTypeV<T>));
    message.insert(message.end(), bytes.begin(), bytes.end());

    return message;
}

// The lower-level overload permits EmptyStruct's valid zero-byte payload.
template <typename T>
auto FromBytes(std::span<const std::uint8_t> message) -> std::optional<T>
{
    if (message.empty())
    {
        return std::nullopt;
    }

    T           object{};
    std::size_t byteIndex = 0;
    std::size_t endIndex  = message.size();
    auto        ec        = std::error_code{};

    alpaca::deserialize<alpaca::options::strict, T>(object, message, byteIndex, endIndex, ec);
    if (ec || byteIndex != endIndex)
    {
        // Every producer emits exact-length frames; trailing bytes are invalid.
        return std::nullopt;
    }

    return object;
}

template <typename T>
auto FromBytesWithHeader(std::span<const std::uint8_t> message) -> std::optional<T>
{
    if (message.empty())
    {
        return std::nullopt;
    }

    if (static_cast<MessageType>(message[0]) != kMessageTypeV<T>)
    {
        return std::nullopt;
    }

    const auto payload = message.subspan(1);

    T           object{};
    std::size_t byteIndex = 0;
    std::size_t endIndex  = payload.size();
    auto        ec        = std::error_code{};

    alpaca::deserialize<alpaca::options::strict, T>(object, payload, byteIndex, endIndex, ec);
    if (ec || byteIndex != endIndex)
    {
        return std::nullopt;
    }

    return object;
}

} // namespace bahamut::ipc
