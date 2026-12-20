#include "db/caching_database.h"

#include "db/query_validation.h"

#include "log/log.h"
#include "log/logging_settings.h"

#include <fmt/format.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <iomanip>
#include <mutex>
#include <random>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace bahamut::db
{
namespace
{

// Minimal RAII scope guard: runs fn() once, on scope exit, regardless of
// exception. Stands in for a callback-based "finally" helper bahamut does not
// vendor.
class ScopeGuard
{
public:
    explicit ScopeGuard(std::function<void()> fn)
    : fn_(std::move(fn))
    {
    }

    ~ScopeGuard()
    {
        fn_();
    }

    ScopeGuard(const ScopeGuard&)            = delete;
    ScopeGuard& operator=(const ScopeGuard&) = delete;

private:
    std::function<void()> fn_;
};

// Per-(thread, backend instance) connection state. thread_local keeps each
// worker thread on its own connection. Monotonic backend instance ids let
// backends coexist without reusing a destroyed backend's TLS state.
struct ThreadConnections;
thread_local ThreadConnections* liveThreadConnections = nullptr;

struct ThreadConnections : std::unordered_map<std::uint64_t, detail::ConnectionState>
{
    ThreadConnections()
    {
        liveThreadConnections = this;
    }

    ~ThreadConnections()
    {
        liveThreadConnections = nullptr;
    }
};

thread_local ThreadConnections tlsStates;
std::atomic<std::uint64_t>     nextInstanceId{ 0 };

// Emits a slow-query log line on scope exit if the query exceeded the
// configured thresholds.
ScopeGuard makeQueryTimer(const std::string& query)
{
    const auto start = std::chrono::steady_clock::now();
    return ScopeGuard(
        [query, start]()
        {
            if (!bahamut::common::ActiveLogSettings().sqlSlowQueryLogEnable)
            {
                return;
            }

            const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            if (duration > static_cast<decltype(duration)>(bahamut::common::ActiveLogSettings().sqlSlowQueryErrorTime))
            {
                ShowErrorFmt("SQL query took {}ms: {}", duration, query);
            }
            else if (duration > static_cast<decltype(duration)>(bahamut::common::ActiveLogSettings().sqlSlowQueryWarningTime))
            {
                ShowWarningFmt("SQL query took {}ms: {}", duration, query);
            }
        });
}

// The connector-level error number carried by e, or 0 if e is not a
// DbBackendError.
unsigned int ExtractErrnum(const std::exception& e)
{
    const auto* backendError = dynamic_cast<const DbBackendError*>(&e);
    return backendError != nullptr ? backendError->errnum : 0;
}

// The lock holder's connection id for a log line; 0 means the server reported
// no holder, for example because it released the lock after the wait ended.
std::string DescribeLockHolder(std::uint64_t connectionId)
{
    return connectionId == 0 ? std::string("an unknown connection") : fmt::format("database connection {}", connectionId);
}

} // namespace

CachingDatabase::CachingDatabase()
: instanceId_(++nextInstanceId)
{
}

CachingDatabase::~CachingDatabase()
{
    // Static backends can die after this thread's TLS has already been torn
    // down. Instance ids also keep other threads' stale entries from reuse.
    if (liveThreadConnections != nullptr)
    {
        liveThreadConnections->erase(instanceId_);
    }
}

void CachingDatabase::RequireWriterThread()
{
    if (writer_ && (writer_->thread != std::this_thread::get_id() || writerFenced_.load()))
    {
        throw DbWriterOwnershipError("Map database writer is fenced or called from another thread");
    }
}

void CachingDatabase::FenceWriter(detail::ConnectionState& state)
{
    writerFenced_ = true;
    writerOwned_  = false;
    // Closing the connection releases the named lock for a successor.
    state.statements.clear();
    state.connection.reset();
}

void CachingDatabase::ValidateWriter(detail::ConnectionState& state, bool initial, int lockWaitSeconds)
{
    RequireWriterThread();
    if (!writer_)
    {
        return;
    }
    try
    {
        writer_->schema = state.connection->RequireMapWriter(
            MapWriterClaim{ writer_->endpoint, writer_->token, writer_->schema, initial, lockWaitSeconds });
        failedRenewals_ = 0;
        writerOwned_    = true;
    }
    catch (const DbWriterOwnershipError&)
    {
        FenceWriter(state);
        throw;
    }
    catch (const std::exception&)
    {
        // A busy lock or a lost connection leaves ownership unproven. The next
        // statement or tick reconnects and validates again.
        writerOwned_ = false;
        state.statements.clear();
        state.connection.reset();
        throw;
    }
}

void CachingDatabase::Reconnect(detail::ConnectionState& state)
{
    state.statements.clear();
    state.connection.reset();
    state.connection = CreateConnection();
    ValidateWriter(state, false, 0);
}

DbStatus CachingDatabase::AcquireMapWriter(const std::string& endpoint)
{
    const std::lock_guard lock(writerMutex_);
    if (writer_)
    {
        return { DbError::ConnectionFailed, "Map database writer already configured" };
    }
    std::random_device random;
    std::ostringstream token;
    for (int index = 0; index < 4; ++index)
    {
        token << std::hex << std::setfill('0') << std::setw(8) << static_cast<std::uint32_t>(random());
    }
    writer_         = Writer{ std::this_thread::get_id(), endpoint, token.str(), {} };
    writerFenced_   = false;
    writerOwned_    = false;
    failedRenewals_ = 0;
    try
    {
        auto& state = tlsStates[instanceId_];
        if (state.inTransaction || state.transactionBroken)
        {
            throw DbWriterOwnershipError("Map writer cannot start inside a transaction");
        }
        state.statements.clear();
        state.connection.reset();
        // Each attempt opens a fresh connection: a busy lock resets the old
        // one, and a retry then also covers a connection lost mid-wait.
        for (int attempt = 1;; ++attempt)
        {
            state.connection = CreateConnection();
            try
            {
                ValidateWriter(state, true, kMapWriterLockWaitSeconds);
                return {};
            }
            catch (const DbWriterBusyError& busy)
            {
                if (attempt >= kMapWriterAcquireAttempts)
                {
                    throw;
                }
                ShowWarningFmt(
                    "Map endpoint {} lock is busy, held by {} (attempt {} of {})",
                    endpoint,
                    DescribeLockHolder(busy.holderConnectionId),
                    attempt,
                    kMapWriterAcquireAttempts);
            }
        }
    }
    catch (const DbWriterBusyError& busy)
    {
        writerFenced_ = true;
        tlsStates.erase(instanceId_);
        return { DbError::ConnectionFailed,
                 fmt::format(
                     "Map endpoint {} lock is still held by {} after {} attempts of {} s. A live duplicate Map owns "
                     "this endpoint, or a crashed Map left a half-open connection that the database server has not "
                     "timed out yet (wait_timeout). Inspect SHOW PROCESSLIST and end that connection only after "
                     "confirming it is stale.",
                     endpoint,
                     DescribeLockHolder(busy.holderConnectionId),
                     kMapWriterAcquireAttempts,
                     kMapWriterLockWaitSeconds) };
    }
    catch (const std::exception& error)
    {
        writerFenced_ = true;
        tlsStates.erase(instanceId_);
        return { DbError::ConnectionFailed, error.what() };
    }
}

void CachingDatabase::ReleaseMapWriter()
{
    const std::lock_guard lock(writerMutex_);
    if (writer_ && writer_->thread == std::this_thread::get_id())
    {
        tlsStates.erase(instanceId_);
        writer_.reset();
        writerOwned_  = false;
        writerFenced_ = false;
    }
}

MapWriterRenewal CachingDatabase::RenewMapWriter()
{
    const std::shared_lock lock(writerMutex_);
    if (!writer_ || writerFenced_)
    {
        return MapWriterRenewal::Fenced;
    }
    if (writer_->thread != std::this_thread::get_id())
    {
        ShowErrorFmt("Map database writer renewal called from a thread other than the owner");
        return MapWriterRenewal::Degraded;
    }

    auto& state = tlsStates[instanceId_];
    if (state.inTransaction)
    {
        // The check must not join the caller's transaction. The next tick
        // validates once the transaction ends.
        return writerOwned_ ? MapWriterRenewal::Owned : MapWriterRenewal::Degraded;
    }

    std::string failure;
    // An established connection that dropped gets one immediate reconnect. A
    // failed reconnect or a busy lock waits for the next tick.
    bool retryable = state.connection != nullptr;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        try
        {
            if (state.connection == nullptr)
            {
                Reconnect(state);
            }
            else
            {
                ValidateWriter(state, false, 0);
            }
            return MapWriterRenewal::Owned;
        }
        catch (const DbWriterOwnershipError& error)
        {
            ShowErrorFmt("Map database writer fenced: {}", error.what());
            return MapWriterRenewal::Fenced;
        }
        catch (const DbWriterBusyError& busy)
        {
            failure = fmt::format("{}, held by {}", busy.what(), DescribeLockHolder(busy.holderConnectionId));
            break;
        }
        catch (const std::exception& error)
        {
            failure = error.what();
            if (!retryable)
            {
                break;
            }
            retryable = false;
        }
    }

    writerOwned_ = false;
    if (++failedRenewals_ >= kMapWriterMaxFailedRenewals)
    {
        FenceWriter(state);
        ShowErrorFmt("Map database writer fenced after {} consecutive failed validations: {}", failedRenewals_, failure);
        return MapWriterRenewal::Fenced;
    }
    ShowWarningFmt(
        "Map database writer validation failed ({} of {}): {}", failedRenewals_, kMapWriterMaxFailedRenewals, failure);
    return MapWriterRenewal::Degraded;
}

