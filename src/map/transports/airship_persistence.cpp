#include "airship_persistence.h"
#include "actor/character_session_owner.h"

#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "session_lifecycle.h"

#include "db/database.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

[[noreturn]] void airshipAbort(AirshipRepositoryResult& result, AirshipBookingError error)
{
    result.error = error;
    throw TransactionAbort{};
}

AirshipSaveResult airshipResultCode(const InventoryTransactionDetail& detail)
{
    switch (InventoryResultCode(detail))
    {
        case InventorySaveResult::Saved:
            return AirshipSaveResult::Saved;
        case InventorySaveResult::NotSaved:
            return AirshipSaveResult::NotSaved;
        case InventorySaveResult::Unknown:
            break;
    }
    return AirshipSaveResult::Unknown;
}

std::vector<RawItem> readAirshipOwnedItems(std::uint32_t id, AirshipRepositoryResult& result)
{
    auto error = CharacterRepositoryError::None;
    try
    {
        return ReadOwnedRawItems(id, error);
    }
    catch (const TransactionAbort&)
    {
        result.error = error == CharacterRepositoryError::QueryFailed ? AirshipBookingError::RepositoryFailed : AirshipBookingError::InvalidSnapshot;
        throw;
    }
}

constexpr std::string_view kAirshipInsertDealingSql =
    "INSERT INTO item_instance_dealing (item_instance_id,dealing_value,dealing_mode,dealing_attached1,"
    "dealing_attached2,dealing_attached3,dealing_tag,bazaar_mode) VALUES (?,?,?,?,?,?,?,?)";

bool sameAirshipPosition(const CharacterPosition& a, const CharacterPosition& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z && a.rotation == b.rotation;
}

bool sameAirshipPlacement(const AirshipPlacement& a, const AirshipPlacement& b)
{
    return a.zoneId == b.zoneId && sameAirshipPosition(a.position, b.position) && a.spawnType == b.spawnType &&
           a.privateArea == b.privateArea && a.privateAreaType == b.privateAreaType &&
           a.contentReturn.has_value() == b.contentReturn.has_value() &&
           (!a.contentReturn || (a.contentReturn->zoneId == b.contentReturn->zoneId &&
                                 sameAirshipPosition(a.contentReturn->position, b.contentReturn->position)));
}

bool validAirshipPlacement(const AirshipPlacement& p)
{
    // Character zone columns are SMALLINT UNSIGNED and coordinates are FLOAT.
    constexpr std::uint32_t kMaxZone = std::numeric_limits<std::uint16_t>::max();
    const auto              storable = [](const CharacterPosition& v)
    {
        constexpr double limit = std::numeric_limits<float>::max();
        return std::abs(v.x) <= limit && std::abs(v.y) <= limit && std::abs(v.z) <= limit && std::abs(v.rotation) <= limit;
    };
    if (p.zoneId == 0 || p.zoneId > kMaxZone || !storable(p.position))
    {
        return false;
    }
    if (p.privateArea)
    {
        if (p.privateArea->empty() || p.privateArea->size() > 32 || IsContentPrivateAreaName(*p.privateArea))
        {
            return false;
        }
    }
    else if (p.privateAreaType != 0)
    {
        return false;
    }
    return !p.contentReturn || (p.contentReturn->zoneId != 0 && p.contentReturn->zoneId <= kMaxZone && storable(p.contentReturn->position));
}

// All-NULL columns are Absent. Any partial, unsupported or invalid layout is
// Malformed and leaves the financial row readable for repair.
void readAirshipOrigin(const db::ResultSet& rows, AirshipBooking& b)
{
    constexpr std::array<const char*, 6> kRequired = { "origin_snapshot_version", "origin_x", "origin_y", "origin_z", "origin_rotation", "origin_spawn_type" };
    constexpr std::array<const char*, 5> kReturn   = { "origin_return_zone_id", "origin_return_x", "origin_return_y", "origin_return_z", "origin_return_rotation" };
    const auto                           nulls     = [&](const auto& names)
    {
        return std::size_t(std::count_if(names.begin(), names.end(), [&](const char* name)
                                         {
                                             return rows.IsNull(name);
                                         }));
    };
    const auto requiredNulls = nulls(kRequired);
    const auto returnNulls   = nulls(kReturn);
    const bool areaNull      = rows.IsNull("origin_private_area");
    const bool typeNull      = rows.IsNull("origin_private_area_type");
    b.origin.reset();
    if (requiredNulls == kRequired.size() && returnNulls == kReturn.size() && areaNull && typeNull)
    {
        b.originStatus = AirshipOriginStatus::Absent;
        return;
    }
    b.originStatus = AirshipOriginStatus::Malformed;
    if (requiredNulls != 0 || (returnNulls != 0 && returnNulls != kReturn.size()) || areaNull != typeNull ||
        rows.Get<std::uint16_t>("origin_snapshot_version") != kAirshipOriginSnapshotVersion)
    {
        return;
    }
    AirshipPlacement origin;
    origin.zoneId    = b.originZoneId;
    origin.position  = { rows.Get<double>("origin_x"), rows.Get<double>("origin_y"), rows.Get<double>("origin_z"), rows.Get<double>("origin_rotation") };
    origin.spawnType = rows.Get<std::uint8_t>("origin_spawn_type");
    if (!areaNull)
    {
        origin.privateArea     = rows.Get<std::string>("origin_private_area");
        origin.privateAreaType = rows.Get<std::uint32_t>("origin_private_area_type");
    }
    if (returnNulls == 0)
    {
        origin.contentReturn = CharacterContentReturn{
            rows.Get<std::uint32_t>("origin_return_zone_id"),
            { rows.Get<double>("origin_return_x"), rows.Get<double>("origin_return_y"), rows.Get<double>("origin_return_z"), rows.Get<double>("origin_return_rotation") }
        };
    }
    if (validAirshipPlacement(origin))
    {
        b.origin       = std::move(origin);
        b.originStatus = AirshipOriginStatus::Captured;
    }
}

