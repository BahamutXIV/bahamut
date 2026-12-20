#include "script_actor_lookup.h"

#include "actor/system_actor_spawn.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr std::uint32_t kNpcActorKind         = 4;
inline constexpr std::uint32_t kActorKindShift       = 28;
inline constexpr std::uint32_t kZoneActorShift       = 19;
inline constexpr std::uint32_t kNpcActorNumberMask   = 0x7FFFF;
inline constexpr std::uint32_t kScriptActorNumberCap = 3844;

struct ScriptActorScopeKey
{
    std::uint32_t zoneId = 0;
    std::string   privateAreaName;
    std::uint32_t privateAreaLevel = 0;
    std::string   uniqueId;

    bool operator==(const ScriptActorScopeKey&) const = default;
};

struct ScriptActorScopeKeyHash
{
    [[nodiscard]] std::size_t operator()(const ScriptActorScopeKey& key) const
    {
        std::size_t value = std::hash<std::uint32_t>{}(key.zoneId);
        value ^= std::hash<std::string>{}(key.privateAreaName) + 0x9E3779B9U + (value << 6) + (value >> 2);
        value ^= std::hash<std::uint32_t>{}(key.privateAreaLevel) + 0x9E3779B9U + (value << 6) + (value >> 2);
        value ^= std::hash<std::string>{}(key.uniqueId) + 0x9E3779B9U + (value << 6) + (value >> 2);
        return value;
    }
};

} // namespace

ScriptActorLookup::ScriptActorLookup(std::vector<ScriptActorLookupEntry> entries)
: entries_(std::move(entries))
{
    for (std::size_t index = 0; index < entries_.size(); ++index)
    {
        uniqueIdToIndex_.try_emplace(entries_[index].spawn.uniqueId, index);
        actorIdToIndex_[entries_[index].actorId] = index;
    }
}

std::span<const ScriptActorLookupEntry> ScriptActorLookup::Entries() const
{
    return std::span<const ScriptActorLookupEntry>(entries_.data(), entries_.size());
}

const ScriptActorLookupEntry* ScriptActorLookup::FindByUniqueId(
    std::string_view uniqueId) const
{
    const auto found = uniqueIdToIndex_.find(std::string(uniqueId));
    if (found == uniqueIdToIndex_.end())
    {
        return nullptr;
    }

    return &entries_[found->second];
}

const ScriptActorLookupEntry* ScriptActorLookup::FindByActorId(
    std::uint32_t actorId) const
{
    const auto found = actorIdToIndex_.find(actorId);
    if (found == actorIdToIndex_.end())
    {
        return nullptr;
    }

    return &entries_[found->second];
}

std::size_t ScriptActorLookup::ActorCount() const
{
    return entries_.size();
}

bool ScriptActorLookupBuildResult::Succeeded() const
{
    return built && error == ScriptActorLookupError::None;
}

std::uint32_t MakeNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t actorNumber)
{
    return (kNpcActorKind << kActorKindShift) | (zoneId << kZoneActorShift) | (actorNumber & kNpcActorNumberMask);
}

std::uint32_t MakeContentNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t actorNumber)
{
    return MakeNpcActorId(zoneId, kContentActorNumberOffset | actorNumber);
}

std::uint32_t MakeContentInstanceActorNumber(
    std::uint32_t instanceSlot,
    std::uint32_t memberNumber)
{
    return ((instanceSlot % kContentInstanceSlotCount) << kContentInstanceSlotShift) |
           (memberNumber & kContentActorMemberMask);
}

std::uint32_t MakeContentBattleNpcActorId(
    std::uint32_t zoneId,
    std::uint32_t instanceSlot,
    std::uint32_t battleNpcId)
{
    return MakeContentNpcActorId(
        zoneId,
        MakeContentInstanceActorNumber(
            instanceSlot,
            battleNpcId % kZoneQualifiedMobIdBlockSize));
}

