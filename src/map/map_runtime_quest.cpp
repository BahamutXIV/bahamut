#include "data/enums/command.h"
#include "map_runtime.h"
#include "map_runtime_internal.h"

#include "actor/quest_broadcast.h"
#include "actor/quest_enpc_registry.h"
#include "actor/quest_state.h"
#include "actor/system_actor_spawn.h"
#include "battle/battle_entity.h"
#include "crafting/synthesis_persistence.h"
#include "db/database.h"
#include "environment/eorzea_time.h"
#include "grand_company.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "log/log.h"
#include "lua/lua_command.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x0133_user_data.h"
#include "protocol/game/s2c/0x0194_set_grand_company.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "quest_progression.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AddressUntargetedSends;
using runtime_detail::AppendAdditionalActionLevelUpdate;
using runtime_detail::AppendExpAttainLevelRows;
using runtime_detail::AppendExpLearnCommandRows;
using runtime_detail::AppendExpLevelUpProperty;
using runtime_detail::AppendQuestCompletionDataPacket;
using runtime_detail::EncodeSingleNumberLuaParam;
using runtime_detail::EncodeTwoNumberLuaParams;
using runtime_detail::FindNpcLinkshellChat;
using runtime_detail::FirstReturnValueIsTrue;
using runtime_detail::kNpcLinkshellChatTarget;
using runtime_detail::kNpcLinkshellNewMessageTextId;
using runtime_detail::kNpcLinkshellObtainedTextId;
using runtime_detail::kQuestMessageCompletionDataTextId;
using runtime_detail::NpcLinkshellChatByteProperty;
using runtime_detail::NpcLinkshellChatCallingProperty;
using runtime_detail::NpcLinkshellChatExtraProperty;
using runtime_detail::SharesRunningContentArea;

