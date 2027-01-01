#include "map_runtime.h"

#include "actor/system_actor_spawn.h"
#include "battle/combat_status.h"
#include "data/enums/status_effect.h"
#include "gathering/pool_quest_gate.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_persistence.h"
#include "lua/fishing_catalog.h"
#include "lua/gathering_actor_spawn.h"
#include "lua/gathering_catalog.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x0133_user_data.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/s2c/gathering_strike.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

using runtime_detail::BuildViewerScriptActorSpawnAndInitPlan;
using runtime_detail::DistanceSqXz;
using runtime_detail::kActorStreamRadiusYalms;

namespace runtime_detail
{

inline constexpr std::uint16_t kPlaceDrivenCommandId = 24301;
inline constexpr std::uint16_t kFishingDepthInput    = 22711;
inline constexpr std::uint16_t kFishingJigInput      = 22708;
inline constexpr std::uint16_t kFishingCancelInput   = 22709;

// Rod jig result text ids; 50 is the plain damage text when no earlier jig exists to compare.
[[nodiscard]] int FishingJigMessageId(fishing::FishingJigGuidance guidance)
{
    switch (guidance)
    {
        case fishing::FishingJigGuidance::Missed:
            return 49;
        case fishing::FishingJigGuidance::Closer:
            return 44;
        case fishing::FishingJigGuidance::Farther:
            return 43;
        case fishing::FishingJigGuidance::SweetSpot:
            return 51;
        case fishing::FishingJigGuidance::None:
            break;
    }
    return 50;
}

[[nodiscard]] std::optional<double> DolNumber(const lua::LuaHandleValue& value)
{
    const double* number = std::get_if<double>(&value.value);
    return number != nullptr && std::isfinite(*number)
               ? std::optional<double>(*number)
               : std::nullopt;
}

[[nodiscard]] std::optional<std::string> DolString(const lua::LuaHandleValue& value)
{
    const std::string* string = std::get_if<std::string>(&value.value);
    return string == nullptr ? std::nullopt : std::optional<std::string>(*string);
}

[[nodiscard]] bool DolFlag(const lua::LuaHandleValue& value)
{
    if (const bool* boolean = std::get_if<bool>(&value.value))
    {
        return *boolean;
    }
    const std::optional<double> number = DolNumber(value);
    return number.has_value() && *number != 0.0;
}

[[nodiscard]] bool IsDolGatheringPointDepleted(
    const MapSession& session,
    std::uint32_t     zoneId,
    std::uint32_t     pointId)
{
    return std::any_of(
        session.depletedGatheringPoints.begin(),
        session.depletedGatheringPoints.end(),
        [zoneId, pointId](const MapSession::DepletedGatheringPoint& depleted)
        {
            return depleted.zoneId == zoneId && depleted.pointId == pointId;
        });
}

[[nodiscard]] bool IsDolGatheringPointSelected(
    const IMapLuaRuntime& runtime, const MapSession& session, std::uint32_t zoneId, std::uint32_t pointId)
{
    if (!session.character || session.character->currentPrivateArea.has_value())
    {
        return false;
    }
    const auto catalog = runtime.GetGatheringCatalog();
    if (!catalog)
    {
        return false;
    }
    const auto point = catalog->PointById(pointId);
    if (!point || point->zoneId != zoneId || point->guildlevePrivateOnly)
    {
        return false;
    }
    if (point->hidden || point->requiresTruth)
    {
        return session.truthGatheringNodes.IsRevealed(session.character->id, zoneId, pointId);
    }
    if (IsDolGatheringPointDepleted(session, zoneId, pointId))
    {
        return false;
    }
    if (!catalog->Policy())
    {
        return false;
    }

    const auto  playerId = session.character->id;
    const auto& selector = session.normalGatheringNodes;
    const auto  cached   = selector.Cached(playerId, zoneId);
    if (cached)
    {
        return std::binary_search(cached->begin(), cached->end(), pointId);
    }

    const auto                                    fishing = runtime.GetFishingCatalog();
    std::vector<const gathering::GatheringPoint*> candidates;
    for (const auto& binding : runtime.GatheringPointActorBindings())
    {
        if (binding.zoneId != zoneId || binding.hidden || binding.requiresTruth)
        {
            continue;
        }
        const auto candidate = catalog->PointById(binding.pointId);
        if (!candidate || candidate->zoneId != zoneId || candidate->guildlevePrivateOnly || candidate->hidden || candidate->requiresTruth ||
            IsDolGatheringPointDepleted(session, zoneId, candidate->id))
        {
            continue;
        }
        if (fishing ? catalog->IsPointUsable(*candidate, *fishing) : catalog->IsPointUsable(*candidate))
        {
            candidates.push_back(candidate);
        }
    }
    const auto& ids = selector.Select(playerId, zoneId, *catalog->Policy(), candidates);
    return std::binary_search(ids.begin(), ids.end(), pointId);
}

[[nodiscard]] std::optional<bool> GatheringActorInteractionEnable(
    const IMapLuaRuntime* runtime, const MapSession& session, const ScriptActorSpawnDefinition& actor, ClassId classId, bool requireSelected)
{
    if (!runtime || !session.character || actor.isPrivateArea || !actor.privateAreaName.empty())
    {
        return std::nullopt;
    }
    const auto bindings = runtime->GatheringPointActorBindings();
    const auto binding  = std::find_if(bindings.begin(), bindings.end(), [&](const auto& row)
                                       {
                                          return row.actorId == actor.actorId && row.zoneId == actor.zoneId;
                                       });
    if (binding == bindings.end())
    {
        return std::nullopt;
    }
    const auto catalog = runtime->GetGatheringCatalog();
    const auto point   = catalog ? catalog->PointById(binding->pointId) : nullptr;
    return point && point->zoneId == actor.zoneId && !session.character->currentPrivateArea && point->classId == classId &&
           (!requireSelected || IsDolGatheringPointSelected(*runtime, session, actor.zoneId, point->id));
}

[[nodiscard]] ScriptActorSpawnPlan BuildViewerScriptActorSpawnAndInitPlan(
    const ScriptActorSpawnDefinition& actor, const MapSession& session, const IMapLuaRuntime* runtime)
{
    auto       plan    = BuildScriptActorSpawnAndInitPlan(actor);
    const auto enabled = GatheringActorInteractionEnable(runtime, session, actor, session.character ? session.character->parameters.mainSkill : kNoClassId, false);
    if (!plan.Succeeded() || !enabled || *enabled || !actor.eventConditions)
    {
        return plan;
    }
    auto statuses = BuildGatheringActorEventStatusPacketPlan(actor, false);
    if (statuses.Succeeded() &&
        std::none_of(statuses.entries.begin(), statuses.entries.end(), [](const auto& entry)
                     {
                         return !entry.packet;
                     }) &&
        static_cast<std::size_t>(std::count_if(plan.entries.begin(), plan.entries.end(), [](const auto& entry)
                                               {
                                                   return entry.kind == ScriptActorSpawnEntryKind::ActorEventStatusPacket;
                                               })) == statuses.entries.size())
    {
        // Replace only the existing statuses, preserving the complete spawn/init order.
        auto status = statuses.entries.begin();
        for (auto& entry : plan.entries)
        {
            if (entry.kind == ScriptActorSpawnEntryKind::ActorEventStatusPacket)
            {
                entry.packet = std::move(status->packet);
                ++status;
            }
        }
        return plan;
    }
    plan.entries.clear();
    plan.error = SpawnPlanError::PacketBuildFailed;
    return plan;
}

[[nodiscard]] lua::LuaHandleValue MakeGatheringPointHint(
    const IMapLuaRuntime& runtime,
    const MapSession&     session,
    std::string_view      searchType,
    int                   maxGrade,
    bool                  includeHidden,
    bool                  includeTruth,
    bool                  truthOnly,
    bool                  exactGrade,
    bool                  summary)
{
    if (!session.character.has_value())
    {
        return summary ? lua::LuaHandleValue::Table({ { "found", 0.0 } })
                       : lua::LuaHandleValue();
    }
    const auto catalog = runtime.GetGatheringCatalog();
    if (catalog == nullptr)
    {
        return summary ? lua::LuaHandleValue::Table({ { "found", 0.0 } })
                       : lua::LuaHandleValue();
    }
    const std::string normalizedSearch =
        gathering::NormalizeGatheringType(searchType);
    const std::string poolType = gathering::GatheringPoolType(normalizedSearch);
    if (poolType.empty() || maxGrade < 1)
    {
        return summary ? lua::LuaHandleValue::Table({ { "found", 0.0 } })
                       : lua::LuaHandleValue();
    }

    const CharacterCore&             character              = *session.character;
    const gathering::GatheringPoint* nearest                = nullptr;
    double                           nearestDistanceSquared = std::numeric_limits<double>::infinity();
    // Normal tool queries match their exact type; only a Truth query reaches the
    // sibling offhand type.
    for (const gathering::GatheringPoint& point : catalog->Points())
    {
        const std::string type       = gathering::NormalizeGatheringType(point.gatheringType);
        const bool        truthPoint = point.hidden || point.requiresTruth;
        if (point.zoneId != character.EffectiveZoneId() ||
            !IsDolGatheringPointSelected(runtime, session, point.zoneId, point.id) ||
            gathering::GatheringPoolType(type) != poolType ||
            (!includeTruth && type != normalizedSearch) ||
            (exactGrade ? point.grade != maxGrade : point.grade > maxGrade) ||
            (truthOnly && (!truthPoint || !includeHidden || !includeTruth)) ||
            (truthPoint && (!includeHidden || !includeTruth)))
        {
            continue;
        }

        bool usable = false;
        if (type == "fishing" || type == "spearfishing")
        {
            const auto fishingCatalog = runtime.GetFishingCatalog();
            usable                    = fishingCatalog != nullptr &&
                                        catalog->IsPointUsable(point, *fishingCatalog);
        }
        else
        {
            usable = catalog->IsPointUsable(point);
        }
        if (!usable)
        {
            continue;
        }
        const double distanceSquared = point.DistanceSquared(
            static_cast<float>(character.position.x),
            static_cast<float>(character.position.z));
        if (nearest == nullptr || distanceSquared < nearestDistanceSquared)
        {
            nearest                = &point;
            nearestDistanceSquared = distanceSquared;
        }
    }
    if (nearest == nullptr)
    {
        return summary ? lua::LuaHandleValue::Table({ { "found", 0.0 } })
                       : lua::LuaHandleValue();
    }

    if (!summary)
    {
        return lua::LuaHandleValue::Table({
            { "id", static_cast<double>(nearest->id) },
            { "grade", static_cast<double>(nearest->grade) },
            { "posX", static_cast<double>(nearest->posX) },
            { "posY", static_cast<double>(nearest->posY) },
            { "posZ", static_cast<double>(nearest->posZ) },
            { "commandId", static_cast<double>(nearest->commandId) },
            { "actorClassId", static_cast<double>(nearest->actorClassId) },
            { "itemPoolId", static_cast<double>(nearest->itemPoolId) },
            { "placeName", nearest->placeName },
            { "gatheringType", nearest->gatheringType },
            { "requiresTruth", nearest->requiresTruth },
            { "minLevel", static_cast<double>(nearest->minLevel) },
        });
    }

    const double dx        = nearest->posX - character.position.x;
    const double dz        = nearest->posZ - character.position.z;
    int          direction = static_cast<int>(std::lround(
        std::atan2(dx, dz) / (3.14159265358979323846 / 4.0)));
    direction              = ((direction % 8) + 8) % 8;
    return lua::LuaHandleValue::Table({
        { "found", 1.0 },
        { "direction", static_cast<double>(direction) },
        { "distance", std::sqrt(nearestDistanceSquared) },
        { "grade", static_cast<double>(nearest->grade) },
        { "placeName", nearest->placeName },
    });
}

[[nodiscard]] lua::LuaHandleValue MakeFishingAreaHint(
    const IMapLuaRuntime& runtime,
    const MapSession&     session,
    int                   maxGrade,
    bool                  exactGrade)
{
    std::map<std::string, lua::LuaHandleValue> fields{
        { "count", 0.0 },
        { "found", 0.0 },
    };
    if (!session.character.has_value() || maxGrade < 1)
    {
        return lua::LuaHandleValue::Table(std::move(fields));
    }
    const auto catalog = runtime.GetFishingCatalog();
    if (catalog == nullptr)
    {
        return lua::LuaHandleValue::Table(std::move(fields));
    }
    const CharacterCore&        character              = *session.character;
    const fishing::FishingArea* nearest                = nullptr;
    double                      nearestDistanceSquared = std::numeric_limits<double>::infinity();
    std::size_t                 count                  = 0;
    for (const fishing::FishingArea& area : catalog->Areas())
    {
        if (area.zoneId != character.EffectiveZoneId() ||
            (exactGrade ? area.grade != maxGrade : area.grade > maxGrade) ||
            (!catalog->IsAreaUsable(area, fishing::FishingMode::Rod) &&
             !catalog->IsAreaUsable(area, fishing::FishingMode::Spearfishing)))
        {
            continue;
        }
        ++count;
        const double distanceSquared = area.DistanceSquared(
            static_cast<float>(character.position.x),
            static_cast<float>(character.position.z));
        if (nearest == nullptr || distanceSquared < nearestDistanceSquared)
        {
            nearest                = &area;
            nearestDistanceSquared = distanceSquared;
        }
    }
    fields["count"] = static_cast<double>(count);
    if (nearest == nullptr)
    {
        return lua::LuaHandleValue::Table(std::move(fields));
    }
    const double dx        = nearest->anchorX - character.position.x;
    const double dz        = nearest->anchorZ - character.position.z;
    int          direction = static_cast<int>(std::lround(
        std::atan2(dx, dz) / (3.14159265358979323846 / 4.0)));
    direction              = ((direction % 8) + 8) % 8;
    fields["found"]        = 1.0;
    fields["direction"]    = static_cast<double>(direction);
    fields["distance"]     = std::sqrt(nearestDistanceSquared);
    fields["nearestGrade"] = static_cast<double>(nearest->grade);
    fields["placeName"]    = nearest->placeName;
    return lua::LuaHandleValue::Table(std::move(fields));
}

[[nodiscard]] bool IsPlaceDrivenOwner(std::uint32_t ownerActorId)
{
    return IsCommandStaticActorOwner(ownerActorId) &&
           static_cast<std::uint16_t>(ownerActorId) == kPlaceDrivenCommandId;
}

[[nodiscard]] bool IsDolReadyOwner(
    std::uint32_t ownerActorId,
    std::uint16_t commandId)
{
    return IsCommandStaticActorOwner(ownerActorId) &&
           static_cast<std::uint16_t>(ownerActorId) == commandId &&
           commandId >= 22002 && commandId <= 22008 &&
           (commandId == gathering::kCommandMine ||
            commandId == gathering::kCommandLog ||
            commandId == gathering::kCommandQuarry ||
            commandId == gathering::kCommandHarvest ||
            commandId == gathering::kCommandFish ||
            commandId == gathering::kCommandSpearfish);
}

[[nodiscard]] int DolRandomInt(int minimum, int maximum)
{
    static thread_local std::mt19937_64 generator(std::random_device{}());
    return std::uniform_int_distribution<int>(minimum, maximum)(generator);
}

[[nodiscard]] std::uint64_t DolStatusMagnitude(
    const MapSession& session,
    std::uint32_t     statusId)
{
    if (const StatusEffect* effect = FindDefenderStatus(session.statusEffects, statusId))
    {
        return effect->magnitude;
    }
    if (session.character.has_value())
    {
        const auto found = std::find_if(
            session.character->statusEffects.begin(),
            session.character->statusEffects.end(),
            [statusId](const CharacterStatusEffect& effect)
            {
                return effect.statusId == statusId;
            });
        if (found != session.character->statusEffects.end())
        {
            return found->magnitude;
        }
    }
    return 0;
}

[[nodiscard]] std::uint8_t DolStatusTier(
    const MapSession& session,
    std::uint32_t     statusId)
{
    if (const StatusEffect* effect = FindDefenderStatus(session.statusEffects, statusId))
    {
        return effect->tier;
    }
    if (session.character.has_value())
    {
        const auto found = std::find_if(
            session.character->statusEffects.begin(),
            session.character->statusEffects.end(),
            [statusId](const CharacterStatusEffect& effect)
            {
                return effect.statusId == statusId;
            });
        if (found != session.character->statusEffects.end())
        {
            return found->tier;
        }
    }
    return 0;
}

} // namespace runtime_detail

using runtime_detail::DolStatusMagnitude;
using runtime_detail::DolStatusTier;

[[nodiscard]] bool HasDolStatus(const MapSession& session, std::uint32_t statusId)
{
    return DolStatusMagnitude(session, statusId) != 0 ||
           DolStatusTier(session, statusId) != 0 ||
           FindDefenderStatus(session.statusEffects, statusId) != nullptr ||
           (session.character.has_value() &&
            std::any_of(
                session.character->statusEffects.begin(),
                session.character->statusEffects.end(),
                [statusId](const CharacterStatusEffect& effect)
                {
                    return effect.statusId == statusId;
                }));
}

namespace runtime_detail
{

[[nodiscard]] DolExperience DolExperienceAward(
    const MapSession& session,
    const int         playerRank,
    const int         grade)
{
    const int           base  = gathering::GatheringExperienceBalance::Experience(playerRank, grade);
    const std::uint64_t bonus = DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringExperience));
    const std::uint64_t maxBonus =
        (static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) * 100U) /
            static_cast<std::uint32_t>(base) -
        100U;
    const std::uint64_t scaledBonus = std::min(bonus, maxBonus);
    const std::uint64_t hundredths  = static_cast<std::uint64_t>(base) * (100U + scaledBonus);
    return { static_cast<std::uint32_t>(std::min<std::uint64_t>(
                 hundredths / 100U, static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))),
             { static_cast<std::uint32_t>(base) * 100U,
               static_cast<std::uint32_t>(hundredths % 100U),
               static_cast<std::uint32_t>(std::min<std::uint64_t>(scaledBonus, std::numeric_limits<std::uint8_t>::max())),
               static_cast<std::uint32_t>(bahamut::StatusEffect::GatherersGrace),
               static_cast<std::uint32_t>(base) } };
}

} // namespace runtime_detail

[[nodiscard]] bool IsActorStreamed(const MapSession& session, std::uint32_t actorId)
{
    return std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actorId) !=
               session.streamedActorIds.end() ||
           std::find(
               session.streamedTruthGatheringActorIds.begin(),
               session.streamedTruthGatheringActorIds.end(),
               actorId) != session.streamedTruthGatheringActorIds.end();
}

