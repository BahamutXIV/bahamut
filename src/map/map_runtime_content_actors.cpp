#include "map_runtime.h"

#include "actor/actor_event_conditions.h"
#include "ai/helpers/target_find.h"
#include "battle/battle_command_state_machine.h"
#include "battle/body_radius.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/enums/action.h"
#include "data/enums/modifier.h"
#include "data/enums/status_effect.h"
#include "hash/murmur2.h"
#include "lua/fishing_catalog.h"
#include "lua/gathering_catalog.h"
#include "map_runtime_internal.h"
#include "mob/mob_behavior.h"
#include "mob/mob_parts.h"
#include "mob/monster_speeds.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "protocol/game/s2c/0x00cf_move_actor_to_position.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/sub_packet.h"
#include "utils/mobutils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendMobCombatExit;
using runtime_detail::AppendMobSkillReadies;
using runtime_detail::AppendNpcChantClear;
using runtime_detail::AppendUniqueActorId;
using runtime_detail::AttachContentActorSpawnMetadata;
using runtime_detail::CastChantId;
using runtime_detail::HasContentActor;
using runtime_detail::IsHardPrivateContent;
using runtime_detail::kSilentDeathDrainAnimationId;
using runtime_detail::MakeContentActorSpawnDefinition;
using runtime_detail::ResolveContentBattleParameters;
using runtime_detail::RollSourceMobLevel;
using runtime_detail::SamePosition;
using runtime_detail::ScaleGuildlevePartyStats;
using runtime_detail::SpellCastChantId;

namespace runtime_detail
{

[[nodiscard]] bool NearlyEqual(double left, double right)
{
    const double diff = left > right ? left - right : right - left;
    return diff < 0.0001;
}

[[nodiscard]] bool SamePosition(
    const CharacterPosition& left,
    const CharacterPosition& right)
{
    return NearlyEqual(left.x, right.x) && NearlyEqual(left.y, right.y) && NearlyEqual(left.z, right.z) && NearlyEqual(left.rotation, right.rotation);
}

} // namespace runtime_detail

[[nodiscard]] MapContentActorState* FindContentActor(
    MapSession&   session,
    std::uint32_t actorId)
{
    for (MapContentAreaState& contentArea : session.contentAreas)
    {
        const auto found = std::find_if(
            contentArea.spawnedActors.begin(),
            contentArea.spawnedActors.end(),
            [actorId](const MapContentActorState& actor)
            {
                return actor.actorId == actorId;
            });
        if (found != contentArea.spawnedActors.end())
        {
            return &*found;
        }
    }

    return nullptr;
}

// A finished area frees its instance slot, so a later run takes the same actor
// ids. A row left in the finished area would answer for the new actor.
void ForgetFinishedContentActor(MapSession& session, const std::uint32_t actorId)
{
    for (MapContentAreaState& contentArea : session.contentAreas)
    {
        if (contentArea.isFinished)
        {
            std::erase_if(contentArea.spawnedActors, [actorId](const MapContentActorState& actor)
                          {
                              return actor.actorId == actorId;
                          });
            std::erase(contentArea.spawnedActorIds, actorId);
        }
    }
}