namespace runtime_detail
{

[[nodiscard]] std::string NpcLinkshellChatExtraProperty(std::uint16_t npcLinkshellId)
{
    return std::string("playerWork.npcLinkshellChatExtra[") + std::to_string(npcLinkshellId) + "]";
}

[[nodiscard]] std::string NpcLinkshellChatCallingProperty(std::uint16_t npcLinkshellId)
{
    return std::string("playerWork.npcLinkshellChatCalling[") + std::to_string(npcLinkshellId) + "]";
}

[[nodiscard]] protocol::map::SetActorPropertyValue NpcLinkshellChatByteProperty(
    std::string_view name,
    bool             value)
{
    return protocol::map::MakeSetActorPropertyByte(
        hash::MurmurHash2(name),
        value ? 1 : 0);
}

[[nodiscard]] CharacterNpcLinkshell* FindNpcLinkshellChat(
    CharacterCore& character,
    std::uint16_t  npcLinkshellId)
{
    auto found = std::find_if(
        character.npcLinkshells.begin(),
        character.npcLinkshells.end(),
        [npcLinkshellId](const CharacterNpcLinkshell& npcLinkshell)
        {
            return npcLinkshell.npcLinkshellId == npcLinkshellId;
        });

    return found == character.npcLinkshells.end() ? nullptr : &*found;
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeSingleNumberLuaParam(
    std::uint32_t value)
{
    MapLuaRuntimeActionArgument argument;
    argument.type        = MapLuaRuntimeActionArgumentType::Number;
    argument.numberValue = static_cast<double>(value);
    return EncodeLuaRuntimeActionParams(
        std::span<const MapLuaRuntimeActionArgument>(&argument, 1));
}

// kActionSetTextId / kActionRemoveTextId param shape: int32 slot (1-based
// widget slot), int32 commandId.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeTwoNumberLuaParams(
    std::uint32_t first,
    std::uint32_t second)
{
    std::array<MapLuaRuntimeActionArgument, 2> arguments{};
    arguments[0].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[0].numberValue = static_cast<double>(first);
    arguments[1].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[1].numberValue = static_cast<double>(second);
    return EncodeLuaRuntimeActionParams(arguments);
}

[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeQuestCompletionDataParams(
    std::uint16_t textId,
    std::uint32_t questId)
{
    std::array<MapLuaRuntimeActionArgument, 5> arguments{};
    arguments[0].type        = MapLuaRuntimeActionArgumentType::String;
    arguments[0].stringValue = "attention";
    arguments[1].type        = MapLuaRuntimeActionArgumentType::ActorId;
    arguments[1].actorId     = kWorldMasterActorId;
    arguments[2].type        = MapLuaRuntimeActionArgumentType::String;
    arguments[3].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[3].numberValue = static_cast<double>(textId);
    arguments[4].type        = MapLuaRuntimeActionArgumentType::Number;
    arguments[4].numberValue = static_cast<double>(questId);
    return EncodeLuaRuntimeActionParams(arguments);
}

[[nodiscard]] bool FirstReturnValueIsTrue(
    const MapLuaRuntimeStatus& status)
{
    return !status.returnValues.empty() && status.returnValues[0].type == MapLuaRuntimeActionArgumentType::Boolean && status.returnValues[0].boolValue;
}

[[nodiscard]] bool AppendQuestCompletionDataPacket(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapSession&             session,
    const CharacterScenarioQuest& quest,
    std::string_view              actionName)
{
    if (!session.character.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    std::optional<std::vector<std::uint8_t>> encodedParams =
        EncodeQuestCompletionDataParams(kQuestMessageCompletionDataTextId, quest.questId);
    if (!encodedParams.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUserDataPacket(session.character->id, *encodedParams);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

} // namespace runtime_detail

AllSaintsWakeResult MapRuntime::ApplyAllSaintsWakeOperation(const AllSaintsWakeRequest& request)
{
    AllSaintsWakeResult result;
    MapSession*         session = sessions_.GetSession(request.sessionId);
    if (session == nullptr || !session->character ||
        session->registrationGeneration != request.sessionGeneration ||
        session->character->id != request.characterId || session->zoneId != request.zoneId ||
        std::max<std::uint64_t>(session->zoneInArrivalCount, 1) != request.instanceGeneration ||
        !session->zoneInComplete || session->updatesLocked ||
        session->character->currentPrivateAreaType != 0 || session->character->currentPrivateArea.has_value() ||
        session->character->currentContentInstanceId != 0 || session->contentParticipation.has_value() ||
        session->currentEventOwner != request.actorId || session->currentEventTriggerActor != request.actorId ||
        session->currentEventName != "talkDefault" || session->currentEventType != 1 ||
        !IsCurrentAllSaintsWakeActor(request))
    {
        result.refusal = "stale";
        return result;
    }

    const auto& actor     = allSaintsWakeActors_.at(request.actorId);
    const auto& city      = allSaintsWakeDefinition_.cities.at(actor.cityIndex);
    const bool  runner    = actor.definition.actorClassId == city.runnerClassId;
    const auto& character = *session->character;
    const auto  quest     = std::find_if(character.scenarioQuests.begin(), character.scenarioQuests.end(), [&](const auto& entry)
                                         {
                                        return (entry.questId & kCharacterScenarioQuestIdMask) == allSaintsWakeDefinition_.questId;
                                         });
    const bool  active    = quest != character.scenarioQuests.end() && quest->currentPhase == 0;
    const bool  completed = std::any_of(character.completedQuests.begin(), character.completedQuests.end(), [&](const auto completedId)
                                        {
                                           return (completedId & kCharacterScenarioQuestIdMask) == allSaintsWakeDefinition_.questId;
                                        });
    // Hash the quest run and completion state without exposing registration generations to Lua.
    constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
    const std::uint64_t     identity =
        (((session->registrationGeneration ^ kQuestDomain) * 1099511628211ULL ^
          (quest != character.scenarioQuests.end() ? quest->registrationGeneration : 0)) *
             1099511628211ULL ^
         static_cast<std::uint64_t>(completed));
    const auto questIdentity = std::to_string(identity);
    if ((!runner && (!allSaintsWakeState_.night || (!active && !completed) ||
                     (actor.privateViewerId != 0 && actor.privateViewerId != request.characterId) ||
                     (actor.basket && actor.expiresAtMillis <= AllSaintsWakeNow().unixMillis))) ||
        (request.interactionGeneration != 0 &&
         (request.interactionGeneration != session->allSaintsWakeEventGeneration || request.questIdentity != questIdentity)))
    {
        result.refusal = "stale";
        return result;
    }

    if (request.operation != AllSaintsWakeOperation::Inspect)
    {
        if (request.interactionGeneration == 0)
        {
            return result;
        }
        switch (request.operation)
        {
            case AllSaintsWakeOperation::ClaimImp:
            case AllSaintsWakeOperation::AnswerImp:
            case AllSaintsWakeOperation::ReleaseImp:
                if (!runner && !actor.basket)
                {
                    result = SettleAllSaintsWakeImp(request);
                }
                break;
            case AllSaintsWakeOperation::SearchBasket:
                if (actor.basket)
                {
                    result = SettleAllSaintsWakeBasket(request);
                }
                break;
            case AllSaintsWakeOperation::ExchangePrize:
                if (runner && (active || completed))
                {
                    result = SettleAllSaintsWakePrize(request);
                }
                break;
            default:
                break;
        }
        result.questIdentity = questIdentity;
        return result;
    }
    if (request.interactionGeneration == 0)
    {
        if (session->allSaintsWakeEventGeneration == std::numeric_limits<std::uint64_t>::max())
        {
            return result;
        }
        ++session->allSaintsWakeEventGeneration;
    }
    if (request.claimId != 0)
    {
        const auto claim = allSaintsWakeClaims_.find(request.claimId);
        if (claim == allSaintsWakeClaims_.end() || claim->second.request.characterId != request.characterId ||
            claim->second.request.actorId != request.actorId || claim->second.request.actorGeneration != request.actorGeneration ||
            claim->second.retiring || claim->second.granted || AllSaintsWakeNow().unixMillis >= claim->second.expiresAtMillis)
        {
            result.refusal = "stale";
            return result;
        }
    }
    result.applied       = true;
    result.refusal       = "none";
    result.claimId       = session->allSaintsWakeEventGeneration;
    result.questIdentity = questIdentity;
    return result;
}

namespace
{

inline constexpr std::uint16_t kQuestMessageCompleteTextId    = 25086;
inline constexpr std::uint16_t kQuestMessageAddTextId         = 25224;
inline constexpr std::uint16_t kQuestMessageJournalFullTextId = 25234;
inline constexpr std::uint16_t kQuestMessageAbandonTextId     = 25236;

[[nodiscard]] std::string_view validQuestTransitionCauses(
    MapLuaDispatchProvenance provenance)
{
    switch (provenance)
    {
        case MapLuaDispatchProvenance::None:
            return "immediate";
        case MapLuaDispatchProvenance::EventFinish:
            return "eventFinish";
        case MapLuaDispatchProvenance::CoroutineComplete:
            return "coroutineComplete";
        case MapLuaDispatchProvenance::EventStart:
            return "none (event start cannot advance Prog)";
        case MapLuaDispatchProvenance::CoroutineParked:
            return "none (parked coroutine must complete before advancing Prog)";
    }

    return "none";
}

[[nodiscard]] bool questCauseMatches(std::string_view cause, MapLuaDispatchProvenance provenance)
{
    return (cause == "immediate" && provenance == MapLuaDispatchProvenance::None) ||
           (cause == "eventFinish" && provenance == MapLuaDispatchProvenance::EventFinish) ||
           (cause == "coroutineComplete" && provenance == MapLuaDispatchProvenance::CoroutineComplete);
}

[[nodiscard]] std::string_view questOutcomeRefusalName(QuestOutcomeRefusal refusal)
{
    switch (refusal)
    {
        case QuestOutcomeRefusal::None:
            return "none";
        case QuestOutcomeRefusal::QuestNotActive:
            return "questNotActive";
        case QuestOutcomeRefusal::ProgressChanged:
            return "preconditionFailed";
        case QuestOutcomeRefusal::InvalidMilestone:
            return "invalidMilestone";
        case QuestOutcomeRefusal::UnsupportedReward:
            return "unsupportedReward";
        case QuestOutcomeRefusal::SealCap:
            return "sealCap";
        case QuestOutcomeRefusal::InventoryFull:
            return "inventoryFull";
        case QuestOutcomeRefusal::ExperienceUnavailable:
            return "experienceUnavailable";
        case QuestOutcomeRefusal::MissingConsumedItem:
            return "missingConsumedItem";
        case QuestOutcomeRefusal::DuplicateRewardItem:
            return "duplicateRewardItem";
    }
    return "unknown";
}

// After a settlement saves the rows are final, so a later presentation or
// hook failure is logged instead of failing the already-applied action.
void keepSavedResult(
    MapRuntimeResult&          result,
    MapRuntimeError            priorError,
    const MapLuaRuntimeStatus& priorStatus,
    std::string_view           step,
    std::uint32_t              questId)
{
    if (result.error == priorError)
    {
        return;
    }
    ShowWarningFmt(
        "quest outcome {} failed after save: questId={} message={}",
        step,
        questId,
        result.luaRuntimeStatus.message);
    result.error            = priorError;
    result.luaRuntimeStatus = priorStatus;
}

// Holds session admission and teardown off while a quest transaction runs.
class QuestOutcomeSavingGuard
{
public:
    QuestOutcomeSavingGuard(MapSessionContainer& sessions, MapSession& session)
    : sessions_(sessions)
    , sessionId_(session.sessionId)
    , generation_(session.registrationGeneration)
    {
        session.questOutcomeSaving = true;
    }

    ~QuestOutcomeSavingGuard()
    {
        if (MapSession* live = Live(); live != nullptr)
        {
            live->questOutcomeSaving = false;
        }
    }

    QuestOutcomeSavingGuard(const QuestOutcomeSavingGuard&)            = delete;
    QuestOutcomeSavingGuard& operator=(const QuestOutcomeSavingGuard&) = delete;

    // The session that started the transaction, or null once it was replaced.
    [[nodiscard]] MapSession* Live() const
    {
        MapSession* live = sessions_.GetSession(sessionId_);
        return live != nullptr && live->registrationGeneration == generation_ && live->character.has_value() ? live : nullptr;
    }

private:
    MapSessionContainer& sessions_;
    std::uint32_t        sessionId_  = 0;
    std::uint64_t        generation_ = 0;
};

// A replacement session loaded around the transaction may hold either side of
// it; the hold makes its next quest-affecting action read the saved rows.
void holdReplacementSession(
    MapSessionContainer&      sessions,
    std::uint32_t             sessionId,
    const QuestOutcomeReload& hold)
{
    MapSession* replacement = sessions.GetSession(sessionId);
    if (replacement != nullptr && replacement->character.has_value() && !replacement->questOutcomeReload)
    {
        replacement->questOutcomeReload = hold;
    }
}

[[nodiscard]] bool appendQuestJournalClientUpdate(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    const MapSession&             session,
    const CharacterScenarioQuest& quest,
    std::string_view              actionName)
{
    if (!session.character.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    std::optional<protocol::SubPacket> packet =
        BuildQuestJournalUpdatePacket(
            session.character->id,
            quest.slot,
            quest.PackedQuestId());
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

[[nodiscard]] bool appendQuestJournalClearClientUpdate(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapSession&          session,
    std::uint16_t              slot,
    std::string_view           actionName)
{
    if (!session.character.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    std::optional<protocol::SubPacket> packet =
        BuildQuestJournalUpdatePacket(session.character->id, slot, 0);
    if (!packet.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    result.clientSends.push_back(std::move(*packet));
    return true;
}

// Clears every ENpc overlay a quest still has registered at completion.
// Completion re-derives at SEQ_COMPLETE (65534), which has no matching
// onStateChange arm, so every prior registration drains as stale.
// A quest:updateENpcs() (Lua) in the same hook cannot undo these clears: it
// settles after the action batch, by which point completion and abandonment
// have erased the quest from session.activeQuests and the re-derivation finds
// no quest to re-register.
void appendQuestEnpcCompletionClearBroadcasts(
    MapRuntimeResult&        result,
    MapSession&              session,
    Quest&                   quest,
    const QuestEnpcRegistry* enpcRegistry,
    const IMapLuaRuntime*    runtime)
{
    if (enpcRegistry == nullptr)
    {
        return;
    }

    quest.state.BeginSequenceSwap();
    for (const QuestEnpc& enpc : quest.state.DrainStaleEnpcs())
    {
        const QuestEnpcRegistryEntry* entry = enpcRegistry->Lookup(enpc.actorClassId);
        if (entry == nullptr)
        {
            continue;
        }
        for (const std::uint32_t actorId : ResolveQuestEnpcActorIds(session, *entry, runtime, enpc.uniqueId))
        {
            QuestEnpcBroadcast broadcast =
                BuildQuestEnpcClearBroadcast(actorId, entry->conditions, entry->pushEnabledByDefault);
            if (!broadcast.Succeeded())
            {
                continue;
            }
            for (protocol::SubPacket& packet : broadcast.packets)
            {
                result.clientSends.push_back(std::move(packet));
            }
        }
    }
}

[[nodiscard]] std::optional<std::uint16_t> findFreeScenarioQuestSlot(
    const CharacterCore& character)
{
    std::array<bool, kScenarioQuestSlotCount> usedSlots{};
    for (const CharacterScenarioQuest& quest : character.scenarioQuests)
    {
        if (quest.slot < usedSlots.size())
        {
            usedSlots[quest.slot] = true;
        }
    }

    for (std::uint16_t slot = 0; slot < usedSlots.size(); ++slot)
    {
        if (!usedSlots[slot])
        {
            return slot;
        }
    }

    return std::nullopt;
}

} // namespace

bool MapRuntime::ApplyLuaQuestTransition(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || action.actorId == 0)
    {
        return FailLuaAction(result, status, "QuestTransition");
    }

    const bool validCause =
        (action.transitionCause == "immediate" &&
         status.dispatchProvenance == MapLuaDispatchProvenance::None) ||
        (action.transitionCause == "eventFinish" &&
         status.dispatchProvenance == MapLuaDispatchProvenance::EventFinish) ||
        (action.transitionCause == "coroutineComplete" &&
         status.dispatchProvenance == MapLuaDispatchProvenance::CoroutineComplete);
    if (!validCause)
    {
        std::string message =
            "failed to apply Lua runtime action QuestTransition: invalid cause '";
        message += action.transitionCause;
        message += "'; valid cause(s) for current provenance: ";
        message += validQuestTransitionCauses(status.dispatchProvenance);
        SetLuaActionFailure(
            result,
            status,
            std::move(message));
        return false;
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        DebugEventsFmt(
            "trace-events assertion=QUEST_TRANSITION result=stale questActor={} milestone={} cause={} progFrom={} progTo={} sessionId={}",
            action.actorId,
            action.transitionMilestone,
            action.transitionCause,
            action.transitionProgFrom,
            action.transitionProgTo,
            status.sessionId);
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action QuestTransition: stale quest");
        return false;
    }
    if (action.transitionHasIdentity)
    {
        constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
        const std::uint64_t     currentIdentity =
            (session->registrationGeneration ^ kQuestDomain) * 1099511628211ULL ^
            quest->registrationGeneration;
        if (currentIdentity != action.transitionExpectedQuestIdentity ||
            (action.transitionExpectedSessionGeneration != 0 &&
             action.transitionExpectedSessionGeneration != session->registrationGeneration))
        {
            DebugEventsFmt(
                "trace-events assertion=QUEST_TRANSITION result=stale questId={} milestone={} cause={} progFrom={} progTo={} sessionId={}",
                quest->questId,
                action.transitionMilestone,
                action.transitionCause,
                action.transitionProgFrom,
                action.transitionProgTo,
                status.sessionId);
            SetLuaActionFailure(
                result,
                status,
                "failed to apply Lua runtime action QuestTransition: stale quest identity");
            return false;
        }
    }

    const std::optional<std::string> markerName = BuildQuestTransitionMarkerName(
        quest->questId,
        action.transitionMilestone);
    if (!markerName.has_value())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action QuestTransition: invalid milestone");
        return false;
    }
    CharacterVar* marker = FindCharacterVar(*session->character, *markerName);
    if (marker != nullptr && marker->value != 0 &&
        (marker->expiry == 0 || marker->expiry > CurrentSecondsUtc()))
    {
        DebugEventsFmt(
            "trace-events assertion=QUEST_TRANSITION result=alreadyApplied questId={} milestone={} cause={} progFrom={} progTo={} sessionId={}",
            quest->questId,
            action.transitionMilestone,
            action.transitionCause,
            action.transitionProgFrom,
            action.transitionProgTo,
            status.sessionId);
        return true;
    }

    const std::string  progName    = BuildQuestProgVarName(quest->questId);
    CharacterVar*      progVar     = FindCharacterVar(*session->character, progName);
    const std::int32_t currentProg = progVar == nullptr ||
                                             (progVar->expiry != 0 && progVar->expiry <= CurrentSecondsUtc())
                                         ? 0
                                         : progVar->value;
    if (currentProg != action.transitionProgFrom)
    {
        DebugEventsFmt(
            "trace-events assertion=QUEST_TRANSITION result=preconditionFailed questId={} milestone={} cause={} progFrom={} progTo={} sessionId={}",
            quest->questId,
            action.transitionMilestone,
            action.transitionCause,
            action.transitionProgFrom,
            action.transitionProgTo,
            status.sessionId);
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action QuestTransition: Prog precondition changed before drain");
        return false;
    }

    CharacterScenarioQuest copy = *quest;
    if (action.transitionHasJournalPhase)
    {
        copy.currentPhase = action.transitionJournalPhase;
    }
    for (std::uint8_t index = 0; index < copy.counters.size(); ++index)
    {
        if ((action.transitionJournalCounterMask & static_cast<std::uint8_t>(1U << index)) != 0)
        {
            copy.counters[index] = action.transitionJournalCounters[index];
        }
    }

    const bool phaseChanged = copy.currentPhase != quest->currentPhase;

    // Counters land on the named CharVar read by getCounter. The row overlay
    // remains declared but unread.
    std::vector<std::pair<std::string, std::int32_t>> counterVars;
    for (std::uint8_t index = 0; index < copy.counters.size(); ++index)
    {
        if ((action.transitionJournalCounterMask & static_cast<std::uint8_t>(1U << index)) != 0)
        {
            counterVars.emplace_back(
                BuildQuestCounterVarName(quest->questId, index),
                static_cast<std::int32_t>(action.transitionJournalCounters[index]));
        }
    }

    // Construct the single journal packet before touching saved or in-memory
    // state. A malformed packet must leave the transition fully rolled back.
    std::optional<protocol::SubPacket> questUpdatePacket =
        BuildQuestJournalUpdatePacket(
            session->character->id,
            copy.slot,
            copy.PackedQuestId());
    if (!questUpdatePacket.has_value())
    {
        return FailLuaAction(result, status, "QuestTransition");
    }

    const QuestTransitionSaveResult saveResult = SaveQuestTransition(
        session->character->id,
        copy,
        progName,
        action.transitionProgTo,
        *markerName,
        counterVars);
    if (!saveResult.Succeeded())
    {
        result.characterRepositoryError = saveResult.saveResult.error;
        return FailLuaAction(result, status, "QuestTransition");
    }

    *quest = copy;
    if (progVar != nullptr)
    {
        progVar->value  = action.transitionProgTo;
        progVar->expiry = 0;
    }
    else
    {
        session->character->vars.push_back(
            CharacterVar{ progName, action.transitionProgTo, 0 });
    }
    if (marker != nullptr)
    {
        marker->value  = 1;
        marker->expiry = 0;
    }
    else
    {
        session->character->vars.push_back(CharacterVar{ *markerName, 1, 0 });
    }
    for (const auto& [counterName, counterValue] : counterVars)
    {
        UpsertCharacterVar(*session->character, counterName, counterValue);
        RecordNativeVarWrite(*session, counterName);
    }
    RecordNativeVarWrite(*session, progName);
    RecordNativeVarWrite(*session, *markerName);
    luaPlayersInWorldStale_ = true;

    result.clientSends.push_back(std::move(*questUpdatePacket));
    if (phaseChanged &&
        !AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessagePhaseTextId,
            quest->questId,
            "QuestTransition"))
    {
        return false;
    }

    if (!ApplyLuaQuestCompletionCheck(result, status, *session, *quest))
    {
        return false;
    }

    DebugEventsFmt(
        "trace-events assertion=QUEST_TRANSITION result=applied questId={} milestone={} cause={} progFrom={} progTo={} sessionId={}",
        quest->questId,
        action.transitionMilestone,
        action.transitionCause,
        action.transitionProgFrom,
        action.transitionProgTo,
        status.sessionId);
    return true;
}

MapLuaGrandCompanyEnlistmentHandler MapRuntime::MakeGrandCompanyEnlistmentHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    return [this, &result, id, generation, worldGeneration, characterId, eventOwner, eventName, eventType](
               std::uint32_t actorId, std::uint32_t company)
    {
        MapLuaGrandCompanyPromotionResult outcome;
        const auto                        sameEvent = [&](const MapSession* session)
        {
            return session && session->character && session->registrationGeneration == generation &&
                   session->worldRegistrationGeneration == worldGeneration && session->character->id == characterId &&
                   session->currentEventOwner == eventOwner && session->currentEventName == eventName &&
                   session->currentEventType == eventType;
        };
        auto*       session        = sessions_.GetSession(id);
        const auto* officer        = scriptActorLookup_ ? scriptActorLookup_->FindByActorId(eventOwner) : nullptr;
        const auto  officerCompany = officer == nullptr ? 0U : officer->spawn.actorClassId == 1500199U ? 1U
                                                           : officer->spawn.actorClassId == 1500200U   ? 2U
                                                           : officer->spawn.actorClassId == 1500198U   ? 3U
                                                                                                       : 0U;
        if (!sameEvent(session) || actorId != characterId || company == 0U || company != officerCompany ||
            outerGenericVars_ || session->questOutcomeReload || session->questOutcomeSaving ||
            !AirshipInventoryReady(*session) || session->activeTradeTransaction.has_value() || !RecoverGenericVars(*session))
        {
            return outcome;
        }
        const QuestRewardStackLimit stackLimit = [this](std::uint32_t itemId)
        {
            const auto item = luaRuntime_ ? luaRuntime_->FindItemData(itemId) : std::nullopt;
            return item ? item->maxStack : 0U;
        };
        const auto             nowUtc = CurrentSecondsUtc();
        PendingQuestOutcome    pending;
        CharacterScenarioQuest quest;
        const auto             eligibility = PrepareGrandCompanyEnlistment(*session->character, company, levelGrowth_ ? &*levelGrowth_ : nullptr, stackLimit, nowUtc, pending, quest);
        if (eligibility != GrandCompanyProgressError::None)
        {
            outcome.refusal = eligibility == GrandCompanyProgressError::AlreadyEnlisted          ? "already_enlisted"
                              : eligibility == GrandCompanyProgressError::StaleState             ? "stale_state"
                              : eligibility == GrandCompanyProgressError::PrerequisiteIncomplete ? "prerequisite_incomplete"
                                                                                                 : "reward_unavailable";
            return outcome;
        }
        std::optional<CharacterCore> leveled;
        if (!QuestOutcomeAdmissible(*session, pending.character) ||
            !PrepareLeveledCharacter(*session->character, *pending.experience, leveled))
        {
            return outcome;
        }
        auto packet = protocol::map::BuildSetGrandCompanyPacket(characterId, pending.character.gcCurrent, pending.character.gcRankLimsa, pending.character.gcRankGridania, pending.character.gcRankUldah);
        if (!packet)
        {
            return outcome;
        }
        CharacterCore              copy = *session->character;
        GrandCompanyProgressResult enlisted;
        {
            QuestOutcomeSavingGuard saving(sessions_, *session);
            enlisted = EnlistCharacterGrandCompany(copy, company, pending, quest, nowUtc);
            session  = saving.Live();
        }
        if (session == nullptr)
        {
            if (enlisted.transaction.outcome != InventorySaveResult::NotSaved)
            {
                holdReplacementSession(sessions_, id, QuestOutcomeReload{ quest.questId, false, quest });
            }
            return outcome;
        }
        session->character->nextGeneratedServerItemIdFloor =
            std::max(session->character->nextGeneratedServerItemIdFloor, pending.character.nextGeneratedServerItemIdFloor);
        if (enlisted.transaction.outcome == InventorySaveResult::Unknown || (enlisted.Succeeded() && !sameEvent(session)))
        {
            session->questOutcomeReload = QuestOutcomeReload{ quest.questId, false, quest };
            outcome.refusal             = "unknown";
            return outcome;
        }
        if (!enlisted.Succeeded())
        {
            outcome.refusal = enlisted.error == GrandCompanyProgressError::AlreadyEnlisted ? "already_enlisted" : "not_saved";
            return outcome;
        }
        auto& live          = *session->character;
        live.gcCurrent      = copy.gcCurrent;
        live.gcRankLimsa    = copy.gcRankLimsa;
        live.gcRankGridania = copy.gcRankGridania;
        live.gcRankUldah    = copy.gcRankUldah;
        live.itemPackages   = std::move(copy.itemPackages);
        // Locked reads may have refreshed another company's recruit rank.
        packet                  = protocol::map::BuildSetGrandCompanyPacket(characterId, live.gcCurrent, live.gcRankLimsa, live.gcRankGridania, live.gcRankUldah);
        auto peerPacket         = *packet;
        packet->header.targetId = id;
        result.clientSends.insert(result.clientSends.end(), pending.itemClientSends.begin(), pending.itemClientSends.end());
        result.clientSends.push_back(std::move(*packet));
        peerPacket.header.targetId = 0;
        BroadcastToZone(live.EffectiveZoneId(), { std::move(peerPacket) }, id, live.position, SessionBroadcastScope(*session));
        MapLuaRuntimeStatus status;
        status.sessionId       = id;
        status.characterId     = characterId;
        status.zoneId          = live.EffectiveZoneId();
        const auto priorError  = result.error;
        const auto priorStatus = result.luaRuntimeStatus;
        for (const auto& grant : pending.currencyGrants)
        {
            static_cast<void>(AppendQuestObtainMessage(*this, result, status, grant.itemId, grant.amount, "GrandCompanyEnlistment"));
            keepSavedResult(result, priorError, priorStatus, "obtain message", quest.questId);
        }
        static_cast<void>(PublishPlayerExperience(result, status, *session, *pending.experience, leveled));
        keepSavedResult(result, priorError, priorStatus, "experience", quest.questId);
        session = sessions_.GetSession(id);
        if (session && session->character && session->registrationGeneration == generation)
        {
            // These enlistment scripts have no completion hook. Reentering Lua here would replace the caller's globals.
            PublishQuestOutcomeCompletion(result, status, *session, quest.questId, quest.slot, false);
        }
        outcome.applied = true;
        outcome.refusal.clear();
        outcome.rank    = enlisted.rank;
        outcome.balance = enlisted.sealBalance;
        return outcome;
    };
}

bool MapRuntime::ApplyLuaQuestOutcome(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() || action.actorId == 0)
    {
        return FailLuaAction(result, status, "QuestOutcome");
    }
    if (!questCauseMatches(action.transitionCause, status.dispatchProvenance))
    {
        std::string message = "failed to apply Lua runtime action QuestOutcome: invalid cause '";
        message += action.transitionCause;
        message += "'; valid cause(s) for current provenance: ";
        message += validQuestTransitionCauses(status.dispatchProvenance);
        SetLuaActionFailure(result, status, std::move(message));
        return false;
    }
    if (session->questOutcomeReload || session->questOutcomeSaving)
    {
        SetLuaActionFailure(result, status, "questOutcomeReloadRequired");
        return false;
    }

    CharacterScenarioQuest* quest = FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        const std::uint32_t questId   = action.actorId & kCharacterScenarioQuestIdMask;
        const auto&         completed = session->character->completedQuests;
        // A replayed outcome for a quest this session already settled adds nothing.
        if (std::any_of(completed.begin(), completed.end(), [questId](std::uint32_t id)
                        {
                            return (id & kCharacterScenarioQuestIdMask) == questId;
                        }))
        {
            DebugEventsFmt(
                "trace-events assertion=QUEST_OUTCOME result=alreadySettled questId={} milestone={} sessionId={}",
                questId,
                action.transitionMilestone,
                status.sessionId);
            return true;
        }
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action QuestOutcome: stale quest");
        return false;
    }
    if (action.transitionHasIdentity)
    {
        constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
        const std::uint64_t     currentIdentity =
            (session->registrationGeneration ^ kQuestDomain) * 1099511628211ULL ^ quest->registrationGeneration;
        if (currentIdentity != action.transitionExpectedQuestIdentity ||
            (action.transitionExpectedSessionGeneration != 0 &&
             action.transitionExpectedSessionGeneration != session->registrationGeneration))
        {
            DebugEventsFmt(
                "trace-events assertion=QUEST_OUTCOME result=stale questId={} milestone={} sessionId={}",
                quest->questId,
                action.transitionMilestone,
                status.sessionId);
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action QuestOutcome: stale quest identity");
            return false;
        }
    }
    if (!RecoverGenericVars(*session))
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action QuestOutcome: vars unknown");
        return false;
    }

    QuestOutcomeRequest request;
    request.questId             = quest->questId;
    request.milestone           = action.transitionMilestone;
    request.progFrom            = action.transitionProgFrom;
    request.rewards.exp         = action.questRewardExp;
    request.rewards.gil         = action.questRewardGil;
    request.rewards.sealCompany = action.questRewardSealCompany;
    request.rewards.sealAmount  = action.questRewardSealAmount;
    for (const MapLuaQuestConsumedItem& item : action.questRewardConsume)
    {
        request.rewards.consume.push_back({ item.itemId, item.quantity, item.packageId });
    }
    if (action.batchItemIds.size() != action.batchQuantities.size() ||
        action.batchItemIds.size() != action.batchQualities.size())
    {
        SetLuaActionFailure(result, status, "QuestOutcome invalid item batch");
        return false;
    }
    for (std::size_t index = 0; index < action.batchItemIds.size(); ++index)
    {
        const std::optional<MapLuaItemEntry> item = luaRuntime_ == nullptr
                                                        ? std::nullopt
                                                        : luaRuntime_->FindItemData(action.batchItemIds[index]);
        if (!item.has_value() || action.batchQuantities[index] == 0 || action.batchQualities[index] != 1)
        {
            SetLuaActionFailure(result, status, "QuestOutcome invalid reward item");
            return false;
        }
        request.rewards.items.push_back(
            { item->itemId, action.batchQuantities[index], kCharacterItemPackageNormal, item->maxStack, item->isRare });
    }
    const QuestRewardStackLimit stackLimit = [this](std::uint32_t itemId) -> std::uint32_t
    {
        if (luaRuntime_ == nullptr)
        {
            return 0;
        }
        const std::optional<MapLuaItemEntry> item = luaRuntime_->FindItemData(itemId);
        return item.has_value() ? item->maxStack : 0;
    };
    const std::uint32_t       nowUtc = CurrentSecondsUtc();
    PendingQuestOutcome       pending;
    const QuestOutcomeRefusal refusal = PrepareQuestOutcome(
        *session->character, request, levelGrowth_ ? &*levelGrowth_ : nullptr, stackLimit, nowUtc, pending);
    if (refusal != QuestOutcomeRefusal::None)
    {
        DebugEventsFmt(
            "trace-events assertion=QUEST_OUTCOME result={} questId={} milestone={} progFrom={} sessionId={}",
            questOutcomeRefusalName(refusal),
            quest->questId,
            action.transitionMilestone,
            action.transitionProgFrom,
            status.sessionId);
        std::string message = "failed to apply Lua runtime action QuestOutcome: ";
        message += questOutcomeRefusalName(refusal);
        SetLuaActionFailure(result, status, std::move(message));
        return false;
    }
    bool rewardModifiersChanged = false;
    for (auto& change : pending.itemChanges)
    {
        if (change.kind != ItemChangeKind::AddItem || change.packageId != kCharacterItemPackageNormal)
        {
            continue;
        }
        const auto catalog = luaRuntime_ ? luaRuntime_->FindItemData(change.item.itemId) : std::nullopt;
        if (catalog && catalog->durability != 0)
        {
            CharacterItemModifiers modifiers;
            modifiers.durability  = catalog->durability;
            change.item.modifiers = modifiers;
            for (auto& package : pending.character.itemPackages)
            {
                for (auto& item : package.items)
                {
                    if (item.serverItemId == change.item.serverItemId)
                    {
                        item.modifiers = modifiers;
                    }
                }
            }
            rewardModifiersChanged = true;
        }
    }
    // Equipment rewards need catalog durability in both persistence and client projection.
    if (rewardModifiersChanged)
    {
        pending.itemClientSends.clear();
        if (!BuildInventoryResync(session->ActorId(), pending.character, *session->character, pending.itemClientSends))
        {
            SetLuaActionFailure(result, status, "QuestOutcome reward inventory projection");
            return false;
        }
    }
    if (!QuestOutcomeAdmissible(*session, pending.character))
    {
        SetLuaActionFailure(result, status, "airship inventory outcome unknown");
        return false;
    }
    std::optional<CharacterCore> leveled;
    if (pending.experience.has_value() &&
        !PrepareLeveledCharacter(*session->character, *pending.experience, leveled))
    {
        SetLuaActionFailure(result, status, "QuestOutcome equipment parameters");
        return false;
    }

    // session and quest are re-resolved after the transaction; only copies
    // taken here cross it.
    const std::uint16_t      slot            = quest->slot;
    const std::uint32_t      ownerId         = session->sessionId;
    const std::uint64_t      ownerGeneration = session->registrationGeneration;
    InventorySaveResult      outcome         = InventorySaveResult::NotSaved;
    CharacterRepositoryError saveError       = CharacterRepositoryError::None;
    {
        QuestOutcomeSavingGuard          saving(sessions_, *session);
        const CharacterTransactionResult saved = SaveQuestOutcome(pending, nowUtc);
        outcome                                = saved.outcome;
        saveError                              = saved.save.error;
        session                                = saving.Live();
    }
    if (session == nullptr)
    {
        if (outcome != InventorySaveResult::NotSaved)
        {
            holdReplacementSession(sessions_, ownerId, QuestOutcomeReload{ pending.questId, false, {} });
        }
        result.characterRepositoryError = saveError;
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action QuestOutcome: session replaced");
        return false;
    }
    // Generated item ids may be saved even when the outcome is not known.
    session->character->nextGeneratedServerItemIdFloor =
        std::max(session->character->nextGeneratedServerItemIdFloor, pending.character.nextGeneratedServerItemIdFloor);
    if (outcome == InventorySaveResult::Unknown)
    {
        session->questOutcomeReload = QuestOutcomeReload{ pending.questId, false, {} };
        DebugEventsFmt(
            "trace-events assertion=QUEST_OUTCOME result=unknown questId={} milestone={} sessionId={}",
            pending.questId,
            action.transitionMilestone,
            status.sessionId);
        result.characterRepositoryError = saveError;
        SetLuaActionFailure(result, status, "questOutcomeUnknown");
        return false;
    }
    if (outcome != InventorySaveResult::Saved)
    {
        DebugEventsFmt(
            "trace-events assertion=QUEST_OUTCOME result=notSaved questId={} milestone={} sessionId={}",
            pending.questId,
            action.transitionMilestone,
            status.sessionId);
        result.characterRepositoryError = saveError;
        return FailLuaAction(result, status, "QuestOutcome");
    }

    const MapRuntimeError     priorError  = result.error;
    const MapLuaRuntimeStatus priorStatus = result.luaRuntimeStatus;
    if (!pending.itemChanges.empty())
    {
        ApplyAirshipInventory(*session->character, pending.character, 0);
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(pending.itemClientSends.begin()),
            std::make_move_iterator(pending.itemClientSends.end()));
    }
    for (const QuestRewardGrant& grant : pending.currencyGrants)
    {
        static_cast<void>(AppendQuestObtainMessage(*this, result, status, grant.itemId, grant.amount, "QuestOutcome"));
        keepSavedResult(result, priorError, priorStatus, "obtain message", pending.questId);
    }
    if (!pending.milestoneAlreadySaved)
    {
        for (const QuestRewardItem& item : request.rewards.items)
        {
            static_cast<void>(AppendQuestObtainMessage(*this, result, status, item.itemId, item.quantity, "QuestOutcome"));
            keepSavedResult(result, priorError, priorStatus, "obtain message", pending.questId);
        }
    }
    if (pending.experience.has_value())
    {
        static_cast<void>(PublishPlayerExperience(result, status, *session, *pending.experience, leveled));
        keepSavedResult(result, priorError, priorStatus, "experience", pending.questId);
        // A level-up places commands, and each placement saves hotbar rows.
        MapSession* live = sessions_.GetSession(ownerId);
        if (live == nullptr || live->registrationGeneration != ownerGeneration || !live->character.has_value())
        {
            return true;
        }
    }
    PublishQuestOutcomeCompletion(result, status, *session, pending.questId, slot);
    DebugEventsFmt(
        "trace-events assertion=QUEST_OUTCOME result={} questId={} milestone={} sessionId={}",
        pending.milestoneAlreadySaved ? "milestoneAlreadySaved" : "applied",
        pending.questId,
        action.transitionMilestone,
        status.sessionId);
    return true;
}

