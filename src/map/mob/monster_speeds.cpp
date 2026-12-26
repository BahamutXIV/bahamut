#include "monster_speeds.h"

#include "protocol/game/s2c/0x00d0_set_actor_speed.h"
#include "yaml_parser.h"

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

MonsterSpeeds monsterSpeeds;

} // namespace

MonsterSpeeds DecodeMonsterSpeeds(const std::string_view yamlText)
{
    const auto root = yaml::Read(yamlText);
    yaml::Fields(root, { "classes" });
    const auto classes = root["classes"];
    if (!classes || !classes.IsMap())
    {
        throw std::runtime_error("classes: expected YAML mapping");
    }
    MonsterSpeeds result;
    for (const auto& entry : classes)
    {
        const auto        classId = entry.first.as<std::uint32_t>();
        const std::string locator = "classes." + std::to_string(classId);
        ActorGaitSpeeds   speeds{};
        try
        {
            yaml::Fields(entry.second, { "walk", "run", "hover" });
            speeds = { yaml::Required<float>(entry.second, "walk"), yaml::Required<float>(entry.second, "run") };
            if (const auto hover = entry.second["hover"])
            {
                speeds.hover = hover.as<std::vector<float>>();
            }
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(locator + ": " + error.what());
        }
        if (!std::isfinite(speeds.walk) || !std::isfinite(speeds.run) || speeds.walk <= 0.0F || speeds.run <= 0.0F)
        {
            throw std::runtime_error(locator + ": walk and run must be positive");
        }
        for (const float height : speeds.hover)
        {
            if (!std::isfinite(height) || height <= 0.0F)
            {
                throw std::runtime_error(locator + ": hover heights must be positive");
            }
        }
        if (!result.emplace(classId, speeds).second)
        {
            throw std::runtime_error(locator + ": duplicate actor class");
        }
    }
    return result;
}

void SetMonsterSpeeds(MonsterSpeeds speeds)
{
    monsterSpeeds = std::move(speeds);
}

bool IsListedMonsterSpeedClass(const std::uint32_t actorClassId)
{
    return monsterSpeeds.contains(actorClassId);
}

ActorGaitSpeeds ResolveActorGaitSpeeds(const std::uint32_t actorClassId, const std::optional<float> authoredRun)
{
    const auto            found = monsterSpeeds.find(actorClassId);
    const ActorGaitSpeeds base  = found != monsterSpeeds.end()
                                      ? found->second
                                      : ActorGaitSpeeds{ protocol::map::kSetActorSpeedDefaultWalk, protocol::map::kSetActorSpeedDefaultRun };
    if (!authoredRun.has_value())
    {
        return base;
    }
    return { base.walk * (*authoredRun / base.run), *authoredRun };
}

float ResolveActorHoverHeight(const std::uint32_t actorClassId, const std::uint32_t actorId)
{
    const auto found = monsterSpeeds.find(actorClassId);
    if (found == monsterSpeeds.end() || found->second.hover.empty())
    {
        return 0.0F;
    }
    return found->second.hover[actorId % found->second.hover.size()];
}

} // namespace bahamut::map
