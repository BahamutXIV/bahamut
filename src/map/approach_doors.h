#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::map
{

class ScriptActorLookup;
struct ScriptActorSpawnDefinition;

struct ApproachDoorRule
{
    double       openRadius        = 0;
    double       holdRadius        = 0;
    double       verticalTolerance = 0;
    std::int64_t closeDelayMillis  = 0;
};

struct ApproachDoorCentre
{
    double x = 0;
    double z = 0;
};

struct ApproachDoorEntry
{
    std::string      uniqueId;
    ApproachDoorRule rule;
    // Where the doorway is when the spawn row does not sit in it.
    std::optional<ApproachDoorCentre> centre;
};

// Startup projection of scripts/data/approach_doors.lua.
struct ApproachDoorCatalog
{
    std::int64_t                   scanIntervalMillis = 0;
    std::int64_t                   settleMillis       = 0;
    std::vector<ApproachDoorEntry> doors;

    [[nodiscard]] bool Valid() const;
};

// One client's view of one door, kept for as long as the door is streamed to it.
struct ApproachDoorMark
{
    std::uint32_t actorId         = 0;
    std::int64_t  seenSinceMillis = 0;
    bool          open            = false;
};

struct ApproachDoorPlacement
{
    std::uint32_t    actorId = 0;
    double           x       = 0;
    double           y       = 0;
    double           z       = 0;
    ApproachDoorRule rule;
};

struct ApproachDoorResolution
{
    std::vector<ApproachDoorPlacement> doors;
    // The zone of each row left out for want of a spawn definition here.
    std::vector<std::uint32_t> skippedZones;
    // Set when the whole table is refused, naming the row at fault.
    std::string rejection;
};

// A row whose zone has no spawn definition here is left out. An unknown id, a
// repeated id, a private-area row or a row without the six-value map-object
// spawn refuses the whole table.
[[nodiscard]] ApproachDoorResolution ResolveApproachDoors(
    const ApproachDoorCatalog&                  catalog,
    const ScriptActorLookup&                    lookup,
    std::span<const ScriptActorSpawnDefinition> definitions);

} // namespace bahamut::map