std::uint32_t MakeContentSpawnActorId(
    std::uint32_t zoneId,
    std::uint32_t instanceSlot,
    std::uint32_t spawnOrdinal)
{
    return MakeContentNpcActorId(
        zoneId,
        MakeContentInstanceActorNumber(
            instanceSlot,
            kContentSpawnActorNumberBase + spawnOrdinal));
}

bool NpcActorIdInZone(std::uint32_t actorId, std::uint32_t zoneId)
{
    return (actorId & ~kNpcActorNumberMask) == MakeNpcActorId(zoneId, 0);
}

std::optional<std::uint32_t> ZoneIdFromNpcActorId(std::uint32_t actorId)
{
    if ((actorId >> kActorKindShift) != kNpcActorKind)
    {
        return std::nullopt;
    }

    const std::uint32_t zoneId =
        (actorId & ~(kNpcActorKind << kActorKindShift)) >> kZoneActorShift;

    if (MakeNpcActorId(zoneId, actorId & kNpcActorNumberMask) != actorId)
    {
        return std::nullopt;
    }

    return zoneId;
}

std::string BuildScriptActorClassName(std::string_view classPath)
{
    const std::size_t separator = classPath.find_last_of('/');
    if (separator == std::string_view::npos || separator + 1 >= classPath.size())
    {
        return std::string(classPath);
    }

    return std::string(classPath.substr(separator + 1));
}

std::vector<MapLuaStaticActorEntry> MakePrivateAreaHandoffScriptActors()
{
    constexpr std::string_view kPopulaceClassPath = "chara/npc/populace/PopulaceStandard";
    constexpr std::string_view kPopulaceClassName = "PopulaceStandard";
    return {
        { kGridaniaOpeningExitActorId, "Gridania_Opening_Exit", 1099046, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) },
        { kLimsaHobMasterPastActorId, "Hob_MasterPast_1", 1000151, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) },
        { kUldahOpeningExitActorId, "Uldah_Opening_Exit", 1099046, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) },
        { kGridaniaMiounneMasterPastActorId, "Miounne_MasterPast_2", 1000230, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) },
        { kLimsaBaderonMasterPastActorId, "Man0l1_Baderon", 1000137, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) },
        { kUldahMomodiMasterPastActorId, "Momodi_MasterPast_4", 1000841, std::string(kPopulaceClassPath), std::string(kPopulaceClassName) }
    };
}

std::string BuildScriptActorClientClassPath(std::string_view classPath)
{
    const std::string className = BuildScriptActorClassName(classPath);
    const std::size_t separator = classPath.find_last_of('/');
    if (separator == std::string_view::npos || separator + 1 >= classPath.size())
    {
        return std::string(classPath);
    }

    std::string clientPath(classPath.substr(0, separator));
    std::transform(
        clientPath.begin(),
        clientPath.end(),
        clientPath.begin(),
        [](unsigned char value)
        {
            return static_cast<char>(std::tolower(value));
        });
    clientPath.push_back('/');
    clientPath += className;
    return clientPath;
}

