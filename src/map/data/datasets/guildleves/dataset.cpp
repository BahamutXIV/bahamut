#include "data/datasets/guildleves/dataset.h"

#include "data/loader.h"
#include "guildleve_publisher_data.h"
#include "lua/map_lua_guildleve_data.h"
#include "lua/map_lua_item_data.h"
#include "yaml_parser.h"
#include "zone/aetheryte_spawn.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace bahamut::map::data::guildleves
{
namespace
{

using yaml::Node;

[[noreturn]] void bad(std::string_view field, std::string_view reason)
{
    throw std::runtime_error(std::string(field) + ": " + std::string(reason));
}

Node requiredNode(const Node& parent, std::string_view field)
{
    const Node value = parent[std::string(field)];
    if (!value || value.IsNull())
    {
        bad(field, "required non-NULL field");
    }
    return value;
}

template <typename T>
T Unsigned(const Node& value, std::string_view field, bool positive = false)
{
    if (!value.IsScalar() || (value.Tag() != "?" && value.Tag() != "tag:yaml.org,2002:int"))
    {
        bad(field, "requires an unsigned integer scalar");
    }
    const std::string scalar = value.Scalar();
    std::uint64_t     number = 0;
    const auto        result = std::from_chars(scalar.data(), scalar.data() + scalar.size(), number);
    if (result.ec != std::errc{} || result.ptr != scalar.data() + scalar.size() ||
        number > std::numeric_limits<T>::max() || (positive && number == 0))
    {
        bad(field, "unsigned integer is out of range");
    }
    return static_cast<T>(number);
}

template <typename T>
T uInt(const Node& parent, std::string_view field, bool positive = false)
{
    return Unsigned<T>(requiredNode(parent, field), field, positive);
}

double Number(const Node& parent, std::string_view field, bool positive = false)
{
    const Node value = requiredNode(parent, field);
    if (!value.IsScalar() || (value.Tag() != "?" && value.Tag() != "tag:yaml.org,2002:int" && value.Tag() != "tag:yaml.org,2002:float"))
    {
        bad(field, "requires a finite numeric scalar");
    }
    double number = 0;
    try
    {
        number = value.as<double>();
    }
    catch (const std::exception&)
    {
        bad(field, "requires a finite numeric scalar");
    }
    if (!std::isfinite(number) || (positive && number <= 0))
    {
        bad(field, "requires a finite positive value");
    }
    return number;
}

std::string String(const Node& parent, std::string_view field)
{
    const Node value = requiredNode(parent, field);
    if (!value.IsScalar())
    {
        bad(field, "requires a string scalar");
    }
    return value.as<std::string>();
}

void Sequence(const Node& value, std::string_view field)
{
    if (!value.IsSequence())
    {
        bad(field, "requires a sequence");
    }
}

template <typename T, std::size_t Size>
std::array<T, Size> uIntArray(const Node& value, std::string_view field)
{
    Sequence(value, field);
    if (value.size() != Size)
    {
        bad(field, "wrong sequence length");
    }
    std::array<T, Size> result{};
    for (std::size_t index = 0; index < Size; ++index)
    {
        result[index] = Unsigned<T>(value[index], std::string(field) + "[" + std::to_string(index) + "]");
    }
    return result;
}

std::vector<std::uint32_t> Ids(const Node& value, std::string_view field, bool allowZero = false)
{
    Sequence(value, field);
    std::vector<std::uint32_t> result;
    std::set<std::uint32_t>    seen;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        const std::string location = std::string(field) + "[" + std::to_string(index) + "]";
        const auto        id       = Unsigned<std::uint32_t>(value[index], location, !allowZero);
        if (!seen.insert(id).second)
        {
            bad(location, "duplicate ID");
        }
        result.push_back(id);
    }
    return result;
}

AimGroups Groups(const Node& value, std::string_view field)
{
    Sequence(value, field);
    if (value.size() != 4)
    {
        bad(field, "requires four aim groups");
    }
    AimGroups result;
    for (std::size_t index = 0; index < 4; ++index)
    {
        result[index] = Ids(value[index], std::string(field) + "[" + std::to_string(index) + "]");
    }
    return result;
}

std::vector<std::uint32_t> NonEmptyIds(const Node& value, std::string_view field)
{
    auto result = Ids(value, field);
    if (result.empty())
    {
        bad(field, "requires at least one ID");
    }
    return result;
}

bool Boolean(const Node& parent, std::string_view field)
{
    const Node value = requiredNode(parent, field);
    if (!value.IsScalar() || (value.Tag() != "?" && value.Tag() != "tag:yaml.org,2002:bool") || (value.Scalar() != "true" && value.Scalar() != "false"))
    {
        bad(field, "requires a Boolean");
    }
    return value.Scalar() == "true";
}

// Each stage lists the roster IDs released together. Stage zero spawns at the start.
std::vector<std::vector<std::uint32_t>> Stages(const Node& value)
{
    Sequence(value, "stages");
    if (value.size() < 2)
    {
        bad("stages", "requires at least two stages");
    }
    std::vector<std::vector<std::uint32_t>> result;
    std::set<std::uint32_t>                 seen;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        auto ids = NonEmptyIds(value[index], "stages[" + std::to_string(index) + "]");
        for (const auto id : ids)
        {
            if (!seen.insert(id).second)
            {
                bad("stages[" + std::to_string(index) + "]", "duplicate ID across stages");
            }
        }
        result.push_back(std::move(ids));
    }
    return result;
}

RunnerRule Runner(const Node& node)
{
    yaml::Fields(node, { "battle_npc_id", "flee_at", "hp_at_most", "speed_multiplier", "path", "stage", "marker" });
    RunnerRule result;
    result.battleNpcId = uInt<std::uint32_t>(node, "battle_npc_id", true);
    result.fleeAt      = uInt<std::uint16_t>(node, "flee_at");
    if (node["hp_at_most"])
    {
        const auto percent = uInt<std::uint8_t>(node, "hp_at_most", true);
        if (percent > 99)
        {
            bad("hp_at_most", "percent exceeds 99");
        }
        result.hpAtMost = percent;
    }
    // A zero defeat count leaves the HP threshold as the only trigger.
    if (result.fleeAt == 0 && !result.hpAtMost)
    {
        bad("flee_at", "zero requires hp_at_most");
    }
    if (node["speed_multiplier"])
    {
        result.speedMultiplier = Number(node, "speed_multiplier", true);
        if (result.speedMultiplier < 1.0 || result.speedMultiplier > 6.0)
        {
            bad("speed_multiplier", "requires a value from 1 to 6");
        }
    }
    const Node path = requiredNode(node, "path");
    Sequence(path, "path");
    if (path.size() < 2)
    {
        bad("path", "requires at least two points");
    }
    for (std::size_t index = 0; index < path.size(); ++index)
    {
        const Node point = path[index];
        yaml::Fields(point, { "x", "y", "z" });
        result.path.push_back({ Number(point, "x"), Number(point, "y"), Number(point, "z") });
    }
    result.stage  = uInt<std::uint16_t>(node, "stage", true);
    result.marker = uInt<std::uint8_t>(node, "marker");
    if (result.marker > 2)
    {
        bad("marker", "requires a marker index 0 to 2");
    }
    return result;
}

RevealRules Reveal(const Node& node)
{
    yaml::Fields(node, { "real_pairs", "pairs" });
    RevealRules result;
    result.realPairs = uInt<std::uint8_t>(node, "real_pairs", true);
    const Node pairs = requiredNode(node, "pairs");
    Sequence(pairs, "pairs");
    std::set<std::uint32_t> seen;
    for (std::size_t index = 0; index < pairs.size(); ++index)
    {
        const std::string location = "pairs[" + std::to_string(index) + "]";
        const Node        pair     = pairs[index];
        yaml::Fields(pair, { "decoys", "revealed" });
        RevealPair value;
        value.decoys   = NonEmptyIds(requiredNode(pair, "decoys"), location + ".decoys");
        value.revealed = NonEmptyIds(requiredNode(pair, "revealed"), location + ".revealed");
        if (value.decoys.size() != value.revealed.size())
        {
            bad(location, "decoys and revealed differ in size");
        }
        for (const auto* ids : { &value.decoys, &value.revealed })
        {
            for (const auto id : *ids)
            {
                if (!seen.insert(id).second)
                {
                    bad(location, "duplicate ID across pairs");
                }
            }
        }
        result.pairs.push_back(std::move(value));
    }
    if (result.pairs.empty() || result.realPairs > result.pairs.size())
    {
        bad("real_pairs", "requires 1 to the number of pairs");
    }
    return result;
}

std::vector<HuntDrop> Drops(const Node& value)
{
    Sequence(value, "drops");
    if (value.size() == 0)
    {
        bad("drops", "requires at least one rule");
    }
    std::vector<HuntDrop>  result;
    std::set<std::uint8_t> seen;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        try
        {
            const Node rule = value[index];
            yaml::Fields(rule, { "aim_slot", "chance", "min", "max" });
            HuntDrop drop;
            drop.aimSlot       = uInt<std::uint8_t>(rule, "aim_slot");
            drop.chancePercent = uInt<std::uint8_t>(rule, "chance", true);
            drop.minimum       = uInt<std::uint16_t>(rule, "min", true);
            drop.maximum       = uInt<std::uint16_t>(rule, "max", true);
            if (drop.aimSlot > 3 || drop.chancePercent > 100 || drop.minimum > drop.maximum || drop.maximum > 50 || !seen.insert(drop.aimSlot).second)
            {
                bad("drops[" + std::to_string(index) + "]", "aim/chance/quantity/duplicate mismatch");
            }
            result.push_back(drop);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("drops[" + std::to_string(index) + "]: " + error.what());
        }
    }
    return result;
}

std::vector<std::uint8_t> StageMarkers(const Node& value)
{
    Sequence(value, "stage_markers");
    std::vector<std::uint8_t> result;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        const auto marker = Unsigned<std::uint8_t>(value[index], "stage_markers");
        if (marker > 2)
        {
            bad("stage_markers", "requires marker indexes 0 to 2");
        }
        result.push_back(marker);
    }
    return result;
}

std::vector<RunnerRule> Runners(const Node& value)
{
    Sequence(value, "runners");
    if (value.size() < 2)
    {
        bad("runners", "requires at least two runners; one uses runner");
    }
    std::vector<RunnerRule> result;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        try
        {
            result.push_back(Runner(value[index]));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error("runners[" + std::to_string(index) + "]: " + error.what());
        }
    }
    return result;
}

std::vector<AddRule> Adds(const Node& value)
{
    Sequence(value, "adds");
    if (value.size() == 0)
    {
        bad("adds", "requires at least one rule");
    }
    std::vector<AddRule> result;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        const std::string location = "adds[" + std::to_string(index) + "]";
        try
        {
            const Node rule = value[index];
            yaml::Fields(rule, { "ids", "repeat_ids", "on", "watch", "hp_at_most", "aim_slot", "at_least", "cooldown", "on_death", "hold_completion", "point", "credit_aim" });
            AddRule add;
            add.ids = NonEmptyIds(requiredNode(rule, "ids"), "ids");
            if (rule["repeat_ids"])
            {
                add.repeatIds = NonEmptyIds(requiredNode(rule, "repeat_ids"), "repeat_ids");
            }
            const auto on = String(rule, "on");
            if (on == "health")
            {
                add.trigger  = AddTrigger::Health;
                add.watch    = uInt<std::uint32_t>(rule, "watch", true);
                add.hpAtMost = uInt<std::uint8_t>(rule, "hp_at_most", true);
                if (add.hpAtMost > 99 || rule["aim_slot"] || rule["at_least"])
                {
                    bad("hp_at_most", "requires a percent from 1 to 99 and no kill fields");
                }
            }
            else if (on == "kills")
            {
                add.trigger = AddTrigger::Kills;
                add.aimSlot = uInt<std::uint8_t>(rule, "aim_slot");
                add.atLeast = uInt<std::uint16_t>(rule, "at_least", true);
                if (add.aimSlot > 3 || rule["watch"] || rule["hp_at_most"] || rule["on_death"])
                {
                    bad("aim_slot", "requires an aim 0 to 3 and no health fields");
                }
            }
            else if (on == "aims")
            {
                add.trigger = AddTrigger::Aims;
                if (rule["watch"] || rule["hp_at_most"] || rule["aim_slot"] || rule["at_least"] || rule["on_death"])
                {
                    bad("on", "aims takes no trigger fields");
                }
            }
            else if (on == "aim")
            {
                add.trigger = AddTrigger::Aim;
                add.aimSlot = uInt<std::uint8_t>(rule, "aim_slot");
                if (add.aimSlot > 3 || rule["watch"] || rule["hp_at_most"] || rule["at_least"] || rule["on_death"])
                {
                    bad("aim_slot", "requires an aim 0 to 3 and no other trigger fields");
                }
            }
            else if (on == "point")
            {
                add.trigger = AddTrigger::Point;
                add.point   = uInt<std::uint8_t>(rule, "point");
                if (rule["watch"] || rule["hp_at_most"] || rule["aim_slot"] || rule["at_least"] || rule["on_death"])
                {
                    bad("on", "point takes only its point index");
                }
            }
            else
            {
                bad("on", "requires health, kills, aims, aim or point");
            }
            if (rule["point"] && add.trigger != AddTrigger::Point)
            {
                bad("point", "only valid for a point rule");
            }
            if (rule["cooldown"])
            {
                add.cooldown = uInt<std::uint16_t>(rule, "cooldown", true);
            }
            if (rule["on_death"])
            {
                add.onDeath = Boolean(rule, "on_death");
            }
            if (rule["hold_completion"])
            {
                add.holdsCompletion = Boolean(rule, "hold_completion");
            }
            if (rule["credit_aim"])
            {
                add.creditAim = uInt<std::uint8_t>(rule, "credit_aim", true);
                if (*add.creditAim > 3)
                {
                    bad("credit_aim", "requires an aim 0 to 3");
                }
            }
            if (!add.repeatIds.empty() && add.cooldown == 0)
            {
                bad("repeat_ids", "requires a cooldown");
            }
            result.push_back(std::move(add));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(location + ": " + error.what());
        }
    }
    return result;
}

