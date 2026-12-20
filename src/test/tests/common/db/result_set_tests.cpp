#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "db/result_set.h"
#include "fake_database.h"
#include "harness/require.h"

namespace
{

class ExposedInMemoryResultSet : public bahamut::db::testing::InMemoryResultSet
{
public:
    using InMemoryResultSet::InMemoryResultSet;
    using InMemoryResultSet::RawGetInt32;
    using InMemoryResultSet::RawGetUInt8;
};

struct FakeCell
{
    bool         isNull = false;
    std::int64_t number = 0;
    double       real   = 0.0;
    std::string  text;
    std::string  blob;
};

FakeCell NumberCell(std::int64_t value)
{
    FakeCell cell;
    cell.number = value;
    return cell;
}

FakeCell RealCell(double value)
{
    FakeCell cell;
    cell.real = value;
    return cell;
}

FakeCell TextCell(std::string value)
{
    FakeCell cell;
    cell.text = std::move(value);
    return cell;
}

FakeCell BlobCell(std::string bytes)
{
    FakeCell cell;
    cell.blob = std::move(bytes);
    return cell;
}

FakeCell NullCell()
{
    FakeCell cell;
    cell.isNull = true;
    return cell;
}

class FakeResultSet : public bahamut::db::ResultSet
{
public:
    using Row = std::unordered_map<std::string, FakeCell>;

    FakeResultSet(
        std::string                query,
        bahamut::db::ResultSetType type,
        std::vector<std::string>   columnOrder,
        std::vector<Row>           rows,
        std::size_t                rowsAffected = 0)
    : ResultSet(std::move(query), type, rowsAffected)
    , columnOrder_(std::move(columnOrder))
    , rows_(std::move(rows))
    {
    }

protected:
    bool RawNext() override
    {
        ++cursor_;
        return cursor_ >= 0 && static_cast<std::size_t>(cursor_) < rows_.size();
    }

    std::size_t RawRowsCount() const override
    {
        return rows_.size();
    }

    std::size_t RawColumnCount() const override
    {
        return columnOrder_.size();
    }

    bool RawIsNull(const std::string& key) const override
    {
        return CellAt(key).isNull;
    }

    std::string RawColumnLabel(std::uint32_t index) const override
    {
        return columnOrder_.at(index - 1);
    }

    std::int64_t RawGetInt64(const std::string& key) const override
    {
        return CellAt(key).number;
    }

    std::uint64_t RawGetUInt64(const std::string& key) const override
    {
        return static_cast<std::uint64_t>(CellAt(key).number);
    }

    std::int32_t RawGetInt32(const std::string& key) const override
    {
        return static_cast<std::int32_t>(CellAt(key).number);
    }

    std::uint32_t RawGetUInt32(const std::string& key) const override
    {
        return static_cast<std::uint32_t>(CellAt(key).number);
    }

    std::int16_t RawGetInt16(const std::string& key) const override
    {
        return static_cast<std::int16_t>(CellAt(key).number);
    }

    std::uint16_t RawGetUInt16(const std::string& key) const override
    {
        return static_cast<std::uint16_t>(CellAt(key).number);
    }

    std::int8_t RawGetInt8(const std::string& key) const override
    {
        return static_cast<std::int8_t>(CellAt(key).number);
    }

    std::uint8_t RawGetUInt8(const std::string& key) const override
    {
        return static_cast<std::uint8_t>(CellAt(key).number);
    }

    bool RawGetBool(const std::string& key) const override
    {
        return CellAt(key).number != 0;
    }

    float RawGetFloat(const std::string& key) const override
    {
        return static_cast<float>(CellAt(key).real);
    }

    double RawGetDouble(const std::string& key) const override
    {
        return CellAt(key).real;
    }

    std::string RawGetString(const std::string& key) const override
    {
        return CellAt(key).text;
    }

