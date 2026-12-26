#include "map_runtime.h"

#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x00d3_set_actor_target_animated.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace bahamut::map
{

std::uint64_t MapRuntime::SeamlessPeerRetentionNowMillis() const
{
    // Crossings between world ticks still receive the full retention interval.
    const auto nowMillis = seamlessPeerRetentionClock_ ? seamlessPeerRetentionClock_() : CurrentMillisecondsUtc();
    return std::max(seamlessPeerRetentionTickMillis_, nowMillis);
}

void MapRuntime::SetSeamlessPeerRetentionClock(std::function<std::uint64_t()> clock)
{
    seamlessPeerRetentionClock_ = std::move(clock);
}

bool MapRuntime::HasSeamlessPeerRetentionForActor(const std::uint32_t actorId) const
{
    if (actorId == 0 || seamlessPeerRetentions_.empty())
    {
        return false;
    }
    const auto nowMillis = SeamlessPeerRetentionNowMillis();
    return std::any_of(seamlessPeerRetentions_.begin(), seamlessPeerRetentions_.end(), [&](const auto& retention)
                       {
                           return !retention.invalidated && nowMillis < retention.expiresAtMillis &&
                                  (retention.first.actorId == actorId || retention.second.actorId == actorId);
                       });
}

void MapRuntime::CaptureSeamlessPeerRetention(const MapSession& session, const std::uint32_t destinationZoneId)
{
    const auto* source      = zoneRegistry_.GetZone(session.zoneId);
    const auto* destination = zoneRegistry_.GetZone(destinationZoneId);
    if (!source || !destination || source->isIsolated || source->isInn || source->isInstanceRaid ||
        destination->isIsolated || destination->isInn || destination->isInstanceRaid)
    {
        return;
    }
    if (!IsReadyPlayerVisibilitySession(session) || session.character->currentPrivateArea ||
        session.character->currentContentInstanceId != 0 || session.currentContentGroupId != 0)
    {
        return;
    }

    const auto nowMillis = SeamlessPeerRetentionNowMillis();
    const auto identity  = [](const MapSession& peer, std::uint32_t zoneId)
    {
        return SeamlessPeerIdentity{ peer.sessionId, peer.ActorId(), zoneId, peer.registrationGeneration, peer.worldRegistrationGeneration, peer.zoneInArrivalCount, peer.instanceClearCount };
    };
    for (const auto id : CollectPlayerVisibilityPeers(session))
    {
        const auto* peer = sessions_.GetSession(id);
        if (peer == nullptr || peer->zoneId != session.zoneId ||
            std::find(session.knownPlayerActorIds.begin(), session.knownPlayerActorIds.end(), peer->ActorId()) == session.knownPlayerActorIds.end() ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), session.ActorId()) == peer->knownPlayerActorIds.end())
        {
            continue;
        }

        const auto firstIdentity  = identity(session, destinationZoneId);
        const auto secondIdentity = identity(*peer, peer->zoneId);
        // Repeating the same capture cannot renew its deadline.
        const bool alreadyCaptured = std::any_of(seamlessPeerRetentions_.begin(), seamlessPeerRetentions_.end(), [&](const auto& retention)
                                                 {
                                                     return !retention.invalidated && nowMillis < retention.expiresAtMillis &&
                                                            ((retention.first == firstIdentity && retention.second == secondIdentity) ||
                                                             (retention.first == secondIdentity && retention.second == firstIdentity));
                                                 });
        if (!alreadyCaptured)
        {
            seamlessPeerRetentions_.push_back({ firstIdentity, secondIdentity, nowMillis + kSeamlessPeerRetentionMillis });
        }
    }
}

