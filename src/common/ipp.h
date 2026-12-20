#pragma once

// An IP+port identity used to address IPC peers over the ZeroMQ transport.
// Passed by value is fine (two scalars), but callers that need a stable
// hashable key can also use it directly with unordered containers.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace bahamut::ipc
{

class Ipp final
{
public:
    Ipp() = default;
    explicit Ipp(std::uint32_t ip, std::uint16_t port);
    explicit Ipp(std::uint64_t raw);

    [[nodiscard]] std::uint64_t RawIpp() const;
    [[nodiscard]] std::uint32_t Ip() const;
    [[nodiscard]] std::uint16_t Port() const;
    [[nodiscard]] std::string   IpString() const;
    [[nodiscard]] std::string   ToString() const;

    [[nodiscard]] bool operator<(const Ipp& other) const;
    [[nodiscard]] bool operator==(const Ipp& other) const;

private:
    // Network byte order (the same byte layout ParseIp/IpString read and write).
    std::uint32_t ip_{};
    // Host byte order (human-readable).
    std::uint16_t port_{};
};

static_assert(std::is_standard_layout_v<Ipp>, "Ipp must be standard-layout");

// Parses a dotted-quad IPv4 literal into a network-byte-order value matching
// Ipp's storage. Returns std::nullopt for anything that is not exactly four
// dot-separated decimal octets in [0, 255].
[[nodiscard]] std::optional<std::uint32_t> ParseIp(std::string_view dotted);

} // namespace bahamut::ipc

namespace std
{

template <>
struct hash<bahamut::ipc::Ipp>
{
    std::size_t operator()(const bahamut::ipc::Ipp& ipp) const noexcept
    {
        return std::hash<std::uint64_t>{}(ipp.RawIpp());
    }
};

} // namespace std