    std::string RawGetBlobBytes(const std::string& key) const override
    {
        return CellAt(key).blob;
    }

private:
    const FakeCell& CellAt(const std::string& key) const
    {
        static const FakeCell kMissing{};
        if (cursor_ < 0 || static_cast<std::size_t>(cursor_) >= rows_.size())
        {
            return kMissing;
        }

        const Row& row = rows_[static_cast<std::size_t>(cursor_)];
        const auto it  = row.find(key);
        return it != row.end() ? it->second : kMissing;
    }

    std::vector<std::string> columnOrder_;
    std::vector<Row>         rows_;
    std::ptrdiff_t           cursor_ = -1;
};

enum class TestColor : std::int32_t
{
    Red  = 0,
    Blue = 5,
};

struct TrivialPair
{
    std::int32_t a;
    std::int32_t b;
};

TEST_CASE("Result set typed get reads by name and by index", "[common][result-set]")
{
    FakeResultSet rset(
        "SELECT intcol, strcol",
        bahamut::db::ResultSetType::Select,
        { "intcol", "strcol" },
        { { { "intcol", NumberCell(123) }, { "strcol", TextCell("hello") } } });

    BAHAMUT_REQUIRE(rset.Next(), "the single scripted row should be reachable");
    BAHAMUT_REQUIRE(rset.Get<std::int32_t>("intcol") == 123, "get<int32_t> by name should read the scripted value");
    BAHAMUT_REQUIRE(rset.Get<std::string>(1) == "hello", "get<string> by 0-index should read the second column");
    BAHAMUT_REQUIRE(!rset.Next(), "there should be exactly one row");
}

TEST_CASE("Result set enum extraction decodes through the underlying type", "[common][result-set]")
{
    FakeResultSet rset(
        "SELECT colorcol",
        bahamut::db::ResultSetType::Select,
        { "colorcol" },
        { { { "colorcol", NumberCell(5) } } });

    rset.Next();
    BAHAMUT_REQUIRE(rset.Get<TestColor>("colorcol") == TestColor::Blue, "get<enum> should decode through the underlying int accessor");
}

TEST_CASE("Result set returns the default for a null column", "[common][result-set]")
{
    FakeResultSet rset(
        "SELECT nullcol",
        bahamut::db::ResultSetType::Select,
        { "nullcol" },
        { { { "nullcol", NullCell() } } });

    rset.Next();

    BAHAMUT_REQUIRE(rset.Get<std::int32_t>("nullcol") == 0, "get on a null column should return the default value");
    BAHAMUT_REQUIRE(rset.GetOrDefault<std::int32_t>("nullcol", 99) == 99, "GetOrDefault on a null column should return the fallback");
}

TEST_CASE("Result set guards reject the wrong result set type", "[common][result-set]")
{
    FakeResultSet updateRset(
        "UPDATE foo SET a = 1",
        bahamut::db::ResultSetType::Update,
        {},
        {},
        3);
    FakeResultSet selectRset(
        "SELECT a FROM foo",
        bahamut::db::ResultSetType::Select,
        { "a" },
        { { { "a", NumberCell(1) } } });

    BAHAMUT_REQUIRE(updateRset.Get<std::int32_t>("anything") == 0, "get on an Update result set should return the default value");
    BAHAMUT_REQUIRE(selectRset.RowsAffected() == 0, "RowsAffected on a Select result set should return 0");
}

TEST_CASE("Result set blob extraction zero-initializes and copies a partial prefix", "[common][result-set]")
{
    TrivialPair source{ 77, 0 };
    std::string partialBytes(reinterpret_cast<const char*>(&source), sizeof(std::int32_t));

    FakeResultSet rset(
        "SELECT blobcol",
        bahamut::db::ResultSetType::Select,
        { "blobcol" },
        { { { "blobcol", BlobCell(partialBytes) } } });

    rset.Next();
    const TrivialPair extracted = rset.Get<TrivialPair>("blobcol");

    BAHAMUT_REQUIRE(extracted.a == 77, "the copied prefix bytes should populate the first field");
    BAHAMUT_REQUIRE(extracted.b == 0, "the missing suffix bytes should leave the second field zero-initialized");

    TrivialPair dirtied{ -1, -1 };
    bahamut::db::extractFromBlob(&rset, "blobcol", dirtied);
    BAHAMUT_REQUIRE(dirtied.a == 77, "direct extraction should copy the prefix bytes over dirtied memory");
    BAHAMUT_REQUIRE(dirtied.b == 0, "direct extraction should zero the field the blob bytes do not cover");
}

TEST_CASE("Result set blob bytes preserve embedded NULs", "[common][result-set]")
{
    const std::string bytesWithEmbeddedNull("\x01\x00\x02\x00", 4);

    FakeResultSet rset(
        "SELECT blobcol",
        bahamut::db::ResultSetType::Select,
        { "blobcol" },
        { { { "blobcol", BlobCell(bytesWithEmbeddedNull) } } });

    rset.Next();
    const std::string bytes = rset.GetBlobBytes("blobcol");

    BAHAMUT_REQUIRE(bytes.size() == 4, "GetBlobBytes should preserve the full length despite an embedded null");
    BAHAMUT_REQUIRE(bytes == bytesWithEmbeddedNull, "GetBlobBytes should return the exact scripted bytes");
}

TEST_CASE("Result set throws for an absent column name", "[common][result-set]")
{
    using bahamut::db::testing::InMemoryResultSet;
    using bahamut::db::testing::Row;

    InMemoryResultSet rset(
        "SELECT intcol",
        { "intcol" },
        { Row{ static_cast<std::int64_t>(5) } });
    rset.Next();

    bool threw = false;
    try
    {
        (void)rset.Get<std::int32_t>("typo_dcol");
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "get<T> on an absent column name should throw std::runtime_error");
}

TEST_CASE("Result set returns the default for a present NULL column", "[common][result-set]")
{
    using bahamut::db::testing::Cell;
    using bahamut::db::testing::InMemoryResultSet;
    using bahamut::db::testing::Row;

    InMemoryResultSet rset(
        "SELECT nullcol",
        { "nullcol" },
        { Row{ Cell{} } });
    rset.Next();

    BAHAMUT_REQUIRE(rset.Get<std::int32_t>("nullcol") == 0, "get<T> on a present NULL column should still return T{} (not throw)");
}

TEST_CASE("Result set extraction throws for a malformed numeric string", "[common][result-set]")
{
    using bahamut::db::testing::Row;

    ExposedInMemoryResultSet rset(
        "SELECT valcol",
        { "valcol" },
        { Row{ std::string("12x") } });
    rset.Next();

    bool threw = false;
    try
    {
        (void)rset.RawGetInt32("valcol");
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "\"12x\" should throw instead of parsing as 12");
}

TEST_CASE("Result set extraction throws for an out-of-range narrowing", "[common][result-set]")
{
    using bahamut::db::testing::Row;

    ExposedInMemoryResultSet rset(
        "SELECT valcol",
        { "valcol" },
        { Row{ static_cast<std::int64_t>(300) } });
    rset.Next();

    bool threw = false;
    try
    {
        (void)rset.RawGetUInt8("valcol");
    }
    catch (const std::runtime_error&)
    {
        threw = true;
    }

    BAHAMUT_REQUIRE(threw, "300 narrowed into uint8_t should throw instead of wrapping to 44");
}

TEST_CASE("Result set public get returns the default for a malformed numeric value", "[common][result-set]")
{
    using bahamut::db::testing::InMemoryResultSet;
    using bahamut::db::testing::Row;

    InMemoryResultSet rset(
        "SELECT valcol",
        { "valcol" },
        { Row{ std::string("12x") } });
    rset.Next();

    BAHAMUT_REQUIRE(rset.Get<std::int32_t>("valcol") == 0, "get<T> should contain a malformed numeric value to T{} rather than throw out");
}

TEST_CASE("Result set extraction accepts a well-formed in-range value", "[common][result-set]")
{
    using bahamut::db::testing::Row;

    ExposedInMemoryResultSet rset(
        "SELECT valcol",
        { "valcol" },
        { Row{ std::string("200") } });
    rset.Next();

    BAHAMUT_REQUIRE(rset.RawGetUInt8("valcol") == 200, "a well-formed in-range value should still extract correctly");
}

} // namespace
