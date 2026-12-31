#include "map_runtime.h"

#include "actor/static_actors.h"
#include "data/enums/command.h"
#include "log/log.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x012d_event_start.h"
#include "protocol/game/s2c/0x012f_kick_event.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"
#include "protocol/game/s2c/0x0131_end_event.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AddressUntargetedSends;
using runtime_detail::CanResolveEventOwnerActor;
using runtime_detail::IsBattleCommandOwner;
using runtime_detail::IsDolReadyOwner;
using runtime_detail::kActorNumberMask;
using runtime_detail::MakeEventStartedState;
using runtime_detail::MakeEventUpdatedState;
using runtime_detail::SharesRunningContentArea;

namespace runtime_detail
{

inline constexpr std::uint32_t kStaticActorIdMask = 0xFFF00000U;

} // namespace runtime_detail

using runtime_detail::kStaticActorIdMask;

[[nodiscard]] bool HasCurrentEvent(const MapSession& session)
{
    return session.currentEventOwner != 0 && !session.currentEventName.empty();
}

void ClearCurrentEvent(MapSession& session)
{
    if (IsDolReadyOwner(session.currentEventOwner, static_cast<std::uint16_t>(session.currentEventOwner)))
    {
        // A gathering reservation cannot outlive its command event.
        bool       released = false;
        const auto release  = [&session, &released](const MapContentAreaState& area)
        {
            const auto removed = std::erase_if(area.guildleveGatherReservations, [&session](const auto& reservation)
                                               {
                                                   return reservation.second == session.ActorId();
                                               });
            released           = removed != 0 || released;
        };
        for (const auto& area : session.contentAreas)
        {
            release(area);
        }
        if (session.guildleveParticipationView)
        {
            if (const auto* area = session.guildleveParticipationView())
            {
                release(*area);
            }
        }
        // The gathering minigame that owns the land session ends it, with or without a reservation.
        if (session.activeLandGatheringSession &&
            static_cast<std::uint16_t>(session.activeLandGatheringSession->Point().commandId) ==
                static_cast<std::uint16_t>(session.currentEventOwner))
        {
            session.activeLandGatheringSession.reset();
            session.activeLandGatheringStartPosition.reset();
        }
        if (released)
        {
            session.activeFishingSession.reset();
            session.activeFishingPoolId  = 0;
            session.activeFishingPointId = 0;
            session.activeFishingAreaId  = 0;
            session.activeFishingZoneId  = 0;
            session.activeFishingMode    = fishing::FishingMode::Rod;
            session.activeFishingDepth   = 5;
            session.activeFishingBait.reset();
        }
    }
    session.currentEventTriggerActor = 0;
    session.currentEventOwner        = 0;
    session.currentEventServerCodes  = 0;
    session.currentEventUnknown      = 0;
    session.currentEventType         = 0;
    session.currentEventName.clear();
    session.currentEventLuaParams.clear();
    session.pendingLuaFailureClose.reset();
    session.endEventRefusedBySave = false;
    session.leadingEventSends.clear();
}

[[nodiscard]] std::uint32_t ResolveDirectorActorId(
    const MapSession& session,
    std::uint32_t     actorId)
{
    const auto alias = session.directorActorIdAliases.find(actorId);
    return alias != session.directorActorIdAliases.end() ? alias->second
                                                         : actorId;
}

namespace runtime_detail
{

// A content tick broadcasts its beat to every party member sharing the area,
// so the owner's own quest and event packets must be addressed to the owner.
[[nodiscard]] bool SharesRunningContentArea(const MapSession& session)
{
    return std::any_of(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [](const MapContentAreaState& contentArea)
        {
            return !contentArea.isFinished && !contentArea.participants.empty();
        });
}

void AddressUntargetedSends(
    std::vector<protocol::SubPacket>& sends,
    const std::size_t                 start,
    const std::uint32_t               sessionId)
{
    for (std::size_t index = start; index < sends.size(); ++index)
    {
        if (sends[index].header.targetId == 0)
        {
            sends[index].header.targetId = sessionId;
        }
    }
}

} // namespace runtime_detail

[[nodiscard]] bool IsStaticActorId(std::uint32_t actorId)
{
    return (actorId & kStaticActorIdMask) == kStaticActorIdBase;
}

// Hotbar EventStart owners store the command id in their low 16 bits.
[[nodiscard]] std::uint16_t MaskBattleCommandId(std::uint32_t ownerActorId)
{
    return static_cast<std::uint16_t>(ownerActorId);
}

[[nodiscard]] bool IsCraftCommandOwner(std::uint32_t ownerActorId)
{
    if (!IsStaticActorId(ownerActorId))
    {
        return false;
    }

    const std::uint16_t commandId = MaskBattleCommandId(ownerActorId);
    switch (commandId)
    {
        case static_cast<std::uint32_t>(bahamut::Command::Craft22001):
        case 22012U:
        case static_cast<std::uint32_t>(bahamut::Command::Craft22013):
        case 22014U:
        case static_cast<std::uint32_t>(bahamut::Command::Craft22015):
        case 22016U:
            return true;
        default:
            return false;
    }
}

namespace runtime_detail
{

[[nodiscard]] bool IsBattleCommandOwner(std::uint32_t ownerActorId)
{
    return (ownerActorId & 0xFFFF0000U) == kStaticActorIdBase || ownerActorId <= 0xFFFFU;
}

[[nodiscard]] bool IsSystemActorId(const MapSession& session, std::uint32_t actorId)
{
    return actorId == MakeAreaMasterActorId(session.zoneId) || actorId == kDebugActorId || actorId == kWorldMasterActorId;
}

} // namespace runtime_detail

[[nodiscard]] bool IsZoneNpcActorId(
    std::uint32_t actorId,
    std::uint32_t zoneId)
{
    const std::uint32_t actorNumber = actorId & kActorNumberMask;
    return actorId == MakeNpcActorId(zoneId, actorNumber);
}

namespace runtime_detail
{

[[nodiscard]] bool HasDirectorActor(const MapSession& session, std::uint32_t actorId)
{
    return std::find_if(
               session.directors.begin(),
               session.directors.end(),
               [actorId](const MapDirectorState& director)
               {
                   return director.actorId == actorId;
               }) != session.directors.end();
}

[[nodiscard]] bool HasContentActor(const MapSession& session, std::uint32_t actorId)
{
    const auto holds = [actorId](const MapContentAreaState& contentArea)
    {
        return std::find(contentArea.spawnedActorIds.begin(), contentArea.spawnedActorIds.end(), actorId) !=
               contentArea.spawnedActorIds.end();
    };
    if (std::any_of(session.contentAreas.begin(), session.contentAreas.end(), holds))
    {
        return true;
    }
    // A party member talks to the owner's actors.
    const MapContentAreaState* shared =
        session.guildleveParticipationView ? session.guildleveParticipationView() : nullptr;
    return shared != nullptr && holds(*shared);
}

[[nodiscard]] bool CanResolveEventOwnerActor(
    const MapSession& session,
    std::uint32_t     actorId)
{
    if (actorId == 0)
    {
        return false;
    }

    if (IsStaticActorId(actorId))
    {
        return true;
    }

    if (IsSessionCharacterActor(session, actorId) || IsSystemActorId(session, actorId) || IsZoneNpcActorId(actorId, session.zoneId) || HasContentActor(session, actorId))
    {
        return true;
    }

    if (std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), actorId) !=
        session.streamedActorIds.end())
    {
        return true;
    }

    return HasDirectorActor(session, actorId);
}

[[nodiscard]] MapRuntimeEventState MakeEventStartedState(
    const MapSession& session)
{
    MapRuntimeEventState state;
    state.kind             = MapRuntimeEventStateKind::Started;
    state.sessionId        = session.sessionId;
    state.triggerActorId   = session.currentEventTriggerActor;
    state.ownerActorId     = session.currentEventOwner;
    state.serverCodes      = session.currentEventServerCodes;
    state.unknown1         = session.currentEventUnknown;
    state.eventType        = session.currentEventType;
    state.eventName        = session.currentEventName;
    state.encodedLuaParams = session.currentEventLuaParams;
    return state;
}

[[nodiscard]] MapRuntimeEventState MakeEventUpdatedState(
    const MapSession& session)
{
    MapRuntimeEventState state;
    state.kind             = MapRuntimeEventStateKind::Updated;
    state.sessionId        = session.sessionId;
    state.triggerActorId   = session.lastEventUpdateTriggerActor;
    state.ownerActorId     = session.currentEventOwner;
    state.serverCodes      = session.lastEventUpdateServerCodes;
    state.unknown1         = session.lastEventUpdateKind;
    state.unknown2         = session.lastEventUpdateUnknown2;
    state.eventType        = session.lastEventUpdateType;
    state.eventName        = session.currentEventName;
    state.encodedLuaParams = session.lastEventUpdateLuaParams;
    return state;
}

} // namespace runtime_detail

namespace
{

[[nodiscard]] bool eventEndBlockedBySave(const MapSession& session)
{
    return session.foodUseSaving || session.localGuildleveSaving || session.guildleveGatherSaving ||
           session.resourceMedicineSaving || (session.tonicMedicineSaving || session.friendlyProtectMedicineSaving || session.cleanseMedicineSaving);
}

void deferLuaFailureClose(MapSession& session, const std::uint32_t owner, const std::uint8_t type, const std::string& name, const std::uint8_t teardownSelector = 0)
{
    // The refused close would leave the client stuck in the event.
    session.pendingLuaFailureClose = MapSession::PendingLuaFailureClose{ owner, type, name, teardownSelector };
}

struct LuaEventFailureContext
{
    explicit LuaEventFailureContext(const MapSession& session)
    : sessionId(session.sessionId)
    , generation(session.registrationGeneration)
    , owner(session.currentEventOwner)
    , type(session.currentEventType)
    , name(session.currentEventName)
    , foregroundCoroutineId(session.eventCoroutineWait ? session.eventCoroutineWait->coroutineId : 0)
    , parkedBeforeDispatch(Continues(session.eventCoroutineWait) || Continues(session.backgroundCoroutineWait))
    {
    }

    [[nodiscard]] bool Continues(const std::optional<MapEventCoroutineWait>& wait) const
    {
        return wait && wait->eventOwner == owner && wait->eventType == type && wait->eventName == name;
    }

    std::uint32_t sessionId;
    std::uint64_t generation;
    std::uint32_t owner;
    std::uint8_t  type;
    std::string   name;
    std::uint64_t foregroundCoroutineId;
    bool          parkedBeforeDispatch;
};

void appendLuaEventFailure(
    MapRuntime&                   runtime,
    MapRuntimeResult&             result,
    const LuaEventFailureContext& event,
    std::string_view              fallbackFunction)
{
    const std::string_view function = result.luaRuntimeStatus.functionName.empty()
                                          ? fallbackFunction
                                          : std::string_view(result.luaRuntimeStatus.functionName);
    const std::string      reason   = result.luaRuntimeStatus.message.empty()
                                          ? std::string(ToString(result.error))
                                          : result.luaRuntimeStatus.message;
    ShowWarningFmt(
        "Lua event failed: sessionId={} owner={} event={} function={} reason={}",
        event.sessionId,
        event.owner,
        event.name,
        function,
        reason);

    // Craft events keep their own terminal cleanup.
    MapSession* session = runtime.Sessions().GetSession(event.sessionId);
    if (session == nullptr || session->registrationGeneration != event.generation || IsCraftCommandOwner(event.owner))
    {
        return;
    }
    // A failed action can already have ended this event or replaced it.
    if (HasCurrentEvent(*session) &&
        (session->currentEventOwner != event.owner || session->currentEventType != event.type || session->currentEventName != event.name))
    {
        return;
    }
    // Retained, re-parked and replacement waits still own the next slice of the
    // event, except a fresh dispatch re-parking itself before any client prompt.
    const auto continues = [&](const std::optional<MapEventCoroutineWait>& wait)
    {
        return event.Continues(wait) &&
               (event.parkedBeforeDispatch || wait->coroutineId != result.luaRuntimeStatus.eventCoroutineId);
    };
    if (continues(session->eventCoroutineWait) || continues(session->backgroundCoroutineWait))
    {
        return;
    }
    // Persistence failures leave event lifetime with the script: a failed
    // repository reply does not prove the change rolled back.
    if (result.characterRepositoryError != CharacterRepositoryError::None)
    {
        // A close refused only because a save is in flight still has to land.
        if (std::exchange(session->endEventRefusedBySave, false) && HasCurrentEvent(*session))
        {
            deferLuaFailureClose(*session, event.owner, event.type, event.name);
        }
        return;
    }

    // Rejected native actions are not script errors and close without the error text.
    if (result.luaRuntimeStatus.error != MapLuaRuntimeError::ActionFailed)
    {
        EventRuntimeResult message = runtime.SendMessage(
            event.sessionId, session->ActorId(), protocol::map::kMessageTypeSystemError, "", "[LuaError] " + reason);
        if (!message.Succeeded())
        {
            ShowWarningFmt(
                "Lua event error message failed: sessionId={} owner={} function={} reason={}",
                event.sessionId,
                event.owner,
                function,
                ToString(message.error));
        }
        else
        {
            for (protocol::SubPacket& packet : message.clientSends)
            {
                packet.header.targetId = event.sessionId;
                result.clientSends.push_back(std::move(packet));
            }
        }
    }
    if (HasCurrentEvent(*session))
    {
        if (eventEndBlockedBySave(*session))
        {
            deferLuaFailureClose(*session, event.owner, event.type, event.name);
            return;
        }
        EventRuntimeResult ended = runtime.EndCurrentEvent(event.sessionId);
        if (!ended.Succeeded())
        {
            ShowWarningFmt(
                "Lua event cleanup failed: sessionId={} owner={} function={} reason={}",
                event.sessionId,
                event.owner,
                function,
                ToString(ended.error));
        }
        else
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(ended.clientSends.begin()),
                std::make_move_iterator(ended.clientSends.end()));
        }
    }
}

// Waste on a worn item would delete the live row an equipment slot still
// references, so the command is refused before any script runs. The ref's
// actor id is ignored because the script removes from the sender's package.
[[nodiscard]] bool wasteTargetsEquippedItem(const MapSession& session, const MapLuaRuntimeParamDecodeResult& input)
{
    if (!session.character.has_value() || !input.Succeeded() || input.arguments.empty() ||
        session.currentEventOwner != (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemWaste)))
    {
        return false;
    }
    const MapLuaRuntimeActionArgument& ref = input.arguments[0];
    if (ref.type != MapLuaRuntimeActionArgumentType::ItemRef || ref.itemRefPackageId != kCharacterItemPackageNormal)
    {
        return false;
    }
    const CharacterItemPackage* normal = FindCharacterItemPackage(*session.character, kCharacterItemPackageNormal);
    if (normal == nullptr || ref.itemRefSlot >= normal->items.size())
    {
        return false;
    }
    const std::uint64_t serverItemId = normal->items[ref.itemRefSlot].serverItemId;
    return serverItemId != 0 && std::any_of(
                                    session.character->activeEquipment.entries.begin(),
                                    session.character->activeEquipment.entries.end(),
                                    [serverItemId](const CharacterEquipmentEntry& entry)
                                    {
                                        return entry.serverItemId == serverItemId;
                                    });
}

[[nodiscard]] EventRuntimeResult resetCraftingMusic(MapRuntime& runtime, MapSession& session)
{
    EventRuntimeResult result = runtime.SetMusic(
        session.sessionId, session.character->id, runtime.CurrentContextMusic(session, session.zoneId), protocol::map::kSetMusicEffectImmediate);
    if (result.Succeeded())
    {
        session.personalMusic.reset();
    }
    return result;
}

[[nodiscard]] std::string_view coroutineWaitSlotName(MapCoroutineWaitSlot slot)
{
    switch (slot)
    {
        case MapCoroutineWaitSlot::Foreground:
            return "foreground";
        case MapCoroutineWaitSlot::Background:
            return "background";
        case MapCoroutineWaitSlot::Timed:
            return "timed";
    }
    return "background";
}

void setResumedEventCoroutineProvenance(MapLuaRuntimeStatus& status)
{
    if (!status.Succeeded())
    {
        return;
    }

    status.dispatchProvenance = status.eventCoroutineId == 0
                                    ? MapLuaDispatchProvenance::CoroutineComplete
                                    : MapLuaDispatchProvenance::CoroutineParked;
}

