#include "map_runtime.h"

#include "actor/attribute_medicine.h"
#include "actor/static_actors.h"
#include "ai/helpers/target_find.h"
#include "battle/raise.h"
#include "crafting/crafting_facility.h"
#include "crafting/synthesis_persistence.h"
#include "data/enums/action.h"
#include "data/enums/command.h"
#include "data/enums/consumable_rules.h"
#include "data/enums/modifier.h"
#include "data/enums/status_effect.h"
#include "hash/murmur2.h"
#include "inventory/item_persistence.h"
#include "inventory/timed_item_effect.h"
#include "lua/lua_command.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x0131_end_event.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"
#include "utils/mobutils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

// 0x0179 carries ids only, so from the first slot that changes hands or takes an
// applied row, each slot is resent with its shown time. No `before` clears and resends all.
bool appendMovedStatusSlots(std::vector<protocol::SubPacket>&      sends,
                            const std::uint32_t                    actorId,
                            std::span<const CharacterStatusEffect> before,
                            std::span<const CharacterStatusEffect> after,
                            const StatusEffectContainer&           live,
                            const std::uint64_t                    now,
                            std::span<const std::uint32_t>         appliedIds,
                            const std::uint64_t                    appliedAt)
{
    std::vector<std::uint16_t> held;
    for (const auto& row : before)
    {
        if (const auto clientId = row.PresentedStatusId())
        {
            held.push_back(*clientId);
        }
    }
    std::uint16_t slot  = 0U;
    bool          moved = false;
    for (const auto& row : after)
    {
        const auto clientId = row.PresentedStatusId();
        if (!clientId)
        {
            continue;
        }
        const bool applied = std::find(appliedIds.begin(), appliedIds.end(), row.statusId) != appliedIds.end();
        moved              = moved || applied || slot >= held.size() || held[slot] != *clientId;
        if (moved)
        {
            // An applied row is not live yet, or the container still has the instance it replaces.
            const auto shown = applied ? StatusShownTime(StatusEffect::FromCharacterRow(row, appliedAt))
                                       : StatusShownTime(&live, row, now);
            auto       plan  = before.empty() || (slot < held.size() && held[slot] != *clientId)
                                   ? BuildActorStatusReplacementPlan(actorId, slot, *clientId, shown)
                                   : BuildActorStatusUpdatePlan(actorId, slot, *clientId, shown);
            if (!plan.Succeeded())
            {
                return false;
            }
            for (auto& entry : plan.entries)
            {
                if (!entry.packet)
                {
                    return false;
                }
                sends.push_back(std::move(*entry.packet));
            }
        }
        ++slot;
    }
    return true;
}

// Removes the one unit at an exact bag slot, identified by its instance.
InventoryOperation exactSlotDebit(const std::uint16_t packageId, const std::uint16_t slot, const CharacterInventoryItem& item)
{
    InventoryOperation debit;
    debit.kind         = InventoryOperationKind::RemoveItemAtSlot;
    debit.packageId    = packageId;
    debit.slot         = slot;
    debit.serverItemId = item.serverItemId;
    debit.itemId       = item.itemId;
    debit.quantity     = 1U;
    debit.quality      = item.quality;
    return debit;
}

// xivl-captures:studies/elemen-consumable-effects/derived/medicine-effects.csv:42-43
std::optional<CharacterStatusEffect> enmityMedicineStatus(const std::uint32_t itemId, const std::uint8_t quality)
{
    // xivl-client-data:manifests/tables.json status.csv:110,214 supplies substitute medicine
    // statuses 223087 and 223192. The status id supplies the sign.
    const auto* rule = FindMedicineItemRule(itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Enmity)
    {
        return std::nullopt;
    }
    const bool highQuality = IsHighQualityConsumable(quality);
    return CharacterStatusEffect{ rule->statusId,
                                  highQuality ? HqConsumableDuration(rule->durationSeconds) : rule->durationSeconds,
                                  highQuality ? HqConsumableAmount(rule->magnitude, HqConsumableEffectPercent(itemId)) : rule->magnitude,
                                  0U,
                                  1U,
                                  0U };
}

// Protect and Protect II are one family; Protect replaces a held Protect II.
constexpr std::uint32_t kProtect2StatusId = 223239U;

// A medicine decides the catalog overwrite rule when it is pending. The
// live instance carries the current magnitude (a partial absorb lowers it);
// the stored row stands in when no live instance exists. Durations are in
// seconds.
bool medicineMayReplaceStatus(
    const StatusEffectCatalog& catalog,
    const MapSession&          holder,
    const std::uint32_t        statusId,
    const std::uint64_t        incomingMagnitude,
    const std::uint32_t        incomingDuration)
{
    const std::uint32_t rawId = statusId >= kCharacterStatusEffectIdBase ? statusId - kCharacterStatusEffectIdBase : statusId;
    if (const StatusEffect* live = holder.statusEffects.Get(ToEffectId(rawId)))
    {
        return ReplacementAllowed(
            catalog.FindAddPolicy(statusId), live->magnitude, live->ToCharacterRow().duration, incomingMagnitude, incomingDuration);
    }
    if (holder.character)
    {
        for (const auto& row : holder.character->statusEffects)
        {
            if (row.statusId == statusId)
            {
                return ReplacementAllowed(
                    catalog.FindAddPolicy(statusId), row.magnitude, row.duration, incomingMagnitude, incomingDuration);
            }
        }
    }
    return true;
}

// The modifier total the status's gain hook recorded for the holder; zero when
// no record exists.
std::int64_t statusModifierContribution(const MapSession& holder, const std::uint32_t statusId)
{
    const std::uint32_t rawId = statusId >= kCharacterStatusEffectIdBase ? statusId - kCharacterStatusEffectIdBase : statusId;
    const auto          found = holder.statusModifierRecords.find(rawId);
    std::int64_t        total = 0;
    if (found != holder.statusModifierRecords.end())
    {
        for (const MapActorModifierState& delta : found->second.deltas)
        {
            total += delta.value;
        }
    }
    return total;
}

} // namespace

MapLuaResourceMedicineHandler MapRuntimeInventory::MakeResourceMedicineHandlerForSession(MapSession& source, std::uint32_t owner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto event           = source.resourceMedicineEventGeneration;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    const auto eventParams     = source.currentEventLuaParams;
    const auto target          = source.currentTarget;
    const auto characterId     = source.ActorId();
    return [this, id, generation, worldGeneration, event, eventName, eventType, eventParams, target, characterId, owner](const MapLuaResourceMedicineRequest& request)
    {
        auto* session = runtime_.sessions_.GetSession(id);
        if (!session || !session->character || session->ActorId() != characterId ||
            session->registrationGeneration != generation || session->worldRegistrationGeneration != worldGeneration ||
            session->resourceMedicineEventGeneration != event || owner != (kStaticActorIdBase | static_cast<std::uint32_t>(bahamut::Command::Item)) ||
            session->currentEventName != eventName || session->currentEventType != eventType ||
            session->currentEventLuaParams != eventParams || session->currentTarget != target ||
            session->currentEventOwner != owner || request.actorId != characterId ||
            session->friendlyProtectMedicineSaving || session->cleanseMedicineSaving ||
            request.packageId != kCharacterItemPackageNormal || runtime_.outerGenericVars_ || !runtime_.luaRuntime_)
        {
            return false;
        }
        const auto decoded = DecodeLuaParams(session->currentEventLuaParams);
        if (!decoded.Succeeded() || decoded.arguments.empty())
        {
            return false;
        }
        const auto& ref = decoded.arguments.front();
        if (ref.type != MapLuaRuntimeActionArgumentType::ItemRef || ref.actorId != characterId ||
            ref.itemRefPackageId != request.packageId || ref.itemRefSlot != request.slot)
        {
            return false;
        }
        if (session->tonicMedicineRaisePending || session->cleanseMedicinePending)
        {
            return false;
        }
        const auto prior = resourceMedicines_.find(characterId);
        if (prior != resourceMedicines_.end())
        {
            const auto& record = prior->second;
            if (record->sessionId == id && record->generation == generation && record->event == event)
            {
                return false;
            }
            if (!record->published && record->transaction.state != ResourceMedicineState::Refused &&
                !(record->actionEnded && record->sourceSettled && record->recipientSettled))
            {
                return false;
            }
        }
        if (!AirshipInventoryReady(*session) || session->playerState == PlayerLifeState::KO ||
            session->character->parameters.hp == 0U || session->character->chocobo.mountState != 0U)
        {
            return false;
        }
        const auto* package = FindCharacterItemPackage(*session->character, request.packageId);
        if (!package || request.slot >= package->items.size())
        {
            return false;
        }
        const auto item = package->items[request.slot];
        if (item.serverItemId == 0U || item.quantity == 0U || item.quality == 0U ||
            (item.dealing && (item.dealing->dealingValue != 0U || item.dealing->dealingMode != 0U || item.dealing->bazaarMode != 0U)) ||
            (session->synthesisTransaction && session->synthesisTransaction->transaction.ClaimsItem(item.serverItemId)))
        {
            return false;
        }
        const auto enmity         = request.kind == MapLuaMedicineUseKind::Resource ? enmityMedicineStatus(item.itemId, item.quality) : std::nullopt;
        const bool enmityMedicine = enmity.has_value();
        const auto itemTarget     = CommandTargetId(*session);
        if (!enmityMedicine && request.kind != MapLuaMedicineUseKind::Tonic && request.kind != MapLuaMedicineUseKind::Protect &&
            request.kind != MapLuaMedicineUseKind::Harmful && request.kind != MapLuaMedicineUseKind::Cleanse &&
            itemTarget != 0U && itemTarget != kInvalidActorId && itemTarget != characterId)
        {
            return false;
        }
        auto definition = request.kind == MapLuaMedicineUseKind::Resource
                              ? runtime_.luaRuntime_->FindResourceMedicineData(item.itemId)
                              : std::nullopt;
        if (enmityMedicine)
        {
            // xivl-captures:studies/elemen-consumable-effects/derived/medicine-effects.csv:42-43 (240-second recast).
            definition = MapLuaResourceMedicineDefinition{ 0U, 0U, 0U, 0U, FindMedicineItemRule(item.itemId)->recastSeconds };
        }
        auto       protect   = request.kind == MapLuaMedicineUseKind::Protect
                                   ? runtime_.luaRuntime_->FindProtectMedicineData(item.itemId)
                                   : std::nullopt;
        auto       attribute = request.kind == MapLuaMedicineUseKind::Attribute
                                   ? runtime_.luaRuntime_->FindAttributeMedicineData(item.itemId)
                                   : std::nullopt;
        const auto tonic     = request.kind == MapLuaMedicineUseKind::Tonic
                                   ? runtime_.luaRuntime_->FindTonicMedicineData(item.itemId)
                                   : std::nullopt;
        const auto harmful   = request.kind == MapLuaMedicineUseKind::Harmful
                                   ? runtime_.luaRuntime_->FindHarmfulMedicineData(item.itemId)
                                   : std::nullopt;
        const auto now       = CurrentMillisecondsUtc();
        if (request.kind == MapLuaMedicineUseKind::Cleanse)
        {
            const auto cleanse = runtime_.luaRuntime_->FindCleanseMedicineData(item.itemId);
            if (!cleanse)
            {
                return false;
            }
            const TargetFind targets(runtime_.sessions_, runtime_.mobs_, characterId);
            const auto       selected     = targets.FindSingleTarget(itemTarget,
                                                                     { TargetRelation::Friendly, TargetLife::Alive });
            const auto       sourceHandle = targets.FindSingleTarget(characterId,
                                                                     { TargetRelation::Self, TargetLife::Alive });
            if (!sourceHandle || (selected && selected->kind != TargetKind::Player))
            {
                return false;
            }
            auto* recipient = selected ? runtime_.sessions_.FindSessionByCharacterId(selected->actorId) : session;
            return recipient && StartCleanseMedicineRecord(*session, *recipient, request, item, *cleanse, *sourceHandle, selected ? *selected : *sourceHandle, now);
        }
        if (request.kind == MapLuaMedicineUseKind::Harmful)
        {
            return harmful && StartHarmfulMedicineRecord(*session, request, item, *harmful, now);
        }
        if (tonic)
        {
            return StartTonicMedicineRecord(*session, request, item, *tonic, now);
        }
        if (protect && protect->statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Shell))
        {
            const TargetFind targets(runtime_.sessions_, runtime_.mobs_, characterId);
            const auto       selected     = targets.FindSingleTarget(itemTarget,
                                                                     { TargetRelation::Friendly, TargetLife::Alive });
            const auto       sourceHandle = targets.FindSingleTarget(characterId,
                                                                     { TargetRelation::Self, TargetLife::Alive });
            if (!sourceHandle || (selected && selected->kind != TargetKind::Player))
            {
                return false;
            }
            auto* recipient = selected ? runtime_.sessions_.FindSessionByCharacterId(selected->actorId) : session;
            return recipient && StartFriendlyProtectRecord(*session, *recipient, request, item, *protect, *sourceHandle, selected ? *selected : *sourceHandle, now);
        }
        if (protect)
        {
            const TargetFind targets(runtime_.sessions_, runtime_.mobs_, characterId);
            const auto       selected = targets.FindSingleTarget(itemTarget,
                                                                 { TargetRelation::Friendly, TargetLife::Alive });
            if (selected && selected->kind != TargetKind::Player)
            {
                return false;
            }
            // Only initial selection may fall back; retained handles never retarget.
            if (selected && selected->actorId != characterId)
            {
                auto*      recipient    = runtime_.sessions_.FindSessionByCharacterId(selected->actorId);
                const auto sourceHandle = targets.FindSingleTarget(characterId, { TargetRelation::Self, TargetLife::Alive });
                return recipient && sourceHandle && StartFriendlyProtectRecord(*session, *recipient, request, item, *protect, *sourceHandle, *selected, now);
            }
            if (session->friendlyProtectMedicinePending)
            {
                return false;
            }
        }
        if ((!definition && !protect && !attribute) || now < session->resourceMedicineRecastUntil)
        {
            return false;
        }
        // HQ applies to this use's own copy. The other-recipient paths above
        // take the NQ definition and scale it themselves.
        const bool highQuality = IsHighQualityConsumable(item.quality);
        if (highQuality)
        {
            const auto percent = HqConsumableEffectPercent(item.itemId);
            if (definition)
            {
                definition->hpPercent = HqConsumableAmount(definition->hpPercent, percent);
                definition->hpCap     = HqConsumableAmount(definition->hpCap, percent);
                definition->mpPercent = HqConsumableAmount(definition->mpPercent, percent);
                definition->mpCap     = HqConsumableAmount(definition->mpCap, percent);
            }
            if (protect)
            {
                protect->duration = HqConsumableDuration(protect->duration);
            }
            if (attribute)
            {
                attribute->duration = HqConsumableDuration(attribute->duration);
                for (std::size_t position = 0; position < attribute->attributeCount; ++position)
                {
                    auto& effect   = attribute->attributes[position];
                    effect.percent = HqConsumableAmount(effect.percent, percent);
                    effect.cap     = HqConsumableAmount(effect.cap, percent);
                }
            }
        }
        if (attribute)
        {
            const auto cleanup = runtime_.attributeMedicineExpiries_.find(characterId);
            if (cleanup != runtime_.attributeMedicineExpiries_.end() && cleanup->second.transaction.before.statusId == attribute->statusId)
            {
                return false;
            }
            std::vector<protocol::SubPacket> elapsedSends;
            if (!runtime_.RefreshAttributeMedicineProjection(*session, now, elapsedSends))
            {
                return false;
            }
            runtime_.AppendPendingSessionSends(session->sessionId, std::move(elapsedSends));
        }
        if (protect && !medicineMayReplaceStatus(runtime_.statusEffectCatalog_, *session, static_cast<std::uint32_t>(bahamut::StatusEffect::Protect), FindMedicineItemRule(item.itemId)->magnitude, protect->duration))
        {
            return false; // A stronger Protect stands; the medicine is not spent.
        }
        if (enmity && !medicineMayReplaceStatus(runtime_.statusEffectCatalog_, *session, enmity->statusId, enmity->magnitude, enmity->duration))
        {
            return false;
        }
        auto record                     = std::make_shared<ResourceMedicineRecord>();
        record->sessionId               = id;
        record->generation              = generation;
        record->worldGeneration         = worldGeneration;
        record->event                   = event;
        record->transaction.state       = ResourceMedicineState::Refused;
        resourceMedicines_[characterId] = record;
        record->appliedAt               = now;
        record->recastUntil             = now + static_cast<std::uint64_t>(definition ? definition->recast : protect ? protect->recast
                                                                                                                     : attribute->recast) *
                                                    1000U;
        record->transaction.before      = *session->character;
        const auto increment            = [](std::uint16_t current, std::uint16_t maximum, std::uint32_t percent, std::uint32_t cap)
        {
            if (maximum <= current || percent == 0U)
            {
                return 0U;
            }
            // Preserve the existing native helper's floor-to-zero and cap rule.
            return std::min<std::uint32_t>(maximum - current,
                                           std::min<std::uint32_t>(cap, static_cast<std::uint32_t>(maximum) * percent / 100U));
        };
        const auto& params = session->character->parameters;
        if (definition)
        {
            record->hpIncrement = increment(params.hp, params.hpMax, definition->hpPercent, definition->hpCap);
            record->mpIncrement = increment(params.mp, params.mpMax, definition->mpPercent, definition->mpCap);
        }
        else if (protect)
        {
            record->transaction.protect       = CharacterStatusEffect{ static_cast<std::uint32_t>(bahamut::StatusEffect::Protect), protect->duration, FindMedicineItemRule(item.itemId)->magnitude, 0U, 1U, 0U };
            const auto* live                  = session->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) - kCharacterStatusEffectIdBase));
            record->protectInstanceGeneration = live ? live->instanceGeneration : 0U;
            record->protectContribution       = statusModifierContribution(*session, static_cast<std::uint32_t>(bahamut::StatusEffect::Protect));
        }
        if (attribute)
        {
            MapSession quote = *session;
            if (!runtime_.RecalculateCharacterStats(*quote.character, now))
            {
                return false;
            }
            const auto* family = FindAttributeMedicineFamily(attribute->statusId);
            if (!family || attribute->attributeCount != (family->secondaryModifier ? 2U : 1U))
            {
                return false;
            }
            const auto               index    = static_cast<std::size_t>(family - kAttributeMedicineFamilies.data());
            const auto&              previous = quote.character->attributeMedicineBonuses[index];
            AttributeMedicineAmounts amounts{};
            for (std::size_t position = 0; position < attribute->attributeCount; ++position)
            {
                const auto& effect = attribute->attributes[position];
                const auto  field  = PlayerFoodParameter(quote.character->parameters, effect.modifierId);
                const auto  own    = position == 0U ? previous.primaryApplied : previous.secondaryApplied;
                if (!field || *field < own)
                {
                    return false;
                }
                const auto amount = AttributeMedicinePercentAmount(static_cast<std::uint16_t>(*field - own), effect.percent, effect.cap);
                if (position == 0U)
                {
                    amounts.primary = amount;
                }
                else
                {
                    amounts.secondary = amount;
                }
            }
            record->transaction.attribute = MakeAttributeMedicineRow(attribute->statusId, amounts, now, highQuality);
            if (!record->transaction.attribute)
            {
                return false;
            }
        }
        if (enmity)
        {
            record->transaction.attribute = enmity;
        }
        if (record->transaction.attribute)
        {
            const auto statusId = record->transaction.attribute->statusId;
            for (const auto& row : session->character->statusEffects)
            {
                if (row.statusId == statusId)
                {
                    if (record->attributeBefore || (attribute && !DecodeAttributeMedicineRow(row)))
                    {
                        return false;
                    }
                    record->attributeBefore = row;
                }
            }
            const auto* live                    = session->statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
            record->attributeInstanceGeneration = live ? live->instanceGeneration : 0U;
        }
        if (!protect && !attribute && !enmityMedicine && record->hpIncrement == 0U && record->mpIncrement == 0U)
        {
            return false;
        }
        MapSession               copy  = *session;
        const InventoryOperation debit = exactSlotDebit(request.packageId, request.slot, item);
        const auto               plan  = ApplyInventoryOperations(*copy.character, characterId, std::span(&debit, 1));
        if (!plan.Succeeded() || !plan.Changed() ||
            (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(*copy.character)))
        {
            return false;
        }
        record->transaction.after     = *copy.character;
        record->transaction.changes   = plan.stateChanges;
        record->transaction.medicated = { static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated), kMedicatedMarkerSeconds, 0U, 0U, 1U, 0U };
        copy.SetHp(params.hp + record->hpIncrement);
        copy.character->parameters.mp = static_cast<std::uint16_t>(params.mp + record->mpIncrement);
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        copy.character->statusEffects.push_back(record->transaction.medicated);
        if (record->transaction.protect)
        {
            std::erase_if(copy.character->statusEffects, [](const auto& row)
                          {
                              return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) || row.statusId == kProtect2StatusId;
                          });
            copy.character->statusEffects.push_back(*record->transaction.protect);
        }
        if (record->transaction.attribute)
        {
            const auto& row = *record->transaction.attribute;
            std::erase_if(copy.character->statusEffects, [&](const auto& old)
                          {
                              return old.statusId == row.statusId;
                          });
            copy.character->statusEffects.push_back(row);
            if (attribute && !runtime_.RecalculateCharacterStats(*copy.character, now))
            {
                return false;
            }
            CopyPlayerParametersToBattleEntity(copy.character->parameters, copy);
        }
        std::vector<protocol::SubPacket> pending;
        if (attribute && !runtime_.AppendPlayerStatProperties(pending, copy))
        {
            return false;
        }
        const auto& preparedParams = copy.character->parameters;
        if ((record->transaction.attribute && !protocol::map::BuildUnknown0xDAPacket(characterId, 0x05FA1001U)) ||
            !BuildActorStatusSnapshotPacket(characterId, copy.character->statusEffects) ||
            !AppendCharaStateAtQuicklyForAll(pending, characterId, preparedParams.hp, preparedParams.hpMax, preparedParams.mp, preparedParams.mpMax, preparedParams.tp))
        {
            record->transaction.state = ResourceMedicineState::Refused;
            return false;
        }
        record->transaction.state                 = ResourceMedicineState::Pending;
        resourceMedicines_[characterId]           = record;
        session->resourceMedicineInventoryUnknown = true;
        static_cast<void>(RetryResourceMedicineRecord(record));
        return record->published;
    };
}

