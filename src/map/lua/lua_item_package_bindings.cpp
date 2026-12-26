#include "lua_item_package_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/character_state.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_binding_arguments.h"
#include "lua_runtime.h"
#include "map_lua_item_data.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] bool hasItemPackageLookupEntry(
    const std::vector<lua::LuaCallbackItemPackageLookupEntry>& entries,
    std::uint16_t                                              packageId)
{
    return std::any_of(
        entries.begin(),
        entries.end(),
        [packageId](const lua::LuaCallbackItemPackageLookupEntry& entry)
        {
            return entry.packageId == packageId;
        });
}

[[nodiscard]] lua::LuaCallbackItemPackageLookupEntry makeItemPackageLookupEntry(
    std::uint16_t               packageId,
    const CharacterItemPackage* itemPackage)
{
    lua::LuaCallbackItemPackageLookupEntry entry;
    const CharacterItemPackageRules        rules = GetCharacterItemPackageRules(packageId);
    entry.packageId                              = packageId;
    entry.capacity                               = rules.capacity;
    entry.accumulatesByKey                       = rules.accumulatesByKey;
    if (itemPackage == nullptr)
    {
        return entry;
    }

    entry.items.reserve(itemPackage->items.size());
    for (const CharacterInventoryItem& item : itemPackage->items)
    {
        lua::LuaCallbackItemPackageLookupItem lookupItem;
        lookupItem.itemId     = item.itemId;
        lookupItem.quantity   = item.quantity;
        lookupItem.quality    = item.quality;
        lookupItem.durability = item.modifiers.has_value()
                                    ? item.modifiers->durability
                                    : 0;
        entry.items.push_back(lookupItem);
    }

    return entry;
}

// One value per batch entry. An absent or nil table means the default for every
// entry, a missing element means it for that entry, and anything malformed is
// nullopt so the whole grant is rejected.
template <typename T>
[[nodiscard]] std::optional<std::vector<T>> readBatchValues(
    const std::vector<lua::LuaCallbackArgument>& arguments,
    std::size_t                                  index,
    std::size_t                                  count,
    T                                            defaultValue)
{
    std::vector<T> values(count, defaultValue);
    if (index >= arguments.size() || arguments[index].type == lua::LuaCallbackArgumentType::Nil)
    {
        return values;
    }

    const std::optional<std::vector<T>> given = ReadUnsignedNumberTableArgument<T>(arguments, index);
    if (!given.has_value())
    {
        return std::nullopt;
    }
    for (std::size_t entry = 0; entry < count && entry < given->size(); ++entry)
    {
        values[entry] = (*given)[entry];
    }
    return values;
}

} // namespace