ScriptActorLookupBuildResult BuildScriptActorLookup(
    std::span<const ScriptActorSpawn> spawns,
    const ZoneRegistry&               zoneRegistry)
{
    std::unordered_map<std::uint32_t, std::uint32_t>                 nextActorNumberByZone;
    std::unordered_set<std::uint32_t>                                actorIds;
    std::unordered_set<ScriptActorScopeKey, ScriptActorScopeKeyHash> actorScopeKeys;
    std::unordered_set<std::string>                                  reservedUniqueIds;
    std::unordered_set<std::string>                                  generatedUniqueIds;
    std::vector<ScriptActorLookupEntry>                              entries;
    entries.reserve(spawns.size());

    for (const ScriptActorSpawn& spawn : spawns)
    {
        if (!spawn.uniqueId.empty())
        {
            reservedUniqueIds.insert(spawn.uniqueId);
        }
    }

    const auto appendSpawn =
        [&](const ScriptActorSpawn& sourceSpawn) -> std::optional<ScriptActorLookupBuildResult>
    {
        if (zoneRegistry.GetZone(sourceSpawn.zoneId) == nullptr)
        {
            // Source zone 1 placements stay in SQL until ZoneRegistry supports that zone.
            return std::nullopt;
        }

        ScriptActorSpawn    spawn = sourceSpawn;
        ScriptActorScopeKey key;
        key.zoneId           = spawn.zoneId;
        key.privateAreaName  = spawn.privateAreaName;
        key.privateAreaLevel = spawn.privateAreaName.empty() ? 0 : spawn.privateAreaLevel;
        key.uniqueId         = spawn.uniqueId;

        if (spawn.uniqueId.empty() || actorScopeKeys.contains(key))
        {
            const std::string base      = "evt_source_id_" + std::to_string(spawn.spawnId);
            std::string       candidate = base;
            std::uint32_t     suffix    = 0;
            while (reservedUniqueIds.contains(candidate) || generatedUniqueIds.contains(candidate))
            {
                candidate = base + "_" + std::to_string(++suffix);
            }
            spawn.uniqueId = std::move(candidate);
            key.uniqueId   = spawn.uniqueId;
            generatedUniqueIds.insert(spawn.uniqueId);
        }
        actorScopeKeys.insert(std::move(key));

        // Slot 1 belongs to the zone's AreaMaster in this same actor namespace.
        std::uint32_t& actorNumber =
            nextActorNumberByZone.try_emplace(spawn.zoneId, kAreaMasterActorNumber).first->second;
        ++actorNumber;
        if (actorNumber >= kScriptActorNumberCap)
        {
            ScriptActorLookupBuildResult result;
            result.error    = ScriptActorLookupError::ActorNumberOverflow;
            result.uniqueId = spawn.uniqueId;
            return result;
        }

        const std::uint32_t actorId = MakeNpcActorId(spawn.zoneId, actorNumber);
        if (!actorIds.insert(actorId).second)
        {
            ScriptActorLookupBuildResult result;
            result.error    = ScriptActorLookupError::DuplicateActorId;
            result.actorId  = actorId;
            result.uniqueId = spawn.uniqueId;
            return result;
        }

        entries.push_back({ actorId, actorNumber, spawn });
        return std::nullopt;
    };

    for (const ScriptActorSpawn& spawn : spawns)
    {
        if (!spawn.privateAreaName.empty())
        {
            continue;
        }
        std::optional<ScriptActorLookupBuildResult> error = appendSpawn(spawn);
        if (error.has_value())
        {
            return std::move(*error);
        }
    }
    for (const ScriptActorSpawn& spawn : spawns)
    {
        if (spawn.privateAreaName.empty())
        {
            continue;
        }
        std::optional<ScriptActorLookupBuildResult> error = appendSpawn(spawn);
        if (error.has_value())
        {
            return std::move(*error);
        }
    }

    ScriptActorLookupBuildResult result;
    result.built  = true;
    result.lookup = ScriptActorLookup(std::move(entries));
    return result;
}

std::vector<MapLuaStaticActorEntry> BuildMapLuaScriptActorEntries(
    const ScriptActorLookup& lookup)
{
    std::vector<MapLuaStaticActorEntry> entries;
    entries.reserve(lookup.Entries().size());

    for (const ScriptActorLookupEntry& entry : lookup.Entries())
    {
        MapLuaStaticActorEntry luaEntry;
        luaEntry.actorId          = entry.actorId;
        luaEntry.actorName        = entry.spawn.uniqueId;
        luaEntry.actorClassId     = entry.spawn.actorClassId;
        luaEntry.classPath        = BuildScriptActorClientClassPath(entry.spawn.classPath);
        luaEntry.className        = entry.spawn.className;
        luaEntry.privateAreaName  = entry.spawn.privateAreaName;
        luaEntry.privateAreaLevel = entry.spawn.privateAreaLevel;
        luaEntry.hasPosition      = true;
        luaEntry.position         = entry.spawn.position;
        entries.push_back(std::move(luaEntry));
    }

    return entries;
}

} // namespace bahamut::map