void MapRuntime::PublishQuestOutcomeCompletion(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    MapSession&                session,
    std::uint32_t              questId,
    std::uint16_t              slot,
    bool                       invokeHook)
{
    const MapRuntimeError     priorError  = result.error;
    const MapLuaRuntimeStatus priorStatus = result.luaRuntimeStatus;
    static_cast<void>(AppendQuestGameMessage(*this, result, status, kQuestMessageCompleteTextId, questId, "QuestOutcome"));
    keepSavedResult(result, priorError, priorStatus, "completion message", questId);

    if (Quest* activeQuest = FindQuestById(session, questId); activeQuest != nullptr)
    {
        appendQuestEnpcCompletionClearBroadcasts(
            result, session, *activeQuest, SessionQuestEnpcRegistry(), luaRuntime_);
    }
    CharacterCore& character = *session.character;
    std::erase_if(character.scenarioQuests, [questId](const CharacterScenarioQuest& quest)
                  {
                      return (quest.questId & kCharacterScenarioQuestIdMask) == questId;
                  });
    session.activeQuests.erase(questId);
    if (std::find(character.completedQuests.begin(), character.completedQuests.end(), questId) ==
        character.completedQuests.end())
    {
        character.completedQuests.push_back(questId);
    }
    // The settlement cleared every CharVar under the quest prefix in its transaction.
    const std::string prefix = BuildQuestVarPrefix(questId);
    std::erase_if(character.vars, [&prefix](const CharacterVar& var)
                  {
                      return var.name.rfind(prefix, 0) == 0;
                  });
    luaPlayersInWorldStale_              = true;
    session.pendingActorSpawnHookRefresh = true;

    if (luaRuntime_ != nullptr && invokeHook)
    {
        std::string_view zoneName = status.zoneName;
        if (const ZoneDefinition* zone = zoneRegistry_.GetZone(status.zoneId); zone != nullptr)
        {
            zoneName = zone->zoneName;
        }
        MapLuaRuntimeStatus hookStatus =
            luaRuntime_->CallQuestHookById(session, status.zoneId, zoneName, questId, "onCompleteQuest", true, true);
        static_cast<void>(ApplyLuaRuntimeStatus(result, session, hookStatus));
        keepSavedResult(result, priorError, priorStatus, "onCompleteQuest", questId);
    }

    static_cast<void>(appendQuestJournalClearClientUpdate(result, status, session, slot, "QuestOutcome"));
    keepSavedResult(result, priorError, priorStatus, "journal clear", questId);
}