namespace
{

bool sameMedicineOwnedInventory(const CharacterCore& left, const CharacterCore& right)
{
    if (left.itemPackages.size() != right.itemPackages.size() ||
        left.activeEquipment.classId != right.activeEquipment.classId ||
        left.activeEquipment.entries.size() != right.activeEquipment.entries.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < left.itemPackages.size(); ++i)
    {
        const auto& a = left.itemPackages[i];
        const auto& b = right.itemPackages[i];
        if (a.packageId != b.packageId || a.items.size() != b.items.size())
        {
            return false;
        }
        for (std::size_t j = 0; j < a.items.size(); ++j)
        {
            if (!SameBazaarListing(a.items[j], b.items[j]))
            {
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < left.activeEquipment.entries.size(); ++i)
    {
        const auto& a = left.activeEquipment.entries[i];
        const auto& b = right.activeEquipment.entries[i];
        if (std::tie(a.equipSlot, a.serverItemId, a.itemId, a.normalItemIndex) !=
            std::tie(b.equipSlot, b.serverItemId, b.itemId, b.normalItemIndex))
        {
            return false;
        }
    }
    return true;
}

} // namespace

bool MapRuntimeInventory::TonicMedicineSourceMatches(const MapSession&             source,
                                                     const ResourceMedicineRecord& record,
                                                     const bool                    applied)
{
    if (!source.character || !record.tonic ||
        !sameMedicineOwnedInventory(*source.character, applied ? record.transaction.after : record.transaction.before))
    {
        return false;
    }
    std::optional<CharacterStatusEffect> observed;
    for (const auto& row : source.character->statusEffects)
    {
        if (row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated))
        {
            if (observed)
            {
                return false;
            }
            observed = row;
        }
    }
    const auto expected = applied ? std::optional(record.transaction.medicated) : record.tonic->sourceMedicatedBefore;
    if (observed.has_value() != expected.has_value() || (observed &&
                                                         std::tie(observed->statusId, observed->duration, observed->magnitude, observed->tick, observed->tier, observed->extra) !=
                                                             std::tie(expected->statusId, expected->duration, expected->magnitude, expected->tick, expected->tier, expected->extra)))
    {
        return false;
    }
    const auto* live = source.statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
    return (live ? live->instanceGeneration : 0U) == (applied
                                                          ? record.tonic->appliedSourceMedicatedGeneration
                                                          : record.tonic->sourceMedicatedGeneration);
}

bool MapRuntimeInventory::TonicMedicineParticipantsMatch(const ResourceMedicineRecord& record,
                                                         MapSession*&                  source,
                                                         MapSession*&                  recipient,
                                                         const bool                    applied)
{
    source    = runtime_.sessions_.GetSession(record.sessionId);
    recipient = record.tonic ? runtime_.sessions_.GetSession(record.tonic->recipientSessionId) : nullptr;
    if (!source || !recipient || !source->character || !recipient->character || !record.tonic ||
        source->ActorId() != record.transaction.before.id ||
        source->registrationGeneration != record.generation || source->worldRegistrationGeneration != record.worldGeneration ||
        recipient->ActorId() != record.tonic->pending.characterId ||
        recipient->registrationGeneration != record.tonic->recipientGeneration ||
        recipient->worldRegistrationGeneration != record.tonic->recipientWorldGeneration)
    {
        return false;
    }
    const auto& outcome = *record.tonic;
    const auto  context = [&](const MapSession& participant)
    {
        return participant.character->EffectiveZoneId() == outcome.zoneId &&
               participant.currentContentGroupId == outcome.contentGroupId &&
               participant.character->currentContentInstanceId == outcome.contentInstanceId &&
               participant.character->currentPrivateArea == outcome.privateArea &&
               participant.character->currentPrivateAreaType == outcome.privateAreaType;
    };
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, source->ActorId());
    return context(*source) && context(*recipient) &&
           targets.IsValidTarget(outcome.sourceHandle, { TargetRelation::Self, TargetLife::Alive }) &&
           targets.IsValidTarget(outcome.recipientHandle,
                                 { TargetRelation::Friendly, applied ? TargetLife::Alive : TargetLife::Dead }) &&
           TonicMedicineSourceMatches(*source, record, applied) &&
           MapRuntime::TonicRaiseOwnedStateMatches(*recipient, outcome.pending, applied, applied ? outcome.appliedWeaknessGeneration : outcome.pending.weaknessGeneration, applied ? outcome.appliedBrinkGeneration : outcome.pending.brinkGeneration);
}

void MapRuntimeInventory::ReleaseTonicMedicineHolds(const ResourceMedicineRecord& record)
{
    if (auto* source = runtime_.sessions_.GetSession(record.sessionId); source && source->character &&
                                                                        source->ActorId() == record.transaction.before.id && source->registrationGeneration == record.generation &&
                                                                        source->worldRegistrationGeneration == record.worldGeneration)
    {
        source->resourceMedicineInventoryUnknown = false;
    }
    if (record.tonic)
    {
        if (auto* recipient = runtime_.sessions_.GetSession(record.tonic->recipientSessionId); recipient && recipient->character &&
                                                                                               recipient->ActorId() == record.tonic->pending.characterId &&
                                                                                               recipient->registrationGeneration == record.tonic->recipientGeneration &&
                                                                                               recipient->worldRegistrationGeneration == record.tonic->recipientWorldGeneration)
        {
            recipient->tonicMedicineRaisePending = false;
        }
    }
}

bool MapRuntimeInventory::StartTonicMedicineRecord(MapSession&                          source,
                                                   const MapLuaResourceMedicineRequest& request,
                                                   const CharacterInventoryItem&        item,
                                                   const MapLuaTonicMedicineDefinition& definition,
                                                   const std::uint64_t                  now)
{
    const auto  sourceId = source.ActorId();
    const auto  targetId = CommandTargetId(source);
    const auto* rule     = FindMedicineItemRule(item.itemId);
    if (rule == nullptr || rule->family != MedicineUseFamily::Tonic || definition.recast != rule->recastSeconds ||
        now < source.tonicMedicineRecastUntil || targetId == 0U || targetId == kInvalidActorId || targetId == sourceId)
    {
        return false;
    }
    for (const auto& [ownerId, pending] : resourceMedicines_)
    {
        if ((ownerId == targetId || (pending->transaction.tonic && pending->transaction.tonic->after.characterId == targetId)) &&
            !pending->published && pending->transaction.state != ResourceMedicineState::Refused &&
            !(pending->actionEnded && pending->sourceSettled && pending->recipientSettled))
        {
            return false;
        }
    }
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, sourceId);
    const auto       sourceHandle    = targets.FindSingleTarget(sourceId, { TargetRelation::Self, TargetLife::Alive });
    const auto       recipientHandle = targets.FindSingleTarget(targetId, { TargetRelation::Friendly, TargetLife::Dead });
    auto*            recipient       = runtime_.sessions_.FindSessionByCharacterId(targetId);
    if (!sourceHandle || !recipientHandle || sourceHandle->kind != TargetKind::Player ||
        recipientHandle->kind != TargetKind::Player || !recipient || !recipient->character ||
        recipient->playerState != PlayerLifeState::KO || recipient->tonicMedicineRaisePending || recipient->foodUseSaving ||
        recipient->cleanseMedicineSaving ||
        source.currentContentGroupId != recipient->currentContentGroupId ||
        !runtime_.ItemUseTargetInRange(source, *recipient))
    {
        return false;
    }
    const auto pending = runtime_.PrepareInPlaceTonicRaise(*recipient, now);
    if (!pending.ko || !pending.namedRowsUnique || pending.hpMaxAfter == 0U ||
        pending.hpMaxAfter > std::numeric_limits<std::int16_t>::max() ||
        pending.mpMaxAfter > std::numeric_limits<std::int16_t>::max())
    {
        return false;
    }
    auto record                      = std::make_shared<ResourceMedicineRecord>();
    record->sessionId                = source.sessionId;
    record->generation               = source.registrationGeneration;
    record->worldGeneration          = source.worldRegistrationGeneration;
    record->event                    = source.resourceMedicineEventGeneration;
    record->appliedAt                = now;
    record->recastUntil              = now + static_cast<std::uint64_t>(definition.recast) * 1000U;
    record->transaction.before       = *source.character;
    record->transaction.state        = ResourceMedicineState::Refused;
    auto& outcome                    = record->tonic.emplace();
    outcome.recipientSessionId       = recipient->sessionId;
    outcome.recipientGeneration      = recipient->registrationGeneration;
    outcome.recipientWorldGeneration = recipient->worldRegistrationGeneration;
    outcome.sourceHandle             = *sourceHandle;
    outcome.recipientHandle          = *recipientHandle;
    outcome.zoneId                   = source.character->EffectiveZoneId();
    outcome.contentGroupId           = source.currentContentGroupId;
    outcome.contentInstanceId        = source.character->currentContentInstanceId;
    outcome.privateArea              = source.character->currentPrivateArea;
    outcome.privateAreaType          = source.character->currentPrivateAreaType;
    outcome.pending                  = pending;
    for (const auto& row : source.character->statusEffects)
    {
        if (row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated))
        {
            if (outcome.sourceMedicatedBefore)
            {
                return false;
            }
            outcome.sourceMedicatedBefore = row;
        }
    }
    const auto* medicated             = source.statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
    outcome.sourceMedicatedGeneration = medicated ? medicated->instanceGeneration : 0U;
    record->transaction.tonic.emplace(TonicRecipientOutcome{
        { pending.characterId, static_cast<std::int16_t>(pending.hpMaxAfter), static_cast<std::int16_t>(pending.mpAfter), pending.mainSkill, protocol::map::kSetActorStatePassive, pending.weaknessAfter, pending.brinkAfter }, std::nullopt });
    MapSession               copy  = source;
    const InventoryOperation debit = exactSlotDebit(request.packageId, request.slot, item);
    const auto               plan  = ApplyInventoryOperations(*copy.character, sourceId, std::span(&debit, 1));
    if (!plan.Succeeded() || !plan.Changed() || (source.synthesisTransaction && !source.synthesisTransaction->transaction.PreservesClaims(*copy.character)))
    {
        return false;
    }
    record->transaction.changes   = plan.stateChanges;
    record->transaction.medicated = { static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated), kMedicatedMarkerSeconds, 0U, 0U, 1U, 0U };
    std::erase_if(copy.character->statusEffects, [](const auto& row)
                  {
                      return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                  });
    copy.character->statusEffects.push_back(record->transaction.medicated);
    record->transaction.after = *copy.character;
    std::vector<protocol::SubPacket> sourceSends;
    if (!BuildInventoryResync(sourceId, *copy.character, *source.character, sourceSends) ||
        !BuildActorStatusSnapshotPacket(sourceId, copy.character->statusEffects) ||
        !protocol::map::BuildUnknown0xDAPacket(sourceId, 0x05FA1001U) ||
        !runtime_.PrepareTonicRaisePresentation(*recipient, pending))
    {
        return false;
    }
    MapSession* currentSource    = nullptr;
    MapSession* currentRecipient = nullptr;
    if (!TonicMedicineParticipantsMatch(*record, currentSource, currentRecipient, false))
    {
        return false;
    }
    record->transaction.state                       = ResourceMedicineState::Pending;
    resourceMedicines_[sourceId]                    = record;
    currentSource->resourceMedicineInventoryUnknown = true;
    currentRecipient->tonicMedicineRaisePending     = true;
    static_cast<void>(RetryResourceMedicineRecord(record));
    return record->published;
}

