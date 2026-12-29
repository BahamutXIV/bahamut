#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/character_state.h"
#include "actor/player_speed_profile.h"
#include "actor/spawn_plan.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

enum class ScriptActorSpawnEntryKind
{
    AddActorPacket,
    ActorEventConditionPacket,
    SetActorSpeedPacket,
    SetActorPositionPacket,
    MoveActorToPositionPacket,
    SetActorBGPropertiesPacket,
    AppearancePacket,
    SetDisplayNamePacket,
    SetActorStatePacket,
    SetActorSubStatPacket,
    InitStatusPacket,
    ActorIconPacket,
    SetActorIsZoningPacket,
    ActorInstantiatePacket,
    SetActorPropertyInitPacket,
    ActorEventStatusPacket
};

struct ScriptActorMapObjectProperties
{
    std::uint32_t layout   = 0;
    std::uint32_t instance = 0;
};

enum class ScriptActorBattleKind
{
    None,
    HostileBattleNpc,
    AllyBattleNpc,
};

struct ScriptActorSpawnDefinition
{
    std::uint32_t actorId      = 0;
    std::uint32_t actorNumber  = 0;
    std::uint32_t actorClassId = 0;
    // 0x0145 icon word sent with the spawn; 1 is the duty marker.
    std::uint32_t actorIcon = 0;
    // Runtime-only registration identity; never persisted or exposed to Lua.
    std::uint64_t registrationGeneration = 0;
    std::uint32_t propertyFlags          = 0;
    // Hostiles spawn unclaimed.
    ScriptActorBattleKind battleKind = ScriptActorBattleKind::None;
    std::uint16_t         hp         = 80;
    std::uint16_t         hpMax      = 80;
    std::uint16_t         mp         = 0;
    std::uint16_t         mpMax      = 0;
    std::uint16_t         level      = 1;
    bool                  hpPerMille = false;
    // charaWork.battleSave.potencial: the client reads -1..-4 as a notorious
    // monster and shows '??' for its level.
    float                potencial = 1.0F;
    std::optional<float> movementSpeed;
    std::string          uniqueId;
    std::uint32_t        zoneId = 0;
    std::string          zoneName;
    bool                 isPrivateArea = false;
    // Roster filtering only; isPrivateArea controls the client init shape.
    std::string   privateAreaName;
    std::uint32_t privateAreaLevel = 0;
    // Placement gate: streams only while the session holds any of these scenario quests.
    // Empty = ungated.
    std::vector<std::uint32_t> requiredQuestIds;
    // Runtime-only content identity. A private actor with this stamp belongs
    // to one live content instance, even when another instance uses the same
    // private-area name and level.
    std::uint64_t     contentInstanceId = 0;
    std::string       classPath;
    std::string       className;
    CharacterPosition position;
    std::uint16_t     actorState   = 0;
    std::uint32_t     animationId  = 0;
    std::uint8_t      subStatMode  = 0;
    std::uint8_t      subStatGuard = 0;
    // 0x0144 breakage byte of the live mob; zero for any other actor.
    std::uint8_t breakage = 0;
    // Client status rows of the live mob for the initial 0x0179 snapshot; empty for any other actor.
    std::vector<CharacterStatusEffect>            statusEffects;
    std::uint32_t                                 displayNameId = 0xFFFFFFFFU;
    std::optional<std::string>                    customDisplayName;
    CharacterAppearance                           appearance;
    std::optional<ScriptActorMapObjectProperties> mapObjectProperties;
    // The spawn row's replay kind, zero without one.
    std::uint32_t             spawnKind = 0;
    std::vector<std::uint8_t> encodedInitParams;
    // Battle-common partsExists as a server part mask; 0 for actors without parts.
    std::uint8_t                        partsExistsMask = 0;
    std::optional<ActorEventConditions> eventConditions;
    std::uint16_t                       pushCommand         = 0;
    std::uint32_t                       pushCommandSub      = 0;
    std::uint8_t                        pushCommandPriority = 0;
};

using ScriptActorSpawnEntry = SpawnPlanEntry<ScriptActorSpawnEntryKind>;
using ScriptActorSpawnPlan  = SpawnPlan<ScriptActorSpawnEntry>;

[[nodiscard]] std::string BuildScriptActorName(
    std::string_view className,
    std::string_view zoneName,
    std::uint32_t    actorNumber,
    std::uint32_t    zoneId,
    bool             isPrivateArea    = false,
    std::uint32_t    privateAreaLevel = 0);

[[nodiscard]] std::vector<std::uint8_t> BuildScriptActorInitParams(
    std::string_view              classPath,
    std::uint32_t                 actorClassId,
    std::span<const std::uint8_t> sourceReturnParams);

[[nodiscard]] ScriptActorSpawnPlan BuildScriptActorSpawnPlan(
    const ScriptActorSpawnDefinition& actor);

[[nodiscard]] ScriptActorSpawnPlan BuildScriptActorInitPlan(
    const ScriptActorSpawnDefinition& actor);

[[nodiscard]] ScriptActorSpawnPlan BuildScriptActorSpawnAndInitPlan(
    const ScriptActorSpawnDefinition& actor);

} // namespace bahamut::map