bool MapRuntime::ApplyLuaQuestClearData(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestClearData");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestClearData");
    }

    quest->currentPhase = 0;
    quest->questFlags   = 0;
    quest->counters     = {};
    quest->npcLsFrom    = 0;
    quest->npcLsMsgStep = 0;

    // Flags, Prog, Counter0..3, and Milestone:* all live on named CharVars
    // under this quest's prefix. A native clear must reach the store every
    // one of those reads, not just the row, or a re-accept sees stale state
    // (a stale milestone marker in particular would skip re-paying a reward
    // the replayed quest is meant to grant again). Absent vars stay absent.
    const std::string prefix = BuildQuestVarPrefix(quest->questId);
    for (CharacterVar& var : session->character->vars)
    {
        if (var.name.rfind(prefix, 0) != 0)
        {
            continue;
        }
        const CharacterSaveResult varResult = SetCharacterVar(
            session->character->id,
            var.name,
            0,
            0);
        if (!varResult.Succeeded())
        {
            result.characterRepositoryError = varResult.error;
            return FailLuaAction(result, status, "QuestClearData");
        }
        var.value  = 0;
        var.expiry = 0;
        RecordNativeVarWrite(*session, var.name);
    }

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestClearData"))
    {
        return false;
    }

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaPlayerAddQuest(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0 || action.questId == 0)
    {
        return FailLuaAction(result, status, "PlayerAddQuest");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "PlayerAddQuest");
    }

    const bool          coupled = action.questRecruitCompany != 0;
    const std::uint32_t masked  = action.questId & kCharacterScenarioQuestIdMask;
    if (coupled)
    {
        if (session->questOutcomeReload || session->questOutcomeSaving)
        {
            SetLuaActionFailure(result, status, "questOutcomeReloadRequired");
            return false;
        }
        // A coupled acceptance of a quest already in the journal changes nothing.
        if (std::any_of(session->character->scenarioQuests.begin(), session->character->scenarioQuests.end(), [masked](const CharacterScenarioQuest& existing)
                        {
                            return (existing.questId & kCharacterScenarioQuestIdMask) == masked;
                        }))
        {
            return true;
        }
        if (!RecoverGenericVars(*session))
        {
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddQuest: vars unknown");
            return false;
        }
    }

    std::optional<std::uint16_t> slot = findFreeScenarioQuestSlot(*session->character);
    if (!slot.has_value())
    {
        const auto& held = session->character->scenarioQuests;
        if (std::any_of(held.begin(), held.end(), [masked](const CharacterScenarioQuest& existing)
                        {
                            return (existing.questId & kCharacterScenarioQuestIdMask) == masked;
                        }))
        {
            return true;
        }
        // questSilent covers only the acceptance lines, not the refusal.
        return AppendLuaActionResult(
            result,
            status,
            SendGameMessage(
                status.sessionId,
                kWorldMasterActorId,
                kWorldMasterActorId,
                kQuestMessageJournalFullTextId,
                protocol::map::kMessageTypeSystem),
            "PlayerAddQuest");
    }

    CharacterScenarioQuest quest;
    quest.slot         = *slot;
    quest.questId      = action.questId;
    quest.questData    = "{}";
    quest.questFlags   = 0;
    quest.currentPhase = 0;
    if (coupled)
    {
        CharacterCore            copy      = *session->character;
        const std::uint32_t      ownerId   = session->sessionId;
        InventorySaveResult      outcome   = InventorySaveResult::NotSaved;
        CharacterRepositoryError saveError = CharacterRepositoryError::None;
        {
            QuestOutcomeSavingGuard          saving(sessions_, *session);
            const CharacterTransactionResult accepted = SaveQuestAcceptance(copy, quest, action.questRecruitCompany);
            outcome                                   = accepted.outcome;
            saveError                                 = accepted.save.error;
            session                                   = saving.Live();
        }
        if (session == nullptr)
        {
            if (outcome != InventorySaveResult::NotSaved)
            {
                holdReplacementSession(sessions_, ownerId, QuestOutcomeReload{ masked, true, quest });
            }
            result.characterRepositoryError = saveError;
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerAddQuest: session replaced");
            return false;
        }
        if (outcome == InventorySaveResult::Unknown)
        {
            session->questOutcomeReload     = QuestOutcomeReload{ masked, true, quest };
            result.characterRepositoryError = saveError;
            SetLuaActionFailure(result, status, "questOutcomeUnknown");
            return false;
        }
        if (outcome != InventorySaveResult::Saved)
        {
            result.characterRepositoryError = saveError;
            return FailLuaAction(result, status, "PlayerAddQuest");
        }
        const bool recruitChanged          = session->character->gcRankLimsa != copy.gcRankLimsa ||
                                             session->character->gcRankGridania != copy.gcRankGridania || session->character->gcRankUldah != copy.gcRankUldah;
        session->character->gcRankLimsa    = copy.gcRankLimsa;
        session->character->gcRankGridania = copy.gcRankGridania;
        session->character->gcRankUldah    = copy.gcRankUldah;
        if (recruitChanged)
        {
            const auto& character = *session->character;
            auto        packet    = protocol::map::BuildSetGrandCompanyPacket(character.id, character.gcCurrent, character.gcRankLimsa, character.gcRankGridania, character.gcRankUldah);
            // Packet publication cannot interrupt application of a saved acceptance.
            if (packet)
            {
                auto peerPacket         = *packet;
                packet->header.targetId = session->sessionId;
                result.clientSends.push_back(std::move(*packet));
                peerPacket.header.targetId = 0;
                BroadcastToZone(character.EffectiveZoneId(), { std::move(peerPacket) }, session->sessionId, character.position, SessionBroadcastScope(*session));
            }
        }
        const std::string prefix = BuildQuestVarPrefix(masked);
        std::erase_if(session->character->vars, [&prefix](const CharacterVar& var)
                      {
                          return var.name.rfind(prefix, 0) == 0;
                      });
        luaPlayersInWorldStale_ = true;
    }
    session->character->scenarioQuests.push_back(std::move(quest));
    CharacterScenarioQuest& addedQuest = session->character->scenarioQuests.back();
    session->character->RegisterScenarioQuest(addedQuest);

    if (!coupled &&
        !PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            addedQuest,
            "PlayerAddQuest"))
    {
        return false;
    }

    // Same-hook ENpc refreshes look the quest up here; a re-add keeps the
    // live ENpc bookkeeping of an entry that already exists.
    if (FindQuestById(*session, addedQuest.questId) == nullptr)
    {
        Quest activeQuest;
        activeQuest.questId  = addedQuest.questId;
        activeQuest.actorId  = QuestActorIdFromId(addedQuest.questId);
        activeQuest.sequence = addedQuest.currentPhase;
        session->activeQuests.emplace(addedQuest.questId, std::move(activeQuest));
    }

    // Acceptance clears the offer marker on an actor already on screen.
    session->pendingActorSpawnHookRefresh = true;

    if (!appendQuestJournalClientUpdate(
            result,
            status,
            *session,
            addedQuest,
            "PlayerAddQuest"))
    {
        return false;
    }

    if (action.questSilent)
    {
        return true;
    }

    if (!AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessageAddTextId,
            addedQuest.questId,
            "PlayerAddQuest") ||
        !AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessagePhaseTextId,
            addedQuest.questId,
            "PlayerAddQuest"))
    {
        return false;
    }

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        addedQuest);
}

bool MapRuntime::ApplyLuaPlayerCompleteQuest(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "PlayerCompleteQuest");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "PlayerCompleteQuest");
    }

    auto quest =
        std::find_if(
            session->character->scenarioQuests.begin(),
            session->character->scenarioQuests.end(),
            [&action](const CharacterScenarioQuest& candidate)
            {
                return candidate.PackedQuestId() == action.actorId;
            });
    if (quest == session->character->scenarioQuests.end())
    {
        ShowDebugFmt(
            "completeQuest skipped - quest not in journal: questId={}",
            action.questId);
        return true;
    }

    const CharacterScenarioQuest completedQuest = *quest;
    CharacterSaveResult          completeResult =
        CompleteScenarioQuestAndRemoveActive(
            session->character->id,
            completedQuest.PackedQuestId());
    if (!completeResult.Succeeded())
    {
        result.characterRepositoryError = completeResult.error;
        return FailLuaAction(result, status, "PlayerCompleteQuest");
    }

    if (!AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessageCompleteTextId,
            completedQuest.questId,
            "PlayerCompleteQuest"))
    {
        return false;
    }

    Quest* activeQuest = FindQuestById(*session, completedQuest.questId);
    if (activeQuest != nullptr)
    {
        appendQuestEnpcCompletionClearBroadcasts(
            result, *session, *activeQuest, SessionQuestEnpcRegistry(), luaRuntime_);
    }

    session->character->scenarioQuests.erase(quest);
    session->activeQuests.erase(completedQuest.questId);

    std::vector<std::uint32_t>& completedQuests = session->character->completedQuests;
    if (std::find(completedQuests.begin(), completedQuests.end(), completedQuest.questId) ==
        completedQuests.end())
    {
        completedQuests.push_back(completedQuest.questId);
    }

    // A completion can open a follow-up offer on an actor already on screen.
    session->pendingActorSpawnHookRefresh = true;

    // Completion tombstones the quest handle exactly as abandonment does, so
    // the CharVar lifecycle reset needs the same post-removal hook.
    if (luaRuntime_ != nullptr && completedQuest.questId != 0)
    {
        std::string_view      zoneName = status.zoneName;
        const ZoneDefinition* zone     = zoneRegistry_.GetZone(status.zoneId);
        if (zone != nullptr)
        {
            zoneName = zone->zoneName;
        }

        MapLuaRuntimeStatus hookStatus =
            luaRuntime_->CallQuestHookById(
                *session,
                status.zoneId,
                zoneName,
                completedQuest.questId,
                "onCompleteQuest",
                true);
        if (!ApplyLuaRuntimeStatus(result, *session, hookStatus))
        {
            return false;
        }
    }

    return appendQuestJournalClearClientUpdate(
        result,
        status,
        *session,
        completedQuest.slot,
        "PlayerCompleteQuest");
}

