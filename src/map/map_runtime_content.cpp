#include "map_runtime.h"

#include "actor/actor_event_conditions.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "data/datasets/guildleves/dataset.h"
#include "data/enums/modifier.h"
#include "fishing/fishing_session.h"
#include "guildleve_journal.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"
#include "utils/mobutils.h"
#include "weapon_skill.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::ActorMatchesSessionPrivateArea;
using runtime_detail::AddressUntargetedSends;
using runtime_detail::AppendActorDespawn;
using runtime_detail::AppendDirectorProjectionPackets;
using runtime_detail::AppendUniqueActorId;
using runtime_detail::BuildContentSpawnInitReturnParams;
using runtime_detail::CanProjectDirector;
using runtime_detail::ClearCasterCast;
using runtime_detail::ContentActorSpawnMetadata;
using runtime_detail::ContentAreaCreateRegistration;
using runtime_detail::ContentSpawnAppearanceFor;
using runtime_detail::ContentSpawnEventConditions;
using runtime_detail::EnsureDirectorContentGroup;
using runtime_detail::FindAnyContentActorSpawnMetadata;
using runtime_detail::FindContentGroup;
using runtime_detail::FindContentGroupByDirector;
using runtime_detail::IsSessionCharacterActor;
using runtime_detail::IsStarterContentSpawnArea;
using runtime_detail::kActorNumberMask;
using runtime_detail::kMainFunctionName;
using runtime_detail::kOnAbortFunctionName;
using runtime_detail::kOnCreateFunctionName;
using runtime_detail::kOnDestroyFunctionName;
using runtime_detail::kOnUpdateFunctionName;
using runtime_detail::RemoveActorId;
using runtime_detail::ResetCurrentPartyToSoloSelf;
using runtime_detail::StartDirectorContentGroup;
using runtime_detail::UnwindContentAreaCreate;

[[nodiscard]] std::uint32_t ActiveCharacterZoneId(const MapSession& session)
{
    if (session.character.has_value())
    {
        return session.character->currentZoneId;
    }

    return session.zoneId;
}

[[nodiscard]] MapDirectorState* FindDirector(
    MapSession&   session,
    std::uint32_t actorId)
{
    const std::uint32_t resolvedActorId =
        ResolveDirectorActorId(session, actorId);
    const auto found = std::find_if(
        session.directors.begin(),
        session.directors.end(),
        [resolvedActorId](const MapDirectorState& director)
        {
            return director.actorId == resolvedActorId;
        });
    if (found == session.directors.end())
    {
        return nullptr;
    }

    return &*found;
}

namespace runtime_detail
{

[[nodiscard]] MapContentGroupState* FindContentGroup(
    MapSession&   session,
    std::uint64_t groupId)
{
    const auto found = std::find_if(
        session.contentGroups.begin(),
        session.contentGroups.end(),
        [groupId](const MapContentGroupState& group)
        {
            return group.groupId == groupId;
        });
    if (found == session.contentGroups.end())
    {
        return nullptr;
    }

    return &*found;
}

[[nodiscard]] const MapContentGroupState* FindContentGroup(
    const MapSession& session,
    std::uint64_t     groupId)
{
    const auto found = std::find_if(
        session.contentGroups.begin(),
        session.contentGroups.end(),
        [groupId](const MapContentGroupState& group)
        {
            return group.groupId == groupId;
        });
    if (found == session.contentGroups.end())
    {
        return nullptr;
    }

    return &*found;
}

[[nodiscard]] MapContentGroupState* FindContentGroupByDirector(
    MapSession&   session,
    std::uint32_t directorActorId)
{
    const auto found = std::find_if(
        session.contentGroups.begin(),
        session.contentGroups.end(),
        [directorActorId](const MapContentGroupState& group)
        {
            return group.directorActorId == directorActorId;
        });
    if (found == session.contentGroups.end())
    {
        return nullptr;
    }

    return &*found;
}

} // namespace runtime_detail

[[nodiscard]] MapContentAreaState* FindContentArea(
    MapSession&   session,
    std::uint32_t contentAreaId)
{
    const auto found = std::find_if(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [contentAreaId](const MapContentAreaState& contentArea)
        {
            return contentArea.contentAreaId == contentAreaId;
        });
    if (found == session.contentAreas.end())
    {
        return nullptr;
    }

    return &*found;
}

[[nodiscard]] const MapContentAreaState* FindContentArea(
    const MapSession& session,
    std::uint32_t     contentAreaId)
{
    const auto found = std::find_if(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [contentAreaId](const MapContentAreaState& contentArea)
        {
            return contentArea.contentAreaId == contentAreaId;
        });
    if (found == session.contentAreas.end())
    {
        return nullptr;
    }

    return &*found;
}

namespace runtime_detail
{

[[nodiscard]] bool AppendUniqueActorId(
    std::vector<std::uint32_t>& actorIds,
    std::uint32_t               actorId)
{
    if (actorId == 0)
    {
        return false;
    }

    if (std::find(actorIds.begin(), actorIds.end(), actorId) != actorIds.end())
    {
        return false;
    }

    actorIds.push_back(actorId);
    return true;
}

[[nodiscard]] bool RemoveActorId(
    std::vector<std::uint32_t>& actorIds,
    std::uint32_t               actorId)
{
    const std::size_t oldSize = actorIds.size();
    actorIds.erase(
        std::remove(actorIds.begin(), actorIds.end(), actorId),
        actorIds.end());
    return actorIds.size() != oldSize;
}

[[nodiscard]] bool IsSessionCharacterActor(
    const MapSession& session,
    std::uint32_t     actorId)
{
    return actorId == session.sessionId || (session.character.has_value() && actorId == session.character->id);
}

void AddContentGroupMember(
    MapSession&           session,
    MapContentGroupState& group,
    std::uint32_t         memberActorId)
{
    static_cast<void>(AppendUniqueActorId(group.memberActorIds, memberActorId));
    if (IsSessionCharacterActor(session, memberActorId))
    {
        if (session.currentContentGroupId != group.groupId)
        {
            session.activeBattleCommand.ClearPendingPlayerCommand();
        }
        session.currentContentGroupId = group.groupId;
    }
}

[[nodiscard]] MapContentGroupState& EnsureDirectorContentGroup(
    MapSession&       session,
    MapDirectorState& director)
{
    if (director.contentGroupId != 0)
    {
        MapContentGroupState* existing = FindContentGroup(session, director.contentGroupId);
        if (existing != nullptr)
        {
            return *existing;
        }
    }

    MapContentGroupState* existingByDirector =
        FindContentGroupByDirector(session, director.actorId);
    if (existingByDirector != nullptr)
    {
        director.contentGroupId = existingByDirector->groupId;
        return *existingByDirector;
    }

    if (session.nextContentGroupId < kFirstContentGroupId)
    {
        session.nextContentGroupId = kFirstContentGroupId;
    }

    MapContentGroupState group;
    group.groupId = MakeSessionContentGroupId(
        session.sessionId,
        session.nextContentGroupId - kContentGroupIdBase);
    ++session.nextContentGroupId;
    group.ownerSessionId  = session.sessionId;
    group.directorActorId = director.actorId;
    for (std::uint32_t memberActorId : director.memberActorIds)
    {
        static_cast<void>(AppendUniqueActorId(group.memberActorIds, memberActorId));
    }

    session.contentGroups.push_back(std::move(group));
    MapContentGroupState& created = session.contentGroups.back();
    director.contentGroupId       = created.groupId;
    for (std::uint32_t memberActorId : created.memberActorIds)
    {
        if (IsSessionCharacterActor(session, memberActorId))
        {
            if (session.currentContentGroupId != created.groupId)
            {
                session.activeBattleCommand.ClearPendingPlayerCommand();
            }
            session.currentContentGroupId = created.groupId;
            break;
        }
    }

    return created;
}

} // namespace runtime_detail

using runtime_detail::AddContentGroupMember;

void AddDirectorMember(
    MapSession&       session,
    MapDirectorState& director,
    std::uint32_t     memberActorId)
{
    static_cast<void>(AppendUniqueActorId(director.memberActorIds, memberActorId));
    if (IsSessionCharacterActor(session, memberActorId))
    {
        director.isOwned = true;
    }

    if (director.hasContentGroup)
    {
        MapContentGroupState& group = EnsureDirectorContentGroup(session, director);
        AddContentGroupMember(session, group, memberActorId);
    }
}

namespace runtime_detail
{

void StartDirectorContentGroup(
    MapSession&       session,
    MapDirectorState& director)
{
    if (!director.hasContentGroup)
    {
        return;
    }

    MapContentGroupState& group = EnsureDirectorContentGroup(session, director);
    group.isStarted             = true;
}

[[nodiscard]] bool CanProjectDirector(const MapDirectorState& director)
{
    return director.actorId != 0 && director.isOwned && director.isStarted && !director.scriptPath.empty();
}

[[nodiscard]] std::optional<DirectorSpawnDefinition> MakeDirectorSpawnDefinition(
    const MapSession&       session,
    const MapDirectorState& director,
    const ZoneRegistry&     zoneRegistry)
{
    const std::uint32_t   zoneId = director.zoneId != 0
                                       ? director.zoneId
                                       : ActiveCharacterZoneId(session);
    const ZoneDefinition* zone   = zoneRegistry.GetZone(zoneId);
    if (zone == nullptr)
    {
        return std::nullopt;
    }

    DirectorSpawnDefinition definition;
    definition.actorId           = director.actorId;
    definition.directorId        = director.directorId;
    definition.zoneId            = zoneId;
    definition.zoneName          = zone->zoneName;
    definition.scriptPath        = director.scriptPath;
    definition.caravanInitParams = director.encodedCreateParams;
    if (director.guildleve.has_value())
    {
        // PROVISIONAL: directorId is the row's border_id; 12487's 20005 equals
        // it, which does not prove a rule. Extra-marker XYZ stays zero: the client
        // reads it only when signal > 0, and the retail producer is unknown
        // (xivl-decomp:docs/net/guildleve-initializer-route.md).
        DirectorGuildleveInitArgs init;
        init.directorId        = static_cast<std::int32_t>(director.guildleve->borderId);
        init.guildleveId       = director.guildleve->guildleveId;
        init.aetheryteLocation = static_cast<std::int32_t>(director.guildleve->aetheryteLocation);
        definition.guildleve   = init;
    }
    else if (director.behest)
    {
        // requestId uses the camp aetheryte ID; its native row/key join is unknown.
        // xivl-client-scripts:docs/request-warden-event-contract.md, Initialization.
        DirectorGuildleveInitArgs init;
        // Inherited display Director and Guildleve IDs, separate from requestId.
        init.directorId  = 0x4e25;
        init.guildleveId = 1;
        // Marker codes 5 and 6 are the 32- and 64-yalm objective circles the promoted Behest
        // reference sends in the location slot. They are not aetheryte locations.
        init.aetheryteLocation = director.behest->wideMarker ? 6 : 5;
        init.requestId         = static_cast<std::int32_t>(director.behest->returnAetheryteId);
        definition.guildleve   = init;
    }

    // Content directors use the public zone token, PA suffix 00, and conditions.

    return definition;
}

[[nodiscard]] bool AppendDirectorProjectionPackets(
    MapRuntimeResult&                 result,
    const MapSession&                 session,
    const MapDirectorState&           director,
    const ZoneRegistry&               zoneRegistry,
    std::vector<protocol::SubPacket>& packets)
{
    std::optional<DirectorSpawnDefinition> definition =
        MakeDirectorSpawnDefinition(session, director, zoneRegistry);
    if (!definition.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    DirectorSpawnPlan plan = BuildDirectorSpawnAndInitPlan(*definition);
    if (!plan.Succeeded())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }

    for (DirectorSpawnEntry& entry : plan.entries)
    {
        if (!entry.packet.has_value())
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }

        packets.push_back(std::move(*entry.packet));
    }

    return true;
}

void UnwindContentAreaCreate(
    MapSession&                          session,
    const ContentAreaCreateRegistration& registration)
{
    if (registration.registeredContentArea)
    {
        std::erase_if(
            session.contentAreas,
            [&registration](const MapContentAreaState& state)
            {
                return state.contentAreaId == registration.contentAreaId;
            });
    }

    if (registration.createdContentGroupId != 0)
    {
        std::erase_if(
            session.contentGroups,
            [&registration](const MapContentGroupState& state)
            {
                return state.groupId == registration.createdContentGroupId;
            });
        for (MapDirectorState& director : session.directors)
        {
            if (director.contentGroupId == registration.createdContentGroupId)
            {
                director.contentGroupId = 0;
            }
        }
        if (session.currentContentGroupId == registration.createdContentGroupId)
        {
            session.activeBattleCommand.ClearPendingPlayerCommand();
            session.currentContentGroupId = registration.previousCurrentContentGroupId;
        }
    }

    // Runs before the rename is undone below, so the director is still found
    // under the rezoned id.
    if (registration.reusedDirector)
    {
        if (MapDirectorState* director = FindDirector(session, registration.directorActorId);
            director != nullptr)
        {
            director->zoneId              = registration.previousDirectorZoneId;
            director->scriptPath          = registration.previousDirectorScriptPath;
            director->hasContentGroup     = registration.previousDirectorHasContentGroup;
            director->contentGroupId      = registration.previousDirectorContentGroupId;
            director->encodedCreateParams = registration.previousDirectorEncodedCreateParams;
        }
    }

    if (registration.createdDirector)
    {
        std::erase_if(
            session.directors,
            [&registration](const MapDirectorState& state)
            {
                return state.actorId == registration.directorActorId;
            });
    }

    if (registration.renamedDirector)
    {
        if (MapDirectorState* director = FindDirector(session, registration.directorActorId);
            director != nullptr)
        {
            director->actorId = registration.previousDirectorActorId;
        }
        for (const std::uint64_t groupId : registration.renamedContentGroupIds)
        {
            if (MapContentGroupState* group = FindContentGroup(session, groupId);
                group != nullptr)
            {
                group->directorActorId = registration.previousDirectorActorId;
            }
        }
        if (registration.renamedLoginDirector)
        {
            session.loginDirectorActorId = registration.previousDirectorActorId;
        }
    }

    if (registration.wroteAlias)
    {
        if (registration.aliasExisted)
        {
            session.directorActorIdAliases[registration.aliasKey] =
                registration.previousAliasValue;
        }
        else
        {
            session.directorActorIdAliases.erase(registration.aliasKey);
        }
    }
}

} // namespace runtime_detail

