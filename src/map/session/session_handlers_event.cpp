#include "data/enums/command.h"
#include "map_session_container.h"
#include "session_lifecycle.h"

#include "actor/script/script_actor_lookup.h"
#include "actor/static_actors.h"
#include "command/command_acquisition.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "protocol/game/c2s/0x012d_event_start.h"
#include "protocol/game/c2s/0x012e_event_update.h"
#include "protocol/game/s2c/0x0131_end_event.h"
#include "protocol/game/support/lua_params.h"
#include "session/session_handler_common.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::map
{

using session_detail::makeInvalidPacketPlan;

namespace
{

// A client that refuses a kick of kind N sends type 75 + N with one Boolean and opens no event.
// The type for kind 5 is INFERRED from the mapper's contiguous cells. The kind-0 Boolean is false.
// xivl-decomp:docs/event/order-retry-timing-and-order-type-4.md
constexpr std::uint8_t kFirstKickRefusalEventType = 75;
constexpr std::uint8_t kLastKickRefusalEventType  = 80;

// EventStart type of a staged command, which carries no arguments.
// xivl-decomp:docs/script/command-admission-state.md
constexpr std::uint8_t kCommandOrderEventType = 50;

// EndEvent selectors of a staged client event.
constexpr std::uint8_t kAdmitPendingEvent  = 2;
constexpr std::uint8_t kRemovePendingEvent = 3;

[[nodiscard]] bool isKickRefusal(std::uint8_t eventType, const std::vector<std::uint8_t>& params)
{
    namespace support = protocol::game::support;
    if (eventType < kFirstKickRefusalEventType || eventType > kLastKickRefusalEventType ||
        params.size() != 2 || params[1] != support::LUA_PARAM_END)
    {
        return false;
    }
    return params[0] == support::LUA_PARAM_FALSE ||
           (eventType != kFirstKickRefusalEventType && params[0] == support::LUA_PARAM_TRUE);
}

// Event type of the EventStart a client sends for a push over an open event record.
// xivl-decomp:docs/event/server-order-type-values.md
constexpr std::uint8_t kPushOrderEventType = 52;

// One report spans a few chunks, and a looping client script must not fill the log.
constexpr std::uint32_t kClientScriptErrorChunkLimit = 64;

void LogClientScriptError(std::uint32_t& logged, std::uint32_t sessionId, std::uint32_t chunk, std::string_view text)
{
    if (logged > kClientScriptErrorChunkLimit)
    {
        return;
    }
    if (logged++ == kClientScriptErrorChunkLimit)
    {
        ShowWarningFmt("client script error: session={} further chunks suppressed", sessionId);
        return;
    }

    std::string line;
    line.reserve(text.size());
    for (const char ch : text)
    {
        if (ch == '\n')
        {
            line += "\\n";
        }
        else
        {
            line.push_back(ch);
        }
    }
    ShowWarningFmt("client script error: session={} chunk={} text={}", sessionId, chunk, line);
}

} // namespace

MapSessionPlan MapSessionContainer::ApplyEventStart(const protocol::SubPacket& subPacket)
{
    protocol::map::EventStartPacketParseResult parsed =
        protocol::map::ParseEventStartPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    // The chunk index rides in the trigger actor field.
    if (const auto text = protocol::map::ExtractEventStartDiagnosticText(*parsed.packet))
    {
        LogClientScriptError(found->second.clientScriptErrorChunks, sessionId, parsed.packet->triggerActorId, *text);
    }

    if (isKickRefusal(parsed.packet->eventType, parsed.packet->encodedLuaParams))
    {
        const auto kind = static_cast<std::uint8_t>(parsed.packet->eventType - kFirstKickRefusalEventType);
        ShowWarningFmt("client refused a kick: session={} kind={} event={} flag={}",
                       sessionId,
                       static_cast<unsigned int>(kind),
                       parsed.packet->eventName,
                       parsed.packet->encodedLuaParams[0] == protocol::game::support::LUA_PARAM_TRUE);
        found->second.refusedKickKind = kind;
        found->second.refusedKickName = std::move(parsed.packet->eventName);

        MapSessionPlan plan;
        plan.action = MapSessionAction::EventKickRefused;
        plan.zoneId = found->second.zoneId;
        plan.runtimeIntents.push_back(MapRuntimeIntent::OnKickRefused);
        return plan;
    }

    if (parsed.packet->eventName.empty())
    {
        // An empty name here means both known wire forms failed; the raw
        // payload is the only evidence for the form actually in use.
        if (common::IsDebugPacketsEnabled())
        {
            std::string hex;
            hex.reserve(subPacket.payload.size() * 3);
            constexpr char kHexDigits[] = "0123456789abcdef";
            for (std::uint8_t byte : subPacket.payload)
            {
                if (!hex.empty())
                {
                    hex.push_back(' ');
                }
                hex.push_back(kHexDigits[byte >> 4]);
                hex.push_back(kHexDigits[byte & 0x0F]);
            }
            ShowInfoFmt(
                "event start ignored: session={} payloadBytes={} payload={}",
                sessionId,
                subPacket.payload.size(),
                hex);
        }

        MapSessionPlan plan;
        plan.action = MapSessionAction::EventStartIgnored;
        plan.zoneId = found->second.zoneId;
        return plan;
    }

    const std::uint32_t owner = parsed.packet->ownerActorId;

    // The client is ending the named event, so the current event and waiters are left to the runtime.
    if (parsed.packet->eventType == protocol::map::kCommandEndRequestEventType ||
        parsed.packet->eventType == protocol::map::kEventEndRequestEventType)
    {
        found->second.endRequestOwner = owner;
        found->second.endRequestType  = parsed.packet->eventType;
        found->second.endRequestName  = std::move(parsed.packet->eventName);

        MapSessionPlan plan;
        plan.action = MapSessionAction::EventEndRequested;
        plan.zoneId = found->second.zoneId;
        plan.runtimeIntents.push_back(MapRuntimeIntent::OnEventEndRequested);
        return plan;
    }

    // Admission only: the client raises the push later, so the current event and any waiter stay.
    if (parsed.packet->eventType == kPushOrderEventType && ZoneIdFromNpcActorId(owner).has_value())
    {
        found->second.pushAdmissionOwner = owner;
        found->second.pushAdmissionName  = std::move(parsed.packet->eventName);

        MapSessionPlan plan;
        plan.action = MapSessionAction::PushAdmissionRequested;
        plan.zoneId = found->second.zoneId;
        plan.runtimeIntents.push_back(MapRuntimeIntent::OnPushAdmission);
        return plan;
    }

    const bool commandOwner = (owner & 0xFFFF0000U) == kStaticActorIdBase || owner <= 0xFFFFU;
    if (commandOwner && IsUnknownAcquirableCommand(owner))
    {
        return makeInvalidPacketPlan();
    }

    // A staged command runs from the type-0 start that follows its admission. Removing it while a
    // script is parked keeps admission from cancelling the client's active block, except when the
    // parked script kicked this command. INFERRED from
    // xivl-decomp:docs/script/command-admission-state.md
    if (commandOwner && parsed.packet->eventType == kCommandOrderEventType)
    {
        const auto& parked = found->second.eventCoroutineWait;
        bool        admit  = !parked.has_value();
        if (parked && parked->expectedEventStart)
        {
            const auto  alias    = found->second.directorActorIdAliases.find(owner);
            const auto  resolved = alias == found->second.directorActorIdAliases.end() ? owner : alias->second;
            const auto& expected = *parked->expectedEventStart;
            admit                = expected.eventType == 0U && expected.eventOwner == resolved &&
                                   expected.eventName == parsed.packet->eventName;
        }

        MapSessionPlan                     plan;
        std::optional<protocol::SubPacket> reply = protocol::map::BuildEndEventPacket(
            sessionId, owner, parsed.packet->eventName, kCommandOrderEventType, 0, admit ? kAdmitPendingEvent : kRemovePendingEvent);
        if (!reply.has_value())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return plan;
        }
        reply->header.targetId = sessionId;
        plan.clientSends.push_back(std::move(*reply));
        plan.action = MapSessionAction::CommandAdmissionRequested;
        plan.zoneId = found->second.zoneId;
        return plan;
    }

    // Every session in a zone derives the same retainer actor id, so an id that
    // another session has summoned is startable only by that session.
    const auto summonedActor = [owner](const MapSession& candidate)
    {
        return candidate.sentRetainerSpawn && candidate.currentSpawnedRetainer.has_value() &&
               candidate.currentSpawnedRetainer->actorId == owner;
    };
    if (!summonedActor(found->second) &&
        std::any_of(sessions_.begin(), sessions_.end(), [&](const auto& entry)
                    {
                        return summonedActor(entry.second);
                    }))
    {
        MapSessionPlan plan;
        plan.action = MapSessionAction::EventStartIgnored;
        plan.zoneId = found->second.zoneId;
        return plan;
    }

    const bool normalPush = parsed.packet->eventType == 2U &&
                            ZoneIdFromNpcActorId(owner).has_value() &&
                            (owner & kContentActorNumberOffset) == 0U;
    // A summoned retainer is presented outside the zone's actor streaming.
    if (normalPush && !summonedActor(found->second) &&
        std::find(found->second.streamedActorIds.begin(),
                  found->second.streamedActorIds.end(),
                  owner) ==
            found->second.streamedActorIds.end())
    {
        // A prior area's normal PUSH can arrive after its actor was despawned.
        MapSessionPlan plan;
        plan.action = MapSessionAction::EventStartIgnored;
        plan.zoneId = found->second.zoneId;
        return plan;
    }

    const auto& wait               = found->second.eventCoroutineWait;
    const bool  independentCommand = (owner & 0xFFF00000U) == kStaticActorIdBase;
    if (wait.has_value() && !independentCommand)
    {
        const auto          alias         = found->second.directorActorIdAliases.find(owner);
        const std::uint32_t resolvedOwner = alias == found->second.directorActorIdAliases.end()
                                                ? owner
                                                : alias->second;
        const auto&         expected      = wait->expectedEventStart;
        const bool          pendingNotice = expected.has_value() && expected->eventType == 5U &&
                                            parsed.packet->eventType == 55U;
        const bool          matchesKick   = expected.has_value() &&
                                            expected->eventOwner == resolvedOwner &&
                                            (expected->eventType == parsed.packet->eventType || pendingNotice) &&
                                            expected->eventName == parsed.packet->eventName;
        // Command waits retain their own replacement path. Normal events
        // must not replace a delegate's identity while its update is pending.
        const bool commandWait = (wait->eventOwner & 0xFFF00000U) == kStaticActorIdBase;
        if (!matchesKick && (expected.has_value() || !commandWait))
        {
            DebugEventsFmt(
                "trace-events action=EVENT_START result=ignored reason=foreground-wait incomingOwner={} incomingType={} incomingName={} parkedOwner={} parkedType={} parkedName={} expectsStart={} sessionId={}",
                owner,
                static_cast<unsigned int>(parsed.packet->eventType),
                parsed.packet->eventName,
                wait->eventOwner,
                static_cast<unsigned int>(wait->eventType),
                wait->eventName,
                expected.has_value(),
                sessionId);
            MapSessionPlan plan;
            // The client keeps a staged start pending until selector 3 removes it.
            // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
            if (parsed.packet->eventType >= 50U && parsed.packet->eventType <= 55U)
            {
                std::optional<protocol::SubPacket> removal =
                    protocol::map::BuildEndEventPacket(sessionId, owner, parsed.packet->eventName, parsed.packet->eventType, 0, kRemovePendingEvent);
                if (!removal.has_value())
                {
                    plan.error = MapSessionError::PacketBuildFailed;
                    return plan;
                }
                removal->header.targetId = sessionId;
                plan.clientSends.push_back(std::move(*removal));
            }
            plan.action = MapSessionAction::EventStartIgnored;
            plan.zoneId = found->second.zoneId;
            return plan;
        }
    }

    if (parsed.packet->ownerActorId == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemMaterialize)))
    {
        if (found->second.materiaConversionEventGeneration == std::numeric_limits<std::uint64_t>::max())
        {
            MapSessionPlan plan;
            plan.action = MapSessionAction::EventStartIgnored;
            plan.zoneId = found->second.zoneId;
            return plan;
        }
        // This native event check does not distinguish a late stock-input replay.
        ++found->second.materiaConversionEventGeneration;
    }
    if (parsed.packet->ownerActorId == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::Item)))
    {
        if (found->second.resourceMedicineEventGeneration == std::numeric_limits<std::uint64_t>::max())
        {
            MapSessionPlan plan;
            plan.action = MapSessionAction::EventStartIgnored;
            plan.zoneId = found->second.zoneId;
            return plan;
        }
        // Native event identity does not claim a stock after-event replay discriminator.
        ++found->second.resourceMedicineEventGeneration;
    }
    found->second.pendingLuaFailureClose.reset();
    // A new event has no reply yet, even when it repeats an earlier owner and name.
    found->second.lastEventUpdateKind      = 0;
    found->second.currentEventTriggerActor = parsed.packet->triggerActorId;
    found->second.currentEventOwner        = parsed.packet->ownerActorId;
    found->second.currentEventServerCodes  = parsed.packet->serverCodes;
    found->second.currentEventUnknown      = parsed.packet->unknown;
    found->second.currentEventType         = parsed.packet->eventType;
    found->second.currentEventName         = std::move(parsed.packet->eventName);
    found->second.currentEventLuaParams    = std::move(parsed.packet->encodedLuaParams);

    MapSessionPlan plan;
    plan.action = MapSessionAction::EventStarted;
    plan.zoneId = found->second.zoneId;
    plan.runtimeIntents.push_back(MapRuntimeIntent::OnEventStarted);
    return plan;
}

MapSessionPlan MapSessionContainer::ApplyEventUpdate(const protocol::SubPacket& subPacket)
{
    protocol::map::EventUpdatePacketParseResult parsed =
        protocol::map::ParseEventUpdatePacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    found->second.lastEventUpdateTriggerActor = parsed.packet->triggerActorId;
    found->second.lastEventUpdateServerCodes  = parsed.packet->serverCodes;
    found->second.lastEventUpdateKind         = parsed.packet->kind;
    found->second.lastEventUpdateUnknown2     = parsed.packet->unknown2;
    found->second.lastEventUpdateType         = parsed.packet->eventType;
    found->second.lastEventUpdateLuaParams    = std::move(parsed.packet->encodedLuaParams);
    found->second.lastEventUpdateEventOwner   = found->second.currentEventOwner;
    found->second.lastEventUpdateEventName    = found->second.currentEventName;

    MapSessionPlan plan;
    plan.action = MapSessionAction::EventUpdated;
    plan.zoneId = found->second.zoneId;
    plan.runtimeIntents.push_back(MapRuntimeIntent::OnEventUpdate);
    return plan;
}

} // namespace bahamut::map
