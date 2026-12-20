#include "harness/require.h"
#include <catch2/catch_test_macros.hpp>

// Static net over the quest script tree. validateTransitionSpec only rejects a
// bad milestone when the branch that declares it actually runs, so a literal
// buried in a rarely-driven onPush/onTalk branch ships unnoticed until a live
// walk hits it. The Lua suite cannot list files (its state opens no io library),
// so the scan lives here.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{

// Every push row without an explicit icon receives NONE. The count is an exact
// pin, so a change that gives a row its icon edits this constant in the same
// commit.
constexpr std::size_t kUniconedPushRowBudget = 15;

std::optional<std::string> ReadFile(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        return std::nullopt;
    }

    std::ostringstream bytes;
    bytes << input.rdbuf();
    return bytes.str();
}

std::optional<std::string> ResolveActorclassEventConditions(
    const std::string& sql,
    const std::string& row)
{
    std::smatch      token;
    const std::regex tokenPattern(R"re(, (NULL|@[A-Za-z0-9_]+|'[^']*')\);$)re");
    if (!std::regex_search(row, token, tokenPattern))
    {
        return std::nullopt;
    }

    const std::string value = token[1].str();
    if (value == "NULL")
    {
        return std::string();
    }
    if (value.front() != '@')
    {
        return value.substr(1, value.size() - 2);
    }

    std::smatch      alias;
    const std::regex aliasPattern("SET " + value + R"( = '([^']*)';)");
    if (!std::regex_search(sql, alias, aliasPattern))
    {
        return std::nullopt;
    }
    return alias[1].str();
}

std::vector<std::filesystem::path> QuestScriptPaths()
{
    const std::filesystem::path        root = std::filesystem::current_path() / "scripts" / "quests";
    std::vector<std::filesystem::path> paths;
    if (!std::filesystem::is_directory(root))
    {
        return paths;
    }

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(root))
    {
        if (entry.is_regular_file() && entry.path().extension() == ".lua")
        {
            paths.push_back(entry.path());
        }
    }

    std::sort(paths.begin(), paths.end());
    return paths;
}