bool MapRuntime::HasRetainedSeamlessPeer(const MapSession& first, const MapSession& second) const
{
    const auto nowMillis = SeamlessPeerRetentionNowMillis();
    for (auto& retention : seamlessPeerRetentions_)
    {
        const bool forward = retention.first.sessionId == first.sessionId && retention.second.sessionId == second.sessionId;
        const bool reverse = retention.first.sessionId == second.sessionId && retention.second.sessionId == first.sessionId;
        if (!forward && !reverse)
        {
            continue;
        }
        const auto matches = [this](const MapSession& session, const SeamlessPeerIdentity& identity)
        {
            return IsReadyPlayerVisibilitySession(session) && session.ActorId() == identity.actorId &&
                   session.zoneId == identity.zoneId && session.registrationGeneration == identity.registrationGeneration &&
                   session.worldRegistrationGeneration == identity.worldRegistrationGeneration &&
                   session.zoneInArrivalCount == identity.zoneInArrivalCount && session.instanceClearCount == identity.instanceClearCount &&
                   !session.character->currentPrivateArea && session.character->currentContentInstanceId == 0 &&
                   session.currentContentGroupId == 0 && std::isfinite(session.character->position.x) &&
                   std::isfinite(session.character->position.y) && std::isfinite(session.character->position.z);
        };
        const bool valid      = !retention.invalidated && nowMillis < retention.expiresAtMillis &&
                                matches(first, forward ? retention.first : retention.second) &&
                                matches(second, forward ? retention.second : retention.first) &&
                                IsWithinAreaOfInterest(first.character->position, second.sessionId) &&
                                std::find(first.knownPlayerActorIds.begin(), first.knownPlayerActorIds.end(), second.ActorId()) != first.knownPlayerActorIds.end() &&
                                std::find(second.knownPlayerActorIds.begin(), second.knownPlayerActorIds.end(), first.ActorId()) != second.knownPlayerActorIds.end();
        retention.invalidated = !valid;
        if (valid)
        {
            return true;
        }
    }
    return false;
}

bool MapRuntime::IsReadyPlayerVisibilitySession(const MapSession& session) const
{
    return IsReadyPlayerSession(session, sessions_, players_);
}

std::uint64_t MapRuntime::PeerContentGroupId(const MapSession& session) const
{
    const std::uint64_t groupId = session.currentContentGroupId;
    if (groupId == 0)
    {
        return 0;
    }

    // The owner holds the group; a participant reaches the owner's area through its link.
    const MapSession*            owner = &session;
    std::optional<std::uint32_t> linkedAreaId;
    if (session.contentParticipation.has_value())
    {
        const MapContentParticipation& link = *session.contentParticipation;
        owner                               = sessions_.GetSession(link.ownerSessionId);
        if (owner == nullptr || owner == &session || owner->registrationGeneration != link.ownerRegistrationGeneration)
        {
            return groupId;
        }
        linkedAreaId = link.contentAreaId;
    }
    const MapContentGroupState* group = runtime_detail::FindContentGroup(*owner, groupId);
    if (group == nullptr)
    {
        return groupId;
    }
    const bool inPlaceDuty = std::any_of(owner->contentAreas.begin(), owner->contentAreas.end(), [&](const MapContentAreaState& area)
                                         {
                                             return area.inPlace && !area.isFinished && area.directorActorId == group->directorActorId &&
                                                    (linkedAreaId.has_value() ? area.contentAreaId == *linkedAreaId : area.ownerSessionId == session.sessionId);
                                         });
    return inPlaceDuty ? 0 : groupId;
}

