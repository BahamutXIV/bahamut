#include "content/content_actor_spawn.h"

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actor_lookup.h"
#include "actor/script/script_actor_spawn.h"
#include "content/content_state.h"
#include "data/enums/bnpc_class.h"
#include "director/mob_spawn_points.h"
#include "map_runtime_internal.h"
#include "mob/mob_parts.h"
#include "protocol/game/support/lua_params.h"
#include "utils/mobutils.h"
#include "zone/zone_definition.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

namespace runtime_detail
{

using protocol::game::support::AppendLuaBoolean;
using protocol::game::support::AppendLuaInt32;
using protocol::game::support::AppendLuaString;

inline constexpr std::uint32_t    kGridaniaStarterContentSpawnZoneId = 166;
inline constexpr std::string_view kGridaniaStarterContentSpawnName =
    "SimpleContent30010";
inline constexpr std::uint32_t    kLimsaStarterContentSpawnZoneId = 193;
inline constexpr std::string_view kLimsaStarterContentSpawnName =
    "SimpleContent30002";
inline constexpr std::uint32_t    kUldahStarterContentSpawnZoneId = 184;
inline constexpr std::string_view kUldahStarterContentSpawnName =
    "SimpleContent30079";
inline constexpr std::uint32_t    kMan0l1EscortContentSpawnZoneId = 128;
inline constexpr std::string_view kMan0l1EscortContentSpawnName =
    "SimpleContentMan0l101";
inline constexpr std::uint32_t    kMan0g1EscortContentSpawnZoneId = 150;
inline constexpr std::string_view kMan0g1EscortContentSpawnName =
    "SimpleContentMan0g101";
inline constexpr std::uint32_t    kMan0u1ColiseumContentSpawnZoneId = 209;
inline constexpr std::string_view kMan0u1ColiseumContentSpawnName =
    "SimpleContentMan0u101";
inline constexpr std::uint32_t    kMan0u1EscortContentSpawnZoneId = 170;
inline constexpr std::string_view kMan0u1EscortContentSpawnName =
    "SimpleContentMan0u102";
inline constexpr std::uint32_t    kMan200NamingContentSpawnZoneId = 181;
inline constexpr std::string_view kMan200NamingContentSpawnName =
    "SimpleContent30080";
inline constexpr std::uint32_t    kMan2l0DuelContentSpawnZoneId = 192;
inline constexpr std::string_view kMan2l0DuelContentSpawnName =
    "SimpleContentMan2l001";
inline constexpr std::uint32_t    kMan2g0FightContentSpawnZoneId = 153;
inline constexpr std::string_view kMan2g0FightContentSpawnName =
    "SimpleContentMan2g001";
// Zone 170 hosts the man0u1 escort area as well; mob_groups.private_area_name
// is what keeps the two rosters apart (see mob_spawn_points.cpp).
inline constexpr std::uint32_t    kMan2u0FightContentSpawnZoneId = 170;
inline constexpr std::string_view kMan2u0FightContentSpawnName =
    "SimpleContentMan2u001";
inline constexpr std::uint32_t    kMan206GroveContentSpawnZoneId = 151;
inline constexpr std::string_view kMan206GroveContentSpawnName =
    "SimpleContentMan20601";
inline constexpr std::uint32_t    kMan300MesaContentSpawnZoneId = 171;
inline constexpr std::string_view kMan300MesaContentSpawnName =
    "SimpleContentMan30001";
inline constexpr std::uint32_t    kMan304AssemblyContentSpawnZoneId = 181;
inline constexpr std::string_view kMan304AssemblyContentSpawnName =
    "SimpleContentMan30401";
inline constexpr std::uint32_t    kMan308CourtContentSpawnZoneId = 209;
inline constexpr std::string_view kMan308CourtContentSpawnName =
    "SimpleContentMan30801";
inline constexpr std::uint32_t    kMan308CellContentSpawnZoneId = 174;
inline constexpr std::string_view kMan308CellContentSpawnName =
    "SimpleContentMan30802";
inline constexpr std::uint32_t    kMan308BowlContentSpawnZoneId = 240;
inline constexpr std::string_view kMan308BowlContentSpawnName =
    "SimpleContentMan30803";
inline constexpr std::uint32_t    kMan402NineIviesContentSpawnZoneId = 151;
inline constexpr std::string_view kMan402NineIviesContentSpawnName =
    "SimpleContentMan40201";
inline constexpr std::uint32_t    kMan406HallContentSpawnZoneId = 181;
inline constexpr std::string_view kMan406HallContentSpawnName =
    "SimpleContentMan40601";
inline constexpr std::uint32_t    kMan406FieldContentSpawnZoneId = 190;
inline constexpr std::string_view kMan406FieldContentSpawnName =
    "SimpleContentMan40602";
inline constexpr std::uint32_t    kMan406EchoContentSpawnZoneId = 190;
inline constexpr std::string_view kMan406EchoContentSpawnName =
    "SimpleContentMan40603";
inline constexpr std::uint32_t    kMan406CampContentSpawnZoneId = 190;
inline constexpr std::string_view kMan406CampContentSpawnName =
    "SimpleContentMan40604";

[[nodiscard]] std::vector<std::uint8_t> BuildContentSpawnSimpleNpcInitReturnParams()
{
    std::vector<std::uint8_t> params;
    AppendLuaBoolean(params, false);
    AppendLuaBoolean(params, false);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, 0);
    return params;
}

[[nodiscard]] std::vector<std::uint8_t> BuildContentSpawnInitReturnParams(
    ContentActorSpawnInitKind kind,
    std::uint8_t              partsMask,
    bool                      active)
{
    if (kind == ContentActorSpawnInitKind::BattleNpc)
    {
        return BuildBattleNpcInitReturnParams(partsMask, active);
    }
    if (kind == ContentActorSpawnInitKind::GuildleveSearchPoint)
    {
        // xivl-captures:docs/guildleve-search-point-actor.md
        std::vector<std::uint8_t> params;
        AppendLuaBoolean(params, false);
        AppendLuaBoolean(params, false);
        AppendLuaInt32(params, 0);
        AppendLuaInt32(params, 1);
        AppendLuaString(params, "TEST");
        return params;
    }

    return BuildContentSpawnSimpleNpcInitReturnParams();
}

[[nodiscard]] CharacterAppearance MakeContentSpawnAppearance(
    std::uint32_t                                                 modelId,
    const std::array<std::uint32_t, kCharacterAppearanceIdCount>& appearanceIds)
{
    CharacterAppearance appearance;
    appearance.baseId        = modelId;
    appearance.modelId       = modelId;
    appearance.appearanceIds = appearanceIds;
    return appearance;
}