std::optional<AirshipBooking> readAirshipBooking(std::uint32_t id, bool& valid)
{
    valid     = false;
    auto rows = db::PreparedStmt(kLockAirshipBookingSql, id);
    if (!rows)
    {
        return std::nullopt;
    }
    if (!rows->Next())
    {
        valid = true;
        return std::nullopt;
    }
    AirshipBooking b;
    b.characterId          = rows->Get<std::uint32_t>("character_id");
    const auto bookingId   = AirshipOperationId::Parse(rows->Get<std::string>("booking_id"));
    const auto operationId = AirshipOperationId::Parse(rows->Get<std::string>("last_operation_id"));
    if (!bookingId || !operationId || rows->Get<std::uint16_t>("payment_format_version") != 1)
    {
        return std::nullopt;
    }
    b.bookingId                   = *bookingId;
    b.lastOperationId             = *operationId;
    b.version                     = rows->Get<std::uint64_t>("version");
    b.lastOperationKind           = rows->Get<AirshipOperationKind>("last_operation_kind");
    b.state                       = rows->Get<AirshipFinancialState>("state");
    b.bookedUtcMillis             = rows->Get<std::int64_t>("booked_utc_ms");
    b.departureUtcMillis          = rows->Get<std::int64_t>("departure_utc_ms");
    b.updatedUtcMillis            = rows->Get<std::int64_t>("updated_utc_ms");
    b.originZoneId                = rows->Get<std::uint32_t>("origin_zone_id");
    auto& q                       = b.quote;
    q.route.attendantActorClassId = rows->Get<std::uint32_t>("attendant_actor_class_id");
    q.route.destinationChoice     = rows->Get<std::uint8_t>("destination_choice");
    q.route.destinationZoneId     = rows->Get<std::uint32_t>("destination_zone_id");
    if (!rows->IsNull("route_ticket_item_id"))
    {
        q.route.ticketItemId = rows->Get<std::uint32_t>("route_ticket_item_id");
    }
    q.route.departureScene = rows->Get<std::string>("departure_scene");
    q.route.arrivalScene   = rows->Get<std::string>("arrival_scene");
    q.destinationExit      = { rows->Get<double>("destination_x"), rows->Get<double>("destination_y"), rows->Get<double>("destination_z"), rows->Get<double>("destination_rotation") };
    q.highestClassLevel    = rows->Get<std::uint16_t>("highest_class_level");
    q.gilFare              = rows->Get<std::uint32_t>("quoted_gil_fare");
    q.payment.kind         = rows->Get<AirshipPaymentKind>("payment_kind");
    q.payment.amount       = rows->Get<std::uint32_t>("payment_amount");
    const bool gil         = q.payment.kind == AirshipPaymentKind::Gil;
    if (!gil)
    {
        q.payment.ticketItemId = rows->Get<std::uint32_t>("payment_item_id");
    }
    if (rows->Get<std::uint16_t>("payment_package_id") != (gil ? 99 : 0) ||
        rows->Get<std::uint32_t>("payment_item_id") != (gil ? kGilItemId : q.payment.ticketItemId.value_or(0)))
    {
        return std::nullopt;
    }
    auto parts = DecodeAirshipPaymentParts(rows->Get<std::string>("payment_parts"));
    if (!parts)
    {
        return std::nullopt;
    }
    b.paymentParts = std::move(*parts);
    if (!rows->IsNull("refund_results"))
    {
        auto receipt = DecodeAirshipRefundParts(rows->Get<std::string>("refund_results"));
        if (!receipt)
        {
            return std::nullopt;
        }
        b.refundParts = std::move(*receipt);
    }
    readAirshipOrigin(*rows, b);
    valid = b.characterId == id && ValidAirshipBooking(b);
    return valid ? std::optional(std::move(b)) : std::nullopt;
}

enum class AirshipOriginWrite
{
    Keep,
    Clear,
    Write,
};

