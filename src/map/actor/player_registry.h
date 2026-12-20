#pragma once

#include "actor/character_state.h"
#include "session/session_types.h"
#include "zone/zone_in.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bahamut::map
{

class MapSessionContainer;
struct MapSession;

enum class PlayerRegistryError
{
    None,
    FailedZoneInPlan,
    MissingCharacter,
    MissingPlayer,
    SessionMismatch,
    CharacterMismatch
};

struct MapPlayer
{
    std::uint32_t              sessionId   = 0;
    std::uint32_t              actorId     = 0;
    std::uint32_t              characterId = 0;
    std::uint32_t              zoneId      = 0;
    ZoneAreaKind               areaKind    = ZoneAreaKind::PublicZone;
    std::optional<std::string> privateArea;
    std::uint32_t              privateAreaType = 0;
    CharacterPosition          position;
    std::uint16_t              moveState                = 0;
    std::uint32_t              currentTarget            = kInvalidActorId;
    std::uint32_t              attackTarget             = 0xE0000000U;
    bool                       isAutoAttackEnabled      = false;
    std::uint32_t              currentLockedTarget      = kInvalidActorId;
    std::uint8_t               countdownLength          = 0;
    std::uint64_t              countdownSyncTime        = 0;
    std::string                countdownText;
    std::uint32_t              currentEventTriggerActor = 0;
    std::uint32_t              currentEventOwner        = 0;
    std::uint32_t              currentEventServerCodes  = 0;
    std::uint32_t              currentEventUnknown      = 0;
    std::uint8_t               currentEventType         = 0;
    std::string                currentEventName;
    std::vector<std::uint8_t>  currentEventLuaParams;
    std::uint32_t              lastEventUpdateTriggerActor = 0;
    std::uint32_t              lastEventUpdateServerCodes  = 0;
    std::uint32_t              lastEventUpdateUnknown1     = 0;
    std::uint32_t              lastEventUpdateUnknown2     = 0;
    std::uint8_t               lastEventUpdateType         = 0;
    std::vector<std::uint8_t>  lastEventUpdateLuaParams;
};

struct PlayerRegistryResult
{
    PlayerRegistryError error = PlayerRegistryError::None;

    [[nodiscard]] bool Succeeded() const;
};

class PlayerRegistry
{
public:
    [[nodiscard]] PlayerRegistryResult AddOrMovePlayer(const MapSession& session, const ZoneInPlan& plan);
    [[nodiscard]] PlayerRegistryResult UpdatePlayerPosition(const MapSession& session);
    [[nodiscard]] PlayerRegistryResult UpdatePlayerTargetState(const MapSession& session);
    [[nodiscard]] PlayerRegistryResult UpdatePlayerLockedTarget(const MapSession& session);
    [[nodiscard]] PlayerRegistryResult UpdatePlayerCountdown(const MapSession& session);
    [[nodiscard]] PlayerRegistryResult UpdatePlayerEventState(const MapSession& session);
    void                               RemovePlayer(std::uint32_t sessionId);

    [[nodiscard]] bool                       Contains(std::uint32_t sessionId) const;
    [[nodiscard]] const MapPlayer*           GetPlayer(std::uint32_t sessionId) const;
    [[nodiscard]] std::size_t                PlayerCount() const;
    [[nodiscard]] std::size_t                ZonePlayerCount(std::uint32_t zoneId) const;
    [[nodiscard]] std::vector<std::uint32_t> SessionsInZone(std::uint32_t zoneId) const;
    [[nodiscard]] std::vector<std::uint32_t> ActiveZoneIds() const;

private:
    [[nodiscard]] PlayerRegistryResult FindPlayerForUpdate(
        const MapSession& session,
        MapPlayer*&       player);
    void RemoveFromZoneIndex(std::uint32_t sessionId, std::uint32_t zoneId);

    std::unordered_map<std::uint32_t, MapPlayer>                         playersBySession_;
    std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>> sessionsByZone_;
};

[[nodiscard]] bool IsReadyPlayerSession(
    const MapSession& session, const MapSessionContainer& sessions, const PlayerRegistry& players);

} // namespace bahamut::map