// Any slot may hold the re-parked coroutine, so all are checked before a
// caller releases the Lua thread it just ran.
[[nodiscard]] bool hasRetainedEventCoroutine(
    const MapSession&          session,
    const MapLuaRuntimeStatus& status)
{
    if (status.eventCoroutineId == 0)
    {
        return false;
    }

    return (session.eventCoroutineWait.has_value() &&
            session.eventCoroutineWait->coroutineId == status.eventCoroutineId) ||
           (session.backgroundCoroutineWait.has_value() &&
            session.backgroundCoroutineWait->coroutineId == status.eventCoroutineId) ||
           (session.timedCoroutineWait.has_value() &&
            session.timedCoroutineWait->coroutineId == status.eventCoroutineId);
}

class BazaarPurchaseScope
{
public:
    BazaarPurchaseScope(IMapLuaRuntime* runtime, MapLuaBazaarPurchaseHandler handler)
    : runtime_(runtime)
    {
        if (runtime_)
        {
            runtime_->SetBazaarPurchaseHandler(std::move(handler));
        }
    }

    ~BazaarPurchaseScope()
    {
        if (runtime_)
        {
            runtime_->SetBazaarPurchaseHandler({});
        }
    }

    BazaarPurchaseScope(const BazaarPurchaseScope&)            = delete;
    BazaarPurchaseScope& operator=(const BazaarPurchaseScope&) = delete;

private:
    IMapLuaRuntime* runtime_;
};

class ResourceMedicineScope
{
public:
    ResourceMedicineScope(IMapLuaRuntime* runtime, MapLuaResourceMedicineHandler handler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetResourceMedicineHandler(std::move(handler));
        }
    }

    ~ResourceMedicineScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetResourceMedicineHandler({});
        }
    }

    ResourceMedicineScope(const ResourceMedicineScope&)            = delete;
    ResourceMedicineScope& operator=(const ResourceMedicineScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class ArmoireScope
{
public:
    ArmoireScope(IMapLuaRuntime* runtime, MapLuaArmoireHandler handler)
    : runtime_(runtime)
    {
        runtime_->SetArmoireHandler(std::move(handler));
    }

    ~ArmoireScope()
    {
        runtime_->SetArmoireHandler({});
    }

    ArmoireScope(const ArmoireScope&)            = delete;
    ArmoireScope& operator=(const ArmoireScope&) = delete;

private:
    IMapLuaRuntime* runtime_;
};

class ChocoboIssuanceScope
{
public:
    ChocoboIssuanceScope(IMapLuaRuntime* runtime, MapLuaChocoboIssuanceHandler handler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetChocoboIssuanceHandler(std::move(handler));
        }
    }

    ~ChocoboIssuanceScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetChocoboIssuanceHandler({});
        }
    }

    ChocoboIssuanceScope(const ChocoboIssuanceScope&)            = delete;
    ChocoboIssuanceScope& operator=(const ChocoboIssuanceScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class AirshipScope
{
public:
    AirshipScope(IMapLuaRuntime* runtime, MapLuaAirshipHandler handler)
    : runtime_(runtime)
    {
        if (runtime_)
        {
            runtime_->SetAirshipHandler([active = active_, handler = std::move(handler)](const MapLuaAirshipRequest& request)
                                        {
                                            return *active ? handler(request) : MapLuaAirshipResult{};
                                        });
        }
    }

    ~AirshipScope()
    {
        *active_ = false;
        if (runtime_)
        {
            runtime_->SetAirshipHandler({});
        }
    }

    AirshipScope(const AirshipScope&)            = delete;
    AirshipScope& operator=(const AirshipScope&) = delete;

private:
    IMapLuaRuntime*       runtime_;
    std::shared_ptr<bool> active_ = std::make_shared<bool>(true);
};

class GrandCompanyPromotionScope
{
public:
    GrandCompanyPromotionScope(IMapLuaRuntime* runtime, MapLuaGrandCompanyPromotionHandler handler, MapLuaGrandCompanySupplyHandler supplyHandler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetGrandCompanyPromotionHandler(std::move(handler));
            runtime_->SetGrandCompanySupplyHandler(std::move(supplyHandler));
        }
    }

    ~GrandCompanyPromotionScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetGrandCompanyPromotionHandler({});
            runtime_->SetGrandCompanySupplyHandler({});
        }
    }

    GrandCompanyPromotionScope(const GrandCompanyPromotionScope&)            = delete;
    GrandCompanyPromotionScope& operator=(const GrandCompanyPromotionScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class GrandCompanyEnlistmentScope
{
public:
    GrandCompanyEnlistmentScope(IMapLuaRuntime* runtime, MapLuaGrandCompanyEnlistmentHandler handler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetGrandCompanyEnlistmentHandler(std::move(handler));
        }
    }

    ~GrandCompanyEnlistmentScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetGrandCompanyEnlistmentHandler({});
        }
    }

    GrandCompanyEnlistmentScope(const GrandCompanyEnlistmentScope&)            = delete;
    GrandCompanyEnlistmentScope& operator=(const GrandCompanyEnlistmentScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class MateriaConversionScope
{
public:
    MateriaConversionScope(IMapLuaRuntime* runtime, MapLuaMateriaConversionHandler handler, MapLuaMateriaMeldHandler meldHandler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetMateriaConversionHandler(std::move(handler));
            runtime_->SetMateriaMeldHandler(std::move(meldHandler));
        }
    }

    ~MateriaConversionScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetMateriaConversionHandler({});
            runtime_->SetMateriaMeldHandler({});
        }
    }

    MateriaConversionScope(const MateriaConversionScope&)            = delete;
    MateriaConversionScope& operator=(const MateriaConversionScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class CraftInventoryBatchScope
{
public:
    CraftInventoryBatchScope(
        IMapLuaRuntime*                  runtime,
        MapLuaCraftInventoryBatchHandler handler,
        MapLuaSynthesisSessionHandler    synthesisHandler)
    : runtime_(runtime)
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetCraftInventoryBatchHandler(std::move(handler));
            runtime_->SetSynthesisSessionHandler(std::move(synthesisHandler));
        }
    }

    ~CraftInventoryBatchScope()
    {
        if (runtime_ != nullptr)
        {
            runtime_->SetCraftInventoryBatchHandler({});
            runtime_->SetSynthesisSessionHandler({});
        }
    }

    CraftInventoryBatchScope(const CraftInventoryBatchScope&)            = delete;
    CraftInventoryBatchScope& operator=(const CraftInventoryBatchScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

class CraftSessionSnapshot
{
public:
    CraftSessionSnapshot(const MapSession& session, std::uint32_t owner, std::uint64_t& activeCoroutine, std::uint64_t coroutineId = 0)
    : activeCoroutine_(activeCoroutine)
    , coroutineId_(coroutineId)
    {
        if (IsCraftCommandOwner(owner))
        {
            snapshot_ = session;
        }
    }

    ~CraftSessionSnapshot()
    {
        Finish();
    }

    [[nodiscard]] bool Active() const
    {
        return snapshot_.has_value();
    }

    MapSession& Dispatch(MapSession& live)
    {
        if (snapshot_ && !dispatching_)
        {
            previousCoroutine_ = activeCoroutine_;
            activeCoroutine_   = coroutineId_;
            dispatching_       = true;
        }
        return snapshot_ ? *snapshot_ : live;
    }

    void Finish()
    {
        if (dispatching_)
        {
            activeCoroutine_ = previousCoroutine_;
            dispatching_     = false;
        }
    }

    [[nodiscard]] bool Current(const MapSession* live) const
    {
        return live && live->character && !live->synthesisReloadPending &&
               live->registrationGeneration == snapshot_->registrationGeneration &&
               live->ActorId() == snapshot_->ActorId() && live->currentEventOwner == snapshot_->currentEventOwner &&
               live->currentEventType == snapshot_->currentEventType && live->currentEventName == snapshot_->currentEventName &&
               live->currentEventServerCodes == snapshot_->currentEventServerCodes && live->currentEventUnknown == snapshot_->currentEventUnknown;
    }

private:
    std::optional<MapSession> snapshot_;
    std::uint64_t&            activeCoroutine_;
    std::uint64_t             coroutineId_       = 0;
    std::uint64_t             previousCoroutine_ = 0;
    bool                      dispatching_       = false;
};

class GuildleveRewardScope
{
public:
    GuildleveRewardScope(IMapLuaRuntime* runtime, MapLuaGuildleveRewardHandler handler)
    : runtime_(runtime)
    {
        if (runtime_)
        {
            runtime_->SetGuildleveRewardHandler(std::move(handler));
        }
    }

    ~GuildleveRewardScope()
    {
        if (runtime_)
        {
            runtime_->SetGuildleveRewardHandler({});
        }
    }

    GuildleveRewardScope(const GuildleveRewardScope&)            = delete;
    GuildleveRewardScope& operator=(const GuildleveRewardScope&) = delete;

private:
    IMapLuaRuntime* runtime_ = nullptr;
};

// True when the waiter parked inside the event that is still open, so its
// resume continues that event rather than cutting into another one.
[[nodiscard]] bool parkOwnsCurrentEvent(
    const MapSession&                           session,
    const std::optional<MapEventCoroutineWait>& park)
{
    return park.has_value() &&
           park->eventOwner != 0 &&
           park->eventOwner == session.currentEventOwner &&
           park->eventType == session.currentEventType &&
           park->eventName == session.currentEventName;
}

[[nodiscard]] bool backgroundParkOwnsCurrentEvent(const MapSession& session)
{
    return parkOwnsCurrentEvent(session, session.backgroundCoroutineWait);
}

// A background or timed waiter may not resume while someone else's client
// event is open: its resume delegates or kicks an event the client would drop.
// A park in the foreground is a dialog whose event state is already gone.
[[nodiscard]] bool parkResumeHeld(
    const MapSession&                           session,
    const std::optional<MapEventCoroutineWait>& park)
{
    if (session.eventCoroutineWait.has_value())
    {
        return true;
    }

    return HasCurrentEvent(session) && !parkOwnsCurrentEvent(session, park);
}

[[nodiscard]] bool backgroundResumeHeld(const MapSession& session)
{
    return parkResumeHeld(session, session.backgroundCoroutineWait);
}

[[nodiscard]] std::optional<MapEventCoroutineWait>& waitSlotPark(
    MapSession&                session,
    const MapCoroutineWaitSlot slot)
{
    switch (slot)
    {
        case MapCoroutineWaitSlot::Foreground:
            return session.eventCoroutineWait;
        case MapCoroutineWaitSlot::Timed:
            return session.timedCoroutineWait;
        case MapCoroutineWaitSlot::Background:
            break;
    }
    return session.backgroundCoroutineWait;
}

[[nodiscard]] std::optional<bahamut::ipc::IpcScope>& waitSlotScope(
    MapSession&                session,
    const MapCoroutineWaitSlot slot)
{
    switch (slot)
    {
        case MapCoroutineWaitSlot::Foreground:
            return session.eventCoroutineScope;
        case MapCoroutineWaitSlot::Timed:
            return session.timedCoroutineScope;
        case MapCoroutineWaitSlot::Background:
            break;
    }
    return session.backgroundCoroutineScope;
}

// Names the time-wait coroutine whose resume is applying actions, and none
// for any other resume nested inside it.
class TimeResumeScope
{
public:
    TimeResumeScope(std::uint64_t& slot, const std::uint64_t coroutineId)
    : slot_(slot)
    , saved_(slot)
    {
        slot_ = coroutineId;
    }

    ~TimeResumeScope()
    {
        slot_ = saved_;
    }

    TimeResumeScope(const TimeResumeScope&)            = delete;
    TimeResumeScope& operator=(const TimeResumeScope&) = delete;

private:
    std::uint64_t& slot_;
    std::uint64_t  saved_;
};

// The tick loop's due test for a time wait. The first observation stamps the
// park time, so the wait counts from the tick that first saw it.
[[nodiscard]] std::optional<double> timeWaitElapsedIfDue(
    MapEventCoroutineWait& wait,
    const std::uint64_t    nowMillis)
{
    if (wait.waitKind != MapCoroutineWaitKind::Time)
    {
        return std::nullopt;
    }
    if (wait.parkedAtMillis == 0)
    {
        wait.parkedAtMillis = nowMillis;
        return std::nullopt;
    }
    if (nowMillis < wait.parkedAtMillis)
    {
        return std::nullopt;
    }

    const double elapsedSeconds =
        static_cast<double>(nowMillis - wait.parkedAtMillis) / 1000.0;
    if (elapsedSeconds < wait.waitSeconds)
    {
        return std::nullopt;
    }
    return elapsedSeconds;
}

} // namespace

EventRuntimeResult MapRuntime::RunCurrentEventFunction(
    std::uint32_t                 sessionId,
    std::string_view              functionName,
    std::span<const std::uint8_t> encodedLuaParams)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    const MapEventCoroutineWait* backgroundEvent = nullptr;
    if (!HasCurrentEvent(*session))
    {
        if (session->timedCoroutineWait.has_value() &&
            session->timedCoroutineWait->coroutineId == resumingTimeCoroutineId_)
        {
            backgroundEvent = &*session->timedCoroutineWait;
        }
        else if (session->backgroundCoroutineWait.has_value())
        {
            backgroundEvent = &*session->backgroundCoroutineWait;
        }
    }
    if (!HasCurrentEvent(*session) && backgroundEvent == nullptr)
    {
        result.error = EventRuntimeError::MissingCurrentEvent;
        return result;
    }

    const std::uint32_t eventOwner =
        HasCurrentEvent(*session) ? session->currentEventOwner : backgroundEvent->eventOwner;
    const std::string& eventName =
        HasCurrentEvent(*session) ? session->currentEventName : backgroundEvent->eventName;
    const std::uint8_t eventType =
        HasCurrentEvent(*session) ? session->currentEventType : backgroundEvent->eventType;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildRunEventFunctionPacket(
            session->sessionId,
            eventOwner,
            eventName,
            eventType,
            functionName,
            encodedLuaParams);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    packet->header.targetId = session->sessionId;
    result.clientSends.push_back(std::move(*packet));
    return result;
}

EventRuntimeResult MapRuntime::KickEvent(
    std::uint32_t                 sessionId,
    std::uint32_t                 ownerActorId,
    std::string_view              eventName,
    std::uint8_t                  eventType,
    std::span<const std::uint8_t> encodedLuaParams)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (ownerActorId == 0)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildKickEventPacket(
            session->sessionId,
            ResolveDirectorActorId(*session, ownerActorId),
            eventName,
            eventType,
            encodedLuaParams);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    packet->header.targetId = session->sessionId;
    result.clientSends.push_back(std::move(*packet));
    return result;
}

EventRuntimeResult MapRuntime::KickCommandEvent(
    std::uint32_t                 sessionId,
    std::uint32_t                 ownerActorId,
    std::string_view              eventName,
    std::span<const std::uint8_t> encodedLuaParams)
{
    return KickEvent(sessionId, ownerActorId, eventName, 0, encodedLuaParams);
}