bool persistAirshipBooking(const AirshipBooking& b, const std::optional<AirshipBooking>& previous, AirshipOriginWrite originWrite)
{
    if (!ValidAirshipBooking(b) || (originWrite == AirshipOriginWrite::Write && (!previous || !b.origin)))
    {
        return false;
    }
    const bool gil    = b.quote.payment.kind == AirshipPaymentKind::Gil;
    auto       values = db::detail::lowerBoundValues(b.characterId, b.bookingId.ToString(), b.version, b.lastOperationId.ToString(), std::uint16_t(b.lastOperationKind), std::uint16_t(b.state), b.bookedUtcMillis, b.departureUtcMillis, b.updatedUtcMillis, b.originZoneId, b.quote.route.attendantActorClassId, b.quote.route.destinationZoneId, std::uint16_t(b.quote.route.destinationChoice), b.quote.route.ticketItemId.value_or(0), b.quote.route.departureScene, b.quote.route.arrivalScene, b.quote.destinationExit.x, b.quote.destinationExit.y, b.quote.destinationExit.z, b.quote.destinationExit.rotation, b.quote.highestClassLevel, b.quote.gilFare, std::uint16_t(b.quote.payment.kind), std::uint16_t(gil ? 99 : 0), gil ? kGilItemId : b.quote.payment.ticketItemId.value_or(0), b.quote.payment.amount, std::uint16_t(1), EncodeAirshipPaymentParts(b.paymentParts), b.refundParts.empty() ? std::string{} : EncodeAirshipRefundParts(b.refundParts));
    // Column positions follow the explicit canonical DDL/projection order.
    std::vector<std::string> columns;
    std::string              names(kAirshipBookingColumns);
    for (std::size_t begin = 0; begin < names.size();)
    {
        auto end = names.find(',', begin);
        columns.push_back(names.substr(begin, end - begin));
        if (end == std::string::npos)
        {
            break;
        }
        begin = end + 1;
    }
    if (columns.size() != values.size())
    {
        return false;
    }
    auto placeholder = [](const std::string& column)
    {
        return column == "route_ticket_item_id" ? "NULLIF(?,0)" : column == "refund_results" ? "NULLIF(?,'')"
                                                                                             : "?";
    };
    std::string sql;
    if (previous)
    {
        sql = "UPDATE chara_airship_bookings SET ";
        for (std::size_t i = 0; i < columns.size(); ++i)
        {
            sql += (i ? "," : "") + columns[i] + "=" + placeholder(columns[i]);
        }
        if (originWrite != AirshipOriginWrite::Keep)
        {
            const AirshipPlacement* origin = originWrite == AirshipOriginWrite::Write ? &*b.origin : nullptr;
            const auto              set    = [&](std::string_view column, std::optional<db::BoundValue> value)
            {
                sql += "," + std::string(column) + (value ? "=?" : "=NULL");
                if (value)
                {
                    values.push_back(std::move(*value));
                }
            };
            using Bound     = std::optional<db::BoundValue>;
            const bool area = origin && origin->privateArea;
            const bool back = origin && origin->contentReturn;
            set("origin_snapshot_version", origin ? Bound(kAirshipOriginSnapshotVersion) : std::nullopt);
            set("origin_x", origin ? Bound(origin->position.x) : std::nullopt);
            set("origin_y", origin ? Bound(origin->position.y) : std::nullopt);
            set("origin_z", origin ? Bound(origin->position.z) : std::nullopt);
            set("origin_rotation", origin ? Bound(origin->position.rotation) : std::nullopt);
            set("origin_spawn_type", origin ? Bound(std::uint16_t(origin->spawnType)) : std::nullopt);
            set("origin_private_area", area ? Bound(*origin->privateArea) : std::nullopt);
            set("origin_private_area_type", area ? Bound(origin->privateAreaType) : std::nullopt);
            set("origin_return_zone_id", back ? Bound(origin->contentReturn->zoneId) : std::nullopt);
            set("origin_return_x", back ? Bound(origin->contentReturn->position.x) : std::nullopt);
            set("origin_return_y", back ? Bound(origin->contentReturn->position.y) : std::nullopt);
            set("origin_return_z", back ? Bound(origin->contentReturn->position.z) : std::nullopt);
            set("origin_return_rotation", back ? Bound(origin->contentReturn->position.rotation) : std::nullopt);
        }
        sql += " WHERE character_id=? AND booking_id=? AND version=? AND state=? AND last_operation_id=?";
        auto cas = db::detail::lowerBoundValues(b.characterId, previous->bookingId.ToString(), previous->version, std::uint16_t(previous->state), previous->lastOperationId.ToString());
        values.insert(values.end(), cas.begin(), cas.end());
    }
    else
    {
        sql = "INSERT INTO chara_airship_bookings (" + names + ") VALUES (";
        for (std::size_t i = 0; i < columns.size(); ++i)
        {
            sql += (i ? "," : "") + std::string(placeholder(columns[i]));
        }
        sql += ")";
    }
    auto rows = db::GetDatabase().Execute(sql, values);
    return rows != nullptr && rows->RowsAffected() == 1;
}

void persistAirshipInventory(std::uint32_t id, const InventoryOperationResult& plan, AirshipRepositoryResult& result)
{
    for (int phase = 0; phase < 2; ++phase)
    {
        for (const auto& operation : plan.stateChanges)
        {
            const bool attachedQuantity = operation.kind == ItemChangeKind::UpdateItemQuantity &&
                                          std::any_of(plan.stateChanges.begin(), plan.stateChanges.end(), [&](const auto& entry)
                                                      {
                                                          return entry.kind == ItemChangeKind::AttachItem && entry.item.serverItemId == operation.item.serverItemId;
                                                      });
            // A restored orphan must acquire its owned link before later parts
            // increase that same stack through the owned quantity CAS.
            if ((phase == 1) != (operation.kind == ItemChangeKind::AttachItem || attachedQuantity))
            {
                continue;
            }
            if (!ExecuteItemChangeStatements(id, operation).Succeeded())
            {
                airshipAbort(result, AirshipBookingError::RepositoryFailed);
            }
            if (operation.kind == ItemChangeKind::AddItem && operation.item.dealing)
            {
                const auto& d    = *operation.item.dealing;
                auto        rows = db::PreparedStmt(std::string(kAirshipInsertDealingSql), operation.item.serverItemId, std::uint16_t(d.dealingValue), std::uint16_t(d.dealingMode), d.dealingAttached1, d.dealingAttached2, d.dealingAttached3, std::uint16_t(d.dealingTag), std::uint16_t(d.bazaarMode));
                if (!rows || rows->RowsAffected() != 1)
                {
                    airshipAbort(result, AirshipBookingError::RepositoryFailed);
                }
            }
        }
    }
}

} // namespace

