#include "player_init.h"

#include "data/enums/command.h"

#include "actor_property.h"
#include "command/command_acquisition.h"
#include "gathering/gathering_point.h"
#include "inventory/item_persistence.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "quest_journal.h"
#include "status_effect_container.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr std::string_view kPlayerInitTarget = "/_init";
inline constexpr std::string_view kCharaStateAtQuicklyForAllTarget =
    "charaWork/stateAtQuicklyForAll";
// Percent rows for hash 0x0db5a5bf. The inn split is read from two captured inn arrivals.
// xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv
inline constexpr std::uint8_t                     kBazaarTax                             = 10;
inline constexpr std::uint8_t                     kLowBazaarTax                          = 5;
inline constexpr std::uint8_t                     kVisibleProperty                       = 1;
inline constexpr std::uint16_t                    kInitialTp                             = 0;
inline constexpr std::uint8_t                     kInitialNegotiationFlag                = 1;
inline constexpr std::uint16_t                    kDefaultMaxCommandRecastTime           = 1;
inline constexpr std::uint16_t                    kDefaultGeneralParameterVisibility     = 1;
inline constexpr std::uint16_t                    kDefaultGeneralParameter3              = 1;
inline constexpr float                            kCastGaugeSpeed0                       = 1.0F;
inline constexpr float                            kCastGaugeSpeed1                       = 0.25F;
inline constexpr float                            kForceControlFloat0                    = 1.0F;
inline constexpr float                            kForceControlFloat1                    = 1.0F;
inline constexpr std::uint16_t                    kForceControlInt16Default              = 0xFFFF;
inline constexpr std::uint8_t                     kGiftCount1                            = 5;
inline constexpr std::uint32_t                    kDepictionJudge                        = 0xA0F50911U;
inline constexpr std::uint8_t                     kBazaarModeSellSingle                  = 11;
inline constexpr std::uint8_t                     kBazaarModeSellPartialStack            = 12;
inline constexpr std::uint8_t                     kBazaarModeSellFullStack               = 13;
inline constexpr std::uint8_t                     kBazaarModeSeekItem                    = 20;
inline constexpr std::uint8_t                     kBazaarModeSeekRepair                  = 30;
inline constexpr std::size_t                      kDefaultAdditionalCommandAcquiredCount = 36;
inline constexpr std::size_t                      kDefaultCommandCategoryCount           = 64;
inline constexpr std::array<bahamut::Command, 16> kStarterCommandIds                     = {
    bahamut::Command::ActiveMode,
    bahamut::Command::ActiveMode,
    bahamut::Command::PassiveMode,
    bahamut::Command::CombinationStart,
    bahamut::Command::CommandCancel21005,
    bahamut::Command::CommandCancel21006,
    bahamut::Command::Item,
    bahamut::Command::Equip,
    bahamut::Command::EquipAbility,
    bahamut::Command::BonusPoint,
    bahamut::Command::ChangeEquipSet,
    bahamut::Command::PartyTarget,
    bahamut::Command::Craft22001,
    bahamut::Command::Craft22013,
    bahamut::Command::Parley,
    bahamut::Command::Craft22015,
};

[[nodiscard]] std::uint32_t mainSkillExperience(const CharacterCore& character)
{
    if (character.parameters.mainSkill == kNoClassId)
    {
        return 0;
    }

    std::optional<std::uint32_t> experience =
        character.classExperience.GetExperienceForClassId(character.parameters.mainSkill);
    return experience.value_or(0);
}

