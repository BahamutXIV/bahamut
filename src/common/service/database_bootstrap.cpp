#include "service/database_bootstrap.h"

#include "log/log.h"

namespace bahamut
{

bool DatabaseBootstrapResult::Succeeded() const
{
    return databaseStatus.Succeeded();
}

DatabaseBootstrapResult PrepareServiceDatabase()
{
    DatabaseBootstrapResult result;

    if (!db::ValidateConnectionSettings())
    {
        result.databaseStatus = { db::DbError::InvalidConfig, "database connection settings invalid" };
        return result;
    }

    db::CheckCharset();

    result.serverVersion = db::GetDatabaseVersion();
    result.clientVersion = db::GetDriverVersion();

    return result;
}

void LogDatabaseReady(const DatabaseBootstrapResult& result)
{
    ShowInfoFmt(
        "database: ready: {}",
        db::FormatConnectionLogTarget());

    if (!result.serverVersion.empty())
    {
        ShowInfoFmt("database: server version {}", result.serverVersion);
    }
    if (!result.clientVersion.empty())
    {
        ShowInfoFmt("database: client version {}", result.clientVersion);
    }
}

} // namespace bahamut