namespace runtime_detail
{

void AppendActorDespawn(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId)
{
    // Do not send a condition disable burst before removal. It can crash the client.
    std::optional<protocol::SubPacket> removePacket =
        protocol::map::BuildRemoveActorPacket(actorId);
    if (removePacket.has_value())
    {
        sends.push_back(std::move(*removePacket));
    }
}

} // namespace runtime_detail

std::optional<std::uint32_t> MapRuntime::AllocateContentInstanceSlot(
    const std::uint32_t zoneId)
{
    // A live pool above this threshold is logged as a likely instance leak.
    constexpr std::size_t kContentInstanceSlotReportFloor = 512;

    ContentInstanceSlotSet& live = contentInstanceSlots_[zoneId];
    for (std::uint32_t slot = 0; slot < kContentInstanceSlotCount; ++slot)
    {
        if (!live.insert(slot).second)
        {
            continue;
        }
        if (live.size() > kContentInstanceSlotReportFloor)
        {
            ShowInfoFmt(
                "content area: instance slot pool filling parentZoneId={} liveSlots={} slots={}",
                zoneId,
                live.size(),
                kContentInstanceSlotCount);
        }
        return slot;
    }
    return std::nullopt;
}

void MapRuntime::ReleaseContentInstanceSlot(
    const std::uint32_t zoneId,
    const std::uint32_t instanceSlot)
{
    const auto zone = contentInstanceSlots_.find(zoneId);
    if (zone != contentInstanceSlots_.end())
    {
        zone->second.erase(instanceSlot);
    }
}

std::uint32_t MapRuntime::FindContentAreaOwnerSessionId(
    const std::uint32_t contentActorId) const
{
    // Content mob rows carry their owner, but session ids are character
    // ids and are reissued on reconnect, so an orphaned row must not address
    // whoever holds that id now. The instance has to still be live.
    const MobState* mob = mobs_.Get(contentActorId);
    if (mob == nullptr || mob->owningSessionId == 0)
    {
        return 0U;
    }

    const MapSession* owner = sessions_.GetSession(mob->owningSessionId);
    if (owner == nullptr)
    {
        return 0U;
    }

    const MapContentAreaState* contentArea =
        FindContentArea(*owner, mob->owningContentAreaId);
    if (contentArea == nullptr || contentArea->isFinished)
    {
        return 0U;
    }

    return mob->owningSessionId;
}

bool MapRuntime::AppendContentBattleCompleteOnRosterCleared(
    const std::uint32_t               deadActorId,
    std::vector<protocol::SubPacket>& clientSends,
    const std::uint32_t               deferForSessionId)
{
    // Actor ids are instance-unique, so the dead row names exactly one roster.
    MapContentAreaState* contentArea = nullptr;
    if (const MobState* mob = mobs_.Get(deadActorId);
        mob != nullptr && mob->owningSessionId != 0)
    {
        if (MapSession* owner = sessions_.GetSession(mob->owningSessionId);
            owner != nullptr)
        {
            contentArea = FindContentArea(*owner, mob->owningContentAreaId);
            if (contentArea != nullptr && contentArea->isFinished)
            {
                contentArea = nullptr;
            }
        }
    }

    if (contentArea == nullptr)
    {
        for (const std::uint32_t sessionId : sessions_.SessionIds())
        {
            MapSession* session = sessions_.GetSession(sessionId);
            if (session == nullptr)
            {
                continue;
            }
            for (MapContentAreaState& candidate : session->contentAreas)
            {
                if (candidate.isFinished)
                {
                    continue;
                }
                const bool holdsActor = std::any_of(
                    candidate.spawnedActors.begin(),
                    candidate.spawnedActors.end(),
                    [deadActorId](const MapContentActorState& actor)
                    {
                        return actor.actorId == deadActorId;
                    });
                if (holdsActor)
                {
                    contentArea = &candidate;
                    break;
                }
            }
            if (contentArea != nullptr)
            {
                break;
            }
        }
    }

    if (contentArea == nullptr)
    {
        return false;
    }

    MapContentActorState* member = nullptr;
    for (MapContentActorState& actor : contentArea->spawnedActors)
    {
        if (actor.actorId == deadActorId)
        {
            member = &actor;
            break;
        }
    }
    if (member == nullptr || member->isDefeated)
    {
        return false;
    }
    // A friendly guildleve ally belongs to no roster. Its death only marks it defeated.
    if (contentArea->guildleveId != 0 && member->isHostile)
    {
        auto* owner = sessions_.GetSession(contentArea->ownerSessionId);
        if (!owner)
        {
            return false;
        }
        // An enrolled participant's kill advances the owner's shared attempt. These
        // journal, inventory and Director packets always belong to the owner.
        std::vector<protocol::SubPacket> progress;
        const bool                       advanced = TryAdvanceGuildleveRosterClear(*owner, *contentArea, *member, progress) &&
                                                    TryAcquireGuildleveRosterItem(*owner, *contentArea, *member, progress);
        StampClientPacketTargets(progress, owner->sessionId);
        clientSends.insert(clientSends.end(), std::make_move_iterator(progress.begin()), std::make_move_iterator(progress.end()));
        if (!advanced)
        {
            return false;
        }
    }
    member->isDefeated = true;
    if (contentArea->publicEvent)
    {
        return false;
    }

    if (!member->isHostile)
    {
        return false;
    }

    const bool anyHostileStanding = std::any_of(
        contentArea->spawnedActors.begin(),
        contentArea->spawnedActors.end(),
        [](const MapContentActorState& actor)
        {
            return actor.isHostile && !actor.isDefeated;
        });
    if (anyHostileStanding)
    {
        return false;
    }
    if (contentArea->guildleveId != 0)
    {
        return false;
    }

    // Resuming Lua can rebuild session->contentAreas, so read the owner first.
    const std::uint32_t ownerSessionId = contentArea->ownerSessionId;
    if (ownerSessionId == deferForSessionId)
    {
        // The finalized spell's caller publishes spellUsed before completing
        // its cleared roster, including when both signals must be queued.
        return true;
    }
    MapRuntimeResult signalResult =
        ResumeLuaSignal(ownerSessionId, "battleComplete");
    for (protocol::SubPacket& packet : signalResult.clientSends)
    {
        clientSends.push_back(std::move(packet));
    }
    return false;
}

void MapRuntime::AppendContentAreaActorDespawns(
    const MapContentAreaState&        contentArea,
    std::vector<protocol::SubPacket>& clientSends)
{
    for (const MapContentActorState& actor : contentArea.spawnedActors)
    {
        if (actor.actorId == 0)
        {
            continue;
        }
        AppendActorDespawn(clientSends, actor.actorId);
        ForgetPartyTargetMarks(actor.actorId);
        mobs_.Remove(actor.actorId);
        if (contentArea.inPlace)
        {
            RemoveAmbientMobSpawn(actor.actorId);
        }
    }
}

void MapRuntime::RemoveContentAreaActorsFromOtherStreams(
    const MapContentAreaState& contentArea,
    const std::uint32_t        ownerSessionId)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || sessionId == ownerSessionId || !session->character.has_value())
        {
            continue;
        }
        // Content actor ids can collide with public actor ids, so only a
        // session still stamped into this instance loses them.
        const CharacterCore& character = *session->character;
        if (character.currentZoneId != contentArea.parentZoneId ||
            (!contentArea.inPlace &&
             (character.currentPrivateArea != contentArea.areaName ||
              character.currentPrivateAreaType != contentArea.privateAreaType ||
              character.currentContentInstanceId != ContentInstanceIdOf(contentArea))))
        {
            continue;
        }
        std::vector<protocol::SubPacket> removals;
        for (const MapContentActorState& actor : contentArea.spawnedActors)
        {
            if (actor.actorId != 0 && RemoveActorId(session->streamedActorIds, actor.actorId))
            {
                AppendActorDespawn(removals, actor.actorId);
            }
        }
        if (!removals.empty())
        {
            AppendPendingSessionSends(sessionId, std::move(removals));
        }
    }
}

void MapRuntime::DespawnInPlaceContentActors(const MapSession& session)
{
    for (const MapContentAreaState& area : session.contentAreas)
    {
        if (!area.inPlace || area.isFinished)
        {
            continue;
        }
        // The mob rows persist so a reserved run resumes with its state; only the
        // presentation to the zone is withdrawn, and duty members keep theirs.
        for (const MapContentActorState& actor : area.spawnedActors)
        {
            if (actor.actorId != 0)
            {
                RemoveAmbientMobSpawn(actor.actorId);
            }
        }
        for (const std::uint32_t otherId : sessions_.SessionIds())
        {
            MapSession* other = sessions_.GetSession(otherId);
            if (other == nullptr || otherId == session.sessionId || !other->character.has_value() ||
                other->character->currentZoneId != area.parentZoneId || CharacterInContentScope(*other, area))
            {
                continue;
            }
            std::vector<protocol::SubPacket> removals;
            for (const MapContentActorState& actor : area.spawnedActors)
            {
                if (actor.actorId != 0 && RemoveActorId(other->streamedActorIds, actor.actorId))
                {
                    AppendActorDespawn(removals, actor.actorId);
                }
            }
            if (!removals.empty())
            {
                AppendPendingSessionSends(otherId, std::move(removals));
            }
        }
    }
}

// The hook's recorded actions are not applied: the session or area may be going,
// so onDestroy is for Lua run state only.
void MapRuntime::FireContentDestroy(const MapSession& session, const MapContentAreaState& area)
{
    if (luaRuntime_ == nullptr)
    {
        return;
    }
    const ZoneDefinition*     zone   = zoneRegistry_.GetZone(area.parentZoneId);
    const MapLuaRuntimeStatus status = luaRuntime_->CallContentHook(
        session, area.parentZoneId, zone != nullptr ? zone->zoneName : "", area.contentAreaId, kOnDestroyFunctionName);
    if (status.eventCoroutineId != 0)
    {
        luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
    }
    // A failed hook must not hold the teardown; the area goes either way. An
    // area no script routes to has nothing to tear down.
    if (!status.Succeeded() && !status.scriptPath.empty())
    {
        ShowErrorFmt(
            "content onDestroy failed: sessionId={} area=\"{}\" error=\"{}\"",
            session.sessionId,
            area.areaName,
            status.message);
    }
}

std::vector<std::pair<std::uint8_t, std::uint32_t>> MapRuntime::CloseNormalSessionContent(const MapSession& session)
{
    std::vector<std::pair<std::uint8_t, std::uint32_t>> lockouts;
    for (const MapContentAreaState& area : session.contentAreas)
    {
        // Finished slots may belong to another owner already; a public event
        // releases through its own domain owner.
        if (area.isFinished || area.publicEvent)
        {
            continue;
        }
        if (const auto lockout = SettleAbandonedRaid(session.ActorId(), area))
        {
            lockouts.push_back(*lockout);
        }
        // The hook runs while the area's actors and slot are still held.
        FireContentDestroy(session, area);
        for (const MapContentActorState& actor : area.spawnedActors)
        {
            // An actor id can have been re-registered by a public or newer content row.
            const MobState* mob = actor.actorId != 0 ? mobs_.Get(actor.actorId) : nullptr;
            if (mob != nullptr && mob->owningSessionId == area.ownerSessionId && mob->owningContentAreaId == area.contentAreaId)
            {
                ForgetPartyTargetMarks(actor.actorId);
                mobs_.Remove(actor.actorId);
            }
            if (area.inPlace)
            {
                RemoveAmbientMobSpawn(actor.actorId);
            }
        }
        if (area.inPlace)
        {
            RemoveContentAreaActorsFromOtherStreams(area, session.sessionId);
        }
        ReleaseContentInstanceSlot(area.parentZoneId, area.instanceSlot);
    }
    return lockouts;
}

namespace
{

constexpr std::uint32_t kGuildleveReceiptsPerTick = 1;

}