bool MapRuntimeInventory::RetryTonicMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->tonic || !record->transaction.tonic)
    {
        return false;
    }
    if (const auto* current = runtime_.sessions_.GetSession(record->tonic->recipientSessionId);
        current && current->character && current->ActorId() == record->tonic->pending.characterId &&
        current->registrationGeneration == record->tonic->recipientGeneration &&
        current->worldRegistrationGeneration == record->tonic->recipientWorldGeneration &&
        (current->foodUseSaving || current->cleanseMedicineSaving || current->resourceMedicineSaving))
    {
        return false;
    }
    MapSession* source    = nullptr;
    MapSession* recipient = nullptr;
    if (record->transaction.state == ResourceMedicineState::Pending &&
        !TonicMedicineParticipantsMatch(*record, source, recipient, false))
    {
        return false;
    }
    if (record->transaction.state != ResourceMedicineState::Saved)
    {
        const auto setSaving = [&](bool saving)
        {
            if (auto* current = runtime_.sessions_.GetSession(record->sessionId); current && current->character &&
                                                                                  current->ActorId() == record->transaction.before.id && current->registrationGeneration == record->generation &&
                                                                                  current->worldRegistrationGeneration == record->worldGeneration)
            {
                current->resourceMedicineSaving = saving;
            }
            if (auto* current = runtime_.sessions_.GetSession(record->tonic->recipientSessionId); current && current->character &&
                                                                                                  current->ActorId() == record->tonic->pending.characterId &&
                                                                                                  current->registrationGeneration == record->tonic->recipientGeneration &&
                                                                                                  current->worldRegistrationGeneration == record->tonic->recipientWorldGeneration)
            {
                current->tonicMedicineSaving = saving;
            }
        };
        setSaving(true);
        GenericVarScopeExit saving{ [&]
                                    {
                                        setSaving(false);
                                    } };
        // Reload classifies the complete frozen saved tuple before live lookup.
        const auto saved = record->transaction.state == ResourceMedicineState::Pending
                               ? SaveResourceMedicine(*record)
                               : ReadResourceMedicineOutcomeFenced(record->transaction);
        if (saved.resultCode == InventorySaveResult::Saved && saved.character)
        {
            record->savedCharacter = saved.character;
        }
    }
    if (record->transaction.state == ResourceMedicineState::Refused)
    {
        ReleaseTonicMedicineHolds(*record);
        return true;
    }
    if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    if (record->actionEnded)
    {
        return ReconcileEndedTonicMedicine(record);
    }
    const auto originalPresent = [](const MapSession* live, std::uint32_t actorId, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == actorId &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    if (!record->applied &&
        (!originalPresent(runtime_.sessions_.GetSession(record->sessionId), record->transaction.before.id, record->generation, record->worldGeneration) ||
         !originalPresent(runtime_.sessions_.GetSession(record->tonic->recipientSessionId), record->tonic->pending.characterId, record->tonic->recipientGeneration, record->tonic->recipientWorldGeneration)))
    {
        // End the action before data hydration; these bits never claim old
        // action application or publication on a surviving or new registration.
        record->actionEnded = true;
        return ReconcileEndedTonicMedicine(record);
    }
    if (!TonicMedicineParticipantsMatch(*record, source, recipient, record->applied))
    {
        return false;
    }
    auto& outcome = *record->tonic;
    if (!record->applied)
    {
        MapSession copy = *source;
        ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        copy.character->statusEffects.push_back(record->transaction.medicated);
        std::vector<protocol::SubPacket> sourceSends;
        auto                             status          = BuildActorStatusSnapshotPacket(source->ActorId(), copy.character->statusEffects);
        auto                             animation       = protocol::map::BuildUnknown0xDAPacket(source->ActorId(), 0x05FA1001U);
        auto                             presentation    = runtime_.PrepareTonicRaisePresentation(*recipient, outcome.pending);
        MapSession                       raised          = *recipient;
        const auto                       applicationTime = CurrentMillisecondsUtc();
        if (!status || !animation || !presentation ||
            !runtime_.ApplyInPlaceTonicRaiseData(raised, outcome.pending, applicationTime) ||
            !runtime_.AppendPlayerStatProperties(presentation->statSends, raised) ||
            !BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sourceSends))
        {
            return false;
        }
        sourceSends.push_back(std::move(*status));
        if (!appendMovedStatusSlots(sourceSends, source->ActorId(), source->character->statusEffects, copy.character->statusEffects, source->statusEffects, applicationTime, std::array{ record->transaction.medicated.statusId }, record->appliedAt))
        {
            return false;
        }
        sourceSends.push_back(std::move(*animation));
        outcome.sourceSends  = std::move(sourceSends);
        outcome.presentation = std::move(presentation);
        // All packet builders and both PRE fences precede the first live write.
        if (!runtime_.ApplyInPlaceTonicRaise(*recipient, outcome.pending, applicationTime))
        {
            return false;
        }
        ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
        std::erase_if(source->character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        source->character->statusEffects.push_back(record->transaction.medicated);
        source->statusEffects.Add(StatusEffect::FromCharacterRow(record->transaction.medicated, record->appliedAt));
        source->tonicMedicineRecastUntil         = record->recastUntil;
        const auto* sourceStatus                 = source->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
        const auto* weakness                     = recipient->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness) - kCharacterStatusEffectIdBase));
        const auto* brink                        = recipient->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath) - kCharacterStatusEffectIdBase));
        outcome.appliedSourceMedicatedGeneration = sourceStatus ? sourceStatus->instanceGeneration : 0U;
        outcome.appliedWeaknessGeneration        = weakness ? weakness->instanceGeneration : 0U;
        outcome.appliedBrinkGeneration           = brink ? brink->instanceGeneration : 0U;
        record->applied                          = true;
        ReleaseTonicMedicineHolds(*record);
        runtime_.RefreshLuaPlayersInWorld();
    }
    if (!outcome.presentation || !TonicMedicineParticipantsMatch(*record, source, recipient, true))
    {
        return false;
    }
    runtime_.MirrorPeerVisibleSends(source->sessionId, outcome.sourceSends);
    runtime_.AppendPendingSessionSends(source->sessionId, std::move(outcome.sourceSends));
    auto& presentation = *outcome.presentation;
    // Statuses reach only the party, so they stay out of the mirrored lists and no wear-off row shows twice.
    runtime_.MirrorPeerVisibleSends(recipient->sessionId, presentation.recipientSends);
    runtime_.FanStatusToParty(recipient->ActorId(), presentation.statusSends);
    runtime_.MirrorPeerVisibleSends(recipient->sessionId, presentation.statSends);
    runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(presentation.recipientSends));
    runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(presentation.statusSends));
    runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(presentation.statSends));
    record->published = true;
    return true;
}

std::optional<std::vector<protocol::SubPacket>> MapRuntimeInventory::PrepareTonicRecipientDataResync(
    const MapSession& recipient, const InPlaceRaisePreparation& pending, const bool alreadySettled, const std::uint64_t now)
{
    if (!recipient.character)
    {
        return std::nullopt;
    }
    auto           rows       = recipient.character->statusEffects;
    constexpr auto weaknessId = static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
    constexpr auto brinkId    = static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);
    if (!alreadySettled)
    {
        const auto project = [&](std::uint32_t id, const std::optional<CharacterStatusEffect>& selected)
        {
            const auto found = std::find_if(rows.begin(), rows.end(), [id](const auto& row)
                                            {
                                                return row.statusId == id;
                                            });
            if (!selected)
            {
                std::erase_if(rows, [id](const auto& row)
                              {
                                  return row.statusId == id;
                              });
            }
            else if (found == rows.end())
            {
                rows.push_back(*selected);
            }
            else
            {
                *found = *selected;
            }
        };
        project(weaknessId, pending.weaknessAfter);
        project(brinkId, pending.brinkAfter);
    }
    auto status = BuildActorStatusSnapshotPacket(pending.characterId, rows);
    auto state  = protocol::map::BuildSetActorStatePacket(pending.characterId,
                                                          protocol::map::kSetActorStatePassive,
                                                          protocol::map::kSetActorSubStateNone);
    if (!status || !state)
    {
        return std::nullopt;
    }
    std::vector<protocol::SubPacket> sends;
    sends.push_back(std::move(*state));
    sends.push_back(std::move(*status));
    const auto penaltyId = pending.penalty.status == RaisePenaltyStatus::None           ? 0U
                           : pending.penalty.status == RaisePenaltyStatus::BrinkOfDeath ? brinkId
                                                                                        : weaknessId;
    if (!appendMovedStatusSlots(sends, pending.characterId, {}, rows, recipient.statusEffects, now, std::array{ penaltyId }, pending.pendingAt))
    {
        return std::nullopt;
    }
    MapSession raised = recipient;
    if ((!alreadySettled && !runtime_.ApplyInPlaceTonicRaiseData(raised, pending, now)) ||
        !runtime_.AppendPlayerStatProperties(sends, raised))
    {
        return std::nullopt;
    }
    return sends;
}

bool MapRuntimeInventory::ReconcileEndedTonicMedicine(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->tonic || !record->actionEnded || record->applied || record->published ||
        record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    bool                liveChanged = false;
    GenericVarScopeExit refresh{ [&]
                                 {
                                     if (liveChanged)
                                     {
                                         runtime_.RefreshLuaPlayersInWorld();
                                     }
                                 } };
    auto&      outcome         = *record->tonic;
    const auto originalPresent = [](const MapSession* live, std::uint32_t actorId, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == actorId &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    auto* source = runtime_.sessions_.GetSession(record->sessionId);
    if (!originalPresent(source, record->transaction.before.id, record->generation, record->worldGeneration))
    {
        record->sourceSettled = true;
    }
    else if (!record->sourceSettled)
    {
        if (!TonicMedicineSourceMatches(*source, *record, false))
        {
            return false;
        }
        MapSession copy = *source;
        ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        copy.character->statusEffects.push_back(record->transaction.medicated);
        std::vector<protocol::SubPacket> sends;
        auto                             status = BuildActorStatusSnapshotPacket(source->ActorId(), copy.character->statusEffects);
        if (!status || !BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sends))
        {
            return false;
        }
        sends.push_back(std::move(*status));
        if (!appendMovedStatusSlots(sends, source->ActorId(), source->character->statusEffects, copy.character->statusEffects, source->statusEffects, CurrentMillisecondsUtc(), std::array{ record->transaction.medicated.statusId }, record->appliedAt))
        {
            return false;
        }
        ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
        std::erase_if(source->character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        source->character->statusEffects.push_back(record->transaction.medicated);
        source->statusEffects.Add(StatusEffect::FromCharacterRow(record->transaction.medicated, record->appliedAt));
        source->tonicMedicineRecastUntil         = record->recastUntil;
        const auto* medicated                    = source->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
        outcome.appliedSourceMedicatedGeneration = medicated ? medicated->instanceGeneration : 0U;
        record->sourceSettled                    = true;
        source->resourceMedicineInventoryUnknown = false;
        liveChanged                              = true;
        runtime_.AppendPendingSessionSends(source->sessionId, std::move(sends));
    }
    auto* recipient = runtime_.sessions_.GetSession(outcome.recipientSessionId);
    if (!originalPresent(recipient, outcome.pending.characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
    {
        record->recipientSettled = true;
    }
    else if (!record->recipientSettled)
    {
        if (!MapRuntime::TonicRaiseOwnedStateMatches(*recipient, outcome.pending, false, outcome.pending.weaknessGeneration, outcome.pending.brinkGeneration))
        {
            return false;
        }
        const auto applicationTime = CurrentMillisecondsUtc();
        auto       sends           = PrepareTonicRecipientDataResync(*recipient, outcome.pending, false, applicationTime);
        if (!sends || !runtime_.ApplyInPlaceTonicRaiseData(*recipient, outcome.pending, applicationTime))
        {
            return false;
        }
        const auto* weakness                 = recipient->statusEffects.Get(ToEffectId(
            static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness) - kCharacterStatusEffectIdBase));
        const auto* brink                    = recipient->statusEffects.Get(ToEffectId(
            static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath) - kCharacterStatusEffectIdBase));
        outcome.appliedWeaknessGeneration    = weakness ? weakness->instanceGeneration : 0U;
        outcome.appliedBrinkGeneration       = brink ? brink->instanceGeneration : 0U;
        record->recipientSettled             = true;
        recipient->tonicMedicineRaisePending = false;
        liveChanged                          = true;
        runtime_.MirrorPeerVisibleSends(recipient->sessionId, *sends);
        runtime_.FanStatusToParty(recipient->ActorId(), *sends);
        runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(*sends));
    }
    return record->sourceSettled && record->recipientSettled;
}

bool MapRuntimeInventory::FriendlyProtectSourceMatches(const MapSession&             source,
                                                       const ResourceMedicineRecord& record,
                                                       const bool                    applied)
{
    if (!source.character || !record.friendlyStatusEffect ||
        !sameMedicineOwnedInventory(*source.character, applied ? record.transaction.after : record.transaction.before))
    {
        return false;
    }
    if (record.transaction.purpose == ResourceMedicinePurpose::FriendlyShell)
    {
        return true;
    }
    std::optional<CharacterStatusEffect> observed;
    for (const auto& row : source.character->statusEffects)
    {
        if (row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated))
        {
            if (observed)
            {
                return false;
            }
            observed = row;
        }
    }
    const auto expected = applied ? std::optional(record.transaction.medicated) : record.friendlyStatusEffect->sourceMedicatedBefore;
    if (observed.has_value() != expected.has_value() || (observed &&
                                                         std::tie(observed->statusId, observed->duration, observed->magnitude, observed->tick, observed->tier, observed->extra) !=
                                                             std::tie(expected->statusId, expected->duration, expected->magnitude, expected->tick, expected->tier, expected->extra)))
    {
        return false;
    }
    const auto* live = source.statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
    return (live ? live->instanceGeneration : 0U) == (applied
                                                          ? record.friendlyStatusEffect->appliedSourceMedicatedGeneration
                                                          : record.friendlyStatusEffect->sourceMedicatedGeneration);
}

bool MapRuntimeInventory::FriendlyProtectRecipientMatches(const MapSession&             recipient,
                                                          const ResourceMedicineRecord& record,
                                                          const bool                    applied)
{
    if (!recipient.character || !record.friendlyStatusEffect || !record.transaction.friendlyStatusEffect)
    {
        return false;
    }
    const auto&                          outcome  = *record.friendlyStatusEffect;
    const auto                           statusId = record.transaction.friendlyStatusEffect->after.statusId;
    std::optional<CharacterStatusEffect> observed;
    for (const auto& row : recipient.character->statusEffects)
    {
        if (row.statusId == statusId)
        {
            if (observed)
            {
                return false;
            }
            observed = row;
        }
    }
    const auto expected = applied ? std::optional(record.transaction.friendlyStatusEffect->after) : outcome.recipientProtectBefore;
    if (observed.has_value() != expected.has_value() || (observed &&
                                                         std::tie(observed->statusId, observed->duration, observed->magnitude, observed->tick, observed->tier, observed->extra) !=
                                                             std::tie(expected->statusId, expected->duration, expected->magnitude, expected->tick, expected->tier, expected->extra)))
    {
        return false;
    }
    const auto* live = recipient.statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
    return (live ? live->instanceGeneration : 0U) == (applied
                                                          ? outcome.appliedRecipientProtectGeneration
                                                          : outcome.recipientProtectGeneration) &&
           statusModifierContribution(recipient, statusId) ==
               (applied ? outcome.appliedRecipientProtectContribution : outcome.recipientProtectContribution);
}

bool MapRuntimeInventory::FriendlyProtectParticipantsMatch(const ResourceMedicineRecord& record,
                                                           MapSession*&                  source,
                                                           MapSession*&                  recipient,
                                                           const bool                    applied)
{
    source    = runtime_.sessions_.GetSession(record.sessionId);
    recipient = record.friendlyStatusEffect ? runtime_.sessions_.GetSession(record.friendlyStatusEffect->recipientSessionId) : nullptr;
    if (!source || !recipient || !source->character || !recipient->character ||
        !record.friendlyStatusEffect || !record.transaction.friendlyStatusEffect)
    {
        return false;
    }
    const auto& outcome = *record.friendlyStatusEffect;
    const auto  context = [&](const MapSession& participant, std::uint64_t group)
    {
        return participant.character->EffectiveZoneId() == outcome.zoneId &&
               participant.currentContentGroupId == group &&
               participant.character->currentContentInstanceId == outcome.contentInstanceId &&
               participant.character->currentPrivateArea == outcome.privateArea &&
               participant.character->currentPrivateAreaType == outcome.privateAreaType;
    };
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, source->ActorId());
    return source->ActorId() == record.transaction.before.id &&
           source->registrationGeneration == record.generation && source->worldRegistrationGeneration == record.worldGeneration &&
           recipient->ActorId() == record.transaction.friendlyStatusEffect->characterId &&
           recipient->registrationGeneration == outcome.recipientGeneration &&
           recipient->worldRegistrationGeneration == outcome.recipientWorldGeneration &&
           context(*source, outcome.sourceContentGroupId) && context(*recipient, outcome.recipientContentGroupId) &&
           targets.IsValidTarget(outcome.sourceHandle, { TargetRelation::Self, TargetLife::Alive }) &&
           targets.IsValidTarget(outcome.recipientHandle, { TargetRelation::Friendly, TargetLife::Alive }) &&
           FriendlyProtectSourceMatches(*source, record, applied) && FriendlyProtectRecipientMatches(*recipient, record, applied);
}

void MapRuntimeInventory::ReleaseFriendlyProtectHolds(const ResourceMedicineRecord& record)
{
    if (auto* source = runtime_.sessions_.GetSession(record.sessionId); source && source->character &&
                                                                        source->ActorId() == record.transaction.before.id && source->registrationGeneration == record.generation &&
                                                                        source->worldRegistrationGeneration == record.worldGeneration)
    {
        source->resourceMedicineInventoryUnknown      = false;
        source->resourceMedicineShellInventoryPending = false;
    }
    if (record.friendlyStatusEffect && record.transaction.friendlyStatusEffect)
    {
        if (auto* recipient = runtime_.sessions_.GetSession(record.friendlyStatusEffect->recipientSessionId); recipient && recipient->character &&
                                                                                                              recipient->ActorId() == record.transaction.friendlyStatusEffect->characterId &&
                                                                                                              recipient->registrationGeneration == record.friendlyStatusEffect->recipientGeneration &&
                                                                                                              recipient->worldRegistrationGeneration == record.friendlyStatusEffect->recipientWorldGeneration)
        {
            recipient->friendlyProtectMedicinePending  = false;
            recipient->friendlyProtectMedicineStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
        }
    }
}

std::optional<std::vector<protocol::SubPacket>> MapRuntimeInventory::PrepareFriendlyProtectRecipientSends(
    const MapSession& recipient, const CharacterStatusEffect& protect, const std::uint64_t appliedAt)
{
    if (!recipient.character)
    {
        return std::nullopt;
    }
    auto rows = recipient.character->statusEffects;
    std::erase_if(rows, [&](const auto& row)
                  {
                      return row.statusId == protect.statusId ||
                             (protect.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) && row.statusId == kProtect2StatusId);
                  });
    rows.push_back(protect);
    auto status = BuildActorStatusSnapshotPacket(recipient.ActorId(), rows);
    if (!status)
    {
        return std::nullopt;
    }
    std::vector<protocol::SubPacket> sends;
    sends.push_back(std::move(*status));
    if (!appendMovedStatusSlots(sends, recipient.ActorId(), {}, rows, recipient.statusEffects, CurrentMillisecondsUtc(), std::array{ protect.statusId }, appliedAt))
    {
        return std::nullopt;
    }
    return sends;
}

