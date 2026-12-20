#include "map_runtime.h"

#include "actor/script/script_actor_lookup.h"
#include "inventory/armoire_persistence.h"
#include "inventory/equipment.h"
#include "inventory/item_package.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "protocol/game/s2c/0x01a5_set_player_item_storage.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

// The session and event an Armoire call began under; a reused session id or a new
// event does not match.
struct ArmoireIdentity
{
    std::uint32_t              characterId     = 0;
    std::uint64_t              mapGeneration   = 0;
    std::uint64_t              worldGeneration = 0;
    std::uint32_t              zoneId          = 0;
    std::uint32_t              eventOwner      = 0;
    std::uint8_t               eventType       = 0;
    std::string                eventName;
    std::optional<std::string> privateArea;
    std::uint32_t              privateAreaType = 0;
};

ArmoireIdentity makeArmoireIdentity(const MapSession& session, std::uint32_t eventOwner)
{
    ArmoireIdentity identity;
    if (session.character)
    {
        identity.characterId     = session.character->id;
        identity.privateArea     = session.character->currentPrivateArea;
        identity.privateAreaType = session.character->currentPrivateAreaType;
    }
    identity.mapGeneration   = session.registrationGeneration;
    identity.worldGeneration = session.worldRegistrationGeneration;
    identity.zoneId          = session.zoneId;
    identity.eventOwner      = eventOwner;
    identity.eventType       = session.currentEventType;
    identity.eventName       = session.currentEventName;
    return identity;
}

bool sameArmoireSession(const MapSession* session, const ArmoireIdentity& identity)
{
    return session && session->character && session->character->id == identity.characterId &&
           session->registrationGeneration == identity.mapGeneration &&
           session->worldRegistrationGeneration == identity.worldGeneration;
}

bool sameArmoireDispatch(const MapSession* session, const ArmoireIdentity& identity)
{
    return sameArmoireSession(session, identity) && session->currentEventOwner == identity.eventOwner &&
           session->currentEventType == identity.eventType && session->currentEventName == identity.eventName &&
           session->zoneId == identity.zoneId &&
           session->character->currentPrivateArea == identity.privateArea &&
           session->character->currentPrivateAreaType == identity.privateAreaType;
}

} // namespace

MapLuaArmoireHandler MapRuntimeInventory::MakeArmoireHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto            id       = source.sessionId;
    const ArmoireIdentity identity = makeArmoireIdentity(source, eventOwner);
    return [this, &result, id, identity](const MapLuaArmoireRequest& request) -> MapLuaArmoireResult
    {
        const auto authorized = [&]()
        {
            const auto* live  = runtime_.sessions_.GetSession(id);
            const auto* owner = runtime_.scriptActorLookup_ ? runtime_.scriptActorLookup_->FindByActorId(identity.eventOwner) : nullptr;
            const auto* zone  = runtime_.zoneRegistry_.GetZone(identity.zoneId);
            if (!sameArmoireDispatch(live, identity) || !HasCurrentEvent(*live) ||
                request.actorId != identity.characterId || !zone || !zone->isInn || !owner ||
                owner->spawn.actorClassId != 1200376 || owner->spawn.zoneId != identity.zoneId ||
                identity.eventType != 3 || identity.eventName != "talkDefault")
            {
                return false;
            }
            ScriptActorSpawnDefinition actor;
            actor.privateAreaName  = owner->spawn.privateAreaName;
            actor.privateAreaLevel = owner->spawn.privateAreaLevel;
            return runtime_detail::ActorMatchesSessionPrivateArea(actor, *live);
        };
        if (!authorized())
        {
            return {};
        }
        if (request.operation == MapLuaArmoireOperation::Open)
        {
            return OpenArmoire(id, result.clientSends);
        }
        if (!FindArmoireEntry(request.catalogId) ||
            (request.operation != MapLuaArmoireOperation::Store && request.operation != MapLuaArmoireOperation::Retrieve))
        {
            return { false, ArmoireReason::InvalidInput };
        }
        const auto item = runtime_.luaRuntime_->FindItemData(request.catalogId);
        // Catalog lookup may reenter; reacquire and check the live event before SQL.
        if (!authorized())
        {
            return {};
        }
        if (!item)
        {
            return { false, ArmoireReason::InvalidInput };
        }
        return SettleArmoireOperation(id, request.operation == MapLuaArmoireOperation::Retrieve, request.catalogId, { item->maxStack, item->durability, item->isRare, item->isExclusive }, result.clientSends);
    };
}