[[nodiscard]] const MapContentActorState* FindOwnedGatherSource(const MapSession& session, std::uint32_t actorId)
{
    if (!session.character)
    {
        return nullptr;
    }
    if (session.contentParticipation && session.guildleveParticipationView)
    {
        const auto* area = session.guildleveParticipationView();
        if (!area || area->isFinished || !area->warpComplete || session.isLinkDead ||
            !CharacterInContentScope(session, *area))
        {
            return nullptr;
        }
        for (const auto& actor : session.guildleveGatherSources)
        {
            const auto& source = actor.guildleveGatherSource;
            if (actor.actorId == actorId && !actor.isDefeated && source &&
                source->areaGeneration == area->registrationGeneration &&
                source->attemptCount == session.contentParticipation->guildleveAttemptCount)
            {
                return &actor;
            }
        }
        return nullptr;
    }
    for (const auto& area : session.contentAreas)
    {
        if (area.isFinished || area.guildleveOwnerRemoved || !area.warpComplete || area.ownerSessionId != session.sessionId || area.starterActorId != session.ActorId() ||
            !CharacterInContentScope(session, area) || area.parentZoneId != session.character->EffectiveZoneId())
        {
            continue;
        }
        const MapDirectorState* master = nullptr;
        for (const auto& candidate : session.directors)
        {
            if (candidate.actorId == area.guildleveDirectorActorId && candidate.isOwned && candidate.guildleve && candidate.guildleve->guildleveId == area.guildleveId && candidate.guildleve->attemptCount == area.guildleveAttemptCount && candidate.guildleve->phase == MapDirectorState::Guildleve::Phase::Started && !candidate.guildleve->pendingTerminalJournal)
            {
                master = &candidate;
            }
        }
        const MapDirectorState* areaDirector = nullptr;
        for (const auto& candidate : session.directors)
        {
            if (candidate.actorId == area.directorActorId && candidate.registrationGeneration && candidate.hasContentGroup)
            {
                areaDirector = &candidate;
            }
        }
        if (!master || !areaDirector)
        {
            return nullptr;
        }
        if (std::none_of(session.contentGroups.begin(), session.contentGroups.end(), [&](const auto& group)
                         {
                             return group.groupId == areaDirector->contentGroupId && group.ownerSessionId == session.sessionId && group.directorActorId == areaDirector->actorId && group.isStarted;
                         }))
        {
            return nullptr;
        }
        for (const auto& actor : area.spawnedActors)
        {
            if (actor.actorId != actorId || actor.isDefeated || !actor.registrationGeneration || !actor.guildleveGatherSource)
            {
                continue;
            }
            if (std::find(areaDirector->memberActorIds.begin(), areaDirector->memberActorIds.end(), actorId) == areaDirector->memberActorIds.end())
            {
                return nullptr;
            }
            const auto& source = *actor.guildleveGatherSource;
            if (source.guildleveId != area.guildleveId || source.attemptCount != area.guildleveAttemptCount || source.areaGeneration != area.registrationGeneration || source.masterGeneration != master->registrationGeneration || source.difficulty != master->guildleve->selectedDifficulty)
            {
                return nullptr;
            }
            return &actor;
        }
    }
    return nullptr;
}

namespace runtime_detail
{

[[nodiscard]] const gathering::GatheringPoint* FindDolPointForActor(
    const IMapLuaRuntime& runtime,
    const MapSession&     session,
    std::uint32_t         actorId,
    std::uint16_t         commandId)
{
    if (!session.character.has_value() || !IsActorStreamed(session, actorId))
    {
        return nullptr;
    }
    const std::shared_ptr<const GatheringCatalog> catalog = runtime.GetGatheringCatalog();
    if (catalog == nullptr)
    {
        return nullptr;
    }
    if (const auto* actor = FindOwnedGatherSource(session, actorId))
    {
        const auto& point = actor->guildleveGatherSource->point;
        if (point.commandId != commandId ||
            ((commandId == gathering::kCommandFish || commandId == gathering::kCommandSpearfish) &&
             (point.classId != session.character->parameters.mainSkill ||
              session.character->classLevels.GetLevelForClassId(point.classId).value_or(0) < point.minLevel)) ||
            point.DistanceSquared(static_cast<float>(session.character->position.x), static_cast<float>(session.character->position.z)) > static_cast<double>(point.radius) * point.radius)
        {
            return nullptr;
        }
        return &point;
    }
    const std::uint32_t zoneId = session.character->EffectiveZoneId();
    for (const MapLuaGatheringPointActorBinding& binding : runtime.GatheringPointActorBindings())
    {
        if (binding.actorId != actorId || binding.zoneId != zoneId)
        {
            continue;
        }
        const gathering::GatheringPoint* point = catalog->PointById(binding.pointId);
        if (point == nullptr || point->zoneId != zoneId || point->commandId != commandId ||
            !IsDolGatheringPointSelected(runtime, session, point->zoneId, point->id) ||
            point->actorClassId == 0 ||
            ((commandId == gathering::kCommandFish || commandId == gathering::kCommandSpearfish) &&
             (session.character->classLevels.GetLevelForClassId(point->classId).value_or(0) == 0 ||
              session.character->classLevels.GetLevelForClassId(point->classId).value_or(0) < point->minLevel)) ||
            !std::isfinite(point->radius) || point->radius < 0.0F ||
            point->DistanceSquared(
                static_cast<float>(session.character->position.x),
                static_cast<float>(session.character->position.z)) >
                static_cast<double>(point->radius) * point->radius)
        {
            return nullptr;
        }
        const std::string normalizedType =
            gathering::NormalizeGatheringType(point->gatheringType);
        if (point->classId != gathering::GatheringClassForType(normalizedType) ||
            !gathering::CommandMatchesType(commandId, normalizedType))
        {
            return nullptr;
        }
        if (commandId == gathering::kCommandFish ||
            commandId == gathering::kCommandSpearfish)
        {
            const auto                 fishingCatalog = runtime.GetFishingCatalog();
            const fishing::FishingMode mode           = commandId == gathering::kCommandSpearfish
                                                            ? fishing::FishingMode::Spearfishing
                                                            : fishing::FishingMode::Rod;
            if (point->classId != gathering::kClassFisher || fishingCatalog == nullptr)
            {
                return nullptr;
            }
            const bool hasUsableArea = std::any_of(
                fishingCatalog->Areas().begin(), fishingCatalog->Areas().end(), [&](const fishing::FishingArea& area)
                {
                    if (area.zoneId != zoneId || area.placeId != point->placeId ||
                        area.grade != point->grade)
                    {
                        return false;
                    }
                    const fishing::FishingPool* pool =
                        fishingCatalog->PoolById(point->itemPoolId != 0 ? point->itemPoolId : area.PoolIdForMode(mode));
                    if (pool == nullptr || pool->placeId != area.placeId ||
                        pool->grade != point->grade ||
                        gathering::NormalizeGatheringType(pool->gatheringType) != normalizedType ||
                        (pool->waterType != "neutral" && area.waterType != "neutral" &&
                         pool->waterType != area.waterType))
                    {
                        return false;
                    }
                    const std::span<const fishing::FishingPoolEntry> entries =
                        fishingCatalog->EntriesForPool(pool->id);
                    return std::any_of(
                        entries.begin(), entries.end(), [](const fishing::FishingPoolEntry& entry)
                        {
                            return entry.itemId != 0 && entry.weight > 0;
                        });
                });
            if (!hasUsableArea)
            {
                return nullptr;
            }
        }
        else
        {
            if (!catalog->IsPointUsable(*point))
            {
                return nullptr;
            }
            const gathering::LandGatheringPool*                      pool = catalog->PoolById(point->itemPoolId);
            const std::span<const gathering::LandGatheringPoolEntry> entries =
                catalog->EntriesForPool(point->itemPoolId);
            if (pool == nullptr || pool->placeId != point->placeId ||
                pool->actionCommand != commandId ||
                gathering::NormalizeGatheringType(pool->gatheringType) != normalizedType ||
                std::none_of(
                    entries.begin(), entries.end(), [&runtime](const gathering::LandGatheringPoolEntry& entry)
                    {
                        return entry.itemId != 0 &&
                               runtime.FindItemData(entry.itemId).has_value();
                    }))
            {
                return nullptr;
            }
        }
        return point;
    }
    return nullptr;
}

[[nodiscard]] std::uint64_t NextDolSessionId(MapSession& session)
{
    constexpr std::uint32_t kSequenceLimit = 1U << 20U;
    if (session.sessionId == 0 || session.nextDolSessionSequence == 0 ||
        session.nextDolSessionSequence >= kSequenceLimit)
    {
        return 0;
    }
    const std::uint64_t id =
        (static_cast<std::uint64_t>(session.sessionId) << 20U) |
        session.nextDolSessionSequence++;
    return id < (std::uint64_t{ 1 } << 53U) ? id : 0;
}

struct DolFishingStats
{
    fishing::FishingStats stats;
};

[[nodiscard]] gathering::LandGatheringStats MakeLandGatheringStats(
    const MapSession& session,
    ClassId           classId)
{
    gathering::LandGatheringStats stats;
    if (!session.character.has_value())
    {
        return stats;
    }
    const CharacterCore& character = *session.character;
    stats.rank                     = std::max<int>(
        1,
        character.classLevels.GetLevelForClassId(classId).value_or(0));
    stats.gathering  = character.parameters.gathering;
    stats.output     = character.parameters.output;
    stats.perception = character.parameters.perception;
    switch (classId)
    {
        case ClassId::Min:
            stats.primaryAttribute   = character.parameters.vitality;
            stats.secondaryAttribute = character.parameters.mind;
            break;
        case ClassId::Btn:
            stats.primaryAttribute   = character.parameters.strength;
            stats.secondaryAttribute = character.parameters.intelligence;
            break;
        case ClassId::Fsh:
            stats.primaryAttribute   = character.parameters.dexterity;
            stats.secondaryAttribute = character.parameters.piety;
            break;
        default:
            break;
    }
    stats.strikeBonus = static_cast<int>(
        std::min<std::uint64_t>(DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSuccess)) / 5U, 100U));
    const std::uint8_t primaryTier =
        classId == ClassId::Min ? 1 : classId == ClassId::Btn ? 2
                                                              : 3;
    const std::uint8_t secondaryTier = primaryTier;
    if (DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringPrimaryAttribute)) == primaryTier)
    {
        const int bonus = static_cast<int>(std::min<std::uint64_t>(
            DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringPrimaryAttribute)), 1000U));
        stats.primaryAttribute += bonus;
    }
    if (DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSecondaryAttribute)) == secondaryTier)
    {
        const int bonus = static_cast<int>(std::min<std::uint64_t>(
            DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSecondaryAttribute)), 1000U));
        stats.secondaryAttribute += bonus;
    }
    const std::uint32_t expertStatus =
        classId == ClassId::Min   ? static_cast<std::uint32_t>(bahamut::StatusEffect::ExpertMining)
        : classId == ClassId::Btn ? static_cast<std::uint32_t>(bahamut::StatusEffect::ExpertLogging)
                                  : static_cast<std::uint32_t>(bahamut::StatusEffect::ExpertFishing);
    stats.qualityBonus = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, expertStatus) / 5U, 100U));
    if (classId != ClassId::Fsh &&
        DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringTruth)) == primaryTier)
    {
        stats.aimBonus = static_cast<int>(std::min<std::uint64_t>(
            DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringTruth)), 1000U));
    }
    stats.remainderBonus                = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringRemainder)), 1000U));
    stats.remainderCostReductionPercent = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringResolve)), 1000U));
    return stats;
}

[[nodiscard]] fishing::FishingStats MakeFishingStats(const MapSession& session)
{
    fishing::FishingStats stats;
    if (!session.character.has_value())
    {
        return stats;
    }
    const CharacterCore& character = *session.character;
    stats.rank                     = std::max<int>(
        1,
        character.classLevels.GetLevelForClassId(ClassId::Fsh).value_or(0));
    stats.gathering  = character.parameters.gathering;
    stats.output     = character.parameters.output;
    stats.perception = character.parameters.perception;
    stats.dexterity  = character.parameters.dexterity;
    stats.piety      = character.parameters.piety;
    if (DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringPrimaryAttribute)) == 3)
    {
        stats.dexterity += static_cast<int>(std::min<std::uint64_t>(
            DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringPrimaryAttribute)), 1000U));
    }
    if (DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSecondaryAttribute)) == 3)
    {
        stats.piety += static_cast<int>(std::min<std::uint64_t>(
            DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSecondaryAttribute)), 1000U));
    }
    stats.strikeBonus = static_cast<int>(
        std::min<std::uint64_t>(DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSuccess)) / 5U, 100U));
    stats.yieldBonus           = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringYield)), 98U));
    stats.qualityBonus         = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::ExpertFishing)) / 5U, 100U));
    stats.rareFindBonusPercent = static_cast<int>(std::min<std::uint64_t>(
        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringFavor)), 1000U));
    stats.hasCatalysts         = HasDolStatus(session, static_cast<std::uint32_t>(bahamut::StatusEffect::FingerprintsOfTheGods));
    return stats;
}

[[nodiscard]] std::optional<std::pair<const fishing::FishingArea*, const fishing::FishingPool*>>
SelectFishingAreaAndPool(
    const IMapLuaRuntime& runtime,
    const MapSession&     session,
    std::uint32_t         sourceActorId,
    std::uint16_t         commandId,
    fishing::FishingMode  mode)
{
    if (!session.character.has_value())
    {
        return std::nullopt;
    }
    const auto catalog = runtime.GetFishingCatalog();
    if (catalog == nullptr)
    {
        return std::nullopt;
    }
    if (const auto* actor = FindOwnedGatherSource(session, sourceActorId); actor && actor->guildleveGatherSource->fishingArea)
    {
        const auto& area = *actor->guildleveGatherSource->fishingArea;
        const auto* pool = catalog->PoolById(area.PoolIdForMode(mode));
        if (!FindDolPointForActor(runtime, session, sourceActorId, commandId) || !pool || !catalog->IsAreaUsable(area, mode))
        {
            return std::nullopt;
        }
        return std::pair{ &area, pool };
    }
    const CharacterCore& character     = *session.character;
    const std::uint32_t  zoneId        = character.EffectiveZoneId();
    std::uint32_t        placeId       = 0;
    std::uint8_t         requiredGrade = 0;
    std::uint32_t        sourcePoolId  = 0;
    float                resolveX      = static_cast<float>(character.position.x);
    float                resolveZ      = static_cast<float>(character.position.z);
    if (sourceActorId != character.id)
    {
        const gathering::GatheringPoint* point =
            FindDolPointForActor(runtime, session, sourceActorId, commandId);
        if (point == nullptr || point->classId != gathering::kClassFisher ||
            gathering::NormalizeGatheringType(point->gatheringType) !=
                (mode == fishing::FishingMode::Rod ? "fishing" : "spearfishing"))
        {
            return std::nullopt;
        }
        placeId       = point->placeId;
        requiredGrade = point->grade;
        sourcePoolId  = point->itemPoolId;
        resolveX      = point->posX;
        resolveZ      = point->posZ;
    }

    const fishing::FishingArea* bestArea     = nullptr;
    const fishing::FishingPool* bestPool     = nullptr;
    double                      bestDistance = std::numeric_limits<double>::infinity();
    for (const fishing::FishingArea& area : catalog->Areas())
    {
        if (area.zoneId != zoneId || (placeId != 0 && area.placeId != placeId) ||
            (sourcePoolId == 0 && !catalog->IsAreaUsable(area, mode)))
        {
            continue;
        }
        const fishing::FishingPool* pool = catalog->PoolById(sourcePoolId != 0 ? sourcePoolId : area.PoolIdForMode(mode));
        if (pool == nullptr || pool->placeId != area.placeId ||
            gathering::NormalizeGatheringType(pool->gatheringType) !=
                (mode == fishing::FishingMode::Rod ? "fishing" : "spearfishing") ||
            (pool->waterType != "neutral" && area.waterType != "neutral" &&
             pool->waterType != area.waterType))
        {
            continue;
        }
        if (placeId != 0 && (area.grade != requiredGrade || pool->grade != requiredGrade))
        {
            continue;
        }
        const double distance = area.DistanceSquared(resolveX, resolveZ);
        if (distance < bestDistance)
        {
            bestArea     = &area;
            bestPool     = pool;
            bestDistance = distance;
        }
    }
    if (bestArea == nullptr || bestPool == nullptr)
    {
        return std::nullopt;
    }
    return std::pair{ bestArea, bestPool };
}

[[nodiscard]] std::optional<MapSession::FishingBaitSelection> SelectFishingBait(
    const CharacterCore&        character,
    const FishingCatalog&       catalog,
    const fishing::FishingPool& pool)
{
    const CharacterItemPackage* normal =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normal == nullptr || normal->items.empty())
    {
        return std::nullopt;
    }
    constexpr std::uint16_t kPackEquipmentSlot = 5;
    const auto              equippedBait       = std::find_if(
        character.activeEquipment.entries.begin(),
        character.activeEquipment.entries.end(),
        [](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == kPackEquipmentSlot;
        });
    if (equippedBait == character.activeEquipment.entries.end() ||
        equippedBait->itemId == 0 || equippedBait->serverItemId == 0 ||
        !equippedBait->normalItemIndex.has_value() ||
        *equippedBait->normalItemIndex >= normal->items.size())
    {
        return std::nullopt;
    }
    const std::size_t             slot = *equippedBait->normalItemIndex;
    const CharacterInventoryItem& item = normal->items[slot];
    if (item.itemId != equippedBait->itemId ||
        item.serverItemId != equippedBait->serverItemId || item.quantity == 0)
    {
        return std::nullopt;
    }
    const fishing::FishingBaitRule* rule =
        catalog.BaitRuleFor(item.itemId, pool.waterType, pool.id);
    const bool isBait = fishing::IsBaitItemId(item.itemId);
    const bool isLure = fishing::IsLureItemId(item.itemId);
    if (!isBait && !isLure)
    {
        return std::nullopt;
    }
    MapSession::FishingBaitSelection selection;
    selection.itemId           = item.itemId;
    selection.serverItemId     = item.serverItemId;
    selection.inventorySlot    = static_cast<std::uint16_t>(slot);
    selection.quality          = item.quality;
    selection.biteBonus        = rule != nullptr ? rule->biteBonus : 0.0;
    selection.weightMultiplier = rule != nullptr ? rule->weightMultiplier : 1.0;
    selection.lureLossChance   = isLure ? (rule != nullptr ? rule->lureLossChance : fishing::FishingBaitRule{}.lureLossChance) : 0.0;
    return selection;
}

[[nodiscard]] bool HasEquippedDolTool(
    const CharacterCore& character,
    const std::uint16_t  equipSlot,
    const std::uint32_t  minimumItemId,
    const std::uint32_t  maximumItemId)
{
    const auto equipped = std::find_if(
        character.activeEquipment.entries.begin(),
        character.activeEquipment.entries.end(),
        [equipSlot](const CharacterEquipmentEntry& entry)
        {
            return entry.equipSlot == equipSlot;
        });
    return equipped != character.activeEquipment.entries.end() &&
           equipped->serverItemId != 0 && equipped->itemId >= minimumItemId &&
           equipped->itemId <= maximumItemId;
}

