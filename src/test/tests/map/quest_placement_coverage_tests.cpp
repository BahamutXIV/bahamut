#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actors.h"
#include "fixtures/map_engine_test_access.h"
#include "harness/test_application.h"
#include "lua/lua_host.h"

#include <catch2/catch_test_macros.hpp>
#include <sol/sol.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

// Matches bahamut.npc.foldActorName.
std::string Fold(std::string_view name)
{
    std::string folded(name);
    for (char& value : folded)
    {
        if (value >= 'A' && value <= 'Z')
        {
            value = static_cast<char>(value - 'A' + 'a');
        }
        else if (value == '-')
        {
            value = '_';
        }
    }
    return folded;
}

// A route under a base city also serves its variant zone, never the reverse.
std::uint32_t BaseCityZone(std::uint32_t zoneId)
{
    switch (zoneId)
    {
        case 206:
            return 155;
        case 230:
            return 133;
        case 209:
            return 175;
        default:
            return zoneId;
    }
}

struct Route
{
    std::set<std::pair<bool, std::uint32_t>> zones; // (is offer, zone id)
    std::vector<std::vector<std::string>>    aliasGroups;
};

using RouteKey = std::pair<std::uint32_t, std::string>; // (quest id, folded actor name)

std::map<RouteKey, Route> RegisteredRoutes(sol::state_view state)
{
    std::map<RouteKey, Route> routes;
    const sol::table          dispatch = state["bahamut"]["questDispatch"];
    for (const bool isOffer : { false, true })
    {
        const sol::table registry = dispatch[isOffer ? "_offers" : "_sections"];
        for (const auto& [zoneKey, byNpc] : registry)
        {
            const auto zoneId = zoneKey.as<std::uint32_t>();
            for (const auto& [nameKey, bucket] : byNpc.as<sol::table>())
            {
                for (const auto& [index, entry] : bucket.as<sol::table>())
                {
                    const sol::table quest = entry.as<sol::table>()["quest"];
                    Route&           route = routes[{ quest["questId"].get<std::uint32_t>(), nameKey.as<std::string>() }];
                    route.zones.emplace(isOffer, zoneId);

                    const sol::optional<sol::table> aliases = quest.raw_get<sol::optional<sol::table>>("_npcAliases");
                    if (!aliases || !route.aliasGroups.empty())
                    {
                        continue;
                    }
                    for (const auto& [groupKey, members] : *aliases)
                    {
                        std::vector<std::string> group;
                        for (const auto& [memberIndex, member] : members.as<sol::table>())
                        {
                            group.push_back(Fold(member.as<std::string>()));
                        }
                        route.aliasGroups.push_back(std::move(group));
                    }
                }
            }
        }
    }
    return routes;
}

// Route names with no seed row or handoff actor. A source file must still name
// each actor (or the needle), so a dropped spawn does not stay excused.
struct Unplaced
{
    std::uint32_t            questId;
    std::vector<std::string> names;
    std::string_view         reason;
    std::string_view         source = {};
    std::string_view         needle = {};
};

