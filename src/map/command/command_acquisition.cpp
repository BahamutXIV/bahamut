#include "command_acquisition.h"

#include "ability.h"
#include "action_owner.h"
#include "actor/player_init.h"
#include "crafting/synthesis_actions.h"
#include "data/enums/action.h"
#include "data/enums/modifier.h"
#include "db/database.h"
#include "gathering/gathering_actions.h"
#include "mobskill.h"
#include "spell.h"
#include "weapon_skill.h"
#include <algorithm>
#include <array>
#include <stdexcept>

namespace bahamut::map
{
namespace
{

#include "client_command_ids.generated.inc"

// xivl-decomp:docs/script/job-action-acquisition.md, Exact action groups.
constexpr std::array<JobAction, 35> kJobActions = { {
    { ClassId::Pld, 0, 27146, "Cover" },
    { ClassId::Pld, 1, 27147, "Divine Veil" },
    { ClassId::Pld, 2, 27148, "Hallowed Ground" },
    { ClassId::Pld, 3, 27149, "Holy Succor" },
    { ClassId::Pld, 4, 27159, "Spirits Within" },
    { ClassId::War, 5, 27186, "Vengeance" },
    { ClassId::War, 6, 27187, "Antagonize" },
    { ClassId::War, 7, 27188, "Collusion" },
    { ClassId::War, 8, 27189, "Mighty Strikes" },
    { ClassId::War, 9, 27192, "Steel Cyclone" },
    { ClassId::Mnk, 10, 27106, "Hundred Fists" },
    { ClassId::Mnk, 11, 27107, "Spinning Heel" },
    { ClassId::Mnk, 12, 27108, "Shoulder Tackle" },
    { ClassId::Mnk, 13, 27109, "Fists of Wind" },
    { ClassId::Mnk, 14, 27118, "Dragon Kick" },
    { ClassId::Drg, 15, 27266, "Jump" },
    { ClassId::Drg, 16, 27267, "Elusive Jump" },
    { ClassId::Drg, 17, 27268, "Dragonfire Dive" },
    { ClassId::Drg, 18, 27272, "Disembowel" },
    { ClassId::Drg, 19, 27277, "Ring of Talons" },
    { ClassId::Brd, 20, 27227, "Battle Voice" },
    { ClassId::Brd, 21, 27232, "Rain of Death" },
    { ClassId::Brd, 22, 27237, "Ballad of Magi" },
    { ClassId::Brd, 23, 27238, "Paeon of War" },
    { ClassId::Brd, 24, 27239, "Minuet of Rigor" },
    { ClassId::Whm, 25, 27344, "Presence of Mind" },
    { ClassId::Whm, 26, 27345, "Benediction" },
    { ClassId::Whm, 27, 27357, "Esuna" },
    { ClassId::Whm, 28, 27358, "Regen" },
    { ClassId::Whm, 29, 27359, "Holy" },
    { ClassId::Blm, 30, 27305, "Convert" },
    { ClassId::Blm, 31, 27316, "Burst" },
    { ClassId::Blm, 32, 27317, "Sleepga" },
    { ClassId::Blm, 33, 27318, "Flare" },
    { ClassId::Blm, 34, 27319, "Freeze" },
} };

// Auto-refresh (REFRESH) has no field: its amount is not established, so the
// trait is held and adds nothing.
std::int32_t* TraitBonusField(PlayerTraitBonuses& bonuses, const std::uint32_t modifierId) noexcept
{
    switch (modifierId)
    {
        case kAccuracyModifierId:
            return &bonuses.accuracy;
        case kEvasionModifierId:
            return &bonuses.evasion;
        case kAttackModifierId:
            return &bonuses.attack;
        case kDefenseModifierId:
            return &bonuses.defense;
        case kCriticalHitRatingModifierId:
            return &bonuses.criticalHitRating;
        case kCriticalHitEvasionModifierId:
            return &bonuses.criticalHitEvasion;
        case kCriticalHitAttackPowerModifierId:
            return &bonuses.criticalHitAttackPower;
        case kCriticalHitResilienceModifierId:
            return &bonuses.criticalHitResilience;
        case kAttackMagicPotencyModifierId:
            return &bonuses.attackMagicPotency;
        case kHealingMagicPotencyModifierId:
            return &bonuses.healingMagicPotency;
        case kEnhancementMagicPotencyModifierId:
            return &bonuses.enhancementMagicPotency;
        case kEnfeeblingMagicPotencyModifierId:
            return &bonuses.enfeeblingMagicPotency;
        case kMagicAccuracyModifierId:
            return &bonuses.magicAccuracy;
        case kMagicCriticalHitPotencyModifierId:
            return &bonuses.magicCritPotency;
        case kParryModifierId:
            return &bonuses.parry;
        case kBlockRateModifierId:
            return &bonuses.blockRate;
        case kStoreTpModifierId:
            return &bonuses.storeTp;
        default:
            return nullptr;
    }
}

} // namespace

std::span<const JobAction, 35> JobActions()
{
    return kJobActions;
}

const JobAction* FindJobAction(std::uint32_t commandId)
{
    const auto found = std::ranges::find(kJobActions, commandId, &JobAction::commandId);
    return found == kJobActions.end() ? nullptr : &*found;
}

bool IsUnknownAcquirableCommand(std::uint32_t commandId) noexcept
{
    const auto id = static_cast<std::uint16_t>(commandId);
    return id >= kCommandAcquiredBase && id - kCommandAcquiredBase < kCommandAcquiredCount &&
           (id == 29046U || id == 29047U || id >= 29902U && id <= 29918U ||
            (FindActionOwner(id) == ActionOwner::Unknown &&
             !std::binary_search(kClientOnlyAcquirableCommandIds.begin(), kClientOnlyAcquirableCommandIds.end(), id)));
}

void CommandAcquisition::Register(std::uint32_t id, CommandRecast recast)
{
    RegisterKnown(id, recast);
    if (!IsUnknownAcquirableCommand(id))
    {
        cataloged_.insert(id);
    }
}

void CommandAcquisition::RegisterKnown(std::uint32_t id, CommandRecast recast)
{
    entries_.insert_or_assign(id, recast);
}

bool CommandAcquisition::IsRegistered(std::uint32_t id) const noexcept
{
    return entries_.contains(id);
}

bool CommandAcquisition::IsCataloged(std::uint32_t id) const noexcept
{
    return cataloged_.contains(id);
}

std::optional<CommandRecast> CommandAcquisition::Lookup(std::uint32_t id) const
{
    const auto found = entries_.find(id);
    return found == entries_.end() ? std::nullopt : std::optional<CommandRecast>(found->second);
}

std::size_t CommandAcquisition::Size() const noexcept
{
    return entries_.size();
}

// The class_job of an action the Disciples of the Hand or Land share. It has no level of its own.
constexpr ClassId kSharedClassId = ClassIdFromValue(200);

bool IsAdditionalAction(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId)
{
    if (commandId == kStoneThrowCommandId && IsDiscipleOfHandOrLand(character.parameters.mainSkill))
    {
        return false;
    }
    const auto requirement = acquisition.availabilityIndex.RequirementFor(commandId);
    return requirement.has_value() && requirement->classId != kNoClassId &&
           requirement->classId != character.parameters.mainSkill &&
           requirement->classId != character.currentJob;
}

bool IsActionAcquired(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId)
{
    if (FindJobAction(commandId) != nullptr)
    {
        return std::ranges::find(character.acquiredCommands, commandId) != character.acquiredCommands.end();
    }
    if (IsUnknownAcquirableCommand(commandId))
    {
        return false;
    }
    if (commandId == kThrowCommandId ||
        (commandId == kStoneThrowCommandId && IsDiscipleOfHandOrLand(character.parameters.mainSkill)))
    {
        return true;
    }
    const auto requirement = acquisition.availabilityIndex.RequirementFor(commandId);
    if (!requirement.has_value())
    {
        return true;
    }
    if (requirement->classId == kNoClassId || requirement->classId == kSharedClassId)
    {
        return std::ranges::find(character.acquiredCommands, commandId) != character.acquiredCommands.end();
    }
    const std::uint16_t level = requirement->classId == character.currentJob
                                    ? std::max<std::uint16_t>(character.classLevels.GetLevelForClassId(character.parameters.mainSkill).value_or(1), 1)
                                    : character.classLevels.GetLevelForClassId(requirement->classId).value_or(0);
    return level >= requirement->level;
}

bool IsActionSourceCompatible(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId)
{
    if (const JobAction* action = FindJobAction(commandId))
    {
        return character.currentJob == action->jobId;
    }
    if (!IsAdditionalAction(character, acquisition, commandId))
    {
        return true;
    }
    const auto    requirement = *acquisition.availabilityIndex.RequirementFor(commandId);
    const ClassId source      = requirement.classId;
    if (source == kSharedClassId)
    {
        return IsDiscipleOfHandOrLand(character.parameters.mainSkill);
    }
    for (const auto& policy : kCharacterJobPolicies)
    {
        if (source == policy.jobId)
        {
            return false;
        }
    }
    bool permittedSource = true;
    switch (character.currentJob)
    {
        case ClassId::Brd:
            permittedSource = source == ClassId::Cnj || source == ClassId::Thm;
            break;
        case ClassId::Blm:
            permittedSource = source == ClassId::Pug || source == ClassId::Arc;
            break;
        case ClassId::Drg:
            permittedSource = source == ClassId::Pug || source == ClassId::Arc;
            break;
        case ClassId::Mnk:
            permittedSource = source == ClassId::Lnc || source == ClassId::Arc;
            break;
        case ClassId::Pld:
            permittedSource = source == ClassId::Mrd || source == ClassId::Cnj;
            break;
        case ClassId::War:
            permittedSource = source == ClassId::Gla || source == ClassId::Pug;
            break;
        case ClassId::Whm:
            permittedSource = source == ClassId::Gla || source == ClassId::Pug;
            break;
        default:
            break;
    }
    if (!permittedSource || !requirement.additionalRequirements.has_value())
    {
        return permittedSource;
    }

    // Additional-action SQL masks describe the base class's discipline or weapon
    // class. Native class/job actions bypass this rule.
    const std::uint16_t mask = *requirement.additionalRequirements;
    const std::uint8_t  base = ClassIdValue<std::uint8_t>(character.parameters.mainSkill);
    if (((mask & 0x01U) != 0U && base >= 1U && base <= 14U) ||
        ((mask & 0x02U) != 0U && base >= 21U && base <= 24U))
    {
        return true;
    }
    switch (static_cast<ClassId>(base))
    {
        case ClassId::Pug:
            return (mask & 0x04U) != 0U;
        case ClassId::Gla:
            return (mask & 0x18U) != 0U;
        case ClassId::Mrd:
            return (mask & 0x20U) != 0U;
        case ClassId::Arc:
            return (mask & 0x40U) != 0U;
        case ClassId::Lnc:
            return (mask & 0x80U) != 0U;
        case ClassId::Thm:
            return (mask & 0x100U) != 0U;
        case ClassId::Cnj:
            return (mask & 0x200U) != 0U;
        default:
            return false;
    }
}

bool CanUseAdditionalAction(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             commandId)
{
    if (FindJobAction(commandId) != nullptr)
    {
        return IsActionAcquired(character, acquisition, commandId) &&
               IsActionSourceCompatible(character, acquisition, commandId);
    }
    if (!IsAdditionalAction(character, acquisition, commandId))
    {
        return true;
    }
    return IsActionAcquired(character, acquisition, commandId) &&
           IsActionSourceCompatible(character, acquisition, commandId) &&
           character.hotbar.classId == character.parameters.mainSkill &&
           std::ranges::any_of(character.hotbar.entries, [commandId](const CharacterHotbarEntry& entry)
                               {
                                   return entry.hotbarSlot < kVisibleActionSlotCount && entry.commandId == commandId;
                               });
}

bool HasPlayerTrait(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition,
    std::uint32_t             traitId)
{
    if (std::ranges::find(character.acquiredCommands, traitId) != character.acquiredCommands.end())
    {
        return true;
    }
    const auto active = acquisition.traitLevelIndex.CommandsUnlockedThrough(
        character.parameters.mainSkill, character.parameters.mainSkillLevel);
    return std::ranges::find(active, traitId) != active.end();
}

PlayerTraitBonuses CollectPlayerTraitBonuses(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition)
{
    PlayerTraitBonuses bonuses;
    const auto         level = character.classLevels.GetLevelForClassId(character.parameters.mainSkill);
    if (!level.has_value())
    {
        return bonuses;
    }
    for (const std::uint32_t id : acquisition.traitLevelIndex.CommandsUnlockedThrough(
             character.parameters.mainSkill, std::max<std::uint16_t>(*level, 1)))
    {
        const auto stat = acquisition.traitStats.find(id);
        if (stat == acquisition.traitStats.end())
        {
            continue;
        }
        if (auto* field = TraitBonusField(bonuses, stat->second.modifierId))
        {
            *field += stat->second.bonus;
        }
    }
    return bonuses;
}

std::vector<std::int32_t> ActivePlayerTraitIds(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition)
{
    const auto active = acquisition.traitLevelIndex.CommandsUnlockedThrough(
        character.parameters.mainSkill, character.parameters.mainSkillLevel);
    std::vector<std::int32_t> ids;
    ids.reserve(active.size());
    for (const std::uint32_t id : active)
    {
        ids.push_back(static_cast<std::int32_t>(id));
    }
    return ids;
}

AdditionalActionLayout PrepareAdditionalActionLayout(
    const CharacterCore&      character,
    const CommandAcquisition& acquisition)
{
    const std::uint16_t level = std::max<std::uint16_t>(
        character.classLevels.GetLevelForClassId(character.parameters.mainSkill)
            .value_or(character.parameters.mainSkillLevel),
        1);
    AdditionalActionLayout layout;
    layout.capacity = CharacterJobMatchesClass(character.parameters.mainSkill,
                                               character.currentJob)
                          ? (level >= 50U ? 5U : level >= 40U ? 4U
                                                              : 3U)
                          : static_cast<std::uint8_t>(level < 10U ? 1U : std::min<std::uint16_t>(2U + (level - 10U) / 5U, 10U));
    for (const CharacterHotbarEntry& entry : character.hotbar.entries)
    {
        if (entry.hotbarSlot < kVisibleActionSlotCount &&
            IsAdditionalAction(character, acquisition, entry.commandId))
        {
            ++layout.count;
        }
        if (entry.hotbarSlot < layout.compatibility.size() && entry.commandId != 0U)
        {
            layout.compatibility[entry.hotbarSlot] =
                IsAdditionalAction(character, acquisition, entry.commandId)
                    ? CanUseAdditionalAction(character, acquisition, entry.commandId)
                    : IsActionAcquired(character, acquisition, entry.commandId);
        }
    }
    return layout;
}

CommandAcquisition MakeDeclaredCommandAcquisition()
{
    CommandAcquisition result;
    for (const auto& row : GetAbilities())
    {
        if (!row.battle.scriptName.empty())
        {
            result.RegisterKnown(row.id);
        }
    }
    for (const auto& row : GetSpells())
    {
        if (!row.battle.scriptName.empty())
        {
            result.RegisterKnown(row.id);
        }
    }
    for (const auto& row : GetWeaponSkills())
    {
        if (!row.battle.scriptName.empty())
        {
            result.RegisterKnown(row.id);
        }
    }
    for (const auto& row : GetMobSkills())
    {
        if (!row.battle.scriptName.empty())
        {
            result.RegisterKnown(row.id);
        }
    }
    for (const auto& row : GetGatheringActions())
    {
        result.RegisterKnown(row.id);
    }
    for (const auto& row : GetSynthesisActions())
    {
        result.RegisterKnown(row.id);
    }
    return result;
}

CommandAcquisition LoadCommandAcquisition()
{
    auto rows = db::PreparedStmt("SELECT id, class_job, level, recast_time, requirements FROM actions ORDER BY class_job, level, id");
    if (!rows || rows->ColumnCount() < 5)
    {
        throw std::runtime_error("command identity query failed");
    }
    CommandAcquisition result;
    while (rows->Next())
    {
        const auto id      = rows->Get<std::uint32_t>("id");
        const auto classId = rows->Get<std::uint32_t>("class_job");
        const auto level   = rows->Get<std::uint32_t>("level");
        if (rows->IsNull("requirements"))
        {
            throw std::runtime_error("missing command requirements");
        }
        const auto requirements = rows->Get<std::uint32_t>("requirements");
        if (FindActionOwner(id) == ActionOwner::Unknown || classId > 255 || level > 255 ||
            requirements > 65535U || result.IsRegistered(id))
        {
            throw std::runtime_error("invalid or duplicate command identity");
        }
        result.Register(id, { rows->IsNull("recast_time") ? 0U : rows->Get<std::uint32_t>("recast_time") });
        // Compatibility commands stay registered for dispatch but grant no player unlocks.
        if (IsUnknownAcquirableCommand(id))
        {
            continue;
        }
        result.levelIndex.Add(ClassIdFromValue(static_cast<std::uint8_t>(classId)), static_cast<std::uint16_t>(level), id);
        result.availabilityIndex.Add(ClassIdFromValue(static_cast<std::uint8_t>(classId)), static_cast<std::uint16_t>(level), id, static_cast<std::uint16_t>(requirements));
    }
    auto traits = db::PreparedStmt("SELECT id, class_job, level, modifier, bonus FROM battle_traits ORDER BY class_job, level, id");
    if (!traits || traits->ColumnCount() < 5)
    {
        throw std::runtime_error("trait identity query failed");
    }
    std::unordered_set<std::uint32_t> seenTraits;
    while (traits->Next())
    {
        const auto id      = traits->Get<std::uint32_t>("id");
        const auto classId = traits->Get<std::uint32_t>("class_job");
        const auto level   = traits->Get<std::uint32_t>("level");
        if (id == 0U || id > 65535U || classId == 0U || classId > 255U ||
            level == 0U || level > 255U || !seenTraits.insert(id).second)
        {
            throw std::runtime_error("invalid or duplicate trait identity");
        }
        result.traitLevelIndex.Add(ClassIdFromValue(static_cast<std::uint8_t>(classId)), static_cast<std::uint16_t>(level), id);
        const auto modifierId = traits->Get<std::uint32_t>("modifier");
        const auto bonus      = traits->Get<std::int32_t>("bonus");
        if (modifierId != 0U && bonus != 0)
        {
            result.traitStats.emplace(id, TraitStat{ modifierId, bonus });
        }
    }
    return result;
}

} // namespace bahamut::map
