#include "parameter_data.h"

#include "actor/character_persistence.h"
#include "class_id.h"
#include "hash/murmur2.h"
#include "inventory/timed_item_effect.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"

#include "data/enums/grand_company.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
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

inline constexpr std::size_t kSkillArrayCount = 52;
inline constexpr std::size_t kSkillValueSize  = sizeof(std::uint16_t);

// Fencing, club, and shield have no class level; retail 1.23b caps them at 50.
inline constexpr std::uint8_t kSkillIdFencing = 5;
inline constexpr std::uint8_t kSkillIdClub    = 6;
inline constexpr std::uint8_t kSkillIdShield  = 10;

inline constexpr std::array<ClassId, 18> kClassIds = {
    ClassId::Pug,
    ClassId::Gla,
    ClassId::Mrd,
    ClassId::Arc,
    ClassId::Lnc,
    ClassId::Thm,
    ClassId::Cnj,
    ClassId::Crp,
    ClassId::Bsm,
    ClassId::Arm,
    ClassId::Gsm,
    ClassId::Ltw,
    ClassId::Wvr,
    ClassId::Alc,
    ClassId::Cul,
    ClassId::Min,
    ClassId::Btn,
    ClassId::Fsh
};

inline constexpr std::array<std::uint8_t, 21> kCappedSkillIds = {
    static_cast<std::uint8_t>(ClassId::Pug),
    static_cast<std::uint8_t>(ClassId::Gla),
    static_cast<std::uint8_t>(ClassId::Mrd),
    kSkillIdFencing,
    kSkillIdClub,
    static_cast<std::uint8_t>(ClassId::Arc),
    static_cast<std::uint8_t>(ClassId::Lnc),
    kSkillIdShield,
    static_cast<std::uint8_t>(ClassId::Thm),
    static_cast<std::uint8_t>(ClassId::Cnj),
    static_cast<std::uint8_t>(ClassId::Crp),
    static_cast<std::uint8_t>(ClassId::Bsm),
    static_cast<std::uint8_t>(ClassId::Arm),
    static_cast<std::uint8_t>(ClassId::Gsm),
    static_cast<std::uint8_t>(ClassId::Ltw),
    static_cast<std::uint8_t>(ClassId::Wvr),
    static_cast<std::uint8_t>(ClassId::Alc),
    static_cast<std::uint8_t>(ClassId::Cul),
    static_cast<std::uint8_t>(ClassId::Min),
    static_cast<std::uint8_t>(ClassId::Btn),
    static_cast<std::uint8_t>(ClassId::Fsh)
};

[[nodiscard]] std::vector<std::uint8_t> makeEmptySkillBytes()
{
    return std::vector<std::uint8_t>(kSkillArrayCount * kSkillValueSize, 0);
}

void WriteUInt16(std::vector<std::uint8_t>& bytes, std::size_t valueIndex, std::uint16_t value)
{
    const std::size_t offset = valueIndex * kSkillValueSize;
    bytes[offset]            = static_cast<std::uint8_t>(value & 0xFF);
    bytes[offset + 1]        = static_cast<std::uint8_t>((value >> 8) & 0xFF);
}

void writeLevelForClass(
    std::vector<std::uint8_t>& bytes,
    ClassId                    classId,
    std::uint16_t              level)
{
    const std::uint8_t skillId = ClassIdValue<std::uint8_t>(classId);
    if (skillId == 0 || skillId > kSkillArrayCount)
    {
        return;
    }

    WriteUInt16(bytes, skillId - 1, level);
}

