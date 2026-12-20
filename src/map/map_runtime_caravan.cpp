#include "map_runtime.h"

#include "actor/achievement_data.h"
#include "battle/battle_entity.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

constexpr std::string_view kCaravanAreaName = "SimpleContentCaravan";

} // namespace

bool MapRuntime::ApplyLuaCaravan(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (action.kind == MapLuaRuntimeActionKind::PlayerClaimCaravanReward)
    {
        // No production actor is bound to the guide yet, so pending cargo remains unclaimed.
        if (session == nullptr || !session->character || action.actorId != session->ActorId() || !HasCurrentEvent(*session))
        {
            return FailLuaAction(result, status, "Caravan claim ownership");
        }
        if (!session->pendingCaravanResult)
        {
            return true;
        }
        if (!achievementLookupEnabled_)
        {
            return FailLuaAction(result, status, "Caravan achievement persistence unavailable");
        }
        auto& pending = *session->pendingCaravanResult;
        // Protected cargo thresholds for Handle with Care I-IV and Chocobo Shrugged.
        constexpr std::array<std::uint32_t, 5> thresholds{ 100, 500, 1000, 5000, 10000 };
        // Five consecutive achievement ids, one per threshold.
        constexpr std::uint32_t firstAchievementId = 1558;
        if (!pending.achievementTargets)
        {
            std::array<std::uint32_t, 5> targets{};
            for (std::size_t index = 0; index < targets.size(); ++index)
            {
                const auto prior = GetAchievementProgress(session->ActorId(), firstAchievementId + static_cast<std::uint32_t>(index));
                if (!prior.Succeeded())
                {
                    return FailLuaAction(result, status, "Caravan achievement load");
                }
                targets[index] = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    static_cast<std::uint64_t>(prior.progress->progress) + pending.cargo, INT32_MAX));
            }
            pending.achievementTargets = targets;
        }
        std::array<AchievementProgressChange, 5> changes{};
        for (std::size_t index = 0; index < changes.size(); ++index)
        {
            changes[index] = { firstAchievementId + static_cast<std::uint32_t>(index), (*pending.achievementTargets)[index], 0, thresholds[index], false };
        }
        const auto saved = SaveCharacterAchievementProgress(session->ActorId(), changes);
        if (!saved.save.Succeeded())
        {
            return FailLuaAction(result, status, "Caravan achievement save");
        }
        session->character->achievementPoints = saved.points;
        // Publication failure cannot make a saved cargo claim available again.
        session->pendingCaravanResult.reset();
        if (saved.earnedIds.empty())
        {
            return true;
        }
        const auto summary = GetAchievementSummary(session->ActorId());
        if (!summary.Succeeded())
        {
            return FailLuaAction(result, status, "Caravan achievement summary");
        }
        if (!PublishEarnedAchievements(*session, saved, *summary.summary, result.clientSends))
        {
            return FailLuaAction(result, status, "Caravan achievement publication");
        }
        return true;
    }
    MapDirectorState*    director = session != nullptr ? FindDirector(*session, action.actorId) : nullptr;
    MapContentAreaState* area     = nullptr;
    if (session != nullptr)
    {
        for (MapContentAreaState& candidate : session->contentAreas)
        {
            if (!candidate.isFinished && candidate.directorActorId == action.actorId && candidate.areaName == kCaravanAreaName)
            {
                area = &candidate;
                break;
            }
        }
    }
    if (director == nullptr || area == nullptr || director->scriptPath != "CaravanGuard/CaravanGuardDirector")
    {
        return FailLuaAction(result, status, "Caravan Director ownership");
    }
    if (action.kind == MapLuaRuntimeActionKind::DirectorCompleteCaravan)
    {
        // The shared route's arrival, timeout and one-escort/four-attacker gates.
        if (status.hook != MapLuaHookKind::Content || !area->warpComplete || area->ownerLeft ||
            area->caravanProgress < 98 || area->runElapsedMillis >= 300000 || session->Hp() == 0 ||
            action.caravanCargo == 0 || action.caravanCompany < 1 || action.caravanCompany > 3 || action.caravanNameOffset > 3)
        {
            return FailLuaAction(result, status, "Caravan completion");
        }
        std::size_t attackers = 0;
        std::size_t escorts   = 0;
        for (const MapContentActorState& actor : area->spawnedActors)
        {
            if (!actor.isBattleNpc)
            {
                continue;
            }
            actor.isHostile ? ++attackers : ++escorts;
            const MobState* mob = mobs_.Get(actor.actorId);
            if ((actor.isHostile && !actor.isDefeated && (mob == nullptr || mob->Hp() > 0)) ||
                (!actor.isHostile && (mob == nullptr || mob->Hp() == 0)))
            {
                return FailLuaAction(result, status, "Caravan encounter remains active");
            }
        }
        if (attackers != 4 || escorts != 1)
        {
            return FailLuaAction(result, status, "Caravan roster incomplete");
        }
        const std::uint32_t        areaId = area->contentAreaId;
        std::vector<std::uint32_t> recipients{ session->sessionId };
        for (const MapContentParticipant& participant : area->participants)
        {
            const MapSession* member = sessions_.GetSession(participant.sessionId);
            if (member != nullptr && member->registrationGeneration == participant.registrationGeneration &&
                ResolveParticipantArea(*member, true) == area && member->Hp() > 0)
            {
                recipients.push_back(member->sessionId);
            }
        }
        // A captured claim fixes its absolute targets, so refuse before crediting anyone rather than
        // leave a partial party award.
        for (const std::uint32_t recipient : recipients)
        {
            const MapSession* member = sessions_.GetSession(recipient);
            if (member->pendingCaravanResult && member->pendingCaravanResult->achievementTargets)
            {
                return FailLuaAction(result, status, "Caravan claim targets already captured");
            }
        }
        for (const std::uint32_t recipient : recipients)
        {
            area = FindContentArea(*session, areaId);
            if (std::find(area->caravanCompletedActorIds.begin(), area->caravanCompletedActorIds.end(), recipient) != area->caravanCompletedActorIds.end())
            {
                continue;
            }
            MapSession* member = sessions_.GetSession(recipient);
            if (member->pendingCaravanResult)
            {
                member->pendingCaravanResult->cargo += action.caravanCargo;
            }
            else
            {
                member->pendingCaravanResult = MapCaravanResult{
                    action.caravanCargo, action.caravanCompany, action.caravanNameOffset, static_cast<std::uint32_t>(attackers), std::nullopt
                };
            }
            area->caravanCompletedActorIds.push_back(recipient);
        }
        return true;
    }
    const CharacterPosition& marker = action.destinationPosition;
    if (action.caravanFinishTime == 0 || action.caravanProgress > 100 ||
        action.caravanStatus < 1 || action.caravanStatus > 5 || action.caravanHpStatus < 1 || action.caravanHpStatus > 3 ||
        !std::isfinite(marker.x) || !std::isfinite(marker.y) || !std::isfinite(marker.z) ||
        (area->caravanFinishTime != 0 && area->caravanFinishTime != action.caravanFinishTime) ||
        action.caravanProgress < area->caravanProgress)
    {
        return FailLuaAction(result, status, "Caravan presentation fields");
    }
    // Client fields and marker lane: xivl-client-scripts:docs/content-director-ui-contracts.md,
    // xivl-decomp:docs/actor/map-marker-lanes.md. Walking status does not draw an escaped marker.
    using namespace protocol::map;
    std::vector<std::pair<std::string, std::vector<SetActorPropertyValue>>> updates;
    updates.push_back({ "work/progress", { MakeSetActorPropertyByte(hash::MurmurHash2("work.progressPer"), action.caravanProgress) } });
    std::vector<SetActorPropertyValue> movement;
    std::vector<SetActorPropertyValue> health;
    for (std::uint32_t index = 0; index < 3; ++index)
    {
        const std::string suffix = "[" + std::to_string(index) + "]";
        movement.push_back(MakeSetActorPropertyByte(hash::MurmurHash2("work.chocoboStatus" + suffix), action.caravanStatus));
        health.push_back(MakeSetActorPropertyByte(hash::MurmurHash2("work.chocoboHPStatus" + suffix), action.caravanHpStatus));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerX" + suffix), static_cast<float>(marker.x)));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerY" + suffix), static_cast<float>(marker.y)));
        movement.push_back(MakeSetActorPropertyFloat32(hash::MurmurHash2("work.markerZ" + suffix), static_cast<float>(marker.z)));
    }
    updates.push_back({ "work/status", std::move(movement) });
    updates.push_back({ "work/hp", std::move(health) });
    if (action.caravanInitialize)
    {
        updates.push_back({ "work/step", { MakeSetActorPropertyUInt32(hash::MurmurHash2("work.finishTime"), action.caravanFinishTime), MakeSetActorPropertyByte(hash::MurmurHash2("work.step"), 70) } });
    }
    for (const auto& [target, values] : updates)
    {
        auto packet = BuildSetActorPropertyValuesPacket(action.actorId, target, values);
        if (!packet)
        {
            return FailLuaAction(result, status, "Caravan presentation packet");
        }
        result.clientSends.push_back(std::move(*packet));
    }
    area->caravanFinishTime = action.caravanFinishTime;
    area->caravanProgress   = action.caravanProgress;
    return true;
}

} // namespace bahamut::map