namespace
{

bool sameAirshipClassState(const CharacterCore& a, const CharacterCore& b)
{
    const auto values = [](const auto& l)
    {
        return std::array{ l.pug, l.gla, l.mrd, l.arc, l.lnc, l.thm, l.cnj, l.crp, l.bsm, l.arm, l.gsm, l.ltw, l.wvr, l.alc, l.cul, l.min, l.btn, l.fsh };
    };
    return a.parameters.mainSkill == b.parameters.mainSkill && a.parameters.mainSkillLevel == b.parameters.mainSkillLevel &&
           values(a.classLevels) == values(b.classLevels);
}

InventoryOperationResult prepareAirshipDebit(CharacterCore& core, AirshipBooking& booking, const std::vector<RawItem>& raw, AirshipRepositoryResult& result)
{
    const bool    gil       = booking.quote.payment.kind == AirshipPaymentKind::Gil;
    const auto    package   = std::uint16_t(gil ? 99 : 0);
    const auto    itemId    = gil ? kGilItemId : booking.quote.payment.ticketItemId.value_or(0);
    std::uint64_t remaining = booking.quote.payment.amount;
    booking.paymentParts.clear();
    for (const auto& item : raw)
    {
        if (item.packageId != package || item.item.itemId != itemId || item.item.quality != 1)
        {
            continue;
        }
        AirshipPaymentPart part{ item.packageId, item.slot, item.item, 0, item.maxStack, item.isRare, item.isExclusive };
        part.chargedQuantity = std::uint32_t(std::min<std::uint64_t>(remaining, part.originalItem.quantity));
        booking.paymentParts.push_back(part);
        remaining -= part.chargedQuantity;
        if (remaining == 0)
        {
            break;
        }
    }
    if (remaining != 0 || booking.paymentParts.empty())
    {
        airshipAbort(result, AirshipBookingError::InsufficientPayment);
    }
    std::vector<InventoryOperation> operations;
    for (auto part = booking.paymentParts.rbegin(); part != booking.paymentParts.rend(); ++part)
    {
        auto* pack = FindCharacterItemPackage(core, package);
        if (!pack || part->originalSlot >= pack->items.size() ||
            pack->items[part->originalSlot].serverItemId != part->originalItem.serverItemId ||
            pack->items[part->originalSlot].quantity != part->originalItem.quantity)
        {
            airshipAbort(result, AirshipBookingError::InvalidSnapshot);
        }
        InventoryOperation operation;
        operation.kind      = InventoryOperationKind::RemoveItemAtSlot;
        operation.packageId = package;
        operation.slot      = part->originalSlot;
        operation.quantity  = part->chargedQuantity;
        operations.push_back(operation);
    }
    auto plan = ApplyInventoryOperations(core, core.id, operations);
    if (!plan.Succeeded() || !plan.Changed())
    {
        airshipAbort(result, AirshipBookingError::InvalidSnapshot);
    }
    return plan;
}

InventoryOperationResult prepareAirshipRefund(CharacterCore& core, AirshipBooking& booking, const std::vector<RawItem>& owned, AirshipRepositoryResult& result)
{
    InventoryOperationResult plan;
    auto                     candidateRaw = owned;
    booking.refundParts.clear();
    for (std::size_t ordinal = 0; ordinal < booking.paymentParts.size(); ++ordinal)
    {
        const auto& part     = booking.paymentParts[ordinal];
        auto*       pack     = FindCharacterItemPackage(core, part.packageId);
        const auto  capacity = GetCharacterItemPackageCapacity(part.packageId);
        if (!pack || !capacity)
        {
            airshipAbort(result, AirshipBookingError::InvalidSnapshot);
        }
        const std::uint64_t limit    = part.packageId == 99 || part.maxStack == 0 ? std::numeric_limits<std::uint32_t>::max() : part.maxStack;
        bool                restored = false;
        for (std::size_t slot = 0; slot < pack->items.size(); ++slot)
        {
            auto& existing = pack->items[slot];
            auto  raw      = std::find_if(candidateRaw.begin(), candidateRaw.end(), [&](const auto& item)
                                          {
                                        return item.item.serverItemId == existing.serverItemId;
                                          });
            if (raw == candidateRaw.end() || !SameItemMetadata(raw->item, part.originalItem) ||
                std::uint64_t(existing.quantity) + part.chargedQuantity > limit)
            {
                continue;
            }
            const auto expected = existing.quantity;
            existing.quantity += part.chargedQuantity;
            static_cast<void>(GetPackageUpdate(plan, part.packageId));
            AddStateChange(plan, ItemChangeKind::UpdateItemQuantity, part.packageId, std::uint16_t(slot), existing, expected);
            booking.refundParts.push_back({ std::uint32_t(ordinal), part.packageId, existing.serverItemId, part.chargedQuantity });
            restored = true;
            break;
        }
        if (restored)
        {
            continue;
        }
        if (pack->items.size() >= *capacity || part.chargedQuantity > limit ||
            (part.isRare && std::any_of(pack->items.begin(), pack->items.end(), [&](const auto& item)
                                        {
                                            return item.itemId == part.originalItem.itemId;
                                        })))
        {
            airshipAbort(result, AirshipBookingError::RefundFull);
        }
        CharacterInventoryItem item = part.originalItem;
        item.quantity               = part.chargedQuantity;
        // Catalog Exclusive is not persisted on the instance; carry it from the payment part.
        item.exclusive = part.isExclusive;
        bool attach    = false;
        auto rows      = db::PreparedStmt(kItemInstanceSql, item.serverItemId);
        if (!rows)
        {
            airshipAbort(result, AirshipBookingError::RepositoryFailed);
        }
        if (rows->Next())
        {
            const auto original = ReadRawItem(*rows);
            attach              = rows->IsNull("owner_id") && part.chargedQuantity == part.originalItem.quantity &&
                                  original.item.quantity == part.originalItem.quantity &&
                                  SameItemMetadata(original.item, part.originalItem);
            if (rows->Next())
            {
                attach = false;
            }
        }
        if (!attach)
        {
            item.serverItemId = NextRuntimeServerItemId(core);
            if (item.serverItemId == std::numeric_limits<std::uint64_t>::max())
            {
                airshipAbort(result, AirshipBookingError::RefundFull);
            }
            core.nextGeneratedServerItemIdFloor = item.serverItemId + 1;
        }
        const auto slot = std::uint16_t(pack->items.size());
        static_cast<void>(GetPackageUpdate(plan, part.packageId));
        AddStateChange(plan, attach ? ItemChangeKind::AttachItem : ItemChangeKind::AddItem, part.packageId, slot, item);
        CharacterInventoryItem effective = item;
        if (!effective.modifiers)
        {
            auto catalog = db::PreparedStmt("SELECT durability FROM item WHERE item_id=?", item.itemId);
            if (!catalog || !catalog->Next())
            {
                airshipAbort(result, AirshipBookingError::InvalidSnapshot);
            }
            if (const auto durability = catalog->Get<std::uint32_t>("durability"); durability != 0)
            {
                CharacterItemModifiers modifiers;
                modifiers.durability = durability;
                effective.modifiers  = modifiers;
            }
        }
        pack->items.push_back(effective);
        // Keep persisted row presence, not synthesized effective modifiers,
        // when later payment parts consider this newly restored stack.
        candidateRaw.push_back({ part.packageId, slot, item, part.maxStack, part.isRare, part.isExclusive, 0 });
        booking.refundParts.push_back({ std::uint32_t(ordinal), part.packageId, item.serverItemId, part.chargedQuantity });
    }
    RefreshEquipmentItemReferences(core);
    if (!AppendPackageUpdatePackets(plan, core, core.id))
    {
        airshipAbort(result, AirshipBookingError::InvalidSnapshot);
    }
    return plan;
}

bool sameAirshipImmutableBooking(const AirshipBooking& a, const AirshipBooking& b)
{
    return a.characterId == b.characterId && a.bookingId == b.bookingId && a.bookedUtcMillis == b.bookedUtcMillis &&
           a.departureUtcMillis == b.departureUtcMillis && a.originZoneId == b.originZoneId && SameAirshipQuote(a.quote, b.quote) &&
           EncodeAirshipPaymentParts(a.paymentParts) == EncodeAirshipPaymentParts(b.paymentParts) &&
           a.originStatus == b.originStatus && a.origin.has_value() == b.origin.has_value() &&
           (!a.origin || sameAirshipPlacement(*a.origin, *b.origin));
}

enum class AirshipTravel
{
    Prepare,
    Claim,
    Accept,
    Abort,
};

AirshipRepositoryResult runAirshipTravel(std::uint32_t id, const AirshipTransaction& transaction, AirshipTravel travel, const AirshipPlacement* placement, std::int64_t now, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit)
{
    AirshipRepositoryResult result;
    result.transaction        = transaction;
    const auto expectedKind   = travel == AirshipTravel::Accept  ? AirshipOperationKind::MarkArrived
                                : travel == AirshipTravel::Abort ? AirshipOperationKind::MarkRefundDue
                                                                 : AirshipOperationKind::PrepareTransfer;
    const auto expectedState  = travel == AirshipTravel::Prepare ? AirshipFinancialState::Booked : AirshipFinancialState::TransferPending;
    const bool needsPlacement = travel == AirshipTravel::Prepare || travel == AirshipTravel::Accept;
    if (!transaction.operationId.Valid() || !transaction.expectedBookingId.Valid() || !transaction.expectedLastOperationId.Valid() ||
        transaction.kind != expectedKind || transaction.expectedState != expectedState || (needsPlacement && !placement) ||
        (placement && !validAirshipPlacement(*placement)))
    {
        result.resultCode = AirshipSaveResult::NotSaved;
        result.error      = AirshipBookingError::InvalidRequest;
        return result;
    }
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]()
                                                          {
                                              const auto locked = LockCharacterRow(id);
                                              if (locked != CharacterRepositoryError::None)
                                              {
                                                  airshipAbort(result, locked == CharacterRepositoryError::NotFound ? AirshipBookingError::MissingCharacter : AirshipBookingError::RepositoryFailed);
                                              }
                                              bool       valid    = false;
                                              const auto previous = readAirshipBooking(id, valid);
                                              if (!valid)
                                              {
                                                  airshipAbort(result, AirshipBookingError::InvalidSnapshot);
                                              }
                                              if (!previous || previous->bookingId != transaction.expectedBookingId || previous->version != transaction.expectedVersion ||
                                                  previous->state != transaction.expectedState || previous->lastOperationId != transaction.expectedLastOperationId ||
                                                  previous->version == std::numeric_limits<std::uint64_t>::max())
                                              {
                                                  airshipAbort(result, AirshipBookingError::StaleBooking);
                                              }
                                              AirshipBooking                  booking = *previous;
                                              std::optional<AirshipPlacement> placed;
                                              switch (travel)
                                              {
                                                  case AirshipTravel::Prepare:
                                                      if (placement->zoneId != previous->originZoneId)
                                                      {
                                                          airshipAbort(result, AirshipBookingError::InvalidRequest);
                                                      }
                                                      booking.state        = AirshipFinancialState::TransferPending;
                                                      booking.originStatus = AirshipOriginStatus::Captured;
                                                      booking.origin       = *placement;
                                                      break;
                                                  case AirshipTravel::Claim:
                                                      // The origin is kept as stored, whatever its status. A claim never
                                                      // recaptures coordinates that source saves may have overwritten.
                                                      break;
                                                  case AirshipTravel::Accept:
                                                      if (placement->zoneId != previous->quote.route.destinationZoneId ||
                                                          !sameAirshipPosition(placement->position, previous->quote.destinationExit))
                                                      {
                                                          airshipAbort(result, AirshipBookingError::InvalidRequest);
                                                      }
                                                      booking.state = AirshipFinancialState::Arrived;
                                                      placed        = *placement;
                                                      break;
                                                  case AirshipTravel::Abort:
                                                      if (placement)
                                                      {
                                                          placed = *placement;
                                                      }
                                                      else if (previous->originStatus == AirshipOriginStatus::Captured)
                                                      {
                                                          placed = *previous->origin;
                                                      }
                                                      else
                                                      {
                                                          airshipAbort(result, AirshipBookingError::InvalidSnapshot);
                                                      }
                                                      booking.state = AirshipFinancialState::RefundDue;
                                                      break;
                                              }
                                              booking.version                     = previous->version + 1;
                                              booking.lastOperationId             = transaction.operationId;
                                              booking.lastOperationKind           = transaction.kind;
                                              booking.updatedUtcMillis            = now;
                                              result.transaction.immutableRequest = booking;
                                              if (placed)
                                              {
                                                  CharacterCore character;
                                                  character.id                     = id;
                                                  character.position               = placed->position;
                                                  character.currentZoneId          = placed->zoneId;
                                                  character.destinationSpawnType   = placed->spawnType;
                                                  character.currentPrivateArea     = placed->privateArea;
                                                  character.currentPrivateAreaType = placed->privateAreaType;
                                                  character.contentReturn          = placed->contentReturn;
                                                  // The row is locked, so an unchanged placement reporting zero
                                                  // changed rows is not a missing character.
                                                  if (!SavePlayerPosition(character).Succeeded())
                                                  {
                                                      airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                                  }
                                              }
                                              if (!persistAirshipBooking(booking, previous, travel == AirshipTravel::Prepare ? AirshipOriginWrite::Write : AirshipOriginWrite::Keep))
                                              {
                                                  airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                              }
                                              if (placed)
                                              {
                                                  auto loaded = LoadCharacterCore(id);
                                                  if (!loaded.Succeeded())
                                                  {
                                                      airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                                  }
                                                  result.character = std::move(loaded.character);
                                              }
                                              result.booking = std::move(booking);
                                              result.error   = AirshipBookingError::None;
                                              if (retainBeforeCommit && !retainBeforeCommit(result.transaction))
                                              {
                                                  airshipAbort(result, AirshipBookingError::ResyncRequired);
                                              }
                                                          },
                                                          &detail);
    result.resultCode                    = airshipResultCode(detail);
    if (!committed)
    {
        result.character.reset();
        result.booking.reset();
        if (result.error == AirshipBookingError::None)
        {
            result.error = AirshipBookingError::RepositoryFailed;
        }
        result.dbStatus = { db::DbError::TransactionFailed, "airship travel operation failed or is unknown" };
        if (result.error == AirshipBookingError::StaleBooking && result.resultCode == AirshipSaveResult::NotSaved)
        {
            result.resultCode = AirshipSaveResult::Conflict;
        }
    }
    return result;
}

} // namespace

