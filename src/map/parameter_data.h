#pragma once

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "battle/experience_curve.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::size_t      kCharaExperienceChunkSize         = 0x5E;
inline constexpr std::string_view kRequestedDataPacketName          = "requestedData";
inline constexpr std::string_view kRequestedDataActiveGuildleveName = "activegl";
inline constexpr std::string_view kRequestedDataQuestDataName       = "qtdata";
inline constexpr std::string_view kRequestedDataQuestMapName        = "qtmap";

enum class ParameterDataError
{
    None,
    PacketBuildFailed
};

struct ParameterDataPlan
{
    ParameterDataError error                       = ParameterDataError::None;
    std::uint8_t       nextCharaExperienceStep     = 0;
    std::size_t        nextCharaExperiencePosition = 0;
    // Window the bitfield reply actually echoed, after clamping.
    std::uint16_t                    bitfieldFrom = 0;
    std::uint16_t                    bitfieldTo   = 0;
    std::vector<protocol::SubPacket> clientSends;

    [[nodiscard]] bool Succeeded() const;
};

enum class RequestedDataContractKind
{
    ActiveGuildleve,
    QuestData,
    QuestMap
};

enum class RequestedDataArgumentType
{
    Nil,
    Number,
    String
};

struct RequestedDataArgument
{
    RequestedDataArgumentType type        = RequestedDataArgumentType::Nil;
    std::int32_t              numberValue = 0;
    std::string               stringValue;
};

struct RequestedDataContract
{
    RequestedDataContractKind          kind = RequestedDataContractKind::ActiveGuildleve;
    std::string                        dataName;
    std::vector<RequestedDataArgument> arguments;
    bool                               hasSourceBackedQuestMapPayload = true;
};

[[nodiscard]] RequestedDataContract BuildRequestInformationRequestedDataContract(
    std::uint32_t requestedIndex);

[[nodiscard]] RequestedDataContract BuildRequestQuestJournalDataContract(
    std::uint32_t questId,
    std::uint32_t questPhase);

[[nodiscard]] RequestedDataContract BuildRequestQuestJournalMapContract(
    std::uint32_t questId);

[[nodiscard]] ParameterDataPlan BuildCharaExperienceParameterData(
    const CharacterCore& character,
    std::uint8_t         currentStep,
    std::size_t          currentPosition);

// The skillLevel and skillLevelCap arrays each page in two chunks, so a full
// walk of the group is four packets. The refresh below walks the cursor rather
// than counting; this is the packet count the tests assert.
inline constexpr std::size_t kCharaExperiencePageCount = 4;

// Pushes the whole charaWork/exp group, in the order the client pages it, until
// the paging cursor wraps back to its start. A level or class change re-pushes
// the group so the client's level and experience widgets follow.
[[nodiscard]] bool AppendCharaExperienceRefresh(
    std::vector<protocol::SubPacket>& sends,
    const CharacterCore&              character);

// Journal completion flags. The bit index is questId - 110001 over a 2048-bit
// domain.
inline constexpr std::uint16_t kCompletedQuestBitfieldBits    = 2048;
inline constexpr std::uint32_t kCompletedQuestBitfieldFirstId = 110001;

// The map-menu aetheryte flags are a 512-bit domain.
inline constexpr std::uint16_t kAchievedAetheryteBitfieldBits = 512;

[[nodiscard]] ParameterDataPlan BuildCompletedQuestBitfieldData(
    const CharacterCore& character,
    std::uint16_t        from,
    std::uint16_t        to);

[[nodiscard]] ParameterDataPlan BuildAchievedAetheryteBitfieldData(
    const CharacterCore& character,
    std::uint16_t        from,
    std::uint16_t        to);

// Stored in chara.actor_state for a KO Return whose home-point revival is still
// pending. Outside every client actor state; End writes it only from the
// session's Return-in-progress flag, never from the live actor state.
inline constexpr std::uint16_t kReturnRevivePendingActorState = 0xFFFFU;

[[nodiscard]] bool                         IsValidGrandCompany(std::uint32_t company, std::uint32_t rank);
[[nodiscard]] bool                         IsValidGrandCompanyRecruit(const CharacterCore& character, std::uint32_t company);
[[nodiscard]] std::optional<std::uint32_t> GrandCompanySealItemId(std::uint32_t company);
// Nullopt for a rank outside the defined set.
[[nodiscard]] std::optional<std::uint32_t> GrandCompanySealCap(std::uint32_t rank);

enum class PlayerExperienceError
{
    None,
    ClassExperienceUnavailable,
    LevelGrowthUnavailable,
    Overflow,
    InvalidClassExperience
};

// One active-class EXP award computed without changing the character.
struct PendingPlayerExperience
{
    ClassId            classId    = kNoClassId;
    std::int16_t       priorLevel = 1;
    std::uint32_t      gain       = 0;
    SkillLevelUpResult levelUp;
    bool               leveledUp      = false;
    std::uint16_t      newLevel       = 0;
    std::uint32_t      newSkillPoint  = 0;
    std::uint32_t      restedConsumed = 0;
    std::uint32_t      bonusPercent   = 0;
    // A quest, levequest or Behest reward, which prints its own EXP line.
    bool                        reward = false;
    CharacterExperienceProgress progress;
};

// refuseOverflow rejects an award past the int32 store instead of clamping it.
// restedActivity adds rested EXP from the pool below level 50, never past the
// experience left to level 50. It also draws a live company manual's bonus,
// which reaches progress.manualStatus.
[[nodiscard]] PlayerExperienceError PreparePlayerExperience(
    const CharacterCore&     character,
    std::uint32_t            expAmount,
    const LevelGrowth*       growth,
    bool                     refuseOverflow,
    PendingPlayerExperience& pending,
    RestedActivity           restedActivity = {});

} // namespace bahamut::map