[[nodiscard]] bool HasDolToolForCommand(
    const CharacterCore&  character,
    const std::uint16_t   commandId,
    const IMapLuaRuntime* runtime)
{
    constexpr std::uint16_t kMainHandSlot            = 0;
    constexpr std::int32_t  kMinerOffhandToolKind    = 6104;
    constexpr std::int32_t  kBotanistOffhandToolKind = 6106;
    if (commandId == gathering::kCommandMine || commandId == gathering::kCommandQuarry)
    {
        return HasEquippedDolTool(character, kMainHandSlot, 7010000, 7019999) &&
               (commandId != gathering::kCommandQuarry || EquippedOffhandToolKind(character, runtime) == kMinerOffhandToolKind);
    }
    if (commandId == gathering::kCommandLog || commandId == gathering::kCommandHarvest)
    {
        return HasEquippedDolTool(character, kMainHandSlot, 7020000, 7029999) &&
               (commandId != gathering::kCommandHarvest || EquippedOffhandToolKind(character, runtime) == kBotanistOffhandToolKind);
    }
    if (commandId == gathering::kCommandFish || commandId == gathering::kCommandSpearfish)
    {
        const auto mainHand = std::find_if(
            character.activeEquipment.entries.begin(), character.activeEquipment.entries.end(), [](const CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == kMainHandSlot && entry.serverItemId != 0;
            });
        const auto item   = mainHand != character.activeEquipment.entries.end() && runtime != nullptr
                                ? runtime->FindItemData(mainHand->itemId)
                                : std::nullopt;
        const bool hasRod = HasEquippedDolTool(character, kMainHandSlot, 7030000, 7039999) ||
                            (item.has_value() && item->kind == 6107);
        return hasRod && (commandId != gathering::kCommandSpearfish ||
                          EquippedOffhandToolKind(character, runtime) == 6108);
    }
    return false;
}

[[nodiscard]] bool IsPoolQuestGateOpen(
    const MapSession&                   session,
    const std::optional<std::uint32_t>& requiredQuestId,
    std::uint32_t                       minPhase)
{
    if (!session.character)
    {
        return !requiredQuestId;
    }
    return IsPoolQuestGateOpen(session.character->scenarioQuests, requiredQuestId, minPhase);
}

[[nodiscard]] std::optional<fishing::FishingPoolEntry> ChooseFishingEntry(
    const MapSession&              session,
    const FishingCatalog&          catalog,
    std::uint32_t                  poolId,
    fishing::FishingMode           mode,
    std::uint8_t                   depth,
    int                            rank,
    double                         baitWeightMultiplier,
    const fishing::FishingStats&   stats,
    const IMapLuaRuntime*          runtime,
    const std::function<double()>& draw)
{
    const double weightMultiplier =
        mode == fishing::FishingMode::Rod ? std::max(0.0, baitWeightMultiplier) : 1.0;
    std::vector<const fishing::FishingPoolEntry*> candidates;
    std::vector<double>                           weights;
    for (const fishing::FishingPoolEntry& entry : catalog.EntriesForPool(poolId))
    {
        if (entry.weight <= 0 || entry.itemId == 0 ||
            (!stats.hasCatalysts && gathering::IsCatalyst(entry.itemId)) ||
            rank < entry.minRank ||
            (mode == fishing::FishingMode::Rod && (depth < entry.minDepth || depth > entry.maxDepth)) ||
            !IsPoolQuestGateOpen(session, entry.requiredQuestId, entry.minPhase) ||
            (runtime != nullptr && !runtime->FindItemData(entry.itemId).has_value()))
        {
            continue;
        }
        candidates.push_back(&entry);
        weights.push_back(static_cast<double>(entry.weight) * weightMultiplier);
    }
    if (candidates.empty())
    {
        return std::nullopt;
    }
    // Bounty reweights like the land pool: lift low weights toward the heaviest
    // candidate and favor rarer items, on the bait-scaled weights.
    const int bonus = std::max(0, stats.rareFindBonusPercent);
    if (bonus > 0)
    {
        const double     maxWeight = *std::max_element(weights.begin(), weights.end());
        std::vector<int> rarities(candidates.size(), 0);
        if (runtime != nullptr)
        {
            for (std::size_t index = 0; index < candidates.size(); ++index)
            {
                if (const auto item = runtime->FindItemData(candidates[index]->itemId))
                {
                    rarities[index] = gathering::ItemRarityScore(item->isRare, item->sellPrice, item->equipmentLevel, item->rarity);
                }
            }
        }
        const auto [minRarity, maxRarity] = std::minmax_element(rarities.begin(), rarities.end());
        for (std::size_t index = 0; index < candidates.size(); ++index)
        {
            const double weight      = weights[index];
            const double rarityRatio = *maxRarity > *minRarity
                                           ? static_cast<double>(rarities[index] - *minRarity) /
                                                 (*maxRarity - *minRarity)
                                           : 0.0;
            weights[index]           = weight + std::ceil((maxWeight - weight) * bonus / 100.0) +
                                       std::ceil(weight * bonus / 100.0 * rarityRatio);
        }
    }
    double total = 0.0;
    for (const double weight : weights)
    {
        total += weight;
    }
    if (total <= 0.0)
    {
        return std::nullopt;
    }
    double roll = draw() * total;
    for (std::size_t index = 0; index < candidates.size(); ++index)
    {
        roll -= weights[index];
        if (roll < 0.0)
        {
            return *candidates[index];
        }
    }
    return *candidates.back();
}

[[nodiscard]] std::string ApplyDolInventoryBatchWithPersistence(
    MapSession&                         session,
    std::span<const InventoryOperation> operations,
    const std::function<void()>&        requireInventoryReload)
{
    if (operations.empty())
    {
        return {};
    }
    CharacterCore            copy = *session.character;
    InventoryOperationResult transaction =
        ApplyInventoryOperations(copy, copy.id, operations);
    if (!transaction.Succeeded())
    {
        return CraftInventoryOperationErrorCode(transaction.error);
    }
    if (session.synthesisTransaction && !session.synthesisTransaction->transaction.PreservesClaims(copy))
    {
        return "invalidOperation";
    }

    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]()
        {
            return WriteItemChangesInCurrentTransaction(copy.id, transaction.stateChanges);
        });
    if (saved.outcome != InventorySaveResult::Saved)
    {
        // A lost save reply is not a rollback; reload applies the saved rows
        // without discarding the live event's coroutine waits.
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            requireInventoryReload();
        }
        return "persistenceFailed";
    }
    ApplyAirshipInventory(*session.character, copy, 0);

    session.pendingClientSends.insert(
        session.pendingClientSends.end(),
        std::make_move_iterator(transaction.clientSends.begin()),
        std::make_move_iterator(transaction.clientSends.end()));
    return {};
}

[[nodiscard]] std::optional<InventoryOperation> MakeDolRewardOperation(
    const IMapLuaRuntime& runtime,
    std::uint32_t         itemId,
    std::uint32_t         quantity,
    std::uint16_t         quality)
{
    const std::optional<MapLuaItemEntry> data = runtime.FindItemData(itemId);
    if (!data.has_value() || itemId == 0 || quantity == 0 || quality == 0 || quality > 4)
    {
        return std::nullopt;
    }
    InventoryOperation operation;
    operation.kind        = InventoryOperationKind::AddItem;
    operation.packageId   = kCharacterItemPackageNormal;
    operation.itemId      = itemId;
    operation.quantity    = quantity;
    operation.quality     = quality;
    operation.maxStack    = data->maxStack;
    operation.isRare      = data->isRare;
    operation.isExclusive = data->isExclusive;
    if (data->durability > 0)
    {
        CharacterItemModifiers modifiers;
        modifiers.durability = data->durability;
        operation.modifiers  = modifiers;
    }
    return operation;
}

// Rolls the Ward or Truth of Seas bonus shard for one normal gather and
// inserts it into the award at `position`, so it saves with the yield and EXP.
// A shard that cannot fit beside the award is dropped and the gather still lands.
void AddDolBonusShard(
    const IMapLuaRuntime&            runtime,
    const MapSession&                session,
    std::vector<InventoryOperation>& operations,
    const std::size_t                position,
    const std::function<double()>&   draw)
{
    const auto          wardStatus = static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringWard);
    const auto          truthTier  = DolStatusTier(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringTruth));
    const std::uint32_t wardShard  = gathering::WardShardItemId(DolStatusTier(session, wardStatus));
    std::uint32_t       shardId    = 0;
    if (wardShard != 0 && HasDolStatus(session, wardStatus))
    {
        const double chance = static_cast<double>(std::min<std::uint64_t>(DolStatusMagnitude(session, wardStatus), 100U)) / 100.0;
        if (draw() < chance)
        {
            shardId = wardShard;
        }
    }
    if (shardId == 0 && truthTier == 3)
    {
        // Fire, Ice, Earth, Wind, Water, Lightning by tier order.
        shardId = gathering::WardShardItemId(1 + static_cast<int>(std::clamp(draw() * 6.0, 0.0, 5.0)));
    }
    if (shardId == 0 || !session.character.has_value() || position > operations.size())
    {
        return;
    }
    std::optional<InventoryOperation> shard = MakeDolRewardOperation(runtime, shardId, 1, 1);
    if (!shard.has_value())
    {
        return;
    }
    // Trial-apply the final order on a copy so nothing live changes if it does not fit.
    std::vector<InventoryOperation> trialOperations = operations;
    trialOperations.insert(trialOperations.begin() + static_cast<std::ptrdiff_t>(position), *shard);
    CharacterCore trial = *session.character;
    if (!ApplyInventoryOperations(trial, trial.id, trialOperations).Succeeded())
    {
        return;
    }
    operations.insert(operations.begin() + static_cast<std::ptrdiff_t>(position), std::move(*shard));
}

[[nodiscard]] std::string_view LandBeginFailureText(std::string_view reason)
{
    if (reason == "persistenceFailed")
    {
        return "You cannot gather until your belongings have been saved. Please try again shortly.";
    }
    if (reason == "invalidArguments")
    {
        return "You cannot gather right now. Please try again.";
    }
    if (reason == "sessionLimit")
    {
        return "You cannot begin gathering right now. Please try again shortly.";
    }
    if (reason == "invalidSession")
    {
        return "You cannot gather at this location right now.";
    }
    if (reason == "wrongClass")
    {
        return "You must change to the appropriate gathering class to gather here.";
    }
    if (reason == "missingTool")
    {
        return "You must equip the appropriate gathering tool.";
    }
    if (reason == "missingOffhand")
    {
        return "You must equip the appropriate offhand gathering tool.";
    }
    if (reason == "rankTooLow")
    {
        return "Your gathering rank is too low to gather here.";
    }
    if (reason == "invalidPool")
    {
        return "You cannot obtain any items here right now.";
    }
    if (reason == "alreadyActive")
    {
        return "You are already gathering.";
    }
    if (reason == "pointReserved")
    {
        return "You cannot gather at this point right now.";
    }
    if (reason == "sourceMismatch")
    {
        return "You cannot begin gathering at the selected point. Please select it again.";
    }
    if (reason == "invalidPoint")
    {
        return "You cannot gather at that point right now.";
    }
    return "You cannot gather right now.";
}

[[nodiscard]] lua::LuaHandleValue MakeLandBeginResult(
    bool          terminal,
    std::uint64_t sessionId,
    std::uint64_t stepToken,
    int           messageId,
    int           grade,
    int           nodeHp,
    std::string   error = {})
{
    std::map<std::string, lua::LuaHandleValue> fields{
        { "terminal", terminal },
        { "sessionId", static_cast<double>(sessionId) },
        { "stepToken", static_cast<double>(stepToken) },
        { "messageId", static_cast<double>(messageId) },
        { "grade", static_cast<double>(grade) },
        { "nodeHp", static_cast<double>(nodeHp) },
    };
    if (!error.empty())
    {
        fields.emplace("failureText", std::string(LandBeginFailureText(error)));
        fields.emplace("error", std::move(error));
    }
    return lua::LuaHandleValue::Table(std::move(fields));
}

[[nodiscard]] lua::LuaHandleValue MakeLandAdvanceResult(
    const gathering::LandStepResult& result,
    std::string                      error       = {},
    int                              missMessage = gathering::kMsgMiss)
{
    const std::uint64_t                        stepToken = result.nextToken.has_value()
                                                               ? result.nextToken->sequence
                                                               : result.consumedToken.sequence;
    std::map<std::string, lua::LuaHandleValue> fields{
        { "terminal", result.terminal || !error.empty() },
        { "stepToken", static_cast<double>(stepToken) },
        { "depleted", result.depleted },
        { "completedAttempt", result.completedAttempt },
        { "attemptsRemaining", static_cast<double>(result.attemptsRemaining) },
        { "nodeHp", static_cast<double>(result.nodeHp) },
        { "itemId", static_cast<double>(result.itemId) },
        { "quality", static_cast<double>(result.quality) },
        { "quantity", static_cast<double>(result.quantity) },
        { "messageId", static_cast<double>(result.itemId != 0 ? gathering::kMsgSuccess : result.depleted       ? gathering::kMsgDepleted
                                                                                     : result.completedAttempt ? missMessage
                                                                                                               : 0) },
    };
    if (!error.empty())
    {
        fields.emplace("error", std::move(error));
    }
    return lua::LuaHandleValue::Table(std::move(fields));
}

[[nodiscard]] std::string_view FishingFailureText(std::string_view reason)
{
    if (reason == "wrongClass" || reason == "invalidState")
    {
        return "The player is not in a valid Fisher state.";
    }
    if (reason == "missingRod")
    {
        return "A fishing rod is not equipped.";
    }
    if (reason == "missingOffhand")
    {
        return "A Fisher spearfishing offhand is not equipped.";
    }
    if (reason == "missingEquippedBait")
    {
        return "No fishing bait or lure is equipped.";
    }
    if (reason == "staleBait")
    {
        return "The equipped bait changed or ran out.";
    }
    if (reason == "invalidArea")
    {
        return "No fishing area or item pool is configured for this source.";
    }
    if (reason == "unsupportedCommand")
    {
        return "Unsupported fishing command.";
    }
    if (reason == "unknownReward")
    {
        return "The selected fishing item is invalid.";
    }
    if (reason == "removeActorFailed")
    {
        return "The fishing source could not be completed. Please try again.";
    }
    if (reason == "rankTooLow")
    {
        return "Fisher rank is too low for this source.";
    }
    if (reason == "emptyPool" || reason == "noMatchingFish")
    {
        return "No fish matches this depth and rank.";
    }
    if (reason == "catalogUnavailable")
    {
        return "Fishing data is unavailable.";
    }
    if (reason == "sourceMismatch")
    {
        return "The fishing source is invalid or out of range.";
    }
    if (reason == "sourceOrStateChanged")
    {
        return "The fishing source, equipment, or player state changed.";
    }
    if (reason == "alreadyActive")
    {
        return "A fishing session is already active.";
    }
    if (reason == "pointReserved")
    {
        return "This fishing source is already in use.";
    }
    if (reason == "invalidAction" || reason == "invalidArguments")
    {
        return "The fishing action is invalid.";
    }
    if (reason == "expired" || reason == "invalidSession" || reason == "terminal" ||
        reason == "invalidToken" || reason == "staleToken" || reason == "sessionLimit")
    {
        return "The fishing session is no longer active. Please cast again.";
    }
    if (reason == "inventoryFull")
    {
        return "There is no inventory space for the catch.";
    }
    if (reason == "cancelled")
    {
        return "Fishing ceased.";
    }
    return "The fishing action could not be saved. Please try again.";
}

[[nodiscard]] lua::LuaHandleValue MakeFishingResult(
    bool          terminal,
    std::uint64_t stepToken,
    bool          depleted,
    std::uint32_t itemId,
    int           quality,
    int           quantity,
    int           messageId,
    int           hp,
    bool          canWait,
    bool          canJig,
    std::string   error     = {},
    std::uint64_t sessionId = 0,
    int           grade     = 1)
{
    std::map<std::string, lua::LuaHandleValue> fields{
        { "terminal", terminal },
        { "sessionId", static_cast<double>(sessionId) },
        { "stepToken", static_cast<double>(stepToken) },
        { "grade", static_cast<double>(grade) },
        { "depleted", depleted },
        { "itemId", static_cast<double>(itemId) },
        { "quality", static_cast<double>(quality) },
        { "quantity", static_cast<double>(quantity) },
        { "messageId", static_cast<double>(messageId) },
        { "hp", static_cast<double>(hp) },
        { "canWait", canWait },
        { "canJig", canJig },
    };
    if (!error.empty())
    {
        fields.emplace("failureText", std::string(FishingFailureText(error)));
        fields.emplace("error", std::move(error));
    }
    return lua::LuaHandleValue::Table(std::move(fields));
}

// Joining the Spirit advances once after a saved land or fishing catalyst award. xivl-client-data:manifests/tables.json
// xtx_journalxtxWil.csv row 446 sends the player back to report after obtaining a catalyst.
void RecordJoiningTheSpiritCatalyst(MapSession& session)
{
    constexpr std::uint32_t kQuestId = 110813;
    if (!session.character)
    {
        return;
    }
    auto& character = *session.character;
    auto  quest     = std::find_if(character.scenarioQuests.begin(), character.scenarioQuests.end(), [](const auto& row)
                                   {
                                  return row.questId == kQuestId && row.currentPhase == 0;
                                   });
    if (quest == character.scenarioQuests.end())
    {
        return;
    }
    const std::string progName   = BuildQuestProgVarName(kQuestId);
    const auto        markerName = BuildQuestTransitionMarkerName(kQuestId, "catalyst:award");
    const auto        now        = CurrentSecondsUtc();
    if (!markerName || std::any_of(character.vars.begin(), character.vars.end(), [&](const auto& var)
                                   {
                                       return (var.name == progName || var.name == *markerName) && var.value != 0 &&
                                              (var.expiry == 0 || var.expiry > now);
                                   }))
    {
        return;
    }
    CharacterScenarioQuest copy = *quest;
    copy.currentPhase           = 1;
    auto       journal          = BuildQuestJournalUpdatePacket(character.id, copy.slot, copy.PackedQuestId());
    const auto params           = EncodeQuestCompletionDataParams(kQuestMessageCompletionDataTextId, kQuestId);
    auto       complete         = params ? protocol::map::BuildUserDataPacket(character.id, *params) : std::nullopt;
    if (!journal || !complete)
    {
        return;
    }
    if (!SaveQuestTransition(character.id, copy, progName, 1, *markerName).Succeeded())
    {
        // A failed receipt never rewinds the saved award or step.
        ShowWarningFmt("Joining the Spirit catalyst receipt failed: character={}", character.id);
        return;
    }
    *quest = copy;
    UpsertCharacterVar(character, progName, 1);
    UpsertCharacterVar(character, *markerName, 1);
    if (auto active = session.activeQuests.find(kQuestId); active != session.activeQuests.end())
    {
        active->second.sequence = 1;
    }
    session.pendingClientSends.push_back(std::move(*journal));
    session.pendingClientSends.push_back(std::move(*complete));
    session.pendingQuestEnpcRefresh      = true;
    session.pendingActorSpawnHookRefresh = true;
}

} // namespace runtime_detail