[[nodiscard]] std::vector<std::uint8_t> buildSkillLevelBytes(
    const CharacterClassLevels& levels)
{
    std::vector<std::uint8_t> bytes = makeEmptySkillBytes();
    writeLevelForClass(bytes, ClassId::Pug, levels.pug);
    writeLevelForClass(bytes, ClassId::Gla, levels.gla);
    writeLevelForClass(bytes, ClassId::Mrd, levels.mrd);
    writeLevelForClass(bytes, ClassId::Arc, levels.arc);
    writeLevelForClass(bytes, ClassId::Lnc, levels.lnc);
    writeLevelForClass(bytes, ClassId::Thm, levels.thm);
    writeLevelForClass(bytes, ClassId::Cnj, levels.cnj);
    writeLevelForClass(bytes, ClassId::Crp, levels.crp);
    writeLevelForClass(bytes, ClassId::Bsm, levels.bsm);
    writeLevelForClass(bytes, ClassId::Arm, levels.arm);
    writeLevelForClass(bytes, ClassId::Gsm, levels.gsm);
    writeLevelForClass(bytes, ClassId::Ltw, levels.ltw);
    writeLevelForClass(bytes, ClassId::Wvr, levels.wvr);
    writeLevelForClass(bytes, ClassId::Alc, levels.alc);
    writeLevelForClass(bytes, ClassId::Cul, levels.cul);
    writeLevelForClass(bytes, ClassId::Min, levels.min);
    writeLevelForClass(bytes, ClassId::Btn, levels.btn);
    writeLevelForClass(bytes, ClassId::Fsh, levels.fsh);
    return bytes;
}

// Matches retail 1.23b (s2c charaWork.battleSave.skillLevelCap,
// 11/11 captures).
[[nodiscard]] std::vector<std::uint8_t> buildSkillLevelCapBytes()
{
    std::vector<std::uint8_t> bytes = makeEmptySkillBytes();
    for (std::size_t index = 0; index < kSkillArrayCount; ++index)
    {
        WriteUInt16(bytes, index, 0x00FF);
    }

    for (std::uint8_t skillId : kCappedSkillIds)
    {
        if (skillId != 0 && skillId <= kSkillArrayCount)
        {
            WriteUInt16(bytes, skillId - 1, 50);
        }
    }

    return bytes;
}

[[nodiscard]] RequestedDataArgument makeRequestedDataString(std::string_view value)
{
    RequestedDataArgument argument;
    argument.type        = RequestedDataArgumentType::String;
    argument.stringValue = std::string(value);
    return argument;
}

[[nodiscard]] RequestedDataArgument makeRequestedDataNumber(std::uint32_t value)
{
    RequestedDataArgument argument;
    argument.type        = RequestedDataArgumentType::Number;
    argument.numberValue = static_cast<std::int32_t>(value);
    return argument;
}

struct ClampedBitWindow
{
    std::uint16_t from       = 0;
    std::uint16_t to         = 0;
    std::size_t   sliceBytes = 0;
};

// A window wider than the 0x7D running-byte budget is truncated to what fits
// rather than refused, and the echoed 'to' reports the truncation. Whether the
// client re-requests the remainder is unobserved.
[[nodiscard]] ClampedBitWindow clampBitWindow(
    std::uint16_t    from,
    std::uint16_t    to,
    std::uint16_t    domainBits,
    std::string_view targetName)
{
    ClampedBitWindow window;
    window.to   = std::min<std::uint16_t>(to, static_cast<std::uint16_t>(domainBits - 1));
    window.from = std::min<std::uint16_t>(from, window.to);

    const std::size_t maxBytes  = protocol::map::MaxSetActorPropertyBitfieldPayload(targetName);
    const std::size_t firstByte = window.from / 8U;
    window.sliceBytes           = window.to / 8U - firstByte + 1U;
    if (maxBytes != 0 && window.sliceBytes > maxBytes)
    {
        window.sliceBytes = maxBytes;
        window.to         = static_cast<std::uint16_t>((firstByte + maxBytes) * 8U - 1U);
    }

    return window;
}

// Slice byte 0 is array byte from / 8, so every bit keeps its position within its byte.
// xivl-decomp:docs/net/sync-writer-classes.md, ArrayPartial
template <typename BitPredicate>
[[nodiscard]] std::vector<std::uint8_t> packBits(
    const ClampedBitWindow& window,
    BitPredicate            isSet)
{
    std::vector<std::uint8_t> slice(window.sliceBytes, 0);
    for (std::uint32_t bit = window.from; bit <= window.to; ++bit)
    {
        if (!isSet(bit))
        {
            continue;
        }

        const std::size_t offset = bit - (window.from & ~7U);
        slice[offset / 8] |= static_cast<std::uint8_t>(1U << (offset % 8));
    }

    return slice;
}