std::vector<AllyRule> Allies(const Node& value)
{
    Sequence(value, "allies");
    if (value.size() == 0)
    {
        bad("allies", "requires at least one ally");
    }
    std::vector<AllyRule> result;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        const Node node = value[index];
        yaml::Fields(node, { "battle_npc_id", "fail_on_death" });
        AllyRule ally;
        ally.battleNpcId = uInt<std::uint32_t>(node, "battle_npc_id", true);
        if (node["fail_on_death"])
        {
            ally.failOnDeath = Boolean(node, "fail_on_death");
        }
        result.push_back(ally);
    }
    return result;
}

std::vector<PointRule> Points(const Node& value)
{
    Sequence(value, "points");
    if (value.size() == 0 || value.size() > 255)
    {
        bad("points", "requires 1 to 255 points");
    }
    std::vector<PointRule> result;
    for (std::size_t index = 0; index < value.size(); ++index)
    {
        const std::string location = "points[" + std::to_string(index) + "]";
        try
        {
            const Node node = value[index];
            yaml::Fields(node, { "x", "y", "z", "trigger", "radius", "chance", "credit", "ids", "trap_ids", "after", "needs_supply", "protect" });
            PointRule point;
            point.x            = Number(node, "x");
            point.y            = Number(node, "y");
            point.z            = Number(node, "z");
            const auto trigger = String(node, "trigger");
            if (trigger != "examine" && trigger != "proximity")
            {
                bad("trigger", "requires examine or proximity");
            }
            point.proximity = trigger == "proximity";
            if (point.proximity != static_cast<bool>(node["radius"]))
            {
                bad("radius", "required by a proximity point and only valid for one");
            }
            if (point.proximity)
            {
                point.radius = Number(node, "radius", true);
            }
            if (node["chance"])
            {
                point.chance = uInt<std::uint8_t>(node, "chance", true);
                if (point.chance > 100)
                {
                    bad("chance", "requires a percent from 1 to 100");
                }
            }
            if (node["credit"])
            {
                point.credit = uInt<std::uint8_t>(node, "credit");
                if (*point.credit > 3)
                {
                    bad("credit", "requires an aim 0 to 3");
                }
            }
            if (node["ids"])
            {
                point.ids = NonEmptyIds(requiredNode(node, "ids"), "ids");
            }
            if (node["trap_ids"])
            {
                point.trapIds = NonEmptyIds(requiredNode(node, "trap_ids"), "trap_ids");
            }
            if (node["after"])
            {
                point.after = uInt<std::uint8_t>(node, "after");
                if (*point.after >= index)
                {
                    bad("after", "requires an earlier point");
                }
            }
            point.needsSupply = node["needs_supply"] && Boolean(node, "needs_supply");
            point.protect     = node["protect"] && Boolean(node, "protect");
            // A miss always has a consequence, and only a point that can miss has one.
            if ((point.chance < 100) == point.trapIds.empty())
            {
                bad("trap_ids", "required by a point that can miss and only valid for one");
            }
            if (point.protect && point.ids.empty())
            {
                bad("protect", "requires IDs");
            }
            result.push_back(std::move(point));
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(location + ": " + error.what());
        }
    }
    return result;
}

SupplyRules Supply(const Node& node)
{
    yaml::Fields(node, { "ids", "maximum", "command" });
    SupplyRules result;
    result.ids     = NonEmptyIds(requiredNode(node, "ids"), "supply.ids");
    result.maximum = uInt<std::uint8_t>(node, "maximum", true);
    if (node["command"])
    {
        result.command = uInt<std::uint32_t>(node, "command", true);
        // The client offers a non-player target command only for variations 40000 to 49999.
        if (*result.command < 40000 || *result.command > 49999)
        {
            bad("supply.command", "requires a non-player target variation");
        }
    }
    return result;
}

SurviveRules Survive(const Node& node)
{
    yaml::Fields(node, { "seconds", "radius", "x", "y", "z", "waves", "final" });
    SurviveRules result;
    result.seconds   = uInt<std::uint16_t>(node, "seconds", true);
    result.radius    = Number(node, "radius", true);
    result.x         = Number(node, "x");
    result.y         = Number(node, "y");
    result.z         = Number(node, "z");
    const Node waves = requiredNode(node, "waves");
    Sequence(waves, "survive.waves");
    if (waves.size() == 0)
    {
        bad("survive.waves", "requires at least one wave");
    }
    for (std::size_t index = 0; index < waves.size(); ++index)
    {
        const std::string location = "survive.waves[" + std::to_string(index) + "]";
        const Node        wave     = waves[index];
        yaml::Fields(wave, { "at", "choices" });
        SurviveWave entry;
        entry.at = uInt<std::uint16_t>(wave, "at");
        if (entry.at >= result.seconds || (!result.waves.empty() && entry.at <= result.waves.back().at))
        {
            bad(location + ".at", "requires rising times inside the defense");
        }
        const Node choices = requiredNode(wave, "choices");
        Sequence(choices, location + ".choices");
        if (choices.size() == 0)
        {
            bad(location + ".choices", "requires at least one choice");
        }
        for (std::size_t choice = 0; choice < choices.size(); ++choice)
        {
            entry.choices.push_back(NonEmptyIds(choices[choice], location + ".choices[" + std::to_string(choice) + "]"));
        }
        result.waves.push_back(std::move(entry));
    }
    if (node["final"])
    {
        result.finalIds = NonEmptyIds(requiredNode(node, "final"), "survive.final");
    }
    return result;
}

constexpr std::uint16_t kMaxFactionCredits = 9999;

FactionRules Faction(const Node& node)
{
    yaml::Fields(node, { "id", "credit_reward", "credit_cost" });
    FactionRules result;
    result.id = uInt<std::uint8_t>(node, "id", true);
    if (result.id > 3)
    {
        bad("faction.id", "requires a faction from 1 to 3");
    }
    if (node["credit_reward"])
    {
        result.creditReward = uInt<std::uint16_t>(node, "credit_reward");
    }
    if (node["credit_cost"])
    {
        result.creditCost = uInt<std::uint16_t>(node, "credit_cost");
    }
    if (result.creditReward > kMaxFactionCredits || result.creditCost.value_or(0) > kMaxFactionCredits)
    {
        bad("faction", "credit amount exceeds 9999");
    }
    return result;
}

ObjectiveMode Mode(std::string_view value)
{
    if (value == "kill_all")
    {
        return ObjectiveMode::KillAll;
    }
    if (value == "kill_for_items")
    {
        return ObjectiveMode::KillForItems;
    }
    if (value == "kill_and_collect")
    {
        return ObjectiveMode::KillAndCollect;
    }
    if (value == "collect")
    {
        return ObjectiveMode::Collect;
    }
    if (value == "interact")
    {
        return ObjectiveMode::Interact;
    }
    if (value == "tutorial")
    {
        return ObjectiveMode::Tutorial;
    }
    if (value == "gather_items")
    {
        return ObjectiveMode::GatherItems;
    }
    if (value == "gather_points")
    {
        return ObjectiveMode::GatherPoints;
    }
    bad("objective_mode", "unsupported mode");
}

bool Fieldcraft(ObjectiveMode mode)
{
    return mode == ObjectiveMode::GatherItems || mode == ObjectiveMode::GatherPoints;
}

bool Roster(ObjectiveMode mode)
{
    return mode == ObjectiveMode::KillAll || mode == ObjectiveMode::KillForItems ||
           mode == ObjectiveMode::KillAndCollect;
}