bool MapRuntime::ApplyLuaContentAreaSpawnActor(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0 || action.contentActorClassId == 0 || action.contentActorUniqueId.empty())
    {
        return FailLuaAction(result, status, "ContentAreaSpawnActor");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaSpawnActor");
    }

    MapContentAreaState* contentArea = FindContentArea(*session, action.contentAreaId);
    if (contentArea == nullptr || contentArea->isFinished || contentArea->ownerSessionId != status.sessionId)
    {
        return FailLuaAction(result, status, "ContentAreaSpawnActor");
    }

    if (action.contentActorClassId == 1200040)
    {
        // The result continuation runs after endEvent, so bind its live instance and signal park.
        const auto*   master      = FindGuildleveDirector(*session, contentArea->guildleveDirectorActorId);
        const auto*   entry       = FindRegionalGuildleve(*session, contentArea->guildleveId);
        std::uint32_t nextOrdinal = 1;
        for (const auto& actor : contentArea->spawnedActors)
        {
            const auto member = actor.actorId & kContentActorMemberMask;
            if (member > kContentSpawnActorNumberBase)
            {
                const auto ordinal = member - kContentSpawnActorNumberBase;
                if (actor.actorId == MakeContentSpawnActorId(contentArea->parentZoneId, contentArea->instanceSlot, ordinal))
                {
                    nextOrdinal = std::max(nextOrdinal, ordinal + 1);
                }
            }
        }
        if (!session->character || contentArea->guildleveId == 0 || master == nullptr || entry == nullptr ||
            !master->isOwned || master->guildleve->guildleveId != contentArea->guildleveId ||
            master->guildleve->attemptCount != contentArea->guildleveAttemptCount ||
            master->guildleve->pendingTerminalJournal ||
            master->guildleve->phase != MapDirectorState::Guildleve::Phase::Completed ||
            entry->attemptCount != contentArea->guildleveAttemptCount ||
            entry->state != CharacterRegionalGuildleve::AttemptState::Completed ||
            status.hook != MapLuaHookKind::Event ||
            (!contentArea->guildleveOwnerRemoved && !CharacterInContentScope(*session, *contentArea)) ||
            !session->backgroundCoroutineWait ||
            session->backgroundCoroutineWait->actorId != session->character->id ||
            session->backgroundCoroutineWait->signalName != "battleComplete" ||
            nextOrdinal > kContentActorMemberMask - kContentSpawnActorNumberBase ||
            action.actorId != MakeContentSpawnActorId(contentArea->parentZoneId, contentArea->instanceSlot, nextOrdinal) ||
            action.contentActorUniqueId != "GuildleveWarpPoint" ||
            !SamePosition(action.contentActorPosition, session->character->position))
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        const auto existing = std::find_if(contentArea->spawnedActors.begin(), contentArea->spawnedActors.end(), [](const MapContentActorState& actor)
                                           {
                                               return actor.actorClassId == 1200040;
                                           });
        if (existing != contentArea->spawnedActors.end())
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
    }

    std::optional<GuildleveGatherSourceBinding> gatheringSource;
    if (contentArea->guildleveId != 0 && (action.contentActorClassId == gathering::kActorMine || action.contentActorClassId == gathering::kActorQuarry || action.contentActorClassId == gathering::kActorLog || action.contentActorClassId == gathering::kActorHarvest || action.contentActorClassId == gathering::kActorFish || action.contentActorClassId == gathering::kActorSpearfish))
    {
        using Mode             = data::guildleves::ObjectiveMode;
        const auto  definition = luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(contentArea->guildleveId) : std::nullopt;
        const auto* master     = FindGuildleveDirector(*session, contentArea->guildleveDirectorActorId);
        const auto* journal    = FindRegionalGuildleve(*session, contentArea->guildleveId);
        const auto  catalog    = luaRuntime_ ? luaRuntime_->GetGatheringCatalog() : nullptr;
        if (!session->character || !definition || !definition->catalog.placement || !catalog || !master || !journal || !master->isOwned ||
            !contentArea->registrationGeneration || !master->registrationGeneration || contentArea->starterActorId != session->ActorId() ||
            master->guildleve->phase != MapDirectorState::Guildleve::Phase::Started || master->guildleve->pendingTerminalJournal ||
            master->guildleve->guildleveId != contentArea->guildleveId || master->guildleve->attemptCount != contentArea->guildleveAttemptCount ||
            journal->attemptCount != contentArea->guildleveAttemptCount || journal->state != CharacterRegionalGuildleve::AttemptState::Active ||
            master->guildleve->selectedDifficulty > 4 || definition->contentScript != contentArea->contentScript)
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        const auto& placement = *definition->catalog.placement;
        if (!placement.gatheringSources || placement.contentAreaName != contentArea->areaName ||
            (placement.objectiveMode != Mode::GatherItems && placement.objectiveMode != Mode::GatherPoints))
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        const data::guildleves::GatheringSource* selected = nullptr;
        for (std::size_t index = 0; index < placement.gatheringSources->size(); ++index)
        {
            const auto& source = (*placement.gatheringSources)[index];
            if (action.contentActorUniqueId == "guildleve_" + std::to_string(contentArea->guildleveId) + "_source_" + std::to_string(index + 1) &&
                source.actorClassId == action.contentActorClassId && SamePosition(action.contentActorPosition, { source.x, source.y, source.z, 0 }))
            {
                selected = &source;
            }
        }
        const auto member  = action.actorId & kContentActorMemberMask;
        const auto ordinal = member > kContentSpawnActorNumberBase ? member - kContentSpawnActorNumberBase : 0;
        if (!ordinal || action.actorId != MakeContentSpawnActorId(contentArea->parentZoneId, contentArea->instanceSlot, ordinal) ||
            !selected || selected->aimSlot >= 4 || journal->aimTargets[selected->aimSlot] == 0 ||
            std::any_of(contentArea->spawnedActors.begin(), contentArea->spawnedActors.end(), [&](const auto& actor)
                        {
                            return actor.uniqueId == action.contentActorUniqueId || actor.actorId == action.actorId;
                        }))
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        const auto* point = catalog->PointById(selected->catalogPointId);
        if (!point || point->zoneId != contentArea->parentZoneId || point->actorClassId != selected->actorClassId || point->classId != ClassIdFromValue(definition->catalog.skill) ||
            !std::isfinite(selected->radius) || selected->radius <= 0 || !selected->gradeByDifficulty[master->guildleve->selectedDifficulty])
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        const auto actorBindings = luaRuntime_->GatheringPointActorBindings();
        // Private-only sources borrow class metadata without allocating an ambient actor.
        // The owned spawn replaces all actor, zone, instance and placement identities.
        const auto spawnRow = std::find_if(forcedInstanceActorSpawn_.begin(), forcedInstanceActorSpawn_.end(), [&](const auto& actor)
                                           {
                                               if (actor.actorClassId != selected->actorClassId || actor.isPrivateArea)
                                               {
                                                   return false;
                                               }
                                               return std::any_of(actorBindings.begin(), actorBindings.end(), [&](const auto& binding)
                                                                  {
                                                                      return binding.actorId == actor.actorId &&
                                                                             (point->guildlevePrivateOnly || (binding.pointId == point->id && binding.zoneId == point->zoneId));
                                                                  });
                                           });
        if (spawnRow == forcedInstanceActorSpawn_.end())
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        GuildleveGatherSourceBinding binding;
        binding.point            = *point;
        binding.point.posX       = static_cast<float>(selected->x);
        binding.point.posY       = static_cast<float>(selected->y);
        binding.point.posZ       = static_cast<float>(selected->z);
        binding.point.radius     = static_cast<float>(selected->radius);
        binding.point.grade      = selected->gradeByDifficulty[master->guildleve->selectedDifficulty];
        binding.guildleveId      = contentArea->guildleveId;
        binding.attemptCount     = contentArea->guildleveAttemptCount;
        binding.aimSlot          = selected->aimSlot;
        binding.difficulty       = static_cast<std::uint8_t>(master->guildleve->selectedDifficulty);
        binding.itemAcquisition  = placement.objectiveMode == Mode::GatherItems;
        binding.objectiveItemId  = std::array<std::uint32_t, 4>{ definition->catalog.item1, definition->catalog.item2, definition->catalog.item3, definition->catalog.item4 }[selected->aimSlot];
        binding.areaGeneration   = contentArea->registrationGeneration;
        binding.masterGeneration = master->registrationGeneration;
        binding.spawn            = *spawnRow;
        if (binding.itemAcquisition && !binding.objectiveItemId)
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        if (point->classId == gathering::kClassFisher)
        {
            const auto fishingCatalog = luaRuntime_->GetFishingCatalog();
            const auto mode           = point->commandId == gathering::kCommandSpearfish ? fishing::FishingMode::Spearfishing : fishing::FishingMode::Rod;
            if (!fishingCatalog)
            {
                return FailLuaAction(result, status, "ContentAreaSpawnActor");
            }
            const auto area = std::find_if(fishingCatalog->Areas().begin(), fishingCatalog->Areas().end(), [&](const auto& candidate)
                                           {
                                               return candidate.zoneId == point->zoneId && candidate.placeId == point->placeId && candidate.grade == point->grade && fishingCatalog->IsAreaUsable(candidate, mode);
                                           });
            if (area == fishingCatalog->Areas().end())
            {
                return FailLuaAction(result, status, "ContentAreaSpawnActor");
            }
            binding.fishingArea          = *area;
            binding.fishingArea->grade   = binding.point.grade;
            binding.fishingArea->anchorX = binding.point.posX;
            binding.fishingArea->anchorZ = binding.point.posZ;
        }
        else if (!catalog->IsPointUsable(*point))
        {
            return FailLuaAction(result, status, "ContentAreaSpawnActor");
        }
        gatheringSource = std::move(binding);
    }

    const std::uint32_t actorNumber =
        static_cast<std::uint32_t>(contentArea->spawnedActors.size() + 1);

    MapContentActorState contentActor;
    contentActor.contentAreaId         = contentArea->contentAreaId;
    contentActor.actorNumber           = actorNumber;
    contentActor.actorId               = action.actorId;
    contentActor.actorClassId          = action.contentActorClassId;
    contentActor.actorState            = 0;
    contentActor.uniqueId              = action.contentActorUniqueId;
    contentActor.position              = action.contentActorPosition;
    contentActor.animationId           = action.contentActorAnimationId;
    contentActor.customDisplayName     = action.contentActorDisplayName;
    contentActor.guildleveGatherSource = std::move(gatheringSource);
    ForgetFinishedContentActor(*session, action.actorId);
    session->RegisterContentActor(contentActor);
    AttachContentActorSpawnMetadata(*contentArea, contentActor, mobSpawnPoints_);
    contentArea->spawnedActors.push_back(std::move(contentActor));
    static_cast<void>(AppendUniqueActorId(contentArea->spawnedActorIds, action.actorId));
    return true;
}