// A record that carries no model and no appearance ids describes a class band
// rather than one actor, so the actor's own actor_class_graphic row supplies the
// appearance. A record with either one is deliberate and wins.
[[nodiscard]] CharacterAppearance ContentSpawnAppearanceFor(
    const ContentActorSpawnMetadata& metadata,
    const CharacterAppearance*       graphicRow)
{
    const bool hasAppearanceIds = std::any_of(
        metadata.appearanceIds.begin(),
        metadata.appearanceIds.end(),
        [](std::uint32_t id)
        {
            return id != 0U;
        });
    if (metadata.modelId == 0U && !hasAppearanceIds && graphicRow != nullptr)
    {
        return *graphicRow;
    }

    return MakeContentSpawnAppearance(metadata.modelId, metadata.appearanceIds);
}

[[nodiscard]] const ActorEventConditions& ContentSpawnNoticeEventConditions()
{
    static const ActorEventConditions conditions = []
    {
        ActorEventConditions value;
        value.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        return value;
    }();

    return conditions;
}

[[nodiscard]] const ActorEventConditions& GridaniaOpeningStoperEventConditions()
{
    static const ActorEventConditions conditions = []
    {
        ActorEventConditions value;
        value.noticeEventConditions.push_back({ 1, 0, "noticeEvent" });
        value.pushWithCircleEventConditions.push_back({ "exit", 40.0F, true, true });
        value.pushWithCircleEventConditions.push_back({ "caution", 30.0F, true, true });
        return value;
    }();

    return conditions;
}

// Mirrors actor_class 1290003's radii; the direction is inverted like the 1290002 fence's,
// because an inward circle fires at spawn while the zone-in waiter is parked on the veil.
[[nodiscard]] const ActorEventConditions& EscortRingEventConditions()
{
    static const ActorEventConditions conditions = []
    {
        ActorEventConditions value;
        value.noticeEventConditions.push_back({ 1, 0, "noticeEvent" });
        value.pushWithCircleEventConditions.push_back({ "exit", 60.0F, true, true });
        value.pushWithCircleEventConditions.push_back({ "caution", 50.0F, true, true });
        return value;
    }();

    return conditions;
}

[[nodiscard]] const ActorEventConditions& SnpcCompanionTalkEventConditions()
{
    static const ActorEventConditions conditions = []
    {
        ActorEventConditions value;
        value.talkEventConditions.push_back({ 4, 0, "talkDefault" });
        value.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        return value;
    }();

    return conditions;
}

// Mirrors actor_class 1090189's push row: a content-spawned trigger gets no
// quest ENpc overlay, so the circle is enabled here.
[[nodiscard]] const ActorEventConditions& ContentPushTriggerEventConditions()
{
    static const ActorEventConditions conditions = []
    {
        ActorEventConditions value;
        value.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
        value.pushWithCircleEventConditions.push_back({ "pushDefault", 6.0F, false, false });
        return value;
    }();

    return conditions;
}

[[nodiscard]] const ActorEventConditions* ContentSpawnEventConditions(
    ContentActorSpawnEventConditionKind kind)
{
    if (kind == ContentActorSpawnEventConditionKind::PushTrigger)
    {
        return &ContentPushTriggerEventConditions();
    }
    if (kind == ContentActorSpawnEventConditionKind::GridaniaOpeningStoper)
    {
        return &GridaniaOpeningStoperEventConditions();
    }
    if (kind == ContentActorSpawnEventConditionKind::EscortRing)
    {
        return &EscortRingEventConditions();
    }
    // An ally the player can talk to needs the same talkDefault the client gets
    // for a companion; without the condition no 0x012E ever defines the talk.
    if (kind == ContentActorSpawnEventConditionKind::SnpcTalk ||
        kind == ContentActorSpawnEventConditionKind::AllyTalk ||
        kind == ContentActorSpawnEventConditionKind::GuildleveBonusChestTalk)
    {
        return &SnpcCompanionTalkEventConditions();
    }

    if (kind == ContentActorSpawnEventConditionKind::GuildleveWarpTalk)
    {
        // Imported actor_class 1200040 supplies the result point's client triggers.
        // Circles: xivl-captures:sources/pcap-1.23b/manifest.yaml (party_battle_leve).
        static const ActorEventConditions conditions = []
        {
            ActorEventConditions value;
            value.talkEventConditions.push_back({ 4, 0, "talkDefault" });
            value.noticeEventConditions.push_back({ 4, 0, "pushCommand" });
            value.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
            value.pushWithCircleEventConditions.push_back({ "pushCommandIn", 5.0F, false, true, true, 30.0F });
            value.pushWithCircleEventConditions.push_back({ "pushCommandOut", 5.0F, true, true, true, 30.0F });
            return value;
        }();
        return &conditions;
    }
    if (kind == ContentActorSpawnEventConditionKind::GuildleveSearchPointTalk)
    {
        // https://github.com/XIVLegacy/xivl-captures/blob/96b434970ded0798f9d61293762a85bd79a97dad/docs/guildleve-search-point-actor.md#L25
        static const ActorEventConditions conditions = []
        {
            ActorEventConditions value;
            value.talkEventConditions.push_back({ 4, 0, "talkDefault" });
            value.noticeEventConditions.push_back({ 4, 0, "pushCommand" });
            value.noticeEventConditions.push_back({ 0, 1, "noticeEvent" });
            value.pushWithCircleEventConditions.push_back({ "pushCommandIn", 2.0F, false, true, true, 30.0F });
            value.pushWithCircleEventConditions.push_back({ "pushCommandOut", 2.0F, true, true, true, 30.0F });
            return value;
        }();
        return &conditions;
    }
    if (kind == ContentActorSpawnEventConditionKind::GuildleveInteractionTalk)
    {
        // sql/actor_class.sql: class 1000001 uses @TALK_NOTICE_1_EMPTY_CONDITIONS.
        static const ActorEventConditions conditions = []
        {
            ActorEventConditions value;
            value.talkEventConditions.push_back({ 1, 0, "talkDefault" });
            value.noticeEventConditions.push_back({ 1, 0, "noticeEvent" });
            return value;
        }();
        return &conditions;
    }

    return &ContentSpawnNoticeEventConditions();
}