EventRuntimeResult MapRuntime::EndCurrentEvent(std::uint32_t sessionId, std::uint8_t teardownSelector)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (eventEndBlockedBySave(*session))
    {
        session->endEventRefusedBySave  = true;
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    if (!HasCurrentEvent(*session))
    {
        result.error = EventRuntimeError::MissingCurrentEvent;
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildEndEventPacket(
            session->sessionId,
            session->currentEventOwner,
            session->currentEventName,
            session->currentEventType,
            0,
            teardownSelector);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    const bool pendingLinkshellMatchesCurrentEvent =
        session->pendingLinkshellOperation.has_value() &&
        session->pendingLinkshellOperation->eventOwner == session->currentEventOwner &&
        session->pendingLinkshellOperation->eventType == session->currentEventType &&
        session->pendingLinkshellOperation->eventName == session->currentEventName;
    packet->header.targetId   = session->sessionId;
    const bool isCraftCommand = IsCraftCommandOwner(session->currentEventOwner);
    // An interrupted offhand stroke must not resume its stow in the next event.
    const auto ownsOffhandStow = [&](const std::optional<MapEventCoroutineWait>& park)
    {
        const auto command = MaskBattleCommandId(session->currentEventOwner);
        return park && park->waitKind == MapCoroutineWaitKind::Time &&
               park->actorId == session->ActorId() && park->eventTriggerActor == session->currentEventTriggerActor &&
               session->currentEventName == "commandJudgeMode" && gathering::IsSecondaryCommand(command) &&
               IsDolReadyOwner(session->currentEventOwner, command);
    };
    // A background waiter that parked inside this very event dies with it. One
    // that parked elsewhere, or under a non-craft command actor, keeps
    // waiting. Owner, type and name all have to match: one actor hosts several
    // events.
    const bool matchingBackgroundPark =
        session->backgroundCoroutineWait.has_value() &&
        session->backgroundCoroutineWait->eventOwner != 0 &&
        session->backgroundCoroutineWait->eventOwner == session->currentEventOwner &&
        session->backgroundCoroutineWait->eventType == session->currentEventType &&
        session->backgroundCoroutineWait->eventName == session->currentEventName;
    const bool clearsBackgroundPark =
        matchingBackgroundPark &&
        (isCraftCommand || ownsOffhandStow(session->backgroundCoroutineWait) ||
         !IsCommandStaticActorOwner(session->backgroundCoroutineWait->eventOwner));
    if (pendingLinkshellMatchesCurrentEvent &&
        (!matchingBackgroundPark || clearsBackgroundPark))
    {
        session->pendingLinkshellOperation.reset();
    }
    const bool clearsTimedPark =
        parkOwnsCurrentEvent(*session, session->timedCoroutineWait) &&
        (isCraftCommand || ownsOffhandStow(session->timedCoroutineWait) ||
         !IsCommandStaticActorOwner(session->timedCoroutineWait->eventOwner));
    DebugEventsFmt(
        "trace-events action=END_GUARD preserve={} owner={} sessionId={}",
        (session->backgroundCoroutineWait.has_value() && !clearsBackgroundPark) ||
            (session->timedCoroutineWait.has_value() && !clearsTimedPark),
        session->currentEventOwner,
        sessionId);
    const bool matchingForegroundPark =
        session->eventCoroutineWait.has_value() &&
        session->eventCoroutineWait->eventOwner == session->currentEventOwner &&
        session->eventCoroutineWait->eventType == session->currentEventType &&
        session->eventCoroutineWait->eventName == session->currentEventName;
    if (matchingForegroundPark)
    {
        ClearLuaEventCoroutineWait(
            *session,
            MapCoroutineWaitSlot::Foreground,
            "event-end");
    }
    if (clearsTimedPark)
    {
        ClearLuaEventCoroutineWait(
            *session,
            MapCoroutineWaitSlot::Timed,
            "event-end");
    }
    if (clearsBackgroundPark)
    {
        ClearLuaEventCoroutineWait(
            *session,
            MapCoroutineWaitSlot::Background,
            "event-end");
    }

    if (isCraftCommand && session->character.has_value())
    {
        EventRuntimeResult stateReset = ChangePlayerState(sessionId, 0);
        if (stateReset.Succeeded())
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(stateReset.clientSends.begin()),
                std::make_move_iterator(stateReset.clientSends.end()));
        }

        EventRuntimeResult orbReset = Inventory().SetCraftingOrb(sessionId, 0);
        if (orbReset.Succeeded())
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(orbReset.clientSends.begin()),
                std::make_move_iterator(orbReset.clientSends.end()));
        }

        EventRuntimeResult musicReset = resetCraftingMusic(*this, *session);
        if (musicReset.Succeeded())
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(musicReset.clientSends.begin()),
                std::make_move_iterator(musicReset.clientSends.end()));
        }
    }
    if (isCraftCommand && session->synthesisTransaction &&
        session->synthesisTransaction->eventOwner == session->currentEventOwner)
    {
        if (!Inventory().CloseLocalGuildleveSynthesis(*session))
        {
            result.error                    = EventRuntimeError::CharacterRepositoryFailed;
            result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
            return result;
        }
        session->synthesisTransaction->transaction.Cancel();
        session->synthesisTransaction.reset();
    }
    Inventory().ReconcileGatheringNodeCompletions(*session, true);
    ClearCurrentEvent(*session);

    if (players_.Contains(sessionId))
    {
        PlayerRegistryResult playerResult = players_.UpdatePlayerEventState(*session);
        if (!playerResult.Succeeded())
        {
            result.playerRegistryError = playerResult.error;
            result.error               = EventRuntimeError::PlayerRegistryFailed;
            return result;
        }
    }

    result.clientSends.push_back(std::move(*packet));
    return result;
}

bool MapRuntime::ApplyPushAdmission(MapRuntimeResult& result, std::uint32_t sessionId)
{
    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    // STATIC: the client queues the push until selector 2 of its type and name, and 3 removes it
    // (xivl-decomp:docs/event/server-order-type-values.md). Admitting every push is INFERRED from
    // the talk order (xivl-decomp:docs/event/server-order-talk-admission.md).
    std::optional<protocol::SubPacket> packet = protocol::map::BuildEndEventPacket(
        session->sessionId, session->pushAdmissionOwner, session->pushAdmissionName, 52, 0, 2);
    if (!packet.has_value())
    {
        result.error = MapRuntimeError::LuaRuntimeFailed;
        return false;
    }
    packet->header.targetId = session->sessionId;
    result.clientSends.push_back(std::move(*packet));
    return true;
}

bool MapRuntime::ApplyKickRefusal(MapRuntimeResult& result, std::uint32_t sessionId)
{
    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const auto        kind = std::exchange(session->refusedKickKind, std::nullopt);
    const std::string name = std::exchange(session->refusedKickName, {});
    if (!kind.has_value())
    {
        return true;
    }

    // The refusal's owner is not established, so the parked kick matches by kind and name.
    const auto& parked = session->eventCoroutineWait;
    if (!parked.has_value() || !parked->expectedEventStart.has_value() ||
        parked->expectedEventStart->eventType != *kind || parked->expectedEventStart->eventName != name)
    {
        return ArmRefusedGuildleveNotice(result, *session, *kind, name);
    }

    const bool ownsCurrentEvent = HasCurrentEvent(*session) && session->currentEventOwner == parked->eventOwner &&
                                  session->currentEventType == parked->eventType && session->currentEventName == parked->eventName;
    ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "kick-refused");
    if (ownsCurrentEvent)
    {
        const auto ended = EndCurrentEvent(sessionId);
        result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
        return ended.Succeeded();
    }
    return true;
}

// The Guildleve area notice parks nothing, but its Director's event is what watches for the run's
// result, so a refused one starts the watcher without a client event.
bool MapRuntime::ArmRefusedGuildleveNotice(
    MapRuntimeResult& result,
    MapSession&       session,
    std::uint8_t      kind,
    std::string_view  eventName)
{
    constexpr std::uint8_t kNoticeKickKind = 5;
    if (kind != kNoticeKickKind || eventName != "noticeEvent" || luaRuntime_ == nullptr)
    {
        return true;
    }
    const std::uint32_t        zoneId = ActiveCharacterZoneId(session);
    const MapContentAreaState* area   = FindOwnedGuildleveContentArea(session, zoneId);
    if (area == nullptr)
    {
        return true;
    }
    // One waiter per slot, so a parked watcher is never started twice.
    if (session.backgroundCoroutineWait.has_value())
    {
        ShowWarningFmt("refused guildleve notice left the background waiter parked: sessionId={}", session.sessionId);
        return true;
    }

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    MapLuaRuntimeStatus status =
        luaRuntime_->CallDirectorHook(session, zoneId, zoneName, area->directorActorId, "onNoticeRefused");
    // The apply releases a Director hook's coroutine, so it is withheld and parked here.
    const MapLuaRuntimeStatus watch = status;
    status.eventCoroutineId         = 0;
    if (!ApplyLuaRuntimeStatus(result, session, status))
    {
        if (watch.eventCoroutineId != 0)
        {
            luaRuntime_->ReleaseCoroutine(watch.eventCoroutineId);
        }
        return false;
    }
    MergePendingClientSends(result, session);
    if (watch.eventCoroutineId != 0)
    {
        StoreLuaEventCoroutineWait(session, watch);
        auto& park = session.backgroundCoroutineWait;
        if (park.has_value() && park->coroutineId == watch.eventCoroutineId)
        {
            // Ending whatever event is open now must not end the watcher.
            park->eventOwner = 0;
            park->eventType  = 0;
            park->eventName.clear();
        }
    }
    return true;
}

// INFERRED: a cancel native keeps the client's record until the server ends it, with teardown
// selector 1. A command request also stops a script parked on a time or signal wait, except trade
// and gathering scripts, which clean up after their waits. A script awaiting the client still ends
// its own event. An unmatched request gets no EndEvent because the client matches one by name only.
// xivl-decomp:docs/script/command-admission-records.md#end-request
// xivl-decomp:docs/event/npcsay-window-chain.md#endevent-and-the-client-reply
bool MapRuntime::ApplyEventEndRequest(MapRuntimeResult& result, std::uint32_t sessionId)
{
    constexpr std::uint8_t kEndRequestTeardownSelector = 1;

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const std::uint32_t owner  = ResolveDirectorActorId(*session, session->endRequestOwner);
    const std::string&  name   = session->endRequestName;
    const bool          open   = HasCurrentEvent(*session) && session->currentEventName == name &&
                                 ResolveDirectorActorId(*session, session->currentEventOwner) == owner;
    const auto          parked = [&](const std::optional<MapEventCoroutineWait>& wait)
    {
        return wait.has_value() && wait->eventName == name && ResolveDirectorActorId(*session, wait->eventOwner) == owner;
    };
    // A foreground park awaits a client reply or a kicked EventStart. The others wait server side.
    const bool awaitingClient = parked(session->eventCoroutineWait);
    const bool serverWait     = parked(session->backgroundCoroutineWait) || parked(session->timedCoroutineWait);
    DebugEventsFmt(
        "trace-events action=END_REQUEST type={} owner={} event={} open={} awaitingClient={} serverWait={} sessionId={}",
        session->endRequestType,
        owner,
        name,
        open,
        awaitingClient,
        serverWait,
        sessionId);
    if (!open)
    {
        return true;
    }
    if (awaitingClient && session->eventCoroutineWait->expectedEventStart.has_value())
    {
        ShowInfoFmt("end request left a script parked on a kicked event: owner={} event={} sessionId={}", owner, name, sessionId);
    }
    // The trade script closes the offer only after its poll wait.
    const bool tradeScript = owner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::TradeExecute));
    // A gathering script closes its gathering session only after its waits.
    const bool gatheringScript = IsDolReadyOwner(owner, static_cast<std::uint16_t>(owner));
    if (awaitingClient ||
        (serverWait && (tradeScript || gatheringScript || session->endRequestType != protocol::map::kCommandEndRequestEventType)))
    {
        return true;
    }
    // Timed goes first, or clearing Background would promote it.
    if (parked(session->timedCoroutineWait))
    {
        ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Timed, "end-request");
    }
    if (parked(session->backgroundCoroutineWait))
    {
        ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Background, "end-request");
    }
    if (eventEndBlockedBySave(*session))
    {
        deferLuaFailureClose(*session, session->currentEventOwner, session->currentEventType, session->currentEventName, kEndRequestTeardownSelector);
        return true;
    }

    EventRuntimeResult ended = EndCurrentEvent(sessionId, kEndRequestTeardownSelector);
    if (!ended.Succeeded())
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = ended.characterRepositoryError;
        return false;
    }
    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(ended.clientSends.begin()),
        std::make_move_iterator(ended.clientSends.end()));
    MergePendingClientSends(result, *session);
    DeliverPendingLuaSignals(*session, result);
    return true;
}