[[nodiscard]] std::uint16_t generalParameterValue(
    const CharacterCore& character,
    std::size_t          index)
{
    if (index < 3 && character.battleTemp.generalParameters[index] == 0)
    {
        return kDefaultGeneralParameterVisibility;
    }

    if (index == 3 && character.battleTemp.generalParameters[index] == 0)
    {
        return kDefaultGeneralParameter3;
    }

    return character.battleTemp.generalParameters[index];
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildGeneralParameterProperties(
    const CharacterCore&          character,
    const PlayerInitSessionFacts& facts)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(kCharacterGeneralParameterCount);

    for (std::size_t index = 0; index < kCharacterGeneralParameterCount; ++index)
    {
        std::uint16_t value = generalParameterValue(character, index);
        if (index == 17 && facts.sheetAttack.has_value())
        {
            value = *facts.sheetAttack;
        }
        else if (index == 18 && facts.sheetDefense.has_value())
        {
            value = *facts.sheetDefense;
        }
        if (value != 0)
        {
            values.push_back(UInt16Property(
                std::string("charaWork.battleTemp.generalParameter[") + std::to_string(index) + "]",
                value));
        }
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildStatusShownTimeProperties(
    const CharacterCore&         character,
    std::uint32_t                currentUnixTimeUtc,
    const StatusEffectContainer* statusEffects)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(std::min(character.statusEffects.size(),
                            protocol::map::kSetActorStatusAllCount));

    std::size_t presentedSlot = 0;
    for (const CharacterStatusEffect& effect : character.statusEffects)
    {
        if (!effect.PresentedStatusId().has_value())
        {
            continue;
        }
        if (presentedSlot >= protocol::map::kSetActorStatusAllCount)
        {
            break;
        }
        values.push_back(UInt32Property(
            std::string("charaWork.statusShownTime[") +
                std::to_string(presentedSlot) + "]",
            StatusShownTime(statusEffects, effect, std::uint64_t{ currentUnixTimeUtc } * 1000U)));
        ++presentedSlot;
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildCoreProperties(
    const CharacterCore&          character,
    std::uint32_t                 currentUnixTimeUtc,
    const PlayerInitSessionFacts& facts = {})
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(
        19 + kCharacterGeneralParameterCount + std::min(character.statusEffects.size(), protocol::map::kSetActorStatusAllCount));
    values.push_back(ByteProperty("charaWork.eventSave.bazaarTax", BazaarTaxPercent(facts.lowBazaarTax)));
    values.push_back(Float32Property("charaWork.battleSave.potencial", PlayerPotencial(character.parameters.mainSkillLevel)));
    values.push_back(ByteProperty("charaWork.property[0]", kVisibleProperty));
    values.push_back(ByteProperty("charaWork.property[1]", kVisibleProperty));
    values.push_back(ByteProperty("charaWork.property[2]", kVisibleProperty));
    values.push_back(ByteProperty("charaWork.property[4]", kVisibleProperty));
    values.push_back(UInt16Property("charaWork.parameterSave.hp[0]", character.parameters.hp));
    values.push_back(UInt16Property("charaWork.parameterSave.hpMax[0]", character.parameters.hpMax));
    values.push_back(UInt16Property("charaWork.parameterSave.mp", character.parameters.mp));
    values.push_back(UInt16Property("charaWork.parameterSave.mpMax", character.parameters.mpMax));
    values.push_back(UInt16Property("charaWork.parameterTemp.tp", kInitialTp));
    values.push_back(ByteProperty(
        "charaWork.parameterSave.state_mainSkill[0]",
        ClassIdValue<std::uint8_t>(character.parameters.mainSkill)));
    // Retail carries slot 2 alongside slot 0 on chara property init.
    values.push_back(ByteProperty(
        "charaWork.parameterSave.state_mainSkill[2]",
        ClassIdValue<std::uint8_t>(character.parameters.mainSkill)));
    values.push_back(UInt16Property(
        "charaWork.parameterSave.state_mainSkillLevel",
        character.parameters.mainSkillLevel));

    const std::vector<protocol::map::SetActorPropertyValue> statusShownTimeProperties =
        buildStatusShownTimeProperties(character, currentUnixTimeUtc, facts.statusEffects);
    values.insert(
        values.end(),
        statusShownTimeProperties.begin(),
        statusShownTimeProperties.end());

    const std::vector<protocol::map::SetActorPropertyValue> generalParameterProperties =
        buildGeneralParameterProperties(character, facts);
    values.insert(
        values.end(),
        generalParameterProperties.begin(),
        generalParameterProperties.end());

    values.push_back(Float32Property("charaWork.battleTemp.castGauge_speed[0]", kCastGaugeSpeed0));
    values.push_back(Float32Property("charaWork.battleTemp.castGauge_speed[1]", kCastGaugeSpeed1));

    if (character.parameters.mainSkill != kNoClassId)
    {
        const std::string skillPointPropertyName =
            std::string("charaWork.battleSave.skillPoint[") + std::to_string(static_cast<unsigned int>(ClassIdValue<std::uint8_t>(character.parameters.mainSkill) - 1)) + "]";
        values.push_back(UInt32Property(
            skillPointPropertyName,
            mainSkillExperience(character)));
    }

    values.push_back(ByteProperty(
        "charaWork.commandBorder",
        static_cast<std::uint8_t>(kCharacterHotbarCommandBorder)));
    values.push_back(ByteProperty("charaWork.battleSave.negotiationFlag[0]", kInitialNegotiationFlag));
    values.push_back(UInt16Property("charaWork.eventTemp.linkshellIcon[0]", character.activeLinkshellCrest));
    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildStarterCommandProperties(
    const CharacterCore&                                       character,
    const std::array<protocol::map::SetActorPropertyValue, 4>& contextualCommands)
{
    const bool hasParley =
        std::find(character.acquiredCommands.begin(), character.acquiredCommands.end(), static_cast<std::uint32_t>(bahamut::Command::Parley)) !=
        character.acquiredCommands.end();

    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(kStarterCommandIds.size() + 2);

    for (std::size_t index = 0; index < kStarterCommandIds.size(); ++index)
    {
        // The index is the client's own command slot, so Parley is skipped and
        // never removed: dropping it would shift every slot after it.
        if (index == kParleyStarterSlot && !hasParley)
        {
            continue;
        }

        values.push_back(UInt32Property(
            std::string("charaWork.command[") + std::to_string(index) + "]",
            index == kSynthesizeStarterSlot
                ? SynthesizeStarterCommand(character.parameters.mainSkill)
                : kCharacterHotbarCommandPrefix | static_cast<std::uint32_t>(kStarterCommandIds[index])));
    }

    values.push_back(contextualCommands[0]);
    values.push_back(contextualCommands[1]);
    return values;
}

[[nodiscard]] std::vector<CharacterHotbarEntry> sortedHotbarEntries(const CharacterCore& character)
{
    std::vector<CharacterHotbarEntry> entries = character.hotbar.entries;
    std::sort(
        entries.begin(),
        entries.end(),
        [](const CharacterHotbarEntry& left, const CharacterHotbarEntry& right)
        {
            return left.hotbarSlot < right.hotbarSlot;
        });
    return entries;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildHotbarProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(character.hotbar.entries.size() * 4);

    std::vector<CharacterHotbarEntry> entries = sortedHotbarEntries(character);

    for (const CharacterHotbarEntry& entry : entries)
    {
        const std::uint16_t commandSlot =
            static_cast<std::uint16_t>(character.hotbar.commandBorder + entry.hotbarSlot);

        values.push_back(UInt32Property(
            std::string("charaWork.command[") + std::to_string(commandSlot) + "]",
            entry.PackedCommand()));
        values.push_back(UInt16Property(
            std::string("charaWork.parameterTemp.maxCommandRecastTime[") + std::to_string(entry.hotbarSlot) + "]",
            entry.maxRecastSeconds != 0 ? entry.maxRecastSeconds : kDefaultMaxCommandRecastTime));
        values.push_back(UInt32Property(
            std::string("charaWork.parameterSave.commandSlot_recastTime[") + std::to_string(entry.hotbarSlot) + "]",
            entry.recastTime));

        if (const std::optional<std::uint16_t> acquiredIndex = CommandAcquiredIndex(entry.commandId);
            acquiredIndex.has_value())
        {
            values.push_back(CommandAcquiredProperty(*acquiredIndex));
        }
    }

    return values;
}

// Acquisition is independent of hotbar placement. Keep the learned set in the
// init group and skip the ids the hotbar already flagged.
[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildLearnedCommandAcquiredProperties(
    const CharacterCore&           character,
    std::span<const std::uint32_t> learnedCommandIds)
{
    std::vector<std::uint16_t> flagged;
    flagged.reserve(character.hotbar.entries.size() + learnedCommandIds.size());
    for (const CharacterHotbarEntry& entry : character.hotbar.entries)
    {
        if (const std::optional<std::uint16_t> acquiredIndex = CommandAcquiredIndex(entry.commandId);
            acquiredIndex.has_value())
        {
            flagged.push_back(*acquiredIndex);
        }
    }

    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(learnedCommandIds.size());
    for (const std::uint32_t commandId : learnedCommandIds)
    {
        const std::optional<std::uint16_t> acquiredIndex = CommandAcquiredIndex(commandId);
        if (!acquiredIndex.has_value() ||
            std::find(flagged.begin(), flagged.end(), *acquiredIndex) != flagged.end())
        {
            continue;
        }

        flagged.push_back(*acquiredIndex);
        values.push_back(CommandAcquiredProperty(*acquiredIndex));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildDefaultCommandCategoryProperties(
    const std::array<protocol::map::SetActorPropertyValue, 4>& contextualCommands)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(kDefaultCommandCategoryCount);

    for (std::size_t index = 0; index < kDefaultCommandCategoryCount; ++index)
    {
        if (index == 20 || index == 21)
        {
            values.push_back(contextualCommands[index == 20 ? 2 : 3]);
            continue;
        }
        values.push_back(ByteProperty(
            std::string("charaWork.commandCategory[") + std::to_string(index) + "]",
            kCharacterHotbarCommandCategory));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildDefaultCommandAcquiredProperties(const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(kDefaultAdditionalCommandAcquiredCount);

    for (const JobAction& action : JobActions())
    {
        values.push_back(JobActionAcquiredProperty(action,
                                                   std::ranges::find(character.acquiredCommands, action.commandId) != character.acquiredCommands.end()));
    }
    values.push_back(FingerprintsAcquiredProperty(
        std::ranges::find(character.acquiredCommands, kFingerprintsCommandId) != character.acquiredCommands.end()));

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildDefaultCommandCompatibilityProperties(
    const std::optional<AdditionalActionLayout>& layout)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(kCommandCompatibilitySlotCount);

    for (std::size_t index = 0; index < kCommandCompatibilitySlotCount; ++index)
    {
        values.push_back(ByteProperty(
            std::string("charaWork.parameterSave.commandSlot_compatibility[") + std::to_string(index) + "]",
            layout.has_value() ? layout->compatibility[index] : std::uint8_t{ 1 }));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildRecastTimerProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(character.hotbar.entries.size());

    std::vector<CharacterHotbarEntry> entries = sortedHotbarEntries(character);

    for (const CharacterHotbarEntry& entry : entries)
    {
        if (entry.recastTime == 0)
        {
            continue;
        }

        values.push_back(UInt32Property(
            std::string("charaWork.parameterSave.commandSlot_recastTime[") + std::to_string(entry.hotbarSlot) + "]",
            entry.recastTime));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildSystemProperties(const AdditionalActionLayout& layout)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(8);
    values.push_back(Float32Property(
        "charaWork.parameterTemp.forceControl_float_forClientSelf[0]",
        kForceControlFloat0));
    values.push_back(Float32Property(
        "charaWork.parameterTemp.forceControl_float_forClientSelf[1]",
        kForceControlFloat1));
    values.push_back(UInt16Property(
        "charaWork.parameterTemp.forceControl_int16_forClientSelf[0]",
        kForceControlInt16Default));
    values.push_back(UInt16Property(
        "charaWork.parameterTemp.forceControl_int16_forClientSelf[1]",
        kForceControlInt16Default));
    const auto additional = AdditionalActionProperties(layout);
    values.insert(values.end(), additional.begin(), additional.end());
    values.push_back(ByteProperty("charaWork.parameterTemp.giftCount[1]", kGiftCount1));
    values.push_back(UInt32Property("charaWork.depictionJudge", kDepictionJudge));
    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildQuestJournalProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(character.scenarioQuests.size());

    std::vector<CharacterScenarioQuest> scenarioQuests = character.scenarioQuests;
    std::sort(
        scenarioQuests.begin(),
        scenarioQuests.end(),
        [](const CharacterScenarioQuest& left, const CharacterScenarioQuest& right)
        {
            return left.slot < right.slot;
        });

    for (const CharacterScenarioQuest& quest : scenarioQuests)
    {
        values.push_back(UInt32Property(
            BuildQuestScenarioPropertyName(quest.slot),
            quest.PackedQuestId()));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildQuestProgressProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(
        (character.localGuildleves.size() * 4) + (character.regionalGuildleves.size() * 3));

    std::vector<CharacterLocalGuildleve> localGuildleves = character.localGuildleves;
    std::sort(
        localGuildleves.begin(),
        localGuildleves.end(),
        [](const CharacterLocalGuildleve& left, const CharacterLocalGuildleve& right)
        {
            return left.slot < right.slot;
        });

    for (const CharacterLocalGuildleve& guildleve : localGuildleves)
    {
        values.push_back(UInt32Property(
            std::string("playerWork.questGuildleve[") + std::to_string(guildleve.slot) + "]",
            guildleve.PackedQuestId()));
        for (auto& value : BuildLocalGuildleveWorkValues(guildleve.slot, &guildleve))
        {
            values.push_back(std::move(value));
        }
    }

    std::vector<CharacterRegionalGuildleve> regionalGuildleves = character.regionalGuildleves;
    std::sort(
        regionalGuildleves.begin(),
        regionalGuildleves.end(),
        [](const CharacterRegionalGuildleve& left, const CharacterRegionalGuildleve& right)
        {
            return left.slot < right.slot;
        });

    for (const CharacterRegionalGuildleve& guildleve : regionalGuildleves)
    {
        values.push_back(UInt16Property(
            std::string("work.guildleveId[") + std::to_string(guildleve.slot) + "]",
            guildleve.guildleveId));

        if (guildleve.abandoned)
        {
            values.push_back(ByteProperty(
                std::string("work.guildleveDone[") + std::to_string(guildleve.slot) + "]",
                1));
        }

        if (guildleve.completed)
        {
            values.push_back(ByteProperty(
                std::string("work.guildleveChecked[") + std::to_string(guildleve.slot) + "]",
                1));
        }
    }

    return values;
}

[[nodiscard]] bool isRetailBazaarMode(std::uint8_t bazaarMode)
{
    return bazaarMode == kBazaarModeSellSingle || bazaarMode == kBazaarModeSellPartialStack || bazaarMode == kBazaarModeSellFullStack || bazaarMode == kBazaarModeSeekItem;
}

[[nodiscard]] bool hasBazaarMode(
    const CharacterCore& character,
    bool (*predicate)(std::uint8_t))
{
    const CharacterItemPackage* bazaarPackage =
        FindCharacterItemPackage(character, kCharacterItemPackageBazaar);
    if (bazaarPackage == nullptr)
    {
        return false;
    }

    for (const CharacterInventoryItem& item : bazaarPackage->items)
    {
        if (item.dealing.has_value() && predicate(item.dealing->bazaarMode))
        {
            return true;
        }
    }

    return false;
}

[[nodiscard]] bool isRepairBazaarMode(std::uint8_t bazaarMode)
{
    return bazaarMode == kBazaarModeSeekRepair;
}

[[nodiscard]] bool hasMeldRequestItems(const CharacterCore& character)
{
    const CharacterItemPackage* meldRequestPackage =
        FindCharacterItemPackage(character, kCharacterItemPackageMeldRequest);
    return meldRequestPackage != nullptr && !meldRequestPackage->items.empty();
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildBazaarProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(4);

    if (character.bazaar.repairType != 0)
    {
        values.push_back(ByteProperty(
            "charaWork.eventSave.repairType",
            character.bazaar.repairType));
    }

    if (hasBazaarMode(character, isRetailBazaarMode))
    {
        values.push_back(ByteProperty("charaWork.eventTemp.bazaarRetail", 1));
    }

    if (hasBazaarMode(character, isRepairBazaarMode))
    {
        values.push_back(ByteProperty("charaWork.eventTemp.bazaarRepair", 1));
    }

    if (hasMeldRequestItems(character))
    {
        values.push_back(ByteProperty("charaWork.eventTemp.bazaarMateria", 1));
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildNpcLinkshellProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(character.npcLinkshells.size() * 2);

    std::vector<CharacterNpcLinkshell> npcLinkshells = character.npcLinkshells;
    std::sort(
        npcLinkshells.begin(),
        npcLinkshells.end(),
        [](const CharacterNpcLinkshell& left, const CharacterNpcLinkshell& right)
        {
            return left.npcLinkshellId < right.npcLinkshellId;
        });

    for (const CharacterNpcLinkshell& npcLinkshell : npcLinkshells)
    {
        if (npcLinkshell.isCalling)
        {
            values.push_back(ByteProperty(
                std::string("playerWork.npcLinkshellChatCalling[") + std::to_string(npcLinkshell.npcLinkshellId) + "]",
                1));
        }

        if (npcLinkshell.isExtra)
        {
            values.push_back(ByteProperty(
                std::string("playerWork.npcLinkshellChatExtra[") + std::to_string(npcLinkshell.npcLinkshellId) + "]",
                1));
        }
    }

    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildExpBonusProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(1);
    values.push_back(Float32Property(
        "playerWork.restBonusExpRate",
        character.restBonusExpRate));
    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildIdentityProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(5);
    values.push_back(ByteProperty("playerWork.tribe", character.tribe));
    values.push_back(ByteProperty("playerWork.guardian", character.guardian));
    values.push_back(ByteProperty("playerWork.birthdayMonth", character.birthMonth));
    values.push_back(ByteProperty("playerWork.birthdayDay", character.birthDay));
    values.push_back(ByteProperty("playerWork.initialTown", character.initialTown));
    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildCharaStateAtQuicklyForAllProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(5);
    values.push_back(UInt16Property("charaWork.parameterSave.hp[0]", character.parameters.hp));
    values.push_back(UInt16Property("charaWork.parameterSave.hpMax[0]", character.parameters.hpMax));
    values.push_back(UInt16Property("charaWork.parameterSave.mp", character.parameters.mp));
    values.push_back(UInt16Property("charaWork.parameterSave.mpMax", character.parameters.mpMax));
    values.push_back(UInt16Property("charaWork.parameterTemp.tp", kInitialTp));
    return values;
}

[[nodiscard]] std::vector<protocol::map::SetActorPropertyValue> buildPlayerStateAtQuicklyForAllProperties(
    const CharacterCore& character)
{
    std::vector<protocol::map::SetActorPropertyValue> values;
    values.reserve(5);
    values.push_back(UInt16Property("charaWork.parameterSave.hp[0]", character.parameters.hp));
    values.push_back(UInt16Property("charaWork.parameterSave.hpMax[0]", character.parameters.hpMax));
    values.push_back(ByteProperty(
        "charaWork.parameterSave.state_mainSkill[0]",
        ClassIdValue<std::uint8_t>(character.parameters.mainSkill)));
    values.push_back(ByteProperty(
        "charaWork.parameterSave.state_mainSkill[2]",
        ClassIdValue<std::uint8_t>(character.parameters.mainSkill)));
    values.push_back(UInt16Property(
        "charaWork.parameterSave.state_mainSkillLevel",
        character.parameters.mainSkillLevel));
    return values;
}

void appendPropertyGroup(
    std::vector<protocol::map::SetActorPropertyValue>& values,
    std::vector<PlayerInitEntryKind>&                  kinds,
    PlayerInitEntryKind                                kind,
    std::vector<protocol::map::SetActorPropertyValue>  group)
{
    values.reserve(values.size() + group.size());
    kinds.reserve(kinds.size() + group.size());

    for (protocol::map::SetActorPropertyValue& value : group)
    {
        values.push_back(std::move(value));
        kinds.push_back(kind);
    }
}

[[nodiscard]] bool addPropertyPackets(
    PlayerInitPlan&                                       plan,
    std::span<const protocol::map::SetActorPropertyValue> values,
    std::span<const PlayerInitEntryKind>                  kinds,
    std::string_view                                      target,
    std::uint32_t                                         actorId,
    bool                                                  hasMoreAfter)
{
    if (values.size() != kinds.size())
    {
        plan.entries.clear();
        plan.error = PlayerInitError::PacketBuildFailed;
        return false;
    }

    std::size_t start = 0;
    while (start < values.size())
    {
        std::size_t                        end         = start;
        std::size_t                        lastGoodEnd = start;
        std::optional<protocol::SubPacket> lastGoodPacket;

        while (end < values.size())
        {
            ++end;
            const bool                         isMore = end < values.size() || hasMoreAfter;
            std::optional<protocol::SubPacket> candidate =
                protocol::map::BuildSetActorPropertyValuesPacket(
                    actorId,
                    target,
                    values.subspan(start, end - start),
                    isMore);
            if (!candidate.has_value())
            {
                break;
            }

            lastGoodEnd    = end;
            lastGoodPacket = std::move(candidate);
        }

        if (!lastGoodPacket.has_value())
        {
            plan.entries.clear();
            plan.error = PlayerInitError::PacketBuildFailed;
            return false;
        }

        plan.entries.push_back({ kinds[start], std::move(lastGoodPacket) });
        start = lastGoodEnd;
    }

    return true;
}

} // namespace

std::uint8_t BazaarTaxPercent(const bool lowBazaarTax) noexcept
{
    return lowBazaarTax ? kLowBazaarTax : kBazaarTax;
}

protocol::map::SetActorPropertyValue JobActionAcquiredProperty(const JobAction& action, bool learned)
{
    // Scalar booleans use one byte: xivl-decomp:docs/script/job-action-acquisition.md.
    return ByteProperty("charaWork.additionalCommandAcquired[" + std::to_string(action.additionalIndex) + "]", learned ? 1 : 0);
}

protocol::map::SetActorPropertyValue FingerprintsAcquiredProperty(bool learned)
{
    return ByteProperty("charaWork.additionalCommandAcquired[35]", learned ? 1 : 0);
}

std::optional<std::uint16_t> CommandAcquiredIndex(std::uint32_t commandId)
{
    const std::uint16_t maskedCommandId = static_cast<std::uint16_t>(commandId);
    if (IsUnknownAcquirableCommand(maskedCommandId) || maskedCommandId < kCommandAcquiredBase ||
        maskedCommandId - kCommandAcquiredBase >= kCommandAcquiredCount)
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(maskedCommandId - kCommandAcquiredBase);
}

protocol::map::SetActorPropertyValue CommandAcquiredProperty(std::uint16_t acquiredIndex)
{
    return ByteProperty(
        std::string("charaWork.commandAcquired[") + std::to_string(acquiredIndex) + "]",
        1);
}

bool PlayerInitEntry::HasPacket() const
{
    return packet.has_value();
}

bool PlayerInitPlan::Succeeded() const
{
    return error == PlayerInitError::None;
}

// Peers receive the charaWork core snapshot plus the bazaar group, which the
// client nameplate judge reads on other players; hotbar, command, and quest
// groups are the owning client's UI state.
PlayerInitPlan BuildPeerPlayerInitPlan(
    const CharacterCore&         character,
    std::uint32_t                currentUnixTimeUtc,
    const StatusEffectContainer* statusEffects,
    bool                         lowBazaarTax)
{
    PlayerInitPlan         plan;
    PlayerInitSessionFacts facts;
    facts.statusEffects = statusEffects;
    facts.lowBazaarTax  = lowBazaarTax;

    std::vector<protocol::map::SetActorPropertyValue> properties;
    std::vector<PlayerInitEntryKind>                  propertyKinds;
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::CorePropertyPacket,
        buildCoreProperties(character, currentUnixTimeUtc, facts));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::BazaarPropertyPacket,
        buildBazaarProperties(character));
    if (!addPropertyPackets(
            plan,
            properties,
            propertyKinds,
            kPlayerInitTarget,
            character.id,
            false))
    {
        return plan;
    }

    return plan;
}

std::array<protocol::map::SetActorPropertyValue, 2> AdditionalActionProperties(
    const AdditionalActionLayout& layout)
{
    return {
        ByteProperty("charaWork.parameterTemp.otherClassAbilityCount[0]", layout.count),
        ByteProperty("charaWork.parameterTemp.otherClassAbilityCount[1]", layout.capacity)
    };
}

std::uint32_t SynthesizeStarterCommand(ClassId classId)
{
    return classId >= ClassId::Crp && classId <= ClassId::Cul
               ? kCharacterHotbarCommandPrefix | static_cast<std::uint32_t>(bahamut::Command::Craft22001)
               : 0U;
}

std::array<protocol::map::SetActorPropertyValue, 4> ContextualCommandProperties(
    ClassId      classId,
    std::int32_t offhandToolKind,
    bool         fishingEnabled)
{
    constexpr std::int32_t kMinerOffhandToolKind      = 6104;
    constexpr std::int32_t kBotanistOffhandToolKind   = 6106;
    constexpr std::int32_t kFisherOffhandToolKind     = 6108;
    constexpr std::uint8_t kContextualCommandCategory = 6;
    std::uint32_t          primary                    = SynthesizeStarterCommand(classId);
    std::uint32_t          secondary                  = 0;
    if (classId == ClassId::Min)
    {
        primary = kCharacterHotbarCommandPrefix | gathering::kCommandMine;
        if (offhandToolKind == kMinerOffhandToolKind)
        {
            secondary = kCharacterHotbarCommandPrefix | gathering::kCommandQuarry;
        }
    }
    else if (classId == ClassId::Btn)
    {
        primary = kCharacterHotbarCommandPrefix | gathering::kCommandLog;
        if (offhandToolKind == kBotanistOffhandToolKind)
        {
            secondary = kCharacterHotbarCommandPrefix | gathering::kCommandHarvest;
        }
    }
    else if (classId == ClassId::Fsh && fishingEnabled)
    {
        primary = kCharacterHotbarCommandPrefix | gathering::kCommandFish;
        if (offhandToolKind == kFisherOffhandToolKind)
        {
            secondary = kCharacterHotbarCommandPrefix | gathering::kCommandSpearfish;
        }
    }
    return {
        UInt32Property("charaWork.command[20]", primary),
        UInt32Property("charaWork.command[21]", secondary),
        ByteProperty("charaWork.commandCategory[20]", primary != 0 ? kContextualCommandCategory : 0),
        ByteProperty("charaWork.commandCategory[21]", secondary != 0 ? kContextualCommandCategory : 0)
    };
}

float PlayerPotencial(const std::uint16_t level)
{
    // Row n holds base n + 1. xivl-client-scripts:docs/actor-potential-and-level-gap.md#calcpotencial
    constexpr std::array<std::uint16_t, 21> kBaseLevels = {
        1, 5, 9, 13, 18, 23, 28, 33, 38, 43, 48, 53, 58, 63, 68, 73, 78, 83, 88, 93, 98
    };
    const auto upper = std::upper_bound(kBaseLevels.begin(), kBaseLevels.end(), level);
    if (upper == kBaseLevels.begin())
    {
        return 1.0F;
    }
    const auto base = static_cast<double>(std::distance(kBaseLevels.begin(), upper));
    if (upper == kBaseLevels.end())
    {
        return static_cast<float>(base);
    }
    const std::uint16_t lower = *std::prev(upper);
    return static_cast<float>(base + static_cast<double>(level - lower) / static_cast<double>(*upper - lower));
}

std::optional<protocol::SubPacket> BuildPlayerPotencialPacket(const std::uint32_t actorId, const std::uint16_t level)
{
    const std::array values = { Float32Property("charaWork.battleSave.potencial", PlayerPotencial(level)) };
    return protocol::map::BuildSetActorPropertyValuesPacket(actorId, "charaWork/potencial", values);
}

PlayerInitPlan BuildInitialPlayerInitPlan(
    const CharacterCore&          character,
    std::uint32_t                 currentUnixTimeUtc,
    const PlayerInitSessionFacts& facts)
{
    PlayerInitPlan plan;

    if (std::any_of(character.hotbar.entries.begin(), character.hotbar.entries.end(), [](const CharacterHotbarEntry& entry)
                    {
                        return IsUnknownAcquirableCommand(entry.commandId);
                    }) ||
        std::any_of(facts.learnedCommandIds.begin(), facts.learnedCommandIds.end(), IsUnknownAcquirableCommand))
    {
        plan.error = PlayerInitError::InvalidCommandId;
        return plan;
    }

    std::vector<protocol::map::SetActorPropertyValue> journalProperties;
    std::vector<PlayerInitEntryKind>                  journalKinds;
    appendPropertyGroup(
        journalProperties,
        journalKinds,
        PlayerInitEntryKind::QuestJournalPropertyPackets,
        buildQuestJournalProperties(character));
    if (!journalProperties.empty() && !addPropertyPackets(
                                          plan,
                                          journalProperties,
                                          journalKinds,
                                          kQuestJournalTargetName,
                                          character.id,
                                          false))
    {
        return plan;
    }

    std::vector<protocol::map::SetActorPropertyValue> properties;
    std::vector<PlayerInitEntryKind>                  propertyKinds;
    const auto                                        contextualCommands = ContextualCommandProperties(
        character.parameters.mainSkill, facts.offhandToolKind, facts.fishingEnabled);
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::CorePropertyPacket,
        buildCoreProperties(character, currentUnixTimeUtc, facts));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::DefaultCommandPropertyPackets,
        buildStarterCommandProperties(character, contextualCommands));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::HotbarPropertyPackets,
        buildHotbarProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::HotbarPropertyPackets,
        buildLearnedCommandAcquiredProperties(character, facts.learnedCommandIds));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::DefaultCommandCategoryPropertyPackets,
        buildDefaultCommandCategoryProperties(contextualCommands));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::DefaultCommandAcquiredPropertyPackets,
        buildDefaultCommandAcquiredProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::DefaultCommandCompatibilityPropertyPackets,
        buildDefaultCommandCompatibilityProperties(facts.additionalActions));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::RecastTimerPropertyPackets,
        buildRecastTimerProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::SystemPropertyPacket,
        buildSystemProperties(facts.additionalActions.value_or(
            PrepareAdditionalActionLayout(character, CommandAcquisition{}))));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::QuestProgressPropertyPackets,
        buildQuestProgressProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::BazaarPropertyPacket,
        buildBazaarProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::NpcLinkshellPropertyPackets,
        buildNpcLinkshellProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::ExpBonusPropertyPacket,
        buildExpBonusProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::IdentityPropertyPacket,
        buildIdentityProperties(character));
    appendPropertyGroup(
        properties,
        propertyKinds,
        PlayerInitEntryKind::QuestProgressPropertyPackets,
        buildQuestJournalProperties(character));

    if (!addPropertyPackets(
            plan,
            properties,
            propertyKinds,
            kPlayerInitTarget,
            character.id,
            false))
    {
        return plan;
    }

    std::vector<protocol::map::SetActorPropertyValue> charaStateProperties;
    std::vector<PlayerInitEntryKind>                  charaStateKinds;
    appendPropertyGroup(
        charaStateProperties,
        charaStateKinds,
        PlayerInitEntryKind::CharaStateAtQuicklyForAllPacket,
        buildCharaStateAtQuicklyForAllProperties(character));
    if (!addPropertyPackets(
            plan,
            charaStateProperties,
            charaStateKinds,
            kCharaStateAtQuicklyForAllTarget,
            character.id,
            false))
    {
        return plan;
    }

    std::vector<protocol::map::SetActorPropertyValue> playerStateProperties;
    std::vector<PlayerInitEntryKind>                  playerStateKinds;
    appendPropertyGroup(
        playerStateProperties,
        playerStateKinds,
        PlayerInitEntryKind::PlayerStateAtQuicklyForAllPacket,
        buildPlayerStateAtQuicklyForAllProperties(character));
    if (!addPropertyPackets(
            plan,
            playerStateProperties,
            playerStateKinds,
            kCharaStateAtQuicklyForAllTarget,
            character.id,
            false))
    {
        return plan;
    }

    std::vector<protocol::map::SetActorPropertyValue> battleParameterProperties;
    std::vector<PlayerInitEntryKind>                  battleParameterKinds;
    appendPropertyGroup(
        battleParameterProperties,
        battleParameterKinds,
        PlayerInitEntryKind::BattleParameterPacket,
        buildGeneralParameterProperties(character, facts));
    // playerWork.isRemainBonusPoint (0xd22a70b1). xivl-captures:
    // studies/property-stream-hash-catalog/derived/property-records.csv
    // records 850, 1996, 3537, 4426, 5120 carry it 1 in the zone-in stream.
    appendPropertyGroup(
        battleParameterProperties,
        battleParameterKinds,
        PlayerInitEntryKind::BattleParameterPacket,
        { ByteProperty(
            "playerWork.isRemainBonusPoint",
            facts.hasUnspentBonusPoints ? std::uint8_t{ 1 } : std::uint8_t{ 0 }) });
    if (!addPropertyPackets(
            plan,
            battleParameterProperties,
            battleParameterKinds,
            protocol::map::kCharaBattleParameterName,
            character.id,
            false))
    {
        return plan;
    }

    return plan;
}

} // namespace bahamut::map
