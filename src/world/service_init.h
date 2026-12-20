#pragma once

#include "route/route_loader.h"
#include "service/database_bootstrap.h"

namespace bahamut::world
{

struct WorldRuntimeInit : bahamut::DatabaseBootstrapResult
{
    RouteTableLoadResult routeTableLoad;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] WorldRuntimeInit InitWorldRuntime();

} // namespace bahamut::world