bool MapRuntime::ApplyLuaContentAreaSpawnBattleNpc(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.battleNpcId == 0 || action.battleNpcPoolId == 0 || action.actorId == 0 || action.contentActorClassId == 0 || action.contentActorUniqueId.empty() || !action.hasContentAreaId)
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }

    // A finished area has already released its slot, so its ids are free for
    // the next instance and must not be spawned into again.
    MapContentAreaState* contentArea = FindContentArea(*session, action.contentAreaId);
    if (contentArea == nullptr || contentArea->isFinished)
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }

    const MapContentBattleSpawnPoint* spawnPoint =
        mobSpawnPoints_.Find(
            contentArea->parentZoneId,
            contentArea->areaName,
            action.battleNpcId);
    if (spawnPoint == nullptr || action.actorId != MakeContentBattleNpcActorId(spawnPoint->zoneId, contentArea->instanceSlot, ContentBattleNpcMemberNumber(*spawnPoint)) || action.battleNpcPoolId != spawnPoint->battleNpcPoolId || action.contentActorClassId != spawnPoint->actorClassId || action.contentActorUniqueId != spawnPoint->uniqueId || !SamePosition(action.contentActorPosition, spawnPoint->position))
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }
    std::uint16_t selectedLevel = spawnPoint->maxLevel > spawnPoint->level
                                      ? RollSourceMobLevel(
                                            spawnPoint->level, spawnPoint->maxLevel)
                                      : spawnPoint->level;
    if (action.contentActorLevelOverride != 0U)
    {
        selectedLevel = action.contentActorLevelOverride;
    }
    // Companion spawn records are keyed by class, so keep overrides in that class band.
    const bool overridesClass = action.contentActorClassOverride != 0U;
    if (overridesClass &&
        (action.contentActorClassOverride < kSnpcCompanionClassFirst ||
         action.contentActorClassOverride > kSnpcCompanionClassLast))
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }
    const std::uint32_t actorClassId =
        overridesClass ? action.contentActorClassOverride : spawnPoint->actorClassId;
    std::pair<std::uint32_t, std::uint32_t> partyScaling{ 100, 100 };
    if (contentArea->guildleveId != 0 && spawnPoint->isHostile)
    {
        const auto  definition = luaRuntime_->FindGuildleveDefinition(contentArea->guildleveId);
        const auto* owner      = FindGuildleveDirector(*session, contentArea->guildleveDirectorActorId);
        if (!definition || !definition->catalog.placement || owner == nullptr ||
            owner->guildleve->attemptCount != contentArea->guildleveAttemptCount ||
            owner->guildleve->selectedDifficulty > 4)
        {
            return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
        }
        // Stars raise the enemy level, and the battle parameters follow the raised level.
        selectedLevel = static_cast<std::uint16_t>(selectedLevel + data::guildleves::MobLevelBonus(definition->catalog, owner->guildleve->selectedDifficulty));
        partyScaling  = data::guildleves::PartyScalingPercent(contentArea->guildleveId, static_cast<std::uint32_t>(1 + contentArea->participants.size()));
    }
    std::optional<MobParameters> parameters =
        ResolveContentBattleParameters(
            *spawnPoint,
            selectedLevel,
            IsHardPrivateContent(*contentArea),
            false);
    if (!parameters.has_value())
    {
        SetLuaActionFailure(result, status, "ContentAreaSpawnBattleNpc");
        return false;
    }
    ScaleGuildlevePartyStats(*parameters, partyScaling.first, partyScaling.second);

    MapContentActorState contentActor;
    contentActor.contentAreaId   = contentArea->contentAreaId;
    contentActor.actorNumber     = spawnPoint->battleNpcId;
    contentActor.actorId         = action.actorId;
    contentActor.actorClassId    = actorClassId;
    contentActor.battleNpcId     = spawnPoint->battleNpcId;
    contentActor.battleNpcPoolId = spawnPoint->battleNpcPoolId;
    contentActor.actorState      = 0;
    contentActor.isBattleNpc     = true;
    // Content rosters use hostility for allegiance, not automatic aggression.
    contentActor.isHostile         = spawnPoint->allegiance.has_value()
                                         ? *spawnPoint->allegiance != kPlayerTargetingAllegiance
                                         : spawnPoint->isHostile;
    contentActor.uniqueId          = std::string(spawnPoint->uniqueId);
    contentActor.position          = spawnPoint->position;
    contentActor.hp                = parameters->hpMax;
    contentActor.hpMax             = parameters->hpMax;
    contentActor.mp                = parameters->mpMax;
    contentActor.mpMax             = parameters->mpMax;
    contentActor.level             = selectedLevel;
    contentActor.customDisplayName = action.contentActorDisplayName;
    AttachContentActorSpawnMetadata(*contentArea, contentActor, mobSpawnPoints_);
    if (contentArea->guildleveId != 0)
    {
        const auto definition = luaRuntime_->FindGuildleveDefinition(contentArea->guildleveId);
        if (!definition || !definition->catalog.placement)
        {
            return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
        }
        const auto& markers = definition->catalog.placement->markers;
        const auto  marker  = std::find_if(markers.begin(), markers.end(), [spawnPoint](const auto& candidate)
                                           {
                                             return candidate.anchorBattleNpcId == spawnPoint->battleNpcId;
                                           });
        if (marker != markers.end())
        {
            constexpr double kMarkerAnchorTolerance = 0.01;
            if (contentActor.isHostile || marker->zoneId != contentArea->parentZoneId ||
                std::abs(spawnPoint->position.x - marker->x) > kMarkerAnchorTolerance ||
                std::abs(spawnPoint->position.y - marker->y) > kMarkerAnchorTolerance ||
                std::abs(spawnPoint->position.z - marker->z) > kMarkerAnchorTolerance)
            {
                return FailLuaAction(result, status, "Guildleve circle anchor differs from its authored marker");
            }
            if (!contentActor.eventConditions)
            {
                contentActor.eventConditions.emplace();
            }
            contentActor.eventConditions->pushWithCircleEventConditions.push_back({ "guildleveArea" + std::to_string(marker->index), static_cast<float>(marker->radius), true, true, true });
        }
    }
    // A repeating add respawns under its old id.
    // Its defeated row gives way so the next death is recorded.
    std::erase_if(contentArea->spawnedActors, [&action](const MapContentActorState& actor)
                  {
                      return actor.actorId == action.actorId && actor.isDefeated;
                  });
    ForgetFinishedContentActor(*session, action.actorId);
    session->RegisterContentActor(contentActor);
    contentArea->spawnedActors.push_back(std::move(contentActor));
    static_cast<void>(AppendUniqueActorId(contentArea->spawnedActorIds, action.actorId));

    // Instance-unique ids mean an occupied row is a leak from an earlier run,
    // so name it and take the row rather than inheriting its combat state.
    const MobState* stale     = mobs_.Get(action.actorId);
    const bool      reusedRow = stale != nullptr;
    if (reusedRow)
    {
        ShowInfoFmt(
            "content area: spawn reused a live mob row sessionId={} contentAreaId={} actorId={:#010x} previousOwnerSessionId={} previousContentAreaId={} sameOwner={}",
            status.sessionId,
            contentArea->contentAreaId,
            action.actorId,
            stale->owningSessionId,
            stale->owningContentAreaId,
            stale->owningSessionId == contentArea->ownerSessionId &&
                stale->owningContentAreaId == contentArea->contentAreaId);
    }

    MobState& mob = mobs_.GetOrCreate(action.actorId);
    if (reusedRow)
    {
        mob.enmity.Reset();
        for (const StatusEffect& effect : mob.statusEffects.Effects())
        {
            const std::uint32_t storedStatusId = ToRawEffectId(effect.id);
            const std::uint32_t fullStatusId   = storedStatusId >= kCharacterStatusEffectIdBase
                                                     ? storedStatusId
                                                     : kCharacterStatusEffectIdBase + storedStatusId;
            FireMobStatusModifierHook(mob, effect, fullStatusId, -1);
        }
        mob.statusEffects.RemoveAll();
        mob.statusModifierRecords.clear();
        mob.parts               = MobPartState{};
        mob.activeBattleCommand = BattleCommandStateMachine{};
        mob.activeSkillRequest.reset();
        mob.skillResolveMillis  = 0U;
        mob.skillSelectionIndex = 0U;
        mob.skillReadyAt.clear();
        mob.readyingSkill = false;
        mob.casting       = false;
        mob.castStartMs   = 0;
        mob.nextCastMs    = 0;
        mob.castTarget.reset();
        mob.spellReadyAt.clear();
        mob.deathMillis                  = 0;
        mob.tp                           = 0U;
        mob.movementStepCount            = 0;
        mob.minimumHpLock                = false;
        mob.minimumHp                    = 1U;
        mob.isAttackable                 = true;
        mob.keepsEnmityWhileUnattackable = false;
        mob.subStatGuard                 = 0U;
        mob.scriptChant                  = 0U;
        mob.noMove                       = false;
        mob.autoAttacks.clear();
        mob.lastSentRotation.reset();
        // A stale tick stamp makes the first movement tick compute a huge
        // delta and step the actor across the zone.
        mob.lastTickMillis = 0;
        mob.lastRegenerationMillis.reset();
        mob.lastNormalAttacker.reset();
        mob.lastNormalAttackerWorldGeneration = 0U;
    }

    mob.owningSessionId         = contentArea->ownerSessionId;
    mob.owningContentAreaId     = contentArea->contentAreaId;
    mob.loot                    = spawnPoint->loot;
    mob.noExperience            = spawnPoint->noExperience;
    mob.noAutoAttack            = false;
    mob.noCast                  = false;
    mob.standbackRange          = MobState{}.standbackRange;
    mob.isNotorious             = spawnPoint->poolIsNotorious;
    mob.hpPerMille              = spawnPoint->poolHpPerMille;
    mob.classId                 = actorClassId;
    const ActorGaitSpeeds gaits = ResolveActorGaitSpeeds(actorClassId);
    mob.walkSpeed               = gaits.walk;
    mob.movementSpeed           = gaits.run;
    mob.poolId                  = spawnPoint->battleNpcPoolId;
    mob.battleNpcId             = spawnPoint->battleNpcId;
    mob.currentJob              = spawnPoint->currentJob;
    mob.mobRaceId               = spawnPoint->mobRaceId;
    mob.zoneId                  = contentArea->parentZoneId;
    mob.homePosition            = spawnPoint->position;
    mob.position                = spawnPoint->position;
    // A leve mob without loot of its own drops its species' content list.
    if (const auto drops = contentMobDrops_.find(actorClassId); contentArea->guildleveId != 0 && !mob.loot && drops != contentMobDrops_.end())
    {
        mob.loot = drops->second;
    }
    if (const CharacterAppearance* appearance = LookupBattleNpcAppearance(actorClassId);
        appearance != nullptr)
    {
        mob.bodyRadius = battle::BodyRadius(*appearance, false);
    }
    else
    {
        mob.bodyRadius = battle::kDefaultBodyRadius;
    }
    mob.roamRadius = 0.0;
    ApplyMobParameters(*parameters, selectedLevel, mob);
    mob.combatDelayMs          = spawnPoint->combatDelayMs;
    mob.combatDamageMultiplier = spawnPoint->combatDamageMultiplier;
    mob.scriptDamageBase.reset();
    mob.poolId                   = spawnPoint->battleNpcPoolId;
    mob.currentJob               = spawnPoint->currentJob;
    mob.battleNpcId              = spawnPoint->battleNpcId;
    mob.tp                       = 0U;
    mob.isCaster                 = spawnPoint->isCaster;
    mob.skillListId              = spawnPoint->skillListId;
    mob.spellListId              = spawnPoint->spellListId;
    std::uint32_t behaviorListId = 0U;
    if (overridesClass)
    {
        // A companion preset fights with its weapon's class. A behavior whose list
        // is not seeded keeps auto-attack: a caster with no list would stand idle.
        const CharacterAppearance*        preset = LookupBattleNpcAppearance(actorClassId);
        const MobBehaviorCompanion* const behavior =
            preset != nullptr
                ? MobBehaviors().ResolveCompanion(preset->GetId(CharacterAppearanceSlot::MainHand))
                : nullptr;
        if (behavior != nullptr)
        {
            const std::uint32_t listId = MobBehaviors().Companions().listBase + behavior->classJob;
            if (behavior->caster && mobSpellLists_.Find(listId) != nullptr)
            {
                mob.spellListId = listId;
                mob.skillListId = 0U;
                mob.isCaster    = true;
                behaviorListId  = listId;
            }
            else if (!behavior->caster && mobSkillLists_.Find(listId) != nullptr)
            {
                mob.skillListId = listId;
                mob.spellListId = 0U;
                mob.isCaster    = false;
                behaviorListId  = listId;
            }
        }
    }
    mob.spellId     = spawnPoint->spellId;
    mob.spellDamage = spawnPoint->spellDamage;
    mob.spellRange  = spawnPoint->spellRange;
    mob.castMs      = spawnPoint->castMs;
    mob.recastMs    = spawnPoint->recastMs;
    mob.castType    = spawnPoint->castType;
    mob.ResetLinkState();
    mob.noLink              = false;
    mob.linkRadiusYalms     = kDefaultMobLinkRadiusYalms;
    mob.currentAIState      = MobAIState::Idle;
    mob.isHostile           = spawnPoint->isHostile;
    mob.allegiance          = spawnPoint->allegiance;
    mob.detectionRangeYalms = spawnPoint->detectionRange;
    mob.behaviorFlags       = MobBehaviorFlags::None;
    if (mob.isHostile && spawnPoint->detectionRange != 0U)
    {
        // A leve enemy detects by sight, whatever senses its pool lists.
        const std::uint8_t senses = contentArea->guildleveId != 0 || spawnPoint->detectionType == 0U ? 1U : spawnPoint->detectionType;
        mob.behaviorFlags         = MobBehaviorFlags::Aggressive |
                                    static_cast<MobBehaviorFlags>(senses << 1U);
    }
    ApplyMobSpawnModifiers(mob, spawnPoint->modifiers);

    ShowInfoFmt(
        "content area: spawn battle npc sessionId={} contentAreaId={} instanceId={:#x} actorId={:#010x} battleNpcId={} classId={} behaviorListId={}",
        status.sessionId,
        contentArea->contentAreaId,
        ContentInstanceIdOf(*contentArea),
        action.actorId,
        spawnPoint->battleNpcId,
        actorClassId,
        behaviorListId);

    if (contentArea->inPlace && !PresentInPlaceContentActor(*contentArea, contentArea->spawnedActors.back()))
    {
        return FailLuaAction(result, status, "ContentAreaSpawnBattleNpc");
    }
    return true;
}

