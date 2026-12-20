#include "lua_command.h"

#include "actor/quest_apply.h"
#include "actor/quest_broadcast.h"
#include "actor/quest_enpc_registry.h"
#include "actor/quest_state.h"
#include "log/log.h"
#include "lua_runtime.h"
#include "quest_journal.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <variant>

namespace bahamut::map
{

void LuaCommandQueue::Push(LuaCommand command)
{
    queue.push_back(std::move(command));
}

std::vector<LuaCommand> LuaCommandQueue::Drain()
{
    std::vector<LuaCommand> out;
    out.swap(queue);
    return out;
}

bool LuaCommandQueue::Empty() const
{
    return queue.empty();
}

std::size_t LuaCommandQueue::Size() const
{
    return queue.size();
}

// An empty alias matches every entry; otherwise the alias must be the entry's
// unique id or one of its alternate unique ids.
bool QuestEnpcEntryHasAlias(const QuestEnpcRegistryEntry& entry, std::string_view alias)
{
    return alias.empty() || entry.uniqueId == alias ||
           std::find(entry.altUniqueIds.begin(), entry.altUniqueIds.end(), alias) != entry.altUniqueIds.end();
}

std::vector<std::uint32_t> ResolveQuestEnpcActorIds(
    const MapSession&                            session,
    const QuestEnpcRegistryEntry&                entry,
    const IMapLuaRuntime*                        runtime,
    std::string_view                             alias,
    const std::function<bool(std::string_view)>& skipAlias)
{
    const auto skipped = [&](std::string_view uniqueId)
    {
        return alias.empty() && skipAlias && skipAlias(uniqueId);
    };
    std::vector<std::uint32_t> actorIds;
    const auto                 addResolved = [&actorIds](const std::uint32_t actorId)
    {
        if (actorId == 0)
        {
            return;
        }
        for (const std::uint32_t existing : actorIds)
        {
            if (existing == actorId)
            {
                return;
            }
        }
        actorIds.push_back(actorId);
    };
    std::string_view privateAreaName;
    std::uint32_t    privateAreaType = 0;
    if (session.character.has_value() &&
        session.character->currentPrivateArea.has_value())
    {
        privateAreaName = *session.character->currentPrivateArea;
        privateAreaType = session.character->currentPrivateAreaType;
    }
    const auto resolveCandidate = [&](std::string_view uniqueId)
    {
        if (uniqueId.empty() || skipped(uniqueId))
        {
            return;
        }
        const MapContentActorState* live =
            FindContentActorByUniqueId(session, std::string(uniqueId));
        if (live != nullptr)
        {
            addResolved(live->actorId);
            return;
        }
        if (runtime != nullptr)
        {
            addResolved(runtime->FindWorldScriptActorId(
                session.zoneId,
                std::string(uniqueId),
                privateAreaName,
                privateAreaType));
        }
    };
    // Each alias resolves alone so one quest's trigger never arms or clears
    // another quest's same-class actor.
    const auto forEachCandidate = [&](const auto& resolve)
    {
        if (!alias.empty())
        {
            resolve(alias);
            return;
        }
        resolve(entry.uniqueId);
        for (const std::string& alt : entry.altUniqueIds)
        {
            resolve(alt);
        }
    };
    forEachCandidate(resolveCandidate);

    // A same-zone miss across every candidate falls back to the client's
    // streamed actor set before giving up: a seam-adjacent actor was spawned
    // into the client from a zone other than session.zoneId. Run as a
    // separate pass over all candidates, not interleaved per-candidate, so a
    // streamed hit never displaces a later alt candidate's same-zone hit.
    if (actorIds.empty() && runtime != nullptr && !session.streamedActorIds.empty())
    {
        const auto resolveStreamedCandidate = [&](std::string_view uniqueId)
        {
            if (uniqueId.empty() || skipped(uniqueId))
            {
                return;
            }
            for (const std::uint32_t actorId : runtime->FindStreamedScriptActorIds(
                     session.streamedActorIds,
                     std::string(uniqueId),
                     privateAreaName,
                     privateAreaType))
            {
                addResolved(actorId);
            }
        };
        forEachCandidate(resolveStreamedCandidate);
    }

    if (actorIds.empty() && entry.actorId != 0 && !skipped(entry.uniqueId) &&
        (alias.empty() || alias == entry.uniqueId))
    {
        actorIds.push_back(entry.actorId);
    }
    return actorIds;
}

namespace
{

// A quest row's actors: an alias row reaches its own actor, and a class-wide
// row reaches every alias the quest holds no row of its own for.
[[nodiscard]] std::vector<std::uint32_t> resolveQuestRowActorIds(
    const MapSession&             session,
    const QuestEnpcRegistryEntry& entry,
    const IMapLuaRuntime*         runtime,
    const QuestState&             state,
    std::string_view              uniqueId,
    bool                          includeOld)
{
    return ResolveQuestEnpcActorIds(session, entry, runtime, uniqueId, [&](std::string_view alias)
                                    {
                                        const QuestEnpcKey key{ entry.actorClassId, std::string(alias) };
                                        return state.Current().contains(key) || (includeOld && state.Old().contains(key));
                                    });
}

[[nodiscard]] QuestEnpc makeQuestEnpcFromCommand(const LuaCommandQuestSetEnpc& set)
{
    QuestEnpc enpc;
    enpc.actorClassId   = set.actorClassId;
    enpc.uniqueId       = set.uniqueId;
    enpc.questFlagType  = set.flag;
    enpc.isSpawned      = true;
    enpc.isTalkEnabled  = set.isTalkEnabled;
    enpc.isEmoteEnabled = set.isEmoteEnabled;
    enpc.isPushEnabled  = set.isPushEnabled;
    return enpc;
}

void applyQuestSetEnpcCommand(
    LuaCommandApplyContext&       ctx,
    const LuaCommandQuestSetEnpc& set)
{
    if (ctx.session == nullptr || ctx.enpcRegistry == nullptr)
    {
        return;
    }
    Quest* quest = FindQuestById(*ctx.session, set.questId);
    if (quest == nullptr)
    {
        return;
    }
    const QuestEnpcRegistryEntry* entry = ctx.enpcRegistry->Lookup(set.actorClassId);
    if (entry == nullptr)
    {
        return;
    }
    if (!QuestEnpcEntryHasAlias(*entry, set.uniqueId))
    {
        ShowWarningFmt(
            "lua: quest enpc skip: quest={} class={} names unknown alias {}",
            set.questId,
            set.actorClassId,
            set.uniqueId);
        return;
    }
    // A class-wide row skips aliases whose own row is current or may be re-added
    // this cycle; a dropped alias row falls back to it at the stale drain.
    const std::vector<std::uint32_t> actorIds =
        resolveQuestRowActorIds(*ctx.session, *entry, ctx.runtime, quest->state, set.uniqueId, true);
    if (actorIds.empty())
    {
        // Preserve unknown state for rebroadcast when the actor enters scope.
        DebugLuaFmt(
            "lua: quest enpc skip: quest={} class={} uniqueId={} zone={} unknown",
            set.questId,
            set.actorClassId,
            entry->uniqueId,
            ctx.session->zoneId);
    }
    const QuestEnpc enpc = makeQuestEnpcFromCommand(set);
    // Derive login state before projection, but publish overlays only after
    // ZoneInComplete has made the target NPCs safe for client status handling.
    const std::optional<std::uint32_t> actorId =
        actorIds.empty() || !ctx.session->zoneInComplete
            ? std::nullopt
            : std::optional<std::uint32_t>{ actorIds.front() };
    const QuestApplyOutcome outcome = ApplyQuestSetEnpc(
        *quest,
        enpc,
        actorId,
        entry->conditions,
        ctx.session->pendingClientSends);
    // Mirror emitted updates to other live spawns of the same class.
    if (outcome.packetsEmitted > 0)
    {
        for (std::size_t i = 1; i < actorIds.size(); ++i)
        {
            QuestEnpcBroadcast broadcast = BuildQuestEnpcUpdateBroadcast(
                actorIds[i],
                entry->conditions,
                QuestFlagGraphicFromByte(enpc.questFlagType),
                ActorEventConditionEnables{
                    enpc.isTalkEnabled, true, enpc.isEmoteEnabled, enpc.isPushEnabled });
            if (!broadcast.Succeeded())
            {
                continue;
            }
            for (protocol::SubPacket& packet : broadcast.packets)
            {
                ctx.session->pendingClientSends.push_back(std::move(packet));
            }
        }
    }
}

void applyQuestUpdateEnpcsCommand(
    LuaCommandApplyContext&           ctx,
    const LuaCommandQuestUpdateEnpcs& upd)
{
    if (ctx.session == nullptr || ctx.runtime == nullptr || ctx.enpcRegistry == nullptr)
    {
        return;
    }
    Quest* quest = FindQuestById(*ctx.session, upd.questId);
    if (quest == nullptr)
    {
        ShowInfoFmt("lua: quest enpc update skip: quest={} not in activeQuests", upd.questId);
        return;
    }

    const std::size_t pendingBefore = ctx.session->pendingClientSends.size();
    quest->state.BeginSequenceSwap();

    const std::uint32_t zoneId = ctx.session->zoneId;
    (void)ctx.runtime->CallQuestHookById(
        *ctx.session,
        zoneId,
        std::string_view{},
        upd.questId,
        "onStateChange",
        true);

    std::vector<QuestEnpc> stale = quest->state.DrainStaleEnpcs();
    if (!ctx.session->zoneInComplete)
    {
        return;
    }
    for (const QuestEnpc& enpc : stale)
    {
        const QuestEnpcRegistryEntry* entry = ctx.enpcRegistry->Lookup(enpc.actorClassId);
        if (entry == nullptr)
        {
            continue;
        }
        const std::vector<std::uint32_t> actorIds =
            resolveQuestRowActorIds(*ctx.session, *entry, ctx.runtime, quest->state, enpc.uniqueId, false);
        // A dropped alias row hands its actor back to a current class-wide row.
        const QuestEnpc* classWide =
            enpc.uniqueId.empty() ? nullptr : quest->state.GetEnpc(enpc.actorClassId);
        for (const std::uint32_t actorId : actorIds)
        {
            QuestEnpcBroadcast broadcast =
                classWide != nullptr
                    ? BuildQuestEnpcUpdateBroadcast(
                          actorId,
                          entry->conditions,
                          QuestFlagGraphicFromByte(classWide->questFlagType),
                          ActorEventConditionEnables{
                              classWide->isTalkEnabled, true, classWide->isEmoteEnabled, classWide->isPushEnabled })
                    : BuildQuestEnpcClearBroadcast(
                          actorId,
                          entry->conditions,
                          entry->pushEnabledByDefault);
            if (!broadcast.Succeeded())
            {
                continue;
            }
            for (protocol::SubPacket& packet : broadcast.packets)
            {
                ctx.session->pendingClientSends.push_back(std::move(packet));
            }
        }
    }

    // Reassert only graphics for unchanged ENpcs not pushed this cycle.
    for (const auto& [key, enpc] : quest->state.Current())
    {
        if (quest->state.WasRecentlyPushed(enpc.actorClassId, enpc.uniqueId))
        {
            continue;
        }
        const QuestEnpcRegistryEntry* entry =
            ctx.enpcRegistry->Lookup(enpc.actorClassId);
        if (entry == nullptr)
        {
            continue;
        }
        const std::vector<std::uint32_t> actorIds =
            resolveQuestRowActorIds(*ctx.session, *entry, ctx.runtime, quest->state, enpc.uniqueId, false);
        for (const std::uint32_t actorId : actorIds)
        {
            QuestEnpcBroadcast broadcast = BuildQuestEnpcGraphicBroadcast(
                actorId,
                QuestFlagGraphicFromByte(enpc.questFlagType));
            if (!broadcast.Succeeded())
            {
                continue;
            }
            for (protocol::SubPacket& packet : broadcast.packets)
            {
                ctx.session->pendingClientSends.push_back(std::move(packet));
            }
        }
    }

    ShowInfoFmt(
        "lua: quest enpc update: quest={} zone={} broadcasts={}",
        upd.questId,
        ctx.session->zoneId,
        ctx.session->pendingClientSends.size() - pendingBefore);
}

void applyQuestSetFlagMirrorCommand(
    LuaCommandApplyContext&             ctx,
    const LuaCommandQuestSetFlagMirror& mirror)
{
    if (ctx.session == nullptr || !ctx.session->character.has_value() || mirror.flagIndex >= 32)
    {
        return;
    }
    for (CharacterScenarioQuest& quest : ctx.session->character->scenarioQuests)
    {
        if (quest.questId != mirror.questId)
        {
            continue;
        }
        const std::uint32_t flag = 1U << mirror.flagIndex;
        if (mirror.value)
        {
            quest.questFlags |= flag;
        }
        else
        {
            quest.questFlags &= ~flag;
        }
        return;
    }
}

// Mirrors a counter write into its named CharVar for same-batch reads
// (getCounter reads the CharVar, not the row) ahead of the saved action.
void applyQuestIncCounterMirrorCommand(
    LuaCommandApplyContext&                ctx,
    const LuaCommandQuestIncCounterMirror& mirror)
{
    if (ctx.session == nullptr || !ctx.session->character.has_value())
    {
        return;
    }
    const auto quest = std::find_if(
        ctx.session->character->scenarioQuests.begin(),
        ctx.session->character->scenarioQuests.end(),
        [&mirror](const CharacterScenarioQuest& entry)
        {
            return entry.questId == mirror.questId;
        });
    if (quest == ctx.session->character->scenarioQuests.end() ||
        mirror.counterIndex >= quest->counters.size())
    {
        return;
    }

    const std::string variable = BuildQuestCounterVarName(
        mirror.questId, static_cast<std::uint8_t>(mirror.counterIndex));
    const auto found = std::find_if(
        ctx.session->character->vars.begin(),
        ctx.session->character->vars.end(),
        [&variable](const CharacterVar& value)
        {
            return value.name == variable;
        });
    const std::int32_t current = found != ctx.session->character->vars.end()
                                     ? found->value
                                     : 0;
    const std::int32_t next    = std::clamp(
        current + mirror.amount,
        std::int32_t{ 0 },
        std::int32_t{ 0xFFFF });
    UpsertCharacterVar(*ctx.session->character, variable, next);
    ctx.session->pendingCounterMirrors.push_back(
        { mirror.questId,
          static_cast<std::uint8_t>(mirror.counterIndex),
          mirror.amount });
}

// The saved QuestSetCounter action rewrites the same absolute value, so this
// mirror needs no pending-write handshake.
void applyQuestSetCounterMirrorCommand(
    LuaCommandApplyContext&                ctx,
    const LuaCommandQuestSetCounterMirror& mirror)
{
    if (ctx.session == nullptr || !ctx.session->character.has_value())
    {
        return;
    }
    const auto quest = std::find_if(
        ctx.session->character->scenarioQuests.begin(),
        ctx.session->character->scenarioQuests.end(),
        [&mirror](const CharacterScenarioQuest& entry)
        {
            return entry.questId == mirror.questId;
        });
    if (quest == ctx.session->character->scenarioQuests.end() ||
        mirror.counterIndex >= quest->counters.size())
    {
        return;
    }

    const std::string variable = BuildQuestCounterVarName(
        mirror.questId, static_cast<std::uint8_t>(mirror.counterIndex));
    const std::int32_t value = static_cast<std::int32_t>(mirror.value);
    UpsertCharacterVar(*ctx.session->character, variable, value);
}

void applyQuestNextPhaseMirrorCommand(
    LuaCommandApplyContext&               ctx,
    const LuaCommandQuestNextPhaseMirror& mirror)
{
    if (ctx.session == nullptr || !ctx.session->character.has_value())
    {
        return;
    }
    for (CharacterScenarioQuest& quest : ctx.session->character->scenarioQuests)
    {
        if (quest.questId != mirror.questId)
        {
            continue;
        }
        quest.currentPhase = mirror.phase;
        return;
    }
}

void applyQuestOnNoticeCommand(
    LuaCommandApplyContext&        ctx,
    const LuaCommandQuestOnNotice& notice)
{
    if (ctx.session == nullptr || ctx.runtime == nullptr)
    {
        DebugEventsFmt("trace-events action=RESUME_NOTICE result=miss reason=missing-context");
        return;
    }
    MapSession& session = *ctx.session;
    // A notice kicks whichever coroutine is waiting for it. A park raised
    // inside the open event answers first, then the open event's own
    // foreground park, then a duty waiter parked with no event of its own.
    std::optional<MapEventCoroutineWait>* park = nullptr;
    if (session.backgroundCoroutineWait.has_value() &&
        session.backgroundCoroutineWait->eventOwner != 0 &&
        session.backgroundCoroutineWait->eventOwner == session.currentEventOwner)
    {
        park = &session.backgroundCoroutineWait;
    }
    else if (session.eventCoroutineWait.has_value())
    {
        park = &session.eventCoroutineWait;
    }
    else if (session.backgroundCoroutineWait.has_value())
    {
        park = &session.backgroundCoroutineWait;
    }
    if (park == nullptr)
    {
        DebugEventsFmt(
            "trace-events action=RESUME_NOTICE result=miss reason=no-park sessionId={}",
            session.sessionId);
        return;
    }
    const MapEventCoroutineWait wait   = **park;
    const std::uint32_t         zoneId = session.zoneId;
    DebugEventsFmt(
        "trace-events action=RESUME_NOTICE result=hit coroutineId={} owner={} sessionId={}",
        wait.coroutineId,
        wait.eventOwner,
        session.sessionId);
    // The park is dropped across the resume: a coroutine that runs to
    // completion must not stay parked, and a re-yield re-parks below in the
    // slot its new wait kind names.
    park->reset();
    const MapLuaRuntimeStatus status =
        ctx.runtime->ResumeEventCoroutine(
            session,
            zoneId,
            std::string_view{},
            wait.coroutineId,
            {});
    if (status.eventCoroutineId != 0)
    {
        MapEventCoroutineWait reparked;
        reparked.coroutineId = status.eventCoroutineId;
        reparked.actorId     = status.eventCoroutineActorId;
        reparked.eventOwner  = session.currentEventOwner;
        reparked.eventType   = session.currentEventType;
        reparked.eventName   = session.currentEventName;
        reparked.waitKind =
            status.eventCoroutineWaitKind.value_or(MapCoroutineWaitKind::Event);
        reparked.signalName          = status.eventCoroutineSignalName;
        reparked.alternateSignalName = status.eventCoroutineAlternateSignalName;
        reparked.waitSeconds         = status.eventCoroutineWaitSeconds;
        // No batch result is in reach here, so a kick this resume sent is not
        // recorded and only the parked owner resumes the re-park.
        reparked.eventTriggerActor = session.currentEventTriggerActor;
        reparked.eventServerCodes  = session.currentEventServerCodes;
        reparked.eventUnknown      = session.currentEventUnknown;
        reparked.contentInstanceId =
            session.character.has_value() ? session.character->currentContentInstanceId : 0;
        if (reparked.waitKind == MapCoroutineWaitKind::Event)
        {
            session.eventCoroutineWait = std::move(reparked);
        }
        else
        {
            session.backgroundCoroutineWait = std::move(reparked);
        }
    }
    (void)notice;
}

} // namespace

void ApplyLuaCommand(LuaCommandApplyContext& context, const LuaCommand& command)
{
    std::visit(
        [&](const auto& variant)
        {
            using T = std::decay_t<decltype(variant)>;
            if constexpr (std::is_same_v<T, LuaCommandQuestSetEnpc>)
            {
                applyQuestSetEnpcCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestUpdateEnpcs>)
            {
                applyQuestUpdateEnpcsCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestOnNotice>)
            {
                applyQuestOnNoticeCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestSetFlagMirror>)
            {
                applyQuestSetFlagMirrorCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestIncCounterMirror>)
            {
                applyQuestIncCounterMirrorCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestSetCounterMirror>)
            {
                applyQuestSetCounterMirrorCommand(context, variant);
            }
            else if constexpr (std::is_same_v<T, LuaCommandQuestNextPhaseMirror>)
            {
                applyQuestNextPhaseMirrorCommand(context, variant);
            }
        },
        command);
}

bool IsDeferredLuaCommand(const LuaCommand& command)
{
    // updateENpcs re-runs onStateChange, which reads the journal phase and
    // flags that QuestTransition and QuestNextPhase write from the action
    // batch, so it is the one kind that must not run ahead of them.
    return std::holds_alternative<LuaCommandQuestUpdateEnpcs>(command);
}

void DrainAndApplyLuaCommands(LuaCommandQueue& queue, LuaCommandApplyContext& context)
{
    std::vector<LuaCommand> commands = queue.Drain();
    for (const LuaCommand& command : commands)
    {
        ApplyLuaCommand(context, command);
    }
}

} // namespace bahamut::map
