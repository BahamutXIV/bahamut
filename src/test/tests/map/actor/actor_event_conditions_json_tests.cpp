#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"

#include "actor/actor_event_conditions_json.h"

#include <cmath>
#include <optional>
#include <string_view>

namespace
{

bool NearlyEqual(float value, float expected)
{
    return std::fabs(value - expected) < 0.001F;
}

constexpr std::string_view kYdaJson = R"({
  "talkEventConditions": [
    { "unknown1": 1, "unknown2": 0, "conditionName": "talkDefault" }
  ],
  "noticeEventConditions": [
    { "unknown1": 1, "unknown2": 0, "conditionName": "noticeEvent" }
  ],
  "emoteEventConditions": [],
  "pushWithCircleEventConditions": [
    { "conditionName": "pushDefault", "radius": 3.0, "silent": false, "outwards": false }
  ]
})";

constexpr std::string_view kStoperJson = R"({
  "talkEventConditions": [],
  "noticeEventConditions": [
    { "unknown1": 1, "unknown2": 0, "conditionName": "noticeEvent" }
  ],
  "emoteEventConditions": [],
  "pushWithCircleEventConditions": [
    { "conditionName": "exit", "radius": 40.0, "silent": true, "outwards": true },
    { "conditionName": "caution", "radius": 30.0, "silent": true, "outwards": true }
  ]
})";

constexpr std::string_view kFanStringJson = R"({
  "pushWithFanEventConditions": [
    { "radius": "4.0", "outwards": "false", "silent": "true", "conditionName": "pushCommandIn" }
  ]
})";

// actor_class rows 1090119 / 1090283 / 1090285 ship their push circle disarmed.
constexpr std::string_view kDisarmedPushJson = R"({
  "pushWithCircleEventConditions": [
    { "isEnabled": "false", "radius": "10.0", "outwards": "false", "silent": "false", "conditionName": "pushDefault" }
  ]
})";

constexpr std::string_view kArmedPushJson = R"({
  "pushWithCircleEventConditions": [
    { "isEnabled": true, "radius": "10.0", "conditionName": "pushDefault" }
  ],
  "pushWithFanEventConditions": [
    { "isEnabled": "false", "conditionName": "pushFan" }
  ],
  "pushWithBoxEventConditions": [
    { "isEnabled": "false", "conditionName": "pushBox" }
  ]
})";

TEST_CASE("Yda event conditions parse from JSON", "[map][actor-event-conditions-json]")
{
    std::optional<bahamut::map::ActorEventConditions> parsed =
        bahamut::map::ParseActorEventConditions(kYdaJson);
    BAHAMUT_REQUIRE(parsed.has_value(), "Yda conditions should parse");

    BAHAMUT_REQUIRE(parsed->talkEventConditions.size() == 1, "Yda has one talk condition");
    BAHAMUT_REQUIRE(parsed->noticeEventConditions.size() == 1, "Yda has one notice condition");
    BAHAMUT_REQUIRE(parsed->emoteEventConditions.empty(), "Yda has no emote condition");
    BAHAMUT_REQUIRE(parsed->pushWithCircleEventConditions.size() == 1, "Yda has one push circle");

    if (!parsed->talkEventConditions.empty())
    {
        const bahamut::map::TalkEventCondition& talk = parsed->talkEventConditions[0];
        BAHAMUT_REQUIRE((talk.priority == 1 && talk.nonBlocking == 0), "Yda talk priority and leaf selector");
        BAHAMUT_REQUIRE(talk.conditionName == "talkDefault", "Yda talk name");
    }

    if (!parsed->pushWithCircleEventConditions.empty())
    {
        const bahamut::map::PushCircleEventCondition& push = parsed->pushWithCircleEventConditions[0];
        BAHAMUT_REQUIRE(push.conditionName == "pushDefault", "Yda push name");
        BAHAMUT_REQUIRE(NearlyEqual(push.radius, 3.0F), "Yda push radius 3.0");
        BAHAMUT_REQUIRE(!push.outwards, "Yda push inwards");
        BAHAMUT_REQUIRE(!push.silent, "Yda push not silent");
        BAHAMUT_REQUIRE(push.isEnabled, "Yda push defaults to enabled when isEnabled is absent");
    }
}

