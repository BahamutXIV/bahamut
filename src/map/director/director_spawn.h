#pragma once

#include "actor/spawn_plan.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

enum class DirectorSpawnEntryKind
{
    AddActorPacket,
    ActorEventConditionPacket,
    SetActorSpeedPacket,
    SetActorPositionPacket,
    SetDisplayNamePacket,
    SetActorStatePacket,
    SetActorIsZoningPacket,
    ActorInstantiatePacket,
    SetActorPropertyPacket
};

using DirectorSpawnEntry = ConditionSpawnPlanEntry<DirectorSpawnEntryKind>;
using DirectorSpawnPlan  = SpawnPlan<DirectorSpawnEntry>;

// Retail _onInit integer tail for a Guildleve director, in argument order.
struct DirectorGuildleveInitArgs
{
    std::int32_t directorId        = 0;
    std::int32_t guildleveId       = 0;
    std::int32_t aetheryteLocation = 0;
    // Extra-marker coordinates; the map and minimap widgets use them only
    // when the leve's signal is positive.
    std::int32_t exMarkerX = 0;
    std::int32_t exMarkerY = 0;
    std::int32_t exMarkerZ = 0;
    // The RequestDirector native row/key join is unknown.
    std::optional<std::int32_t> requestId;
};

struct DirectorSpawnDefinition
{
    std::uint32_t    actorId         = 0;
    std::uint32_t    directorId      = 0;
    std::uint32_t    zoneId          = 0;
    std::uint32_t    privateAreaType = 0;
    std::string_view zoneName;
    std::string_view scriptPath;
    bool             isPrivateArea = false;
    // Applied only to scripts under /Director/Guildleve/.
    std::optional<DirectorGuildleveInitArgs> guildleve;
    // Encoded route arguments, including END, for CaravanGuardDirector.init.
    std::span<const std::uint8_t> caravanInitParams;
};

struct GuildleveAetheryteLocationRow
{
    std::uint32_t aetheryteActorClassId;
    std::int32_t  location;
};

// Retail Guildleve initializer location argument per aetheryte actor class:
// column 3 of every row of xivl-client-data:manifests/tables.json aetheryte.csv (118 rows).
[[nodiscard]] std::span<const GuildleveAetheryteLocationRow> GuildleveAetheryteLocationTable();
// Empty for an aetheryte absent from the table.
[[nodiscard]] std::optional<std::int32_t> GuildleveAetheryteLocation(std::uint32_t aetheryteActorClassId);

// The client reads the initializer stream from application +0x44 up to this
// many bytes (xivl-decomp:docs/net/guildleve-initializer-route.md).
inline constexpr std::size_t kDirectorInitParamsMaxBytes = 0xC0;

[[nodiscard]] std::string BuildDirectorClassPath(std::string_view scriptPath);
[[nodiscard]] std::string BuildDirectorActorName(
    std::string_view className,
    std::string_view zoneName,
    std::uint32_t    directorId,
    std::uint32_t    zoneId,
    bool             isPrivateArea,
    std::uint32_t    privateAreaType);
[[nodiscard]] std::vector<std::uint8_t> BuildDirectorScriptBindInitParams(
    std::string_view                 classPath,
    const DirectorGuildleveInitArgs* guildleve         = nullptr,
    std::span<const std::uint8_t>    caravanInitParams = {});
[[nodiscard]] DirectorSpawnPlan BuildDirectorSpawnPlan(const DirectorSpawnDefinition& director);
[[nodiscard]] DirectorSpawnPlan BuildDirectorInitPlan(std::uint32_t actorId);
[[nodiscard]] DirectorSpawnPlan BuildDirectorSpawnAndInitPlan(
    const DirectorSpawnDefinition& director);

} // namespace bahamut::map
