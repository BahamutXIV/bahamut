#include "map_runtime.h"

#include "actor/actor_event_conditions.h"
#include "actor/player_init.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_command_state_machine.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "battle/combo_presentation.h"
#include "battle/spiritbond.h"
#include "data/enums/class_name.h"
#include "data/enums/command.h"
#include "data/enums/item.h"
#include "data/enums/job_stone.h"
#include "data/enums/status_effect.h"
#include "db/database.h"
#include "gathering/gathering_session.h"
#include "hash/murmur2.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "lua/gathering_actor_spawn.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x0194_set_grand_company.h"
#include "protocol/game/s2c/0x01a4_set_current_job.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::ActiveEquipmentCompatibleWithClassJob;
using runtime_detail::AppendAdditionalActionLevelUpdate;
using runtime_detail::AppendClassChangedGameMessage;
using runtime_detail::AppendClassCommandProperties;
using runtime_detail::AppendCommandAcquiredUpdates;
using runtime_detail::AppendEquipAbilityAcknowledgement;
using runtime_detail::AppendExpAttainLevelRows;
using runtime_detail::AppendExpChainCommandResult;
using runtime_detail::AppendExpEarnedCommandResult;
using runtime_detail::AppendExpLearnCommandRows;
using runtime_detail::AppendExpLevelUpProperty;
using runtime_detail::AppendExpSkillPointUpdate;
using runtime_detail::AppendHotbarSlotUpdate;
using runtime_detail::AppendRuntimePacket;
using runtime_detail::ApplyKillGearWear;
using runtime_detail::CraftInventoryOperationErrorCode;
using runtime_detail::EncodeTwoNumberLuaParams;
using runtime_detail::FindHotbarEntry;
using runtime_detail::FirstFreeHotbarSlot;
using runtime_detail::GatheringActorInteractionEnable;
using runtime_detail::kActionAlreadySetTextId;
using runtime_detail::kActionBarFullTextId;
using runtime_detail::kActionNotYetAcquiredTextId;
using runtime_detail::kActionRemoveTextId;
using runtime_detail::kActionSetTextId;
using runtime_detail::kActionSlotEmptyTextId;
using runtime_detail::kClassActionCannotRemoveTextId;
using runtime_detail::kEquipAbilityDefaultRecastSeconds;
using runtime_detail::kHotbarSlotCount;
using runtime_detail::KillRewardRecipients;
using runtime_detail::kRestedExperienceCap;
using runtime_detail::kRestedExperiencePerMinute;
using runtime_detail::kUnknownCommandMaxRecastSeconds;
using runtime_detail::LoadHotbarForClass;
using runtime_detail::PrepareClassHotbar;

namespace runtime_detail
{

// "charaWork/commandDetailForSelf" plus fifteen byte properties fills the 0x7D
// running-byte budget BuildSetActorPropertyValuesPacket enforces.
inline constexpr std::size_t kSlotCompatibilityValuesPerPacket = 15;

[[nodiscard]] bool AppendAdditionalActionLevelUpdate(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character,
    const CommandAcquisition&         acquisition,
    std::uint16_t                     previousLevel)
{
    CharacterCore previous = character;
    if (!previous.classLevels.SetLevelForClassId(character.parameters.mainSkill, previousLevel))
    {
        return false;
    }
    const auto before = PrepareAdditionalActionLayout(previous, acquisition);
    const auto after  = PrepareAdditionalActionLayout(character, acquisition);
    if (before.capacity != after.capacity)
    {
        const auto values = AdditionalActionProperties(after);
        auto       packet = protocol::map::BuildSetActorPropertyValuesPacket(
            character.id, "charaWork/command", values);
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }
    std::vector<protocol::map::SetActorPropertyValue> compatibilityValues;
    for (std::size_t slot = 0; slot < after.compatibility.size(); ++slot)
    {
        if (before.compatibility[slot] != after.compatibility[slot])
        {
            compatibilityValues.push_back(protocol::map::MakeSetActorPropertyByte(
                hash::MurmurHash2("charaWork.parameterSave.commandSlot_compatibility[" + std::to_string(slot) + "]"),
                after.compatibility[slot]));
        }
    }
    for (std::size_t start = 0; start < compatibilityValues.size(); start += kSlotCompatibilityValuesPerPacket)
    {
        const std::size_t count =
            std::min(kSlotCompatibilityValuesPerPacket, compatibilityValues.size() - start);
        auto packet = protocol::map::BuildSetActorPropertyValuesPacket(
            character.id,
            "charaWork/commandDetailForSelf",
            std::span<const protocol::map::SetActorPropertyValue>(compatibilityValues).subspan(start, count));
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }
    return true;
}

} // namespace runtime_detail

// Loaded hotbar rows carry no recast maximum, so it is derived from the command catalog.
[[nodiscard]] std::uint16_t HotbarMaxRecastSeconds(const CommandAcquisition& acquisition, std::uint32_t commandId)
{
    const auto recast = acquisition.Lookup(commandId);
    return recast.has_value() && recast->recastSeconds != 0U
               ? static_cast<std::uint16_t>(std::min<std::uint32_t>(
                     recast->recastSeconds, std::numeric_limits<std::uint16_t>::max()))
               : kUnknownCommandMaxRecastSeconds;
}

namespace runtime_detail
{

[[nodiscard]] bool PrepareClassHotbar(
    const CharacterCore&                character,
    ClassId                             classId,
    ClassId                             jobId,
    const CommandAcquisition&           acquisition,
    CharacterHotbar&                    hotbar,
    std::vector<CharacterHotbarChange>& operations)
{
    hotbar.classId                 = classId;
    const std::uint32_t nowSeconds = CurrentSecondsUtc();
    for (CharacterHotbarEntry& entry : hotbar.entries)
    {
        if (entry.hotbarSlot >= kHotbarSlotCount || IsUnknownAcquirableCommand(entry.commandId))
        {
            return false;
        }
        if (entry.recastTime != 0U && entry.recastTime <= nowSeconds)
        {
            entry.recastTime = 0U;
        }
        entry.maxRecastSeconds = HotbarMaxRecastSeconds(acquisition, entry.commandId);
    }
    const std::uint16_t level = std::max<std::uint16_t>(
        character.classLevels.GetLevelForClassId(classId).value_or(1), 1);
    for (const ClassId sourceClass : { classId, jobId })
    {
        if (sourceClass == kNoClassId)
        {
            continue;
        }
        for (const std::uint32_t commandId : acquisition.levelIndex.CommandsUnlockedThrough(sourceClass, level))
        {
            if (!acquisition.IsRegistered(commandId) ||
                !acquisition.availabilityIndex.IsAvailable(sourceClass, level, commandId) ||
                !IsActionAcquired(character, acquisition, commandId) ||
                std::ranges::any_of(hotbar.entries, [commandId](const CharacterHotbarEntry& entry)
                                    {
                                        return entry.commandId == commandId;
                                    }))
            {
                continue;
            }
            const auto slot = FirstFreeHotbarSlot(hotbar);
            if (!slot.has_value())
            {
                break;
            }
            const auto                 recast  = acquisition.Lookup(commandId);
            const std::uint32_t        seconds = recast->recastSeconds;
            const std::uint32_t        end     = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                static_cast<std::uint64_t>(nowSeconds) + seconds,
                std::numeric_limits<std::uint32_t>::max()));
            const CharacterHotbarEntry entry{
                *slot, commandId, end, static_cast<std::uint16_t>(std::min<std::uint32_t>(seconds, std::numeric_limits<std::uint16_t>::max()))
            };
            const auto empty = std::ranges::find(hotbar.entries, *slot, &CharacterHotbarEntry::hotbarSlot);
            if (empty == hotbar.entries.end())
            {
                hotbar.entries.push_back(entry);
            }
            else
            {
                *empty = entry;
            }
            operations.push_back({ classId, *slot, commandId, end });
        }
    }
    return true;
}

[[nodiscard]] const CharacterHotbarEntry* FindHotbarEntry(
    const CharacterHotbar& hotbar,
    std::uint16_t          slot)
{
    const auto found = std::find_if(
        hotbar.entries.begin(),
        hotbar.entries.end(),
        [slot](const CharacterHotbarEntry& entry)
        {
            return entry.hotbarSlot == slot;
        });
    return found == hotbar.entries.end() ? nullptr : &*found;
}

} // namespace runtime_detail

[[nodiscard]] bool AppendHotbarTransition(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    const CharacterHotbar&            previous,
    const CharacterHotbar&            current,
    const AdditionalActionLayout&     previousLayout,
    const AdditionalActionLayout&     currentLayout)
{
    for (std::uint16_t slot = 0; slot < kHotbarSlotCount; ++slot)
    {
        const CharacterHotbarEntry* before = FindHotbarEntry(previous, slot);
        const CharacterHotbarEntry* after  = FindHotbarEntry(current, slot);
        if (before == nullptr && after == nullptr)
        {
            continue;
        }
        if (before != nullptr && after != nullptr &&
            before->commandId == after->commandId &&
            before->recastTime == after->recastTime &&
            before->maxRecastSeconds == after->maxRecastSeconds &&
            previousLayout.compatibility[slot] == currentLayout.compatibility[slot])
        {
            continue;
        }

        const std::uint32_t command =
            after == nullptr ? 0U : after->PackedCommand();
        const std::uint16_t maxRecast =
            after == nullptr ? 0U : after->maxRecastSeconds;
        const std::uint32_t recast =
            after == nullptr ? 0U : after->recastTime;
        const std::optional<std::uint16_t> acquired =
            after == nullptr ? std::nullopt : CommandAcquiredIndex(after->commandId);
        if (!AppendHotbarSlotUpdate(
                sends,
                actorId,
                current.commandBorder,
                slot,
                command,
                maxRecast,
                recast,
                currentLayout.compatibility[slot] != 0U,
                acquired))
        {
            return false;
        }
    }
    return true;
}

namespace runtime_detail
{

// Message-only results from a player (EXP, level up) carry this no-motion animation
// [RCAP]. Animation 0 restarts the player's motion, cutting off a killing blow's
// animation sent just before it.
inline constexpr std::uint32_t kPlayerMessageResultAnim = 0x7C000062U;

[[nodiscard]] bool AppendExpSkillPointUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint32_t                     newExperience)
{
    if (classId == kNoClassId)
    {
        return true;
    }

    const std::vector<protocol::map::SetActorPropertyValue> values = {
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2(
                "charaWork.battleSave.skillPoint[" +
                std::to_string(ClassIdValue(classId) - 1U) + "]"),
            newExperience)
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId, "charaWork/battleStateForSelf", values);
    if (!packet.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] std::optional<std::uint16_t> ClassExperienceTextId(std::uint8_t classId)
{
    switch (classId)
    {
        case 2:
            return 33934; // Pugilist
        case 3:
            return 33935; // Gladiator
        case 4:
            return 33936; // Marauder
        case 7:
            return 33937; // Archer
        case 8:
            return 33938; // Lancer
        case 10:
            return 33939; // Sentinel (retired class; text id survives in client files)
        case 22:
            return 33940; // Thaumaturge
        case 23:
            return 33941; // Conjurer
        case 29:
            return 33945; // Carpenter
        case 30:
            return 33946; // Blacksmith
        case 31:
            return 33947; // Armorer
        case 32:
            return 33948; // Goldsmith
        case 33:
            return 33949; // Leatherworker
        case 34:
            return 33950; // Weaver
        case 35:
            return 33951; // Alchemist
        case 36:
            return 33952; // Culinarian
        case 39:
            return 33953; // Miner
        case 40:
            return 33954; // Botanist
        case 41:
            return 33955; // Fisher
        default:
            return std::nullopt;
    }
}

// worldMaster 33919 "EXP chain #N! Chain timer set to S seconds." with the chain number
// and next window (xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv).
// The client also feeds its chain bonus graphic and EXP bar timer from this row
// (xivl-decomp:docs/net/combat-result-element.md, text ID 0x847F).
[[nodiscard]] bool AppendExpChainCommandResult(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint8_t                      chainNumber,
    std::uint16_t                     windowSeconds,
    std::uint32_t                     earnerActorId)
{
    protocol::map::CommandResult row;
    row.targetId          = earnerActorId;
    row.worldMasterTextId = 33919;
    row.amount            = chainNumber;
    row.param             = static_cast<std::uint8_t>(std::min<std::uint16_t>(windowSeconds, std::numeric_limits<std::uint8_t>::max()));
    row.hitNum            = 1;

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCommandResultX01Packet(actorId, kPlayerMessageResultAnim, 0, row);
    if (!packet.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] bool AppendExpEarnedCommandResult(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint32_t                     expGained,
    std::uint32_t                     bonusPercent,
    std::uint32_t                     earnerActorId,
    bool                              reward)
{
    const std::optional<std::uint16_t> textId = ClassExperienceTextId(ClassIdValue<std::uint8_t>(classId));
    if (!textId.has_value())
    {
        return true;
    }

    protocol::map::CommandResult row;
    row.targetId          = earnerActorId;
    row.worldMasterTextId = *textId;
    row.amount            = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(expGained, std::numeric_limits<std::uint16_t>::max()));
    // The line's "(+N%)" (xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv).
    row.param  = static_cast<std::uint8_t>(std::min<std::uint32_t>(bonusPercent, std::numeric_limits<std::uint8_t>::max()));
    row.hitNum = 1;
    // Reward rows print 33921 "gains N experience points" and carry the class id
    // (xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv).
    if (reward)
    {
        row.worldMasterTextId = 33921;
        row.param             = ClassIdValue<std::uint8_t>(classId);
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCommandResultX01Packet(actorId, kPlayerMessageResultAnim, 0, row);
    if (!packet.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] bool AppendExpLevelUpProperty(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    ClassId                           classId,
    std::uint16_t                     newLevel,
    std::uint16_t                     levelsGained)
{
    if (classId == kNoClassId || levelsGained == 0)
    {
        return true;
    }

    // The indexed skillLevel scalar and state_mainSkillLevel go out together
    // under charaWork/stateForAll [DESIGN]. The retail hash catalog carries only
    // the whole-array form, so both are sent.
    const std::vector<protocol::map::SetActorPropertyValue> values = {
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2(
                "charaWork.battleSave.skillLevel[" +
                std::to_string(ClassIdValue(classId) - 1U) + "]"),
            newLevel),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"),
            newLevel)
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(actorId, "charaWork/stateForAll", values);
    std::optional<protocol::SubPacket> potencialPacket = BuildPlayerPotencialPacket(actorId, newLevel);
    if (!packet.has_value() || !potencialPacket.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*packet));
    sends.push_back(std::move(*potencialPacket));

    return true;
}

[[nodiscard]] bool AppendExpAttainLevelRows(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     newLevel,
    std::uint16_t                     levelsGained)
{
    for (std::uint16_t gainedIdx = levelsGained; gainedIdx > 0; --gainedIdx)
    {
        const std::uint16_t atLevel = static_cast<std::uint16_t>(newLevel - (gainedIdx - 1));

        protocol::map::CommandResult row;
        row.targetId          = actorId;
        row.worldMasterTextId = 33909;
        row.amount            = atLevel;
        row.hitNum            = 1;

        std::optional<protocol::SubPacket> levelPacket =
            protocol::map::BuildCommandResultX01Packet(actorId, kPlayerMessageResultAnim, 0, row);
        if (!levelPacket.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*levelPacket));
    }

    return true;
}