void MapRuntime::TickContentUpdate(const std::uint64_t nowMillis)
{
    TickBehests(nowMillis / 1000);
    if (luaRuntime_ == nullptr)
    {
        return;
    }

    RetryPendingParticipantReturns();

    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session)
        {
            session->guildleveReceiptsThisTick = 0;
        }
        if (session && session->contentParticipation && session->contentParticipation->guildleveDetachPending)
        {
            if (ReconcileGuildleveGatherAction(*session) && ReconcileGuildleveHelperGather(*session))
            {
                DetachContentParticipation(*session, "guildleve-detach-retry");
            }
        }
        if (session && session->pendingGuildleveHelperGather && !session->guildleveGatherSaving)
        {
            static_cast<void>(ReconcileGuildleveHelperGather(*session));
        }
        if (session && session->pendingGuildleveGatherAction && !session->guildleveGatherSaving)
        {
            static_cast<void>(ReconcileGuildleveGatherAction(*session));
        }
        if (session == nullptr || session->contentAreas.empty())
        {
            continue;
        }

        std::vector<std::uint32_t> contentAreaIds;
        contentAreaIds.reserve(session->contentAreas.size());
        for (const MapContentAreaState& contentArea : session->contentAreas)
        {
            contentAreaIds.push_back(contentArea.contentAreaId);
        }

        for (const std::uint32_t contentAreaId : contentAreaIds)
        {
            MapContentAreaState* contentArea = FindContentArea(*session, contentAreaId);
            if (contentArea == nullptr || contentArea->isFinished || contentArea->publicEvent || contentArea->areaName.empty())
            {
                continue;
            }
            if (!contentArea->runStartedAtMillis)
            {
                contentArea->runStartedAtMillis = nowMillis;
            }
            if (nowMillis >= *contentArea->runStartedAtMillis)
            {
                contentArea->runElapsedMillis = nowMillis - *contentArea->runStartedAtMillis;
            }
            if (!contentArea->warpComplete && !contentArea->ownerLeft && !contentArea->tickBeforeArrival)
            {
                continue;
            }

            // A failed run closes once, so its hook waits until every member's saves settle.
            if (!TickGuildleveParticipants(*session, *contentArea, nowMillis))
            {
                continue;
            }
            TickGuildleveBonusChest(*session, *contentArea, nowMillis);

            for (MapContentActorState& actor : contentArea->spawnedActors)
            {
                if (!actor.isBattleNpc)
                {
                    continue;
                }
                if (const MobState* mob = mobs_.Get(actor.actorId);
                    mob != nullptr)
                {
                    actor.hp            = mob->Hp();
                    actor.hpMax         = mob->HpMax();
                    actor.mp            = mob->mp;
                    actor.mpMax         = mob->mpMax;
                    actor.movementSpeed = mob->movementSpeed;
                    // Content hooks require the actor's live position.
                    actor.position = mob->position;
                    actor.combatEngaged =
                        mob->currentAIState == MobAIState::Aggro ||
                        mob->currentAIState == MobAIState::Engaged;
                }
            }

            for (auto& actor : contentArea->spawnedActors)
            {
                if (!actor.guildleveItemPending || nowMillis < actor.guildleveItemRetryAtMillis)
                {
                    continue;
                }
                // A due receipt past the budget stays pending for the next tick.
                if (session->guildleveReceiptsThisTick >= kGuildleveReceiptsPerTick)
                {
                    continue;
                }
                ++session->guildleveReceiptsThisTick;
                std::vector<protocol::SubPacket> sends;
                if (TryAdvanceGuildleveRosterClear(*session, *contentArea, actor, sends) &&
                    TryAcquireGuildleveRosterItem(*session, *contentArea, actor, sends))
                {
                    actor.isDefeated = true;
                }
                AppendPendingSessionSends(sessionId, std::move(sends));
            }

            const std::uint32_t zoneId = contentArea->parentZoneId;
            // Resolve the audience before the hook. onUpdate is where an
            // escort fails: it finishes the content and warps its owner to
            // public inside the same beat, so by delivery time nobody carries
            // the stamps the batch was produced under.
            std::vector<std::uint32_t> tickAudience = ResolveBroadcastAudience(
                zoneId,
                ContentBroadcastScope(*contentArea, session->currentContentGroupId),
                0,
                std::nullopt);
            std::string_view      zoneName;
            const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
            if (zone != nullptr)
            {
                zoneName = zone->zoneName;
            }

            MapRuntimeResult result;
            result.scope = session->ipcScope;
            GuildleveInteractionScope guildleveInteractionScope(
                luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, 0));
            MapLuaRuntimeStatus status = luaRuntime_->CallContentHook(
                *session, zoneId, zoneName, contentAreaId, kOnUpdateFunctionName);
            if (!status.Succeeded() || !status.executed)
            {
                // A failed hook must not vanish: a swallowed Lua error
                // strands the content's completion beat. One line per
                // distinct error, not one per tick.
                if (!status.Succeeded() &&
                    contentArea->lastOnUpdateFailureLog != status.message)
                {
                    contentArea->lastOnUpdateFailureLog = status.message;
                    ShowErrorFmt(
                        "content onUpdate failed: sessionId={} area=\"{}\" error=\"{}\"",
                        sessionId,
                        contentArea->areaName,
                        status.message);
                }
                if (status.eventCoroutineId != 0)
                {
                    luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
                }
                continue;
            }

            static_cast<void>(ApplyLuaRuntimeStatus(result, *session, status));

            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }

            // A spawn this beat made reaches its owner now, not on the owner's next move. A failed
            // stream is undone as the move path undoes it, so the beat's own sends still go out and
            // the next tick or move retries the spawn and its onSpawn pass.
            // A shared area streams each of its people their own spawns, so the
            // owner's must not reach the participants through the beat's broadcast.
            const MapContentAreaState*               tickedArea = FindContentArea(*session, contentAreaId);
            const std::vector<MapContentParticipant> participants =
                tickedArea != nullptr ? tickedArea->participants : std::vector<MapContentParticipant>{};
            const MapContentAreaState* currentArea = FindCurrentContentArea(*session, session->zoneId);
            if (session->zoneInComplete && currentArea != nullptr &&
                currentArea == FindContentArea(*session, contentAreaId))
            {
                const std::size_t                sendsBefore          = result.clientSends.size();
                const MapRuntimeError            errorBefore          = result.error;
                const std::vector<std::uint32_t> streamedActorsBefore = session->streamedActorIds;
                const std::vector<std::uint32_t> streamedTruthActorsBefore =
                    session->streamedTruthGatheringActorIds;
                if (!StreamCurrentContentAreaActors(result, *session))
                {
                    result.clientSends.resize(sendsBefore);
                    session->streamedActorIds               = streamedActorsBefore;
                    session->streamedTruthGatheringActorIds = streamedTruthActorsBefore;
                    result.error                            = errorBefore;
                }
                else if (!participants.empty())
                {
                    AddressUntargetedSends(result.clientSends, sendsBefore, sessionId);
                }
            }
            for (const MapContentParticipant& participant : participants)
            {
                MapSession* member = sessions_.GetSession(participant.sessionId);
                if (member == nullptr || !member->zoneInComplete || tickedArea == nullptr ||
                    ResolveParticipantArea(*member) != tickedArea)
                {
                    continue;
                }
                MapRuntimeResult                 memberStream;
                const std::vector<std::uint32_t> streamedActorsBefore      = member->streamedActorIds;
                const std::vector<std::uint32_t> streamedTruthActorsBefore = member->streamedTruthGatheringActorIds;
                if (!StreamCurrentContentAreaActors(memberStream, *member))
                {
                    member->streamedActorIds               = streamedActorsBefore;
                    member->streamedTruthGatheringActorIds = streamedTruthActorsBefore;
                    continue;
                }
                StampClientPacketTargets(memberStream.clientSends, member->sessionId);
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(memberStream.clientSends.begin()),
                    std::make_move_iterator(memberStream.clientSends.end()));
            }
            // A participant the hook sent back has a fresh actor table; the beat names actors it no longer has.
            std::erase_if(
                tickAudience,
                [this, sessionId, contentAreaId](const std::uint32_t audienceSessionId)
                {
                    if (audienceSessionId == sessionId)
                    {
                        return false;
                    }
                    const MapSession* member = sessions_.GetSession(audienceSessionId);
                    return member == nullptr || !member->contentParticipation.has_value() ||
                           member->contentParticipation->ownerSessionId != sessionId ||
                           member->contentParticipation->contentAreaId != contentAreaId;
                });

            if (!result.clientSends.empty())
            {
                BroadcastToZoneAudience(zoneId, std::move(result.clientSends), tickAudience);
            }

            // onUpdate is where an escort ejects its owner: the zone-in burst
            // that warp built belongs to that owner alone, and the beat's
            // broadcast above is already queued ahead of it.
            QueueZoneInSendsForSession(result, sessionId);
        }
    }
    ReleaseSuspendedGuildleveSessions(nowMillis);
}

bool MapRuntime::ApplyLuaDirectorCreate(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    std::span<const std::uint8_t> encodedLuaParams)
{
    if (action.actorId == 0 || action.directorPath.empty())
    {
        return FailLuaAction(result, status, "ZoneCreateDirector");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "ZoneCreateDirector");
    }

    MapDirectorState*   existing       = FindDirector(*session, action.actorId);
    const std::uint32_t directorZoneId = action.destinationZoneId != 0
                                             ? action.destinationZoneId
                                             : ActiveCharacterZoneId(*session);
    if (existing != nullptr)
    {
        session->RegisterDirector(*existing);
        existing->zoneId          = directorZoneId;
        existing->scriptPath      = action.directorPath;
        existing->hasContentGroup = action.directorHasContentGroup;
        existing->encodedCreateParams.assign(
            encodedLuaParams.begin(),
            encodedLuaParams.end());
        if (existing->hasContentGroup)
        {
            static_cast<void>(EnsureDirectorContentGroup(*session, *existing));
        }
        return true;
    }

    MapDirectorState director;
    director.directorId      = session->nextDirectorId;
    director.actorId         = action.actorId;
    director.zoneId          = directorZoneId;
    director.scriptPath      = action.directorPath;
    director.hasContentGroup = action.directorHasContentGroup;
    director.encodedCreateParams.assign(encodedLuaParams.begin(), encodedLuaParams.end());
    session->directors.push_back(std::move(director));
    MapDirectorState& created = session->directors.back();
    session->RegisterDirector(created);
    if (created.hasContentGroup)
    {
        static_cast<void>(EnsureDirectorContentGroup(*session, created));
    }
    ++session->nextDirectorId;
    return true;
}

