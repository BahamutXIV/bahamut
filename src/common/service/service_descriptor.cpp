#include "service/service_descriptor.h"

#include <array>

namespace bahamut
{
namespace
{

constexpr std::array<ServiceDescriptor, 3> kServiceDescriptors = {
    ServiceDescriptor{ ServiceKind::Lobby, { "192.168.1.115", 54994 } },
    ServiceDescriptor{ ServiceKind::World, { "192.168.1.115", 54992 } },
    ServiceDescriptor{ ServiceKind::Map, { "127.0.0.1", 1989 } }
};

}

std::optional<ServiceDescriptor> GetServiceDescriptor(ServiceKind kind)
{
    for (const ServiceDescriptor& descriptor : kServiceDescriptors)
    {
        if (descriptor.kind == kind)
        {
            return descriptor;
        }
    }

    return std::nullopt;
}

} // namespace bahamut