void Validate(const Placement& p, const MapLuaGuildleveEntry& c, const ValidationContext& context)
{
    const std::array<int, 4>           aims{ c.aim1, c.aim2, c.aim3, c.aim4 };
    const std::array<std::uint32_t, 4> items{ c.item1, c.item2, c.item3, c.item4 };
    const std::array<std::uint32_t, 4> mobs{ c.mob1, c.mob2, c.mob3, c.mob4 };
    const auto                         itemKnown = [&](std::uint32_t id)
    {
        return id == 0 || std::any_of(context.items.begin(), context.items.end(), [id](const MapLuaItemEntry& item)
                                      {
                                          return item.itemId == id;
                                      });
    };
    const auto classKnown = [&](std::uint32_t id)
    {
        if (!context.actorClasses.contains(id))
        {
            bad("actor_class_id", "unknown native catalog ID " + std::to_string(id));
        }
    };
    if (std::any_of(aims.begin(), aims.end(), [](int aim)
                    {
                        return aim < 0;
                    }))
    {
        bad("catalog.aim", "negative aim");
    }
    if (std::any_of(items.begin(), items.end(), [&](auto item)
                    {
                        return !itemKnown(item);
                    }))
    {
        bad("catalog.item", "unknown native item ID");
    }
    const bool anyItems = std::any_of(items.begin(), items.end(), [](auto value)
                                      {
                                          return value != 0;
                                      });
    const bool anyMobs  = std::any_of(mobs.begin(), mobs.end(), [](auto value)
                                      {
                                         return value != 0;
                                      });
    const bool anyAims  = std::any_of(aims.begin(), aims.end(), [](auto value)
                                      {
                                         return value > 0;
                                      });
    if (p.faction)
    {
        // Faction rows carry a credit cost, so only the faction block admits it.
        if (c.timeLimit == 0 || (c.level != 20 && c.level != 30 && c.level != 40 && c.level != 50) ||
            c.classType != 1 || p.faction->id != GuildlevePublisherFaction(c.authority, c.objective))
        {
            bad("faction", "catalog row is not a supported faction row of that faction");
        }
    }
    else if (c.factionCreditRequired != 0 || c.timeLimit == 0 ||
             (c.level != 1 && c.level != 5 && c.level != 10 && c.level != 20 && c.level != 30 && c.level != 40 && !(c.level == 100 && p.encounterLevel)))
    {
        // A level-100 row is admitted only with the encounter_level cap checked below.
        bad("catalog", "unsupported regional row");
    }
    if (p.encounterLevel && (c.level != 100 || *p.encounterLevel == 0 || *p.encounterLevel > 50))
    {
        bad("encounter_level", "requires a level-100 catalog row and value 1..50");
    }
    const auto            campId = p.campOverride.value_or(c.aetheryte);
    const AetheryteSpawn* camp   = context.aetherytes.Lookup(campId);
    if (!camp || (p.campOverride && *p.campOverride == c.aetheryte))
    {
        bad("camp_override", "invalid effective native Aetheryte " + std::to_string(campId));
    }
    for (const Marker& marker : p.markers)
    {
        if (marker.zoneId != camp->zoneId)
        {
            bad("markers.zone_id", "does not match effective native camp zone " + std::to_string(camp->zoneId));
        }
    }
    const auto mode = p.objectiveMode;
    if (Roster(mode) && c.classType != 1)
    {
        bad("objective_mode", "roster mode requires class_type 1");
    }
    if (mode == ObjectiveMode::KillAll)
    {
        const bool optedIn = p.killObjectiveCodes && std::find(p.killObjectiveCodes->begin(), p.killObjectiveCodes->end(), c.objective) != p.killObjectiveCodes->end();
        // A point aim names the item it finds.
        // A point or supply leve may show its key item in slot 4.
        bool strayItem = false;
        for (std::size_t slot = 0; slot < 4; ++slot)
        {
            const bool display = slot == 3 && aims[slot] == 0 && (p.points || p.supply);
            const bool cleared = p.clearCreditAim == slot;
            strayItem          = strayItem || (items[slot] != 0 && !IsPointAim(p, slot) && !cleared && !display);
        }
        if (strayItem || (c.objective != 10011 && !optedIn))
        {
            bad("kill_objective_codes", "clear mode/catalog objective mismatch");
        }
        if (p.killObjectiveCodes && std::find(p.killObjectiveCodes->begin(), p.killObjectiveCodes->end(), 0) != p.killObjectiveCodes->end() &&
            (p.killObjectiveCodes->size() != 1 || c.objective != 0 || !anyAims || !anyMobs))
        {
            bad("kill_objective_codes", "invalid objective-zero opt-in");
        }
    }
    else if (p.killObjectiveCodes)
    {
        bad("kill_objective_codes", "only valid for roster clear");
    }
    // A held completion is the collect-then-summon shape the client files under objective 10051.
    if (mode == ObjectiveMode::KillForItems && ((c.objective != 10021 && !(c.objective == 10051 && HoldsCompletion(p))) || !p.targetBattleNpcIdsByAim))
    {
        bad("objective_mode", "item roster requires objective 10021 and explicit projections");
    }
    if (mode == ObjectiveMode::KillAndCollect && (c.objective != 10041 || c.item4 == 0 || !p.targetBattleNpcIdsByAim))
    {
        bad("objective_mode", "mixed roster requires objective 10041 and slot-4 item");
    }
    if (mode == ObjectiveMode::Collect && (c.classType != 1 || c.objective != 10021 || !anyItems || anyMobs))
    {
        bad("objective_mode", "collection catalog mismatch");
    }
    if (mode == ObjectiveMode::Interact && (c.classType != 1 || c.objective != 10051 || aims[0] <= 0 || aims[1] || aims[2] || aims[3] || anyItems || anyMobs))
    {
        bad("objective_mode", "interaction catalog mismatch");
    }
    if (mode == ObjectiveMode::Tutorial && (c.classType != 1 || c.objective || anyAims || anyItems || anyMobs))
    {
        bad("objective_mode", "tutorial catalog mismatch");
    }
    if (Fieldcraft(mode) && (c.classType != 2 || (c.skill != 39 && c.skill != 40 && c.skill != 41) ||
                             (mode == ObjectiveMode::GatherItems ? c.objective != 11021 : (c.objective != 11011 && c.objective != 11013 && c.objective != 11014))))
    {
        bad("objective_mode", "fieldcraft catalog mismatch");
    }
    // A defense with no aim completes when its clock runs out.
    if (!anyAims && mode != ObjectiveMode::Tutorial && !p.survive)
    {
        bad("catalog.aim", "requires a positive aim");
    }

    AimGroups classes;
    if (p.targetActorClassesByAim)
    {
        classes = *p.targetActorClassesByAim;
    }
    if (p.targetActorClasses)
    {
        if (std::count_if(aims.begin(), aims.end(), [](int aim)
                          {
                              return aim > 0;
                          }) != 1)
        {
            bad("target_actor_classes", "legacy mapping requires one active aim");
        }
        const auto aim = std::find_if(aims.begin(), aims.end(), [](int value)
                                      {
                                          return value > 0;
                                      }) -
                         aims.begin();
        classes[aim]   = *p.targetActorClasses;
    }
    // Director blocks reshape how many roster IDs a catalog aim stands for.
    std::set<std::uint32_t>    rosterIds;
    std::set<std::uint32_t>    revealedIds;
    std::array<std::size_t, 4> expectedAims{};
    if (p.targetBattleNpcIdsByAim)
    {
        for (const auto& group : *p.targetBattleNpcIdsByAim)
        {
            rosterIds.insert(group.begin(), group.end());
        }
        std::array<std::size_t, 4> perPair{};
        if (p.reveal)
        {
            for (std::size_t index = 0; index < p.reveal->pairs.size(); ++index)
            {
                const auto&                pair = p.reveal->pairs[index];
                std::array<std::size_t, 4> counts{};
                for (const auto id : pair.revealed)
                {
                    std::size_t aim = 0;
                    while (aim < 4 && std::find((*p.targetBattleNpcIdsByAim)[aim].begin(), (*p.targetBattleNpcIdsByAim)[aim].end(), id) == (*p.targetBattleNpcIdsByAim)[aim].end())
                    {
                        ++aim;
                    }
                    if (aim == 4)
                    {
                        bad("reveal.pairs[" + std::to_string(index) + "].revealed", "ID is not a roster member");
                    }
                    ++counts[aim];
                    revealedIds.insert(id);
                }
                for (const auto id : pair.decoys)
                {
                    if (rosterIds.contains(id) || std::any_of(p.markers.begin(), p.markers.end(), [id](const Marker& marker)
                                                              {
                                                                  return marker.anchorBattleNpcId == id;
                                                              }))
                    {
                        bad("reveal.pairs[" + std::to_string(index) + "].decoys", "decoy is a roster member or marker anchor");
                    }
                }
                if (index == 0)
                {
                    perPair = counts;
                }
                else if (counts != perPair)
                {
                    bad("reveal.pairs[" + std::to_string(index) + "]", "pair composition differs from the first pair");
                }
            }
        }
        std::size_t running = 0;
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            std::size_t count = (*p.targetBattleNpcIdsByAim)[aim].size();
            if (p.reveal)
            {
                count -= perPair[aim] * (p.reveal->pairs.size() - p.reveal->realPairs);
            }
            if (p.aimIncludesEarlier && aims[aim] > 0)
            {
                running += count;
                count = running;
            }
            expectedAims[aim] = count;
        }
    }
    const auto dropFor = [&](std::size_t aim) -> const HuntDrop*
    {
        if (!p.drops)
        {
            return nullptr;
        }
        const auto found = std::find_if(p.drops->begin(), p.drops->end(), [aim](const HuntDrop& drop)
                                        {
                                            return drop.aimSlot == aim;
                                        });
        return found == p.drops->end() ? nullptr : &*found;
    };
    if (p.drops)
    {
        for (const auto& drop : *p.drops)
        {
            if (aims[drop.aimSlot] <= 0 || items[drop.aimSlot] == 0)
            {
                bad("drops", "rule targets an aim without a catalog item");
            }
        }
    }
    std::map<std::uint32_t, std::size_t> classAims;
    std::set<std::uint32_t>              projections;
    for (std::size_t aim = 0; aim < 4; ++aim)
    {
        // Imported display references may remain in zero-count catalog slots.
        // Their placement classes and projections still have to be empty.
        // An item aim names its item; the catalog may leave its display mob empty.
        // A point aim is found, not fought, so it has no display mob, class or projection.
        const bool pointAim = IsPointAim(p, aim);
        if (pointAim && (aims[aim] <= 0 || !classes[aim].empty() || (p.targetBattleNpcIdsByAim && !(*p.targetBattleNpcIdsByAim)[aim].empty())))
        {
            bad("points.credit", "a point aim requires an active catalog aim and no classes or projections");
        }
        // A clear-credited aim is an item the fight yields, so it has no roster of its own either.
        const bool clearAim = p.clearCreditAim == aim;
        if (clearAim && (aims[aim] <= 0 || items[aim] == 0 || pointAim || !classes[aim].empty() ||
                         (p.targetBattleNpcIdsByAim && !(*p.targetBattleNpcIdsByAim)[aim].empty())))
        {
            bad("clear_credit_aim", "requires an active item aim without classes or projections");
        }
        const bool unfought = pointAim || clearAim;
        if (Roster(mode) && mode != ObjectiveMode::KillForItems && aims[aim] > 0 && !mobs[aim] && !unfought)
        {
            bad("catalog.mob", "roster display target/catalog aim mismatch");
        }
        if (Roster(mode) && !unfought && (classes[aim].empty() != (aims[aim] == 0)))
        {
            bad("target_actor_classes_by_aim[" + std::to_string(aim) + "]", "catalog aim mismatch");
        }
        for (auto id : classes[aim])
        {
            classKnown(id);
            const auto [found, inserted] = classAims.emplace(id, aim);
            if (!inserted && found->second != aim && !p.targetBattleNpcIdsByAim)
            {
                bad("target_battle_npc_ids_by_aim", "repeated cross-aim classes require explicit projections");
            }
        }
        if (p.targetBattleNpcIdsByAim)
        {
            const auto& ids  = (*p.targetBattleNpcIdsByAim)[aim];
            const auto* drop = dropFor(aim);
            if (!unfought && (drop ? (ids.empty() || ids.size() * drop->maximum < static_cast<std::size_t>(aims[aim]))
                                   : expectedAims[aim] != static_cast<std::size_t>(aims[aim])))
            {
                bad("target_battle_npc_ids_by_aim[" + std::to_string(aim) + "]", "count does not match catalog aim");
            }
            for (auto id : ids)
            {
                if (!projections.insert(id).second)
                {
                    bad("target_battle_npc_ids_by_aim", "projection assigned more than once");
                }
                for (const Marker& marker : p.markers)
                {
                    if (marker.anchorBattleNpcId == id)
                    {
                        bad("markers.anchor_battle_npc_id", "anchor is an objective projection");
                    }
                }
            }
        }
        if (mode == ObjectiveMode::KillForItems && aims[aim] > 0 && !items[aim])
        {
            bad("catalog.item", "roster acquisition same-slot mismatch");
        }
        if (mode == ObjectiveMode::Collect && ((aims[aim] > 0 && (!items[aim] || mobs[aim])) || (aims[aim] == 0 && (items[aim] || mobs[aim]))))
        {
            bad("catalog.item", "collection same-slot mismatch");
        }
    }
    if (p.gatheringSources)
    {
        std::array<bool, 4> bound{};
        for (const auto& source : *p.gatheringSources)
        {
            classKnown(source.actorClassId);
            // Point existence/class/skill belongs to later live composition.
            if (aims[source.aimSlot] <= 0)
            {
                bad("gathering_sources.aim_slot", "inactive catalog aim");
            }
            bound[source.aimSlot] = true;
        }
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            if (bound[aim] != (aims[aim] > 0) || mobs[aim] || (mode == ObjectiveMode::GatherItems && aims[aim] > 0 && !items[aim]) || (aims[aim] == 0 && items[aim]))
            {
                bad("gathering_sources", "catalog aim/item/mob mismatch");
            }
        }
    }
    if (p.interactionSources)
    {
        std::array<std::size_t, 4> counts{};
        for (const auto& source : *p.interactionSources)
        {
            classKnown(source.actorClassId);
            if (!itemKnown(source.itemId))
            {
                bad("interaction_sources.item_id", "unknown native item");
            }
            if (source.aimSlot != 255)
            {
                if (aims[source.aimSlot] <= 0)
                {
                    bad("interaction_sources.aim_slot", "inactive catalog aim");
                }
                ++counts[source.aimSlot];
            }
            if (mode == ObjectiveMode::Collect && (source.aimSlot == 255 || source.itemId != items[source.aimSlot] || source.quantity != 1))
            {
                bad("interaction_sources", "collection same-slot item/quantity mismatch");
            }
            if (mode != ObjectiveMode::Collect && (source.itemId || source.quantity))
            {
                bad("interaction_sources.item_id", "interaction/tutorial cannot award items");
            }
            if ((mode == ObjectiveMode::Interact && source.aimSlot != 0) || (mode == ObjectiveMode::Tutorial && source.aimSlot != 255))
            {
                bad("interaction_sources.aim_slot", "mode mismatch");
            }
        }
        if (mode != ObjectiveMode::Tutorial)
        {
            for (std::size_t aim = 0; aim < 4; ++aim)
            {
                if (counts[aim] != static_cast<std::size_t>(aims[aim]))
                {
                    bad("interaction_sources", "stage count/catalog aim mismatch");
                }
            }
        }
    }
    if (p.mixedItemDrops)
    {
        for (const auto& drop : *p.mixedItemDrops)
        {
            const auto& ids = (*p.targetBattleNpcIdsByAim)[drop.aimSlot];
            if (drop.itemId != c.item4 || !itemKnown(drop.itemId) || std::find(ids.begin(), ids.end(), drop.battleNpcId) == ids.end())
            {
                bad("mixed_item_drops", "same-slot projection/catalog item mismatch");
            }
            // A revealed ID may never spawn, so it cannot be the only source of the item.
            if (revealedIds.contains(drop.battleNpcId))
            {
                bad("mixed_item_drops", "item source is a revealed ID");
            }
        }
    }
    // Roster members an add rule or an ally entry spawns. They belong to no stage.
    std::set<std::uint32_t> laterIds;
    const auto              isAnchor = [&](std::uint32_t id)
    {
        return std::any_of(p.markers.begin(), p.markers.end(), [id](const Marker& marker)
                           {
                               return marker.anchorBattleNpcId == id;
                           });
    };
    if (p.adds)
    {
        for (std::size_t index = 0; index < p.adds->size(); ++index)
        {
            const auto&       add      = (*p.adds)[index];
            const std::string location = "adds[" + std::to_string(index) + "]";
            bool              anyAim   = false;
            for (const auto id : add.ids)
            {
                anyAim = anyAim || rosterIds.contains(id);
                if (revealedIds.contains(id) || isAnchor(id) || IsRevealDecoy(p, id) || !laterIds.insert(id).second)
                {
                    bad(location + ".ids", "ID is revealed, an anchor, a decoy or in another rule");
                }
            }
            for (const auto id : add.repeatIds)
            {
                if (rosterIds.contains(id) || isAnchor(id) || IsRevealDecoy(p, id) || !laterIds.insert(id).second)
                {
                    bad(location + ".repeat_ids", "repeat IDs belong to no aim and no other rule");
                }
            }
            // A counted member spawns once. Only ambient actors respawn on a cooldown.
            if (add.cooldown != 0 && anyAim && add.repeatIds.empty())
            {
                bad(location + ".cooldown", "a repeating rule with aim members requires repeat_ids");
            }
            // A protected point spawn is watched for the hit that calls its reinforcements.
            const bool protectedWatch = p.points && std::any_of(p.points->begin(), p.points->end(), [&add](const PointRule& point)
                                                                {
                                                                    return point.protect && std::find(point.ids.begin(), point.ids.end(), add.watch) != point.ids.end();
                                                                });
            if (add.trigger == AddTrigger::Health && ((!rosterIds.contains(add.watch) && !protectedWatch) || add.hpAtMost == 0))
            {
                bad(location + ".watch", "requires a roster member and a threshold");
            }
            if (add.trigger == AddTrigger::Kills && (aims[add.aimSlot] <= 0 || add.atLeast > aims[add.aimSlot]))
            {
                bad(location + ".aim_slot", "requires an active aim and a count within it");
            }
            if (add.trigger == AddTrigger::Aim && !IsPointAim(p, add.aimSlot))
            {
                bad(location + ".aim_slot", "requires a point aim");
            }
            if (add.trigger == AddTrigger::Point && (!p.points || add.point >= p.points->size()))
            {
                bad(location + ".point", "requires a point index");
            }
            if (add.holdsCompletion && ((add.trigger != AddTrigger::Aims && add.trigger != AddTrigger::Aim) || anyAim || add.cooldown != 0))
            {
                bad(location + ".hold_completion", "requires a one-time ambient summon on the aims");
            }
            // The credited row has a catalog item but no catalog count.
            if (add.creditAim && (!add.holdsCompletion || aims[*add.creditAim] != 0 || items[*add.creditAim] == 0))
            {
                bad(location + ".credit_aim", "requires a held rule and an item aim without a catalog count");
            }
        }
    }
    if (p.allies)
    {
        for (const auto& ally : *p.allies)
        {
            if (revealedIds.contains(ally.battleNpcId) || isAnchor(ally.battleNpcId) || IsRevealDecoy(p, ally.battleNpcId) ||
                !laterIds.insert(ally.battleNpcId).second)
            {
                bad("allies", "ally is revealed, an anchor, a decoy or repeats");
            }
        }
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            const auto& ids    = (*p.targetBattleNpcIdsByAim)[aim];
            const auto  allies = std::count_if(ids.begin(), ids.end(), [&](std::uint32_t id)
                                               {
                                                  return std::any_of(p.allies->begin(), p.allies->end(), [id](const AllyRule& ally)
                                                                     {
                                                                         return ally.battleNpcId == id;
                                                                     });
                                               });
            if (allies != 0 && static_cast<std::size_t>(allies) != ids.size())
            {
                bad("allies", "an aim holding an ally holds only allies");
            }
        }
    }
    // Point, supply and defense spawns belong to no stage and to no other rule.
    const auto claim = [&](const std::string& where, std::uint32_t id, bool ambient)
    {
        if (revealedIds.contains(id) || isAnchor(id) || IsRevealDecoy(p, id) || (ambient && rosterIds.contains(id)) || !laterIds.insert(id).second)
        {
            bad(where, "ID " + std::to_string(id) + " is revealed, an anchor, a decoy, repeats or an ambient roster member");
        }
    };
    if (p.points)
    {
        std::array<std::size_t, 4> credits{};
        for (std::size_t index = 0; index < p.points->size(); ++index)
        {
            const auto&       point    = (*p.points)[index];
            const std::string location = "points[" + std::to_string(index) + "]";
            for (const auto id : point.ids)
            {
                claim(location + ".ids", id, false);
            }
            for (const auto id : point.trapIds)
            {
                claim(location + ".trap_ids", id, true);
            }
            if (point.credit)
            {
                ++credits[*point.credit];
            }
            // A protected spawn is released by a health rule. A counted member must stay killable.
            if (point.protect && std::any_of(point.ids.begin(), point.ids.end(), [&](std::uint32_t id)
                                             {
                                                 return rosterIds.contains(id);
                                             }))
            {
                bad(location + ".protect", "requires ambient IDs");
            }
            // Without a health rule watching it, a protected spawn never falls and blocks the points after it.
            const bool watched = p.adds && std::any_of(p.adds->begin(), p.adds->end(), [&point](const AddRule& add)
                                                       {
                                                           return add.trigger == AddTrigger::Health && std::find(point.ids.begin(), point.ids.end(), add.watch) != point.ids.end();
                                                       });
            if (point.protect && !watched)
            {
                bad(location + ".protect", "requires a health rule watching its IDs");
            }
        }
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            if (credits[aim] != 0 && credits[aim] != static_cast<std::size_t>(aims[aim]))
            {
                bad("points.credit", "crediting points do not match catalog aim " + std::to_string(aim));
            }
        }
    }
    if (p.supply)
    {
        for (const auto id : p.supply->ids)
        {
            claim("supply.ids", id, true);
        }
    }
    if (p.survive)
    {
        for (const auto& wave : p.survive->waves)
        {
            for (const auto& choice : wave.choices)
            {
                for (const auto id : choice)
                {
                    claim("survive.waves", id, true);
                }
            }
        }
        for (const auto id : p.survive->finalIds)
        {
            if (!rosterIds.contains(id))
            {
                bad("survive.final", "requires roster members");
            }
            claim("survive.final", id, false);
        }
        // Every roster member arrives with the final attack once the defense holds.
        for (const auto id : rosterIds)
        {
            if (std::find(p.survive->finalIds.begin(), p.survive->finalIds.end(), id) == p.survive->finalIds.end())
            {
                bad("survive.final", "roster ID " + std::to_string(id) + " is not in the final attack");
            }
        }
    }
    if (p.stages)
    {
        std::set<std::uint32_t> staged;
        for (const auto& stage : *p.stages)
        {
            for (const auto id : stage)
            {
                if (!rosterIds.contains(id) || revealedIds.contains(id) || laterIds.contains(id) || !staged.insert(id).second)
                {
                    bad("stages", "ID is not an unrevealed roster member or repeats");
                }
            }
        }
        for (const auto id : rosterIds)
        {
            if (!revealedIds.contains(id) && !laterIds.contains(id) && !staged.contains(id))
            {
                bad("stages", "roster ID " + std::to_string(id) + " is in no stage");
            }
        }
    }
    if ((p.aimIncludesEarlier || p.stages || p.runner || p.reveal) && !p.targetBattleNpcIdsByAim)
    {
        bad("target_battle_npc_ids_by_aim", "required by director blocks");
    }
    if (p.runner || p.runners)
    {
        if (!p.stages)
        {
            bad("runner", "requires stages");
        }
        const std::vector<RunnerRule> runners = p.runners ? *p.runners : std::vector<RunnerRule>{ *p.runner };
        const int                     total   = aims[0] + aims[1] + aims[2] + aims[3];
        std::uint16_t                 last    = 0;
        for (const auto& runner : runners)
        {
            std::size_t home = p.stages->size();
            for (std::size_t index = 0; index < p.stages->size(); ++index)
            {
                const auto& stage = (*p.stages)[index];
                if (std::find(stage.begin(), stage.end(), runner.battleNpcId) != stage.end())
                {
                    home = index;
                }
            }
            // Each runner releases a later stage than the one before it.
            if (runner.stage >= p.stages->size() || home >= runner.stage || runner.fleeAt > total || runner.stage <= last)
            {
                bad("runner", "stage/member/flee_at out of range");
            }
            last = runner.stage;
        }
    }
}

} // namespace