using runtime_detail::AddDolBonusShard;
using runtime_detail::ApplyDolInventoryBatchWithPersistence;
using runtime_detail::ChooseFishingEntry;
using runtime_detail::DolExperienceAward;
using runtime_detail::DolFlag;
using runtime_detail::DolNumber;
using runtime_detail::DolRandomInt;
using runtime_detail::DolString;
using runtime_detail::FindDolPointForActor;
using runtime_detail::FishingJigMessageId;
using runtime_detail::HasDolToolForCommand;
using runtime_detail::IsDolGatheringPointDepleted;
using runtime_detail::IsDolReadyOwner;
using runtime_detail::IsFishingEnabled;
using runtime_detail::IsPlaceDrivenOwner;
using runtime_detail::IsPoolQuestGateOpen;
using runtime_detail::kFishingCancelInput;
using runtime_detail::kFishingDepthInput;
using runtime_detail::kFishingJigInput;
using runtime_detail::LandBeginFailureText;
using runtime_detail::MakeDolRewardOperation;
using runtime_detail::MakeFishingAreaHint;
using runtime_detail::MakeFishingResult;
using runtime_detail::MakeFishingStats;
using runtime_detail::MakeGatheringPointHint;
using runtime_detail::MakeLandAdvanceResult;
using runtime_detail::MakeLandBeginResult;
using runtime_detail::MakeLandGatheringStats;
using runtime_detail::NextDolSessionId;
using runtime_detail::RecordJoiningTheSpiritCatalyst;
using runtime_detail::SelectFishingAreaAndPool;
using runtime_detail::SelectFishingBait;