[[nodiscard]] bool AppendExpLearnCommandRows(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    const std::vector<std::uint32_t>& commandIds)
{
    for (const std::uint32_t commandId : commandIds)
    {
        protocol::map::CommandResult row;
        row.targetId          = actorId;
        row.worldMasterTextId = 33926;
        row.amount            = static_cast<std::uint16_t>(
            std::min<std::uint32_t>(commandId, std::numeric_limits<std::uint16_t>::max()));
        row.hitNum = 1;

        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildCommandResultX01Packet(actorId, kPlayerMessageResultAnim, 0, row);
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }

    return true;
}

// EquipAbilityCommand.lua's static actor (0xA0F02EEA, id 12010), the ack
// animation, the ack text ids 30603/30604, and the four
// data/game_messages.yaml gate toasts a set/move/remove answers with.
// xivl-captures:derived/payload_samples.json capture action_and_traits.pcapng
// for the 0x0139/0x0159 bytes; derived/sequences.json for the ordering
// (perCapture action_and_traits.pcapng collapsed indices 43-49, 57-63).
inline constexpr std::uint32_t kEquipAbilityAckAnimationId = 0x7C000062U;

[[nodiscard]] std::optional<std::uint16_t> FirstFreeHotbarSlot(const CharacterHotbar& hotbar)
{
    for (std::uint16_t slot = 0; slot < kHotbarSlotCount; ++slot)
    {
        const bool occupied = std::any_of(
            hotbar.entries.begin(),
            hotbar.entries.end(),
            [slot](const CharacterHotbarEntry& entry)
            {
                return entry.hotbarSlot == slot && (entry.commandId & 0xFFFFU) != 0U;
            });
        if (!occupied)
        {
            return slot;
        }
    }

    return std::nullopt;
}

// "charaWork/command" plus sixteen byte properties stays inside the 0x7D
// running-byte budget BuildSetActorPropertyValuesPacket enforces.
inline constexpr std::size_t kCommandAcquiredValuesPerPacket = 16;

[[nodiscard]] bool AppendCommandAcquiredUpdates(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::span<const std::uint32_t>    commandIds)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(commandIds.size());
    for (const std::uint32_t commandId : commandIds)
    {
        if (const std::optional<std::uint16_t> acquiredIndex = CommandAcquiredIndex(commandId);
            acquiredIndex.has_value())
        {
            values.push_back(CommandAcquiredProperty(*acquiredIndex));
        }
    }

    for (std::size_t start = 0; start < values.size(); start += kCommandAcquiredValuesPerPacket)
    {
        const std::size_t count =
            std::min(kCommandAcquiredValuesPerPacket, values.size() - start);
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSetActorPropertyValuesPacket(
                actorId,
                "charaWork/command",
                std::span<const protocol::map::SetActorPropertyValue>(values).subspan(start, count));
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
    }

    return true;
}

[[nodiscard]] bool AppendHotbarSlotUpdate(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     commandBorder,
    std::uint16_t                     slot,
    std::uint32_t                     packedCommand,
    std::uint32_t                     maxRecastSeconds,
    std::uint32_t                     recastEndUnix,
    bool                              compatible,
    std::optional<std::uint16_t>      acquiredIndex)
{
    const std::uint16_t                                 commandSlot     = static_cast<std::uint16_t>(commandBorder + slot);
    const std::string                                   slotText        = std::to_string(slot);
    const std::string                                   commandSlotText = std::to_string(commandSlot);
    std::array<protocol::map::SetActorPropertyValue, 2> commandValues   = {
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2("charaWork.command[" + commandSlotText + "]"),
            packedCommand)
    };
    std::size_t commandValueCount = 1;
    if (acquiredIndex.has_value())
    {
        commandValues[1]  = CommandAcquiredProperty(*acquiredIndex);
        commandValueCount = 2;
    }
    std::optional<protocol::SubPacket> commandPacket =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId,
            "charaWork/command",
            std::span<const protocol::map::SetActorPropertyValue>(commandValues)
                .first(commandValueCount));
    if (!commandPacket.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*commandPacket));

    const std::array<protocol::map::SetActorPropertyValue, 3> detailValues = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2(
                "charaWork.parameterSave.commandSlot_compatibility[" + slotText + "]"),
            compatible ? 1U : 0U),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2(
                "charaWork.parameterTemp.maxCommandRecastTime[" + slotText + "]"),
            static_cast<std::uint16_t>(maxRecastSeconds)),
        protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2(
                "charaWork.parameterSave.commandSlot_recastTime[" + slotText + "]"),
            recastEndUnix)
    };
    std::optional<protocol::SubPacket> detailPacket =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId, "charaWork/commandDetailForSelf", detailValues);
    if (!detailPacket.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*detailPacket));

    return true;
}

// Retail's set/move/remove ack: a self-targeted X01 row with no text or
// amount, just the equip-ability animation and command id.
[[nodiscard]] bool AppendEquipAbilityAcknowledgement(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId)
{
    protocol::map::CommandResult row;
    row.targetId = actorId;
    row.effectId = 1;
    row.hitNum   = 1;

    std::optional<protocol::SubPacket> packet = protocol::map::BuildCommandResultX01Packet(
        actorId,
        kEquipAbilityAckAnimationId,
        static_cast<std::uint16_t>(static_cast<std::uint32_t>(bahamut::Command::EquipAbility)),
        row);
    if (!packet.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*packet));
    return true;
}

} // namespace runtime_detail

void MapRuntime::SetLevelGrowth(LevelGrowth growth)
{
    if (growth.Valid())
    {
        levelGrowth_ = std::move(growth);
    }
}

void MapRuntime::RefreshBonusPointPolicy(MapSession& session)
{
    session.bonusPointBudget = 0;
    session.bonusPointCap    = 0;
    if (!levelGrowth_.has_value() || !session.character.has_value())
    {
        return;
    }

    // Loaded allocations are bounded in memory so corrupt rows cannot inflate the budget.
    const std::optional<CharacterBonusPolicy> policy =
        BoundCharacterAttributeAllocation(*levelGrowth_, *session.character);
    if (policy.has_value())
    {
        session.bonusPointBudget = static_cast<std::uint32_t>(policy->budget);
        session.bonusPointCap    = static_cast<std::uint32_t>(policy->cap);
    }
}

EventRuntimeResult MapRuntime::LearnCommand(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t commandId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    CharacterCore& character = *session->character;
    if (std::find(character.acquiredCommands.begin(), character.acquiredCommands.end(), commandId) !=
        character.acquiredCommands.end())
    {
        return result;
    }

    std::vector<protocol::SubPacket>                    pendingSends;
    std::array<protocol::map::SetActorPropertyValue, 2> commandValues;
    std::size_t                                         commandValueCount = 0;
    if (commandId == static_cast<std::uint32_t>(bahamut::Command::Parley))
    {
        commandValues[commandValueCount] = protocol::map::MakeSetActorPropertyUInt32(
            hash::MurmurHash2("charaWork.command[" + std::to_string(kParleyStarterSlot) + "]"),
            kCharacterHotbarCommandPrefix | commandId);
        ++commandValueCount;
    }
    if (const std::optional<std::uint16_t> acquiredIndex = CommandAcquiredIndex(commandId);
        acquiredIndex.has_value())
    {
        commandValues[commandValueCount] = CommandAcquiredProperty(*acquiredIndex);
        ++commandValueCount;
    }

    if (commandValueCount != 0)
    {
        std::optional<protocol::SubPacket> commandPacket =
            protocol::map::BuildSetActorPropertyValuesPacket(
                actorId,
                "charaWork/command",
                std::span<const protocol::map::SetActorPropertyValue>(commandValues)
                    .first(commandValueCount));
        if (!commandPacket.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }
        pendingSends.push_back(std::move(*commandPacket));
    }

    const JobAction* action = FindJobAction(commandId);
    if (action != nullptr || commandId == kFingerprintsCommandId)
    {
        const std::array values{ action != nullptr ? JobActionAcquiredProperty(*action, true) : FingerprintsAcquiredProperty(true) };
        auto             packet = protocol::map::BuildSetActorPropertyValuesPacket(actorId, "charaWork/additionalCommand", values);
        if (!packet.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }
        pendingSends.push_back(std::move(*packet));
    }

    if (!AppendExpLearnCommandRows(pendingSends, actorId, { commandId }))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    const CharacterSaveResult saveResult = SaveAcquiredCommand(actorId, commandId);
    if (!saveResult.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saveResult.error;
        return result;
    }

    character.acquiredCommands.push_back(commandId);
    result.clientSends = std::move(pendingSends);
    return result;
}

void MapRuntime::RefreshRestedExperienceRate(CharacterCore& character) const
{
    character.restBonusExpRate = 0.0F;
    if (!levelGrowth_.has_value())
    {
        return;
    }
    const std::uint16_t level = std::max<std::uint16_t>(
        character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(1),
        1);
    const LevelGrowthEntry* entry = levelGrowth_->ForLevel(static_cast<std::int16_t>(level));
    if (entry != nullptr && entry->expToNext > 0)
    {
        character.restBonusExpRate =
            static_cast<float>(character.restBonus) / static_cast<float>(entry->expToNext);
    }
}

void MapRuntime::TickRestedExperience(const std::uint64_t nowMillis)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session != nullptr)
        {
            AccrueRestedExperience(*session, nowMillis, true);
        }
    }
}

void MapRuntime::AccrueRestedExperience(
    MapSession&         session,
    const std::uint64_t nowMillis,
    const bool          queueClientUpdate)
{
    // A trust has no rested EXP rows to advance.
    if (!session.character.has_value() || session.isClientless)
    {
        return;
    }

    CharacterCore&        character  = *session.character;
    const std::uint32_t   nowSeconds = static_cast<std::uint32_t>(nowMillis / 1000);
    const ZoneDefinition* zone       = zoneRegistry_.GetZone(character.EffectiveZoneId());
    if (zone == nullptr || !zone->isInn)
    {
        character.restBonusCheckpoint = nowSeconds;
        return;
    }
    if (character.restBonusCheckpoint == 0 || nowSeconds <= character.restBonusCheckpoint)
    {
        character.restBonusCheckpoint = nowSeconds;
        return;
    }

    const std::uint32_t elapsedMinutes =
        (nowSeconds - character.restBonusCheckpoint) / 60;
    if (elapsedMinutes == 0)
    {
        return;
    }
    character.restBonusCheckpoint += elapsedMinutes * 60;
    const std::uint32_t before = character.restBonus;
    character.restBonus        = static_cast<std::uint32_t>(std::min<std::uint64_t>(
        kRestedExperienceCap,
        static_cast<std::uint64_t>(before) +
            static_cast<std::uint64_t>(elapsedMinutes) * kRestedExperiencePerMinute));
    if (character.restBonus == before)
    {
        return;
    }

    RefreshRestedExperienceRate(character);
    if (!queueClientUpdate)
    {
        return;
    }
    const std::vector<protocol::map::SetActorPropertyValue> values = {
        protocol::map::MakeSetActorPropertyFloat32(
            hash::MurmurHash2("playerWork.restBonusExpRate"),
            character.restBonusExpRate)
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            character.id,
            "playerWork/expBonus",
            values);
    if (packet.has_value())
    {
        std::vector<protocol::SubPacket> sends;
        sends.push_back(std::move(*packet));
        AppendPendingSessionSends(session.sessionId, std::move(sends));
    }
}