Placement Decode(std::string_view text)
{
    const Node document = yaml::Read(text);
    yaml::Fields(document, { "guildleve_id", "content_area_name", "objective_mode", "encounter_level", "camp_override", "held_back", "target_actor_classes", "target_actor_classes_by_aim", "kill_objective_codes", "target_battle_npc_ids_by_aim", "gathering_sources", "interaction_sources", "mixed_item_drops", "aim_includes_earlier", "stages", "stage_markers", "runner", "runners", "reveal", "drops", "adds", "allies", "faction", "markers", "points", "supply", "survive", "clear_credit_aim" });
    Placement p;
    p.guildleveId = uInt<std::uint32_t>(document, "guildleve_id", true);
    try
    {
        p.contentAreaName = String(document, "content_area_name");
        if (!p.contentAreaName.starts_with("SimpleContent"))
        {
            bad("content_area_name", "requires SimpleContent name");
        }
        p.objectiveMode = Mode(String(document, "objective_mode"));
        if (document["encounter_level"])
        {
            p.encounterLevel = uInt<std::uint16_t>(document, "encounter_level", true);
        }
        if (document["camp_override"])
        {
            p.campOverride = uInt<std::uint32_t>(document, "camp_override", true);
        }
        if (document["held_back"])
        {
            p.heldBack = Boolean(document, "held_back");
        }
        if (document["target_actor_classes"])
        {
            p.targetActorClasses = Ids(requiredNode(document, "target_actor_classes"), "target_actor_classes");
        }
        if (document["target_actor_classes_by_aim"])
        {
            p.targetActorClassesByAim = Groups(requiredNode(document, "target_actor_classes_by_aim"), "target_actor_classes_by_aim");
        }
        if (p.targetActorClasses && p.targetActorClassesByAim)
        {
            bad("target_actor_classes", "cannot mix legacy and per-aim classes");
        }
        if (document["target_battle_npc_ids_by_aim"])
        {
            p.targetBattleNpcIdsByAim = Groups(requiredNode(document, "target_battle_npc_ids_by_aim"), "target_battle_npc_ids_by_aim");
        }
        if (document["kill_objective_codes"])
        {
            p.killObjectiveCodes = Ids(requiredNode(document, "kill_objective_codes"), "kill_objective_codes", true);
            if (p.killObjectiveCodes->empty())
            {
                bad("kill_objective_codes", "empty objective opt-in");
            }
        }
        const Node markers = requiredNode(document, "markers");
        Sequence(markers, "markers");
        if (markers.size() != 3)
        {
            bad("markers", "requires three ordered markers");
        }
        std::set<std::uint32_t> anchors;
        for (std::size_t index = 0; index < 3; ++index)
        {
            try
            {
                const Node marker = markers[index];
                yaml::Fields(marker, { "index", "zone_id", "x", "y", "z", "radius", "anchor_battle_npc_id" });
                auto& result             = p.markers[index];
                result.index             = uInt<std::uint8_t>(marker, "index");
                result.zoneId            = uInt<std::uint32_t>(marker, "zone_id", true);
                result.x                 = Number(marker, "x");
                result.y                 = Number(marker, "y");
                result.z                 = Number(marker, "z");
                result.radius            = Number(marker, "radius", true);
                result.anchorBattleNpcId = uInt<std::uint32_t>(marker, "anchor_battle_npc_id", true);
                if (result.index != index || !anchors.insert(result.anchorBattleNpcId).second || result.zoneId != p.markers[0].zoneId)
                {
                    bad("markers[" + std::to_string(index) + "]", "index/anchor/zone mismatch");
                }
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error("markers[" + std::to_string(index) + "]: " + error.what());
            }
        }
        if (document["gathering_sources"])
        {
            const Node sources = requiredNode(document, "gathering_sources");
            Sequence(sources, "gathering_sources");
            p.gatheringSources.emplace();
            std::set<std::tuple<std::uint32_t, std::uint8_t, double, double, double>> seen;
            for (std::size_t index = 0; index < sources.size(); ++index)
            {
                try
                {
                    const Node source = sources[index];
                    yaml::Fields(source, { "catalog_point_id", "actor_class_id", "aim_slot", "x", "y", "z", "radius", "grade_by_difficulty" });
                    GatheringSource result;
                    result.catalogPointId    = uInt<std::uint32_t>(source, "catalog_point_id", true);
                    result.actorClassId      = uInt<std::uint32_t>(source, "actor_class_id", true);
                    result.aimSlot           = uInt<std::uint8_t>(source, "aim_slot");
                    result.x                 = Number(source, "x");
                    result.y                 = Number(source, "y");
                    result.z                 = Number(source, "z");
                    result.radius            = Number(source, "radius", true);
                    result.gradeByDifficulty = uIntArray<std::uint8_t, 5>(requiredNode(source, "grade_by_difficulty"), "grade_by_difficulty");
                    const auto& grades       = result.gradeByDifficulty;
                    if (result.aimSlot > 3 || grades.front() == 0 || grades.back() > 10 || !std::is_sorted(grades.begin(), grades.end()) || std::adjacent_find(grades.begin(), grades.end()) != grades.end() || !seen.emplace(result.actorClassId, result.aimSlot, result.x, result.y, result.z).second)
                    {
                        bad("gathering_sources[" + std::to_string(index) + "]", "aim/grades/duplicate binding");
                    }
                    p.gatheringSources->push_back(result);
                }
                catch (const std::exception& error)
                {
                    throw std::runtime_error("gathering_sources[" + std::to_string(index) + "]: " + error.what());
                }
            }
        }
        if (document["interaction_sources"])
        {
            const Node sources = requiredNode(document, "interaction_sources");
            Sequence(sources, "interaction_sources");
            p.interactionSources.emplace();
            for (std::size_t index = 0; index < sources.size(); ++index)
            {
                try
                {
                    const Node source = sources[index];
                    yaml::Fields(source, { "stage_index", "actor_class_id", "unique_id", "marker_index", "aim_slot", "item_id", "quantity" });
                    InteractionSource result;
                    result.stageIndex          = uInt<std::uint16_t>(source, "stage_index");
                    result.actorClassId        = uInt<std::uint32_t>(source, "actor_class_id", true);
                    result.uniqueId            = String(source, "unique_id");
                    result.markerIndex         = uInt<std::uint8_t>(source, "marker_index");
                    result.aimSlot             = uInt<std::uint8_t>(source, "aim_slot");
                    result.itemId              = uInt<std::uint32_t>(source, "item_id");
                    result.quantity            = uInt<std::uint32_t>(source, "quantity");
                    const std::string expected = "guildleve_" + std::to_string(p.guildleveId) + "_evidence_" + (index < 10 ? "0" : "") + std::to_string(index);
                    if (result.stageIndex != index || result.actorClassId != 1000001 || result.uniqueId != expected || result.markerIndex > 2 || (result.aimSlot > 3 && result.aimSlot != 255) || ((result.itemId == 0) != (result.quantity == 0)) || result.quantity > 1)
                    {
                        bad("interaction_sources[" + std::to_string(index) + "]", "identity/order/marker/aim/item mismatch");
                    }
                    p.interactionSources->push_back(std::move(result));
                }
                catch (const std::exception& error)
                {
                    throw std::runtime_error("interaction_sources[" + std::to_string(index) + "]: " + error.what());
                }
            }
        }
        if (document["mixed_item_drops"])
        {
            const Node drops = requiredNode(document, "mixed_item_drops");
            Sequence(drops, "mixed_item_drops");
            p.mixedItemDrops.emplace();
            std::set<std::uint32_t> seen;
            for (std::size_t index = 0; index < drops.size(); ++index)
            {
                try
                {
                    const Node drop = drops[index];
                    yaml::Fields(drop, { "stage_index", "battle_npc_id", "aim_slot", "item_id", "quantity" });
                    MixedItemDrop result;
                    result.stageIndex  = uInt<std::uint16_t>(drop, "stage_index");
                    result.battleNpcId = uInt<std::uint32_t>(drop, "battle_npc_id", true);
                    result.aimSlot     = uInt<std::uint8_t>(drop, "aim_slot");
                    result.itemId      = uInt<std::uint32_t>(drop, "item_id", true);
                    result.quantity    = uInt<std::uint32_t>(drop, "quantity", true);
                    if (result.stageIndex != index || result.aimSlot > 3 || result.quantity != 1 || !seen.insert(result.battleNpcId).second)
                    {
                        bad("mixed_item_drops[" + std::to_string(index) + "]", "stage/aim/quantity/duplicate mismatch");
                    }
                    p.mixedItemDrops->push_back(result);
                }
                catch (const std::exception& error)
                {
                    throw std::runtime_error("mixed_item_drops[" + std::to_string(index) + "]: " + error.what());
                }
            }
        }
        if (document["aim_includes_earlier"])
        {
            p.aimIncludesEarlier = Boolean(document, "aim_includes_earlier");
        }
        if (document["stages"])
        {
            p.stages = Stages(requiredNode(document, "stages"));
        }
        if (document["stage_markers"])
        {
            p.stageMarkers = StageMarkers(requiredNode(document, "stage_markers"));
        }
        if (document["runner"])
        {
            p.runner = Runner(requiredNode(document, "runner"));
        }
        if (document["runners"])
        {
            p.runners = Runners(requiredNode(document, "runners"));
        }
        if (document["reveal"])
        {
            p.reveal = Reveal(requiredNode(document, "reveal"));
        }
        if (document["drops"])
        {
            p.drops = Drops(requiredNode(document, "drops"));
        }
        if (document["adds"])
        {
            p.adds = Adds(requiredNode(document, "adds"));
        }
        if (document["clear_credit_aim"])
        {
            p.clearCreditAim = uInt<std::uint8_t>(document, "clear_credit_aim");
            if (*p.clearCreditAim > 3)
            {
                bad("clear_credit_aim", "requires an aim 0 to 3");
            }
        }
        if (document["allies"])
        {
            p.allies = Allies(requiredNode(document, "allies"));
        }
        if (document["points"])
        {
            p.points = Points(requiredNode(document, "points"));
        }
        if (document["supply"])
        {
            p.supply = Supply(requiredNode(document, "supply"));
        }
        if (document["survive"])
        {
            p.survive = Survive(requiredNode(document, "survive"));
        }
        if (document["faction"])
        {
            p.faction = Faction(requiredNode(document, "faction"));
            if (p.objectiveMode != ObjectiveMode::KillAll && p.objectiveMode != ObjectiveMode::KillForItems)
            {
                bad("faction", "only valid for clear or item roster");
            }
        }
        const bool roster      = Roster(p.objectiveMode);
        const bool fieldcraft  = Fieldcraft(p.objectiveMode);
        const bool interactive = !roster && !fieldcraft;
        if (roster != static_cast<bool>(p.targetActorClasses || p.targetActorClassesByAim) || (p.targetBattleNpcIdsByAim && !roster) || (p.killObjectiveCodes && p.objectiveMode != ObjectiveMode::KillAll))
        {
            bad("target_actor_classes", "mode/mapping mismatch");
        }
        if (fieldcraft != static_cast<bool>(p.gatheringSources) || (p.gatheringSources && p.gatheringSources->empty()))
        {
            bad("gathering_sources", "mode/mapping mismatch");
        }
        if (interactive != static_cast<bool>(p.interactionSources) || (p.interactionSources && p.interactionSources->empty()))
        {
            bad("interaction_sources", "mode/mapping mismatch");
        }
        if ((p.objectiveMode == ObjectiveMode::KillAndCollect) != static_cast<bool>(p.mixedItemDrops) || (p.mixedItemDrops && p.mixedItemDrops->empty()))
        {
            bad("mixed_item_drops", "mode/mapping mismatch");
        }
        const bool clearRoster = p.objectiveMode == ObjectiveMode::KillAll;
        const bool itemRoster  = p.objectiveMode == ObjectiveMode::KillForItems;
        if ((p.aimIncludesEarlier || p.runner || p.runners || p.allies) && !clearRoster)
        {
            bad("stages", "director blocks are only valid for roster clear");
        }
        // An item roster may release its rows in waves and call adds.
        if ((p.stages || p.adds) && !clearRoster && !itemRoster)
        {
            bad("stages", "stages and adds are only valid for a clear or item roster");
        }
        if (p.stageMarkers && (!p.stages || p.stageMarkers->size() != p.stages->size()))
        {
            bad("stage_markers", "requires one marker per stage");
        }
        if (p.runner && p.runners)
        {
            bad("runners", "cannot combine with runner");
        }
        if (p.clearCreditAim && (!clearRoster || p.aimIncludesEarlier))
        {
            bad("clear_credit_aim", "only valid for a roster clear without aim_includes_earlier");
        }
        // Lua credits an ally aim by its own size, which a cumulative count would exceed.
        if (p.allies && p.aimIncludesEarlier)
        {
            bad("allies", "cannot combine with aim_includes_earlier");
        }
        if (p.reveal && !clearRoster && p.objectiveMode != ObjectiveMode::KillAndCollect)
        {
            bad("reveal", "only valid for roster clear or mixed roster");
        }
        if (p.drops && p.objectiveMode != ObjectiveMode::KillForItems)
        {
            bad("drops", "only valid for item roster");
        }
        if ((p.aimIncludesEarlier || p.stages || p.runner || p.runners || p.reveal || p.adds || p.allies || p.points || p.supply || p.survive) && !p.targetBattleNpcIdsByAim)
        {
            bad("target_battle_npc_ids_by_aim", "required by director blocks");
        }
        if ((p.points || p.supply) && !clearRoster && !itemRoster)
        {
            bad("points", "points and supply are only valid for a clear or item roster");
        }
        if (p.survive && !clearRoster)
        {
            bad("survive", "only valid for roster clear");
        }
        const bool needsSupply = p.points && std::any_of(p.points->begin(), p.points->end(), [](const PointRule& point)
                                                         {
                                                             return point.needsSupply;
                                                         });
        if (needsSupply != (p.supply && !p.supply->command))
        {
            bad("supply", "a supply without a command serves the points that need it, and only those need one");
        }
        if (p.supply && p.supply->command && !p.reveal)
        {
            bad("supply.command", "requires reveal");
        }
        // Lua credits a point aim one find at a time, which a cumulative count would exceed.
        if (p.points && p.aimIncludesEarlier)
        {
            bad("points", "cannot combine with aim_includes_earlier");
        }
        if ((p.runner || p.runners) && !p.stages)
        {
            bad("runner", "requires stages");
        }
        if (p.aimIncludesEarlier && p.reveal)
        {
            bad("aim_includes_earlier", "cannot combine with reveal");
        }
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error("guildleve " + std::to_string(p.guildleveId) + ": " + error.what());
    }
    return p;
}

