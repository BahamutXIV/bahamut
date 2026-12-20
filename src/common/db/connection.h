#pragma once

#include "db/prepared_statement.h"

#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>

namespace bahamut::db
{

struct DbWriterOwnershipError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// Ownership could not be confirmed right now, but nothing proves another
// writer took over. The caller may retry.
struct DbWriterUnavailableError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// The endpoint lock is held by another database connection. The holder can be
// a live duplicate or a half-open connection from a crashed Map that the
// server has not yet timed out.
struct DbWriterBusyError : DbWriterUnavailableError
{
    // The holder's connection id from IS_USED_LOCK, or 0 when it is unknown.
    std::uint64_t holderConnectionId = 0;

    DbWriterBusyError(const std::string& message, std::uint64_t holder)
    : DbWriterUnavailableError(message)
    , holderConnectionId(holder)
    {
    }
};

// One ownership check on a Map writer connection.
struct MapWriterClaim
{
    std::string endpoint;
    std::string token;
    // The schema confirmed by the previous success; empty before the first.
    std::string schema;
    // The first claim replaces the saved token; later checks only read it.
    bool initial = false;
    // How long a busy lock may be awaited. Zero never blocks.
    int lockWaitSeconds = 0;
};

// Thrown by a backend's prepare/bind/execute path on a connector-level
// failure. errnum carries the connector's native error code so the caching
// layer can surface it through LastErrorNumber() without depending on any
// specific backend.
struct DbBackendError : std::runtime_error
{
    unsigned int errnum = 0;

    DbBackendError(const std::string& message, unsigned int errnum)
    : std::runtime_error(message)
    , errnum(errnum)
    {
    }
};

class Connection
{
public:
    virtual ~Connection() = default;

    // Prepares (or fails) a statement for this connection.
    virtual std::unique_ptr<PreparedStatement> Prepare(const std::string& query) = 0;

    // The database server version, e.g. MariaDB 10.6.12-MariaDB.
    virtual std::string Version() = 0;

    // The client driver version, e.g. MariaDB Connector/C 3.2.8.
    virtual std::string DriverVersion() = 0;

    // Whether the given exception (thrown by prepare/bind/execute) indicates a
    // lost or broken connection that warrants reconnecting and retrying, rather
    // than a genuine query failure.
    virtual bool IsConnectionError(const std::exception& e) const = 0;

    // Called on the actual query connection, never inside a caller's
    // transaction. Initial acquisition replaces the saved token; renewal must
    // never replace a missing or different token. Returns the confirmed schema.
    virtual std::string RequireMapWriter(const MapWriterClaim&)
    {
        throw DbWriterOwnershipError("connection does not support Map writer ownership");
    }
};

} // namespace bahamut::db