ArmoireOperationResult MapRuntimeInventory::OpenArmoire(std::uint32_t sessionId, std::vector<protocol::SubPacket>& sends)
{
    auto* session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character)
    {
        return {};
    }
    if (session->armoireHold || !AirshipInventoryReady(*session) || session->pendingRetainerTransfer || session->activeTradeTransaction)
    {
        return {};
    }
    const ArmoireIdentity identity = makeArmoireIdentity(*session, session->currentEventOwner);
    session->armoireHold           = true;
    ArmoireState loaded;
    const auto   saved = LoadArmoireStateFenced(identity.characterId, loaded);
    session            = runtime_.sessions_.GetSession(sessionId);
    if (!sameArmoireSession(session, identity))
    {
        return {};
    }
    session->armoireHold = false;
    if (!sameArmoireDispatch(session, identity))
    {
        return {};
    }
    if (!saved.Succeeded())
    {
        return { false, ArmoireReason::RepositoryFailed };
    }
    session->savedArmoire = std::move(loaded);
    auto projection       = runtime_.SetPlayerItemStorage(sessionId, session->character->id);
    if (!projection.Succeeded())
    {
        return {};
    }
    sends.insert(sends.end(), std::make_move_iterator(projection.clientSends.begin()), std::make_move_iterator(projection.clientSends.end()));
    return { true, ArmoireReason::None };
}

ArmoireOperationResult MapRuntimeInventory::SettleArmoireOperation(
    std::uint32_t sessionId, bool retrieve, std::uint32_t catalogId, const ArmoireCatalogItem& catalog, std::vector<protocol::SubPacket>& sends)
{
    const MapRuntime::OperationScope operation(runtime_);
    auto*                            session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character || !session->savedArmoire || session->armoireHold ||
        !AirshipInventoryReady(*session) || session->pendingRetainerTransfer || session->activeTradeTransaction)
    {
        return {};
    }
    const ArmoireIdentity identity     = makeArmoireIdentity(*session, session->currentEventOwner);
    const CharacterCore   before       = *session->character;
    const ArmoireState    storedBefore = *session->savedArmoire;
    const ArmoirePlan     plan         = retrieve ? PlanArmoireRetrieve(before, storedBefore, catalogId, catalog)
                                                  : PlanArmoireStore(before, storedBefore, catalogId, catalog);
    if (!plan.planned)
    {
        return { false, plan.reason, plan.inventoryError };
    }
    session->armoireHold                     = true;
    const ArmoireSettlementResult settlement = SaveArmoireOperation(before, storedBefore, catalogId, catalog, plan);
    session                                  = runtime_.sessions_.GetSession(sessionId);
    if (!sameArmoireSession(session, identity))
    {
        return {};
    }
    session->armoireHold = false;
    // A lost save reply is not a rollback. Live state keeps the old rows,
    // TickInventoryReload applies whichever outcome was saved and the next open
    // reads the stored set again.
    const auto resync = [&]
    {
        RequireInventoryReload(*session, plan.after);
        session->savedArmoire.reset();
    };
    if (settlement.resultCode == InventorySaveResult::Unknown)
    {
        resync();
        return { false, ArmoireReason::RepositoryUncertain };
    }
    const bool saved = settlement.resultCode == InventorySaveResult::Saved;
    if (!sameArmoireDispatch(session, identity))
    {
        if (saved)
        {
            resync();
        }
        return {};
    }
    if (!saved)
    {
        return { false, settlement.reason };
    }
    // Live state stays old until the replacement is staged, so a resync after a
    // failed build still sees the vacated slots it must clear on the client.
    CharacterCore applied = *session->character;
    auto          normal  = std::find_if(applied.itemPackages.begin(), applied.itemPackages.end(), [](const auto& package)
                                         {
                                   return package.packageId == kCharacterItemPackageNormal;
                                         });
    const auto    after   = std::find_if(plan.after.itemPackages.begin(), plan.after.itemPackages.end(), [](const auto& package)
                                         {
                                        return package.packageId == kCharacterItemPackageNormal;
                                         });
    if (normal == applied.itemPackages.end() || after == plan.after.itemPackages.end())
    {
        resync();
        return {};
    }
    *normal                                = *after;
    applied.nextGeneratedServerItemIdFloor = std::max(applied.nextGeneratedServerItemIdFloor, plan.nextItemIdFloor);
    RefreshEquipmentItemReferences(applied);
    session->savedArmoire = plan.storedAfter;
    // Stage the entire replacement before exposing any packet to the dispatch.
    auto package    = BuildFullItemPackagePlan(applied.id, *normal);
    auto equipment  = BuildFullEquipmentUpdatePlan(applied.id, applied.activeEquipment, *normal);
    auto begin      = protocol::map::BuildInventoryBeginChangePacket(applied.id, true);
    auto end        = protocol::map::BuildInventoryEndChangePacket(applied.id);
    auto projection = runtime_.SetPlayerItemStorage(sessionId, applied.id);
    if (!package.Succeeded() || !equipment.Succeeded() || !begin || !end || !projection.Succeeded())
    {
        resync();
        return {};
    }
    *session->character = std::move(applied);
    std::vector<protocol::SubPacket> staged;
    staged.push_back(std::move(*begin));
    for (auto& entry : package.entries)
    {
        staged.push_back(std::move(*entry.packet));
    }
    for (auto& entry : equipment.entries)
    {
        staged.push_back(std::move(*entry.packet));
    }
    staged.push_back(std::move(*end));
    staged.push_back(std::move(projection.clientSends.front()));
    for (auto& packet : staged)
    {
        packet.header.targetId = sessionId;
    }
    sends.insert(sends.end(), std::make_move_iterator(staged.begin()), std::make_move_iterator(staged.end()));
    return { true, ArmoireReason::None };
}

} // namespace bahamut::map