const std::vector<Unplaced>& ReviewedUnplaced()
{
    static const std::vector<Unplaced> list = {
        { 110009, { "Rururaji_MasterPast_3", "Yayatoki_MasterPast_3" }, "route names passed by zone scripts for private area rows" },
        { 110009, { "Mumpish_Miqote" }, "flavor talk placed only in a private area" },
        { 110010, { "Man0u1_Popokkuli", "Man0u1_Seserukka" }, "noAction scenery" },

        { 110012, { "Ascilia", "Flhaminn" }, "duty spawn", "scripts/instances/quests/Central_Thanalan/Calamity_Cometh.lua" },
        { 110012, { "Greinfarr" }, "duty battle NPC", "scripts/instances/quests/Central_Thanalan/Calamity_Cometh.lua", "GREINFARR_1" },
        { 110012, { "Niellefresne" }, "duty battle NPC", "scripts/instances/quests/Central_Thanalan/Calamity_Cometh.lua", "NIELLE_FRESNE_1" },
        { 110013, { "Path_Companion" }, "duty spawn", "scripts/instances/quests/Merchants_Ward/Fade_to_White.lua" },
        { 110014, { "Almxio", "Zoxio", "Diluxio", "Dokixia", "Flaxio" }, "duty spawn", "scripts/instances/quests/East_Shroud/Together_We_Stand.lua" },
        { 110014, { "Path_Companion" }, "duty battle NPC", "scripts/instances/quests/East_Shroud/Together_We_Stand.lua", "PATH_COMPANION_1" },
        { 110015, { "Man300_Able_Bodied_Amaljaa", "Man300_Almxio", "Man300_Loyal_Ixal", "Man300_Nananoby", "Man300_Zoxio" }, "duty spawn", "scripts/instances/quests/Eastern_Thanalan/Toll_of_the_Warden.lua" },
        { 110015, { "Path_Companion" }, "duty battle NPC", "scripts/instances/quests/Eastern_Thanalan/Toll_of_the_Warden.lua", "PATH_COMPANION_1" },
        { 110016, { "Path_Companion" }, "duty spawn", "scripts/instances/quests/Merchants_Ward/Forever_Taken.lua" },
        { 110017, { "Man308_Cloudy_Eyed_Prisoner", "Man308_Emotionless_Prisoner" }, "duty spawn", "scripts/instances/quests/Southern_Thanalan/Lord_Errant.lua" },
        { 110017, { "Man308_Tempered_Elezen", "Man308_Tempered_Lalafell_Maid", "Man308_Tempered_Midlander" }, "duty spawn", "scripts/instances/quests/The_Bowl_of_Embers/Lord_Errant.lua" },
        { 110017, { "Path_Companion" }, "duty spawn", "scripts/instances/quests/Uldah/Lord_Errant.lua" },
        { 110018, { "Man402_Wounded_Rebel_Warrior" }, "duty spawn", "scripts/instances/quests/East_Shroud/Of_Men_They_Sing.lua" },
        { 110018, { "Path_Companion" }, "duty battle NPC", "scripts/instances/quests/East_Shroud/Of_Men_They_Sing.lua", "PATH_COMPANION_2" },
        { 110019, { "Man406_Hall_Minfilia", "Man406_Resistance_Bb", "Man406_Resistance_Hf", "Man406_Resistance_Hf2", "Man406_Resistance_Leader", "Man406_Resistance_Rd", "Man406_Resistance_Rrm", "Path_Companion" }, "duty spawn", "scripts/instances/quests/Merchants_Ward/Futures_Perfect.lua" },
        { 110019, { "Man406_Cowering_Child", "Man406_Cried_Out_Child", "Man406_Shivering_Child", "Man406_Shuddering_Child", "Man406_Terrified_Child" }, "duty spawn", "scripts/instances/quests/Mor_Dhona/Futures_Perfect_Echo.lua" },

        { 110800, { "Ursielle", "Mudede", "Yvane" }, "seasonal runner spawned by C++", "scripts/events/all_saints_wake.lua" },
        { 110800, { "Halloween_Imp_0_1", "Halloween_Imp_0_2", "Halloween_Imp_0_3", "Halloween_Imp_1_1", "Halloween_Imp_1_2", "Halloween_Imp_1_3", "Halloween_Imp_2_1", "Halloween_Imp_2_2", "Halloween_Imp_2_3" }, "seasonal imps spawned by C++", "src/map/map_runtime_environment.cpp", "\"Halloween_Imp_\"" },

        { 110829, { "The_Roost_Bed" }, "bed offer hook, no actor" },
        { 110839, { "Mizzenmast_Bed" }, "bed offer hook, no actor" },
        { 110849, { "Hourglass_Bed" }, "bed offer hook, no actor" },
        { 110829, { "Gauwyn_The_Gannet", "Hildibrand_Acorn_Orchard", "Nashu_Mhakaracca", "Private_Area_Entrance_Etc5g1" }, "inn dream: placed rows carry Etc5g1_ names" },

        // Side quests whose route name or zone key matches no placement.
        { 110641, { "Aergwynt" }, "Food for Thought: routed in 230, row in 133" },
        { 110646, { "Misty_Marker_Etc2l3" }, "A Misty Past: no row" },
        { 110695, { "Lettice", "Thimm", "Zoengterbin" }, "A Call to Arms: routed in 209, rows in 175" },
        { 110754, { "Papala" }, "Sanguine Studies: routed in 209, row in 171" },
        { 110755, { "Abelard" }, "Secrets Unearthed: routed in 170, row in 172" },
        { 110756, { "Papala" }, "Rustproof: routed in 209, row in 171" },
        { 110773, { "Syzfrusk" }, "Sour Grapes: row is named Q_Syzfrusk" },
        { 110838, { "Sweetnix" }, "The Ink Thief: row is named Sweetnix_Rosycheeks" },
        { 110839, { "Abraham", "Bertrand", "Cutscene_Push_Trigger_Etc5l1", "Private_Area_Entrance_Etc5l1" }, "Private Eyes: rows carry other names and zones" },
        { 110840, { "Book_Etc5l2", "Cutscene_Push_Trigger_Etc5l2", "Inn_Exit_Etc5l2" }, "Mysteries of the Red Moon: no rows by these names" },
        { 110841, { "Coffer_Coffin_Push_Etc5l3" }, "Prophecy Inspection: row is named Etc5l3_Push_Coffin_Coffer" },
        { 110849, { "Gauwyn_The_Gannet", "Hildibrand", "Nashu_Mhakaracca", "Private_Area_Entrance_Etc5u1" }, "The Usual Suspect: placed rows carry Etc5u1_ names" },
    };
    return list;
}

