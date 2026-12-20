#include "db/libmariadb/libmariadb_database.h"

#include "db/libmariadb/libmariadb_connection.h"

namespace bahamut::db
{

DbStatus LibMariaDbDatabase::AcquireMapWriter(const std::string& endpoint)
{
    detail::EnsureThreadInitialized();
    return CachingDatabase::AcquireMapWriter(endpoint);
}

MapWriterRenewal LibMariaDbDatabase::RenewMapWriter()
{
    detail::EnsureThreadInitialized();
    return CachingDatabase::RenewMapWriter();
}

// Every public entry arms the connector's per-thread guard before the base
// layer first touches its thread_local connection map: reverse-order
// destruction then runs mysql_thread_end only after every connection on the
// thread has closed.
std::unique_ptr<ResultSet> LibMariaDbDatabase::Execute(const std::string& query, const std::vector<BoundValue>& params)
{
    detail::EnsureThreadInitialized();
    return CachingDatabase::Execute(query, params);
}

std::string LibMariaDbDatabase::GetVersion()
{
    detail::EnsureThreadInitialized();
    return CachingDatabase::GetVersion();
}

std::string LibMariaDbDatabase::GetDriverVersion()
{
    detail::EnsureThreadInitialized();
    return CachingDatabase::GetDriverVersion();
}

std::unique_ptr<Connection> LibMariaDbDatabase::CreateConnection()
{
    return LibMariaDbConnection::Connect();
}

} // namespace bahamut::db
