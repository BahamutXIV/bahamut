#include <catch2/catch_test_macros.hpp>

#include "actor/character_state.h"
#include "data/enums/job_stone.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace
{

struct ExpectedStone
{
    bahamut::JobStone stone;
    std::uint32_t     itemId;
    std::uint8_t      jobId;
    std::uint8_t      classId;
    std::uint32_t     unlockQuestId;
    std::uint32_t     iconId;
};

// Retail pairs and icons: xivl-decomp:docs/script/equipment-soulstones.md#important-item-backing
// Quest IDs preserve CharacterJobPolicy's existing server policy.
constexpr std::array<ExpectedStone, 7> kExpectedStones = { {
    { bahamut::JobStone::Paladin, 2000201, 16, 3, 111281, 61680 },
    { bahamut::JobStone::Monk, 2000202, 15, 2, 111221, 61681 },
    { bahamut::JobStone::Warrior, 2000203, 17, 4, 111201, 61682 },
    { bahamut::JobStone::Dragoon, 2000204, 19, 8, 111321, 61683 },
    { bahamut::JobStone::Bard, 2000205, 18, 7, 111301, 61684 },
    { bahamut::JobStone::WhiteMage, 2000206, 27, 23, 111241, 61685 },
    { bahamut::JobStone::BlackMage, 2000207, 26, 22, 111261, 61686 },
} };

std::vector<std::string> SplitSeedValues(std::string_view values)
{
    std::vector<std::string> fields;
    bool                     quoted = false;
    std::size_t              start  = 0;
    for (std::size_t at = 0; at <= values.size(); ++at)
    {
        if (at < values.size() && values[at] == '\'')
        {
            quoted = !quoted;
        }
        if (at == values.size() || (!quoted && values[at] == ','))
        {
            const std::string field(values.substr(start, at - start));
            const auto        first = field.find_first_not_of(' ');
            fields.push_back(first == std::string::npos ? std::string{} : field.substr(first));
            start = at + 1;
        }
    }
    return fields;
}

} // namespace

TEST_CASE("Job stone records match the retail stone mappings", "[common][job-stones]")
{
    INFO("Seven retail stone identities must retain their class/job pairings");
    REQUIRE(bahamut::kJobStoneRecords.size() == kExpectedStones.size());
    for (const ExpectedStone& expected : kExpectedStones)
    {
        INFO("stone item " << expected.itemId);
        REQUIRE(static_cast<std::uint32_t>(expected.stone) == expected.itemId);
        const auto* row = bahamut::FindJobStoneRecord(expected.stone);
        REQUIRE(row != nullptr);
        REQUIRE(row->jobId == expected.jobId);
        REQUIRE(row->classId == expected.classId);
        REQUIRE(row->iconId == expected.iconId);

        const auto* policy = bahamut::map::FindCharacterJobPolicy(bahamut::ClassIdFromValue(expected.classId));
        REQUIRE(policy != nullptr);
        REQUIRE(bahamut::ClassIdValue<std::uint8_t>(policy->jobId) == expected.jobId);
        REQUIRE(policy->soulItemId == expected.itemId);
        REQUIRE(policy->unlockQuestId == expected.unlockQuestId);
    }
    INFO("Job acquisition walks the policies in this class order");
    constexpr std::array<std::uint8_t, 7> kPolicyClassOrder{ 2, 3, 4, 7, 8, 22, 23 };
    for (std::size_t index = 0; index < kPolicyClassOrder.size(); ++index)
    {
        INFO("policy index " << index);
        REQUIRE(bahamut::ClassIdValue<std::uint8_t>(bahamut::map::kCharacterJobPolicies[index].classId) == kPolicyClassOrder[index]);
    }
    INFO("Each class and each job belongs to exactly one stone");
    for (std::size_t first = 0; first < bahamut::kJobStoneRecords.size(); ++first)
    {
        for (std::size_t second = first + 1; second < bahamut::kJobStoneRecords.size(); ++second)
        {
            REQUIRE(bahamut::kJobStoneRecords[first].classId != bahamut::kJobStoneRecords[second].classId);
            REQUIRE(bahamut::kJobStoneRecords[first].jobId != bahamut::kJobStoneRecords[second].jobId);
        }
    }
}

TEST_CASE("Job stone lookups return null for unmapped stones", "[common][job-stones]")
{
    INFO("Zero is no active job and is not a stone");
    REQUIRE(bahamut::FindJobStoneRecord(static_cast<bahamut::JobStone>(0)) == nullptr);
    INFO("A regular item has no record");
    REQUIRE(bahamut::FindJobStoneRecord(static_cast<bahamut::JobStone>(1000001)) == nullptr);
}

TEST_CASE("Job stone catalog matches the item seed", "[common][job-stones]")
{
    INFO("Read the authored item seed from the repository root without a database");
    std::ifstream input("sql/item.sql");
    REQUIRE(input.is_open());
    const std::string sql{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };

    const auto schemaStart = sql.find("CREATE TABLE IF NOT EXISTS `item` (");
    const auto schemaEnd   = sql.find(") ENGINE=", schemaStart);
    REQUIRE(schemaStart != std::string::npos);
    REQUIRE(schemaEnd != std::string::npos);
    const std::string        schema = sql.substr(schemaStart, schemaEnd - schemaStart);
    const std::regex         columnPattern(R"sql(\n  `([^`]+)` )sql");
    std::vector<std::string> columns;
    for (std::sregex_iterator it(schema.begin(), schema.end(), columnPattern), end; it != end; ++it)
    {
        columns.push_back((*it)[1].str());
    }
    const auto column = [&columns](std::string_view name)
    {
        for (std::size_t index = 0; index < columns.size(); ++index)
        {
            if (columns[index] == name)
            {
                return index;
            }
        }
        return columns.size();
    };
    for (const std::string_view name : { "item_id", "category", "max_stack", "icon" })
    {
        INFO("required seed column " << name);
        REQUIRE(column(name) < columns.size());
    }

    for (const ExpectedStone& expected : kExpectedStones)
    {
        INFO("stone item " << expected.itemId);
        const std::string prefix = "INSERT INTO item VALUES (" + std::to_string(expected.itemId) + ",";
        const auto        start  = sql.find(prefix);
        REQUIRE(start != std::string::npos);
        REQUIRE(sql.find(prefix, start + prefix.size()) == std::string::npos);
        const auto valuesStart = start + std::string_view("INSERT INTO item VALUES (").size();
        const auto valuesEnd   = sql.find(");", valuesStart);
        REQUIRE(valuesEnd != std::string::npos);
        const auto fields = SplitSeedValues(std::string_view(sql).substr(valuesStart, valuesEnd - valuesStart));
        REQUIRE(fields.size() == columns.size());

        const auto* row = bahamut::FindJobStoneRecord(expected.stone);
        REQUIRE(row != nullptr);
        REQUIRE(fields[column("item_id")] == std::to_string(static_cast<std::uint32_t>(row->id)));
        REQUIRE(fields[column("category")].starts_with("'Important/"));
        REQUIRE(fields[column("max_stack")] == "1");
        REQUIRE(fields[column("icon")] == std::to_string(row->iconId));
    }
}
