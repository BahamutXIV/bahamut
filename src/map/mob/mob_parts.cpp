#include "mob_parts.h"

#include "actor/status_effect_container.h"
#include "mobskill.h"
#include "weapon_skill.h"
#include "yaml_parser.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

RacePartMasks               racePartMasks;
std::optional<MobPartRules> partRules;

const MobPartRules& Rules()
{
    if (!partRules)
    {
        throw std::runtime_error("mob part rules must be published before battle dispatch");
    }
    return *partRules;
}

char lowerAscii(const char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool isLetter(const char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool equalsIgnoreCase(const std::string_view token, const std::string_view word)
{
    return token.size() == word.size() &&
           std::equal(token.begin(), token.end(), word.begin(), [](const char a, const char b)
                      {
                          return lowerAscii(a) == b;
                      });
}

bool tokenMatches(const std::string_view token, const MobPartKeyword& keyword)
{
    if (equalsIgnoreCase(token, keyword.word))
    {
        return true;
    }
    return keyword.plural && token.size() == keyword.word.size() + 1U && lowerAscii(token.back()) == 's' &&
           equalsIgnoreCase(token.substr(0, keyword.word.size()), keyword.word);
}

std::uint8_t matchNeededParts(const std::string_view skillName, const std::vector<MobPartKeywordGroup>& groups)
{
    std::uint8_t mask  = 0U;
    std::size_t  start = 0U;
    while (start < skillName.size())
    {
        while (start < skillName.size() && !isLetter(skillName[start]))
        {
            ++start;
        }
        std::size_t end = start;
        while (end < skillName.size() && isLetter(skillName[end]))
        {
            ++end;
        }
        const std::string_view token = skillName.substr(start, end - start);
        start                        = end;
        if (token.empty())
        {
            continue;
        }
        for (const auto& group : groups)
        {
            for (const MobPartKeyword& keyword : group.words)
            {
                if (tokenMatches(token, keyword))
                {
                    mask = static_cast<std::uint8_t>(mask | group.mask);
                    break;
                }
            }
        }
    }
    return mask;
}

} // namespace

MobPartRules DecodeMobPartRules(const std::string_view yamlText)
{
    const auto root = yaml::Read(yamlText);
    yaml::Fields(root, { "break_share", "incapacitation_duration_ms", "weaponskills", "keyword_groups" });
    MobPartRules rules;
    rules.breakShare               = yaml::Required<double>(root, "break_share");
    rules.incapacitationDurationMs = yaml::Required<std::uint32_t>(root, "incapacitation_duration_ms");
    if (!std::isfinite(rules.breakShare) || rules.breakShare <= 0.0 || rules.breakShare > 1.0 ||
        rules.incapacitationDurationMs == 0U)
    {
        throw std::runtime_error("invalid part break share or incapacitation duration");
    }
    if (!root["weaponskills"].IsMap() || root["weaponskills"].size() == 0U ||
        !root["keyword_groups"].IsSequence() || root["keyword_groups"].size() == 0U)
    {
        throw std::runtime_error("part rules require weaponskills and keyword groups");
    }
    std::set<std::uint32_t> actions;
    for (const auto& entry : root["weaponskills"])
    {
        const auto id   = entry.first.as<std::uint32_t>();
        const int  part = entry.second.as<int>();
        if (FindWeaponSkill(id) == nullptr || !actions.insert(id).second || part < 2 || part > kMobPartCount)
        {
            throw std::runtime_error("invalid part weaponskill " + std::to_string(id));
        }
        rules.weaponskills.push_back({ id, static_cast<MobPart>(part) });
    }
    std::set<std::string> keywords;
    for (const auto& node : root["keyword_groups"])
    {
        yaml::Fields(node, { "parts", "words", "plurals" });
        if (!node["parts"].IsSequence() || node["parts"].size() == 0U ||
            !node["words"].IsSequence() || node["words"].size() == 0U ||
            (node["plurals"] && !node["plurals"].IsSequence()))
        {
            throw std::runtime_error("part keyword group requires parts and words");
        }
        MobPartKeywordGroup group;
        for (const auto& value : node["parts"])
        {
            const int part = value.as<int>();
            if (part < 2 || part > kMobPartCount || MaskHasPart(group.mask, static_cast<MobPart>(part)))
            {
                throw std::runtime_error("invalid keyword part");
            }
            group.mask = static_cast<std::uint8_t>(group.mask | PartMaskBit(static_cast<MobPart>(part)));
        }
        for (const auto& value : node["words"])
        {
            auto word = value.as<std::string>();
            if (word.empty() || !std::all_of(word.begin(), word.end(), [](const char c)
                                             {
                                                 return c >= 'a' && c <= 'z';
                                             }) ||
                !keywords.insert(word).second)
            {
                throw std::runtime_error("invalid part keyword " + word);
            }
            group.words.push_back({ std::move(word), false });
        }
        if (node["plurals"])
        {
            for (const auto& value : node["plurals"])
            {
                const auto word  = value.as<std::string>();
                const auto found = std::find_if(group.words.begin(), group.words.end(), [&word](const MobPartKeyword& entry)
                                                {
                                                    return entry.word == word;
                                                });
                if (found == group.words.end() || found->plural)
                {
                    throw std::runtime_error("invalid plural keyword " + word);
                }
                found->plural = true;
            }
        }
        rules.keywordGroups.push_back(std::move(group));
    }
    for (const auto& skill : GetMobSkills())
    {
        rules.skillRequirements.emplace(skill.id, matchNeededParts(skill.name, rules.keywordGroups));
    }
    return rules;
}

void SetMobPartRules(MobPartRules rules)
{
    partRules = std::move(rules);
}

std::uint32_t PartIncapacitationDurationMs()
{
    return Rules().incapacitationDurationMs;
}

std::uint8_t NeededParts(const std::string_view skillName)
{
    return matchNeededParts(skillName, Rules().keywordGroups);
}

std::uint8_t NeededPartsForSkill(const std::uint32_t commandId)
{
    const auto& requirements = Rules().skillRequirements;
    const auto  found        = requirements.find(commandId);
    return found == requirements.end() ? 0U : found->second;
}

std::uint8_t IncapacitatedMask(const StatusEffectContainer& statusEffects)
{
    std::uint8_t mask = 0U;
    for (std::uint8_t part = 2U; part <= kMobPartCount; ++part)
    {
        const auto id = ToEffectId(PartIncapacitationStatusId(static_cast<MobPart>(part)) - kCharacterStatusEffectIdBase);
        if (statusEffects.Has(id))
        {
            mask = static_cast<std::uint8_t>(mask | PartMaskBit(static_cast<MobPart>(part)));
        }
    }
    return mask;
}

std::optional<MobPart> PartForWeaponSkill(const std::uint32_t commandId)
{
    const auto& skills = Rules().weaponskills;
    const auto  found  = std::find_if(
        skills.begin(),
        skills.end(),
        [commandId](const WeaponSkillPart& entry)
        {
            return entry.commandId == commandId;
        });
    if (found == skills.end())
    {
        return std::nullopt;
    }
    return found->part;
}

bool AccumulatePartDamage(
    MobPartState&       state,
    const MobPart       part,
    const std::uint32_t amount,
    const std::uint32_t hpMax)
{
    std::uint32_t&      counter = state.damage[static_cast<std::size_t>(part) - 1U];
    const std::uint64_t total   = static_cast<std::uint64_t>(counter) + amount;
    if (static_cast<double>(total) < Rules().breakShare * static_cast<double>(hpMax))
    {
        counter = static_cast<std::uint32_t>(total);
        return false;
    }
    counter          = 0U;
    state.brokenMask = static_cast<std::uint8_t>(state.brokenMask | PartMaskBit(part));
    return true;
}

std::vector<CharacterStatusEffect> ClientStatusRows(const StatusEffectContainer& statusEffects)
{
    std::vector<CharacterStatusEffect> rows;
    for (const StatusEffect& live : statusEffects.Effects())
    {
        const std::uint32_t raw  = ToRawEffectId(live.id);
        const std::uint32_t full = raw >= kCharacterStatusEffectIdBase ? raw : kCharacterStatusEffectIdBase + raw;
        if (!IsPartIncapacitationStatusId(full))
        {
            rows.push_back(live.ToCharacterRow());
        }
    }
    return rows;
}

std::uint8_t BreakageByte(const StatusEffectContainer& statusEffects)
{
    // Part 1 is never incapacitated.
    std::uint8_t breakage = 0U;
    for (std::uint8_t part = 2U; part <= kMobPartCount; ++part)
    {
        const auto id = ToEffectId(PartIncapacitationStatusId(static_cast<MobPart>(part)) - kCharacterStatusEffectIdBase);
        if (statusEffects.Has(id))
        {
            breakage = static_cast<std::uint8_t>(breakage | PartBreakageBit(static_cast<MobPart>(part)));
        }
    }
    return breakage;
}

RacePartMasks DecodeRacePartMasks(const std::string_view yamlText)
{
    const auto root = yaml::Read(yamlText);
    yaml::Fields(root, { "races" });
    if (!root["races"].IsMap())
    {
        throw std::runtime_error("races must be a mapping");
    }
    RacePartMasks table;
    for (const auto& entry : root["races"])
    {
        const auto raceId  = entry.first.as<std::uint32_t>();
        const auto locator = "race " + std::to_string(raceId);
        if (!entry.second.IsMap() || entry.second.size() == 0)
        {
            throw std::runtime_error(locator + ": expected a nonempty part to name-row map");
        }
        RacePartInfo info;
        info.mask = PartMaskBit(MobPart::Body);
        for (const auto& partEntry : entry.second)
        {
            const int part    = partEntry.first.as<int>();
            const int nameRow = partEntry.second.as<int>();
            if (part < 2 || part > kMobPartCount)
            {
                throw std::runtime_error(locator + ": part " + std::to_string(part) + " outside 2..8");
            }
            if (nameRow < 1 || nameRow > 255)
            {
                throw std::runtime_error(locator + ": part " + std::to_string(part) + " name row outside 1..255");
            }
            info.mask                                          = static_cast<std::uint8_t>(info.mask | PartMaskBit(static_cast<MobPart>(part)));
            info.nameRows[static_cast<std::size_t>(part) - 1U] = static_cast<std::uint8_t>(nameRow);
        }
        if (!table.emplace(raceId, info).second)
        {
            throw std::runtime_error("duplicate race " + std::to_string(raceId));
        }
    }
    return table;
}

void SetRacePartMasks(RacePartMasks masks)
{
    racePartMasks = std::move(masks);
}

std::uint8_t PartsForRace(const std::uint32_t raceId)
{
    const auto found = racePartMasks.find(raceId);
    return found == racePartMasks.end() ? kDefaultMobPartsMask : found->second.mask;
}

std::uint8_t PartNameRow(const std::uint32_t raceId, const MobPart part)
{
    const auto found = racePartMasks.find(raceId);
    return found == racePartMasks.end() ? 0U : found->second.nameRows[static_cast<std::size_t>(part) - 1U];
}

} // namespace bahamut::map