bool MapRuntime::DistributeExperiencePoints(
    const MobState&                   mob,
    MapSession&                       killer,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               inlineSessionId)
{
    partyCrystalEligibility_.erase(mob.actorId);
    CapturePartyCrystalEligibility(mob, mob.claim.has_value() ? ClaimCreditActorId(mob) : killer.ActorId());
    if (!levelGrowth_.has_value() || !killer.character.has_value())
    {
        return true;
    }

    struct Candidate
    {
        MapSession*                         session = nullptr;
        std::optional<NormalInventoryOwner> owner;
        CharacterCore                       character;
        ExperienceChainState                chain;
        std::uint16_t                       priorLevel = 1;
        SkillLevelUpResult                  levelUp;
        std::vector<protocol::SubPacket>    packets;
        // What the other members' logs report about this award.
        ClassId       classId            = kNoClassId;
        std::uint32_t gain               = 0;
        std::uint32_t bonusPercent       = 0;
        std::uint8_t  chainNumber        = 0;
        std::uint16_t chainWindowSeconds = 0;
        std::size_t   peerRowsAt         = 0;
    };

    std::vector<MapSession*> party = KillRewardRecipients(sessions_, mob, killer);
    std::erase_if(party, [](const MapSession* member)
                  {
                      return member->IsKO();
                  });
    const auto memberLevel = [](const MapSession* member)
    {
        const CharacterCore& character = *member->character;
        return std::max<std::uint16_t>(
            character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(1), 1);
    };
    std::uint16_t highestLevel = 1U;
    for (const MapSession* member : party)
    {
        highestLevel = std::max(highestLevel, memberLevel(member));
    }
    std::erase_if(party, [&](const MapSession* member)
                  {
                      return memberLevel(member) + 10U < highestLevel;
                  });
    if (party.empty() || party.size() > 8)
    {
        return true;
    }

    const auto appendAwardRows = [](std::vector<protocol::SubPacket>& rows, const std::uint32_t recipientId, const Candidate& earner)
    {
        // Retail sends the chain row just before the EXP row it boosts.
        return (earner.chainNumber == 0 ||
                AppendExpChainCommandResult(rows, recipientId, earner.chainNumber, earner.chainWindowSeconds, earner.character.id)) &&
               AppendExpEarnedCommandResult(rows, recipientId, earner.classId, earner.gain, earner.bonusPercent, earner.character.id, false);
    };

    std::vector<Candidate>                   candidates;
    std::vector<CharacterExperienceProgress> persistence;
    std::vector<NormalInventoryOwner>        partyOwners;
    for (const MapSession* member : party)
    {
        // Trusts stay in `party` for the share divisor and level window but get no wear.
        if (!member->isClientless)
        {
            partyOwners.emplace_back(*member);
        }
    }
    for (MapSession* member : party)
    {
        if (member->isClientless)
        {
            continue;
        }
        // A held quest settlement may already have written newer class EXP.
        if (member->playerState != PlayerLifeState::Normal || member->synthesisReloadPending ||
            member->questOutcomeReload || member->questOutcomeSaving ||
            member->airshipInventoryStatus != AirshipInventoryStatus::Current)
        {
            continue;
        }
        CharacterCore&      live    = *member->character;
        const ClassId       classId = live.parameters.mainSkill;
        const std::uint16_t level   = std::max<std::uint16_t>(
            live.classLevels.GetLevelForClassId(classId).value_or(1),
            1);
        const std::optional<std::uint32_t> current =
            live.classExperience.GetExperienceForClassId(classId);
        if (!current.has_value() || level >= 50)
        {
            continue;
        }

        // Well Fed carries the food EXP bonus percent in its magnitude.
        // Storage id 223999 sheds the 200000 runtime base (see lua_status_effect.cpp).
        const StatusEffect* wellFed = member->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed) - kCharacterStatusEffectIdBase));
        const std::uint8_t  foodBonus =
            wellFed == nullptr
                ? 0
                : static_cast<std::uint8_t>(std::min<std::uint64_t>(wellFed->magnitude, 255));

        const ExperiencePointsResult award = CalculateExperiencePoints({ level,
                                                                         mob.level,
                                                                         static_cast<std::uint8_t>(party.size()),
                                                                         live.restBonus,
                                                                         nowMillis,
                                                                         member->experienceChain,
                                                                         mob.linkCount,
                                                                         foodBonus });
        if (award.total == 0)
        {
            continue;
        }

        // EXP_RATE Battle System Adjustment scales the award after the
        // retail calculation. A negative rate is ignored.
        const double        expRate     = ActiveMapSettings().expRate < 0.0
                                              ? 1.0
                                              : ActiveMapSettings().expRate;
        const std::uint32_t scaledTotal = static_cast<std::uint32_t>(
            static_cast<double>(award.total) * expRate);

        std::uint64_t remaining = 0;
        for (std::uint16_t thresholdLevel = level; thresholdLevel < 50; ++thresholdLevel)
        {
            const LevelGrowthEntry* entry =
                levelGrowth_->ForLevel(static_cast<std::int16_t>(thresholdLevel));
            if (entry == nullptr)
            {
                return false;
            }
            remaining += static_cast<std::uint32_t>(entry->expToNext);
        }
        remaining                      = remaining > *current ? remaining - *current : 0;
        const std::uint32_t usefulGain = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(scaledTotal, remaining));
        if (usefulGain == 0)
        {
            continue;
        }

        Candidate candidate;
        candidate.session = member;
        candidate.owner.emplace(*member);
        candidate.character  = live;
        candidate.chain      = award.chain;
        candidate.priorLevel = level;
        candidate.levelUp    = LevelUpIfThresholdCrossed(
            static_cast<std::int16_t>(level),
            static_cast<std::int32_t>(
                std::min<std::uint64_t>(
                    static_cast<std::uint64_t>(*current) + usefulGain,
                    std::numeric_limits<std::int32_t>::max())),
            *levelGrowth_);

        const std::uint32_t withoutRest    = award.base +
                                             static_cast<std::uint32_t>(
                                                 static_cast<std::uint64_t>(award.base) * award.chainPercent / 100) +
                                             static_cast<std::uint32_t>(
                                                 static_cast<std::uint64_t>(award.base) * award.linkPercent / 100) +
                                             static_cast<std::uint32_t>(
                                                 static_cast<std::uint64_t>(award.base) * award.foodPercent / 100);
        const std::uint32_t restedConsumed = std::min<std::uint32_t>(
            award.restedConsumed,
            usefulGain > withoutRest ? usefulGain - withoutRest : 0);
        candidate.character.restBonus -= restedConsumed;
        candidate.classId            = classId;
        candidate.gain               = usefulGain;
        candidate.bonusPercent       = static_cast<std::uint32_t>(award.chainPercent) + award.linkPercent +
                                       award.foodPercent + (restedConsumed > 0 ? kRestedExperienceLogPercent : 0U);
        candidate.chainNumber        = award.chainNumber;
        candidate.chainWindowSeconds = award.chainWindowSeconds;
        if (!candidate.character.classExperience.SetExperienceForClassId(
                classId,
                static_cast<std::uint32_t>(candidate.levelUp.skillPoint)) ||
            !candidate.character.classLevels.SetLevelForClassId(
                classId,
                static_cast<std::uint16_t>(candidate.levelUp.level)))
        {
            return false;
        }
        candidate.character.parameters.mainSkillLevel =
            static_cast<std::uint16_t>(candidate.levelUp.level);
        RefreshRestedExperienceRate(candidate.character);
        if (candidate.levelUp.levelsGained > 0 && !RecalculateCharacterStats(candidate.character))
        {
            return false;
        }

        if (!AppendExpSkillPointUpdate(
                candidate.packets,
                candidate.character.id,
                classId,
                static_cast<std::uint32_t>(candidate.levelUp.skillPoint)) ||
            !appendAwardRows(candidate.packets, candidate.character.id, candidate))
        {
            return false;
        }
        candidate.peerRowsAt = candidate.packets.size();
        if (!AppendExpLevelUpProperty(
                candidate.packets,
                candidate.character.id,
                classId,
                static_cast<std::uint16_t>(candidate.levelUp.level),
                static_cast<std::uint16_t>(candidate.levelUp.levelsGained)) ||
            (candidate.levelUp.levelsGained > 0 &&
             !AppendCharaExperienceRefresh(candidate.packets, candidate.character)) ||
            !AppendExpAttainLevelRows(
                candidate.packets,
                candidate.character.id,
                static_cast<std::uint16_t>(candidate.levelUp.level),
                static_cast<std::uint16_t>(candidate.levelUp.levelsGained)))
        {
            return false;
        }
        for (std::uint16_t gained = 0;
             gained < static_cast<std::uint16_t>(candidate.levelUp.levelsGained);
             ++gained)
        {
            const std::uint16_t atLevel = static_cast<std::uint16_t>(level + gained + 1);
            if (!AppendExpLearnCommandRows(
                    candidate.packets,
                    candidate.character.id,
                    CommandsUnlockedAt(classId, atLevel)))
            {
                return false;
            }
        }
        if (restedConsumed > 0 || candidate.levelUp.levelsGained > 0)
        {
            const std::vector<protocol::map::SetActorPropertyValue> values = {
                protocol::map::MakeSetActorPropertyFloat32(
                    hash::MurmurHash2("playerWork.restBonusExpRate"),
                    candidate.character.restBonusExpRate)
            };
            std::optional<protocol::SubPacket> restPacket =
                protocol::map::BuildSetActorPropertyValuesPacket(
                    candidate.character.id,
                    "playerWork/expBonus",
                    values);
            if (!restPacket.has_value())
            {
                return false;
            }
            candidate.packets.push_back(std::move(*restPacket));
        }

        persistence.push_back({ candidate.character.id,
                                candidate.character.classExperience,
                                candidate.character.classLevels,
                                candidate.levelUp.levelsGained > 0,
                                candidate.character.restBonus,
                                candidate.character.restBonusCheckpoint });
        candidates.push_back(std::move(candidate));
    }

    if (candidates.empty())
    {
        return true;
    }
    // Each recipient's log also reports the other members' chain and EXP lines.
    const auto peerRows = [&](const std::uint32_t recipientId, std::vector<protocol::SubPacket>& rows)
    {
        return std::ranges::all_of(candidates, [&](const Candidate& earner)
                                   {
                                       return earner.character.id == recipientId ||
                                              appendAwardRows(rows, recipientId, earner);
                                   });
    };
    for (Candidate& candidate : candidates)
    {
        std::vector<protocol::SubPacket> rows;
        if (!peerRows(candidate.character.id, rows))
        {
            return false;
        }
        candidate.packets.insert(candidate.packets.begin() + static_cast<std::ptrdiff_t>(candidate.peerRowsAt),
                                 std::make_move_iterator(rows.begin()),
                                 std::make_move_iterator(rows.end()));
    }
    // A member who earned nothing still logs the others' lines.
    std::vector<std::pair<NormalInventoryOwner, std::vector<protocol::SubPacket>>> onlookers;
    for (const NormalInventoryOwner& owner : partyOwners)
    {
        const MapSession* member = owner.Find(sessions_);
        if (member == nullptr || std::ranges::any_of(candidates, [&](const Candidate& earner)
                                                     {
                                                         return earner.character.id == member->character->id;
                                                     }))
        {
            continue;
        }
        std::vector<protocol::SubPacket> rows;
        if (!peerRows(member->character->id, rows))
        {
            return false;
        }
        onlookers.emplace_back(owner, std::move(rows));
    }
    const CharacterSaveResult saved = SaveExperienceProgressBatch(persistence);
    if (!saved.Succeeded())
    {
        return false;
    }

    // Sessions whose saved wear already reprojected stats; a level-up
    // candidate was calculated before that wear.
    std::vector<std::uint32_t> wornSessionIds;

    // Gear wear and spiritbond apply to the whole party on the kill,
    // independent of experience eligibility.
    if (luaRuntime_ != nullptr)
    {
        struct WearPublication
        {
            NormalInventoryOwner             owner;
            std::vector<protocol::SubPacket> packets;
        };

        std::vector<WearPublication> wearPublications;
        for (const NormalInventoryOwner& owner : partyOwners)
        {
            MapSession* member = owner.Find(sessions_);
            if (member == nullptr)
            {
                continue;
            }
            std::vector<protocol::SubPacket> memberSends;
            if (!ApplyKillGearWear(sessions_, *luaRuntime_, *member, mob.level, memberSends))
            {
                continue;
            }
            if (!memberSends.empty())
            {
                // Saved wear may have broken equipped gear; reproject stats and the entity.
                if (RecalculatePlayerStats(*member))
                {
                    static_cast<void>(AppendPlayerStatProperties(memberSends, *member));
                }
                wornSessionIds.push_back(member->sessionId);
            }
            wearPublications.push_back({ owner, std::move(memberSends) });
        }
        for (WearPublication& publication : wearPublications)
        {
            MapSession* member = publication.owner.Find(sessions_);
            if (member == nullptr)
            {
                continue;
            }
            if (member->sessionId == inlineSessionId)
            {
                sends.insert(sends.end(),
                             std::make_move_iterator(publication.packets.begin()),
                             std::make_move_iterator(publication.packets.end()));
            }
            else if (!publication.packets.empty())
            {
                AppendPendingSessionSends(member->sessionId, std::move(publication.packets));
            }
        }
    }

    for (Candidate& candidate : candidates)
    {
        candidate.session = candidate.owner->Find(sessions_);
        if (candidate.session == nullptr)
        {
            continue;
        }
        CharacterCore& live            = *candidate.session->character;
        live.classExperience           = candidate.character.classExperience;
        live.classLevels               = candidate.character.classLevels;
        live.parameters.mainSkillLevel = candidate.character.parameters.mainSkillLevel;
        if (candidate.levelUp.levelsGained > 0)
        {
            live.parameters               = candidate.character.parameters;
            live.battleTemp               = candidate.character.battleTemp;
            live.foodBonuses              = candidate.character.foodBonuses;
            live.attributeMedicineBonuses = candidate.character.attributeMedicineBonuses;
            CopyPlayerParametersToBattleEntity(live.parameters, *candidate.session);
            if (std::ranges::find(wornSessionIds, candidate.session->sessionId) != wornSessionIds.end())
            {
                // The candidate predates the wear, so project the new level from the worn inventory.
                static_cast<void>(RecalculatePlayerStats(*candidate.session));
            }
        }
        live.restBonus                     = candidate.character.restBonus;
        live.restBonusCheckpoint           = candidate.character.restBonusCheckpoint;
        live.restBonusExpRate              = candidate.character.restBonusExpRate;
        candidate.session->experienceChain = candidate.chain;

        if (candidate.levelUp.levelsGained > 0)
        {
            RefreshBonusPointPolicy(*candidate.session);
            PublishPlayerLevelToPeers(*candidate.session);
            // Level gates offer eligibility, so the streamed roster needs re-derivation.
            candidate.session->pendingActorSpawnHookRefresh = true;
            candidate.session->pendingQuestEnpcRefresh      = true;
            // The whole exp group was just pushed, so the client pages from the top.
            candidate.session->charaExperienceStep     = 0;
            candidate.session->charaExperiencePosition = 0;
            static_cast<void>(AppendPlayerStatProperties(candidate.packets, live.id));
            if (!AppendAdditionalActionLevelUpdate(candidate.packets, live, commandAcquisition_, candidate.priorLevel))
            {
                return false;
            }
            bool sessionSurvived = true;
            for (std::uint16_t gained = 0;
                 gained < static_cast<std::uint16_t>(candidate.levelUp.levelsGained);
                 ++gained)
            {
                const std::uint16_t atLevel = static_cast<std::uint16_t>(
                    candidate.priorLevel + gained + 1);
                MapRuntimeResult unlockResult;
                if (!EquipUnlockedCommandsAtLevel(
                        unlockResult,
                        *candidate.session,
                        live.parameters.mainSkill,
                        atLevel))
                {
                    sessionSurvived = false;
                    break;
                }
                for (protocol::SubPacket& packet : unlockResult.clientSends)
                {
                    candidate.packets.push_back(std::move(packet));
                }
            }
            if (!sessionSurvived)
            {
                // A hotbar-save callback ended the session; EXP is saved, so only this candidate stops.
                continue;
            }
        }

        // EXP is already saved, so an achievement failure must not replay the kill.
        if (candidate.levelUp.levelsGained > 0 &&
            !UpdateAchievements(*candidate.session,
                                ClassLevelAchievementChanges(live.parameters.mainSkill, live.classLevels),
                                candidate.packets))
        {
            ShowErrorFmt("achievement level update failed for actor {}", live.id);
        }
        if (candidate.session->sessionId == inlineSessionId)
        {
            for (protocol::SubPacket& packet : candidate.packets)
            {
                sends.push_back(std::move(packet));
            }
        }
        else
        {
            AppendPendingSessionSends(
                candidate.session->sessionId,
                std::move(candidate.packets));
        }
    }
    for (auto& [owner, rows] : onlookers)
    {
        const MapSession* member = owner.Find(sessions_);
        if (member == nullptr)
        {
            continue;
        }
        if (member->sessionId == inlineSessionId)
        {
            sends.insert(sends.end(), std::make_move_iterator(rows.begin()), std::make_move_iterator(rows.end()));
        }
        else
        {
            AppendPendingSessionSends(member->sessionId, std::move(rows));
        }
    }
    // Every new level is live before any member's window is evaluated.
    for (const Candidate& candidate : candidates)
    {
        MapSession* member = candidate.owner->Find(sessions_);
        if (candidate.levelUp.levelsGained > 0 && member != nullptr)
        {
            ReconcilePartyBonus(*member, true);
        }
    }
    return true;
}

void MapRuntime::PublishPlayerLevelToPeers(const MapSession& session)
{
    if (!session.character.has_value())
    {
        return;
    }
    const CharacterCore&                                      character = *session.character;
    const std::array<protocol::map::SetActorPropertyValue, 1> values    = {
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"),
            character.parameters.mainSkillLevel)
    };
    const std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(character.id, "charaWork/stateForAll", values);
    const std::optional<protocol::SubPacket> potencialPacket =
        BuildPlayerPotencialPacket(character.id, character.parameters.mainSkillLevel);
    if (!packet.has_value() || !potencialPacket.has_value())
    {
        return;
    }
    for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(session))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), character.id) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { *packet, *potencialPacket });
    }
}