std::uint16_t FactionCreditCost(const FactionRules& faction, const MapLuaGuildleveEntry& catalog)
{
    if (faction.creditCost)
    {
        return *faction.creditCost;
    }
    return catalog.level >= 50 ? std::min<std::uint16_t>(catalog.factionCreditRequired, kMaxFactionCredits) : std::uint16_t{ 0 };
}

FactionRules FactionCreditAward(const MapLuaGuildleveEntry& catalog)
{
    if (catalog.placement && catalog.placement->faction)
    {
        return FactionRules{ catalog.placement->faction->id, catalog.placement->faction->creditReward, std::nullopt };
    }
    // A regional leve pays the faction the publisher offers it under.
    const auto faction = GuildlevePublisherFaction(catalog.authority, catalog.objective);
    return faction == 0 ? FactionRules{ 0, 0, std::nullopt } : FactionRules{ faction, kRegionalFactionCredit, std::nullopt };
}

namespace
{

// Nearest integer with ties to even, clamped to the 32-bit range.
std::uint32_t RewardAmount(double value)
{
    if (!(value > 0.0))
    {
        return 0;
    }
    const double rounded = std::nearbyint(value);
    return rounded >= static_cast<double>(std::numeric_limits<std::uint32_t>::max()) ? std::numeric_limits<std::uint32_t>::max() : static_cast<std::uint32_t>(rounded);
}

// The objective count the formulas use, from 1 to 10.
std::uint32_t RewardObjectiveCount(const MapLuaGuildleveEntry& catalog)
{
    const std::array<std::int8_t, 4>   aims{ catalog.aim1, catalog.aim2, catalog.aim3, catalog.aim4 };
    const std::array<std::uint32_t, 4> items{ catalog.item1, catalog.item2, catalog.item3, catalog.item4 };
    const std::array<std::uint32_t, 4> mobs{ catalog.mob1, catalog.mob2, catalog.mob3, catalog.mob4 };
    std::uint32_t                      count = 0;
    for (std::size_t index = 0; index < aims.size(); ++index)
    {
        if (aims[index] > 0)
        {
            count += static_cast<std::uint32_t>(aims[index]);
        }
        else if (items[index] != 0 || mobs[index] != 0)
        {
            ++count;
        }
    }
    return std::clamp<std::uint32_t>(count, 1, 10);
}

// Share of the time limit left at completion, 0 to 1, or 0 when the time is unknown.
double EarlyRatio(const MapLuaGuildleveEntry& catalog, std::uint32_t elapsedSeconds)
{
    if (catalog.timeLimit == 0 || elapsedSeconds == 0)
    {
        return 0.0;
    }
    const double limit = static_cast<double>(catalog.timeLimit) * 60.0;
    return std::clamp((limit - static_cast<double>(elapsedSeconds)) / limit, 0.0, 1.0);
}

} // namespace

