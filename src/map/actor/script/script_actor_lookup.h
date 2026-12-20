#pragma once

#include "actor/character_state.h"
#include "lua/map_lua_static_actor.h"
#include "zone/zone_registry.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

struct ScriptActorSpawn
{
    std::uint32_t              spawnId      = 0;
    std::uint32_t              actorClassId = 0;
    std::string                uniqueId;
    std::uint32_t              zoneId = 0;
    std::string                privateAreaName;
    std::uint32_t              privateAreaLevel = 0;
    CharacterPosition          position;
    std::uint16_t              actorState  = 0;
    std::uint32_t              animationId = 0;
    std::optional<std::string> customDisplayName;
    std::string                classPath;
    std::string                className;
};

struct ScriptActorLookupEntry
{
    std::uint32_t    actorId     = 0;
    std::uint32_t    actorNumber = 0;
    ScriptActorSpawn spawn;
};

enum class ScriptActorLookupError
{
    None,
    DuplicateActorId,
    ActorNumberOverflow
};

struct ScriptActorLookupBuildResult;

class ScriptActorLookup
{
public:
    ScriptActorLookup() = default;

    [[nodiscard]] std::span<const ScriptActorLookupEntry> Entries() const;
    [[nodiscard]] const ScriptActorLookupEntry*           FindByUniqueId(
        std::string_view uniqueId) const;
    [[nodiscard]] const ScriptActorLookupEntry* FindByActorId(
        std::uint32_t actorId) const;
    [[nodiscard]] std::size_t ActorCount() const;

private:
    explicit ScriptActorLookup(std::vector<ScriptActorLookupEntry> entries);

    std::vector<ScriptActorLookupEntry>            entries_;
    std::unordered_map<std::string, std::size_t>   uniqueIdToIndex_;
    std::unordered_map<std::uint32_t, std::size_t> actorIdToIndex_;

    friend struct ScriptActorLookupBuildResult;
    friend ScriptActorLookupBuildResult BuildScriptActorLookup(
        std::span<const ScriptActorSpawn> spawns,
        const ZoneRegistry&               zoneRegistry);
};

struct ScriptActorLookupBuildResult
{
    bool                   built   = false;
    ScriptActorLookupError error   = ScriptActorLookupError::None;
    std::uint32_t          actorId = 0;
    std::string            uniqueId;
    ScriptActorLookup      lookup;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::uint32_t MakeNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t actorNumber);

inline constexpr std::uint32_t kContentActorNumberOffset = 0x40000U;

// ASW reserves 0x30000-0x30FFF above normal actors (<3844) and below content.
// Each city uses slot 0 for its runner, then imp slots; baskets take numbers after the imp slots.
inline constexpr std::uint32_t kAllSaintsWakeActorNumberBase      = 0x30000U;
inline constexpr std::uint32_t kAllSaintsWakeCityActorNumberCount = 0x100U;
inline constexpr std::size_t   kAllSaintsWakeCityCountLimit       = 0x10U;

// Content-instance actor numbers occupy the band above open-world actors.
[[nodiscard]] std::uint32_t MakeContentNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t actorNumber);

// Content actor numbers pack an instance slot above an 8-bit member number so
// two concurrent instances of one content never share an actor id. Content
// battle NPC authoring is admitted only for zone-local ids 0-127; contentArea
// actors use the remaining band. This keeps all 1024 per-zone instance slots.
inline constexpr std::uint32_t kZoneQualifiedMobIdBlockSize = 1000U;
inline constexpr std::uint32_t kContentInstanceSlotShift    = 8U;
inline constexpr std::uint32_t kContentInstanceSlotCount    = 1024U;
inline constexpr std::uint32_t kContentActorMemberMask      = 0xFFU;
inline constexpr std::uint32_t kContentBattleNpcMemberCount = 128U;
inline constexpr std::uint32_t kContentSpawnActorNumberBase = 0x80U;

[[nodiscard]] std::uint32_t MakeContentInstanceActorNumber(
    std::uint32_t instanceSlot,
    std::uint32_t memberNumber);

[[nodiscard]] std::uint32_t MakeContentBattleNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t instanceSlot,
    std::uint32_t battleNpcId);

[[nodiscard]] std::uint32_t MakeContentSpawnActorId(
    std::uint32_t zoneId,
    std::uint32_t instanceSlot,
    std::uint32_t spawnOrdinal);

[[nodiscard]] bool NpcActorIdInZone(std::uint32_t actorId, std::uint32_t zoneId);

// Returns no value unless the id round-trips through MakeNpcActorId.
[[nodiscard]] std::optional<std::uint32_t> ZoneIdFromNpcActorId(std::uint32_t actorId);

inline constexpr std::uint32_t kPrivateAreaHandoffActorIdBase = 0xA0FC0000U;
inline constexpr std::uint32_t kGridaniaOpeningExitActorId =
    kPrivateAreaHandoffActorIdBase | 0x01U;
inline constexpr std::uint32_t kLimsaHobMasterPastActorId =
    kPrivateAreaHandoffActorIdBase | 0x02U;
inline constexpr std::uint32_t kUldahOpeningExitActorId =
    kPrivateAreaHandoffActorIdBase | 0x03U;

inline constexpr std::uint32_t kGridaniaMiounneMasterPastActorId =
    kPrivateAreaHandoffActorIdBase | 0x11U;
inline constexpr std::uint32_t kLimsaBaderonMasterPastActorId =
    kPrivateAreaHandoffActorIdBase | 0x12U;
inline constexpr std::uint32_t kUldahMomodiMasterPastActorId =
    kPrivateAreaHandoffActorIdBase | 0x13U;

[[nodiscard]] std::vector<MapLuaStaticActorEntry>
MakePrivateAreaHandoffScriptActors();

[[nodiscard]] std::string BuildScriptActorClientClassPath(std::string_view classPath);
[[nodiscard]] std::string BuildScriptActorClassName(std::string_view classPath);

[[nodiscard]] ScriptActorLookupBuildResult BuildScriptActorLookup(
    std::span<const ScriptActorSpawn> spawns,
    const ZoneRegistry&               zoneRegistry);

[[nodiscard]] std::vector<MapLuaStaticActorEntry> BuildMapLuaScriptActorEntries(
    const ScriptActorLookup& lookup);

} // namespace bahamut::map
