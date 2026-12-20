#pragma once

#include "auth/account_session.h"
#include "service/database_bootstrap.h"

#include <memory>

namespace bahamut::auth
{

struct AuthRuntimeInit : bahamut::DatabaseBootstrapResult
{
    std::unique_ptr<ISessionIdGenerator> sessionIdGenerator;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] AuthRuntimeInit InitAuthRuntime();

} // namespace bahamut::auth