bool MapRuntime::ApplyLuaWorldManagerSetPlayerLevel(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr || target->isClientless || !target->character.has_value() || action.playerLevel < 1 || action.playerLevel > 50)
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    if (target->tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    if (target->synthesisReloadPending)
    {
        SetLuaActionFailure(result, status, "synthesisReloadRequired");
        return false;
    }
    // A held quest settlement may already have written newer class EXP.
    if (target->questOutcomeReload || target->questOutcomeSaving)
    {
        SetLuaActionFailure(result, status, "questOutcomeReloadRequired");
        return false;
    }
    // A held inventory save may also have written newer class EXP.
    if (target->airshipInventoryStatus != AirshipInventoryStatus::Current)
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    CharacterCore&      character     = *target->character;
    CharacterCore       nextCharacter = character;
    const ClassId       classId       = character.parameters.mainSkill;
    const std::uint16_t priorLevel    = character.classLevels.GetLevelForClassId(classId).value_or(0);
    if (!nextCharacter.classLevels.SetLevelForClassId(classId, action.playerLevel))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    nextCharacter.parameters.mainSkillLevel = action.playerLevel;
    // A rising level restarts the class at zero experience, so the bar the
    // client draws matches the level it was just told.
    if (action.playerLevel > priorLevel &&
        !nextCharacter.classExperience.SetExperienceForClassId(classId, 0))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    if (!RecalculateCharacterStats(nextCharacter))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    const CharacterExperienceProgress progress{
        character.id,
        nextCharacter.classExperience,
        nextCharacter.classLevels,
        true,
        character.restBonus,
        character.restBonusCheckpoint
    };
    CharacterSaveResult saved =
        SaveExperienceProgressBatch(std::span{ &progress, std::size_t{ 1 } });
    if (!saved.Succeeded())
    {
        result.characterRepositoryError = saved.error;
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    character.classLevels              = nextCharacter.classLevels;
    character.classExperience          = nextCharacter.classExperience;
    character.parameters               = nextCharacter.parameters;
    character.battleTemp               = nextCharacter.battleTemp;
    character.foodBonuses              = nextCharacter.foodBonuses;
    character.attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
    CopyPlayerParametersToBattleEntity(character.parameters, *target);
    RefreshBonusPointPolicy(*target);
    // Level gates offer eligibility, so the streamed roster needs re-derivation.
    target->pendingActorSpawnHookRefresh = true;
    target->pendingQuestEnpcRefresh      = true;

    // Same pairing as the level-up push: the indexed skillLevel scalar alongside
    // state_mainSkillLevel under charaWork/stateForAll.
    const std::array<protocol::map::SetActorPropertyValue, 2> values = {
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2(
                "charaWork.battleSave.skillLevel[" +
                std::to_string(ClassIdValue(classId) - 1U) + "]"),
            action.playerLevel),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"), action.playerLevel)
    };
    EventRuntimeResult packet = SetActorPropertyValues(
        status.sessionId, character.id, "charaWork/stateForAll", values);
    if (!packet.Succeeded())
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    if (!AppendRuntimePacket(packet, BuildPlayerPotencialPacket(character.id, action.playerLevel)))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    // The class level and the experience bar live in the charaWork/exp arrays,
    // so the group is re-pushed whole and the client's paging cursor rewound.
    if (!AppendCharaExperienceRefresh(packet.clientSends, character) ||
        !AppendExpSkillPointUpdate(
            packet.clientSends,
            character.id,
            classId,
            character.classExperience.GetExperienceForClassId(classId).value_or(0)))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    target->charaExperienceStep     = 0;
    target->charaExperiencePosition = 0;
    if (!AppendPlayerStatProperties(packet.clientSends, character.id))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    // A GM level set awards what the natural path awards: the commands each
    // crossed level unlocks, then that level's attain and learn rows.
    if (action.playerLevel > priorLevel)
    {
        MapRuntimeResult awarded;
        // The target may be destroyed mid-loop, so its id is read first.
        const std::uint32_t targetSessionId = target->sessionId;
        for (std::uint16_t atLevel = static_cast<std::uint16_t>(priorLevel + 1);
             atLevel <= action.playerLevel;
             ++atLevel)
        {
            if (!EquipUnlockedCommandsAtLevel(awarded, *target, classId, atLevel))
            {
                // A hotbar-save callback ended the target session; the level is already saved.
                if (targetSessionId == status.sessionId)
                {
                    SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel session replaced");
                    return false;
                }
                return true;
            }
        }
        for (std::uint16_t atLevel = static_cast<std::uint16_t>(priorLevel + 1);
             atLevel <= action.playerLevel;
             ++atLevel)
        {
            if (!AppendExpAttainLevelRows(awarded.clientSends, character.id, atLevel, 1) ||
                !AppendExpLearnCommandRows(
                    awarded.clientSends, character.id, CommandsUnlockedAt(classId, atLevel)))
            {
                // The equips above are already persisted, so they still ship.
                ShowWarningFmt(
                    "level set: attain and learn rows failed to build for character {} at level {}",
                    character.id,
                    atLevel);
                break;
            }
        }
        for (protocol::SubPacket& send : awarded.clientSends)
        {
            packet.clientSends.push_back(std::move(send));
        }
    }
    if (!AppendAdditionalActionLevelUpdate(packet.clientSends, character, commandAcquisition_, priorLevel))
    {
        SetLuaActionFailure(result, status, "WorldManagerSetPlayerLevel");
        return false;
    }
    if (!UpdateAchievements(*target, ClassLevelAchievementChanges(classId, character.classLevels), packet.clientSends))
    {
        ShowErrorFmt("achievement level update failed for actor {}", character.id);
    }
    if (target->sessionId == status.sessionId)
    {
        for (auto& send : packet.clientSends)
        {
            result.clientSends.push_back(std::move(send));
        }
    }
    else
    {
        for (auto& send : packet.clientSends)
        {
            send.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(packet.clientSends));
    }
    PublishPlayerLevelToPeers(*target);
    ReconcilePartyBonus(*target, true);
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetClassJob(
    MapRuntimeResult&                   result,
    const MapLuaRuntimeStatus&          status,
    const MapLuaRuntimeAction&          action,
    bool                                persist,
    const CharacterAttributeAllocation* pendingAllocation,
    bool                                updateStats,
    const CharacterHotbar*              pendingHotbar,
    std::vector<protocol::SubPacket>*   pendingHotbarSends)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }

    if (session->tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    CharacterCore& character     = *session->character;
    const ClassId  actionClassId = ClassIdFromValue(action.playerClassId);
    const ClassId  actionJobId   = ClassIdFromValue(action.playerJobId);
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.IsTerminal() &&
        actionClassId != character.parameters.mainSkill)
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    const bool restoreHotbar =
        pendingHotbar != nullptr || character.hotbar.classId != actionClassId;
    const std::optional<std::uint16_t> level =
        character.classLevels.GetLevelForClassId(actionClassId);
    if (!level.has_value() ||
        (actionJobId != kNoClassId &&
         !CharacterJobMatchesClass(actionClassId, actionJobId)))
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }

    CharacterCore copy             = character;
    const bool    initializesClass = *level == 0U;
    if (initializesClass && !copy.classLevels.SetLevelForClassId(actionClassId, 1U))
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }

    CharacterAttributeAllocation loadedAllocation;
    if (pendingAllocation == nullptr)
    {
        const CharacterAttributeAllocationLoadResult attributeAllocation =
            LoadCharacterAttributeAllocation(character.id, actionClassId);
        if (!attributeAllocation.Succeeded())
        {
            result.characterRepositoryError = attributeAllocation.error;
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
        loadedAllocation  = attributeAllocation.allocation;
        pendingAllocation = &loadedAllocation;
    }

    std::optional<CharacterHotbar> loadedHotbar;
    if (restoreHotbar)
    {
        if (pendingHotbar != nullptr)
        {
            loadedHotbar = *pendingHotbar;
        }
        else
        {
            loadedHotbar = LoadHotbarForClass(character.id, actionClassId);
        }
        if (!loadedHotbar.has_value())
        {
            result.characterRepositoryError = CharacterRepositoryError::QueryFailed;
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
    }
    if (!loadedHotbar.has_value())
    {
        loadedHotbar = character.hotbar;
    }
    std::vector<CharacterHotbarChange> hotbarChanges;
    if (!PrepareClassHotbar(copy, actionClassId, actionJobId, commandAcquisition_, *loadedHotbar, hotbarChanges))
    {
        result.characterRepositoryError = CharacterRepositoryError::InvalidRow;
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    std::vector<protocol::SubPacket> hotbarSends;
    if (pendingHotbarSends != nullptr)
    {
        hotbarSends = std::move(*pendingHotbarSends);
    }
    else
    {
        CharacterCore layoutCharacter        = copy;
        layoutCharacter.parameters.mainSkill = actionClassId;
        layoutCharacter.currentJob           = actionJobId;
        layoutCharacter.hotbar               = *loadedHotbar;
        if (!AppendHotbarTransition(
                hotbarSends, character.id, character.hotbar, *loadedHotbar, PrepareAdditionalActionLayout(character, commandAcquisition_), PrepareAdditionalActionLayout(layoutCharacter, commandAcquisition_)) ||
            !AppendClassCommandProperties(hotbarSends, layoutCharacter, luaRuntime_, commandAcquisition_))
        {
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
    }

    const std::uint16_t          activeLevel = std::max<std::uint16_t>(*level, 1U);
    std::optional<CharacterCore> nextCharacter;
    if (updateStats)
    {
        nextCharacter                       = copy;
        nextCharacter->parameters.mainSkill = actionClassId;
        nextCharacter->currentJob           = actionJobId;
        nextCharacter->attributeAllocation  = *pendingAllocation;
        if (!RecalculateCharacterStats(*nextCharacter))
        {
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
    }
    std::vector<protocol::SubPacket> gatheringSends;
    for (const auto& actor : forcedInstanceActorSpawn_)
    {
        if (!IsActorStreamed(*session, actor.actorId) || !actor.eventConditions)
        {
            continue;
        }
        const auto enabled = GatheringActorInteractionEnable(luaRuntime_, *session, actor, actionClassId, true);
        if (!enabled)
        {
            continue;
        }
        auto plan = BuildGatheringActorEventStatusPacketPlan(actor, *enabled);
        if (!plan.Succeeded())
        {
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
        for (auto& entry : plan.entries)
        {
            if (!entry.packet)
            {
                SetLuaActionFailure(result, status, "PlayerSetClassJob");
                return false;
            }
            gatheringSends.push_back(std::move(*entry.packet));
        }
    }
    CharacterSaveResult saved;
    if (persist)
    {
        saved = SavePlayerClassJob(
            character.id,
            actionClassId,
            actionJobId,
            hotbarChanges,
            initializesClass ? &copy.classLevels : nullptr);
        if (!saved.Succeeded())
        {
            result.characterRepositoryError = saved.error;
            SetLuaActionFailure(result, status, "PlayerSetClassJob");
            return false;
        }
    }

    if (character.parameters.mainSkill != actionClassId ||
        character.currentJob != actionJobId)
    {
        session->activeBattleCommand.ClearPendingPlayerCommand();
    }
    if (nextCharacter.has_value())
    {
        character.parameters               = nextCharacter->parameters;
        character.battleTemp               = nextCharacter->battleTemp;
        character.foodBonuses              = nextCharacter->foodBonuses;
        character.attributeMedicineBonuses = nextCharacter->attributeMedicineBonuses;
        CopyPlayerParametersToBattleEntity(character.parameters, *session);
    }
    character.classLevels               = copy.classLevels;
    character.parameters.mainSkill      = actionClassId;
    character.parameters.mainSkillLevel = activeLevel;
    character.attributeAllocation       = *pendingAllocation;
    character.hotbar.classId            = actionClassId;
    session->experienceChain            = {};
    RefreshRestedExperienceRate(character);
    RefreshBonusPointPolicy(*session);
    PublishPlayerLevelToPeers(*session);
    const std::array<protocol::map::SetActorPropertyValue, 3> values = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkill[0]"),
            ClassIdValue<std::uint8_t>(actionClassId)),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.battleSave.skillLevel[" +
                              std::to_string(ClassIdValue(actionClassId) - 1U) + "]"),
            activeLevel),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"),
            activeLevel),
    };
    EventRuntimeResult classPacket = SetActorPropertyValues(
        status.sessionId,
        character.id,
        "charaWork/stateForAll",
        values);
    EventRuntimeResult jobPacket;
    auto               currentJobPacket = protocol::map::BuildSetCurrentJobPacket(character.id, ClassIdValue(actionJobId));
    if (!currentJobPacket.has_value())
    {
        jobPacket.error = EventRuntimeError::PacketBuildFailed;
    }
    else
    {
        character.currentJob = actionJobId;
        jobPacket.clientSends.push_back(std::move(*currentJobPacket));
        if (!AppendPlayerStatProperties(jobPacket.clientSends, character.id))
        {
            jobPacket.error = EventRuntimeError::PacketBuildFailed;
        }
    }
    const std::array<protocol::map::SetActorPropertyValue, 1> restValues = {
        protocol::map::MakeSetActorPropertyFloat32(
            hash::MurmurHash2("playerWork.restBonusExpRate"),
            character.restBonusExpRate)
    };
    EventRuntimeResult restPacket = SetActorPropertyValues(
        status.sessionId,
        character.id,
        "playerWork/expBonus",
        restValues);
    if (!classPacket.Succeeded() || !jobPacket.Succeeded() || !restPacket.Succeeded())
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    if (!AppendRuntimePacket(classPacket, BuildPlayerPotencialPacket(character.id, activeLevel)) ||
        (initializesClass && !AppendCharaExperienceRefresh(classPacket.clientSends, character)) ||
        !AppendExpSkillPointUpdate(
            classPacket.clientSends,
            character.id,
            actionClassId,
            character.classExperience.GetExperienceForClassId(actionClassId)
                .value_or(0)))
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    if (initializesClass)
    {
        session->charaExperienceStep     = 0;
        session->charaExperiencePosition = 0;
    }
    // The whole learned set is re-pushed so the new class's commands carry
    // their flag; flags already set are never cleared.
    if (!AppendCommandAcquiredUpdates(
            classPacket.clientSends, character.id, LearnedCommandIds(character)))
    {
        SetLuaActionFailure(result, status, "PlayerSetClassJob");
        return false;
    }
    for (protocol::SubPacket& packet : classPacket.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    for (protocol::SubPacket& packet : jobPacket.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    for (protocol::SubPacket& packet : restPacket.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    character.hotbar = std::move(*loadedHotbar);
    for (protocol::SubPacket& packet : hotbarSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(gatheringSends.begin()), std::make_move_iterator(gatheringSends.end()));
    // Class gates offer eligibility like level does; re-derive markers.
    session->pendingActorSpawnHookRefresh = true;
    session->pendingQuestEnpcRefresh      = true;
    ReconcilePartyBonus(*session, true);
    return true;
}

namespace
{

// Client effect selectors: category 4, one bank per job from 39 to 45, and the
// shared release effect that plays when the job is given up.
inline constexpr std::uint32_t kJobReleaseEffectSelector = 0x04001030U;

[[nodiscard]] std::uint32_t jobChangeEffectSelector(const ClassId jobId) noexcept
{
    switch (jobId)
    {
        case ClassId::War:
            return 0x04000027U;
        case ClassId::Mnk:
            return 0x04000028U;
        case ClassId::Pld:
            return 0x04000029U;
        case ClassId::Whm:
            return 0x0400002AU;
        case ClassId::Blm:
            return 0x0400002BU;
        case ClassId::Drg:
            return 0x0400002CU;
        case ClassId::Brd:
            return 0x0400002DU;
        default:
            return 0U;
    }
}

} // namespace

void MapRuntime::PlayJobChangeEffect(
    MapSession&                       session,
    const ClassId                     jobId,
    std::vector<protocol::SubPacket>& ownerSends)
{
    if (!session.character.has_value())
    {
        return;
    }

    const std::uint32_t selector =
        jobId == kNoClassId ? kJobReleaseEffectSelector : jobChangeEffectSelector(jobId);
    if (selector == 0U)
    {
        return;
    }
    const std::uint32_t                actorId = session.character->id;
    std::optional<protocol::SubPacket> packet  = protocol::map::BuildUnknown0xDAPacket(actorId, selector);
    if (!packet.has_value())
    {
        return;
    }
    for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(session))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), actorId) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { *packet });
    }
    ownerSends.push_back(std::move(*packet));
}

void MapRuntime::BroadcastClassJobToPeers(MapSession& session)
{
    if (!session.character.has_value())
    {
        return;
    }

    const CharacterCore&                                      character = *session.character;
    const std::array<protocol::map::SetActorPropertyValue, 2> values    = {
        protocol::map::MakeSetActorPropertyByte(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkill[0]"),
            ClassIdValue<std::uint8_t>(character.parameters.mainSkill)),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.state_mainSkillLevel"),
            character.parameters.mainSkillLevel),
    };
    std::optional<protocol::SubPacket> classPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/stateForAll", values);
    std::optional<protocol::SubPacket> jobPacket = protocol::map::BuildSetCurrentJobPacket(
        character.id, ClassIdValue<std::uint8_t>(character.currentJob));
    if (!classPacket.has_value() || !jobPacket.has_value())
    {
        return;
    }
    for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(session))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), character.id) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { *classPacket, *jobPacket });
    }
}

