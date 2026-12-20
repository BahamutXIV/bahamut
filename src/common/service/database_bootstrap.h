#pragma once

#include "db/database.h"

#include <string>

namespace bahamut
{

struct DatabaseBootstrapResult
{
    db::DbStatus databaseStatus;
    std::string  serverVersion;
    std::string  clientVersion;

    [[nodiscard]] bool Succeeded() const;
};

// Validates the connection settings, checks the database charset and reads the
// server and driver versions.
[[nodiscard]] DatabaseBootstrapResult PrepareServiceDatabase();

void LogDatabaseReady(const DatabaseBootstrapResult& result);

} // namespace bahamut