bool MapRuntimeInventory::StartFriendlyProtectRecord(MapSession& source, MapSession& recipient, const MapLuaResourceMedicineRequest& request, const CharacterInventoryItem& item, const MapLuaProtectMedicineDefinition& definition, const ActorHandle sourceHandle, const ActorHandle recipientHandle, const std::uint64_t now)
{
    const bool  shell = definition.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Shell);
    const auto* rule  = FindMedicineItemRule(item.itemId);
    if ((definition.statusId != static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) && definition.statusId != static_cast<std::uint32_t>(bahamut::StatusEffect::Shell)) ||
        !source.character || !recipient.character || (!shell && source.ActorId() == recipient.ActorId()) ||
        rule == nullptr || rule->family != MedicineUseFamily::Protect || rule->statusId != definition.statusId ||
        definition.duration != rule->durationSeconds || definition.recast != rule->recastSeconds ||
        now < source.resourceMedicineRecastUntil || recipient.friendlyProtectMedicinePending ||
        recipient.foodUseSaving || recipient.cleanseMedicineSaving || recipient.resourceMedicineSaving)
    {
        return false;
    }
    const auto recipientOwned = resourceMedicines_.find(recipient.ActorId());
    if (!shell && recipientOwned != resourceMedicines_.end() && recipientOwned->second->transaction.protect &&
        !recipientOwned->second->published && recipientOwned->second->transaction.state != ResourceMedicineState::Refused)
    {
        return false;
    }
    auto record                      = std::make_shared<ResourceMedicineRecord>();
    record->sessionId                = source.sessionId;
    record->generation               = source.registrationGeneration;
    record->worldGeneration          = source.worldRegistrationGeneration;
    record->event                    = source.resourceMedicineEventGeneration;
    record->appliedAt                = now;
    record->recastUntil              = now + static_cast<std::uint64_t>(definition.recast) * 1000U;
    const auto duration              = IsHighQualityConsumable(item.quality) ? HqConsumableDuration(definition.duration) : definition.duration;
    record->transaction.purpose      = shell ? ResourceMedicinePurpose::FriendlyShell : ResourceMedicinePurpose::Medicated;
    record->transaction.before       = *source.character;
    record->transaction.state        = ResourceMedicineState::Refused;
    auto& outcome                    = record->friendlyStatusEffect.emplace();
    outcome.recipientSessionId       = recipient.sessionId;
    outcome.recipientGeneration      = recipient.registrationGeneration;
    outcome.recipientWorldGeneration = recipient.worldRegistrationGeneration;
    outcome.sourceHandle             = sourceHandle;
    outcome.recipientHandle          = recipientHandle;
    outcome.zoneId                   = source.character->EffectiveZoneId();
    outcome.sourceContentGroupId     = source.currentContentGroupId;
    outcome.recipientContentGroupId  = recipient.currentContentGroupId;
    outcome.contentInstanceId        = source.character->currentContentInstanceId;
    outcome.privateArea              = source.character->currentPrivateArea;
    outcome.privateAreaType          = source.character->currentPrivateAreaType;
    if (!shell)
    {
        for (const auto& row : source.character->statusEffects)
        {
            if (row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated))
            {
                if (outcome.sourceMedicatedBefore)
                {
                    return false;
                }
                outcome.sourceMedicatedBefore = row;
            }
        }
    }
    for (const auto& row : recipient.character->statusEffects)
    {
        if (row.statusId == definition.statusId)
        {
            if (outcome.recipientProtectBefore)
            {
                return false;
            }
            outcome.recipientProtectBefore = row;
        }
    }
    if (!medicineMayReplaceStatus(runtime_.statusEffectCatalog_, recipient, definition.statusId, rule->magnitude, duration))
    {
        return false; // A stronger instance stands on the recipient; the medicine is not spent.
    }
    const auto* medicated                = shell ? nullptr : source.statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
    const auto* protect                  = recipient.statusEffects.Get(ToEffectId(definition.statusId - kCharacterStatusEffectIdBase));
    outcome.sourceMedicatedGeneration    = medicated ? medicated->instanceGeneration : 0U;
    outcome.recipientProtectGeneration   = protect ? protect->instanceGeneration : 0U;
    outcome.recipientProtectContribution = statusModifierContribution(recipient, definition.statusId);
    record->transaction.friendlyStatusEffect.emplace(FriendlyStatusEffectOutcome{
        recipient.ActorId(), { definition.statusId, duration, rule->magnitude, 0U, 1U, 0U }, std::nullopt, false, std::nullopt });
    MapSession               copy  = source;
    const InventoryOperation debit = exactSlotDebit(request.packageId, request.slot, item);
    const auto               plan  = ApplyInventoryOperations(*copy.character, source.ActorId(), std::span(&debit, 1));
    if (!plan.Succeeded() || !plan.Changed() || (source.synthesisTransaction && !source.synthesisTransaction->transaction.PreservesClaims(*copy.character)))
    {
        return false;
    }
    record->transaction.changes = plan.stateChanges;
    if (!shell)
    {
        record->transaction.medicated = { static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated), kMedicatedMarkerSeconds, 0U, 0U, 1U, 0U };
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        copy.character->statusEffects.push_back(record->transaction.medicated);
    }
    record->transaction.after = *copy.character;
    std::vector<protocol::SubPacket> sourceSends;
    const auto&                      params = copy.character->parameters;
    if (!BuildInventoryResync(source.ActorId(), *copy.character, *source.character, sourceSends) ||
        (!shell && !BuildActorStatusSnapshotPacket(source.ActorId(), copy.character->statusEffects)) ||
        !AppendCharaStateAtQuicklyForAll(sourceSends, source.ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp) ||
        !protocol::map::BuildUnknown0xDAPacket(source.ActorId(), 0x05FA1001U) ||
        !PrepareFriendlyProtectRecipientSends(recipient, record->transaction.friendlyStatusEffect->after, now))
    {
        return false;
    }
    MapSession* currentSource    = nullptr;
    MapSession* currentRecipient = nullptr;
    if (!FriendlyProtectParticipantsMatch(*record, currentSource, currentRecipient, false))
    {
        return false;
    }
    record->transaction.state                            = ResourceMedicineState::Pending;
    resourceMedicines_[source.ActorId()]                 = record;
    currentSource->resourceMedicineInventoryUnknown      = true;
    currentSource->resourceMedicineShellInventoryPending = shell;
    currentRecipient->friendlyProtectMedicinePending     = true;
    currentRecipient->friendlyProtectMedicineStatusId    = definition.statusId;
    static_cast<void>(RetryResourceMedicineRecord(record));
    return record->published;
}

bool MapRuntimeInventory::RetryFriendlyProtectRecord(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->friendlyStatusEffect || !record->transaction.friendlyStatusEffect)
    {
        return false;
    }
    auto&      outcome  = *record->friendlyStatusEffect;
    const bool shell    = record->transaction.purpose == ResourceMedicinePurpose::FriendlyShell;
    const auto original = [](const MapSession* live, std::uint32_t id, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == id &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    // A Food callback on the original recipient must finish before either
    // the initial save or the read-only lost-acknowledgement classification.
    if (const auto* live = runtime_.sessions_.GetSession(outcome.recipientSessionId);
        original(live, record->transaction.friendlyStatusEffect->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration) &&
        (live->foodUseSaving || live->cleanseMedicineSaving || live->resourceMedicineSaving))
    {
        return false;
    }
    MapSession* source    = nullptr;
    MapSession* recipient = nullptr;
    if (record->transaction.state == ResourceMedicineState::Pending &&
        !FriendlyProtectParticipantsMatch(*record, source, recipient, false))
    {
        return false;
    }
    if (record->transaction.state != ResourceMedicineState::Saved)
    {
        const auto setSaving = [&](bool saving)
        {
            if (auto* live = runtime_.sessions_.GetSession(record->sessionId);
                original(live, record->transaction.before.id, record->generation, record->worldGeneration))
            {
                live->resourceMedicineSaving = saving;
            }
            if (auto* live = runtime_.sessions_.GetSession(outcome.recipientSessionId);
                original(live, record->transaction.friendlyStatusEffect->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
            {
                live->friendlyProtectMedicineSaving = saving;
            }
        };
        setSaving(true);
        GenericVarScopeExit saving{ [&]
                                    {
                                        setSaving(false);
                                    } };
        const auto saved = record->transaction.state == ResourceMedicineState::Pending
                               ? SaveResourceMedicine(*record)
                               : ReadResourceMedicineOutcomeFenced(record->transaction);
        if (saved.resultCode == InventorySaveResult::Saved && saved.character)
        {
            record->savedCharacter = saved.character;
        }
    }
    if (record->transaction.state == ResourceMedicineState::Refused)
    {
        ReleaseFriendlyProtectHolds(*record);
        return true;
    }
    if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    source    = runtime_.sessions_.GetSession(record->sessionId);
    recipient = runtime_.sessions_.GetSession(outcome.recipientSessionId);
    if (!original(source, record->transaction.before.id, record->generation, record->worldGeneration) ||
        !original(recipient, record->transaction.friendlyStatusEffect->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
    {
        record->actionEnded = true;
    }
    if (record->actionEnded)
    {
        return ReconcileEndedFriendlyProtect(record);
    }
    if (!FriendlyProtectParticipantsMatch(*record, source, recipient, record->applied))
    {
        // A saved result survives a changed life/context; only data is
        // reconciled on original registrations, with no old item animation.
        record->actionEnded = true;
        return ReconcileEndedFriendlyProtect(record);
    }
    MapSession copy = *source;
    ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
    if (!shell)
    {
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        copy.character->statusEffects.push_back(record->transaction.medicated);
    }
    std::vector<protocol::SubPacket> sourceSends;
    auto                             status         = shell ? std::optional<protocol::SubPacket>{}
                                                            : BuildActorStatusSnapshotPacket(source->ActorId(), copy.character->statusEffects);
    auto                             animation      = protocol::map::BuildUnknown0xDAPacket(source->ActorId(), 0x05FA1001U);
    auto                             recipientSends = PrepareFriendlyProtectRecipientSends(*recipient, record->transaction.friendlyStatusEffect->after, record->appliedAt);
    const auto&                      params         = copy.character->parameters;
    if ((!shell && !status) || !animation || !recipientSends ||
        !BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sourceSends) ||
        !AppendCharaStateAtQuicklyForAll(sourceSends, source->ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp))
    {
        return false;
    }
    if (!shell)
    {
        sourceSends.push_back(std::move(*status));
        if (!appendMovedStatusSlots(sourceSends, source->ActorId(), source->character->statusEffects, copy.character->statusEffects, source->statusEffects, CurrentMillisecondsUtc(), std::array{ record->transaction.medicated.statusId }, record->appliedAt))
        {
            return false;
        }
    }
    sourceSends.push_back(std::move(*animation));
    // Both participants' packets and PRE fences precede this non-yielding application.
    ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    if (!shell)
    {
        std::erase_if(source->character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                      });
        source->character->statusEffects.push_back(record->transaction.medicated);
        source->statusEffects.Add(StatusEffect::FromCharacterRow(record->transaction.medicated, record->appliedAt));
    }
    source->resourceMedicineRecastUntil = record->recastUntil;
    const auto& selected                = record->transaction.friendlyStatusEffect->after;
    if (const StatusEffect* replaced = recipient->statusEffects.Get(ToEffectId(selected.statusId - kCharacterStatusEffectIdBase)); replaced != nullptr)
    {
        const StatusEffect replacedCopy = *replaced;
        runtime_.FireStatusModifierHook(*recipient, replacedCopy, "onLose", *recipientSends);
    }
    // The replaced Protect II goes only here, after the save, so a failed use keeps it.
    if (selected.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect))
    {
        if (const StatusEffect* family = recipient->statusEffects.Get(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)); family != nullptr)
        {
            const StatusEffect familyCopy = *family;
            runtime_.FireStatusModifierHook(*recipient, familyCopy, "onLose", *recipientSends);
            static_cast<void>(recipient->statusEffects.Remove(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)));
        }
    }
    std::erase_if(recipient->character->statusEffects, [&](const auto& row)
                  {
                      return row.statusId == selected.statusId ||
                             (selected.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) && row.statusId == kProtect2StatusId);
                  });
    recipient->character->statusEffects.push_back(selected);
    recipient->statusEffects.Add(StatusEffect::FromCharacterRow(selected, record->appliedAt));
    if (const StatusEffect* added = recipient->statusEffects.Get(ToEffectId(selected.statusId - kCharacterStatusEffectIdBase)); added != nullptr)
    {
        const StatusEffect addedCopy = *added;
        runtime_.FireStatusModifierHook(*recipient, addedCopy, "onGain", *recipientSends);
    }
    outcome.appliedRecipientProtectContribution = statusModifierContribution(*recipient, selected.statusId);
    const auto* medicated                       = shell ? nullptr : source->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated) - kCharacterStatusEffectIdBase));
    const auto* protect                         = recipient->statusEffects.Get(ToEffectId(selected.statusId - kCharacterStatusEffectIdBase));
    outcome.appliedSourceMedicatedGeneration    = medicated ? medicated->instanceGeneration : 0U;
    outcome.appliedRecipientProtectGeneration   = protect ? protect->instanceGeneration : 0U;
    record->applied                             = true;
    record->published                           = true;
    ReleaseFriendlyProtectHolds(*record);
    runtime_.MirrorPeerVisibleSends(source->sessionId, sourceSends);
    runtime_.AppendPendingSessionSends(source->sessionId, std::move(sourceSends));
    runtime_.FanStatusToParty(recipient->ActorId(), *recipientSends);
    runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(*recipientSends));
    return true;
}

bool MapRuntimeInventory::ReconcileEndedFriendlyProtect(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->friendlyStatusEffect || !record->transaction.friendlyStatusEffect || !record->actionEnded ||
        record->applied || record->published || record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    const auto& outcome  = *record->friendlyStatusEffect;
    const bool  shell    = record->transaction.purpose == ResourceMedicinePurpose::FriendlyShell;
    const auto  original = [](const MapSession* live, std::uint32_t id, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == id &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    auto* source = runtime_.sessions_.GetSession(record->sessionId);
    if (!original(source, record->transaction.before.id, record->generation, record->worldGeneration))
    {
        record->sourceSettled = true;
    }
    else if (!record->sourceSettled)
    {
        if (!FriendlyProtectSourceMatches(*source, *record, false))
        {
            return false;
        }
        MapSession copy = *source;
        ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
        if (!shell)
        {
            std::erase_if(copy.character->statusEffects, [](const auto& row)
                          {
                              return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                          });
            copy.character->statusEffects.push_back(record->transaction.medicated);
        }
        std::vector<protocol::SubPacket> sends;
        auto                             status = shell ? std::optional<protocol::SubPacket>{}
                                                        : BuildActorStatusSnapshotPacket(source->ActorId(), copy.character->statusEffects);
        const auto&                      params = copy.character->parameters;
        if ((!shell && !status) || !BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sends) ||
            !AppendCharaStateAtQuicklyForAll(sends, source->ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp))
        {
            return false;
        }
        if (!shell)
        {
            sends.push_back(std::move(*status));
            if (!appendMovedStatusSlots(sends, source->ActorId(), source->character->statusEffects, copy.character->statusEffects, source->statusEffects, CurrentMillisecondsUtc(), std::array{ record->transaction.medicated.statusId }, record->appliedAt))
            {
                return false;
            }
        }
        ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
        if (!shell)
        {
            std::erase_if(source->character->statusEffects, [](const auto& row)
                          {
                              return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                          });
            source->character->statusEffects.push_back(record->transaction.medicated);
            source->statusEffects.Add(StatusEffect::FromCharacterRow(record->transaction.medicated, record->appliedAt));
        }
        source->resourceMedicineRecastUntil           = record->recastUntil;
        source->resourceMedicineInventoryUnknown      = false;
        source->resourceMedicineShellInventoryPending = false;
        record->sourceSettled                         = true;
        runtime_.AppendPendingSessionSends(source->sessionId, std::move(sends));
    }
    auto* recipient = runtime_.sessions_.GetSession(outcome.recipientSessionId);
    if (!original(recipient, record->transaction.friendlyStatusEffect->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
    {
        record->recipientSettled = true;
    }
    else if (!record->recipientSettled)
    {
        if (!FriendlyProtectRecipientMatches(*recipient, *record, false))
        {
            return false;
        }
        const auto& selected = record->transaction.friendlyStatusEffect->after;
        auto        sends    = PrepareFriendlyProtectRecipientSends(*recipient, selected, record->appliedAt);
        if (!sends)
        {
            return false;
        }
        if (const StatusEffect* replaced = recipient->statusEffects.Get(ToEffectId(selected.statusId - kCharacterStatusEffectIdBase)); replaced != nullptr)
        {
            const StatusEffect replacedCopy = *replaced;
            runtime_.FireStatusModifierHook(*recipient, replacedCopy, "onLose", *sends);
        }
        // The replaced Protect II goes only here, after the save, so a failed use keeps it.
        if (selected.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect))
        {
            if (const StatusEffect* family = recipient->statusEffects.Get(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)); family != nullptr)
            {
                const StatusEffect familyCopy = *family;
                runtime_.FireStatusModifierHook(*recipient, familyCopy, "onLose", *sends);
                static_cast<void>(recipient->statusEffects.Remove(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)));
            }
        }
        std::erase_if(recipient->character->statusEffects, [&](const auto& row)
                      {
                          return row.statusId == selected.statusId ||
                                 (selected.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) && row.statusId == kProtect2StatusId);
                      });
        recipient->character->statusEffects.push_back(selected);
        recipient->statusEffects.Add(StatusEffect::FromCharacterRow(selected, record->appliedAt));
        if (const StatusEffect* added = recipient->statusEffects.Get(ToEffectId(selected.statusId - kCharacterStatusEffectIdBase)); added != nullptr)
        {
            const StatusEffect addedCopy = *added;
            runtime_.FireStatusModifierHook(*recipient, addedCopy, "onGain", *sends);
        }
        recipient->friendlyProtectMedicinePending  = false;
        recipient->friendlyProtectMedicineStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::Protect);
        record->recipientSettled                   = true;
        runtime_.FanStatusToParty(recipient->ActorId(), *sends);
        runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(*sends));
    }
    return record->sourceSettled && record->recipientSettled;
}

bool MapRuntimeInventory::HarmfulTargetMatches(const ResourceMedicineRecord& record)
{
    if (!record.harmful)
    {
        return false;
    }
    const auto* source  = runtime_.sessions_.GetSession(record.sessionId);
    const auto& outcome = *record.harmful;
    if (!source || !source->character || source->registrationGeneration != record.generation ||
        source->worldRegistrationGeneration != record.worldGeneration ||
        source->character->EffectiveZoneId() != outcome.zoneId ||
        source->currentContentGroupId != outcome.contentGroupId ||
        source->character->currentContentInstanceId != outcome.contentInstanceId ||
        source->character->currentPrivateArea != outcome.privateArea ||
        source->character->currentPrivateAreaType != outcome.privateAreaType)
    {
        return false;
    }
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, record.transaction.before.id);
    if (!targets.IsValidTarget(outcome.source, { TargetRelation::Self, TargetLife::Alive }) ||
        !targets.IsValidTarget(outcome.target, { TargetRelation::Hostile, TargetLife::Alive }))
    {
        return false;
    }
    const auto* mob = runtime_.mobs_.Get(outcome.target.actorId);
    if (!mob || outcome.slots.empty() || outcome.slots.size() > 2U ||
        (outcome.slots.size() == 2U && outcome.slots[0].effect.id == outcome.slots[1].effect.id))
    {
        return false;
    }
    for (const auto& slot : outcome.slots)
    {
        const auto* selected = mob->statusEffects.Get(slot.effect.id);
        const auto& before   = slot.before;
        const bool  matches  = selected ? before && std::tie(selected->instanceGeneration, selected->magnitude, selected->durationMs, selected->tickIntervalMs, selected->tier, selected->extra, selected->appliedAt, selected->sourceActorId, selected->flags, selected->iconId) ==
                                                        std::tie(before->instanceGeneration, before->magnitude, before->durationMs, before->tickIntervalMs, before->tier, before->extra, before->appliedAt, before->sourceActorId, before->flags, before->iconId)
                                        : !before;
        if (!matches)
        {
            return false;
        }
    }
    return true;
}

