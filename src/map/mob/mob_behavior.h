#pragma once

#include "battle/battle_command_request.h"
#include "mob/mob_state.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::map
{

class MobSkillListCatalog;
class MobSpellListCatalog;

// Immutable projection of the authored mob behavior declarations
// (scripts/data/mob_behaviors.lua and scripts/globals/mobs/gigantoad.lua). A behavior
// names one mob cohort and the commands that cohort alone may run. Native code
// evaluates these values; it holds no cohort or command literals.

// The exact mob identity a behavior applies to. Notorious and content-owned mobs
// never match.
struct MobBehaviorCohort
{
    std::uint32_t                poolId      = 0U;
    std::uint32_t                classId     = 0U;
    std::uint32_t                job         = 0U;
    std::uint32_t                skillListId = 0U;
    std::uint32_t                zoneId      = 0U;
    std::uint32_t                minLevel    = 0U;
    std::uint32_t                maxLevel    = 0U;
    std::optional<std::uint32_t> spellListId;
    std::optional<bool>          caster;
};

// How the ordinary command check runs: every checkMs a mob with minTp passes a
// draw below chance, then picks uniformly among its ready commands.
struct MobBehaviorSelection
{
    std::uint64_t checkMs = 0U;
    std::uint32_t minTp   = 0U;
    double        chance  = 0.0;
};

enum class MobBehaviorTarget : std::uint8_t
{
    Hostile,
    Self
};

enum class MobBehaviorAreaShape : std::uint8_t
{
    None,
    // Radial cone from the caster's pose, radius in yalms.
    RadialCone,
    // Circle around the target, radius in yalms.
    TargetCircle,
    // The catalog's cone from the target, after facing the target.
    CatalogCone
};

// Names the leaf field that marks the command for its action script.
enum class MobBehaviorLeafFlag : std::uint8_t
{
    None,
    GigantoadBehavior,
    GladiatorStatus
};

struct MobBehaviorArea
{
    MobBehaviorAreaShape shape  = MobBehaviorAreaShape::None;
    double               radius = 0.0;
};

struct MobBehaviorRecastReduction
{
    std::uint32_t traitId = 0U;
    std::uint64_t millis  = 0U;
};

struct MobBehaviorCommand
{
    std::uint32_t     id     = 0U;
    MobBehaviorTarget target = MobBehaviorTarget::Hostile;
    // The request carries the caster's pose as its area origin.
    bool queuedOrigin = false;
    // The caster faces its live target before the result.
    bool faceTarget = false;
    // The first landed hit queues a draw-in (see MobBehavior::drawInImmunityModifier).
    bool drawIn = false;
    // The result rows carry the script's landed, no-damage and effect fields.
    bool reportsOutcome = false;
    // The result rows take their hit count from the script.
    bool actionHitNumber = false;
    // An empty script keeps the catalog script.
    std::string                               script;
    MobBehaviorLeafFlag                       leafFlag = MobBehaviorLeafFlag::None;
    MobBehaviorArea                           area;
    std::optional<MobBehaviorRecastReduction> recastReduction;
};

// A status chance modifier read from the target's resistance and the caster's
// infliction modifiers when the command's status is statusId.
struct MobBehaviorStatusResistance
{
    std::uint32_t statusId             = 0U;
    std::uint32_t resistanceModifierId = 0U;
    // Zero when the caster has no infliction modifier.
    std::uint32_t inflictionModifierId = 0U;
};

enum class MobBehaviorPrevention : std::uint8_t
{
    None,
    // A live control flag for the command's type stops every command of the behavior.
    CommandType,
    // A live ability control flag stops the behavior's own commands.
    Ability
};

// A caster behavior also runs its own spell loop beside the ordinary command check.
struct MobBehaviorCasting
{
    std::uint64_t intervalMs       = 0U;
    double        chance           = 0.0;
    std::uint64_t abilityDelayMs   = 0U;
    std::uint32_t rangeStatusId    = 0U;
    double        rangeStatusScale = 1.0;
};

// A status that rises one tier per landed hit of one command, up to maxTier.
struct MobBehaviorTierStatus
{
    std::uint32_t commandId = 0U;
    // The leaf script the tier update is accepted from.
    std::string   script;
    std::uint32_t statusId = 0U;
    std::string   effectScript;
    std::uint32_t maxTier = 0U;
};

struct MobBehavior
{
    std::string                              name;
    MobBehaviorCohort                        cohort;
    MobBehaviorSelection                     selection;
    std::vector<MobBehaviorCommand>          commands;
    std::vector<std::uint32_t>               spells;
    std::vector<MobBehaviorStatusResistance> statusResistances;
    MobBehaviorPrevention                    prevention = MobBehaviorPrevention::None;
    // Landed hits record their direction and never count as a combo.
    bool hitDirection = false;
    // The mob argument exposes the mob's live statuses to its scripts.
    bool                                 exposesStatuses = false;
    std::optional<std::uint32_t>         drawInImmunityModifier;
    std::optional<MobBehaviorCasting>    casting;
    std::optional<MobBehaviorTierStatus> tierStatus;

    [[nodiscard]] bool                      Matches(const MobState& mob) const noexcept;
    [[nodiscard]] const MobBehaviorCommand* FindCommand(std::uint32_t commandId) const noexcept;
    [[nodiscard]] bool                      HasSpell(std::uint32_t spellId) const noexcept;
};

// A companion preset's weapon family names the class it fights with.
struct MobBehaviorCompanion
{
    std::uint32_t weaponFamily = 0U;
    std::uint32_t classJob     = 0U;
    bool          caster       = false;
};

struct MobBehaviorCompanions
{
    // Ally action lists are keyed listBase + class id.
    std::uint32_t                     listBase = 0U;
    std::vector<MobBehaviorCompanion> presets;
};

class MobBehaviorCatalog
{
public:
    MobBehaviorCatalog() = default;
    // Pools and command ids must be unique across behaviors; the decoder checks it.
    MobBehaviorCatalog(std::vector<MobBehavior> behaviors, MobBehaviorCompanions companions);

    [[nodiscard]] const std::vector<MobBehavior>& Behaviors() const noexcept
    {
        return behaviors_;
    }

    [[nodiscard]] const MobBehaviorCompanions& Companions() const noexcept
    {
        return companions_;
    }

    // The behavior whose cohort the mob belongs to, or null.
    [[nodiscard]] const MobBehavior* BehaviorFor(const MobState& mob) const noexcept;

    // True when the mob runs an ordinary behavior command check.
    [[nodiscard]] bool InBehavior(const MobState& mob) const noexcept
    {
        return BehaviorFor(mob) != nullptr;
    }

    // The behavior that declares the command, whatever the mob.
    [[nodiscard]] const MobBehavior* OwnerOf(std::uint32_t commandId) const noexcept;
    // The command's declaration when the mob belongs to its behavior.
    [[nodiscard]] const MobBehaviorCommand* AdmittedCommand(const MobState& mob, std::uint32_t commandId) const noexcept;
    // True when the command belongs to a behavior the mob is not in.
    [[nodiscard]] bool CohortRefuses(const MobState& mob, std::uint32_t commandId) const noexcept;
    // True when a live control flag stops a behavior command. A command type is
    // required for the CommandType prevention to apply.
    [[nodiscard]] bool ControlPrevents(
        const MobState&                  mob,
        std::uint32_t                    commandId,
        std::optional<BattleCommandType> type,
        std::uint64_t                    nowMillis) const;
    // True when the mob's behavior stops every command of this type.
    [[nodiscard]] bool TypePrevented(const MobState& mob, BattleCommandType type, std::uint64_t nowMillis) const;
    // The behavior when it also runs its own spell loop, else null.
    [[nodiscard]] const MobBehavior* CasterBehaviorFor(const MobState& mob) const noexcept;
    // True when the mob's behavior lists the spell and the spell suits the mob's job and level.
    [[nodiscard]] bool                        CanUseSpell(const MobState& mob, std::uint32_t spellId) const;
    [[nodiscard]] const MobBehaviorCompanion* ResolveCompanion(std::uint32_t mainHandGraphic) const noexcept;

private:
    std::vector<MobBehavior>                       behaviors_;
    MobBehaviorCompanions                          companions_;
    std::unordered_map<std::uint32_t, std::size_t> byPool_;
    std::unordered_map<std::uint32_t, std::size_t> byCommand_;
};

// The catalog of a runtime that declares no behaviors: no cohort matches, no
// companion resolves. A runtime without production behavior data states this
// explicitly; production startup refuses it through ValidateMobBehaviors.
[[nodiscard]] const MobBehaviorCatalog&                 NoMobBehaviors() noexcept;
[[nodiscard]] std::shared_ptr<const MobBehaviorCatalog> EmptyMobBehaviorCatalog();

[[nodiscard]] inline const MobBehaviorCatalog& MobBehaviorsOrNone(const std::shared_ptr<const MobBehaviorCatalog>& catalog) noexcept
{
    return catalog ? *catalog : NoMobBehaviors();
}

// Cross-checks the behavior declarations against the loaded skill and spell lists.
// A behavior whose list is absent is skipped; a loaded list that lacks a declared
// command or spell is an error (empty string when none).
[[nodiscard]] std::string ValidateMobBehaviorLists(
    const MobBehaviorCatalog&  catalog,
    const MobSkillListCatalog& skillLists,
    const MobSpellListCatalog& spellLists);

} // namespace bahamut::map
