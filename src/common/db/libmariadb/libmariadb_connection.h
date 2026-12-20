#pragma once

#include "db/libmariadb/libmariadb_include.h"

#include "db/connection.h"

#include <memory>
#include <string>

namespace bahamut::db
{

namespace detail
{

// First call on a thread runs mysql_thread_init and arms a thread_local guard
// whose destructor runs mysql_thread_end at thread exit. Must run before any
// other db thread_local is first touched on the thread, so reverse-order
// destruction tears the connector down after every connection has closed.
void EnsureThreadInitialized();

} // namespace detail

class LibMariaDbConnection final : public Connection
{
public:
    explicit LibMariaDbConnection(MYSQL* connection);
    ~LibMariaDbConnection() override;

    LibMariaDbConnection(const LibMariaDbConnection&)            = delete;
    LibMariaDbConnection& operator=(const LibMariaDbConnection&) = delete;

    std::unique_ptr<PreparedStatement> Prepare(const std::string& query) override;
    std::string                        Version() override;
    std::string                        DriverVersion() override;
    bool                               IsConnectionError(const std::exception& e) const override;
    std::string                        RequireMapWriter(const MapWriterClaim& claim) override;

    static std::unique_ptr<Connection> Connect();

private:
    MYSQL* connection_;
};

} // namespace bahamut::db