[[nodiscard]] ParameterDataPlan buildBitfieldPlan(
    std::uint32_t                 characterId,
    std::string_view              targetName,
    std::string_view              propertyName,
    std::span<const std::uint8_t> slice,
    const ClampedBitWindow&       window)
{
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyBitfieldPacket(
            characterId,
            targetName,
            hash::MurmurHash2(propertyName),
            slice,
            protocol::map::kSetActorPropertyPageFinal,
            window.from,
            window.to);

    if (!packet.has_value())
    {
        return { ParameterDataError::PacketBuildFailed };
    }

    ParameterDataPlan plan;
    plan.bitfieldFrom = window.from;
    plan.bitfieldTo   = window.to;
    plan.clientSends.push_back(*packet);
    return plan;
}

} // namespace

bool ParameterDataPlan::Succeeded() const
{
    return error == ParameterDataError::None;
}

RequestedDataContract BuildRequestInformationRequestedDataContract(
    std::uint32_t requestedIndex)
{
    RequestedDataContract contract;
    contract.kind      = RequestedDataContractKind::ActiveGuildleve;
    contract.dataName  = std::string(kRequestedDataActiveGuildleveName);
    contract.arguments = {
        makeRequestedDataString(kRequestedDataPacketName),
        makeRequestedDataString(kRequestedDataActiveGuildleveName),
        makeRequestedDataNumber(requestedIndex),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0),
        makeRequestedDataNumber(0)
    };
    return contract;
}

RequestedDataContract BuildRequestQuestJournalDataContract(
    std::uint32_t questId,
    std::uint32_t questPhase)
{
    RequestedDataContract contract;
    contract.kind      = RequestedDataContractKind::QuestData;
    contract.dataName  = std::string(kRequestedDataQuestDataName);
    contract.arguments = {
        makeRequestedDataString(kRequestedDataPacketName),
        makeRequestedDataString(kRequestedDataQuestDataName),
        makeRequestedDataNumber(questId),
        makeRequestedDataNumber(questPhase)
    };
    return contract;
}

RequestedDataContract BuildRequestQuestJournalMapContract(std::uint32_t questId)
{
    RequestedDataContract contract;
    contract.kind      = RequestedDataContractKind::QuestMap;
    contract.dataName  = std::string(kRequestedDataQuestMapName);
    contract.arguments = {
        makeRequestedDataString(kRequestedDataPacketName),
        makeRequestedDataString(kRequestedDataQuestMapName),
        makeRequestedDataNumber(questId)
    };
    contract.hasSourceBackedQuestMapPayload = false;
    return contract;
}

