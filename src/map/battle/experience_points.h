#pragma once

#include <cstdint>

namespace bahamut::map
{

enum class ExperienceDifficulty
{
    EasyPrey,
    DecentChallenge,
    EvenMatch,
    Tough,
    VeryTough
};

struct ExperienceChainState
{
    // Next displayed chain number, saturating at 255; zero is unseeded. Bonus and
    // window hold at the fifth tier past it.
    std::uint8_t  stage          = 0;
    std::uint64_t deadlineMillis = 0;
};

struct ExperiencePointsInput
{
    std::uint16_t        playerLevel = 1;
    std::uint16_t        mobLevel    = 1;
    std::uint8_t         partySize   = 1;
    std::uint32_t        restedPool  = 0;
    std::uint64_t        nowMillis   = 0;
    ExperienceChainState chain;
    // Extra mobs linked to this kill; zero when unlinked.
    std::uint8_t linkCount = 0;
    // Well Fed bonus percent, read from the live Well Fed magnitude.
    std::uint8_t foodBonusPercent = 0;
};

struct ExperiencePointsResult
{
    std::uint16_t        baseValue      = 0;
    ExperienceDifficulty difficulty     = ExperienceDifficulty::EasyPrey;
    std::uint32_t        base           = 0;
    std::uint8_t         chainPercent   = 0;
    std::uint8_t         linkPercent    = 0;
    std::uint8_t         foodPercent    = 0;
    std::uint32_t        total          = 0;
    std::uint32_t        restedConsumed = 0;
    ExperienceChainState chain;
    // Chain number this kill reached and its next window; zero when no chain was active.
    std::uint8_t  chainNumber        = 0;
    std::uint16_t chainWindowSeconds = 0;
};

[[nodiscard]] std::uint8_t GetLinkBonus(std::uint8_t linkCount) noexcept;

[[nodiscard]] std::uint16_t GetBaseExperienceValue(
    std::uint16_t playerLevel,
    std::uint16_t mobLevel) noexcept;

[[nodiscard]] ExperienceDifficulty ExperienceDifficultyFor(
    std::uint16_t baseValue) noexcept;

[[nodiscard]] std::uint32_t SoloExperienceCap(std::uint16_t playerLevel) noexcept;

[[nodiscard]] std::uint32_t PartyExperienceCap(
    std::uint16_t playerLevel,
    std::uint8_t  partySize) noexcept;

// Solo base EXP as if the level cap awarded none; level 50 keeps its level-difference value.
[[nodiscard]] std::uint32_t BaseExperienceBeforeLevelCap(
    std::uint16_t playerLevel,
    std::uint16_t mobLevel) noexcept;

[[nodiscard]] ExperiencePointsResult CalculateExperiencePoints(
    const ExperiencePointsInput& input) noexcept;

} // namespace bahamut::map
