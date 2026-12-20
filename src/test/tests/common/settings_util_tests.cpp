#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "settings_util.h"

#include <optional>
#include <string_view>

namespace
{

TEST_CASE("Strict port parsing accepts a valid port", "[common][settings-util]")
{
    const std::optional<std::uint16_t> parsed = bahamut::common::ParseStrictPort("54992");
    BAHAMUT_REQUIRE(parsed.has_value(), "a valid port should parse");
    BAHAMUT_REQUIRE(*parsed == 54992, "the parsed value should match the input");
}

TEST_CASE("Strict port parsing rejects a non-numeric string", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("abc").has_value(), "non-numeric text should be rejected");
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("80abc").has_value(), "trailing garbage should be rejected");
}

TEST_CASE("Strict port parsing rejects a fractional value", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("80.5").has_value(), "a fractional value should be rejected");
}

TEST_CASE("Strict port parsing rejects zero", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("0").has_value(), "0 is outside the valid port range");
}

TEST_CASE("Strict port parsing rejects a value above the maximum", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("65536").has_value(), "65536 exceeds the valid port range");
}

TEST_CASE("Strict port parsing rejects a negative value", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictPort("-1").has_value(), "a negative value should be rejected");
}

TEST_CASE("Strict port parsing accepts the maximum valid port", "[common][settings-util]")
{
    const std::optional<std::uint16_t> parsed = bahamut::common::ParseStrictPort("65535");
    BAHAMUT_REQUIRE(parsed.has_value(), "65535 is the top of the valid port range");
    BAHAMUT_REQUIRE(*parsed == 65535, "the parsed value should match the input");
}

TEST_CASE("Strict uint32 parsing accepts a valid value", "[common][settings-util]")
{
    const std::optional<std::uint32_t> parsed = bahamut::common::ParseStrictUint32("12345");
    BAHAMUT_REQUIRE(parsed.has_value(), "a valid unsigned integer should parse");
    BAHAMUT_REQUIRE(*parsed == 12345, "the parsed value should match the input");
}

TEST_CASE("Strict uint32 parsing accepts zero", "[common][settings-util]")
{
    const std::optional<std::uint32_t> parsed = bahamut::common::ParseStrictUint32("0");
    BAHAMUT_REQUIRE(parsed.has_value(), "0 should parse as a valid unsigned integer");
    BAHAMUT_REQUIRE(*parsed == 0, "the parsed value should be 0");
}

TEST_CASE("Strict uint32 parsing rejects an empty string", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictUint32("").has_value(), "an empty string should be rejected");
}

TEST_CASE("Strict uint32 parsing rejects trailing junk", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictUint32("80abc").has_value(), "trailing garbage should be rejected");
}

TEST_CASE("Strict uint32 parsing rejects an overflow", "[common][settings-util]")
{
    BAHAMUT_REQUIRE(!bahamut::common::ParseStrictUint32("4294967296").has_value(), "one past UINT32_MAX should be rejected");
}

} // namespace