ParameterDataPlan BuildCharaExperienceParameterData(
    const CharacterCore& character,
    std::uint8_t         currentStep,
    std::size_t          currentPosition)
{
    const std::uint8_t              step        = currentStep == 1 ? 1 : 0;
    const std::vector<std::uint8_t> sourceBytes = step == 0
                                                      ? buildSkillLevelBytes(character.classLevels)
                                                      : buildSkillLevelCapBytes();
    const std::size_t               position    = currentPosition < sourceBytes.size() ? currentPosition : 0;
    const std::size_t               length      = std::min(kCharaExperienceChunkSize, sourceBytes.size() - position);

    // Retail capture evidence sends the sequential tail as each subsequent chunk
    // (skillLevel chunk 2 = the zero tail, not a repeat of the head).
    std::span<const std::uint8_t> chunk =
        std::span<const std::uint8_t>(sourceBytes).subspan(position, length);
    const bool hasMore = length == kCharaExperienceChunkSize;

    const std::string_view propertyName = step == 0
                                              ? protocol::map::kCharaSkillLevelPropertyName
                                              : protocol::map::kCharaSkillLevelCapPropertyName;
    const std::uint8_t     page         = hasMore
                                              ? protocol::map::kSetActorPropertyPageArrayMore
                                              : protocol::map::kSetActorPropertyPageFinal;

    // Leaving array mode on the closing chunk of the last array terminates the
    // group; keeping it set there leaves the client requesting charaWork/exp
    // forever (retail cap chunk 2 carries the non-array 0x8F target marker).
    const bool isArrayMode = hasMore || step == 0;

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyBufferPacket(
            character.id,
            protocol::map::kCharaExperienceParameterName,
            hash::MurmurHash2(propertyName),
            chunk,
            page,
            isArrayMode);

    if (!packet.has_value())
    {
        return { ParameterDataError::PacketBuildFailed };
    }

    ParameterDataPlan plan;
    if (hasMore)
    {
        plan.nextCharaExperienceStep     = step;
        plan.nextCharaExperiencePosition = position + length;
    }
    else if (step == 0)
    {
        plan.nextCharaExperienceStep     = 1;
        plan.nextCharaExperiencePosition = 0;
    }

    plan.clientSends.push_back(*packet);
    return plan;
}

bool AppendCharaExperienceRefresh(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character)
{
    // The group is fully pushed when the paging cursor wraps back to its start.
    // The cap bounds a cursor that never wraps so the walk cannot spin.
    constexpr std::size_t kMaxPages = 2 * kCharaExperiencePageCount;

    std::uint8_t step     = 0;
    std::size_t  position = 0;
    for (std::size_t page = 0; page < kMaxPages; ++page)
    {
        ParameterDataPlan plan = BuildCharaExperienceParameterData(character, step, position);
        if (!plan.Succeeded())
        {
            return false;
        }

        step     = plan.nextCharaExperienceStep;
        position = plan.nextCharaExperiencePosition;
        for (protocol::SubPacket& packet : plan.clientSends)
        {
            sends.push_back(std::move(packet));
        }

        if (step == 0 && position == 0)
        {
            return true;
        }
    }

    return false;
}

ParameterDataPlan BuildCompletedQuestBitfieldData(
    const CharacterCore& character,
    std::uint16_t        from,
    std::uint16_t        to)
{
    const ClampedBitWindow window = clampBitWindow(
        from,
        to,
        kCompletedQuestBitfieldBits,
        protocol::map::kCompletedQuestBitfieldTarget);

    std::vector<bool> completed(kCompletedQuestBitfieldBits, false);
    for (std::uint32_t questId : character.completedQuests)
    {
        if (questId < kCompletedQuestBitfieldFirstId)
        {
            continue;
        }

        const std::uint32_t bit = questId - kCompletedQuestBitfieldFirstId;
        if (bit < kCompletedQuestBitfieldBits)
        {
            completed[bit] = true;
        }
    }

    const std::vector<std::uint8_t> slice =
        packBits(window, [&completed](std::uint32_t bit)
                 {
                     return completed[bit];
                 });

    return buildBitfieldPlan(
        character.id,
        protocol::map::kCompletedQuestBitfieldTarget,
        protocol::map::kCompletedQuestBitfieldPropertyName,
        slice,
        window);
}

ParameterDataPlan BuildAchievedAetheryteBitfieldData(
    const CharacterCore& character,
    std::uint16_t        from,
    std::uint16_t        to)
{
    const ClampedBitWindow window = clampBitWindow(
        from,
        to,
        kAchievedAetheryteBitfieldBits,
        protocol::map::kAchievedAetheryteBitfieldTarget);

    // Lua uses id - 1280000; native indexed-work endpoints subtract one more.
    // xivl-decomp:docs/net/aetheryte-achievement-index.md
    constexpr std::uint32_t firstAetheryteId = 1280001;
    std::vector<bool>       achieved(kAchievedAetheryteBitfieldBits, false);
    for (std::uint32_t aetheryteId : character.unlockedAetherytes)
    {
        if (aetheryteId < firstAetheryteId)
        {
            continue;
        }

        const std::uint32_t bit = aetheryteId - firstAetheryteId;
        if (bit < kAchievedAetheryteBitfieldBits)
        {
            achieved[bit] = true;
        }
    }

    const std::vector<std::uint8_t> slice =
        packBits(window, [&achieved](std::uint32_t bit)
                 {
                     return achieved[bit];
                 });

    return buildBitfieldPlan(
        character.id,
        protocol::map::kAchievedAetheryteBitfieldTarget,
        protocol::map::kAchievedAetheryteBitfieldPropertyName,
        slice,
        window);
}