std::uint32_t RewardBreakdown::TotalGil() const
{
    const std::uint64_t total = static_cast<std::uint64_t>(levequestGil) + completionGil + difficultyBonusGil + factionBonusGil;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(total, std::numeric_limits<std::uint32_t>::max()));
}

std::uint32_t OfferGil(const MapLuaGuildleveEntry& catalog, const RewardRow* row)
{
    if (row && row->levequestGil != 0)
    {
        return row->levequestGil;
    }
    // level-band base and step gil for a leve without a row.
    const std::uint32_t                    level = std::max<std::uint32_t>(catalog.level, 1);
    const auto                             band  = std::min<std::uint32_t>(level / 10, 5);
    constexpr std::array<std::uint32_t, 6> kBase{ 260, 850, 2400, 6200, 10500, 14500 };
    constexpr std::array<std::uint32_t, 6> kStep{ 18, 55, 115, 180, 260, 360 };
    const std::uint32_t                    bandStart = ((level - 1) / 10) * 10;
    const double                           reward    = static_cast<double>(kBase[band]) + static_cast<double>(level - bandStart - 1) * kStep[band] +
                                                       static_cast<double>(RewardObjectiveCount(catalog)) * std::max(30.0, kStep[band] * 0.6);
    return RewardAmount(reward);
}

RewardBreakdown CompletionReward(
    const MapLuaGuildleveEntry& catalog,
    const RewardRow*            row,
    std::uint8_t                stars,
    const std::uint32_t         elapsedSeconds,
    const RewardShare           share,
    const std::uint32_t         linked)
{
    const bool fixed       = HasFixedDifficulty(catalog);
    stars                  = fixed ? std::uint8_t{ 1 } : std::clamp<std::uint8_t>(stars, 1, 5);
    const double    extra  = static_cast<double>(stars - 1);
    const double    ratio  = EarlyRatio(catalog, elapsedSeconds);
    const double    level  = static_cast<double>(std::max<std::uint16_t>(catalog.level, 1));
    const double    scale  = fixed ? 1.0 : 1.0 + static_cast<double>(linked) * kLeveLinkRewardBonus;
    const double    each   = share == RewardShare::Full ? scale : 1.0;
    const double    exp    = (600.0 + level * 140.0 + static_cast<double>(RewardObjectiveCount(catalog)) * 45.0) * (1.0 + extra * 0.15) * (1.0 + ratio * 0.12);
    const auto      income = row && row->completionGil ? *row->completionGil : RewardAmount(30.0 + level * 3.0 + extra * 8.0 + ratio * 25.0);
    RewardBreakdown result;
    result.exp           = RewardAmount(static_cast<double>(RewardAmount(exp)) * each);
    result.completionGil = RewardAmount(static_cast<double>(income) * each);
    if (share != RewardShare::Full)
    {
        return result;
    }
    std::uint32_t faction = row && row->factionBonusGil ? *row->factionBonusGil : 0;
    if (!(row && row->factionBonusGil) && FactionCreditAward(catalog).creditReward > 0)
    {
        faction = RewardAmount(12.0 + extra * 4.0 + ratio * 10.0);
    }
    result.levequestGil       = RewardAmount(static_cast<double>(OfferGil(catalog, row)) * scale);
    result.difficultyBonusGil = RewardAmount(static_cast<double>(row ? row->difficultyBonusGil : 0) * scale);
    result.factionBonusGil    = RewardAmount(static_cast<double>(faction) * scale);
    return result;
}

bool HasFixedDifficulty(const MapLuaGuildleveEntry& catalog)
{
    return (catalog.placement && catalog.placement->faction) || (catalog.objective >= 13001 && catalog.objective <= 13003);
}

std::uint16_t MobLevelBonus(const MapLuaGuildleveEntry& catalog, const std::uint32_t difficulty)
{
    return HasFixedDifficulty(catalog) ? kFactionMobLevelBonus : static_cast<std::uint16_t>(std::min<std::uint32_t>(difficulty, 4) * kMobLevelsPerStar);
}

std::pair<std::uint32_t, std::uint32_t> PartyScalingPercent(const std::uint32_t guildleveId, const std::uint32_t players)
{
    // The enemy-themed faction battlefields.
    const bool scales = (guildleveId >= 1001 && guildleveId <= 1010) || (guildleveId >= 1101 && guildleveId <= 1110) ||
                        (guildleveId >= 1201 && guildleveId <= 1213);
    const auto extra  = scales && players > kPartyScalingBaseline ? players - kPartyScalingBaseline : 0U;
    return { 100 + extra * kPartyScalingHpMpPercent, 100 + extra * kPartyScalingAttackPercent };
}

RewardTable DecodeRewardTable(std::string_view text)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "rewards" });
    const auto rows = requiredNode(root, "rewards");
    Sequence(rows, "rewards");
    RewardTable table;
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        const std::string location = "rewards[" + std::to_string(index) + "]";
        try
        {
            const auto node = rows[index];
            yaml::Fields(node, { "guildleve_id", "levequest_gil", "completion_gil", "difficulty_bonus_gil", "faction_bonus_gil" });
            RewardRow row;
            row.guildleveId  = uInt<std::uint32_t>(node, "guildleve_id", true);
            row.levequestGil = uInt<std::uint32_t>(node, "levequest_gil", true);
            if (node["completion_gil"])
            {
                row.completionGil = uInt<std::uint32_t>(node, "completion_gil", true);
            }
            if (node["difficulty_bonus_gil"])
            {
                row.difficultyBonusGil = uInt<std::uint32_t>(node, "difficulty_bonus_gil", true);
            }
            if (node["faction_bonus_gil"])
            {
                row.factionBonusGil = uInt<std::uint32_t>(node, "faction_bonus_gil", true);
            }
            if (FindRewardRow(table, row.guildleveId))
            {
                bad("guildleve_id", "requires a unique id");
            }
            table.rows.push_back(row);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(location + ": " + error.what());
        }
    }
    return table;
}

const RewardRow* FindRewardRow(const RewardTable& table, const std::uint32_t guildleveId)
{
    const auto found = std::find_if(table.rows.begin(), table.rows.end(), [=](const RewardRow& row)
                                    {
                                        return row.guildleveId == guildleveId;
                                    });
    return found == table.rows.end() ? nullptr : &*found;
}

void ValidateRewardTable(const RewardTable& table, const ValidationContext& context)
{
    for (const auto& row : table.rows)
    {
        if (std::none_of(context.catalog.begin(), context.catalog.end(), [&row](const MapLuaGuildleveEntry& entry)
                         {
                             return entry.guildleveId == row.guildleveId;
                         }))
        {
            bad("guildleve_rewards", "guildleve " + std::to_string(row.guildleveId) + " is not a catalog leve");
        }
    }
}

const RewardTable& LoadRewardTable()
{
    static const auto table = DecodeRewardTable(data::ReadFile("data/guildleve_rewards.yaml"));
    return table;
}

bool IsRevealDecoy(const Placement& placement, const std::uint32_t battleNpcId)
{
    if (!placement.reveal)
    {
        return false;
    }
    return std::any_of(placement.reveal->pairs.begin(), placement.reveal->pairs.end(), [battleNpcId](const RevealPair& pair)
                       {
                           return std::find(pair.decoys.begin(), pair.decoys.end(), battleNpcId) != pair.decoys.end();
                       });
}

bool IsAmbientHostile(const Placement& placement, const std::uint32_t battleNpcId)
{
    if (IsRevealDecoy(placement, battleNpcId))
    {
        return true;
    }
    const auto listed = [battleNpcId](const std::vector<std::uint32_t>& ids)
    {
        return std::find(ids.begin(), ids.end(), battleNpcId) != ids.end();
    };
    const auto inAim = placement.targetBattleNpcIdsByAim && std::any_of(placement.targetBattleNpcIdsByAim->begin(), placement.targetBattleNpcIdsByAim->end(), listed);
    if (inAim)
    {
        return false;
    }
    if (placement.adds && std::any_of(placement.adds->begin(), placement.adds->end(), [&listed](const AddRule& add)
                                      {
                                          return listed(add.ids) || listed(add.repeatIds);
                                      }))
    {
        return true;
    }
    if (placement.points && std::any_of(placement.points->begin(), placement.points->end(), [&listed](const PointRule& point)
                                        {
                                            return listed(point.ids) || listed(point.trapIds);
                                        }))
    {
        return true;
    }
    if (placement.supply && listed(placement.supply->ids))
    {
        return true;
    }
    return placement.survive && std::any_of(placement.survive->waves.begin(), placement.survive->waves.end(), [&listed](const SurviveWave& wave)
                                            {
                                                return std::any_of(wave.choices.begin(), wave.choices.end(), listed);
                                            });
}

bool DefersRoster(const Placement& placement)
{
    return placement.stages || placement.reveal || placement.adds || placement.allies || placement.points || placement.survive;
}

bool HoldsCompletion(const Placement& placement)
{
    return placement.adds && std::any_of(placement.adds->begin(), placement.adds->end(), [](const AddRule& add)
                                         {
                                             return add.holdsCompletion;
                                         });
}

bool IsAllyAim(const Placement& placement, const std::size_t aim)
{
    if (!placement.allies || !placement.targetBattleNpcIdsByAim || aim >= 4 || (*placement.targetBattleNpcIdsByAim)[aim].empty())
    {
        return false;
    }
    const auto& ids = (*placement.targetBattleNpcIdsByAim)[aim];
    return std::all_of(ids.begin(), ids.end(), [&](std::uint32_t id)
                       {
                           return std::any_of(placement.allies->begin(), placement.allies->end(), [id](const AllyRule& ally)
                                              {
                                                  return ally.battleNpcId == id;
                                              });
                       });
}

bool IsPointAim(const Placement& placement, const std::size_t aim)
{
    return placement.points && std::any_of(placement.points->begin(), placement.points->end(), [aim](const PointRule& point)
                                           {
                                               return point.credit && *point.credit == aim;
                                           });
}