bool MapRuntime::PresentInPlaceContentActor(
    MapContentAreaState&        contentArea,
    const MapContentActorState& actor)
{
    const ZoneDefinition* zone = zoneRegistry_.GetZone(contentArea.parentZoneId);
    if (zone == nullptr)
    {
        ShowWarningFmt("content area: no zone for in-place actor actorId={:#010x}", actor.actorId);
        return false;
    }
    std::optional<ScriptActorSpawnDefinition> definition = MakeContentActorSpawnDefinition(
        *zone, contentArea, actor, mobSpawnPoints_, LookupBattleNpcAppearance(actor.actorClassId));
    if (!definition.has_value())
    {
        ShowWarningFmt("content area: no spawn record for in-place actor actorId={:#010x} classId={} battleNpcId={}", actor.actorId, actor.actorClassId, actor.battleNpcId);
        return false;
    }
    if (const CharacterAppearance* appearance = LookupBattleNpcAppearance(actor.actorClassId))
    {
        definition->appearance = *appearance;
    }
    if (actor.eventConditions.has_value())
    {
        definition->eventConditions = actor.eventConditions;
    }
    if (const MobState* mob = mobs_.Get(actor.actorId); mob != nullptr && mob->hpMax != 0U)
    {
        definition->hp    = static_cast<std::uint16_t>(mob->hp);
        definition->hpMax = static_cast<std::uint16_t>(mob->hpMax);
        definition->mp    = static_cast<std::uint16_t>(mob->mp);
        definition->mpMax = static_cast<std::uint16_t>(mob->mpMax);
        definition->level = mob->level;
    }
    const ScriptActorSpawnPlan plan = BuildScriptActorSpawnAndInitPlan(*definition);
    if (!plan.Succeeded())
    {
        ShowWarningFmt("content area: in-place actor spawn plan failed actorId={:#010x}", actor.actorId);
        return false;
    }

    // The zone's continuous stream serves late arrivals while the actor lives.
    RemoveAmbientMobSpawn(actor.actorId);
    ambientMobSpawn_.push_back(*definition);

    const auto isDutyMember = [&contentArea](const std::uint32_t sessionId)
    {
        return sessionId == contentArea.ownerSessionId ||
               std::any_of(contentArea.participants.begin(), contentArea.participants.end(), [sessionId](const MapContentParticipant& participant)
                           {
                               return participant.sessionId == sessionId;
                           });
    };
    for (const std::uint32_t sessionId : players_.SessionsInZone(contentArea.parentZoneId))
    {
        MapSession* session = sessions_.GetSession(sessionId);
        // A loading client is reached by its zone-in spawn and the duty stream.
        if (session == nullptr || !session->character.has_value() || !session->zoneInComplete ||
            session->character->currentPrivateArea.has_value() || session->character->currentContentInstanceId != 0 ||
            std::find(session->streamedActorIds.begin(), session->streamedActorIds.end(), actor.actorId) != session->streamedActorIds.end())
        {
            continue;
        }
        const double deltaX = actor.position.x - session->character->position.x;
        const double deltaZ = actor.position.z - session->character->position.z;
        if (!isDutyMember(sessionId) && deltaX * deltaX + deltaZ * deltaZ > runtime_detail::kActorStreamRadiusYalms * runtime_detail::kActorStreamRadiusYalms)
        {
            continue;
        }
        std::vector<protocol::SubPacket> sends;
        for (const ScriptActorSpawnEntry& entry : plan.entries)
        {
            sends.push_back(*entry.packet);
        }
        session->streamedActorIds.push_back(actor.actorId);
        AppendPendingSessionSends(sessionId, std::move(sends));
    }
    return true;
}

