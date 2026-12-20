#include "actor/player_registry.h"

#include "map_session_container.h"

#include <algorithm>
#include <utility>

namespace bahamut::map
{

bool IsReadyPlayerSession(
    const MapSession& session, const MapSessionContainer& sessions, const PlayerRegistry& players)
{
    if (!session.character || !session.zoneInComplete || session.updatesLocked ||
        session.needsZoneIn || session.pendingZoneIn || session.registrationGeneration == 0 ||
        sessions.GetSession(session.sessionId) != &session ||
        sessions.FindSessionByCharacterId(session.ActorId()) != &session)
    {
        return false;
    }

    const MapPlayer* player = players.GetPlayer(session.sessionId);
    return player != nullptr && player->actorId == session.ActorId() &&
           player->zoneId == session.zoneId && player->zoneId == session.character->currentZoneId &&
           player->privateArea == session.character->currentPrivateArea &&
           player->privateAreaType == session.character->currentPrivateAreaType;
}

bool PlayerRegistryResult::Succeeded() const
{
    return error == PlayerRegistryError::None;
}

PlayerRegistryResult PlayerRegistry::AddOrMovePlayer(const MapSession& session, const ZoneInPlan& plan)
{
    if (!plan.Succeeded())
    {
        return { PlayerRegistryError::FailedZoneInPlan };
    }

    if (!session.character.has_value())
    {
        return { PlayerRegistryError::MissingCharacter };
    }

    if (session.sessionId != plan.sessionId)
    {
        return { PlayerRegistryError::SessionMismatch };
    }

    if (session.character->id != plan.characterId)
    {
        return { PlayerRegistryError::CharacterMismatch };
    }

    auto previous = playersBySession_.find(session.sessionId);
    if (previous != playersBySession_.end() && previous->second.zoneId != plan.zoneId)
    {
        RemoveFromZoneIndex(session.sessionId, previous->second.zoneId);
    }

    MapPlayer player;
    player.sessionId                   = session.sessionId;
    player.actorId                     = session.character->id;
    player.characterId                 = session.character->id;
    player.zoneId                      = plan.zoneId;
    player.areaKind                    = plan.areaKind;
    player.privateArea                 = plan.privateArea;
    player.privateAreaType             = plan.privateAreaType;
    player.position                    = session.character->position;
    player.moveState                   = session.moveState;
    player.currentTarget               = session.currentTarget;
    player.attackTarget                = session.attackTarget;
    player.isAutoAttackEnabled         = session.isAutoAttackEnabled;
    player.currentLockedTarget         = session.currentLockedTarget;
    player.countdownLength             = session.countdownLength;
    player.countdownSyncTime           = session.countdownSyncTime;
    player.currentEventTriggerActor    = session.currentEventTriggerActor;
    player.currentEventOwner           = session.currentEventOwner;
    player.currentEventServerCodes     = session.currentEventServerCodes;
    player.currentEventUnknown         = session.currentEventUnknown;
    player.currentEventType            = session.currentEventType;
    player.currentEventName            = session.currentEventName;
    player.currentEventLuaParams       = session.currentEventLuaParams;
    player.lastEventUpdateTriggerActor = session.lastEventUpdateTriggerActor;
    player.lastEventUpdateServerCodes  = session.lastEventUpdateServerCodes;
    player.lastEventUpdateUnknown1     = session.lastEventUpdateUnknown1;
    player.lastEventUpdateUnknown2     = session.lastEventUpdateUnknown2;
    player.lastEventUpdateType         = session.lastEventUpdateType;
    player.lastEventUpdateLuaParams    = session.lastEventUpdateLuaParams;

    playersBySession_.insert_or_assign(session.sessionId, std::move(player));
    sessionsByZone_[plan.zoneId].insert(session.sessionId);

    return {};
}

PlayerRegistryResult PlayerRegistry::UpdatePlayerPosition(const MapSession& session)
{
    MapPlayer*           player = nullptr;
    PlayerRegistryResult result = FindPlayerForUpdate(session, player);
    if (!result.Succeeded())
    {
        return result;
    }

    player->position  = session.character->position;
    player->moveState = session.moveState;
    return {};
}

PlayerRegistryResult PlayerRegistry::UpdatePlayerTargetState(const MapSession& session)
{
    MapPlayer*           player = nullptr;
    PlayerRegistryResult result = FindPlayerForUpdate(session, player);
    if (!result.Succeeded())
    {
        return result;
    }

    player->currentTarget       = session.currentTarget;
    player->attackTarget        = session.attackTarget;
    player->isAutoAttackEnabled = session.isAutoAttackEnabled;
    return {};
}

PlayerRegistryResult PlayerRegistry::UpdatePlayerLockedTarget(const MapSession& session)
{
    MapPlayer*           player = nullptr;
    PlayerRegistryResult result = FindPlayerForUpdate(session, player);
    if (!result.Succeeded())
    {
        return result;
    }

    player->currentLockedTarget = session.currentLockedTarget;
    return {};
}

PlayerRegistryResult PlayerRegistry::UpdatePlayerCountdown(const MapSession& session)
{
    MapPlayer*           player = nullptr;
    PlayerRegistryResult result = FindPlayerForUpdate(session, player);
    if (!result.Succeeded())
    {
        return result;
    }

    player->countdownLength   = session.countdownLength;
    player->countdownSyncTime = session.countdownSyncTime;
    player->countdownText     = session.countdownText;
    return {};
}

PlayerRegistryResult PlayerRegistry::UpdatePlayerEventState(const MapSession& session)
{
    MapPlayer*           player = nullptr;
    PlayerRegistryResult result = FindPlayerForUpdate(session, player);
    if (!result.Succeeded())
    {
        return result;
    }

    player->currentEventTriggerActor    = session.currentEventTriggerActor;
    player->currentEventOwner           = session.currentEventOwner;
    player->currentEventServerCodes     = session.currentEventServerCodes;
    player->currentEventUnknown         = session.currentEventUnknown;
    player->currentEventType            = session.currentEventType;
    player->currentEventName            = session.currentEventName;
    player->currentEventLuaParams       = session.currentEventLuaParams;
    player->lastEventUpdateTriggerActor = session.lastEventUpdateTriggerActor;
    player->lastEventUpdateServerCodes  = session.lastEventUpdateServerCodes;
    player->lastEventUpdateUnknown1     = session.lastEventUpdateUnknown1;
    player->lastEventUpdateUnknown2     = session.lastEventUpdateUnknown2;
    player->lastEventUpdateType         = session.lastEventUpdateType;
    player->lastEventUpdateLuaParams    = session.lastEventUpdateLuaParams;
    return {};
}

PlayerRegistryResult PlayerRegistry::FindPlayerForUpdate(
    const MapSession& session,
    MapPlayer*&       player)
{
    if (!session.character.has_value())
    {
        return { PlayerRegistryError::MissingCharacter };
    }

    auto found = playersBySession_.find(session.sessionId);
    if (found == playersBySession_.end())
    {
        return { PlayerRegistryError::MissingPlayer };
    }

    if (found->second.characterId != session.character->id)
    {
        return { PlayerRegistryError::CharacterMismatch };
    }

    player = &found->second;
    return {};
}

void PlayerRegistry::RemovePlayer(std::uint32_t sessionId)
{
    auto player = playersBySession_.find(sessionId);
    if (player == playersBySession_.end())
    {
        return;
    }

    RemoveFromZoneIndex(sessionId, player->second.zoneId);
    playersBySession_.erase(player);
}

bool PlayerRegistry::Contains(std::uint32_t sessionId) const
{
    return playersBySession_.contains(sessionId);
}

const MapPlayer* PlayerRegistry::GetPlayer(std::uint32_t sessionId) const
{
    const auto player = playersBySession_.find(sessionId);
    return player != playersBySession_.end() ? &player->second : nullptr;
}

std::size_t PlayerRegistry::PlayerCount() const
{
    return playersBySession_.size();
}

std::size_t PlayerRegistry::ZonePlayerCount(std::uint32_t zoneId) const
{
    auto sessions = sessionsByZone_.find(zoneId);
    if (sessions == sessionsByZone_.end())
    {
        return 0;
    }

    return sessions->second.size();
}

std::vector<std::uint32_t> PlayerRegistry::SessionsInZone(std::uint32_t zoneId) const
{
    auto sessions = sessionsByZone_.find(zoneId);
    if (sessions == sessionsByZone_.end())
    {
        return {};
    }

    std::vector<std::uint32_t> result(sessions->second.begin(), sessions->second.end());
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<std::uint32_t> PlayerRegistry::ActiveZoneIds() const
{
    std::vector<std::uint32_t> result;
    result.reserve(sessionsByZone_.size());
    for (const auto& entry : sessionsByZone_)
    {
        result.push_back(entry.first);
    }
    std::sort(result.begin(), result.end());
    return result;
}

void PlayerRegistry::RemoveFromZoneIndex(std::uint32_t sessionId, std::uint32_t zoneId)
{
    auto sessions = sessionsByZone_.find(zoneId);
    if (sessions == sessionsByZone_.end())
    {
        return;
    }

    sessions->second.erase(sessionId);
    if (sessions->second.empty())
    {
        sessionsByZone_.erase(sessions);
    }
}

} // namespace bahamut::map