[[nodiscard]] std::vector<lua::LuaCallbackItemPackageLookupEntry>
MakeItemPackageLookupEntries(const MapSession& session)
{
    const CharacterCore*                                character = session.character.has_value()
                                                                        ? &*session.character
                                                                        : nullptr;
    std::vector<lua::LuaCallbackItemPackageLookupEntry> entries;
    entries.reserve(kCharacterLoadedItemPackages.size());

    for (std::uint16_t packageId : kCharacterLoadedItemPackages)
    {
        entries.push_back(
            makeItemPackageLookupEntry(
                packageId,
                character != nullptr
                    ? FindCharacterItemPackage(*character, packageId)
                    : nullptr));
    }

    if (character == nullptr)
    {
        return entries;
    }

    for (const CharacterItemPackage& itemPackage : character->itemPackages)
    {
        if (hasItemPackageLookupEntry(entries, itemPackage.packageId))
        {
            continue;
        }

        entries.push_back(
            makeItemPackageLookupEntry(itemPackage.packageId, &itemPackage));
    }

    return entries;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageAddItemAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint32_t> itemId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!packageId.has_value() || !itemId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ItemPackageAddItem;
    action.itemPackageId = *packageId;
    action.itemId        = *itemId;
    const std::optional<std::uint32_t> quantityValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 2, static_cast<std::uint32_t>(1));
    if (!quantityValue.has_value())
    {
        return std::nullopt;
    }
    action.quantity = *quantityValue;
    const std::optional<std::uint16_t> qualityValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 3, static_cast<std::uint16_t>(1));
    if (!qualityValue.has_value())
    {
        return std::nullopt;
    }
    action.quality = *qualityValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageAddItemsAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::vector<std::uint32_t>> itemIds =
        ReadUnsignedNumberTableArgument<std::uint32_t>(call.arguments, 1);
    if (!packageId.has_value() || !itemIds.has_value())
    {
        return std::nullopt;
    }

    // Keep grants atomic; omitted quantities and qualities default to one.
    std::optional<std::vector<std::uint32_t>> quantities =
        readBatchValues<std::uint32_t>(call.arguments, 2, itemIds->size(), 1U);
    std::optional<std::vector<std::uint16_t>> qualities =
        readBatchValues<std::uint16_t>(call.arguments, 3, itemIds->size(), std::uint16_t{ 1 });
    if (!quantities.has_value() || !qualities.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind            = MapLuaRuntimeActionKind::ItemPackageAddItems;
    action.itemPackageId   = *packageId;
    action.batchItemIds    = *itemIds;
    action.batchQuantities = std::move(*quantities);
    action.batchQualities  = std::move(*qualities);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRemoveItemAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint32_t> itemId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!packageId.has_value() || !itemId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ItemPackageRemoveItem;
    action.itemPackageId = *packageId;
    action.itemId        = *itemId;
    const std::optional<std::uint32_t> quantityValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 2, static_cast<std::uint32_t>(1));
    if (!quantityValue.has_value())
    {
        return std::nullopt;
    }
    action.quantity = *quantityValue;
    const std::optional<std::uint16_t> qualityValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 3, static_cast<std::uint16_t>(1));
    if (!qualityValue.has_value())
    {
        return std::nullopt;
    }
    action.quality = *qualityValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackagePurchaseItemAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    const std::optional<std::uint32_t> itemId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    const std::optional<std::uint32_t> quantity =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    const std::optional<std::uint16_t> quality =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 3);
    const std::optional<std::uint32_t> currencyItemId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
    const std::optional<std::uint32_t> price =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 5);
    if (!packageId.has_value() || !itemId.has_value() || !quantity.has_value() || !quality.has_value() ||
        !currencyItemId.has_value() || !price.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                   = MapLuaRuntimeActionKind::ItemPackagePurchaseItem;
    action.itemPackageId          = *packageId;
    action.itemId                 = *itemId;
    action.quantity               = *quantity;
    action.quality                = *quality;
    action.purchaseCurrencyItemId = *currencyItemId;
    action.purchasePrice          = *price;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRemoveItemAtSlotAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint16_t> slot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    if (!packageId.has_value() || !slot.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot;
    action.itemPackageId = *packageId;
    action.inventorySlot = *slot;
    const std::optional<std::uint32_t> quantityValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 2, static_cast<std::uint32_t>(1));
    if (!quantityValue.has_value())
    {
        return std::nullopt;
    }
    action.quantity = *quantityValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeItemPackageRepairItemAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MapLuaRuntimeActionKind            kind)
{
    std::optional<std::uint16_t> packageId =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 0);
    std::optional<std::uint16_t> slot =
        ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    if (!packageId.has_value() || !slot.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = kind;
    action.itemPackageId = *packageId;
    action.inventorySlot = *slot;
    return action;
}