std::vector<std::uint32_t> MapRuntime::CollectPlayerVisibilityPeers(
    const MapSession& session) const
{
    std::vector<std::uint32_t> peers;
    if (!IsReadyPlayerVisibilitySession(session))
    {
        return peers;
    }

    const CharacterCore& sourceCharacter = *session.character;
    const bool           isPublicZone    = !sourceCharacter.currentPrivateArea.has_value();

    for (const std::uint32_t peerSessionId : sessions_.SessionIds())
    {
        if (peerSessionId == session.sessionId)
        {
            continue;
        }

        const MapSession* peerSession = sessions_.GetSession(peerSessionId);
        if (peerSession == nullptr || !IsReadyPlayerVisibilitySession(*peerSession))
        {
            continue;
        }

        if (!IsTrustPairVisible(session, *peerSession))
        {
            continue;
        }

        const CharacterCore& peerCharacter = *peerSession->character;
        if ((peerCharacter.currentZoneId != sourceCharacter.currentZoneId &&
             !HasRetainedSeamlessPeer(session, *peerSession)) ||
            peerCharacter.currentPrivateArea != sourceCharacter.currentPrivateArea ||
            peerCharacter.currentPrivateAreaType != sourceCharacter.currentPrivateAreaType)
        {
            continue;
        }

        // Content areas with the same name are distinct instances for each session. Only
        // members of the same instance are peers.
        if (peerCharacter.currentContentInstanceId != sourceCharacter.currentContentInstanceId)
        {
            continue;
        }

        if (PeerContentGroupId(session) != PeerContentGroupId(*peerSession))
        {
            continue;
        }

        if (isPublicZone && !IsWithinAreaOfInterest(sourceCharacter.position, peerSessionId))
        {
            continue;
        }

        peers.push_back(peerSessionId);
    }

    return peers;
}

bool MapRuntime::AppendPeerPlayerSpawn(
    std::vector<protocol::SubPacket>& sends,
    const MapSession&                 peerSession)
{
    if (!peerSession.character.has_value())
    {
        return false;
    }

    PeerPlayerSpawnContext context;
    context.speedProfile    = peerSession.speedProfile;
    context.speedMultiplier = peerSession.speedMultiplier;
    context.netStatus       = PlayerNetStatus(peerSession);

    const PlayerSpawnPlan plan = BuildPeerPlayerSpawnPlan(*peerSession.character, context);
    if (!plan.Succeeded())
    {
        return false;
    }
    for (const PlayerSpawnEntry& entry : plan.entries)
    {
        if (!entry.HasPacket())
        {
            return false;
        }
        sends.push_back(*entry.packet);
    }

    const ZoneDefinition* peerZone = zoneRegistry_.GetZone(peerSession.character->currentZoneId);
    const PlayerInitPlan  initPlan = BuildPeerPlayerInitPlan(
        *peerSession.character, CurrentSecondsUtc(), &peerSession.statusEffects, peerZone != nullptr && (peerZone->isInn || peerZone->isWard));
    if (!initPlan.Succeeded())
    {
        return false;
    }
    for (const PlayerInitEntry& entry : initPlan.entries)
    {
        if (!entry.HasPacket())
        {
            return false;
        }
        sends.push_back(*entry.packet);
    }

    // /assist reads only the peer's last 0x00D3.
    if (peerSession.currentTarget != 0U && peerSession.currentTarget != kInvalidActorId &&
        peerSession.currentTarget != 0xE0000000U)
    {
        auto packet = protocol::map::BuildSetActorTargetAnimatedPacket(peerSession.character->id, peerSession.currentTarget);
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }

    // A viewer that streams the player in later still needs the sign.
    if (peerSession.targetSign != 0)
    {
        const std::vector<protocol::map::SetActorPropertyValue> sign = {
            protocol::map::MakeSetActorPropertyUInt32(
                hash::MurmurHash2("charaWork.parameterTemp.targetInformation"), peerSession.targetSign * 1000U)
        };
        auto packet = protocol::map::BuildSetActorPropertyValuesPacket(peerSession.character->id, "charaWork/stateForAll", sign);
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }

    return true;
}