std::optional<protocol::SubPacket> MapRuntimeInventory::PrepareHarmfulSnapshot(const ResourceMedicineRecord& record)
{
    if (!record.harmful)
    {
        return std::nullopt;
    }
    const auto* mob = runtime_.mobs_.Get(record.harmful->target.actorId);
    if (!mob)
    {
        return std::nullopt;
    }
    const auto& slots = record.harmful->slots;
    if (slots.empty() || slots.size() > 2U ||
        (slots.size() == 2U && slots[0].effect.id == slots[1].effect.id))
    {
        return std::nullopt;
    }
    auto candidate = mob->statusEffects;
    for (const auto& slot : slots)
    {
        // Preparation already applied the overwrite rule to this frozen slot.
        if (candidate.Add(slot.effect, AddPolicy::Replace) != AddResult::Applied)
        {
            return std::nullopt;
        }
    }
    return BuildActorStatusSnapshotPacket(mob->actorId, ClientStatusRows(candidate));
}

void MapRuntimeInventory::ClearPendingHarmfulStatus(const std::uint32_t actorId, const std::uint32_t statusId)
{
    const auto raw = statusId >= kCharacterStatusEffectIdBase ? statusId - kCharacterStatusEffectIdBase : statusId;
    for (const auto& [id, record] : resourceMedicines_)
    {
        if (record->harmful && !record->published && !record->sourceSettled &&
            record->transaction.state != ResourceMedicineState::Refused &&
            record->harmful->target.actorId == actorId &&
            std::any_of(record->harmful->slots.begin(), record->harmful->slots.end(), [raw](const HarmfulMedicineSlot& slot)
                        {
                            return ToRawEffectId(slot.effect.id) == raw;
                        }))
        {
            record->actionEnded = true;
        }
    }
}

bool MapRuntimeInventory::StartHarmfulMedicineRecord(MapSession&                            source,
                                                     const MapLuaResourceMedicineRequest&   request,
                                                     const CharacterInventoryItem&          item,
                                                     const MapLuaHarmfulMedicineDefinition& definition,
                                                     const std::uint64_t                    now)
{
    const auto* rule = FindMedicineItemRule(item.itemId);
    if (!source.character || rule == nullptr || rule->family != MedicineUseFamily::Harmful ||
        definition.statusId != rule->statusId || definition.secondaryStatusId != rule->secondaryStatusId ||
        definition.duration != rule->durationSeconds ||
        definition.recast != rule->recastSeconds || now < source.resourceMedicineRecastUntil)
    {
        return false;
    }
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, source.ActorId());
    const auto       target       = targets.FindSingleTarget(CommandTargetId(source), { TargetRelation::Hostile, TargetLife::Alive });
    const auto       sourceHandle = targets.FindSingleTarget(source.ActorId(), { TargetRelation::Self, TargetLife::Alive });
    if (!target || target->kind != TargetKind::Mob || !sourceHandle)
    {
        return false;
    }
    auto record                 = std::make_shared<ResourceMedicineRecord>();
    record->sessionId           = source.sessionId;
    record->generation          = source.registrationGeneration;
    record->worldGeneration     = source.worldRegistrationGeneration;
    record->event               = source.resourceMedicineEventGeneration;
    record->appliedAt           = now;
    record->recastUntil         = now + 120000U;
    record->transaction.purpose = ResourceMedicinePurpose::Harmful;
    record->transaction.state   = ResourceMedicineState::Refused;
    record->transaction.before  = *source.character;
    auto& outcome               = record->harmful.emplace();
    outcome.source              = *sourceHandle;
    outcome.target              = *target;
    outcome.zoneId              = source.character->EffectiveZoneId();
    outcome.contentGroupId      = source.currentContentGroupId;
    outcome.contentInstanceId   = source.character->currentContentInstanceId;
    outcome.privateArea         = source.character->currentPrivateArea;
    outcome.privateAreaType     = source.character->currentPrivateAreaType;
    // The client shows no HQ value for harmful potions, so only the duration scales.
    const auto                                                   duration = IsHighQualityConsumable(item.quality) ? HqConsumableDuration(definition.duration) : definition.duration;
    const std::array<std::pair<std::uint32_t, std::uint32_t>, 2> statuses{ { { definition.statusId, definition.magnitude },
                                                                             { definition.secondaryStatusId, definition.secondaryMagnitude } } };
    for (const auto& [statusId, magnitude] : statuses)
    {
        if (statusId == 0U)
        {
            continue;
        }
        HarmfulMedicineSlot slot;
        slot.effect               = StatusEffect::FromCharacterRow({ statusId, duration, magnitude, 0U, 1U, 0U }, now);
        slot.effect.sourceActorId = source.ActorId();
        slot.effect.flags         = runtime_.statusEffectCatalog_.FindFlags(statusId);
        if (const auto* old = runtime_.mobs_.Get(target->actorId)->statusEffects.Get(slot.effect.id))
        {
            if (!ReplacementAllowed(runtime_.statusEffectCatalog_.FindAddPolicy(statusId), old->magnitude, old->durationMs, slot.effect.magnitude, slot.effect.durationMs))
            {
                return false;
            }
            slot.before = *old;
        }
        outcome.slots.push_back(std::move(slot));
    }
    MapSession               copy  = source;
    const InventoryOperation debit = exactSlotDebit(request.packageId, request.slot, item);
    const auto               plan  = ApplyInventoryOperations(*copy.character, source.ActorId(), std::span(&debit, 1));
    if (!plan.Succeeded() || !plan.Changed() || (source.synthesisTransaction && !source.synthesisTransaction->transaction.PreservesClaims(*copy.character)))
    {
        return false;
    }
    record->transaction.changes = plan.stateChanges;
    record->transaction.after   = *copy.character;
    std::vector<protocol::SubPacket> sends;
    if (!BuildInventoryResync(source.ActorId(), *copy.character, *source.character, sends) ||
        !PrepareHarmfulSnapshot(*record) ||
        !protocol::map::BuildUnknown0xDAPacket(source.ActorId(), 0x05FA4000U) || !HarmfulTargetMatches(*record))
    {
        return false;
    }
    record->transaction.state               = ResourceMedicineState::Pending;
    resourceMedicines_[source.ActorId()]    = record;
    source.resourceMedicineInventoryUnknown = true;
    static_cast<void>(RetryResourceMedicineRecord(record));
    return record->published;
}

bool MapRuntimeInventory::RetryHarmfulMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->harmful || record->transaction.purpose != ResourceMedicinePurpose::Harmful)
    {
        return false;
    }
    const auto original = [&](const MapSession* source)
    {
        return source && source->character && source->ActorId() == record->transaction.before.id &&
               source->registrationGeneration == record->generation && source->worldRegistrationGeneration == record->worldGeneration;
    };
    auto* source = runtime_.sessions_.GetSession(record->sessionId);
    if (record->transaction.state == ResourceMedicineState::Pending &&
        (!original(source) || !sameMedicineOwnedInventory(*source->character, record->transaction.before) || !HarmfulTargetMatches(*record)))
    {
        return false;
    }
    if (record->transaction.state != ResourceMedicineState::Saved)
    {
        if (original(source))
        {
            source->resourceMedicineSaving = true;
        }
        GenericVarScopeExit saving{ [&]
                                    {
                                        if (auto* live = runtime_.sessions_.GetSession(record->sessionId); original(live))
                                        {
                                            live->resourceMedicineSaving = false;
                                        }
                                    } };
        const auto saved = record->transaction.state == ResourceMedicineState::Pending
                               ? SaveResourceMedicine(*record)
                               : ReadResourceMedicineOutcomeFenced(record->transaction);
        if (saved.resultCode == InventorySaveResult::Saved && saved.character)
        {
            record->savedCharacter = saved.character;
        }
    }
    source = runtime_.sessions_.GetSession(record->sessionId);
    if (record->transaction.state == ResourceMedicineState::Refused)
    {
        if (original(source))
        {
            source->resourceMedicineInventoryUnknown = false;
        }
        return true;
    }
    if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    record->recipientSettled = true; // The recipient slot is transient, never a DB participant.
    if (!original(source))
    {
        record->actionEnded   = true;
        record->sourceSettled = true;
        return true;
    }
    if (record->sourceSettled)
    {
        return true;
    }
    if (!sameMedicineOwnedInventory(*source->character, record->transaction.before))
    {
        return false;
    }
    record->actionEnded = record->actionEnded || !HarmfulTargetMatches(*record) ||
                          std::any_of(record->harmful->slots.begin(), record->harmful->slots.end(), [now = CurrentMillisecondsUtc()](const HarmfulMedicineSlot& slot)
                                      {
                                          return slot.effect.IsExpired(now);
                                      });
    MapSession copy     = *source;
    ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
    std::vector<protocol::SubPacket> sends;
    if (!BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sends))
    {
        return false;
    }
    std::optional<protocol::SubPacket> status;
    std::optional<MobState>            targetCopy;
    if (!record->actionEnded)
    {
        const auto* live = runtime_.mobs_.Get(record->harmful->target.actorId);
        if (!live)
        {
            return false;
        }
        targetCopy.emplace(*live);
        for (const auto& slot : record->harmful->slots)
        {
            const auto statusId = kCharacterStatusEffectIdBase + ToRawEffectId(slot.effect.id);
            if (slot.before)
            {
                runtime_.FireMobStatusModifierHook(*targetCopy, *slot.before, statusId, -1);
            }
            // Preparation already applied the overwrite rule to this frozen slot.
            if (targetCopy->statusEffects.Add(slot.effect, AddPolicy::Replace) != AddResult::Applied)
            {
                return false;
            }
            runtime_.FireMobStatusModifierHook(*targetCopy, slot.effect, statusId, +1);
        }
        status         = BuildActorStatusSnapshotPacket(live->actorId, ClientStatusRows(targetCopy->statusEffects));
        auto animation = protocol::map::BuildUnknown0xDAPacket(source->ActorId(), 0x05FA4000U);
        if (!status || !animation)
        {
            return false;
        }
        sends.push_back(std::move(*status));
        sends.push_back(std::move(*animation));
    }
    ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    source->resourceMedicineRecastUntil      = record->recastUntil;
    source->resourceMedicineInventoryUnknown = false;
    record->sourceSettled                    = true;
    if (!record->actionEnded)
    {
        auto& target                 = runtime_.mobs_.GetOrCreate(record->harmful->target.actorId);
        target.statusEffects         = std::move(targetCopy->statusEffects);
        target.mobModifiers          = std::move(targetCopy->mobModifiers);
        target.statusModifierRecords = std::move(targetCopy->statusModifierRecords);
        target.enmity                = std::move(targetCopy->enmity);
        record->applied              = true;
        record->published            = true;
    }
    runtime_.MirrorPeerVisibleSends(source->sessionId, sends);
    runtime_.AppendPendingSessionSends(source->sessionId, std::move(sends));
    return true;
}

bool MapRuntimeInventory::RetryResourceMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    const MapRuntime::OperationScope operation(runtime_);
    if (!record || runtime_.outerGenericVars_ || record->transaction.state == ResourceMedicineState::Saving ||
        record->transaction.state == ResourceMedicineState::Conflict)
    {
        return false;
    }
    if (record->published || record->transaction.state == ResourceMedicineState::Refused)
    {
        return true;
    }
    if (record->tonic)
    {
        return RetryTonicMedicineRecord(record);
    }
    if (record->friendlyStatusEffect)
    {
        return RetryFriendlyProtectRecord(record);
    }
    if (record->cleanse)
    {
        return RetryCleanseMedicineRecord(record);
    }
    if (record->harmful)
    {
        return RetryHarmfulMedicineRecord(record);
    }
    const bool attributeMedicine = record->transaction.attribute && FindAttributeMedicineFamily(record->transaction.attribute->statusId) != nullptr;
    auto*      session           = runtime_.sessions_.GetSession(record->sessionId);
    if (!session || !session->character || session->ActorId() != record->transaction.before.id ||
        session->registrationGeneration != record->generation || session->worldRegistrationGeneration != record->worldGeneration)
    {
        return false;
    }
    session->resourceMedicineSaving = true;
    GenericVarScopeExit saving{ [this, record]
                                {
                                    if (auto* live = runtime_.sessions_.GetSession(record->sessionId); live && live->registrationGeneration == record->generation)
                                    {
                                        live->resourceMedicineSaving = false;
                                    }
                                } };
    if (record->transaction.state != ResourceMedicineState::Saved)
    {
        const auto saved = record->transaction.state == ResourceMedicineState::Pending ? SaveResourceMedicine(*record) : ReadResourceMedicineOutcomeFenced(record->transaction);
        if (record->transaction.state == ResourceMedicineState::Pending)
        {
            // A rejected preparation has no transaction outcome to recover.
            record->transaction.state = ResourceMedicineState::Refused;
        }
        if (saved.resultCode == InventorySaveResult::Saved && saved.character)
        {
            record->savedCharacter = saved.character;
        }
    }
    session = runtime_.sessions_.GetSession(record->sessionId);
    if (!session || !session->character || session->registrationGeneration != record->generation ||
        session->worldRegistrationGeneration != record->worldGeneration || session->ActorId() != record->transaction.before.id)
    {
        return false;
    }
    if (record->transaction.state == ResourceMedicineState::Refused)
    {
        session->resourceMedicineInventoryUnknown = false;
        return true;
    }
    if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    if (record->transaction.protect)
    {
        const auto* live = session->statusEffects.Get(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) - kCharacterStatusEffectIdBase));
        if ((live ? live->instanceGeneration : 0U) != record->protectInstanceGeneration ||
            statusModifierContribution(*session, static_cast<std::uint32_t>(bahamut::StatusEffect::Protect)) != record->protectContribution)
        {
            return false;
        }
    }
    if (record->transaction.attribute)
    {
        const auto  selectedId = record->transaction.attribute->statusId;
        const auto* live       = session->statusEffects.Get(ToEffectId(selectedId - kCharacterStatusEffectIdBase));
        if ((live ? live->instanceGeneration : 0U) != record->attributeInstanceGeneration)
        {
            return false;
        }
        std::optional<CharacterStatusEffect> current;
        for (const auto& row : session->character->statusEffects)
        {
            if (row.statusId == selectedId)
            {
                if (current)
                {
                    return false;
                }
                current = row;
            }
        }
        if (current.has_value() != record->attributeBefore.has_value() ||
            (current && !SameAttributeMedicineRow(*current, *record->attributeBefore)))
        {
            return false;
        }
    }
    MapSession copy = *session;
    ApplyAirshipInventory(*copy.character, *record->savedCharacter, session->character->nextGeneratedServerItemIdFloor);
    // Only this result's frozen increments are applied; combat changes stay live.
    copy.SetHp(copy.character->parameters.hp + record->hpIncrement);
    copy.character->parameters.mp = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        copy.character->parameters.mpMax, copy.character->parameters.mp + record->mpIncrement));
    std::erase_if(copy.character->statusEffects, [](const auto& row)
                  {
                      return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                  });
    copy.character->statusEffects.push_back(record->transaction.medicated);
    if (record->transaction.protect)
    {
        std::erase_if(copy.character->statusEffects, [](const auto& row)
                      {
                          return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) || row.statusId == kProtect2StatusId;
                      });
        copy.character->statusEffects.push_back(*record->transaction.protect);
    }
    const auto publicationTime = CurrentMillisecondsUtc();
    if (record->transaction.attribute)
    {
        const auto& row = *record->transaction.attribute;
        std::erase_if(copy.character->statusEffects, [&](const auto& old)
                      {
                          return old.statusId == row.statusId;
                      });
        copy.character->statusEffects.push_back(row);
        if (attributeMedicine && !runtime_.RecalculateCharacterStats(*copy.character, publicationTime))
        {
            return false;
        }
        CopyPlayerParametersToBattleEntity(copy.character->parameters, copy);
    }
    std::vector<protocol::SubPacket> sends;
    if (attributeMedicine && !runtime_.AppendPlayerStatProperties(sends, copy))
    {
        return false;
    }
    auto        status = BuildActorStatusSnapshotPacket(copy.ActorId(), copy.character->statusEffects);
    const auto& params = copy.character->parameters;
    if (!status || !BuildInventoryResync(copy.ActorId(), *copy.character, *session->character, sends) ||
        !AppendCharaStateAtQuicklyForAll(sends, copy.ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp))
    {
        return false;
    }
    // Kept apart for the party: sends also carries the inventory resync.
    std::vector<protocol::SubPacket> statusSends;
    statusSends.push_back(std::move(*status));
    const std::array appliedIds{ record->transaction.medicated.statusId,
                                 record->transaction.protect ? record->transaction.protect->statusId : 0U,
                                 record->transaction.attribute ? record->transaction.attribute->statusId : 0U };
    if (!appendMovedStatusSlots(statusSends, copy.ActorId(), session->character->statusEffects, copy.character->statusEffects, session->statusEffects, publicationTime, appliedIds, record->appliedAt))
    {
        return false;
    }
    sends.insert(sends.end(), statusSends.begin(), statusSends.end());
    if (record->transaction.attribute || record->transaction.protect)
    {
        auto animation = protocol::map::BuildUnknown0xDAPacket(copy.ActorId(), 0x05FA1001U);
        if (!animation)
        {
            return false;
        }
        sends.push_back(std::move(*animation));
    }
    ApplyAirshipInventory(*session->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    session->SetHp(copy.character->parameters.hp);
    session->character->parameters.mp = copy.character->parameters.mp;
    std::erase_if(session->character->statusEffects, [](const auto& row)
                  {
                      return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated);
                  });
    session->character->statusEffects.push_back(record->transaction.medicated);
    session->statusEffects.Add(StatusEffect::FromCharacterRow(record->transaction.medicated, record->appliedAt));
    if (record->transaction.protect)
    {
        const auto& row = *record->transaction.protect;
        if (const StatusEffect* replaced = session->statusEffects.Get(ToEffectId(row.statusId - kCharacterStatusEffectIdBase)); replaced != nullptr)
        {
            const StatusEffect replacedCopy = *replaced;
            runtime_.FireStatusModifierHook(*session, replacedCopy, "onLose", sends);
        }
        // The replaced Protect II goes only here, after the save, so a failed use keeps it.
        if (const StatusEffect* family = session->statusEffects.Get(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)); family != nullptr)
        {
            const StatusEffect familyCopy = *family;
            runtime_.FireStatusModifierHook(*session, familyCopy, "onLose", sends);
            static_cast<void>(session->statusEffects.Remove(ToEffectId(kProtect2StatusId - kCharacterStatusEffectIdBase)));
        }
        std::erase_if(session->character->statusEffects, [](const auto& old)
                      {
                          return old.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Protect) || old.statusId == kProtect2StatusId;
                      });
        session->character->statusEffects.push_back(row);
        session->statusEffects.Add(StatusEffect::FromCharacterRow(row, record->appliedAt));
        if (const StatusEffect* added = session->statusEffects.Get(ToEffectId(row.statusId - kCharacterStatusEffectIdBase)); added != nullptr)
        {
            const StatusEffect addedCopy = *added;
            runtime_.FireStatusModifierHook(*session, addedCopy, "onGain", sends);
        }
    }
    if (record->transaction.attribute)
    {
        const auto& row = *record->transaction.attribute;
        std::erase_if(session->character->statusEffects, [&](const auto& old)
                      {
                          return old.statusId == row.statusId;
                      });
        session->character->statusEffects.push_back(row);
        session->character->parameters               = copy.character->parameters;
        session->character->battleTemp               = copy.character->battleTemp;
        session->character->foodBonuses              = std::move(copy.character->foodBonuses);
        session->character->attributeMedicineBonuses = copy.character->attributeMedicineBonuses;
        CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
        const auto effect = StatusEffect::FromCharacterRow(row, record->appliedAt);
        // An expired enmity effect keeps its live slot so normal expiry
        // ends it; the session-end status save then drops its row.
        if (!attributeMedicine || !effect.IsExpired(publicationTime))
        {
            session->statusEffects.Add(effect, AddPolicy::Replace);
        }
        else
        {
            static_cast<void>(session->statusEffects.Remove(ToEffectId(row.statusId - kCharacterStatusEffectIdBase)));
        }
    }
    session->resourceMedicineRecastUntil = record->recastUntil;
    CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
    record->published                         = true;
    session->resourceMedicineInventoryUnknown = false;
    runtime_.MirrorPeerVisibleSends(session->sessionId, sends);
    runtime_.FanStatusToParty(session->ActorId(), statusSends);
    runtime_.AppendPendingSessionSends(session->sessionId, std::move(sends));
    return true;
}

