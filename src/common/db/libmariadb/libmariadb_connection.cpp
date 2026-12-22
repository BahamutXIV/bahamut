#include "db/libmariadb/libmariadb_connection.h"

#include "db/database.h"
#include "db/libmariadb/libmariadb_prepared_statement.h"

#include "log/log.h"

#include <fmt/format.h>
#include <mutex>
#include <string>

namespace bahamut::db
{
namespace
{

// Connector errno values that indicate a dropped/broken connection rather
// than a genuine query failure, so the caching layer reconnects and retries
// instead of surfacing the error to the caller.
bool isConnectionLost(unsigned int errnum)
{
    switch (errnum)
    {
        case 2002:                   // CR_CONNECTION_ERROR
        case 2003:                   // CR_CONN_HOST_ERROR
        case kServerGoneErrorNumber: // CR_SERVER_GONE_ERROR
        case kServerLostErrorNumber: // CR_SERVER_LOST
        case 2055:                   // CR_SERVER_LOST_EXTENDED
            return true;
        default:
            return false;
    }
}

// Pairs mysql_thread_init with mysql_thread_end for the lifetime of one
// worker thread. The connector requires thread_init before any per-thread
// MYSQL* use and leaks thread-local state if thread_end never runs.
class MariaDbThreadLifecycle
{
public:
    MariaDbThreadLifecycle()
    {
        mysql_thread_init();
    }

    ~MariaDbThreadLifecycle()
    {
        mysql_thread_end();
    }

