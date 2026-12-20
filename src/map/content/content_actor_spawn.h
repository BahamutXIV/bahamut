#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_spawn.h"
#include "content/content_state.h"
#include "director/mob_spawn_points.h"
#include "mob/mob_parts.h"
#include "zone/zone_definition.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::map
{

namespace runtime_detail
{

enum class ContentActorSpawnInitKind
{
    SimpleNpc,
    BattleNpc,
    GuildleveSearchPoint
};

enum class ContentActorSpawnEventConditionKind
{
    NoticeEvent,
    GridaniaOpeningStoper,
    EscortRing,
    SnpcTalk,
    AllyTalk,
    GuildleveWarpTalk,
    GuildleveInteractionTalk,
    GuildleveBonusChestTalk,
    GuildleveSearchPointTalk,
    PushTrigger
};

struct ContentActorSpawnMetadata
{
    std::uint32_t                                          actorClassId = 0;
    std::string_view                                       classPath;
    std::uint32_t                                          displayNameId = 0;
    std::uint32_t                                          propertyFlags = 0;
    std::uint32_t                                          modelId       = 0;
    std::array<std::uint32_t, kCharacterAppearanceIdCount> appearanceIds{};

    std::uint16_t                       spawnActorState = 0;
    ContentActorSpawnInitKind           initKind        = ContentActorSpawnInitKind::SimpleNpc;
    ContentActorSpawnEventConditionKind eventConditionKind =
        ContentActorSpawnEventConditionKind::NoticeEvent;
    // A PushTrigger record narrows the 1090189-shaped circle. Zero keeps radius 6.
    float pushRadius = 0.0F;
    // npcWork.pushCommand and its priority. Zero sends neither.
    std::uint16_t pushCommand         = 0;
    std::uint8_t  pushCommandPriority = 0;
};

[[nodiscard]] std::vector<std::uint8_t> BuildContentSpawnInitReturnParams(
    ContentActorSpawnInitKind kind,
    std::uint8_t              partsMask = PartMaskBit(MobPart::Body),
    bool                      active    = false);
[[nodiscard]] CharacterAppearance ContentSpawnAppearanceFor(
    const ContentActorSpawnMetadata& metadata,
    const CharacterAppearance*       graphicRow);
[[nodiscard]] const ActorEventConditions* ContentSpawnEventConditions(
    ContentActorSpawnEventConditionKind kind);
[[nodiscard]] bool IsStarterContentSpawnArea(
    const MapContentAreaState& contentArea);
[[nodiscard]] bool StarterContentSpawnsBaseZoneStage(
    const MapContentAreaState& contentArea);
// The guildleve result point, interaction NPC and bonus chest classes. A Behest
// completion point reuses the first.
[[nodiscard]] const ContentActorSpawnMetadata* FindGuildleveContentActorSpawnMetadata(
    std::uint32_t actorClassId);
[[nodiscard]] const ContentActorSpawnMetadata* FindContentActorSpawnMetadata(
    const MapContentAreaState&  contentArea,
    const MapContentActorState& actor);
[[nodiscard]] const ContentActorSpawnMetadata* FindAnyContentActorSpawnMetadata(
    std::uint32_t actorClassId);
[[nodiscard]] std::optional<ScriptActorSpawnDefinition>
MakeContentActorSpawnDefinition(
    const ZoneDefinition&       zone,
    const MapContentAreaState&  contentArea,
    const MapContentActorState& actor,
    const MobSpawnPoints&       mobSpawnPoints,
    const CharacterAppearance*  graphicRow);
void AttachContentActorSpawnMetadata(
    const MapContentAreaState& contentArea,
    MapContentActorState&      actor,
    const MobSpawnPoints&      mobSpawnPoints);

} // namespace runtime_detail

} // namespace bahamut::map
