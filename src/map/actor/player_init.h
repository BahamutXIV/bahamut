#pragma once

#include "character_state.h"
#include "command/command_acquisition.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::map
{

class StatusEffectContainer;

// The bazaar tax percent the client is told, lower in inn rooms and market wards.
[[nodiscard]] std::uint8_t BazaarTaxPercent(bool lowBazaarTax) noexcept;

struct JobAction
{
    ClassId          jobId;
    std::uint8_t     additionalIndex; // Native index; Lua uses index + 1.
    std::uint32_t    commandId;
    std::string_view name;
};

// Job flags are independent of commandAcquired:
// xivl-decomp:docs/script/job-action-acquisition.md owns the 35 bindings.
[[nodiscard]] std::span<const JobAction, 35>       JobActions();
[[nodiscard]] const JobAction*                     FindJobAction(std::uint32_t commandId);
[[nodiscard]] protocol::map::SetActorPropertyValue JobActionAcquiredProperty(const JobAction& action, bool learned);

// Fingerprints of the Gods is listed only while native element 35 is true:
// xivl-client-scripts:docs/production-gift-command-lists.md, "Display rule".
inline constexpr std::uint32_t                     kFingerprintsCommandId = 29742;
[[nodiscard]] protocol::map::SetActorPropertyValue FingerprintsAcquiredProperty(bool learned);

enum class PlayerInitError
{
    None,
    InvalidCommandId,
    PacketBuildFailed
};

enum class PlayerInitEntryKind
{
    CorePropertyPacket,
    DefaultCommandPropertyPackets,
    HotbarPropertyPackets,
    DefaultCommandCategoryPropertyPackets,
    DefaultCommandAcquiredPropertyPackets,
    DefaultCommandCompatibilityPropertyPackets,
    RecastTimerPropertyPackets,
    SystemPropertyPacket,
    QuestJournalPropertyPackets,
    QuestProgressPropertyPackets,
    BazaarPropertyPacket,
    NpcLinkshellPropertyPackets,
    ExpBonusPropertyPacket,
    IdentityPropertyPacket,
    CharaStateAtQuicklyForAllPacket,
    PlayerStateAtQuicklyForAllPacket,
    BattleParameterPacket
};

struct PlayerInitEntry
{
    PlayerInitEntryKind                kind = PlayerInitEntryKind::CorePropertyPacket;
    std::optional<protocol::SubPacket> packet;

    [[nodiscard]] bool HasPacket() const;
};

struct PlayerInitPlan
{
    PlayerInitError              error = PlayerInitError::None;
    std::vector<PlayerInitEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

// charaWork.commandAcquired[id - 26000] is the client's learned flag for a
// command; ids outside the 4096-entry window own no flag.
[[nodiscard]] std::optional<std::uint16_t>         CommandAcquiredIndex(std::uint32_t commandId);
[[nodiscard]] protocol::map::SetActorPropertyValue CommandAcquiredProperty(std::uint16_t acquiredIndex);

// Parley sits at charaWork.command[14] in the client's starter block, so the
// init stream and the reward grant address the same slot.
inline constexpr std::size_t kParleyStarterSlot     = 14;
inline constexpr std::size_t kSynthesizeStarterSlot = 12;
[[nodiscard]] std::uint32_t  SynthesizeStarterCommand(ClassId classId);

// Hidden profession slots 20/21 carry commands followed by their categories.
[[nodiscard]] std::array<protocol::map::SetActorPropertyValue, 4> ContextualCommandProperties(
    ClassId      classId,
    std::int32_t offhandToolKind,
    bool         fishingEnabled);

// Session state the init stream needs that CharacterCore does not carry.
struct PlayerInitSessionFacts
{
    // Sets playerWork.isRemainBonusPoint in the charaWork/battleParameter
    // group; pass session.bonusPointBudget > spent.
    bool hasUnspentBonusPoints = false;
    // Learned commands are encoded as commandAcquired properties in the
    // hotbar init group before the hotbar entries.
    std::vector<std::uint32_t>            learnedCommandIds;
    std::optional<AdditionalActionLayout> additionalActions;
    std::int32_t                          offhandToolKind = 0;
    bool                                  fishingEnabled  = false;
    // Attack and Defense with status modifiers, as the sheet shows them.
    std::optional<std::uint16_t> sheetAttack;
    std::optional<std::uint16_t> sheetDefense;
    // Live effects behind character.statusEffects, for their end times.
    const StatusEffectContainer* statusEffects = nullptr;
    // The character stands in an inn room or a market ward, which lowers the shown bazaar tax.
    bool lowBazaarTax = false;
};

[[nodiscard]] std::array<protocol::map::SetActorPropertyValue, 2> AdditionalActionProperties(
    const AdditionalActionLayout& layout);

inline constexpr std::string_view kPlayerConsoleTrayTarget = "playerWork/consoleTray";

// Player value of the client's calcPotencial level table.
[[nodiscard]] float                              PlayerPotencial(std::uint16_t level);
[[nodiscard]] std::optional<protocol::SubPacket> BuildPlayerPotencialPacket(std::uint32_t actorId, std::uint16_t level);

[[nodiscard]] PlayerInitPlan BuildInitialPlayerInitPlan(
    const CharacterCore&          character,
    std::uint32_t                 currentUnixTimeUtc = 0,
    const PlayerInitSessionFacts& facts              = {});
// Core charaWork snapshot for spawning this character on another player's
// client; see BuildPeerPlayerSpawnPlan in player_spawn.h.
[[nodiscard]] PlayerInitPlan BuildPeerPlayerInitPlan(
    const CharacterCore&         character,
    std::uint32_t                currentUnixTimeUtc = 0,
    const StatusEffectContainer* statusEffects      = nullptr,
    bool                         lowBazaarTax       = false);

} // namespace bahamut::map