bool MapRuntime::ApplyLuaContentAreaCreate(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    std::span<const std::uint8_t> encodedLuaParams)
{
    if (action.actorId == 0 || action.memberActorId == 0 || action.contentAreaClassPath.empty() || action.contentAreaContentScript.empty() || action.contentAreaName.empty() || action.directorPath.empty() ||
        (action.contentAreaName.starts_with("SimpleContentGL") && action.guildleveId == 0))
    {
        return FailLuaAction(result, status, "ZoneCreateContentArea");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "ZoneCreateContentArea");
    }

    const MapLuaContentDeclaration declared =
        luaRuntime_ != nullptr ? luaRuntime_->ContentDeclaration(action.contentAreaName) : MapLuaContentDeclaration{};
    if (declared.exclusive &&
        (session->contentParticipation.has_value() || session->character->currentPrivateArea.has_value() ||
         std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [](const MapContentAreaState& area)
                     {
                         return !area.isFinished;
                     })))
    {
        return FailLuaAction(result, status, "Exclusive content already owns the player");
    }

    // Content directors must use the content zone to survive packet filtering.
    const std::uint32_t contentZoneId = action.destinationZoneId != 0
                                            ? action.destinationZoneId
                                            : ActiveCharacterZoneId(*session);
    if (action.destinationZoneId != 0 && zoneRegistry_.GetZone(contentZoneId) == nullptr)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action ZoneCreateContentArea: unknown destination zone " + std::to_string(contentZoneId) + " for content area " + action.contentAreaName);
        return false;
    }

    // A party create admits all of the leader's members or none, before anything is allocated.
    std::vector<std::uint32_t> admittedSessionIds;
    if (action.contentMaxPartySize != 0)
    {
        std::string refusal;
        if (!AdmitContentParticipants(
                *session,
                action,
                status.zoneId,
                RezoneDirectorActorId(action.actorId, contentZoneId),
                admittedSessionIds,
                refusal))
        {
            ShowInfoFmt(
                "content area: party admission refused sessionId={} privateArea=\"{}\" reason={}",
                status.sessionId,
                action.contentAreaName,
                refusal);
            if (HasCurrentEvent(*session))
            {
                EventRuntimeResult endResult = EndCurrentEvent(status.sessionId);
                if (endResult.Succeeded())
                {
                    result.clientSends.insert(
                        result.clientSends.end(),
                        std::make_move_iterator(endResult.clientSends.begin()),
                        std::make_move_iterator(endResult.clientSends.end()));
                }
            }
            SetLuaActionFailure(
                result,
                status,
                "failed to apply Lua runtime action ZoneCreateContentArea: party admission refused (" + refusal + ")");
            return false;
        }
    }

    ContentAreaCreateRegistration registration;
    registration.previousCurrentContentGroupId = session->currentContentGroupId;

    // Rezone director ids while preserving same-dispatch recorded-id lookups.
    const std::uint32_t directorActorId =
        RezoneDirectorActorId(action.actorId, contentZoneId);
    registration.directorActorId = directorActorId;
    if (directorActorId != action.actorId)
    {
        if (MapDirectorState* recorded = FindDirector(*session, action.actorId);
            recorded != nullptr && recorded->actorId == action.actorId)
        {
            recorded->actorId                    = directorActorId;
            registration.renamedDirector         = true;
            registration.previousDirectorActorId = action.actorId;
            for (MapContentGroupState& group : session->contentGroups)
            {
                if (group.directorActorId == action.actorId)
                {
                    group.directorActorId = directorActorId;
                    registration.renamedContentGroupIds.push_back(group.groupId);
                }
            }
            if (session->loginDirectorActorId == action.actorId)
            {
                session->loginDirectorActorId     = directorActorId;
                registration.renamedLoginDirector = true;
            }
        }
        const auto existingAlias =
            session->directorActorIdAliases.find(action.actorId);
        registration.aliasKey     = action.actorId;
        registration.wroteAlias   = true;
        registration.aliasExisted = existingAlias != session->directorActorIdAliases.end();
        registration.previousAliasValue =
            registration.aliasExisted ? existingAlias->second : 0;
        session->directorActorIdAliases[action.actorId] = directorActorId;
    }

    const std::size_t contentGroupCountBeforeCreate = session->contentGroups.size();

    MapDirectorState* director = FindDirector(*session, directorActorId);
    if (director != nullptr)
    {
        registration.reusedDirector                      = true;
        registration.previousDirectorZoneId              = director->zoneId;
        registration.previousDirectorScriptPath          = director->scriptPath;
        registration.previousDirectorHasContentGroup     = director->hasContentGroup;
        registration.previousDirectorContentGroupId      = director->contentGroupId;
        registration.previousDirectorEncodedCreateParams = director->encodedCreateParams;

        session->RegisterDirector(*director);
        director->zoneId          = contentZoneId;
        director->scriptPath      = action.directorPath;
        director->hasContentGroup = true;
        director->encodedCreateParams.assign(
            encodedLuaParams.begin(),
            encodedLuaParams.end());
        static_cast<void>(EnsureDirectorContentGroup(*session, *director));
        if (session->contentGroups.size() > contentGroupCountBeforeCreate)
        {
            registration.createdContentGroupId = director->contentGroupId;
        }
    }
    else
    {
        MapDirectorState createdDirector;
        createdDirector.directorId      = session->nextDirectorId;
        createdDirector.actorId         = directorActorId;
        createdDirector.zoneId          = contentZoneId;
        createdDirector.scriptPath      = action.directorPath;
        createdDirector.hasContentGroup = true;
        createdDirector.encodedCreateParams.assign(
            encodedLuaParams.begin(),
            encodedLuaParams.end());
        session->directors.push_back(std::move(createdDirector));
        director = &session->directors.back();
        session->RegisterDirector(*director);
        static_cast<void>(EnsureDirectorContentGroup(*session, *director));
        ++session->nextDirectorId;
        registration.createdDirector = true;
        if (session->contentGroups.size() > contentGroupCountBeforeCreate)
        {
            registration.createdContentGroupId = director->contentGroupId;
        }
    }

    const std::optional<std::uint32_t> instanceSlot =
        AllocateContentInstanceSlot(contentZoneId);
    if (!instanceSlot.has_value())
    {
        ShowInfoFmt(
            "content area: slot pool exhausted sessionId={} privateArea=\"{}\" parentZoneId={} liveSlots={} slots={}",
            status.sessionId,
            action.contentAreaName,
            contentZoneId,
            contentInstanceSlots_[contentZoneId].size(),
            kContentInstanceSlotCount);
        UnwindContentAreaCreate(*session, registration);
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action ZoneCreateContentArea: no free content instance slot in zone " + std::to_string(contentZoneId));
        return false;
    }

    MapContentAreaState contentArea;
    contentArea.contentAreaId = session->nextContentAreaId;
    ++session->nextContentAreaId;
    contentArea.instanceSlot    = *instanceSlot;
    contentArea.ownerSessionId  = session->sessionId;
    contentArea.starterActorId  = action.memberActorId;
    contentArea.parentZoneId    = contentZoneId;
    contentArea.warpComplete    = action.contentInPlace;
    contentArea.inPlace         = action.contentInPlace;
    contentArea.privateAreaType = action.contentInPlace ? 0 : 1;
    contentArea.directorActorId = directorActorId;
    contentArea.areaClassPath   = action.contentAreaClassPath;
    contentArea.contentScript   = action.contentAreaContentScript;
    contentArea.areaName        = action.contentAreaName;
    contentArea.directorPath    = action.directorPath;
    contentArea.runId           = ++lastContentRunId_;
    if (action.guildleveId != 0)
    {
        const auto* owner                    = FindGuildleveDirector(*session, action.targetActorId);
        contentArea.guildleveId              = action.guildleveId;
        contentArea.guildleveAttemptCount    = owner->guildleve->attemptCount;
        contentArea.guildleveDirectorActorId = owner->actorId;
    }
    contentArea.tickBeforeArrival         = declared.tickBeforeArrival;
    contentArea.noTrusts                  = declared.noTrusts;
    const std::uint32_t contentAreaId     = contentArea.contentAreaId;
    const std::uint32_t contentAreaZoneId = contentArea.parentZoneId;
    registration.contentAreaId            = contentAreaId;
    registration.registeredContentArea    = true;
    session->RegisterContentArea(contentArea);
    session->contentAreas.push_back(std::move(contentArea));
    if (declared.noTrusts)
    {
        DismissTrustsForContent(*session, result);
    }

    if (luaRuntime_ != nullptr)
    {
        std::string_view      zoneName = status.zoneName;
        const ZoneDefinition* zone     = zoneRegistry_.GetZone(contentAreaZoneId);
        if (zone != nullptr)
        {
            zoneName = zone->zoneName;
        }

        GuildleveInteractionScope guildleveInteractionScope(
            luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, 0));
        MapLuaRuntimeStatus contentStatus =
            luaRuntime_->CallContentHook(
                *session,
                contentAreaZoneId,
                zoneName,
                contentAreaId,
                kOnCreateFunctionName);
        if (!ApplyLuaRuntimeStatus(result, *session, contentStatus))
        {
            if (contentStatus.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(contentStatus.eventCoroutineId);
            }

            // A half-built content area would keep answering roster lookups and
            // block the next create, so drop everything this call registered.
            if (MapSession* failedSession = sessions_.GetSession(status.sessionId);
                failedSession != nullptr)
            {
                // Drop rows onCreate already spawned before freeing the slot,
                // or the next instance to take it inherits them.
                if (const MapContentAreaState* halfBuilt =
                        FindContentArea(*failedSession, contentAreaId);
                    halfBuilt != nullptr)
                {
                    // A finish inside onCreate already fired the hook.
                    if (!halfBuilt->isFinished)
                    {
                        FireContentDestroy(*failedSession, *halfBuilt);
                    }
                    for (const MapContentActorState& actor : halfBuilt->spawnedActors)
                    {
                        ForgetPartyTargetMarks(actor.actorId);
                        mobs_.Remove(actor.actorId);
                        // An in-place spawn was already presented to the zone; withdraw its spawn row.
                        if (halfBuilt->inPlace)
                        {
                            RemoveAmbientMobSpawn(actor.actorId);
                        }
                    }
                    if (halfBuilt->inPlace)
                    {
                        // The owner is not exempt: it streamed the spawns like every viewer.
                        RemoveContentAreaActorsFromOtherStreams(*halfBuilt, 0);
                    }
                }
                UnwindContentAreaCreate(*failedSession, registration);

                // The client is still parked in the event that asked for the
                // duty. Close it so the next input is not swallowed.
                if (HasCurrentEvent(*failedSession))
                {
                    EventRuntimeResult endResult = EndCurrentEvent(status.sessionId);
                    if (endResult.Succeeded())
                    {
                        result.clientSends.insert(
                            result.clientSends.end(),
                            std::make_move_iterator(endResult.clientSends.begin()),
                            std::make_move_iterator(endResult.clientSends.end()));
                    }
                }
            }

            ReleaseContentInstanceSlot(contentAreaZoneId, *instanceSlot);
            return false;
        }
    }

    if (MapSession* owner = sessions_.GetSession(status.sessionId); owner != nullptr)
    {
        if (!admittedSessionIds.empty())
        {
            RegisterContentParticipants(*owner, contentAreaId, action.contentMaxPartySize, admittedSessionIds);
        }
        if (MapContentAreaState* created = FindContentArea(*owner, contentAreaId); created != nullptr)
        {
            created->admitted = true;
        }
    }

    ShowInfoFmt(
        "content area: created sessionId={} contentAreaId={} instanceId={:#x} privateArea=\"{}\" parentZoneId={} instanceSlot={} directorActorId={:#010x}",
        status.sessionId,
        contentAreaId,
        (static_cast<std::uint64_t>(status.sessionId) << 32) | contentAreaId,
        action.contentAreaName,
        contentAreaZoneId,
        *instanceSlot,
        directorActorId);

    return true;
}

const MapContentAreaState* MapRuntime::ResolveParticipantArea(
    const MapSession& session,
    const bool        requireArrival) const
{
    if (!session.contentParticipation.has_value() || !session.character.has_value())
    {
        return nullptr;
    }

    const MapContentParticipation& link = *session.contentParticipation;
    if (link.guildleveDetachPending)
    {
        return nullptr;
    }
    const MapSession* owner = sessions_.GetSession(link.ownerSessionId);
    if (owner == nullptr || owner == &session || owner->registrationGeneration != link.ownerRegistrationGeneration)
    {
        return nullptr;
    }

    const MapContentAreaState* area = FindContentArea(*owner, link.contentAreaId);
    if (area == nullptr || area->isFinished || area->registrationGeneration != link.areaRegistrationGeneration ||
        area->directorActorId != link.directorActorId ||
        std::none_of(
            area->participants.begin(),
            area->participants.end(),
            [&session](const MapContentParticipant& participant)
            {
                return participant.sessionId == session.sessionId &&
                       participant.registrationGeneration == session.registrationGeneration;
            }))
    {
        return nullptr;
    }
    if (area->guildleveId != 0)
    {
        const auto confirmed = worldPartySnapshots_.find(session.sessionId);
        if (confirmed == worldPartySnapshots_.end() || confirmed->second.mapGeneration != session.registrationGeneration ||
            confirmed->second.worldGeneration != session.worldRegistrationGeneration || confirmed->second.party.groupId != area->guildlevePartyGroupId ||
            std::find(confirmed->second.party.memberActorIds.begin(), confirmed->second.party.memberActorIds.end(), session.ActorId()) == confirmed->second.party.memberActorIds.end())
        {
            return nullptr;
        }
    }

    if (requireArrival && !CharacterInContentScope(session, *area))
    {
        return nullptr;
    }

    return area;
}

const MapContentGroupState* MapRuntime::ResolveSessionContentGroup(const MapSession& session) const
{
    if (session.currentContentGroupId == 0)
    {
        return nullptr;
    }
    if (const MapContentGroupState* own = FindContentGroup(session, session.currentContentGroupId);
        own != nullptr)
    {
        return own;
    }

    const MapContentAreaState* area = ResolveParticipantArea(session, false);
    if (area == nullptr)
    {
        return nullptr;
    }
    const MapSession*           owner = sessions_.GetSession(area->ownerSessionId);
    const MapContentGroupState* group =
        owner != nullptr ? FindContentGroup(*owner, session.currentContentGroupId) : nullptr;
    return group != nullptr && group->directorActorId == area->directorActorId ? group : nullptr;
}

bool MapRuntime::AdmitContentParticipants(
    const MapSession&           owner,
    const MapLuaRuntimeAction&  action,
    const std::uint32_t         sourceZoneId,
    const std::uint32_t         directorActorId,
    std::vector<std::uint32_t>& admittedSessionIds,
    std::string&                refusal) const
{
    admittedSessionIds.clear();
    if (!owner.character.has_value() || !owner.currentParty.has_value() ||
        owner.currentParty->isLocalContentBoundary || owner.currentParty->ownerActorId != owner.ActorId())
    {
        refusal = "notLeader";
        return false;
    }
    // The owner's recorded endEvent and resumed wait are already cleared, so an
    // event that went stale while parked is refused here, not waved through.
    if (const ContentEntrantCheck ownerCheck = EvaluateContentEntrant(owner, owner.currentParty->groupId, sourceZoneId, std::nullopt, 0.0);
        ownerCheck != ContentEntrantCheck::Ready)
    {
        refusal = ownerCheck == ContentEntrantCheck::OtherZone
                      ? std::string("leaderOtherZone")
                      : "leaderNotReady:" + std::string(ToString(ownerCheck));
        return false;
    }

    // Admission trusts only the roster World last confirmed for each registration.
    const MapPartyState& party        = *owner.currentParty;
    const auto           confirmedFor = [this, &party](const MapSession& member)
    {
        const auto snapshot = worldPartySnapshots_.find(member.sessionId);
        return snapshot != worldPartySnapshots_.end() &&
               snapshot->second.mapGeneration == member.registrationGeneration &&
               snapshot->second.worldGeneration == member.worldRegistrationGeneration &&
               snapshot->second.party.groupId == party.groupId &&
               snapshot->second.party.ownerActorId == party.ownerActorId &&
               snapshot->second.party.memberActorIds == party.memberActorIds;
    };
    if (!confirmedFor(owner))
    {
        refusal = "staleParty";
        return false;
    }
    // Trusts are never admitted to content, so only humans count and enter.
    std::vector<std::uint32_t> members;
    for (const std::uint32_t memberActorId : party.memberActorIds)
    {
        const MapSession* candidate = sessions_.FindSessionByCharacterId(memberActorId);
        if (memberActorId != owner.ActorId() && (candidate == nullptr || !candidate->isClientless))
        {
            members.push_back(memberActorId);
        }
    }
    if (members.size() + 1U > action.contentMaxPartySize)
    {
        refusal = "partyTooLarge";
        return false;
    }
    std::vector<std::uint32_t> requested = action.contentParticipantActorIds;
    std::sort(members.begin(), members.end());
    std::sort(requested.begin(), requested.end());
    if (members != requested)
    {
        refusal = "stalePrompt";
        return false;
    }

    std::vector<std::uint32_t> admitted;
    for (const std::uint32_t memberActorId : members)
    {
        const MapSession* member = sessions_.FindSessionByCharacterId(memberActorId);
        if (member == nullptr || !confirmedFor(*member))
        {
            refusal = "memberStaleParty:" + std::to_string(memberActorId);
            return false;
        }
        const ContentEntrantCheck check = EvaluateContentEntrant(
            *member,
            party.groupId,
            sourceZoneId,
            owner.character->position,
            kContentEntrantRadiusYalms);
        if (check != ContentEntrantCheck::Ready)
        {
            refusal = "memberNotReady:" + std::to_string(memberActorId) + ":" + std::string(ToString(check));
            return false;
        }
        // The participant receives a copy of the owner's director under the same actor id.
        if (member->loginDirectorActorId == directorActorId ||
            member->directorActorIdAliases.contains(directorActorId) ||
            member->directorActorIdAliases.contains(action.actorId) ||
            std::any_of(
                member->directors.begin(),
                member->directors.end(),
                [directorActorId](const MapDirectorState& director)
                {
                    return director.actorId == directorActorId;
                }))
        {
            refusal = "directorCollision:" + std::to_string(memberActorId);
            return false;
        }
        admitted.push_back(member->sessionId);
    }

    admittedSessionIds = std::move(admitted);
    return true;
}

