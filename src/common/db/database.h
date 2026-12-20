#pragma once

#include "db/binding.h"
#include "db/bound_value.h"
#include "db/result_set.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Everything in db-land is 1-indexed, not 0-indexed.
namespace bahamut::db
{

// Bounds reconnection attempts after connection loss. Only reads are retried;
// writes are never re-executed because their outcome may be ambiguous.
inline constexpr std::uint32_t kMaxQueryRetryCount = 10;

// Map writer ownership timing. The named lock excludes other writers for the
// life of the owner's connection; the server drops it when that connection
// ends. The owner learns of a lost claim only from a later validation, so the
// cached status can lag reality.
//
// Startup waits for a busy endpoint lock a few seconds per attempt, which
// covers a restart racing the previous process's connection teardown. A holder
// that outlasts every attempt is a live duplicate or a half-open connection;
// waiting longer only delays the operator's diagnosis.
inline constexpr int kMapWriterLockWaitSeconds = 2;
inline constexpr int kMapWriterAcquireAttempts = 3;

// The owner revalidates the claim on this cadence, at three statements per
// interval. A check is skipped while a transaction is open, so cached ownership
// can outlive a lost claim by more than one interval. Consecutive failed checks fence the writer: three failures is about
// fifteen seconds, enough to ride out a brief database restart.
inline constexpr std::chrono::seconds kMapWriterRenewalInterval{ 5 };
inline constexpr std::uint32_t        kMapWriterMaxFailedRenewals = 3;

enum class DbError
{
    None,
    InvalidConfig,
    ConnectionFailed,
    QueryFailed,
    // A unique/primary-key constraint violation (e.g. MySQL ER_DUP_ENTRY 1062).
    // Surfaced distinctly so callers can map it to a domain error (e.g. a character
    // NameTaken) instead of a generic query failure.
    DuplicateKey,
    TransactionFailed
};

struct DbStatus
{
    DbError     error = DbError::None;
    std::string message;

    [[nodiscard]] bool Succeeded() const;
};

// The five connection fields read fresh from bahamut::settings at every
// Connect() call, so a settings hot reload takes effect on the next
// reconnect without any process-wide config object to keep in sync.
struct ConnectionSettings
{
    std::string   host;
    std::uint16_t port = 0;
    std::string   user;
    std::string   password;
    std::string   database;
};

// Reads network.SQL_HOST/SQL_PORT/SQL_LOGIN/SQL_PASSWORD/SQL_DATABASE from
// bahamut::settings. SQL_PORT is read as a string and full-token parsed to an
// integer in 1-65535; a non-numeric or out-of-range value reads back as port
// 0, which ValidateConnectionSettings() rejects.
[[nodiscard]] ConnectionSettings GetConnectionSettings();

// Reads network.SQL_QUERY_RETRY_COUNT from bahamut::settings as a string and
// full-token parses it to an integer, clamped to kMaxQueryRetryCount. A
// non-numeric value reads back as 0 retries. Logs at most one warning per
// process when an invalid or out-of-range value is observed.
[[nodiscard]] std::uint32_t QueryRetryCount();

// Validates the current connection settings (non-empty host/user/database,
// port in 1-65535, retry count a non-negative integer), logging the
// specific failure reason. Callers that need to report the reason to their
// own caller (e.g. an init's databaseStatus) get only the pass/fail
// result; the specifics are already on the log.
[[nodiscard]] bool ValidateConnectionSettings();

// Formats the current connection settings as "<database>@<host>:<port>" for
// a ready-to-log target, bracketing IPv6-style hosts and never including the
// user or password.
[[nodiscard]] std::string FormatConnectionLogTarget();

enum class MapWriterRenewal
{
    Owned,
    Degraded,
    Fenced
};

class Database
{
public:
    virtual ~Database() = default;

    // Executes a query with the given pre-lowered parameters.
    // Returns a queryable result set for SELECT-like queries, a rows-affected
    // result set for UPDATE-like queries, or nullptr if the query is invalid.
    virtual std::unique_ptr<ResultSet> Execute(const std::string& query, const std::vector<BoundValue>& params) = 0;

    // The version of the database software, e.g. MariaDB 10.6.12-MariaDB.
    virtual std::string GetVersion() = 0;

    // The version of the database driver, e.g. MariaDB Connector/C 3.2.8.
    virtual std::string GetDriverVersion() = 0;

    // Map services require exclusive ownership on their mutation connection.
    // Backends without that protocol must refuse service startup.
    virtual DbStatus AcquireMapWriter(const std::string&)
    {
        return { DbError::ConnectionFailed, "database backend does not support Map writer ownership" };
    }

    virtual void ReleaseMapWriter()
    {
    }

    // Revalidates the claim on the owning thread and updates what
    // MapWriterOwned() reports. Run it from the owner's periodic tick, never
    // per statement. Fenced means the writer can no longer be trusted and the
    // service must shut down; Degraded means validation failed but the writer
    // is not yet fenced.
    [[nodiscard]] virtual MapWriterRenewal RenewMapWriter()
    {
        return MapWriterRenewal::Fenced;
    }

    // The cached outcome of the latest ownership validation. Safe to call from
    // any thread without touching the database; false when no claim is held,
    // the latest validation failed, or the writer is fenced.
    [[nodiscard]] virtual bool MapWriterOwned() const
    {
        return false;
    }

    // Whether the writer has been fenced, read without touching the database.
    [[nodiscard]] virtual bool MapWriterFenced() const
    {
        return false;
    }
};

class MapWriterOwnership
{
public:
    explicit MapWriterOwnership(Database& database)
    : database_(database)
    {
    }

    ~MapWriterOwnership()
    {
        database_.ReleaseMapWriter();
    }

    MapWriterOwnership(const MapWriterOwnership&)            = delete;
    MapWriterOwnership& operator=(const MapWriterOwnership&) = delete;

private:
    Database& database_;
};

// Gets the active database backend.
Database& GetDatabase();

// The currently installed backend pointer, or nullptr when GetDatabase()
// would lazily construct the default. Never instantiates or terminates, so
// scoped test installers can capture and compare without side effects.
Database* OverrideDatabase();

// Overrides the active database backend for tests and benchmarks. Pass
// nullptr to restore the default backend.
void SetDatabase(Database* database);

// The connector-level error number from the calling thread's most recent
// Execute() call, or 0 when it succeeded.
unsigned int LastErrorNumber();

// Connector error numbers that leave a statement's outcome unknown.
inline constexpr unsigned int kServerGoneErrorNumber = 2006; // CR_SERVER_GONE_ERROR
inline constexpr unsigned int kServerLostErrorNumber = 2013; // CR_SERVER_LOST

namespace detail
{

void SetLastErrorNumber(unsigned int errnum);

} // namespace detail

// Executes a prepared statement with the given query string and arguments.
// If the query hasn't been seen before it generates a prepared statement for
// it to be used immediately and in the future.
template <typename... Args>
std::unique_ptr<ResultSet> PreparedStmt(const std::string& rawQuery, Args&&... args);

std::string GetDatabaseVersion();
std::string GetDriverVersion();

void CheckCharset();

bool TransactionStart();
bool TransactionCommit();
bool TransactionRollback();

//
// Out-of-line template definitions
//

template <typename... Args>
std::unique_ptr<ResultSet> PreparedStmt(const std::string& rawQuery, Args&&... args)
{
    const std::vector<BoundValue> params = detail::lowerBoundValues(std::forward<Args>(args)...);
    return GetDatabase().Execute(rawQuery, params);
}

} // namespace bahamut::db
