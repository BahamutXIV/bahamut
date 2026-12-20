#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "db/binding.h"
#include "db/bound_value.h"
#include "db/database.h"
#include "fake_database.h"
#include "harness/require.h"

namespace
{

enum class TestEnum : std::int16_t
{
    Zero  = 0,
    Seven = 7,
};

struct TrivialBlob
{
    std::int32_t a;
    std::int32_t b;
};

TEST_CASE("Bound values lower each supported type to its variant alternative", "[common][binding]")
{
    TrivialBlob blob{ 11, 22 };

    const std::vector<bahamut::db::BoundValue> params = bahamut::db::detail::lowerBoundValues(
        static_cast<std::int8_t>(-1),
        static_cast<std::uint8_t>(1),
        static_cast<std::int16_t>(-2),
        static_cast<std::uint16_t>(2),
        static_cast<std::int32_t>(-3),
        static_cast<std::uint32_t>(3),
        static_cast<std::int64_t>(-4),
        static_cast<std::uint64_t>(4),
        true,
        1.5f,
        2.5,
        std::string("owned"),
        "literal",
        static_cast<std::size_t>(42),
        TestEnum::Seven,
        blob);

    BAHAMUT_REQUIRE(params.size() == 16, "lowerBoundValues should produce one param per argument, in order");

    BAHAMUT_REQUIRE((std::holds_alternative<std::int8_t>(params[0]) && std::get<std::int8_t>(params[0]) == -1), "int8_t should lower to the int8_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::uint8_t>(params[1]) && std::get<std::uint8_t>(params[1]) == 1), "uint8_t should lower to the uint8_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::int16_t>(params[2]) && std::get<std::int16_t>(params[2]) == -2), "int16_t should lower to the int16_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::uint16_t>(params[3]) && std::get<std::uint16_t>(params[3]) == 2), "uint16_t should lower to the uint16_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::int32_t>(params[4]) && std::get<std::int32_t>(params[4]) == -3), "int32_t should lower to the int32_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::uint32_t>(params[5]) && std::get<std::uint32_t>(params[5]) == 3), "uint32_t should lower to the uint32_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::int64_t>(params[6]) && std::get<std::int64_t>(params[6]) == -4), "int64_t should lower to the int64_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::uint64_t>(params[7]) && std::get<std::uint64_t>(params[7]) == 4), "uint64_t should lower to the uint64_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<bool>(params[8]) && std::get<bool>(params[8]) == true), "bool should lower to the bool alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<float>(params[9]) && std::get<float>(params[9]) == 1.5f), "float should lower to the float alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<double>(params[10]) && std::get<double>(params[10]) == 2.5), "double should lower to the double alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::string>(params[11]) && std::get<std::string>(params[11]) == "owned"), "std::string should lower to the string alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::string>(params[12]) && std::get<std::string>(params[12]) == "literal"), "const char* should lower to the string alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::uint64_t>(params[13]) && std::get<std::uint64_t>(params[13]) == 42), "size_t should lower to the uint64_t alternative");
    BAHAMUT_REQUIRE((std::holds_alternative<std::int16_t>(params[14]) && std::get<std::int16_t>(params[14]) == 7), "an enum should decay to its underlying type's alternative");

    BAHAMUT_REQUIRE(std::holds_alternative<std::shared_ptr<bahamut::db::BlobWrapper>>(params[15]), "a trivially-copyable struct should lower to the blob alternative");
    if (std::holds_alternative<std::shared_ptr<bahamut::db::BlobWrapper>>(params[15]))
    {
        const std::shared_ptr<bahamut::db::BlobWrapper>& wrapper = std::get<std::shared_ptr<bahamut::db::BlobWrapper>>(params[15]);
        BAHAMUT_REQUIRE(wrapper != nullptr, "the blob wrapper should not be null");
        BAHAMUT_REQUIRE(wrapper->size == sizeof(TrivialBlob), "the blob wrapper should carry the struct's exact size");
        BAHAMUT_REQUIRE(std::memcmp(wrapper->data.get(), &blob, sizeof(TrivialBlob)) == 0, "the blob wrapper should own a byte-exact copy of the struct");
    }
}

TEST_CASE("Prepared statement with too few params fails the arity check", "[common][binding]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "col" }, { bahamut::db::testing::Row{ static_cast<std::int64_t>(1) } });

    bool threw = false;
    try
    {
        (void)bahamut::db::PreparedStmt("SELECT col FROM t WHERE a = ? AND b = ?", static_cast<std::int32_t>(1));
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "binding fewer params than the query has placeholders should throw");
}

TEST_CASE("Prepared statement with too many params fails the arity check", "[common][binding]")
{
    bahamut::db::testing::ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "col" }, { bahamut::db::testing::Row{ static_cast<std::int64_t>(1) } });

    bool threw = false;
    try
    {
        (void)bahamut::db::PreparedStmt("SELECT col FROM t WHERE a = ?", static_cast<std::int32_t>(1), static_cast<std::int32_t>(2));
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "binding more params than the query has placeholders should throw");
}

} // namespace