namespace
{

bool selectTonicSnapshotRow(const CharacterCore& character, const std::uint32_t id, std::optional<CharacterStatusEffect>& selected)
{
    selected.reset();
    for (const auto& row : character.statusEffects)
    {
        if (row.statusId == id)
        {
            if (selected)
            {
                return false;
            }
            selected = row;
        }
    }
    return true;
}

bool sameTonicSnapshotRow(const std::optional<CharacterStatusEffect>& left,
                          const std::optional<CharacterStatusEffect>& right)
{
    return left.has_value() == right.has_value() && (!left ||
                                                     (left->statusId == right->statusId && left->duration == right->duration &&
                                                      left->magnitude == right->magnitude && left->tick == right->tick &&
                                                      left->tier == right->tier && left->extra == right->extra));
}

// The saved copy carries the remaining time, so duration is not compared.
bool sameSavedTonicRow(const std::optional<CharacterStatusEffect>& saved,
                       const std::optional<CharacterStatusEffect>& snapshot)
{
    return saved.has_value() == snapshot.has_value() && (!saved ||
                                                         (saved->statusId == snapshot->statusId && saved->magnitude == snapshot->magnitude &&
                                                          saved->tick == snapshot->tick && saved->tier == snapshot->tier &&
                                                          saved->extra == snapshot->extra));
}

bool selectCleanseSnapshotRows(const CharacterCore&                                                         character,
                               const std::vector<TonicStatusSnapshotRecord>&                                records,
                               std::vector<std::pair<std::uint32_t, std::optional<CharacterStatusEffect>>>& selected)
{
    std::vector<std::uint32_t> ids;
    for (const auto& record : records)
    {
        if (!record.cleanseRecipientRole)
        {
            if (!record.cleanseStatusIds.empty())
            {
                return false;
            }
            continue;
        }
        if (record.cleanseStatusIds.empty() || record.cleanseStatusIds.size() > 2U)
        {
            return false;
        }
        auto ownIds = record.cleanseStatusIds;
        std::sort(ownIds.begin(), ownIds.end());
        if (std::adjacent_find(ownIds.begin(), ownIds.end()) != ownIds.end())
        {
            return false;
        }
        for (const auto id : ownIds)
        {
            if (!IsCleanseMedicineStatus(id))
            {
                return false;
            }
            ids.push_back(id);
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    selected.clear();
    for (const auto id : ids)
    {
        std::optional<CharacterStatusEffect> row;
        if (!selectTonicSnapshotRow(character, id, row))
        {
            return false;
        }
        selected.emplace_back(id, std::move(row));
    }
    return true;
}

} // namespace

bool MapRuntimeInventory::CleanseMedicineRecipientMatches(const MapSession&             recipient,
                                                          const ResourceMedicineRecord& record,
                                                          const bool                    applied)
{
    if (!recipient.character || !record.cleanse || !record.transaction.cleanse)
    {
        return false;
    }
    for (const auto& selected : record.cleanse->selected)
    {
        std::optional<CharacterStatusEffect> observed;
        if (!selectTonicSnapshotRow(*recipient.character, selected.before.statusId, observed))
        {
            return false;
        }
        const auto* live = recipient.statusEffects.Get(
            ToEffectId(selected.before.statusId - kCharacterStatusEffectIdBase));
        if (applied ? observed.has_value() || live != nullptr
                    : !sameTonicSnapshotRow(observed, selected.before) || !live ||
                          live->instanceGeneration != selected.instanceGeneration)
        {
            return false;
        }
    }
    return true;
}

bool MapRuntimeInventory::CleanseMedicineParticipantsMatch(const ResourceMedicineRecord& record,
                                                           MapSession*&                  source,
                                                           MapSession*&                  recipient,
                                                           const bool                    applied)
{
    source    = runtime_.sessions_.GetSession(record.sessionId);
    recipient = record.cleanse ? runtime_.sessions_.GetSession(record.cleanse->recipientSessionId) : nullptr;
    if (!source || !recipient || !source->character || !recipient->character ||
        !record.cleanse || !record.transaction.cleanse)
    {
        return false;
    }
    const auto& outcome = *record.cleanse;
    const auto  context = [&](const MapSession& participant, std::uint64_t group)
    {
        return participant.character->EffectiveZoneId() == outcome.zoneId &&
               participant.currentContentGroupId == group &&
               participant.character->currentContentInstanceId == outcome.contentInstanceId &&
               participant.character->currentPrivateArea == outcome.privateArea &&
               participant.character->currentPrivateAreaType == outcome.privateAreaType;
    };
    const TargetFind targets(runtime_.sessions_, runtime_.mobs_, source->ActorId());
    return source->ActorId() == record.transaction.before.id &&
           source->registrationGeneration == record.generation && source->worldRegistrationGeneration == record.worldGeneration &&
           source->resourceMedicineEventGeneration == record.event &&
           recipient->ActorId() == record.transaction.cleanse->characterId &&
           recipient->registrationGeneration == outcome.recipientGeneration &&
           recipient->worldRegistrationGeneration == outcome.recipientWorldGeneration &&
           context(*source, outcome.sourceContentGroupId) && context(*recipient, outcome.recipientContentGroupId) &&
           targets.IsValidTarget(outcome.sourceHandle, { TargetRelation::Self, TargetLife::Alive }) &&
           targets.IsValidTarget(outcome.recipientHandle, { TargetRelation::Friendly, TargetLife::Alive }) &&
           sameMedicineOwnedInventory(*source->character, applied ? record.transaction.after : record.transaction.before) &&
           CleanseMedicineRecipientMatches(*recipient, record, applied);
}

void MapRuntimeInventory::ReleaseCleanseMedicineHolds(const ResourceMedicineRecord& record)
{
    if (auto* source = runtime_.sessions_.GetSession(record.sessionId); source && source->character &&
                                                                        source->ActorId() == record.transaction.before.id && source->registrationGeneration == record.generation &&
                                                                        source->worldRegistrationGeneration == record.worldGeneration)
    {
        source->resourceMedicineInventoryUnknown        = false;
        source->resourceMedicineCleanseInventoryPending = false;
    }
    if (record.cleanse && record.transaction.cleanse)
    {
        if (auto* recipient = runtime_.sessions_.GetSession(record.cleanse->recipientSessionId); recipient && recipient->character &&
                                                                                                 recipient->ActorId() == record.transaction.cleanse->characterId &&
                                                                                                 recipient->registrationGeneration == record.cleanse->recipientGeneration &&
                                                                                                 recipient->worldRegistrationGeneration == record.cleanse->recipientWorldGeneration)
        {
            recipient->cleanseMedicinePending = false;
            recipient->cleanseMedicineStatusIds.clear();
        }
    }
}

std::optional<std::vector<protocol::SubPacket>> MapRuntimeInventory::PrepareCleanseMedicineRecipientSends(
    const MapSession& recipient, const ResourceMedicineRecord& record, const bool survivingRowsOnly)
{
    if (!recipient.character || !record.cleanse)
    {
        return std::nullopt;
    }
    CharacterCore                    copy = *recipient.character;
    std::vector<protocol::SubPacket> sends;
    for (const auto& selected : record.cleanse->selected)
    {
        const auto  index = FindCharacterStatusEffectIndex(copy, selected.before.statusId);
        const auto* live  = recipient.statusEffects.Get(
            ToEffectId(selected.before.statusId - kCharacterStatusEffectIdBase));
        const bool matches = index && live && live->instanceGeneration == selected.instanceGeneration &&
                             sameTonicSnapshotRow(copy.statusEffects[*index], selected.before);
        if (!matches)
        {
            if (survivingRowsOnly)
            {
                continue;
            }
            return std::nullopt;
        }
        // The finite family contains neither WellFed nor Heavy, whose common
        // removal planner also owns live stat/speed changes.
        auto removed = runtime_.EraseStatusEffectAndResyncTail(recipient.sessionId, recipient.ActorId(), copy, *index);
        if (!removed.Succeeded())
        {
            return std::nullopt;
        }
        AppendStatusWearOffRow(sends, runtime_.statusEffectCatalog_, recipient.ActorId(), selected.before.statusId);
        sends.insert(sends.end(), std::make_move_iterator(removed.clientSends.begin()), std::make_move_iterator(removed.clientSends.end()));
    }
    auto snapshot = BuildActorStatusSnapshotPacket(recipient.ActorId(), copy.statusEffects);
    if (!snapshot)
    {
        return std::nullopt;
    }
    sends.push_back(std::move(*snapshot));
    return sends;
}

bool MapRuntimeInventory::StartCleanseMedicineRecord(MapSession& source, MapSession& recipient, const MapLuaResourceMedicineRequest& request, const CharacterInventoryItem& item, const MapLuaCleanseMedicineDefinition& definition, const ActorHandle sourceHandle, const ActorHandle recipientHandle, const std::uint64_t now)
{
    if (!source.character || !recipient.character || definition.statusCount == 0U || definition.statusCount > 2U ||
        now < source.resourceMedicineRecastUntil || recipient.cleanseMedicinePending ||
        recipient.foodUseSaving || recipient.friendlyProtectMedicineSaving || recipient.tonicMedicineSaving ||
        recipient.resourceMedicineSaving)
    {
        return false;
    }
    auto record                      = std::make_shared<ResourceMedicineRecord>();
    record->sessionId                = source.sessionId;
    record->generation               = source.registrationGeneration;
    record->worldGeneration          = source.worldRegistrationGeneration;
    record->event                    = source.resourceMedicineEventGeneration;
    record->appliedAt                = now;
    record->recastUntil              = now + static_cast<std::uint64_t>(definition.recast) * 1000U;
    record->transaction.purpose      = ResourceMedicinePurpose::Cleanse;
    record->transaction.before       = *source.character;
    record->transaction.state        = ResourceMedicineState::Refused;
    auto& outcome                    = record->cleanse.emplace();
    outcome.recipientSessionId       = recipient.sessionId;
    outcome.recipientGeneration      = recipient.registrationGeneration;
    outcome.recipientWorldGeneration = recipient.worldRegistrationGeneration;
    outcome.sourceHandle             = sourceHandle;
    outcome.recipientHandle          = recipientHandle;
    outcome.zoneId                   = source.character->EffectiveZoneId();
    outcome.sourceContentGroupId     = source.currentContentGroupId;
    outcome.recipientContentGroupId  = recipient.currentContentGroupId;
    outcome.contentInstanceId        = source.character->currentContentInstanceId;
    outcome.privateArea              = source.character->currentPrivateArea;
    outcome.privateAreaType          = source.character->currentPrivateAreaType;
    auto& saved                      = record->transaction.cleanse.emplace();
    saved.characterId                = recipient.ActorId();
    for (std::size_t index = 0U; index < definition.statusCount; ++index)
    {
        const auto  statusId = definition.statusIds[index];
        const auto* live     = recipient.statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
        if (!live)
        {
            continue;
        }
        std::optional<CharacterStatusEffect> selected;
        if (!selectTonicSnapshotRow(*recipient.character, statusId, selected) || !selected ||
            live->instanceGeneration == 0U)
        {
            return false;
        }
        outcome.selected.push_back({ *selected, live->instanceGeneration });
        saved.selected.push_back({ statusId, std::nullopt });
    }
    if (outcome.selected.empty())
    {
        auto message = runtime_.SendMessage(source.sessionId, source.ActorId(), 0x20U, "", "That item has no effect on the selected target.");
        if (message.Succeeded())
        {
            runtime_.AppendPendingSessionSends(source.sessionId, std::move(message.clientSends));
        }
        return false;
    }
    MapSession               copy  = source;
    const InventoryOperation debit = exactSlotDebit(request.packageId, request.slot, item);
    const auto               plan  = ApplyInventoryOperations(*copy.character, source.ActorId(), std::span(&debit, 1));
    if (!plan.Succeeded() || !plan.Changed() || (source.synthesisTransaction && !source.synthesisTransaction->transaction.PreservesClaims(*copy.character)))
    {
        return false;
    }
    record->transaction.changes = plan.stateChanges;
    record->transaction.after   = *copy.character;
    std::vector<protocol::SubPacket> sourceSends;
    const auto&                      params = copy.character->parameters;
    if (!BuildInventoryResync(source.ActorId(), *copy.character, *source.character, sourceSends) ||
        !AppendCharaStateAtQuicklyForAll(sourceSends, source.ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp) ||
        !protocol::map::BuildUnknown0xDAPacket(source.ActorId(), 0x05FA1001U) ||
        !PrepareCleanseMedicineRecipientSends(recipient, *record, false))
    {
        return false;
    }
    MapSession* currentSource    = nullptr;
    MapSession* currentRecipient = nullptr;
    if (!CleanseMedicineParticipantsMatch(*record, currentSource, currentRecipient, false))
    {
        return false;
    }
    record->transaction.state                              = ResourceMedicineState::Pending;
    resourceMedicines_[source.ActorId()]                   = record;
    currentSource->resourceMedicineInventoryUnknown        = true;
    currentSource->resourceMedicineCleanseInventoryPending = true;
    currentRecipient->cleanseMedicinePending               = true;
    for (const auto& selected : outcome.selected)
    {
        currentRecipient->cleanseMedicineStatusIds.push_back(selected.before.statusId);
    }
    static_cast<void>(RetryResourceMedicineRecord(record));
    return record->published;
}

void MapRuntimeInventory::ApplyCleanseMedicineRecipient(MapSession&                       recipient,
                                                        const ResourceMedicineRecord&     record,
                                                        const bool                        survivingRowsOnly,
                                                        std::vector<protocol::SubPacket>& sends)
{
    for (const auto& selected : record.cleanse->selected)
    {
        const auto* live = recipient.statusEffects.Get(
            ToEffectId(selected.before.statusId - kCharacterStatusEffectIdBase));
        const auto index = FindCharacterStatusEffectIndex(*recipient.character, selected.before.statusId);
        if (survivingRowsOnly && (!live || live->instanceGeneration != selected.instanceGeneration || !index ||
                                  !sameTonicSnapshotRow(recipient.character->statusEffects[*index], selected.before)))
        {
            continue;
        }
        if (live != nullptr)
        {
            const StatusEffect cleansed = *live;
            runtime_.FireStatusModifierHook(recipient, cleansed, "onLose", sends);
        }
        recipient.statusEffects.Remove(ToEffectId(selected.before.statusId - kCharacterStatusEffectIdBase));
        std::erase_if(recipient.character->statusEffects,
                      [&](const auto& row)
                      {
                          return row.statusId == selected.before.statusId;
                      });
    }
}

// A refused save wrote nothing. One refused on the stored rows re-reads them,
// in case the cached inventory is behind.
ResourceMedicineRepositoryResult MapRuntimeInventory::SaveResourceMedicine(ResourceMedicineRecord& record)
{
    auto result = SaveResourceMedicineInventory(record.transaction);
    if (record.transaction.state == ResourceMedicineState::Refused && result.error == CharacterRepositoryError::InvalidRow)
    {
        if (auto* source = runtime_.sessions_.GetSession(record.sessionId); source && source->character &&
                                                                            source->ActorId() == record.transaction.before.id && source->registrationGeneration == record.generation &&
                                                                            source->worldRegistrationGeneration == record.worldGeneration)
        {
            RequireInventoryReload(*source, record.transaction.after);
        }
    }
    return result;
}

bool MapRuntimeInventory::RetryCleanseMedicineRecord(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->cleanse || !record->transaction.cleanse)
    {
        return false;
    }
    if (record->published || (record->actionEnded && record->sourceSettled && record->recipientSettled))
    {
        return true;
    }
    const auto& outcome  = *record->cleanse;
    const auto  original = [](const MapSession* live, std::uint32_t id, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == id &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    if (const auto* live = runtime_.sessions_.GetSession(outcome.recipientSessionId);
        original(live, record->transaction.cleanse->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration) && (live->foodUseSaving || live->friendlyProtectMedicineSaving || live->tonicMedicineSaving ||
                                                                                                                                    live->resourceMedicineSaving))
    {
        return false;
    }
    MapSession* source    = nullptr;
    MapSession* recipient = nullptr;
    if (record->transaction.state == ResourceMedicineState::Pending &&
        !CleanseMedicineParticipantsMatch(*record, source, recipient, false))
    {
        return false;
    }
    if (record->transaction.state != ResourceMedicineState::Saved)
    {
        const auto setSaving = [&](const bool saving)
        {
            if (auto* live = runtime_.sessions_.GetSession(record->sessionId);
                original(live, record->transaction.before.id, record->generation, record->worldGeneration))
            {
                live->resourceMedicineSaving = saving;
            }
            if (auto* live = runtime_.sessions_.GetSession(outcome.recipientSessionId);
                original(live, record->transaction.cleanse->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
            {
                live->cleanseMedicineSaving = saving;
            }
        };
        setSaving(true);
        GenericVarScopeExit saving{ [&]
                                    {
                                        setSaving(false);
                                    } };
        const auto saved = record->transaction.state == ResourceMedicineState::Pending
                               ? SaveResourceMedicine(*record)
                               : ReadResourceMedicineOutcomeFenced(record->transaction);
        if (saved.resultCode == InventorySaveResult::Saved && saved.character)
        {
            record->savedCharacter = saved.character;
        }
    }
    if (record->transaction.state == ResourceMedicineState::Refused)
    {
        ReleaseCleanseMedicineHolds(*record);
        return true;
    }
    if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    source    = runtime_.sessions_.GetSession(record->sessionId);
    recipient = runtime_.sessions_.GetSession(outcome.recipientSessionId);
    if (!original(source, record->transaction.before.id, record->generation, record->worldGeneration) ||
        !original(recipient, record->transaction.cleanse->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
    {
        record->actionEnded = true;
    }
    if (record->actionEnded)
    {
        return ReconcileEndedCleanseMedicine(record);
    }
    if (!CleanseMedicineParticipantsMatch(*record, source, recipient, false))
    {
        record->actionEnded = true;
        return ReconcileEndedCleanseMedicine(record);
    }
    MapSession copy = *source;
    ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
    std::vector<protocol::SubPacket> sourceSends;
    auto                             animation      = protocol::map::BuildUnknown0xDAPacket(source->ActorId(), 0x05FA1001U);
    auto                             recipientSends = PrepareCleanseMedicineRecipientSends(*recipient, *record, false);
    const auto&                      params         = copy.character->parameters;
    if (!animation || !recipientSends ||
        !BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sourceSends) ||
        !AppendCharaStateAtQuicklyForAll(sourceSends, source->ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp))
    {
        return false;
    }
    sourceSends.push_back(std::move(*animation));
    // Packet construction and both original PRE fences precede this non-yielding
    // application; inventory ownership never assigns a recipient's status vector.
    ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    source->resourceMedicineRecastUntil = record->recastUntil;
    ApplyCleanseMedicineRecipient(*recipient, *record, false, *recipientSends);
    record->applied   = true;
    record->published = true;
    ReleaseCleanseMedicineHolds(*record);
    runtime_.FanStatusToParty(recipient->ActorId(), *recipientSends);
    runtime_.MirrorPeerVisibleSends(source->sessionId, sourceSends);
    runtime_.AppendPendingSessionSends(source->sessionId, std::move(sourceSends));
    runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(*recipientSends));
    return true;
}

bool MapRuntimeInventory::ReconcileEndedCleanseMedicine(const std::shared_ptr<ResourceMedicineRecord>& record)
{
    if (!record || !record->cleanse || !record->transaction.cleanse || !record->actionEnded ||
        record->applied || record->published || record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter)
    {
        return false;
    }
    const auto& outcome  = *record->cleanse;
    const auto  original = [](const MapSession* live, std::uint32_t id, std::uint64_t local, std::uint64_t world)
    {
        return live && live->character && live->ActorId() == id &&
               live->registrationGeneration == local && live->worldRegistrationGeneration == world;
    };
    auto* source = runtime_.sessions_.GetSession(record->sessionId);
    if (!original(source, record->transaction.before.id, record->generation, record->worldGeneration))
    {
        record->sourceSettled = true;
    }
    else if (!record->sourceSettled)
    {
        if (!sameMedicineOwnedInventory(*source->character, record->transaction.before))
        {
            return false;
        }
        MapSession copy = *source;
        ApplyAirshipInventory(*copy.character, *record->savedCharacter, source->character->nextGeneratedServerItemIdFloor);
        std::vector<protocol::SubPacket> sends;
        const auto&                      params = copy.character->parameters;
        if (!BuildInventoryResync(source->ActorId(), *copy.character, *source->character, sends) ||
            !AppendCharaStateAtQuicklyForAll(sends, source->ActorId(), params.hp, params.hpMax, params.mp, params.mpMax, params.tp))
        {
            return false;
        }
        ApplyAirshipInventory(*source->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
        source->resourceMedicineRecastUntil             = record->recastUntil;
        source->resourceMedicineInventoryUnknown        = false;
        source->resourceMedicineCleanseInventoryPending = false;
        record->sourceSettled                           = true;
        runtime_.AppendPendingSessionSends(source->sessionId, std::move(sends));
    }
    auto* recipient = runtime_.sessions_.GetSession(outcome.recipientSessionId);
    if (!original(recipient, record->transaction.cleanse->characterId, outcome.recipientGeneration, outcome.recipientWorldGeneration))
    {
        record->recipientSettled = true;
    }
    else if (!record->recipientSettled)
    {
        auto sends = PrepareCleanseMedicineRecipientSends(*recipient, *record, true);
        if (!sends)
        {
            return false;
        }
        ApplyCleanseMedicineRecipient(*recipient, *record, true, *sends);
        recipient->cleanseMedicinePending = false;
        recipient->cleanseMedicineStatusIds.clear();
        record->recipientSettled = true;
        runtime_.FanStatusToParty(recipient->ActorId(), *sends);
        runtime_.AppendPendingSessionSends(recipient->sessionId, std::move(*sends));
    }
    return record->sourceSettled && record->recipientSettled;
}

bool MapRuntimeInventory::HasUnsettledTonicParticipant(const std::uint32_t characterId) const
{
    for (const auto& [id, record] : resourceMedicines_)
    {
        const auto recipientId = record->tonic                              ? record->tonic->pending.characterId
                                 : record->transaction.friendlyStatusEffect ? record->transaction.friendlyStatusEffect->characterId
                                 : record->transaction.cleanse              ? record->transaction.cleanse->characterId
                                                                            : 0U;
        if ((!record->tonic && !record->friendlyStatusEffect && !record->cleanse) ||
            (record->transaction.before.id != characterId && recipientId != characterId))
        {
            continue;
        }
        if (record->transaction.state == ResourceMedicineState::Refused)
        {
            continue;
        }
        if (record->transaction.state != ResourceMedicineState::Saved || !record->savedCharacter ||
            (!record->published && !(record->actionEnded && record->sourceSettled && record->recipientSettled)))
        {
            return true;
        }
    }
    return false;
}

std::vector<TonicStatusSnapshotRecord> MapRuntimeInventory::TonicSnapshotRecords(const std::uint32_t characterId) const
{
    std::vector<TonicStatusSnapshotRecord> records;
    for (const auto& [id, record] : resourceMedicines_)
    {
        if (!record->tonic && !record->friendlyStatusEffect && !record->cleanse)
        {
            continue;
        }
        const bool sourceParticipant = record->transaction.before.id == characterId;
        const bool shell             = record->transaction.purpose == ResourceMedicinePurpose::FriendlyShell;
        const bool source            = sourceParticipant && !shell && !record->cleanse;
        const bool recipient         = record->tonic && record->tonic->pending.characterId == characterId;
        const bool selectedRecipient = record->transaction.friendlyStatusEffect &&
                                       record->transaction.friendlyStatusEffect->characterId == characterId;
        const bool protectRecipient  = selectedRecipient && !shell;
        const bool shellRecipient    = selectedRecipient && shell;
        const bool cleanseRecipient  = record->cleanse && record->transaction.cleanse &&
                                       record->transaction.cleanse->characterId == characterId;
        if (sourceParticipant || recipient || selectedRecipient || cleanseRecipient)
        {
            records.push_back({ record->transaction.before.id, record->generation, record->worldGeneration, record->event, source, recipient, protectRecipient, shellRecipient, cleanseRecipient, {} });
            if (cleanseRecipient)
            {
                for (const auto& selected : record->transaction.cleanse->selected)
                {
                    records.back().cleanseStatusIds.push_back(selected.statusId);
                }
            }
        }
    }
    std::sort(records.begin(), records.end(), [](const auto& left, const auto& right)
              {
                  return std::array<std::uint64_t, 4>{ left.sourceCharacterId, left.sourceRegistrationGeneration, left.sourceWorldRegistrationGeneration, left.eventGeneration } <
                         std::array<std::uint64_t, 4>{ right.sourceCharacterId, right.sourceRegistrationGeneration, right.sourceWorldRegistrationGeneration, right.eventGeneration };
              });
    return records;
}

bool MapRuntimeInventory::PrepareTonicStatusValidationSnapshot(const std::uint32_t                           sessionId,
                                                               std::optional<TonicStatusValidationSnapshot>& validationSnapshot)
{
    validationSnapshot.reset();
    auto* session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character)
    {
        return true;
    }
    if (session->resourceMedicineSaving || session->tonicMedicineSaving || session->friendlyProtectMedicineSaving ||
        session->cleanseMedicineSaving || !SettleResourceMedicineForAdmission(session->ActorId()))
    {
        return false;
    }
    session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->character || HasUnsettledTonicParticipant(session->ActorId()))
    {
        return false;
    }
    auto records = TonicSnapshotRecords(session->ActorId());
    if (records.empty())
    {
        return true;
    }
    TonicStatusValidationSnapshot captured;
    captured.characterId                 = session->ActorId();
    captured.registrationGeneration      = session->registrationGeneration;
    captured.worldRegistrationGeneration = session->worldRegistrationGeneration;
    captured.records                     = std::move(records);
    const bool source                    = std::any_of(captured.records.begin(), captured.records.end(), [](const auto& row)
                                                       {
                                        return row.sourceRole;
                                                       });
    const bool recipient                 = std::any_of(captured.records.begin(), captured.records.end(), [](const auto& row)
                                                       {
                                           return row.recipientRole;
                                                       });
    const bool protectRecipient          = std::any_of(captured.records.begin(), captured.records.end(), [](const auto& row)
                                                       {
                                                  return row.protectRecipientRole;
                                                       });
    const bool shellRecipient            = std::any_of(captured.records.begin(), captured.records.end(), [](const auto& row)
                                                       {
                                                return row.shellRecipientRole;
                                                       });
    if (!selectCleanseSnapshotRows(*session->character, captured.records, captured.cleanse))
    {
        return false;
    }
    if ((source && !selectTonicSnapshotRow(*session->character, static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated), captured.medicated)) ||
        (recipient && (!selectTonicSnapshotRow(*session->character,
                                               static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness),
                                               captured.weakness) ||
                       !selectTonicSnapshotRow(*session->character,
                                               static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath),
                                               captured.brinkOfDeath))) ||
        (protectRecipient && !selectTonicSnapshotRow(*session->character, static_cast<std::uint32_t>(bahamut::StatusEffect::Protect), captured.protect)) ||
        (shellRecipient && !selectTonicSnapshotRow(*session->character, static_cast<std::uint32_t>(bahamut::StatusEffect::Shell), captured.shell)))
    {
        return false;
    }
    validationSnapshot = std::move(captured);
    return true;
}

