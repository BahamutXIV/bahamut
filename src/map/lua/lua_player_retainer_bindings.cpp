#include "lua_player_retainer_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/script/script_actor_lookup.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "log/log.h"
#include "lua_binding_arguments.h"
#include "lua_host_runtime.h"
#include "map_session_container.h"
#include "retainer_meeting.h"
#include "retainer_roster.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

bool AirshipInventoryReady(const MapSession& session);

[[nodiscard]] std::vector<protocol::SubPacket> ReconcileRetainerTransfer(MapSession& session);

LuaHandleValue MapLuaHandleResolver::Impl::RetainerTradeSnapshot() const
{
    const MapSession&      session  = context.session;
    const RetainerStorage* summoned = transferOutcomeUnknown || !session.character.has_value() || !AirshipInventoryReady(session) ? nullptr : SummonedRetainerStorage();
    if (summoned == nullptr || !RetainerEventOwnerAdmitted(*session.currentSpawnedRetainer, session.currentEventOwner))
    {
        return LuaHandleValue();
    }
    const CharacterCore&                  player = transferPlayer.has_value() ? *transferPlayer : *session.character;
    std::map<std::string, LuaHandleValue> view;
    for (const std::uint16_t packageId : { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals })
    {
        const auto add = [&view, packageId](const char* owner, const CharacterItemPackage* package)
        {
            if (package == nullptr)
            {
                return;
            }
            for (std::size_t slot = 0; slot < package->items.size(); ++slot)
            {
                view.emplace(std::string(owner) + ":" + std::to_string(packageId) + ":" + std::to_string(slot), LuaHandleValue(std::to_string(package->items[slot].serverItemId)));
            }
        };
        add("p", FindCharacterItemPackage(player, packageId));
        add("r", FindRetainerItemPackage(*retainerStorage->storage, packageId));
    }
    return LuaHandleValue::Table(std::move(view));
}

LuaHandleValue MapLuaHandleResolver::Impl::TransferRetainerItem(std::span<const LuaHandleValue> arguments) const
{
    const bool* entrust = arguments.size() == 4 ? std::get_if<bool>(&arguments[0].value) : nullptr;
    if (entrust == nullptr)
    {
        return TransferReply(false, false);
    }
    return ChangeRetainerItem(*entrust ? RetainerTransferDirection::Entrust : RetainerTransferDirection::Retrieve, arguments.subspan(1));
}

LuaHandleValue MapLuaHandleResolver::Impl::DiscardRetainerItem(std::span<const LuaHandleValue> arguments) const
{
    return ChangeRetainerItem(RetainerTransferDirection::Discard, arguments);
}