bool MapRuntime::ApplyLuaContentAreaEngageBattleNpc(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (action.battleNpcId == 0 || session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "ContentAreaEngageBattleNpc");
    }

    // Battle NPC ids name a roster member, not an actor id. Only the caller's
    // own live instances may answer, or the engage crosses instances.
    const auto rosterActorId = [session](std::uint32_t battleNpcId) -> std::uint32_t
    {
        for (const MapContentAreaState& contentArea : session->contentAreas)
        {
            if (contentArea.isFinished)
            {
                continue;
            }
            for (const MapContentActorState& actor : contentArea.spawnedActors)
            {
                if (actor.isBattleNpc && actor.battleNpcId == battleNpcId)
                {
                    return actor.actorId;
                }
            }
        }
        return 0;
    };

    const std::uint32_t actorId = rosterActorId(action.battleNpcId);
    if (actorId == 0 || mobs_.Get(actorId) == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaEngageBattleNpc");
    }

    std::uint32_t targetActorId = session->character->id;
    if (action.targetBattleNpcId != 0)
    {
        targetActorId = rosterActorId(action.targetBattleNpcId);
        if (targetActorId == 0)
        {
            return FailLuaAction(result, status, "ContentAreaEngageBattleNpc");
        }
    }

    mobs_.GetOrCreate(actorId).enmity.AddEnmity(targetActorId, 30.0);
    return true;
}

bool MapRuntime::ApplyLuaContentActorSetHp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorSetHp");
    }

    // Content scripts drive roster players through the same setHP surface
    // (man0u101 finishRound restores the loser to full before the post-match
    // scene). Route any player actor id to the player sink.
    if (const MapSession* playerSession =
            sessions_.FindSessionByCharacterId(action.actorId);
        playerSession != nullptr && playerSession->character.has_value())
    {
        const std::uint32_t targetSessionId = playerSession->sessionId;
        EventRuntimeResult  playerResult =
            SetActorHp(targetSessionId, action.hpValue);
        if (targetSessionId == status.sessionId)
        {
            for (protocol::SubPacket& packet : playerResult.clientSends)
            {
                result.clientSends.push_back(std::move(packet));
            }
        }
        else
        {
            for (protocol::SubPacket& packet : playerResult.clientSends)
            {
                packet.header.targetId = targetSessionId;
            }
            AppendPendingSessionSends(targetSessionId, std::move(playerResult.clientSends));
        }
        return true;
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        return true;
    }

    MobState& mob = mobs_.GetOrCreate(action.actorId);

    if (action.hpValue == 0U)
    {
        const MapSession*   session = sessions_.GetSession(status.sessionId);
        const std::uint32_t killerActorId =
            (session != nullptr && session->character.has_value())
                ? session->character->id
                : 0U;
        MapMobDamageResult damage =
            DamageMob(action.actorId, killerActorId, mob.Hp(), DamageActionType::ScriptKill, false, 1U, false, false, 0U, true, true);
        // No killing blow follows a script kill, so a silent hit from the
        // killer stands in for it and applies the queued death.
        if (damage.retailKo && damage.deathStateIndex.has_value() &&
            *damage.deathStateIndex + damage.deathStateCount <= damage.clientSends.size())
        {
            protocol::map::CommandResult drain;
            drain.targetId = action.actorId;
            if (std::optional<protocol::SubPacket> hit = protocol::map::BuildCommandResultX01Packet(
                    killerActorId != 0U ? killerActorId : action.actorId, kSilentDeathDrainAnimationId, 0U, drain))
            {
                damage.clientSends.insert(
                    damage.clientSends.begin() + static_cast<std::ptrdiff_t>(*damage.deathStateIndex + damage.deathStateCount),
                    std::move(*hit));
            }
        }
        for (protocol::SubPacket& packet : damage.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
        // Without the HP 0 update the client keeps the corpse's nameplate and HP bar.
        static_cast<void>(AppendActorStateAtQuicklyForAll(result.clientSends, action.actorId));
        return true;
    }

    mob.SetHp(std::min(action.hpValue, mob.HpMax()));
    if (MapSession* session = sessions_.GetSession(status.sessionId); session != nullptr)
    {
        if (MapContentActorState* contentActor = FindContentActor(*session, action.actorId);
            contentActor != nullptr)
        {
            contentActor->hp = mob.Hp();
        }
    }
    static_cast<void>(AppendActorStateAtQuicklyForAll(result.clientSends, action.actorId));
    return true;
}

bool MapRuntime::ApplyLuaContentActorMoveTo(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorMoveTo");
    }

    MobState* mob = nullptr;
    if (mobs_.Get(action.actorId) != nullptr)
    {
        mob = &mobs_.GetOrCreate(action.actorId);
        if (mob->currentAIState == MobAIState::Dead)
        {
            return true;
        }
        mob->position         = action.destinationPosition;
        mob->lastSentRotation = action.destinationPosition.rotation;
        // A runner's post moves with it, so it does not leash back to its spawn.
        if (IsGuildleveEnemy(*mob))
        {
            mob->homePosition = action.destinationPosition;
        }
    }

    MapContentActorState* contentActor = nullptr;
    if (MapSession* session = sessions_.GetSession(status.sessionId); session != nullptr)
    {
        contentActor = FindContentActor(*session, action.actorId);
        if (contentActor != nullptr)
        {
            contentActor->position = action.destinationPosition;
        }
    }

    const bool scriptActor =
        scriptActorLookup_ != nullptr &&
        scriptActorLookup_->FindByActorId(action.actorId) != nullptr;
    if (mob == nullptr && contentActor == nullptr && !scriptActor)
    {
        return FailLuaAction(result, status, "ContentActorMoveTo");
    }
    if (scriptActor)
    {
        gmActorPositionOverrides_[action.actorId] = action.destinationPosition;
    }

    // A warp places the actor at once, as retail moves Ifrit's helpers
    // (ifrit_fight.xiv, 0x00CE spawn type 0); a move walks it there.
    std::optional<protocol::SubPacket> move =
        action.warpPosition
            ? protocol::map::BuildSetActorPositionPacket(
                  action.actorId,
                  action.actorId,
                  static_cast<float>(action.destinationPosition.x),
                  static_cast<float>(action.destinationPosition.y),
                  static_cast<float>(action.destinationPosition.z),
                  static_cast<float>(action.destinationPosition.rotation),
                  protocol::map::kSetActorPositionSpawnTypeImmediate,
                  false)
            : protocol::map::BuildMoveActorToPositionPacket(
                  action.actorId,
                  static_cast<float>(action.destinationPosition.x),
                  static_cast<float>(action.destinationPosition.y),
                  static_cast<float>(action.destinationPosition.z),
                  static_cast<float>(action.destinationPosition.rotation),
                  static_cast<std::uint16_t>(action.actorState),
                  0,
                  ResolveActorHoverHeight(mob ? mob->classId : contentActor ? contentActor->actorClassId
                                                                            : scriptActorLookup_->FindByActorId(action.actorId)->spawn.actorClassId,
                                          action.actorId));
    if (move.has_value())
    {
        result.clientSends.push_back(std::move(*move));
    }

    return true;
}