bool MapRuntime::ApplyLuaEventStarted(
    MapRuntimeResult& result,
    std::uint32_t     sessionId,
    std::uint32_t     zoneId)
{
    const TimeResumeScope noTimeResume(resumingTimeCoroutineId_, 0);
    if (auto* session = sessions_.GetSession(sessionId); session && session->character &&
                                                         (session->currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemMovePackage)) ||
                                                          session->currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemTransfer)) ||
                                                          session->currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemWaste))))
    {
        const auto input = DecodeLuaParams(session->currentEventLuaParams);
        if (session->currentEventOwner != (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemTransfer)) &&
            input.Succeeded() && !input.arguments.empty() && input.arguments[0].type == MapLuaRuntimeActionArgumentType::ItemRef &&
            (input.arguments[0].itemRefPackageId == kCharacterItemPackageLoot || input.arguments[0].itemRefPackageId == 5U))
        {
            // Loot list rows shift, so a stale reply must not act on whichever item now sits there.
            // xivl-client-structs:manifests/player_command_wire_contract.json (finalizer)
            const auto* listed = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot);
            const auto  slot   = input.arguments[0].itemRefSlot;
            if (!listed || slot >= listed->items.size() ||
                (input.arguments.size() == 10U && input.arguments[9].type == MapLuaRuntimeActionArgumentType::Type9 &&
                 input.arguments[9].type9Item1 != listed->items[slot].serverItemId))
            {
                const auto ended = EndCurrentEvent(sessionId);
                result.clientSends.insert(result.clientSends.end(), ended.clientSends.begin(), ended.clientSends.end());
                return ended.Succeeded();
            }
        }
        // Gift of a normal loot-list item to a party member.
        if (session->currentEventOwner == (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::ItemTransfer)) && input.Succeeded() && !input.arguments.empty() &&
            input.arguments[0].type == MapLuaRuntimeActionArgumentType::ItemRef &&
            (input.arguments[0].itemRefPackageId == kCharacterItemPackageLoot || input.arguments[0].itemRefPackageId == 5U))
        {
            return ApplyLootListTransfer(result, *session, input);
        }
    }
    if (luaRuntime_ == nullptr)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const LuaEventFailureContext failedEvent(*session);
    if (Movement().HandleAirshipEventStart(result, *session) || Movement().HandleFerryEventStart(result, *session))
    {
        return true;
    }

    const bool          isCraftCommand = IsCraftCommandOwner(session->currentEventOwner);
    const std::uint16_t craftCommandId = MaskBattleCommandId(session->currentEventOwner);
    const bool          invalidSynthesisCommand =
        isCraftCommand && craftCommandId == static_cast<std::uint32_t>(bahamut::Command::Craft22001) &&
        (!session->character.has_value() ||
         !HasUsableSynthesisTool(*session->character, luaRuntime_, 0));
    const bool foregroundCraftWait =
        session->eventCoroutineWait.has_value() &&
        IsCraftCommandOwner(session->eventCoroutineWait->eventOwner);
    const bool backgroundCraftWait =
        session->backgroundCoroutineWait.has_value() &&
        IsCraftCommandOwner(session->backgroundCoroutineWait->eventOwner);
    const bool replacesCraftWait = foregroundCraftWait || backgroundCraftWait;
    if (replacesCraftWait)
    {
        // Craft waits own visible modal state and cannot survive a fresh
        // EventStart. Background quest waits retain the existing behavior.
        // An issued local receipt must close first; failure refuses EventStart and keeps reload.
        if (session->synthesisTransaction && session->synthesisTransaction->localCraft)
        {
            if (!Inventory().CloseLocalGuildleveSynthesis(*session))
            {
                DebugEventsFmt(
                    "trace-events action=REJECT reason=local-synthesis-close-failed sessionId={}",
                    sessionId);
                result.error                    = MapRuntimeError::CharacterSaveFailed;
                result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
                return false;
            }
            session->synthesisTransaction->transaction.Cancel();
            session->synthesisTransaction.reset();
        }
        if (foregroundCraftWait)
        {
            ClearLuaEventCoroutineWait(
                *session,
                MapCoroutineWaitSlot::Foreground,
                "craft-replaced");
        }
        if (backgroundCraftWait)
        {
            ClearLuaEventCoroutineWait(
                *session,
                MapCoroutineWaitSlot::Background,
                "craft-replaced");
        }
        // Invalid synthesis uses EndCurrentEvent below for its single modal
        // and music reset after these stale waits have been released.
        if (!invalidSynthesisCommand && session->character.has_value())
        {
            EventRuntimeResult stateReset = ChangePlayerState(sessionId, 0);
            if (stateReset.Succeeded())
            {
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(stateReset.clientSends.begin()),
                    std::make_move_iterator(stateReset.clientSends.end()));
            }
            EventRuntimeResult orbReset = Inventory().SetCraftingOrb(sessionId, 0);
            if (orbReset.Succeeded())
            {
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(orbReset.clientSends.begin()),
                    std::make_move_iterator(orbReset.clientSends.end()));
            }
            EventRuntimeResult musicReset = resetCraftingMusic(*this, *session);
            if (musicReset.Succeeded())
            {
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(musicReset.clientSends.begin()),
                    std::make_move_iterator(musicReset.clientSends.end()));
            }
        }
    }

    constexpr std::uint8_t kServerOrderTalkType   = 51;
    constexpr std::uint8_t kServerOrderEmoteType  = 53;
    constexpr std::uint8_t kServerOrderNoticeType = 55;
    constexpr std::uint8_t kAdmitPendingEvent     = 2;
    // A kicked pushCommand notice with no waiter, such as a lift menu, admits the same way.
    if ((session->currentEventType == kServerOrderTalkType || session->currentEventType == kServerOrderEmoteType ||
         (session->currentEventType == kServerOrderNoticeType && session->currentEventName == "pushCommand")) &&
        IsZoneNpcActorId(session->currentEventOwner, zoneId) &&
        !session->eventCoroutineWait.has_value())
    {
        DebugEventsFmt(
            "trace-events action=ADMIT_PENDING owner={} type={} name={} sessionId={}",
            session->currentEventOwner,
            static_cast<unsigned int>(session->currentEventType),
            session->currentEventName,
            sessionId);
        // Admit the pending client block before its normal talk or emote callback.
        // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
        // xivl-decomp:docs/event/npc-emote-condition-wire.md#admission
        EventRuntimeResult admission = EndCurrentEvent(sessionId, kAdmitPendingEvent);
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(admission.clientSends.begin()),
            std::make_move_iterator(admission.clientSends.end()));
        return true;
    }

    const auto& noticeWait = session->eventCoroutineWait;
    if (session->currentEventType == kServerOrderNoticeType && noticeWait.has_value() &&
        noticeWait->expectedEventStart.has_value())
    {
        const auto& expected = *noticeWait->expectedEventStart;
        if (expected.eventType == 5U &&
            expected.eventOwner == ResolveDirectorActorId(*session, session->currentEventOwner) &&
            expected.eventName == session->currentEventName)
        {
            // A kicked notice can arrive pending behind a command. Admit its
            // client block; only the later normal notice resumes the waiter.
            EventRuntimeResult admission = EndCurrentEvent(sessionId, kAdmitPendingEvent);
            if (!admission.Succeeded())
            {
                result.error = MapRuntimeError::LuaRuntimeFailed;
                return false;
            }
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(admission.clientSends.begin()),
                std::make_move_iterator(admission.clientSends.end()));
            return true;
        }
    }

    if (invalidSynthesisCommand)
    {
        EventRuntimeResult endResult = EndCurrentEvent(sessionId);
        if (!endResult.Succeeded())
        {
            result.error = MapRuntimeError::LuaRuntimeFailed;
            return false;
        }
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(endResult.clientSends.begin()),
            std::make_move_iterator(endResult.clientSends.end()));
        return true;
    }

    if (wasteTargetsEquippedItem(*session, DecodeLuaParams(session->currentEventLuaParams)))
    {
        EventRuntimeResult endResult = EndCurrentEvent(sessionId);
        if (!endResult.Succeeded())
        {
            result.error = MapRuntimeError::LuaRuntimeFailed;
            return false;
        }
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(endResult.clientSends.begin()),
            std::make_move_iterator(endResult.clientSends.end()));
        return true;
    }

    DebugEventsFmt(
        "trace-events action=EVENT_START actor={} owner={} event={} type={} paramsBytes={} sessionId={}",
        session->character.has_value() ? session->character->id : session->sessionId,
        session->currentEventOwner,
        session->currentEventName,
        static_cast<unsigned int>(session->currentEventType),
        session->currentEventLuaParams.size(),
        sessionId);

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    MapLuaRuntimeStatus status;
    const bool          isCommandStaticActor =
        IsCommandStaticActorOwner(session->currentEventOwner);
    const auto& foregroundWait           = session->eventCoroutineWait;
    const bool  resumesKick              = foregroundWait.has_value() &&
                                           foregroundWait->expectedEventStart.has_value() &&
                                           foregroundWait->expectedEventStart->eventOwner ==
                                               ResolveDirectorActorId(*session, session->currentEventOwner) &&
                                           foregroundWait->expectedEventStart->eventType == session->currentEventType &&
                                           foregroundWait->expectedEventStart->eventName == session->currentEventName;
    bool        preservedLiveWait        = false;
    bool        dispatchedFreshEventHook = false;
    {
        // Mirror the dispatch below: a parked wait resumes under its own owner,
        // unless the actor or event check ends the stray start instead.
        const bool parked = foregroundWait.has_value() && (!isCommandStaticActor || resumesKick);
        const bool resumesParked =
            parked &&
            (foregroundWait->actorId == session->sessionId ||
             (session->character.has_value() && foregroundWait->actorId == session->character->id)) &&
            !(foregroundWait->waitKind == MapCoroutineWaitKind::Event &&
              session->currentEventOwner != foregroundWait->eventOwner && !resumesKick);
        if (!parked || resumesParked)
        {
            // A held quest outcome settles before the resolver and snapshot
            // exist, so a CompanyShop row is admitted against the applied
            // company and ranks.
            const CompanyShopDispatch pending = PrepareCompanyShopDispatch(
                result, sessionId, zoneId, resumesParked ? foregroundWait->eventOwner : session->currentEventOwner);
            if (pending == CompanyShopDispatch::Held && !resumesParked)
            {
                // No parked dialog exists to retain, so close the opened event; the hold stays.
                EventRuntimeResult endResult = EndCurrentEvent(sessionId);
                if (!endResult.Succeeded())
                {
                    result.error = MapRuntimeError::LuaRuntimeFailed;
                    return false;
                }
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(endResult.clientSends.begin()),
                    std::make_move_iterator(endResult.clientSends.end()));
                return true;
            }
            if (pending != CompanyShopDispatch::Proceed)
            {
                return true;
            }
            session = sessions_.GetSession(sessionId);
        }
    }
    CraftSessionSnapshot craftDispatch(*session,
                                       isCommandStaticActor || !session->eventCoroutineWait ? session->currentEventOwner : session->eventCoroutineWait->eventOwner,
                                       activeCraftCoroutineId_,
                                       session->eventCoroutineWait && (!isCommandStaticActor || resumesKick) ? session->eventCoroutineWait->coroutineId : 0);
    // Only the foreground slot blocks a fresh event, so a duty parked on a
    // signal or a timer still answers a talk.
    {
        // A fresh game-command hook can run while an unrelated foreground
        // coroutine is retained. Its native callbacks belong to the new
        // command owner, not to the parked coroutine.
        const std::uint32_t batchOwner =
            isCommandStaticActor || !session->eventCoroutineWait.has_value()
                ? session->currentEventOwner
                : session->eventCoroutineWait->eventOwner;
        ArmoireScope armoireScope(luaRuntime_, Inventory().MakeArmoireHandlerForSession(result, *session, batchOwner));
        DebugEventsFmt(
            "trace-events action=FRESH_HOOK_SCOPE currentOwner={} parkedOwner={} commandOwner={} handlerOwner={}",
            session->currentEventOwner,
            session->eventCoroutineWait.has_value()
                ? session->eventCoroutineWait->eventOwner
                : 0,
            isCommandStaticActor,
            batchOwner);
        BazaarPurchaseScope bazaarPurchaseScope(
            luaRuntime_, Inventory().MakeBazaarPurchaseHandlerForSession(*session, batchOwner));
        MateriaConversionScope materiaConversionScope(
            luaRuntime_, Inventory().MakeMateriaConversionHandlerForSession(*session, batchOwner), Inventory().MakeMateriaMeldHandlerForSession(*session, batchOwner));
        ResourceMedicineScope       medicineScope(luaRuntime_, Inventory().MakeResourceMedicineHandlerForSession(*session, batchOwner));
        ChocoboIssuanceScope        chocoboIssuanceScope(luaRuntime_, MakeChocoboIssuanceHandlerForSession(result, *session, batchOwner));
        AirshipScope                airshipScope(luaRuntime_, Movement().MakeAirshipHandlerForSession(result, *session, batchOwner));
        GrandCompanyPromotionScope  grandCompanyPromotionScope(luaRuntime_, MakeGrandCompanyPromotionHandlerForSession(result, *session, batchOwner), MakeGrandCompanySupplyHandlerForSession(result, *session, batchOwner));
        GrandCompanyEnlistmentScope grandCompanyEnlistmentScope(luaRuntime_, MakeGrandCompanyEnlistmentHandlerForSession(result, *session, batchOwner));
        CraftInventoryBatchScope    craftInventoryBatchScope(
            luaRuntime_,
            Inventory().MakeCraftInventoryBatchHandlerForSession(*session, batchOwner),
            Inventory().MakeSynthesisSessionHandlerForSession(*session, batchOwner));
        DolMethodScope dolMethodScope(
            luaRuntime_, Inventory().MakeDolMethodHandlerForSession(*session, batchOwner));
        GuildleveRewardScope guildleveRewardScope(
            luaRuntime_, MakeGuildleveRewardHandlerForSession(result, *session, batchOwner));
        GuildleveInteractionScope guildleveInteractionScope(
            luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, batchOwner));
        if (session->eventCoroutineWait.has_value() && (!isCommandStaticActor || resumesKick))
        {
            const MapEventCoroutineWait wait         = *session->eventCoroutineWait;
            const bool                  actorMatches = wait.actorId == session->sessionId || (session->character.has_value() && wait.actorId == session->character->id);
            if (!actorMatches)
            {
                DebugEventsFmt(
                    "trace-events action=RESUME_EVENT result=miss reason=actor-mismatch actor={} coroutineId={} sessionId={}",
                    wait.actorId,
                    wait.coroutineId,
                    sessionId);
                ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "mismatch");
                return true;
            }

            if (wait.waitKind == MapCoroutineWaitKind::Event &&
                session->currentEventOwner != wait.eventOwner && !resumesKick)
            {
                return EndStrayEventStartUnderPark(result, *session, wait);
            }

            DebugEventsFmt(
                "trace-events action=RESUME_EVENT result=hit coroutineId={} owner={} sessionId={}",
                wait.coroutineId,
                wait.eventOwner,
                sessionId);

            status =
                luaRuntime_->ResumeEventCoroutine(
                    craftDispatch.Dispatch(*session),
                    zoneId,
                    zoneName,
                    wait.coroutineId,
                    {});
            setResumedEventCoroutineProvenance(status);
        }
        else
        {
            preservedLiveWait =
                session->eventCoroutineWait.has_value() && isCommandStaticActor;
            status = luaRuntime_->CallEventStartedHook(craftDispatch.Dispatch(*session), zoneId, zoneName);
            // Completion, not the dispatch kind, gates a Prog advance: a start
            // slice that ran its coroutine to completion may transition (a
            // single-slice pearl read), while a parked start keeps EventStart
            // and stays blocked.
            if (status.Succeeded() && status.eventCoroutineId == 0)
            {
                status.dispatchProvenance = MapLuaDispatchProvenance::CoroutineComplete;
            }
            dispatchedFreshEventHook = true;
        }
    }

    craftDispatch.Finish();
    if (craftDispatch.Active())
    {
        session = sessions_.GetSession(sessionId);
        if (!craftDispatch.Current(session))
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.luaRuntimeStatus = status;
            return true;
        }
    }
    if (!ApplyLuaRuntimeStatus(result, *session, status))
    {
        if (status.eventCoroutineId != 0 && !hasRetainedEventCoroutine(*session, status))
        {
            luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
        }

        if (!preservedLiveWait && !hasRetainedEventCoroutine(*session, status) &&
            session->eventCoroutineWait && session->eventCoroutineWait->coroutineId == failedEvent.foregroundCoroutineId)
        {
            ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "failed-resume");
        }

        if (dispatchedFreshEventHook && IsCraftCommandOwner(failedEvent.owner) && HasCurrentEvent(*session))
        {
            EventRuntimeResult endResult = EndCurrentEvent(sessionId);
            if (endResult.Succeeded())
            {
                result.clientSends.insert(
                    result.clientSends.end(),
                    std::make_move_iterator(endResult.clientSends.begin()),
                    std::make_move_iterator(endResult.clientSends.end()));
            }
        }
        appendLuaEventFailure(*this, result, failedEvent, "onEventStarted");
        return false;
    }

    if (isCommandStaticActor)
    {
        result.luaRuntimeStatus = status;
    }

    if (dispatchedFreshEventHook && !status.executed && HasCurrentEvent(*session))
    {
        EventRuntimeResult endResult = EndCurrentEvent(sessionId);
        if (endResult.Succeeded())
        {
            result.clientSends.insert(
                result.clientSends.end(),
                std::make_move_iterator(endResult.clientSends.begin()),
                std::make_move_iterator(endResult.clientSends.end()));
        }
    }

    if (!session->pendingClientSends.empty())
    {
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(session->pendingClientSends.begin()),
            std::make_move_iterator(session->pendingClientSends.end()));
        session->pendingClientSends.clear();
    }

    if (!preservedLiveWait || status.eventCoroutineId != 0)
    {
        StoreLuaEventCoroutineWait(*session, status);
    }
    // Delivery needs the client event ended, so a stashed signal reaches its
    // waiter here only when this handler ended the event it opened.
    DeliverPendingLuaSignals(*session, result);
    return true;
}

bool MapRuntime::EndStrayEventStartUnderPark(
    MapRuntimeResult&            result,
    MapSession&                  session,
    const MapEventCoroutineWait& wait)
{
    DebugEventsFmt(
        "trace-events action=RESUME_EVENT result=miss reason=owner-mismatch stray={} strayEvent={} parked={} parkedEvent={} coroutineId={} sessionId={}",
        session.currentEventOwner,
        session.currentEventName,
        wait.eventOwner,
        wait.eventName,
        wait.coroutineId,
        session.sessionId);

    // Selector 0 is a no-op for server-order types 50..55, so remove their pending block with 3.
    // xivl-decomp:docs/event/server-order-talk-admission.md#endevent-selector
    const bool                         serverOrderType = session.currentEventType >= 50U && session.currentEventType <= 55U;
    const std::uint8_t                 selector        = serverOrderType ? 3U : 0U;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildEndEventPacket(
            session.sessionId,
            session.currentEventOwner,
            session.currentEventName,
            session.currentEventType,
            0,
            selector);
    if (!packet.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    packet->header.targetId = session.sessionId;
    result.clientSends.push_back(std::move(*packet));

    // The parked scene's EventUpdate must still match the park's event.
    session.currentEventTriggerActor = wait.eventTriggerActor;
    session.currentEventOwner        = wait.eventOwner;
    session.currentEventServerCodes  = wait.eventServerCodes;
    session.currentEventUnknown      = wait.eventUnknown;
    session.currentEventType         = wait.eventType;
    session.currentEventName         = wait.eventName;
    session.currentEventLuaParams    = wait.eventLuaParams;

    if (players_.Contains(session.sessionId))
    {
        PlayerRegistryResult playerResult = players_.UpdatePlayerEventState(session);
        if (!playerResult.Succeeded())
        {
            result.playerRegistryError = playerResult.error;
            result.error               = MapRuntimeError::PlayerRegistryFailed;
            return false;
        }
    }
    return true;
}

MapRuntime::CompanyShopDispatch MapRuntime::PrepareCompanyShopDispatch(
    MapRuntimeResult& result,
    std::uint32_t     sessionId,
    std::uint32_t     zoneId,
    std::uint32_t     eventOwner)
{
    MapSession* session = sessions_.GetSession(sessionId);
    if (luaRuntime_ == nullptr || session == nullptr || !session->character.has_value())
    {
        return CompanyShopDispatch::Proceed;
    }
    const std::uint64_t source = luaRuntime_->CompanyShopActorSource(*session, eventOwner);
    if (source == 0)
    {
        return CompanyShopDispatch::Proceed;
    }

    struct Captured
    {
        std::uint64_t registration      = 0;
        std::uint64_t worldRegistration = 0;
        std::uint32_t characterId       = 0;
        std::uint32_t zoneId            = 0;
        std::uint32_t eventOwner        = 0;
        std::uint8_t  eventType         = 0;
        std::string   eventName;
        std::uint64_t coroutineId = 0;
        std::uint32_t waitOwner   = 0;

        [[nodiscard]] bool operator==(const Captured&) const = default;
    };

    const auto capture = [](const MapSession& live)
    {
        return Captured{
            live.registrationGeneration,
            live.worldRegistrationGeneration,
            live.character.has_value() ? live.character->id : 0,
            live.zoneId,
            live.currentEventOwner,
            live.currentEventType,
            live.currentEventName,
            live.eventCoroutineWait.has_value() ? live.eventCoroutineWait->coroutineId : 0,
            live.eventCoroutineWait.has_value() ? live.eventCoroutineWait->eventOwner : 0
        };
    };

    if (session->questOutcomeReload.has_value())
    {
        const Captured captured = capture(*session);
        // The reload read is a fenced transaction; the session is looked up
        // again and must still be the same interaction over the same source.
        const MapLuaRuntimeStatus status{
            MapLuaRuntimeError::None, MapLuaHookKind::Event, sessionId, captured.characterId, zoneId
        };
        const bool resolved = ResolveQuestOutcomeReload(result, status, *session);
        session             = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value() || capture(*session) != captured ||
            luaRuntime_->CompanyShopActorSource(*session, eventOwner) != source)
        {
            return CompanyShopDispatch::Superseded;
        }
        if (!resolved)
        {
            return CompanyShopDispatch::Held;
        }
    }

    return AirshipInventoryReady(*session) ? CompanyShopDispatch::Proceed : CompanyShopDispatch::Held;
}