std::array<std::uint16_t, 4> DirectTargets(const Placement& placement, const std::array<std::uint8_t, 4>& targets)
{
    std::array<std::uint16_t, 4> result{ targets[0], targets[1], targets[2], targets[3] };
    if (placement.aimIncludesEarlier && placement.targetBattleNpcIdsByAim)
    {
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            if (targets[aim] != 0)
            {
                result[aim] = static_cast<std::uint16_t>((*placement.targetBattleNpcIdsByAim)[aim].size());
            }
        }
    }
    return result;
}

std::array<std::uint8_t, 4> JournalProgress(const Placement& placement, const std::array<std::uint8_t, 4>& targets, const std::array<std::uint8_t, 4>& deadByOwnAim)
{
    auto         result  = deadByOwnAim;
    std::uint8_t running = 0;
    for (std::size_t aim = 0; placement.aimIncludesEarlier && aim < 4; ++aim)
    {
        if (targets[aim] != 0)
        {
            running     = static_cast<std::uint8_t>(running + deadByOwnAim[aim]);
            result[aim] = running;
        }
    }
    return result;
}

RosterEvaluation EvaluateRoster(
    const Placement&                   placement,
    const std::array<std::uint8_t, 4>& targets,
    const std::array<std::uint8_t, 4>& journalCurrent,
    std::span<const RosterMember>      members)
{
    const auto                   direct = DirectTargets(placement, targets);
    std::array<std::uint16_t, 4> rosterCounts{};
    std::array<std::uint8_t, 4>  deadCounts{};
    for (const auto& member : members)
    {
        if (member.aim >= 4 || ++rosterCounts[member.aim] > direct[member.aim])
        {
            return {};
        }
        deadCounts[member.aim] = static_cast<std::uint8_t>(deadCounts[member.aim] + (member.dead ? 1 : 0));
    }
    RosterEvaluation result;
    result.progress = JournalProgress(placement, targets, deadCounts);
    for (std::size_t aim = 0; aim < 4; ++aim)
    {
        // The content script credits an ally or point aim. No hostile member stands for it.
        if (IsAllyAim(placement, aim) || IsPointAim(placement, aim) || placement.clearCreditAim == aim)
        {
            result.progress[aim] = journalCurrent[aim];
            continue;
        }
        if ((!DefersRoster(placement) && rosterCounts[aim] != direct[aim]) || result.progress[aim] < journalCurrent[aim])
        {
            return {};
        }
    }
    if (placement.clearCreditAim)
    {
        const std::size_t credit  = *placement.clearCreditAim;
        bool              cleared = true;
        for (std::size_t aim = 0; aim < 4; ++aim)
        {
            cleared = cleared && (aim == credit || result.progress[aim] == targets[aim]);
        }
        if (cleared)
        {
            result.progress[credit] = targets[credit];
        }
    }
    result.valid    = true;
    result.complete = result.progress == targets;
    return result;
}

namespace
{

std::uint64_t Mix(std::uint64_t value)
{
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

} // namespace

std::uint64_t HuntDropSeed(const std::uint32_t startTime, const std::uint32_t guildleveId, const std::uint32_t attemptCount, const std::uint32_t battleNpcId)
{
    auto seed = Mix(startTime);
    seed      = Mix(seed + guildleveId);
    seed      = Mix(seed + attemptCount);
    return Mix(seed + battleNpcId);
}

std::uint32_t RollHuntDrop(const HuntDrop& rule, const std::uint64_t seed, const std::uint32_t need, const std::uint64_t remaining)
{
    std::uint32_t quantity = 0;
    if (seed % 100U < static_cast<std::uint64_t>(rule.chancePercent))
    {
        quantity = rule.minimum + static_cast<std::uint32_t>(Mix(seed) % (static_cast<std::uint32_t>(rule.maximum) - rule.minimum + 1U));
    }
    const std::uint64_t reachable = remaining * rule.maximum;
    if (need > reachable)
    {
        quantity = std::max<std::uint32_t>(quantity, static_cast<std::uint32_t>(need - reachable));
    }
    // The authored maximum is a hard cap. The loader guarantees it still lets the roster finish.
    return std::min(std::min(quantity, need), static_cast<std::uint32_t>(rule.maximum));
}

std::shared_ptr<const Snapshot> Freeze(std::vector<Record> records, const ValidationContext& context)
{
    if (records.empty())
    {
        bad("placements", "required nonempty definition set");
    }
    std::map<std::uint32_t, const MapLuaGuildleveEntry*> catalog;
    for (const auto& entry : context.catalog)
    {
        if (!catalog.emplace(entry.guildleveId, &entry).second)
        {
            bad("catalog.guildleve_id", "duplicate native catalog ID");
        }
    }
    std::set<std::uint32_t> ids;
    std::set<std::string>   areas;
    std::set<std::uint32_t> anchors;
    std::set<std::uint32_t> projections;
    std::vector<Placement>  placements;
    for (Record& record : records)
    {
        const auto& p = record.placement;
        try
        {
            if (!ids.insert(p.guildleveId).second)
            {
                bad("guildleve_id", "duplicate definition ID");
            }
            if (!areas.insert(p.contentAreaName).second)
            {
                bad("content_area_name", "duplicate area");
            }
            const auto found = catalog.find(p.guildleveId);
            if (found == catalog.end())
            {
                bad("guildleve_id", "missing native catalog row");
            }
            Validate(p, *found->second, context);
            for (const Marker& marker : p.markers)
            {
                if (!anchors.insert(marker.anchorBattleNpcId).second)
                {
                    bad("markers.anchor_battle_npc_id", "duplicate set-wide anchor " + std::to_string(marker.anchorBattleNpcId));
                }
                if (projections.contains(marker.anchorBattleNpcId))
                {
                    bad("markers.anchor_battle_npc_id", "anchor is a set-wide projection " + std::to_string(marker.anchorBattleNpcId));
                }
            }
            if (p.targetBattleNpcIdsByAim)
            {
                for (const auto& group : *p.targetBattleNpcIdsByAim)
                {
                    for (auto id : group)
                    {
                        if (!projections.insert(id).second)
                        {
                            bad("target_battle_npc_ids_by_aim", "duplicate set-wide projection " + std::to_string(id));
                        }
                        if (anchors.contains(id))
                        {
                            bad("target_battle_npc_ids_by_aim", "projection is a set-wide marker " + std::to_string(id));
                        }
                    }
                }
            }
            if (p.reveal)
            {
                for (const auto& pair : p.reveal->pairs)
                {
                    for (auto id : pair.decoys)
                    {
                        if (!projections.insert(id).second || anchors.contains(id))
                        {
                            bad("reveal", "decoy is not unique set-wide " + std::to_string(id));
                        }
                    }
                }
            }
            std::vector<std::uint32_t> extra;
            for (const auto& add : p.adds.value_or(std::vector<AddRule>{}))
            {
                for (const auto id : add.ids)
                {
                    if (IsAmbientHostile(p, id))
                    {
                        extra.push_back(id);
                    }
                }
                extra.insert(extra.end(), add.repeatIds.begin(), add.repeatIds.end());
            }
            for (const auto& point : p.points.value_or(std::vector<PointRule>{}))
            {
                for (const auto id : point.ids)
                {
                    if (IsAmbientHostile(p, id))
                    {
                        extra.push_back(id);
                    }
                }
                extra.insert(extra.end(), point.trapIds.begin(), point.trapIds.end());
            }
            if (p.supply)
            {
                extra.insert(extra.end(), p.supply->ids.begin(), p.supply->ids.end());
            }
            if (p.survive)
            {
                for (const auto& wave : p.survive->waves)
                {
                    for (const auto& choice : wave.choices)
                    {
                        extra.insert(extra.end(), choice.begin(), choice.end());
                    }
                }
            }
            for (const auto& ally : p.allies.value_or(std::vector<AllyRule>{}))
            {
                if (std::none_of(p.targetBattleNpcIdsByAim->begin(), p.targetBattleNpcIdsByAim->end(), [&](const auto& group)
                                 {
                                     return std::find(group.begin(), group.end(), ally.battleNpcId) != group.end();
                                 }))
                {
                    extra.push_back(ally.battleNpcId);
                }
            }
            for (const auto id : extra)
            {
                if (!projections.insert(id).second || anchors.contains(id))
                {
                    bad("adds", "add or ally is not unique set-wide " + std::to_string(id));
                }
            }
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(record.file + " / guildleve " + std::to_string(p.guildleveId) + ": " + error.what());
        }
        placements.push_back(std::move(record.placement));
    }
    return std::make_shared<const Snapshot>(Snapshot{ std::move(placements) });
}

BonusChestRules DecodeBonusChestRules(std::string_view text)
{
    const auto root = yaml::Read(text);
    yaml::Fields(root, { "actor_class_id", "lifetime_seconds", "opened_lifetime_milliseconds", "anchor_offset", "spawn_chance_percent", "faction_common_weight", "class_types", "faction_id_ranges", "tiers", "faction_tier", "pools", "leve_gil_overrides", "faction_pools", "party_bonus_percent", "party_bonus_max_percent", "chest_positions" });
    BonusChestRules rules;
    rules.actorClassId         = uInt<std::uint32_t>(root, "actor_class_id", true);
    rules.lifetimeSeconds      = uInt<std::uint32_t>(root, "lifetime_seconds", true);
    rules.openedLifetimeMillis = uInt<std::uint32_t>(root, "opened_lifetime_milliseconds", true);
    rules.anchorOffset         = Number(root, "anchor_offset");
    const auto percent         = [](const Node& node, std::string_view key)
    {
        const auto value = uInt<std::uint32_t>(node, key);
        if (value > 100)
        {
            bad(key, "percent exceeds 100");
        }
        return value;
    };
    rules.spawnChancePercent = percent(root, "spawn_chance_percent");
    if (root["party_bonus_percent"] || root["party_bonus_max_percent"])
    {
        rules.partyBonusPercent    = percent(root, "party_bonus_percent");
        rules.partyBonusMaxPercent = percent(root, "party_bonus_max_percent");
    }
    rules.factionCommonWeight = uInt<std::uint32_t>(root, "faction_common_weight", true);
    rules.classTypes          = Ids(requiredNode(root, "class_types"), "class_types");
    const auto ranges         = requiredNode(root, "faction_id_ranges");
    Sequence(ranges, "faction_id_ranges");
    for (std::size_t index = 0; index < ranges.size(); ++index)
    {
        const auto range = uIntArray<std::uint32_t, 2>(ranges[index], "faction_id_ranges");
        if (range[0] == 0 || range[0] > range[1])
        {
            bad("faction_id_ranges", "invalid range");
        }
        rules.factionIdRanges.push_back(range);
    }
    const auto tier = [&](const Node& node, bool weighted)
    {
        if (weighted)
        {
            yaml::Fields(node, { "weight", "gil_numerator", "gil_denominator", "item_chance_percent" });
        }
        else
        {
            yaml::Fields(node, { "gil_numerator", "gil_denominator", "item_chance_percent" });
        }
        BonusChestTier value;
        value.weight            = weighted ? uInt<std::uint32_t>(node, "weight", true) : 0;
        value.gilNumerator      = uInt<std::uint32_t>(node, "gil_numerator", true);
        value.gilDenominator    = uInt<std::uint32_t>(node, "gil_denominator", true);
        value.itemChancePercent = percent(node, "item_chance_percent");
        return value;
    };
    const auto tiers = requiredNode(root, "tiers");
    Sequence(tiers, "tiers");
    for (std::size_t index = 0; index < tiers.size(); ++index)
    {
        rules.tiers.push_back(tier(tiers[index], true));
    }
    rules.factionTier = tier(requiredNode(root, "faction_tier"), false);
    const auto pools  = requiredNode(root, "pools");
    Sequence(pools, "pools");
    for (std::size_t index = 0; index < pools.size(); ++index)
    {
        const auto node = pools[index];
        yaml::Fields(node, { "minimum_level", "items", "faction_items", "faction_common_count" });
        BonusChestPool pool;
        pool.minimumLevel       = uInt<std::uint16_t>(node, "minimum_level", true);
        pool.items              = Ids(requiredNode(node, "items"), "items");
        pool.factionItems       = Ids(requiredNode(node, "faction_items"), "faction_items");
        pool.factionCommonCount = uInt<std::uint32_t>(node, "faction_common_count", true);
        if (pool.items.empty() || pool.factionItems.empty() || pool.factionCommonCount > pool.factionItems.size() ||
            (!rules.pools.empty() && pool.minimumLevel <= rules.pools.back().minimumLevel))
        {
            bad("pools", "requires nonempty pools in ascending level order");
        }
        rules.pools.push_back(std::move(pool));
    }
    if (rules.tiers.empty() || rules.pools.empty() || rules.pools.front().minimumLevel != 1)
    {
        bad("bonus_chests", "requires tiers and a level 1 pool");
    }
    constexpr std::uint32_t kMaxChestQuantity = 99;
    if (root["leve_gil_overrides"])
    {
        const auto overrides = requiredNode(root, "leve_gil_overrides");
        Sequence(overrides, "leve_gil_overrides");
        for (std::size_t index = 0; index < overrides.size(); ++index)
        {
            const std::string location = "leve_gil_overrides[" + std::to_string(index) + "]";
            try
            {
                const auto node = overrides[index];
                yaml::Fields(node, { "guildleve_id", "gil_min", "gil_max", "items" });
                BonusChestGilOverride value;
                value.guildleveId = uInt<std::uint32_t>(node, "guildleve_id", true);
                value.gilMin      = uInt<std::uint32_t>(node, "gil_min", true);
                value.gilMax      = uInt<std::uint32_t>(node, "gil_max", true);
                if (value.gilMax < value.gilMin || FindBonusChestGilOverride(rules, value.guildleveId))
                {
                    bad(location, "requires gil_min <= gil_max and a unique guildleve_id");
                }
                if (node["items"])
                {
                    const auto items = requiredNode(node, "items");
                    Sequence(items, "items");
                    for (std::size_t item = 0; item < items.size(); ++item)
                    {
                        yaml::Fields(items[item], { "item", "quantity" });
                        BonusChestItem entry;
                        entry.item     = uInt<std::uint32_t>(items[item], "item", true);
                        entry.quantity = uInt<std::uint32_t>(items[item], "quantity", true);
                        if (entry.quantity > kMaxChestQuantity || std::any_of(value.items.begin(), value.items.end(), [&](const BonusChestItem& other)
                                                                              {
                                                                                  return other.item == entry.item;
                                                                              }))
                        {
                            bad("items[" + std::to_string(item) + "]", "requires quantity 1 to 99 and a unique item");
                        }
                        value.items.push_back(entry);
                    }
                }
                rules.gilOverrides.push_back(std::move(value));
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(location + ": " + error.what());
            }
        }
    }
    if (root["faction_pools"])
    {
        const auto factionPools = requiredNode(root, "faction_pools");
        Sequence(factionPools, "faction_pools");
        for (std::size_t index = 0; index < factionPools.size(); ++index)
        {
            const std::string location = "faction_pools[" + std::to_string(index) + "]";
            try
            {
                const auto node = factionPools[index];
                yaml::Fields(node, { "guildleve_id", "entries" });
                BonusChestFactionPool value;
                value.guildleveId  = uInt<std::uint32_t>(node, "guildleve_id", true);
                const bool inRange = std::any_of(rules.factionIdRanges.begin(), rules.factionIdRanges.end(), [&](const auto& range)
                                                 {
                                                     return value.guildleveId >= range[0] && value.guildleveId <= range[1];
                                                 });
                if (!inRange || FindBonusChestFactionPool(rules, value.guildleveId))
                {
                    bad(location, "requires a unique guildleve_id inside faction_id_ranges");
                }
                const auto entries = requiredNode(node, "entries");
                Sequence(entries, "entries");
                if (entries.size() == 0 || entries.size() > 16)
                {
                    bad("entries", "requires 1 to 16 entries");
                }
                for (std::size_t entry = 0; entry < entries.size(); ++entry)
                {
                    yaml::Fields(entries[entry], { "item", "min_quantity", "max_quantity", "weight" });
                    BonusChestPoolEntry row;
                    row.item        = uInt<std::uint32_t>(entries[entry], "item");
                    row.minQuantity = uInt<std::uint16_t>(entries[entry], "min_quantity", true);
                    row.maxQuantity = uInt<std::uint16_t>(entries[entry], "max_quantity", true);
                    row.weight      = uInt<std::uint16_t>(entries[entry], "weight", true);
                    if (row.minQuantity > row.maxQuantity || row.maxQuantity > kMaxChestQuantity || row.weight > 1000)
                    {
                        bad("entries[" + std::to_string(entry) + "]", "requires quantities 1 to 99 (min <= max) and weight 1 to 1000");
                    }
                    value.entries.push_back(row);
                }
                rules.factionPools.push_back(std::move(value));
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(location + ": " + error.what());
            }
        }
    }
    if (root["chest_positions"])
    {
        const auto positions = requiredNode(root, "chest_positions");
        Sequence(positions, "chest_positions");
        for (std::size_t index = 0; index < positions.size(); ++index)
        {
            const std::string location = "chest_positions[" + std::to_string(index) + "]";
            try
            {
                const auto node = positions[index];
                yaml::Fields(node, { "guildleve_id", "x", "y", "z", "rotation" });
                BonusChestPosition value;
                value.guildleveId = uInt<std::uint32_t>(node, "guildleve_id", true);
                value.x           = Number(node, "x");
                value.y           = Number(node, "y");
                value.z           = Number(node, "z");
                value.rotation    = Number(node, "rotation");
                if (FindBonusChestPosition(rules, value.guildleveId))
                {
                    bad(location, "requires a unique guildleve_id");
                }
                rules.positions.push_back(value);
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(location + ": " + error.what());
            }
        }
    }
    return rules;
}

const BonusChestPosition* FindBonusChestPosition(const BonusChestRules& rules, std::uint32_t guildleveId)
{
    const auto found = std::find_if(rules.positions.begin(), rules.positions.end(), [=](const BonusChestPosition& row)
                                    {
                                        return row.guildleveId == guildleveId;
                                    });
    return found == rules.positions.end() ? nullptr : &*found;
}

std::uint32_t BonusChestSpawnChance(const BonusChestRules& rules, std::size_t partySize)
{
    const auto extra = partySize > 1 ? static_cast<std::uint64_t>(partySize - 1) : 0U;
    const auto bonus = std::min<std::uint64_t>(extra * rules.partyBonusPercent, rules.partyBonusMaxPercent);
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(rules.spawnChancePercent + bonus, 100));
}