namespace
{

using ProjectedItemAddition = std::tuple<std::uint32_t, std::uint32_t, std::uint16_t>;

[[nodiscard]] LuaHandleValue itemStackValue(const CharacterInventoryItem& item, const std::uint16_t slot, const bool preserveUnknownDurability = false)
{
    const std::string serverItemId = std::to_string(item.serverItemId);
    // The low byte of a materia slot is its type.
    const auto materiaCount = item.modifiers.has_value()
                                  ? std::ranges::count_if(item.modifiers->materia, [](std::uint16_t materia)
                                                          {
                                                              return (materia & 0xFFU) != 0;
                                                          })
                                  : 0;
    return LuaHandleValue::Table({
        { "itemId", static_cast<double>(item.itemId) },
        { "quantity", static_cast<double>(item.quantity) },
        { "quality", static_cast<double>(item.quality) },
        { "materiaCount", static_cast<double>(materiaCount) },
        { "durability", !item.modifiers.has_value() && preserveUnknownDurability ? LuaHandleValue() : LuaHandleValue(static_cast<double>(item.modifiers.has_value() ? item.modifiers->durability : 0)) },
        // Package slot identity plus the stable server item id so
        // scripts can target the same instance for package operations
        // (repair, remove) without re-resolving by item id.
        { "slot", static_cast<double>(slot) },
        { "serverItemId", serverItemId },
    });
}

// hasItem, getItemCount and getItemAtSlot over one package's items.
[[nodiscard]] std::optional<LuaHandleValue> readPackageItems(
    const std::vector<CharacterInventoryItem>& items,
    std::string_view                           packageMethod,
    std::span<const LuaHandleValue>            arguments)
{
    if (packageMethod == "getItemAtSlot")
    {
        if (arguments.empty())
        {
            return LuaHandleValue();
        }
        if (IsHandleNil(arguments.front()))
        {
            return LuaHandleValue();
        }
        const std::optional<std::uint16_t> slot = AsHandleUnsigned<std::uint16_t>(arguments.front());
        if (!slot.has_value())
        {
            return std::nullopt;
        }
        return *slot < items.size() ? itemStackValue(items[*slot], *slot) : LuaHandleValue();
    }

    if (arguments.empty())
    {
        return packageMethod == "hasItem" ? LuaHandleValue(false) : LuaHandleValue(0.0);
    }
    if (IsHandleNil(arguments.front()))
    {
        return packageMethod == "hasItem" ? LuaHandleValue(false) : LuaHandleValue(0.0);
    }
    const std::optional<std::uint32_t> itemId = AsHandleUnsigned<std::uint32_t>(arguments.front());
    if (!itemId.has_value())
    {
        return std::nullopt;
    }
    const std::size_t                  qualityIndex = packageMethod == "hasItem" ? 2 : 1;
    const std::optional<std::uint16_t> quality =
        arguments.size() > qualityIndex ? HandleUnsignedOr<std::uint16_t>(arguments[qualityIndex], 1)
                                        : std::optional<std::uint16_t>(1);
    if (!quality.has_value())
    {
        return std::nullopt;
    }
    const std::uint16_t requestedQuality = *quality;
    std::uint64_t       quantity         = 0;
    for (const CharacterInventoryItem& item : items)
    {
        if (item.itemId == *itemId && item.quality == requestedQuality)
        {
            quantity += item.quantity;
        }
    }
    if (packageMethod == "getItemCount")
    {
        return static_cast<double>(quantity);
    }
    const std::optional<std::uint64_t> minimum =
        arguments.size() > 1 ? HandleUnsignedOr<std::uint64_t>(arguments[1], 1)
                             : std::optional<std::uint64_t>(1);
    if (!minimum.has_value())
    {
        return std::nullopt;
    }
    return quantity >= *minimum;
}

// Adds item, quantity and quality triples to a projected package with the
// package and catalog rules. Returns the Lua inventory result: 0 success,
// 1 full, 2 already holds a unique item.
[[nodiscard]] double projectItemAdditions(
    std::vector<CharacterInventoryItem>&   candidate,
    std::uint16_t                          packageId,
    std::span<const ProjectedItemAddition> additions,
    std::span<const MapLuaItemEntry>       items)
{
    const CharacterItemPackageRules packageRules = GetCharacterItemPackageRules(packageId);
    const std::size_t               capacity     = packageRules.capacity;
    for (const auto& [itemId, quantity, quality] : additions)
    {
        if (quantity == 0)
        {
            continue;
        }

        if (packageRules.idempotentByItemId)
        {
            const bool present = std::any_of(
                candidate.begin(), candidate.end(), [itemId](const CharacterInventoryItem& item)
                {
                    return item.itemId == itemId;
                });
            if (present)
            {
                continue;
            }
            if (capacity != 0 && candidate.size() >= capacity)
            {
                return 1.0;
            }
            CharacterInventoryItem item;
            item.itemId   = itemId;
            item.quantity = 1;
            item.quality  = static_cast<std::uint8_t>(quality);
            candidate.push_back(std::move(item));
            continue;
        }

        const auto existing = std::find_if(
            candidate.begin(), candidate.end(), [itemId, quality](const CharacterInventoryItem& item)
            {
                return item.itemId == itemId && item.quality == quality;
            });
        if (packageRules.accumulatesByKey)
        {
            if (existing != candidate.end())
            {
                existing->quantity = static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    std::numeric_limits<std::uint32_t>::max(),
                    static_cast<std::uint64_t>(existing->quantity) + quantity));
                continue;
            }
            if (capacity != 0 && candidate.size() >= capacity)
            {
                return 1.0;
            }
            CharacterInventoryItem item;
            item.itemId   = itemId;
            item.quantity = quantity;
            item.quality  = static_cast<std::uint8_t>(quality);
            candidate.push_back(std::move(item));
            continue;
        }