bool MapRuntime::ApplyLuaEventUpdate(
    MapRuntimeResult& result,
    std::uint32_t     sessionId,
    std::uint32_t     zoneId)
{
    const TimeResumeScope noTimeResume(resumingTimeCoroutineId_, 0);
    if (luaRuntime_ == nullptr)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    const LuaEventFailureContext failedEvent(*session);
    DebugEventsFmt(
        "trace-events action=EVENT_UPDATE actor={} owner={} event={} type={} paramsBytes={} sessionId={}",
        session->character.has_value() ? session->character->id : session->sessionId,
        session->currentEventOwner,
        session->currentEventName,
        static_cast<unsigned int>(session->currentEventType),
        session->lastEventUpdateLuaParams.size(),
        sessionId);

    if (session->airshipScene && (!session->airshipBooking ||
                                  (session->airshipBooking->state != AirshipFinancialState::Booked && session->airshipBooking->state != AirshipFinancialState::TransferPending)))
    {
        session->airshipScene.reset();
    }
    if (session->airshipScene && session->airshipScene->phase != AirshipSceneReceipt::Phase::Waiting)
    {
        // Only the void return of the scene call (kind 0, one nil param) after both results lands.
        // Any other update keeps the scene event open until the phase deadline.
        auto& receipt = *session->airshipScene;
        if (receipt.phase == AirshipSceneReceipt::Phase::Playing && receipt.sceneIndex == 2 && session->lastEventUpdateKind == 0 &&
            session->currentEventOwner == receipt.attendantActorId && session->currentEventName == receipt.eventName &&
            session->currentEventType == receipt.eventType)
        {
            const auto reply = DecodeLuaParams(session->lastEventUpdateLuaParams);
            if (reply.Succeeded() && reply.arguments.size() == 1 && reply.arguments.front().type == MapLuaRuntimeActionArgumentType::Nil)
            {
                receipt.phase = AirshipSceneReceipt::Phase::Complete;
                auto ended    = EndCurrentEvent(sessionId);
                if (ended.Succeeded())
                {
                    result.clientSends.insert(
                        result.clientSends.end(),
                        std::make_move_iterator(ended.clientSends.begin()),
                        std::make_move_iterator(ended.clientSends.end()));
                    Movement().ContinueAirshipJourney(result, sessionId, CurrentMillisecondsUtc());
                }
            }
        }
        return true;
    }
    if (Movement().HandleFerryEventUpdate(result, *session))
    {
        return true;
    }

    if (!session->eventCoroutineWait.has_value())
    {
        // A background waiter that parked inside this very event owns the
        // update: a fresh onEventUpdate would answer the client while the
        // waiting coroutine still holds the event.
        const std::optional<MapEventCoroutineWait>& ownerPark =
            backgroundParkOwnsCurrentEvent(*session)
                ? session->backgroundCoroutineWait
                : session->timedCoroutineWait;
        if (parkOwnsCurrentEvent(*session, ownerPark))
        {
            DebugEventsFmt(
                "trace-events action=RESUME_EVENT result=miss reason=wait-kind kind={} coroutineId={} sessionId={}",
                CoroutineWaitKindName(ownerPark->waitKind),
                ownerPark->coroutineId,
                sessionId);
            return true;
        }

        DebugEventsFmt("trace-events action=RESUME_EVENT result=miss reason=no-park sessionId={}", sessionId);
        if (!HasCurrentEvent(*session))
        {
            return true;
        }

        MapLuaRuntimeParamDecodeResult decoded;
        if (!session->lastEventUpdateLuaParams.empty())
        {
            decoded = DecodeLuaParams(session->lastEventUpdateLuaParams);
        }
        if (!decoded.Succeeded())
        {
            MapLuaRuntimeStatus status;
            status.error              = MapLuaRuntimeError::HookFailed;
            status.hook               = MapLuaHookKind::Event;
            status.sessionId          = session->sessionId;
            status.characterId        = session->character.has_value() ? session->character->id : 0;
            status.zoneId             = zoneId;
            status.functionName       = "onEventUpdate";
            status.dispatchProvenance = MapLuaDispatchProvenance::EventFinish;
            status.message            = "failed to decode event update Lua params";
            result.luaRuntimeStatus   = std::move(status);
            result.error              = MapRuntimeError::LuaRuntimeFailed;
            AppendCraftFailureCleanup(*this, result, *session);
            appendLuaEventFailure(*this, result, failedEvent, "onEventUpdate");
            return false;
        }

        std::string_view      zoneName;
        const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
        if (zone != nullptr)
        {
            zoneName = zone->zoneName;
        }

        MapLuaRuntimeStatus  status;
        CraftSessionSnapshot craftDispatch(*session, session->currentEventOwner, activeCraftCoroutineId_);
        {
            ArmoireScope           armoireScope(luaRuntime_, Inventory().MakeArmoireHandlerForSession(result, *session, session->currentEventOwner));
            MateriaConversionScope materiaConversionScope(
                luaRuntime_, Inventory().MakeMateriaConversionHandlerForSession(*session, session->currentEventOwner), Inventory().MakeMateriaMeldHandlerForSession(*session, session->currentEventOwner));
            ResourceMedicineScope       medicineScope(luaRuntime_, Inventory().MakeResourceMedicineHandlerForSession(*session, session->currentEventOwner));
            ChocoboIssuanceScope        chocoboIssuanceScope(luaRuntime_, MakeChocoboIssuanceHandlerForSession(result, *session, session->currentEventOwner));
            AirshipScope                airshipScope(luaRuntime_, Movement().MakeAirshipHandlerForSession(result, *session, session->currentEventOwner));
            GrandCompanyPromotionScope  grandCompanyPromotionScope(luaRuntime_, MakeGrandCompanyPromotionHandlerForSession(result, *session, session->currentEventOwner), MakeGrandCompanySupplyHandlerForSession(result, *session, session->currentEventOwner));
            GrandCompanyEnlistmentScope grandCompanyEnlistmentScope(luaRuntime_, MakeGrandCompanyEnlistmentHandlerForSession(result, *session, session->currentEventOwner));
            CraftInventoryBatchScope    craftInventoryBatchScope(
                luaRuntime_,
                Inventory().MakeCraftInventoryBatchHandlerForSession(*session, session->currentEventOwner),
                Inventory().MakeSynthesisSessionHandlerForSession(*session, session->currentEventOwner));
            DolMethodScope dolMethodScope(
                luaRuntime_,
                Inventory().MakeDolMethodHandlerForSession(*session, session->currentEventOwner));
            GuildleveRewardScope guildleveRewardScope(
                luaRuntime_, MakeGuildleveRewardHandlerForSession(result, *session, session->currentEventOwner));
            GuildleveInteractionScope guildleveInteractionScope(
                luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, session->currentEventOwner));
            status = luaRuntime_->CallEventUpdateHook(
                craftDispatch.Dispatch(*session),
                zoneId,
                zoneName,
                decoded.arguments);
        }
        status.dispatchProvenance = MapLuaDispatchProvenance::EventFinish;
        craftDispatch.Finish();
        if (craftDispatch.Active())
        {
            session = sessions_.GetSession(sessionId);
            if (!craftDispatch.Current(session))
            {
                if (status.eventCoroutineId != 0)
                {
                    luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
                }
                result.luaRuntimeStatus = status;
                return true;
            }
        }
        if (!ApplyLuaRuntimeStatus(result, *session, status))
        {
            if (status.eventCoroutineId != 0 && !hasRetainedEventCoroutine(*session, status))
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            AppendCraftFailureCleanup(*this, result, *session);
            appendLuaEventFailure(*this, result, failedEvent, "onEventUpdate");
            return false;
        }

        MergePendingClientSends(result, *session);
        if (status.eventCoroutineId != 0)
        {
            StoreLuaEventCoroutineWait(*session, status);
            return true;
        }
        if (!HasCurrentEvent(*session))
        {
            return true;
        }

        EventRuntimeResult endResult = EndCurrentEvent(sessionId);
        if (!endResult.Succeeded())
        {
            return AppendLuaActionResult(
                result,
                status,
                std::move(endResult),
                "EndEvent");
        }
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(endResult.clientSends.begin()),
            std::make_move_iterator(endResult.clientSends.end()));
        return true;
    }

    if (session->ipcScope.kind == bahamut::ipc::MessageScope::Session && session->eventCoroutineScope != session->ipcScope)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }
    const MapEventCoroutineWait wait = *session->eventCoroutineWait;
    if (wait.waitKind != MapCoroutineWaitKind::Event || wait.expectedEventStart.has_value())
    {
        DebugEventsFmt(
            "trace-events action=RESUME_EVENT result=miss reason=wait-kind kind={} coroutineId={} sessionId={}",
            CoroutineWaitKindName(wait.waitKind),
            wait.coroutineId,
            sessionId);
        return true;
    }

    const bool actorMatches = wait.actorId == session->sessionId || (session->character.has_value() && wait.actorId == session->character->id);
    const bool eventMatches = wait.eventOwner == session->currentEventOwner && wait.eventType == session->currentEventType && wait.eventName == session->currentEventName;
    if (!actorMatches || !eventMatches)
    {
        DebugEventsFmt(
            "trace-events action=RESUME_EVENT result=miss reason=mismatch actorMatch={} eventMatch={} coroutineId={} sessionId={}",
            actorMatches,
            eventMatches,
            wait.coroutineId,
            sessionId);
        ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "mismatch");
        if (!HasCurrentEvent(*session))
        {
            return true;
        }

        return AppendLuaActionResult(
            result,
            MapLuaRuntimeStatus{
                MapLuaRuntimeError::None,
                MapLuaHookKind::Event,
                session->sessionId,
                session->character.has_value() ? session->character->id : 0,
                zoneId },
            EndCurrentEvent(sessionId),
            "EndEvent");
    }

    if (IsZoneNpcActorId(wait.eventOwner, zoneId) &&
        session->lastEventUpdateType != wait.eventType)
    {
        DebugEventsFmt(
            "trace-events action=RESUME_EVENT result=miss reason=event-type incomingType={} expectedType={} coroutineId={} sessionId={}",
            static_cast<unsigned int>(session->lastEventUpdateType),
            static_cast<unsigned int>(wait.eventType),
            wait.coroutineId,
            sessionId);
        return true;
    }

    // The script still resumes and reads a cancel through player:isSceneCancelled().
    if (session->lastEventUpdateKind != 0)
    {
        ShowWarningFmt(
            "event update resumes with a nonzero kind: kind={} owner={} event={} coroutineId={} sessionId={}",
            session->lastEventUpdateKind,
            wait.eventOwner,
            wait.eventName,
            wait.coroutineId,
            sessionId);
    }

    MapLuaRuntimeParamDecodeResult decoded;
    if (!session->lastEventUpdateLuaParams.empty())
    {
        decoded = DecodeLuaParams(session->lastEventUpdateLuaParams);
    }

    if (!decoded.Succeeded())
    {
        ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "decode-failure");
        MapLuaRuntimeStatus status;
        status.error            = MapLuaRuntimeError::HookFailed;
        status.hook             = MapLuaHookKind::Event;
        status.sessionId        = session->sessionId;
        status.characterId      = session->character.has_value() ? session->character->id : 0;
        status.zoneId           = zoneId;
        status.message          = "failed to decode event update Lua params";
        result.luaRuntimeStatus = std::move(status);
        result.error            = MapRuntimeError::LuaRuntimeFailed;
        AppendCraftFailureCleanup(*this, result, *session);
        appendLuaEventFailure(*this, result, failedEvent, "resumeEventCoroutine");
        return false;
    }

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    // A held quest outcome settles before the resolver and snapshot exist, so
    // the returned row is admitted against the applied company and ranks.
    if (PrepareCompanyShopDispatch(result, sessionId, zoneId, wait.eventOwner) != CompanyShopDispatch::Proceed)
    {
        return true;
    }
    session = sessions_.GetSession(sessionId);

    auto retainerBazaar = session->currentSpawnedRetainer && RetainerEventOwnerAdmitted(*session->currentSpawnedRetainer, wait.eventOwner)
                              ? Inventory().MakeBazaarListingHandlerForSession(*session, wait.eventOwner)
                              : MapLuaBazaarPurchaseHandler{};
    // Only the item-list withdrawal shape (22, item, mode, 0, package, 0, count, price, catalog, ...)
    // is intercepted, so a 22 answer to another retainer call reaches Lua unchanged.
    if (retainerBazaar && decoded.arguments.size() >= 9 && decoded.arguments[0].type == MapLuaRuntimeActionArgumentType::Number &&
        decoded.arguments[0].numberValue == 22 && decoded.arguments[1].type == MapLuaRuntimeActionArgumentType::ItemRef)
    {
        MapLuaBazaarPurchaseRequest request;
        request.operation = MapLuaBazaarPurchaseRequest::Operation::Undeal;
        {
            const auto& item       = decoded.arguments[1];
            request.sellerActorId  = item.actorId;
            request.itemRefUnknown = item.itemRefUnknown;
            request.packageId      = item.itemRefPackageId;
            request.slot           = item.itemRefSlot;
        }
        // The Lua Undeal binding accepts player inventories only. Settle
        // the retainer selection here and resume Lua with (22, applied).
        const auto outcome = retainerBazaar(request);
        session            = sessions_.GetSession(sessionId);
        if (!session || !session->eventCoroutineWait || session->eventCoroutineWait->coroutineId != wait.coroutineId ||
            session->currentEventOwner != wait.eventOwner || session->currentEventName != wait.eventName || session->currentEventType != wait.eventType)
        {
            return true;
        }
        decoded.arguments.resize(2);
        decoded.arguments[1]           = {};
        decoded.arguments[1].type      = MapLuaRuntimeActionArgumentType::Boolean;
        decoded.arguments[1].boolValue = outcome.applied;
    }
    MapLuaRuntimeStatus  status;
    CraftSessionSnapshot craftDispatch(*session, wait.eventOwner, activeCraftCoroutineId_, wait.coroutineId);
    {
        BazaarPurchaseScope bazaarListingScope(
            luaRuntime_, std::move(retainerBazaar));
        ArmoireScope           armoireScope(luaRuntime_, Inventory().MakeArmoireHandlerForSession(result, *session, wait.eventOwner));
        MateriaConversionScope materiaConversionScope(
            luaRuntime_, Inventory().MakeMateriaConversionHandlerForSession(*session, wait.eventOwner), Inventory().MakeMateriaMeldHandlerForSession(*session, wait.eventOwner));
        ResourceMedicineScope       medicineScope(luaRuntime_, Inventory().MakeResourceMedicineHandlerForSession(*session, wait.eventOwner));
        ChocoboIssuanceScope        chocoboIssuanceScope(luaRuntime_, MakeChocoboIssuanceHandlerForSession(result, *session, wait.eventOwner));
        AirshipScope                airshipScope(luaRuntime_, Movement().MakeAirshipHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyPromotionScope  grandCompanyPromotionScope(luaRuntime_, MakeGrandCompanyPromotionHandlerForSession(result, *session, wait.eventOwner), MakeGrandCompanySupplyHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyEnlistmentScope grandCompanyEnlistmentScope(luaRuntime_, MakeGrandCompanyEnlistmentHandlerForSession(result, *session, wait.eventOwner));
        CraftInventoryBatchScope    craftInventoryBatchScope(
            luaRuntime_,
            Inventory().MakeCraftInventoryBatchHandlerForSession(*session, wait.eventOwner),
            Inventory().MakeSynthesisSessionHandlerForSession(*session, wait.eventOwner));
        DolMethodScope dolMethodScope(
            luaRuntime_, Inventory().MakeDolMethodHandlerForSession(*session, wait.eventOwner));
        GuildleveRewardScope guildleveRewardScope(
            luaRuntime_, MakeGuildleveRewardHandlerForSession(result, *session, wait.eventOwner));
        GuildleveInteractionScope guildleveInteractionScope(
            luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, wait.eventOwner));
        status = luaRuntime_->ResumeEventCoroutine(
            craftDispatch.Dispatch(*session),
            zoneId,
            zoneName,
            wait.coroutineId,
            decoded.arguments);
    }
    setResumedEventCoroutineProvenance(status);
    DebugEventsFmt(
        "trace-events action=RESUME_EVENT result=hit coroutineId={} owner={} sessionId={}",
        wait.coroutineId,
        wait.eventOwner,
        sessionId);
    craftDispatch.Finish();
    if (craftDispatch.Active())
    {
        session = sessions_.GetSession(sessionId);
        if (!craftDispatch.Current(session))
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.luaRuntimeStatus = status;
            return true;
        }
    }
    if (!ApplyLuaRuntimeStatus(result, *session, status))
    {
        if (status.eventCoroutineId != 0 && !hasRetainedEventCoroutine(*session, status))
        {
            luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
        }

        const bool npcRepair = std::any_of(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                           {
                                               return action.kind == MapLuaRuntimeActionKind::ItemPackageRepairItemNpc;
                                           });
        if (!hasRetainedEventCoroutine(*session, status) &&
            session->eventCoroutineWait && session->eventCoroutineWait->coroutineId == wait.coroutineId &&
            (!npcRepair || session->registrationGeneration == status.sessionGeneration))
        {
            ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "failed-resume");
        }
        AppendCraftFailureCleanup(*this, result, *session);
        appendLuaEventFailure(*this, result, failedEvent, "resumeEventCoroutine");
        return false;
    }

    MergePendingClientSends(result, *session);
    StoreLuaEventCoroutineWait(*session, status);
    DeliverPendingLuaSignals(*session, result);
    return true;
}