LuaHandleValue MapLuaHandleResolver::Impl::ChangeRetainerItem(RetainerTransferDirection direction, std::span<const LuaHandleValue> arguments) const
{
    const MapSession& session = context.session;
    const bool        entrust = direction == RetainerTransferDirection::Entrust;
    const auto        count   = arguments.size() == 3 ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
    const auto*       shown   = arguments.size() == 3 ? std::get_if<std::string>(&arguments[2].value) : nullptr;
    const auto        table   = arguments.size() == 3 ? AsHandleTable(arguments[0]) : nullptr;
    const auto        actor   = table ? FindHandleValueField(arguments[0], "actorId") : nullptr;
    const auto        unknown = table ? FindHandleValueField(arguments[0], "unknown") : nullptr;
    const auto        package = table ? FindHandleValueField(arguments[0], "itemPackage") : nullptr;
    const auto        slotRef = table ? FindHandleValueField(arguments[0], "slot") : nullptr;
    if (shown == nullptr || !count || *count == 0 || !table || table->fields.size() != 4 || !table->indexedFields.empty() || !actor || !unknown || !package || !slotRef || !session.character.has_value())
    {
        return TransferReply(false, false);
    }
    const auto actorId   = AsHandleUnsigned<std::uint32_t>(*actor);
    const auto opaque    = AsHandleUnsigned<std::uint8_t>(*unknown);
    const auto packageId = AsHandleUnsigned<std::uint16_t>(*package);
    const auto slot      = AsHandleUnsigned<std::uint16_t>(*slotRef);
    if (!actorId || !opaque || !packageId || !slot)
    {
        return TransferReply(false, false);
    }
    // After a lost save reply the rows may hold either image; no later transfer
    // in this dispatch plans from state that may be wrong. An inventory
    // reload hold refuses every transfer.
    const RetainerStorage* summoned = transferOutcomeUnknown || !AirshipInventoryReady(session) ? nullptr : SummonedRetainerStorage();
    // Only the retainer's own event or its summoning bell's event applies the result into the session.
    if (summoned == nullptr || !RetainerEventOwnerAdmitted(*session.currentSpawnedRetainer, session.currentEventOwner))
    {
        return TransferReply(false, false);
    }
    // The item reference names the owner it was resolved on.
    if (*actorId != (entrust ? session.character->id : session.currentSpawnedRetainer->actorId))
    {
        return TransferReply(false, false);
    }
    RetainerStorage&     retainer = *retainerStorage->storage;
    const CharacterCore& player   = transferPlayer.has_value() ? *transferPlayer : *session.character;

    const std::uint16_t         storagePackage = *packageId;
    const CharacterItemPackage* source =
        entrust ? FindCharacterItemPackage(player, storagePackage) : FindRetainerItemPackage(retainer, storagePackage);
    if (source == nullptr || *slot >= source->items.size())
    {
        return TransferReply(false, false);
    }
    const CharacterInventoryItem& item = source->items[*slot];
    // The slot now holds a different instance than the widget displayed.
    if (*shown != std::to_string(item.serverItemId))
    {
        return TransferReply(false, false);
    }
    const auto entry = std::find_if(context.items.begin(), context.items.end(), [&item](const MapLuaItemEntry& candidate)
                                    {
                                        return candidate.itemId == item.itemId;
                                    });

    RetainerTransferRequest request;
    request.direction    = direction;
    request.packageId    = storagePackage;
    request.slot         = *slot;
    request.serverItemId = item.serverItemId;
    request.quantity     = *count;
    request.catalog      = { item.itemId, entry == context.items.end() ? 0U : entry->maxStack, entry != context.items.end() && entry->isRare, entry != context.items.end() && entry->isExclusive };

    auto transaction = std::make_shared<RetainerTransferTransaction>(PlanRetainerTransfer(player, retainer, request));
    if (!transaction->planned)
    {
        return TransferReply(false, false);
    }
    static_cast<void>(SaveRetainerTransfer(*transaction));
    if (transaction->resultCode == InventorySaveResult::Unknown)
    {
        transferOutcomeUnknown = true;
        ShowWarningFmt(
            "retainer transfer outcome unknown: character={} retainer={} package={} slot={} quantity={}; the session is held until the stored rows decide",
            transaction->characterId,
            transaction->retainerId,
            storagePackage,
            *slot,
            *count);
        unknownTransfer = std::move(transaction);
        return TransferReply(false, true);
    }
    if (!transaction->Saved())
    {
        return TransferReply(false, false);
    }

    if (!transferPlayer.has_value())
    {
        transferPlayer = *session.character;
    }
    ApplyRetainerTransfer(*transferPlayer, retainer, *transaction);
    savedTransfers.push_back(std::move(transaction));
    return TransferReply(true, true);
}

