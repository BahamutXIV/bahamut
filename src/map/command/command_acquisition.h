#pragma once

#include "actor/character_state.h"
#include "utils/charutils.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint16_t kCommandAcquiredBase  = 26000;
inline constexpr std::uint16_t kCommandAcquiredCount = 4096;
[[nodiscard]] bool             IsUnknownAcquirableCommand(std::uint32_t id) noexcept;

struct CommandRecast
{
    std::uint32_t recastSeconds = 0;
};

class CommandLevelIndex
{
public:
    void Add(ClassId classId, std::uint16_t level, std::uint32_t commandId)
    {
        entries_[MakeKey(classId, level)].push_back(commandId);
    }

    // Returns ids unlocked at exactly this level in catalog order.
    [[nodiscard]] std::vector<std::uint32_t> CommandsUnlockedAt(
        ClassId       classId,
        std::uint16_t level) const
    {
        const auto it = entries_.find(MakeKey(classId, level));
        if (it == entries_.end())
        {
            return {};
        }
        return it->second;
    }

    // Returns every id unlocked from level 1 through this level, level order
    // first and catalog order within a level.
    [[nodiscard]] std::vector<std::uint32_t> CommandsUnlockedThrough(
        ClassId       classId,
        std::uint16_t level) const
    {
        std::vector<std::uint32_t> commandIds;
        for (std::uint32_t at = 1; at <= static_cast<std::uint32_t>(level); ++at)
        {
            const auto it = entries_.find(MakeKey(classId, static_cast<std::uint16_t>(at)));
            if (it == entries_.end())
            {
                continue;
            }
            commandIds.insert(commandIds.end(), it->second.begin(), it->second.end());
        }
        return commandIds;
    }

private:
    [[nodiscard]] static std::uint32_t MakeKey(ClassId classId, std::uint16_t level) noexcept
    {
        return (ClassIdValue(classId) << 16) | static_cast<std::uint32_t>(level);
    }

    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> entries_;
};

class CommandAvailabilityIndex
{
public:
    struct Requirement
    {
        ClassId       classId;
        std::uint16_t level;
        // Synthetic acquisition indexes may omit the SQL additional-action mask.
        std::optional<std::uint16_t> additionalRequirements;
    };

    void Add(ClassId classId, std::uint16_t level, std::uint32_t commandId, std::optional<std::uint16_t> additionalRequirements = std::nullopt)
    {
        entries_.insert_or_assign(commandId, Requirement{ classId, level, additionalRequirements });
    }

    // Unindexed commands use registration-only availability.
    [[nodiscard]] bool IsAvailable(ClassId classId, std::uint16_t level, std::uint32_t commandId) const
    {
        if (IsUnknownAcquirableCommand(commandId))
        {
            return false;
        }
        if (commandId == kThrowCommandId && classId != kNoClassId)
        {
            return true;
        }
        // Its actions row names no single class.
        if (commandId == kStoneThrowCommandId && IsDiscipleOfHandOrLand(classId))
        {
            return true;
        }
        const auto it = entries_.find(commandId);
        if (it == entries_.end())
        {
            return true;
        }
        return it->second.classId == classId && it->second.level <= level;
    }

    // Empty when unindexed, which IsAvailable treats as available.
    [[nodiscard]] std::optional<Requirement> RequirementFor(std::uint32_t commandId) const
    {
        const auto it = entries_.find(commandId);
        if (it == entries_.end())
        {
            return std::nullopt;
        }
        return it->second;
    }

private:
    std::unordered_map<std::uint32_t, Requirement> entries_;
};

// The sheet modifier and flat value of one passive stat trait.
struct TraitStat
{
    std::uint32_t modifierId = 0;
    std::int32_t  bonus      = 0;
};

class CommandAcquisition
{
public:
    void                                         Register(std::uint32_t id, CommandRecast recast);
    void                                         RegisterKnown(std::uint32_t id, CommandRecast recast = {});
    [[nodiscard]] bool                           IsRegistered(std::uint32_t id) const noexcept;
    [[nodiscard]] bool                           IsCataloged(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<CommandRecast>   Lookup(std::uint32_t id) const;
    [[nodiscard]] std::size_t                    Size() const noexcept;
    CommandLevelIndex                            levelIndex;
    CommandLevelIndex                            traitLevelIndex;
    std::unordered_map<std::uint32_t, TraitStat> traitStats;
    CommandAvailabilityIndex                     availabilityIndex;

private:
    std::unordered_map<std::uint32_t, CommandRecast> entries_;
    std::unordered_set<std::uint32_t>                cataloged_;
};

inline constexpr std::uint16_t kVisibleActionSlotCount        = 30;
inline constexpr std::uint16_t kCommandCompatibilitySlotCount = 40;

struct AdditionalActionLayout
{
    std::uint8_t                                             count    = 0;
    std::uint8_t                                             capacity = 0;
    std::array<std::uint8_t, kCommandCompatibilitySlotCount> compatibility{};

    [[nodiscard]] bool WithinCapacity() const
    {
        return count <= capacity;
    }
};

[[nodiscard]] bool IsAdditionalAction(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId);
[[nodiscard]] bool IsActionAcquired(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId);
[[nodiscard]] bool IsActionSourceCompatible(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId);
[[nodiscard]] bool CanUseAdditionalAction(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId);
// A trait is held when it was learned explicitly or when the active base class
// has reached its catalog level; passive traits are not stored on level gain.
[[nodiscard]] bool HasPlayerTrait(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             traitId);
// Summed stat traits of the active base class at its stored class level.
// Explicitly learned ids of other classes add nothing.
[[nodiscard]] PlayerTraitBonuses CollectPlayerTraitBonuses(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition);
// Traits the active base class holds at its current level, for Lua dispatch.
[[nodiscard]] std::vector<std::int32_t> ActivePlayerTraitIds(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition);
[[nodiscard]] AdditionalActionLayout PrepareAdditionalActionLayout(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition);

// Known ids of the scripted abilities, spells and weaponskills; recasts and
// unlocks come from the database.
[[nodiscard]] CommandAcquisition MakeDeclaredCommandAcquisition();
[[nodiscard]] CommandAcquisition LoadCommandAcquisition();

} // namespace bahamut::map