bool MapRuntime::ApplyLuaPlayerChangeJob(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }

    if (session->tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }
    CharacterCore&            character = *session->character;
    const CharacterJobPolicy* policy =
        FindCharacterJobPolicy(character.parameters.mainSkill);
    const auto stoneRow = std::ranges::find_if(
        kJobStoneRecords,
        [&](const JobStoneRecord& row)
        {
            return row.classId == ClassIdValue(character.parameters.mainSkill);
        });
    const JobStoneRecord* stone = stoneRow == kJobStoneRecords.end() ? nullptr : &*stoneRow;
    // A refusal the player can act on says why; a request that asks for the
    // state the character already holds stays silent.
    const auto refuse = [&](const std::string_view text)
    {
        EventRuntimeResult message = SendMessage(
            session->sessionId, character.id, protocol::map::kMessageTypeSystem, "", text);
        if (message.Succeeded())
        {
            AppendPendingSessionSends(session->sessionId, std::move(message.clientSends));
        }
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    };
    if (policy == nullptr || stone == nullptr)
    {
        if (action.playerJobMode == 2U)
        {
            SetLuaActionFailure(result, status, "PlayerChangeJob");
            return false;
        }
        return refuse("Your current class has no job to change into.");
    }

    // /job submits mode 0: xivl-decomp:docs/actor/job-soulstone-state.md.
    const std::uint8_t mode    = action.playerJobMode == 0U
                                     ? (character.currentJob == kNoClassId ? std::uint8_t{ 1 } : std::uint8_t{ 2 })
                                     : action.playerJobMode;
    ClassId            nextJob = kNoClassId;
    if (mode == 1U)
    {
        if (character.currentJob != kNoClassId)
        {
            SetLuaActionFailure(result, status, "PlayerChangeJob");
            return false;
        }
        const CharacterItemPackage* keyItems =
            FindCharacterItemPackage(character, kCharacterItemPackageKeyItems);
        if (keyItems == nullptr || !HasJobStone(*keyItems, stone->id))
        {
            return refuse("You do not hold the soul crystal for that job.");
        }
        nextJob = policy->jobId;
    }
    else if (mode == 2U)
    {
        if (character.currentJob != policy->jobId)
        {
            SetLuaActionFailure(result, status, "PlayerChangeJob");
            return false;
        }
    }
    else
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }

    CharacterCore nextCharacter = character;
    nextCharacter.currentJob    = nextJob;
    RefreshEquipmentItemReferences(nextCharacter);
    if (!ActiveEquipmentCompatibleWithClassJob(
            nextCharacter,
            character.parameters.mainSkill,
            nextJob,
            luaRuntime_))
    {
        // Job-only equipment remains equipped and authoritative by instance;
        // reject leaving the job until the client unequips it.
        return refuse(
            nextJob == kNoClassId ? "Remove the equipment only the job can wear before giving up the job."
                                  : "Remove the equipment the job cannot wear before taking it on.");
    }

    if (!RecalculateCharacterStats(nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }
    std::vector<CharacterHotbarChange> hotbarChanges;
    std::vector<protocol::SubPacket>   hotbarSends;
    if (!PrepareClassHotbar(nextCharacter, character.parameters.mainSkill, nextJob, commandAcquisition_, nextCharacter.hotbar, hotbarChanges) ||
        !AppendHotbarTransition(hotbarSends, character.id, character.hotbar, nextCharacter.hotbar, PrepareAdditionalActionLayout(character, commandAcquisition_), PrepareAdditionalActionLayout(nextCharacter, commandAcquisition_)) ||
        !AppendCommandAcquiredUpdates(hotbarSends, character.id, LearnedCommandIds(nextCharacter)))
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }
    auto currentJobPacket = protocol::map::BuildSetCurrentJobPacket(character.id, ClassIdValue(nextJob));
    if (!currentJobPacket.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }

    const auto layoutValues = AdditionalActionProperties(
        PrepareAdditionalActionLayout(nextCharacter, commandAcquisition_));
    auto layoutPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        character.id, "charaWork/command", layoutValues);
    if (!layoutPacket.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }

    CharacterSaveResult saved = SavePlayerClassJob(
        character.id,
        character.parameters.mainSkill,
        nextJob,
        hotbarChanges);
    if (!saved.Succeeded())
    {
        result.characterRepositoryError = saved.error;
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }

    session->activeBattleCommand.ClearPendingPlayerCommand();
    character.parameters               = nextCharacter.parameters;
    character.battleTemp               = nextCharacter.battleTemp;
    character.foodBonuses              = nextCharacter.foodBonuses;
    character.attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
    character.currentJob               = nextJob;
    character.activeEquipment          = std::move(nextCharacter.activeEquipment);
    character.hotbar                   = std::move(nextCharacter.hotbar);
    CopyPlayerParametersToBattleEntity(character.parameters, *session);
    EventRuntimeResult jobPacket;
    jobPacket.clientSends.push_back(*currentJobPacket);
    jobPacket.clientSends.push_back(std::move(*layoutPacket));
    jobPacket.clientSends.insert(jobPacket.clientSends.end(),
                                 std::make_move_iterator(hotbarSends.begin()),
                                 std::make_move_iterator(hotbarSends.end()));
    if (!AppendPlayerStatProperties(jobPacket.clientSends, character.id))
    {
        jobPacket.error = EventRuntimeError::PacketBuildFailed;
    }
    if (!jobPacket.Succeeded())
    {
        SetLuaActionFailure(result, status, "PlayerChangeJob");
        return false;
    }
    for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(*session))
    {
        const MapSession* peer = sessions_.GetSession(peerSessionId);
        if (peer == nullptr ||
            std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), character.id) ==
                peer->knownPlayerActorIds.end())
        {
            continue;
        }
        AppendPendingSessionSends(peerSessionId, { *currentJobPacket });
    }
    for (protocol::SubPacket& packet : jobPacket.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    RemoveClassChangeStatuses(*session, result.clientSends);
    PlayJobChangeEffect(*session, nextJob, result.clientSends);
    // Job gates offer eligibility like class does; re-derive markers.
    session->pendingActorSpawnHookRefresh = true;
    session->pendingQuestEnpcRefresh      = true;
    return AppendClassChangedGameMessage(
        *this,
        result,
        status,
        character.id,
        nextJob != kNoClassId ? nextJob : character.parameters.mainSkill);
}

bool MapRuntime::ApplyLuaPlayerSetBonusPointAllocation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() ||
        !levelGrowth_.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }

    if (session->tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }
    CharacterCore& character    = *session->character;
    const ClassId  bonusClassId = ClassIdFromValue(action.bonusPointClassId);
    if (bonusClassId != character.parameters.mainSkill)
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }

    const std::optional<std::uint16_t> level =
        character.classLevels.GetLevelForClassId(bonusClassId);
    const std::optional<CharacterBonusPolicy> policy = level.has_value()
                                                           ? GetCharacterBonusPolicy(
                                                                 *levelGrowth_,
                                                                 bonusClassId,
                                                                 static_cast<std::int16_t>(*level))
                                                           : std::nullopt;
    if (!policy.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }

    const CharacterAttributeAllocation allocation{
        action.bonusPointStrength,
        action.bonusPointVitality,
        action.bonusPointDexterity,
        action.bonusPointIntelligence,
        action.bonusPointMind,
        action.bonusPointPiety
    };
    const CharacterAttributeAllocation& current = character.attributeAllocation;
    const bool                          spendOnly =
        allocation.strength >= current.strength &&
        allocation.vitality >= current.vitality &&
        allocation.dexterity >= current.dexterity &&
        allocation.intelligence >= current.intelligence &&
        allocation.mind >= current.mind &&
        allocation.piety >= current.piety;
    const std::array<std::uint32_t, 6> values = {
        allocation.strength,
        allocation.vitality,
        allocation.dexterity,
        allocation.intelligence,
        allocation.mind,
        allocation.piety
    };
    const bool withinCap = std::ranges::all_of(
        values,
        [&](const std::uint32_t value)
        {
            return value <= static_cast<std::uint32_t>(policy->cap);
        });
    const std::uint64_t spent = std::accumulate(
        values.begin(), values.end(), std::uint64_t{ 0 });
    if (!spendOnly || !withinCap ||
        spent > static_cast<std::uint64_t>(policy->budget))
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }

    CharacterCore nextCharacter       = character;
    nextCharacter.attributeAllocation = allocation;
    if (!RecalculateCharacterStats(nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }
    const CharacterSaveResult saved = SaveCharacterAttributeAllocation(
        character.id,
        bonusClassId,
        allocation);
    if (!saved.Succeeded())
    {
        result.characterRepositoryError = saved.error;
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }

    character.attributeAllocation      = allocation;
    character.parameters               = nextCharacter.parameters;
    character.battleTemp               = nextCharacter.battleTemp;
    character.foodBonuses              = nextCharacter.foodBonuses;
    character.attributeMedicineBonuses = nextCharacter.attributeMedicineBonuses;
    CopyPlayerParametersToBattleEntity(character.parameters, *session);
    if (!AppendPlayerStatProperties(result.clientSends, character.id))
    {
        SetLuaActionFailure(result, status, "PlayerSetBonusPointAllocation");
        return false;
    }
    return true;
}

// The client selects the reset and shows the item as its price. The debit and
// the zeroed current class are inferred server behavior.
// xivl-client-scripts:docs/npc-shop-transaction-contract.md#guild-shop-menu
// xivl-captures:studies/gamerescape-tables/derived/materia-notes.md#what-else-is-in-the-file
bool MapRuntime::ApplyLuaPlayerResetBonusPointAllocation(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "PlayerResetBonusPointAllocation");
        return false;
    }
    const ClassId                      classId = session->character->parameters.mainSkill;
    const std::optional<std::uint16_t> level   = session->character->classLevels.GetLevelForClassId(classId);
    if (!levelGrowth_.has_value() || !level.has_value() ||
        !GetCharacterBonusPolicy(*levelGrowth_, classId, static_cast<std::int16_t>(*level)).has_value() ||
        session->character->attributeAllocation.AllZero() ||
        session->tonicMedicineRaisePending || !AirshipInventoryReady(*session))
    {
        return true;
    }

    InventoryOperation hymn;
    hymn.kind      = InventoryOperationKind::RemoveItem;
    hymn.packageId = kCharacterItemPackageNormal;
    hymn.itemId    = static_cast<std::uint32_t>(bahamut::Item::TheKeepersHymn);
    hymn.quantity  = 1;
    hymn.quality   = 1;

    CharacterCore            next = *session->character;
    InventoryOperationResult debit =
        ApplyInventoryOperations(next, next.id, std::span<const InventoryOperation>(&hymn, 1));
    // A removal the package cannot cover succeeds without a change.
    if (!debit.Succeeded() || !debit.Changed() ||
        (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(next)))
    {
        return true;
    }
    next.attributeAllocation = {};
    if (!RecalculateCharacterStats(next))
    {
        SetLuaActionFailure(result, status, "PlayerResetBonusPointAllocation");
        return false;
    }

    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        next.id,
        [&]()
        {
            CharacterSaveResult written = WriteItemChangesInCurrentTransaction(next.id, debit.stateChanges);
            return written.Succeeded() ? SaveCharacterAttributeAllocation(next.id, classId, {}) : written;
        });
    session = owner.Find(sessions_);
    if (session == nullptr || saved.outcome != InventorySaveResult::Saved)
    {
        if (session != nullptr && saved.outcome == InventorySaveResult::Unknown)
        {
            RequireInventoryReload(*session, next);
        }
        result.characterRepositoryError = saved.save.error == CharacterRepositoryError::None
                                              ? CharacterRepositoryError::TransactionFailed
                                              : saved.save.error;
        SetLuaActionFailure(result, status, "PlayerResetBonusPointAllocation");
        return false;
    }

    CharacterCore& character = *session->character;
    ApplyAirshipInventory(character, next, 0);
    character.attributeAllocation      = {};
    character.parameters               = next.parameters;
    character.battleTemp               = next.battleTemp;
    character.foodBonuses              = std::move(next.foodBonuses);
    character.attributeMedicineBonuses = std::move(next.attributeMedicineBonuses);
    CopyPlayerParametersToBattleEntity(character.parameters, *session);
    result.clientSends.insert(result.clientSends.end(),
                              std::make_move_iterator(debit.clientSends.begin()),
                              std::make_move_iterator(debit.clientSends.end()));
    if (!AppendPlayerStatProperties(result.clientSends, character.id))
    {
        SetLuaActionFailure(result, status, "PlayerResetBonusPointAllocation");
        return false;
    }
    return true;
}

std::vector<std::uint32_t> MapRuntime::LearnedCommandIds(const CharacterCore& character) const
{
    // Rewarded commands carry no class level, so the persisted set seeds the
    // derivation rather than being recomputed from it.
    std::vector<std::uint32_t> learned = character.acquiredCommands;
    for (std::uint32_t classId = 1; classId <= static_cast<std::uint8_t>(ClassId::Fsh); ++classId)
    {
        const ClassId                      classIdByte = ClassIdFromValue(classId);
        const std::optional<std::uint16_t> level =
            character.classLevels.GetLevelForClassId(classIdByte);
        if (!level.has_value() || *level == 0)
        {
            continue;
        }

        for (const std::uint32_t commandId : CommandsUnlockedThrough(classIdByte, *level))
        {
            if (FindJobAction(commandId) == nullptr &&
                std::find(learned.begin(), learned.end(), commandId) == learned.end())
            {
                learned.push_back(commandId);
            }
        }
    }

    return learned;
}