bool MapRuntime::ApplyLuaPlayerAbandonQuest(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0)
    {
        return FailLuaAction(result, status, "PlayerAbandonQuest");
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "PlayerAbandonQuest");
    }

    auto quest =
        std::find_if(
            session->character->scenarioQuests.begin(),
            session->character->scenarioQuests.end(),
            [&action](const CharacterScenarioQuest& candidate)
            {
                return candidate.PackedQuestId() == action.actorId;
            });
    if (quest == session->character->scenarioQuests.end())
    {
        return true;
    }

    const CharacterScenarioQuest abandonedQuest = *quest;
    CharacterSaveResult          removeResult =
        RemoveScenarioQuest(
            session->character->id,
            abandonedQuest.PackedQuestId());
    if (!removeResult.Succeeded())
    {
        result.characterRepositoryError = removeResult.error;
        return FailLuaAction(result, status, "PlayerAbandonQuest");
    }

    // Abandonment strands icons identically to completion (see
    // appendQuestEnpcCompletionClearBroadcasts): drain before erase.
    Quest* activeQuest = FindQuestById(*session, abandonedQuest.questId);
    if (activeQuest != nullptr)
    {
        appendQuestEnpcCompletionClearBroadcasts(
            result, *session, *activeQuest, SessionQuestEnpcRegistry(), luaRuntime_);
    }

    session->character->scenarioQuests.erase(quest);
    session->activeQuests.erase(abandonedQuest.questId);

    // Abandonment puts the quest back on offer, so its marker has to come back.
    session->pendingActorSpawnHookRefresh = true;

    if (luaRuntime_ != nullptr && abandonedQuest.questId != 0)
    {
        std::string_view      zoneName = status.zoneName;
        const ZoneDefinition* zone     = zoneRegistry_.GetZone(status.zoneId);
        if (zone != nullptr)
        {
            zoneName = zone->zoneName;
        }

        MapLuaRuntimeStatus hookStatus =
            luaRuntime_->CallQuestHookById(
                *session,
                status.zoneId,
                zoneName,
                abandonedQuest.questId,
                "onAbandonQuest",
                true);
        if (!ApplyLuaRuntimeStatus(result, *session, hookStatus))
        {
            return false;
        }
    }

    if (!AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessageAbandonTextId,
            abandonedQuest.questId,
            "PlayerAbandonQuest"))
    {
        return false;
    }

    return appendQuestJournalClearClientUpdate(
        result,
        status,
        *session,
        abandonedQuest.slot,
        "PlayerAbandonQuest");
}

// Puts a completed quest back on offer. Quest CharVars are left to the
// caller (clearVarsWithPrefix): completion already cleared them, and a
// reset that re-grants the quest sets its own. The client reads the
// completion bitfield on request, so the next journal read sees the change.
bool MapRuntime::ApplyLuaPlayerRemoveCompletedQuest(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (action.questId == 0 || session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "PlayerRemoveCompletedQuest");
    }

    std::vector<std::uint32_t>& completedQuests = session->character->completedQuests;
    const auto                  completed =
        std::find(completedQuests.begin(), completedQuests.end(), action.questId);
    if (completed == completedQuests.end())
    {
        return true;
    }

    CharacterSaveResult removeResult =
        RemoveCompletedQuest(session->character->id, action.questId);
    if (!removeResult.Succeeded())
    {
        result.characterRepositoryError = removeResult.error;
        return FailLuaAction(result, status, "PlayerRemoveCompletedQuest");
    }

    completedQuests.erase(completed);
    luaPlayersInWorldStale_ = true;
    // The quest is on offer again, so its giver's marker has to come back.
    session->pendingActorSpawnHookRefresh = true;
    return true;
}

namespace
{

CharacterSaveResult allSaintsWakeSaveFailure()
{
    return { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "seasonal inventory authority changed" }, 0 };
}

bool allSaintsWakeImageMatches(const CharacterCore& image)
{
    std::vector<InventoryRawBeforeItem> raw;
    bool                                pending = false;
    CharacterRepositoryError            error   = CharacterRepositoryError::None;
    return InventoryRawBeforeMatches(image.id, image, raw, pending, {}, error);
}

// A false return sets `full` when the only obstacle is package capacity, so the caller can explain it.
template <typename Claim>
bool prepareAllSaintsWakeCookies(Claim& claim, const CharacterCore& character, const MapLuaItemEntry& catalog, const std::uint32_t itemId, const std::uint32_t quantity, bool& full)
{
    CharacterCore      copy = character;
    InventoryOperation operation;
    operation.packageId = kCharacterItemPackageNormal;
    operation.itemId    = itemId;
    operation.quantity  = quantity;
    operation.quality   = 1;
    operation.maxStack  = catalog.maxStack;
    auto plan           = ApplyInventoryOperations(copy, character.id, std::span(&operation, 1));
    if (!plan.Succeeded() || plan.stateChanges.empty())
    {
        full = plan.error == InventoryOperationError::Full;
        return false;
    }
    claim.before      = character;
    claim.after       = std::move(copy);
    claim.clientSends = std::move(plan.clientSends);
    claim.itemChanges = std::move(plan.stateChanges);
    return true;
}

template <typename Claim>
CharacterTransactionResult saveAllSaintsWakeCookies(const Claim& claim)
{
    return RunCharacterTransaction(claim.request.characterId, [&]() -> CharacterSaveResult
                                   {
                                       if (!allSaintsWakeImageMatches(*claim.before))
                                       {
                                           return allSaintsWakeSaveFailure();
                                       }
                                       return WriteItemChangesInCurrentTransaction(claim.request.characterId, claim.itemChanges);
                                   });
}

} // namespace

AllSaintsWakeResult MapRuntime::SettleAllSaintsWakeImp(const AllSaintsWakeRequest& request)
{
    AllSaintsWakeResult result;
    auto*               session = sessions_.GetSession(request.sessionId);
    const auto          now     = AllSaintsWakeNow().unixMillis;
    if (request.operation == AllSaintsWakeOperation::ClaimImp)
    {
        if (allSaintsWakeDefinition_.riddles.empty() ||
            std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                        {
                            return entry.second.request.actorId == request.actorId &&
                                   entry.second.request.actorGeneration == request.actorGeneration;
                        }))
        {
            result.refusal = "claimed";
            return result;
        }
        auto&              actor = allSaintsWakeActors_.at(request.actorId);
        AllSaintsWakeClaim claim;
        claim.request         = request;
        claim.request.claimId = nextAllSaintsWakeClaim_++;
        claim.homeIndex       = actor.homeIndex;
        claim.expiresAtMillis = now + allSaintsWakeDefinition_.impLeaseMillis;
        static thread_local std::mt19937 random{ std::random_device{}() };
        const auto                       draw = [&](const std::uint32_t upper)
        {
            return (allSaintsWakeRandom_ ? allSaintsWakeRandom_(upper) : std::uniform_int_distribution<std::uint32_t>(0, upper - 1)(random)) % upper;
        };
        const auto& riddle = allSaintsWakeDefinition_.riddles[draw(static_cast<std::uint32_t>(allSaintsWakeDefinition_.riddles.size()))];
        result.question    = riddle.question;
        // The answer plus two of the other four candidates, shuffled. Answer key question + 1:
        // xivl-client-scripts:docs/impish-impositions-client-contract.md, Question bank and producer boundary.
        std::array<std::uint32_t, 4> others{};
        std::size_t                  otherCount = 0;
        for (const auto candidate : riddle.candidates)
        {
            if (candidate != riddle.question + 1 && otherCount < others.size())
            {
                others[otherCount++] = candidate;
            }
        }
        if (otherCount != others.size())
        {
            return {};
        }
        for (std::uint32_t index = 0; index < 2; ++index)
        {
            std::swap(others[index], others[index + draw(static_cast<std::uint32_t>(others.size()) - index)]);
        }
        result.choices = { riddle.question + 1, others[0], others[1] };
        for (auto count = static_cast<std::uint32_t>(result.choices.size()); count > 1; --count)
        {
            std::swap(result.choices[count - 1], result.choices[draw(count)]);
        }
        result.expectedChoice = static_cast<std::uint32_t>(std::find(result.choices.begin(), result.choices.end(), riddle.question + 1) - result.choices.begin()) + 1;
        claim.expectedChoice  = result.expectedChoice;
        result.claimId        = claim.request.claimId;
        allSaintsWakeClaims_.emplace(result.claimId, std::move(claim));
        actor.privateViewerId = request.characterId;
        // The finder keeps the current event actor while its public slot is replaced.
        auto remove = protocol::map::BuildRemoveActorPacket(request.actorId);
        if (remove)
        {
            for (const auto viewer : players_.SessionsInZone(request.zoneId))
            {
                auto* other = sessions_.GetSession(viewer);
                if (other && other->character && other->character->id != request.characterId)
                {
                    if (std::erase(other->streamedActorIds, request.actorId) != 0)
                    {
                        AppendPendingSessionSends(viewer, { *remove });
                    }
                }
            }
        }
        result.applied = true;
        result.refusal = "none";
        return result;
    }

    const auto found = allSaintsWakeClaims_.find(request.claimId);
    if (found == allSaintsWakeClaims_.end())
    {
        return result;
    }
    auto&       claim = found->second;
    const auto& held  = claim.request;
    if (held.operation != AllSaintsWakeOperation::ClaimImp || held.characterId != request.characterId ||
        held.sessionGeneration != request.sessionGeneration || held.actorId != request.actorId ||
        held.actorGeneration != request.actorGeneration || held.interactionGeneration != request.interactionGeneration ||
        held.questIdentity != request.questIdentity)
    {
        result.refusal = "stale";
        return result;
    }
    result.claimId = request.claimId;
    if (request.operation == AllSaintsWakeOperation::ReleaseImp)
    {
        if (!claim.before && !claim.granted)
        {
            claim.retiring    = true;
            claim.endAtMillis = now;
        }
        result.applied = true;
        return result;
    }
    if (claim.granted || claim.before || claim.retiring || now >= claim.expiresAtMillis || (request.choice != 0 && request.choice != 1))
    {
        result.refusal = "settledOrStale";
        return result;
    }
    const auto catalog  = luaRuntime_->FindItemData(allSaintsWakeDefinition_.cookieItemId);
    const auto quantity = request.choice == 0 ? allSaintsWakeDefinition_.correctCookies : allSaintsWakeDefinition_.wrongCookies;
    bool       full     = false;
    if (!catalog || !QuestOutcomeAdmissible(*session, *session->character) || outerGenericVars_ ||
        !prepareAllSaintsWakeCookies(claim, *session->character, *catalog, allSaintsWakeDefinition_.cookieItemId, quantity, full))
    {
        // Lua explains only a capacity refusal to the player.
        result.refusal = full ? "inventoryFull" : "inventoryUnavailable";
        return result;
    }
    // Reserve the identity before paying. A failed publication retains this reservation.
    const auto& actor = allSaintsWakeActors_.at(request.actorId);
    const auto& city  = allSaintsWakeDefinition_.cities[actor.cityIndex];
    for (std::uint32_t slot = city.impSlots + 1; slot < kAllSaintsWakeCityActorNumberCount; ++slot)
    {
        const auto id = MakeNpcActorId(request.zoneId, kAllSaintsWakeActorNumberBase + static_cast<std::uint32_t>(actor.cityIndex) * kAllSaintsWakeCityActorNumberCount + slot);
        if (!allSaintsWakeActors_.contains(id) &&
            std::none_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                         {
                             return entry.second.basketActorId == id;
                         }))
        {
            claim.basketActorId    = id;
            claim.basketGeneration = nextAllSaintsWakeActorGeneration_++;
            break;
        }
    }
    if (claim.basketActorId == 0)
    {
        claim.before.reset();
        claim.after.reset();
        return result;
    }
    {
        QuestOutcomeSavingGuard saving(sessions_, *session);
        claim.resultCode = saveAllSaintsWakeCookies(claim).outcome;
    }
    if (claim.resultCode != InventorySaveResult::NotSaved)
    {
        claim.expiresAtMillis = now + RealMillisCeil(EorzeaClock::Minutes{ allSaintsWakeDefinition_.basketLifetimeEorzeaMinutes });
        claim.endAtMillis     = now + allSaintsWakeDefinition_.impFinalizeDelayMillis;
    }
    static_cast<void>(RecoverAllSaintsWakeClaim(request.claimId));
    result.resultCode = claim.resultCode;
    result.applied    = claim.granted;
    result.quantity   = claim.granted ? quantity : 0;
    result.refusal    = claim.granted ? "none" : "saveFailed";
    return result;
}

