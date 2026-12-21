#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace bahamut::common
{

struct IpcEndpointConfig
{
    std::string   ip;
    std::uint16_t port = 0;

    [[nodiscard]] std::string EndpointString() const;
};

struct IpcPolicy
{
    // Fixed encoded queue capacities and stall duration; not operator settings.
    std::uint32_t maxMessageBytes      = 4194304;
    std::uint32_t queueBytesPerPeer    = 67108864;
    std::uint32_t queueBytesTotal      = 268435456;
    std::uint32_t queueMessagesPerPeer = 65536;
    std::uint32_t queueMessagesTotal   = 131072;
    std::uint32_t stallTimeoutMillis   = 10000;
};

[[nodiscard]] bool IsValidIpcPolicy(const IpcPolicy& policy);

// Missing keys use defaults. Only an explicitly invalid port returns nullopt.
[[nodiscard]] std::optional<IpcEndpointConfig> ReadIpcEndpointConfig();

// Accepts a dotted IPv4 literal or a host name, which resolves to its first
// IPv4 address. The value uses Ipp's network byte order.
[[nodiscard]] std::optional<std::uint32_t> ResolveIpcHostIp(const std::string& host);

} // namespace bahamut::common