std::vector<std::string> MilestoneLiterals(const std::string& text)
{
    // The three shapes a quest script writes a milestone literal in: declared
    // (milestone = '...'), advanceTo's third argument, and the first argument of
    // the milestone-first advance/advanceHandler calls. Either quote style.
    static const std::regex kAssignment(
        R"re(milestone\s*=\s*(?:'([^']*)'|"([^"]*)"))re");
    static const std::regex kAdvanceToThirdArgument(
        R"re(\badvanceTo\(\s*[^,()]+,\s*[^,()]+,\s*(?:'([^']*)'|"([^"]*)"))re");
    static const std::regex kAdvanceFirstArgument(
        R"re(\b(?:advance|advanceHandler)\(\s*(?:'([^']*)'|"([^"]*)"))re");

    std::vector<std::string> literals;
    for (const std::regex& pattern :
         { kAssignment, kAdvanceToThirdArgument, kAdvanceFirstArgument })
    {
        for (std::sregex_iterator match(text.begin(), text.end(), pattern);
             match != std::sregex_iterator();
             ++match)
        {
            const std::smatch& groups = *match;
            for (std::size_t group = 1; group < groups.size(); ++group)
            {
                if (groups[group].matched)
                {
                    literals.push_back(groups[group].str());
                    break;
                }
            }
        }
    }

    return literals;
}

TEST_CASE("Quest script milestone literals carry a content namespace", "[map][quest-script-static-checks]")
{
    const std::vector<std::filesystem::path> paths = QuestScriptPaths();
    BAHAMUT_REQUIRE(!paths.empty(), "quest script scan should find scripts/quests (run tests from the repo root)");

    for (const std::filesystem::path& path : paths)
    {
        const std::optional<std::string> text = ReadFile(path);
        BAHAMUT_REQUIRE(text.has_value(), "quest script should be readable");

        for (const std::string& milestone : MilestoneLiterals(*text))
        {
            {
                std::ostringstream diagnostic;
                diagnostic << path.generic_string() << " declares milestone '"
                           << milestone << "' without a ':' namespace\n";

                BAHAMUT_REQUIRE(milestone.find(':') != std::string::npos, diagnostic.str());
            }
        }
    }
}

TEST_CASE("Quest push rows carry explicit icons within the audit budget", "[map][quest-script-static-checks]")
{
    const std::vector<std::filesystem::path> paths = QuestScriptPaths();
    BAHAMUT_REQUIRE(!paths.empty(), "push row scan should find scripts/quests (run tests from the repo root)");

    // Flat enpc rows may span lines. Require every push marker to belong to
    // a parsed row so unsupported shapes cannot silently escape the scan.
    static const std::regex kPushMarker(R"(push\s*=\s*true)");
    static const std::regex kEnpcRow(R"(\{[^{}]*\benpc\s*=[^{}]*\})");
    static const std::regex kIconField(R"(\bicon\s*=)");

    std::size_t uniconed = 0;
    for (const std::filesystem::path& path : paths)
    {
        const std::optional<std::string> text = ReadFile(path);
        BAHAMUT_REQUIRE(text.has_value(), "quest script should be readable");

        const std::size_t markers = static_cast<std::size_t>(
            std::distance(
                std::sregex_iterator(text->begin(), text->end(), kPushMarker),
                std::sregex_iterator()));

        std::size_t rows = 0;
        for (std::sregex_iterator row(text->begin(), text->end(), kEnpcRow), end;
             row != end;
             ++row)
        {
            const std::string rowText = row->str();
            if (!std::regex_search(rowText, kPushMarker))
            {
                continue;
            }

            ++rows;
            if (!std::regex_search(rowText, kIconField))
            {
                ++uniconed;
            }
        }

        {
            std::ostringstream diagnostic;
            diagnostic << path.generic_string() << " has " << markers
                       << " push markers but " << rows
                       << " parsed enpc push rows; the icon scan cannot read the remainder\n";

            BAHAMUT_REQUIRE(rows == markers, diagnostic.str());
        }
    }

    BAHAMUT_REQUIRE(uniconed == kUniconedPushRowBudget, "push rows without an explicit icon should match the audit budget");
}

// The Echo exit object fences an instance with two inverted push circles; the
// client draws them as the minimap boundary and fires "caution"/"exit" on the
// way out. An inward circle fires both the moment the player spawns inside it
// and draws nothing, so every PrivateAreaPastExit seed row is pinned to the
// inverted shape.
TEST_CASE("Private area exit fences are inverted with the caution circle inside the exit circle", "[map][quest-script-static-checks]")
{
    const std::optional<std::string> text =
        ReadFile(std::filesystem::current_path() / "sql" / "actor_class.sql");
    BAHAMUT_REQUIRE(text.has_value(), "sql/actor_class.sql should be readable (run tests from the repo root)");

    const std::regex rowPattern(
        R"re(INSERT INTO actor_class VALUES \((\d+), '/Chara/Npc/Object/PrivateAreaPastExit'[^\n]*)re");
    const std::regex circlePattern(
        R"re("conditionName":"(exit|caution)","radius":([0-9.]+),"silent":true,"outwards":(true|false))re");
    std::vector<std::string> classIds;
    for (std::sregex_iterator rows(text->begin(), text->end(), rowPattern), rowsEnd; rows != rowsEnd; ++rows)
    {
        const std::string classId = (*rows)[1].str();
        classIds.push_back(classId);

        const std::optional<std::string> line =
            ResolveActorclassEventConditions(*text, rows->str());
        BAHAMUT_REQUIRE(line.has_value(), "PrivateAreaPastExit row " + classId + " should resolve its event conditions");
        std::optional<double> exitRadius;
        std::optional<double> cautionRadius;
        bool                  allInverted = true;
        for (std::sregex_iterator it(line->begin(), line->end(), circlePattern), end; it != end; ++it)
        {
            const double radius = std::stod((*it)[2].str());
            if ((*it)[1].str() == "exit")
            {
                exitRadius = radius;
            }
            else
            {
                cautionRadius = radius;
            }
            allInverted = allInverted && (*it)[3].str() == "true";
        }

        BAHAMUT_REQUIRE((exitRadius.has_value() && cautionRadius.has_value()), "PrivateAreaPastExit " + classId + " should carry both the exit and caution circles");
        BAHAMUT_REQUIRE(allInverted, "PrivateAreaPastExit " + classId + " circles should be inverted (outwards)");
        BAHAMUT_REQUIRE(*cautionRadius < *exitRadius, "the " + classId + " caution circle should sit inside the exit circle");
    }

    BAHAMUT_REQUIRE((classIds == std::vector<std::string>{ "1290001", "1290002" }), "actor_class.sql should seed classes 1290001 and 1290002 as PrivateAreaPastExit");
}

// The man206 escort ring streams its circles from EscortRingEventConditions in
// src/map/content/content_actor_spawn.cpp, a copy of the 1290003 row's radii, so a row edit must
// move the copy with it.
TEST_CASE("Escort ring class row matches its spawn radii and silent flag", "[map][quest-script-static-checks]")
{
    const std::optional<std::string> text =
        ReadFile(std::filesystem::current_path() / "sql" / "actor_class.sql");
    BAHAMUT_REQUIRE(text.has_value(), "sql/actor_class.sql should be readable (run tests from the repo root)");

    const std::regex rowPattern(
        R"re(INSERT INTO actor_class VALUES \(1290003, '/Chara/Npc/Object/ContentPrivateAreaRange'[^\n]*)re");
    std::smatch row;
    BAHAMUT_REQUIRE(std::regex_search(*text, row, rowPattern), "actor_class.sql should seed class 1290003 as ContentPrivateAreaRange");

    const std::optional<std::string> line =
        ResolveActorclassEventConditions(*text, row.str());
    BAHAMUT_REQUIRE(line.has_value(), "ContentPrivateAreaRange row should resolve its event conditions");
    const std::regex circlesPattern(R"re("pushWithCircleEventConditions":\[([^\]]*)\])re");
    std::smatch      circles;
    BAHAMUT_REQUIRE(std::regex_search(*line, circles, circlesPattern), "the 1290003 row should carry a pushWithCircleEventConditions array");

    const std::string        entries = circles[1].str();
    const std::regex         entryPattern(R"re(\{[^}]*\})re");
    const std::regex         namePattern(R"re("conditionName":"([^"]*)")re");
    const std::regex         radiusPattern(R"re("radius":([0-9.]+))re");
    const std::regex         silentPattern(R"re("silent":(true|false))re");
    const std::regex         outwardsPattern(R"re("outwards":(true|false))re");
    std::vector<std::string> names;
    std::vector<double>      radii;
    bool                     allInward = true;
    bool                     allSilent = true;
    for (std::sregex_iterator it(entries.begin(), entries.end(), entryPattern), end; it != end; ++it)
    {
        const std::string entry = it->str();
        std::smatch       field;
        names.push_back(std::regex_search(entry, field, namePattern) ? field[1].str() : std::string());
        radii.push_back(std::regex_search(entry, field, radiusPattern) ? std::stod(field[1].str()) : 0.0);
        allSilent = allSilent && std::regex_search(entry, field, silentPattern) && field[1].str() == "true";
        allInward = allInward && std::regex_search(entry, field, outwardsPattern) && field[1].str() == "false";
    }

    std::size_t conditionNames = 0;
    for (std::sregex_iterator it(entries.begin(), entries.end(), namePattern), end; it != end; ++it)
    {
        ++conditionNames;
    }

    // The row is inward; the spawn inverts the direction on purpose, as the
    // 1290002 fence does, so only the radii are copied.
    BAHAMUT_REQUIRE((conditionNames == 2 && names == std::vector<std::string>{ "exit", "caution" }), "ContentPrivateAreaRange should carry exactly the exit then caution push circles");
    BAHAMUT_REQUIRE((radii.size() == 2 && radii[0] == 60.0), "the 1290003 exit circle should match the spawn's radius 60");
    BAHAMUT_REQUIRE((radii.size() == 2 && radii[1] == 50.0), "the 1290003 caution circle should match the spawn's radius 50");
    BAHAMUT_REQUIRE(allInward, "the 1290003 circles should stay outwards false in the row");
    BAHAMUT_REQUIRE(allSilent, "the 1290003 circles should match the spawn's silent true");
}

// Outdoor Echo fences need their authored centres. The inn room is centred
// on the origin, with its book and doorway inside the caution circle.
bool PrivateAreaExitSpawnsCarryPositions(const std::string& text, bool reportErrors = true)
{
    const std::regex rowPattern(
        R"re(INSERT INTO `actor_spawn_locations` VALUES \((\d+), 1290002, '([^']*)', (\d+), '([^']*)', (\d+), ([-0-9.]+), ([-0-9.]+), ([-0-9.]+))re");
    bool        ok   = true;
    std::size_t rows = 0;
    for (std::sregex_iterator it(text.begin(), text.end(), rowPattern), end; it != end; ++it)
    {
        ++rows;
        const bool atOrigin = std::stod((*it)[6].str()) == 0.0 && std::stod((*it)[7].str()) == 0.0 &&
                              std::stod((*it)[8].str()) == 0.0;
        if (atOrigin)
        {
            const bool isInnRoom = (*it)[2].str() == "Etc5l2_Privareaexit" &&
                                   (*it)[3].str() == "181" && (*it)[4].str() == "PrivateAreaMasterPast" &&
                                   (*it)[5].str() == "5";
            if (isInnRoom)
            {
                bool anchorsInside = true;
                for (const std::string_view anchor : { "Etc5l2_Book", "Etc5l2_Inn_Push_Exit" })
                {
                    const std::regex anchorPattern(
                        "INSERT INTO `actor_spawn_locations` VALUES \\(\\d+, \\d+, '" + std::string(anchor) +
                        R"re(', 181, 'PrivateAreaMasterPast', 5, ([-0-9.]+), ([-0-9.]+), ([-0-9.]+))re");
                    std::smatch match;
                    if (!std::regex_search(text, match, anchorPattern))
                    {
                        anchorsInside = false;
                        continue;
                    }
                    const double x = std::stod(match[1].str());
                    const double y = std::stod(match[2].str());
                    const double z = std::stod(match[3].str());
                    anchorsInside  = anchorsInside && x * x + y * y + z * z < 30.0 * 30.0;
                }
                if (anchorsInside)
                {
                    continue;
                }
            }
            if (reportErrors)
            {
                std::cerr << "spawn row " << (*it)[1].str() << " (" << (*it)[2].str()
                          << ") places a PrivateAreaPastExit at the origin without an origin-centred room\n";
            }
            ok = false;
        }
    }

    return rows > 0 && ok;
}

TEST_CASE("Private area exit spawns carry positions", "[map][quest-script-static-checks]")
{
    const auto text = ReadFile(std::filesystem::current_path() / "sql" / "actor_spawn_locations.sql");
    BAHAMUT_REQUIRE(text.has_value(), "actor_spawn_locations.sql should be readable");

    const std::string outdoorAtOrigin =
        "INSERT INTO `actor_spawn_locations` VALUES (2088, 1290002, 'Man1l0_Echo2_Privatearea_Exit', "
        "230, 'PrivateAreaMasterPast', 6, 0.000, 0.000, 0.000);";
    const std::string innAtOrigin =
        "INSERT INTO `actor_spawn_locations` VALUES (2259, 1290002, 'Etc5l2_Privareaexit', "
        "181, 'PrivateAreaMasterPast', 5, 0.000, 0.000, 0.000);";
    const std::string innWithDistantBook = innAtOrigin +
                                           "\nINSERT INTO `actor_spawn_locations` VALUES (2196, 1200412, 'Etc5l2_Book', "
                                           "181, 'PrivateAreaMasterPast', 5, 31.000, 0.000, 0.000);"
                                           "\nINSERT INTO `actor_spawn_locations` VALUES (2197, 1090089, 'Etc5l2_Inn_Push_Exit', "
                                           "181, 'PrivateAreaMasterPast', 5, 0.000, 0.000, -8.000);";

    BAHAMUT_REQUIRE(PrivateAreaExitSpawnsCarryPositions(*text), "exit fences should cover their authored area");
    BAHAMUT_REQUIRE(!PrivateAreaExitSpawnsCarryPositions(outdoorAtOrigin, false), "outdoor exits at the origin must fail");
    BAHAMUT_REQUIRE(!PrivateAreaExitSpawnsCarryPositions(innAtOrigin, false), "an origin-centred inn needs both room anchors");
    BAHAMUT_REQUIRE(!PrivateAreaExitSpawnsCarryPositions(innWithDistantBook, false), "inn anchors must fit inside its caution circle");
}

const std::regex& FenceRowPattern()
{
    static const std::regex pattern(
        R"re(INSERT INTO `actor_spawn_locations` VALUES \((\d+), (129000[123]), '([^']*)', (\d+), '([^']*)', (\d+),)re");
    return pattern;
}

// Every fence object draws its own dashed circle on the minimap and fires its
// own caution and exit pushes, so a private area carries one.
bool EveryPrivateAreaSeedsOneFenceObject(const std::string& spawnSql, bool reportErrors = true)
{
    std::map<std::string, std::vector<std::string>> fencesByArea;
    for (std::sregex_iterator it(spawnSql.begin(), spawnSql.end(), FenceRowPattern()), end; it != end; ++it)
    {
        fencesByArea[(*it)[4].str() + "/" + (*it)[5].str() + "/" + (*it)[6].str()].push_back((*it)[3].str());
    }

    bool ok = !fencesByArea.empty();
    for (const auto& [area, names] : fencesByArea)
    {
        if (names.size() < 2)
        {
            continue;
        }
        if (reportErrors)
        {
            std::cerr << "private area " << area << " seeds " << names.size() << " fence objects:";
            for (const std::string& name : names)
            {
                std::cerr << ' ' << name;
            }
            std::cerr << '\n';
        }
        ok = false;
    }

    return ok;
}

// Spawn row ids of fence objects whose (zone, area name, level) has no
// zone_private_areas row. The zone column there holds SET @ZONE_* variables.
std::vector<std::string> FenceRowsOnUnseededAreas(const std::string& spawnSql, const std::string& areaSql)
{
    std::map<std::string, std::string> zoneVariables;
    const std::regex                   setPattern(R"re(SET (@\w+)\s*=\s*(\d+);)re");
    for (std::sregex_iterator it(areaSql.begin(), areaSql.end(), setPattern), end; it != end; ++it)
    {
        zoneVariables[(*it)[1].str()] = (*it)[2].str();
    }

    std::set<std::string> seeded;
    const std::regex      areaPattern(
        R"re(INSERT INTO `zone_private_areas` VALUES \(\d+, (@?\w+), '[^']*', '([^']*)', (\d+),)re");
    for (std::sregex_iterator it(areaSql.begin(), areaSql.end(), areaPattern), end; it != end; ++it)
    {
        const std::string zone     = (*it)[1].str();
        const auto        variable = zoneVariables.find(zone);
        seeded.insert((variable == zoneVariables.end() ? zone : variable->second) + "/" + (*it)[2].str() + "/" +
                      (*it)[3].str());
    }

    std::vector<std::string> unseeded;
    for (std::sregex_iterator it(spawnSql.begin(), spawnSql.end(), FenceRowPattern()), end; it != end; ++it)
    {
        if ((*it)[5].str().empty())
        {
            continue;
        }
        if (seeded.count((*it)[4].str() + "/" + (*it)[5].str() + "/" + (*it)[6].str()) == 0)
        {
            unseeded.push_back((*it)[1].str());
        }
    }

    std::sort(unseeded.begin(), unseeded.end());
    return unseeded;
}

TEST_CASE("Private areas seed one fence object", "[map][quest-script-static-checks]")
{
    const auto text = ReadFile(std::filesystem::current_path() / "sql" / "actor_spawn_locations.sql");
    BAHAMUT_REQUIRE(text.has_value(), "actor_spawn_locations.sql should be readable");

    const std::string pair =
        "INSERT INTO `actor_spawn_locations` VALUES (1, 1290002, 'A', 209, 'PrivateAreaMasterPast', 5, 0, 0, 0);\n"
        "INSERT INTO `actor_spawn_locations` VALUES (2, 1290003, 'B', 209, 'PrivateAreaMasterPast', 5, 0, 0, 0);\n";

    BAHAMUT_REQUIRE(EveryPrivateAreaSeedsOneFenceObject(*text), "every private area must seed a single fence object");
    BAHAMUT_REQUIRE(!EveryPrivateAreaSeedsOneFenceObject(pair, false), "two fences in one private area must fail");
}

// Fence rows on areas zone_private_areas does not seed: the Etc5 side-quest
// echo fences 2185, 2189, 2198 and 2259 at level 5, the zone 170 and 150 rows
// 2682 and 2731, and the market exits 3040 and 3041. Seeding or retiring one
// of them edits this list in the same change.
const std::vector<std::string> kUnseededFenceRows = { "2185", "2189", "2198", "2259", "2682", "2731", "3040", "3041" };

TEST_CASE("Fence objects sit on seeded private areas", "[map][quest-script-static-checks]")
{
    const auto spawnSql = ReadFile(std::filesystem::current_path() / "sql" / "actor_spawn_locations.sql");
    const auto areaSql  = ReadFile(std::filesystem::current_path() / "sql" / "zone_private_areas.sql");
    BAHAMUT_REQUIRE((spawnSql.has_value() && areaSql.has_value()), "actor_spawn_locations.sql and zone_private_areas.sql should be readable");

    std::vector<std::string> expected = kUnseededFenceRows;
    std::sort(expected.begin(), expected.end());
    const std::vector<std::string> actual = FenceRowsOnUnseededAreas(*spawnSql, *areaSql);
    std::ostringstream             diagnostic;
    if (actual != expected)
    {
        diagnostic << "fence rows on unseeded private areas:";
        for (const std::string& id : actual)
        {
            diagnostic << ' ' << id;
        }
        diagnostic << "\nallowed:";
        for (const std::string& id : expected)
        {
            diagnostic << ' ' << id;
        }
        diagnostic << '\n';
    }

    const std::string areas =
        "SET @ZONE_ULDAH_209 = 209;\n"
        "INSERT INTO `zone_private_areas` VALUES (24, @ZONE_ULDAH_209, '/p', 'PrivateAreaMasterPast', 5, 66, 0, 0);\n";
    const std::string seededFence =
        "INSERT INTO `actor_spawn_locations` VALUES (7, 1290002, 'A', 209, 'PrivateAreaMasterPast', 5, 0, 0, 0);\n";
    const std::string levelZeroFence =
        "INSERT INTO `actor_spawn_locations` VALUES (7, 1290002, 'A', 209, 'PrivateAreaMasterPast', 0, 0, 0, 0);\n";

    {
        INFO(diagnostic.str());
        BAHAMUT_REQUIRE(actual == expected, "fence objects must sit on a seeded private area outside the allowed rows");
    }
    BAHAMUT_REQUIRE(FenceRowsOnUnseededAreas(seededFence, areas).empty(), "a fence on a seeded area should pass");
    BAHAMUT_REQUIRE(FenceRowsOnUnseededAreas(levelZeroFence, areas) == std::vector<std::string>{ "7" }, "a fence on an unseeded level must be reported");
}

// The 0x0175 trigger box packet binds the box to a background object by bgObj
// and layout, so a market entrance box with either at zero names no object and
// the client never fires the push at the ward archway. Each archway binds the
// object the retail client layout holds: Limsa isgrp_002875 of layout 121.
// The ward exit classes carry no box (their objects belong to other zones) and
// raise their push from a circle instead.
TEST_CASE("Market entrance trigger boxes are bound to their archways", "[map][quest-script-static-checks]")
{
    const std::optional<std::string> text =
        ReadFile(std::filesystem::current_path() / "sql" / "actor_class.sql");
    BAHAMUT_REQUIRE(text.has_value(), "sql/actor_class.sql should be readable (run tests from the repo root)");

    struct Archway
    {
        std::uint32_t actorClassId;
        const char*   bgObj;
        const char*   layout;
        const char*   reactName;
    };

    const Archway archways[] = {
        { 1090238U, "2875", "121", "dwti" },
        { 1090264U, "3322", "321", "dtwi" },
        { 1090265U, "4143", "421", "dtwi" },
    };

    const auto findRow = [&text](std::uint32_t actorClassId, std::string& line)
    {
        const std::regex rowPattern(
            "INSERT INTO actor_class VALUES \\(" + std::to_string(actorClassId) +
            R"re(, (?:'/Chara/Npc/Object/MarketEntrance'|@OBJECT_MARKET_ENTRANCE)[^\n]*)re");
        std::smatch row;
        BAHAMUT_REQUIRE(std::regex_search(*text, row, rowPattern), "actor_class.sql should seed class " << actorClassId << " as MarketEntrance");

        line = row.str();
    };
    const std::regex pushCirclePattern(
        R"re("pushWithCircleEventConditions":\[\{"conditionName":"pushDefault","radius":3\.0,"silent":false,"outwards":false\}\])re");

    for (const Archway& archway : archways)
    {
        std::string line;
        findRow(archway.actorClassId, line);

        const std::regex boxPattern(
            R"re("pushWithBoxEventConditions":\[\{"conditionName":"in","bgObj":([0-9]+),"layout":([0-9]+),"reactName":"([^"]*)")re");
        std::smatch box;
        {
            std::ostringstream diagnostic;
            diagnostic << "class " << archway.actorClassId
                       << " should carry an \"in\" push box condition\n";

            BAHAMUT_REQUIRE(std::regex_search(line, box, boxPattern), diagnostic.str());
        }

        {
            std::ostringstream diagnostic;
            diagnostic << "class " << archway.actorClassId << " push box binds bgObj "
                       << box[1].str() << " layout " << box[2].str() << " react '"
                       << box[3].str() << "'; the retail client layout holds bgObj "
                       << archway.bgObj << " layout " << archway.layout << " react '"
                       << archway.reactName << "'\n";

            BAHAMUT_REQUIRE((box[1].str() == archway.bgObj && box[2].str() == archway.layout && box[3].str() == archway.reactName), diagnostic.str());
        }
    }

    // The Limsa archway also arms a circle around its spawn row.
    {
        std::string line;
        findRow(1090238U, line);
        {
            std::ostringstream diagnostic;
            diagnostic << "class 1090238 should carry a pushDefault circle at radius 3.0\n";

            BAHAMUT_REQUIRE(std::regex_search(line, pushCirclePattern), diagnostic.str());
        }
    }

    for (const std::uint32_t exitClassId : { 1090239U, 1090266U })
    {
        std::string line;
        findRow(exitClassId, line);

        const std::regex flagsPattern(R"re(^INSERT INTO actor_class VALUES \([0-9]+, @OBJECT_MARKET_ENTRANCE, 0, 1, ')re");
        {
            std::ostringstream diagnostic;
            diagnostic << "class " << exitClassId << " should carry property_flags 1\n";

            BAHAMUT_REQUIRE(std::regex_search(line, flagsPattern), diagnostic.str());
        }

        {
            std::ostringstream diagnostic;
            diagnostic << "class " << exitClassId << " should carry a pushDefault circle at radius 3.0\n";

            BAHAMUT_REQUIRE(std::regex_search(line, pushCirclePattern), diagnostic.str());
        }

        {
            std::ostringstream diagnostic;
            diagnostic << "class " << exitClassId
                       << " should carry no push box: its objects belong to other zones\n";

            BAHAMUT_REQUIRE(line.find("pushWithBoxEventConditions") == std::string::npos, diagnostic.str());
        }
    }
}

// The Grand Company offices have no exit actor: each leaves to its city through
// a zone_lines row (Maelstrom Command 232, Hall of Flames 233, Adders' Nest 234).
TEST_CASE("Grand Company offices exit through zone lines", "[map][quest-script-static-checks]")
{
    const std::optional<std::string> text =
        ReadFile(std::filesystem::current_path() / "sql" / "zone_lines.sql");
    BAHAMUT_REQUIRE(text.has_value(), "sql/zone_lines.sql should be readable (run tests from the repo root)");

    struct Office
    {
        std::uint32_t officeZoneId;
        std::uint32_t cityZoneId;
    };

    for (const Office& office : { Office{ 232U, 230U }, Office{ 233U, 175U }, Office{ 234U, 206U } })
    {
        const std::regex rowPattern(
            "INSERT INTO `zone_lines` VALUES \\([0-9]+, " + std::to_string(office.officeZoneId) +
            ", [-0-9.]+, [-0-9.]+, [-0-9.]+, [-0-9.]+, [-0-9.]+, [-0-9.]+, " +
            std::to_string(office.cityZoneId) + ", 15, [^\n]*\\);");
        {
            std::ostringstream diagnostic;
            diagnostic << "zone_lines.sql should seed a line from office zone "
                       << office.officeZoneId << " to zone " << office.cityZoneId << '\n';

            BAHAMUT_REQUIRE(std::regex_search(*text, rowPattern), diagnostic.str());
        }
    }
}

} // namespace