    MariaDbThreadLifecycle(const MariaDbThreadLifecycle&)            = delete;
    MariaDbThreadLifecycle& operator=(const MariaDbThreadLifecycle&) = delete;
};

} // namespace

void detail::EnsureThreadInitialized()
{
    thread_local MariaDbThreadLifecycle threadLifecycle;
    (void)threadLifecycle;
}

LibMariaDbConnection::LibMariaDbConnection(MYSQL* connection)
: connection_(connection)
{
}

LibMariaDbConnection::~LibMariaDbConnection()
{
    if (connection_ != nullptr)
    {
        mysql_close(connection_);
    }
}

std::unique_ptr<PreparedStatement> LibMariaDbConnection::Prepare(const std::string& query)
{
    MYSQL_STMT* stmt = mysql_stmt_init(connection_);
    if (stmt == nullptr)
    {
        throw DbBackendError(mysql_error(connection_), mysql_errno(connection_));
    }

    if (mysql_stmt_prepare(stmt, query.c_str(), static_cast<unsigned long>(query.size())) != 0)
    {
        const unsigned int errnum  = mysql_stmt_errno(stmt);
        const std::string  message = mysql_stmt_error(stmt);
        mysql_stmt_close(stmt);
        throw DbBackendError(message, errnum);
    }

    return std::make_unique<LibMariaDbPreparedStatement>(stmt);
}

std::string LibMariaDbConnection::Version()
{
    return fmt::format("MariaDB {}", mysql_get_server_info(connection_));
}

std::string LibMariaDbConnection::DriverVersion()
{
    return fmt::format("MariaDB Connector/C {}", mysql_get_client_info());
}

bool LibMariaDbConnection::IsConnectionError(const std::exception& e) const
{
    if (const auto* error = dynamic_cast<const DbBackendError*>(&e))
    {
        return isConnectionLost(error->errnum);
    }

    return false;
}

std::string LibMariaDbConnection::RequireMapWriter(const MapWriterClaim& claim)
{
    const auto query = [this](const std::string& sql, const std::vector<BoundValue>& parameters, bool select)
    {
        auto statement = Prepare(sql);
        int  index     = 0;
        for (const auto& parameter : parameters)
        {
            statement->Bind(++index, parameter);
        }
        return select ? statement->ExecuteQuery(sql) : statement->ExecuteUpdate(sql);
    };
    try
    {
        // DATABASE() is the server's canonical selected namespace, independent
        // of a settings reload or a different spelling of the connection host.
        // lower_case_table_names=2, the macOS default, keeps the spelling the
        // client selected, so the lock name folds it.
        auto identity = query(
            "SELECT DATABASE() AS schema_name, SHA2(CONCAT('bahamut:map:', "
            "IF(@@lower_case_table_names = 2, LOWER(DATABASE()), DATABASE()), ':', ?), 256) AS lock_name",
            detail::lowerBoundValues(claim.endpoint),
            true);
        if (!identity->Next() || identity->IsNull("schema_name"))
        {
            throw DbWriterOwnershipError("Map writer requires a selected database");
        }
        const std::string schema   = identity->Get<std::string>("schema_name");
        const std::string lockName = identity->Get<std::string>("lock_name");
        if (!claim.schema.empty() && claim.schema != schema)
        {
            throw DbWriterOwnershipError("Map writer database changed during renewal");
        }
        auto lock = query(
            "SELECT CASE WHEN IS_USED_LOCK(?) = CONNECTION_ID() THEN 1 ELSE GET_LOCK(?, ?) END AS owned",
            detail::lowerBoundValues(lockName, lockName, claim.lockWaitSeconds),
            true);
        if (!lock->Next() || lock->IsNull("owned") || lock->Get<std::uint32_t>("owned") != 1)
        {
            // IS_USED_LOCK is NULL when the holder released the lock after the
            // wait ended. The caller treats an unknown holder as still busy.
            std::uint64_t holder  = 0;
            auto          current = query("SELECT IS_USED_LOCK(?) AS holder", detail::lowerBoundValues(lockName), true);
            if (current->Next() && !current->IsNull("holder"))
            {
                holder = current->Get<std::uint64_t>("holder");
            }
            // The abandoned server connection can retain its lock while
            // finishing work. Busy alone does not prove another lifetime.
            throw DbWriterBusyError("Map endpoint lock is held by another database connection", holder);
        }
        if (claim.initial)
        {
            query("INSERT INTO map_writer_ownership (endpoint, owner_token) VALUES (?, ?) ON DUPLICATE KEY UPDATE owner_token = VALUES(owner_token)",
                  detail::lowerBoundValues(claim.endpoint, claim.token),
                  false);
        }
        // Validation never runs inside a caller's transaction, so a plain read
        // already sees the current committed token.
        auto owner = query("SELECT owner_token FROM map_writer_ownership WHERE endpoint = ?",
                           detail::lowerBoundValues(claim.endpoint),
                           true);
        if (!owner->Next() || owner->Get<std::string>("owner_token") != claim.token)
        {
            throw DbWriterOwnershipError("Map database writer token is missing or superseded");
        }
        return schema;
    }
    catch (const DbBackendError& error)
    {
        if (IsConnectionError(error))
        {
            throw;
        }
        throw DbWriterOwnershipError("Map writer ownership schema/query failed: " + std::string(error.what()));
    }
}

std::unique_ptr<Connection> LibMariaDbConnection::Connect()
{
    static std::once_flag libraryInitFlag;
    std::call_once(
        libraryInitFlag,
        []()
        {
            mysql_library_init(0, nullptr, nullptr);
        });

    // Per-thread connector state; paired with the worker thread's lifetime.
    detail::EnsureThreadInitialized();

    MYSQL* connection = mysql_init(nullptr);
    if (connection == nullptr)
    {
        ShowCriticalFmt("Failed to allocate database handle, terminating server");
        bahamut::common::ShutdownLog();
        std::terminate();
    }

    const ConnectionSettings settings = GetConnectionSettings();

    // A silent connector reconnect would replace the session after ownership
    // validation and execute without its named lock. Only the cache may reconnect.
    const my_bool automaticReconnect = 0;
    if (mysql_options(connection, MYSQL_OPT_RECONNECT, &automaticReconnect) != 0)
    {
        const std::string  message = mysql_error(connection);
        const unsigned int errnum  = mysql_errno(connection);
        mysql_close(connection);
        throw DbBackendError(message, errnum);
    }

    // Failures here throw rather than terminate: Connect() serves both the
    // first connection and the caching layer's mid-flight reconnect, and that
    // reconnect is written around a throwing call (its write-path probe loop
    // catches to keep probing, and its read retry re-enters the attempt loop).
    // Terminating here would make a transient outage fatal and leave that
    // recovery code unreachable. The first-connection call site keeps the fatal
    // posture by catching this.
    if (mysql_real_connect(
            connection,
            settings.host.c_str(),
            settings.user.c_str(),
            settings.password.c_str(),
            settings.database.c_str(),
            settings.port,
            nullptr,
            0) == nullptr)
    {
        const std::string  message = mysql_error(connection);
        const unsigned int errnum  = mysql_errno(connection);
        mysql_close(connection);
        throw DbBackendError(message, errnum);
    }

    if (mysql_set_character_set(connection, "utf8mb4") != 0)
    {
        // A session that connected but cannot commit to utf8mb4 would silently
        // mangle every string round-trip afterward, so this fails the
        // connection exactly like a failed mysql_real_connect above.
        const std::string  message = mysql_error(connection);
        const unsigned int errnum  = mysql_errno(connection);
        mysql_close(connection);
        throw DbBackendError(message, errnum);
    }

    return std::make_unique<LibMariaDbConnection>(connection);
}

} // namespace bahamut::db