AirshipRepositoryResult SaveAirshipInventoryOperation(std::uint32_t id, const AirshipTransaction& transaction, const AirshipCatalog* catalog, CharacterCore* expectedCharacter, bool requireActiveLevel50)
{
    AirshipRepositoryResult result;
    result.transaction = transaction;
    if (!transaction.operationId.Valid() || (transaction.kind != AirshipOperationKind::Book &&
                                             transaction.kind != AirshipOperationKind::MarkRefundDue && transaction.kind != AirshipOperationKind::Refund))
    {
        result.resultCode = AirshipSaveResult::NotSaved;
        result.error      = AirshipBookingError::InvalidRequest;
        return result;
    }
    const auto copyTradeQuantities = [id, expectedCharacter](CharacterCore& core)
    {
        if (expectedCharacter == nullptr || expectedCharacter->id != id)
        {
            return;
        }
        for (auto& package : core.itemPackages)
        {
            if (const auto* previous = FindCharacterItemPackage(*expectedCharacter, package.packageId))
            {
                package.tradeQuantities = previous->tradeQuantities;
            }
        }
    };
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]()
                                                          {
                                              const auto locked = LockCharacterRow(id);
                                              if (locked != CharacterRepositoryError::None)
                                              {
                                                  airshipAbort(result,
                                                               locked == CharacterRepositoryError::NotFound ? AirshipBookingError::MissingCharacter : AirshipBookingError::RepositoryFailed);
                                              }
                                              bool       valid    = false;
                                              const auto previous = readAirshipBooking(id, valid);
                                              if (!valid)
                                              {
                                                  airshipAbort(result, AirshipBookingError::InvalidSnapshot);
                                              }
                                              if (previous && previous->lastOperationId == transaction.operationId)
                                              {
                                                  if (!transaction.immutableRequest || !sameAirshipImmutableBooking(*previous, *transaction.immutableRequest) ||
                                                      previous->lastOperationKind != transaction.kind || previous->version != transaction.immutableRequest->version ||
                                                      previous->state != transaction.immutableRequest->state ||
                                                      EncodeAirshipRefundParts(previous->refundParts) != EncodeAirshipRefundParts(transaction.immutableRequest->refundParts))
                                                  {
                                                      airshipAbort(result, AirshipBookingError::StaleBooking);
                                                  }
                                                  auto core = LoadCharacterCore(id);
                                                  if (!core.Succeeded())
                                                  {
                                                      airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                                  }
                                                  copyTradeQuantities(*core.character);
                                                  result.booking   = previous;
                                                  result.character = std::move(core.character);
                                                  result.error     = AirshipBookingError::None;
                                                  return;
                                              }
                                              if ((previous && (previous->bookingId != transaction.expectedBookingId || previous->version != transaction.expectedVersion ||
                                                                previous->state != transaction.expectedState)) ||
                                                  (!previous && transaction.expectedVersion != 0))
                                              {
                                                  airshipAbort(result, AirshipBookingError::StaleBooking);
                                              }
                                              auto loaded = LoadCharacterCore(id);
                                              if (!loaded.Succeeded())
                                              {
                                                  airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                              }
                                              CharacterCore core = std::move(*loaded.character);
                                              copyTradeQuantities(core);
                                              if (expectedCharacter)
                                              {
                                                  core.nextGeneratedServerItemIdFloor = std::max(core.nextGeneratedServerItemIdFloor, expectedCharacter->nextGeneratedServerItemIdFloor);
                                              }
                                              InventoryOperationResult plan;
                                              AirshipBooking           booking;
                                              if (transaction.kind == AirshipOperationKind::Book)
                                              {
                                                  if (!catalog || !expectedCharacter || !transaction.immutableRequest || expectedCharacter->id != id)
                                                  {
                                                      airshipAbort(result, AirshipBookingError::InvalidRequest);
                                                  }
                                                  if (previous && previous->state != AirshipFinancialState::Refunded && previous->state != AirshipFinancialState::Arrived)
                                                  {
                                                      airshipAbort(result, AirshipBookingError::ActiveBooking);
                                                  }
                                                  booking              = *transaction.immutableRequest;
                                                  booking.originStatus = AirshipOriginStatus::Absent;
                                                  booking.origin.reset();
                                                  const auto raw             = readAirshipOwnedItems(id, result);
                                                  const auto ticket          = booking.quote.route.ticketItemId;
                                                  const bool ticketAvailable = ticket && std::any_of(raw.begin(), raw.end(), [&](const auto& item)
                                                                                                     {
                                                                                                         return item.packageId == 0 && item.item.itemId == *ticket && item.item.quality == 1 && item.item.quantity > 0;
                                                                                                     });
                                                  const auto quote           = MakeAirshipQuote(*catalog, core, booking.quote.route.attendantActorClassId, booking.quote.route.destinationChoice, ticketAvailable, requireActiveLevel50);
                                                  if (!sameAirshipClassState(core, *expectedCharacter) || !quote.Succeeded() || !SameAirshipQuote(*quote.quote, booking.quote) ||
                                                      booking.characterId != id || booking.bookingId != transaction.operationId || booking.originZoneId != core.EffectiveZoneId())
                                                  {
                                                      airshipAbort(result, AirshipBookingError::StaleQuote);
                                                  }
                                                  const auto departure = NextAirshipDepartureUtcMillis(catalog->Schedule(), booking.bookedUtcMillis);
                                                  if (!departure || *departure != booking.departureUtcMillis)
                                                  {
                                                      airshipAbort(result, AirshipBookingError::InvalidRequest);
                                                  }
                                                  plan          = prepareAirshipDebit(core, booking, raw, result);
                                                  booking.state = AirshipFinancialState::Booked;
                                              }
                                              else
                                              {
                                                  if (!previous)
                                                  {
                                                      airshipAbort(result, AirshipBookingError::StaleBooking);
                                                  }
                                                  booking = *previous;
                                                  if (transaction.kind == AirshipOperationKind::MarkRefundDue)
                                                  {
                                                      if (previous->state != AirshipFinancialState::Booked)
                                                      {
                                                          airshipAbort(result, AirshipBookingError::StaleBooking);
                                                      }
                                                      booking.state = AirshipFinancialState::RefundDue;
                                                  }
                                                  else
                                                  {
                                                      if (previous->state != AirshipFinancialState::RefundDue)
                                                      {
                                                          airshipAbort(result, AirshipBookingError::StaleBooking);
                                                      }
                                                      plan          = prepareAirshipRefund(core, booking, readAirshipOwnedItems(id, result), result);
                                                      booking.state = AirshipFinancialState::Refunded;
                                                  }
                                              }
                                              if (previous && previous->version == std::numeric_limits<std::uint64_t>::max())
                                              {
                                                  airshipAbort(result, AirshipBookingError::StaleBooking);
                                              }
                                              booking.version           = previous ? previous->version + 1 : 1;
                                              booking.lastOperationId   = transaction.operationId;
                                              booking.lastOperationKind = transaction.kind;
                                              if (transaction.immutableRequest)
                                              {
                                                  booking.updatedUtcMillis = transaction.immutableRequest->updatedUtcMillis;
                                              }
                                              result.transaction.immutableRequest    = booking;
                                              result.reservedItemIdFloor             = core.nextGeneratedServerItemIdFloor;
                                              result.transaction.reservedItemIdFloor = result.reservedItemIdFloor;
                                              if (expectedCharacter)
                                              {
                                                  expectedCharacter->nextGeneratedServerItemIdFloor = std::max(expectedCharacter->nextGeneratedServerItemIdFloor, result.reservedItemIdFloor);
                                              }
                                              persistAirshipInventory(id, plan, result);
                                              if (!persistAirshipBooking(booking, previous, transaction.kind == AirshipOperationKind::Book ? AirshipOriginWrite::Clear : AirshipOriginWrite::Keep))
                                              {
                                                  airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                              }
                                              result.booking     = std::move(booking);
                                              result.character   = std::move(core);
                                              result.clientSends = std::move(plan.clientSends);
                                              result.error       = AirshipBookingError::None;
                                                          },
                                                          &detail);
    result.resultCode                    = airshipResultCode(detail);
    if (!committed)
    {
        result.character.reset();
        result.booking.reset();
        result.clientSends.clear();
        if (result.error == AirshipBookingError::None)
        {
            result.error = AirshipBookingError::RepositoryFailed;
        }
        result.dbStatus = { db::DbError::TransactionFailed, "airship inventory operation failed or is unknown" };
        if (result.error == AirshipBookingError::StaleBooking && result.resultCode == AirshipSaveResult::NotSaved)
        {
            result.resultCode = AirshipSaveResult::Conflict;
        }
    }
    return result;
}