bool MapRuntime::ApplyLuaPlayerAbilityPlacement(
    MapRuntimeResult&          result,
    MapSession&                session,
    ClassId                    classId,
    const std::uint16_t        widgetSlot,
    const std::uint32_t        commandId,
    const bool                 automatic,
    const MapLuaRuntimeStatus* status)
{
    EventRuntimeResult     actionResult;
    const std::string_view actionName = automatic ? "PlayerLevelUpEquip" : "PlayerEquipAbility";

    const auto appendActionResult = [&](EventRuntimeResult pending) -> bool
    {
        if (status != nullptr)
        {
            return AppendLuaActionResult(result, *status, std::move(pending), actionName);
        }
        if (!pending.Succeeded())
        {
            result.error                    = MapRuntimeError::LuaRuntimeFailed;
            result.characterRepositoryError = pending.characterRepositoryError;
        }
        return false;
    };

    if (classId == kNoClassId ||
        widgetSlot > kHotbarSlotCount || (commandId == 0 && widgetSlot == 0) ||
        commandId > std::numeric_limits<std::uint16_t>::max())
    {
        actionResult.error = EventRuntimeError::InvalidArgument;
        return appendActionResult(std::move(actionResult));
    }

    CharacterCore&               character      = *session.character;
    const AdditionalActionLayout previousLayout = PrepareAdditionalActionLayout(character, commandAcquisition_);
    // The hotbar save commits, and an after-COMMIT callback may end the session;
    // session and character are used after it only while this still holds.
    // Callers may pass a copy, so the registration is matched, not the address.
    const auto sessionSurvivedSave = [this, sessionId = session.sessionId, generation = session.registrationGeneration, status, &result]()
    {
        const MapSession* live = sessions_.GetSession(sessionId);
        if (live != nullptr && live->registrationGeneration == generation && live->character.has_value())
        {
            return true;
        }
        if (status != nullptr)
        {
            SetLuaActionFailure(result, *status, "PlayerEquipAbility session replaced");
        }
        return false;
    };
    const bool commandInHotbar = std::any_of(
        character.hotbar.entries.begin(),
        character.hotbar.entries.end(),
        [commandId](const CharacterHotbarEntry& entry)
        {
            return entry.commandId == commandId;
        });
    if (commandId != 0 &&
        (IsUnknownAcquirableCommand(commandId) || !commandAcquisition_.IsRegistered(commandId)))
    {
        return appendActionResult(
            SendGameMessageWithActor(
                session.sessionId,
                kWorldMasterActorId,
                character.id,
                kWorldMasterActorId,
                kActionNotYetAcquiredTextId,
                protocol::map::kMessageTypeSystem));
    }
    if (commandId != 0 && !automatic && !commandAcquisition_.IsCataloged(commandId))
    {
        // Routable but uncataloged: the starter script-routing table covers
        // this id, but no catalog row (DB init or explicit seam) backs
        // it, so a Lua-driven placement cannot acquire it onto the hotbar.
        // Automatic level-up placements skip this proof: they source from the
        // unlock catalog itself, so membership is established by
        // construction.
        return appendActionResult(
            SendGameMessageWithActor(
                session.sessionId,
                kWorldMasterActorId,
                character.id,
                kWorldMasterActorId,
                kActionNotYetAcquiredTextId,
                protocol::map::kMessageTypeSystem));
    }

    const ClassId activeClassId =
        character.parameters.mainSkill != kNoClassId ? character.parameters.mainSkill : character.hotbar.classId;
    const auto isClassOrJobAction = [&](std::uint32_t id)
    {
        const auto requirement = commandAcquisition_.availabilityIndex.RequirementFor(id);
        return requirement.has_value() &&
               (requirement->classId == activeClassId ||
                (character.currentJob != kNoClassId && requirement->classId == character.currentJob));
    };
    const auto refuseClassActionRemoval = [&]()
    {
        return appendActionResult(
            SendGameMessageWithActor(
                session.sessionId,
                kWorldMasterActorId,
                character.id,
                kWorldMasterActorId,
                kClassActionCannotRemoveTextId,
                protocol::map::kMessageTypeSystem));
    };
    if (commandId != 0)
    {
        if (!IsActionAcquired(character, commandAcquisition_, commandId) ||
            !IsActionSourceCompatible(character, commandAcquisition_, commandId))
        {
            return appendActionResult(
                SendGameMessageWithActor(
                    session.sessionId,
                    kWorldMasterActorId,
                    character.id,
                    kWorldMasterActorId,
                    kActionNotYetAcquiredTextId,
                    protocol::map::kMessageTypeSystem));
        }
    }

    std::uint16_t normalizedSlot = 0;
    if (commandId == 0)
    {
        normalizedSlot = static_cast<std::uint16_t>(widgetSlot - 1U);
    }
    else if (widgetSlot == 0)
    {
        if (commandInHotbar)
        {
            if (automatic)
            {
                static_cast<void>(AppendCommandAcquiredUpdates(
                    result.clientSends,
                    character.id,
                    std::span<const std::uint32_t>(&commandId, 1)));
                ShowWarningFmt(
                    "level-up: command {} already on hotbar for character {} class {}",
                    commandId,
                    character.id,
                    ClassIdValue(classId));
                return true;
            }
            return appendActionResult(
                SendGameMessageWithActor(
                    session.sessionId,
                    kWorldMasterActorId,
                    character.id,
                    kWorldMasterActorId,
                    kActionAlreadySetTextId,
                    protocol::map::kMessageTypeSystem));
        }

        const std::optional<std::uint16_t> firstOpen = FirstFreeHotbarSlot(character.hotbar);
        if (!firstOpen.has_value())
        {
            if (automatic)
            {
                static_cast<void>(AppendCommandAcquiredUpdates(
                    result.clientSends,
                    character.id,
                    std::span<const std::uint32_t>(&commandId, 1)));
                ShowWarningFmt(
                    "level-up: hotbar full for character {} class {} -- learn only, no equip of command {}",
                    character.id,
                    ClassIdValue(classId),
                    commandId);
                return true;
            }
            return appendActionResult(
                SendGameMessageWithActor(
                    session.sessionId,
                    kWorldMasterActorId,
                    character.id,
                    kWorldMasterActorId,
                    kActionBarFullTextId,
                    protocol::map::kMessageTypeSystem));
        }
        normalizedSlot = *firstOpen;
    }
    else
    {
        normalizedSlot = static_cast<std::uint16_t>(widgetSlot - 1U);
    }

    CharacterHotbar copy = character.hotbar;
    copy.classId         = classId;
    std::vector<CharacterHotbarChange> operations;
    operations.reserve(2);

    AdditionalActionLayout candidateLayout;
    const auto             prepareLayoutProjection = [&](const CharacterHotbar&            target,
                                                         std::vector<protocol::SubPacket>& projected)
    {
        CharacterCore next = character;
        next.hotbar        = target;
        const auto layout  = PrepareAdditionalActionLayout(next, commandAcquisition_);
        if (!layout.WithinCapacity() && layout.count > previousLayout.count)
        {
            return false;
        }
        for (const CharacterHotbarChange& operation : operations)
        {
            if (operation.commandId != 0U &&
                (!IsActionAcquired(next, commandAcquisition_, operation.commandId) ||
                 !IsActionSourceCompatible(next, commandAcquisition_, operation.commandId)))
            {
                return false;
            }
        }
        candidateLayout = layout;
        if (layout.count != previousLayout.count || layout.capacity != previousLayout.capacity)
        {
            const auto values = AdditionalActionProperties(layout);
            auto       packet = protocol::map::BuildSetActorPropertyValuesPacket(
                character.id, "charaWork/command", values);
            if (!packet.has_value())
            {
                return false;
            }
            projected.push_back(std::move(*packet));
        }
        return true;
    };

    if (commandId == 0)
    {
        const auto entry = std::find_if(
            copy.entries.begin(),
            copy.entries.end(),
            [normalizedSlot](const CharacterHotbarEntry& value)
            {
                return value.hotbarSlot == normalizedSlot;
            });
        if (entry == copy.entries.end())
        {
            return appendActionResult(
                SendGameMessageWithActor(
                    session.sessionId,
                    kWorldMasterActorId,
                    character.id,
                    kWorldMasterActorId,
                    kActionSlotEmptyTextId,
                    protocol::map::kMessageTypeSystem));
        }

        const std::uint32_t removedCommandId = entry->commandId;
        // Current-class/job icons have no add binding in the retail widget;
        // these automatically equipped actions may move but must remain slotted.
        // xivl-client-scripts:docs/action-bar-placement.md:3-24
        if (isClassOrJobAction(removedCommandId))
        {
            return refuseClassActionRemoval();
        }
        copy.entries.erase(entry);
        operations.push_back({ classId, normalizedSlot, 0, 0 });

        std::vector<protocol::SubPacket> projected;
        if (!AppendHotbarSlotUpdate(
                projected,
                character.id,
                copy.commandBorder,
                normalizedSlot,
                0,
                0,
                0,
                false))
        {
            SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
            return false;
        }

        if (!prepareLayoutProjection(copy, projected))
        {
            actionResult.error = EventRuntimeError::PacketBuildFailed;
            return appendActionResult(std::move(actionResult));
        }
        CharacterSaveResult saved = SaveCharacterHotbarBatch(
            character.id,
            std::span<const CharacterHotbarChange>(operations));
        if (!sessionSurvivedSave())
        {
            return false;
        }
        if (!saved.Succeeded())
        {
            actionResult.error                    = EventRuntimeError::CharacterRepositoryFailed;
            actionResult.characterRepositoryError = saved.error;
            return appendActionResult(std::move(actionResult));
        }

        character.hotbar = std::move(copy);
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(projected.begin()),
            std::make_move_iterator(projected.end()));
        const std::optional<std::vector<std::uint8_t>> ackParams = EncodeTwoNumberLuaParams(
            static_cast<std::uint32_t>(normalizedSlot) + 1U,
            removedCommandId);
        if (!ackParams.has_value())
        {
            SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
            return false;
        }
        if (!AppendLuaActionResult(
                result,
                *status,
                SendGameMessageWithActor(
                    session.sessionId,
                    kWorldMasterActorId,
                    character.id,
                    kWorldMasterActorId,
                    kActionRemoveTextId,
                    protocol::map::kMessageTypeSystem,
                    *ackParams),
                "PlayerEquipAbility"))
        {
            return false;
        }
        if (!AppendEquipAbilityAcknowledgement(result.clientSends, character.id))
        {
            SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
            return false;
        }
        return true;
    }

    auto movedFrom = std::find_if(
        copy.entries.begin(),
        copy.entries.end(),
        [commandId, normalizedSlot](const CharacterHotbarEntry& value)
        {
            return value.commandId == commandId && value.hotbarSlot != normalizedSlot;
        });
    const auto occupant = std::find_if(
        copy.entries.begin(),
        copy.entries.end(),
        [normalizedSlot](const CharacterHotbarEntry& value)
        {
            return value.hotbarSlot == normalizedSlot;
        });

    if (movedFrom == copy.entries.end() && occupant != copy.entries.end() &&
        occupant->commandId != commandId && isClassOrJobAction(occupant->commandId))
    {
        return refuseClassActionRemoval();
    }

    if (movedFrom != copy.entries.end() && occupant != copy.entries.end() &&
        !commandAcquisition_.IsCataloged(occupant->commandId))
    {
        // A swap target needs catalog metadata behind it, not just script
        // routing: an uncataloged occupant was never legitimately placed.
        return appendActionResult(
            SendGameMessageWithActor(
                session.sessionId,
                kWorldMasterActorId,
                character.id,
                kWorldMasterActorId,
                kActionNotYetAcquiredTextId,
                protocol::map::kMessageTypeSystem));
    }

    if (movedFrom != copy.entries.end())
    {
        const std::uint16_t        vacatedSlot = movedFrom->hotbarSlot;
        const CharacterHotbarEntry movedEntry  = *movedFrom;
        if (occupant == copy.entries.end())
        {
            operations.push_back({ classId, vacatedSlot, 0, 0 });
            operations.push_back({ classId, normalizedSlot, commandId, movedEntry.recastTime });
            movedFrom->hotbarSlot = normalizedSlot;
        }
        else
        {
            const CharacterHotbarEntry occupantEntry = *occupant;
            operations.push_back({ classId, vacatedSlot, occupantEntry.commandId, occupantEntry.recastTime });
            operations.push_back({ classId, normalizedSlot, commandId, movedEntry.recastTime });
            occupant->hotbarSlot  = vacatedSlot;
            movedFrom->hotbarSlot = normalizedSlot;
        }
    }
    else if (occupant != copy.entries.end() && occupant->commandId == commandId)
    {
        // Re-dropping an action onto its current slot must not restart its
        // cooldown. Persist and project the existing entry unchanged.
        operations.push_back(
            { classId, normalizedSlot, occupant->commandId, occupant->recastTime });
    }
    else
    {
        const std::optional<CommandRecast> spec = commandAcquisition_.Lookup(commandId);
        // Preserve the established caller distinction until retail evidence
        // resolves registered zero-recast commands: level-up placement keeps
        // zero, while manual placement retains its five-second fallback.
        const std::uint32_t maxRecastSeconds =
            automatic || spec->recastSeconds != 0U
                ? spec->recastSeconds
                : kEquipAbilityDefaultRecastSeconds;
        const std::uint32_t        recastEnd = static_cast<std::uint32_t>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(CurrentSecondsUtc()) + maxRecastSeconds,
            std::numeric_limits<std::uint32_t>::max()));
        const CharacterHotbarEntry replacement{
            normalizedSlot,
            commandId,
            recastEnd,
            static_cast<std::uint16_t>(std::min<std::uint32_t>(
                maxRecastSeconds,
                std::numeric_limits<std::uint16_t>::max()))
        };
        if (occupant == copy.entries.end())
        {
            copy.entries.push_back(replacement);
        }
        else
        {
            *occupant = replacement;
        }
        operations.push_back({ classId, normalizedSlot, commandId, recastEnd });
    }

    std::vector<protocol::SubPacket> projected;
    if (!prepareLayoutProjection(copy, projected))
    {
        return appendActionResult(SendGameMessageWithActor(
            session.sessionId, kWorldMasterActorId, character.id, kWorldMasterActorId, kActionBarFullTextId, protocol::map::kMessageTypeSystem));
    }
    std::vector<protocol::SubPacket> layoutProjection = std::move(projected);
    for (const CharacterHotbarChange& operation : operations)
    {
        const std::uint16_t                changedSlot   = operation.hotbarSlot;
        const CharacterHotbarEntry*        entry         = FindHotbarEntry(copy, changedSlot);
        const std::uint32_t                packedCommand = entry == nullptr ? 0U : entry->PackedCommand();
        const std::uint32_t                recastTime    = entry == nullptr ? 0U : entry->recastTime;
        const std::uint16_t                maxRecast     = entry == nullptr ? 0U : entry->maxRecastSeconds;
        const std::optional<std::uint16_t> acquiredIndex =
            entry == nullptr ? std::nullopt : CommandAcquiredIndex(entry->commandId);
        if (!AppendHotbarSlotUpdate(
                projected,
                character.id,
                copy.commandBorder,
                changedSlot,
                packedCommand,
                maxRecast,
                recastTime,
                candidateLayout.compatibility[changedSlot] != 0U,
                acquiredIndex))
        {
            if (status != nullptr)
            {
                SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
            }
            return false;
        }
    }

    projected.insert(projected.end(), std::make_move_iterator(layoutProjection.begin()), std::make_move_iterator(layoutProjection.end()));
    const CharacterSaveResult saved = SaveCharacterHotbarBatch(
        character.id,
        std::span<const CharacterHotbarChange>(operations));
    if (!sessionSurvivedSave())
    {
        return false;
    }
    if (!saved.Succeeded())
    {
        if (automatic)
        {
            static_cast<void>(AppendCommandAcquiredUpdates(
                result.clientSends,
                character.id,
                std::span<const std::uint32_t>(&commandId, 1)));
            ShowWarningFmt(
                "level-up: equip persist failed for character {} command {}",
                character.id,
                commandId);
            return true;
        }
        actionResult.error                    = EventRuntimeError::CharacterRepositoryFailed;
        actionResult.characterRepositoryError = saved.error;
        return appendActionResult(std::move(actionResult));
    }

    character.hotbar = std::move(copy);
    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(projected.begin()),
        std::make_move_iterator(projected.end()));
    if (automatic)
    {
        return true;
    }

    const std::optional<std::vector<std::uint8_t>> ackParams = EncodeTwoNumberLuaParams(
        static_cast<std::uint32_t>(normalizedSlot) + 1U,
        commandId);
    if (!ackParams.has_value())
    {
        SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
        return false;
    }
    if (!AppendLuaActionResult(
            result,
            *status,
            SendGameMessageWithActor(
                session.sessionId,
                kWorldMasterActorId,
                character.id,
                kWorldMasterActorId,
                kActionSetTextId,
                protocol::map::kMessageTypeSystem,
                *ackParams),
            "PlayerEquipAbility"))
    {
        return false;
    }
    if (!AppendEquipAbilityAcknowledgement(result.clientSends, character.id))
    {
        SetLuaActionFailure(result, *status, "failed to apply Lua runtime action PlayerEquipAbility");
        return false;
    }
    return true;
}