bool MapRuntime::ApplyLuaContentActorAddBaseEnmity(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorAddBaseEnmity");
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        if (status.hook == MapLuaHookKind::BattleCommand && status.battleCommandPartyEnmity)
        {
            const MapSession* source = sessions_.GetSession(status.sessionId);
            const MapSession* member = sessions_.FindSessionByCharacterId(action.actorId);
            if (source == nullptr || member == nullptr || action.targetActorId != source->ActorId() ||
                IsUnattackableTarget(source->ActorId()))
            {
                return true;
            }
            // A partyEnmity command contributes once per affected member already on each enemy's enmity list.
            // xivl-captures:studies/se-forum-paladin-enmity/derived/paladin-enmity.csv:3
            const TargetFind targets(sessions_, mobs_, member->ActorId());
            const double     amount = static_cast<double>(action.actionAmount) *
                                      EnmityMedicineEnmityScale(source->statusEffects, CurrentMillisecondsUtc());
            for (const auto mobId : mobs_.MobIds())
            {
                auto& mob = mobs_.GetOrCreate(mobId);
                if (mob.enmity.EnmityForEntity(member->ActorId()).has_value() &&
                    targets.FindSingleTarget(mobId, { TargetRelation::Hostile, TargetLife::Alive }).has_value())
                {
                    mob.enmity.AddEnmity(source->ActorId(), amount);
                }
            }
        }
        return true;
    }

    const MapSession* session       = sessions_.GetSession(status.sessionId);
    std::uint32_t     targetActorId = action.targetActorId;
    if (targetActorId == 0 && session != nullptr && session->character.has_value())
    {
        targetActorId = session->character->id;
    }
    if (targetActorId == 0)
    {
        return true;
    }

    const MapSession* source = sessions_.FindSessionByCharacterId(targetActorId);
    const double      amount = static_cast<double>(action.actionAmount == 0U ? 30U : action.actionAmount) *
                               (source != nullptr ? EnmityMedicineEnmityScale(source->statusEffects, CurrentMillisecondsUtc()) : 1.0);
    if (IsUnattackableTarget(targetActorId))
    {
        return true;
    }
    if (activeCollusionHoldId_ != 0U && status.hook == MapLuaHookKind::BattleCommand)
    {
        const MapSession*   holder    = sessions_.FindSessionByCharacterId(targetActorId);
        const StatusEffect* collusion = holder != nullptr
                                            ? FindDefenderStatus(holder->statusEffects, static_cast<std::uint32_t>(bahamut::StatusEffect::Collusion))
                                            : nullptr;
        if (collusion != nullptr && !collusion->IsExpired(CurrentMillisecondsUtc()))
        {
            const MobState* mob = mobs_.Get(action.actorId);
            heldCollusionEnmity_.push_back({ activeCollusionHoldId_, targetActorId, action.actorId, amount, mob->currentAIState == MobAIState::Aggro || mob->currentAIState == MobAIState::Engaged });
            return true;
        }
    }
    mobs_.GetOrCreate(action.actorId).enmity.AddEnmity(targetActorId, amount);
    return true;
}

bool MapRuntime::ApplyLuaContentActorEnmityCut(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MapSession* source = sessions_.GetSession(status.sessionId);
    const MobState*   holder = mobs_.Get(action.actorId);
    if (status.hook != MapLuaHookKind::BattleCommand || action.actionEnmityDelta >= 0 ||
        action.actionEnmityDelta < -static_cast<std::int32_t>(status.battleCommandEnmityCutMax) ||
        source == nullptr || !source->character.has_value() ||
        source->ActorId() != status.characterId || action.targetActorId != source->ActorId() ||
        holder == nullptr ||
        !TargetFind(sessions_, mobs_, source->ActorId()).FindSingleTarget(action.actorId, { TargetRelation::Hostile, TargetLife::Alive }).has_value())
    {
        SetLuaActionFailure(result, status, "failed to apply enmity cut");
        return false;
    }
    mobs_.GetOrCreate(action.actorId).enmity.ReduceEnmity(action.targetActorId, static_cast<std::uint32_t>(-action.actionEnmityDelta));
    return true;
}

bool MapRuntime::ApplyLuaContentActorSetMobMod(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*     session  = sessions_.GetSession(status.sessionId);
    const MobState* existing = mobs_.Get(action.actorId);
    // A content area's mobs can spawn before its owner warps in (a GM
    // spawn creates the area from another zone); ownership gates those.
    const bool contentOwned =
        existing != nullptr && (existing->owningSessionId != 0U || existing->owningContentAreaId != 0U);
    if (session == nullptr || existing == nullptr ||
        (!contentOwned && existing->zoneId != session->zoneId) ||
        !IsNativeMobModifier(action.modifierId))
    {
        return FailLuaAction(result, status, "ContentActorSetMobMod");
    }
    if ((existing->owningSessionId != 0U || existing->owningContentAreaId != 0U) &&
        FindContentAreaOwnerSessionId(action.actorId) != session->sessionId)
    {
        return FailLuaAction(result, status, "ContentActorSetMobMod");
    }
    ApplyNativeMobModifier(mobs_.GetOrCreate(action.actorId), action.modifierId, action.modifierValue);
    return true;
}

bool MapRuntime::ApplyLuaContentActorSetMod(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorSetMod");
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        return true;
    }

    if (action.modifierId == kMovementSpeedModifierId)
    {
        if (action.modifierValue < 0)
        {
            return FailLuaAction(result, status, "ContentActorSetMod");
        }

        const std::uint32_t   classId = mobs_.Get(action.actorId)->classId;
        const ActorGaitSpeeds gaits   = ResolveActorGaitSpeeds(classId, static_cast<float>(action.modifierValue));
        // Listed monster classes send three slots.
        std::optional<protocol::SubPacket> packet =
            IsListedMonsterSpeedClass(classId)
                ? protocol::map::BuildSetActorSpeedBandsPacket(action.actorId, std::array<float, 3>{ protocol::map::kSetActorSpeedDefaultStop, gaits.walk, gaits.run })
                : protocol::map::BuildSetActorSpeedPacket(action.actorId, protocol::map::kSetActorSpeedDefaultStop, gaits.walk, gaits.run, gaits.run);
        if (!packet.has_value())
        {
            return FailLuaAction(result, status, "ContentActorSetMod");
        }

        MobState& mob     = mobs_.GetOrCreate(action.actorId);
        mob.walkSpeed     = gaits.walk;
        mob.movementSpeed = static_cast<double>(action.modifierValue);
        if (MapSession* session = sessions_.GetSession(status.sessionId); session != nullptr)
        {
            if (MapContentActorState* contentActor = FindContentActor(*session, action.actorId);
                contentActor != nullptr)
            {
                contentActor->movementSpeed = static_cast<double>(action.modifierValue);
            }
        }
        result.clientSends.push_back(std::move(*packet));
    }
    else if (action.modifierId == kMinimumHpLockModifierId)
    {
        MobState& mob     = mobs_.GetOrCreate(action.actorId);
        mob.minimumHpLock = action.modifierValue != 0;
        mob.minimumHp     = static_cast<std::uint32_t>(std::max(action.modifierValue, 1));
    }
    else if (action.modifierId == kAutoAttackDamageModifierId)
    {
        // Percent change to everything the mob deals; re-applying replaces the previous value.
        MobState&          mob     = mobs_.GetOrCreate(action.actorId);
        const std::int32_t percent = std::max(action.modifierValue, -100);
        if (!mob.scriptDamageBase.has_value())
        {
            mob.scriptDamageBase = mob.combatDamageMultiplier;
        }
        mob.combatDamageMultiplier = *mob.scriptDamageBase * (1.0 + static_cast<double>(percent) / 100.0);
        if (percent == 0)
        {
            mob.scriptDamageBase.reset();
        }
    }
    else if (action.modifierId == kDefenseModifierId)
    {
        mobs_.GetOrCreate(action.actorId).defense =
            static_cast<std::uint16_t>(std::clamp(action.modifierValue, 0, 0xFFFF));
    }
    else if (action.modifierId == kDamageTakenUpModifierId)
    {
        // The damage path reads this battle modifier from mobModifiers.
        mobs_.GetOrCreate(action.actorId).mobModifiers[kDamageTakenUpModifierId] = std::max(action.modifierValue, 0);
    }
    return true;
}

