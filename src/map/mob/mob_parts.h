#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "actor/character_state.h"

namespace bahamut::map
{

class StatusEffectContainer;

enum class MobPart : std::uint8_t
{
    Body         = 1,
    RightArm     = 2,
    LeftArm      = 3,
    Legs         = 4,
    Head         = 5,
    SpecialRight = 6,
    SpecialLeft  = 7,
    SpecialRear  = 8,
};

inline constexpr std::uint8_t kMobPartCount = 8;

// Body only: a race breaks only where data/mob_race_parts.yaml lists it.
inline constexpr std::uint8_t kDefaultMobPartsMask = 0x01;

struct WeaponSkillPart
{
    std::uint32_t commandId = 0;
    MobPart       part      = MobPart::Body;
};

struct MobPartKeyword
{
    std::string word;
    bool        plural = false;
};

struct MobPartKeywordGroup
{
    std::uint8_t                mask = 0;
    std::vector<MobPartKeyword> words;
};

struct MobPartRules
{
    double                                breakShare               = 0.0;
    std::uint32_t                         incapacitationDurationMs = 0;
    std::vector<WeaponSkillPart>          weaponskills;
    std::vector<MobPartKeywordGroup>      keywordGroups;
    std::map<std::uint32_t, std::uint8_t> skillRequirements;
};

// Decodes and validates data/mob_part_rules.yaml, including action identities.
[[nodiscard]] MobPartRules DecodeMobPartRules(std::string_view yamlText);
// Publish before battle dispatch. Rule access throws std::runtime_error until then.
void                        SetMobPartRules(MobPartRules rules);
[[nodiscard]] std::uint32_t PartIncapacitationDurationMs();
[[nodiscard]] std::uint8_t  NeededPartsForSkill(std::uint32_t commandId);

[[nodiscard]] std::optional<MobPart> PartForWeaponSkill(std::uint32_t commandId);

// Server mask order: part 1 is bit 0.
[[nodiscard]] constexpr std::uint8_t PartMaskBit(MobPart part)
{
    return static_cast<std::uint8_t>(1U << (static_cast<std::uint8_t>(part) - 1U));
}

// Sub-stat breakage byte order: part 1 is bit 7.
[[nodiscard]] constexpr std::uint8_t PartBreakageBit(MobPart part)
{
    return static_cast<std::uint8_t>(1U << (kMobPartCount - static_cast<std::uint8_t>(part)));
}

[[nodiscard]] constexpr bool MaskHasPart(std::uint8_t mask, MobPart part)
{
    return (mask & PartMaskBit(part)) != 0U;
}

// The server-internal incapacitation effect of part p is kPartIncapacitationStatusBase + p
// (client xtx_status rows 223021-223028). It gates TP moves and the 0x0144
// breakage bit and never reaches clients as a status. Part 1 never incapacitates.
inline constexpr std::uint32_t kPartIncapacitationStatusBase = 223020U;

[[nodiscard]] constexpr std::uint32_t PartIncapacitationStatusId(MobPart part)
{
    return kPartIncapacitationStatusBase + static_cast<std::uint32_t>(part);
}

// The mob's effects as client status rows, without the internal incapacitation effects.
[[nodiscard]] std::vector<CharacterStatusEffect> ClientStatusRows(const StatusEffectContainer& statusEffects);

// True for any full status id in the client's Incapacitation range (223021-223028).
[[nodiscard]] constexpr bool IsPartIncapacitationStatusId(std::uint32_t fullStatusId)
{
    return fullStatusId > kPartIncapacitationStatusBase && fullStatusId <= kPartIncapacitationStatusBase + kMobPartCount;
}

// Damage counters and the broken-once mask (server mask order). Reset on respawn only.
struct MobPartState
{
    std::array<std::uint32_t, kMobPartCount> damage{};
    std::uint8_t                             brokenMask = 0U;
};

// Adds the hit to the part's counter. At the break share the counter resets to 0,
// the broken-once bit is set and the result is true.
[[nodiscard]] bool AccumulatePartDamage(
    MobPartState& state,
    MobPart       part,
    std::uint32_t amount,
    std::uint32_t hpMax);

// The 0x0144 breakage byte: the sub-stat bit of every incapacitated part.
[[nodiscard]] std::uint8_t BreakageByte(const StatusEffectContainer& statusEffects);

// Server-order mask of the parts a TP move needs, from keywords in its action name.
// Keywords match whole words, case-insensitively, with words split on non-letters; a
// few keywords also accept the regular "s" plural. A move tied to both arms or both
// special sides needs both bits.
[[nodiscard]] std::uint8_t NeededParts(std::string_view skillName);

// Server-order mask of the parts currently incapacitated (part 1 never is).
[[nodiscard]] std::uint8_t IncapacitatedMask(const StatusEffectContainer& statusEffects);

// True while any part the move needs is incapacitated.
[[nodiscard]] constexpr bool SkillBlockedByParts(std::uint8_t neededParts, std::uint8_t incapacitatedMask)
{
    return (neededParts & incapacitatedMask) != 0U;
}

// A race's server part mask and, per part, the xtx_text_partsName row that names it in
// the 30303 and 30112 combat rows (0 for the body, which has no break row).
struct RacePartInfo
{
    std::uint8_t                            mask = kDefaultMobPartsMask;
    std::array<std::uint8_t, kMobPartCount> nameRows{};
};

// Part data per mob_race_id.
using RacePartMasks = std::map<std::uint32_t, RacePartInfo>;

// Decodes data/mob_race_parts.yaml. Throws std::runtime_error on malformed input.
[[nodiscard]] RacePartMasks DecodeRacePartMasks(std::string_view yamlText);

// Replaces the table PartsForRace reads. Called at population startup, before battle dispatch.
void SetRacePartMasks(RacePartMasks masks);

// Races without an entry, and an empty table, use kDefaultMobPartsMask.
[[nodiscard]] std::uint8_t PartsForRace(std::uint32_t raceId);

// The part's name row for the race, or 0 when the race lacks the part.
[[nodiscard]] std::uint8_t PartNameRow(std::uint32_t raceId, MobPart part);

} // namespace bahamut::map