const BonusChestGilOverride* FindBonusChestGilOverride(const BonusChestRules& rules, std::uint32_t guildleveId)
{
    const auto found = std::find_if(rules.gilOverrides.begin(), rules.gilOverrides.end(), [=](const BonusChestGilOverride& row)
                                    {
                                        return row.guildleveId == guildleveId;
                                    });
    return found == rules.gilOverrides.end() ? nullptr : &*found;
}

const BonusChestFactionPool* FindBonusChestFactionPool(const BonusChestRules& rules, std::uint32_t guildleveId)
{
    const auto found = std::find_if(rules.factionPools.begin(), rules.factionPools.end(), [=](const BonusChestFactionPool& row)
                                    {
                                        return row.guildleveId == guildleveId;
                                    });
    return found == rules.factionPools.end() ? nullptr : &*found;
}

BonusChestRoll RollBonusChestRewards(
    const BonusChestRules&                             rules,
    const std::uint32_t                                guildleveId,
    const std::uint32_t                                level,
    const bool                                         faction,
    const BonusChestTier&                              tier,
    const std::function<std::uint64_t(std::uint64_t)>& draw)
{
    BonusChestRoll roll;
    const auto*    gilOverride = FindBonusChestGilOverride(rules, guildleveId);
    const auto*    factionPool = faction ? FindBonusChestFactionPool(rules, guildleveId) : nullptr;
    roll.gil                   = static_cast<std::uint32_t>(static_cast<std::uint64_t>(tier.gilNumerator) * level / tier.gilDenominator);
    if (gilOverride)
    {
        roll.gil = gilOverride->gilMin + (gilOverride->gilMax > gilOverride->gilMin ? static_cast<std::uint32_t>(draw(static_cast<std::uint64_t>(gilOverride->gilMax) - gilOverride->gilMin + 1)) : 0U);
    }
    if (draw(100) >= tier.itemChancePercent)
    {
        return roll;
    }
    const auto* pool = &rules.pools.front();
    for (const auto& entry : rules.pools)
    {
        if (entry.minimumLevel <= level)
        {
            pool = &entry;
        }
    }
    const auto levelBandItem = [&]() -> std::uint32_t
    {
        if (faction)
        {
            const auto commonWeight = static_cast<std::uint64_t>(pool->factionCommonCount) * rules.factionCommonWeight;
            const auto pick         = draw(commonWeight + pool->factionItems.size() - pool->factionCommonCount);
            const auto index        = pick < commonWeight ? pick / rules.factionCommonWeight : pool->factionCommonCount + pick - commonWeight;
            return pool->factionItems[index];
        }
        return pool->items[draw(pool->items.size())];
    };
    roll.hasItem = true;
    if (factionPool)
    {
        std::uint64_t total = 0;
        for (const auto& entry : factionPool->entries)
        {
            total += entry.weight;
        }
        auto pick = draw(total);
        for (const auto& entry : factionPool->entries)
        {
            if (pick < entry.weight)
            {
                roll.quantity = entry.minQuantity + (entry.maxQuantity > entry.minQuantity ? static_cast<std::uint32_t>(draw(static_cast<std::uint64_t>(entry.maxQuantity) - entry.minQuantity + 1)) : 0U);
                roll.item     = entry.item != 0 ? entry.item : levelBandItem();
                break;
            }
            pick -= entry.weight;
        }
    }
    else if (gilOverride && !gilOverride->items.empty())
    {
        const auto& chosen = gilOverride->items[draw(gilOverride->items.size())];
        roll.item          = chosen.item;
        roll.quantity      = chosen.quantity;
    }
    else
    {
        roll.item = levelBandItem();
    }
    return roll;
}

void ValidateBonusChestRules(const BonusChestRules& rules, const ValidationContext& context)
{
    const auto catalogRow = [&](std::uint32_t guildleveId) -> const MapLuaGuildleveEntry*
    {
        const auto found = std::find_if(context.catalog.begin(), context.catalog.end(), [=](const MapLuaGuildleveEntry& entry)
                                        {
                                            return entry.guildleveId == guildleveId;
                                        });
        return found == context.catalog.end() ? nullptr : &*found;
    };
    const auto itemKnown = [&](std::uint32_t id)
    {
        return id == 0 || std::any_of(context.items.begin(), context.items.end(), [id](const MapLuaItemEntry& item)
                                      {
                                          return item.itemId == id;
                                      });
    };
    const auto leve = [&](std::uint32_t guildleveId, std::string_view list)
    {
        const auto* entry = catalogRow(guildleveId);
        if (!entry || std::find(rules.classTypes.begin(), rules.classTypes.end(), entry->classType) == rules.classTypes.end())
        {
            bad(list, "guildleve " + std::to_string(guildleveId) + " is not a catalog leve of a chest class type");
        }
    };
    for (const auto& row : rules.gilOverrides)
    {
        leve(row.guildleveId, "leve_gil_overrides");
        for (const auto& item : row.items)
        {
            if (!itemKnown(item.item))
            {
                bad("leve_gil_overrides", "unknown item " + std::to_string(item.item));
            }
        }
    }
    for (const auto& row : rules.positions)
    {
        leve(row.guildleveId, "chest_positions");
    }
    for (const auto& row : rules.factionPools)
    {
        leve(row.guildleveId, "faction_pools");
        for (const auto& entry : row.entries)
        {
            if (!itemKnown(entry.item))
            {
                bad("faction_pools", "unknown item " + std::to_string(entry.item));
            }
        }
    }
}

const BonusChestRules& LoadBonusChestRules()
{
    static const auto rules = DecodeBonusChestRules(data::ReadFile("data/guildleve_bonus_chests.yaml"));
    return rules;
}

void ApplyAimCredits(MapLuaGuildleveEntry& catalog)
{
    if (!catalog.placement || !catalog.placement->adds)
    {
        return;
    }
    const std::array<std::int8_t*, 4> aims{ &catalog.aim1, &catalog.aim2, &catalog.aim3, &catalog.aim4 };
    for (const AddRule& add : *catalog.placement->adds)
    {
        if (add.creditAim)
        {
            ++*aims[*add.creditAim];
        }
    }
}

} // namespace bahamut::map::data::guildleves