bool MapRuntime::EquipUnlockedCommandsAtLevel(
    MapRuntimeResult& result,
    MapSession&       session,
    ClassId           classId,
    std::uint16_t     atLevel)
{
    if (!session.character.has_value())
    {
        return true;
    }
    const std::uint32_t sessionId  = session.sessionId;
    const std::uint64_t generation = session.registrationGeneration;
    for (const std::uint32_t commandId : CommandsUnlockedAt(classId, atLevel))
    {
        static_cast<void>(ApplyLuaPlayerAbilityPlacement(
            result,
            session,
            classId,
            0,
            commandId,
            true,
            nullptr));
        const MapSession* live = sessions_.GetSession(sessionId);
        if (live == nullptr || live->registrationGeneration != generation || !live->character.has_value())
        {
            return false;
        }
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerEquipAbility(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || status.characterId == 0)
    {
        EventRuntimeResult actionResult;
        actionResult.error = session == nullptr ? EventRuntimeError::MissingSession
                                                : EventRuntimeError::MissingCharacter;
        return AppendLuaActionResult(result, status, std::move(actionResult), "PlayerEquipAbility");
    }

    CharacterCore& character = *session->character;
    const ClassId  activeClassId =
        character.parameters.mainSkill != kNoClassId ? character.parameters.mainSkill : character.hotbar.classId;

    return ApplyLuaPlayerAbilityPlacement(
        result,
        *session,
        activeClassId,
        action.abilityWidgetSlot,
        action.abilityCommandId,
        false,
        &status);
}

bool MapRuntime::ApplyLuaPlayerAddExp(
    MapRuntimeResult&                         result,
    const MapLuaRuntimeStatus&                status,
    const MapLuaRuntimeAction&                action,
    const std::span<const InventoryOperation> inventoryOperations,
    InventorySaveResult*                      outcome)
{
    // An award is new progress, so a settlement never lifts its ownership check.
    const SuspendCharacterSessionOwnership enforced(false);
    if (outerGenericVars_)
    {
        SetLuaActionFailure(result, status, "native experience transaction refused inside owning Warp");
        return false;
    }
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    std::vector<protocol::SubPacket> inventorySends;
    const auto                       firstSend  = result.clientSends.size();
    InventorySaveResult              resultCode = InventorySaveResult::NotSaved;
    bool                             applied    = false;
    if (inventoryOperations.empty() && outcome == nullptr)
    {
        applied = ApplyPlayerExperience(result, status, action, *session);
    }
    else
    {
        const std::uint32_t         characterId = session->character->id;
        const ExperienceItemOutcome items{
            .operations = inventoryOperations,
            .save       = [characterId](std::span<const ItemChange> changes, const CharacterExperienceProgress& progress)
            {
                return RunCharacterTransaction(characterId, [&]()
                                               {
                                                   return WriteItemChangesWithExperienceInCurrentTransaction(characterId, changes, progress);
                                               });
            }
        };
        applied = ApplyPlayerExperienceWithItems(result, status, action, *session, items, inventorySends, resultCode);
    }
    if (outcome != nullptr)
    {
        *outcome = resultCode;
    }
    if (resultCode == InventorySaveResult::Unknown)
    {
        // Inventory and EXP need the same fenced reload used by synthesis outcomes.
        Inventory().RequireInventoryReloadForLiveEvent(*session);
    }
    result.clientSends.insert(result.clientSends.begin() + static_cast<std::ptrdiff_t>(firstSend),
                              std::make_move_iterator(inventorySends.begin()),
                              std::make_move_iterator(inventorySends.end()));
    return applied;
}

namespace
{

// The failure text for a pending award that cannot proceed; null when it can.
const char* experienceRefusalMessage(const PlayerExperienceError error)
{
    switch (error)
    {
        case PlayerExperienceError::ClassExperienceUnavailable:
            return "failed to apply Lua runtime action PlayerAddExp: class experience unavailable";
        case PlayerExperienceError::InvalidClassExperience:
            return "failed to apply Lua runtime action PlayerAddExp: invalid class experience";
        case PlayerExperienceError::LevelGrowthUnavailable:
            return "failed to apply Lua runtime action PlayerAddExp: level growth unavailable";
        case PlayerExperienceError::Overflow:
            return "guildleve reward experience overflow";
        case PlayerExperienceError::None:
            break;
    }
    return nullptr;
}

bool classExperienceRefused(const PlayerExperienceError error)
{
    return error == PlayerExperienceError::ClassExperienceUnavailable ||
           error == PlayerExperienceError::InvalidClassExperience;
}

// The shared refusals before any EXP award. gatherRoute lets the gather
// outcome's own pending action through.
bool playerExperienceGatesOpen(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapSession&          session,
    const bool                 gatherRoute)
{
    // A trust has no saved class rows to advance.
    if (session.isClientless)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    if (session.tonicMedicineRaisePending)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    if (session.guildleveGatherSaving || (session.pendingGuildleveGatherAction && !gatherRoute))
    {
        SetLuaActionFailure(result, status, "fieldcraftGuildleveReconciliationRequired");
        return false;
    }
    if (session.craftingFacilityReloadPending)
    {
        SetLuaActionFailure(result, status, "craftingFacilityReloadRequired");
        return false;
    }
    if (session.synthesisReloadPending || session.guildleveRewardReloadPending)
    {
        SetLuaActionFailure(result, status, session.guildleveRewardReloadPending ? "guildleveRewardReloadRequired" : "synthesisReloadRequired");
        return false;
    }
    if (session.questOutcomeReload || session.questOutcomeSaving)
    {
        SetLuaActionFailure(result, status, "questOutcomeReloadRequired");
        return false;
    }
    // An unknown inventory write may already have saved class EXP, so a
    // stale award would overwrite it until the fenced resync applies the rows.
    if (session.airshipInventoryStatus != AirshipInventoryStatus::Current)
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    return true;
}

} // namespace

bool MapRuntime::ApplyPlayerExperience(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action,
    MapSession&                ownerSession)
{
    MapSession* session = &ownerSession;
    if (!playerExperienceGatesOpen(result, status, *session, false))
    {
        return false;
    }
    if (action.expAmount == 0)
    {
        return true;
    }

    PendingPlayerExperience     award;
    const PlayerExperienceError prepareError = PreparePlayerExperience(
        *session->character, action.expAmount, levelGrowth_ ? &*levelGrowth_ : nullptr, false, award, action.restedActivity);
    if (classExperienceRefused(prepareError))
    {
        return true;
    }
    if (const char* refusal = experienceRefusalMessage(prepareError))
    {
        SetLuaActionFailure(result, status, refusal);
        return false;
    }
    std::optional<CharacterCore> nextCharacter;
    award.reward = action.expReward;
    if (!PrepareLeveledCharacter(*session->character, award, nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerAddExp equipment parameters");
        return false;
    }
    const CharacterSaveResult saveResult = SaveExperienceProgressBatch(std::span{ &award.progress, std::size_t{ 1 } });
    if (!saveResult.Succeeded())
    {
        result.characterRepositoryError = saveResult.error;
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    return PublishPlayerExperience(result, status, *session, award, nextCharacter);
}

bool MapRuntime::ApplyPlayerExperienceWithItems(
    MapRuntimeResult&                 result,
    const MapLuaRuntimeStatus&        status,
    const MapLuaRuntimeAction&        action,
    MapSession&                       ownerSession,
    const ExperienceItemOutcome&      outcome,
    std::vector<protocol::SubPacket>& inventoryClientSends,
    InventorySaveResult&              resultCode)
{
    MapSession* session = &ownerSession;
    resultCode          = InventorySaveResult::NotSaved;
    if (!playerExperienceGatesOpen(result, status, *session, outcome.replayed != nullptr))
    {
        return false;
    }
    if (!outcome.operations.empty() && !AirshipInventoryReady(*session))
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    if (action.expAmount == 0 && !outcome.guildleveReward)
    {
        if (outcome.operations.empty())
        {
            return true;
        }
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerAddExp: missing experience");
        return false;
    }

    PendingPlayerExperience     award;
    const PlayerExperienceError prepareError = PreparePlayerExperience(
        *session->character, action.expAmount, levelGrowth_ ? &*levelGrowth_ : nullptr, outcome.guildleveReward, award, action.restedActivity);
    if (classExperienceRefused(prepareError) && outcome.operations.empty())
    {
        return true;
    }
    if (const char* refusal = experienceRefusalMessage(prepareError))
    {
        SetLuaActionFailure(result, status, refusal);
        return false;
    }
    std::optional<CharacterCore> nextCharacter;
    award.reward = action.expReward;
    if (!PrepareLeveledCharacter(*session->character, award, nextCharacter))
    {
        SetLuaActionFailure(result, status, "PlayerAddExp equipment parameters");
        return false;
    }

    // The live character stays unchanged until the save is confirmed.
    CharacterCore            pending     = *session->character;
    InventoryOperationResult transaction = outcome.crafting
                                               ? ApplyCraftInventoryOperations(pending, pending.id, outcome.operations)
                                               : ApplyInventoryOperations(pending, pending.id, outcome.operations);
    if (!transaction.Succeeded())
    {
        SetLuaActionFailure(
            result,
            status,
            outcome.crafting ? CraftInventoryOperationErrorCode(transaction.error) : "failed to apply Lua runtime action PlayerAddExp inventory");
        return false;
    }
    bool wearSaved = std::ranges::any_of(outcome.operations, [](const InventoryOperation& operation)
                                         {
                                             return operation.kind == InventoryOperationKind::UpdateItemWear;
                                         });
    if (outcome.crafting)
    {
        const auto changesBefore = transaction.stateChanges.size();
        const auto wearError     = runtime_detail::AppendActivityGearWear(*luaRuntime_, *session, pending, transaction);
        if (wearError != InventoryOperationError::None)
        {
            SetLuaActionFailure(result, status, CraftInventoryOperationErrorCode(wearError));
            return false;
        }
        wearSaved = wearSaved || transaction.stateChanges.size() > changesBefore;
    }
    if (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(pending))
    {
        SetLuaActionFailure(result, status, "PlayerAddExp inventory conflicts with synthesis");
        return false;
    }
    inventoryClientSends = std::move(transaction.clientSends);

    const CharacterTransactionResult saved = outcome.save(transaction.stateChanges, award.progress);
    resultCode                             = saved.outcome;
    if (!saved.save.Succeeded())
    {
        inventoryClientSends.clear();
        if (saved.outcome == InventorySaveResult::Unknown)
        {
            session->character->nextGeneratedServerItemIdFloor = std::max(
                session->character->nextGeneratedServerItemIdFloor, pending.nextGeneratedServerItemIdFloor);
        }
        result.characterRepositoryError = saved.save.error;
        SetLuaActionFailure(
            result,
            status,
            outcome.crafting ? "persistenceFailed" : "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    if (outcome.replayed && *outcome.replayed)
    {
        inventoryClientSends.clear();
        return true;
    }

    ApplyAirshipInventory(*session->character, pending, 0);
    if (wearSaved)
    {
        // Activity wear may have broken equipped gear; project from the worn inventory.
        if (award.leveledUp)
        {
            std::optional<CharacterCore> worn;
            if (PrepareLeveledCharacter(*session->character, award, worn))
            {
                nextCharacter = std::move(worn);
            }
        }
        else if (RecalculatePlayerStats(*session))
        {
            static_cast<void>(AppendPlayerStatProperties(inventoryClientSends, *session));
        }
    }
    return PublishPlayerExperience(result, status, *session, award, nextCharacter);
}

CharacterSaveResult MapRuntime::SaveGuildleveCompletion(
    const std::uint32_t               sessionId,
    CharacterRegionalGuildleve&       journal,
    MapRuntimeResult&                 recovery,
    std::vector<protocol::SubPacket>& experienceSends)
{
    // An award is new progress, so a settlement never lifts its ownership check.
    const SuspendCharacterSessionOwnership enforced(false);
    MapSession*                            session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character)
    {
        return { CharacterRepositoryError::NotFound, {}, 0 };
    }
    const auto generation  = session->registrationGeneration;
    const auto characterId = session->character->id;
    if (auto& held = session->guildleveExpClass; held.guildleveId != journal.guildleveId || held.attemptCount != journal.attemptCount)
    {
        held = { journal.guildleveId, journal.attemptCount, session->character->parameters.mainSkill };
    }
    const ClassId classId = session->guildleveExpClass.classId;
    const auto    reload  = [&]
    {
        if (MapSession* live = sessions_.GetSession(sessionId); live && live->registrationGeneration == generation)
        {
            live->guildleveRewardReloadPending = true;
            static_cast<void>(RecoverGuildleveReward(recovery, sessionId));
        }
    };
    // Rows that still differ after a reload leave the EXP to the claim.
    for (int attempt = 0;; ++attempt)
    {
        session = sessions_.GetSession(sessionId);
        if (session != nullptr && session->registrationGeneration == generation && session->guildleveRewardReloadPending)
        {
            static_cast<void>(RecoverGuildleveReward(recovery, sessionId));
            session = sessions_.GetSession(sessionId);
        }
        if (session == nullptr || session->registrationGeneration != generation || !session->character)
        {
            return { CharacterRepositoryError::NotFound, {}, 0 };
        }
        PendingPlayerExperience      award;
        std::optional<CharacterCore> nextCharacter;
        MapRuntimeResult             refused;
        const MapLuaRuntimeStatus    status{ .sessionId = sessionId, .sessionGeneration = generation, .characterId = characterId };
        bool                         pays = attempt < 2 && !outerGenericVars_ && journal.rewardExp != 0 && playerExperienceGatesOpen(refused, status, *session, false);
        if (pays)
        {
            CharacterCore earner        = *session->character;
            earner.parameters.mainSkill = classId;
            pays                        = PreparePlayerExperience(earner, journal.rewardExp, levelGrowth_ ? &*levelGrowth_ : nullptr, true, award) == PlayerExperienceError::None &&
                                          PrepareLeveledCharacter(*session->character, award, nextCharacter);
            award.reward                = true;
        }
        bool       stale    = false;
        bool       replayed = false;
        const auto saved    = SaveRegionalGuildleveCompletion(
            characterId, journal, pays ? &*session->character : nullptr, pays ? &award.progress : nullptr, stale, replayed);
        if (stale)
        {
            reload();
            continue;
        }
        if (!saved.save.Succeeded())
        {
            // The commit may have landed, so the cached class EXP is unsafe until reloaded.
            if (pays && saved.outcome == InventorySaveResult::Unknown)
            {
                reload();
            }
            return saved.save;
        }
        if (replayed)
        {
            if (journal.expPaid)
            {
                reload();
            }
        }
        else if (pays)
        {
            // The award is saved, so a publication failure changes nothing durable.
            MapRuntimeResult published;
            static_cast<void>(PublishPlayerExperience(published, status, *session, award, nextCharacter));
            experienceSends = std::move(published.clientSends);
        }
        return saved.save;
    }
}

bool MapRuntime::PrepareLeveledCharacter(
    const CharacterCore&           character,
    const PendingPlayerExperience& pending,
    std::optional<CharacterCore>&  leveledCharacter)
{
    leveledCharacter.reset();
    if (!pending.leveledUp)
    {
        return true;
    }
    leveledCharacter                  = character;
    leveledCharacter->classLevels     = pending.progress.levels;
    leveledCharacter->classExperience = pending.progress.experience;
    return RecalculateCharacterStats(*leveledCharacter);
}

bool MapRuntime::PublishPlayerExperience(
    MapRuntimeResult&                   result,
    const MapLuaRuntimeStatus&          status,
    MapSession&                         ownerSession,
    const PendingPlayerExperience&      pending,
    const std::optional<CharacterCore>& nextCharacter)
{
    MapSession*         session         = &ownerSession;
    const ClassId       classId         = pending.classId;
    const bool          leveledUp       = pending.leveledUp;
    const std::uint16_t newLevel        = pending.newLevel;
    const auto&         levelUp         = pending.levelUp;
    session->character->classExperience = pending.progress.experience;
    session->character->classLevels     = pending.progress.levels;
    if (const auto& spent = pending.progress.manualStatus)
    {
        // Synthesis and gathering award on a session copy, so the live one takes the row too.
        const auto apply = [&spent](MapSession& target)
        {
            if (const auto index = FindCharacterStatusEffectIndex(*target.character, spent->statusId))
            {
                target.character->statusEffects[*index] = *spent;
                target.statusEffects.Add(StatusEffect::FromCharacterRow(*spent, CurrentMillisecondsUtc()));
            }
        };
        apply(*session);
        if (MapSession* live = sessions_.FindSessionByCharacterId(session->character->id); live && live != session && live->character)
        {
            apply(*live);
        }
    }
    if (pending.restedConsumed > 0)
    {
        session->character->restBonus = pending.progress.restBonus;
        RefreshRestedExperienceRate(*session->character);
    }
    if (leveledUp)
    {
        session->character->parameters               = nextCharacter->parameters;
        session->character->battleTemp               = nextCharacter->battleTemp;
        session->character->foodBonuses              = nextCharacter->foodBonuses;
        session->character->attributeMedicineBonuses = nextCharacter->attributeMedicineBonuses;
        CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
        RefreshRestedExperienceRate(*session->character);

        RefreshBonusPointPolicy(*session);
        session->pendingActorSpawnHookRefresh = true;
        session->pendingQuestEnpcRefresh      = true;
        if (!AppendPlayerStatProperties(result.clientSends, *session))
        {
            SetLuaActionFailure(
                result,
                status,
                "failed to apply Lua runtime action PlayerAddExp");
            return false;
        }

        // Placement writes onto the active hotbar, so another class's award equips nothing.
        for (std::uint16_t gainedIdx = classId == session->character->parameters.mainSkill ? static_cast<std::uint16_t>(levelUp.levelsGained) : std::uint16_t{ 0 };
             gainedIdx > 0;
             --gainedIdx)
        {
            const std::uint16_t atLevel = static_cast<std::uint16_t>(newLevel - (gainedIdx - 1));
            if (!EquipUnlockedCommandsAtLevel(result, *session, classId, atLevel))
            {
                SetLuaActionFailure(result, status, "PlayerAddExp session replaced");
                return false;
            }
        }
    }

    if (leveledUp &&
        (!AppendExpLevelUpProperty(
             result.clientSends,
             session->character->id,
             classId,
             newLevel,
             static_cast<std::uint16_t>(levelUp.levelsGained)) ||
         !AppendCharaExperienceRefresh(result.clientSends, *session->character)))
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    if (leveledUp)
    {
        // The whole exp group was just pushed, so the client pages from the top.
        session->charaExperienceStep     = 0;
        session->charaExperiencePosition = 0;
        PublishPlayerLevelToPeers(*session);
        ReconcilePartyBonus(*session, true);
    }
    if (!AppendExpSkillPointUpdate(
            result.clientSends, session->character->id, classId, pending.newSkillPoint))
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    // A claim after a paid completion earns nothing and prints no EXP line.
    if (!(pending.reward && pending.gain == 0) &&
        !AppendExpEarnedCommandResult(
            result.clientSends, session->character->id, classId, pending.gain, pending.bonusPercent, session->character->id, pending.reward))
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerAddExp");
        return false;
    }
    if (leveledUp)
    {
        for (std::uint16_t gainedIdx = static_cast<std::uint16_t>(levelUp.levelsGained);
             gainedIdx > 0;
             --gainedIdx)
        {
            const std::uint16_t atLevel = static_cast<std::uint16_t>(newLevel - (gainedIdx - 1));
            if (!AppendExpAttainLevelRows(
                    result.clientSends, session->character->id, atLevel, 1) ||
                !AppendExpLearnCommandRows(
                    result.clientSends,
                    session->character->id,
                    CommandsUnlockedAt(classId, atLevel)))
            {
                SetLuaActionFailure(
                    result,
                    status,
                    "failed to apply Lua runtime action PlayerAddExp");
                return false;
            }
        }
    }
    if (leveledUp || pending.restedConsumed > 0)
    {
        const std::vector<protocol::map::SetActorPropertyValue> values = {
            protocol::map::MakeSetActorPropertyFloat32(
                hash::MurmurHash2("playerWork.restBonusExpRate"),
                session->character->restBonusExpRate)
        };
        std::optional<protocol::SubPacket> restPacket =
            protocol::map::BuildSetActorPropertyValuesPacket(
                session->character->id,
                "playerWork/expBonus",
                values);
        if (!restPacket.has_value())
        {
            SetLuaActionFailure(
                result,
                status,
                "failed to apply Lua runtime action PlayerAddExp");
            return false;
        }
        result.clientSends.push_back(std::move(*restPacket));
    }

    if (leveledUp && !AppendAdditionalActionLevelUpdate(
                         result.clientSends, *session->character, commandAcquisition_, static_cast<std::uint16_t>(pending.priorLevel)))
    {
        SetLuaActionFailure(result, status, "PlayerAddExp");
        return false;
    }

    if (leveledUp && !UpdateAchievements(*session, ClassLevelAchievementChanges(classId, session->character->classLevels), result.clientSends))
    {
        ShowErrorFmt("achievement level update failed for actor {}", session->character->id);
    }

    return true;
}

namespace runtime_detail
{

// Items below this level do not lose durability.
inline constexpr std::int32_t kGearWearMinItemLevel = 10;

namespace
{

// Each saved activity uses one kill step at the acting class's level. Retail
// activity wear and spiritbond amounts remain unestablished.
constexpr struct
{
    double        wearKillSteps;
    std::uint32_t spiritbondKillSteps;
} kActivityGearCalibration{ 1.0, 1 };

// Lua spiritbond modifiers and the main-hand inhibit are not applied here.
void prepareGearWearOperations(
    IMapLuaRuntime&                  luaRuntime,
    MapSession&                      member,
    const CharacterCore&             character,
    const std::uint16_t              actionLevel,
    std::vector<InventoryOperation>& operations,
    const double                     wearKillSteps       = 1.0,
    const std::uint32_t              spiritbondKillSteps = 1)
{
    if (!AirshipInventoryReady(member))
    {
        return;
    }
    const MapSettings& settings = ActiveMapSettings();
    if ((!settings.gearWearEnabled && !settings.spiritbondEnabled) ||
        !member.character.has_value())
    {
        return;
    }
    const CharacterItemPackage* normalItems =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normalItems == nullptr)
    {
        return;
    }

    for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        if (entry.serverItemId == 0 ||
            (member.synthesisTransaction && member.synthesisTransaction->transaction.ClaimsItem(entry.serverItemId)))
        {
            continue;
        }
        const auto found = std::find_if(
            normalItems->items.begin(),
            normalItems->items.end(),
            [&entry](const CharacterInventoryItem& item)
            {
                return item.serverItemId == entry.serverItemId;
            });
        if (found == normalItems->items.end() || !found->modifiers.has_value())
        {
            continue;
        }
        const std::optional<MapLuaItemEntry> catalog =
            luaRuntime.FindItemData(found->itemId);
        if (!catalog.has_value() || catalog->equipmentLevel < 0)
        {
            continue;
        }
        const std::uint16_t itemLevel =
            static_cast<std::uint16_t>(catalog->equipmentLevel);
        const std::uint16_t oldBond       = found->modifiers->spiritbind;
        const std::uint32_t oldDurability = found->modifiers->durability;
        std::uint16_t       newBond       = oldBond;
        std::uint32_t       newDurability = oldDurability;
        // Broken gear does not bond (xivl-client-data:derived/materia_book.csv row 23).
        const bool broken = catalog->durability > 0 && oldDurability == 0;
        if (settings.spiritbondEnabled && !broken && oldBond < kSpiritbondMax)
        {
            newBond = static_cast<std::uint16_t>(std::min<std::uint32_t>(
                kSpiritbondMax,
                static_cast<std::uint32_t>(oldBond) +
                    SpiritbondGainForAction(itemLevel, actionLevel) * spiritbondKillSteps));
        }
        if (settings.gearWearEnabled && catalog->durability > 0 &&
            itemLevel >= kGearWearMinItemLevel)
        {
            const std::uint32_t loss = GearWearLoss(
                catalog->durability, settings.gearWearMobKillLossPercent * wearKillSteps);
            newDurability = oldDurability > loss ? oldDurability - loss : 0;
        }
        if (newBond == oldBond && newDurability == oldDurability)
        {
            continue;
        }

        InventoryOperation operation;
        operation.kind               = InventoryOperationKind::UpdateItemWear;
        operation.packageId          = kCharacterItemPackageNormal;
        operation.slot               = static_cast<std::uint16_t>(std::distance(
            normalItems->items.begin(), found));
        operation.serverItemId       = found->serverItemId;
        operation.itemId             = found->itemId;
        operation.expectedDurability = oldDurability;
        operation.targetDurability   = newDurability;
        operation.expectedSpiritbond = oldBond;
        operation.targetSpiritbond   = newBond;
        operations.push_back(operation);
    }
}

} // namespace

void PrepareActivityGearWearOperations(
    IMapLuaRuntime&                  luaRuntime,
    MapSession&                      member,
    const CharacterCore&             pending,
    std::vector<InventoryOperation>& operations)
{
    if (!member.character || pending.activeEquipment.classId != pending.parameters.mainSkill)
    {
        return;
    }
    const auto level = pending.classLevels.GetLevelForClassId(pending.parameters.mainSkill);
    if (!level)
    {
        return;
    }
    prepareGearWearOperations(luaRuntime, member, pending, *level, operations, kActivityGearCalibration.wearKillSteps, kActivityGearCalibration.spiritbondKillSteps);
}

InventoryOperationError AppendActivityGearWear(
    IMapLuaRuntime&           luaRuntime,
    MapSession&               member,
    CharacterCore&            pending,
    InventoryOperationResult& transaction)
{
    std::vector<InventoryOperation> operations;
    PrepareActivityGearWearOperations(luaRuntime, member, pending, operations);
    if (operations.empty())
    {
        return InventoryOperationError::None;
    }
    auto wear = ApplyInventoryOperations(pending, pending.id, operations);
    if (!wear.Succeeded())
    {
        return wear.error;
    }
    transaction.stateChanges.insert(transaction.stateChanges.end(),
                                    std::make_move_iterator(wear.stateChanges.begin()),
                                    std::make_move_iterator(wear.stateChanges.end()));
    transaction.clientSends.insert(transaction.clientSends.end(),
                                   std::make_move_iterator(wear.clientSends.begin()),
                                   std::make_move_iterator(wear.clientSends.end()));
    return InventoryOperationError::None;
}

bool ApplyKillGearWear(
    MapSessionContainer&              sessions,
    IMapLuaRuntime&                   luaRuntime,
    MapSession&                       member,
    const std::uint16_t               mobLevel,
    std::vector<protocol::SubPacket>& sends)
{
    // A trust's gear has no rows to wear.
    if (member.isClientless)
    {
        return true;
    }
    std::vector<InventoryOperation> operations;
    prepareGearWearOperations(luaRuntime, member, *member.character, mobLevel, operations);
    if (operations.empty())
    {
        return true;
    }

    const NormalInventoryOwner owner(member);
    EventRuntimeResult         applied = ApplyInventoryOperationsWithPersistence(
        sessions,
        member,
        member.character->id,
        std::span<const InventoryOperation>(operations.data(), operations.size()));
    if (owner.Find(sessions) == nullptr)
    {
        return false;
    }
    if (!applied.Succeeded())
    {
        return true;
    }
    sends.insert(
        sends.end(),
        std::make_move_iterator(applied.clientSends.begin()),
        std::make_move_iterator(applied.clientSends.end()));
    return true;
}

} // namespace runtime_detail

bool MapRuntime::ApplyLuaPlayerSetClassJobEffects(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const auto* before       = sessions_.GetSession(status.sessionId);
    const bool  changesClass = before != nullptr && before->character &&
                               before->character->parameters.mainSkill != ClassIdFromValue(action.playerClassId);
    const bool  changesJob   = before != nullptr && before->character &&
                               before->character->currentJob != ClassIdFromValue(action.playerJobId);
    const bool  applied      = ApplyLuaPlayerSetClassJob(result, status, action);
    if (auto* session = sessions_.GetSession(status.sessionId); applied && session != nullptr)
    {
        if (changesClass)
        {
            ClearNativeCombo(*this, *session, result.clientSends);
        }
        if (changesClass || changesJob)
        {
            RemoveClassChangeStatuses(*session, result.clientSends);
            BroadcastClassJobToPeers(*session);
        }
        // Giving up a job by switching class plays no release effect.
        if (changesJob && (action.playerJobId != 0U || !changesClass))
        {
            PlayJobChangeEffect(*session, ClassIdFromValue(action.playerJobId), result.clientSends);
        }
    }
    return applied;
}

bool MapRuntime::ApplyLuaPlayerGrandCompany(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const bool             recruit = action.kind == MapLuaRuntimeActionKind::PlayerInductGrandCompanyRecruit;
    const std::string_view method  = recruit ? "inductGrandCompanyRecruit" : "setGrandCompany";
    MapSession*            target  = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr || !target->character.has_value() || outerGenericVars_)
    {
        return FailLuaAction(result, status, method);
    }
    CharacterCore& character = *target->character;
    if (recruit && !IsValidGrandCompanyRecruit(character, action.grandCompanyId))
    {
        // A merged batch can enlist the player after another resolver admitted the
        // induction; failing drops later actions such as a seal grant past the cap.
        return FailLuaAction(result, status, method);
    }
    bool                      changed = true;
    const CharacterSaveResult saved   = recruit ? InductCharacterGrandCompanyRecruit(character, action.grandCompanyId, changed) : SetCharacterGrandCompany(character, action.grandCompanyId, action.grandCompanyRank);
    if (!saved.Succeeded())
    {
        EventRuntimeResult failed;
        failed.error                    = EventRuntimeError::CharacterRepositoryFailed;
        failed.characterRepositoryError = saved.error;
        static_cast<void>(AppendRuntimePacket(failed,
                                              protocol::map::BuildSendMessagePacket(status.characterId,
                                                                                    protocol::map::kMessageTypeSystemError,
                                                                                    recruit ? "[inductGrandCompanyRecruit] " : "[setGrandCompany] ",
                                                                                    "Grand company update failed.")));
        return AppendLuaActionResult(result, status, std::move(failed), method);
    }
    if (!changed)
    {
        return true;
    }
    auto packet = protocol::map::BuildSetGrandCompanyPacket(
        character.id, character.gcCurrent, character.gcRankLimsa, character.gcRankGridania, character.gcRankUldah);
    if (!packet)
    {
        return FailLuaAction(result, status, method);
    }
    // Peers spawn this packet with the player, so they need the update too. The
    // zone batch drops a packet addressed to the excluded owner, hence the copy.
    protocol::SubPacket peerPacket = *packet;
    packet->header.targetId        = target->sessionId;
    if (target->sessionId == status.sessionId)
    {
        result.clientSends.push_back(*packet);
    }
    else
    {
        AppendPendingSessionSends(target->sessionId, { *packet });
    }
    peerPacket.header.targetId = 0;
    BroadcastToZone(character.EffectiveZoneId(), { std::move(peerPacket) }, target->sessionId, character.position, SessionBroadcastScope(*target));
    return true;
}

} // namespace bahamut::map