        const auto itemData = std::find_if(
            items.begin(), items.end(), [itemId](const MapLuaItemEntry& entry)
            {
                return entry.itemId == itemId;
            });
        const bool unique = itemData != items.end() &&
                            itemData->isRare;
        if (unique && std::any_of(
                          candidate.begin(), candidate.end(), [itemId](const CharacterInventoryItem& item)
                          {
                              return item.itemId == itemId;
                          }))
        {
            return 2.0;
        }

        const std::uint64_t maxStack =
            itemData == items.end() || itemData->maxStack == 0
                ? std::numeric_limits<std::uint32_t>::max()
                : itemData->maxStack;
        std::uint64_t remaining = quantity;
        for (CharacterInventoryItem& item : candidate)
        {
            if (remaining == 0 || item.itemId != itemId || item.quality != quality ||
                item.quantity >= maxStack)
            {
                continue;
            }
            const std::uint64_t added = std::min(maxStack - item.quantity, remaining);
            item.quantity             = static_cast<std::uint32_t>(item.quantity + added);
            remaining -= added;
        }
        const std::uint64_t rowsNeeded =
            remaining == 0 ? 0 : (remaining + maxStack - 1) / maxStack;
        if (capacity != 0 && candidate.size() + rowsNeeded > capacity)
        {
            return 1.0;
        }
        while (remaining > 0)
        {
            CharacterInventoryItem item;
            item.itemId   = itemId;
            item.quantity = static_cast<std::uint32_t>(std::min(maxStack, remaining));
            item.quality  = static_cast<std::uint8_t>(quality);
            candidate.push_back(std::move(item));
            remaining -= candidate.back().quantity;
        }
    }
    return 0.0;
}

} // namespace