void MapRuntime::RegisterContentParticipants(
    MapSession&                       owner,
    const std::uint32_t               contentAreaId,
    const std::uint8_t                maxPartySize,
    const std::vector<std::uint32_t>& admittedSessionIds)
{
    MapContentAreaState* area = FindContentArea(owner, contentAreaId);
    if (area == nullptr)
    {
        return;
    }
    area->maxPartySize                    = maxPartySize;
    const std::uint64_t   areaGeneration  = owner.RegisterContentArea(*area);
    const std::uint32_t   directorActorId = area->directorActorId;
    MapDirectorState*     ownerDirector   = FindDirector(owner, directorActorId);
    MapContentGroupState* group           = FindContentGroupByDirector(owner, directorActorId);

    for (const std::uint32_t memberSessionId : admittedSessionIds)
    {
        MapSession* member = sessions_.GetSession(memberSessionId);
        if (member == nullptr || !member->character.has_value())
        {
            continue;
        }

        area->participants.push_back(
            { member->sessionId,
              member->registrationGeneration,
              member->worldRegistrationGeneration,
              member->character->currentZoneId,
              member->character->position });
        static_cast<void>(AppendUniqueActorId(area->admittedCharacterIds, member->ActorId()));
        if (group != nullptr)
        {
            static_cast<void>(AppendUniqueActorId(group->memberActorIds, member->ActorId()));
        }
        if (ownerDirector != nullptr)
        {
            static_cast<void>(AppendUniqueActorId(ownerDirector->memberActorIds, member->ActorId()));
        }
        member->contentParticipation = MapContentParticipation{
            owner.sessionId, owner.registrationGeneration, contentAreaId, areaGeneration, directorActorId
        };
        member->guildleveParticipationView = [this, sessionId = member->sessionId, generation = member->registrationGeneration]() -> const MapContentAreaState*
        {
            const MapSession* participant = sessions_.GetSession(sessionId);
            return participant && participant->registrationGeneration == generation ? ResolveParticipantArea(*participant, false) : nullptr;
        };

        MapDirectorState mirror;
        if (ownerDirector != nullptr)
        {
            mirror = *ownerDirector;
        }
        mirror.actorId                = directorActorId;
        mirror.zoneId                 = area->parentZoneId;
        mirror.isOwned                = true;
        mirror.isStarted              = true;
        mirror.isLoginDirector        = false;
        mirror.isParticipantMirror    = true;
        mirror.registrationGeneration = 0;
        mirror.guildleve.reset();
        member->directors.push_back(std::move(mirror));
        member->RegisterDirector(member->directors.back());

        ShowInfoFmt(
            "content area: participant admitted ownerSessionId={} sessionId={} contentAreaId={} instanceId={:#x}",
            owner.sessionId,
            member->sessionId,
            contentAreaId,
            ContentInstanceIdOf(*area));
    }
}

void MapRuntime::WarpContentParticipants(
    const std::uint32_t        ownerSessionId,
    const std::uint32_t        contentAreaId,
    const MapLuaRuntimeAction& action,
    const protocol::SubPacket* ownerKick)
{
    MapSession* owner = sessions_.GetSession(ownerSessionId);
    if (owner == nullptr)
    {
        return;
    }
    const MapContentAreaState* area = FindContentArea(*owner, contentAreaId);
    if (area == nullptr || area->isFinished || area->participants.empty())
    {
        return;
    }

    const std::string   areaName        = area->areaName;
    const std::uint32_t privateAreaType = area->privateAreaType;
    const std::uint32_t parentZoneId    = area->parentZoneId;
    const std::uint64_t instanceId      = ContentInstanceIdOf(*area);
    const std::uint32_t directorActorId = area->directorActorId;
    const std::uint64_t partyGroupId    = area->guildleveId != 0 ? area->guildlevePartyGroupId : owner->currentParty.has_value() ? owner->currentParty->groupId
                                                                                                                                 : 0;
    const auto          participants    = area->participants;
    const auto          definition      = area->guildleveId != 0 && luaRuntime_ ? luaRuntime_->FindGuildleveDefinition(area->guildleveId) : std::nullopt;
    const bool          fieldcraft      = definition && definition->catalog.placement &&
                                          (definition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::GatherItems ||
                                           definition->catalog.placement->objectiveMode == data::guildleves::ObjectiveMode::GatherPoints);

    for (const MapContentParticipant& participant : participants)
    {
        MapSession* member = sessions_.GetSession(participant.sessionId);
        if (member == nullptr || !member->character.has_value() ||
            member->registrationGeneration != participant.registrationGeneration ||
            ResolveParticipantArea(*member, false) == nullptr ||
            member->contentParticipation->ownerSessionId != ownerSessionId ||
            member->contentParticipation->contentAreaId != contentAreaId ||
            (area->inPlace ? (member->loginDirectorActorId == directorActorId || !member->zoneInComplete)
                           : member->character->currentContentInstanceId == instanceId))
        {
            continue;
        }

        MapRuntimeResult routed;
        routed.scope = member->ipcScope;
        if (!Inventory().CloseLocalGuildleveSynthesisForTransfer(*member, "local-synthesis-participant-warp"))
        {
            routed.error                    = MapRuntimeError::CharacterSaveFailed;
            routed.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
            ShowWarningFmt("content area: participant synthesis close failed: sessionId={} error={}", member->sessionId, ToString(routed.error));
            continue;
        }

        owner                                     = sessions_.GetSession(ownerSessionId);
        MapDirectorState*           ownerDirector = owner != nullptr ? FindDirector(*owner, directorActorId) : nullptr;
        const MapContentGroupState* group =
            owner != nullptr ? FindContentGroupByDirector(*owner, directorActorId) : nullptr;
        const auto mirror = std::find_if(
            member->directors.begin(),
            member->directors.end(),
            [directorActorId](const MapDirectorState& director)
            {
                return director.isParticipantMirror && director.actorId == directorActorId;
            });
        if (area->guildleveId != 0 && member->isLinkDead)
        {
            continue;
        }
        // The warp rides the create's batch, so range was settled at admission.
        // The helper still stands where it was admitted, not in the content zone.
        const ContentEntrantCheck check =
            EvaluateContentEntrant(*member, partyGroupId, participant.returnZoneId, std::nullopt, 0.0, true, fieldcraft);
        if (area->guildleveId != 0 && (check == ContentEntrantCheck::InEvent || check == ContentEntrantCheck::Zoning))
        {
            continue;
        }
        if (check != ContentEntrantCheck::Ready || ownerDirector == nullptr || group == nullptr ||
            mirror == member->directors.end())
        {
            ShowInfoFmt(
                "content area: participant dropped before warp ownerSessionId={} sessionId={} contentAreaId={} check={} director={} group={}",
                ownerSessionId,
                member->sessionId,
                contentAreaId,
                ToString(check),
                ownerDirector != nullptr,
                group != nullptr);
            DetachContentParticipation(*member, "warp-recheck");
            continue;
        }

        // The owner's director started after admission, so its state is copied again.
        mirror->directorId          = ownerDirector->directorId;
        mirror->scriptPath          = ownerDirector->scriptPath;
        mirror->contentGroupId      = ownerDirector->contentGroupId;
        mirror->hasContentGroup     = ownerDirector->hasContentGroup;
        mirror->spawnImmediate      = ownerDirector->spawnImmediate;
        mirror->memberActorIds      = ownerDirector->memberActorIds;
        mirror->encodedCreateParams = ownerDirector->encodedCreateParams;
        mirror->encodedStartParams  = ownerDirector->encodedStartParams;
        const std::uint64_t groupId = group->groupId;

        if (area->inPlace)
        {
            // No zone change: the member joins the duty where it stands. The Directors,
            // the group roster (its duty nameplate icon) and the sync values arrive now;
            // the duty stream sends the run's enemies on the same beat.
            member->activeBattleCommand.ClearPendingPlayerCommand();
            member->currentContentGroupId = groupId;
            member->loginDirectorActorId  = directorActorId;
            MapRuntimeResult shown;
            shown.scope = member->ipcScope;
            for (const MapDirectorState& held : member->directors)
            {
                if ((held.actorId != directorActorId && held.actorId != area->guildleveDirectorActorId) || !CanProjectDirector(held))
                {
                    continue;
                }
                if (!AppendDirectorProjectionPackets(shown, *member, held, zoneRegistry_, shown.clientSends) ||
                    !runtime_detail::AppendGuildleveDirectorSync(held, shown.clientSends))
                {
                    shown.clientSends.clear();
                    break;
                }
            }
            EventRuntimeResult roster = Social().SendCurrentContentGroup(member->sessionId, parentZoneId);
            shown.clientSends.insert(
                shown.clientSends.end(),
                std::make_move_iterator(roster.clientSends.begin()),
                std::make_move_iterator(roster.clientSends.end()));
            AppendPendingSessionSends(member->sessionId, std::move(shown.clientSends));
            continue;
        }

        member->activeBattleCommand.ClearPendingPlayerCommand();
        RecordContentReturnPoint(*member->character, participant.returnZoneId, participant.returnPosition);
        MoveCharacterToZone(*member, parentZoneId);
        CharacterCore& character           = *member->character;
        character.destinationZoneId        = 0;
        character.destinationSpawnType     = static_cast<std::uint8_t>(action.spawnType);
        character.currentPrivateArea       = areaName;
        character.currentPrivateAreaType   = privateAreaType;
        character.currentContentInstanceId = instanceId;
        character.position                 = action.destinationPosition;
        member->currentTarget              = kInvalidActorId;
        member->attackTarget               = protocol::map::kSetTargetNoAttackTarget;
        member->isAutoAttackEnabled        = false;
        member->currentContentGroupId      = groupId;
        member->loginDirectorActorId       = directorActorId;
        static_cast<void>(Movement().StagePositionPersistence(*member));

        if (!Social().AppendPreWarpPartyAnnounce(routed.clientSends, *member, parentZoneId))
        {
            routed.clientSends.clear();
        }
        // Each member's client waits in the loading screen for its own entry kick, which
        // follows the content group as the owner's does.
        bool memberKicked = false;
        if (ownerKick != nullptr)
        {
            EventRuntimeResult memberGroup = Social().SendCurrentContentGroup(member->sessionId, parentZoneId);
            if (memberGroup.Succeeded() && !memberGroup.clientSends.empty() &&
                ownerKick->payload.size() >= sizeof(std::uint32_t))
            {
                routed.clientSends.insert(routed.clientSends.end(),
                                          std::make_move_iterator(memberGroup.clientSends.begin()),
                                          std::make_move_iterator(memberGroup.clientSends.end()));
                protocol::SubPacket kick          = *ownerKick;
                const std::uint32_t memberActorId = member->character->id;
                std::memcpy(kick.payload.data(), &memberActorId, sizeof(memberActorId));
                kick.header.sourceId = memberActorId;
                routed.clientSends.push_back(std::move(kick));
                memberKicked = true;
            }
        }
        StampClientPacketTargets(routed.clientSends, member->sessionId);
        if (!ApplyZoneInIntent(routed, member->sessionId, MapRuntimeIntent::DoContentTransferZoneIn, memberKicked))
        {
            QueuePendingBackendSends(participant.sessionId, routed, true);

            ShowWarningFmt(
                "content area: participant warp failed ownerSessionId={} sessionId={} contentAreaId={} error={}",
                ownerSessionId,
                member->sessionId,
                contentAreaId,
                ToString(routed.error));
            if (MapSession* failed = sessions_.GetSession(participant.sessionId);
                failed != nullptr && failed->character.has_value())
            {
                failed->character->currentPrivateArea.reset();
                failed->character->currentPrivateAreaType   = 0;
                failed->character->currentContentInstanceId = 0;
                failed->character->position                 = participant.returnPosition;
                failed->character->contentReturn.reset();
                static_cast<void>(Movement().StagePositionPersistence(*failed));
                DetachContentParticipation(*failed, "warp-failed");
            }
            continue;
        }
        RouteResultTailToSession(routed, 0, 0, participant.sessionId);
        QueuePendingBackendSends(participant.sessionId, routed);

        ShowInfoFmt(
            "content area: participant warp ownerSessionId={} sessionId={} contentAreaId={} instanceId={:#x} privateArea=\"{}\"",
            ownerSessionId,
            participant.sessionId,
            contentAreaId,
            instanceId,
            areaName);
    }
}

void MapRuntime::DetachContentParticipation(
    MapSession&            session,
    const std::string_view reason)
{
    if (!session.contentParticipation.has_value())
    {
        return;
    }

    const MapContentParticipation link = *session.contentParticipation;
    if (link.guildleveId != 0 &&
        (!ReconcileGuildleveGatherAction(session) || !ReconcileGuildleveHelperGather(session)))
    {
        session.contentParticipation->guildleveDetachPending = true;
        return;
    }
    if (link.guildleveId != 0 && link.guildleveAttemptCount != 0)
    {
        auto* entry = FindRegionalGuildleve(session, link.guildleveId);
        if (entry && entry->attemptCount == link.guildleveAttemptCount && entry->state == CharacterRegionalGuildleve::AttemptState::Active)
        {
            session.contentParticipation->guildleveDetachPending = true;
            if (session.guildleveTerminalSaving || session.guildleveInteractionSaving || session.guildleveRewardSaving)
            {
                return;
            }
            auto failed = *entry;
            failed.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Failed);
            if (session.contentParticipation->guildleveDetachTime == 0)
            {
                session.contentParticipation->guildleveDetachTime = std::max<std::uint32_t>(CurrentSecondsUtc(), 1);
            }
            failed.startTime                = 0;
            failed.completionTime           = session.contentParticipation->guildleveDetachTime;
            session.guildleveTerminalSaving = true;
            const auto saved                = SaveRegionalGuildleve(session.ActorId(), failed);
            session.guildleveTerminalSaving = false;
            if (!saved.Succeeded())
            {
                return;
            }
            *entry = failed;
            if (const auto update = BuildRegionalGuildleveUpdatePacket(session.ActorId(), *entry); update && !session.isLinkDead)
            {
                AppendPendingSessionSends(session.sessionId, { *update });
            }
        }
    }
    // An in-place member's client holds the run's Directors, which no zone change removes.
    std::vector<std::uint32_t> shownDirectorIds;
    if (MapSession* shownOwner = sessions_.GetSession(link.ownerSessionId);
        shownOwner != nullptr && shownOwner != &session && session.loginDirectorActorId == link.directorActorId)
    {
        if (const MapContentAreaState* shownArea = FindContentArea(*shownOwner, link.contentAreaId);
            shownArea != nullptr && shownArea->inPlace)
        {
            for (const MapDirectorState& held : session.directors)
            {
                if (held.isParticipantMirror && CanProjectDirector(held) &&
                    (held.actorId == link.directorActorId || held.actorId == shownArea->guildleveDirectorActorId))
                {
                    shownDirectorIds.push_back(held.actorId);
                }
            }
        }
    }
    session.contentParticipation.reset();
    session.guildleveParticipationView = {};
    session.guildleveGatherSources.clear();
    session.pendingGuildleveHelperGather.reset();
    const std::uint32_t actorId = session.ActorId();
    if (MapSession* owner = sessions_.GetSession(link.ownerSessionId);
        owner != nullptr && owner != &session && owner->registrationGeneration == link.ownerRegistrationGeneration)
    {
        if (MapContentAreaState* area = FindContentArea(*owner, link.contentAreaId);
            area != nullptr && area->registrationGeneration == link.areaRegistrationGeneration)
        {
            std::erase_if(area->guildleveGatherReservations, [actorId](const auto& reservation)
                          {
                              return reservation.second == actorId;
                          });
            std::erase_if(
                area->participants,
                [&session](const MapContentParticipant& participant)
                {
                    return participant.sessionId == session.sessionId;
                });
        }
        for (MapContentGroupState& group : owner->contentGroups)
        {
            if (group.directorActorId == link.directorActorId)
            {
                static_cast<void>(RemoveActorId(group.memberActorIds, actorId));
            }
        }
        for (MapDirectorState& director : owner->directors)
        {
            if (director.actorId == link.directorActorId)
            {
                static_cast<void>(RemoveActorId(director.memberActorIds, actorId));
            }
        }
    }

    std::erase_if(
        session.directors,
        [](const MapDirectorState& director)
        {
            return director.isParticipantMirror;
        });
    std::erase_if(
        session.directorActorIdAliases,
        [&link](const auto& alias)
        {
            return alias.second == link.directorActorId;
        });
    if (session.loginDirectorActorId == link.directorActorId)
    {
        session.loginDirectorActorId = 0;
    }
    if (session.currentContentGroupId != 0)
    {
        if (session.character.has_value() && !session.character->currentPrivateArea.has_value() &&
            session.character->currentContentInstanceId == 0 && !session.isLinkDead)
        {
            // An in-place member stays in the zone, so its client is told the duty group ended;
            // that removes its duty nameplate icon. A private-area member's zone change does it.
            std::vector<protocol::SubPacket> release;
            if (runtime_detail::AppendDutyGroupRelease(session, link.directorActorId, session.currentContentGroupId, release))
            {
                AppendPendingSessionSends(session.sessionId, std::move(release));
            }
        }
        session.activeBattleCommand.ClearPendingPlayerCommand();
        session.currentContentGroupId = 0;
    }
    if (!shownDirectorIds.empty() && !session.isLinkDead)
    {
        std::vector<protocol::SubPacket> removals;
        for (const std::uint32_t shownId : shownDirectorIds)
        {
            AppendActorDespawn(removals, shownId);
        }
        AppendPendingSessionSends(session.sessionId, std::move(removals));
    }

    ShowInfoFmt(
        "content area: participant detached ownerSessionId={} sessionId={} contentAreaId={} reason={}",
        link.ownerSessionId,
        session.sessionId,
        link.contentAreaId,
        reason);
}