bool MapRuntimeInventory::ValidateTonicStatusValidationSnapshot(const MapPacketProcessorEvent& event) const
{
    if (!event.persistenceCharacter)
    {
        return !event.tonicStatusValidationSnapshot && TonicSnapshotRecords(event.sessionId).empty();
    }
    const auto& character = *event.persistenceCharacter;
    const auto  current   = TonicSnapshotRecords(character.id);
    if (!event.tonicStatusValidationSnapshot)
    {
        return current.empty();
    }
    const auto& validationSnapshot = *event.tonicStatusValidationSnapshot;
    // A finished record erased since the capture is fine; a new one is not.
    const bool  onlyCapturedRecords = std::all_of(current.begin(), current.end(), [&validationSnapshot](const auto& row)
                                                  {
                                                     return std::find(validationSnapshot.records.begin(), validationSnapshot.records.end(), row) != validationSnapshot.records.end();
                                                  });
    const auto& records             = validationSnapshot.records;
    if (validationSnapshot.characterId != character.id || validationSnapshot.registrationGeneration != event.positionPersistenceRegistrationGeneration ||
        validationSnapshot.worldRegistrationGeneration != event.persistenceWorldRegistrationGeneration ||
        !onlyCapturedRecords || HasUnsettledTonicParticipant(character.id))
    {
        return false;
    }
    const auto* replacement = runtime_.sessions_.FindSessionByCharacterId(character.id);
    if (replacement && (replacement->registrationGeneration != validationSnapshot.registrationGeneration ||
                        replacement->worldRegistrationGeneration != validationSnapshot.worldRegistrationGeneration))
    {
        return false;
    }
    const auto generation = runtime_.Movement().positionPersistenceRegistrationGenerations_.find(character.id);
    if (generation != runtime_.Movement().positionPersistenceRegistrationGenerations_.end() && generation->second > validationSnapshot.registrationGeneration)
    {
        return false;
    }
    const bool                                                                  source           = std::any_of(records.begin(), records.end(), [](const auto& row)
                                                                                                               {
                                        return row.sourceRole;
                                                                                                               });
    const bool                                                                  recipient        = std::any_of(records.begin(), records.end(), [](const auto& row)
                                                                                                               {
                                           return row.recipientRole;
                                                                                                               });
    const bool                                                                  protectRecipient = std::any_of(records.begin(), records.end(), [](const auto& row)
                                                                                                               {
                                                  return row.protectRecipientRole;
                                                                                                               });
    const bool                                                                  shellRecipient   = std::any_of(records.begin(), records.end(), [](const auto& row)
                                                                                                               {
                                                return row.shellRecipientRole;
                                                                                                               });
    std::optional<CharacterStatusEffect>                                        medicated;
    std::optional<CharacterStatusEffect>                                        weakness;
    std::optional<CharacterStatusEffect>                                        brink;
    std::optional<CharacterStatusEffect>                                        protect;
    std::optional<CharacterStatusEffect>                                        shell;
    std::vector<std::pair<std::uint32_t, std::optional<CharacterStatusEffect>>> cleanse;
    if (!selectCleanseSnapshotRows(character, records, cleanse) || cleanse.size() != validationSnapshot.cleanse.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < cleanse.size(); ++index)
    {
        if (cleanse[index].first != validationSnapshot.cleanse[index].first ||
            !sameSavedTonicRow(cleanse[index].second, validationSnapshot.cleanse[index].second))
        {
            return false;
        }
    }
    return (!source || (selectTonicSnapshotRow(character, static_cast<std::uint32_t>(bahamut::StatusEffect::Medicated), medicated) && sameSavedTonicRow(medicated, validationSnapshot.medicated))) &&
           (!recipient || (selectTonicSnapshotRow(character, static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness), weakness) &&
                           selectTonicSnapshotRow(character, static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath), brink) &&
                           sameSavedTonicRow(weakness, validationSnapshot.weakness) && sameSavedTonicRow(brink, validationSnapshot.brinkOfDeath))) &&
           (!protectRecipient || (selectTonicSnapshotRow(character, static_cast<std::uint32_t>(bahamut::StatusEffect::Protect), protect) && sameSavedTonicRow(protect, validationSnapshot.protect))) &&
           (!shellRecipient || (selectTonicSnapshotRow(character, static_cast<std::uint32_t>(bahamut::StatusEffect::Shell), shell) && sameSavedTonicRow(shell, validationSnapshot.shell)));
}

bool MapRuntimeInventory::SettleResourceMedicineForAdmission(std::uint32_t characterId)
{
    const MapRuntime::OperationScope operation(runtime_);
    // A superseded End settles for the newer login too, so its session can end.
    const SuspendCharacterSessionOwnership               replacementSettle;
    std::vector<std::shared_ptr<ResourceMedicineRecord>> owned;
    for (const auto& [sourceId, record] : resourceMedicines_)
    {
        if (record->transaction.before.id == characterId || (record->tonic && record->tonic->pending.characterId == characterId) || (record->transaction.friendlyStatusEffect && record->transaction.friendlyStatusEffect->characterId == characterId) || (record->transaction.cleanse && record->transaction.cleanse->characterId == characterId))
        {
            owned.push_back(record);
        }
    }
    for (const auto& record : owned)
    {
        if (!RetryResourceMedicineRecord(record))
        {
            return false;
        }
    }
    return true;
}

void MapRuntimeInventory::RetryResourceMedicines(const std::uint64_t now)
{
    std::vector<std::shared_ptr<ResourceMedicineRecord>> pending;
    for (const auto& [id, record] : resourceMedicines_)
    {
        static_cast<void>(id);
        if (!record->published && record->transaction.state != ResourceMedicineState::Refused &&
            !(record->actionEnded && record->sourceSettled && record->recipientSettled))
        {
            pending.push_back(record);
        }
    }
    for (const auto& record : pending)
    {
        if (record->harmful && !runtime_.outerGenericVars_ &&
            record->transaction.state != ResourceMedicineState::Saving &&
            record->transaction.state != ResourceMedicineState::Conflict)
        {
            const bool elapsed = std::any_of(record->harmful->slots.begin(), record->harmful->slots.end(), [now](const HarmfulMedicineSlot& slot)
                                             {
                                                 return slot.effect.IsExpired(now);
                                             });
            if (elapsed)
            {
                record->actionEnded = true;
                if (record->transaction.state == ResourceMedicineState::Pending)
                {
                    record->transaction.state = ResourceMedicineState::Refused;
                    record->sourceSettled     = true;
                    record->recipientSettled  = true;
                    if (auto* source = runtime_.sessions_.GetSession(record->sessionId); source && source->character &&
                                                                                         source->ActorId() == record->transaction.before.id &&
                                                                                         source->registrationGeneration == record->generation &&
                                                                                         source->worldRegistrationGeneration == record->worldGeneration)
                    {
                        source->resourceMedicineInventoryUnknown = false;
                    }
                    continue;
                }
            }
        }
        static_cast<void>(RetryResourceMedicineRecord(record));
    }
    // A finished record is only needed for the replay guard; a session-end
    // snapshot tolerates its removal. Fully settled counts as finished only
    // when saved, as in HasUnsettledTonicParticipant.
    std::erase_if(resourceMedicines_, [this](const auto& entry)
                  {
                      const auto& record  = *entry.second;
                      const bool  settled = record.actionEnded && record.sourceSettled && record.recipientSettled &&
                                            record.transaction.state == ResourceMedicineState::Saved && record.savedCharacter;
                      if ((!record.published && record.transaction.state != ResourceMedicineState::Refused && !settled) ||
                          record.transaction.state == ResourceMedicineState::Saving ||
                          record.transaction.state == ResourceMedicineState::Conflict)
                      {
                          return false;
                      }
                      const auto* session = runtime_.sessions_.GetSession(record.sessionId);
                      return !session || session->registrationGeneration != record.generation ||
                             session->resourceMedicineEventGeneration != record.event;
                  });
}