ArmResult CallEntityScope::CallItemPackageArms() const
{
    std::optional<std::uint16_t> packageId;
    std::string_view             packageMethod = name;
    constexpr std::string_view   packagePrefix = "itemPackages\x1f";
    if (name.rfind(packagePrefix, 0) == 0)
    {
        const std::size_t packageStart = packagePrefix.size();
        const std::size_t packageEnd   = name.find(kMethodPathSeparator, packageStart);
        if (packageEnd != std::string_view::npos)
        {
            std::uint16_t          parsedPackageId = 0;
            const std::string_view packageText =
                name.substr(packageStart, packageEnd - packageStart);
            const auto parsed = std::from_chars(
                packageText.data(), packageText.data() + packageText.size(), parsedPackageId);
            if (parsed.ec == std::errc{} &&
                parsed.ptr == packageText.data() + packageText.size())
            {
                packageId     = parsedPackageId;
                packageMethod = name.substr(packageEnd + 1);
            }
        }
    }

    if (!isPlayer && packageId.has_value() && impl_->IsRetainerActor(key.actorId))
    {
        // The summoned retainer's packages read from storage. Writes go through
        // player:transferRetainerItem, so a script cannot take one half of a trade.
        const bool                  read    = packageMethod == "hasItem" || packageMethod == "getItemCount" ||
                                              packageMethod == "getItemAtSlot";
        const RetainerStorage*      storage = read ? impl_->SummonedRetainerStorage() : nullptr;
        const CharacterItemPackage* itemPackage =
            storage == nullptr ? nullptr : FindRetainerItemPackage(*storage, *packageId);
        if (itemPackage == nullptr)
        {
            return std::nullopt;
        }
        return readPackageItems(itemPackage->items, packageMethod, arguments);
    }

    if (isPlayer && packageId.has_value() && character != nullptr &&
        (packageMethod == "hasItem" || packageMethod == "getItemCount" ||
         packageMethod == "getItemAtSlot"))
    {
        return readPackageItems(impl_->ProjectedPackage(*packageId), packageMethod, arguments);
    }

    if (isPlayer && name.find(kMethodPathSeparator) != std::string_view::npos)
    {
        const std::string           publicName = PublicMethodName(name);
        std::vector<LuaHandleValue> routed(arguments.begin(), arguments.end());
        constexpr std::string_view  routedPackagePrefix = "itemPackages\x1f";
        if (name.rfind(routedPackagePrefix, 0) == 0)
        {
            const std::size_t packageStart = routedPackagePrefix.size();
            const std::size_t packageEnd   = name.find(kMethodPathSeparator, packageStart);
            if (packageEnd != std::string_view::npos)
            {
                const std::string routedPackageId(
                    name.substr(packageStart, packageEnd - packageStart));
                std::uint16_t packageValue = 0;
                const auto    parsed       = std::from_chars(
                    routedPackageId.data(), routedPackageId.data() + routedPackageId.size(), packageValue);
                if (parsed.ec == std::errc{} &&
                    parsed.ptr == routedPackageId.data() + routedPackageId.size())
                {
                    if (publicName == "addItem" || publicName == "addItems")
                    {
                        std::vector<CharacterInventoryItem>& projected =
                            impl_->ProjectedPackage(packageValue);
                        std::vector<ProjectedItemAddition> additions;
                        if (publicName == "addItem")
                        {
                            if (arguments.empty() || IsHandleNil(arguments[0]))
                            {
                                return LuaHandleValue(3.0);
                            }
                            const std::optional<std::uint32_t> itemId =
                                AsHandleUnsigned<std::uint32_t>(arguments[0]);
                            if (!itemId.has_value())
                            {
                                return std::nullopt;
                            }
                            const std::optional<std::uint32_t> quantity =
                                arguments.size() > 1 ? HandleUnsignedOr<std::uint32_t>(arguments[1], 1)
                                                     : std::optional<std::uint32_t>(1);
                            const std::optional<std::uint16_t> quality =
                                arguments.size() > 2 ? HandleUnsignedOr<std::uint16_t>(arguments[2], 1)
                                                     : std::optional<std::uint16_t>(1);
                            if (!quantity.has_value() || !quality.has_value())
                            {
                                return std::nullopt;
                            }
                            additions.emplace_back(*itemId, *quantity, *quality);
                        }
                        else
                        {
                            if (arguments.empty() || IsHandleNil(arguments[0]))
                            {
                                return LuaHandleValue(3.0);
                            }
                            // A present quantity or quality argument must be a table.
                            const auto optionalTable =
                                [&arguments = arguments](std::size_t position, const LuaHandleTable*& table)
                            {
                                table = nullptr;
                                if (position >= arguments.size() || IsHandleNil(arguments[position]))
                                {
                                    return true;
                                }
                                table = arguments[position].AsTable();
                                return table != nullptr;
                            };
                            const LuaHandleTable* ids        = arguments[0].AsTable();
                            const LuaHandleTable* quantities = nullptr;
                            const LuaHandleTable* qualities  = nullptr;
                            if (ids == nullptr || !optionalTable(1, quantities) || !optionalTable(2, qualities))
                            {
                                return std::nullopt;
                            }
                            for (const auto& [index, idValue] : ids->indexedFields)
                            {
                                const std::optional<std::uint32_t> itemId =
                                    AsHandleUnsigned<std::uint32_t>(idValue);
                                if (!itemId.has_value())
                                {
                                    return std::nullopt;
                                }
                                const auto                         quantity = quantities != nullptr
                                                                                  ? quantities->indexedFields.find(index)
                                                                                  : decltype(quantities->indexedFields)::const_iterator{};
                                const auto                         quality  = qualities != nullptr
                                                                                  ? qualities->indexedFields.find(index)
                                                                                  : decltype(qualities->indexedFields)::const_iterator{};
                                const std::optional<std::uint32_t> quantityValue =
                                    quantities != nullptr && quantity != quantities->indexedFields.end()
                                        ? HandleUnsignedOr<std::uint32_t>(quantity->second, 1)
                                        : std::optional<std::uint32_t>(1);
                                const std::optional<std::uint16_t> qualityValue =
                                    qualities != nullptr && quality != qualities->indexedFields.end()
                                        ? HandleUnsignedOr<std::uint16_t>(quality->second, 1)
                                        : std::optional<std::uint16_t>(1);
                                if (!quantityValue.has_value() || !qualityValue.has_value())
                                {
                                    return std::nullopt;
                                }
                                additions.emplace_back(*itemId, *quantityValue, *qualityValue);
                            }
                        }

                        std::vector<CharacterInventoryItem> candidate = projected;
                        const double                        status    = projectItemAdditions(
                            candidate, packageValue, additions, impl_->context.items);
                        if (status != 0.0)
                        {
                            return LuaHandleValue(status);
                        }
                        projected = std::move(candidate);
                    }
                    if (publicName == "purchaseItem")
                    {
                        const auto number = [&arguments = arguments](std::size_t index)
                        {
                            return index < arguments.size() ? AsHandleUnsigned<std::uint32_t>(arguments[index])
                                                            : std::nullopt;
                        };
                        const std::optional<std::uint32_t> itemId         = number(0);
                        const std::optional<std::uint32_t> quantity       = number(1);
                        const std::optional<std::uint32_t> quality        = number(2);
                        const std::optional<std::uint32_t> currencyItemId = number(3);
                        const std::optional<std::uint32_t> price          = number(4);
                        if (arguments.size() != 5 || !itemId.has_value() || !quantity.has_value() ||
                            !quality.has_value() || *quality > std::numeric_limits<std::uint8_t>::max() ||
                            !currencyItemId.has_value() || *currencyItemId == 0 || !price.has_value())
                        {
                            return LuaHandleValue(3.0);
                        }

                        // The debit comes first, so a purchase into the currency
                        // package counts its capacity after the payment.
                        std::vector<CharacterInventoryItem> currency =
                            impl_->ProjectedPackage(kCharacterItemPackageCurrencyCrystals);
                        std::uint64_t balance = 0;
                        for (const CharacterInventoryItem& item : currency)
                        {
                            if (item.itemId == *currencyItemId && item.quality == 1)
                            {
                                balance += item.quantity;
                            }
                        }
                        if (balance < *price)
                        {
                            return LuaHandleValue(3.0);
                        }
                        std::uint32_t remaining = *price;
                        for (std::size_t index = currency.size(); index > 0 && remaining > 0; --index)
                        {
                            CharacterInventoryItem& item = currency[index - 1];
                            if (item.itemId != *currencyItemId || item.quality != 1)
                            {
                                continue;
                            }
                            const std::uint32_t removed = std::min(remaining, item.quantity);
                            item.quantity -= removed;
                            remaining -= removed;
                            if (item.quantity == 0)
                            {
                                currency.erase(currency.begin() + static_cast<std::ptrdiff_t>(index - 1));
                            }
                        }

                        const bool                          intoCurrency = packageValue == kCharacterItemPackageCurrencyCrystals;
                        std::vector<CharacterInventoryItem> destination =
                            intoCurrency ? currency : impl_->ProjectedPackage(packageValue);
                        // A held key item would be paid for and not added.
                        if (GetCharacterItemPackageRules(packageValue).idempotentByItemId &&
                            std::any_of(destination.begin(), destination.end(), [&](const CharacterInventoryItem& item)
                                        {
                                            return item.itemId == *itemId;
                                        }))
                        {
                            return LuaHandleValue(2.0);
                        }
                        const ProjectedItemAddition addition{ *itemId, *quantity, static_cast<std::uint16_t>(*quality) };
                        const double                status = projectItemAdditions(
                            destination, packageValue, std::span(&addition, 1), impl_->context.items);
                        if (status != 0.0)
                        {
                            return LuaHandleValue(status);
                        }
                        if (!intoCurrency)
                        {
                            impl_->ProjectedPackage(packageValue) = std::move(destination);
                            destination                           = std::move(currency);
                        }
                        impl_->ProjectedPackage(kCharacterItemPackageCurrencyCrystals) = std::move(destination);

                        const std::vector<LuaHandleValue> purchase = {
                            static_cast<double>(packageValue), static_cast<double>(*itemId), static_cast<double>(*quantity), static_cast<double>(*quality), static_cast<double>(*currencyItemId), static_cast<double>(*price)
                        };
                        impl_->Record(LuaHandleKey::Entity(key), publicName, purchase);
                        return LuaHandleValue(0.0);
                    }
                    routed.insert(routed.begin(), static_cast<double>(packageValue));
                    impl_->Record(LuaHandleKey::Entity(key), publicName, routed);
                    return publicName == "addItem" || publicName == "addItems"
                               ? LuaHandleValue(0.0)
                               : LuaHandleValue();
                }
            }
        }
        if (name == "equipment\x1fset")
        {
            impl_->Record(LuaHandleKey::Entity(key), publicName, routed);
            return LuaHandleValue();
        }
        if (name == "equipment\x1fgetItemAtSlot")
        {
            if (arguments.empty())
            {
                return LuaHandleValue();
            }
            if (IsHandleNil(arguments.front()))
            {
                return LuaHandleValue();
            }
            const std::optional<std::uint16_t> equipSlot =
                AsHandleUnsigned<std::uint16_t>(arguments.front());
            if (!equipSlot.has_value())
            {
                return std::nullopt;
            }
            const auto equipment = std::find_if(
                character->activeEquipment.entries.begin(),
                character->activeEquipment.entries.end(),
                [equipSlot](const CharacterEquipmentEntry& entry)
                {
                    return entry.equipSlot == *equipSlot;
                });
            if (equipment == character->activeEquipment.entries.end())
            {
                return LuaHandleValue();
            }
            const std::vector<CharacterInventoryItem>& normal =
                impl_->ProjectedPackage(kCharacterItemPackageNormal);
            const auto item = std::find_if(
                normal.begin(),
                normal.end(),
                [&equipment](const CharacterInventoryItem& candidate)
                {
                    return candidate.serverItemId == equipment->serverItemId;
                });
            return item != normal.end() && item->itemId == equipment->itemId &&
                           item->serverItemId != 0 && item->quantity > 0
                       ? itemStackValue(*item, static_cast<std::uint16_t>(item - normal.begin()), true)
                       : LuaHandleValue();
        }
    }

    return {};
}

} // namespace bahamut::map