ArmResult ResolveEntityScope::ResolveRetainerActor() const
{
    if (impl_->IsRetainerActor(key.actorId))
    {
        fields.emplace("actorId", static_cast<double>(key.actorId));
        fields.emplace("className", "Retainer");
        if (session.sentRetainerSpawn && session.currentSpawnedRetainer.has_value() &&
            session.currentSpawnedRetainer->actorId == key.actorId)
        {
            fields.emplace("actorName", session.currentSpawnedRetainer->customDisplayName);
            fields.emplace("retainerId", static_cast<double>(session.currentSpawnedRetainer->retainerId));
        }
        method("getItemPackage");
        std::map<std::string, LuaHandleValue> packages;
        for (const std::uint16_t packageId : kRetainerLoadedItemPackages)
        {
            const std::string                     packagePath = AppendMethodPath("itemPackages", std::to_string(packageId));
            std::map<std::string, LuaHandleValue> package;
            package.emplace("packageId", static_cast<double>(packageId));
            package.emplace("capacity", static_cast<double>(GetRetainerItemPackageCapacity(packageId).value_or(0)));
            package.emplace("accumulatesByKey", packageId == kCharacterItemPackageCurrencyCrystals);
            // Reads only: both halves of a trade move through player:transferRetainerItem.
            for (const std::string_view name : { "hasItem", "getItemCount", "getItemAtSlot" })
            {
                package.emplace(std::string(name), LuaHandleValue::Method(AppendMethodPath(packagePath, name)));
            }
            packages.emplace(std::to_string(packageId), LuaHandleValue::Table(std::move(package)));
        }
        fields.emplace("itemPackages", LuaHandleValue::Table(std::move(packages)));
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallRetainerPackageArm() const
{
    if (!isPlayer && name == "getItemPackage" && impl_->IsRetainerActor(key.actorId))
    {
        // The retainer holds only the packages its storage loads.
        const std::optional<std::uint16_t> retainerPackage =
            arguments.empty() ? std::nullopt : AsHandleUnsigned<std::uint16_t>(arguments.front());
        if (!retainerPackage.has_value() || !GetRetainerItemPackageCapacity(*retainerPackage).has_value())
        {
            return LuaHandleValue();
        }
        return LuaHandleValue::Reference(LuaHandleKey::Entity(key), { "itemPackages", std::to_string(*retainerPackage) });
    }

    return {};
}

ArmResult CallEntityScope::CallRetainerBazaarArms() const
{
    if (isPlayer && name == "isBazaarPurchaseReady")
    {
        // Purchase completion is native and frozen per command dispatch; a replayed start
        // is a new dispatch that is priced again from live state.
        return LuaHandleValue(true);
    }
    if (isPlayer && name == "isBazaarInspectTarget")
    {
        // [CL] Check on another player opens the inspect list. The target must
        // be a different player character in the caller's zone and area.
        const auto target = arguments.size() == 1 ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        if (!target || *target == character->id || impl_->context.sessions == nullptr)
        {
            return LuaHandleValue(false);
        }
        const MapSession* other = impl_->context.sessions->FindSessionByCharacterId(*target);
        return LuaHandleValue(other != nullptr && other->character && other->zoneId == session.zoneId &&
                              other->character->currentPrivateArea == character->currentPrivateArea &&
                              other->character->currentPrivateAreaType == character->currentPrivateAreaType);
    }
    if (isPlayer && (name == "setRepairRequest" || name == "dealBazaarRepairItem" || name == "undealBazaarRepairItem" || name == "repairBazaarItem" ||
                     name == "repairRequestedEquipment"))
    {
        const bool order = name == "setRepairRequest";
        const auto mode  = order && arguments.size() == 1 ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::optional<std::uint32_t>(0);
        if (!impl_->context.bazaarPurchaseHandler || !mode || (order ? arguments.size() != 1 || *mode > 3 : !arguments.empty()))
        {
            return MakeHandleTable({ { "applied", false }, { "error", "invalid_input" } });
        }
        MapLuaBazaarPurchaseRequest request;
        request.operation = order ? MapLuaBazaarPurchaseRequest::Operation::RepairOrder : name == "dealBazaarRepairItem" ? MapLuaBazaarPurchaseRequest::Operation::RepairDeal
                                                                                      : name == "undealBazaarRepairItem" ? MapLuaBazaarPurchaseRequest::Operation::RepairUndeal
                                                                                      : name == "repairBazaarItem"       ? MapLuaBazaarPurchaseRequest::Operation::Repair
                                                                                                                         : MapLuaBazaarPurchaseRequest::Operation::RepairEquipped;
        request.mode      = *mode;
        const auto result = impl_->context.bazaarPurchaseHandler(request);
        return MakeHandleTable({ { "applied", result.applied }, { "error", result.error } });
    }
    if (isPlayer && (name == "dealBazaarItem" || name == "undealBazaarItem"))
    {
        const bool deal = name == "dealBazaarItem";
        if ((arguments.size() != (deal ? 4U : 1U) && !(deal && arguments.size() == 5U)) || !impl_->context.bazaarPurchaseHandler)
        {
            return LuaHandleValue();
        }
        const auto table   = AsHandleTable(arguments[0]);
        const auto actor   = FindHandleValueField(arguments[0], "actorId");
        const auto unknown = FindHandleValueField(arguments[0], "unknown");
        const auto package = FindHandleValueField(arguments[0], "itemPackage");
        const auto slot    = FindHandleValueField(arguments[0], "slot");
        if (!table || table->fields.size() != 4 || !table->indexedFields.empty() || !actor || !unknown || !package || !slot)
        {
            return LuaHandleValue();
        }
        const auto actorId  = AsHandleUnsigned<std::uint32_t>(*actor);
        const auto opaque   = AsHandleUnsigned<std::uint8_t>(*unknown);
        const auto packetId = AsHandleUnsigned<std::uint16_t>(*package);
        const auto slotId   = AsHandleUnsigned<std::uint16_t>(*slot);
        const auto mode     = deal ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::optional<std::uint32_t>(0U);
        const auto quantity = deal ? AsHandleUnsigned<std::uint32_t>(arguments[2]) : std::optional<std::uint32_t>(0U);
        const auto price    = deal ? AsHandleUnsigned<std::uint32_t>(arguments[3]) : std::optional<std::uint32_t>(0U);
        if (!actorId || !opaque || !packetId || !slotId || !mode || !quantity || !price ||
            *packetId != (deal ? kCharacterItemPackageNormal : kCharacterItemPackageBazaar))
        {
            return LuaHandleValue();
        }
        if (*actorId != character->id)
        {
            const auto& summoned = session.currentSpawnedRetainer;
            const auto  expected = arguments.size() == 5U ? ExactServerItemId(arguments[4]) : std::nullopt;
            const auto* storage  = deal && summoned && RetainerEventOwnerAdmitted(*summoned, session.currentEventOwner) && *actorId == summoned->actorId
                                       ? impl_->SummonedRetainerStorage()
                                       : nullptr;
            const auto* items    = storage ? FindRetainerItemPackage(*storage, *packetId) : nullptr;
            if (!expected || !items || *slotId >= items->items.size() || items->items[*slotId].serverItemId != *expected)
            {
                return MakeHandleTable({ { "applied", false }, { "error", "invalid_item" } });
            }
        }
        else if (arguments.size() != (deal ? 4U : 1U))
        {
            return LuaHandleValue();
        }
        MapLuaBazaarPurchaseRequest request;
        request.operation      = deal ? MapLuaBazaarPurchaseRequest::Operation::Deal : MapLuaBazaarPurchaseRequest::Operation::Undeal;
        request.sellerActorId  = *actorId;
        request.itemRefUnknown = *opaque;
        request.packageId      = *packetId;
        request.slot           = *slotId;
        request.mode           = *mode;
        request.quantity       = *quantity;
        request.unitPrice      = *price;
        const auto result      = impl_->context.bazaarPurchaseHandler(request);
        return MakeHandleTable({ { "applied", result.applied }, { "error", result.error } });
    }
    if (isPlayer && (name == "prepareBazaarPurchase" || name == "completeBazaarPurchase"))
    {
        if (arguments.size() != 5 || !impl_->context.bazaarPurchaseHandler)
        {
            return LuaHandleValue();
        }
        const auto table   = AsHandleTable(arguments[0]);
        const auto actor   = FindHandleValueField(arguments[0], "actorId");
        const auto unknown = FindHandleValueField(arguments[0], "unknown");
        const auto package = FindHandleValueField(arguments[0], "itemPackage");
        const auto slot    = FindHandleValueField(arguments[0], "slot");
        if (!table || table->fields.size() != 4 || !table->indexedFields.empty() || !actor || !unknown || !package || !slot)
        {
            return LuaHandleValue();
        }
        const auto actorId         = AsHandleUnsigned<std::uint32_t>(*actor);
        const auto opaque          = AsHandleUnsigned<std::uint8_t>(*unknown);
        const auto bazaarPackageId = AsHandleUnsigned<std::uint8_t>(*package);
        const auto slotId          = AsHandleUnsigned<std::uint8_t>(*slot);
        const auto total           = AsHandleUnsigned<std::uint32_t>(arguments[1]);
        const auto seller          = AsHandleUnsigned<std::uint32_t>(arguments[2]);
        const auto quantity        = AsHandleUnsigned<std::uint32_t>(arguments[3]);
        const auto item            = AsHandleUnsigned<std::uint32_t>(arguments[4]);
        if (!actorId || !opaque || !bazaarPackageId || !slotId || !total || !seller || !quantity || !item ||
            *actorId != *seller || *bazaarPackageId != kCharacterItemPackageBazaar || *quantity == 0 || *item == 0)
        {
            return LuaHandleValue();
        }
        MapLuaBazaarPurchaseRequest request{ *seller, *opaque, *bazaarPackageId, *slotId, *quantity, *total, *item };
        request.settle    = name == "completeBazaarPurchase";
        const auto result = impl_->context.bazaarPurchaseHandler(request);
        return MakeHandleTable({ { "pending", result.pending }, { "applied", result.applied }, { "error", result.error } });
    }
    if (isPlayer && name == "canHireRetainer")
    {
        // Advisory early refusal. Only a positive at-cap answer returns false; a
        // repository failure fails open because the hire recheck still refuses.
        if (!arguments.empty())
        {
            return LuaHandleValue();
        }
        const std::optional<bool> can = CanHireRetainer(character->id);
        return LuaHandleValue(!can.has_value() || *can);
    }
    if (isPlayer && name == "hireRetainer")
    {
        // Lua passes the manager class, the chosen candidate class and the typed
        // name. Native code validates and persists; Lua writes no rows.
        const auto manager   = arguments.size() == 3U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        const auto candidate = arguments.size() == 3U ? AsHandleUnsigned<std::uint32_t>(arguments[1]) : std::nullopt;
        const auto typedName = arguments.size() == 3U ? AsHandleString(arguments[2]) : std::nullopt;
        if (!manager || !candidate || !typedName)
        {
            return MakeHandleTable({ { "applied", false }, { "error", "invalid_request" }, { "outcome", "not_saved" } });
        }
        const RetainerHireResult hired = HireRetainer({ character->id, *manager, *candidate, *typedName });
        // An unknown result sends nothing; the next login's fresh load corrects it.
        if (hired.Saved())
        {
            impl_->Record(LuaHandleKey::Entity(key), "refreshRetainerRoster", {});
        }
        return MakeHandleTable({ { "applied", hired.Saved() },
                                 { "error", std::string(ToString(hired.error)) },
                                 { "outcome", std::string(ToString(hired.resultCode)) },
                                 { "retainerId", static_cast<double>(hired.retainerId) } });
    }
    if (isPlayer && name == "transferRetainerItem")
    {
        return impl_->TransferRetainerItem(arguments);
    }
    if (isPlayer && name == "discardRetainerItem")
    {
        return impl_->DiscardRetainerItem(arguments);
    }
    if (isPlayer && name == "retainerTradeSnapshot")
    {
        return impl_->RetainerTradeSnapshot();
    }
    if (isPlayer && name == "getRetainerBazaarModeling")
    {
        // 1 on, 0 off, nil without a summoned retainer or a readable row.
        if (!arguments.empty() || !session.currentSpawnedRetainer.has_value())
        {
            return LuaHandleValue();
        }
        const std::optional<bool> enabled = GetRetainerBazaarModeling(character->id, session.currentSpawnedRetainer->retainerId);
        return enabled.has_value() ? LuaHandleValue(*enabled ? 1.0 : 0.0) : LuaHandleValue();
    }
    if (isPlayer && name == "setRetainerBazaarModeling")
    {
        const auto mode = arguments.size() == 1U ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        if (!mode || *mode > 1U || !session.currentSpawnedRetainer.has_value())
        {
            return LuaHandleValue(false);
        }
        return LuaHandleValue(SetRetainerBazaarModeling(character->id, session.currentSpawnedRetainer->retainerId, *mode == 1U));
    }
    if (isPlayer && name == "releaseRetainer")
    {
        // Releases the retainer summoned for this player; the script despawns it
        // after an applied result.
        if (!arguments.empty() || !session.currentSpawnedRetainer.has_value())
        {
            return MakeHandleTable({ { "applied", false }, { "error", arguments.empty() ? "not_summoned" : "invalid_request" }, { "outcome", "not_saved" } });
        }
        // A transfer awaiting reconciliation needs the retainer's row to lock.
        if (session.pendingRetainerTransfer || impl_->unknownTransfer)
        {
            return MakeHandleTable({ { "applied", false }, { "error", "transfer_pending" }, { "outcome", "not_saved" } });
        }
        const RetainerReleaseResult released = ReleaseRetainer(character->id, session.currentSpawnedRetainer->retainerId);
        // An unknown result sends nothing; the next login's fresh load corrects it.
        if (released.Saved())
        {
            // The deleted retainer leaves with its binding, whatever the script does next.
            impl_->Record(LuaHandleKey::Entity(key), "despawnRetainer", {});
            impl_->Record(LuaHandleKey::Entity(key), "refreshRetainerRoster", {});
        }
        return MakeHandleTable({ { "applied", released.Saved() },
                                 { "error", std::string(ToString(released.error)) },
                                 { "outcome", std::string(ToString(released.resultCode)) } });
    }

    return {};
}

ArmResult CallEntityScope::CallRetainerSpawnArm() const
{
    if (isPlayer && name == "spawnRetainer")
    {
        // The native spawn applies after this dispatch. Its actor id is fixed by
        // the zone, so the script gets the retainer handle now.
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        if (arguments.size() != 2U || !HandleEntityActorId(arguments[0]) || !AsHandleUnsigned<std::uint32_t>(arguments[1]))
        {
            return LuaHandleValue();
        }
        const std::uint32_t retainerActorId = MakeNpcActorId(impl_->context.zoneId, kRetainerActorNumber);
        impl_->pendingRetainerActorId       = retainerActorId;
        return LuaHandleValue::Reference(LuaHandleKey::Entity({ retainerActorId }));
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSpawnRetainerAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> bellActorId =
        ReadActorIdArgument(call.arguments, 0);
    std::optional<std::uint32_t> retainerIndex =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!bellActorId.has_value() || !retainerIndex.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::SpawnRetainer;
    action.actorId       = *bellActorId;
    action.retainerIndex = *retainerIndex;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeDespawnRetainerAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (!call.arguments.empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::DespawnRetainer;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeRefreshRetainerRosterAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    if (!call.arguments.empty())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::RefreshRetainerRoster;
    return action;
}

// Applies the retainer transfers a script saved this dispatch into the live
// session and queues the package updates the open widget refreshes from. The
// rows have already changed, so this runs whether or not the rest of the
// dispatch succeeds. A transfer whose save reply was lost stays with the
// session and holds its inventory until the stored rows decide it; the first
// reconciliation runs now and the runtime's reload tick repeats it.
void ApplySavedRetainerTransfers(MapSession& session, const std::shared_ptr<MapLuaHandleResolver>& resolver)
{
    if (!resolver || !session.character.has_value())
    {
        return;
    }
    for (const std::shared_ptr<const RetainerTransferTransaction>& transaction : resolver->SavedRetainerTransfers())
    {
        RetainerStorage held;
        held.retainerId = transaction->retainerId;
        held.itemPackages.push_back(transaction->retainerBefore);
        ApplyRetainerTransfer(*session.character, held, *transaction);

        const std::uint32_t                             retainerActorId = session.currentSpawnedRetainer.has_value() ? session.currentSpawnedRetainer->actorId : 0U;
        std::optional<std::vector<protocol::SubPacket>> sends           = BuildRetainerTransferPackets(*session.character, retainerActorId, *transaction);
        if (!sends.has_value())
        {
            ShowWarningFmt("retainer transfer saved for character {} but its package update could not be built", transaction->characterId);
            continue;
        }
        session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(sends->begin()), std::make_move_iterator(sends->end()));
    }
    if (std::shared_ptr<RetainerTransferTransaction> unknown = resolver->UnknownRetainerTransfer())
    {
        session.pendingRetainerTransfer        = std::move(unknown);
        session.pendingRetainerTransferActorId = session.currentSpawnedRetainer.has_value() ? session.currentSpawnedRetainer->actorId : 0U;
        session.airshipInventoryStatus         = AirshipInventoryStatus::CacheResyncRequired;
        std::vector<protocol::SubPacket> sends = ReconcileRetainerTransfer(session);
        session.pendingClientSends.insert(session.pendingClientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    }
}

} // namespace bahamut::map
