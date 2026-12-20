#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut
{

enum class ServiceKind
{
    Lobby,
    World,
    Map
};

struct Endpoint
{
    std::string_view address;
    std::uint16_t    port = 0;
};

struct ServiceDescriptor
{
    ServiceKind kind = ServiceKind::Lobby;
    Endpoint    defaultEndpoint;
};

[[nodiscard]] std::optional<ServiceDescriptor> GetServiceDescriptor(ServiceKind kind);

} // namespace bahamut