bool IsValidGrandCompany(std::uint32_t company, std::uint32_t rank)
{
    return company <= 3U &&
           std::any_of(kGrandCompanyRankSealCaps.begin(), kGrandCompanyRankSealCaps.end(), [rank](const GrandCompanyRankSealCap& entry)
                       {
                           return entry.rank == rank;
                       });
}

bool IsValidGrandCompanyRecruit(const CharacterCore& character, std::uint32_t company)
{
    // Recruits keep gc_current and may join several companies before enlistment.
    // xivl-captures:sources/lodestone-manual/objects/pages/grand-company-guide.md (Induction section).
    return company >= 1U && company <= 3U &&
           (character.gcCurrent == 0U || character.gcCurrent == company);
}

std::optional<std::uint32_t> GrandCompanySealItemId(std::uint32_t company)
{
    // Matches bahamut.grandCompany.sealItem in scripts/enum/grand_company.lua.
    switch (company)
    {
        case 1U:
            return 1000201U;
        case 2U:
            return 1000202U;
        case 3U:
            return 1000203U;
        default:
            return std::nullopt;
    }
}

std::optional<std::uint32_t> GrandCompanySealCap(std::uint32_t rank)
{
    for (const auto& entry : kGrandCompanyRankSealCaps)
    {
        if (entry.rank == rank)
        {
            return entry.sealCap;
        }
    }
    return std::nullopt;
}

namespace
{

// Same rounding and level cap as the kill award.
std::uint32_t RestedActivityBonus(
    const CharacterCore& character,
    const std::int16_t   level,
    const std::uint32_t  current,
    const std::uint32_t  expAmount,
    const RestedActivity activity,
    const LevelGrowth&   growth)
{
    const std::uint64_t restedHundredths = std::min<std::uint64_t>(
        static_cast<std::uint64_t>(character.restBonus) * 100U, activity.baseHundredths / 2U);
    const auto bonus = static_cast<std::uint32_t>((activity.fractionHundredths + restedHundredths) / 100U);
    if (bonus == 0 || level >= 50)
    {
        return 0;
    }
    std::uint64_t remaining = 0;
    for (std::int16_t threshold = level; threshold < 50; ++threshold)
    {
        const LevelGrowthEntry* entry = growth.ForLevel(threshold);
        if (entry == nullptr)
        {
            return 0;
        }
        remaining += static_cast<std::uint32_t>(entry->expToNext);
    }
    const std::uint64_t counted = static_cast<std::uint64_t>(current) + expAmount;
    return remaining > counted ? static_cast<std::uint32_t>(std::min<std::uint64_t>(bonus, remaining - counted)) : 0;
}

// A manual adds half the base, rounded down, until its cap is spent. The row's
// magnitude is the bonus left. Counting the bonus alone against the cap, the
// rounding and adding it apart from other bonuses are CALIBRATION.
std::uint32_t ManualActivityBonus(
    const CharacterCore&                  character,
    const std::uint32_t                   expAmount,
    const RestedActivity                  activity,
    std::optional<CharacterStatusEffect>& spent)
{
    const auto held = std::ranges::find(character.statusEffects, activity.manualStatusId, &CharacterStatusEffect::statusId);
    if (held == character.statusEffects.end() || expAmount == 0)
    {
        return 0;
    }
    CharacterStatusEffect row = *held;
    const auto            now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                               std::chrono::system_clock::now().time_since_epoch())
                                                               .count());
    if (row.extra <= now)
    {
        return 0;
    }
    const auto bonus = static_cast<std::uint32_t>(std::min<std::uint64_t>(
        std::uint64_t{ activity.manualBase } * kManualExperiencePercent / 100U, row.magnitude));
    if (bonus == 0)
    {
        return 0;
    }
    row.magnitude -= bonus;
    if (row.magnitude == 0)
    {
        // The next status tick expires it with the usual loss line.
        row.extra = now;
    }
    spent = row;
    return bonus;
}

} // namespace