AllSaintsWakeResult MapRuntime::SettleAllSaintsWakeBasket(const AllSaintsWakeRequest& request)
{
    AllSaintsWakeResult result;
    auto*               session = sessions_.GetSession(request.sessionId);
    auto&               actor   = allSaintsWakeActors_.at(request.actorId);
    if (actor.claimedCharacters.contains(request.characterId) ||
        std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                    {
                        return entry.second.request.operation == AllSaintsWakeOperation::SearchBasket &&
                               entry.second.request.actorId == request.actorId && entry.second.request.actorGeneration == request.actorGeneration &&
                               entry.second.request.characterId == request.characterId && (entry.second.before || entry.second.granted);
                    }))
    {
        result.refusal = "claimed";
        return result;
    }
    const auto         catalog = luaRuntime_->FindItemData(allSaintsWakeDefinition_.cookieItemId);
    AllSaintsWakeClaim claim;
    claim.request         = request;
    claim.request.claimId = nextAllSaintsWakeClaim_++;
    bool full             = false;
    if (!catalog || !QuestOutcomeAdmissible(*session, *session->character) || outerGenericVars_ ||
        !prepareAllSaintsWakeCookies(claim, *session->character, *catalog, allSaintsWakeDefinition_.cookieItemId, allSaintsWakeDefinition_.basketCookies, full))
    {
        result.refusal = full ? "inventoryFull" : "inventoryUnavailable";
        return result;
    }
    result.claimId = claim.request.claimId;
    allSaintsWakeClaims_.emplace(result.claimId, std::move(claim));
    auto& saved = allSaintsWakeClaims_.at(result.claimId);
    {
        QuestOutcomeSavingGuard saving(sessions_, *session);
        saved.resultCode = saveAllSaintsWakeCookies(saved).outcome;
    }
    static_cast<void>(RecoverAllSaintsWakeClaim(result.claimId));
    result.resultCode = saved.resultCode;
    result.applied    = saved.granted;
    result.quantity   = saved.granted ? allSaintsWakeDefinition_.basketCookies : 0;
    result.refusal    = saved.granted ? "none" : "saveFailed";
    return result;
}

AllSaintsWakeResult MapRuntime::SettleAllSaintsWakePrize(const AllSaintsWakeRequest& request)
{
    AllSaintsWakeResult result;
    // Only confirmed native menu returns are admitted.
    if (request.choice < 11 || request.choice > 14)
    {
        return result;
    }
    const auto prize   = std::find_if(allSaintsWakeDefinition_.prizes.begin(), allSaintsWakeDefinition_.prizes.end(), [&](const auto& entry)
                                      {
                                        return entry.menuReturn == request.choice;
                                      });
    auto*      session = sessions_.GetSession(request.sessionId);
    if (prize == allSaintsWakeDefinition_.prizes.end() || outerGenericVars_ ||
        !QuestOutcomeAdmissible(*session, *session->character) ||
        std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                    {
                        return entry.second.request.characterId == request.characterId &&
                               entry.second.request.interactionGeneration == request.interactionGeneration &&
                               entry.second.request.sessionGeneration == request.sessionGeneration &&
                               entry.second.request.operation == AllSaintsWakeOperation::ExchangePrize;
                    }))
    {
        return result;
    }
    const auto catalog = luaRuntime_->FindItemData(prize->itemId);
    if (!catalog)
    {
        return result;
    }
    QuestOutcomeRequest outcome;
    outcome.questId                = allSaintsWakeDefinition_.questId;
    outcome.milestone              = "prize:trade";
    outcome.allowCompletedExchange = true;
    outcome.rewards.consume.push_back({ allSaintsWakeDefinition_.cookieItemId, prize->cookieCost, kCharacterItemPackageNormal });
    // Original prizes are refused when already owned, at any quality.
    outcome.rewards.items.push_back({ prize->itemId, 1, kCharacterItemPackageNormal, catalog->maxStack, true });
    PendingQuestOutcome pending;
    const auto          refusal = PrepareQuestOutcome(*session->character, outcome, nullptr, {}, CurrentSecondsUtc(), pending);
    if (refusal != QuestOutcomeRefusal::None || pending.milestoneAlreadySaved || !QuestOutcomeAdmissible(*session, pending.character))
    {
        result.refusal = std::string(questOutcomeRefusalName(refusal));
        return result;
    }
    if (catalog->durability != 0)
    {
        CharacterItemModifiers modifiers;
        modifiers.durability = catalog->durability;
        for (auto& package : pending.character.itemPackages)
        {
            for (auto& item : package.items)
            {
                if (item.itemId == prize->itemId)
                {
                    item.modifiers = modifiers;
                }
            }
        }
        for (auto& change : pending.itemChanges)
        {
            if (change.item.itemId == prize->itemId)
            {
                change.item.modifiers = modifiers;
            }
        }
        pending.itemClientSends.clear();
        if (!BuildInventoryResync(request.characterId, pending.character, *session->character, pending.itemClientSends))
        {
            return result;
        }
    }
    AllSaintsWakeClaim claim;
    claim.request         = request;
    claim.request.claimId = nextAllSaintsWakeClaim_++;
    claim.before          = *session->character;
    claim.after           = pending.character;
    claim.clientSends     = std::move(pending.itemClientSends);
    result.claimId        = claim.request.claimId;
    allSaintsWakeClaims_.emplace(result.claimId, std::move(claim));
    auto& saved = allSaintsWakeClaims_.at(result.claimId);
    {
        QuestOutcomeSavingGuard saving(sessions_, *session);
        saved.resultCode = SaveQuestOutcome(pending, CurrentSecondsUtc()).outcome;
    }
    static_cast<void>(RecoverAllSaintsWakeClaim(result.claimId));
    result.resultCode = saved.resultCode;
    result.applied    = saved.granted;
    result.quantity   = saved.granted ? 1 : 0;
    result.refusal    = saved.granted ? "none" : "saveFailed";
    return result;
}

bool MapRuntime::RecoverAllSaintsWakeClaim(const std::uint64_t claimId)
{
    const auto found = allSaintsWakeClaims_.find(claimId);
    if (found == allSaintsWakeClaims_.end())
    {
        return false;
    }
    auto&      claim           = found->second;
    const auto claimingSession = [&]() -> MapSession*
    {
        auto* owner = sessions_.FindSessionByCharacterId(claim.request.characterId);
        return owner && owner->sessionId == claim.request.sessionId &&
                       owner->registrationGeneration == claim.request.sessionGeneration && owner->character
                   ? owner
                   : nullptr;
    };
    const auto closeClaim = [&]
    {
        if (claim.request.operation == AllSaintsWakeOperation::SearchBasket)
        {
            const auto actor = allSaintsWakeActors_.find(claim.request.actorId);
            if (actor != allSaintsWakeActors_.end() && actor->second.definition.registrationGeneration == claim.request.actorGeneration)
            {
                // An uncertain payment still consumes this basket's share to prevent a second grant.
                actor->second.claimedCharacters.insert(claim.request.characterId);
            }
        }
        claim.retiring    = true;
        claim.endAtMillis = AllSaintsWakeNow().unixMillis;
        claim.before.reset();
        claim.after.reset();
        claim.itemChanges.clear();
        claim.clientSends.clear();
        claim.basketActorId = 0;
        if (auto* owner = claimingSession())
        {
            owner->questOutcomeSaving     = false;
            owner->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;
            if (claim.request.operation == AllSaintsWakeOperation::ExchangePrize)
            {
                owner->questOutcomeReload = QuestOutcomeReload{ allSaintsWakeDefinition_.questId, false, {} };
            }
        }
        return true;
    };
    auto* session = claimingSession();
    if (claim.resultCode == InventorySaveResult::Unknown && !session)
    {
        // Close the local claim without holding or overwriting a replacement's loaded inventory.
        return closeClaim();
    }
    if (claim.resultCode == InventorySaveResult::Unknown)
    {
        if (session)
        {
            session->questOutcomeSaving = true;
        }
        auto       resolved = InventorySaveResult::Unknown;
        const auto read     = RunCharacterTransaction(claim.request.characterId, [&]() -> CharacterSaveResult
                                                      {
                                                      if (allSaintsWakeImageMatches(*claim.after))
                                                      {
                                                          resolved = InventorySaveResult::Saved;
                                                      }
                                                      else if (allSaintsWakeImageMatches(*claim.before))
                                                      {
                                                          resolved = InventorySaveResult::NotSaved;
                                                      }
                                                      return {};
                                                      });
        if (read.outcome != InventorySaveResult::Saved)
        {
            return false;
        }
        if (resolved == InventorySaveResult::Unknown)
        {
            // A proven neither-image claim closes without replaying payment or holding the live session.
            return closeClaim();
        }
        claim.resultCode = resolved;
        session          = claimingSession();
    }
    if (claim.resultCode == InventorySaveResult::NotSaved)
    {
        if (session && claim.before)
        {
            session->questOutcomeSaving = false;
        }
        claim.before.reset();
        claim.after.reset();
        claim.itemChanges.clear();
        claim.clientSends.clear();
        claim.basketActorId = 0;
        return true;
    }
    if (!claim.granted)
    {
        // Mark paid before any publication or hook can reenter settlement.
        claim.granted = true;
        if (session && session->character)
        {
            ApplyAirshipInventory(*session->character, *claim.after, 0);
            session->questOutcomeSaving = false;
            AppendPendingSessionSends(session->sessionId, std::vector<protocol::SubPacket>(claim.clientSends));
            if (claim.request.operation == AllSaintsWakeOperation::ExchangePrize)
            {
                const auto active = std::find_if(session->character->scenarioQuests.begin(), session->character->scenarioQuests.end(), [&](const auto& quest)
                                                 {
                                                     return (quest.questId & kCharacterScenarioQuestIdMask) == allSaintsWakeDefinition_.questId;
                                                 });
                if (active != session->character->scenarioQuests.end())
                {
                    MapRuntimeResult    published;
                    MapLuaRuntimeStatus status;
                    status.sessionId = session->sessionId;
                    status.zoneId    = session->zoneId;
                    PublishQuestOutcomeCompletion(published, status, *session, allSaintsWakeDefinition_.questId, active->slot);
                    AppendPendingSessionSends(status.sessionId, std::move(published.clientSends));
                }
            }
        }
        if (claim.request.operation == AllSaintsWakeOperation::SearchBasket)
        {
            const auto actor = allSaintsWakeActors_.find(claim.request.actorId);
            if (actor != allSaintsWakeActors_.end() && actor->second.definition.registrationGeneration == claim.request.actorGeneration)
            {
                actor->second.claimedCharacters.insert(claim.request.characterId);
            }
        }
        claim.retiring = claim.request.operation == AllSaintsWakeOperation::ClaimImp;
        claim.before.reset();
        claim.after.reset();
        claim.itemChanges.clear();
        claim.clientSends.clear();
    }
    if (claim.request.operation == AllSaintsWakeOperation::ClaimImp && !claim.published)
    {
        return PublishAllSaintsWakeBasket(claimId);
    }
    return true;
}

bool MapRuntime::PublishAllSaintsWakeBasket(const std::uint64_t claimId)
{
    auto& claim = allSaintsWakeClaims_.at(claimId);
    if (!claim.granted || claim.published)
    {
        return claim.published;
    }
    const auto now = AllSaintsWakeNow().unixMillis;
    if (!allSaintsWakeState_.active || !allSaintsWakeState_.night ||
        claim.request.eventGeneration != allSaintsWakeState_.generation || now >= claim.expiresAtMillis)
    {
        claim.published = true;
        return true;
    }
    const auto source = std::find_if(allSaintsWakeClasses_.begin(), allSaintsWakeClasses_.end(), [&](const auto& actor)
                                     {
                                         return actor.actorClassId == allSaintsWakeDefinition_.basketClassId;
                                     });
    if (source == allSaintsWakeClasses_.end())
    {
        return false;
    }
    const auto city = std::find_if(allSaintsWakeDefinition_.cities.begin(), allSaintsWakeDefinition_.cities.end(), [&](const auto& value)
                                   {
                                       return value.impZoneId == claim.request.zoneId;
                                   });
    if (city == allSaintsWakeDefinition_.cities.end())
    {
        return false;
    }
    if (!allSaintsWakeActors_.contains(claim.basketActorId))
    {
        AllSaintsWakeActor basket;
        basket.definition                 = *source;
        auto& definition                  = basket.definition;
        definition.actorId                = claim.basketActorId;
        definition.actorNumber            = claim.basketActorId & 0x7FFFFU;
        definition.registrationGeneration = claim.basketGeneration;
        definition.uniqueId               = "Halloween_Basket_" + std::to_string(claim.basketGeneration);
        definition.zoneId                 = claim.request.zoneId;
        definition.zoneName               = zoneRegistry_.GetZone(definition.zoneId)->zoneName;
        definition.position               = city->homes[claim.homeIndex].basket;
        if (!BuildScriptActorSpawnAndInitPlan(definition).Succeeded())
        {
            return false;
        }
        basket.basket          = true;
        basket.cityIndex       = static_cast<std::size_t>(city - allSaintsWakeDefinition_.cities.begin());
        basket.homeIndex       = claim.homeIndex;
        basket.eventGeneration = claim.request.eventGeneration;
        basket.expiresAtMillis = claim.expiresAtMillis;
        forcedInstanceActorSpawn_.push_back(definition);
        allSaintsWakeActors_.emplace(definition.actorId, std::move(basket));
        RefreshAllSaintsWakeActorLookup();
    }
    bool published = true;
    for (const auto viewer : players_.SessionsInZone(claim.request.zoneId))
    {
        auto* session = sessions_.GetSession(viewer);
        if (session && session->character && session->zoneInComplete && !session->updatesLocked)
        {
            MapRuntimeResult sends;
            published = StreamNearbyZoneActors(sends, *session) && published;
            AppendPendingSessionSends(viewer, std::move(sends.clientSends));
        }
    }
    claim.published = published;
    return published;
}

