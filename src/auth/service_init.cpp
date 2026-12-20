#include "service_init.h"

#include <memory>

namespace bahamut::auth
{

bool AuthRuntimeInit::Succeeded() const
{
    return DatabaseBootstrapResult::Succeeded() && sessionIdGenerator != nullptr;
}

AuthRuntimeInit InitAuthRuntime()
{
    AuthRuntimeInit init;

    static_cast<bahamut::DatabaseBootstrapResult&>(init) = bahamut::PrepareServiceDatabase();
    if (!init.databaseStatus.Succeeded())
    {
        return init;
    }

    init.sessionIdGenerator = std::make_unique<OpenSslSessionIdGenerator>();

    return init;
}

} // namespace bahamut::auth
