#pragma once

#include "db/database.h"
#include "route_table.h"
#include "zone/server_zone.h"

#include <optional>

namespace bahamut::world
{

// A failure leaves table empty; dbStatus carries the database message, if any.
struct RouteTableLoadResult
{
    std::optional<RouteTable> table;
    db::DbStatus              dbStatus;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RouteTableLoadResult LoadRouteTable();

} // namespace bahamut::world