CharacterScenarioQuest* MapRuntime::FindCharacterScenarioQuest(
    CharacterCore& character,
    std::uint32_t  actorId)
{
    const auto found = std::find_if(
        character.scenarioQuests.begin(),
        character.scenarioQuests.end(),
        [actorId](const CharacterScenarioQuest& quest)
        {
            return quest.PackedQuestId() == actorId;
        });
    if (found == character.scenarioQuests.end())
    {
        return nullptr;
    }

    return &*found;
}

// Worldmaster system toast carrying one numeric lua param. Most callers pass
// the quest id, the NPC-linkpearl toasts pass the 1-based linkshell id.
bool MapRuntime::AppendQuestGameMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint16_t              textId,
    std::uint32_t              numberParam,
    std::string_view           actionName)
{
    std::optional<std::vector<std::uint8_t>> encodedQuestId =
        EncodeSingleNumberLuaParam(numberParam);
    if (!encodedQuestId.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }

    return AppendLuaActionResult(
        result,
        status,
        runtime.SendGameMessage(
            status.sessionId,
            kWorldMasterActorId,
            kWorldMasterActorId,
            textId,
            protocol::map::kMessageTypeSystem,
            *encodedQuestId),
        actionName);
}

bool MapRuntime::ResolveQuestOutcomeReload(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    MapSession&                session)
{
    if (!session.questOutcomeReload)
    {
        return true;
    }
    if (!session.character || outerGenericVars_)
    {
        return false;
    }
    const QuestOutcomeReload hold        = *session.questOutcomeReload;
    const std::uint32_t      id          = session.sessionId;
    const std::uint64_t      generation  = session.registrationGeneration;
    const std::uint32_t      questId     = hold.questId & kCharacterScenarioQuestIdMask;
    const std::uint32_t      characterId = session.character->id;
    const auto               liveSession = [this, id, generation]() -> MapSession*
    {
        MapSession* current = sessions_.GetSession(id);
        return current != nullptr && current->registrationGeneration == generation && current->character ? current : nullptr;
    };
    // session is not used past the fenced read; admission and teardown wait on the guard.
    CharacterLoadResult loaded;
    {
        session.questOutcomeSaving = true;
        GenericVarScopeExit savingScope{ [&liveSession]
                                         {
                                             if (MapSession* current = liveSession(); current != nullptr)
                                             {
                                                 current->questOutcomeSaving = false;
                                             }
                                         } };
        loaded = LoadSynthesisCharacterFenced(characterId);
    }
    MapSession* live = liveSession();
    if (!loaded.Succeeded() || live == nullptr || !live->questOutcomeReload)
    {
        return false;
    }
    const CharacterCore& saved     = *loaded.character;
    const bool           active    = std::any_of(saved.scenarioQuests.begin(), saved.scenarioQuests.end(), [questId](const CharacterScenarioQuest& quest)
                                                 {
                                        return (quest.questId & kCharacterScenarioQuestIdMask) == questId;
                                                 });
    const bool           completed = std::any_of(saved.completedQuests.begin(), saved.completedQuests.end(), [questId](std::uint32_t completedId)
                                                 {
                                           return (completedId & kCharacterScenarioQuestIdMask) == questId;
                                                 });

    if (hold.acceptance)
    {
        live->questOutcomeReload.reset();
        if (!active)
        {
            return true;
        }
        // The acceptance saved: apply the row, the cleared vars and the induction.
        CharacterCore& character = *live->character;
        character.gcRankLimsa    = saved.gcRankLimsa;
        character.gcRankGridania = saved.gcRankGridania;
        character.gcRankUldah    = saved.gcRankUldah;
        const std::string prefix = BuildQuestVarPrefix(questId);
        std::erase_if(character.vars, [&prefix](const CharacterVar& var)
                      {
                          return var.name.rfind(prefix, 0) == 0;
                      });
        if (FindCharacterScenarioQuest(character, hold.acceptedQuest.PackedQuestId()) == nullptr)
        {
            character.scenarioQuests.push_back(hold.acceptedQuest);
            character.RegisterScenarioQuest(character.scenarioQuests.back());
        }
        if (FindQuestById(*live, questId) == nullptr)
        {
            Quest activeQuest;
            activeQuest.questId  = questId;
            activeQuest.actorId  = QuestActorIdFromId(questId);
            activeQuest.sequence = hold.acceptedQuest.currentPhase;
            live->activeQuests.emplace(questId, std::move(activeQuest));
        }
        live->pendingActorSpawnHookRefresh = true;
        luaPlayersInWorldStale_            = true;
        if (std::optional<protocol::SubPacket> packet =
                BuildQuestJournalUpdatePacket(character.id, hold.acceptedQuest.slot, hold.acceptedQuest.PackedQuestId()))
        {
            result.clientSends.push_back(std::move(*packet));
        }
        return true;
    }

    const bool enlistment = questId == GrandCompanyEnlistmentQuest(1U) || questId == GrandCompanyEnlistmentQuest(2U) ||
                            questId == GrandCompanyEnlistmentQuest(3U);
    if (enlistment && !active && !completed)
    {
        live->questOutcomeReload.reset();
        return true;
    }
    if (active == completed)
    {
        return false;
    }
    if (active)
    {
        live->questOutcomeReload.reset();
        return true;
    }

    // The settlement saved: reload what it wrote, then publish its completion once.
    MapSession copy = *live;
    ApplyAirshipInventory(*copy.character, saved, live->character->nextGeneratedServerItemIdFloor);
    copy.character->classExperience = saved.classExperience;
    copy.character->classLevels     = saved.classLevels;
    if (!RecalculateCharacterStats(*copy.character))
    {
        return false;
    }
    RefreshRestedExperienceRate(*copy.character);
    RefreshBonusPointPolicy(copy);
    std::vector<protocol::SubPacket> sends;
    if (!BuildInventoryResync(copy.ActorId(), *copy.character, *live->character, sends) ||
        !AppendCharaExperienceRefresh(sends, *copy.character) || !AppendPlayerStatProperties(sends, copy))
    {
        return false;
    }
    const CharacterScenarioQuest* settled = nullptr;
    for (const CharacterScenarioQuest& quest : live->character->scenarioQuests)
    {
        if ((quest.questId & kCharacterScenarioQuestIdMask) == questId)
        {
            settled = &quest;
        }
    }
    const std::uint16_t slot       = settled != nullptr ? settled->slot : hold.acceptedQuest.slot;
    const bool          journalled = settled != nullptr || enlistment;
    auto&               current    = *live->character;
    auto&               reloaded   = *copy.character;
    if (enlistment)
    {
        auto packet = protocol::map::BuildSetGrandCompanyPacket(characterId, saved.gcCurrent, saved.gcRankLimsa, saved.gcRankGridania, saved.gcRankUldah);
        if (!packet)
        {
            return false;
        }
        current.gcCurrent       = saved.gcCurrent;
        current.gcRankLimsa     = saved.gcRankLimsa;
        current.gcRankGridania  = saved.gcRankGridania;
        current.gcRankUldah     = saved.gcRankUldah;
        auto peerPacket         = *packet;
        packet->header.targetId = id;
        sends.push_back(std::move(*packet));
        peerPacket.header.targetId = 0;
        BroadcastToZone(current.EffectiveZoneId(), { std::move(peerPacket) }, id, current.position, SessionBroadcastScope(*live));
    }
    const ClassId       classId    = current.parameters.mainSkill;
    const std::uint16_t priorLevel = std::max<std::uint16_t>(current.classLevels.GetLevelForClassId(classId).value_or(1), 1);
    const std::uint16_t newLevel   = std::max<std::uint16_t>(reloaded.classLevels.GetLevelForClassId(classId).value_or(1), 1);
    ApplyAirshipInventory(current, reloaded, reloaded.nextGeneratedServerItemIdFloor);
    current.classExperience          = reloaded.classExperience;
    current.classLevels              = reloaded.classLevels;
    current.parameters               = reloaded.parameters;
    current.battleTemp               = reloaded.battleTemp;
    current.foodBonuses              = reloaded.foodBonuses;
    current.attributeMedicineBonuses = reloaded.attributeMedicineBonuses;
    current.restBonusExpRate         = reloaded.restBonusExpRate;
    live->bonusPointBudget           = copy.bonusPointBudget;
    live->bonusPointCap              = copy.bonusPointCap;
    live->charaExperienceStep        = 0;
    live->charaExperiencePosition    = 0;
    CopyPlayerParametersToBattleEntity(current.parameters, *live);
    live->questOutcomeReload.reset();
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    // The rows are already applied, so a presentation failure is only logged.
    if (newLevel > priorLevel && !AppendRecoveredLevelUp(result, *live, classId, priorLevel, newLevel))
    {
        ShowWarningFmt("quest outcome reload level-up publication failed: questId={} sessionId={}", questId, id);
    }
    // Command placement saves hotbar rows; the session may have ended after one.
    live = liveSession();
    if (live == nullptr)
    {
        return false;
    }
    if (newLevel != priorLevel)
    {
        ReconcilePartyBonus(*live, true);
    }
    if (journalled)
    {
        PublishQuestOutcomeCompletion(result, status, *live, questId, slot);
    }
    return true;
}

bool MapRuntime::AppendRecoveredLevelUp(
    MapRuntimeResult&   result,
    MapSession&         session,
    ClassId             classId,
    const std::uint16_t priorLevel,
    const std::uint16_t newLevel)
{
    // The level-dependent part of PublishPlayerExperience, without the EXP-earned
    // lines, for levels gained by a saved settlement read back later.
    const auto gained                    = static_cast<std::uint16_t>(newLevel - priorLevel);
    session.pendingActorSpawnHookRefresh = true;
    session.pendingQuestEnpcRefresh      = true;
    for (auto atLevel = static_cast<std::uint16_t>(priorLevel + 1U); atLevel <= newLevel; ++atLevel)
    {
        if (!EquipUnlockedCommandsAtLevel(result, session, classId, atLevel))
        {
            return false;
        }
    }
    if (!AppendExpLevelUpProperty(result.clientSends, session.character->id, classId, newLevel, gained))
    {
        return false;
    }
    for (auto atLevel = static_cast<std::uint16_t>(priorLevel + 1U); atLevel <= newLevel; ++atLevel)
    {
        if (!AppendExpAttainLevelRows(result.clientSends, session.character->id, atLevel, 1) ||
            !AppendExpLearnCommandRows(result.clientSends, session.character->id, CommandsUnlockedAt(classId, atLevel)))
        {
            return false;
        }
    }
    return AppendAdditionalActionLevelUpdate(result.clientSends, *session.character, commandAcquisition_, priorLevel);
}

bool MapRuntime::WritesHeldQuestVar(const MapSession& session, const MapLuaRuntimeAction& action)
{
    if (!session.questOutcomeReload ||
        (action.kind != MapLuaRuntimeActionKind::PlayerSetVar && action.kind != MapLuaRuntimeActionKind::PlayerIncrementVar &&
         action.kind != MapLuaRuntimeActionKind::PlayerSetVarExpiration &&
         action.kind != MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix))
    {
        return false;
    }
    // A milestone CharVar written while the outcome is unknown would turn its
    // retry into an unpaid completion; a wider prefix clear reaches it too.
    const std::string prefix = BuildQuestVarPrefix(session.questOutcomeReload->questId);
    return action.varName.rfind(prefix, 0) == 0 || prefix.rfind(action.varName, 0) == 0;
}

bool MapRuntime::QuestOutcomeAdmissible(const MapSession& session, const CharacterCore& copy) const
{
    return AirshipInventoryReady(session) && !session.tonicMedicineRaisePending && !session.guildleveGatherSaving &&
           !session.pendingGuildleveGatherAction &&
           (!session.synthesisTransaction || session.synthesisTransaction->transaction.PreservesClaims(copy));
}

bool MapRuntime::AppendQuestObtainMessage(
    MapRuntime&                runtime,
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    std::uint32_t              itemId,
    std::uint32_t              amount,
    std::string_view           actionName)
{
    const std::optional<std::vector<std::uint8_t>> params = EncodeTwoNumberLuaParams(itemId, amount);
    if (!params.has_value())
    {
        return FailLuaAction(result, status, actionName);
    }
    // OBTAIN_ITEM in scripts/enum/game_message.lua:96, as bahamut.grandCompany.addSeals sends it.
    constexpr std::uint16_t kObtainItemTextId = 25246;
    return AppendLuaActionResult(
        result,
        status,
        runtime.SendGameMessage(
            status.sessionId,
            kWorldMasterActorId,
            kWorldMasterActorId,
            kObtainItemTextId,
            protocol::map::kMessageTypeSystem,
            *params),
        actionName);
}