void MapRuntime::StashPendingLuaSignal(
    MapSession&      session,
    std::string_view signalName)
{
    for (const std::string& pending : session.pendingLuaSignals)
    {
        if (pending == signalName)
        {
            return;
        }
    }
    session.pendingLuaSignals.emplace_back(signalName);
    DebugEventsFmt(
        "trace-events action=STASH_SIGNAL signal={} sessionId={}",
        signalName,
        session.sessionId);
}

void MapRuntime::DeliverPendingLuaSignals(
    MapSession&       session,
    MapRuntimeResult& result)
{
    // Delivery waits for another party's event to end, so the waiter never
    // resumes into the dialog the player is reading.
    while (!backgroundResumeHeld(session) &&
           session.backgroundCoroutineWait.has_value() &&
           session.backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Signal)
    {
        const MapEventCoroutineWait& wait    = *session.backgroundCoroutineWait;
        auto                         pending = std::find_if(
            session.pendingLuaSignals.begin(),
            session.pendingLuaSignals.end(),
            [&wait](const std::string& signal)
            {
                return signal == wait.signalName ||
                       (!wait.alternateSignalName.empty() &&
                        signal == wait.alternateSignalName);
            });
        if (pending == session.pendingLuaSignals.end())
        {
            return;
        }
        const std::string           deliveredSignal = *pending;
        const std::optional<double> deliveredNumber = wait.pendingSignalNumber;
        session.pendingLuaSignals.erase(pending);
        DebugEventsFmt(
            "trace-events action=DELIVER_SIGNAL signal={} sessionId={}",
            deliveredSignal,
            session.sessionId);
        MapRuntimeResult resumed;
        if (deliveredNumber.has_value())
        {
            MapLuaRuntimeActionArgument resultArgument;
            resultArgument.type        = MapLuaRuntimeActionArgumentType::Number;
            resultArgument.numberValue = *deliveredNumber;
            resumed                    = ResumeLuaSignal(
                session.sessionId,
                deliveredSignal,
                std::span<const MapLuaRuntimeActionArgument>(&resultArgument, 1));
        }
        else
        {
            resumed = ResumeLuaSignal(session.sessionId, deliveredSignal);
        }
        AppendMapScopedBackendSends(result, resumed);
        result.scopedTerminalTradeCancels.insert(result.scopedTerminalTradeCancels.end(), resumed.scopedTerminalTradeCancels.begin(), resumed.scopedTerminalTradeCancels.end());
        for (protocol::SubPacket& packet : resumed.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
}

MapRuntimeResult MapRuntime::ResumeLuaSignal(
    std::uint32_t    sessionId,
    std::string_view signalName)
{
    return ResumeLuaSignal(sessionId, signalName, {});
}

MapRuntimeResult MapRuntime::ResumeLuaSignal(
    std::uint32_t                                sessionId,
    std::string_view                             signalName,
    std::span<const MapLuaRuntimeActionArgument> resumeArguments)
{
    const TimeResumeScope noTimeResume(resumingTimeCoroutineId_, 0);
    MapRuntimeResult      result;
    result.scope = CaptureMapSessionScope(sessions_, sessionId);
    if (luaRuntime_ == nullptr)
    {
        return result;
    }

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return result;
    }

    if (signalName == "battleComplete" || signalName == "guildleveTimeout")
    {
        const auto area = std::find_if(session->contentAreas.begin(), session->contentAreas.end(), [session](const auto& candidate)
                                       {
                                           return !candidate.isFinished && candidate.guildleveId != 0 &&
                                                  session->character && CharacterInContentScope(*session, candidate);
                                       });
        if (area != session->contentAreas.end())
        {
            const auto* entry    = FindRegionalGuildleve(*session, area->guildleveId);
            const auto* owner    = FindGuildleveDirector(*session, area->guildleveDirectorActorId);
            const auto  expected = signalName == "battleComplete" ? CharacterRegionalGuildleve::AttemptState::Completed : CharacterRegionalGuildleve::AttemptState::Failed;
            if (!entry || !owner || entry->attemptCount != area->guildleveAttemptCount ||
                owner->guildleve->attemptCount != entry->attemptCount || owner->guildleve->pendingTerminalJournal ||
                entry->state != expected)
            {
                return result;
            }
        }
    }

    if (!session->backgroundCoroutineWait.has_value())
    {
        DebugEventsFmt(
            "trace-events action=RESUME_SIGNAL result=miss reason=no-park signal={} sessionId={}",
            signalName,
            sessionId);
        // Nothing is parked to consume the signal, so it is dropped rather
        // than held for whichever coroutine parks next.
        return result;
    }

    if (session->ipcScope.kind == bahamut::ipc::MessageScope::Session && session->backgroundCoroutineScope != session->ipcScope)
    {
        return result;
    }
    const MapEventCoroutineWait  wait = *session->backgroundCoroutineWait;
    const LuaEventFailureContext failedEvent(*session);
    const bool                   ownsClientEvent = backgroundParkOwnsCurrentEvent(*session);
    const bool                   signalMatches =
        wait.signalName == signalName ||
        (!wait.alternateSignalName.empty() && wait.alternateSignalName == signalName);
    if (wait.waitKind != MapCoroutineWaitKind::Signal || !signalMatches)
    {
        DebugEventsFmt(
            "trace-events action=RESUME_SIGNAL result=miss reason=mismatch signal={} parkedSignal={} alternateSignal={} kind={} coroutineId={} sessionId={}",
            signalName,
            wait.signalName,
            wait.alternateSignalName,
            CoroutineWaitKindName(wait.waitKind),
            wait.coroutineId,
            sessionId);
        StashPendingLuaSignal(*session, signalName);
        return result;
    }

    // The waiter's resume delegates or kicks an event of its own, which the
    // client would drop while another event is open.
    if (backgroundResumeHeld(*session))
    {
        DebugEventsFmt(
            "trace-events action=RESUME_SIGNAL result=miss reason=foreground-event signal={} coroutineId={} sessionId={}",
            signalName,
            wait.coroutineId,
            sessionId);
        const bool alreadyPending = std::find(
                                        session->pendingLuaSignals.begin(),
                                        session->pendingLuaSignals.end(),
                                        signalName) != session->pendingLuaSignals.end();
        StashPendingLuaSignal(*session, signalName);
        if (!alreadyPending && resumeArguments.size() == 1 &&
            resumeArguments.front().type == MapLuaRuntimeActionArgumentType::Number)
        {
            session->backgroundCoroutineWait->pendingSignalNumber =
                resumeArguments.front().numberValue;
        }
        return result;
    }

    DebugEventsFmt(
        "trace-events action=RESUME_SIGNAL result=hit signal={} coroutineId={} owner={} sessionId={}",
        signalName,
        wait.coroutineId,
        wait.eventOwner,
        sessionId);

    std::uint32_t zoneId = session->zoneId;
    if (session->character.has_value())
    {
        zoneId = session->character->currentZoneId;
    }

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    MapLuaRuntimeActionArgument signalArgument;
    signalArgument.type        = MapLuaRuntimeActionArgumentType::String;
    signalArgument.stringValue = std::string(signalName);
    const std::span<const MapLuaRuntimeActionArgument> deliveredArguments =
        resumeArguments.empty()
            ? std::span<const MapLuaRuntimeActionArgument>(&signalArgument, 1)
            : resumeArguments;

    MapLuaRuntimeStatus  status;
    CraftSessionSnapshot craftDispatch(*session, wait.eventOwner, activeCraftCoroutineId_, wait.coroutineId);
    {
        MateriaConversionScope materiaConversionScope(
            luaRuntime_, Inventory().MakeMateriaConversionHandlerForSession(*session, wait.eventOwner), Inventory().MakeMateriaMeldHandlerForSession(*session, wait.eventOwner));
        ResourceMedicineScope       medicineScope(luaRuntime_, Inventory().MakeResourceMedicineHandlerForSession(*session, wait.eventOwner));
        ChocoboIssuanceScope        chocoboIssuanceScope(luaRuntime_, MakeChocoboIssuanceHandlerForSession(result, *session, wait.eventOwner));
        AirshipScope                airshipScope(luaRuntime_, Movement().MakeAirshipHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyPromotionScope  grandCompanyPromotionScope(luaRuntime_, MakeGrandCompanyPromotionHandlerForSession(result, *session, wait.eventOwner), MakeGrandCompanySupplyHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyEnlistmentScope grandCompanyEnlistmentScope(luaRuntime_, MakeGrandCompanyEnlistmentHandlerForSession(result, *session, wait.eventOwner));
        CraftInventoryBatchScope    craftInventoryBatchScope(
            luaRuntime_,
            Inventory().MakeCraftInventoryBatchHandlerForSession(*session, wait.eventOwner),
            Inventory().MakeSynthesisSessionHandlerForSession(*session, wait.eventOwner));
        DolMethodScope dolMethodScope(
            luaRuntime_, Inventory().MakeDolMethodHandlerForSession(*session, wait.eventOwner));
        GuildleveRewardScope guildleveRewardScope(
            luaRuntime_, MakeGuildleveRewardHandlerForSession(result, *session, wait.eventOwner));
        GuildleveInteractionScope guildleveInteractionScope(
            luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, wait.eventOwner));
        status = luaRuntime_->ResumeEventCoroutine(
            craftDispatch.Dispatch(*session),
            zoneId,
            zoneName,
            wait.coroutineId,
            deliveredArguments);
    }
    setResumedEventCoroutineProvenance(status);
    craftDispatch.Finish();
    if (craftDispatch.Active())
    {
        session = sessions_.GetSession(sessionId);
        if (!craftDispatch.Current(session))
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.luaRuntimeStatus = status;
            return result;
        }
    }
    if (result.scope.kind == bahamut::ipc::MessageScope::Session)
    {
        session = sessions_.GetSession(sessionId);
        if (!session || session->ipcScope != result.scope)
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.error = MapRuntimeError::MissingSession;
            return result;
        }
    }
    if (!ApplyLuaRuntimeStatus(result, *session, status))
    {
        if (status.eventCoroutineId != 0 && !hasRetainedEventCoroutine(*session, status))
        {
            luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
        }

        if (!hasRetainedEventCoroutine(*session, status) &&
            session->backgroundCoroutineWait && session->backgroundCoroutineWait->coroutineId == wait.coroutineId)
        {
            ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Background, "failed-resume");
        }
        AppendCraftFailureCleanup(*this, result, *session);
        if (ownsClientEvent)
        {
            appendLuaEventFailure(*this, result, failedEvent, "resumeEventCoroutine");
        }
        return result;
    }

    if (result.scope.kind == bahamut::ipc::MessageScope::Session)
    {
        session = sessions_.GetSession(sessionId);
        if (!session || session->ipcScope != result.scope)
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.error = MapRuntimeError::MissingSession;
            return result;
        }
    }
    MergePendingClientSends(result, *session);
    StoreLuaEventCoroutineWait(*session, status);
    ClearCompletedBackgroundPark(*session, wait.coroutineId, status);
    DeliverPendingLuaSignals(*session, result);
    return result;
}

MapRuntimeResult MapRuntime::ResumeLuaTime(
    std::uint32_t                       sessionId,
    double                              elapsedSeconds,
    std::optional<MapCoroutineWaitSlot> onlySlot)
{
    MapRuntimeResult result;
    result.scope = CaptureMapSessionScope(sessions_, sessionId);
    if (luaRuntime_ == nullptr)
    {
        return result;
    }

    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return result;
    }

    if (!session->backgroundCoroutineWait.has_value() && !session->timedCoroutineWait.has_value())
    {
        DebugEventsFmt(
            "trace-events action=RESUME_TIME result=miss reason=no-park elapsedSeconds={} sessionId={}",
            elapsedSeconds,
            sessionId);
        return result;
    }

    // The timed slot answers first; the background slot holds a time wait only
    // when no signal waiter displaced it.
    const auto isDueTimeWait = [elapsedSeconds](const std::optional<MapEventCoroutineWait>& park)
    {
        return park.has_value() && park->waitKind == MapCoroutineWaitKind::Time &&
               elapsedSeconds >= park->waitSeconds;
    };
    const bool useBackground =
        !session->timedCoroutineWait.has_value() ||
        (!isDueTimeWait(session->timedCoroutineWait) && isDueTimeWait(session->backgroundCoroutineWait));
    const MapCoroutineWaitSlot waitSlot =
        onlySlot.has_value() ? *onlySlot
                             : (useBackground ? MapCoroutineWaitSlot::Background : MapCoroutineWaitSlot::Timed);
    const std::optional<MapEventCoroutineWait>& parkedWait =
        waitSlot == MapCoroutineWaitSlot::Timed ? session->timedCoroutineWait : session->backgroundCoroutineWait;
    const auto& parkedScope =
        waitSlot == MapCoroutineWaitSlot::Timed ? session->timedCoroutineScope : session->backgroundCoroutineScope;
    if (!parkedWait.has_value())
    {
        return result;
    }
    if (session->ipcScope.kind == bahamut::ipc::MessageScope::Session && parkedScope != session->ipcScope)
    {
        return result;
    }
    const MapEventCoroutineWait  wait = *parkedWait;
    const LuaEventFailureContext failedEvent(*session);
    const bool                   ownsClientEvent = parkOwnsCurrentEvent(*session, parkedWait);
    if (wait.waitKind != MapCoroutineWaitKind::Time || elapsedSeconds < wait.waitSeconds)
    {
        DebugEventsFmt(
            "trace-events action=RESUME_TIME result=miss reason={} kind={} elapsedSeconds={} waitSeconds={} coroutineId={} sessionId={}",
            wait.waitKind == MapCoroutineWaitKind::Time ? "not-ready" : "wait-kind",
            CoroutineWaitKindName(wait.waitKind),
            elapsedSeconds,
            wait.waitSeconds,
            wait.coroutineId,
            sessionId);
        return result;
    }

    DebugEventsFmt(
        "trace-events action=RESUME_TIME result=hit elapsedSeconds={} waitSeconds={} coroutineId={} owner={} sessionId={}",
        elapsedSeconds,
        wait.waitSeconds,
        wait.coroutineId,
        wait.eventOwner,
        sessionId);

    // A paced Guildleve start cannot resume from another zone, and no field opens from a
    // private area. The attempt stays accepted and its Director ends, so it can start again.
    if (const MapDirectorState* paced = wait.pacedGuildleveDirectorActorId != 0
                                            ? FindGuildleveDirector(*session, wait.pacedGuildleveDirectorActorId)
                                            : nullptr;
        paced != nullptr && paced->guildleve->startTime == 0 && session->character &&
        (session->character->currentZoneId != paced->zoneId || session->character->currentPrivateArea))
    {
        MapLuaRuntimeStatus left;
        left.sessionId   = sessionId;
        left.characterId = session->character->id;
        left.zoneId      = session->character->currentZoneId;
        MapLuaRuntimeAction end;
        end.actorId = wait.pacedGuildleveDirectorActorId;
        ClearLuaEventCoroutineWait(*session, waitSlot, "guildleve-left");
        static_cast<void>(ApplyLuaDirectorEnd(result, left, end));
        MergePendingClientSends(result, *session);
        return result;
    }

    const TimeResumeScope timeResume(resumingTimeCoroutineId_, wait.coroutineId);

    std::uint32_t zoneId = session->zoneId;
    if (session->character.has_value())
    {
        zoneId = session->character->currentZoneId;
    }

    std::string_view      zoneName;
    const ZoneDefinition* zone = zoneRegistry_.GetZone(zoneId);
    if (zone != nullptr)
    {
        zoneName = zone->zoneName;
    }

    MapLuaRuntimeStatus  status;
    CraftSessionSnapshot craftDispatch(*session, wait.eventOwner, activeCraftCoroutineId_, wait.coroutineId);
    {
        MateriaConversionScope materiaConversionScope(
            luaRuntime_, Inventory().MakeMateriaConversionHandlerForSession(*session, wait.eventOwner), Inventory().MakeMateriaMeldHandlerForSession(*session, wait.eventOwner));
        ResourceMedicineScope       medicineScope(luaRuntime_, Inventory().MakeResourceMedicineHandlerForSession(*session, wait.eventOwner));
        ChocoboIssuanceScope        chocoboIssuanceScope(luaRuntime_, MakeChocoboIssuanceHandlerForSession(result, *session, wait.eventOwner));
        AirshipScope                airshipScope(luaRuntime_, Movement().MakeAirshipHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyPromotionScope  grandCompanyPromotionScope(luaRuntime_, MakeGrandCompanyPromotionHandlerForSession(result, *session, wait.eventOwner), MakeGrandCompanySupplyHandlerForSession(result, *session, wait.eventOwner));
        GrandCompanyEnlistmentScope grandCompanyEnlistmentScope(luaRuntime_, MakeGrandCompanyEnlistmentHandlerForSession(result, *session, wait.eventOwner));
        CraftInventoryBatchScope    craftInventoryBatchScope(
            luaRuntime_,
            Inventory().MakeCraftInventoryBatchHandlerForSession(*session, wait.eventOwner),
            Inventory().MakeSynthesisSessionHandlerForSession(*session, wait.eventOwner));
        DolMethodScope dolMethodScope(
            luaRuntime_, Inventory().MakeDolMethodHandlerForSession(*session, wait.eventOwner));
        GuildleveRewardScope guildleveRewardScope(
            luaRuntime_, MakeGuildleveRewardHandlerForSession(result, *session, wait.eventOwner));
        GuildleveInteractionScope guildleveInteractionScope(
            luaRuntime_, MakeGuildleveInteractionHandlerForSession(result, *session, wait.eventOwner));
        status = luaRuntime_->ResumeEventCoroutine(
            craftDispatch.Dispatch(*session),
            zoneId,
            zoneName,
            wait.coroutineId,
            {});
    }
    setResumedEventCoroutineProvenance(status);
    craftDispatch.Finish();
    if (craftDispatch.Active())
    {
        session = sessions_.GetSession(sessionId);
        if (!craftDispatch.Current(session))
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.luaRuntimeStatus = status;
            return result;
        }
    }
    if (result.scope.kind == bahamut::ipc::MessageScope::Session)
    {
        session = sessions_.GetSession(sessionId);
        if (!session || session->ipcScope != result.scope)
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.error = MapRuntimeError::MissingSession;
            return result;
        }
    }
    if (!ApplyLuaRuntimeStatus(result, *session, status))
    {
        if (status.eventCoroutineId != 0 && !hasRetainedEventCoroutine(*session, status))
        {
            luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
        }

        const std::optional<MapEventCoroutineWait>& failedPark = waitSlotPark(*session, waitSlot);
        if (!hasRetainedEventCoroutine(*session, status) &&
            failedPark && failedPark->coroutineId == wait.coroutineId)
        {
            ClearLuaEventCoroutineWait(*session, waitSlot, "failed-resume");
        }
        AppendCraftFailureCleanup(*this, result, *session);
        if (ownsClientEvent)
        {
            appendLuaEventFailure(*this, result, failedEvent, "resumeEventCoroutine");
        }
        return result;
    }

    if (result.scope.kind == bahamut::ipc::MessageScope::Session)
    {
        session = sessions_.GetSession(sessionId);
        if (!session || session->ipcScope != result.scope)
        {
            if (status.eventCoroutineId != 0)
            {
                luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
            }
            result.error = MapRuntimeError::MissingSession;
            return result;
        }
    }
    MergePendingClientSends(result, *session);
    StoreLuaEventCoroutineWait(*session, status);
    ClearCompletedBackgroundPark(*session, wait.coroutineId, status);
    DeliverPendingLuaSignals(*session, result);
    return result;
}

