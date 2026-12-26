#pragma once

#include "actor/actor_event_conditions.h"
#include "actor/player_init.h"
#include "actor/player_spawn.h"
#include "actor/system_actor_spawn.h"
#include "inventory/equipment.h"
#include "inventory/item_package.h"
#include "protocol/sub_packet.h"
#include "zone_in.h"
#include "zone_private_area.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

enum class ZoneInDispatchError
{
    None,
    FailedZoneInPlan,
    MissingZone,
    MissingItemPackage,
    PacketBuildFailed
};

enum class ZoneInDispatchIntentKind
{
    DeleteAllActorsPacket,
    MassDeleteActorStartPacket,
    MassDeleteActorExemptChunkPacket,
    MassDeleteActorEndPacket,
    Unknown0xE2Packet,
    WorldMasterInstanceEntryTextPacket,
    SetControlStatePacket,
    QuestEnpcSetEventStatusPacket,
    QuestEnpcQuestGraphicPacket,
    SetActorIsZoningPacket,
    SetDalamudPacket,
    SetMusicPacket,
    SetWeatherPacket,
    SetMapPacket,
    PlayerSpawnPackets,
    InventoryBeginChangePacket,
    ItemPackagePackets,
    EquipmentUpdatePackets,
    InventoryEndChangePacket,
    PlayerInitPackets,
    AreaMasterSpawnPackets,
    DebugActorSpawnPackets,
    WorldMasterSpawnPackets,
    SendInstanceUpdate,
    SavePlayerPosition,
    ClearInstance,
    ForceInstanceUpdate,
    UnlockUpdates,
    CallLuaOnZoneIn,
    TransferKeepListMassDelete
};

struct ZoneInDispatchIntent
{
    ZoneInDispatchIntentKind kind                        = ZoneInDispatchIntentKind::SetActorIsZoningPacket;
    std::uint32_t            sessionId                   = 0;
    std::uint32_t            actorId                     = 0;
    std::uint32_t            zoneId                      = 0;
    std::uint16_t            spawnType                   = 0;
    std::uint32_t            loginDirectorActorId        = 0;
    bool                     isFirstSelfSpawn            = true;
    std::uint16_t            itemPackageId               = 0;
    std::uint32_t            argument                    = 0;
    std::uint32_t            questEnpcSourceActorId      = 0;
    std::uint8_t             questEnpcEventConditionType = 0;
    std::string              questEnpcConditionName;
    // Actor ids exempted from the closing mass delete.
    std::vector<std::uint32_t> massDeleteExemptActorIds;
    std::optional<std::string> privateArea;
    std::uint32_t              privateAreaType = 0;
    PlayerSpeedProfile         speedProfile;
    float                      speedMultiplier = 1.0F;
    std::uint32_t              netStatus       = 0;
    std::uint8_t               loginDreamCode  = 0;
};

enum class ZoneInDispatchRuntimeActionKind
{
    SendInstanceUpdate,
    SavePlayerPosition,
    ClearInstance,
    UnlockUpdates,
    CallLuaOnZoneIn,
    TransferKeepListMassDelete
};

struct ZoneInDispatchRuntimeAction
{
    ZoneInDispatchRuntimeActionKind kind      = ZoneInDispatchRuntimeActionKind::SendInstanceUpdate;
    std::uint32_t                   sessionId = 0;
    std::uint32_t                   actorId   = 0;
    std::uint32_t                   zoneId    = 0;
    std::uint32_t                   argument  = 0;
    bool                            force     = false;
};

struct ZoneInDispatchPlan
{
    ZoneInDispatchError               error = ZoneInDispatchError::None;
    std::vector<ZoneInDispatchIntent> intents;

    [[nodiscard]] bool Succeeded() const;
};

struct ZoneInDispatchPacketPlan
{
    ZoneInDispatchError                      error = ZoneInDispatchError::None;
    std::vector<protocol::SubPacket>         clientSends;
    std::vector<ZoneInDispatchRuntimeAction> runtimeActions;
    std::vector<ZoneInDispatchIntent>        deferredIntents;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] std::uint16_t ArrivalWeatherId();

// The observed Dalamud sky uses transition 5; clear weather remains immediate.
[[nodiscard]] std::uint16_t ArrivalWeatherTransition();

[[nodiscard]] std::uint8_t ArrivalDalamudLevel();

[[nodiscard]] ZoneInDispatchPlan BuildZoneInDispatchPlan(const ZoneInPlan& plan);
// facts carries the session state the init stream needs and CharacterCore does
// not hold; see PlayerInitSessionFacts in actor/player_init.h.
[[nodiscard]] ZoneInDispatchPacketPlan BuildZoneInDispatchPackets(
    const std::vector<ZoneInDispatchIntent>& intents,
    const ZoneRegistry&                      zoneRegistry,
    const CharacterCore*                     character,
    const AchievementSummary*                achievementSummary,
    std::uint32_t                            currentUnixTimeUtc,
    const ZonePrivateAreaRegistry*           zonePrivateAreaRegistry,
    const PlayerInitSessionFacts&            facts = {});

} // namespace bahamut::map