EventRuntimeResult MapRuntime::SetNpcLinkshellChat(
    std::uint32_t sessionId,
    std::uint16_t npcLinkshellId,
    std::uint32_t state)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (npcLinkshellId >= kNpcLinkshellChatCount)
    {
        result.error = EventRuntimeError::InvalidNpcLinkshellId;
        return result;
    }

    CharacterCore&         character      = *session->character;
    CharacterNpcLinkshell* current        = FindNpcLinkshellChat(character, npcLinkshellId);
    const bool             currentCalling = current != nullptr && current->isCalling;
    const bool             currentExtra   = current != nullptr && current->isExtra;

    bool isCalling = false;
    bool isExtra   = false;
    switch (state)
    {
        case kNpcLinkshellGone:
            break;
        case kNpcLinkshellInactive:
            if (currentExtra && !currentCalling)
            {
                return result;
            }

            isExtra = true;
            break;
        case kNpcLinkshellActive:
            if (!currentExtra && currentCalling)
            {
                return result;
            }

            isCalling = true;
            break;
        case kNpcLinkshellAlert:
            if (currentExtra && currentCalling)
            {
                return result;
            }

            isCalling = true;
            isExtra   = true;
            break;
        default:
            result.error = EventRuntimeError::InvalidNpcLinkshellState;
            return result;
    }

    CharacterSaveResult save =
        SaveNpcLinkshellChat(
            character.id,
            npcLinkshellId,
            isCalling,
            isExtra);
    result.characterRepositoryError = save.error;
    if (!save.Succeeded())
    {
        result.error = EventRuntimeError::CharacterRepositoryFailed;
        return result;
    }

    if (current == nullptr)
    {
        character.npcLinkshells.push_back({ npcLinkshellId, isCalling, isExtra });
    }
    else
    {
        current->isCalling = isCalling;
        current->isExtra   = isExtra;
    }

    const std::array<protocol::map::SetActorPropertyValue, 2> values = {
        NpcLinkshellChatByteProperty(
            NpcLinkshellChatExtraProperty(npcLinkshellId),
            isExtra),
        NpcLinkshellChatByteProperty(
            NpcLinkshellChatCallingProperty(npcLinkshellId),
            isCalling)
    };
    EventRuntimeResult packet =
        SetActorPropertyValues(
            sessionId,
            character.id,
            kNpcLinkshellChatTarget,
            values);
    if (!packet.Succeeded())
    {
        result.error = packet.error;
        return result;
    }

    result.clientSends = std::move(packet.clientSends);

    // First possession "linkpearl obtained" toast. The param is the
    // 1-based index.
    const bool wasOwned = currentCalling || currentExtra;
    if (!wasOwned && (isCalling || isExtra))
    {
        std::optional<std::vector<std::uint8_t>> encodedIndex =
            EncodeSingleNumberLuaParam(static_cast<std::uint32_t>(npcLinkshellId) + 1U);
        if (!encodedIndex.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }

        EventRuntimeResult toast =
            SendGameMessage(
                sessionId,
                kWorldMasterActorId,
                kWorldMasterActorId,
                kNpcLinkshellObtainedTextId,
                protocol::map::kMessageTypeSystem,
                *encodedIndex);
        if (!toast.Succeeded())
        {
            result.error = toast.error;
            return result;
        }

        for (protocol::SubPacket& toastPacket : toast.clientSends)
        {
            result.clientSends.push_back(std::move(toastPacket));
        }
    }

    return result;
}

bool MapRuntime::ApplyLuaQuestNextPhase(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestNextPhase");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestNextPhase");
    }

    quest->currentPhase = action.questPhase;

    const std::size_t messageStart = result.clientSends.size();
    if (!AppendQuestGameMessage(
            *this,
            result,
            status,
            kQuestMessagePhaseTextId,
            quest->questId,
            "QuestNextPhase"))
    {
        return false;
    }
    if (SharesRunningContentArea(*session))
    {
        AddressUntargetedSends(result.clientSends, messageStart, status.sessionId);
    }

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestNextPhase"))
    {
        return false;
    }

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaQuestSetFlag(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestSetFlag");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestSetFlag");
    }

    if (action.questFlagIndex >= 32)
    {
        return true;
    }

    const std::uint32_t flag = 1U << action.questFlagIndex;
    if (action.questFlagValue)
    {
        quest->questFlags |= flag;
    }
    else
    {
        quest->questFlags &= ~flag;
    }
    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestSetFlag"))
    {
        return false;
    }

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaQuestIncCounter(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestIncCounter");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestIncCounter");
    }

    if (action.counterIndex >= quest->counters.size())
    {
        return true;
    }

    // Counters live on a named CharVar, so quest->counters remains unchanged.
    const std::string  variable = BuildQuestCounterVarName(quest->questId, action.counterIndex);
    CharacterVar*      var      = FindCharacterVar(*session->character, variable);
    const bool         lapsed   = var != nullptr && var->expiry != 0 && var->expiry <= CurrentSecondsUtc();
    const std::int32_t current  = (!lapsed && var != nullptr) ? var->value : 0;

    // A same-batch mirror already applied this exact delta to the CharVar
    // (ApplyQuestIncCounterMirrorCommand). Persist the mirrored value as-is
    // instead of adding the delta a second time.
    bool mirrored = false;
    for (auto it = session->pendingCounterMirrors.begin();
         it != session->pendingCounterMirrors.end();
         ++it)
    {
        if (it->questId == quest->questId && it->counterIndex == action.counterIndex &&
            it->amount == action.counterAmount)
        {
            session->pendingCounterMirrors.erase(it);
            mirrored = true;
            break;
        }
    }
    const std::int32_t next = mirrored
                                  ? (var != nullptr ? var->value : 0)
                                  : std::clamp(
                                        current + action.counterAmount,
                                        std::int32_t{ 0 },
                                        std::int32_t{ 0xFFFF });

    const CharacterSaveResult saveResult = SetCharacterVar(
        session->character->id,
        variable,
        next,
        0);
    if (!saveResult.Succeeded())
    {
        result.characterRepositoryError = saveResult.error;
        return FailLuaAction(result, status, "QuestIncCounter");
    }

    if (lapsed)
    {
        std::erase_if(
            session->character->vars,
            [&variable](const CharacterVar& entry)
            {
                return entry.name == variable;
            });
    }
    UpsertCharacterVar(*session->character, variable, next);
    RecordNativeVarWrite(*session, variable);
    luaPlayersInWorldStale_ = true;

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaQuestSetCounter(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestSetCounter");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestSetCounter");
    }

    if (action.counterIndex >= quest->counters.size())
    {
        return true;
    }

    // Counters live on a named CharVar, so quest->counters remains unchanged.
    const std::string  variable = BuildQuestCounterVarName(quest->questId, action.counterIndex);
    const std::int32_t value    = static_cast<std::int32_t>(action.counterValue);

    const CharacterSaveResult saveResult = SetCharacterVar(
        session->character->id,
        variable,
        value,
        0);
    if (!saveResult.Succeeded())
    {
        result.characterRepositoryError = saveResult.error;
        return FailLuaAction(result, status, "QuestSetCounter");
    }

    UpsertCharacterVar(*session->character, variable, value);
    RecordNativeVarWrite(*session, variable);
    luaPlayersInWorldStale_ = true;

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaQuestClearFlags(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestClearFlags");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestClearFlags");
    }

    quest->questFlags = 0;

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestClearFlags"))
    {
        return false;
    }

    return ApplyLuaQuestCompletionCheck(
        result,
        status,
        *session,
        *quest);
}

bool MapRuntime::ApplyLuaQuestNewNpcLsMsg(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestNewNpcLsMsg");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestNewNpcLsMsg");
    }

    const std::uint16_t from = action.npcLinkshellId;
    if (from == 0)
    {
        return true;
    }

    quest->npcLsFrom    = from;
    quest->npcLsMsgStep = 1;

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestNewNpcLsMsg"))
    {
        return false;
    }

    if (!AppendLuaActionResult(
            result,
            status,
            SetNpcLinkshellChat(
                status.sessionId,
                static_cast<std::uint16_t>(from - 1),
                kNpcLinkshellAlert),
            "QuestNewNpcLsMsg"))
    {
        return false;
    }

    // "A glow emanates from the linkpearl" toast, after the ALERT set.
    return AppendQuestGameMessage(
        *this,
        result,
        status,
        kNpcLinkshellNewMessageTextId,
        from,
        "QuestNewNpcLsMsg");
}

bool MapRuntime::ApplyLuaQuestReadNpcLsMsg(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestReadNpcLsMsg");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestReadNpcLsMsg");
    }

    // No armed linkshell means no message to read: never step the counter or write
    // a stepped counter against npc_ls_from = 0.
    if (quest->npcLsFrom == 0)
    {
        return true;
    }

    quest->npcLsMsgStep =
        static_cast<std::uint16_t>(quest->npcLsMsgStep + 1);

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestReadNpcLsMsg"))
    {
        return false;
    }

    // Reading the first message changes the linkshell from alert to steady.
    return AppendLuaActionResult(
        result,
        status,
        SetNpcLinkshellChat(
            status.sessionId,
            static_cast<std::uint16_t>(quest->npcLsFrom - 1),
            kNpcLinkshellActive),
        "QuestReadNpcLsMsg");
}

bool MapRuntime::ApplyLuaQuestEndNpcLsMsgs(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        return FailLuaAction(result, status, "QuestEndNpcLsMsgs");
    }

    CharacterScenarioQuest* quest =
        FindCharacterScenarioQuest(*session->character, action.actorId);
    if (quest == nullptr)
    {
        return FailLuaAction(result, status, "QuestEndNpcLsMsgs");
    }

    const std::uint16_t from = quest->npcLsFrom;
    if (from == 0)
    {
        return true;
    }

    quest->npcLsFrom    = 0;
    quest->npcLsMsgStep = 0;

    if (!PersistLuaScenarioQuest(
            result,
            status,
            session->character->id,
            *quest,
            "QuestEndNpcLsMsgs"))
    {
        return false;
    }

    return AppendLuaActionResult(
        result,
        status,
        SetNpcLinkshellChat(
            status.sessionId,
            static_cast<std::uint16_t>(from - 1),
            kNpcLinkshellInactive),
        "QuestEndNpcLsMsgs");
}

bool MapRuntime::DispatchBNpcKillToSession(
    MapSession&       session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::uint32_t     bnpcClassId,
    MapRuntimeResult& result)
{
    if (luaRuntime_ == nullptr || !session.character.has_value() || session.isClientless)
    {
        return true;
    }

    std::vector<std::uint32_t> activeQuestIds;
    activeQuestIds.reserve(session.character->scenarioQuests.size());
    for (const CharacterScenarioQuest& quest : session.character->scenarioQuests)
    {
        if (quest.questId != 0)
        {
            activeQuestIds.push_back(quest.questId);
        }
    }

    for (std::uint32_t questId : activeQuestIds)
    {
        MapLuaRuntimeStatus killStatus =
            luaRuntime_->CallQuestKillHookById(
                session,
                zoneId,
                zoneName,
                questId,
                bnpcClassId);
        if (!killStatus.executed)
        {
            continue;
        }
        if (!ApplyLuaRuntimeStatus(result, session, killStatus))
        {
            return false;
        }
    }

    return true;
}

bool MapRuntime::ApplyLuaQuestCompletionCheck(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    MapSession&                   session,
    const CharacterScenarioQuest& quest)
{
    if (luaRuntime_ == nullptr || quest.questId == 0)
    {
        return true;
    }

    std::string_view      zoneName = status.zoneName;
    const ZoneDefinition* zone     = zoneRegistry_.GetZone(status.zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    MapLuaRuntimeStatus completionStatus =
        luaRuntime_->CallQuestHookById(
            session,
            status.zoneId,
            zoneName,
            quest.questId,
            "canCompleteQuest",
            true);
    if (!ApplyLuaRuntimeStatus(result, session, completionStatus))
    {
        return false;
    }

    if (!FirstReturnValueIsTrue(completionStatus))
    {
        return true;
    }

    return AppendQuestCompletionDataPacket(
               result,
               completionStatus,
               session,
               quest,
               "QuestCompletion") &&
           AppendQuestGameMessage(
               *this,
               result,
               completionStatus,
               kQuestMessageCompletionDataTextId,
               quest.questId,
               "QuestCompletion");
}

bool MapRuntime::PersistLuaScenarioQuest(
    MapRuntimeResult&             result,
    const MapLuaRuntimeStatus&    status,
    std::uint32_t                 characterId,
    const CharacterScenarioQuest& quest,
    std::string_view              actionName)
{
    CharacterSaveResult saveResult =
        SaveScenarioQuest(characterId, quest);
    if (!saveResult.Succeeded())
    {
        result.characterRepositoryError = saveResult.error;
        std::string message             = "failed to apply Lua runtime action ";
        message += actionName;
        SetLuaActionFailure(result, status, std::move(message));
        return false;
    }

    return true;
}

const QuestEnpcRegistry* MapRuntime::SessionQuestEnpcRegistry() const
{
    return luaRuntime_ != nullptr ? luaRuntime_->QuestEnpcs() : nullptr;
}

bool MapRuntime::ApplyLuaPlayerSetNpcLinkshellState(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        SetNpcLinkshellChat(
            status.sessionId,
            action.npcLinkshellId,
            action.npcLinkshellState),
        "PlayerSetNpcLinkshellState");
}

bool MapRuntime::ApplyLuaPlayerSimulateBattleNpcKill(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value() ||
        action.contentActorClassId == 0U)
    {
        SetLuaActionFailure(result, status, "PlayerSimulateBattleNpcKill");
        return false;
    }
    const std::uint32_t   activeZoneId = ActiveCharacterZoneId(*session);
    const ZoneDefinition* zone         = zoneRegistry_.GetZone(activeZoneId);
    if (zone == nullptr || !DispatchBNpcKillToSession(
                               *session,
                               activeZoneId,
                               zone->zoneName,
                               action.contentActorClassId,
                               result))
    {
        SetLuaActionFailure(result, status, "PlayerSimulateBattleNpcKill");
        return false;
    }
    return true;
}

} // namespace bahamut::map
