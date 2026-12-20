#include "db/database.h"

#include "db/libmariadb/libmariadb_database.h"

namespace bahamut::db
{
namespace
{

Database* gActiveDatabase = nullptr;

} // namespace

Database& GetDatabase()
{
    if (gActiveDatabase == nullptr)
    {
        static LibMariaDbDatabase defaultDatabase;
        gActiveDatabase = &defaultDatabase;
    }

    return *gActiveDatabase;
}

Database* OverrideDatabase()
{
    return gActiveDatabase;
}

void SetDatabase(Database* database)
{
    gActiveDatabase = database;
}

} // namespace bahamut::db
