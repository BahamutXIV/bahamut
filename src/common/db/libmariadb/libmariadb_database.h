#pragma once

#include "db/caching_database.h"

namespace bahamut::db
{

class LibMariaDbDatabase final : public CachingDatabase
{
public:
    DbStatus                   AcquireMapWriter(const std::string& endpoint) override;
    MapWriterRenewal           RenewMapWriter() override;
    std::unique_ptr<ResultSet> Execute(const std::string& query, const std::vector<BoundValue>& params) override;

    std::string GetVersion() override;
    std::string GetDriverVersion() override;

protected:
    std::unique_ptr<Connection> CreateConnection() override;
};

} // namespace bahamut::db
