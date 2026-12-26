#pragma once

#include "character_state.h"
#include "player_speed_profile.h"
#include "protocol/game/s2c/0x00ce_set_actor_position.h"
#include "spawn_plan.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

struct AchievementSummary
{
    std::vector<std::uint32_t> latestAchievementIds;
    std::vector<std::uint32_t> completedPacketOffsets;
};

enum class PlayerSpawnEntryKind
{
    AddActorPacket,
    CommandPalettePackets,
    SetActorSpeedPacket,
    SetActorPositionPacket,
    AppearancePacket,
    SheathedWeaponHiddenPacket,
    SetDisplayNamePacket,
    Unknown0xFPacket,
    SetActorStatePacket,
    SubStatPacket,
    InitStatusPacket,
    ChangeActorExtraStatPacket,
    SetActorIsZoningPacket,
    SetGrandCompanyPacket,
    SetPlayerTitlePacket,
    SetCurrentJobPacket,
    SetSpecialEventWorkPacket,
    SetChocoboNamePacket,
    SetHasChocoboPacket,
    SetHasGoobbuePacket,
    SetAchievementPointsPacket,
    SetLatestAchievementsPacket,
    SetCompletedAchievementsPacket,
    SetCurrentMountChocoboPacket,
    SetCurrentMountGoobbuePacket,
    SetCutsceneBookPacket,
    SetPlayerDreamPacket,
    ActorInstantiatePacket
};

struct PlayerSpawnContext
{
    const AchievementSummary* achievementSummary   = nullptr;
    std::uint16_t             spawnType            = protocol::map::kSetActorPositionSpawnTypePlayerWake;
    std::uint32_t             loginDirectorActorId = 0;
    bool                      isFirstSelfSpawn     = true;
    bool                      isInn                = false;
    std::uint8_t              loginDreamCode       = 0;
    // Set by a seamless resync, which drops the 0x0197 packet from the plan.
    bool omitsRentalMountPacket = false;
    // True drives the client warp cascade through the zoning-player property.
    bool               isZoningPlayer = true;
    PlayerSpeedProfile speedProfile;
    float              speedMultiplier = 1.0F;
    // Packed 0x0145 status word; a respawn replaces the client's own copy.
    std::uint32_t netStatus = 0;
    // True unlocks every Unending Journey replay row regardless of completed quests.
    bool unlockAllCutscenes = false;
};

struct PeerPlayerSpawnContext
{
    std::uint16_t      spawnType = protocol::map::kSetActorPositionSpawnTypePlayerWake;
    PlayerSpeedProfile speedProfile;
    float              speedMultiplier = 1.0F;
    // Packed 0x0145 status word, so a late observer sees the current icons.
    std::uint32_t netStatus = 0;
};

using PlayerSpawnEntry = SpawnPlanEntry<PlayerSpawnEntryKind>;
using PlayerSpawnPlan  = SpawnPlan<PlayerSpawnEntry>;

[[nodiscard]] std::string     BuildPlayerActorName(std::uint32_t actorId);
[[nodiscard]] PlayerSpawnPlan BuildInitialSelfPlayerSpawnPlan(const CharacterCore& character);
[[nodiscard]] PlayerSpawnPlan BuildInitialSelfPlayerSpawnPlan(
    const CharacterCore& character,
    PlayerSpawnContext   context);
[[nodiscard]] PlayerSpawnPlan BuildInitialSelfPlayerSpawnPlan(
    const CharacterCore&      character,
    const AchievementSummary* achievementSummary);
// Spawns this character on ANOTHER player's client; self-only entries
// (command palette, achievements, inn, special event work) are omitted.
[[nodiscard]] PlayerSpawnPlan BuildPeerPlayerSpawnPlan(
    const CharacterCore&          character,
    const PeerPlayerSpawnContext& context);

} // namespace bahamut::map