namespace
{

bool matchesFoodEvent(const MapSession& session, const MapLuaRuntimeStatus& status, const MapLuaOwnedFoodRequest& request)
{
    const auto selected   = CommandTargetId(session);
    const auto itemTarget = selected == kInvalidActorId ? 0U : selected;
    if (!session.character || session.registrationGeneration != status.sessionGeneration ||
        session.ActorId() != status.characterId || status.hook != MapLuaHookKind::Event ||
        (status.dispatchProvenance != MapLuaDispatchProvenance::EventStart &&
         (status.dispatchProvenance != MapLuaDispatchProvenance::CoroutineComplete ||
          status.functionName != "onEventStarted" || status.eventCoroutineId != 0)) ||
        status.scriptPath != "commands/client/ItemCommand" ||
        !IsStaticActorId(request.eventOwner) || MaskBattleCommandId(request.eventOwner) != static_cast<std::uint32_t>(bahamut::Command::Item) ||
        session.currentEventOwner != request.eventOwner || session.currentEventType != request.eventType ||
        session.currentEventName != request.eventName || itemTarget != request.targetActorId ||
        (request.targetActorId != 0 && request.targetActorId != session.ActorId()))
    {
        return false;
    }
    const auto decoded = DecodeLuaParams(session.currentEventLuaParams);
    if (!decoded.Succeeded() || decoded.arguments.empty())
    {
        return false;
    }
    const auto& reference = decoded.arguments.front();
    return reference.type == MapLuaRuntimeActionArgumentType::ItemRef &&
           reference.actorId == session.ActorId() && reference.itemRefPackageId == request.packageId &&
           reference.itemRefSlot == request.slot;
}

void replaceOwnedStatus(CharacterCore& target, const CharacterCore& authoritative, const std::uint32_t id)
{
    std::erase_if(target.statusEffects, [id](const auto& row)
                  {
                      return row.statusId == id;
                  });
    for (const auto& row : authoritative.statusEffects)
    {
        if (row.statusId == id)
        {
            target.statusEffects.push_back(row);
        }
    }
}

bool sameOwnedStatus(const CharacterCore& left, const CharacterCore& right, const std::uint32_t id)
{
    const auto a = FindCharacterStatusEffectIndex(left, id);
    const auto b = FindCharacterStatusEffectIndex(right, id);
    if (a.has_value() != b.has_value())
    {
        return false;
    }
    if (!a)
    {
        return true;
    }
    const auto& x = left.statusEffects[*a];
    const auto& y = right.statusEffects[*b];
    return x.statusId == y.statusId && x.duration == y.duration && x.magnitude == y.magnitude &&
           x.tick == y.tick && x.tier == y.tier && x.extra == y.extra;
}

// A Sanction change moves the maxima without healing: current HP and MP only clamp.
void keepCurrentResources(CharacterParameters& projected, const CharacterParameters& current)
{
    projected.hp = std::min(current.hp, projected.hpMax);
    projected.mp = std::min(current.mp, projected.mpMax);
}

std::string itemRecastVarName(const std::uint32_t itemId)
{
    return "itemRecast" + std::to_string(itemId);
}

void replaceItemRecastVars(CharacterCore& target, const CharacterCore& authoritative)
{
    const auto isRecast = [](const CharacterVar& var)
    {
        return var.name.starts_with("itemRecast");
    };
    std::erase_if(target.vars, isRecast);
    std::copy_if(authoritative.vars.begin(), authoritative.vars.end(), std::back_inserter(target.vars), isRecast);
}

} // namespace

bool MapRuntimeInventory::ReloadFoodUse(MapRuntimeResult& result, std::uint32_t sessionId)
{
    auto* session = runtime_.sessions_.GetSession(sessionId);
    if (!session || !session->foodReloadPending)
    {
        return true;
    }
    if (!session->character || runtime_.outerGenericVars_ || session->foodUseSaving || (session->tonicMedicineSaving || session->friendlyProtectMedicineSaving || session->cleanseMedicineSaving))
    {
        return false;
    }
    const auto          generation  = session->registrationGeneration;
    const auto          characterId = session->ActorId();
    CharacterLoadResult loaded;
    {
        session->foodUseSaving = true;
        GenericVarScopeExit saving{ [this, sessionId, generation]
                                    {
                                        if (auto* current = runtime_.sessions_.GetSession(sessionId); current && current->registrationGeneration == generation)
                                        {
                                            current->foodUseSaving = false;
                                        }
                                    } };
        loaded = LoadSynthesisCharacterFenced(characterId);
    }
    session = runtime_.sessions_.GetSession(sessionId);
    if (!loaded.Succeeded() || !session || !session->character ||
        session->registrationGeneration != generation || session->ActorId() != characterId)
    {
        return false;
    }
    MapSession copy = *session;
    ApplyAirshipInventory(*copy.character, *loaded.character, session->character->nextGeneratedServerItemIdFloor);
    for (const auto id : kItemUseStatusIds)
    {
        replaceOwnedStatus(*copy.character, *loaded.character, id);
    }
    replaceItemRecastVars(*copy.character, *loaded.character);
    if (!runtime_.RecalculateCharacterStats(*copy.character))
    {
        return false;
    }
    constexpr auto kSanction = static_cast<std::uint32_t>(bahamut::StatusEffect::Sanction);
    if (FindCharacterStatusEffectIndex(*session->character, kSanction).has_value() !=
        FindCharacterStatusEffectIndex(*copy.character, kSanction).has_value())
    {
        keepCurrentResources(copy.character->parameters, session->character->parameters);
    }
    if (TonicRecipientProjectionHeld(*session, copy.character->parameters))
    {
        return false;
    }
    if (!runtime_.TonicStatusCapacityAllows(*session, copy.character->statusEffects))
    {
        return false;
    }
    std::vector<protocol::SubPacket> sends;
    auto                             status = BuildActorStatusSnapshotPacket(characterId, copy.character->statusEffects);
    if (!status || !BuildInventoryResync(characterId, *copy.character, *session->character, sends) ||
        !runtime_.AppendPlayerStatProperties(sends, copy))
    {
        return false;
    }
    sends.push_back(std::move(*status));
    const auto reloadedAt = CurrentMillisecondsUtc();
    if (!appendMovedStatusSlots(sends, characterId, session->character->statusEffects, copy.character->statusEffects, session->statusEffects, reloadedAt, kItemUseStatusIds, reloadedAt))
    {
        return false;
    }
    ApplyAirshipInventory(*session->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    for (const auto id : kItemUseStatusIds)
    {
        replaceOwnedStatus(*session->character, *copy.character, id);
        session->statusEffects.Remove(ToEffectId(id - kCharacterStatusEffectIdBase));
        if (const auto index = FindCharacterStatusEffectIndex(*session->character, id))
        {
            session->statusEffects.Add(StatusEffect::FromCharacterRow(session->character->statusEffects[*index], reloadedAt));
        }
    }
    replaceItemRecastVars(*session->character, *copy.character);
    session->character->parameters               = copy.character->parameters;
    session->character->battleTemp               = copy.character->battleTemp;
    session->character->foodBonuses              = std::move(copy.character->foodBonuses);
    session->character->attributeMedicineBonuses = std::move(copy.character->attributeMedicineBonuses);
    CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
    session->foodReloadPending = false;
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    return true;
}

bool MapRuntimeInventory::ApplyLuaPlayerUseFood(MapRuntimeResult& result, const MapLuaRuntimeStatus& status, const MapLuaRuntimeAction& action)
{
    auto*      session = runtime_.sessions_.GetSession(status.sessionId);
    const auto fail    = [&](std::string_view message)
    {
        SetLuaActionFailure(result, status, std::string(message));
        // Answer only the still-owned event; never close a replacement event.
        const auto* current = runtime_.sessions_.GetSession(status.sessionId);
        if (action.foodRequest && current && matchesFoodEvent(*current, status, *action.foodRequest))
        {
            auto ended = runtime_.EndCurrentEvent(status.sessionId);
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(ended.clientSends.begin()), std::make_move_iterator(ended.clientSends.end()));
        }
        return false;
    };
    if (!session || !session->character || (session->tonicMedicineSaving || session->friendlyProtectMedicineSaving || session->cleanseMedicineSaving) || !action.foodRequest || !runtime_.luaRuntime_ || runtime_.outerGenericVars_ ||
        !matchesFoodEvent(*session, status, *action.foodRequest) || !AirshipInventoryReady(*session) ||
        session->activeTradeTransaction)
    {
        return fail("food owner/event or inventory authority unavailable");
    }
    const auto  request = *action.foodRequest;
    const auto* timed   = FindTimedItemEffect(request.itemId);
    const auto  food    = timed ? std::nullopt : runtime_.luaRuntime_->FindFoodData(request.itemId);
    // Food with magical-critical potency has no profile until combat reads that stat.
    if ((!food && !timed) || request.quality == 0 || request.packageId != kCharacterItemPackageNormal)
    {
        return fail("food profile or stack quality unavailable");
    }
    const auto* package = FindCharacterItemPackage(*session->character, request.packageId);
    if (!package || request.slot >= package->items.size())
    {
        return fail("food owned slot unavailable");
    }
    const auto item = package->items[request.slot];
    if (request.serverItemId == 0 || item.serverItemId != request.serverItemId || item.itemId != request.itemId ||
        item.quantity != request.quantity || item.quantity == 0 || item.quality != request.quality ||
        (session->synthesisTransaction && session->synthesisTransaction->transaction.ClaimsItem(item.serverItemId)))
    {
        return fail("food exact instance or custody mismatch");
    }
    const auto now        = CurrentMillisecondsUtc();
    const auto nowSeconds = static_cast<std::uint32_t>(now / 1000U);
    const auto statusId   = timed ? timed->statusId : static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed);
    if (timed)
    {
        const auto name = itemRecastVarName(timed->itemId);
        if (std::ranges::any_of(session->character->vars, [&](const CharacterVar& var)
                                {
                                    return var.name == name && var.expiry > nowSeconds;
                                }))
        {
            return fail("item recast active");
        }
    }
    else if (const auto* currentFood = session->statusEffects.Get(ToEffectId(statusId - kCharacterStatusEffectIdBase));
             currentFood && now < currentFood->appliedAt + static_cast<std::uint64_t>(food->recast) * 1000U)
    {
        return fail("food recast active");
    }
    const auto before     = *session->character;
    const auto zoneId     = session->zoneId;
    const auto instanceId = session->character->currentContentInstanceId;
    MapSession copy       = *session;
    const auto debit      = exactSlotDebit(request.packageId, request.slot, item);
    auto       inventory  = ApplyInventoryOperations(*copy.character, copy.ActorId(), std::span(&debit, 1));
    if (!inventory.Succeeded() ||
        (session->synthesisTransaction && !session->synthesisTransaction->transaction.PreservesClaims(*copy.character)))
    {
        return fail("food debit preparation failed");
    }
    CharacterStatusEffect row;
    row.statusId = statusId;
    if (timed)
    {
        // A second use replaces the status with a fresh timer and cap (CALIBRATION).
        row.duration  = timed->durationSeconds;
        row.magnitude = timed->bonusCap;
        row.tier      = 1U;
        row.extra     = now + std::uint64_t{ timed->durationSeconds } * 1000U;
    }
    else
    {
        row.duration  = IsHighQualityConsumable(item.quality) ? HqConsumableDuration(food->duration) : food->duration;
        row.magnitude = food->experiencePercent;
        row.tier      = IsHighQualityConsumable(item.quality) ? kHqWellFedTier : std::uint8_t{ 1U };
        row.extra     = food->itemId;
    }
    std::erase_if(copy.character->statusEffects, [&](const auto& existing)
                  {
                      return existing.statusId == row.statusId;
                  });
    copy.character->statusEffects.push_back(row);
    if (CountPresentedStatusEffects(copy.character->statusEffects, copy.character->statusEffects.size()) >
            protocol::map::kSetActorStatusAllCount ||
        !runtime_.RecalculateCharacterStats(*copy.character))
    {
        return fail("food status/stat preparation failed");
    }
    if (timed)
    {
        keepCurrentResources(copy.character->parameters, before.parameters);
    }
    if (TonicRecipientProjectionHeld(*session, copy.character->parameters))
    {
        return fail("food projection conflicts with pending tonic raise");
    }
    if (!runtime_.TonicStatusCapacityAllows(*session, copy.character->statusEffects))
    {
        return fail("food packet preparation failed");
    }
    auto statusPacket = BuildActorStatusSnapshotPacket(copy.ActorId(), copy.character->statusEffects);
    auto eventPacket  = protocol::map::BuildEndEventPacket(status.sessionId, request.eventOwner, request.eventName, request.eventType, 0, 0);
    // Eating for food, the generic item use (bahamut.animation.ITEM_USE_GENERIC) otherwise.
    auto                             animation = protocol::map::BuildUnknown0xDAPacket(copy.ActorId(), timed ? 0x05FA1001U : 0x05FA3065U);
    std::vector<protocol::SubPacket> sends     = std::move(inventory.clientSends);
    if (!statusPacket || !eventPacket || !animation || !runtime_.AppendPlayerStatProperties(sends, copy))
    {
        return fail("food packet preparation failed");
    }
    sends.push_back(std::move(*statusPacket));
    if (!appendMovedStatusSlots(sends, copy.ActorId(), session->character->statusEffects, copy.character->statusEffects, session->statusEffects, now, std::array{ row.statusId }, now))
    {
        return fail("food packet preparation failed");
    }
    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    CharacterSaveResult saved;
    {
        session->foodUseSaving = true;
        GenericVarScopeExit saving{ [this, id = status.sessionId, generation = status.sessionGeneration]
                                    {
                                        if (auto* current = runtime_.sessions_.GetSession(id); current && current->registrationGeneration == generation)
                                        {
                                            current->foodUseSaving = false;
                                        }
                                    } };
        const CharacterTransactionResult transaction = RunCharacterTransaction(
            before.id,
            [&]()
            {
                CharacterSaveResult written = WriteItemChangesInCurrentTransaction(before.id, inventory.stateChanges);
                if (!written.Succeeded())
                {
                    return written;
                }
                written = SaveStatusRowInCurrentTransaction(before.id, row);
                if (!written.Succeeded() || !timed)
                {
                    return written;
                }
                return SetCharacterVar(before.id, itemRecastVarName(timed->itemId), 1, nowSeconds + timed->recastSeconds);
            });
        resultCode = transaction.outcome;
        saved      = transaction.save;
    }
    session = runtime_.sessions_.GetSession(status.sessionId);
    if (!session || !session->character || session->registrationGeneration != status.sessionGeneration)
    {
        return fail("food owner changed during save");
    }
    const auto* currentPackage = FindCharacterItemPackage(*session->character, request.packageId);
    const bool  unchanged      = matchesFoodEvent(*session, status, request) && session->zoneId == zoneId &&
                                 session->character->currentContentInstanceId == instanceId && currentPackage &&
                                 request.slot < currentPackage->items.size() &&
                                 currentPackage->items[request.slot].serverItemId == item.serverItemId &&
                                 currentPackage->items[request.slot].itemId == item.itemId &&
                                 currentPackage->items[request.slot].quantity == item.quantity &&
                                 currentPackage->items[request.slot].quality == item.quality &&
                                 session->character->parameters == before.parameters &&
                                 session->character->battleTemp.generalParameters == before.battleTemp.generalParameters &&
                                 sameOwnedStatus(*session->character, before, statusId);
    if (!saved.Succeeded() || resultCode != InventorySaveResult::Saved || !unchanged)
    {
        session->foodReloadPending      = resultCode != InventorySaveResult::NotSaved;
        result.characterRepositoryError = saved.error;
        return fail("food persistence outcome not published");
    }
    ApplyAirshipInventory(*session->character, *copy.character, copy.character->nextGeneratedServerItemIdFloor);
    replaceOwnedStatus(*session->character, *copy.character, statusId);
    if (timed)
    {
        const auto name = itemRecastVarName(timed->itemId);
        std::erase_if(session->character->vars, [&](const CharacterVar& var)
                      {
                          return var.name == name;
                      });
        session->character->vars.push_back({ name, 1, nowSeconds + timed->recastSeconds });
    }
    session->character->parameters               = copy.character->parameters;
    session->character->battleTemp               = copy.character->battleTemp;
    session->character->foodBonuses              = std::move(copy.character->foodBonuses);
    session->character->attributeMedicineBonuses = std::move(copy.character->attributeMedicineBonuses);
    session->statusEffects.Add(StatusEffect::FromCharacterRow(row, now));
    CopyPlayerParametersToBattleEntity(session->character->parameters, *session);
    auto ended = runtime_.EndCurrentEvent(status.sessionId);
    if (!ended.Succeeded())
    {
        session->foodReloadPending = true;
        return fail("food saved event projection requires reload");
    }
    sends.insert(sends.end(), std::make_move_iterator(ended.clientSends.begin()), std::make_move_iterator(ended.clientSends.end()));
    sends.push_back(std::move(*animation));
    if (timed)
    {
        AppendStatusGainRow(sends, session->ActorId(), statusId);
    }
    result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(sends.begin()), std::make_move_iterator(sends.end()));
    return true;
}

[[nodiscard]] bool AppendCharaStateAtQuicklyForAll(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId,
    std::uint16_t                     hp,
    std::uint16_t                     hpMax,
    std::uint16_t                     mp,
    std::uint16_t                     mpMax,
    std::uint16_t                     tp)
{
    const std::array<protocol::map::SetActorPropertyValue, 5> values = {
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.hp[0]"), hp),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.hpMax[0]"), hpMax),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.mp"), mp),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterSave.mpMax"), mpMax),
        protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.parameterTemp.tp"), tp),
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId, "charaWork/stateAtQuicklyForAll", values);
    if (!packet.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*packet));
    return true;
}

} // namespace bahamut::map