void MapRuntime::ClearCompletedBackgroundPark(
    MapSession&                session,
    const std::uint64_t        resumedCoroutineId,
    const MapLuaRuntimeStatus& status)
{
    // A background waiter that ran to completion leaves no park behind. Only a
    // re-yield re-stores one, so without this the finished coroutine would
    // answer the next matching signal or tick. The timed slot clears first so
    // the background clear cannot promote the park that just finished.
    if (status.eventCoroutineId != 0)
    {
        return;
    }

    if (session.timedCoroutineWait.has_value() &&
        session.timedCoroutineWait->coroutineId == resumedCoroutineId)
    {
        ClearLuaEventCoroutineWait(
            session,
            MapCoroutineWaitSlot::Timed,
            "resume-complete",
            false);
    }
    if (session.backgroundCoroutineWait.has_value() &&
        session.backgroundCoroutineWait->coroutineId == resumedCoroutineId)
    {
        ClearLuaEventCoroutineWait(
            session,
            MapCoroutineWaitSlot::Background,
            "resume-complete",
            false);
    }
}

void MapRuntime::TickEventCoroutines(const std::uint64_t nowMillis)
{
    // Match the one-second inventory reload cadence instead of the event poll.
    // A backward clock step must not stall journey deadlines and refunds.
    const bool tickAirship = nowMillis >= nextAirshipJourneyTickMillis_ || nextAirshipJourneyTickMillis_ - nowMillis > 1000;
    if (tickAirship)
    {
        nextAirshipJourneyTickMillis_ = nowMillis + 1000;
    }
    Movement().TickApproachDoors(static_cast<std::int64_t>(nowMillis));
    std::vector<std::uint32_t> recovering;
    for (const auto& [characterId, reload] : Inventory().synthesisReloads_)
    {
        static_cast<void>(reload);
        recovering.push_back(characterId);
    }
    for (const auto characterId : recovering)
    {
        static_cast<void>(Inventory().RecoverSynthesis(characterId));
    }
    for (std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr)
        {
            continue;
        }

        if (session->pendingLuaFailureClose && !eventEndBlockedBySave(*session))
        {
            const auto pending = std::move(*session->pendingLuaFailureClose);
            session->pendingLuaFailureClose.reset();
            if (HasCurrentEvent(*session) && session->currentEventOwner == pending.owner &&
                session->currentEventType == pending.type && session->currentEventName == pending.name)
            {
                EventRuntimeResult ended = EndCurrentEvent(sessionId, pending.teardownSelector);
                if (ended.Succeeded())
                {
                    MirrorPeerVisibleSends(sessionId, ended.clientSends);
                    // Node removal packets queued by the close follow the EndEvent, as in the immediate close.
                    ended.clientSends.insert(
                        ended.clientSends.end(),
                        std::make_move_iterator(session->pendingClientSends.begin()),
                        std::make_move_iterator(session->pendingClientSends.end()));
                    session->pendingClientSends.clear();
                    AppendPendingSessionSends(sessionId, std::move(ended.clientSends));
                }
                else
                {
                    ShowWarningFmt("Lua event deferred cleanup failed: sessionId={} reason={}", sessionId, ToString(ended.error));
                }
            }
        }

        if (tickAirship)
        {
            Movement().TickAirshipJourney(sessionId, CurrentMillisecondsUtc());
            Movement().TickFerryVoyage(sessionId, static_cast<std::int64_t>(CurrentMillisecondsUtc()));
        }
        session = sessions_.GetSession(sessionId);
        if (!session)
        {
            continue;
        }
        CheckZoneInStall(*session, nowMillis);

        std::vector<std::uint32_t> terminalRetries;
        for (const auto& director : session->directors)
        {
            if (director.isOwned && director.guildleve && director.guildleve->pendingTerminalJournal &&
                nowMillis >= director.guildleve->terminalRetryAtMillis)
            {
                terminalRetries.push_back(director.actorId);
            }
        }
        for (const auto actorId : terminalRetries)
        {
            auto* director = FindGuildleveDirector(*session, actorId);
            if (director == nullptr || !session->character)
            {
                continue;
            }
            MapLuaRuntimeStatus status;
            status.sessionId   = sessionId;
            status.characterId = session->character->id;
            status.zoneId      = session->zoneId;
            MapRuntimeResult terminal;
            terminal.scope = session->ipcScope;
            if (SaveGuildleveTerminal(terminal, status, *session, *director))
            {
                if (director != nullptr && director->guildleve->endRequested)
                {
                    MapLuaRuntimeAction end;
                    end.actorId = actorId;
                    static_cast<void>(ApplyLuaDirectorEnd(terminal, status, end));
                }
            }
            if (!terminal.clientSends.empty())
            {
                AppendPendingSessionSends(sessionId, std::move(terminal.clientSends), terminal.scope);
            }
            if (!terminal.backendSends.empty() || !terminal.scopedBackendSends.empty())
            {
                QueuePendingBackendSends(sessionId, terminal);
            }
            QueueZoneInSendsForSession(terminal, sessionId);
        }

        // The timed slot ticks on its own clock, so a signal waiter parked
        // beside it neither blocks nor delays its resume. One resume per
        // session per tick; the background slot is served on the next one.
        if (session->timedCoroutineWait.has_value() &&
            !parkResumeHeld(*session, session->timedCoroutineWait))
        {
            const std::optional<double> due =
                timeWaitElapsedIfDue(*session->timedCoroutineWait, nowMillis);
            if (due.has_value())
            {
                MapRuntimeResult resumed = ResumeLuaTime(sessionId, *due, MapCoroutineWaitSlot::Timed);
                if (!resumed.clientSends.empty())
                {
                    MirrorPeerVisibleSends(sessionId, resumed.clientSends);
                    AppendPendingSessionSends(sessionId, std::move(resumed.clientSends), resumed.scope);
                }
                if (!resumed.backendSends.empty() || !resumed.scopedBackendSends.empty())
                {
                    QueuePendingBackendSends(sessionId, resumed);
                }
                QueueZoneInSendsForSession(resumed, sessionId);
                continue;
            }
        }

        if (!session->backgroundCoroutineWait.has_value())
        {
            continue;
        }

        // Another party's open client event defers the background slot. A
        // timer already running fires on the next tick after the dialog ends,
        // and one parked under a dialog starts counting then.
        if (backgroundResumeHeld(*session))
        {
            continue;
        }

        MapEventCoroutineWait& wait = *session->backgroundCoroutineWait;
        if (wait.waitKind == MapCoroutineWaitKind::Signal &&
            !session->pendingLuaSignals.empty())
        {
            MapRuntimeResult delivered;
            delivered.scope = session->ipcScope;
            DeliverPendingLuaSignals(*session, delivered);
            QueuePendingBackendSends(sessionId, delivered);
            if (!delivered.clientSends.empty())
            {
                MirrorPeerVisibleSends(sessionId, delivered.clientSends);
                AppendPendingSessionSends(sessionId, std::move(delivered.clientSends), delivered.scope);
            }
            QueueZoneInSendsForSession(delivered, sessionId);
            continue;
        }
        if (wait.waitKind != MapCoroutineWaitKind::Time)
        {
            continue;
        }

        const std::optional<double> elapsedSeconds = timeWaitElapsedIfDue(wait, nowMillis);
        if (!elapsedSeconds.has_value())
        {
            continue;
        }

        MapRuntimeResult resumed = ResumeLuaTime(sessionId, *elapsedSeconds, MapCoroutineWaitSlot::Background);
        if (!resumed.clientSends.empty())
        {
            MirrorPeerVisibleSends(sessionId, resumed.clientSends);
            AppendPendingSessionSends(sessionId, std::move(resumed.clientSends), resumed.scope);
        }
        if (!resumed.backendSends.empty() || !resumed.scopedBackendSends.empty())
        {
            QueuePendingBackendSends(sessionId, resumed);
        }
        // A parked coroutine that resumes into a warp has the same stranded
        // zone-in burst as a content beat.
        QueueZoneInSendsForSession(resumed, sessionId);
    }
}

void MapRuntime::StoreLuaEventCoroutineWait(
    MapSession&                session,
    const MapLuaRuntimeStatus& status)
{
    if (status.eventCoroutineId == 0)
    {
        ClearLuaEventCoroutineWait(
            session,
            MapCoroutineWaitSlot::Foreground,
            "status-complete",
            false);
        return;
    }

    // A coroutine that resumed from the timed slot is re-placed from scratch
    // below, so the slot is vacated first. Its identity survives in this copy.
    std::optional<MapEventCoroutineWait> timedResumed;
    if (session.timedCoroutineWait.has_value() &&
        session.timedCoroutineWait->coroutineId == status.eventCoroutineId)
    {
        timedResumed = std::move(session.timedCoroutineWait);
        session.timedCoroutineWait.reset();
        session.timedCoroutineScope.reset();
    }
    const MapEventCoroutineWait* resumedWait = nullptr;
    if (!HasCurrentEvent(session))
    {
        if (session.backgroundCoroutineWait.has_value() &&
            session.backgroundCoroutineWait->coroutineId == status.eventCoroutineId)
        {
            resumedWait = &*session.backgroundCoroutineWait;
        }
        else if (timedResumed.has_value())
        {
            resumedWait = &*timedResumed;
        }
    }
    MapEventCoroutineWait wait;
    wait.coroutineId = status.eventCoroutineId;
    wait.actorId     = status.eventCoroutineActorId;
    wait.eventOwner  = resumedWait != nullptr ? resumedWait->eventOwner : session.currentEventOwner;
    wait.eventType   = resumedWait != nullptr ? resumedWait->eventType : session.currentEventType;
    wait.eventName   = resumedWait != nullptr ? resumedWait->eventName : session.currentEventName;
    wait.waitKind =
        status.eventCoroutineWaitKind.value_or(MapCoroutineWaitKind::Event);
    wait.signalName          = status.eventCoroutineSignalName;
    wait.alternateSignalName = status.eventCoroutineAlternateSignalName;
    wait.waitSeconds         = status.eventCoroutineWaitSeconds;
    wait.eventTriggerActor   = resumedWait != nullptr
                                   ? resumedWait->eventTriggerActor
                                   : session.currentEventTriggerActor;
    wait.eventServerCodes    = resumedWait != nullptr
                                   ? resumedWait->eventServerCodes
                                   : session.currentEventServerCodes;
    wait.eventUnknown        = resumedWait != nullptr ? resumedWait->eventUnknown : session.currentEventUnknown;
    wait.eventLuaParams      = resumedWait != nullptr ? resumedWait->eventLuaParams : session.currentEventLuaParams;
    wait.contentInstanceId   = session.character.has_value() ? session.character->currentContentInstanceId : 0;

    if (wait.waitKind == MapCoroutineWaitKind::Event)
    {
        for (auto action = status.runtimeActions.rbegin(); action != status.runtimeActions.rend(); ++action)
        {
            if (action->kind == MapLuaRuntimeActionKind::RunEventFunction)
            {
                break;
            }
            if (action->kind == MapLuaRuntimeActionKind::KickEvent ||
                action->kind == MapLuaRuntimeActionKind::KickCommandEvent)
            {
                wait.expectedEventStart = MapEventCoroutineWait::EventStart{
                    ResolveDirectorActorId(session, action->actorId),
                    action->kind == MapLuaRuntimeActionKind::KickCommandEvent
                        ? std::uint8_t{ 0 }
                        : action->eventType,
                    action->eventName
                };
                break;
            }
        }
    }

    // The wait kind picks the slot: only a client-event wait blocks the next
    // client event, so signal and time waits park in the background.
    MapCoroutineWaitSlot slot =
        wait.waitKind == MapCoroutineWaitKind::Event
            ? MapCoroutineWaitSlot::Foreground
            : MapCoroutineWaitSlot::Background;
    if (resumedWait != nullptr && slot == MapCoroutineWaitSlot::Foreground)
    {
        // A signal waiter can re-arm as an Event wait after an unrelated
        // foreground event ended. Restore its identity for the next
        // EventUpdate, while the no-current-event guard prevents takeover.
        session.currentEventOwner        = wait.eventOwner;
        session.currentEventType         = wait.eventType;
        session.currentEventName         = wait.eventName;
        session.currentEventTriggerActor = wait.eventTriggerActor;
        session.currentEventServerCodes  = wait.eventServerCodes;
        session.currentEventUnknown      = wait.eventUnknown;

        if (players_.Contains(session.sessionId))
        {
            const PlayerRegistryResult playerResult = players_.UpdatePlayerEventState(session);
            if (!playerResult.Succeeded())
            {
                ShowWarningFmt(
                    "background event projection failed: error={} sessionId={}",
                    static_cast<int>(playerResult.error),
                    session.sessionId);
            }
        }
    }
    // A time wait does not need the signal waiter's slot: a command pacing
    // itself with wait(...) during a duty parks beside the duty's waiter. Craft
    // parks keep the single-slot rule their reload code assumes.
    if (slot == MapCoroutineWaitSlot::Background &&
        wait.waitKind == MapCoroutineWaitKind::Time &&
        !IsCraftCommandOwner(wait.eventOwner) &&
        session.backgroundCoroutineWait.has_value() &&
        session.backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Signal &&
        session.backgroundCoroutineWait->coroutineId != wait.coroutineId)
    {
        slot = MapCoroutineWaitSlot::Timed;
    }
    // One waiter per slot, and the waiter already parked wins: a silent
    // overwrite would leak its coroutine and its duty would never resume. The
    // refused coroutine's client event ends with it.
    const std::optional<MapEventCoroutineWait>& occupant =
        slot == MapCoroutineWaitSlot::Timed ? session.timedCoroutineWait : session.backgroundCoroutineWait;
    if (slot != MapCoroutineWaitSlot::Foreground &&
        occupant.has_value() &&
        occupant->coroutineId != wait.coroutineId)
    {
        ShowWarningFmt(
            "background park refused: reason=background-slot-occupied parkedCoroutineId={} refusedCoroutineId={} sessionId={}",
            occupant->coroutineId,
            wait.coroutineId,
            session.sessionId);
        if (luaRuntime_ != nullptr)
        {
            luaRuntime_->ReleaseCoroutine(wait.coroutineId);
        }
        if (HasCurrentEvent(session))
        {
            EventRuntimeResult endResult = EndCurrentEvent(session.sessionId);
            if (endResult.Succeeded() && !endResult.clientSends.empty())
            {
                MirrorPeerVisibleSends(session.sessionId, endResult.clientSends);
                AppendPendingSessionSends(
                    session.sessionId,
                    std::move(endResult.clientSends));
            }
        }
        return;
    }

    // The resumed coroutine is moving from its background signal park into
    // the foreground event slot. Clear only that same park after copying its
    // identity and payload; another coroutine's background wait remains live.
    if (slot == MapCoroutineWaitSlot::Foreground &&
        session.backgroundCoroutineWait.has_value() &&
        session.backgroundCoroutineWait->coroutineId == wait.coroutineId)
    {
        ClearLuaEventCoroutineWait(
            session,
            MapCoroutineWaitSlot::Background,
            "transfer-to-foreground",
            false);
    }

    std::optional<MapEventCoroutineWait>& target = waitSlotPark(session, slot);
    target                                       = std::move(wait);
    waitSlotScope(session, slot)                 = session.ipcScope;

    if (bahamut::common::IsTraceEventsEnabled())
    {
        const MapEventCoroutineWait& stored = *target;
        std::string                  extra;
        if (stored.waitKind == MapCoroutineWaitKind::Signal)
        {
            extra = " signal=" + stored.signalName;
            if (!stored.alternateSignalName.empty())
            {
                extra += " alternateSignal=" + stored.alternateSignalName;
            }
        }
        else if (stored.waitKind == MapCoroutineWaitKind::Time)
        {
            extra = " waitSeconds=" + std::to_string(stored.waitSeconds);
        }
        if (stored.expectedEventStart.has_value())
        {
            extra += " kickOwner=" + std::to_string(stored.expectedEventStart->eventOwner);
            extra += " kickType=" + std::to_string(stored.expectedEventStart->eventType);
            extra += " kickEvent=" + stored.expectedEventStart->eventName;
        }
        DebugEventsFmt(
            "trace-events action=PARK kind={}{} slot={} coroutineId={} actor={} owner={} sessionId={}",
            CoroutineWaitKindName(stored.waitKind),
            extra,
            coroutineWaitSlotName(slot),
            stored.coroutineId,
            stored.actorId,
            stored.eventOwner,
            session.sessionId);
    }
}

