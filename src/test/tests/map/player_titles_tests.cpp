#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "player_titles.h"

namespace
{

using bahamut::PlayerTitle;
using bahamut::map::FindPlayerTitle;
using bahamut::map::kPlayerTitles;
using bahamut::map::PlayerTitleForAchievement;

TEST_CASE("Player title catalog matches the sheet counts and digest", "[map][player-titles]")
{
    INFO("Nonzero links from achievement column 3 joined to xtx_title English columns 3-5");
    REQUIRE(kPlayerTitles.size() == 105);

    std::size_t   links      = 0;
    std::uint32_t previousId = 0;
    std::string   canonical;
    for (const auto& entry : kPlayerTitles)
    {
        const auto id = static_cast<std::uint32_t>(entry.id);
        INFO("title ID " << id);
        REQUIRE(id > previousId);
        previousId = id;
        for (const auto achievementId : entry.achievementIds)
        {
            if (achievementId != 0)
            {
                ++links;
            }
        }
        canonical += std::to_string(id) + "|" + std::to_string(entry.achievementIds[0]) + "|" +
                     std::to_string(entry.achievementIds[1]) + "|" + std::string(entry.englishText) + "|" +
                     std::string(entry.englishAlternateText) + "|" + (entry.englishFlag ? "true\n" : "false\n");
    }
    REQUIRE(links == 208);

    // FNV-1a over the pinned CSV join, sorted by title ID, with LF-terminated rows.
    // Zero pads the second achievement ID for the two single-link titles.
    // After a sheet change, recompute it from the new join in the same row format.
    std::uint32_t digest = 2166136261U;
    for (const char byte : canonical)
    {
        digest = (digest ^ static_cast<unsigned char>(byte)) * 16777619U;
    }
    REQUIRE(digest == 523867307U);
}

TEST_CASE("Player title achievement links map achievement ids to titles", "[map][player-titles]")
{
    INFO("Sheet links preserve distinct title IDs and both achievement rows without implying admission");
    REQUIRE(static_cast<std::uint32_t>(PlayerTitleForAchievement(197)) == 200);
    REQUIRE(static_cast<std::uint32_t>(PlayerTitleForAchievement(198)) == 201);
    REQUIRE(PlayerTitleForAchievement(106) == PlayerTitle::TheExterminator);

    INFO("Single-link rows and absent links must not match the zero padding");
    REQUIRE(static_cast<std::uint32_t>(PlayerTitleForAchievement(997)) == 700);
    REQUIRE(PlayerTitleForAchievement(0) == PlayerTitle::None);
    REQUIRE(PlayerTitleForAchievement(101) == PlayerTitle::None);
    REQUIRE(PlayerTitleForAchievement(0xFFFFFFFFU) == PlayerTitle::None);
}

TEST_CASE("Player title English text resolves and unknown ids return no title", "[map][player-titles]")
{
    INFO("English sheet strings and the locale Boolean are retained verbatim");
    const auto* exterminator = FindPlayerTitle(200);
    REQUIRE(exterminator != nullptr);
    REQUIRE(exterminator->id == PlayerTitle::TheExterminator);
    REQUIRE(exterminator->englishText == "the Exterminator");
    REQUIRE(exterminator->englishAlternateText == "the Exterminator");
    REQUIRE_FALSE(exterminator->englishFlag);
    REQUIRE(FindPlayerTitle(101) != nullptr);
    REQUIRE(FindPlayerTitle(101)->id == PlayerTitle::TheInsatiable);
    REQUIRE(FindPlayerTitle(1100) != nullptr);
    REQUIRE(FindPlayerTitle(1100)->id == PlayerTitle::TheWanderersShadow);
    const auto* royal = FindPlayerTitle(908);
    REQUIRE(royal != nullptr);
    REQUIRE(royal->englishText == "Royal Seneschal");
    REQUIRE(royal->englishAlternateText == "Princess for a Day");

    INFO("Clear is title ID zero, separate from awardable catalog entries");
    REQUIRE(static_cast<std::uint32_t>(PlayerTitle::None) == 0);
    REQUIRE(FindPlayerTitle(0) == nullptr);
    REQUIRE(FindPlayerTitle(821) == nullptr);
    REQUIRE(FindPlayerTitle(0xFFFFFFFFU) == nullptr);
}

TEST_CASE("Player title completion ordinals carry their predicate parents", "[map][player-titles]")
{
    using bahamut::map::FindPlayerTitleAchievement;
    INFO("Native achievement-to-ordinal and inverse joins, independent of sheet order");
    constexpr std::array<std::pair<std::uint32_t, std::uint16_t>, 5> examples = { {
        { 197, 18 },
        { 198, 19 },
        { 390, 146 },
        { 391, 147 },
        { 392, 148 },
    } };
    for (const auto& [id, ordinal] : examples)
    {
        const auto* entry = FindPlayerTitleAchievement(id);
        REQUIRE(entry != nullptr);
        REQUIRE(entry->completionOrdinal == ordinal);
        REQUIRE(entry->eligibleForAvailableTitle);
    }
    INFO("A linked input keeps its own bit separately from the predicate parent's bit");
    const auto* normal = FindPlayerTitleAchievement(106);
    REQUIRE(normal != nullptr);
    REQUIRE(normal->completionOrdinal == 6);
    REQUIRE_FALSE(normal->eligibleForAvailableTitle);
    REQUIRE(normal->predicateParentId == 197);
    REQUIRE(normal->predicateParentOrdinal == 18);
    const auto* aggregate = FindPlayerTitleAchievement(279);
    REQUIRE(aggregate != nullptr);
    REQUIRE(aggregate->completionOrdinal == 129);
    REQUIRE(aggregate->predicateParentId == 392);
    REQUIRE(aggregate->predicateParentOrdinal == 148);
    REQUIRE(FindPlayerTitleAchievement(0) == nullptr);
    REQUIRE(FindPlayerTitleAchievement(0xFFFFFFFFU) == nullptr);
}

TEST_CASE("Player title admission map is ordered and consistent with its parents", "[map][player-titles]")
{
    using bahamut::map::FindPlayerTitleAchievement;
    using bahamut::map::kPlayerTitleAchievements;
    REQUIRE(kPlayerTitleAchievements.size() == 208);
    std::size_t   admitted   = 0;
    std::uint32_t previousId = 0;
    std::string   canonical;
    for (const auto& entry : kPlayerTitleAchievements)
    {
        INFO("achievement ID " << entry.achievementId);
        REQUIRE(entry.achievementId > previousId);
        previousId = entry.achievementId;
        REQUIRE(entry.completionOrdinal < 1024);
        REQUIRE(PlayerTitleForAchievement(entry.achievementId) != PlayerTitle::None);
        if (entry.eligibleForAvailableTitle)
        {
            ++admitted;
            REQUIRE(entry.predicateParentId == 0);
            REQUIRE(entry.predicateParentOrdinal == 0);
        }
        else
        {
            const auto* parent = FindPlayerTitleAchievement(entry.predicateParentId);
            REQUIRE(parent != nullptr);
            REQUIRE(parent->eligibleForAvailableTitle);
            REQUIRE(parent->completionOrdinal == entry.predicateParentOrdinal);
            REQUIRE(PlayerTitleForAchievement(parent->achievementId) == PlayerTitleForAchievement(entry.achievementId));
        }
        canonical += std::to_string(entry.achievementId) + "|" +
                     std::to_string(static_cast<std::uint32_t>(PlayerTitleForAchievement(entry.achievementId))) + "|" +
                     std::to_string(entry.completionOrdinal) + "|" + (entry.eligibleForAvailableTitle ? "true" : "false") + "|" +
                     std::to_string(entry.predicateParentId) + "|" + std::to_string(entry.predicateParentOrdinal) + "\n";
    }
    REQUIRE(admitted == 105);
    // FNV-1a over xivl-decomp:config/achievement_title_map.json rows formatted as
    // id|title_id|ordinal|admitted|parentId|parentOrdinal, sorted by ID and LF-terminated.
    // No-parent fields use zero.
    std::uint32_t digest = 2166136261U;
    for (const char byte : canonical)
    {
        digest = (digest ^ static_cast<unsigned char>(byte)) * 16777619U;
    }
    REQUIRE(digest == 2892990908U);
}

TEST_CASE("Saved title completions produce the available titles", "[map][player-titles]")
{
    using bahamut::map::AvailablePlayerTitles;
    INFO("Absent links never offer a title");
    const std::array<std::uint32_t, 4> rejected = { 0, 101, 200, 0xFFFFFFFFU };
    REQUIRE(AvailablePlayerTitles(rejected).empty());
    REQUIRE(AvailablePlayerTitles({}).empty());
    const std::array<std::uint32_t, 1> exterminator = { 197 };
    const std::array<std::uint32_t, 1> hunter       = { 198 };
    REQUIRE(AvailablePlayerTitles(exterminator) == std::vector{ PlayerTitle::TheExterminator });
    REQUIRE(AvailablePlayerTitles(hunter) == std::vector{ PlayerTitle::NotoriousMonsterHunter });
    INFO("Listed rows offer the title their parent row holds");
    const std::array<std::uint32_t, 2> listed = { 106, 279 };
    REQUIRE(AvailablePlayerTitles(listed) == std::vector{ PlayerTitle::TheExterminator, PlayerTitle::BuilderOfTheRealm });
    const std::array<std::uint32_t, 2> unlinked = { 914, 905 };
    REQUIRE(AvailablePlayerTitles(unlinked) == std::vector{ PlayerTitle::CarrierOfTheCauldron, PlayerTitle::TheAssimilator });
    INFO("Unordered repeated completions yield unique ascending title IDs");
    const std::array<std::uint32_t, 8> completed = { 392, 198, 197, 390, 197, 391, 279, 106 };
    const std::vector                  expected  = { PlayerTitle::TheExterminator, PlayerTitle::NotoriousMonsterHunter, PlayerTitle::Warmonger, PlayerTitle::Archmage, PlayerTitle::BuilderOfTheRealm };
    REQUIRE(AvailablePlayerTitles(completed) == expected);
}

TEST_CASE("Completed listed rows add their title parent bits", "[map][player-titles]")
{
    INFO("106, 905 and 1561 add parents 197, 997 and 1697. Parent and unrelated bits add nothing");
    std::vector<std::uint32_t> offsets = { 6, 555, 881, 19, 0, 65535 };
    bahamut::map::AppendTitleParentOffsets(offsets);
    REQUIRE(offsets == std::vector<std::uint32_t>{ 6, 555, 881, 19, 0, 65535, 18, 565, 912 });
}

} // namespace