void MapRuntime::ReturnContentParticipants(
    const std::uint32_t                ownerSessionId,
    const std::uint64_t                ownerRegistrationGeneration,
    const std::uint32_t                contentAreaId,
    std::vector<MapContentParticipant> participants,
    const std::string_view             reason)
{
    const std::uint64_t instanceId = (static_cast<std::uint64_t>(ownerSessionId) << 32) | contentAreaId;

    for (const MapContentParticipant& participant : participants)
    {
        MapSession* member = sessions_.GetSession(participant.sessionId);
        if (member == nullptr || !member->character.has_value() ||
            member->registrationGeneration != participant.registrationGeneration ||
            !member->contentParticipation.has_value() ||
            member->contentParticipation->ownerSessionId != ownerSessionId ||
            member->contentParticipation->ownerRegistrationGeneration != ownerRegistrationGeneration ||
            member->contentParticipation->contentAreaId != contentAreaId)
        {
            continue;
        }

        // A knocked-out participant stays where it fell, as the owner does, until its own Return.
        const bool arrived = member->character->currentContentInstanceId == instanceId;
        if (!Movement().AirshipPositionFenced(member->character->id) && (!arrived || member->IsKO()))
        {
            DetachContentParticipation(*member, reason);
            continue;
        }

        // A refused return (a pending medicine save) keeps the link; one that fails after the zone
        // change detached it (a failed zone-in load) does not. A content tick retries either.
        if (!TryReturnContentParticipant(*member, participant.returnZoneId, participant.returnPosition))
        {
            pendingParticipantReturns_[participant.sessionId] =
                PendingParticipantReturn{ member->registrationGeneration, participant.returnZoneId, participant.returnPosition };
            ShowWarningFmt(
                "content area: participant return deferred ownerSessionId={} sessionId={} contentAreaId={} reason={}",
                ownerSessionId,
                participant.sessionId,
                contentAreaId,
                reason);
            continue;
        }

        ShowInfoFmt(
            "content area: participant returned ownerSessionId={} sessionId={} contentAreaId={} zoneId={} reason={}",
            ownerSessionId,
            participant.sessionId,
            contentAreaId,
            participant.returnZoneId,
            reason);
    }
}

bool MapRuntime::TryReturnContentParticipant(
    MapSession&              member,
    const std::uint32_t      zoneId,
    const CharacterPosition& position)
{
    // Preserve placement and participation before either zone change or KO detach.
    if (member.character && Movement().AirshipPositionFenced(member.character->id))
    {
        return false;
    }
    // A member still in its own scene on the director leaves when that scene ends; the retry
    // moves it then. The owner skipping its scene does not cut the member's short.
    if (member.contentParticipation.has_value() && member.currentEventOwner != 0 &&
        member.currentEventOwner == member.contentParticipation->directorActorId)
    {
        return false;
    }
    // Keep KO members in place on every return path; their own Return owns revival.
    if (member.IsKO())
    {
        DetachContentParticipation(member, "return-ko");
        return !member.contentParticipation;
    }
    const std::uint32_t sessionId = member.sessionId;
    MapRuntimeResult    routed;
    routed.scope = member.ipcScope;
    if (!Movement().ChangePlayerZone(routed, sessionId, zoneId, position, kContentReturnSpawnType, std::nullopt, 0))
    {
        return false;
    }
    RouteResultTailToSession(routed, 0, 0, sessionId);
    QueuePendingBackendSends(sessionId, routed);

    return true;
}

void MapRuntime::RetryPendingParticipantReturns()
{
    // A retried zone change may record another return, so walk a snapshot.
    std::vector<std::uint32_t> sessionIds;
    sessionIds.reserve(pendingParticipantReturns_.size());
    for (const auto& [sessionId, target] : pendingParticipantReturns_)
    {
        sessionIds.push_back(sessionId);
    }
    for (const std::uint32_t sessionId : sessionIds)
    {
        const auto pending = pendingParticipantReturns_.find(sessionId);
        if (pending == pendingParticipantReturns_.end())
        {
            continue;
        }
        const PendingParticipantReturn target = pending->second;
        MapSession*                    member = sessions_.GetSession(sessionId);
        // Session ids are character ids; hold stale work even without a live registration.
        if (Movement().AirshipPositionFenced(sessionId))
        {
            continue;
        }
        if (member == nullptr || !member->character.has_value() ||
            member->registrationGeneration != target.registrationGeneration)
        {
            pendingParticipantReturns_.erase(pending);
            continue;
        }
        // A knocked-out participant stays where it fell, as at the finish.
        if (member->IsKO())
        {
            pendingParticipantReturns_.erase(pending);
            DetachContentParticipation(*member, "return-retry-ko");
            continue;
        }
        pendingParticipantReturns_.erase(pending);
        if (!TryReturnContentParticipant(*member, target.zoneId, target.position))
        {
            pendingParticipantReturns_[sessionId] = target;
            continue;
        }
        ShowInfoFmt(
            "content area: participant returned sessionId={} zoneId={} reason=retry",
            sessionId,
            target.zoneId);
    }
}

bool MapRuntime::ApplyLuaContentAreaContentFinished(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaContentFinished");
    }

    MapContentAreaState* contentArea = FindContentArea(*session, action.contentAreaId);
    if (contentArea == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaContentFinished");
    }
    if (contentArea->guildleveId != 0)
    {
        if (!SyncGuildleveParticipants(*session, *contentArea))
        {
            return FailLuaAction(result, status, "guildleveParticipantSavePending");
        }
        const auto* owner = FindGuildleveDirector(*session, contentArea->guildleveDirectorActorId);
        const auto* entry = FindRegionalGuildleve(*session, contentArea->guildleveId);
        if (!entry || entry->attemptCount != contentArea->guildleveAttemptCount ||
            (owner != nullptr && (owner->guildleve->attemptCount != entry->attemptCount ||
                                  owner->guildleve->pendingTerminalJournal)) ||
            (entry->state != CharacterRegionalGuildleve::AttemptState::Completed &&
             entry->state != CharacterRegionalGuildleve::AttemptState::Failed))
        {
            return FailLuaAction(result, status, "ContentAreaContentFinished");
        }
    }

    if (!contentArea->isFinished)
    {
        FireContentDestroy(*session, *contentArea);
    }

    // A repeat finish must not hand the same slot out twice.
    const bool alreadyFinished = contentArea->isFinished;
    contentArea->isFinished    = true;

    // A run's parks go stale with its area.
    ClearContentAreaRunWaits(*session, *contentArea, "content-finished-stale-park");

    if (contentArea->directorActorId != 0 &&
        session->loginDirectorActorId == contentArea->directorActorId)
    {
        session->loginDirectorActorId = 0;
    }

    // Ended content directors must not reappear on a later zone-in.
    bool areaDirectorShown = false;
    if (contentArea->directorActorId != 0)
    {
        if (MapDirectorState* director =
                FindDirector(*session, contentArea->directorActorId);
            director != nullptr)
        {
            // An in-place run's Director was spawned to the client in the zone it stays in,
            // so no zone change removes it.
            areaDirectorShown   = contentArea->inPlace && !alreadyFinished && CanProjectDirector(*director);
            director->isStarted = false;
            director->isOwned   = false;
        }
        for (auto alias = session->directorActorIdAliases.begin();
             alias != session->directorActorIdAliases.end();)
        {
            if (alias->second == contentArea->directorActorId)
            {
                alias = session->directorActorIdAliases.erase(alias);
            }
            else
            {
                ++alias;
            }
        }
    }

    if (areaDirectorShown &&
        !AppendLuaActionResult(
            result,
            status,
            RemoveActor(status.sessionId, contentArea->directorActorId),
            "ContentAreaContentFinished"))
    {
        return false;
    }

    if (session->character.has_value())
    {
        SetActorModifier(
            *session, session->character->id, kMinimumHpLockModifierId, 0);
    }

    AppendContentAreaActorDespawns(*contentArea, result.clientSends);
    if (contentArea->inPlace)
    {
        // No zone change follows an in-place finish to clear the owner's stream, and a later run
        // that reuses an actor id must be sent again.
        for (const MapContentActorState& actor : contentArea->spawnedActors)
        {
            static_cast<void>(RemoveActorId(session->streamedActorIds, actor.actorId));
            static_cast<void>(RemoveActorId(session->streamedTruthGatheringActorIds, actor.actorId));
        }
    }
    contentArea->guildleveBonusChest.reset();
    // Queued before any participant return, so each removal precedes its warp.
    RemoveContentAreaActorsFromOtherStreams(*contentArea, session->sessionId);
    if (!alreadyFinished)
    {
        ReleaseContentInstanceSlot(
            contentArea->parentZoneId, contentArea->instanceSlot);
    }

    // The despawn pass just removed the fight's actors. A player still
    // swinging at one of them must disengage in the same batch or the
    // stance survives into the post-duty cutscene and warp.
    const bool attackTargetDespawned = std::any_of(
        contentArea->spawnedActors.begin(),
        contentArea->spawnedActors.end(),
        [session](const MapContentActorState& actor)
        {
            return actor.actorId == session->attackTarget;
        });
    if (attackTargetDespawned)
    {
        EventRuntimeResult disengage = DisengagePlayer(status.sessionId);
        if (disengage.Succeeded())
        {
            for (protocol::SubPacket& packet : disengage.clientSends)
            {
                result.clientSends.push_back(std::move(packet));
            }
        }
        session->currentTarget       = kInvalidActorId;
        session->attackTarget        = protocol::map::kSetTargetNoAttackTarget;
        session->isAutoAttackEnabled = false;
    }

    if (session->character.has_value() && session->currentParty.has_value() &&
        session->currentParty->isLocalContentBoundary)
    {
        ResetCurrentPartyToSoloSelf(*session);
    }

    // A finished run sends its admitted party members back where they joined.
    if (!contentArea->participants.empty())
    {
        ReturnContentParticipants(
            session->sessionId,
            session->registrationGeneration,
            contentArea->contentAreaId,
            contentArea->participants,
            "finished");
        contentArea = FindContentArea(*session, action.contentAreaId);
        if (contentArea == nullptr)
        {
            return true;
        }
    }

    ShowInfoFmt(
        "content area: finished sessionId={} contentAreaId={} instanceId={:#x} privateArea=\"{}\" spawnedActors={}",
        status.sessionId,
        contentArea->contentAreaId,
        ContentInstanceIdOf(*contentArea),
        contentArea->areaName,
        contentArea->spawnedActors.size());

    // The leave already released the group, and no exit cleanup will see this area again.
    if (contentArea->ownerLeft)
    {
        ShowInfoFmt(
            "content area: released after its owner left sessionId={} contentAreaId={}",
            status.sessionId,
            action.contentAreaId);
        std::erase_if(
            session->contentAreas,
            [contentAreaId = action.contentAreaId](const MapContentAreaState& state)
            {
                return state.contentAreaId == contentAreaId;
            });
    }

    return true;
}