[[nodiscard]] ActorEventConditions ContentSpawnEventConditionsFor(
    const ContentActorSpawnMetadata& metadata)
{
    ActorEventConditions conditions = *ContentSpawnEventConditions(metadata.eventConditionKind);
    if (metadata.eventConditionKind == ContentActorSpawnEventConditionKind::PushTrigger &&
        metadata.pushRadius > 0.0F)
    {
        for (PushCircleEventCondition& circle : conditions.pushWithCircleEventConditions)
        {
            circle.radius = metadata.pushRadius;
        }
    }

    return conditions;
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
GridaniaStarterContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 4> metadata = { { { 2290005,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
                                                                           1400004,
                                                                           23,
                                                                           5,
                                                                           { 3, 9447437, 8192, 1024, 98, 310379590, 0, 0, 0, 0, 0, 0, 20507, 7589, 16641, 3265, 9504, 168960, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290006,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           2300120,
                                                                           23,
                                                                           2,
                                                                           { 2, 10511362, 8192, 1024, 114, 58723339, 59771915, 0, 0, 0, 0, 0, 10529, 10532, 1664, 10528, 3234, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2201407,
                                                                           "/Chara/Npc/Monster/Wolf/WolfStandard",
                                                                           3201406,
                                                                           23,
                                                                           10023,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1090384,
                                                                           "/Chara/Npc/Object/OpeningStoperF0B1",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::GridaniaOpeningStoper } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
LimsaStarterContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 2205403,
                                                                           "/Chara/Npc/Monster/Jellyfish/JellyfishScenarioLimsaLv00",
                                                                           3205403,
                                                                           23,
                                                                           10510,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290001,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
                                                                           1900006,
                                                                           23,
                                                                           8,
                                                                           { 2, 9454603, 8192, 4096, 113, 331351046, 0, 0, 0, 0, 0, 0, 0, 4387, 5347, 1024, 5443, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290002,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1600179,
                                                                           23,
                                                                           7,
                                                                           { 4, 12603398, 8197, 8192, 109, 147850241, 0, 0, 0, 0, 0, 0, 0, 11364, 5188, 11360, 15424, 216064, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
UldahStarterContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 2203301,
                                                                           "/Chara/Npc/Monster/Goobbue/GoobbueLesserStandard",
                                                                           3203301,
                                                                           23,
                                                                           10048,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290004,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1000010,
                                                                           23,
                                                                           1,
                                                                           { 2, 5264390, 8192, 4096, 97, 79693844, 0, 0, 0, 0, 0, 0, 0, 9413, 16644, 5347, 8576, 147456, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290003,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
                                                                           1200024,
                                                                           23,
                                                                           3,
                                                                           { 1, 10507270, 1792, 7168, 111, 0, 0, 0, 0, 0, 0, 0, 20493, 2304, 5344, 1024, 10496, 126976, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man0l1EscortContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 2290007,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1500024,
                                                                           23,
                                                                           6,
                                                                           { 2, 57738292, 1024, 3072, 0, 894436363, 0, 0, 0, 0, 0, 0, 6336, 1409, 9440, 5250, 6496, 168960, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2205603,
                                                                           "/Chara/Npc/Monster/Chigoe/ChigoeLesserStandard",
                                                                           3205603,
                                                                           23,
                                                                           10512,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// Weaponless child models require civilian state 0 to avoid the bind pose.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man0g1EscortContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 4> metadata = { { { 2290009,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1000029,
                                                                           23,
                                                                           21,
                                                                           { 2, 16791561, 5376, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1728, 1728, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290010,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1100025,
                                                                           23,
                                                                           21,
                                                                           { 2, 3158017, 7936, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2752, 2752, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2205603,
                                                                           "/Chara/Npc/Monster/Chigoe/ChigoeLesserStandard",
                                                                           3205603,
                                                                           23,
                                                                           10512,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// modelId and appearanceIds below are the actor_class_graphic derivation
// (base plus the packed appearance slots). LookupBattleNpcAppearance
// replaces them from the same table when the catalog is loaded.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man0u1ColiseumContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 1> metadata = { { { 2280157,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           3280156,
                                                                           23,
                                                                           1,
                                                                           { 1, 12598275, 767444992, 5120, 128, 79692880, 32513024, 0, 0, 0, 0, 0, 25638, 9379, 9344, 11361, 25633, 163840, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// Emerick and Merodaulyn, the man2l0 deck duelists; appearance packed from actor_class_graphic.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man2l0DuelContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 2> metadata = { { { 2290011,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1000005,
                                                                           23,
                                                                           1,
                                                                           { 1, 3159041, 256, 5120, 103, 147851265, 0, 0, 0, 0, 0, 0, 23655, 10369, 16387, 25696, 25632, 165888, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290012,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1200028,
                                                                           23,
                                                                           3,
                                                                           { 1, 7352333, 768, 3072, 104, 147852288, 0, 0, 0, 0, 0, 0, 11289, 14529, 15360, 14529, 15459, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man2g0 Spirit of the Wood fight: three allies, the elemental and
// O-App-Pesi, who joins as an ally battle NPC. 1000608's propertyFlags 23
// must stay in step with its sql/actor_class.sql row. 2290099 has no
// actor_class_graphic row, so the array below, packed from row 1000033, is
// the appearance the client streams.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man2g0FightContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 5> metadata = { { { 2290015,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1200014,
                                                                           23,
                                                                           3,
                                                                           { 3, 1049604, 768, 5120, 0, 210765825, 236979210, 0, 0, 0, 231736331, 0, 9345, 9345, 9472, 9281, 9312, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290016,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1200013,
                                                                           23,
                                                                           3,
                                                                           { 2, 4199438, 1792, 8192, 0, 210764840, 236979210, 0, 0, 0, 231736350, 0, 9408, 9376, 9760, 9284, 9316, 196608, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290017,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1900026,
                                                                           23,
                                                                           8,
                                                                           { 2, 4198406, 512, 4096, 0, 168821770, 0, 0, 0, 0, 0, 0, 19498, 14624, 3150, 14624, 10339, 249856, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1000608,
                                                                           "/Chara/Npc/Monster/Elemental/ElementalScenarioGridaniaLv20",
                                                                           3105201,
                                                                           23,
                                                                           10508,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1120, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2290099,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
                                                                           2000010,
                                                                           23,
                                                                           21,
                                                                           { 1, 3149838, 540541184, 2048, 0, 347081758, 0, 0, 0, 0, 0, 0, 0, 1921, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// F'lhaminn carries no main hand, so she spawns in civilian state 0 for
// the same reason the man0g1 children do.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man0u1EscortContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 2290008,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1900054,
                                                                           23,
                                                                           8,
                                                                           { 1, 55630903, 75499264, 3072, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10368, 1664, 25668, 21636, 198656, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2204010,
                                                                           "/Chara/Npc/Monster/Lemming/LemmingStandard",
                                                                           3204010,
                                                                           23,
                                                                           10502,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2080, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// Zone 170's second content area, kept apart from the escort roster by
// mob_groups.private_area_name. The allies and the two bystanders carry a
// talk condition so a talk on them reaches their script. Which conditions the
// client needs before it offers Talk is unverified against a capture.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man2u0FightContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 5> metadata = { { { 2290003,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningHealer",
                                                                           1200024,
                                                                           23,
                                                                           3,
                                                                           { 1, 10507270, 1792, 7168, 111, 0, 0, 0, 0, 0, 0, 0, 20493, 2304, 5344, 1024, 10496, 126976, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 2290014,
                                                                           "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                                           1600089,
                                                                           23,
                                                                           7,
                                                                           { 3, 59834421, 1536, 5120, 101, 79695902, 0, 0, 0, 0, 0, 0, 11301, 11460, 4225, 11459, 15457, 217088, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 2202106,
                                                                           "/Chara/Npc/Monster/Orebeetle/OrebeetleStandard",
                                                                           3202106,
                                                                           23,
                                                                           10033,
                                                                           { 5, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2048, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1000038,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           1900054,
                                                                           19,
                                                                           8,
                                                                           { 1, 55630903, 75499264, 3072, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10368, 1664, 1024, 21600, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000042,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           1100003,
                                                                           19,
                                                                           21,
                                                                           { 2, 9462789, 7936, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6848, 6848, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man206 stealth escort roster: four imperial classes, five sylph stations
// and the escort ring. Nine records carry modelId 0 and an empty appearance, so
// the loader supplies each class's actor_class_graphic row; 1290003 keeps its own.
// The stations carry a talk condition so a talk reaches the quest's prog-20 section.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man206GroveContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 10> metadata = { { { bahamut::data::kBnpcClassImperialRetiarius,
                                                                            "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                            3280004,
                                                                            23,
                                                                            0,
                                                                            {},
                                                                            2,
                                                                            ContentActorSpawnInitKind::BattleNpc,
                                                                            ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                          { bahamut::data::kBnpcClassImperialTriarius,
                                                                            "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                            3280002,
                                                                            23,
                                                                            0,
                                                                            {},
                                                                            2,
                                                                            ContentActorSpawnInitKind::BattleNpc,
                                                                            ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                          { bahamut::data::kBnpcClassImperialHastatus,
                                                                            "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                            3280005,
                                                                            23,
                                                                            0,
                                                                            {},
                                                                            2,
                                                                            ContentActorSpawnInitKind::BattleNpc,
                                                                            ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                          { bahamut::data::kBnpcClassImperialSpeculator,
                                                                            "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                            3280008,
                                                                            23,
                                                                            0,
                                                                            {},
                                                                            2,
                                                                            ContentActorSpawnInitKind::BattleNpc,
                                                                            ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                          { 1001085,
                                                                            "/Chara/Npc/Populace/PopulaceStandard",
                                                                            2450002,
                                                                            19,
                                                                            0,
                                                                            {},
                                                                            0,
                                                                            ContentActorSpawnInitKind::SimpleNpc,
                                                                            ContentActorSpawnEventConditionKind::AllyTalk },
                                                                          { 1001086,
                                                                            "/Chara/Npc/Populace/PopulaceStandard",
                                                                            2450004,
                                                                            19,
                                                                            0,
                                                                            {},
                                                                            0,
                                                                            ContentActorSpawnInitKind::SimpleNpc,
                                                                            ContentActorSpawnEventConditionKind::AllyTalk },
                                                                          { 1001178,
                                                                            "/Chara/Npc/Populace/PopulaceStandard",
                                                                            2450012,
                                                                            19,
                                                                            0,
                                                                            {},
                                                                            0,
                                                                            ContentActorSpawnInitKind::SimpleNpc,
                                                                            ContentActorSpawnEventConditionKind::AllyTalk },
                                                                          { 1001237,
                                                                            "/Chara/Npc/Populace/PopulaceStandard",
                                                                            2450020,
                                                                            19,
                                                                            0,
                                                                            {},
                                                                            0,
                                                                            ContentActorSpawnInitKind::SimpleNpc,
                                                                            ContentActorSpawnEventConditionKind::AllyTalk },
                                                                          { 1001238,
                                                                            "/Chara/Npc/Populace/PopulaceStandard",
                                                                            2450021,
                                                                            19,
                                                                            0,
                                                                            {},
                                                                            0,
                                                                            ContentActorSpawnInitKind::SimpleNpc,
                                                                            ContentActorSpawnEventConditionKind::AllyTalk },
                                                                          { 1290003,
                                                                            "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                            0,
                                                                            1,
                                                                            10999,
                                                                            { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                            0,
                                                                            ContentActorSpawnInitKind::BattleNpc,
                                                                            ContentActorSpawnEventConditionKind::EscortRing } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man300 mesa roster. Records carry model 0 and no appearance ids, so the
// loader supplies each class's actor_class_graphic row. Fighter class paths are
// a calibration; bahamut's actor_class rows carry none. Shaman flags 27 wire
// charaWork.property[3], which the index+1 reading maps to the client's
// isPropertyEnabled(4) (inference).
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man300MesaContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 9> metadata = { { { 1001050,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           1400008,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1001085,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           2450002,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1001086,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           2450004,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1001095,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000505,
                                                                           27,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1001098,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000508,
                                                                           27,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 2206404,
                                                                           "/Chara/Npc/Monster/Birdman/BirdmanStandard",
                                                                           3206404,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2206503,
                                                                           "/Chara/Npc/Monster/Lizardman/LizardmanPugilistStandard",
                                                                           3206503,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2206511,
                                                                           "/Chara/Npc/Monster/Lizardman/LizardmanArcherStandard",
                                                                           3206511,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1200084,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           0,
                                                                           1,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man308 cell roster: the two prisoners and the cave exit trigger the quest
// spawns through the ENpc registry.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man308CellContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 1001390,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000550,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1001391,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000551,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1090189,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           0,
                                                                           1,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::PushTrigger } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man308 Bowl of Embers roster. The tempered captive rows 2289001-2289003
// carry an empty class_path in actor_class, so the record names the Fighter path
// their mob pool streams.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man308BowlContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 9> metadata = { { { 1700002,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000525,
                                                                           27,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1700003,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000526,
                                                                           27,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1700004,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000527,
                                                                           27,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 2289001,
                                                                           "/Chara/Npc/Monster/Fighter/FighterEnemyPugilistStandard",
                                                                           4000596,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2289002,
                                                                           "/Chara/Npc/Monster/Fighter/FighterEnemyPugilistStandard",
                                                                           4000596,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2289003,
                                                                           "/Chara/Npc/Monster/Fighter/FighterEnemyPugilistStandard",
                                                                           4000596,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2206508,
                                                                           "/Chara/Npc/Monster/Lizardman/LizardmanLancerStandard",
                                                                           3206507,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2206512,
                                                                           "/Chara/Npc/Monster/Lizardman/LizardmanArcherStandard",
                                                                           3206512,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2206518,
                                                                           "/Chara/Npc/Monster/Lizardman/LizardmanThaumaturgeStandard",
                                                                           3206517,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man402 Nine Ivies roster: the wounded scout, the bloodhounds and the escort
// ring. The scout carries a talk condition so a talk reaches the quest's duty section.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man402NineIviesContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 3> metadata = { { { 1001239,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000421,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 2201417,
                                                                           "/Chara/Npc/Monster/Wolf/HyaenaScenarioMainLv42",
                                                                           3201416,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::EscortRing } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man406 Hall roster: six briefers and Minfilia with talk conditions, and the
// office east door as the Hall's exit at the door class's own radius 3.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man406HallContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 8> metadata = { { { 1000477,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000524,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000478,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000561,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000479,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000560,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000480,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000563,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000481,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000424,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000483,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000423,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000843,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           1100449,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1090162,
                                                                           "/Chara/Npc/Object/ObjectEventDoor",
                                                                           0,
                                                                           1,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::PushTrigger,
                                                                           3.0F } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man406 field roster: three imperials and the juggernaut, the escort ring, and the
// cannon's warning marker, drawn as bgobj b998 e001 (the client's man406 marker_bt), not
// class 1080056's own graphic row (b923, a coffer).
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man406FieldContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 6> metadata = { { { 2207001,
                                                                           "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                           3207001,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2280003,
                                                                           "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                           3280003,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2280006,
                                                                           "/Chara/Npc/Monster/Empire/EmpireStandard",
                                                                           3280006,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 2202401,
                                                                           "/Chara/Npc/Monster/Mysticarmor/MysticarmorStandard",
                                                                           3202401,
                                                                           23,
                                                                           0,
                                                                           {},
                                                                           2,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::EscortRing },
                                                                         { 1080056,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           0,
                                                                           0,
                                                                           20998,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::NoticeEvent } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

// The man406 cave roster: five children with talk conditions, the cave exit trigger and the
// static boundary ring, which draws the cave outline on the minimap.
[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man406EchoContentActorSpawnMetadata()
{
    static const std::array<ContentActorSpawnMetadata, 7> metadata = { { { 1000957,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000509,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000958,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000510,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000959,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000511,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000960,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000512,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1000961,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           4000513,
                                                                           19,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::AllyTalk },
                                                                         { 1090192,
                                                                           "/Chara/Npc/Populace/PopulaceStandard",
                                                                           0,
                                                                           1,
                                                                           0,
                                                                           {},
                                                                           0,
                                                                           ContentActorSpawnInitKind::SimpleNpc,
                                                                           ContentActorSpawnEventConditionKind::PushTrigger },
                                                                         { 1290003,
                                                                           "/Chara/Npc/Object/ContentPrivateAreaRange",
                                                                           0,
                                                                           1,
                                                                           10999,
                                                                           { 2, 1049601, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1024, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
                                                                           0,
                                                                           ContentActorSpawnInitKind::BattleNpc,
                                                                           ContentActorSpawnEventConditionKind::EscortRing } } };

    return std::span<const ContentActorSpawnMetadata>(
        metadata.data(),
        metadata.size());
}

[[nodiscard]] const ContentActorSpawnMetadata* SnpcCompanionSpawnMetadata()
{
    // One shared record serves the selectable companion class band. The
    // definition builder reads the concrete class id from the actor, while
    // this record supplies shared presentation with an empty appearance.
    static const ContentActorSpawnMetadata metadata = { 0,
                                                        "/Chara/Npc/Populace/PopulaceSnpcStandard",
                                                        2,
                                                        19,
                                                        0,
                                                        {},
                                                        0,
                                                        ContentActorSpawnInitKind::SimpleNpc,
                                                        ContentActorSpawnEventConditionKind::SnpcTalk };
    return &metadata;
}

// A fighting companion needs a client class whose getBattalion is 1 (FighterAlly*):
// a populace class never initializes the battle aggro work, so the client's
// DepictionJudge compares nil. FighterAllyOpeningAttacker is the FighterAlly path
// the opener allies use.
[[nodiscard]] const ContentActorSpawnMetadata* SnpcCompanionAllySpawnMetadata()
{
    static const ContentActorSpawnMetadata metadata = { 0,
                                                        "/Chara/Npc/Monster/Fighter/FighterAllyOpeningAttacker",
                                                        2,
                                                        23,
                                                        0,
                                                        {},
                                                        0,
                                                        ContentActorSpawnInitKind::BattleNpc,
                                                        ContentActorSpawnEventConditionKind::AllyTalk };
    return &metadata;
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
Man200NamingContentActorSpawnMetadata()
{
    // The wildcard record marks a companion-only area as spawnable.
    return std::span<const ContentActorSpawnMetadata>(
        SnpcCompanionSpawnMetadata(),
        1);
}

[[nodiscard]] std::span<const ContentActorSpawnMetadata>
StarterContentSpawnMetadataSpan(const MapContentAreaState& contentArea)
{
    if (contentArea.parentZoneId == kGridaniaStarterContentSpawnZoneId && contentArea.areaName == kGridaniaStarterContentSpawnName)
    {
        return GridaniaStarterContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kLimsaStarterContentSpawnZoneId && contentArea.areaName == kLimsaStarterContentSpawnName)
    {
        return LimsaStarterContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kUldahStarterContentSpawnZoneId && contentArea.areaName == kUldahStarterContentSpawnName)
    {
        return UldahStarterContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan0l1EscortContentSpawnZoneId && contentArea.areaName == kMan0l1EscortContentSpawnName)
    {
        return Man0l1EscortContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan0g1EscortContentSpawnZoneId && contentArea.areaName == kMan0g1EscortContentSpawnName)
    {
        return Man0g1EscortContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan0u1ColiseumContentSpawnZoneId && contentArea.areaName == kMan0u1ColiseumContentSpawnName)
    {
        return Man0u1ColiseumContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan0u1EscortContentSpawnZoneId && contentArea.areaName == kMan0u1EscortContentSpawnName)
    {
        return Man0u1EscortContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan200NamingContentSpawnZoneId && contentArea.areaName == kMan200NamingContentSpawnName)
    {
        return Man200NamingContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan2l0DuelContentSpawnZoneId && contentArea.areaName == kMan2l0DuelContentSpawnName)
    {
        return Man2l0DuelContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan2g0FightContentSpawnZoneId && contentArea.areaName == kMan2g0FightContentSpawnName)
    {
        return Man2g0FightContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan2u0FightContentSpawnZoneId && contentArea.areaName == kMan2u0FightContentSpawnName)
    {
        return Man2u0FightContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan206GroveContentSpawnZoneId && contentArea.areaName == kMan206GroveContentSpawnName)
    {
        return Man206GroveContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan300MesaContentSpawnZoneId && contentArea.areaName == kMan300MesaContentSpawnName)
    {
        return Man300MesaContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan304AssemblyContentSpawnZoneId && contentArea.areaName == kMan304AssemblyContentSpawnName)
    {
        return Man200NamingContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan308CourtContentSpawnZoneId && contentArea.areaName == kMan308CourtContentSpawnName)
    {
        return Man200NamingContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan308CellContentSpawnZoneId && contentArea.areaName == kMan308CellContentSpawnName)
    {
        return Man308CellContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan308BowlContentSpawnZoneId && contentArea.areaName == kMan308BowlContentSpawnName)
    {
        return Man308BowlContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan402NineIviesContentSpawnZoneId && contentArea.areaName == kMan402NineIviesContentSpawnName)
    {
        return Man402NineIviesContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan406HallContentSpawnZoneId && contentArea.areaName == kMan406HallContentSpawnName)
    {
        return Man406HallContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan406FieldContentSpawnZoneId && contentArea.areaName == kMan406FieldContentSpawnName)
    {
        return Man406FieldContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan406EchoContentSpawnZoneId && contentArea.areaName == kMan406EchoContentSpawnName)
    {
        return Man406EchoContentActorSpawnMetadata();
    }
    if (contentArea.parentZoneId == kMan406CampContentSpawnZoneId && contentArea.areaName == kMan406CampContentSpawnName)
    {
        return Man200NamingContentActorSpawnMetadata();
    }
    return {};
}

[[nodiscard]] bool IsStarterContentSpawnArea(
    const MapContentAreaState& contentArea)
{
    return !StarterContentSpawnMetadataSpan(contentArea).empty();
}

[[nodiscard]] bool StarterContentSpawnsBaseZoneStage(
    const MapContentAreaState& contentArea)
{
    return contentArea.parentZoneId == kUldahStarterContentSpawnZoneId &&
           contentArea.areaName == kUldahStarterContentSpawnName;
}

[[nodiscard]] const ContentActorSpawnMetadata* FindGuildleveContentActorSpawnMetadata(
    std::uint32_t actorClassId)
{
    static const std::array<ContentActorSpawnMetadata, 4> metadata = { {
        { 1200040, "/Chara/Npc/Object/GuildleveWarpPoint", 4010016, 3, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::GuildleveWarpTalk },
        { 1000001, "/Chara/Npc/Populace/PopulaceStandard", 1900006, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::GuildleveInteractionTalk },
        // The retail search object: no name, push command 10004 at priority 12.
        { 1200036, "/Chara/Npc/Object/GuildleveSearchPoint", 0, 3, 0, {}, 0, ContentActorSpawnInitKind::GuildleveSearchPoint, ContentActorSpawnEventConditionKind::GuildleveSearchPointTalk, 0.0F, 10004, 12 },
        // sql/actor_class.sql: class 1200161 has flags 0 and @TALK_NOTICE_CONDITIONS.
        { 1200161, "/Chara/Npc/Object/GuildleveBonusTreasureBox", 0, 0, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::GuildleveBonusChestTalk },
    } };
    for (const auto& entry : metadata)
    {
        if (entry.actorClassId == actorClassId)
        {
            return &entry;
        }
    }
    return nullptr;
}

[[nodiscard]] const ContentActorSpawnMetadata* FindContentActorSpawnMetadata(
    const MapContentAreaState&  contentArea,
    const MapContentActorState& actor)
{
    if (contentArea.contentScript == "CaravanGuard/CaravanGuardDirector" && !actor.isBattleNpc)
    {
        // Manager and leader keep their public actor_class talk/notice contract.
        static const std::array<ContentActorSpawnMetadata, 7> caravanActors = { {
            { 1500213, "/Chara/Npc/Populace/PopulaceCaravanManager", 1300165, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500214, "/Chara/Npc/Populace/PopulaceCaravanManager", 1300112, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500215, "/Chara/Npc/Populace/PopulaceCaravanManager", 1300161, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500284, "/Chara/Npc/Populace/PopulaceCaravanManager", 1300166, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500290, "/Chara/Npc/Populace/PopulaceCaravanGuide", 1600330, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500291, "/Chara/Npc/Populace/PopulaceCaravanGuide", 1600331, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1500292, "/Chara/Npc/Populace/PopulaceCaravanGuide", 1600332, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
        } };
        for (const auto& entry : caravanActors)
        {
            if (entry.actorClassId == actor.actorClassId)
            {
                return &entry;
            }
        }
    }
    // The companion class band resolves in every content area with an arm: the naming
    // scene, the man206 escort, the man300 mesa duty, the man304 assembly, the man308
    // court, cell and bowl, the man402 search and the man406 Hall, field and camp spawn one.
    if (actor.actorClassId >= kSnpcCompanionClassFirst &&
        actor.actorClassId <= kSnpcCompanionClassLast)
    {
        return actor.isBattleNpc ? SnpcCompanionAllySpawnMetadata()
                                 : SnpcCompanionSpawnMetadata();
    }

    if (contentArea.guildleveId != 0 && contentArea.guildleveAttemptCount != 0 &&
        contentArea.ownerSessionId != 0 && contentArea.guildleveDirectorActorId != 0 && !actor.isBattleNpc)
    {
        if (const ContentActorSpawnMetadata* entry = FindGuildleveContentActorSpawnMetadata(actor.actorClassId))
        {
            return entry;
        }
    }

    // The coffer and the exit an instance raid leaves after a clear. The model
    // comes from the class's actor_class_graphic row.
    if (contentArea.directorPath.find("InstanceRaid/") != std::string::npos && !actor.isBattleNpc)
    {
        static const std::array<ContentActorSpawnMetadata, 3> metadata = { {
            { 1200164, "/Chara/Npc/Object/TreasureBox/InstanceRaidTreasureBox", 0, 3, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1200157, "/Chara/Npc/Object/TreasureBox/InstanceRaidTreasureBox", 0, 3, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1200250, "/Chara/Npc/Object/InstanceRaidExit", 4010016, 3, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
        } };
        for (const auto& entry : metadata)
        {
            if (entry.actorClassId == actor.actorClassId)
            {
                return &entry;
            }
        }
    }

    // The exit guide a won Skirmish leaves on each isle. sql/actor_class.sql
    // gives classes 1002088 and 1002089 no class path; the guide's client script
    // carries processReturnAsk.
    if (contentArea.directorPath.find("Quest/QuestDirectorNMRush") != std::string::npos && !actor.isBattleNpc)
    {
        static const std::array<ContentActorSpawnMetadata, 2> metadata = { {
            { 1002088, "/Chara/Npc/Populace/PopulaceNMRushGuide", 1600350, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
            { 1002089, "/Chara/Npc/Populace/PopulaceNMRushGuide", 1600350, 19, 0, {}, 0, ContentActorSpawnInitKind::SimpleNpc, ContentActorSpawnEventConditionKind::SnpcTalk },
        } };
        for (const auto& entry : metadata)
        {
            if (entry.actorClassId == actor.actorClassId)
            {
                return &entry;
            }
        }
    }

    for (const ContentActorSpawnMetadata& metadata :
         StarterContentSpawnMetadataSpan(contentArea))
    {
        if (metadata.actorClassId == actor.actorClassId)
        {
            return &metadata;
        }
    }

    return nullptr;
}

// A content actor's spawn record: the curated one when its area has it,
// otherwise, for a battle NPC, the catalog row it was spawned from.
struct ContentActorSpawnSource
{
    const ContentActorSpawnMetadata*  curated = nullptr;
    const MapContentBattleSpawnPoint* catalog = nullptr;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return curated != nullptr || catalog != nullptr;
    }

    [[nodiscard]] std::string_view ClassPath() const noexcept
    {
        return curated != nullptr ? curated->classPath : std::string_view(catalog->classPath);
    }

    [[nodiscard]] std::uint32_t DisplayNameId() const noexcept
    {
        return curated != nullptr ? curated->displayNameId : catalog->displayNameId;
    }

    [[nodiscard]] std::uint32_t PropertyFlags() const noexcept
    {
        return curated != nullptr ? curated->propertyFlags : catalog->propertyFlags;
    }

    [[nodiscard]] std::uint16_t SpawnActorState() const noexcept
    {
        return curated != nullptr ? curated->spawnActorState : 0;
    }

    [[nodiscard]] std::uint16_t PushCommand() const noexcept
    {
        return curated != nullptr ? curated->pushCommand : 0;
    }

    [[nodiscard]] std::uint8_t PushCommandPriority() const noexcept
    {
        return curated != nullptr ? curated->pushCommandPriority : 0;
    }

    // A catalog row is always a battle NPC.
    [[nodiscard]] ContentActorSpawnInitKind InitKind() const noexcept
    {
        return curated != nullptr ? curated->initKind : ContentActorSpawnInitKind::BattleNpc;
    }

    [[nodiscard]] std::optional<ActorEventConditions> EventConditions() const
    {
        if (curated != nullptr)
        {
            return ContentSpawnEventConditionsFor(*curated);
        }
        return catalog->eventConditions;
    }

    [[nodiscard]] CharacterAppearance Appearance(const CharacterAppearance* graphicRow) const
    {
        if (curated != nullptr)
        {
            return ContentSpawnAppearanceFor(*curated, graphicRow);
        }
        return graphicRow != nullptr ? *graphicRow : CharacterAppearance{};
    }
};

// Guildleve battle NPCs keep the private ambient spawn as their only owner.
[[nodiscard]] ContentActorSpawnSource FindContentActorSpawnSource(
    const MapContentAreaState&  contentArea,
    const MapContentActorState& actor,
    const MobSpawnPoints&       mobSpawnPoints)
{
    if (const ContentActorSpawnMetadata* curated = FindContentActorSpawnMetadata(contentArea, actor);
        curated != nullptr)
    {
        return { curated, nullptr };
    }
    if (!actor.isBattleNpc)
    {
        return {};
    }

    const MapContentBattleSpawnPoint* spawnPoint =
        mobSpawnPoints.Find(contentArea.parentZoneId, contentArea.areaName, actor.battleNpcId);
    if (spawnPoint == nullptr || spawnPoint->actorClassId != actor.actorClassId || spawnPoint->classPath.empty())
    {
        return {};
    }
    return { nullptr, spawnPoint };
}

[[nodiscard]] const ContentActorSpawnMetadata* FindAnyContentActorSpawnMetadata(
    std::uint32_t actorClassId)
{
    const std::array<std::span<const ContentActorSpawnMetadata>, 5> sources = {
        GridaniaStarterContentActorSpawnMetadata(),
        LimsaStarterContentActorSpawnMetadata(),
        UldahStarterContentActorSpawnMetadata(),
        Man0l1EscortContentActorSpawnMetadata(),
        Man0g1EscortContentActorSpawnMetadata(),
    };
    for (const std::span<const ContentActorSpawnMetadata> source : sources)
    {
        const auto found = std::find_if(
            source.begin(),
            source.end(),
            [actorClassId](const ContentActorSpawnMetadata& metadata)
            {
                return metadata.actorClassId == actorClassId;
            });
        if (found != source.end())
        {
            return &*found;
        }
    }

    return nullptr;
}

// An in-place area streams to the public zone, so its spawn rows carry no
// private-area stamp.
void ScrubInPlaceSpawn(const MapContentAreaState& contentArea, const MapContentActorState& actor, ScriptActorSpawnDefinition& definition)
{
    if (!contentArea.inPlace)
    {
        return;
    }
    // Duty marker on the run's enemies, allies, chests and search points; the
    // warp point carries the exit icon and the circle anchors none.
    constexpr std::uint32_t kGuildleveWarpPointClassId = 1200040;
    constexpr std::uint32_t kDutyIcon                  = 1;
    constexpr std::uint32_t kExitIcon                  = 0x1D;
    const bool              anchor                     = actor.isBattleNpc && !actor.isHostile && actor.eventConditions && !actor.eventConditions->pushWithCircleEventConditions.empty();
    definition.actorIcon                               = actor.actorClassId == kGuildleveWarpPointClassId ? kExitIcon : anchor ? 0
                                                                                                                               : kDutyIcon;
    definition.isPrivateArea                           = false;
    definition.privateAreaName.clear();
    definition.privateAreaLevel  = 0;
    definition.contentInstanceId = 0;
}

[[nodiscard]] std::optional<ScriptActorSpawnDefinition>
MakeContentActorSpawnDefinition(
    const ZoneDefinition&       zone,
    const MapContentAreaState&  contentArea,
    const MapContentActorState& actor,
    const MobSpawnPoints&       mobSpawnPoints,
    const CharacterAppearance*  graphicRow)
{
    if (actor.guildleveGatherSource)
    {
        auto gatherSpawn                   = actor.guildleveGatherSource->spawn;
        gatherSpawn.actorId                = actor.actorId;
        gatherSpawn.actorNumber            = actor.actorId & kActorNumberMask;
        gatherSpawn.registrationGeneration = actor.registrationGeneration;
        gatherSpawn.uniqueId               = actor.uniqueId;
        gatherSpawn.zoneId                 = contentArea.parentZoneId;
        gatherSpawn.zoneName               = zone.zoneName;
        gatherSpawn.isPrivateArea          = true;
        gatherSpawn.privateAreaName        = contentArea.areaName;
        gatherSpawn.privateAreaLevel       = contentArea.privateAreaType;
        gatherSpawn.contentInstanceId      = ContentInstanceIdOf(contentArea);
        gatherSpawn.position               = actor.position;
        gatherSpawn.subStatMode            = actor.subStatMode;
        ScrubInPlaceSpawn(contentArea, actor, gatherSpawn);
        return gatherSpawn;
    }
    const ContentActorSpawnSource source =
        FindContentActorSpawnSource(contentArea, actor, mobSpawnPoints);
    if (!source)
    {
        return std::nullopt;
    }

    ScriptActorSpawnDefinition definition;
    definition.actorId       = actor.actorId;
    definition.actorNumber   = actor.actorId & kActorNumberMask;
    definition.actorClassId  = actor.actorClassId;
    definition.propertyFlags = source.PropertyFlags();
    if (actor.targetable.has_value())
    {
        definition.propertyFlags = *actor.targetable ? (definition.propertyFlags | 1U)
                                                     : (definition.propertyFlags & ~1U);
    }
    definition.uniqueId         = actor.uniqueId;
    definition.zoneId           = contentArea.parentZoneId;
    definition.zoneName         = zone.zoneName;
    definition.isPrivateArea    = true;
    definition.privateAreaLevel = contentArea.privateAreaType;
    definition.classPath        = BuildScriptActorClientClassPath(source.ClassPath());
    definition.className        = BuildScriptActorClassName(definition.classPath);
    definition.position         = actor.position;
    if (actor.movementSpeed.has_value())
    {
        definition.movementSpeed = static_cast<float>(*actor.movementSpeed);
    }
    definition.actorState          = actor.actorState != 0 ? actor.actorState
                                                           : source.SpawnActorState();
    definition.animationId         = actor.animationId;
    definition.subStatMode         = actor.subStatMode;
    definition.subStatGuard        = actor.subStatGuard;
    definition.displayNameId       = source.DisplayNameId();
    definition.appearance          = source.Appearance(graphicRow);
    definition.pushCommand         = source.PushCommand();
    definition.pushCommandPriority = source.PushCommandPriority();
    if (!actor.customDisplayName.empty())
    {
        definition.customDisplayName = actor.customDisplayName;
    }
    bool active = false;
    if (actor.isBattleNpc)
    {
        definition.battleKind =
            actor.isHostile ? ScriptActorBattleKind::HostileBattleNpc
                            : ScriptActorBattleKind::AllyBattleNpc;
        if (const MapContentBattleSpawnPoint* spawnPoint = mobSpawnPoints.Find(
                contentArea.parentZoneId, contentArea.areaName, actor.battleNpcId))
        {
            const bool                         notorious = HasNotoriousActorClassMarker(source.ClassPath());
            const std::uint16_t                level     = actor.level != 0U
                                                               ? actor.level
                                                               : spawnPoint->level;
            const std::optional<MobParameters> parameters =
                ResolveContentBattleParameters(
                    *spawnPoint,
                    level,
                    IsHardPrivateContent(contentArea),
                    notorious);
            if (!parameters.has_value())
            {
                return std::nullopt;
            }
            definition.hp              = parameters->hpMax;
            definition.hpMax           = parameters->hpMax;
            definition.mp              = parameters->mpMax;
            definition.mpMax           = parameters->mpMax;
            definition.level           = level;
            definition.hpPerMille      = spawnPoint->poolHpPerMille;
            definition.potencial       = spawnPoint->poolPotencial.value_or(1.0F);
            definition.partsExistsMask = PartsForRace(spawnPoint->mobRaceId);
            // Mirrors the Aggressive flag the content spawn gives this mob.
            active = actor.isHostile && spawnPoint->isHostile && spawnPoint->detectionRange != 0U;
        }
    }
    const std::vector<std::uint8_t> initReturnParams = BuildContentSpawnInitReturnParams(
        source.InitKind(),
        definition.partsExistsMask != 0U ? definition.partsExistsMask : PartMaskBit(MobPart::Body),
        active);
    definition.encodedInitParams = BuildScriptActorInitParams(
        definition.classPath,
        definition.actorClassId,
        initReturnParams);
    definition.eventConditions = source.EventConditions();
    ScrubInPlaceSpawn(contentArea, actor, definition);
    return definition;
}

void AttachContentActorSpawnMetadata(
    const MapContentAreaState& contentArea,
    MapContentActorState&      actor,
    const MobSpawnPoints&      mobSpawnPoints)
{
    if (actor.guildleveGatherSource)
    {
        actor.classPath       = actor.guildleveGatherSource->spawn.classPath;
        actor.className       = actor.guildleveGatherSource->spawn.className;
        actor.eventConditions = actor.guildleveGatherSource->spawn.eventConditions;
        return;
    }
    // Guildleve battle NPCs keep the roster identity their circle conditions set.
    if (contentArea.guildleveId != 0 && actor.isBattleNpc)
    {
        return;
    }
    const ContentActorSpawnSource source =
        FindContentActorSpawnSource(contentArea, actor, mobSpawnPoints);
    if (!source)
    {
        return;
    }
    // The same two builders MakeContentActorSpawnDefinition uses, so the
    // roster's path is byte-identical to the one the spawn streams.
    actor.classPath       = BuildScriptActorClientClassPath(source.ClassPath());
    actor.className       = BuildScriptActorClassName(actor.classPath);
    actor.eventConditions = source.EventConditions();
}

} // namespace runtime_detail

} // namespace bahamut::map