PlayerExperienceError PreparePlayerExperience(
    const CharacterCore&     character,
    const std::uint32_t      expAmount,
    const LevelGrowth*       growth,
    const bool               refuseOverflow,
    PendingPlayerExperience& pending,
    const RestedActivity     restedActivity)
{
    pending         = {};
    pending.classId = character.parameters.mainSkill;
    const std::optional<std::uint32_t> current =
        character.classExperience.GetExperienceForClassId(pending.classId);
    if (!current.has_value())
    {
        return PlayerExperienceError::ClassExperienceUnavailable;
    }

    pending.priorLevel = static_cast<std::int16_t>(std::max<std::uint16_t>(
        character.classLevels.GetLevelForClassId(pending.classId).value_or(1), 1));
    std::optional<CharacterStatusEffect> manualStatus;
    const std::uint32_t                  manualBonus = ManualActivityBonus(character, expAmount, restedActivity, manualStatus);
    if (growth != nullptr)
    {
        pending.restedConsumed = RestedActivityBonus(character, pending.priorLevel, *current, expAmount + manualBonus, restedActivity, *growth);
    }
    pending.bonusPercent = restedActivity.statusPercent +
                           (pending.restedConsumed > 0 ? kRestedExperienceLogPercent : 0U);
    if (manualBonus > 0)
    {
        pending.bonusPercent += static_cast<std::uint32_t>(std::uint64_t{ manualBonus } * 100U / restedActivity.manualBase);
    }
    const std::uint32_t gain     = expAmount + manualBonus + pending.restedConsumed;
    const std::int64_t  combined = std::min<std::int64_t>(
        static_cast<std::int64_t>(*current) + static_cast<std::int64_t>(gain),
        static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max()));
    if (expAmount != 0 && growth == nullptr)
    {
        return PlayerExperienceError::LevelGrowthUnavailable;
    }
    if (refuseOverflow && static_cast<std::uint64_t>(*current) + gain >
                              static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()))
    {
        return PlayerExperienceError::Overflow;
    }
    pending.levelUp = expAmount == 0
                          ? SkillLevelUpResult{ pending.priorLevel, static_cast<std::int32_t>(*current), 0 }
                          : LevelUpIfThresholdCrossed(pending.priorLevel,
                                                      static_cast<std::int32_t>(std::max<std::int64_t>(combined, 0)),
                                                      *growth);

    pending.gain                            = gain;
    pending.newSkillPoint                   = static_cast<std::uint32_t>(pending.levelUp.skillPoint);
    pending.leveledUp                       = pending.levelUp.levelsGained > 0;
    pending.newLevel                        = static_cast<std::uint16_t>(pending.levelUp.level);
    CharacterClassExperience nextExperience = character.classExperience;
    CharacterClassLevels     nextLevels     = character.classLevels;
    if (!nextExperience.SetExperienceForClassId(pending.classId, pending.newSkillPoint) ||
        (pending.leveledUp && !nextLevels.SetLevelForClassId(pending.classId, pending.newLevel)))
    {
        return PlayerExperienceError::InvalidClassExperience;
    }
    pending.progress = CharacterExperienceProgress{
        character.id,
        nextExperience,
        nextLevels,
        pending.leveledUp,
        character.restBonus - pending.restedConsumed,
        character.restBonusCheckpoint,
        manualStatus
    };
    return PlayerExperienceError::None;
}

} // namespace bahamut::map