std::optional<std::string> ReadFolded(std::string_view path)
{
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input)
    {
        return std::nullopt;
    }
    return Fold(std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()));
}

std::vector<bahamut::map::ScriptActorSpawnDefinition> AllProductionActors()
{
    bahamut::map::QueryScriptActors           query;
    bahamut::map::ActorSpawnDefinitionsResult result =
        query.GetActorSpawnDefinitions(bahamut::test::ProductionZoneRegistry(), std::nullopt);
    REQUIRE(result.Succeeded());
    return std::move(result.definitions);
}

} // namespace

TEST_CASE("Every routed quest actor name has a supplier in its zone", "[map][lua][quest][quest-placement-coverage]")
{
    bahamut::test::TestApplication application;
    auto*                          host = bahamut::map::MapEngineTestAccess::LuaHost(application.EngineForTest());
    REQUIRE(host != nullptr);
    const std::map<RouteKey, Route> routes = RegisteredRoutes(sol::state_view(host->RawState()));
    REQUIRE(!routes.empty());

    std::multimap<std::string, bahamut::map::ScriptActorSpawnDefinition> placed;
    for (bahamut::map::ScriptActorSpawnDefinition& actor : AllProductionActors())
    {
        const std::string name = Fold(actor.uniqueId);
        placed.emplace(name, std::move(actor));
    }

    std::set<std::string> handoffs;
    for (const auto& actor : bahamut::map::MakePrivateAreaHandoffScriptActors())
    {
        handoffs.insert(Fold(actor.actorName));
    }

    const auto supplied = [&](const std::uint32_t questId, const std::string& name)
    {
        const auto route = routes.find({ questId, name });
        if (route == routes.end())
        {
            return false;
        }
        if (handoffs.contains(name))
        {
            return true;
        }
        const auto [first, last] = placed.equal_range(name);
        return std::any_of(first, last, [&](const auto& row)
                           {
                               const auto& gate = row.second.requiredQuestIds;
                               return std::any_of(route->second.zones.begin(), route->second.zones.end(), [&](const auto& zone)
                                                  {
                                                      const auto [isOffer, zoneId] = zone;
                                                      const bool inZone            = row.second.zoneId == zoneId || BaseCityZone(row.second.zoneId) == zoneId;
                                                      // An offer is read by a player who does not hold the quest yet.
                                                      const bool visible = gate.empty() || (!isOffer && std::find(gate.begin(), gate.end(), questId) != gate.end());
                                                      return inZone && visible;
                                                  });
                           });
    };

    std::set<RouteKey> unsupplied;
    for (const auto& [key, route] : routes)
    {
        const std::uint32_t questId = key.first;
        const std::string&  name    = key.second;
        bool                found   = supplied(questId, name);
        for (const std::vector<std::string>& group : route.aliasGroups)
        {
            if (std::find(group.begin(), group.end(), name) == group.end())
            {
                continue;
            }
            found = found || std::any_of(group.begin(), group.end(), [&](const std::string& member)
                                         {
                                             return supplied(questId, member);
                                         });
        }
        if (!found)
        {
            unsupplied.insert(key);
        }
    }

    std::set<RouteKey> reviewed;
    for (const Unplaced& entry : ReviewedUnplaced())
    {
        std::optional<std::string> source;
        if (!entry.source.empty())
        {
            source = ReadFolded(entry.source);
            INFO(entry.source);
            REQUIRE(source.has_value());
        }
        for (const std::string& actorName : entry.names)
        {
            const RouteKey key{ entry.questId, Fold(actorName) };
            INFO("quest " << key.first << " actor " << actorName << ": " << entry.reason);
            CHECK(reviewed.insert(key).second);
            // A stale exception: the name is now supplied or no longer routed.
            CHECK(unsupplied.contains(key));
            if (source)
            {
                const std::string needle = entry.needle.empty() ? "'" + key.second + "'" : Fold(entry.needle);
                CHECK(source->find(needle) != std::string::npos);
            }
        }
    }

    for (const auto& [questId, name] : unsupplied)
    {
        INFO("quest " << questId << " routes " << name << " with no supplier");
        CHECK(reviewed.contains({ questId, name }));
    }
}

// Each of these names has a second row in another area, so the name scan alone
// cannot see one of them go.
TEST_CASE("Quest actors placed in two areas keep both placements", "[map][lua][quest][quest-placement-coverage]")
{
    CHECK(bahamut::test::ProductionScriptActorId(230, "Exc306_Second_Door") != 0);
    CHECK(bahamut::test::ProductionScriptActorId(230, "Exc306_Second_Door", "PrivateAreaMasterPast", 8) != 0);
    CHECK(bahamut::test::ProductionScriptActorId(150, "Cnj306_Wolf_Entry") != 0);
    CHECK(bahamut::test::ProductionScriptActorId(150, "Cnj306_Wolf_Entry", "PrivateAreaMasterPast", 0) != 0);
}