[[nodiscard]] MapLuaDolMethodHandler MakeDolMethodHandler(
    IMapLuaRuntime*                                  runtime,
    MapSession&                                      session,
    std::uint32_t                                    eventOwner,
    std::function<std::string(
        std::span<const InventoryOperation>,
        DolExperience,
        std::uint32_t,
        gathering::StepToken)>                       saveAward              = {},
    std::function<void()>                            requireInventoryReload = {},
    std::function<bool()>                            refuseTransaction      = {},
    std::function<bool(std::uint64_t)>               completeNode           = {},
    std::function<bool(std::string_view, int, bool)> revealTruth            = {},
    std::function<double()>                          draw,
    std::function<double()>                          targetDraw)
{
    if (runtime == nullptr)
    {
        return {};
    }
    return [runtime, &session, eventOwner, saveAward = std::move(saveAward), requireInventoryReload = std::move(requireInventoryReload), refuseTransaction = std::move(refuseTransaction), completeNode = std::move(completeNode), revealTruth = std::move(revealTruth), draw = std::move(draw), targetDraw = std::move(targetDraw)](
               std::uint32_t                        actorId,
               std::string_view                     method,
               std::span<const lua::LuaHandleValue> arguments)
               -> std::optional<lua::LuaHandleValue>
    {
        if (!session.character.has_value() || actorId != session.character->id)
        {
            return std::nullopt;
        }
        CharacterCore& character = *session.character;
        const auto     boolValue = [](bool value) -> lua::LuaHandleValue
        {
            return lua::LuaHandleValue(value);
        };
        const auto errorName = [](gathering::StepError error) -> std::string
        {
            switch (error)
            {
                case gathering::StepError::None:
                    return {};
                case gathering::StepError::InvalidToken:
                    return "invalidToken";
                case gathering::StepError::ActorMismatch:
                    return "sourceMismatch";
                case gathering::StepError::StaleToken:
                    return "staleToken";
                case gathering::StepError::Expired:
                    return "expired";
                case gathering::StepError::Terminal:
                    return "terminal";
                case gathering::StepError::InvalidAction:
                    return "invalidAction";
            }
            return "invalidAction";
        };
        const auto pointCommandSupported = [](std::uint16_t commandId)
        {
            return commandId == gathering::kCommandMine ||
                   commandId == gathering::kCommandLog ||
                   commandId == gathering::kCommandQuarry ||
                   commandId == gathering::kCommandHarvest;
        };
        const auto fishingCommandSupported = [](std::uint16_t commandId)
        {
            return commandId == gathering::kCommandFish ||
                   commandId == gathering::kCommandSpearfish;
        };
        const auto gatherArea = [&session]() -> const MapContentAreaState*
        {
            if (session.guildleveParticipationView)
            {
                return session.guildleveParticipationView();
            }
            for (const auto& area : session.contentAreas)
            {
                if (!area.isFinished && area.guildleveId != 0 && session.character &&
                    CharacterInContentScope(session, area))
                {
                    return &area;
                }
            }
            return nullptr;
        };
        const auto reservePoint = [&session, &gatherArea](std::uint32_t actorId)
        {
            const auto* area = gatherArea();
            if (!area)
            {
                return true;
            }
            const auto [held, inserted] = area->guildleveGatherReservations.try_emplace(actorId, session.ActorId());
            return inserted || held->second == session.ActorId();
        };
        const auto releasePoint = [&session, &gatherArea](std::uint32_t actorId)
        {
            if (const auto* area = gatherArea())
            {
                const auto held = area->guildleveGatherReservations.find(actorId);
                if (held != area->guildleveGatherReservations.end() && held->second == session.ActorId())
                {
                    area->guildleveGatherReservations.erase(held);
                }
            }
        };
        const auto resetLand = [&session, &releasePoint]()
        {
            if (session.activeLandGatheringSession)
            {
                releasePoint(session.activeLandGatheringSession->SourceActorId());
            }
            session.activeLandGatheringSession.reset();
            session.activeLandGatheringStartPosition.reset();
        };
        const auto resetFishing = [&session, &releasePoint]()
        {
            if (session.activeFishingSession)
            {
                releasePoint(session.activeFishingSession->SourceActorId());
            }
            session.activeFishingSession.reset();
            session.activeFishingPoolId  = 0;
            session.activeFishingPointId = 0;
            session.activeFishingAreaId  = 0;
            session.activeFishingZoneId  = 0;
            session.activeFishingMode    = fishing::FishingMode::Rod;
            session.activeFishingDepth   = 5;
            session.activeFishingBait.reset();
        };
        const auto newSessionId = [&session]()
        {
            return NextDolSessionId(session);
        };
        const auto refuseFishing = [&](std::string_view reason, std::uint64_t token = 0)
        {
            ShowInfoFmt("fishing refused player={} owner={} method={} reason={}", character.id, eventOwner, method, reason);
            return MakeFishingResult(true, token, false, 0, 1, 0, 0, 0, false, false, std::string(reason));
        };
        const auto depletePoint = [runtime, &session, eventOwner](
                                      const std::uint32_t                zoneId,
                                      const std::uint32_t                pointId,
                                      const std::uint32_t                actorId,
                                      const std::uint32_t                actorClassId,
                                      std::optional<protocol::SubPacket> removePacket,
                                      std::uint64_t                      dolSessionId)
        {
            bool privateSource = std::any_of(session.guildleveGatherSources.begin(), session.guildleveGatherSources.end(), [actorId](const auto& actor)
                                             {
                                                 return actor.actorId == actorId;
                                             });
            for (const auto& area : session.contentAreas)
            {
                if (!area.isFinished && session.character && CharacterInContentScope(session, area))
                {
                    privateSource = std::any_of(area.spawnedActors.begin(), area.spawnedActors.end(), [actorId](const auto& actor)
                                                {
                                                    return actor.actorId == actorId && actor.guildleveGatherSource.has_value();
                                                });
                }
            }
            if (privateSource)
            {
                const bool streamed = IsActorStreamed(session, actorId);
                if (streamed && removePacket && session.character &&
                    !AppendGatheringActorMarkerClear(session.pendingClientSends, session.character->id, actorId, actorClassId))
                {
                    return;
                }
                std::erase(session.streamedActorIds, actorId);
                std::erase(session.streamedTruthGatheringActorIds, actorId);
                if (streamed && removePacket)
                {
                    session.pendingClientSends.push_back(std::move(*removePacket));
                }
                return;
            }
            const auto                       catalog = runtime->GetGatheringCatalog();
            const auto                       point   = catalog ? catalog->PointById(pointId) : nullptr;
            std::vector<protocol::SubPacket> markerClears;
            if (point && (point->hidden || point->requiresTruth) && session.character && IsActorStreamed(session, actorId) && removePacket &&
                !AppendGatheringActorMarkerClear(markerClears, session.character->id, actorId, point->actorClassId))
            {
                return;
            }
            if (point && catalog->Policy() && (point->hidden || point->requiresTruth))
            {
                if (session.character)
                {
                    session.truthGatheringNodes.Deplete(session.character->id, zoneId, pointId, *catalog->Policy());
                }
            }
            else
            {
                if (!IsDolGatheringPointDepleted(session, zoneId, pointId))
                {
                    session.depletedGatheringPoints.push_back({ zoneId, pointId });
                }
                if (session.character)
                {
                    session.normalGatheringNodes.Remove(session.character->id, zoneId, pointId);
                }
            }
            const bool secondaryTruth = point && (point->hidden || point->requiresTruth) &&
                                        gathering::IsSecondaryCommand(point->commandId);
            if (point && catalog->Policy() && ((!point->hidden && !point->requiresTruth) || secondaryTruth))
            {
                // The reveal is spent now. Keep the normal stream record pinned until the
                // offhand action stows, rather than letting reveal expiry remove its target.
                if (secondaryTruth)
                {
                    std::erase(session.streamedTruthGatheringActorIds, actorId);
                }
                if (std::none_of(session.pendingGatheringNodeCompletions.begin(), session.pendingGatheringNodeCompletions.end(), [dolSessionId](const auto& pending)
                                 {
                                     return pending.sessionId == dolSessionId;
                                 }))
                {
                    session.pendingGatheringNodeCompletions.push_back({ dolSessionId, zoneId, pointId, actorId, eventOwner, std::move(removePacket) });
                }
                return;
            }
            const bool wasStreamed = IsActorStreamed(session, actorId);
            std::erase(session.streamedActorIds, actorId);
            std::erase(session.streamedTruthGatheringActorIds, actorId);
            if (wasStreamed && removePacket.has_value())
            {
                session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(markerClears.begin()), std::make_move_iterator(markerClears.end()));
                session.pendingClientSends.push_back(std::move(*removePacket));
            }
        };

        if (method == "setPendingLandGatheringSource")
        {
            const auto refuse = [&](std::string_view reason)
            {
                ShowInfoFmt("gathering begin refused player={} owner={} reason={}", character.id, eventOwner, reason);
                if (auto detail = protocol::map::BuildSendMessagePacket(
                        character.id, protocol::map::kMessageTypeSystemError, "", LandBeginFailureText(reason)))
                {
                    session.pendingClientSends.push_back(std::move(*detail));
                }
                return boolValue(false);
            };
            ShowInfoFmt(
                "diag DOL pending land owner={} player={} arguments={} placeDrivenOwner={}",
                eventOwner,
                character.id,
                arguments.size(),
                IsPlaceDrivenOwner(eventOwner));
            DebugEventsFmt(
                "trace-dol-handoff kind=land owner={} player={} argumentCount={} placeDrivenOwner={}",
                eventOwner,
                character.id,
                arguments.size(),
                IsPlaceDrivenOwner(eventOwner));
            if (arguments.size() != 2)
            {
                return refuse("invalidArguments");
            }
            const auto source  = DolUnsigned<std::uint32_t>(arguments[0]);
            const auto command = DolUnsigned<std::uint16_t>(arguments[1]);
            if (!source.has_value() || !command.has_value() || *source == character.id ||
                (!IsPlaceDrivenOwner(eventOwner) && eventOwner != *source) ||
                !pointCommandSupported(*command))
            {
                return refuse("sourceMismatch");
            }
            const gathering::GatheringPoint* point =
                FindDolPointForActor(*runtime, session, *source, *command);
            if (point == nullptr)
            {
                return refuse("invalidPoint");
            }
            session.pendingLandGatheringSource = MapSession::PendingGatheringSource{
                *source, *command
            };
            session.pendingFishingSource.reset();
            resetLand();
            resetFishing();
            return boolValue(true);
        }

        if (method == "setPendingFishingSource")
        {
            const auto refusePending = [&](std::string_view reason)
            {
                ShowInfoFmt("fishing handoff refused player={} owner={} reason={}", character.id, eventOwner, reason);
                return boolValue(false);
            };
            ShowInfoFmt(
                "diag DOL pending fishing owner={} player={} arguments={} placeDrivenOwner={}",
                eventOwner,
                character.id,
                arguments.size(),
                IsPlaceDrivenOwner(eventOwner));
            DebugEventsFmt(
                "trace-dol-handoff kind=fishing owner={} player={} argumentCount={} placeDrivenOwner={}",
                eventOwner,
                character.id,
                arguments.size(),
                IsPlaceDrivenOwner(eventOwner));
            if (arguments.size() != 2)
            {
                return refusePending("invalidArguments");
            }
            const auto source  = DolUnsigned<std::uint32_t>(arguments[0]);
            const auto command = DolUnsigned<std::uint16_t>(arguments[1]);
            if (!source.has_value() || !command.has_value() ||
                (!IsPlaceDrivenOwner(eventOwner) &&
                 (eventOwner != *source || *source == character.id)) ||
                !fishingCommandSupported(*command) ||
                (*source == character.id && *command != gathering::kCommandFish))
            {
                return refusePending("sourceMismatch");
            }
            if (*source != character.id)
            {
                const gathering::GatheringPoint* point =
                    FindDolPointForActor(*runtime, session, *source, *command);
                if (point == nullptr || point->classId != gathering::kClassFisher)
                {
                    return refusePending("invalidPoint");
                }
            }
            else if (character.EffectiveZoneId() == 0)
            {
                return refusePending("invalidZone");
            }
            session.pendingFishingSource = MapSession::PendingGatheringSource{
                *source, *command
            };
            session.pendingLandGatheringSource.reset();
            resetLand();
            resetFishing();
            return boolValue(true);
        }

        if (method == "findNearestGatheringPoint")
        {
            const std::string searchType = arguments.empty()
                                               ? std::string()
                                               : DolString(arguments[0]).value_or(std::string());
            const int         maxGrade   = arguments.size() < 2
                                               ? 10
                                               : static_cast<int>(DolUnsigned<std::uint8_t>(arguments[1]).value_or(10));
            const bool        truthOnly  = arguments.size() > 4 && DolFlag(arguments[4]);
            if (truthOnly && (!(arguments.size() > 2 && DolFlag(arguments[2])) ||
                              !(arguments.size() > 3 && DolFlag(arguments[3])) || !revealTruth ||
                              (refuseTransaction && refuseTransaction()) ||
                              !revealTruth(searchType, maxGrade, arguments.size() > 5 && DolFlag(arguments[5]))))
            {
                return lua::LuaHandleValue();
            }
            return MakeGatheringPointHint(
                *runtime, session, searchType, maxGrade, arguments.size() > 2 && DolFlag(arguments[2]), arguments.size() > 3 && DolFlag(arguments[3]), arguments.size() > 4 && DolFlag(arguments[4]), arguments.size() > 5 && DolFlag(arguments[5]), false);
        }

        if (method == "showGatheringPointHint")
        {
            const std::string searchType = arguments.empty()
                                               ? std::string()
                                               : DolString(arguments[0]).value_or(std::string());
            const int         maxGrade   = arguments.size() < 2
                                               ? 10
                                               : static_cast<int>(DolUnsigned<std::uint8_t>(arguments[1]).value_or(10));
            const bool        truthOnly  = arguments.size() > 4 && DolFlag(arguments[4]);
            if (truthOnly && (!(arguments.size() > 2 && DolFlag(arguments[2])) ||
                              !(arguments.size() > 3 && DolFlag(arguments[3])) || !revealTruth ||
                              (refuseTransaction && refuseTransaction()) ||
                              !revealTruth(searchType, maxGrade, arguments.size() > 5 && DolFlag(arguments[5]))))
            {
                return lua::LuaHandleValue::Table({ { "found", 0.0 } });
            }
            return MakeGatheringPointHint(
                *runtime, session, searchType, maxGrade, arguments.size() > 2 && DolFlag(arguments[2]), arguments.size() > 3 && DolFlag(arguments[3]), arguments.size() > 4 && DolFlag(arguments[4]), arguments.size() > 5 && DolFlag(arguments[5]), true);
        }

        if (method == "showFishingAreaHint")
        {
            const int  maxGrade   = arguments.size() < 2
                                        ? 10
                                        : static_cast<int>(DolUnsigned<std::uint8_t>(arguments[1]).value_or(10));
            const bool exactGrade = arguments.size() > 2 && DolFlag(arguments[2]);
            return MakeFishingAreaHint(*runtime, session, maxGrade, exactGrade);
        }

        // xivl-captures:derived/payload_samples.json samples.s2c 0x0169 40302 and 40303, 0x0168 25049
        if (method == "sendGatheredItemLines")
        {
            if (arguments.size() != 4)
            {
                return boolValue(false);
            }
            const auto textId   = DolUnsigned<std::uint16_t>(arguments[0]);
            const auto itemId   = DolUnsigned<std::uint32_t>(arguments[1]);
            const auto quantity = DolUnsigned<std::uint32_t>(arguments[2]);
            const auto quality  = DolUnsigned<std::uint8_t>(arguments[3]);
            if (!textId || !itemId || !quantity || !quality)
            {
                return boolValue(false);
            }
            // INFERRED: the trailing integer equalled the item quality in every captured sample.
            std::vector<std::uint8_t> obtained;
            protocol::game::support::AppendLuaActor(obtained, character.id);
            protocol::game::support::AppendLuaItem(obtained, *itemId, *quantity, *quality);
            protocol::game::support::AppendLuaInt32(obtained, *quality);
            protocol::game::support::AppendLuaEnd(obtained);
            std::vector<std::uint8_t> item;
            protocol::game::support::AppendLuaItem(item, *itemId, *quantity, *quality);
            protocol::game::support::AppendLuaEnd(item);
            const auto send = [&session](std::uint16_t line, std::uint8_t log, std::span<const std::uint8_t> params)
            {
                if (auto packet = protocol::map::BuildGameMessageWithoutActorPacket(kWorldMasterActorId, kWorldMasterActorId, line, log, params))
                {
                    session.pendingClientSends.push_back(std::move(*packet));
                }
            };
            constexpr std::uint8_t  kMessageTypeGathering = 72;
            constexpr std::uint16_t kObtainGatheredItem   = 25049;
            send(*textId, kMessageTypeGathering, obtained);
            send(kObtainGatheredItem, static_cast<std::uint8_t>(protocol::map::kMessageTypeSystem), item);
            return boolValue(true);
        }

        if (method == "isFishingEnabled")
        {
            return boolValue(IsFishingEnabled(character, runtime));
        }

        if (method == "beginLandGatheringSession")
        {
            const auto refuse = [&](std::string_view reason, int grade = 1)
            {
                ShowInfoFmt("gathering begin refused player={} owner={} reason={}", character.id, eventOwner, reason);
                return MakeLandBeginResult(true, 0, 0, 0, grade, 0, std::string(reason));
            };
            if ((refuseTransaction && refuseTransaction()) || !AirshipInventoryReady(session))
            {
                return refuse("persistenceFailed");
            }
            if (arguments.size() != 2)
            {
                return refuse("invalidArguments");
            }
            const auto command       = DolUnsigned<std::uint16_t>(arguments[0]);
            const auto checkedSource = DolUnsigned<std::uint32_t>(arguments[1]);
            if (!command.has_value() || !checkedSource.has_value() ||
                !pointCommandSupported(*command) ||
                !IsDolReadyOwner(eventOwner, *command) ||
                !session.pendingLandGatheringSource.has_value())
            {
                return refuse("sourceMismatch");
            }
            const MapSession::PendingGatheringSource pending =
                *session.pendingLandGatheringSource;
            // A replaced handoff belongs to the newer minigame, not this event's target.
            if (pending.commandId != *command || pending.actorId != *checkedSource)
            {
                return refuse("sourceMismatch");
            }
            session.pendingLandGatheringSource.reset();
            if (session.activeLandGatheringSession && !session.activeLandGatheringSession->IsTerminal())
            {
                return refuse("alreadyActive");
            }
            const gathering::GatheringPoint* point =
                FindDolPointForActor(*runtime, session, pending.actorId, *command);
            const auto catalog = runtime->GetGatheringCatalog();
            if (point == nullptr || catalog == nullptr)
            {
                return refuse("invalidPoint");
            }
            if (character.parameters.mainSkill != point->classId)
            {
                return refuse("wrongClass", point->grade);
            }
            const std::uint16_t                                      level = character.classLevels
                                                                                 .GetLevelForClassId(point->classId)
                                                                                 .value_or(0);
            const gathering::LandGatheringPool*                      pool  = catalog->PoolById(point->itemPoolId);
            const std::span<const gathering::LandGatheringPoolEntry> entries =
                pool == nullptr ? std::span<const gathering::LandGatheringPoolEntry>{}
                                : catalog->EntriesForPool(pool->id);
            const bool hasRankEligibleEntry = std::any_of(
                entries.begin(), entries.end(), [&runtime](const gathering::LandGatheringPoolEntry& entry)
                {
                    return entry.itemId != 0 &&
                           runtime->FindItemData(entry.itemId).has_value();
                });
            if (!HasDolToolForCommand(character, *command, runtime))
            {
                const auto primaryCommand = *command == gathering::kCommandQuarry ? gathering::kCommandMine : gathering::kCommandLog;
                if (gathering::IsSecondaryCommand(*command) && HasDolToolForCommand(character, primaryCommand, runtime))
                {
                    return refuse("missingOffhand", point->grade);
                }
                return refuse("missingTool", point->grade);
            }
            if (session.Hp() == 0)
            {
                return refuse("invalidState", point->grade);
            }
            if (pool == nullptr ||
                pool->placeId != point->placeId || pool->actionCommand != *command ||
                gathering::NormalizeGatheringType(pool->gatheringType) !=
                    gathering::NormalizeGatheringType(point->gatheringType) ||
                !hasRankEligibleEntry)
            {
                return refuse("invalidPool", point->grade);
            }
            if (level == 0 || level < point->minLevel || level < pool->minLevel)
            {
                return refuse("rankTooLow", point->grade);
            }
            const std::uint64_t sessionId = newSessionId();
            if (sessionId == 0)
            {
                return refuse("sessionLimit", point->grade);
            }
            const gathering::LandGatheringStats stats =
                MakeLandGatheringStats(session, point->classId);
            // A leve's private copy holds one attempt and keeps no count.
            int secondaryAttempts = gathering::kSecondaryGatheringAttempts;
            if (FindOwnedGatherSource(session, pending.actorId) != nullptr)
            {
                secondaryAttempts = 1;
            }
            else
            {
                for (const auto& worked : session.secondaryGatheringAttempts)
                {
                    if (worked.zoneId == point->zoneId && worked.pointId == point->id)
                    {
                        secondaryAttempts = worked.remaining;
                    }
                }
            }
            auto started = gathering::LandGatheringSession::Begin(
                sessionId,
                character.id,
                *point,
                *pool,
                pending.actorId,
                stats,
                gathering::SessionClock::now(),
                secondaryAttempts);
            if (!started.has_value())
            {
                return refuse("invalidSession", point->grade);
            }
            resetFishing();
            if (!reservePoint(pending.actorId))
            {
                return refuse("pointReserved", point->grade);
            }
            session.activeLandGatheringSession       = std::move(*started);
            session.activeLandGatheringStartPosition = character.position;
            const gathering::StepToken token         = session.activeLandGatheringSession->CurrentToken();
            const int                  message       = gathering::IsSecondaryCommand(*command)
                                                           ? gathering::kMsgSecondaryOpen
                                                           : gathering::kMsgOpen;
            return MakeLandBeginResult(
                false, sessionId, token.sequence, message, point->grade, session.activeLandGatheringSession->NodeHp());
        }

        if (method == "advanceLandGatheringSession")
        {
            if ((refuseTransaction && refuseTransaction()) || !AirshipInventoryReady(session))
            {
                return MakeLandAdvanceResult({}, "persistenceFailed");
            }
            if ((arguments.size() != 4 && arguments.size() != 5) || !session.activeLandGatheringSession.has_value())
            {
                return MakeLandAdvanceResult({}, "invalidSession");
            }
            const auto                          sessionId    = DolUnsigned<std::uint64_t>(arguments[0]);
            const auto                          actionId     = DolUnsigned<std::uint16_t>(arguments[1]);
            const auto                          gauge        = DolNumber(arguments[2]);
            const auto                          stepSequence = DolUnsigned<std::uint64_t>(arguments[3]);
            const auto                          strikeGauge  = arguments.size() == 5 ? DolNumber(arguments[4]) : std::nullopt;
            gathering::LandGatheringSession&    active       = *session.activeLandGatheringSession;
            const gathering::GatheringPoint&    point        = active.Point();
            const gathering::LandGatheringPool* pool         = nullptr;
            const auto                          catalog      = runtime->GetGatheringCatalog();
            if (catalog != nullptr)
            {
                pool = catalog->PoolById(active.PoolId());
            }
            if (!sessionId.has_value() || !actionId.has_value() || !gauge.has_value() ||
                !stepSequence.has_value() || *sessionId != active.SessionId() ||
                !IsDolReadyOwner(eventOwner, static_cast<std::uint16_t>(point.commandId)) ||
                pool == nullptr ||
                (point.commandId == gathering::kCommandMine && !strikeGauge.has_value()))
            {
                resetLand();
                return MakeLandAdvanceResult({}, "invalidSession");
            }
            const bool          secondary = gathering::IsSecondaryCommand(point.commandId);
            const std::uint16_t expectedAction =
                point.commandId == gathering::kCommandMine ? 22703 : point.commandId == gathering::kCommandLog ? 22705
                                                                                                               : static_cast<std::uint16_t>(point.commandId);
            if (*actionId != expectedAction)
            {
                resetLand();
                return MakeLandAdvanceResult({}, "invalidAction");
            }

            const gathering::LandGatheringStats stats =
                MakeLandGatheringStats(session, point.classId);
            const CharacterPosition          currentPosition  = character.position;
            const bool                       withinStartLeash = session.activeLandGatheringStartPosition.has_value() &&
                                                                std::isfinite(currentPosition.x) && std::isfinite(currentPosition.z) &&
                                                                std::isfinite(session.activeLandGatheringStartPosition->x) &&
                                                                std::isfinite(session.activeLandGatheringStartPosition->z) &&
                                                                std::pow(currentPosition.x - session.activeLandGatheringStartPosition->x, 2.0) +
                                                                        std::pow(currentPosition.z - session.activeLandGatheringStartPosition->z, 2.0) <=
                                                                    36.0;
            const gathering::GatheringPoint* currentPoint     = FindDolPointForActor(
                *runtime, session, active.SourceActorId(), static_cast<std::uint16_t>(point.commandId));
            if (character.parameters.mainSkill != point.classId ||
                character.classLevels.GetLevelForClassId(point.classId).value_or(0) < point.minLevel ||
                !HasDolToolForCommand(character, static_cast<std::uint16_t>(point.commandId), runtime) ||
                session.Hp() == 0 || !withinStartLeash || currentPoint == nullptr ||
                currentPoint->id != point.id)
            {
                resetLand();
                return MakeLandAdvanceResult({}, "sourceOrStateChanged");
            }
            const std::span<const gathering::LandGatheringPoolEntry> poolEntries =
                catalog->EntriesForPool(pool->id);
            const bool                                     catalysts = HasDolStatus(session, static_cast<std::uint32_t>(bahamut::StatusEffect::FingerprintsOfTheGods));
            std::vector<gathering::LandGatheringPoolEntry> entries;
            std::copy_if(
                poolEntries.begin(), poolEntries.end(), std::back_inserter(entries), [&session, catalysts](const gathering::LandGatheringPoolEntry& entry)
                {
                    return (catalysts || !gathering::IsCatalyst(entry.itemId)) && IsPoolQuestGateOpen(session, entry.requiredQuestId, entry.minPhase);
                });
            double     chance         = secondary
                                            ? gathering::SecondarySuccessChance(stats, point.grade)
                                            : gathering::MainHandSuccessChance(stats, point.grade);
            const bool logging        = point.commandId == gathering::kCommandLog;
            int        missMessage    = gathering::kMsgMiss;
            bool       missingReading = false;
            if (!secondary)
            {
                double gaugeScore        = 0.0;
                double averageGaugeScore = 50.0;
                if (logging)
                {
                    // The target holds for the whole swing so the hot and cold lines can guide it.
                    std::optional<gathering::LogSwing>& swing = active.Swing();
                    if (!swing)
                    {
                        swing = gathering::LogSwing{ gathering::LoggingTargetAngle(targetDraw()), std::nullopt };
                    }
                    std::optional<double> distance;
                    if (strikeGauge)
                    {
                        distance   = std::abs(*strikeGauge - swing->targetAngle);
                        gaugeScore = gathering::LoggingGaugeScore(*distance);
                    }
                    missMessage       = gathering::LoggingFeedbackMessage(distance, swing->lastDistance);
                    missingReading    = !strikeGauge.has_value();
                    averageGaugeScore = gathering::AverageLoggingGaugeScore();
                    if (distance)
                    {
                        swing->lastDistance = distance;
                    }
                }
                else
                {
                    gaugeScore = gathering::MiningGaugeScore(*strikeGauge);
                }
                chance = gathering::StrikeSuccessChance(
                    chance,
                    gathering::AimAccuracy(*gauge, entries),
                    gaugeScore,
                    gathering::AverageAimAccuracy(entries),
                    averageGaugeScore);
            }
            const double                  outcomeRoll = draw();
            gathering::LandAttemptOutcome outcome;
            outcome.success    = !missingReading && outcomeRoll < chance;
            outcome.nodeDamage = 0;
            std::optional<gathering::LandGatheringPoolEntry> selectedEntry;
            if (outcome.success)
            {
                const std::optional<int>                 aim    = secondary
                                                                      ? std::nullopt
                                                                      : std::optional<int>(gathering::QuantizeAim(*gauge));
                const int                                favor  = static_cast<int>(std::min<std::uint64_t>(
                    DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringFavor)), 1000U));
                const gathering::LandGatheringPoolEntry* choice = gathering::ChooseGatheringEntry(
                    entries,
                    catalysts,
                    aim,
                    favor,
                    [runtime](std::uint32_t itemId)
                    {
                        const auto item = runtime->FindItemData(itemId);
                        return item.has_value()
                                   ? gathering::ItemRarityScore(item->isRare, item->sellPrice, item->equipmentLevel, item->rarity)
                                   : 0;
                    },
                    draw());
                if (choice == nullptr || !runtime->FindItemData(choice->itemId).has_value())
                {
                    outcome.success = false;
                }
                else
                {
                    selectedEntry                               = *choice;
                    const int                           minimum = selectedEntry->minQuantity;
                    const int                           maximum = std::max<int>(minimum, selectedEntry->maxQuantity);
                    static thread_local std::mt19937_64 quantityGenerator(std::random_device{}());
                    const int                           baseQuantity = std::uniform_int_distribution<int>(minimum, maximum)(quantityGenerator);
                    const int                           yieldBonus   = static_cast<int>(std::min<std::uint64_t>(
                        DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringYield)), 98U));
                    outcome.itemId                                   = selectedEntry->itemId;
                    outcome.quantity                                 = std::clamp(baseQuantity + yieldBonus, 1, 99);
                    // A leve's private copy of a Truth point is not a revealed point.
                    const bool revealedTruthPoint = point.requiresTruth && FindOwnedGatherSource(session, active.SourceActorId()) == nullptr;
                    outcome.quality               = gathering::RollQuality(stats, revealedTruthPoint, draw());
                }
            }

            gathering::LandGatheringSession candidate = active;
            gathering::LandStepResult       step      = candidate.Advance(
                { *sessionId, *stepSequence },
                active.SourceActorId(),
                outcome);
            if (step.error != gathering::StepError::None)
            {
                resetLand();
                return MakeLandAdvanceResult(step, errorName(step.error));
            }
            using Motion                          = protocol::map::GatheringStrikeMotion;
            constexpr std::array kMainhandMotions = { Motion::Mainhand1, Motion::Mainhand2, Motion::Mainhand3 };
            // Captured Logging: kind 13, material 1, severity 3. The 1.23b client
            // decodes material at bits 7..10: 0 selects its stone-hit scheduler;
            // keep all other fields. Mining is decoder-backed, not packet-confirmed.
            constexpr std::uint32_t kWoodImpact  = 0x680000CBU;
            constexpr std::uint32_t kRockImpact  = 0x6800004BU;
            const auto              motion       = secondary ? (point.commandId == gathering::kCommandHarvest ? Motion::Harvest : Motion::Quarry)
                                                             : kMainhandMotions[(step.consumedToken.sequence - 1) % kMainhandMotions.size()];
            auto                    strikePacket = protocol::map::BuildGatheringStrikePacket(character.id, active.SourceActorId(), motion, secondary ? 0U : (logging ? kWoodImpact : kRockImpact));
            if (!strikePacket)
            {
                resetLand();
                return MakeLandAdvanceResult({}, "strikePresentationFailed");
            }
            std::optional<protocol::SubPacket> removePacket;
            if (step.depleted && IsActorStreamed(session, active.SourceActorId()))
            {
                removePacket = protocol::map::BuildRemoveActorPacket(active.SourceActorId());
                if (!removePacket.has_value())
                {
                    resetLand();
                    step.itemId   = 0;
                    step.quantity = 0;
                    step.depleted = false;
                    step.terminal = true;
                    return MakeLandAdvanceResult(step, "removeActorFailed");
                }
            }
            if (step.itemId != 0)
            {
                const auto* privateSource = FindOwnedGatherSource(session, active.SourceActorId());
                if (privateSource && privateSource->guildleveGatherSource->itemAcquisition)
                {
                    step.itemId   = privateSource->guildleveGatherSource->objectiveItemId;
                    step.quantity = 1;
                    step.quality  = 1;
                }
                std::optional<InventoryOperation> reward = MakeDolRewardOperation(
                    *runtime, step.itemId, static_cast<std::uint32_t>(step.quantity), static_cast<std::uint16_t>(step.quality));
                if (!reward.has_value())
                {
                    resetLand();
                    step.itemId   = 0;
                    step.quantity = 0;
                    step.depleted = false;
                    step.terminal = true;
                    return MakeLandAdvanceResult(step, "unknownReward");
                }
                if (privateSource && privateSource->guildleveGatherSource->itemAcquisition)
                {
                    reward->isolateInstance = true;
                }
                const DolExperience experience =
                    DolExperienceAward(session, stats.rank, point.grade);
                std::vector<InventoryOperation> awardOperations{ *reward };
                if (privateSource == nullptr)
                {
                    AddDolBonusShard(*runtime, session, awardOperations, 1, draw);
                }
                const std::string saveError = saveAward
                                                  ? saveAward(
                                                        awardOperations,
                                                        experience,
                                                        active.SourceActorId(),
                                                        step.consumedToken)
                                                  : "experienceUnavailable";
                if (!saveError.empty())
                {
                    resetLand();
                    step.itemId   = 0;
                    step.quantity = 0;
                    step.depleted = false;
                    step.success  = false;
                    step.terminal = true;
                    return MakeLandAdvanceResult(step, saveError);
                }
            }
            // A rejected token or failed settlement must not render another impact.
            // Queue before any node removal so the client can still resolve the target.
            session.pendingClientSends.push_back(std::move(*strikePacket));
            // Stored only once any award is saved.
            if (secondary && FindOwnedGatherSource(session, active.SourceActorId()) == nullptr)
            {
                std::erase_if(session.secondaryGatheringAttempts, [&point](const auto& worked)
                              {
                                  return worked.zoneId == point.zoneId && worked.pointId == point.id;
                              });
                if (step.attemptsRemaining > 0)
                {
                    session.secondaryGatheringAttempts.push_back({ point.zoneId, point.id, step.attemptsRemaining });
                }
            }
            if (step.depleted)
            {
                depletePoint(
                    point.zoneId,
                    point.id,
                    active.SourceActorId(),
                    point.actorClassId,
                    std::move(removePacket),
                    active.SessionId());
            }
            session.activeLandGatheringSession = std::move(candidate);
            if (step.success && step.quantity > 0 && gathering::IsCatalyst(step.itemId))
            {
                RecordJoiningTheSpiritCatalyst(session);
            }
            return MakeLandAdvanceResult(step, {}, missMessage);
        }

        if (method == "cancelLandGatheringSession")
        {
            const auto sessionId = arguments.empty()
                                       ? std::nullopt
                                       : DolUnsigned<std::uint64_t>(arguments[0]);
            if (!sessionId.has_value())
            {
                return boolValue(false);
            }
            ShowInfoFmt("gathering cancelled player={} owner={} session={} reason={}",
                        character.id,
                        eventOwner,
                        *sessionId,
                        arguments.size() > 1 ? DolString(arguments[1]).value_or("unspecified") : "unspecified");
            if (!session.activeLandGatheringSession.has_value())
            {
                return boolValue(true);
            }
            if (session.activeLandGatheringSession->SessionId() != *sessionId)
            {
                return boolValue(false);
            }
            if (arguments.size() < 3 || arguments[2].IsNil())
            {
                resetLand();
                return boolValue(true);
            }
            const auto sequence = DolUnsigned<std::uint64_t>(arguments[2]);
            if (!sequence.has_value())
            {
                resetLand();
                return boolValue(true);
            }
            auto                            candidate = *session.activeLandGatheringSession;
            const gathering::LandStepResult cancelled = candidate.Cancel(
                { *sessionId, *sequence }, candidate.SourceActorId());
            resetLand();
            return boolValue(cancelled.error == gathering::StepError::None || cancelled.terminal);
        }

        if (method == "completeLandGatheringNode")
        {
            const auto sessionId = arguments.empty()
                                       ? std::nullopt
                                       : DolUnsigned<std::uint64_t>(arguments[0]);
            if (!sessionId.has_value() || !session.activeLandGatheringSession.has_value() ||
                session.activeLandGatheringSession->SessionId() != *sessionId ||
                !session.activeLandGatheringSession->IsTerminal())
            {
                return boolValue(false);
            }
            if (completeNode && !completeNode(*sessionId))
            {
                return boolValue(false);
            }
            resetLand();
            return boolValue(true);
        }

        if (method == "cancelActiveLandGatheringSession")
        {
            ShowInfoFmt("gathering cancelled player={} owner={} reason={}",
                        character.id,
                        eventOwner,
                        arguments.empty() ? "unspecified" : DolString(arguments[0]).value_or("unspecified"));
            resetLand();
            session.pendingLandGatheringSource.reset();
            return boolValue(true);
        }

        if (method == "beginFishingSession")
        {
            if ((refuseTransaction && refuseTransaction()) || !AirshipInventoryReady(session))
            {
                return refuseFishing("persistenceFailed");
            }
            if (arguments.size() != 2)
            {
                return refuseFishing("invalidArguments");
            }
            const auto command       = DolUnsigned<std::uint16_t>(arguments[0]);
            const auto checkedSource = DolUnsigned<std::uint32_t>(arguments[1]);
            if (command.has_value() && !fishingCommandSupported(*command))
            {
                return refuseFishing("unsupportedCommand");
            }
            if (!command.has_value() || !checkedSource.has_value() ||
                !IsDolReadyOwner(eventOwner, *command) ||
                !session.pendingFishingSource.has_value())
            {
                session.pendingFishingSource.reset();
                return refuseFishing("sourceMismatch");
            }
            const MapSession::PendingGatheringSource pending = *session.pendingFishingSource;
            if (pending.actorId != *checkedSource || pending.commandId != *command)
            {
                return refuseFishing("sourceMismatch");
            }
            session.pendingFishingSource.reset();
            if (character.parameters.mainSkill != ClassId::Fsh ||
                character.classLevels.GetLevelForClassId(ClassId::Fsh).value_or(0) == 0)
            {
                return refuseFishing("wrongClass");
            }
            if (!HasDolToolForCommand(character, gathering::kCommandFish, runtime))
            {
                return refuseFishing("missingRod");
            }
            if (!HasDolToolForCommand(character, *command, runtime))
            {
                return refuseFishing("missingOffhand");
            }
            if (session.Hp() == 0)
            {
                return refuseFishing("invalidState");
            }
            if (session.activeFishingSession &&
                session.activeFishingSession->Phase() != fishing::FishingPhase::Caught &&
                session.activeFishingSession->Phase() != fishing::FishingPhase::Failed &&
                session.activeFishingSession->Phase() != fishing::FishingPhase::Cancelled &&
                session.activeFishingSession->Phase() != fishing::FishingPhase::Expired)
            {
                return refuseFishing("alreadyActive");
            }
            const fishing::FishingMode mode     = *command == gathering::kCommandSpearfish
                                                      ? fishing::FishingMode::Spearfishing
                                                      : fishing::FishingMode::Rod;
            const auto                 selected = SelectFishingAreaAndPool(
                *runtime, session, pending.actorId, *command, mode);
            const auto fishingCatalog = runtime->GetFishingCatalog();
            if (!selected.has_value() || fishingCatalog == nullptr)
            {
                return refuseFishing("invalidArea");
            }
            const fishing::FishingArea&                      area = *selected->first;
            const fishing::FishingPool&                      pool = *selected->second;
            const int                                        rank = character.classLevels.GetLevelForClassId(
                                                                                             ClassId::Fsh)
                                                                        .value_or(0);
            const std::span<const fishing::FishingPoolEntry> entries =
                fishingCatalog->EntriesForPool(pool.id);
            const bool hasRewardEntry = std::any_of(
                entries.begin(), entries.end(), [runtime](const fishing::FishingPoolEntry& entry)
                {
                    return entry.itemId != 0 && entry.weight > 0 &&
                           runtime->FindItemData(entry.itemId).has_value();
                });
            const gathering::GatheringPoint* sourcePoint =
                pending.actorId == character.id
                    ? nullptr
                    : FindDolPointForActor(*runtime, session, pending.actorId, *command);
            if (!hasRewardEntry)
            {
                return refuseFishing("emptyPool");
            }
            if (sourcePoint != nullptr && rank < sourcePoint->minLevel)
            {
                return refuseFishing("rankTooLow");
            }
            const std::uint64_t sessionId = newSessionId();
            if (sessionId == 0)
            {
                return refuseFishing("sessionLimit");
            }
            fishing::FishingSessionStart start;
            start.sessionId   = sessionId;
            start.characterId = character.id;
            start.mode        = mode;
            start.area        = area;
            start.pool        = pool;
            if (mode == fishing::FishingMode::Rod)
            {
                start.area.fishingPoolId = pool.id;
            }
            else
            {
                start.area.spearfishingPoolId = pool.id;
            }
            start.sourceActorId   = pending.actorId;
            start.sourceCommandId = *command;
            start.stats           = MakeFishingStats(session);
            // Each 20 points of Remainder or Resolve adds one wait and one jig.
            const int limitBonus = static_cast<int>(
                std::min<std::uint64_t>(DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringRemainder)), 1000U) / 20U +
                std::min<std::uint64_t>(DolStatusMagnitude(session, static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringResolve)), 1000U) / 20U);
            start.maximumWaits = fishing::kMaximumWaits + limitBonus;
            start.maximumJigs  = fishing::kMaximumJigs + limitBonus;
            std::optional<MapSession::FishingBaitSelection> bait;
            if (mode == fishing::FishingMode::Rod)
            {
                bait = SelectFishingBait(character, *fishingCatalog, pool);
                if (!bait.has_value())
                {
                    return refuseFishing("missingEquippedBait");
                }
                else
                {
                    start.baitBonus = bait->biteBonus;
                }
            }
            auto started = fishing::FishingSession::Begin(start);
            if (!started.has_value())
            {
                return refuseFishing("invalidSession");
            }
            resetLand();
            if (!reservePoint(pending.actorId))
            {
                return refuseFishing("pointReserved");
            }
            session.activeFishingSession = std::move(*started);
            session.activeFishingPoolId  = pool.id;
            session.activeFishingPointId = sourcePoint != nullptr ? sourcePoint->id : 0;
            session.activeFishingAreaId  = area.id;
            session.activeFishingZoneId  = area.zoneId;
            session.activeFishingMode    = mode;
            session.activeFishingDepth   = 5;
            session.activeFishingBait    = bait;
            const std::uint64_t token    = session.activeFishingSession->CurrentToken().sequence;
            return MakeFishingResult(
                false, token, false, 0, 1, 0, 26, 100, false, false, {}, sessionId, area.grade);
        }

        if (method == "advanceFishingSession")
        {
            if ((refuseTransaction && refuseTransaction()) || !AirshipInventoryReady(session))
            {
                return refuseFishing("persistenceFailed");
            }
            if (arguments.size() != 4 || !session.activeFishingSession.has_value())
            {
                return refuseFishing("invalidSession");
            }
            const auto               sessionId    = DolUnsigned<std::uint64_t>(arguments[0]);
            const auto               actionId     = DolUnsigned<std::uint16_t>(arguments[1]);
            const auto               value        = DolNumber(arguments[2]);
            const auto               stepSequence = DolUnsigned<std::uint64_t>(arguments[3]);
            fishing::FishingSession& active       = *session.activeFishingSession;
            const std::uint16_t      commandId =
                session.activeFishingMode == fishing::FishingMode::Spearfishing
                    ? gathering::kCommandSpearfish
                    : gathering::kCommandFish;
            if (!sessionId.has_value() || !actionId.has_value() || !value.has_value() ||
                !stepSequence.has_value() || *sessionId != active.SessionId() ||
                !IsDolReadyOwner(eventOwner, commandId))
            {
                resetFishing();
                return refuseFishing("invalidSession");
            }
            const auto fishingCatalog = runtime->GetFishingCatalog();
            if (fishingCatalog == nullptr)
            {
                resetFishing();
                return refuseFishing("catalogUnavailable");
            }
            const fishing::FishingPool* activePool =
                fishingCatalog->PoolById(session.activeFishingPoolId);
            const auto activeAreaIt = std::find_if(
                fishingCatalog->Areas().begin(), fishingCatalog->Areas().end(), [&session](const fishing::FishingArea& area)
                {
                    return area.id == session.activeFishingAreaId;
                });
            const fishing::FishingArea* activeArea =
                activeAreaIt == fishingCatalog->Areas().end() ? nullptr : &*activeAreaIt;
            if (const auto* source = FindOwnedGatherSource(session, active.SourceActorId()); source && source->guildleveGatherSource->fishingArea)
            {
                activeArea = &*source->guildleveGatherSource->fishingArea;
            }
            const gathering::GatheringPoint* activePoint = nullptr;
            if (session.activeFishingPointId != 0)
            {
                activePoint = FindDolPointForActor(
                    *runtime, session, active.SourceActorId(), commandId);
            }
            const bool validSource = session.activeFishingPointId != 0
                                         ? activePoint != nullptr &&
                                               activePoint->id == session.activeFishingPointId &&
                                               activeArea != nullptr &&
                                               activePoint->placeId == activeArea->placeId &&
                                               activePoint->grade == activeArea->grade
                                         : active.SourceActorId() == character.id &&
                                               session.activeFishingMode == fishing::FishingMode::Rod;
            if (character.parameters.mainSkill != ClassId::Fsh ||
                character.classLevels.GetLevelForClassId(ClassId::Fsh).value_or(0) == 0 ||
                !HasDolToolForCommand(character, commandId, runtime) || session.Hp() == 0 ||
                character.EffectiveZoneId() != session.activeFishingZoneId ||
                !validSource || activeArea == nullptr || activePool == nullptr ||
                activeArea->zoneId != session.activeFishingZoneId ||
                (activePoint != nullptr && activePoint->itemPoolId != 0 &&
                         FindOwnedGatherSource(session, active.SourceActorId()) == nullptr
                     ? activePoint->itemPoolId
                     : activeArea->PoolIdForMode(session.activeFishingMode)) != activePool->id ||
                (activePoint == nullptr && !fishingCatalog->IsAreaUsable(*activeArea, session.activeFishingMode)))
            {
                resetFishing();
                return refuseFishing("sourceOrStateChanged");
            }
            // Normal bait belongs to the cast once depth is accepted, even if its stack is exhausted;
            // lures are still reselected on every step.
            if (session.activeFishingMode == fishing::FishingMode::Rod &&
                (active.Phase() == fishing::FishingPhase::Depth ||
                 (session.activeFishingBait.has_value() &&
                  fishing::IsLureItemId(session.activeFishingBait->itemId))))
            {
                const auto equippedBait =
                    SelectFishingBait(character, *fishingCatalog, *activePool);
                if (!equippedBait.has_value() || !session.activeFishingBait.has_value() ||
                    equippedBait->itemId != session.activeFishingBait->itemId ||
                    equippedBait->serverItemId != session.activeFishingBait->serverItemId ||
                    equippedBait->inventorySlot != session.activeFishingBait->inventorySlot ||
                    equippedBait->quality != session.activeFishingBait->quality)
                {
                    resetFishing();
                    return refuseFishing("staleBait");
                }
            }
            fishing::FishingActionInput input;
            if (session.activeFishingMode == fishing::FishingMode::Spearfishing)
            {
                if (*actionId != gathering::kCommandSpearfish)
                {
                    resetFishing();
                    return refuseFishing("invalidAction");
                }
                input.action = fishing::FishingAction::Spear;
            }
            else if (*actionId == kFishingDepthInput &&
                     active.Phase() == fishing::FishingPhase::Depth)
            {
                input.action     = fishing::FishingAction::SetDepth;
                input.depthGauge = *value;
            }
            else if (*actionId == kFishingDepthInput)
            {
                input.action     = fishing::FishingAction::Wait;
                input.depthGauge = static_cast<double>(session.activeFishingDepth) * 10.0;
            }
            else if (*actionId == kFishingJigInput)
            {
                input.action = fishing::FishingAction::Jig;
                input.angle  = static_cast<int>(std::clamp(std::round(*value), 0.0, 100.0));
            }
            else if (*actionId == kFishingCancelInput)
            {
                resetFishing();
                return refuseFishing("cancelled");
            }
            else
            {
                resetFishing();
                return refuseFishing("invalidAction");
            }

            const fishing::FishingStats stats = MakeFishingStats(session);
            if (input.action == fishing::FishingAction::SetDepth)
            {
                session.activeFishingDepth = static_cast<std::uint8_t>(
                    fishing::QuantizeDepth(input.depthGauge));
            }
            if (input.action == fishing::FishingAction::Wait ||
                input.action == fishing::FishingAction::Spear)
            {
                input.candidate = ChooseFishingEntry(
                    session,
                    *fishingCatalog,
                    session.activeFishingPoolId,
                    session.activeFishingMode,
                    session.activeFishingDepth,
                    stats.rank,
                    session.activeFishingBait.has_value()
                        ? session.activeFishingBait->weightMultiplier
                        : 1.0,
                    stats,
                    runtime,
                    draw);
                if (!input.candidate.has_value())
                {
                    resetFishing();
                    return refuseFishing("noMatchingFish");
                }
                if (input.action == fishing::FishingAction::Wait && input.candidate.has_value())
                {
                    input.targetAngle = input.candidate->sweetSpot.has_value()
                                            ? std::clamp(50 +
                                                             static_cast<int>(*input.candidate->sweetSpot) * 10,
                                                         0,
                                                         100)
                                            : DolRandomInt(0, 100);
                }
                input.outcomeRoll = draw();
                input.quantity    = fishing::RollYield(stats, draw());
                input.quality     = fishing::RollQuality(stats, draw());
            }
            else if (input.action == fishing::FishingAction::Jig)
            {
                input.quantity     = fishing::RollYield(stats, draw());
                input.quality      = fishing::RollQuality(stats, draw());
                input.currentStats = stats;
            }
            if (session.activeFishingBait.has_value() &&
                (input.action == fishing::FishingAction::Wait ||
                 input.action == fishing::FishingAction::Jig))
            {
                input.loseLure = draw() <
                                 session.activeFishingBait->lureLossChance;
            }

            auto                       candidateSession = active;
            fishing::FishingStepResult step             = candidateSession.Advance(
                { *sessionId, *stepSequence }, active.SourceActorId(), input);
            if (step.error != gathering::StepError::None)
            {
                resetFishing();
                return refuseFishing(errorName(step.error));
            }

            std::vector<InventoryOperation> inventoryOperations;
            if (step.rewardReady)
            {
                const auto* privateSource = FindOwnedGatherSource(session, active.SourceActorId());
                if (privateSource && privateSource->guildleveGatherSource->itemAcquisition)
                {
                    step.itemId   = privateSource->guildleveGatherSource->objectiveItemId;
                    step.quantity = 1;
                    step.quality  = 1;
                }
                std::optional<InventoryOperation> reward = MakeDolRewardOperation(
                    *runtime, step.itemId, static_cast<std::uint32_t>(step.quantity), static_cast<std::uint16_t>(step.quality));
                if (!reward.has_value())
                {
                    resetFishing();
                    return refuseFishing("unknownReward", step.consumedToken.sequence);
                }
                if (privateSource && privateSource->guildleveGatherSource->itemAcquisition)
                {
                    reward->isolateInstance = true;
                }
                inventoryOperations.push_back(*reward);
            }
            const bool consumeBait = input.action == fishing::FishingAction::SetDepth &&
                                     session.activeFishingBait.has_value() &&
                                     fishing::IsBaitItemId(session.activeFishingBait->itemId);
            if (consumeBait || (step.loseLure && session.activeFishingBait.has_value()))
            {
                const MapSession::FishingBaitSelection& bait = *session.activeFishingBait;
                const CharacterItemPackage*             package =
                    FindCharacterItemPackage(character, kCharacterItemPackageNormal);
                if (package == nullptr || bait.inventorySlot >= package->items.size())
                {
                    resetFishing();
                    return refuseFishing("staleBait", step.consumedToken.sequence);
                }
                const CharacterInventoryItem& baitItem = package->items[bait.inventorySlot];
                if (baitItem.serverItemId != bait.serverItemId ||
                    baitItem.itemId != bait.itemId || baitItem.quality != bait.quality ||
                    baitItem.quantity == 0)
                {
                    resetFishing();
                    return refuseFishing("staleBait", step.consumedToken.sequence);
                }
                InventoryOperation removeBait;
                removeBait.kind         = InventoryOperationKind::RemoveItemAtSlot;
                removeBait.packageId    = kCharacterItemPackageNormal;
                removeBait.itemId       = bait.itemId;
                removeBait.quantity     = 1;
                removeBait.quality      = bait.quality;
                removeBait.serverItemId = bait.serverItemId;
                removeBait.slot         = bait.inventorySlot;
                inventoryOperations.push_back(removeBait);
            }
            // A leve's private source stays reusable after a miss.
            if (!step.rewardReady && FindOwnedGatherSource(session, active.SourceActorId()) != nullptr)
            {
                step.depleted = false;
            }
            const bool depleteSpearPoint =
                step.depleted &&
                session.activeFishingMode == fishing::FishingMode::Spearfishing &&
                session.activeFishingPointId != 0;
            std::optional<protocol::SubPacket> removePacket;
            if (depleteSpearPoint && IsActorStreamed(session, active.SourceActorId()))
            {
                removePacket = protocol::map::BuildRemoveActorPacket(active.SourceActorId());
                if (!removePacket.has_value())
                {
                    resetFishing();
                    step.rewardReady = false;
                    step.itemId      = 0;
                    step.quantity    = 0;
                    step.depleted    = false;
                    return refuseFishing("removeActorFailed", step.consumedToken.sequence);
                }
            }
            std::string saveError;
            if (step.rewardReady)
            {
                if (FindOwnedGatherSource(session, active.SourceActorId()) == nullptr)
                {
                    // Right after the yield, ahead of any bait removal.
                    AddDolBonusShard(*runtime, session, inventoryOperations, 1, draw);
                }
                const DolExperience experience =
                    DolExperienceAward(session, stats.rank, activePoint && FindOwnedGatherSource(session, active.SourceActorId()) ? activePoint->grade : activePool->grade);
                saveError = saveAward
                                ? saveAward(inventoryOperations, experience, active.SourceActorId(), step.consumedToken)
                                : "experienceUnavailable";
            }
            else
            {
                saveError = ApplyDolInventoryBatchWithPersistence(session, inventoryOperations, requireInventoryReload);
            }
            if (!saveError.empty())
            {
                resetFishing();
                step.rewardReady = false;
                step.itemId      = 0;
                step.quantity    = 0;
                step.quality     = 1;
                step.depleted    = false;
                step.success     = false;
                step.terminal    = true;
                return refuseFishing(saveError, step.consumedToken.sequence);
            }
            if (depleteSpearPoint)
            {
                depletePoint(
                    session.activeFishingZoneId,
                    session.activeFishingPointId,
                    active.SourceActorId(),
                    gathering::kActorSpearfish,
                    std::move(removePacket),
                    active.SessionId());
            }
            session.activeFishingSession = std::move(candidateSession);
            if (step.rewardReady && step.quantity > 0 && gathering::IsCatalyst(step.itemId))
            {
                RecordJoiningTheSpiritCatalyst(session);
            }
            const std::uint64_t nextToken = step.nextToken.has_value()
                                                ? step.nextToken->sequence
                                                : step.consumedToken.sequence;
            const bool          canWait   = !step.terminal &&
                                            (step.phase == fishing::FishingPhase::Waiting ||
                                             step.phase == fishing::FishingPhase::Depth ||
                                             (step.phase == fishing::FishingPhase::Jig && step.jigs == 0));
            const bool          canJig    = !step.terminal &&
                                            step.phase == fishing::FishingPhase::Jig;
            const int           hp        = step.terminal ? 0 : step.fishHp > 0 ? step.fishHp
                                                                                : 100;
            const int           messageId = step.rewardReady
                                                ? gathering::kMsgSuccess
                                            : step.terminal                                    ? (input.action == fishing::FishingAction::Spear ? 54 : input.action == fishing::FishingAction::Wait ? 34
                                                                                                                                                                                                    : 35)
                                            : input.action == fishing::FishingAction::SetDepth ? 37
                                            : step.bitten                                      ? 41
                                            : input.action == fishing::FishingAction::Wait     ? 39
                                            : input.action == fishing::FishingAction::Jig      ? FishingJigMessageId(step.jigGuidance)
                                                                                               : 0;
            if (step.terminal && !step.rewardReady)
            {
                ShowInfoFmt("fishing ended player={} owner={} reason={}", character.id, eventOwner, input.action == fishing::FishingAction::Wait ? "noBites" : "catchFailed");
            }
            return MakeFishingResult(
                step.terminal,
                nextToken,
                step.depleted,
                step.rewardReady ? step.itemId : 0,
                step.rewardReady ? step.quality : 1,
                step.rewardReady ? step.quantity : 0,
                messageId,
                hp,
                canWait,
                canJig);
        }

        if (method == "cancelFishingSession")
        {
            const auto sessionId = arguments.empty()
                                       ? std::nullopt
                                       : DolUnsigned<std::uint64_t>(arguments[0]);
            if (!sessionId.has_value())
            {
                return boolValue(false);
            }
            if (!session.activeFishingSession.has_value())
            {
                return boolValue(true);
            }
            if (session.activeFishingSession->SessionId() != *sessionId)
            {
                return boolValue(false);
            }
            if (arguments.size() < 3 || arguments[2].IsNil())
            {
                resetFishing();
                return boolValue(true);
            }
            const auto sequence = DolUnsigned<std::uint64_t>(arguments[2]);
            if (!sequence.has_value())
            {
                resetFishing();
                return boolValue(true);
            }
            auto                             candidate = *session.activeFishingSession;
            const fishing::FishingStepResult cancelled = candidate.Cancel(
                { *sessionId, *sequence }, candidate.SourceActorId());
            resetFishing();
            return boolValue(cancelled.error == gathering::StepError::None || cancelled.terminal);
        }

        if (method == "completeFishingGatheringNode")
        {
            const auto sessionId = arguments.empty()
                                       ? std::nullopt
                                       : DolUnsigned<std::uint64_t>(arguments[0]);
            if (!sessionId.has_value() || !session.activeFishingSession.has_value() ||
                session.activeFishingSession->SessionId() != *sessionId ||
                (session.activeFishingSession->Phase() != fishing::FishingPhase::Caught &&
                 !(session.activeFishingSession->Phase() == fishing::FishingPhase::Failed &&
                   session.activeFishingMode == fishing::FishingMode::Spearfishing)))
            {
                return boolValue(false);
            }
            if (completeNode && !completeNode(*sessionId))
            {
                return boolValue(false);
            }
            resetFishing();
            return boolValue(true);
        }

        if (method == "cancelActiveFishingSession")
        {
            ShowInfoFmt("fishing cancelled player={} owner={} reason={}", character.id, eventOwner, arguments.empty() ? "unspecified" : DolString(arguments[0]).value_or("unspecified"));
            resetFishing();
            session.pendingFishingSource.reset();
            return boolValue(true);
        }
        return std::nullopt;
    };
}

