#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

#include <httplib.h>

#include "auth/api_error.h"
#include "harness/require.h"

namespace
{

TEST_CASE("Every API error code maps to its contract wire string", "[auth][api-error]")
{
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::ValidationError) == "validation_error", "ValidationError must serialize to validation_error");
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::UsernameTaken) == "username_taken", "UsernameTaken must serialize to username_taken");
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::InvalidCredentials) == "invalid_credentials", "InvalidCredentials must serialize to invalid_credentials");
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::Forbidden) == "forbidden", "Forbidden must serialize to forbidden");
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::RateLimited) == "rate_limited", "RateLimited must serialize to rate_limited");
    BAHAMUT_REQUIRE(bahamut::auth::ErrorCodeToWire(bahamut::auth::ErrorCode::ServerError) == "server_error", "ServerError must serialize to server_error");
}

TEST_CASE("Error envelope builds the contract shape", "[auth][api-error]")
{
    httplib::Response response;
    bahamut::auth::WriteErrorEnvelope(
        response,
        bahamut::auth::ErrorCode::UsernameTaken,
        "Username is already registered.",
        409);

    const std::string expected =
        "{\"error\":{\"code\":\"username_taken\",\"message\":\"Username is already registered.\"}}";

    BAHAMUT_REQUIRE(response.status == 409, "WriteErrorEnvelope should set the HTTP status");
    BAHAMUT_REQUIRE(response.body == expected, "WriteErrorEnvelope should build the contract-locked error envelope");
    BAHAMUT_REQUIRE(response.get_header_value("Content-Type").find("application/json") != std::string::npos, "WriteErrorEnvelope should advertise application/json");
}

TEST_CASE("Error envelope matches the contract fixture verbatim", "[auth][api-error]")
{
    httplib::Response response;
    bahamut::auth::WriteErrorEnvelope(
        response,
        bahamut::auth::ErrorCode::UsernameTaken,
        "Username is already registered.",
        409);

    const std::string contractFixture =
        "{\"error\":{\"code\":\"username_taken\",\"message\":\"Username is already registered.\"}}";

    BAHAMUT_REQUIRE(response.body == contractFixture, "envelope body should match the locked launcher-side fixture verbatim");
}

TEST_CASE("Error envelope escapes backslashes and quotes in the message", "[auth][api-error]")
{
    httplib::Response response;
    bahamut::auth::WriteErrorEnvelope(
        response,
        bahamut::auth::ErrorCode::ValidationError,
        std::string("bad \"quote\" and \\ slash"),
        400);

    const std::string expected =
        "{\"error\":{\"code\":\"validation_error\",\"message\":\"bad \\\"quote\\\" and \\\\ slash\"}}";

    BAHAMUT_REQUIRE(response.body == expected, "WriteErrorEnvelope should escape backslashes and quotes in the message");
}

TEST_CASE("Error envelope sets Retry-After when provided", "[auth][api-error]")
{
    httplib::Response response;
    bahamut::auth::WriteErrorEnvelope(
        response,
        bahamut::auth::ErrorCode::RateLimited,
        "Slow down.",
        429,
        "60");

    BAHAMUT_REQUIRE(response.status == 429, "rate limit should set 429");
    BAHAMUT_REQUIRE(response.get_header_value("Retry-After") == "60", "rate limit should include Retry-After header");
}

TEST_CASE("Error envelope omits Retry-After by default", "[auth][api-error]")
{
    httplib::Response response;
    bahamut::auth::WriteErrorEnvelope(
        response,
        bahamut::auth::ErrorCode::ValidationError,
        "missing field",
        400);

    BAHAMUT_REQUIRE(response.get_header_value("Retry-After").empty(), "non-rate-limit envelopes should not set Retry-After");
}

} // namespace