// Queues a mob weapon skill at a ground point. A dead mob or one with a skill
// already pending is left alone so the beat continues.
bool MapRuntime::ApplyLuaContentActorUseSkillAt(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MobState*                        existing = mobs_.Get(action.actorId);
    const std::optional<BattleCommandSpec> spec     = battleCommandRegistry_.Lookup(action.skillCommandId);
    if (action.actorId == 0 || existing == nullptr || existing->owningSessionId != status.sessionId ||
        !IsMobBattleAction(action.skillCommandId, IsMobEnemyToPlayer(*existing)) ||
        !spec.has_value() || spec->commandType != BattleCommandType::WeaponSkill)
    {
        return FailLuaAction(result, status, "ContentActorUseSkillAt");
    }

    MobState& mob = mobs_.GetOrCreate(action.actorId);
    if (mob.currentAIState == MobAIState::Dead || mob.activeSkillRequest.has_value())
    {
        DebugLuaFmt("lua: useSkillAt skipped: actor={} command={}", action.actorId, action.skillCommandId);
        return true;
    }

    // A scripted ground skill needs no fight: an emitter that nobody can target
    // still strikes where it is aimed. Out of combat it names itself as target.
    const std::optional<std::uint32_t> target =
        mob.currentAIState == MobAIState::Engaged ? mob.enmity.TopTarget() : std::nullopt;

    BattleCommandRequest request;
    request.sourceActorId   = action.actorId;
    request.targetActorId   = target.value_or(action.actorId);
    request.commandType     = BattleCommandType::WeaponSkill;
    request.commandId       = action.skillCommandId;
    request.scriptName      = spec->scriptName;
    request.queuedAt        = CurrentMillisecondsUtc();
    request.hasAoeOrigin    = true;
    request.aoeOriginX      = action.contentActorPosition.x;
    request.aoeOriginY      = action.contentActorPosition.y;
    request.aoeOriginZ      = action.contentActorPosition.z;
    request.aoeOriginFacing = action.skillFacing.value_or(mob.position.rotation);
    mob.activeSkillRequest  = request;
    mob.skillResolveMillis  = request.queuedAt + action.skillWindupMillis;
    mob.readyingSkill       = action.skillWindupMillis > 0U &&
                              AppendMobSkillReadies(result.clientSends, action.actorId, static_cast<std::uint16_t>(action.skillCommandId), spec->castType, mob.subStatMode, mob.subStatGuard, BreakageByte(mob.statusEffects));
    return true;
}

bool MapRuntime::ApplyLuaContentActorEngage(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorEngage");
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        return true;
    }

    const MapSession* session       = sessions_.GetSession(status.sessionId);
    std::uint32_t     targetActorId = action.targetActorId;
    if (targetActorId == 0 && session != nullptr && session->character.has_value())
    {
        targetActorId = session->character->id;
    }
    if (targetActorId == 0)
    {
        return true;
    }

    if (IsUnattackableTarget(targetActorId))
    {
        return true;
    }
    MobState& mob = mobs_.GetOrCreate(action.actorId);
    mob.enmity.AddEnmity(targetActorId, 30.0);
    mob.scriptEngaged = true;
    return true;
}

// Dropping the enmity is what returns the mob to Idle: the state machine
// takes its no-top-target branch on the next update.
bool MapRuntime::ApplyLuaContentActorClearEnmity(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorClearEnmity");
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        return true;
    }

    mobs_.GetOrCreate(action.actorId).enmity.Reset();
    return true;
}

// Only a battle NPC one of the caller's unfinished content areas holds can
// change. Clearing the flag takes it out of combat and off every enmity table.
bool MapRuntime::ApplyLuaContentActorSetAttackable(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MobState* existingMob = mobs_.Get(action.actorId);
    if (action.actorId == 0 || existingMob == nullptr ||
        existingMob->owningSessionId != status.sessionId)
    {
        return FailLuaAction(result, status, "ContentActorSetAttackable");
    }

    MapContentActorState* member = FindCallerContentMember(
        status.sessionId, action.actorId, existingMob->owningContentAreaId);
    if (member == nullptr || !member->isBattleNpc)
    {
        return FailLuaAction(result, status, "ContentActorSetAttackable");
    }

    MobState& mob                    = mobs_.GetOrCreate(action.actorId);
    mob.isAttackable                 = action.modifierValue != 0;
    mob.keepsEnmityWhileUnattackable = !mob.isAttackable && action.keepEnmity;
    if (mob.isAttackable)
    {
        return true;
    }

    const bool wasFighting = mob.currentAIState == MobAIState::Aggro ||
                             mob.currentAIState == MobAIState::Engaged;
    // A vanish only drops the mob as anyone's attack target: they stay in
    // active mode and take it up again when it returns.
    if (mob.keepsEnmityWhileUnattackable)
    {
        for (const std::uint32_t sessionId : sessions_.SessionIds())
        {
            MapSession* session = sessions_.GetSession(sessionId);
            if (session != nullptr && session->attackTarget == action.actorId)
            {
                session->attackTarget = protocol::map::kSetTargetNoAttackTarget;
            }
        }
        return true;
    }

    mob.enmity.Reset();
    mob.ResetLinkState();
    mob.activeBattleCommand.Cancel(CurrentMillisecondsUtc());
    if (mob.readyingSkill)
    {
        AppendNpcChantClear(result.clientSends, action.actorId, mob.subStatMode, mob.subStatGuard, BreakageByte(mob.statusEffects));
        runtime_detail::AppendQueuedStateCommit(result.clientSends, action.actorId);
        mob.readyingSkill = false;
    }
    mob.activeSkillRequest.reset();
    mob.skillResolveMillis = 0U;
    runtime_detail::AbandonCasterCast(mob, result.clientSends);
    if (mob.currentAIState != MobAIState::Dead)
    {
        mob.roamDestination.reset();
        mob.currentAIState = MobAIState::Idle;
    }
    ReleaseMobPeerEnmityOn(action.actorId, result.clientSends);
    if (wasFighting)
    {
        AppendMobCombatExit(result.clientSends, action.actorId);
    }

    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || session->attackTarget != action.actorId)
        {
            continue;
        }
        EventRuntimeResult disengage = DisengagePlayer(sessionId);
        session->attackTarget        = protocol::map::kSetTargetNoAttackTarget;
        session->isAutoAttackEnabled = false;
        if (!disengage.Succeeded() || disengage.clientSends.empty())
        {
            continue;
        }
        if (sessionId == status.sessionId)
        {
            for (protocol::SubPacket& packet : disengage.clientSends)
            {
                result.clientSends.push_back(std::move(packet));
            }
        }
        else
        {
            AppendPendingSessionSends(sessionId, std::move(disengage.clientSends));
        }
    }
    return true;
}