bool MapRuntime::ApplyLuaContentAreaContentFailed(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || luaRuntime_ == nullptr)
    {
        return FailLuaAction(result, status, "ContentAreaContentFailed");
    }

    MapContentAreaState* contentArea = FindContentArea(*session, action.contentAreaId);
    if (contentArea == nullptr || contentArea->isFinished)
    {
        return FailLuaAction(result, status, "ContentAreaContentFailed");
    }

    // As a finish, except that a failing Guildleve area keeps every park.
    if (contentArea->guildleveId == 0)
    {
        ClearContentAreaRunWaits(*session, *contentArea, "content-failed-stale-park");
    }

    // onAbort may warp the player out, which erases finished areas and
    // reallocates session->contentAreas. Capture the name before the hook.
    const std::string failedAreaName = contentArea->areaName;

    const std::uint32_t   zoneId = contentArea->parentZoneId;
    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    GuildleveInteractionScope guildleveInteractionScope(
        luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, 0));
    MapLuaRuntimeStatus contentStatus = luaRuntime_->CallContentHook(
        *session,
        zoneId,
        zoneName,
        action.contentAreaId,
        kOnAbortFunctionName);
    if (!contentStatus.Succeeded() || !contentStatus.executed)
    {
        if (contentStatus.eventCoroutineId != 0)
        {
            luaRuntime_->ReleaseCoroutine(contentStatus.eventCoroutineId);
        }
        return FailLuaAction(result, status, "ContentAreaContentFailed");
    }

    const bool applied = ApplyLuaRuntimeStatus(result, *session, contentStatus);
    if (contentStatus.eventCoroutineId != 0)
    {
        luaRuntime_->ReleaseCoroutine(contentStatus.eventCoroutineId);
    }

    ShowInfoFmt(
        "content area: failed sessionId={} contentAreaId={} instanceId={:#x} privateArea=\"{}\" abortApplied={}",
        status.sessionId,
        action.contentAreaId,
        (static_cast<std::uint64_t>(status.sessionId) << 32) | action.contentAreaId,
        failedAreaName,
        applied);

    return applied;
}

bool MapRuntime::ApplyLuaDirectorAdd(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "AddDirector");
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return FailLuaAction(result, status, "AddDirector");
    }

    const std::uint32_t memberActorId = session->character.has_value()
                                            ? session->character->id
                                            : session->sessionId;
    AddDirectorMember(*session, *director, memberActorId);
    director->isOwned = true;
    return true;
}

bool MapRuntime::ApplyLuaDirectorSetLogin(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "SetLoginDirector");
    }

    for (MapDirectorState& director : session->directors)
    {
        director.isLoginDirector = false;
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr || !director->isOwned)
    {
        return true;
    }

    director->isLoginDirector     = true;
    session->loginDirectorActorId = director->actorId;
    return true;
}

bool MapRuntime::ApplyLuaDirectorStart(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapLuaRuntimeAction&    action,
    std::span<const std::uint8_t> encodedLuaParams)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "DirectorStartDirector");
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return FailLuaAction(result, status, "DirectorStartDirector");
    }

    director->isStarted      = true;
    director->spawnImmediate = action.directorSpawnImmediate;
    director->encodedStartParams.assign(encodedLuaParams.begin(), encodedLuaParams.end());
    if (director->spawnImmediate)
    {
        StartDirectorContentGroup(*session, *director);
        if (CanProjectDirector(*director) && !AppendDirectorProjectionPackets(
                                                 result,
                                                 *session,
                                                 *director,
                                                 zoneRegistry_,
                                                 result.clientSends))
        {
            return FailLuaAction(result, status, "DirectorStartDirector");
        }
    }

    if (luaRuntime_ != nullptr)
    {
        // Hook resolution requires the director's canonical id and content zone.
        const std::uint32_t   zoneId   = director->zoneId != 0
                                             ? director->zoneId
                                             : ActiveCharacterZoneId(*session);
        std::string_view      zoneName = status.zoneName;
        const ZoneDefinition* zone     = zoneRegistry_.GetZone(zoneId);
        if (zone != nullptr)
        {
            zoneName = zone->zoneName;
        }

        // The hook's own actions can move the Director list, so the id is read first.
        const std::uint32_t directorActorId = director->actorId;
        MapLuaRuntimeStatus directorStatus =
            luaRuntime_->CallDirectorHook(
                *session,
                zoneId,
                zoneName,
                directorActorId,
                kMainFunctionName);
        // The client starts no event on a Guildleve Director, so its main paces the start
        // with wait(). That park belongs to no client event and outlives the one open now.
        std::optional<MapLuaRuntimeStatus> pacedStart;
        if (director->guildleve.has_value() && directorStatus.Succeeded() &&
            directorStatus.eventCoroutineWaitKind == MapCoroutineWaitKind::Time)
        {
            pacedStart                      = directorStatus;
            directorStatus.eventCoroutineId = 0;
        }

        if (!ApplyLuaRuntimeStatus(result, *session, directorStatus))
        {
            const std::uint64_t coroutineId =
                pacedStart ? pacedStart->eventCoroutineId : directorStatus.eventCoroutineId;
            if (coroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(coroutineId);
            }

            return false;
        }

        if (pacedStart)
        {
            StoreLuaEventCoroutineWait(*session, *pacedStart);
            for (auto* park : { &session->backgroundCoroutineWait, &session->timedCoroutineWait })
            {
                if (park->has_value() && (*park)->coroutineId == pacedStart->eventCoroutineId)
                {
                    (*park)->eventOwner = 0;
                    (*park)->eventType  = 0;
                    (*park)->eventName.clear();
                    (*park)->pacedGuildleveDirectorActorId = directorActorId;
                }
            }
        }
    }

    return true;
}

bool MapRuntime::ApplyLuaDirectorAddMember(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || action.memberActorId == 0)
    {
        return FailLuaAction(result, status, "DirectorAddMember");
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return FailLuaAction(result, status, "DirectorAddMember");
    }

    AddDirectorMember(*session, *director, action.memberActorId);
    return true;
}

bool MapRuntime::ApplyLuaDirectorStartContentGroup(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "DirectorStartContentGroup");
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return FailLuaAction(result, status, "DirectorStartContentGroup");
    }

    StartDirectorContentGroup(*session, *director);
    // An in-place duty has no zone-in to carry the group, so the roster goes out here.
    // The client derives the owner's duty nameplate icon from this group's membership
    // (xivl-decomp:docs/actor/player-nameplate-icons.md, group kinds 30001 and 30006).
    const bool inPlaceDuty = director->hasContentGroup &&
                             std::any_of(session->contentAreas.begin(), session->contentAreas.end(), [director](const MapContentAreaState& area)
                                         {
                                             return area.inPlace && !area.isFinished && area.directorActorId == director->actorId;
                                         });
    if (inPlaceDuty &&
        !AppendLuaActionResult(
            result,
            status,
            Social().SendCurrentContentGroup(
                status.sessionId,
                director->zoneId != 0 ? director->zoneId : ActiveCharacterZoneId(*session)),
            "DirectorStartContentGroup"))
    {
        return false;
    }
    return true;
}

bool MapRuntime::ApplyLuaDirectorEnd(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        return FailLuaAction(result, status, "DirectorEnd");
    }

    MapDirectorState* director = FindDirector(*session, action.actorId);
    if (director == nullptr)
    {
        return true;
    }
    if (director->isParticipantMirror && session->contentParticipation && session->contentParticipation->guildleveId != 0)
    {
        return RemoveGuildleveParticipant(*session) || FailLuaAction(result, status, "Guildleve participant end save failed");
    }
    if (director->guildleve && (director->guildleve->pendingTerminalJournal ||
                                director->guildleve->phase == MapDirectorState::Guildleve::Phase::Started))
    {
        director->guildleve->endRequested = true;
        if (director->guildleve->pendingTerminalJournal)
        {
            return FailLuaAction(result, status, "guildleve terminal save is pending before director end");
        }
        if (!ApplyLuaGuildleveAbandon(result, status, action))
        {
            return false;
        }
    }
    if (director->isOwned && director->guildleve && session->character &&
        director->guildleve->phase == MapDirectorState::Guildleve::Phase::Failed &&
        !director->guildleve->pendingTerminalJournal)
    {
        const auto* journal         = FindRegionalGuildleve(*session, director->guildleve->guildleveId);
        const auto* area            = FindOwnedGuildleveContentArea(*session, session->zoneId);
        const bool  ownsCurrentArea = journal && journal->state == CharacterRegionalGuildleve::AttemptState::Failed &&
                                      journal->attemptCount == director->guildleve->attemptCount &&
                                      area && area->guildleveDirectorActorId == director->actorId && area->guildleveId == journal->guildleveId;
        if (ownsCurrentArea)
        {
            // The saved timeout continuation still needs this master to return its owner.
            director->guildleve->endRequested = true;
            return true;
        }
    }
    const std::uint32_t   directorActorId = director->actorId;
    const std::uint64_t   contentGroupId  = director->contentGroupId;
    MapContentGroupState* contentGroup    = contentGroupId != 0
                                                ? FindContentGroup(*session, contentGroupId)
                                                : nullptr;
    if (contentGroup != nullptr && contentGroup->directorActorId == directorActorId)
    {
        if (!AppendLuaActionResult(
                result,
                status,
                Social().DeleteGroup(status.sessionId, directorActorId, contentGroupId),
                "DirectorEnd"))
        {
            return false;
        }
        if (session->currentContentGroupId == contentGroupId &&
            session->character.has_value())
        {
            const protocol::map::SetActorPropertyValue clearCurrentGroup =
                protocol::map::MakeSetActorPropertyUInt32(
                    hash::MurmurHash2("charaWork.currentContentGroup"), 0);
            if (!AppendLuaActionResult(
                    result,
                    status,
                    SetActorPropertyValues(
                        status.sessionId,
                        session->character->id,
                        "charaWork/currentContentGroup",
                        std::span(&clearCurrentGroup, 1)),
                    "DirectorEnd"))
            {
                return false;
            }
        }
    }

    if (CanProjectDirector(*director) &&
        !AppendLuaActionResult(
            result,
            status,
            RemoveActor(status.sessionId, directorActorId),
            "DirectorEnd"))
    {
        return false;
    }

    if (HasCurrentEvent(*session) &&
        session->currentEventOwner == directorActorId &&
        !AppendLuaActionResult(
            result,
            status,
            EndCurrentEvent(status.sessionId, 5),
            "DirectorEnd"))
    {
        return false;
    }

    if (contentGroup != nullptr && contentGroup->directorActorId == directorActorId)
    {
        std::erase_if(
            session->contentGroups,
            [contentGroupId](const MapContentGroupState& group)
            {
                return group.groupId == contentGroupId;
            });
        if (session->currentContentGroupId == contentGroupId)
        {
            session->activeBattleCommand.ClearPendingPlayerCommand();
            session->currentContentGroupId = 0;
        }
    }
    if (session->loginDirectorActorId == directorActorId)
    {
        session->loginDirectorActorId = 0;
    }
    std::erase_if(
        session->directorActorIdAliases,
        [directorActorId](const auto& alias)
        {
            return alias.second == directorActorId;
        });
    std::erase_if(
        session->directors,
        [directorActorId](const MapDirectorState& candidate)
        {
            return candidate.actorId == directorActorId;
        });
    return true;
}

const MapContentAreaState* MapRuntime::FindActiveStarterContentArea(
    const MapSession& session,
    std::uint32_t     zoneId) const
{
    if (!session.character.has_value())
    {
        return nullptr;
    }

    const CharacterCore& character = *session.character;
    if (!character.currentPrivateArea.has_value())
    {
        return nullptr;
    }

    for (const MapContentAreaState& contentArea : session.contentAreas)
    {
        if (contentArea.ownerSessionId == session.sessionId && contentArea.parentZoneId == zoneId && contentArea.areaName == *character.currentPrivateArea && contentArea.privateAreaType == character.currentPrivateAreaType && IsStarterContentSpawnArea(contentArea) && !contentArea.spawnedActors.empty())
        {
            return &contentArea;
        }
    }

    // A party participant spawns and streams the owner's area.
    if (const MapContentAreaState* shared = ResolveParticipantArea(session);
        shared != nullptr && shared->parentZoneId == zoneId && IsStarterContentSpawnArea(*shared) &&
        !shared->spawnedActors.empty())
    {
        return shared;
    }

    return nullptr;
}

const MapContentAreaState* MapRuntime::FindCurrentContentArea(
    const MapSession& session,
    std::uint32_t     zoneId) const
{
    if (const MapContentAreaState* starter = FindActiveStarterContentArea(session, zoneId);
        starter != nullptr)
    {
        return starter;
    }
    if (const auto* shared = ResolveParticipantArea(session); shared && shared->guildleveId != 0 && shared->parentZoneId == zoneId)
    {
        return shared;
    }
    if (const MapContentAreaState* guildleve = FindOwnedGuildleveContentArea(session, zoneId);
        guildleve != nullptr)
    {
        return guildleve;
    }
    if (!session.character.has_value() || !session.character->currentPrivateArea.has_value())
    {
        return nullptr;
    }

    // The owner and each admitted participant carry the same instance stamps;
    // matching stamps alone admit no one. Areas with spawn data and guildleve
    // areas keep the two lookups above as their only owners.
    const CharacterCore&       character = *session.character;
    const MapContentAreaState* area      = FindLiveAmbientContentArea(character.currentContentInstanceId);
    if (area == nullptr || area->isFinished || area->guildleveId != 0 || IsStarterContentSpawnArea(*area) ||
        area->parentZoneId != zoneId || area->areaName != *character.currentPrivateArea ||
        area->privateAreaType != character.currentPrivateAreaType)
    {
        return nullptr;
    }
    if (area->ownerSessionId != session.sessionId && ResolveParticipantArea(session) != area)
    {
        return nullptr;
    }
    return area;
}

std::optional<std::uint32_t> MapRuntime::NextGmActorNumber()
{
    if (!freeGmActorNumbers_.empty())
    {
        const std::uint32_t released = freeGmActorNumbers_.back();
        freeGmActorNumbers_.pop_back();
        return released;
    }
    if (nextGmActorNumber_ > kActorNumberMask)
    {
        return std::nullopt;
    }
    return nextGmActorNumber_++;
}