namespace
{

// Reconciliation publishes the placed hotbar slots from the saved hotbar. Any
// candidate send byte-equal to that projection is a duplicate and is dropped; the
// candidate's other level-up sends, and any slot update that differs from what
// reconciliation published, stay.
void dropReconciledHotbarPlacements(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               actorId,
    const CharacterHotbar&            before,
    const AdditionalActionLayout&     layoutBefore,
    const CharacterCore&              reconciled,
    const CommandAcquisition&         acquisition)
{
    std::vector<protocol::SubPacket> published;
    if (!AppendHotbarTransition(published, actorId, before, reconciled.hotbar, layoutBefore, PrepareAdditionalActionLayout(reconciled, acquisition)))
    {
        return;
    }
    for (const protocol::SubPacket& duplicate : published)
    {
        const auto sent = std::find_if(sends.begin(), sends.end(), [&duplicate](const protocol::SubPacket& packet)
                                       {
                                           return packet.header.type == duplicate.header.type && packet.header.sourceId == duplicate.header.sourceId &&
                                                  packet.header.targetId == duplicate.header.targetId && packet.GameOpcode() == duplicate.GameOpcode() &&
                                                  packet.payload == duplicate.payload;
                                       });
        if (sent != sends.end())
        {
            sends.erase(sent);
        }
    }
}

// A tracking-owned Quick2 row carries this tier. A Quick2 from any other
// source, or a later replacement of this one, is never applied or removed.
inline constexpr std::uint8_t kTrackingQuickTier = 200U;
// The stance speeds the player only while the nearest matching node is at
// least this far away.
inline constexpr double kTrackingFarYalms = 50.0;

[[nodiscard]] std::optional<double> hintDistance(const std::optional<lua::LuaHandleValue>& hint)
{
    const lua::LuaHandleTable* table = hint.has_value() ? hint->AsTable() : nullptr;
    if (table == nullptr)
    {
        return std::nullopt;
    }
    const auto found    = table->fields.find("found");
    const auto distance = table->fields.find("distance");
    if (distance == table->fields.end())
    {
        return std::nullopt;
    }
    const double* foundFlag = std::get_if<double>(&found->second.value);
    const double* yalms     = std::get_if<double>(&distance->second.value);
    if (foundFlag == nullptr || yalms == nullptr || *foundFlag == 0.0)
    {
        return std::nullopt;
    }
    return *yalms;
}

[[nodiscard]] bool hasStealthStatus(const CharacterCore& character)
{
    constexpr auto kFirstStealth = static_cast<std::uint32_t>(bahamut::StatusEffect::Stealth);
    constexpr auto kLastStealth  = static_cast<std::uint32_t>(bahamut::StatusEffect::StealthIv);
    for (std::uint32_t id = kFirstStealth; id <= kLastStealth; ++id)
    {
        if (FindCharacterStatusEffectIndex(character, id).has_value())
        {
            return true;
        }
    }
    return false;
}

} // namespace