// Only an actor one of the caller's content areas spawned can change. The packet
// keeps the actor's chant and idle motion pack, so only the mode byte moves.
bool MapRuntime::ApplyLuaContentActorSetSubStatMode(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*           session      = sessions_.GetSession(status.sessionId);
    MapContentActorState* contentActor = session != nullptr && action.actorId != 0
                                             ? FindContentActor(*session, action.actorId)
                                             : nullptr;
    if (contentActor == nullptr)
    {
        return FailLuaAction(result, status, "ContentActorSetSubStatMode");
    }

    contentActor->subStatMode = action.subStatMode;
    protocol::map::ActorSubStat subStat;
    subStat.mode       = action.subStatMode;
    subStat.guard      = contentActor->subStatGuard;
    subStat.motionPack = static_cast<std::uint16_t>(contentActor->animationId & 0xFFFF);
    if (mobs_.Get(action.actorId) != nullptr)
    {
        MobState& mob    = mobs_.GetOrCreate(action.actorId);
        mob.subStatMode  = action.subStatMode;
        subStat.chantId  = mob.scriptChant;
        subStat.breakage = BreakageByte(mob.statusEffects);
        // Resend the chant the client is holding: a mode change during a spell
        // cast or a skill readies must not drop it before the result.
        if (mob.casting)
        {
            subStat.chantId = SpellCastChantId(mob.castType);
        }
        else if (mob.readyingSkill && mob.activeSkillRequest.has_value())
        {
            const std::optional<BattleCommandSpec> spec =
                battleCommandRegistry_.Lookup(mob.activeSkillRequest->commandId);
            subStat.chantId = spec.has_value() ? CastChantId(spec->castType) : 0U;
        }
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorSubStatPacket(action.actorId, subStat);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, "ContentActorSetSubStatMode");
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

// Only an actor one of the caller's content areas spawned can change. Retail
// gives every Ifrit actor guard 0x40 from its spawn (enter_ifrit.xiv, 0x0144
// `00 00 40 00`); every later sub-stat of the actor carries it.
bool MapRuntime::ApplyLuaContentActorSetSubStatGuard(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*           session      = sessions_.GetSession(status.sessionId);
    MapContentActorState* contentActor = session != nullptr && action.actorId != 0
                                             ? FindContentActor(*session, action.actorId)
                                             : nullptr;
    if (contentActor == nullptr)
    {
        return FailLuaAction(result, status, "ContentActorSetSubStatGuard");
    }

    contentActor->subStatGuard = action.subStatGuard;
    protocol::map::ActorSubStat subStat;
    subStat.mode       = contentActor->subStatMode;
    subStat.guard      = action.subStatGuard;
    subStat.motionPack = static_cast<std::uint16_t>(contentActor->animationId & 0xFFFF);
    if (mobs_.Get(action.actorId) != nullptr)
    {
        MobState& mob    = mobs_.GetOrCreate(action.actorId);
        mob.subStatGuard = action.subStatGuard;
        subStat.chantId  = mob.scriptChant;
        subStat.breakage = BreakageByte(mob.statusEffects);
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorSubStatPacket(action.actorId, subStat);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, "ContentActorSetSubStatGuard");
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

// A content script readies a move it plays itself: the chant goes up before its
// readies action and comes down, with zero, before the move lands
// (ifrit_fight.xiv, Eruption readies chant 0xD0).
bool MapRuntime::ApplyLuaContentActorSetChant(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession*           session      = sessions_.GetSession(status.sessionId);
    MapContentActorState* contentActor = session != nullptr && action.actorId != 0
                                             ? FindContentActor(*session, action.actorId)
                                             : nullptr;
    if (contentActor == nullptr || mobs_.Get(action.actorId) == nullptr)
    {
        return FailLuaAction(result, status, "ContentActorSetChant");
    }

    MobState& mob   = mobs_.GetOrCreate(action.actorId);
    mob.scriptChant = action.chantId;
    protocol::map::ActorSubStat subStat;
    subStat.breakage   = BreakageByte(mob.statusEffects);
    subStat.chantId    = action.chantId;
    subStat.mode       = mob.subStatMode;
    subStat.guard      = mob.subStatGuard;
    subStat.motionPack = static_cast<std::uint16_t>(contentActor->animationId & 0xFFFF);
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorSubStatPacket(action.actorId, subStat);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, "ContentActorSetChant");
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

bool MapRuntime::ApplyLuaContentActorAddAutoAttack(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MobState* existing = mobs_.Get(action.actorId);
    if (action.actorId == 0 || existing == nullptr || existing->owningSessionId != status.sessionId)
    {
        return FailLuaAction(result, status, "ContentActorAddAutoAttack");
    }

    MobAutoAttack swing;
    swing.commandId   = action.actionCommandId;
    swing.animationId = action.animationId;
    swing.potency     = action.autoAttackPotency;
    swing.weight      = action.autoAttackWeight;
    mobs_.GetOrCreate(action.actorId).autoAttacks.push_back(swing);
    return true;
}

bool MapRuntime::ApplyLuaContentActorClearAutoAttacks(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MobState* existing = mobs_.Get(action.actorId);
    if (action.actorId == 0 || existing == nullptr || existing->owningSessionId != status.sessionId)
    {
        return FailLuaAction(result, status, "ContentActorClearAutoAttacks");
    }

    mobs_.GetOrCreate(action.actorId).autoAttacks.clear();
    return true;
}

// Only an actor one of the caller's content areas spawned can play. The single
// result row targets the actor itself (ifrit_fight.xiv seq 5571, 0x0139 command 23369).
bool MapRuntime::ApplyLuaContentActorPlayAction(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || action.actorId == 0 ||
        FindContentActor(*session, action.actorId) == nullptr)
    {
        return FailLuaAction(result, status, "ContentActorPlayAction");
    }

    protocol::map::CommandResult row;
    row.targetId          = action.actorId;
    row.worldMasterTextId = action.textId;
    row.effectId          = action.actionEffectId;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCommandResultX01Packet(
            action.actorId, action.animationId, action.actionCommandId, row);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, "ContentActorPlayAction");
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

// Drops one entity from the owner's enmity table, so a released attacker cannot
// be re-picked as the top target.
bool MapRuntime::ApplyLuaContentActorRemoveEnmity(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0 || action.targetActorId == 0)
    {
        return FailLuaAction(result, status, "ContentActorRemoveEnmity");
    }

    if (mobs_.Get(action.actorId) == nullptr)
    {
        return true;
    }

    mobs_.GetOrCreate(action.actorId).enmity.RemoveEntity(action.targetActorId);
    return true;
}

bool MapRuntime::ApplyLuaContentActorSetTargetable(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    // Retail sends Ifrit's helpers property[0] 0 and lifts it to 1 on the
    // nails when they come in reach (ifrit_fight.xiv seq 786, 7392).
    MapSession*           session      = sessions_.GetSession(status.sessionId);
    MapContentActorState* contentActor = session != nullptr && action.actorId != 0
                                             ? FindContentActor(*session, action.actorId)
                                             : nullptr;
    if (contentActor == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action ContentActorSetTargetable");
        return false;
    }
    contentActor->targetable                                         = action.modifierValue != 0;
    const std::array<protocol::map::SetActorPropertyValue, 1> values = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.property[0]"),
            static_cast<std::uint8_t>(action.modifierValue != 0 ? 1U : 0U)),
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(action.actorId, "charaWork/property", values);
    if (!packet.has_value())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action ContentActorSetTargetable");
        return false;
    }
    result.clientSends.push_back(std::move(*packet));
    return true;
}

bool MapRuntime::ApplyLuaContentActorRefreshMapMarker(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    // The client reads an actor-range circle's position only when _setMapMarker
    // runs, so a moved carrier needs the call again.
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || action.actorId == 0 ||
        FindContentActor(*session, action.actorId) == nullptr)
    {
        return FailLuaAction(result, status, "ContentActorRefreshMapMarker");
    }
    namespace support = protocol::game::support;
    std::vector<std::uint8_t> params;
    support::AppendLuaNil(params);
    support::AppendLuaString(params, "exit");
    support::AppendLuaString(params, "caution");
    support::AppendLuaEnd(params);
    std::optional<protocol::SubPacket> packet = protocol::map::BuildRunEventFunctionPacket(
        session->character->id, action.actorId, "noticeEvent", 5, "_setMapMarker", params);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, "ContentActorRefreshMapMarker");
    }
    result.clientSends.push_back(std::move(*packet));
    return true;
}

bool MapRuntime::ApplyLuaContentActorPlayAnimation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    // A party member animates the owner's actors too (the raid coffer it opens).
    if (session == nullptr || action.actorId == 0 ||
        (FindContentActor(*session, action.actorId) == nullptr && !HasContentActor(*session, action.actorId)))
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action ContentActorPlayAnimation");
        return false;
    }
    // Retail fades the dead nails with 0x00DA animation 0x04000BB9 (ifrit_fight.xiv seq 8959).
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUnknown0xDAPacket(action.actorId, action.animationId);
    if (!packet.has_value())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action ContentActorPlayAnimation");
        return false;
    }
    result.clientSends.push_back(std::move(*packet));
    return true;
}

} // namespace bahamut::map