void MapRuntime::ClearLuaEventCoroutineWait(
    MapSession&                session,
    const MapCoroutineWaitSlot slot,
    std::string_view           reason,
    bool                       releaseCoroutine)
{
    std::optional<MapEventCoroutineWait>& target = waitSlotPark(session, slot);
    if (!target.has_value())
    {
        return;
    }

    DebugEventsFmt(
        "trace-events action=CLEAR reason={} kind={} slot={} coroutineId={} actor={} owner={} sessionId={}",
        reason,
        CoroutineWaitKindName(target->waitKind),
        coroutineWaitSlotName(slot),
        target->coroutineId,
        target->actorId,
        target->eventOwner,
        session.sessionId);

    if (session.synthesisTransaction && reason != "resume-complete" && reason != "transfer-to-foreground" &&
        session.synthesisTransaction->eventOwner == target->eventOwner &&
        session.synthesisTransaction->eventType == target->eventType &&
        session.synthesisTransaction->eventName == target->eventName)
    {
        if (!Inventory().CloseLocalGuildleveSynthesis(session))
        {
            return;
        }
        session.synthesisTransaction->transaction.Cancel();
        session.synthesisTransaction.reset();
    }
    // A synchronous Craft save can clear this waiter while lua_resume is active.
    if (releaseCoroutine && luaRuntime_ != nullptr &&
        (activeCraftCoroutineId_ == 0 || target->coroutineId != activeCraftCoroutineId_))
    {
        luaRuntime_->ReleaseCoroutine(target->coroutineId);
    }

    target = std::nullopt;
    waitSlotScope(session, slot).reset();

    // The timed waiter outlived the signal waiter it parked beside, so it
    // takes over the background slot that other session checks consult. A
    // suspended session keeps no timer: its client event is gone. A link-dead
    // one may recover, so its timer stays in the timed slot and resumes there.
    if (slot == MapCoroutineWaitSlot::Background && session.timedCoroutineWait.has_value())
    {
        if (session.guildleveSessionSuspended)
        {
            ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Timed, reason);
        }
        else if (!session.isLinkDead)
        {
            session.backgroundCoroutineWait  = std::move(session.timedCoroutineWait);
            session.backgroundCoroutineScope = session.timedCoroutineScope;
            session.timedCoroutineWait.reset();
            session.timedCoroutineScope.reset();
        }
    }

    // A stashed signal only has a consumer while a background waiter is
    // parked. Losing that waiter for any reason but its own completion or an
    // owned foreground transfer drops the stash with it.
    if (slot == MapCoroutineWaitSlot::Background &&
        reason != "resume-complete" && reason != "transfer-to-foreground")
    {
        session.pendingLuaSignals.clear();
    }
}

void MapRuntime::ClearLuaEventCoroutineWaitsForSuspension(
    MapSession&      session,
    std::string_view reason)
{
    ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Foreground, reason);
    ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Timed, reason);
    // A participant with no signal waiter parks a command's timer in the
    // background slot; only the duty's own waiter may stay there.
    if (session.backgroundCoroutineWait.has_value() &&
        session.backgroundCoroutineWait->waitKind == MapCoroutineWaitKind::Time &&
        IsCommandStaticActorOwner(session.backgroundCoroutineWait->eventOwner))
    {
        ClearLuaEventCoroutineWait(session, MapCoroutineWaitSlot::Background, reason);
    }
}

void MapRuntime::ClearLuaEventCoroutineWaits(
    MapSession&      session,
    std::string_view reason,
    bool             releaseCoroutine)
{
    session.pendingLinkshellOperation.reset();
    if (session.synthesisTransaction)
    {
        if (!Inventory().CloseLocalGuildleveSynthesis(session))
        {
            return;
        }
        session.synthesisTransaction->transaction.Cancel();
        session.synthesisTransaction.reset();
    }
    ClearLuaEventCoroutineWait(
        session,
        MapCoroutineWaitSlot::Foreground,
        reason,
        releaseCoroutine);
    ClearLuaEventCoroutineWait(
        session,
        MapCoroutineWaitSlot::Timed,
        reason,
        releaseCoroutine);
    ClearLuaEventCoroutineWait(
        session,
        MapCoroutineWaitSlot::Background,
        reason,
        releaseCoroutine);
    session.pendingLuaSignals.clear();
}

void MapRuntime::ClearContentAreaRunWaits(
    MapSession&                session,
    const MapContentAreaState& contentArea,
    std::string_view           reason)
{
    const bool ownerInside = session.character.has_value() && IsCharacterInContentArea(session, contentArea) &&
                             CharacterInContentScope(session, contentArea);
    if (ownerInside)
    {
        if (session.eventCoroutineWait.has_value() || session.backgroundCoroutineWait.has_value() ||
            session.timedCoroutineWait.has_value())
        {
            ClearLuaEventCoroutineWaits(session, reason);
        }
        return;
    }

    // A Return keeps the run's waiter parked, and it would refuse a relaunch's waiter the
    // background slot. Its last park inside this instance marks it. A public talk or a newer
    // attempt parked since names another instance and stays.
    const std::uint64_t instanceId = ContentInstanceIdOf(contentArea);
    for (const MapCoroutineWaitSlot slot :
         { MapCoroutineWaitSlot::Foreground, MapCoroutineWaitSlot::Timed, MapCoroutineWaitSlot::Background })
    {
        const std::optional<MapEventCoroutineWait>& wait = waitSlotPark(session, slot);
        if (wait.has_value() && wait->contentInstanceId == instanceId)
        {
            ClearLuaEventCoroutineWait(session, slot, reason);
        }
    }
}

bool MapRuntime::ApplyEventState(
    MapRuntimeResult&              result,
    const MapPacketProcessorEvent& event)
{
    if (event.action == MapSessionAction::Unknown0xCEReceived && event.sceneNotice)
    {
        Movement().ConsumeAirshipSceneNotice(event.sessionId, *event.sceneNotice);
        Movement().ConsumeFerrySceneNotice(event.sessionId, *event.sceneNotice);
        return true;
    }
    if (event.action != MapSessionAction::EventStarted && event.action != MapSessionAction::EventUpdated)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    if (event.action == MapSessionAction::EventStarted)
    {
        const bool ownerIsBattleCommand =
            IsBattleCommandOwner(session->currentEventOwner) && commandAcquisition_.IsRegistered(MaskBattleCommandId(session->currentEventOwner));
        // A gated owner resolves in IsZoneNpcActorId whether or not it streamed, so a stale or
        // forged EventStart needs the quest check as well.
        if (!ownerIsBattleCommand &&
            (!CanResolveEventOwnerActor(*session, session->currentEventOwner) ||
             IsQuestGateClosed(*session, session->currentEventOwner)))
        {
            const std::uint32_t orphanOwner = session->currentEventOwner;
            const bool          releasable =
                orphanOwner != 0 && session->currentEventType != 127 && (orphanOwner & 0xFFF00000U) != 0xA0F00000U;
            if (releasable)
            {
                EventRuntimeResult endResult = EndCurrentEvent(event.sessionId);
                if (endResult.Succeeded())
                {
                    result.clientSends.insert(
                        result.clientSends.end(),
                        std::make_move_iterator(endResult.clientSends.begin()),
                        std::make_move_iterator(endResult.clientSends.end()));
                    return true;
                }
            }

            ClearLuaEventCoroutineWait(*session, MapCoroutineWaitSlot::Foreground, "owner-resolve-failure");
            ClearCurrentEvent(*session);
            result.error = MapRuntimeError::EventOwnerResolveFailed;
            return false;
        }

        result.eventStates.push_back(MakeEventStartedState(*session));
    }
    else
    {
        result.eventStates.push_back(MakeEventUpdatedState(*session));
    }

    if (!players_.Contains(event.sessionId))
    {
        return true;
    }

    PlayerRegistryResult playerResult = players_.UpdatePlayerEventState(*session);
    if (!playerResult.Succeeded())
    {
        result.playerRegistryError = playerResult.error;
        result.error               = MapRuntimeError::PlayerRegistryFailed;
        return false;
    }

    return true;
}

bool MapRuntime::ApplyLuaSendSignal(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.signalName.empty())
    {
        return true;
    }

    const MapSession* signalled = sessions_.GetSession(status.sessionId);
    const bool        shared    = signalled != nullptr && SharesRunningContentArea(*signalled);

    MapRuntimeResult resumed = ResumeLuaSignal(status.sessionId, action.signalName);
    if (shared)
    {
        AddressUntargetedSends(resumed.clientSends, 0, status.sessionId);
    }
    if (resumed.error != MapRuntimeError::None)
    {
        ShowErrorFmt(
            "lua: sendSignal resume failed: signal={} session={} error={}",
            action.signalName,
            status.sessionId,
            ToString(resumed.error));
    }
    else
    {
        DebugEventsFmt(
            "trace-events action=SIGNAL_SEND result=success signal={} packets={} sessionId={}",
            action.signalName,
            resumed.clientSends.size(),
            status.sessionId);
    }
    AppendMapScopedBackendSends(result, resumed);
    result.clientSends.insert(
        result.clientSends.end(),
        std::make_move_iterator(resumed.clientSends.begin()),
        std::make_move_iterator(resumed.clientSends.end()));

    // Party members in the owner's content follow its outcome. Only a member already
    // parked on the name wakes, so a signal it never waits for is not held for later.
    for (const std::uint32_t memberSessionId : sessions_.SessionIds())
    {
        const MapSession* member = sessions_.GetSession(memberSessionId);
        if (memberSessionId == status.sessionId || member == nullptr ||
            !member->contentParticipation.has_value() ||
            member->contentParticipation->ownerSessionId != status.sessionId ||
            !member->backgroundCoroutineWait.has_value())
        {
            continue;
        }
        const MapEventCoroutineWait& wait = *member->backgroundCoroutineWait;
        if (wait.waitKind != MapCoroutineWaitKind::Signal ||
            (wait.signalName != action.signalName && wait.alternateSignalName != action.signalName))
        {
            continue;
        }
        MapRuntimeResult memberResumed = ResumeLuaSignal(memberSessionId, action.signalName);
        StampClientPacketTargets(memberResumed.clientSends, memberSessionId);
        AppendPendingSessionSends(memberSessionId, std::move(memberResumed.clientSends), memberResumed.scope);
        QueuePendingBackendSends(memberSessionId, memberResumed);
    }
    return true;
}

bool MapRuntime::ApplyLuaSetEventStatus(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        SetEventStatus(
            status.sessionId,
            action.actorId,
            action.eventConditionName,
            action.eventEnabled,
            action.eventType),
        "SetEventStatus");
}

bool MapRuntime::ApplyLuaRunEventFunction(
    MapRuntimeResult&                result,
    const MapLuaRuntimeStatus&       status,
    const MapLuaRuntimeAction&       action,
    const std::vector<std::uint8_t>& encodedLuaParams)
{
    EventRuntimeResult run = RunCurrentEventFunction(
        status.sessionId,
        action.eventFunctionName,
        encodedLuaParams);
    if (MapSession* eventSession = sessions_.GetSession(status.sessionId);
        eventSession != nullptr && !eventSession->leadingEventSends.empty())
    {
        run.clientSends.insert(
            run.clientSends.begin(),
            std::make_move_iterator(eventSession->leadingEventSends.begin()),
            std::make_move_iterator(eventSession->leadingEventSends.end()));
        eventSession->leadingEventSends.clear();
    }
    return AppendLuaActionResult(result, status, std::move(run), "RunEventFunction");
}

bool MapRuntime::ApplyLuaKickEvent(
    MapRuntimeResult&                result,
    const MapLuaRuntimeStatus&       status,
    const MapLuaRuntimeAction&       action,
    const std::vector<std::uint8_t>& encodedLuaParams)
{
    DebugLuaFmt(
        "lua: kick-event session={} actor={} event=\"{}\" type={}",
        status.sessionId,
        action.actorId,
        action.eventName,
        static_cast<int>(action.eventType));
    return AppendLuaActionResult(
        result,
        status,
        KickEvent(
            status.sessionId,
            action.actorId,
            action.eventName,
            action.eventType,
            encodedLuaParams),
        "KickEvent");
}

bool MapRuntime::ApplyLuaKickCommandEvent(
    MapRuntimeResult&                result,
    const MapLuaRuntimeStatus&       status,
    const MapLuaRuntimeAction&       action,
    const std::vector<std::uint8_t>& encodedLuaParams)
{
    return AppendLuaActionResult(
        result,
        status,
        KickCommandEvent(
            status.sessionId,
            action.actorId,
            action.eventName,
            encodedLuaParams),
        "KickCommandEvent");
}

bool MapRuntime::ApplyLuaEndEvent(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status)
{
    DebugEventsFmt(
        "trace-events action=END_EVENT_APPLY actor={} sessionId={}",
        status.characterId,
        status.sessionId);
    EventRuntimeResult endResult = EndCurrentEvent(status.sessionId);
    // A second endEvent in one Lua tick is a script idiom, not misuse:
    // failing it here would abort the rest of the action batch and drop
    // the phase, journal, and ENpc work queued behind it.
    if (endResult.error == EventRuntimeError::MissingCurrentEvent)
    {
        DebugEventsFmt(
            "trace-events action=END_EVENT_NOOP reason=no-current-event actor={} sessionId={}",
            status.characterId,
            status.sessionId);
        return true;
    }

    return AppendLuaActionResult(
        result,
        status,
        std::move(endResult),
        "EndEvent");
}

} // namespace bahamut::map