MapLuaDolMethodHandler MapRuntimeInventory::MakeDolMethodHandlerForSession(
    MapSession&         session,
    const std::uint32_t eventOwner)
{
    auto handler = MakeDolMethodHandler(
        runtime_.luaRuntime_,
        session,
        eventOwner,
        [this, &session](
            const std::span<const InventoryOperation> inventoryOperations,
            const DolExperience                       experience,
            const std::uint32_t                       sourceActorId,
            const gathering::StepToken                step)
        {
            if (!session.character || !experience.total || runtime_.outerGenericVars_)
            {
                return std::string("experienceUnavailable");
            }
            std::vector<InventoryOperation> outcomeOperations;
            runtime_detail::PrepareActivityGearWearOperations(*runtime_.luaRuntime_, session, *session.character, outcomeOperations);
            // Wear addresses the pre-award slots, before a lure debit can compact them.
            outcomeOperations.insert(outcomeOperations.end(), inventoryOperations.begin(), inventoryOperations.end());
            const auto*         source = FindOwnedGatherSource(session, sourceActorId);
            MapRuntimeResult    result;
            MapLuaRuntimeStatus status;
            status.sessionId   = session.sessionId;
            status.characterId = session.character->id;
            status.zoneId      = session.character->EffectiveZoneId();
            MapLuaRuntimeAction action;
            action.kind           = MapLuaRuntimeActionKind::PlayerAddExp;
            action.expAmount      = experience.total;
            action.restedActivity = experience.rested;
            if (!source)
            {
                if (session.character->currentPrivateArea || !runtime_.ApplyLuaPlayerAddExp(result, status, action, outcomeOperations))
                {
                    return std::string("experiencePersistenceFailed");
                }
            }
            else
            {
                const auto binding = *source->guildleveGatherSource;
                if (session.contentParticipation && binding.attemptCount != 0)
                {
                    auto* owner = runtime_.sessions_.GetSession(session.contentParticipation->ownerSessionId);
                    auto* area  = owner ? FindContentArea(*owner, session.contentParticipation->contentAreaId) : nullptr;
                    if (!area || !runtime_.SyncGuildleveParticipants(*owner, *area))
                    {
                        return std::string("fieldcraftGuildleveProgressPending");
                    }
                }
                if (session.contentParticipation && binding.attemptCount == 0)
                {
                    // A Fieldcraft helper gathers without creating a journal attempt.
                    if (session.pendingGuildleveHelperGather && session.pendingGuildleveHelperGather->settled &&
                        session.pendingGuildleveHelperGather->step != step)
                    {
                        session.pendingGuildleveHelperGather.reset();
                    }
                    if (session.pendingGuildleveHelperGather)
                    {
                        if (session.pendingGuildleveHelperGather->step != step)
                        {
                            return std::string("fieldcraftGuildleveProgressPending");
                        }
                    }
                    else
                    {
                        const auto* area       = runtime_.ResolveParticipantArea(session);
                        auto*       owner      = area ? runtime_.sessions_.GetSession(area->ownerSessionId) : nullptr;
                        const auto* journal    = owner ? FindRegionalGuildleve(*owner, area->guildleveId) : nullptr;
                        const auto  definition = runtime_.luaRuntime_->FindGuildleveDefinition(binding.guildleveId);
                        const auto  observed   = CurrentSecondsUtc();
                        if (!journal || !definition || journal->state != CharacterRegionalGuildleve::AttemptState::Active ||
                            observed >= static_cast<std::uint64_t>(journal->startTime) + definition->catalog.timeLimit * 60ULL ||
                            journal->aimCurrent[binding.aimSlot] >= journal->aimTargets[binding.aimSlot])
                        {
                            return std::string("invalidFieldcraftGuildleveReservation");
                        }
                        session.guildleveInteractionSaving = true;
                        GenericVarScopeExit helperAward{ [&session]
                                                         {
                                                             session.guildleveInteractionSaving = false;
                                                         } };
                        if (!runtime_.ApplyLuaPlayerAddExp(result, status, action, outcomeOperations))
                        {
                            return std::string("experiencePersistenceFailed");
                        }
                        session.pendingGuildleveHelperGather = MapSession::PendingGuildleveHelperGather{
                            step, journal->guildleveId, journal->attemptCount, binding.aimSlot, observed
                        };
                    }
                    runtime_.AppendPendingSessionSends(session.sessionId, std::move(result.clientSends));
                    return runtime_.ReconcileGuildleveHelperGather(session) ? std::string{} : std::string("fieldcraftGuildleveProgressPending");
                }
                const auto* journal    = FindRegionalGuildleve(session, binding.guildleveId);
                const bool  nativeStep = (session.activeLandGatheringSession && session.activeLandGatheringSession->SourceActorId() == sourceActorId && session.activeLandGatheringSession->CurrentToken() == step) ||
                                         (session.activeFishingSession && session.activeFishingSession->SourceActorId() == sourceActorId && session.activeFishingSession->CurrentToken() == step);
                const auto  reward     = std::find_if(inventoryOperations.begin(), inventoryOperations.end(), [](const auto& operation)
                                                      {
                                                     return operation.kind == InventoryOperationKind::AddItem;
                                                      });
                const auto  definition = runtime_.luaRuntime_->FindGuildleveDefinition(binding.guildleveId);
                if (!nativeStep || !journal || !definition || reward == inventoryOperations.end() || session.pendingGuildleveGatherAction || session.guildleveGatherSaving || journal->state != CharacterRegionalGuildleve::AttemptState::Active || journal->attemptCount != binding.attemptCount)
                {
                    return std::string("invalidFieldcraftGuildleveAttempt");
                }
                const auto deadline = static_cast<std::uint64_t>(journal->startTime) + static_cast<std::uint64_t>(definition->catalog.timeLimit) * 60;
                const auto observed = CurrentSecondsUtc();
                if (!journal->startTime || deadline > UINT32_MAX || observed < journal->startTime || observed >= deadline || journal->aimCurrent[binding.aimSlot] >= journal->aimTargets[binding.aimSlot])
                {
                    return std::string("fieldcraftGuildleveDeadlineOrAimReached");
                }
                const auto* area = session.contentParticipation ? runtime_.ResolveParticipantArea(session) : FindContentArea(session, source->contentAreaId);
                if (!area)
                {
                    return std::string("invalidFieldcraftGuildleveReservation");
                }
                MapSession::PendingGuildleveGatherAction pending;
                pending.update.journal               = *journal;
                pending.update.action                = { step.sessionId, step.sequence, sourceActorId, binding.point.id, binding.aimSlot, binding.itemAcquisition, reward->itemId, reward->quantity, reward->quality, 0, observed, false };
                pending.update.deadlineUtc           = static_cast<std::uint32_t>(deadline);
                pending.areaId                       = area->contentAreaId;
                pending.masterId                     = area->guildleveDirectorActorId;
                pending.areaGeneration               = area->registrationGeneration;
                pending.masterGeneration             = binding.masterGeneration;
                pending.sourceGeneration             = source->registrationGeneration;
                session.pendingGuildleveGatherAction = pending;
                const auto ownerId                   = session.sessionId;
                const auto ownerGeneration           = session.registrationGeneration;
                session.guildleveGatherSaving        = true;
                GenericVarScopeExit saving{ [this, ownerId, ownerGeneration]
                                            {
                                                if (auto* live = runtime_.sessions_.GetSession(ownerId); live && live->registrationGeneration == ownerGeneration)
                                                {
                                                    live->guildleveGatherSaving = false;
                                                }
                                            } };
                InventorySaveResult              resultCode = InventorySaveResult::NotSaved;
                std::vector<protocol::SubPacket> inventorySends;
                auto                             update = pending.update;
                MapSession                       copy   = session;
                copy.guildleveGatherSaving              = false;
                session.guildleveItemReloadPending      = true;
                const auto                  characterId = copy.character->id;
                const ExperienceItemOutcome items{
                    .operations = outcomeOperations,
                    .save       = [characterId, &update](std::span<const ItemChange> changes, const CharacterExperienceProgress& progress)
                    {
                        return SaveGuildleveGatherAward(characterId, changes, progress, update);
                    },
                    .replayed = &update.replayed
                };
                const bool applied = runtime_.ApplyPlayerExperienceWithItems(result, status, action, copy, items, inventorySends, resultCode);
                if (resultCode == InventorySaveResult::NotSaved)
                {
                    session.pendingGuildleveGatherAction.reset();
                    session.guildleveItemReloadPending = false;
                    return std::string("fieldcraftGuildlevePersistenceFailed");
                }
                const CharacterHotbar        hotbarBefore = session.character->hotbar;
                const AdditionalActionLayout layoutBefore = PrepareAdditionalActionLayout(*session.character, runtime_.commandAcquisition_);
                if (!runtime_.ReconcileGuildleveGatherAction(session))
                {
                    return std::string("fieldcraftGuildleveReconciliationFailed");
                }
                if (!applied)
                {
                    result.clientSends.clear();
                }
                else
                {
                    dropReconciledHotbarPlacements(result.clientSends, session.ActorId(), hotbarBefore, layoutBefore, *session.character, runtime_.commandAcquisition_);
                }
                // Reconciliation already publishes the applied inventory snapshot.
            }
            session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(result.clientSends.begin()), std::make_move_iterator(result.clientSends.end()));
            return std::string{};
        },
        [this, &session]
        {
            RequireInventoryReloadForLiveEvent(session);
        },
        [this, &session]
        {
            return runtime_.outerGenericVars_.has_value() || session.guildleveGatherSaving;
        },
        [this, &session](std::uint64_t dolSessionId)
        {
            return CompleteGatheringNode(session, dolSessionId, true);
        },
        [this, &session](std::string_view searchType, int maxGrade, bool exactGrade)
        {
            return RevealTruthGatheringPoint(session, searchType, maxGrade, exactGrade);
        },
        [this]
        {
            return gatheringDraw_ ? gatheringDraw_() : DolRandom01();
        },
        [this]
        {
            return loggingTargetDraw_ ? loggingTargetDraw_() : DolRandom01();
        });
    if (!handler)
    {
        return {};
    }
    return [this, &session, handler = std::move(handler)](
               std::uint32_t actorId, std::string_view method, std::span<const lua::LuaHandleValue> arguments)
    {
        const auto pendingCount = session.pendingGatheringNodeCompletions.size();
        auto       result       = handler(actorId, method, arguments);
        for (std::size_t index = pendingCount; index < session.pendingGatheringNodeCompletions.size(); ++index)
        {
            const auto& pending = session.pendingGatheringNodeCompletions[index];
            if (!IsActorStreamed(session, pending.actorId))
            {
                continue;
            }
            const auto actor = std::find_if(runtime_.forcedInstanceActorSpawn_.begin(), runtime_.forcedInstanceActorSpawn_.end(), [&](const auto& row)
                                            {
                                                return row.actorId == pending.actorId && row.zoneId == pending.zoneId &&
                                                       row.actorClassId >= gathering::kActorMine && row.actorClassId <= gathering::kActorHarvest;
                                            });
            if (actor == runtime_.forcedInstanceActorSpawn_.end())
            {
                continue;
            }
            auto statuses = BuildGatheringActorEventStatusPacketPlan(*actor, false);
            if (statuses.Succeeded())
            {
                for (auto& entry : statuses.entries)
                {
                    if (entry.packet)
                    {
                        session.pendingClientSends.push_back(std::move(*entry.packet));
                    }
                }
            }
        }
        return result;
    };
}

