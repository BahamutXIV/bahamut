#pragma once

#include "db/bound_value.h"
#include "db/connection.h"
#include "db/database.h"
#include "db/prepared_statement.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace bahamut::db
{

namespace detail
{

// Per-(thread, backend) connection state: the live connection plus its
// prepared-statement cache.
struct ConnectionState
{
    std::unique_ptr<Connection>                                         connection;
    std::unordered_map<std::string, std::unique_ptr<PreparedStatement>> statements;

    // Transaction tracking: a mid-transaction connection loss must not be
    // silently reconnected and retried, since the transaction is gone on the
    // server and later statements would autocommit on the fresh connection.
    bool         inTransaction     = false;
    bool         transactionBroken = false;
    unsigned int breakErrorNumber  = 0;
};

} // namespace detail

class CachingDatabase : public Database
{
public:
    CachingDatabase();
    ~CachingDatabase() override;
    DbStatus                   AcquireMapWriter(const std::string& endpoint) override;
    void                       ReleaseMapWriter() override;
    MapWriterRenewal           RenewMapWriter() override;
    [[nodiscard]] bool         MapWriterOwned() const override;
    [[nodiscard]] bool         MapWriterFenced() const override;
    std::unique_ptr<ResultSet> Execute(const std::string& query, const std::vector<BoundValue>& params) override;

    std::string GetVersion() override;
    std::string GetDriverVersion() override;

protected:
    virtual std::unique_ptr<Connection> CreateConnection() = 0;

private:
    struct Writer
    {
        std::thread::id thread;
        std::string     endpoint;
        std::string     token;
        std::string     schema;
    };

    const std::uint64_t   instanceId_;
    std::shared_mutex     writerMutex_;
    std::optional<Writer> writer_;

    // Written by the owning thread, read by any thread through MapWriterOwned()
    // and MapWriterFenced().
    std::atomic<bool> writerOwned_{ false };
    std::atomic<bool> writerFenced_{ false };
    // Owning thread only: consecutive failed periodic validations.
    std::uint32_t failedRenewals_ = 0;

    void RequireWriterThread();
    // Checks ownership on a freshly opened connection. Runs on connect and
    // reconnect, never per statement.
    void ValidateWriter(detail::ConnectionState& state, bool initial, int lockWaitSeconds);
    void FenceWriter(detail::ConnectionState& state);
    void Reconnect(detail::ConnectionState& state);
    // The calling thread's connection state for this backend, connecting
    // lazily on first use.
    detail::ConnectionState& GetState();
};

} // namespace bahamut::db
