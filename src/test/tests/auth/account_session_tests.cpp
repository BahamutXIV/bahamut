#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include "auth/account_session.h"
#include "common/db/fake_database.h"
#include "harness/require.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

class FixedSessionIdGenerator final : public bahamut::auth::ISessionIdGenerator
{
public:
    explicit FixedSessionIdGenerator(std::string value)
    : value_(std::move(value))
    {
    }

    std::string Generate() override
    {
        calls += 1;
        return value_;
    }

    std::size_t calls = 0;

private:
    std::string value_;
};

std::string MakeFiftySixCharHex()
{
    std::string value;
    value.reserve(56);
    for (std::size_t index = 0; index < 56; ++index)
    {
        value.push_back("0123456789abcdef"[index % 16]);
    }
    return value;
}

TEST_CASE("Account session create inserts the session and returns its id", "[auth][account-session]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);

    std::string             expectedId = MakeFiftySixCharHex();
    FixedSessionIdGenerator generator(expectedId);

    bahamut::auth::AccountSessionCreateResult result =
        bahamut::auth::CreateAccountSession(generator, 42, std::chrono::seconds(3600));

    BAHAMUT_REQUIRE(result.Succeeded(), "create should succeed");
    BAHAMUT_REQUIRE(result.sessionId == expectedId, "create should return the generated session id");
    BAHAMUT_REQUIRE(result.sessionId.size() == bahamut::auth::kAccountSessionIdLength, "session id should be 56 hex characters");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "create should run one insert");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kInsertAccountSessionSql, "create should use the insert sql");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.size() == 3, "create should bind session id, account id, ttl");
    BAHAMUT_REQUIRE(generator.calls == 1, "create should call the generator once");
}

TEST_CASE("Account session create reports an unavailable random source", "[auth][account-session]")
{
    ScopedFakeDatabase      fake;
    FixedSessionIdGenerator generator("");

    bahamut::auth::AccountSessionCreateResult result =
        bahamut::auth::CreateAccountSession(generator, 42, std::chrono::seconds(3600));

    BAHAMUT_REQUIRE(!result.Succeeded(), "create should not succeed when generator returns empty");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountSessionQueryError::RandomSourceUnavailable, "create should report random source unavailable");
    BAHAMUT_REQUIRE(fake.db.calls.empty(), "create should not insert when no session id is available");
}

TEST_CASE("Account session create reports a query failure", "[auth][account-session]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);
    FixedSessionIdGenerator generator(MakeFiftySixCharHex());

    bahamut::auth::AccountSessionCreateResult result =
        bahamut::auth::CreateAccountSession(generator, 42, std::chrono::seconds(3600));

    BAHAMUT_REQUIRE(!result.Succeeded(), "create should not succeed on insert failure");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountSessionQueryError::QueryFailed, "create should report query failed");
    BAHAMUT_REQUIRE(result.sessionId.empty(), "create should not return a session id on failure");
}

TEST_CASE("Account session lookup maps the account id row", "[auth][account-session]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, { Row{ static_cast<std::int64_t>(42) } });

    bahamut::auth::AccountSessionLookupResult result = bahamut::auth::LookupAccountIdFromSession("session-token");

    BAHAMUT_REQUIRE(result.Succeeded(), "lookup should succeed");
    BAHAMUT_REQUIRE(result.accountId == 42, "lookup should return account id");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "lookup should run one query");
    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::auth::kSelectAccountIdFromSessionSql, "lookup should use select sql");
    BAHAMUT_REQUIRE(fake.db.calls[0].params.size() == 1, "lookup should bind session id");
}

TEST_CASE("Account session lookup reports not found for a missing row", "[auth][account-session]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "account_id" }, {});

    bahamut::auth::AccountSessionLookupResult result = bahamut::auth::LookupAccountIdFromSession("missing-session");

    BAHAMUT_REQUIRE(!result.Succeeded(), "lookup should not succeed when row is missing");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountSessionQueryError::NotFound, "lookup should report not found");
}

TEST_CASE("Account session lookup reports a query failure", "[auth][account-session]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(2013);

    bahamut::auth::AccountSessionLookupResult result = bahamut::auth::LookupAccountIdFromSession("session-token");

    BAHAMUT_REQUIRE(!result.Succeeded(), "lookup should not succeed on query failure");
    BAHAMUT_REQUIRE(result.error == bahamut::auth::AccountSessionQueryError::QueryFailed, "lookup should report query failed");
}

} // namespace