// See docs/server/player-visibility.md for visibility delta ordering.
bool MapRuntime::SyncPlayerVisibility(MapSession& session)
{
    if (!IsReadyPlayerVisibilitySession(session))
    {
        return true;
    }

    const std::uint32_t              selfActorId    = session.character->id;
    const std::vector<std::uint32_t> peerSessionIds = CollectPlayerVisibilityPeers(session);

    std::vector<protocol::SubPacket> selfSends;
    std::vector<std::uint32_t>       visibleActorIds;
    visibleActorIds.reserve(peerSessionIds.size());
    for (const std::uint32_t peerSessionId : peerSessionIds)
    {
        MapSession* peerSession = sessions_.GetSession(peerSessionId);
        if (peerSession == nullptr || !IsReadyPlayerVisibilitySession(*peerSession))
        {
            continue;
        }

        const std::uint32_t peerActorId = peerSession->character->id;
        visibleActorIds.push_back(peerActorId);

        if (std::find(
                session.knownPlayerActorIds.begin(),
                session.knownPlayerActorIds.end(),
                peerActorId) == session.knownPlayerActorIds.end())
        {
            if (!AppendPeerPlayerSpawn(selfSends, *peerSession))
            {
                return false;
            }
            session.knownPlayerActorIds.push_back(peerActorId);
        }

        if (std::find(
                peerSession->knownPlayerActorIds.begin(),
                peerSession->knownPlayerActorIds.end(),
                selfActorId) == peerSession->knownPlayerActorIds.end())
        {
            std::vector<protocol::SubPacket> peerSends;
            if (!AppendPeerPlayerSpawn(peerSends, session))
            {
                return false;
            }
            AppendPendingSessionSends(peerSessionId, std::move(peerSends));
            peerSession->knownPlayerActorIds.push_back(selfActorId);
        }
    }

    for (std::size_t index = 0; index < session.knownPlayerActorIds.size();)
    {
        const std::uint32_t knownActorId = session.knownPlayerActorIds[index];
        if (std::find(visibleActorIds.begin(), visibleActorIds.end(), knownActorId) !=
            visibleActorIds.end())
        {
            ++index;
            continue;
        }

        std::optional<protocol::SubPacket> remove =
            protocol::map::BuildRemoveActorPacket(knownActorId);
        if (!remove.has_value())
        {
            return false;
        }
        selfSends.push_back(std::move(*remove));
        session.knownPlayerActorIds.erase(
            session.knownPlayerActorIds.begin() + static_cast<std::ptrdiff_t>(index));
    }

    if (!selfSends.empty())
    {
        AppendPendingSessionSends(session.sessionId, std::move(selfSends));
    }

    for (const std::uint32_t otherSessionId : sessions_.SessionIds())
    {
        if (otherSessionId == session.sessionId ||
            std::find(peerSessionIds.begin(), peerSessionIds.end(), otherSessionId) !=
                peerSessionIds.end())
        {
            continue;
        }

        MapSession* otherSession = sessions_.GetSession(otherSessionId);
        if (otherSession == nullptr)
        {
            continue;
        }

        const auto known = std::find(
            otherSession->knownPlayerActorIds.begin(),
            otherSession->knownPlayerActorIds.end(),
            selfActorId);
        if (known == otherSession->knownPlayerActorIds.end())
        {
            continue;
        }

        std::optional<protocol::SubPacket> remove =
            protocol::map::BuildRemoveActorPacket(selfActorId);
        if (!remove.has_value())
        {
            return false;
        }
        AppendPendingSessionSends(otherSessionId, { std::move(*remove) });
        otherSession->knownPlayerActorIds.erase(known);
    }

    return true;
}

void MapRuntime::RemovePlayerFromAllKnowers(const std::uint32_t actorId)
{
    ForgetPartyTargetMarks(actorId);
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }

        const auto known = std::find(
            session->knownPlayerActorIds.begin(),
            session->knownPlayerActorIds.end(),
            actorId);
        if (known == session->knownPlayerActorIds.end())
        {
            continue;
        }

        std::optional<protocol::SubPacket> remove =
            protocol::map::BuildRemoveActorPacket(actorId);
        if (remove.has_value())
        {
            AppendPendingSessionSends(sessionId, { std::move(*remove) });
        }
        session->knownPlayerActorIds.erase(known);
    }
}

} // namespace bahamut::map