void MapRuntimeInventory::SetGatheringDraw(std::function<double()> draw)
{
    gatheringDraw_ = std::move(draw);
}

void MapRuntimeInventory::SetLoggingTargetDraw(std::function<double()> draw)
{
    loggingTargetDraw_ = std::move(draw);
}

void MapRuntimeInventory::RefreshGatheringTrackingSpeed(MapSession& session, std::vector<protocol::SubPacket>& sends)
{
    if (!session.character.has_value())
    {
        return;
    }
    const CharacterCore& character = *session.character;
    const std::uint32_t  actorId   = session.ActorId();
    const auto           searchId  = static_cast<std::uint32_t>(bahamut::StatusEffect::GatheringSearch);
    const auto           quickId   = static_cast<std::uint32_t>(bahamut::StatusEffect::Quick2);

    bool       isFar       = false;
    const auto searchIndex = FindCharacterStatusEffectIndex(character, searchId);
    const auto classId     = character.parameters.mainSkill;
    if (searchIndex.has_value() && runtime_.luaRuntime_ != nullptr && !session.IsKO() &&
        classId >= ClassId::Min && classId <= ClassId::Fsh &&
        character.actorState != protocol::map::kSetActorStateActive &&
        character.chocobo.mountState == kCharacterMountStateNone && !hasStealthStatus(character))
    {
        const CharacterStatusEffect& search = character.statusEffects[*searchIndex];
        const double                 grade  = static_cast<double>(std::clamp<std::uint64_t>(search.magnitude, 1U, 10U));
        // Tiers 1 to 3 are the Prospect, Triangulate and Dowse stances.
        const char* const searchType = search.tier == 1U ? "mining" : (search.tier == 2U ? "logging" : (search.tier == 3U ? "fishing" : nullptr));
        const auto        handler    = searchType != nullptr ? MakeDolMethodHandler(runtime_.luaRuntime_, session, 0U, {}, {}, {}, {}, {}) : MapLuaDolMethodHandler{};
        if (handler)
        {
            std::optional<lua::LuaHandleValue> hint;
            if (search.tier == 3U)
            {
                const std::array<lua::LuaHandleValue, 3> arguments{ lua::LuaHandleValue("tracking"), lua::LuaHandleValue(grade), lua::LuaHandleValue(false) };
                hint = handler(character.id, "showFishingAreaHint", arguments);
            }
            else
            {
                const std::array<lua::LuaHandleValue, 6> arguments{
                    lua::LuaHandleValue(searchType), lua::LuaHandleValue(grade), lua::LuaHandleValue(false), lua::LuaHandleValue(false), lua::LuaHandleValue(false), lua::LuaHandleValue(false)
                };
                hint = handler(character.id, "showGatheringPointHint", arguments);
            }
            const std::optional<double> distance = hintDistance(hint);
            isFar                                = distance.has_value() && *distance >= kTrackingFarYalms;
        }
    }

    const auto         quickIndex = FindCharacterStatusEffectIndex(character, quickId);
    EventRuntimeResult change;
    if (isFar)
    {
        if (quickIndex.has_value())
        {
            return;
        }
        change = runtime_.AddActorStatusEffect(
            session.sessionId, actorId, quickId, kTrackingQuickTier, 0U, std::numeric_limits<std::uint32_t>::max(), 0U, actorId);
    }
    else if (quickIndex.has_value() && character.statusEffects[*quickIndex].tier == kTrackingQuickTier)
    {
        change = runtime_.RemoveActorStatusEffect(session.sessionId, actorId, quickId);
    }
    else
    {
        return;
    }
    // A refused change leaves the state for the next movement or stance trigger.
    sends.insert(sends.end(), std::make_move_iterator(change.clientSends.begin()), std::make_move_iterator(change.clientSends.end()));
}

bool MapRuntimeInventory::ApplyGatheringAction(MapRuntimeResult& result, std::uint32_t sessionId)
{
    result.luaRuntimeStatus.executed = false;
    MapSession* session              = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character)
    {
        return false;
    }
    const auto          id             = MaskBattleCommandId(session->currentEventOwner);
    const auto          definition     = std::find_if(gatheringActions_.begin(), gatheringActions_.end(), [id](const GatheringAction& action)
                                                      {
                                             return action.id == id;
                                                      });
    const auto&         character      = *session->character;
    const auto          classId        = character.parameters.mainSkill;
    const auto          learned        = runtime_.LearnedCommandIds(character);
    const bool          acquired       = std::find(learned.begin(), learned.end(), id) != learned.end();
    const bool          equipped       = character.hotbar.classId == classId &&
                                         std::any_of(character.hotbar.entries.begin(), character.hotbar.entries.end(), [id](const CharacterHotbarEntry& entry)
                                                     {
                                          return entry.commandId == id;
                                                     });
    bool                succeeded      = true;
    const bool          supportedClass = (classId >= ClassId::Crp && classId <= ClassId::Cul) || (classId >= ClassId::Min && classId <= ClassId::Fsh);
    const std::uint64_t nowMillis      = CurrentMillisecondsUtc();
    const auto          readyAt        = session->battleCommandReadyAt.find(id);
    const bool          ready          = readyAt == session->battleCommandReadyAt.end() ||
                                         nowMillis >= readyAt->second;
    const auto          hotbarEntry    = std::find_if(
        session->character->hotbar.entries.begin(), session->character->hotbar.entries.end(), [id](const CharacterHotbarEntry& entry)
        {
            return entry.commandId == id;
        });
    const std::uint32_t nowSeconds  = CurrentSecondsUtc();
    const bool          hotbarReady = hotbarEntry == session->character->hotbar.entries.end() ||
                                      hotbarEntry->recastTime <= nowSeconds;
    if (definition != gatheringActions_.end() && runtime_.luaRuntime_ && supportedClass &&
        session->playerState == PlayerLifeState::Normal && acquired && equipped && ready && hotbarReady)
    {
        // Reserve the saved deadline before granting an effect that survives relog.
        const std::uint32_t recastEnd = nowSeconds + definition->recastSeconds;
        if (definition->recastSeconds != 0U)
        {
            const auto saved = EquipCommand(
                character.id, classId, hotbarEntry->hotbarSlot, id, recastEnd);
            if (!saved.Succeeded())
            {
                result.error     = MapRuntimeError::CharacterSaveFailed;
                const auto ended = runtime_.EndCurrentEvent(sessionId);
                result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
                return false;
            }
            session->battleCommandReadyAt[id] =
                nowMillis + static_cast<std::uint64_t>(definition->recastSeconds) * 1000U;
            hotbarEntry->recastTime = recastEnd;
            static_cast<void>(AppendCommandDetailForSelf(
                result.clientSends, character.id, hotbarEntry->hotbarSlot, definition->recastSeconds, recastEnd));
        }
        DolMethodScope dolMethodScope(
            runtime_.luaRuntime_, MakeDolMethodHandlerForSession(*session, session->currentEventOwner));
        const auto* zone        = runtime_.zoneRegistry_.GetZone(session->zoneId);
        result.luaRuntimeStatus = runtime_.luaRuntime_->FireGatheringAction(*session, session->zoneId, zone ? zone->zoneName : std::string_view{}, *definition);
        succeeded               = runtime_.ApplyLuaRuntimeStatus(result, *session, result.luaRuntimeStatus);
        RefreshGatheringTrackingSpeed(*session, result.clientSends);
    }
    const auto ended = runtime_.EndCurrentEvent(sessionId);
    result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
    return succeeded && ended.Succeeded();
}

bool MapRuntimeInventory::RevealTruthGatheringPoint(MapSession& session, std::string_view searchType, int maxGrade, bool exactGrade)
{
    if (!session.character || session.character->currentPrivateArea || !runtime_.luaRuntime_ || runtime_.outerGenericVars_ || maxGrade < 1)
    {
        return false;
    }
    const auto catalog = runtime_.luaRuntime_->GetGatheringCatalog();
    if (!catalog || !catalog->Policy())
    {
        return false;
    }
    const auto& character = *session.character;
    const auto  playerId  = character.id;
    const auto  zoneId    = character.EffectiveZoneId();
    const auto  classId   = gathering::GatheringClassForType(gathering::NormalizeGatheringType(searchType));
    if (classId == kNoClassId || character.parameters.mainSkill != classId)
    {
        return false;
    }
    const auto                                    fishing  = runtime_.luaRuntime_->GetFishingCatalog();
    const auto                                    bindings = runtime_.luaRuntime_->GatheringPointActorBindings();
    std::vector<const gathering::GatheringPoint*> candidates;
    for (const auto& binding : bindings)
    {
        const auto point = catalog->PointById(binding.pointId);
        if (binding.zoneId == zoneId && point && point->zoneId == zoneId && !point->guildlevePrivateOnly &&
            (point->hidden || point->requiresTruth) && point->classId == classId &&
            (fishing ? catalog->IsPointUsable(*point, *fishing) : catalog->IsPointUsable(*point)))
        {
            candidates.push_back(point);
        }
    }
    const auto&                      selected = session.truthGatheringNodes.Select(playerId, zoneId, searchType, maxGrade, exactGrade, *catalog->Policy(), candidates);
    const gathering::GatheringPoint* nearest  = nullptr;
    double                           distance = std::numeric_limits<double>::infinity();
    for (const auto id : selected)
    {
        const auto point = catalog->PointById(id);
        if (!point || point->classId != classId || character.classLevels.GetLevelForClassId(classId).value_or(0) < point->minLevel)
        {
            continue;
        }
        const auto next = point->DistanceSquared(static_cast<float>(character.position.x), static_cast<float>(character.position.z));
        if (next < distance || (next == distance && nearest && point->id < nearest->id))
        {
            nearest  = point;
            distance = next;
        }
    }
    if (!nearest)
    {
        return false;
    }
    const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](const auto& row)
                                      {
                                          return row.zoneId == zoneId && row.pointId == nearest->id;
                                      });
    if (binding == bindings.end())
    {
        return false;
    }
    const auto actor = std::find_if(runtime_.forcedInstanceActorSpawn_.begin(), runtime_.forcedInstanceActorSpawn_.end(), [&](const auto& row)
                                    {
                                        return row.actorId == binding->actorId && row.zoneId == zoneId && !row.isPrivateArea && row.privateAreaName.empty();
                                    });
    if (actor == runtime_.forcedInstanceActorSpawn_.end())
    {
        return false;
    }
    std::vector<protocol::SubPacket> packets;
    const auto                       old  = session.truthGatheringNodes.Reveal();
    const bool                       live = session.truthGatheringNodes.IsRevealed(playerId, zoneId, nearest->id);
    if (old && (old->actorId != binding->actorId || !live) && IsActorStreamed(session, old->actorId))
    {
        auto       remove   = protocol::map::BuildRemoveActorPacket(old->actorId);
        const auto oldPoint = catalog->PointById(old->pointId);
        if (!remove || !AppendGatheringActorMarkerClear(packets, playerId, old->actorId, oldPoint ? oldPoint->actorClassId : 0U))
        {
            return false;
        }
        packets.push_back(std::move(*remove));
    }
    const bool missing = std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), binding->actorId) == session.streamedActorIds.end();
    if (!live || missing)
    {
        auto plan = BuildViewerScriptActorSpawnAndInitPlan(*actor, session, runtime_.luaRuntime_);
        if (!plan.Succeeded())
        {
            return false;
        }
        for (auto& entry : plan.entries)
        {
            if (!entry.packet)
            {
                return false;
            }
            packets.push_back(std::move(*entry.packet));
        }
    }
    // Publish the lease only after full publication and any previous removal prepare.
    session.truthGatheringNodes.Publish(playerId, zoneId, nearest->id, binding->actorId, *catalog->Policy());
    if (old && old->actorId != binding->actorId)
    {
        std::erase(session.streamedActorIds, old->actorId);
        std::erase(session.streamedTruthGatheringActorIds, old->actorId);
    }
    if (missing)
    {
        session.streamedActorIds.push_back(binding->actorId);
    }
    if (std::find(session.streamedTruthGatheringActorIds.begin(), session.streamedTruthGatheringActorIds.end(), binding->actorId) == session.streamedTruthGatheringActorIds.end())
    {
        session.streamedTruthGatheringActorIds.push_back(binding->actorId);
    }
    if (!packets.empty())
    {
        session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(packets.begin()), std::make_move_iterator(packets.end()));
        session.pendingTruthRevealOutput = true;
    }
    return true;
}

bool MapRuntimeInventory::CompleteGatheringNode(MapSession& session, std::uint64_t dolSessionId, bool publish)
{
    const auto pending = std::find_if(session.pendingGatheringNodeCompletions.begin(), session.pendingGatheringNodeCompletions.end(), [dolSessionId](const auto& row)
                                      {
                                          return row.sessionId == dolSessionId;
                                      });
    if (pending == session.pendingGatheringNodeCompletions.end())
    {
        return true;
    }
    const auto catalog = runtime_.luaRuntime_ ? runtime_.luaRuntime_->GetGatheringCatalog() : nullptr;
    const auto spent   = catalog ? catalog->PointById(pending->pointId) : nullptr;
    if (!session.character || !spent || !catalog->Policy())
    {
        return false;
    }
    std::vector<const gathering::GatheringPoint*> candidates;
    const auto                                    fishing  = runtime_.luaRuntime_->GetFishingCatalog();
    const auto                                    bindings = runtime_.luaRuntime_->GatheringPointActorBindings();
    for (const auto& binding : bindings)
    {
        const auto point = catalog->PointById(binding.pointId);
        if (binding.zoneId == pending->zoneId && !binding.hidden && !binding.requiresTruth &&
            point && point->zoneId == pending->zoneId && !point->guildlevePrivateOnly && !point->hidden && !point->requiresTruth &&
            std::none_of(session.pendingGatheringNodeCompletions.begin(), session.pendingGatheringNodeCompletions.end(), [&](const auto& other)
                         {
                             return other.sessionId != dolSessionId && other.zoneId == pending->zoneId && other.pointId == point->id;
                         }) &&
            (fishing ? catalog->IsPointUsable(*point, *fishing) : catalog->IsPointUsable(*point)))
        {
            candidates.push_back(point);
        }
    }
    const auto                       playerId    = session.character->id;
    const auto                       replacement = spent->hidden || spent->requiresTruth
                                                       ? std::nullopt
                                                       : session.normalGatheringNodes.ReplacementFor(playerId, pending->zoneId, *spent, *catalog->Policy(), candidates);
    std::vector<protocol::SubPacket> spawnPackets;
    std::uint32_t                    replacementActorId = 0;
    const bool                       inZone             = publish && session.character->EffectiveZoneId() == pending->zoneId &&
                                                          !session.character->currentPrivateArea.has_value();
    if (replacement)
    {
        const auto binding = std::find_if(bindings.begin(), bindings.end(), [&](const auto& row)
                                          {
                                              return row.zoneId == pending->zoneId && row.pointId == *replacement;
                                          });
        if (binding == bindings.end())
        {
            return false;
        }
        replacementActorId = binding->actorId;
        const auto actor   = std::find_if(runtime_.forcedInstanceActorSpawn_.begin(), runtime_.forcedInstanceActorSpawn_.end(), [&](const auto& row)
                                          {
                                            return row.actorId == replacementActorId && row.zoneId == pending->zoneId && row.privateAreaName.empty();
                                          });
        if (actor == runtime_.forcedInstanceActorSpawn_.end())
        {
            return false;
        }
        if (inZone && DistanceSqXz(actor->position, session.character->position) <= kActorStreamRadiusYalms * kActorStreamRadiusYalms &&
            !IsActorStreamed(session, replacementActorId))
        {
            auto plan = BuildViewerScriptActorSpawnAndInitPlan(*actor, session, runtime_.luaRuntime_);
            if (!plan.Succeeded())
            {
                return false;
            }
            for (auto& entry : plan.entries)
            {
                if (!entry.packet)
                {
                    return false;
                }
                spawnPackets.push_back(std::move(*entry.packet));
            }
        }
    }
    std::vector<protocol::SubPacket> removalPackets;
    if (inZone && IsActorStreamed(session, pending->actorId) && pending->removePacket)
    {
        if (!AppendGatheringActorMarkerClear(removalPackets, playerId, pending->actorId, spent->actorClassId))
        {
            return false;
        }
        removalPackets.push_back(*pending->removePacket);
    }
    // All actor packets are pending before membership or final output changes.
    // A failed publication retries this completion only, never its saved award.
    if (replacement && !session.normalGatheringNodes.ActivateReplacement(playerId, pending->zoneId, *replacement))
    {
        return false;
    }
    if (replacement)
    {
        std::erase_if(session.depletedGatheringPoints, [&](const auto& depleted)
                      {
                          return depleted.zoneId == pending->zoneId && depleted.pointId == *replacement;
                      });
    }
    session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(removalPackets.begin()), std::make_move_iterator(removalPackets.end()));
    std::erase(session.streamedActorIds, pending->actorId);
    std::erase(session.streamedTruthGatheringActorIds, pending->actorId);
    if (!spawnPackets.empty())
    {
        session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(spawnPackets.begin()), std::make_move_iterator(spawnPackets.end()));
        session.streamedActorIds.push_back(replacementActorId);
    }
    session.pendingGatheringNodeCompletions.erase(pending);
    return true;
}

void MapRuntimeInventory::ReconcileGatheringNodeCompletions(MapSession& session, bool publish)
{
    for (;;)
    {
        const auto pending = std::find_if(session.pendingGatheringNodeCompletions.begin(), session.pendingGatheringNodeCompletions.end(), [&](const auto& row)
                                          {
                                              return !publish || row.eventOwner == session.currentEventOwner;
                                          });
        if (pending == session.pendingGatheringNodeCompletions.end() || !CompleteGatheringNode(session, pending->sessionId, publish))
        {
            break;
        }
    }
}

} // namespace bahamut::map