AirshipRepositoryResult PrepareAirshipTransfer(std::uint32_t id, const AirshipTransaction& transaction, const AirshipPlacement& origin, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit)
{
    return runAirshipTravel(id, transaction, AirshipTravel::Prepare, &origin, nowUtcMillis, retainBeforeCommit);
}

AirshipRepositoryResult ClaimAirshipTransfer(std::uint32_t id, const AirshipTransaction& transaction, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit)
{
    return runAirshipTravel(id, transaction, AirshipTravel::Claim, nullptr, nowUtcMillis, retainBeforeCommit);
}

AirshipRepositoryResult AcceptAirshipArrival(std::uint32_t id, const AirshipTransaction& transaction, const AirshipPlacement& landing, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit)
{
    return runAirshipTravel(id, transaction, AirshipTravel::Accept, &landing, nowUtcMillis, retainBeforeCommit);
}

AirshipRepositoryResult AbortAirshipTransfer(std::uint32_t id, const AirshipTransaction& transaction, const AirshipPlacement* authorizedPlacement, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit)
{
    return runAirshipTravel(id, transaction, AirshipTravel::Abort, authorizedPlacement, nowUtcMillis, retainBeforeCommit);
}

AirshipRepositoryResult ReadAirshipOutcomeFenced(std::uint32_t id, const AirshipTransaction* pending)
{
    AirshipRepositoryResult result;
    if (pending)
    {
        result.transaction = *pending;
    }
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]()
                                                          {
                                              const auto locked = LockCharacterRow(id);
                                              if (locked != CharacterRepositoryError::None)
                                              {
                                                  airshipAbort(result,
                                                               locked == CharacterRepositoryError::NotFound ? AirshipBookingError::MissingCharacter : AirshipBookingError::RepositoryFailed);
                                              }
                                              bool valid     = false;
                                              result.booking = readAirshipBooking(id, valid);
                                              if (!valid)
                                              {
                                                  airshipAbort(result, AirshipBookingError::InvalidSnapshot);
                                              }
                                              auto loaded = LoadCharacterCore(id);
                                              if (!loaded.Succeeded())
                                              {
                                                  airshipAbort(result, AirshipBookingError::RepositoryFailed);
                                              }
                                              result.character = std::move(loaded.character);
                                              result.error     = AirshipBookingError::None;
                                              if (!pending)
                                              {
                                                  result.resultCode = AirshipSaveResult::Saved;
                                                  return;
                                              }
                                              if (result.booking && result.booking->lastOperationId == pending->operationId && pending->immutableRequest &&
                                                  result.booking->lastOperationKind == pending->kind && sameAirshipImmutableBooking(*result.booking, *pending->immutableRequest) &&
                                                  result.booking->version == pending->immutableRequest->version && result.booking->state == pending->immutableRequest->state &&
                                                  EncodeAirshipRefundParts(result.booking->refundParts) == EncodeAirshipRefundParts(pending->immutableRequest->refundParts))
                                              {
                                                  result.resultCode = AirshipSaveResult::Saved;
                                                  return;
                                              }
                                              const bool prior = result.booking ? result.booking->bookingId == pending->expectedBookingId &&
                                                                                      result.booking->version == pending->expectedVersion && result.booking->state == pending->expectedState &&
                                                                                      (!pending->expectedLastOperationId.Valid() || result.booking->lastOperationId == pending->expectedLastOperationId)
                                                                                : pending->expectedVersion == 0;
                                              if (!prior)
                                              {
                                                  result.resultCode = AirshipSaveResult::Conflict;
                                                  result.error      = AirshipBookingError::StaleBooking;
                                                  return;
                                              }
                                              if (pending->kind == AirshipOperationKind::Book && pending->immutableRequest && !pending->immutableRequest->paymentParts.empty())
                                              {
                                                  const auto raw = readAirshipOwnedItems(id, result);
                                                  for (const auto& part : pending->immutableRequest->paymentParts)
                                                  {
                                                      auto owned = std::find_if(raw.begin(), raw.end(), [&](const auto& item)
                                                                                {
                                                                                    return item.packageId == part.packageId && item.slot == part.originalSlot &&
                                                                                           item.item.serverItemId == part.originalItem.serverItemId;
                                                                                });
                                                      if (owned == raw.end() || owned->item.quantity != part.originalItem.quantity ||
                                                          !SameItemMetadata(owned->item, part.originalItem))
                                                      {
                                                          result.resultCode = AirshipSaveResult::Conflict;
                                                          result.error      = AirshipBookingError::StaleBooking;
                                                          return;
                                                      }
                                                  }
                                              }
                                              result.resultCode = AirshipSaveResult::NotSaved;
                                                          },
                                                          &detail);
    if (!committed)
    {
        result.resultCode = AirshipSaveResult::Unknown;
        result.error      = AirshipBookingError::RepositoryFailed;
        result.character.reset();
        result.booking.reset();
        result.dbStatus = { db::DbError::TransactionFailed, "airship fenced outcome unavailable" };
    }
    return result;
}

