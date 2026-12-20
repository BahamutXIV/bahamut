#include "actor_event_conditions_json.h"

#include "json.h"

#include <cstdint>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

using bahamut::common::Json;

[[nodiscard]] std::optional<double> asNumber(const Json& value)
{
    if (value.is_number())
    {
        return value.get<double>();
    }

    if (value.is_string())
    {
        try
        {
            return std::stod(value.get<std::string>());
        }
        catch (...)
        {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

[[nodiscard]] bool asBool(const Json& value, bool fallback)
{
    if (value.is_boolean())
    {
        return value.get<bool>();
    }

    if (value.is_string())
    {
        const std::string text = value.get<std::string>();
        if (text == "true")
        {
            return true;
        }

        if (text == "false")
        {
            return false;
        }
    }

    if (value.is_number())
    {
        return value.get<double>() != 0.0;
    }

    return fallback;
}

[[nodiscard]] std::uint32_t asUInt(const Json& value, std::uint32_t fallback)
{
    std::optional<double> number = asNumber(value);
    if (!number.has_value() || *number < 0.0)
    {
        return fallback;
    }

    return static_cast<std::uint32_t>(*number);
}

[[nodiscard]] std::string asString(const Json& value)
{
    return value.is_string() ? value.get<std::string>() : std::string{};
}

[[nodiscard]] const Json* Field(const Json& object, const char* key)
{
    const Json::const_iterator found = object.find(key);
    return found == object.end() ? nullptr : &*found;
}

template <typename Visit>
void forEachObject(const Json& root, const char* key, Visit&& visit)
{
    const Json* array = Field(root, key);
    if (array == nullptr || !array->is_array())
    {
        return;
    }

    for (const Json& entry : *array)
    {
        if (entry.is_object())
        {
            visit(entry);
        }
    }
}

template <typename PushCondition>
void readPushCondition(const Json& entry, PushCondition& condition)
{
    if (const Json* value = Field(entry, "conditionName"))
    {
        condition.conditionName = asString(*value);
    }

    if (const Json* value = Field(entry, "radius"))
    {
        if (std::optional<double> radius = asNumber(*value))
        {
            condition.radius = static_cast<float>(*radius);
        }
    }

    if (const Json* value = Field(entry, "height"))
    {
        if (std::optional<double> height = asNumber(*value))
        {
            condition.height = static_cast<float>(*height);
        }
    }

    if (const Json* value = Field(entry, "outwards"))
    {
        condition.outwards = asBool(*value, condition.outwards);
    }

    if (const Json* value = Field(entry, "silent"))
    {
        condition.silent = asBool(*value, condition.silent);
    }

    if (const Json* value = Field(entry, "isEnabled"))
    {
        condition.isEnabled = asBool(*value, condition.isEnabled);
    }
}

} // namespace

std::optional<ActorEventConditions> ParseActorEventConditions(std::string_view json)
{
    Json root = Json::parse(json.begin(), json.end(), nullptr, false);
    if (root.is_discarded() || !root.is_object())
    {
        return std::nullopt;
    }

    ActorEventConditions conditions;

    forEachObject(root, "talkEventConditions", [&](const Json& entry)
                  {
                      TalkEventCondition condition;
                      if (const Json* value = Field(entry, "unknown1"))
                      {
                          condition.priority = static_cast<std::uint8_t>(asUInt(*value, condition.priority));
                      }
                      if (const Json* value = Field(entry, "unknown2"))
                      {
                          condition.nonBlocking = static_cast<std::uint8_t>(asUInt(*value, condition.nonBlocking));
                      }
                      if (const Json* value = Field(entry, "conditionName"))
                      {
                          condition.conditionName = asString(*value);
                      }
                      conditions.talkEventConditions.push_back(std::move(condition));
                  });

    forEachObject(root, "noticeEventConditions", [&](const Json& entry)
                  {
                      NoticeEventCondition condition;
                      if (const Json* value = Field(entry, "unknown1"))
                      {
                          condition.unknown1 = static_cast<std::uint8_t>(asUInt(*value, condition.unknown1));
                      }
                      if (const Json* value = Field(entry, "unknown2"))
                      {
                          condition.unknown2 = static_cast<std::uint8_t>(asUInt(*value, condition.unknown2));
                      }
                      if (const Json* value = Field(entry, "conditionName"))
                      {
                          condition.conditionName = asString(*value);
                      }
                      conditions.noticeEventConditions.push_back(std::move(condition));
                  });

    forEachObject(root, "emoteEventConditions", [&](const Json& entry)
                  {
                      EmoteEventCondition condition;
                      if (const Json* value = Field(entry, "unknown1"))
                      {
                          condition.unknown1 = static_cast<std::uint8_t>(asUInt(*value, condition.unknown1));
                      }
                      if (const Json* value = Field(entry, "unknown2"))
                      {
                          condition.unknown2 = static_cast<std::uint8_t>(asUInt(*value, condition.unknown2));
                      }
                      if (const Json* value = Field(entry, "emoteId"))
                      {
                          condition.emoteId = static_cast<std::uint16_t>(asUInt(*value, condition.emoteId));
                      }
                      if (const Json* value = Field(entry, "conditionName"))
                      {
                          condition.conditionName = asString(*value);
                      }
                      conditions.emoteEventConditions.push_back(std::move(condition));
                  });

    forEachObject(root, "pushWithCircleEventConditions", [&](const Json& entry)
                  {
                      PushCircleEventCondition condition;
                      readPushCondition(entry, condition);
                      conditions.pushWithCircleEventConditions.push_back(std::move(condition));
                  });

    forEachObject(root, "pushWithFanEventConditions", [&](const Json& entry)
                  {
                      PushFanEventCondition condition;
                      readPushCondition(entry, condition);
                      conditions.pushWithFanEventConditions.push_back(std::move(condition));
                  });

    forEachObject(root, "pushWithBoxEventConditions", [&](const Json& entry)
                  {
                      PushBoxEventCondition condition;
                      if (const Json* value = Field(entry, "conditionName"))
                      {
                          condition.conditionName = asString(*value);
                      }
                      if (const Json* value = Field(entry, "reactName"))
                      {
                          condition.reactName = asString(*value);
                      }
                      if (const Json* value = Field(entry, "bgObj"))
                      {
                          condition.bgObj = asUInt(*value, condition.bgObj);
                      }
                      if (const Json* value = Field(entry, "layout"))
                      {
                          condition.layout = asUInt(*value, condition.layout);
                      }
                      if (const Json* value = Field(entry, "outwards"))
                      {
                          condition.outwards = asBool(*value, condition.outwards);
                      }
                      if (const Json* value = Field(entry, "silent"))
                      {
                          condition.silent = asBool(*value, condition.silent);
                      }
                      if (const Json* value = Field(entry, "isEnabled"))
                      {
                          condition.isEnabled = asBool(*value, condition.isEnabled);
                      }
                      conditions.pushWithBoxEventConditions.push_back(std::move(condition));
                  });

    return conditions;
}

} // namespace bahamut::map