bool CachingDatabase::MapWriterOwned() const
{
    return writerOwned_.load();
}

bool CachingDatabase::MapWriterFenced() const
{
    return writerFenced_.load();
}

detail::ConnectionState& CachingDatabase::GetState()
{
    RequireWriterThread();
    detail::ConnectionState& state = tlsStates[instanceId_];
    if (state.connection == nullptr)
    {
        // Establishing this thread's first connection is fatal when it fails:
        // there is no prior connection to fall back on and no caller contract
        // for reporting it. The retry and probe paths in Execute() use
        // Reconnect() instead, so they see the throw and can
        // recover from an outage that arrives mid-flight.
        try
        {
            state.connection = CreateConnection();
        }
        catch (const std::exception& e)
        {
            if (writer_)
            {
                throw;
            }
            ShowCriticalFmt("Failed to connect to database, terminating server: {}", e.what());
            bahamut::common::ShutdownLog();
            std::terminate();
        }

        state.statements.clear();
        // A new connection proves ownership before any statement runs on it.
        ValidateWriter(state, false, 0);
    }

    return state;
}

std::unique_ptr<ResultSet> CachingDatabase::Execute(const std::string& rawQuery, const std::vector<BoundValue>& params)
{
    // Ordinary backends retain concurrent per-thread query execution. Only
    // ownership activation/release takes the exclusive configuration lock.
    const std::shared_lock lock(writerMutex_);
    try
    {
        RequireWriterThread();
    }
    catch (const DbWriterOwnershipError& error)
    {
        ShowErrorFmt("{}", error.what());
        detail::SetLastErrorNumber(0);
        return nullptr;
    }
    // Rejected queries are not connector errors. Clear any stale error number so
    // callers reading LastErrorNumber() after a nullptr are not misled.
    const ResultSetType queryType = detail::validateQueryLeadingKeyword(rawQuery);
    if (queryType == ResultSetType::Invalid)
    {
        ShowErrorFmt("Invalid query: {}", rawQuery);
        detail::SetLastErrorNumber(0);
        return nullptr;
    }

    if (!detail::validateQueryContent(rawQuery))
    {
        ShowErrorFmt("Invalid query content: {}", rawQuery);
        detail::SetLastErrorNumber(0);
        return nullptr;
    }

    const detail::StatementKind kind = detail::statementKind(rawQuery);

    detail::ConnectionState& state = tlsStates[instanceId_];

    if (state.transactionBroken)
    {
        if (kind != detail::StatementKind::TransactionRollback)
        {
            ShowErrorFmt("Rejecting query on broken transaction: {}", rawQuery);
            detail::SetLastErrorNumber(state.breakErrorNumber);
            return nullptr;
        }

        // The transaction is already gone on the server. On the replacement
        // connection this rollback is a harmless no-op.
        state.transactionBroken = false;
        state.inTransaction     = false;
        state.breakErrorNumber  = 0;
    }

    const auto operation = [&](detail::ConnectionState& connState) -> std::unique_ptr<ResultSet>
    {
        auto it = connState.statements.find(rawQuery);
        if (it == connState.statements.end())
        {
            it = connState.statements.emplace(rawQuery, connState.connection->Prepare(rawQuery)).first;
        }

        DebugSqlFmt("PreparedStmt: {}", rawQuery);

        const std::unique_ptr<PreparedStatement>& stmt = it->second;

        // NOTE: Everything is 1-indexed.
        int counter = 0;
        for (const BoundValue& param : params)
        {
            stmt->Bind(++counter, param);
        }

        const ScopeGuard queryTimer = makeQueryTimer(rawQuery);

        return (queryType == ResultSetType::Select) ? stmt->ExecuteQuery(rawQuery) : stmt->ExecuteUpdate(rawQuery);
    };

    // 64-bit so a maximal configured retry count can never wrap 1 + count
    // back down to zero attempts.
    const std::uint64_t attempts = 1 + static_cast<std::uint64_t>(QueryRetryCount());

    for (std::uint64_t i = 0; i < attempts; ++i)
    {
        try
        {
            if (i > 0)
            {
                ShowInfoFmt("Connection lost, re-establishing connection and retrying query (attempt {})", i);
                Reconnect(state);
            }
            else if (state.connection == nullptr)
            {
                static_cast<void>(GetState());
            }

            std::unique_ptr<ResultSet> result = operation(state);
            detail::SetLastErrorNumber(0);

            if (kind == detail::StatementKind::TransactionStart)
            {
                state.inTransaction = true;
            }
            else if (kind == detail::StatementKind::TransactionCommit || kind == detail::StatementKind::TransactionRollback)
            {
                state.inTransaction     = false;
                state.transactionBroken = false;
                state.breakErrorNumber  = 0;
            }

            return result;
        }
        catch (const std::exception& e)
        {
            if (dynamic_cast<const DbWriterUnavailableError*>(&e) != nullptr)
            {
                state.statements.clear();
                state.connection.reset();
                ShowErrorFmt("Map database writer validation deferred: {}", e.what());
                detail::SetLastErrorNumber(0);
                return nullptr;
            }
            if (dynamic_cast<const DbWriterOwnershipError*>(&e) != nullptr)
            {
                FenceWriter(state);
                ShowErrorFmt("Map database writer refused query: {}", e.what());
                detail::SetLastErrorNumber(0);
                return nullptr;
            }
            if ((state.connection == nullptr && i == 0) ||
                (state.connection != nullptr && !state.connection->IsConnectionError(e)))
            {
                ShowErrorFmt("Query Failed: {}", rawQuery);
                ShowErrorFmt("{}", e.what());
                detail::SetLastErrorNumber(ExtractErrnum(e));

                return nullptr;
            }

            const unsigned int errnum = ExtractErrnum(e);

            if (state.inTransaction)
            {
                // The transaction is dead on the server. Do not retry or
                // reconnect here. Every statement up to the matching
                // ROLLBACK is rejected by the broken-transaction gate above.
                state.transactionBroken = true;
                state.breakErrorNumber  = errnum;
                state.statements.clear();
                state.connection.reset();

                ShowErrorFmt("Connection lost mid-transaction, transaction abandoned: {}", rawQuery);
                detail::SetLastErrorNumber(errnum);

                return nullptr;
            }

            if (kind == detail::StatementKind::Read)
            {
                if (i + 1 == attempts)
                {
                    ShowCriticalFmt("Query failed after {} attempts: {}: {} (errno {})", attempts, rawQuery, e.what(), errnum);
                    detail::SetLastErrorNumber(errnum);
                    bahamut::common::ShutdownLog();
                    std::terminate();
                }

                continue;
            }

            // A write or transaction-control statement may have already
            // applied server-side before the connection dropped, so it must
            // never be re-run. Probe reachability instead of retrying it.
            const std::uint64_t probeAttempts = attempts - 1;
            bool                reconnected   = false;
            for (std::uint64_t probe = 0; probe < probeAttempts; ++probe)
            {
                try
                {
                    Reconnect(state);
                    reconnected = true;
                    break;
                }
                catch (const DbWriterOwnershipError& error)
                {
                    ShowErrorFmt("Map database writer refused reconnect: {}", error.what());
                    state.statements.clear();
                    state.connection.reset();
                    detail::SetLastErrorNumber(errnum);
                    return nullptr;
                }
                catch (const DbWriterUnavailableError& error)
                {
                    ShowErrorFmt("Map database writer validation deferred: {}", error.what());
                    state.statements.clear();
                    state.connection.reset();
                    detail::SetLastErrorNumber(errnum);
                    return nullptr;
                }
                catch (const std::exception&)
                {
                    // Retry connection setup within the configured attempt budget.
                }
            }

            if (reconnected)
            {
                ShowErrorFmt("Connection lost after write, outcome unknown, not retrying: {}", rawQuery);
                detail::SetLastErrorNumber(errnum);

                return nullptr;
            }

            ShowCriticalFmt("Query failed after {} attempts: {}: {} (errno {})", attempts, rawQuery, e.what(), errnum);
            detail::SetLastErrorNumber(errnum);
            bahamut::common::ShutdownLog();
            std::terminate();
        }
    }

    return nullptr;
}

std::string CachingDatabase::GetVersion()
{
    const std::shared_lock lock(writerMutex_);
    auto&                  state = GetState();
    return state.connection->Version();
}

std::string CachingDatabase::GetDriverVersion()
{
    const std::shared_lock lock(writerMutex_);
    auto&                  state = GetState();
    return state.connection->DriverVersion();
}

} // namespace bahamut::db