AirshipAdmissionLoadResult LoadCharacterForAirshipAdmissionFenced(std::uint32_t id)
{
    AirshipAdmissionLoadResult result;
    InventoryTransactionDetail detail;
    const bool                 committed = RunTransaction([&]()
                                                          {
                                              // A new registration writes under the key World claimed for it.
                                              auto locked = CharacterSessionOwnershipActive() ? ReadAdmissionSessionKey(id, result.sessionKey) : CharacterRepositoryError::None;
                                              if (locked == CharacterRepositoryError::None)
                                              {
                                                  // The load acts for the new registration, not the one this Map last applied.
                                                  const SuspendCharacterSessionOwnership admitting;
                                                  locked = LockCharacterRow(id);
                                              }
                                              if (locked != CharacterRepositoryError::None)
                                              {
                                                  result.characterLoad = { locked, { db::DbError::QueryFailed, "airship admission character lock failed" }, std::nullopt };
                                                  throw TransactionAbort{};
                                              }
                                              bool valid     = false;
                                              result.booking = readAirshipBooking(id, valid);
                                              if (!valid)
                                              {
                                                  result.characterLoad = { CharacterRepositoryError::InvalidRow, { db::DbError::QueryFailed, "airship admission booking read failed" }, std::nullopt };
                                                  throw TransactionAbort{};
                                              }
                                              result.characterLoad = LoadCharacterCore(id);
                                              if (!result.characterLoad.Succeeded())
                                              {
                                                  throw TransactionAbort{};
                                              }
                                                          },
                                                          &detail);
    if (!committed)
    {
        result.characterLoad.character.reset();
        result.booking.reset();
        if (result.characterLoad.error == CharacterRepositoryError::None)
        {
            result.characterLoad.error = CharacterRepositoryError::TransactionFailed;
        }
        if (result.characterLoad.dbStatus.Succeeded())
        {
            result.characterLoad.dbStatus = { db::DbError::TransactionFailed, "airship admission transaction failed or is unknown" };
        }
    }
    return result;
}

} // namespace bahamut::map
