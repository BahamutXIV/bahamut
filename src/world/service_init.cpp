#include "service_init.h"

namespace bahamut::world
{

bool WorldRuntimeInit::Succeeded() const
{
    return DatabaseBootstrapResult::Succeeded() && routeTableLoad.Succeeded();
}

WorldRuntimeInit InitWorldRuntime()
{
    WorldRuntimeInit init;

    static_cast<bahamut::DatabaseBootstrapResult&>(init) = bahamut::PrepareServiceDatabase();
    if (!init.databaseStatus.Succeeded())
    {
        return init;
    }

    init.routeTableLoad = LoadRouteTable();

    return init;
}

} // namespace bahamut::world