bool MapRuntime::ApplyLuaWorldManagerSpawnActor(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* caller = sessions_.GetSession(status.sessionId);
    if (caller == nullptr || !caller->character.has_value() ||
        action.contentActorClassId == 0U)
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
        return false;
    }

    const std::uint32_t   zoneId = ActiveCharacterZoneId(*caller);
    const ZoneDefinition* zone   = zoneRegistry_.GetZone(zoneId);
    if (zone == nullptr)
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
        return false;
    }

    const ScriptActorSpawnDefinition* source = nullptr;
    for (const ScriptActorSpawnDefinition& candidate : forcedInstanceActorSpawn_)
    {
        if (candidate.actorClassId != action.contentActorClassId)
        {
            continue;
        }
        if (source == nullptr || candidate.zoneId == zoneId)
        {
            source = &candidate;
        }
        if (candidate.zoneId == zoneId)
        {
            break;
        }
    }

    ScriptActorSpawnDefinition definition;
    if (source != nullptr)
    {
        definition                 = *source;
        definition.requiredQuestId = 0;
    }
    else
    {
        const ContentActorSpawnMetadata* metadata =
            FindAnyContentActorSpawnMetadata(action.contentActorClassId);
        if (metadata == nullptr)
        {
            SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
            return false;
        }
        definition.actorClassId  = metadata->actorClassId;
        definition.propertyFlags = metadata->propertyFlags;
        definition.classPath     = BuildScriptActorClientClassPath(metadata->classPath);
        definition.className     = BuildScriptActorClassName(definition.classPath);
        definition.actorState    = metadata->spawnActorState;
        definition.displayNameId = metadata->displayNameId;
        definition.appearance    = ContentSpawnAppearanceFor(
            *metadata,
            LookupBattleNpcAppearance(metadata->actorClassId));
        definition.encodedInitParams = BuildScriptActorInitParams(
            definition.classPath,
            definition.actorClassId,
            BuildContentSpawnInitReturnParams(metadata->initKind));
        if (const ActorEventConditions* conditions =
                ContentSpawnEventConditions(metadata->eventConditionKind))
        {
            definition.eventConditions = *conditions;
        }
    }

    while (const auto number = NextGmActorNumber())
    {
        const std::uint32_t candidateId = MakeNpcActorId(zoneId, *number);

        const bool used = std::any_of(
                              forcedInstanceActorSpawn_.begin(),
                              forcedInstanceActorSpawn_.end(),
                              [candidateId](const ScriptActorSpawnDefinition& actor)
                              {
                                  return actor.actorId == candidateId;
                              }) ||
                          std::any_of(
                              gmActorSpawn_.begin(),
                              gmActorSpawn_.end(),
                              [candidateId](const ScriptActorSpawnDefinition& actor)
                              {
                                  return actor.actorId == candidateId;
                              }) ||
                          mobs_.Get(candidateId) != nullptr;
        if (!used)
        {
            definition.actorId     = candidateId;
            definition.actorNumber = candidateId & kActorNumberMask;
            break;
        }
    }
    if (definition.actorId == 0U)
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
        return false;
    }

    definition.uniqueId               = "gm_actor_" + std::to_string(definition.actorNumber);
    definition.registrationGeneration = nextGmActorRegistrationGeneration_++;
    definition.zoneId                 = zoneId;
    definition.zoneName               = zone->zoneName;
    definition.position               = action.contentActorPosition;
    definition.privateAreaName.clear();
    definition.privateAreaLevel = 0U;
    definition.isPrivateArea    = false;
    if (caller->character->currentPrivateArea.has_value())
    {
        definition.privateAreaName  = *caller->character->currentPrivateArea;
        definition.privateAreaLevel = caller->character->currentPrivateAreaType;
        definition.isPrivateArea    = true;
    }

    ScriptActorSpawnPlan spawnPlan = BuildScriptActorSpawnAndInitPlan(definition);
    if (!spawnPlan.Succeeded())
    {
        SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
        return false;
    }
    std::vector<protocol::SubPacket> spawnPackets;
    for (const ScriptActorSpawnEntry& entry : spawnPlan.entries)
    {
        if (!entry.packet.has_value())
        {
            SetLuaActionFailure(result, status, "WorldManagerSpawnActor");
            return false;
        }
        spawnPackets.push_back(*entry.packet);
    }

    gmActorSpawn_.push_back(definition);
    const MapBroadcastScope senderScope = SessionBroadcastScope(*caller);
    for (const std::uint32_t sessionId : players_.SessionsInZone(zoneId))
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !ActorMatchesSessionPrivateArea(definition, *session) ||
            (sessionId != status.sessionId && !ReceivesBroadcastScope(sessionId, senderScope)))
        {
            continue;
        }
        session->streamedActorIds.push_back(definition.actorId);
        if (sessionId == status.sessionId)
        {
            result.clientSends.insert(
                result.clientSends.end(),
                spawnPackets.begin(),
                spawnPackets.end());
        }
        else
        {
            AppendPendingSessionSends(
                sessionId,
                std::vector<protocol::SubPacket>(spawnPackets));
        }
    }
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerDespawnActor(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0U || sessions_.FindSessionByCharacterId(action.actorId) != nullptr)
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnActor");
        return false;
    }
    if (allSaintsWakeActors_.contains(action.actorId))
    {
        RemoveAllSaintsWakeActor(action.actorId);
        RebuildQuestGateIndex();
        return true;
    }
    if (mobs_.Get(action.actorId) != nullptr)
    {
        return DespawnContentMob(result, status, action.actorId);
    }

    const auto coffer = std::find_if(openWorldCoffers_.begin(), openWorldCoffers_.end(), [&](const auto& state)
                                     {
                                         return state.actor.actorId == action.actorId;
                                     });
    if (coffer != openWorldCoffers_.end())
    {
        if (coffer->pending)
        {
            SetLuaActionFailure(result, status, "WorldManagerDespawnActor coffer settlement pending");
            return false;
        }
        if (coffer->available)
        {
            DespawnOpenWorldCoffer(*coffer, CurrentMillisecondsUtc(), status.sessionId, &result.clientSends);
        }
        return true;
    }

    std::uint32_t zoneId           = 0U;
    auto          removeFromSpawns = [&](std::vector<ScriptActorSpawnDefinition>& definitions) -> bool
    {
        const auto found = std::find_if(
            definitions.begin(),
            definitions.end(),
            [&](const ScriptActorSpawnDefinition& actor)
            {
                return actor.actorId == action.actorId;
            });
        if (found == definitions.end())
        {
            return false;
        }
        zoneId = found->zoneId;
        definitions.erase(found);
        return true;
    };

    bool removed = removeFromSpawns(gmActorSpawn_) || removeFromSpawns(forcedInstanceActorSpawn_);
    if (removed)
    {
        RebuildQuestGateIndex();
    }
    MapSession* caller = sessions_.GetSession(status.sessionId);
    if (!removed && caller != nullptr)
    {
        for (MapContentAreaState& contentArea : caller->contentAreas)
        {
            const auto found = std::find_if(
                contentArea.spawnedActors.begin(),
                contentArea.spawnedActors.end(),
                [&](const MapContentActorState& actor)
                {
                    return actor.actorId == action.actorId;
                });
            if (found == contentArea.spawnedActors.end())
            {
                continue;
            }
            zoneId = contentArea.parentZoneId;
            contentArea.spawnedActors.erase(found);
            contentArea.spawnedActorIds.erase(
                std::remove(
                    contentArea.spawnedActorIds.begin(),
                    contentArea.spawnedActorIds.end(),
                    action.actorId),
                contentArea.spawnedActorIds.end());
            removed = true;
            break;
        }
    }
    if (!removed)
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnActor");
        return false;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRemoveActorPacket(action.actorId);
    if (!packet.has_value())
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnActor");
        return false;
    }
    RemoveActorFromStreams(
        action.actorId,
        &*packet,
        status.sessionId,
        &result.clientSends);
    return true;
}

MapContentActorState* MapRuntime::FindCallerContentMember(
    const std::uint32_t sessionId,
    const std::uint32_t actorId,
    const std::uint32_t contentAreaId)
{
    MapSession* caller = sessions_.GetSession(sessionId);
    if (caller == nullptr)
    {
        return nullptr;
    }
    MapContentAreaState* contentArea = FindContentArea(*caller, contentAreaId);
    if (contentArea == nullptr || contentArea->isFinished ||
        contentArea->ownerSessionId != sessionId)
    {
        return nullptr;
    }

    const auto found = std::find_if(
        contentArea->spawnedActors.begin(),
        contentArea->spawnedActors.end(),
        [actorId](const MapContentActorState& actor)
        {
            return actor.actorId == actorId;
        });
    return found != contentArea->spawnedActors.end() ? &*found : nullptr;
}

bool MapRuntime::DespawnContentMob(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const std::uint32_t        actorId)
{
    const MobState* mob = mobs_.Get(actorId);
    if (mob == nullptr || mob->owningSessionId != status.sessionId)
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnActor");
        return false;
    }

    MapContentActorState* member = FindCallerContentMember(
        status.sessionId, actorId, mob->owningContentAreaId);

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRemoveActorPacket(actorId);
    if (member == nullptr || !member->isBattleNpc || !packet.has_value())
    {
        SetLuaActionFailure(result, status, "WorldManagerDespawnActor");
        return false;
    }

    // Defeated keeps the member out of the spawn, the stream and getMobs
    // without the roster-cleared battleComplete a kill would raise.
    member->isDefeated = true;
    ReleaseMobPeerEnmityOn(actorId, result.clientSends);
    ClearCasterCast(mobs_.GetOrCreate(actorId), result.clientSends);
    mobs_.Remove(actorId);
    RemoveActorFromStreams(
        actorId,
        &*packet,
        status.sessionId,
        &result.clientSends);
    return true;
}

bool MapRuntime::ApplyLuaContentAreaBattleBoundary(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    auto* area    = session ? FindContentArea(*session, action.contentAreaId) : nullptr;
    if (!session || status.sessionGeneration != session->registrationGeneration || !area || area->isFinished ||
        area->ownerSessionId != session->sessionId || area->registrationGeneration != action.battleBoundaryAreaGeneration)
    {
        SetLuaActionFailure(result, status, "battle boundary owner changed");
        return false;
    }
    area->battleMovementBoundary = action.battleBoundary;
    return true;
}

// Longest a script hint may run, and the most live hazards one area keeps.
inline constexpr double      kTrustHintMaxSeconds = 600.0;
inline constexpr std::size_t kTrustHazardLimit    = 64U;

bool MapRuntime::ApplyLuaContentAreaTrustHint(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    auto* session = sessions_.GetSession(status.sessionId);
    auto* area    = session ? FindContentArea(*session, action.contentAreaId) : nullptr;
    if (!session || status.sessionGeneration != session->registrationGeneration || !area || area->isFinished ||
        area->ownerSessionId != session->sessionId || area->registrationGeneration != action.trustHintAreaGeneration)
    {
        SetLuaActionFailure(result, status, "trust hint owner changed");
        return false;
    }

    ContentTrustHints&  hints = area->trustHints;
    const std::uint64_t now   = CurrentMillisecondsUtc();
    const auto          until = [now](const double seconds)
    {
        return now + static_cast<std::uint64_t>(std::llround(std::clamp(seconds, 0.0, kTrustHintMaxSeconds) * 1000.0));
    };
    // Expired hazards are dropped on every write; reads skip them too.
    std::erase_if(hints.hazards, [&](const ContentTrustHazard& hazard)
                  {
                      return !hints.HazardLive(hazard, now);
                  });
    const auto addHazard = [&](const bool line) -> bool
    {
        ContentTrustHazard hazard;
        hazard.key          = action.trustHintKey;
        hazard.line         = line;
        hazard.x1           = action.trustHintX1;
        hazard.z1           = action.trustHintZ1;
        hazard.x2           = line ? action.trustHintX2 : action.trustHintX1;
        hazard.z2           = line ? action.trustHintZ2 : action.trustHintZ1;
        hazard.radius       = std::max(0.0, action.trustHintRadius);
        hazard.endsAtMillis = until(action.trustHintSeconds);
        std::erase_if(hints.hazards, [&](const ContentTrustHazard& existing)
                      {
                          return existing.key == hazard.key;
                      });
        // A full list refuses the new hazard rather than dropping one a trust is dodging.
        if (hints.hazards.size() >= kTrustHazardLimit)
        {
            return false;
        }
        hints.hazards.push_back(std::move(hazard));
        return true;
    };
    const auto setMember = [&action](std::vector<std::uint32_t>& ids, const bool present)
    {
        const auto found = std::find(ids.begin(), ids.end(), action.trustHintId);
        if (present && found == ids.end())
        {
            ids.push_back(action.trustHintId);
        }
        else if (!present && found != ids.end())
        {
            ids.erase(found);
        }
    };
    switch (action.trustHintKind)
    {
        case ContentTrustHintKind::SetArena:
            hints.hasArena    = true;
            hints.arenaX      = action.trustHintX1;
            hints.arenaZ      = action.trustHintZ1;
            hints.arenaRadius = std::max(1.0, action.trustHintRadius);
            break;
        case ContentTrustHintKind::SetBossRing:
            hints.bossRing = std::max(0.0, action.trustHintRadius);
            break;
        case ContentTrustHintKind::AddHazard:
        case ContentTrustHintKind::AddHazardLine:
            // Trust hints only steer trusts, so a full store drops the hint rather than failing
            // the fight script that sent it.
            if (!addHazard(action.trustHintKind == ContentTrustHintKind::AddHazardLine))
            {
                ShowWarningFmt("content area: trust hazard limit reached, hint dropped: key={}", action.trustHintKey);
            }
            break;
        case ContentTrustHintKind::ClearHazard:
            std::erase_if(hints.hazards, [&](const ContentTrustHazard& hazard)
                          {
                              return hazard.key == action.trustHintKey;
                          });
            break;
        case ContentTrustHintKind::SetPriorityTarget:
            setMember(hints.priorityActorIds, action.trustHintEnabled);
            break;
        case ContentTrustHintKind::SetRetreat:
            hints.retreatRadius      = std::max(0.0, action.trustHintRadius);
            hints.retreatUntilMillis = until(action.trustHintSeconds);
            break;
        case ContentTrustHintKind::ClearRetreat:
            hints.retreatUntilMillis = 0;
            break;
        case ContentTrustHintKind::SetGather:
            hints.gatherUntilMillis = until(action.trustHintSeconds);
            hints.gatherRecover     = false;
            break;
        case ContentTrustHintKind::SetRecover:
            hints.gatherUntilMillis = until(action.trustHintSeconds);
            hints.gatherRecover     = true;
            break;
        case ContentTrustHintKind::ClearGather:
            hints.gatherUntilMillis = 0;
            hints.gatherRecover     = false;
            break;
        case ContentTrustHintKind::AvoidCommand:
            setMember(hints.avoidedCommandIds, true);
            break;
    }
    return true;
}

} // namespace bahamut::map