TEST_CASE("Push condition isEnabled arms or disarms the push circle fan and box", "[map][actor-event-conditions-json]")
{
    std::optional<bahamut::map::ActorEventConditions> disarmed =
        bahamut::map::ParseActorEventConditions(kDisarmedPushJson);
    BAHAMUT_REQUIRE((disarmed.has_value() && disarmed->pushWithCircleEventConditions.size() == 1), "disarmed push conditions should parse");

    const bahamut::map::PushCircleEventCondition& circle =
        disarmed->pushWithCircleEventConditions[0];
    BAHAMUT_REQUIRE(!circle.isEnabled, "isEnabled \"false\" should disarm the push circle");
    BAHAMUT_REQUIRE((circle.conditionName == "pushDefault" && NearlyEqual(circle.radius, 10.0F) && !circle.silent), "disarmed push circle should keep its name, radius and silent flag");

    std::optional<bahamut::map::ActorEventConditions> mixed =
        bahamut::map::ParseActorEventConditions(kArmedPushJson);
    BAHAMUT_REQUIRE((mixed.has_value() && mixed->pushWithCircleEventConditions.size() == 1 && mixed->pushWithFanEventConditions.size() == 1 && mixed->pushWithBoxEventConditions.size() == 1), "mixed push conditions should parse");

    BAHAMUT_REQUIRE(mixed->pushWithCircleEventConditions[0].isEnabled, "isEnabled boolean true should arm the push circle");
    BAHAMUT_REQUIRE(!mixed->pushWithFanEventConditions[0].isEnabled, "isEnabled \"false\" should disarm the push fan");
    BAHAMUT_REQUIRE(!mixed->pushWithBoxEventConditions[0].isEnabled, "isEnabled \"false\" should disarm the push box");
}

TEST_CASE("Stoper event conditions parse two push circles", "[map][actor-event-conditions-json]")
{
    std::optional<bahamut::map::ActorEventConditions> parsed =
        bahamut::map::ParseActorEventConditions(kStoperJson);
    BAHAMUT_REQUIRE(parsed.has_value(), "stoper conditions should parse");

    BAHAMUT_REQUIRE(parsed->talkEventConditions.empty(), "stoper has no talk");
    BAHAMUT_REQUIRE(parsed->pushWithCircleEventConditions.size() == 2, "stoper has two push circles");
    if (parsed->pushWithCircleEventConditions.size() == 2)
    {
        const bahamut::map::PushCircleEventCondition& exit    = parsed->pushWithCircleEventConditions[0];
        const bahamut::map::PushCircleEventCondition& caution = parsed->pushWithCircleEventConditions[1];
        BAHAMUT_REQUIRE((exit.conditionName == "exit" && NearlyEqual(exit.radius, 40.0F) && exit.outwards && exit.silent), "stoper exit fence (r40, outwards, silent)");
        BAHAMUT_REQUIRE((caution.conditionName == "caution" && NearlyEqual(caution.radius, 30.0F) && caution.outwards), "stoper caution fence (r30, outwards)");
    }
}

TEST_CASE("Fan push condition coerces string values", "[map][actor-event-conditions-json]")
{
    std::optional<bahamut::map::ActorEventConditions> parsed =
        bahamut::map::ParseActorEventConditions(kFanStringJson);
    BAHAMUT_REQUIRE(parsed.has_value(), "fan conditions should parse");

    BAHAMUT_REQUIRE(parsed->pushWithFanEventConditions.size() == 1, "one fan condition");

    const bahamut::map::PushFanEventCondition& fan = parsed->pushWithFanEventConditions[0];
    BAHAMUT_REQUIRE(fan.conditionName == "pushCommandIn", "fan name");
    BAHAMUT_REQUIRE(NearlyEqual(fan.radius, 4.0F), "fan radius coerced from string");
    BAHAMUT_REQUIRE(!fan.outwards, "fan outwards coerced from string false");
    BAHAMUT_REQUIRE(fan.silent, "fan silent coerced from string true");
}

TEST_CASE("Push condition height is read only when given", "[map][actor-event-conditions-json]")
{
    std::optional<bahamut::map::ActorEventConditions> parsed =
        bahamut::map::ParseActorEventConditions(R"({
  "pushWithCircleEventConditions": [
    { "conditionName": "tall", "radius": 6.0, "height": "30.0" },
    { "conditionName": "plain", "radius": 6.0 }
  ],
  "pushWithFanEventConditions": [
    { "conditionName": "door", "radius": 4.0, "height": 5.0 }
  ]
})");
    BAHAMUT_REQUIRE((parsed.has_value() && parsed->pushWithCircleEventConditions.size() == 2 && parsed->pushWithFanEventConditions.size() == 1), "height conditions should parse");

    BAHAMUT_REQUIRE(parsed->pushWithCircleEventConditions[0].height == 30.0F, "circle height should parse from a string");
    BAHAMUT_REQUIRE(!parsed->pushWithCircleEventConditions[1].height.has_value(), "an absent height should stay unset");
    BAHAMUT_REQUIRE(parsed->pushWithFanEventConditions[0].height == 5.0F, "fan height should parse");
}

TEST_CASE("Event conditions JSON rejects malformed input and yields empty lists for an empty object", "[map][actor-event-conditions-json]")
{
    BAHAMUT_REQUIRE(!bahamut::map::ParseActorEventConditions("{ not json").has_value(), "malformed JSON yields nullopt");
    BAHAMUT_REQUIRE(!bahamut::map::ParseActorEventConditions("[]").has_value(), "non-object root yields nullopt");

    std::optional<bahamut::map::ActorEventConditions> empty =
        bahamut::map::ParseActorEventConditions("{}");
    BAHAMUT_REQUIRE((empty.has_value() && empty->talkEventConditions.empty() && empty->pushWithCircleEventConditions.empty()), "empty object yields empty condition lists, not nullopt");
}

} // namespace
