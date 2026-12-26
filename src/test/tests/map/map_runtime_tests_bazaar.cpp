#include "harness/starter_actions.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/static_actors.h"
#include "common/db/fake_database.h"
#include "harness/character_interface_database.h"
#include "harness/test_application.h"
#include "harness/test_char.h"
#include "hash/murmur2.h"
#include "inventory/bazaar.h"
#include "inventory/item_operations.h"
#include "inventory/item_package.h"
#include "inventory/repair.h"
#include "inventory/retainer_storage.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_static_data.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0003_send_message.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/inventory_remove.h"
#include "protocol/game/support/lua_params.h"
#include "retainer_meeting.h"
#include "session_lifecycle.h"

// Seller-side Bazaar Deal and Undeal, another player's Bazaar package request,
// the Check command, and a purchase that settles against a listing created by
// Deal. Cases that touch rows run against the writer database through TestChar.

namespace
{

using namespace bahamut::map;
using namespace bahamut::protocol::game::support;
using bahamut::test::map_lua_runtime::ProjectScriptsRoot;

// The member name collides with the <windows.h> SendMessage macro in this file.
constexpr auto kSendMessageOpcode = static_cast<bahamut::protocol::MapServerOpcode>(0x0003);

constexpr std::uint32_t kStackItem     = 10001006;
constexpr std::uint32_t kGearItem      = 10001007;
constexpr std::uint32_t kExclusiveItem = 10001008;
constexpr std::uint32_t kGilId         = 1000001;
constexpr std::uint32_t kDealCommand   = 24214;
constexpr std::uint32_t kCheckCommand  = 24215;
constexpr std::uint32_t kUndealCommand = 24216;
constexpr std::uint32_t kTradeCommand  = 24227;

CharacterInventoryItem BzItem(std::uint64_t serverItemId, std::uint32_t itemId, std::uint32_t quantity)
{
    return CharacterInventoryItem{ serverItemId, itemId, quantity, 1, std::nullopt, std::nullopt };
}

CharacterInventoryItem BzListed(std::uint64_t serverItemId, std::uint32_t itemId, std::uint32_t quantity, std::uint32_t unitPrice, std::uint8_t mode)
{
    auto item                      = BzItem(serverItemId, itemId, quantity);
    item.dealing                   = CharacterItemDealing{};
    item.dealing->dealingMode      = kBazaarDealingMode;
    item.dealing->dealingTag       = kBazaarDealingTag;
    item.dealing->dealingAttached2 = unitPrice;
    item.dealing->bazaarMode       = mode;
    return item;
}

const CharacterItemPackage& BzPack(const CharacterCore& core, std::uint16_t id)
{
    const auto found = std::find_if(core.itemPackages.begin(), core.itemPackages.end(), [&](const auto& row)
                                    {
                                        return row.packageId == id;
                                    });
    REQUIRE(found != core.itemPackages.end());
    return *found;
}

std::uint32_t BzGil(const CharacterCore& core)
{
    // Spending the last gil removes the stack.
    const auto& items = BzPack(core, kCharacterItemPackageCurrencyCrystals).items;
    return items.empty() ? 0U : items.front().quantity;
}

std::uint32_t BzTotalOf(const CharacterCore& core, std::uint16_t package, std::uint32_t itemId)
{
    std::uint32_t total = 0;
    for (const auto& item : BzPack(core, package).items)
    {
        total += item.itemId == itemId ? item.quantity : 0U;
    }
    return total;
}

std::size_t BzSlotWithQuantity(const CharacterCore& core, std::uint16_t package, std::uint32_t quantity)
{
    const auto& items = BzPack(core, package).items;
    const auto  found = std::find_if(items.begin(), items.end(), [&](const auto& item)
                                     {
                                        return item.quantity == quantity;
                                     });
    REQUIRE(found != items.end());
    return static_cast<std::size_t>(found - items.begin());
}

CharacterCore BzSeed(std::string name, std::uint32_t gil, std::vector<CharacterInventoryItem> normal, std::vector<CharacterInventoryItem> bazaar = {})
{
    auto core         = MakeCharacter();
    core.id           = 0;
    core.name         = std::move(name);
    core.itemPackages = {
        { kCharacterItemPackageNormal, std::move(normal) },
        { kCharacterItemPackageBazaar, std::move(bazaar) },
        { kCharacterItemPackageCurrencyCrystals, { { 0, kGilId, gil, 1, std::nullopt, std::nullopt } } }
    };
    core.activeEquipment.entries.clear();
    // A character with play time is not on its first login, so no starter gear is granted.
    core.playTime      = 3600;
    core.parameters.hp = 100;
    return core;
}

bool BzSameItem(const CharacterInventoryItem& a, const CharacterInventoryItem& b)
{
    if (a.serverItemId != b.serverItemId || a.itemId != b.itemId || a.quantity != b.quantity || a.quality != b.quality ||
        a.dealing.has_value() != b.dealing.has_value() || a.modifiers.has_value() != b.modifiers.has_value())
    {
        return false;
    }
    if (a.dealing)
    {
        const auto& x = *a.dealing;
        const auto& y = *b.dealing;
        if (x.dealingValue != y.dealingValue || x.dealingMode != y.dealingMode || x.dealingAttached1 != y.dealingAttached1 ||
            x.dealingAttached2 != y.dealingAttached2 || x.dealingAttached3 != y.dealingAttached3 || x.dealingTag != y.dealingTag ||
            x.bazaarMode != y.bazaarMode)
        {
            return false;
        }
    }
    return !a.modifiers || a.modifiers->durability == b.modifiers->durability;
}

bool BzSamePackage(const CharacterCore& a, const CharacterCore& b, std::uint16_t id)
{
    const auto& x = BzPack(a, id).items;
    const auto& y = BzPack(b, id).items;
    return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), BzSameItem);
}

constexpr std::array<std::uint16_t, 3> kBzPackages{ kCharacterItemPackageNormal, kCharacterItemPackageBazaar, kCharacterItemPackageCurrencyCrystals };

// The live session image must match the saved rows.
void BzExpectSaved(const CharacterCore& live, std::uint32_t id)
{
    const auto loaded = LoadCharacterCore(id);
    REQUIRE(loaded.Succeeded());
    for (const auto package : kBzPackages)
    {
        CAPTURE(package);
        CHECK(BzSamePackage(live, *loaded.character, package));
    }
}

void BzExpectUnchanged(const CharacterCore& before, const CharacterCore& after)
{
    for (const auto package : kBzPackages)
    {
        CAPTURE(package);
        CHECK(BzSamePackage(before, after, package));
    }
}

// [CL] The serializer's optional final tag 09: two u64be values, each the first
// eight bytes of a referenced item record (the server item id).
void BzAppendIdentity(std::vector<std::uint8_t>& bytes, std::optional<std::uint64_t> identity)
{
    if (!identity)
    {
        return;
    }
    bytes.push_back(LUA_PARAM_TYPE9);
    for (const std::uint64_t value : { *identity, std::uint64_t{ 0 } })
    {
        for (int shift = 56; shift >= 0; shift -= 8)
        {
            bytes.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }
}

std::vector<std::uint8_t> BzDealParams(std::uint32_t sellerId, std::uint8_t slot, std::int32_t mode, std::int32_t quantity, std::int32_t price, std::uint32_t bazaarActor, std::optional<std::uint64_t> identity)
{
    std::vector<std::uint8_t> params;
    AppendLuaItemRef(params, sellerId, 0x71, slot, kCharacterItemPackageNormal);
    AppendLuaInt32(params, static_cast<std::int32_t>(kGilId));
    AppendLuaInt32(params, mode);
    AppendLuaNil(params);
    AppendLuaInt32(params, static_cast<std::int32_t>(bazaarActor == 0 ? sellerId : bazaarActor));
    AppendLuaInt32(params, quantity);
    AppendLuaInt32(params, price);
    AppendLuaNil(params);
    AppendLuaNil(params);
    BzAppendIdentity(params, identity);
    AppendLuaEnd(params);
    return params;
}

std::vector<std::uint8_t> BzUndealParams(std::uint32_t sellerId, std::uint8_t slot, std::int32_t mode, std::int32_t stack, std::optional<std::uint64_t> identity)
{
    std::vector<std::uint8_t> params;
    AppendLuaItemRef(params, sellerId, 0x71, slot, kCharacterItemPackageBazaar);
    AppendLuaNil(params);
    AppendLuaInt32(params, mode);
    AppendLuaNil(params);
    AppendLuaInt32(params, static_cast<std::int32_t>(sellerId));
    AppendLuaInt32(params, stack);
    AppendLuaInt32(params, 0);
    AppendLuaNil(params);
    AppendLuaNil(params);
    BzAppendIdentity(params, identity);
    AppendLuaEnd(params);
    return params;
}

std::vector<std::uint8_t> BzTradeParams(std::uint32_t sellerId, std::uint8_t slot, std::uint32_t total, std::uint32_t quantity, std::uint32_t itemId)
{
    std::vector<std::uint8_t> params;
    AppendLuaItemRef(params, sellerId, 0x71, slot, kCharacterItemPackageBazaar);
    AppendLuaInt32(params, static_cast<std::int32_t>(total));
    AppendLuaNil(params);
    AppendLuaNil(params);
    AppendLuaInt32(params, static_cast<std::int32_t>(sellerId));
    AppendLuaInt32(params, static_cast<std::int32_t>(quantity));
    AppendLuaInt32(params, static_cast<std::int32_t>(itemId));
    AppendLuaInt32(params, 0);
    AppendLuaEnd(params);
    return params;
}

std::vector<std::uint8_t> BzCheckParams(std::uint32_t target)
{
    std::vector<std::uint8_t> params;
    for (int i = 0; i != 4; ++i)
    {
        AppendLuaNil(params);
    }
    AppendLuaInt32(params, static_cast<std::int32_t>(target));
    AppendLuaEnd(params);
    return params;
}

MapLuaBazaarPurchaseRequest BzDealRequest(std::uint32_t sellerId, std::uint16_t slot, std::uint32_t mode, std::uint32_t quantity, std::uint32_t price)
{
    MapLuaBazaarPurchaseRequest request;
    request.operation      = MapLuaBazaarPurchaseRequest::Operation::Deal;
    request.sellerActorId  = sellerId;
    request.itemRefUnknown = 0x71;
    request.packageId      = kCharacterItemPackageNormal;
    request.slot           = slot;
    request.mode           = mode;
    request.quantity       = quantity;
    request.unitPrice      = price;
    return request;
}

MapLuaBazaarPurchaseRequest BzUndealRequest(std::uint32_t sellerId, std::uint16_t slot)
{
    MapLuaBazaarPurchaseRequest request;
    request.operation      = MapLuaBazaarPurchaseRequest::Operation::Undeal;
    request.sellerActorId  = sellerId;
    request.itemRefUnknown = 0x71;
    request.packageId      = kCharacterItemPackageBazaar;
    request.slot           = slot;
    return request;
}

MapLuaBazaarPurchaseRequest BzTradeRequest(std::uint32_t sellerId, std::uint16_t slot, std::uint32_t total, std::uint32_t quantity, std::uint32_t itemId)
{
    return MapLuaBazaarPurchaseRequest{ sellerId, 0x71, kCharacterItemPackageBazaar, slot, quantity, total, itemId };
}

std::vector<MapLuaItemEntry> BzCatalog()
{
    MapLuaItemEntry stack;
    stack.itemId   = kStackItem;
    stack.category = "Normal/Material";
    stack.maxStack = 99;
    MapLuaItemEntry gear;
    gear.itemId   = kGearItem;
    gear.category = "Normal/Armor";
    gear.maxStack = 1;
    MapLuaItemEntry exclusive;
    exclusive.itemId      = kExclusiveItem;
    exclusive.category    = "Normal/Material";
    exclusive.maxStack    = 99;
    exclusive.isExclusive = true;
    MapLuaItemEntry gil;
    gil.itemId = kGilId;
    return { stack, gear, exclusive, gil };
}

// Two logged-in players in one zone backed by real rows.
struct Shop
{
    bahamut::test::TestChar seller;
    bahamut::test::TestChar buyer;
    ZoneRegistry            zones;
    SeededMapRuntime        runtime;
    std::uint32_t           sellerId;
    std::uint32_t           buyerId;

    Shop(IMapLuaRuntime& lua, CharacterCore sellerSeed, CharacterCore buyerSeed, ZoneRegistry registry = MakeZoneRegistry())
    : seller(bahamut::test::TestChar::Create(std::move(sellerSeed)))
    , buyer(bahamut::test::TestChar::Create(std::move(buyerSeed)))
    , zones(std::move(registry))
    , runtime(zones, lua)
    , sellerId(seller.CharacterId())
    , buyerId(buyer.CharacterId())
    {
        REQUIRE(seller.Error().empty());
        REQUIRE(buyer.Error().empty());
        Login(sellerId);
        Login(buyerId);
        static_cast<void>(runtime.DrainPendingSessionSends(sellerId));
        static_cast<void>(runtime.DrainPendingSessionSends(buyerId));
    }

    // Logs a player in and, like a client finishing its zone-in, makes the player
    // visible to the other players of the zone.
    void Login(std::uint32_t id)
    {
        const auto login = BuildLanguageCodePacket(id, 1);
        REQUIRE(login);
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes);
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ id, true }), *bytes);
        CAPTURE(static_cast<int>(result.error), static_cast<int>(result.packetError), static_cast<int>(result.zoneInError), static_cast<int>(result.characterRepositoryError), static_cast<int>(result.zoneInApplyError), static_cast<int>(result.zoneInDispatchError));
        CAPTURE(id, result.luaRuntimeStatus.message, result.luaRuntimeStatus.scriptPath, result.luaRuntimeStatus.functionName, static_cast<int>(result.luaRuntimeStatus.error));
        REQUIRE(result.Succeeded());
        const auto zoneIn = BuildZoneInCompletePacket(id, 1);
        REQUIRE(zoneIn);
        REQUIRE(ProcessClientPacket(runtime, *zoneIn).Succeeded());
    }

    CharacterCore& Seller()
    {
        return *runtime.Sessions().GetSession(sellerId)->character;
    }

    CharacterCore& Buyer()
    {
        return *runtime.Sessions().GetSession(buyerId)->character;
    }

    // Runtime-created instances can outlive their inventory link.
    void Finish()
    {
        for (auto* pair : { &seller, &buyer })
        {
            const auto& live = pair == &seller ? Seller() : Buyer();
            for (const auto& package : live.itemPackages)
            {
                for (const auto& item : package.items)
                {
                    pair->TrackServerItemIdForCleanup(item.serverItemId);
                }
            }
        }
        REQUIRE(seller.Cleanup());
        REQUIRE(buyer.Cleanup());
    }

    // The instance the client displays at a slot of the seller's package; an
    // empty slot shows an id no item has.
    std::uint64_t DisplayedId(std::uint16_t package, std::size_t slot)
    {
        const auto& items = BzPack(Seller(), package).items;
        return slot < items.size() ? items[slot].serverItemId : 0x7777U;
    }

    std::vector<std::uint8_t> DealParams(std::uint8_t slot, std::int32_t mode, std::int32_t quantity, std::int32_t price, std::uint32_t bazaarActor = 0)
    {
        return BzDealParams(sellerId, slot, mode, quantity, price, bazaarActor, DisplayedId(kCharacterItemPackageNormal, slot));
    }

    std::vector<std::uint8_t> UndealParams(std::uint8_t slot, std::int32_t mode, std::int32_t stack)
    {
        return BzUndealParams(sellerId, slot, mode, stack, DisplayedId(kCharacterItemPackageBazaar, slot));
    }

    MapRuntimeResult Start(std::uint32_t session, std::uint32_t command, const std::vector<std::uint8_t>& params)
    {
        const auto packet = BuildEventStartPacket(session, session, kStaticActorIdBase | command, 0, 0, 2, "commandForced", params);
        REQUIRE(packet);
        return ProcessClientPacket(runtime, *packet);
    }
};

std::optional<bahamut::protocol::SubPacket> BzPackageRequest(std::uint32_t sessionId, std::uint32_t actorId, std::uint32_t packageId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(packageId))
    {
        return std::nullopt;
    }
    return bahamut::protocol::MakeGameMessageSubPacket(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest), sessionId, payload.Bytes());
}

bool BzSamePayloads(const std::vector<bahamut::protocol::SubPacket>& a, const std::vector<bahamut::protocol::SubPacket>& b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y)
                                              {
                                                  return x.payload == y.payload;
                                              });
}

// Starts a Bazaar command with the fake runtime and runs body against the
// handler the dispatch installed.
template <class Body>
void BzDispatch(FakeMapLuaRuntime& lua, Shop& shop, std::uint32_t session, std::uint32_t command, const std::vector<std::uint8_t>& params, Body&& body)
{
    lua.onBazaarEventStarted = [&](MapSession&)
    {
        REQUIRE(lua.bazaarPurchaseHandler);
        body(lua.bazaarPurchaseHandler);
    };
    const auto result        = shop.Start(session, command, params);
    lua.onBazaarEventStarted = nullptr;
    REQUIRE(result.Succeeded());
}

} // namespace

TEST_CASE("Bazaar Deal lists part of a stack and Undeal returns it", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Lister", 200, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Watcher", 1000, {}));

    MapLuaBazaarPurchasePreparation dealt;
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 4, 25), [&](const auto& handler)
               {
                   dealt = handler(BzDealRequest(shop.sellerId, 0, 12, 4, 25));
               });
    CAPTURE(dealt.error);
    REQUIRE(dealt.applied);

    const auto& seller = shop.Seller();
    REQUIRE(BzPack(seller, kCharacterItemPackageNormal).items.size() == 1);
    CHECK(BzPack(seller, kCharacterItemPackageNormal).items.front().quantity == 6);
    REQUIRE(BzPack(seller, kCharacterItemPackageBazaar).items.size() == 1);
    const auto listing = BzPack(seller, kCharacterItemPackageBazaar).items.front();
    CHECK(listing.itemId == kStackItem);
    CHECK(listing.quantity == 4);
    REQUIRE(listing.dealing);
    // [CL] The listing shape a buyer's client reads: mode 12, tag 0xc9, value 0,
    // dealing mode 2, attached2 = unit price.
    CHECK(listing.dealing->bazaarMode == 12);
    CHECK(listing.dealing->dealingTag == 0xc9);
    CHECK(listing.dealing->dealingValue == 0);
    CHECK(listing.dealing->dealingMode == 2);
    CHECK(listing.dealing->dealingAttached1 == 0);
    CHECK(listing.dealing->dealingAttached2 == 25);
    CHECK(listing.dealing->dealingAttached3 == 0);
    CHECK(BzGil(seller) == 200);
    BzExpectSaved(seller, shop.sellerId);

    const auto sends = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    CHECK(CountOpcode(sends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(CountOpcode(sends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1);
    CHECK(sends.size() >= 3);
    // The only thing a player in the zone receives is the seller sign.
    const auto watcher = shop.runtime.DrainPendingSessionSends(shop.buyerId);
    CHECK(CountOpcode(watcher, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    CHECK(CountOpcode(watcher, bahamut::protocol::MapServerOpcode::SetActorProperty) == 1);

    MapLuaBazaarPurchasePreparation withdrawn;
    BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 4), [&](const auto& handler)
               {
                   withdrawn = handler(BzUndealRequest(shop.sellerId, 0));
               });
    CAPTURE(withdrawn.error);
    REQUIRE(withdrawn.applied);
    CHECK(BzPack(seller, kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(seller, kCharacterItemPackageNormal, kStackItem) == 10);
    for (const auto& item : BzPack(seller, kCharacterItemPackageNormal).items)
    {
        CHECK_FALSE(item.dealing);
    }
    BzExpectSaved(seller, shop.sellerId);
    const auto afterUndeal = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    CHECK(CountOpcode(afterUndeal, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(CountOpcode(afterUndeal, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1);

    // The withdrawn slot is gone: a second Undeal of it is refused.
    MapLuaBazaarPurchasePreparation again;
    BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 4), [&](const auto& handler)
               {
                   again = handler(BzUndealRequest(shop.sellerId, 0));
               });
    CHECK_FALSE(again.applied);
    CHECK(again.error == "invalid_item");
    shop.Finish();
}

TEST_CASE("Bazaar Deal lists a whole modified item and keeps its identity", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries        = BzCatalog();
    auto gear                  = BzItem(0, kGearItem, 1);
    gear.modifiers             = CharacterItemModifiers{};
    gear.modifiers->durability = 4321;
    Shop shop(lua, BzSeed("Bazaar Smith", 0, { BzItem(0, kStackItem, 3), gear, BzItem(0, kStackItem, 7) }), BzSeed("Bazaar Bystander", 0, {}));

    const auto                      gearId = BzPack(shop.Seller(), kCharacterItemPackageNormal).items[1].serverItemId;
    const auto                      lastId = BzPack(shop.Seller(), kCharacterItemPackageNormal).items[2].serverItemId;
    MapLuaBazaarPurchasePreparation dealt;
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(1, 11, 1, 900), [&](const auto& handler)
               {
                   dealt = handler(BzDealRequest(shop.sellerId, 1, 11, 1, 900));
               });
    CAPTURE(dealt.error);
    REQUIRE(dealt.applied);

    const auto& seller = shop.Seller();
    REQUIRE(BzPack(seller, kCharacterItemPackageNormal).items.size() == 2);
    // The later stack shifts down and keeps its own instance.
    CHECK(BzPack(seller, kCharacterItemPackageNormal).items[1].serverItemId == lastId);
    REQUIRE(BzPack(seller, kCharacterItemPackageBazaar).items.size() == 1);
    const auto& listing = BzPack(seller, kCharacterItemPackageBazaar).items.front();
    CHECK(listing.serverItemId == gearId);
    REQUIRE(listing.modifiers);
    CHECK(listing.modifiers->durability == 4321);
    REQUIRE(listing.dealing);
    CHECK(listing.dealing->bazaarMode == 11);
    CHECK(listing.dealing->dealingAttached2 == 900);
    BzExpectSaved(seller, shop.sellerId);
    shop.Finish();
}

TEST_CASE("Bazaar purchase resets spiritbond and seller withdrawal keeps it", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries        = BzCatalog();
    auto gear                  = BzItem(0, kGearItem, 1);
    gear.modifiers             = CharacterItemModifiers{};
    gear.modifiers->durability = 4321;
    gear.modifiers->spiritbind = 8765;
    const bool sold            = GENERATE(false, true);
    CAPTURE(sold);
    Shop shop(lua, BzSeed("Bazaar Bonder", 0, { gear }), BzSeed("Bazaar Unbonded", 1000, {}));

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 11, 1, 900), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 11, 1, 900)).applied);
               });
    const auto saved = [](std::uint32_t id, std::uint16_t package)
    {
        const auto loaded = LoadCharacterCore(id);
        REQUIRE(loaded.Succeeded());
        const auto& items = BzPack(*loaded.character, package).items;
        REQUIRE(items.size() == 1);
        REQUIRE(items.front().modifiers);
        CHECK(items.front().modifiers->durability == 4321);
        return items.front().modifiers->spiritbind;
    };
    REQUIRE(saved(shop.sellerId, kCharacterItemPackageBazaar) == 8765);

    if (sold)
    {
        BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 900, 1, kGearItem), [&](const auto& handler)
                   {
                       auto purchase = BzTradeRequest(shop.sellerId, 0, 900, 1, kGearItem);
                       REQUIRE(handler(purchase).pending);
                       purchase.settle    = true;
                       const auto settled = handler(purchase);
                       CAPTURE(settled.error);
                       CHECK(settled.applied);
                   });
        const auto& bought = BzPack(shop.Buyer(), kCharacterItemPackageNormal).items;
        REQUIRE(bought.size() == 1);
        REQUIRE(bought.front().modifiers);
        CHECK(bought.front().modifiers->spiritbind == 0);
        CHECK(saved(shop.buyerId, kCharacterItemPackageNormal) == 0);
    }
    else
    {
        BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 11, 1), [&](const auto& handler)
                   {
                       REQUIRE(handler(BzUndealRequest(shop.sellerId, 0)).applied);
                   });
        CHECK(saved(shop.sellerId, kCharacterItemPackageNormal) == 8765);
    }
    shop.Finish();
}

TEST_CASE("Bazaar Deal refusals change nothing", "[map][bazaar][database][map-runtime-bazaar]")
{
    struct Refusal
    {
        const char*   name;
        std::uint8_t  slot;
        std::int32_t  mode;
        std::int32_t  quantity;
        std::int32_t  wirePrice;
        std::uint32_t requestPrice;
        std::uint32_t actorParam; // 0 is the player itself
        std::size_t   listings;
        const char*   error;
    };

    static constexpr std::uint32_t kNegativePrice = static_cast<std::uint32_t>(-5);
    static const Refusal           kRefusals[]    = {
        { "mode outside the player Bazaar", 0, 14, 1, 20, 20, 0, 0, "invalid_input" },
        { "lot with more than the stack", 0, 13, 6, 90, 90, 0, 0, "invalid_quantity" },
        { "single mode with two items", 0, 11, 2, 20, 20, 0, 0, "invalid_input" },
        { "more than the stack holds", 0, 12, 6, 20, 20, 0, 0, "invalid_quantity" },
        { "more than a gear stack holds", 2, 12, 2, 20, 20, 0, 0, "invalid_quantity" },
        { "zero quantity", 0, 12, 0, 20, 20, 0, 0, "invalid_input" },
        { "negative price", 0, 12, 1, -5, kNegativePrice, 0, 0, "invalid_input" },
        { "total above int32", 0, 12, 5, 500000000, 500000000, 0, 0, "invalid_input" },
        { "exclusive item", 1, 12, 1, 20, 20, 0, 0, "ineligible" },
        { "empty slot", 7, 12, 1, 20, 20, 0, 0, "invalid_item" },
        { "another actor's Bazaar", 0, 12, 1, 20, 20, 1, 0, "invalid_input" },
        { "no free Bazaar slot", 0, 12, 1, 20, 20, 0, 10, "bazaar_full" },
    };
    const auto& refusal = kRefusals[GENERATE(Catch::Generators::range(std::size_t{ 0 }, std::size(kRefusals)))];
    CAPTURE(refusal.name);

    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    std::vector<CharacterInventoryItem> bazaar;
    for (std::size_t i = 0; i != refusal.listings; ++i)
    {
        bazaar.push_back(BzListed(0, kStackItem, 1, 20, 11));
    }
    Shop       shop(lua, BzSeed("Bazaar Refuser", 50, { BzItem(0, kStackItem, 5), BzItem(0, kExclusiveItem, 1), BzItem(0, kGearItem, 1) }, std::move(bazaar)), BzSeed("Bazaar Onlooker", 0, {}));
    const auto before = shop.Seller();

    const auto                      actor = refusal.actorParam == 0 ? 0U : shop.buyerId;
    MapLuaBazaarPurchasePreparation outcome;
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(refusal.slot, refusal.mode, refusal.quantity, refusal.wirePrice, actor), [&](const auto& handler)
               {
                   outcome = handler(BzDealRequest(shop.sellerId, refusal.slot, static_cast<std::uint32_t>(refusal.mode), static_cast<std::uint32_t>(refusal.quantity), refusal.requestPrice));
               });
    CHECK_FALSE(outcome.applied);
    CHECK(outcome.error == refusal.error);
    BzExpectUnchanged(before, shop.Seller());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(shop.sellerId), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    shop.Finish();
}

TEST_CASE("Bazaar Deal and Undeal run once per dispatch", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Repeater", 0, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Sleeper", 0, {}));

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 4, 25), [&](const auto& handler)
               {
                   const auto request = BzDealRequest(shop.sellerId, 0, 12, 4, 25);
                   const auto first   = handler(request);
                   const auto second  = handler(request);
                   CHECK(first.applied);
                   CHECK(second.applied == first.applied);
                   // A different request in the same dispatch is not honored.
                   const auto other = handler(BzDealRequest(shop.sellerId, 0, 12, 1, 25));
                   CHECK_FALSE(other.applied);
                   CHECK(other.error == "invalid_input");
               });
    const auto& seller = shop.Seller();
    CHECK(BzTotalOf(seller, kCharacterItemPackageNormal, kStackItem) == 6);
    CHECK(BzTotalOf(seller, kCharacterItemPackageBazaar, kStackItem) == 4);
    REQUIRE(BzPack(seller, kCharacterItemPackageBazaar).items.size() == 1);
    BzExpectSaved(seller, shop.sellerId);
    CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(shop.sellerId), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);

    // A handler kept past its dispatch is closed.
    MapLuaBazaarPurchaseHandler kept;
    BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 4), [&](const auto& handler)
               {
                   kept = handler;
                   CHECK(handler(BzUndealRequest(shop.sellerId, 0)).applied);
                   CHECK(handler(BzUndealRequest(shop.sellerId, 0)).applied);
               });
    CHECK(BzPack(seller, kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(seller, kCharacterItemPackageNormal, kStackItem) == 10);
    BzExpectSaved(seller, shop.sellerId);
    // The next start is a new dispatch; the old closure must not act on it.
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 1, 5), [&](const auto&)
               {
                   CHECK_FALSE(kept(BzUndealRequest(shop.sellerId, 0)).applied);
               });
    shop.Finish();
}

TEST_CASE("Bazaar plans refuse equipped items and modified items and full inventories and duplicate rare items", "[map][bazaar][map-runtime-bazaar]")
{
    BazaarListingCatalog catalog;
    catalog.itemId         = kStackItem;
    catalog.maxStack       = 99;
    catalog.normalCategory = true;

    auto seller = BzSeed("Plan Seller", 0, { BzItem(11, kStackItem, 5) });
    seller.id   = 1;

    SECTION("an equipped item is refused")
    {
        CharacterEquipmentEntry worn;
        worn.equipSlot    = 1;
        worn.serverItemId = 11;
        worn.itemId       = kStackItem;
        seller.activeEquipment.entries.push_back(worn);
        CHECK(PlanBazaarDeal(seller, 0, 12, 1, 20, catalog).error == "equipped");
    }
    SECTION("gear below full condition is refused")
    {
        catalog.durability                        = 100;
        seller.itemPackages[0].items[0].modifiers = CharacterItemModifiers{ .durability = 99 };
        CHECK(PlanBazaarDeal(seller, 0, 12, 5, 20, catalog).error == "damaged");
        seller.itemPackages[0].items[0].modifiers->durability = 100;
        CHECK(PlanBazaarDeal(seller, 0, 12, 5, 20, catalog).Succeeded());
    }
    SECTION("a partial stack that carries modifiers is refused")
    {
        seller.itemPackages[0].items[0].modifiers = CharacterItemModifiers{};
        CHECK(PlanBazaarDeal(seller, 0, 12, 2, 20, catalog).error == "held_modified_partial");
        CHECK(PlanBazaarDeal(seller, 0, 12, 5, 20, catalog).Succeeded());
    }
    SECTION("a bag that cannot take the withdrawn item is refused")
    {
        auto listed = BzListed(12, kStackItem, 2, 20, 12);
        seller.itemPackages[1].items.push_back(listed);
        const auto capacity = *GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        auto&      bag      = seller.itemPackages[0].items;
        for (std::uint32_t i = static_cast<std::uint32_t>(bag.size()); i != capacity; ++i)
        {
            bag.push_back(BzItem(1000 + i, 20000000 + i, 1));
        }
        CHECK(PlanBazaarUndeal(seller, 0, catalog).error == "normal_full");
    }
    SECTION("a rare item already in the bag is refused")
    {
        seller.itemPackages[1].items.push_back(BzListed(12, kStackItem, 1, 20, 11));
        catalog.isRare = true;
        CHECK(PlanBazaarUndeal(seller, 0, catalog).error == "unique");
    }
    SECTION("an unlisted item cannot be withdrawn")
    {
        seller.itemPackages[1].items.push_back(BzItem(12, kStackItem, 1));
        CHECK(PlanBazaarUndeal(seller, 0, catalog).error == "invalid_listing");
    }
    SECTION("a valid partial plan writes a dealing row for the new instance")
    {
        const auto plan = PlanBazaarDeal(seller, 0, 12, 2, 20, catalog);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.insertDealing);
        CHECK(plan.insertDealing->first != 11);
        CHECK(plan.insertDealing->second.dealingAttached2 == 20);
        CHECK_FALSE(plan.deleteDealingFor);
        CHECK(plan.copy.nextGeneratedServerItemIdFloor > plan.insertDealing->first);
    }
}

TEST_CASE("A rare item in the buyer's own Bazaar refuses a second copy", "[map][bazaar][map-runtime-bazaar]")
{
    auto seller = BzSeed("Rare Seller", 0, {}, { BzListed(12, kStackItem, 1, 20, 11) });
    auto buyer  = BzSeed("Rare Buyer", 1000, {}, { BzListed(13, kStackItem, 1, 30, 11) });
    seller.id   = 1;
    buyer.id    = 2;
    for (auto* core : { &seller, &buyer })
    {
        core->itemPackages[2].items[0].serverItemId = 20 + core->id;
    }
    auto       catalog = BzCatalog();
    auto&      item    = catalog.front();
    const auto request = BzTradeRequest(seller.id, 0, 20, 1, kStackItem);

    CHECK(PrepareBazaarPurchase(buyer, seller, request, item, catalog.back(), 0).pending);
    item.isRare = true;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, item, catalog.back(), 0).error == "buyer_inventory_full");
}

TEST_CASE("Another player's Bazaar package can be requested and nothing else", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Display", 0, { BzItem(0, kStackItem, 1) }, { BzListed(0, kStackItem, 3, 20, 12) }), BzSeed("Bazaar Browser", 0, { BzItem(0, kGearItem, 1) }));

    const auto selfRequest = BzPackageRequest(shop.sellerId, shop.sellerId, kCharacterItemPackageBazaar);
    REQUIRE(selfRequest);
    const auto own = shop.runtime.Sessions().ApplyItemPackageRequest(*selfRequest);
    REQUIRE(own.Succeeded());
    REQUIRE(own.clientSends.size() >= 3);

    // Only the server's own id for the Bazaar package (7) names it.
    const auto request = BzPackageRequest(shop.buyerId, shop.sellerId, kCharacterItemPackageBazaar);
    REQUIRE(request);
    const auto served = shop.runtime.Sessions().ApplyItemPackageRequest(*request);
    REQUIRE(served.Succeeded());
    CHECK(BzSamePayloads(served.clientSends, own.clientSends));

    const auto refused = [&](std::uint32_t requester, std::uint32_t actor, std::uint32_t package)
    {
        const auto request = BzPackageRequest(requester, actor, package);
        REQUIRE(request);
        const auto plan = shop.runtime.Sessions().ApplyItemPackageRequest(*request);
        return !plan.Succeeded() && plan.clientSends.empty();
    };
    // Another player's bag, currency and unknown packages are never served, and
    // neither is package 8, which is not the Bazaar in the server's numbering.
    CHECK(refused(shop.buyerId, shop.sellerId, 8));
    CHECK(refused(shop.buyerId, shop.sellerId, kCharacterItemPackageNormal));
    CHECK(refused(shop.buyerId, shop.sellerId, kCharacterItemPackageCurrencyCrystals));
    CHECK(refused(shop.buyerId, shop.sellerId, 99));
    // An actor that is not a player in this session registry.
    CHECK(refused(shop.buyerId, 0x0DEADBEE, kCharacterItemPackageBazaar));
    // Another zone.
    shop.runtime.Sessions().GetSession(shop.sellerId)->zoneId += 1;
    CHECK(refused(shop.buyerId, shop.sellerId, kCharacterItemPackageBazaar));
    shop.runtime.Sessions().GetSession(shop.sellerId)->zoneId -= 1;
    CHECK_FALSE(refused(shop.buyerId, shop.sellerId, kCharacterItemPackageBazaar));
    // Own bag requests are unchanged.
    const auto bagRequest = BzPackageRequest(shop.buyerId, shop.buyerId, kCharacterItemPackageNormal);
    REQUIRE(bagRequest);
    CHECK(shop.runtime.Sessions().ApplyItemPackageRequest(*bagRequest).Succeeded());
    shop.Finish();
}

TEST_CASE("Bazaar purchase settles once per dispatch against a listing created by Deal", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Vendor", 200, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Shopper", 1000, {}));

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 5, 20), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 5, 20)).applied);
               });
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));

    // The buyer reads the seller's package and finds the listing.
    const auto request = BzPackageRequest(shop.buyerId, shop.sellerId, kCharacterItemPackageBazaar);
    REQUIRE(request);
    const auto served = shop.runtime.Sessions().ApplyItemPackageRequest(*request);
    REQUIRE(served.Succeeded());
    CHECK(served.clientSends.size() >= 3);

    // Two identical saves in one dispatch settle once.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem), [&](const auto& handler)
               {
                   auto       purchase = BzTradeRequest(shop.sellerId, 0, 40, 2, kStackItem);
                   const auto quote    = handler(purchase);
                   REQUIRE(quote.pending);
                   CHECK_FALSE(quote.applied);
                   purchase.settle   = true;
                   const auto first  = handler(purchase);
                   const auto second = handler(purchase);
                   CAPTURE(first.error);
                   CHECK(first.applied);
                   CHECK(second.applied == first.applied);
               });
    CHECK(BzGil(shop.Buyer()) == 960);
    CHECK(BzGil(shop.Seller()) == 236);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 2);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 3);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    // A replayed start is a new dispatch: it buys again from live state.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 40, 2, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 920);
    CHECK(BzGil(shop.Seller()) == 272);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 4);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 1);

    // Asking for more than remains fails and moves nothing.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 40, 2, kStackItem);
                   CHECK_FALSE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK_FALSE(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 920);
    CHECK(BzGil(shop.Seller()) == 272);

    // The last item removes the listing.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 20, 1, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 20, 1, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 900);
    CHECK(BzGil(shop.Seller()) == 290);
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 5);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

TEST_CASE("Bazaar sale in a market ward taxes the seller at the low rate", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    ZoneRegistry wards;
    auto         ward = MakeZone(23001);
    ward.isWard       = true;
    REQUIRE(wards.AddZone(ward) == ZoneRegistryError::None);
    Shop shop(lua, BzSeed("Bazaar Warden", 0, { BzItem(0, kStackItem, 5) }), BzSeed("Bazaar Visitor", 1000, {}), std::move(wards));

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 5, 20), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 5, 20)).applied);
               });
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 40, 2, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 960);
    CHECK(BzGil(shop.Seller()) == 38);
    shop.Finish();
}

TEST_CASE("Bazaar purchase refuses a quote that no longer matches the listing", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Pricer", 0, { BzItem(0, kStackItem, 5) }), BzSeed("Bazaar Haggler", 1000, {}));

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 5, 20), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 5, 20)).applied);
               });
    // The seller withdraws and lists again at a new price.
    BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 5), [&](const auto& handler)
               {
                   REQUIRE(handler(BzUndealRequest(shop.sellerId, 0)).applied);
               });
    const auto slot = static_cast<std::uint16_t>(BzSlotWithQuantity(shop.Seller(), kCharacterItemPackageNormal, 5));
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(static_cast<std::uint8_t>(slot), 12, 5, 30), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, slot, 12, 5, 30)).applied);
               });

    // The buyer still holds the old quote.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem), [&](const auto& handler)
               {
                   auto       purchase = BzTradeRequest(shop.sellerId, 0, 40, 2, kStackItem);
                   const auto quote    = handler(purchase);
                   CHECK_FALSE(quote.pending);
                   CHECK(quote.error == "stale_quote");
                   purchase.settle = true;
                   CHECK_FALSE(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 1000);
    CHECK(BzGil(shop.Seller()) == 0);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 0);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);

    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 60, 2, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 60, 2, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 940);
    CHECK(BzGil(shop.Seller()) == 54);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

namespace
{

struct RetainerBazaarRows
{
    Shop&         shop;
    std::uint32_t id;
    std::uint32_t actor;

    explicit RetainerBazaarRows(Shop& value)
    : shop(value)
    , id(0)
    , actor(MakeNpcActorId(value.runtime.Sessions().GetSession(value.sellerId)->zoneId, kRetainerActorNumber))
    {
        auto next = bahamut::db::PreparedStmt("SELECT GREATEST(COALESCE(MAX(id),0),?)+1 AS id FROM retainers", shop.sellerId);
        REQUIRE(next);
        REQUIRE(next->Next());
        id = next->Get<std::uint32_t>("id");
        REQUIRE(id != shop.sellerId);
        REQUIRE(bahamut::db::PreparedStmt("INSERT INTO retainers (id,name,actor_class_id,place_name,level) VALUES (?,'Bazaar Retainer',3001101,1,1)", id));
        REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_retainers (character_id,retainer_id,rename_required) VALUES (?,?,0)", shop.sellerId, id));
        RetainerMeetingRetainerState summoned;
        summoned.retainerId             = id;
        summoned.ownerCharacterId       = shop.sellerId;
        summoned.actorId                = actor;
        summoned.actorClassId           = 3001101;
        summoned.actorClassPath         = "/Chara/Npc/Retainer/OrdinaryRetainer";
        summoned.customDisplayName      = "Bazaar Retainer";
        summoned.position               = shop.Seller().position;
        auto* session                   = shop.runtime.Sessions().GetSession(shop.sellerId);
        session->currentSpawnedRetainer = std::move(summoned);
        session->sentRetainerSpawn      = true;

        ItemChange add;
        add.kind                                     = ItemChangeKind::AddItem;
        add.packageId                                = kCharacterItemPackageNormal;
        add.slot                                     = 0;
        add.item                                     = BzItem(NextRuntimeServerItemId(shop.Seller()), kStackItem, 10);
        shop.Seller().nextGeneratedServerItemIdFloor = add.item.serverItemId + 1;
        shop.seller.TrackServerItemIdForCleanup(add.item.serverItemId);
        REQUIRE(SaveRetainerItemChanges(id, std::array{ add }).Succeeded());
    }

    ~RetainerBazaarRows()
    {
        const auto storage = LoadRetainerStorage(id);
        if (storage.Succeeded())
        {
            for (const auto& package : storage.storage->itemPackages)
            {
                for (const auto& item : package.items)
                {
                    shop.seller.TrackServerItemIdForCleanup(item.serverItemId);
                    static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM item_instance_dealing WHERE item_instance_id=?", item.serverItemId));
                }
            }
        }
        static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM retainer_inventory WHERE retainer_id=?", id));
        static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM chara_retainers WHERE retainer_id=?", id));
        static_cast<void>(bahamut::db::PreparedStmt("DELETE FROM retainers WHERE id=?", id));
    }

    CharacterCore Read() const
    {
        const auto loaded = LoadRetainerStorage(id);
        REQUIRE(loaded.Succeeded());
        CharacterCore core;
        core.id           = id;
        core.itemPackages = loaded.storage->itemPackages;
        return core;
    }
};

std::vector<std::uint8_t> RetainerSaleParams(std::uint32_t actor, std::int32_t mode, std::int32_t quantity, std::int32_t price, std::uint8_t slot = 0)
{
    std::vector<std::uint8_t> params;
    AppendLuaInt32(params, 21);
    AppendLuaItemRef(params, actor, 0x71, slot, kCharacterItemPackageNormal);
    AppendLuaInt32(params, mode);
    AppendLuaInt32(params, kGilId);
    AppendLuaInt32(params, 1);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, quantity);
    AppendLuaInt32(params, price);
    AppendLuaInt32(params, kStackItem);
    AppendLuaEnd(params);
    return params;
}

std::vector<std::uint8_t> RetainerWithdrawalParams(std::uint32_t actor, const CharacterInventoryItem& item, std::optional<std::uint64_t> identity, std::uint8_t package = kCharacterItemPackageBazaar, std::uint8_t slot = 0)
{
    REQUIRE(item.dealing);
    std::vector<std::uint8_t> params;
    // OrdinaryRetainer.eventTalkRetainerItemList returns the selected item,
    // mode, package, whole count and _getDealingAttached's third result.
    AppendLuaInt32(params, 22);
    AppendLuaItemRef(params, actor, 0x71, slot, package);
    AppendLuaInt32(params, item.dealing->bazaarMode);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, package + 1);
    AppendLuaInt32(params, 0);
    AppendLuaInt32(params, static_cast<std::int32_t>(item.quantity));
    AppendLuaInt32(params, static_cast<std::int32_t>(item.dealing->dealingAttached2));
    AppendLuaInt32(params, item.itemId);
    BzAppendIdentity(params, identity);
    AppendLuaEnd(params);
    return params;
}

void CheckRetainerBazaarReply(const MapRuntimeResult& result, std::uint8_t code, bool applied)
{
    const auto reply = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                    {
                                        return PayloadMatchesString(packet, 0x29, "eventReturnResult");
                                    });
    REQUIRE(reply != result.clientSends.end());
    REQUIRE(reply->payload.size() > 0x4F);
    CHECK(reply->payload[0x4D] == code);
    CHECK(reply->payload[0x4E] == (applied ? LUA_PARAM_TRUE : LUA_PARAM_FALSE));
    CHECK(reply->payload[0x4F] == LUA_PARAM_END);
}

} // namespace

TEST_CASE("Retainer item-list selections reach native Bazaar listing", "[map][bazaar][retainer][lua][sol2][database][map-runtime-bazaar]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime  lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, BzCatalog());
    Shop               shop(lua, BzSeed("Retainer Seller", 200, { BzItem(0, kStackItem, 3) }), BzSeed("Retainer Watcher", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         before   = shop.Seller();
    auto               sourceId = BzPack(retainer.Read(), kCharacterItemPackageNormal).items.front().serverItemId;

    const auto start = BuildEventStartPacket(shop.sellerId, retainer.actor, retainer.actor, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(start);
    const auto started = ProcessClientPacket(shop.runtime, *start);
    INFO(started.luaRuntimeStatus.message);
    REQUIRE(started.Succeeded());
    const auto answer = [&](const std::vector<std::uint8_t>& params)
    {
        const auto packet = BuildEventUpdatePacket(shop.sellerId, retainer.actor, 0x410, 0x510, 0, 3, params);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(shop.runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        return result;
    };
    answer(LuaNumberTail(2));
    answer(LuaNumberTail(0));

    // Invalid quantity, overflowing total, unsupported mode and another owner
    // all leave both inventories unchanged through the real resumed menu.
    for (const auto& params : { RetainerSaleParams(retainer.actor, 12, 11, 25), RetainerSaleParams(retainer.actor, 12, 4, 1000000000), RetainerSaleParams(retainer.actor, 20, 4, 25), RetainerSaleParams(shop.buyerId, 12, 4, 25) })
    {
        answer(params);
        CHECK(BzPack(retainer.Read(), kCharacterItemPackageBazaar).items.empty());
        CHECK(BzTotalOf(retainer.Read(), kCharacterItemPackageNormal, kStackItem) == 10U);
        BzExpectUnchanged(before, shop.Seller());
        answer(LuaNumberTail(0));
    }

    // A different instance in the displayed slot must be selected again after
    // the widget refreshes; an old view cannot list the replacement.
    ItemChange remove;
    remove.kind             = ItemChangeKind::RemoveItem;
    remove.packageId        = kCharacterItemPackageNormal;
    remove.item             = BzItem(sourceId, kStackItem, 10);
    remove.expectedQuantity = 10;
    auto replace            = remove;
    replace.kind            = ItemChangeKind::AddItem;
    replace.expectedQuantity.reset();
    replace.item.serverItemId                    = NextRuntimeServerItemId(shop.Seller());
    shop.Seller().nextGeneratedServerItemIdFloor = replace.item.serverItemId + 1;
    shop.seller.TrackServerItemIdForCleanup(replace.item.serverItemId);
    REQUIRE(SaveRetainerItemChanges(retainer.id, std::array{ remove, replace }).Succeeded());
    answer(RetainerSaleParams(retainer.actor, 12, 4, 25));
    CHECK(BzPack(retainer.Read(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(retainer.Read(), kCharacterItemPackageNormal, kStackItem) == 10U);
    answer(LuaNumberTail(0));
    sourceId = replace.item.serverItemId;

    SECTION("a pending retainer transfer refuses a valid listing")
    {
        auto*      session               = shop.runtime.Sessions().GetSession(shop.sellerId);
        const auto transaction           = std::make_shared<RetainerTransferTransaction>();
        session->pendingRetainerTransfer = transaction;
        const auto refused               = answer(RetainerSaleParams(retainer.actor, 12, 4, 25));
        const auto reply                 = std::find_if(refused.clientSends.begin(), refused.clientSends.end(), [](const auto& packet)
                                                        {
                                            return PayloadMatchesString(packet, 0x29, "eventReturnResult");
                                                        });
        REQUIRE(reply != refused.clientSends.end());
        // Params follow the function name: 21, false, end.
        REQUIRE(reply->payload.size() > 0x4F);
        CHECK(reply->payload[0x4D] == 21);
        CHECK(reply->payload[0x4E] == bahamut::protocol::game::support::LUA_PARAM_FALSE);
        CHECK(reply->payload[0x4F] == bahamut::protocol::game::support::LUA_PARAM_END);
        CHECK(BzPack(retainer.Read(), kCharacterItemPackageBazaar).items.empty());
        CHECK(BzTotalOf(retainer.Read(), kCharacterItemPackageNormal, kStackItem) == 10U);
        CHECK(session->pendingRetainerTransfer == transaction);
        BzExpectUnchanged(before, shop.Seller());
        session->pendingRetainerTransfer.reset();
        answer(LuaNumberTail(0));
    }

    const auto listed      = answer(RetainerSaleParams(retainer.actor, 12, 4, 25));
    auto       publication = listed.clientSends;
    const auto pending     = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    publication.insert(publication.end(), pending.begin(), pending.end());
    const auto saved = retainer.Read();
    CHECK(BzTotalOf(saved, kCharacterItemPackageNormal, kStackItem) == 6U);
    REQUIRE(BzPack(saved, kCharacterItemPackageBazaar).items.size() == std::size_t{ 1 });
    const auto listing = BzPack(saved, kCharacterItemPackageBazaar).items.front();
    CHECK(listing.quantity == 4U);
    CHECK(listing.serverItemId != sourceId);
    REQUIRE(listing.dealing);
    CHECK(listing.dealing->bazaarMode == std::uint8_t{ 12 });
    CHECK(listing.dealing->dealingAttached2 == 25U);
    BzExpectUnchanged(before, shop.Seller());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    std::vector<bahamut::protocol::SubPacket> expected;
    auto                                      previous                     = saved;
    FindCharacterItemPackage(previous, kCharacterItemPackageNormal)->items = { BzItem(sourceId, kStackItem, 10) };
    FindCharacterItemPackage(previous, kCharacterItemPackageBazaar)->items.clear();
    REQUIRE(BuildBazaarInventoryPublication(retainer.actor, saved, previous, expected, true));
    for (const auto& packet : expected)
    {
        CHECK(std::any_of(publication.begin(), publication.end(), [&](const auto& sent)
                          {
                              return sent.payload == packet.payload;
                          }));
    }
    CHECK(shop.runtime.DrainPendingSessionSends(shop.buyerId).empty());
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(100));
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(0));
}

TEST_CASE("Retainer Bazaar withdraws and relists at a new price", "[map][bazaar][retainer][lua][sol2][database][map-runtime-bazaar]")
{
    const auto            mode     = GENERATE(11, 12, 13);
    const auto            quantity = mode == 11 ? 1U : 4U;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime  lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, BzCatalog());
    Shop               shop(lua, BzSeed("Retainer Withdrawal", 200, {}), BzSeed("Retainer Observer", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         playerBefore = shop.Seller();
    const auto         start        = BuildEventStartPacket(shop.sellerId, retainer.actor, retainer.actor, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(shop.runtime, *start).Succeeded());
    const auto answer = [&](const std::vector<std::uint8_t>& params)
    {
        const auto packet = BuildEventUpdatePacket(shop.sellerId, retainer.actor, 0x410, 0x510, 0, 3, params);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(shop.runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        return result;
    };
    answer(LuaNumberTail(2));
    answer(LuaNumberTail(0));
    CheckRetainerBazaarReply(answer(RetainerSaleParams(retainer.actor, mode, quantity, 25)), 21, true);
    answer(LuaNumberTail(0));
    const auto listed = retainer.Read();
    const auto item   = BzPack(listed, kCharacterItemPackageBazaar).items.front();
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));

    const auto withdrawn = answer(RetainerWithdrawalParams(retainer.actor, item, item.serverItemId));
    CheckRetainerBazaarReply(withdrawn, 22, true);
    auto       publication = withdrawn.clientSends;
    const auto pending     = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    publication.insert(publication.end(), pending.begin(), pending.end());
    const auto restored = retainer.Read();
    CHECK(BzPack(restored, kCharacterItemPackageBazaar).items.empty());
    const auto& normal = BzPack(restored, kCharacterItemPackageNormal).items;
    REQUIRE(normal.size() == 2);
    CHECK(normal.back().serverItemId == item.serverItemId);
    CHECK(normal.back().quantity == quantity);
    CHECK_FALSE(normal.back().dealing);
    CHECK(BzTotalOf(restored, kCharacterItemPackageNormal, kStackItem) == 10);
    std::vector<bahamut::protocol::SubPacket> expected;
    REQUIRE(BuildBazaarInventoryPublication(retainer.actor, restored, listed, expected, true));
    for (const auto& packet : expected)
    {
        CHECK(std::any_of(publication.begin(), publication.end(), [&](const auto& sent)
                          {
                              return sent.payload == packet.payload;
                          }));
    }
    answer(LuaNumberTail(0));
    // Repricing uses the bound listing editor after withdrawal.
    CheckRetainerBazaarReply(answer(RetainerSaleParams(retainer.actor, mode, quantity, 39, 1)), 21, true);
    const auto  repriced = retainer.Read();
    const auto& listings = BzPack(repriced, kCharacterItemPackageBazaar).items;
    REQUIRE(listings.size() == 1);
    CHECK(listings.front().serverItemId == item.serverItemId);
    CHECK(listings.front().quantity == quantity);
    REQUIRE(listings.front().dealing);
    CHECK(listings.front().dealing->bazaarMode == mode);
    CHECK(listings.front().dealing->dealingAttached2 == 39);
    answer(LuaNumberTail(0));
    CheckRetainerBazaarReply(answer(RetainerWithdrawalParams(retainer.actor, item, item.serverItemId)), 22, false);
    BzExpectUnchanged(repriced, retainer.Read());
    BzExpectUnchanged(playerBefore, shop.Seller());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    CHECK(shop.runtime.DrainPendingSessionSends(shop.buyerId).empty());
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(100));
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(0));
}

TEST_CASE("Retainer Bazaar withdrawal refuses stale or unavailable selections", "[map][bazaar][retainer][lua][sol2][database][map-runtime-bazaar]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime  lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, BzCatalog());
    Shop               shop(lua, BzSeed("Retainer Refusals", 200, {}), BzSeed("Retainer Observer", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         playerBefore = shop.Seller();
    const auto         initial      = retainer.Read();
    auto               plan         = PlanBazaarDeal(initial, 0, 12, 4, 25, { kStackItem, 99, false, false, true });
    REQUIRE(plan.Succeeded());
    plan.before = initial;
    InventorySaveResult resultCode;
    REQUIRE(SaveRetainerBazaarListing(shop.sellerId, plan, resultCode).Succeeded());
    shop.Seller().nextGeneratedServerItemIdFloor = std::max(shop.Seller().nextGeneratedServerItemIdFloor, plan.copy.nextGeneratedServerItemIdFloor);
    const auto item                              = BzPack(retainer.Read(), kCharacterItemPackageBazaar).items.front();
    const auto start                             = BuildEventStartPacket(shop.sellerId, retainer.actor, retainer.actor, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(shop.runtime, *start).Succeeded());
    const auto answer = [&](const std::vector<std::uint8_t>& params)
    {
        const auto packet = BuildEventUpdatePacket(shop.sellerId, retainer.actor, 0x410, 0x510, 0, 3, params);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(shop.runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        return result;
    };
    answer(LuaNumberTail(2));
    answer(LuaNumberTail(0));
    auto params = RetainerWithdrawalParams(retainer.actor, item, item.serverItemId);
    SECTION("another actor cannot supply the item")
    {
        params = RetainerWithdrawalParams(shop.buyerId, item, item.serverItemId);
    }
    SECTION("only the Bazaar package can be withdrawn")
    {
        params = RetainerWithdrawalParams(retainer.actor, item, item.serverItemId, kCharacterItemPackageNormal);
    }
    SECTION("a missing instance identity fails closed")
    {
        params = RetainerWithdrawalParams(retainer.actor, item, std::nullopt);
    }
    SECTION("a reused slot cannot withdraw another instance")
    {
        params = RetainerWithdrawalParams(retainer.actor, item, BzPack(initial, kCharacterItemPackageNormal).items.front().serverItemId);
    }
    SECTION("a changed price invalidates the selection")
    {
        auto stale                      = item;
        stale.dealing->dealingAttached2 = 24;
        params                          = RetainerWithdrawalParams(retainer.actor, stale, item.serverItemId);
    }
    SECTION("a pending transfer holds the listing")
    {
        shop.runtime.Sessions().GetSession(shop.sellerId)->pendingRetainerTransfer = std::make_shared<RetainerTransferTransaction>();
    }
    SECTION("the caller must still own the retainer")
    {
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_retainers WHERE character_id=? AND retainer_id=?", shop.sellerId, retainer.id));
    }
    SECTION("a full retainer package cannot receive the listing")
    {
        std::vector<ItemChange> fill;
        const auto              capacity = GetRetainerItemPackageCapacity(kCharacterItemPackageNormal);
        REQUIRE(capacity);
        for (std::uint16_t slot = 1; slot < *capacity; ++slot)
        {
            ItemChange add;
            add.kind                                     = ItemChangeKind::AddItem;
            add.packageId                                = kCharacterItemPackageNormal;
            add.slot                                     = slot;
            add.item                                     = BzItem(NextRuntimeServerItemId(shop.Seller()), kStackItem, 1);
            shop.Seller().nextGeneratedServerItemIdFloor = add.item.serverItemId + 1;
            shop.seller.TrackServerItemIdForCleanup(add.item.serverItemId);
            fill.push_back(add);
        }
        REQUIRE(SaveRetainerItemChanges(retainer.id, fill).Succeeded());
    }
    const auto before = retainer.Read();
    CheckRetainerBazaarReply(answer(params), 22, false);
    BzExpectUnchanged(before, retainer.Read());
    BzExpectUnchanged(playerBefore, shop.Seller());
    auto* session = shop.runtime.Sessions().GetSession(shop.sellerId);
    session->pendingRetainerTransfer.reset();
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(100));
    answer(LuaNumberTail(0));
    answer(LuaNumberTail(0));
}

TEST_CASE("Real Bazaar commands list then inspect then buy then withdraw end to end", "[map][bazaar][lua][database][map-runtime-bazaar]")
{
    namespace lua_tests = bahamut::test::map_lua_runtime;
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    const std::array<StaticActorEntry, 4> commands{ { { kStaticActorIdBase | kDealCommand, "BazaarDealCommand", StaticActorKind::Command },
                                                      { kStaticActorIdBase | kCheckCommand, "BazaarCheckCommand", StaticActorKind::Command },
                                                      { kStaticActorIdBase | kUndealCommand, "BazaarUndealCommand", StaticActorKind::Command },
                                                      { kStaticActorIdBase | kTradeCommand, "BazaarTradeCommand", StaticActorKind::Command } } };
    const auto                            built = BuildStaticActors(commands);
    REQUIRE(built.Succeeded());
    LuaHostMapRuntime lua(host, BuildMapLuaStaticActorEntries(built.actors), std::vector<MapLuaStaticActorEntry>{}, BzCatalog());
    Shop              shop(lua, BzSeed("Bazaar Merchant", 200, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Customer", 1000, {}));
    const auto        endsEvent = [](const MapRuntimeResult& result)
    {
        return ContainsOpcode(result, bahamut::protocol::MapServerOpcode::EndEvent);
    };

    // Deal
    const auto dealt = shop.Start(shop.sellerId, kDealCommand, shop.DealParams(0, 12, 5, 20));
    REQUIRE(dealt.Succeeded());
    CHECK(endsEvent(dealt));
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, kStackItem) == 5);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(shop.sellerId), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);

    // A refused Deal still ends the event and changes nothing.
    const auto refused = shop.Start(shop.sellerId, kDealCommand, shop.DealParams(0, 12, 9, 20));
    REQUIRE(refused.Succeeded());
    CHECK(endsEvent(refused));
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);

    // A Deal start that carries another item's id (a replay over a compacted bag)
    // is refused by the real decoder path as well.
    const auto replayed = shop.Start(shop.sellerId, kDealCommand, BzDealParams(shop.sellerId, 0, 12, 1, 20, 0, 0xBAD));
    REQUIRE(replayed.Succeeded());
    CHECK(endsEvent(replayed));
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, kStackItem) == 5);

    // Check: yourself opens setup, another player in the zone opens the list,
    // anything else just ends.
    const auto own = shop.Start(shop.sellerId, kCheckCommand, BzCheckParams(shop.sellerId));
    REQUIRE(own.Succeeded());
    CHECK(lua_tests::ContainsRunEventFunction(own, "processSetupBazaar"));
    CHECK_FALSE(lua_tests::ContainsRunEventFunction(own, "processChackBazaar"));
    // [CL] Check is a blocking event: the client's reply resumes the script,
    // which finishes it with EndEvent.
    CHECK_FALSE(endsEvent(own));
    const auto ownReply = BuildEventUpdatePacket(shop.sellerId, shop.sellerId, 0, 0, 0, 2, { 0x0F });
    REQUIRE(ownReply);
    const auto ownResumed = ProcessClientPacket(shop.runtime, *ownReply);
    REQUIRE(ownResumed.Succeeded());
    CHECK(endsEvent(ownResumed));
    const auto other = shop.Start(shop.buyerId, kCheckCommand, BzCheckParams(shop.sellerId));
    REQUIRE(other.Succeeded());
    CHECK(lua_tests::ContainsRunEventFunction(other, "processChackBazaar"));
    CHECK_FALSE(lua_tests::ContainsRunEventFunction(other, "processSetupBazaar"));
    const auto otherReply = BuildEventUpdatePacket(shop.buyerId, shop.buyerId, 0, 0, 0, 2, { 0x0F });
    REQUIRE(otherReply);
    const auto otherResumed = ProcessClientPacket(shop.runtime, *otherReply);
    REQUIRE(otherResumed.Succeeded());
    CHECK(endsEvent(otherResumed));
    const auto stranger = shop.Start(shop.buyerId, kCheckCommand, BzCheckParams(0x0DEADBEE));
    REQUIRE(stranger.Succeeded());
    CHECK_FALSE(lua_tests::ContainsRunEventFunction(stranger, "processChackBazaar"));
    CHECK_FALSE(lua_tests::ContainsRunEventFunction(stranger, "processSetupBazaar"));
    CHECK(endsEvent(stranger));

    // A stale price (the listing is 20 each, two cost 40) moves nothing.
    const auto stale = shop.Start(shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 41, 2, kStackItem));
    REQUIRE(stale.Succeeded());
    CHECK(endsEvent(stale));
    CHECK(BzGil(shop.Buyer()) == 1000);
    CHECK(BzGil(shop.Seller()) == 200);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 0);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);

    // Buy through the real script: it saves and settles.
    const auto bought = shop.Start(shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem));
    REQUIRE(bought.Succeeded());
    CHECK(endsEvent(bought));
    CHECK(BzGil(shop.Buyer()) == 960);
    CHECK(BzGil(shop.Seller()) == 236);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 2);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 3);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    // The same start again is a new purchase, never a replay of the first.
    const auto again = shop.Start(shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem));
    REQUIRE(again.Succeeded());
    CHECK(BzGil(shop.Buyer()) == 920);
    CHECK(BzGil(shop.Seller()) == 272);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 1);

    // Undeal returns the rest.
    const auto withdrawn = shop.Start(shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 1));
    REQUIRE(withdrawn.Succeeded());
    CHECK(endsEvent(withdrawn));
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, kStackItem) == 6);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    // With the listing gone, replaying the last purchase's start buys nothing.
    const auto gone = shop.Start(shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 40, 2, kStackItem));
    REQUIRE(gone.Succeeded());
    CHECK(endsEvent(gone));
    CHECK(BzGil(shop.Buyer()) == 920);
    CHECK(BzGil(shop.Seller()) == 272);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 4);
    shop.Finish();
}

TEST_CASE("Bazaar lot listings price the whole count and sell only whole", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Lotter", 0, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Bidder", 1000, {}));

    // [CL] Mode 13: operand R is the price of all four items, not a unit price.
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 13, 4, 90), [&](const auto& handler)
               {
                   const auto dealt = handler(BzDealRequest(shop.sellerId, 0, 13, 4, 90));
                   CAPTURE(dealt.error);
                   REQUIRE(dealt.applied);
               });
    REQUIRE(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.size() == 1);
    const auto& listing = BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.front();
    CHECK(listing.quantity == 4);
    REQUIRE(listing.dealing);
    CHECK(listing.dealing->bazaarMode == 13);
    CHECK(listing.dealing->dealingTag == 0xc9);
    CHECK(listing.dealing->dealingMode == 2);
    CHECK(listing.dealing->dealingAttached1 == 0);
    CHECK(listing.dealing->dealingAttached2 == 90);
    CHECK(listing.dealing->dealingAttached3 == 0);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    // A partial take is refused whichever way the total is computed.
    const std::array<std::pair<std::uint32_t, std::uint32_t>, 3> partial{ { { 2U, 45U }, { 2U, 90U }, { 1U, 90U } } };
    for (const auto& take : partial)
    {
        const auto quantity = take.first;
        const auto total    = take.second;
        CAPTURE(quantity);
        CAPTURE(total);
        BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, total, quantity, kStackItem), [&](const auto& handler)
                   {
                       auto       purchase = BzTradeRequest(shop.sellerId, 0, total, quantity, kStackItem);
                       const auto quote    = handler(purchase);
                       CHECK_FALSE(quote.pending);
                       purchase.settle = true;
                       CHECK_FALSE(handler(purchase).applied);
                   });
    }
    // The whole count at a unit-price total is stale.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 360, 4, kStackItem), [&](const auto& handler)
               {
                   const auto quote = handler(BzTradeRequest(shop.sellerId, 0, 360, 4, kStackItem));
                   CHECK_FALSE(quote.pending);
                   CHECK(quote.error == "stale_quote");
               });
    CHECK(BzGil(shop.Buyer()) == 1000);
    CHECK(BzGil(shop.Seller()) == 0);

    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 90, 4, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 90, 4, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   CHECK(handler(purchase).applied);
                   CHECK(handler(purchase).applied);
               });
    CHECK(BzGil(shop.Buyer()) == 910);
    CHECK(BzGil(shop.Seller()) == 81);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 4);
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

TEST_CASE("Bazaar publication is a mode 0 update that removes vacated slots", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Publisher", 0, { BzItem(0, kStackItem, 3), BzItem(0, kGearItem, 1), BzItem(0, kStackItem, 7) }), BzSeed("Bazaar Audience", 0, {}));
    using bahamut::protocol::MapServerOpcode;
    const auto id = shop.sellerId;

    // A whole item leaves the three-slot bag and fills the Bazaar.
    BzDispatch(lua, shop, id, kDealCommand, shop.DealParams(1, 11, 1, 900), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(id, 1, 11, 1, 900)).applied);
               });
    const auto                                sends = shop.runtime.DrainPendingSessionSends(id);
    std::vector<bahamut::protocol::SubPacket> own;
    for (const auto& packet : sends)
    {
        if (!HasOpcode(packet, MapServerOpcode::SetActorProperty))
        {
            own.push_back(packet);
        }
    }
    REQUIRE(own.size() >= 8);
    // [CL] Update start in mode 0; mode 2 would restage a package and drop rows.
    const auto start   = bahamut::protocol::map::BuildInventoryBeginChangePacket(id);
    const auto restage = bahamut::protocol::map::BuildInventoryBeginChangePacket(id, true);
    REQUIRE(start);
    REQUIRE(restage);
    CHECK(HasOpcode(own.front(), MapServerOpcode::InventoryBeginChange));
    CHECK(own.front().payload == start->payload);
    CHECK(own.front().payload != restage->payload);
    CHECK(HasOpcode(own.back(), MapServerOpcode::InventoryEndChange));

    const auto normalBegin = bahamut::protocol::map::BuildInventorySetBeginPacket(id, *GetCharacterItemPackageCapacity(kCharacterItemPackageNormal), kCharacterItemPackageNormal);
    const auto bazaarBegin = bahamut::protocol::map::BuildInventorySetBeginPacket(id, *GetCharacterItemPackageCapacity(kCharacterItemPackageBazaar), kCharacterItemPackageBazaar);
    const auto removal     = bahamut::protocol::map::BuildInventoryRemoveX01Packet(id, 2);
    REQUIRE(normalBegin);
    REQUIRE(bazaarBegin);
    REQUIRE(removal);
    const auto indexOf = [&](const bahamut::protocol::SubPacket& wanted)
    {
        const auto found = std::find_if(own.begin(), own.end(), [&](const auto& packet)
                                        {
                                            return packet.payload == wanted.payload;
                                        });
        return static_cast<std::ptrdiff_t>(found - own.begin());
    };
    const auto size = static_cast<std::ptrdiff_t>(own.size());
    REQUIRE(indexOf(*normalBegin) < size);
    REQUIRE(indexOf(*bazaarBegin) < size);
    REQUIRE(indexOf(*removal) < size);
    // The vacated tail slot (index 2, inside the capacity) is removed within the Normal package's run.
    CHECK(indexOf(*normalBegin) < indexOf(*removal));
    CHECK(indexOf(*removal) < indexOf(*bazaarBegin));
    // Only the changed packages are staged, as full records: Normal and Bazaar, not currency.
    CHECK(CountOpcode(own, MapServerOpcode::InventorySetBegin) == 2);
    CHECK(CountOpcode(own, MapServerOpcode::InventorySetEnd) == 2);
    CHECK(CountOpcode(own, MapServerOpcode::InventoryRemoveX01) == 1);
    CHECK(CountOpcode(own, MapServerOpcode::LinkedItemListX01) == 0);
    shop.Finish();
}

TEST_CASE("Bazaar sign follows the first listing and the last one leaving", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Signer", 0, { BzItem(0, kStackItem, 10) }), BzSeed("Bazaar Passerby", 1000, {}));
    using bahamut::protocol::MapServerOpcode;
    const auto signPacket = [&](bool on)
    {
        const std::array<bahamut::protocol::map::SetActorPropertyValue, 1> values = {
            bahamut::protocol::map::MakeSetActorPropertyByte(bahamut::hash::MurmurHash2("charaWork.eventTemp.bazaarRetail"), on ? 1 : 0),
        };
        auto packet = bahamut::protocol::map::BuildSetActorPropertyValuesPacket(shop.sellerId, "charaWork/bazaar", values);
        REQUIRE(packet);
        return *packet;
    };
    // How many sign packets with this value a session had pending (drains it).
    const auto signs = [&](std::uint32_t session, bool on)
    {
        const auto sends    = shop.runtime.DrainPendingSessionSends(session);
        const auto expected = signPacket(on);
        return static_cast<int>(std::count_if(sends.begin(), sends.end(), [&](const auto& packet)
                                              {
                                                  return HasOpcode(packet, MapServerOpcode::SetActorProperty) && packet.payload == expected.payload;
                                              }));
    };

    // First listing: the seller and a player in the zone both get the sign.
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 4, 25), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 4, 25)).applied);
               });
    CHECK(signs(shop.sellerId, true) == 1);
    CHECK(signs(shop.buyerId, true) == 1);

    // A second listing does not repeat it.
    const auto slot = static_cast<std::uint16_t>(BzSlotWithQuantity(shop.Seller(), kCharacterItemPackageNormal, 6));
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(static_cast<std::uint8_t>(slot), 12, 2, 25), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, slot, 12, 2, 25)).applied);
               });
    CHECK(signs(shop.sellerId, true) == 0);
    CHECK(signs(shop.buyerId, true) == 0);

    // Selling one listing leaves the other, so the sign stays.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 100, 4, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 100, 4, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   REQUIRE(handler(purchase).applied);
               });
    CHECK(signs(shop.sellerId, false) == 0);
    CHECK(signs(shop.buyerId, false) == 0);

    // Selling the last listing clears it for the seller and the zone.
    BzDispatch(lua, shop, shop.buyerId, kTradeCommand, BzTradeParams(shop.sellerId, 0, 50, 2, kStackItem), [&](const auto& handler)
               {
                   auto purchase = BzTradeRequest(shop.sellerId, 0, 50, 2, kStackItem);
                   REQUIRE(handler(purchase).pending);
                   purchase.settle = true;
                   REQUIRE(handler(purchase).applied);
               });
    CHECK(signs(shop.sellerId, false) == 1);
    CHECK(signs(shop.buyerId, false) == 1);

    // Withdrawing the only listing clears it too.
    const auto again = static_cast<std::uint16_t>(BzSlotWithQuantity(shop.Seller(), kCharacterItemPackageNormal, 4));
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(static_cast<std::uint8_t>(again), 11, 1, 5), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, again, 11, 1, 5)).applied);
               });
    CHECK(signs(shop.sellerId, true) == 1);
    BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 11, 1), [&](const auto& handler)
               {
                   REQUIRE(handler(BzUndealRequest(shop.sellerId, 0)).applied);
               });
    CHECK(signs(shop.sellerId, false) == 1);
    CHECK(signs(shop.buyerId, false) == 1);
    shop.Finish();
}

TEST_CASE("Bazaar Deal and Undeal act only on the item instance the client displayed", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop        shop(lua, BzSeed("Bazaar Binder", 0, { BzItem(0, kStackItem, 3), BzItem(0, kStackItem, 7) }), BzSeed("Bazaar Observer", 0, {}));
    const auto  displayed = shop.DisplayedId(kCharacterItemPackageNormal, 0);
    const auto  second    = shop.DisplayedId(kCharacterItemPackageNormal, 1);
    const auto& seller    = shop.Seller();
    REQUIRE(displayed != second);

    const auto deal = [&](std::uint8_t slot, std::optional<std::uint64_t> identity, std::int32_t quantity)
    {
        MapLuaBazaarPurchasePreparation outcome;
        BzDispatch(lua, shop, shop.sellerId, kDealCommand, BzDealParams(shop.sellerId, slot, 12, quantity, 10, 0, identity), [&](const auto& handler)
                   {
                       outcome = handler(BzDealRequest(shop.sellerId, slot, 12, static_cast<std::uint32_t>(quantity), 10));
                   });
        return outcome;
    };

    SECTION("a start without the trailer or with a zero id is refused")
    {
        const auto before = seller;
        CHECK(deal(0, std::nullopt, 3).error == "invalid_input");
        CHECK(deal(0, std::uint64_t{ 0 }, 3).error == "invalid_input");
        BzExpectUnchanged(before, seller);
        BzExpectSaved(seller, shop.sellerId);
    }
    SECTION("a replay after the bag compacted does not list the item that moved in")
    {
        // The client displayed slot 0 (the stack of three) and the first start lists it.
        const auto first = deal(0, displayed, 3);
        CAPTURE(first.error);
        REQUIRE(first.applied);
        REQUIRE(BzPack(seller, kCharacterItemPackageNormal).items.size() == 1);
        CHECK(shop.DisplayedId(kCharacterItemPackageNormal, 0) == second);
        const auto before = seller;

        // The identical start now finds the other stack at slot 0.
        const auto replay = deal(0, displayed, 3);
        CHECK_FALSE(replay.applied);
        CHECK(replay.error == "invalid_item");
        BzExpectUnchanged(before, seller);
        BzExpectSaved(seller, shop.sellerId);
        CHECK(BzTotalOf(seller, kCharacterItemPackageNormal, kStackItem) == 7);

        // The same slot with the id it now holds is accepted.
        const auto matching = deal(0, second, 4);
        CAPTURE(matching.error);
        CHECK(matching.applied);
        CHECK(BzTotalOf(seller, kCharacterItemPackageBazaar, kStackItem) == 7);
        BzExpectSaved(seller, shop.sellerId);
    }
    SECTION("an id that names no item at the slot is refused")
    {
        const auto before = seller;
        CHECK(deal(0, second, 3).error == "invalid_item");
        CHECK(deal(1, displayed, 3).error == "invalid_item");
        BzExpectUnchanged(before, seller);
    }
    SECTION("Undeal needs the displayed listing")
    {
        REQUIRE(deal(0, displayed, 3).applied);
        REQUIRE(deal(0, second, 7).applied);
        REQUIRE(BzPack(seller, kCharacterItemPackageBazaar).items.size() == 2);
        const auto listedFirst  = shop.DisplayedId(kCharacterItemPackageBazaar, 0);
        const auto listedSecond = shop.DisplayedId(kCharacterItemPackageBazaar, 1);
        const auto undeal       = [&](std::uint8_t slot, std::optional<std::uint64_t> identity)
        {
            MapLuaBazaarPurchasePreparation outcome;
            BzDispatch(lua, shop, shop.sellerId, kUndealCommand, BzUndealParams(shop.sellerId, slot, 12, 1, identity), [&](const auto& handler)
                       {
                           outcome = handler(BzUndealRequest(shop.sellerId, slot));
                       });
            return outcome;
        };
        const auto before = seller;
        CHECK(undeal(0, std::nullopt).error == "invalid_input");
        CHECK(undeal(0, std::uint64_t{ 0 }).error == "invalid_input");
        CHECK(undeal(0, listedSecond).error == "invalid_item");
        BzExpectUnchanged(before, seller);

        REQUIRE(undeal(0, listedFirst).applied);
        // The second listing moved to slot 0; the first start's id no longer fits it.
        CHECK(shop.DisplayedId(kCharacterItemPackageBazaar, 0) == listedSecond);
        const auto stale = undeal(0, listedFirst);
        CHECK_FALSE(stale.applied);
        CHECK(stale.error == "invalid_item");
        CHECK(BzPack(seller, kCharacterItemPackageBazaar).items.size() == 1);
        BzExpectSaved(seller, shop.sellerId);
    }
    shop.Finish();
}

namespace
{

// Forwards to the production database; when armed, the next COMMIT is applied
// and its reply is reported lost, so the writer cannot tell save from rollback.
class BzLostAckDatabase final : public bahamut::db::Database
{
public:
    explicit BzLostAckDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    bool armed                = false;
    bool failDealing          = false;
    bool failedDealing        = false;
    bool failRetainerAttach   = false;
    bool failedRetainerAttach = false;

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (failDealing && sql.starts_with("INSERT INTO item_instance_dealing"))
        {
            failedDealing = true;
            return nullptr;
        }
        if (failRetainerAttach && sql.starts_with("INSERT INTO retainer_inventory"))
        {
            failedRetainerAttach = true;
            return nullptr;
        }
        auto actual = production_.Execute(sql, params);
        if (sql == "COMMIT" && armed && actual)
        {
            armed = false;
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return actual;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database& production_;
};

} // namespace

TEST_CASE("Retainer Bazaar saves fence ownership and inventory", "[map][bazaar][retainer][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop               shop(lua, BzSeed("Retainer Persistence", 200, {}), BzSeed("Retainer Observer", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         playerBefore = shop.Seller();
    const auto         before       = retainer.Read();
    const auto         sourceId     = BzPack(before, kCharacterItemPackageNormal).items.front().serverItemId;
    auto               plan         = PlanBazaarDeal(before, 0, 12, 4, 25, { kStackItem, 99, false, false, true });
    REQUIRE(plan.Succeeded());
    plan.before                    = before;
    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    CharacterSaveResult saved;
    bool                persisted   = false;
    bool                whole       = false;
    std::uint32_t       normalCount = 10;

    SECTION("the retainer must still belong to the caller")
    {
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_retainers WHERE character_id=? AND retainer_id=?", shop.sellerId, retainer.id));
        saved = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("a changed inventory refuses the pending listing")
    {
        ItemChange change;
        change.kind             = ItemChangeKind::UpdateItemQuantity;
        change.packageId        = kCharacterItemPackageNormal;
        change.item             = BzItem(sourceId, kStackItem, 9);
        change.expectedQuantity = 10;
        REQUIRE(SaveRetainerItemChanges(retainer.id, std::array{ change }).Succeeded());
        normalCount = 9;
        saved       = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("a dealing write failure rolls back the inventory move")
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.failDealing = true;
        saved               = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK(backend.failedDealing);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("a lost save reply leaves the saved listing readable")
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed = true;
        saved         = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::Unknown);
        persisted   = true;
        normalCount = 6;
    }
    SECTION("a whole lot keeps its instance and total price")
    {
        plan = PlanBazaarDeal(before, 0, 13, 10, 25, { kStackItem, 99, false, false, true });
        REQUIRE(plan.Succeeded());
        plan.before = before;
        saved       = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::Saved);
        persisted   = true;
        whole       = true;
        normalCount = 0;
    }
    const auto savedRetainer = retainer.Read();
    CHECK(BzTotalOf(savedRetainer, kCharacterItemPackageNormal, kStackItem) == normalCount);
    const auto& listings = BzPack(savedRetainer, kCharacterItemPackageBazaar).items;
    REQUIRE(listings.size() == static_cast<std::size_t>(persisted ? 1 : 0));
    if (persisted)
    {
        CHECK(listings.front().quantity == static_cast<std::uint32_t>(whole ? 10 : 4));
        CHECK((listings.front().serverItemId == sourceId) == whole);
        REQUIRE(listings.front().dealing);
        CHECK(listings.front().dealing->dealingAttached2 == 25U);
        CHECK(listings.front().dealing->bazaarMode == static_cast<std::uint8_t>(whole ? 13 : 12));
        // The original before state cannot list the same quantity a second time.
        const auto repeated = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(repeated.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    BzExpectUnchanged(playerBefore, shop.Seller());
    BzExpectSaved(shop.Seller(), shop.sellerId);
}

TEST_CASE("Retainer Bazaar withdrawals save atomically", "[map][bazaar][retainer][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop               shop(lua, BzSeed("Retainer Atomicity", 200, {}), BzSeed("Retainer Observer", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         initial = retainer.Read();
    auto               listing = PlanBazaarDeal(initial, 0, 12, 4, 25, { kStackItem, 99, false, false, true });
    REQUIRE(listing.Succeeded());
    listing.before = initial;
    InventorySaveResult resultCode;
    REQUIRE(SaveRetainerBazaarListing(shop.sellerId, listing, resultCode).Succeeded());
    const auto before = retainer.Read();
    const auto item   = BzPack(before, kCharacterItemPackageBazaar).items.front();
    auto       plan   = PlanBazaarUndeal(before, 0, { kStackItem, 99, false, false, true });
    REQUIRE(plan.Succeeded());
    plan.before = before;
    CharacterSaveResult saved;
    bool                savedMove     = false;
    std::uint32_t       expectedPrice = 25;
    SECTION("a confirmed move preserves the listed instance")
    {
        saved = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::Saved);
        savedMove = true;
    }
    SECTION("a failed destination write restores the listing and source")
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.failRetainerAttach = true;
        saved                      = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK(backend.failedRetainerAttach);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("a lost save reply leaves one withdrawn item in storage")
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed = true;
        saved         = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::Unknown);
        savedMove = true;
    }
    SECTION("the retainer must still belong to the caller")
    {
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_retainers WHERE character_id=? AND retainer_id=?", shop.sellerId, retainer.id));
        saved = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("a changed dealing row refuses the pending move")
    {
        REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instance_dealing SET dealing_attached2=26 WHERE item_instance_id=?", item.serverItemId));
        expectedPrice = 26;
        saved         = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    SECTION("the character planner cannot overfill retainer storage")
    {
        const auto capacity = GetRetainerItemPackageCapacity(kCharacterItemPackageNormal);
        REQUIRE(capacity);
        FindCharacterItemPackage(plan.copy, kCharacterItemPackageNormal)->items.resize(*capacity + 1);
        saved = SaveRetainerBazaarListing(shop.sellerId, plan, resultCode);
        CHECK_FALSE(saved.Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
    }
    const auto savedRetainer = retainer.Read();
    CHECK(BzTotalOf(savedRetainer, kCharacterItemPackageNormal, kStackItem) == (savedMove ? 10U : 6U));
    const auto& listings = BzPack(savedRetainer, kCharacterItemPackageBazaar).items;
    if (savedMove)
    {
        CHECK(listings.empty());
        const auto& restored = BzPack(savedRetainer, kCharacterItemPackageNormal).items.back();
        CHECK(restored.serverItemId == item.serverItemId);
        CHECK(restored.quantity == item.quantity);
        CHECK_FALSE(restored.dealing);
        CHECK_FALSE(SaveRetainerBazaarListing(shop.sellerId, plan, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        BzExpectUnchanged(savedRetainer, retainer.Read());
    }
    else
    {
        REQUIRE(listings.size() == 1);
        CHECK(listings.front().serverItemId == item.serverItemId);
        CHECK(listings.front().quantity == item.quantity);
        REQUIRE(listings.front().dealing);
        CHECK(listings.front().dealing->dealingAttached2 == expectedPrice);
    }
}

TEST_CASE("Bazaar Deal and Undeal with a lost save reply recover with removals and the sign", "[map][bazaar][database][map-runtime-bazaar]")
{
    using bahamut::protocol::MapServerOpcode;
    const bool undeal = GENERATE(false, true);
    CAPTURE(undeal);

    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    // Deal moves the item out of the middle of a three-slot bag; Undeal returns
    // the only listing to the bag.
    std::vector<CharacterInventoryItem> listed;
    if (undeal)
    {
        listed.push_back(BzListed(0, kStackItem, 2, 20, 12));
    }
    Shop  shop(lua, BzSeed("Bazaar Recoverer", 0, { BzItem(0, kStackItem, 3), BzItem(0, kGearItem, 1), BzItem(0, kStackItem, 7) }, std::move(listed)), BzSeed("Bazaar Onlooker", 0, {}));
    auto* session = shop.runtime.Sessions().GetSession(shop.sellerId);
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    const auto before = shop.Seller();

    MapLuaBazaarPurchasePreparation outcome;
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed = true;
        if (undeal)
        {
            BzDispatch(lua, shop, shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 2), [&](const auto& handler)
                       {
                           outcome = handler(BzUndealRequest(shop.sellerId, 0));
                       });
        }
        else
        {
            BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(1, 11, 1, 900), [&](const auto& handler)
                       {
                           outcome = handler(BzDealRequest(shop.sellerId, 1, 11, 1, 900));
                       });
        }
        REQUIRE_FALSE(backend.armed);
    }
    CHECK_FALSE(outcome.applied);
    CHECK(outcome.error == "purchase_unknown");

    // Nothing was published and the live rows are the old ones until reload.
    BzExpectUnchanged(before, shop.Seller());
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    const auto held = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    CHECK(CountOpcode(held, MapServerOpcode::InventoryBeginChange) == 0);
    CHECK(CountOpcode(held, MapServerOpcode::SetActorProperty) == 0);

    shop.runtime.TickInventoryReload();
    session = shop.runtime.Sessions().GetSession(shop.sellerId);
    REQUIRE(session);
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
    CHECK_FALSE(session->bazaarListingResync);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    if (undeal)
    {
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    }
    else
    {
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.size() == 1);
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageNormal).items.size() == 2);
    }

    // The reload update is the Bazaar publication: a mode 0 bracket with full
    // records for the changed packages and a removal for the vacated tail slot.
    const auto recovered = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    const auto start     = bahamut::protocol::map::BuildInventoryBeginChangePacket(shop.sellerId);
    const auto restage   = bahamut::protocol::map::BuildInventoryBeginChangePacket(shop.sellerId, true);
    REQUIRE(start);
    REQUIRE(restage);
    const auto first = std::find_if(recovered.begin(), recovered.end(), [](const auto& packet)
                                    {
                                        return HasOpcode(packet, MapServerOpcode::InventoryBeginChange);
                                    });
    REQUIRE(first != recovered.end());
    CHECK(first->payload == start->payload);
    CHECK(first->payload != restage->payload);
    CHECK(CountOpcode(recovered, MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(CountOpcode(recovered, MapServerOpcode::InventoryEndChange) == 1);
    if (!undeal)
    {
        // The bag went from three slots to two: the vacated slot 2 is removed.
        CHECK(CountOpcode(recovered, MapServerOpcode::InventoryRemoveX01) == 1);
        CHECK(CountOpcode(recovered, MapServerOpcode::InventorySetBegin) == 2);
    }
    // The sign flips with the recovered rows: lit by the Deal, cleared by the
    // Undeal of the only listing. The seller and the zone both see it.
    const std::array<bahamut::protocol::map::SetActorPropertyValue, 1> values = {
        bahamut::protocol::map::MakeSetActorPropertyByte(bahamut::hash::MurmurHash2("charaWork.eventTemp.bazaarRetail"), undeal ? 0 : 1),
    };
    const auto expected = bahamut::protocol::map::BuildSetActorPropertyValuesPacket(shop.sellerId, "charaWork/bazaar", values);
    REQUIRE(expected);
    const auto hasSign = [&](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        return std::any_of(sends.begin(), sends.end(), [&](const auto& packet)
                           {
                               return HasOpcode(packet, MapServerOpcode::SetActorProperty) && packet.payload == expected->payload;
                           });
    };
    CHECK(hasSign(recovered));
    CHECK(hasSign(shop.runtime.DrainPendingSessionSends(shop.buyerId)));
    // A second reload tick has nothing left to do.
    shop.runtime.TickInventoryReload();
    CHECK(shop.runtime.DrainPendingSessionSends(shop.sellerId).empty());
    shop.Finish();
}

TEST_CASE("Bazaar competing buyers settle a single listing once", "[map][bazaar][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Bazaar Single", 0, { BzItem(0, kStackItem, 1) }), BzSeed("Bazaar First", 100, {}));
    auto rival = bahamut::test::TestChar::Create(BzSeed("Bazaar Second", 100, {}));
    REQUIRE(rival.Error().empty());
    shop.Login(rival.CharacterId());
    const auto rivalId = rival.CharacterId();

    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 11, 1, 60), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 11, 1, 60)).applied);
               });

    // Both hold the same quote from the same displayed listing; the first to
    // save takes the item, and the second finds the listing gone.
    const auto attempt = [&](std::uint32_t session)
    {
        bool settled = false;
        BzDispatch(lua, shop, session, kTradeCommand, BzTradeParams(shop.sellerId, 0, 60, 1, kStackItem), [&](const auto& handler)
                   {
                       auto purchase = BzTradeRequest(shop.sellerId, 0, 60, 1, kStackItem);
                       if (handler(purchase).pending)
                       {
                           purchase.settle = true;
                           settled         = handler(purchase).applied;
                           // A second save in the same dispatch is the frozen outcome.
                           CHECK(handler(purchase).applied == settled);
                       }
                   });
        return settled;
    };
    const bool firstSettled  = attempt(shop.buyerId);
    const bool secondSettled = attempt(rivalId);
    CHECK(firstSettled);
    CHECK_FALSE(secondSettled);

    const auto& winner = *shop.runtime.Sessions().GetSession(shop.buyerId)->character;
    const auto& loser  = *shop.runtime.Sessions().GetSession(rivalId)->character;
    CHECK(BzGil(winner) == 40);
    CHECK(BzTotalOf(winner, kCharacterItemPackageNormal, kStackItem) == 1);
    CHECK(BzGil(loser) == 100);
    CHECK(BzTotalOf(loser, kCharacterItemPackageNormal, kStackItem) == 0);
    CHECK(BzGil(shop.Seller()) == 54);
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, kStackItem) == 0);
    BzExpectSaved(winner, shop.buyerId);
    BzExpectSaved(loser, rivalId);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    for (const auto& package : loser.itemPackages)
    {
        for (const auto& item : package.items)
        {
            rival.TrackServerItemIdForCleanup(item.serverItemId);
        }
    }
    shop.Finish();
    REQUIRE(rival.Cleanup());
}

namespace
{

class RepairSaveFailure final : public bahamut::db::Database
{
public:
    explicit RepairSaveFailure(bahamut::db::Database& production)
    : production_(production)
    {
    }

    bool                  failed = false;
    std::function<void()> beforeWrite;

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (!failed && sql.starts_with("UPDATE item_instance_modifiers"))
        {
            failed = true;
            if (beforeWrite)
            {
                beforeWrite();
            }
            return nullptr;
        }
        return production_.Execute(sql, params);
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

private:
    bahamut::db::Database& production_;
};

void AppendRepairPair(std::vector<std::uint8_t>& params, std::uint32_t actorId, std::uint8_t firstSlot, std::uint8_t secondSlot, std::uint8_t package)
{
    params.push_back(LUA_PARAM_ITEM_OFFER);
    for (int shift = 24; shift >= 0; shift -= 8)
    {
        params.push_back(static_cast<std::uint8_t>(actorId >> shift));
    }
    params.insert(params.end(), { 0, firstSlot, package, 2, 0, secondSlot, package, 13 });
}

struct PlayerRepairWorld
{
    bahamut::lua::LuaHost              host{ ProjectScriptsRoot() };
    std::unique_ptr<LuaHostMapRuntime> lua;
    std::unique_ptr<Shop>              shop;
    MapLuaItemEntry                    gear;
    std::uint32_t                      armorId = 0;
    std::vector<std::uint8_t>          listedReady;
    std::vector<std::uint8_t>          listedWithdraw;
    bool                               failedSaveReached = false;

    PlayerRepairWorld(bool equipped, std::uint32_t gil, bool eligible, std::uint16_t level, std::string_view setup = {})
    {
        const auto& data = *bahamut::test::ProductionMapStaticData();
        const auto  find = [&](std::uint32_t id) -> MapLuaItemEntry
        {
            const auto found = std::find_if(data.items.begin(), data.items.end(), [&](const auto& item)
                                            {
                                                return item.itemId == id;
                                            });
            REQUIRE(found != data.items.end());
            return *found;
        };
        // Mixed listings need non-rare gear so both instances can share Bazaar.
        gear             = find(setup == "mixed" ? 4030001 : 4030013);
        const auto armor = find(8011608);
        armorId          = armor.itemId;
        REQUIRE(gear.isEquipment);
        REQUIRE(gear.isRepairable);
        REQUIRE(gear.durability > 1);
        REQUIRE(gear.repairSkill >= static_cast<std::uint8_t>(bahamut::ClassId::Crp));
        REQUIRE(gear.repairSkill <= static_cast<std::uint8_t>(bahamut::ClassId::Cul));
        const std::array<StaticActorEntry, 5> commands{ { { kStaticActorIdBase | 24243U, "RepairOrderCommand", StaticActorKind::Command },
                                                          { kStaticActorIdBase | 22012U, "CraftCommand", StaticActorKind::Command },
                                                          { kStaticActorIdBase | kDealCommand, "BazaarDealCommand", StaticActorKind::Command },
                                                          { kStaticActorIdBase | kUndealCommand, "BazaarUndealCommand", StaticActorKind::Command },
                                                          { kStaticActorIdBase | 24244U, "RepairEquipmentsCommand", StaticActorKind::Command } } };
        const auto                            built = BuildStaticActors(commands);
        REQUIRE(built.Succeeded());
        lua                             = std::make_unique<LuaHostMapRuntime>(host, BuildMapLuaStaticActorEntries(built.actors), std::vector<MapLuaStaticActorEntry>{}, data.items);
        auto target                     = BzItem(0, gear.itemId, 1);
        target.modifiers                = CharacterItemModifiers{ .durability = gear.durability / 2, .param1 = 55 };
        auto armorItem                  = BzItem(0, armor.itemId, 1);
        armorItem.modifiers             = CharacterItemModifiers{ .durability = armor.durability / 2 };
        auto owner                      = BzSeed("Repair Requester", gil, { target, armorItem, BzItem(0, gear.repairItem, 10), BzItem(0, armor.repairItem, 10), BzItem(0, kStackItem, 3) });
        owner.parameters.hp             = 1;
        owner.parameters.mainSkill      = bahamut::ClassId::Gla;
        owner.parameters.mainSkillLevel = 50;
        owner.currentJob                = bahamut::kNoClassId;
        REQUIRE(owner.classLevels.SetLevelForClassId(bahamut::ClassId::Gla, 50));
        owner.activeEquipment.classId = bahamut::ClassId::Gla;
        if (equipped)
        {
            owner.activeEquipment.entries = { { 0, 0, gear.itemId, std::size_t{ 0 } }, { 8, 0, armor.itemId, std::size_t{ 1 } } };
        }
        if (setup == "armor_only")
        {
            owner.itemPackages[0].items[0].modifiers->durability = gear.durability;
        }
        if (setup == "no_material")
        {
            owner.itemPackages[0].items.erase(owner.itemPackages[0].items.begin() + 2, owner.itemPackages[0].items.begin() + 4);
        }
        if (setup == "mixed")
        {
            REQUIRE_FALSE(gear.isRare);
            owner.itemPackages[0].items.push_back(target);
            owner.itemPackages[1].items.push_back(BzListed(0, kStackItem, 1, 1, 12));
        }
        if (setup == "normal_full")
        {
            auto reward                      = BzListed(0, kGilId, 100, 0, kBazaarModeRepair);
            reward.dealing->dealingMode      = 1;
            reward.dealing->dealingAttached1 = (std::uint32_t(kCharacterItemPackageBazaar) << 16) | 1;
            target.dealing                   = CharacterItemDealing{ 0, 0, 0, 0, 0, kBazaarAttachedTag, 0 };
            owner.itemPackages[1].items      = { reward, target };
            owner.itemPackages[0].items.erase(owner.itemPackages[0].items.begin());
            while (owner.itemPackages[0].items.size() < *GetCharacterItemPackageCapacity(kCharacterItemPackageNormal))
            {
                owner.itemPackages[0].items.push_back(armorItem);
            }
        }
        if (setup == "bonded_reward")
        {
            auto reward                       = armorItem;
            reward.modifiers->spiritbind      = 8765;
            owner.itemPackages[0].items.at(4) = reward;
        }
        auto       worker                = BzSeed("Repair Crafter", 10, { BzItem(0, gear.repairItem, 10) });
        const auto skill                 = static_cast<std::uint8_t>(eligible ? gear.repairSkill : gear.repairSkill == static_cast<std::uint8_t>(bahamut::ClassId::Crp) ? static_cast<std::uint8_t>(bahamut::ClassId::Bsm)
                                                                                                                                                                        : static_cast<std::uint8_t>(bahamut::ClassId::Crp));
        worker.parameters.hp             = 1;
        worker.parameters.mainSkill      = bahamut::ClassIdFromValue(skill);
        worker.parameters.mainSkillLevel = level;
        worker.currentJob                = bahamut::kNoClassId;
        worker.activeEquipment.classId   = bahamut::ClassIdFromValue(skill);
        REQUIRE(worker.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(skill), level));
        REQUIRE(worker.classExperience.SetExperienceForClassId(bahamut::ClassIdFromValue(skill), 0));
        if (setup == "reward_full")
        {
            while (worker.itemPackages[0].items.size() < *GetCharacterItemPackageCapacity(kCharacterItemPackageNormal))
            {
                worker.itemPackages[0].items.push_back(armorItem);
            }
        }
        if (setup == "new_gil")
        {
            worker.itemPackages[2].items.clear();
        }
        shop = std::make_unique<Shop>(*lua, std::move(owner), std::move(worker));
        shop->runtime.SetLevelGrowth(MakeTestLevelGrowth());
        REQUIRE(shop->Seller().parameters.hp > 0);
        REQUIRE(shop->Buyer().parameters.hp > 0);
        shop->runtime.Sessions().GetSession(shop->sellerId)->currentTarget = shop->buyerId;
        // Read the retained native result after the production command has run.
        for (const auto path : { "commands/client/RepairOrderCommand", "commands/client/CraftCommand", "commands/client/BazaarDealCommand", "commands/client/RepairEquipmentsCommand" })
        {
            REQUIRE(host.LoadScriptCached(path).Succeeded());
        }
        sol::state_view state(host.RawState());
        const auto      probe = state.safe_script(R"(
            for key, method in pairs({
                ['commands/client/repairordercommand'] = 'setRepairRequest',
                ['commands/client/craftcommand'] = 'repairBazaarItem',
                ['commands/client/bazaardealcommand'] = 'dealBazaarRepairItem',
                ['commands/client/repairequipmentscommand'] = 'repairRequestedEquipment'
            }) do
                local command = bahamut.scriptCache._byScriptPath[key]
                local original = command.onEventStarted
                command.onEventStarted = function(player, actor, trigger, mode, ...)
                    original(player, actor, trigger, mode, ...)
                    if method == 'setRepairRequest' then
                        if type(mode) == 'number' and (mode == 0 or mode == 1 or mode == 2 or mode == 3) then
                            repairProbeError = player:setRepairRequest(mode).error
                        end
                    elseif method == 'repairBazaarItem' then
                        repairProbeError = player:repairBazaarItem().error
                    elseif method == 'repairRequestedEquipment' then
                        repairProbeError = player:repairRequestedEquipment().error
                    else
                        local result = player:dealBazaarRepairItem()
                        repairListError = result.error
                        repairListApplied = result.applied
                    end
                end
            end
        )",
                                                  sol::script_pass_on_error);
        REQUIRE(probe.valid());
        if (setup == "normal_full")
        {
            CaptureListing(0, false);
        }
    }

    ~PlayerRepairWorld()
    {
        if (shop)
        {
            Track();
        }
    }

    void Track()
    {
        for (const auto& pair : { std::pair{ &shop->seller, &shop->Seller() }, std::pair{ &shop->buyer, &shop->Buyer() } })
        {
            for (const auto& package : pair.second->itemPackages)
            {
                for (const auto& item : package.items)
                {
                    pair.first->TrackServerItemIdForCleanup(item.serverItemId);
                }
            }
        }
    }

    MapRuntimeResult Start(std::uint32_t player, std::uint32_t command, const std::vector<std::uint8_t>& params)
    {
        auto result = shop->Start(player, command, params);
        REQUIRE(result.error == MapRuntimeError::None);
        REQUIRE(result.luaRuntimeStatus.Succeeded());
        Track();
        return result;
    }

    MapRuntimeResult Mode(std::int32_t mode, bool string, bool extra)
    {
        std::vector<std::uint8_t> params;
        if (string)
        {
            AppendLuaString(params, "1");
        }
        else
        {
            AppendLuaInt32(params, mode);
        }
        for (int i = 1; i != 9; ++i)
        {
            if (extra && i == 1)
            {
                AppendLuaInt32(params, 7);
            }
            else if (i == 4)
            {
                AppendLuaActor(params, shop->buyerId);
            }
            else
            {
                AppendLuaNil(params);
            }
        }
        AppendLuaEnd(params);
        return Start(shop->sellerId, 24243, params);
    }

    // The crafter answers the request: client slot, three nils, the requester, four nils.
    MapRuntimeResult RequestRepair(std::int32_t slot, std::uint32_t requester)
    {
        std::vector<std::uint8_t> params;
        AppendLuaInt32(params, slot);
        for (int i = 1; i != 9; ++i)
        {
            if (i == 4)
            {
                AppendLuaActor(params, requester);
            }
            else
            {
                AppendLuaNil(params);
            }
        }
        AppendLuaEnd(params);
        return Start(shop->buyerId, 24244, params);
    }

    std::uint32_t DurabilityOf(const CharacterCore& character, std::uint32_t itemId)
    {
        for (const auto& item : BzPack(character, kCharacterItemPackageNormal).items)
        {
            if (item.itemId == itemId && item.modifiers)
            {
                return item.modifiers->durability;
            }
        }
        return 0;
    }

    MapRuntimeResult List(std::uint32_t reward, bool itemReward, bool badTuple)
    {
        std::vector<std::uint8_t> params;
        const auto&               normal = BzPack(shop->Seller(), kCharacterItemPackageNormal).items;
        REQUIRE(!normal.empty());
        const auto target = std::find_if(normal.begin(), normal.end(), [&](const auto& item)
                                         {
                                             return item.itemId == gear.itemId;
                                         });
        REQUIRE(target != normal.end());
        const auto targetSlot = static_cast<std::uint8_t>(target - normal.begin());
        if (itemReward)
        {
            AppendRepairPair(params, shop->sellerId, 4, targetSlot, kCharacterItemPackageNormal);
        }
        else
        {
            AppendLuaInt32(params, kGilId);
            AppendLuaItemRef(params, shop->sellerId, 0, targetSlot, kCharacterItemPackageNormal);
        }
        AppendLuaInt32(params, 30);
        AppendLuaNil(params);
        AppendLuaActor(params, shop->sellerId);
        AppendLuaInt32(params, static_cast<std::int32_t>(reward));
        AppendLuaInt32(params, badTuple ? 2 : 1);
        AppendLuaNil(params);
        AppendLuaNil(params);
        params.push_back(LUA_PARAM_TYPE9);
        for (const auto identity : { itemReward ? normal[4].serverItemId : target->serverItemId, itemReward ? target->serverItemId : std::uint64_t{ 0 } })
        {
            for (int shift = 56; shift >= 0; shift -= 8)
            {
                params.push_back(static_cast<std::uint8_t>(identity >> shift));
            }
        }
        AppendLuaEnd(params);
        const auto      result = Start(shop->sellerId, kDealCommand, params);
        const auto&     bazaar = BzPack(shop->Seller(), kCharacterItemPackageBazaar).items;
        sol::state_view state(host.RawState());
        const bool      applied = state["repairListApplied"].get_or(false);
        if (applied)
        {
            CaptureListing(static_cast<std::uint8_t>(bazaar.size() - 2), itemReward);
        }
        BzExpectSaved(shop->Seller(), shop->sellerId);
        return result;
    }

    void CaptureListing(std::uint8_t rewardSlot, bool itemReward)
    {
        const auto& bazaar = BzPack(shop->Seller(), kCharacterItemPackageBazaar).items;
        REQUIRE(rewardSlot + 1U < bazaar.size());
        const auto targetSlot = static_cast<std::uint8_t>(rewardSlot + 1U);
        listedReady.clear();
        if (itemReward)
        {
            AppendRepairPair(listedReady, shop->sellerId, rewardSlot, targetSlot, kCharacterItemPackageBazaar);
        }
        else
        {
            AppendLuaItemRef(listedReady, shop->sellerId, 0, rewardSlot, kCharacterItemPackageBazaar);
            AppendLuaItemRef(listedReady, shop->sellerId, 0, targetSlot, kCharacterItemPackageBazaar);
        }
        AppendLuaInt32(listedReady, 0);
        AppendLuaNil(listedReady);
        AppendLuaActor(listedReady, shop->sellerId);
        for (int i = 5; i != 9; ++i)
        {
            AppendLuaNil(listedReady);
        }
        listedReady.push_back(LUA_PARAM_TYPE9);
        for (const auto id : { bazaar[rewardSlot].serverItemId, bazaar[targetSlot].serverItemId })
        {
            for (int shift = 56; shift >= 0; shift -= 8)
            {
                listedReady.push_back(static_cast<std::uint8_t>(id >> shift));
            }
        }
        AppendLuaEnd(listedReady);
        listedWithdraw.clear();
        AppendLuaItemRef(listedWithdraw, shop->sellerId, 0, rewardSlot, kCharacterItemPackageBazaar);
        AppendLuaNil(listedWithdraw);
        AppendLuaInt32(listedWithdraw, 30);
        AppendLuaNil(listedWithdraw);
        AppendLuaActor(listedWithdraw, shop->sellerId);
        AppendLuaInt32(listedWithdraw, static_cast<std::int32_t>(bazaar[rewardSlot].quantity));
        AppendLuaInt32(listedWithdraw, 1);
        AppendLuaNil(listedWithdraw);
        AppendLuaNil(listedWithdraw);
        BzAppendIdentity(listedWithdraw, bazaar[rewardSlot].serverItemId);
        AppendLuaEnd(listedWithdraw);
    }

    MapRuntimeResult Ready(bool badIdentity, bool failSave, bool badTuple = false)
    {
        REQUIRE(!listedReady.empty());
        auto params = listedReady;
        if (badIdentity)
        {
            params[params.size() - 2] ^= 1;
        }
        if (badTuple)
        {
            params.insert(params.end() - 18, LUA_PARAM_TRUE);
        }
        const auto beforeOwner  = shop->Seller();
        const auto beforeWorker = shop->Buyer();
        if (failSave)
        {
            // Earlier fixture steps leave queued sends; only this purchase's sends are checked.
            static_cast<void>(shop->runtime.DrainPendingSessionSends(shop->sellerId));
            static_cast<void>(shop->runtime.DrainPendingSessionSends(shop->buyerId));
            RepairSaveFailure backend(bahamut::db::GetDatabase());
            backend.beforeWrite = [&]
            {
                BzExpectUnchanged(beforeOwner, shop->Seller());
                BzExpectUnchanged(beforeWorker, shop->Buyer());
                const auto sends = shop->runtime.DrainPendingSessionSends(shop->sellerId);
                CHECK_FALSE(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                                        {
                                            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange);
                                        }));
            };
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            const auto                                  result = Start(shop->buyerId, 22012, params);
            failedSaveReached                                  = backend.failed;
            REQUIRE(failedSaveReached);
            // A failed save publishes no inventory change to either participant.
            const auto noItemChange = [](const std::vector<bahamut::protocol::SubPacket>& sends)
            {
                return std::none_of(sends.begin(), sends.end(), [](const auto& packet)
                                    {
                                        return HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange);
                                    });
            };
            CHECK(noItemChange(result.clientSends));
            CHECK(noItemChange(shop->runtime.DrainPendingSessionSends(shop->sellerId)));
            CHECK(noItemChange(shop->runtime.DrainPendingSessionSends(shop->buyerId)));
            BzExpectUnchanged(beforeOwner, shop->Seller());
            BzExpectUnchanged(beforeWorker, shop->Buyer());
            BzExpectSaved(shop->Seller(), shop->sellerId);
            BzExpectSaved(shop->Buyer(), shop->buyerId);
            return result;
        }
        const auto result = Start(shop->buyerId, 22012, params);
        BzExpectSaved(shop->Seller(), shop->sellerId);
        BzExpectSaved(shop->Buyer(), shop->buyerId);
        return result;
    }
};

} // namespace

TEST_CASE("Bazaar repair links persist through normal withdrawal and purchase", "[map][repair][bazaar][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(false, 1000, true, 50, "mixed");
    auto&             shop = *world.shop;
    for (int listing = 0; listing != 2; ++listing)
    {
        world.List(100, false, false);
        const auto error = world.host.GetGlobalString("repairListError").value_or("missing");
        CAPTURE(listing, error);
        sol::state_view state(world.host.RawState());
        REQUIRE(state["repairListApplied"].get_or(false));
        REQUIRE(error.empty());
    }
    const auto& initial = BzPack(shop.Seller(), kCharacterItemPackageBazaar).items;
    REQUIRE(initial.size() == 5);
    CHECK(initial[1].dealing->dealingAttached1 == ((std::uint32_t(kCharacterItemPackageBazaar) << 16) | 2));
    CHECK(initial[3].dealing->dealingAttached1 == ((std::uint32_t(kCharacterItemPackageBazaar) << 16) | 4));
    BzExpectSaved(shop.Seller(), shop.sellerId);
    world.Start(shop.sellerId, kUndealCommand, shop.UndealParams(0, 12, 1));
    const auto expectLinks = [&](std::size_t pairs)
    {
        const auto loaded = LoadCharacterCore(shop.sellerId);
        REQUIRE(loaded.Succeeded());
        const auto& saved = BzPack(*loaded.character, kCharacterItemPackageBazaar).items;
        REQUIRE(saved.size() == pairs * 2);
        for (std::size_t i = 0; i < saved.size(); i += 2)
        {
            REQUIRE(saved[i].dealing);
            CHECK(saved[i].dealing->dealingAttached1 == ((std::uint32_t(kCharacterItemPackageBazaar) << 16) | (i + 1)));
            REQUIRE(saved[i + 1].dealing);
            CHECK(saved[i + 1].dealing->dealingTag == kBazaarAttachedTag);
        }
        BzExpectSaved(shop.Seller(), shop.sellerId);
    };
    expectLinks(2);
    auto invalid                                                                          = shop.Seller();
    FindCharacterItemPackage(invalid, kCharacterItemPackageBazaar)->items[1].serverItemId = 0;
    CHECK(PlanBazaarRepairUndeal(invalid, 0, { world.gear.itemId, 1, false, false, true }, { kGilId, 999999999, false, false, false }).error == "invalid_listing");
    world.CaptureListing(0, false);
    world.Ready(false, false);
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "");
    expectLinks(1);
    world.CaptureListing(0, false);
    world.Ready(false, false);
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "");
    expectLinks(0);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageCurrencyCrystals, kGilId) == 210);
    for (const auto& item : BzPack(shop.Seller(), kCharacterItemPackageNormal).items)
    {
        if (item.itemId == world.gear.itemId)
        {
            REQUIRE(item.modifiers);
            CHECK(item.modifiers->durability == world.gear.durability);
        }
    }
}

TEST_CASE("Bazaar repair reward loses spiritbond and order withdrawal keeps it", "[map][repair][bazaar][database][map-runtime-bazaar]")
{
    const bool purchased = GENERATE(false, true);
    CAPTURE(purchased);
    PlayerRepairWorld world(false, 1000, true, 50, "bonded_reward");
    auto&             shop = *world.shop;
    world.List(1, true, false);
    sol::state_view state(world.host.RawState());
    REQUIRE(state["repairListApplied"].get_or(false));
    const auto rewardId  = BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.front().serverItemId;
    const auto savedBond = [&](std::uint32_t id, std::uint16_t package)
    {
        const auto loaded = LoadCharacterCore(id);
        REQUIRE(loaded.Succeeded());
        const auto& items = BzPack(*loaded.character, package).items;
        const auto  found = std::find_if(items.begin(), items.end(), [&](const auto& item)
                                         {
                                            return item.serverItemId == rewardId;
                                         });
        REQUIRE(found != items.end());
        REQUIRE(found->modifiers);
        return found->modifiers->spiritbind;
    };
    REQUIRE(savedBond(shop.sellerId, kCharacterItemPackageBazaar) == 8765);

    if (purchased)
    {
        world.Ready(false, false);
        REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing").empty());
        CHECK(savedBond(shop.buyerId, kCharacterItemPackageNormal) == 0);
    }
    else
    {
        world.Start(shop.sellerId, kUndealCommand, world.listedWithdraw);
        CHECK(savedBond(shop.sellerId, kCharacterItemPackageNormal) == 8765);
    }
}

TEST_CASE("Bazaar repair grants crafter EXP once after purchase saves", "[map][repair][bazaar][database][map-runtime-bazaar]")
{
    const bool itemReward = GENERATE(false, true);
    const bool lostAck    = GENERATE(false, true);
    CAPTURE(itemReward, lostAck);
    PlayerRepairWorld world(false, 1000, true, 30);
    auto&             shop = *world.shop;
    world.List(itemReward ? 2 : 100, itemReward, false);
    const auto listingError = world.host.GetGlobalString("repairListError").value_or("missing");
    CAPTURE(listingError);
    REQUIRE(listingError.empty());
    REQUIRE(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.size() == 2);
    const auto skill                     = shop.Buyer().parameters.mainSkill;
    const auto requesterExperience       = shop.Seller().classExperience.GetExperienceForClassId(skill);
    const auto requesterActiveExperience = shop.Seller().classExperience.GetExperienceForClassId(shop.Seller().parameters.mainSkill);
    const auto expectExperience          = [&](std::uint32_t expected)
    {
        CHECK(shop.Buyer().classExperience.GetExperienceForClassId(skill) == expected);
        const auto saved = LoadCharacterCore(shop.buyerId);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->classExperience.GetExperienceForClassId(skill) == expected);
        CHECK(shop.Seller().classExperience.GetExperienceForClassId(skill) == requesterExperience);
        CHECK(shop.Seller().classExperience.GetExperienceForClassId(shop.Seller().parameters.mainSkill) == requesterActiveExperience);
    };
    expectExperience(0);
    world.Ready(true, false);
    REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing") == "invalid_input");
    expectExperience(0);
    world.Ready(false, true);
    REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing") == "purchase_not_saved");
    expectExperience(0);
    if (lostAck)
    {
        {
            BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
            bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
            backend.armed = true;
            world.Start(shop.buyerId, 22012, world.listedReady);
            REQUIRE_FALSE(backend.armed);
        }
        REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing") == "purchase_unknown");
        // The save carried the award; the live character applies it at reload.
        CHECK(shop.Buyer().classExperience.GetExperienceForClassId(skill) == 0);
        const auto saved = LoadCharacterCore(shop.buyerId);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->classExperience.GetExperienceForClassId(skill) == 200);
        shop.runtime.TickInventoryReload();
    }
    else
    {
        world.Ready(false, false);
        REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing").empty());
    }
    // The target's repair level is 19, so a saved repair earns 200 EXP.
    REQUIRE(world.gear.repairLevel == 19);
    expectExperience(200);
    world.Ready(false, false);
    REQUIRE(world.host.GetGlobalString("repairProbeError").value_or("missing") == "stale_listing");
    shop.runtime.TickInventoryReload();
    expectExperience(200);
}

TEST_CASE("Bazaar repair purchase refuses unavailable players and full inventories", "[map][repair][bazaar][database][map-runtime-bazaar]")
{
    const auto reason = GENERATE(std::string("distance"), std::string("zone"), std::string("private_area"), std::string("private_type"), std::string("engaged"), std::string("reward_full"), std::string("normal_full"), std::string("offline"), std::string("category"));
    CAPTURE(reason);
    PlayerRepairWorld world(false, 1000, true, 50, reason);
    auto&             shop = *world.shop;
    if (reason != "normal_full")
    {
        world.List(reason == "reward_full" ? 2 : 100, reason == "reward_full", false);
    }
    auto* requester = shop.runtime.Sessions().GetSession(shop.sellerId);
    auto* crafter   = shop.runtime.Sessions().GetSession(shop.buyerId);
    if (reason == "distance")
    {
        shop.Buyer().position.x = shop.Seller().position.x + 6.0F;
        shop.Buyer().position.z = shop.Seller().position.z;
    }
    else if (reason == "zone")
    {
        requester->zoneId = crafter->zoneId + 1;
    }
    else if (reason == "private_area")
    {
        shop.Seller().currentPrivateArea = "Repair room";
    }
    else if (reason == "private_type")
    {
        shop.Seller().currentPrivateAreaType = shop.Buyer().currentPrivateAreaType + 1;
    }
    else if (reason == "engaged")
    {
        crafter->isAutoAttackEnabled = true;
    }
    const auto beforeOwner  = shop.Seller();
    const auto beforeWorker = shop.Buyer();
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    if (reason == "offline")
    {
        // No live registration owns the requester while this command dispatches.
        requester->character.reset();
    }
    auto params = world.listedReady;
    if (reason == "category")
    {
        REQUIRE(params[16] == LUA_PARAM_INT32);
        params[20] = 1;
    }
    const auto result = shop.Start(shop.buyerId, 22012, params);
    if (reason == "offline")
    {
        requester->character = beforeOwner;
    }
    REQUIRE(result.error == MapRuntimeError::None);
    REQUIRE(result.luaRuntimeStatus.Succeeded());
    CHECK(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    const auto expected = reason == "reward_full" ? "reward_full" : reason == "normal_full"                                           ? "normal_full"
                                                                : reason == "distance" || reason == "engaged" || reason == "category" ? "invalid_input"
                                                                                                                                      : "unavailable";
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == expected);
    BzExpectUnchanged(beforeOwner, shop.Seller());
    BzExpectUnchanged(beforeWorker, shop.Buyer());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    for (const auto id : { shop.sellerId, shop.buyerId })
    {
        CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(id), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    }
}

TEST_CASE("Player repair cancellation skips inventory readiness and binds the target", "[map][repair][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(true, 1000, true, 50);
    auto*             session = world.shop->runtime.Sessions().GetSession(world.shop->sellerId);
    session->currentTarget    = world.shop->sellerId;
    world.Mode(1, false, false);
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "invalid_input");
    CHECK(world.shop->Seller().bazaar.repairType == 0);
    session->currentTarget = world.shop->buyerId;
    world.Mode(1, false, false);
    REQUIRE(world.shop->Seller().bazaar.repairType == 1);
    session->bazaarPurchaseSaving = true;
    world.Mode(0, false, false);
    session->bazaarPurchaseSaving = false;
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "");
    CHECK(world.shop->Seller().bazaar.repairType == 0);
}

TEST_CASE("Requested equipped repair restores condition and pays the repairer", "[map][repair][database][map-runtime-bazaar]")
{
    const bool all = GENERATE(false, true);
    CAPTURE(all);
    PlayerRepairWorld world(true, 1000, true, 30);
    auto&             shop = *world.shop;
    // Equipment level 29 sets a 300 gil fee. Repair level 19 earns 200 EXP.
    REQUIRE(world.gear.equipmentLevel == 29);
    REQUIRE(world.gear.repairLevel == 19);
    shop.Seller().bazaar.repairType = 3;
    const auto skill                = shop.Buyer().parameters.mainSkill;
    const auto material             = std::max(1U, world.gear.repairItemQuantity);
    const auto requesterMaterial    = BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, world.gear.repairItem);
    const auto armorDurability      = world.DurabilityOf(shop.Seller(), world.armorId);
    const auto requesterName        = shop.Seller().name;
    const auto repairerName         = shop.Buyer().name;
    const auto startExperience      = shop.Buyer().classExperience.GetExperienceForClassId(skill);
    REQUIRE(startExperience);
    const auto repairerExperience = *startExperience;
    REQUIRE(world.DurabilityOf(shop.Seller(), world.gear.itemId) < world.gear.durability);
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    // Slot 27 also offers the armor, whose repair class the crafter lacks.
    const auto result = world.RequestRepair(all ? 27 : 1, shop.sellerId);
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "");
    CHECK(world.DurabilityOf(shop.Seller(), world.gear.itemId) == world.gear.durability);
    CHECK(world.DurabilityOf(shop.Seller(), world.armorId) == armorDurability);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageNormal, world.gear.repairItem) == requesterMaterial - material);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageCurrencyCrystals, kGilId) == 700);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, world.gear.repairItem) == 10);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageCurrencyCrystals, kGilId) == 310);
    CHECK(shop.Buyer().classExperience.GetExperienceForClassId(skill) == repairerExperience + 200);
    const auto savedRepairer = LoadCharacterCore(shop.buyerId);
    REQUIRE(savedRepairer.Succeeded());
    CHECK(savedRepairer.character->classExperience.GetExperienceForClassId(skill) == repairerExperience + 200);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    const auto hasText = [](const std::vector<bahamut::protocol::SubPacket>& sends, const std::string& text)
    {
        return std::any_of(sends.begin(), sends.end(), [&](const auto& packet)
                           {
                               return HasOpcode(packet, kSendMessageOpcode) &&
                                      PayloadMatchesString(packet, bahamut::protocol::map::kSendMessageTextOffset, text);
                           });
    };
    const auto requesterSends = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    auto       repairerSends  = shop.runtime.DrainPendingSessionSends(shop.buyerId);
    repairerSends.insert(repairerSends.end(), result.clientSends.begin(), result.clientSends.end());
    CHECK(CountOpcode(requesterSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(CountOpcode(repairerSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    CHECK(hasText(requesterSends, repairerName + " repaired 1 item(s)."));
    CHECK(hasText(repairerSends, "Repaired 1 item(s) for " + requesterName + "."));
}

TEST_CASE("Requested equipped repair refusals change nothing", "[map][repair][database][map-runtime-bazaar]")
{
    const auto reason = GENERATE(std::string("distance"), std::string("zone"), std::string("private_area"), std::string("content"), std::string("dead"), std::string("trading"), std::string("in_event"), std::string("engaged"), std::string("no_request"), std::string("weapons_only"), std::string("no_material"), std::string("no_gil"), std::string("armor_only"), std::string("ineligible"), std::string("low_level"), std::string("self"), std::string("bad_slot"), std::string("link_dead"), std::string("zoning"));
    CAPTURE(reason);
    const bool        eligible = reason != "ineligible";
    PlayerRepairWorld world(true, reason == "no_gil" ? 299 : 1000, eligible, reason == "low_level" ? 18 : 30, reason);
    auto&             shop          = *world.shop;
    auto*             requester     = shop.runtime.Sessions().GetSession(shop.sellerId);
    auto*             crafter       = shop.runtime.Sessions().GetSession(shop.buyerId);
    shop.Seller().bazaar.repairType = static_cast<std::uint8_t>(reason == "no_request" ? 0 : reason == "weapons_only" ? 2
                                                                                                                      : 3);
    std::int32_t slot               = 1;
    if (reason == "distance")
    {
        shop.Buyer().position.x = shop.Seller().position.x + 6.0F;
        shop.Buyer().position.z = shop.Seller().position.z;
    }
    else if (reason == "zone")
    {
        requester->zoneId = crafter->zoneId + 1;
    }
    else if (reason == "private_area")
    {
        shop.Seller().currentPrivateArea = "Repair room";
    }
    else if (reason == "content")
    {
        shop.Seller().currentContentInstanceId = shop.Buyer().currentContentInstanceId + 1;
    }
    else if (reason == "dead")
    {
        shop.Seller().parameters.hp = 0;
    }
    else if (reason == "trading")
    {
        requester->activeTradeTransaction.emplace();
    }
    else if (reason == "in_event")
    {
        requester->currentEventOwner = kStaticActorIdBase | 24243U;
    }
    else if (reason == "engaged")
    {
        crafter->isAutoAttackEnabled = true;
    }
    else if (reason == "bad_slot")
    {
        slot = 3;
    }
    else if (reason == "link_dead")
    {
        requester->isLinkDead = true;
    }
    else if (reason == "zoning")
    {
        REQUIRE((requester->zoneInComplete && !requester->updatesLocked));
        requester->updatesLocked = true;
    }
    const auto beforeOwner  = shop.Seller();
    const auto beforeWorker = shop.Buyer();
    const auto skill        = shop.Buyer().parameters.mainSkill;
    const auto experience   = shop.Buyer().classExperience.GetExperienceForClassId(skill);
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    const auto result = world.RequestRepair(slot, reason == "self" ? shop.buyerId : shop.sellerId);
    requester->activeTradeTransaction.reset();
    requester->currentEventOwner = 0;
    requester->isLinkDead        = false;
    requester->updatesLocked     = false;
    const auto expected          = reason == "no_request"                                            ? "no_request"
                                   : reason == "weapons_only"                                        ? "slot_not_requested"
                                   : reason == "no_material"                                         ? "insufficient_material"
                                   : reason == "no_gil"                                              ? "insufficient_gil"
                                   : reason == "armor_only"                                          ? "full_condition"
                                   : reason == "ineligible" || reason == "low_level"                 ? "cannot_repair"
                                   : reason == "self" || reason == "link_dead" || reason == "zoning" ? "requester_unavailable"
                                   : reason == "bad_slot"                                            ? "invalid_input"
                                                                                                     : "unavailable";
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == expected);
    CHECK(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    BzExpectUnchanged(beforeOwner, shop.Seller());
    BzExpectUnchanged(beforeWorker, shop.Buyer());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    CHECK(shop.Buyer().classExperience.GetExperienceForClassId(skill) == experience);
    for (const auto id : { shop.sellerId, shop.buyerId })
    {
        CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(id), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    }
}

TEST_CASE("Requested equipped repair rolls back both players when the save fails", "[map][repair][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(true, 1000, true, 30);
    auto&             shop          = *world.shop;
    shop.Seller().bazaar.repairType = 3;
    const auto beforeOwner          = shop.Seller();
    const auto beforeWorker         = shop.Buyer();
    const auto skill                = shop.Buyer().parameters.mainSkill;
    const auto experience           = shop.Buyer().classExperience.GetExperienceForClassId(skill);
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    MapRuntimeResult result;
    {
        RepairSaveFailure                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        result = world.RequestRepair(1, shop.sellerId);
        REQUIRE(backend.failed);
    }
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "repair_not_saved");
    CHECK(CountOpcode(result.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    BzExpectUnchanged(beforeOwner, shop.Seller());
    BzExpectUnchanged(beforeWorker, shop.Buyer());
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    CHECK(shop.Buyer().classExperience.GetExperienceForClassId(skill) == experience);
    const auto saved = LoadCharacterCore(shop.buyerId);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->classExperience.GetExperienceForClassId(skill) == experience);
    for (const auto id : { shop.sellerId, shop.buyerId })
    {
        CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(id), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    }
}

TEST_CASE("Requested equipped repair save refuses an item worn in another slot", "[map][repair][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(true, 1000, true, 30);
    auto&             shop    = *world.shop;
    const std::array  targets = { EquippedRepairTarget{ 0, runtime_detail::PlayerRepairData(world.gear) } };
    auto              plan    = PlanEquippedRepair(shop.Seller(), shop.Buyer(), targets);
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.repairedEquipSlots == std::vector<std::uint16_t>{ 0 });
    // The saved rows wear the instance in slot 0. A plan for slot 1 stands for
    // the item having moved there after planning.
    plan.repairedEquipSlots[0] = 1;
    CHECK(SaveEquippedRepair(plan, nullptr) == InventorySaveResult::NotSaved);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    plan.repairedEquipSlots[0] = 0;
    CHECK(SaveEquippedRepair(plan, nullptr) == InventorySaveResult::Saved);
    BzExpectSaved(plan.requesterAfter, shop.sellerId);
    BzExpectSaved(plan.repairerAfter, shop.buyerId);
}

TEST_CASE("Requested equipped repair reports a lost save reply as pending", "[map][repair][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(true, 1000, true, 30);
    auto&             shop          = *world.shop;
    shop.Seller().bazaar.repairType = 3;
    const auto beforeOwner          = shop.Seller();
    const auto beforeWorker         = shop.Buyer();
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    MapRuntimeResult result;
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed = true;
        result        = world.RequestRepair(1, shop.sellerId);
        REQUIRE_FALSE(backend.armed);
    }
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "repair_unknown");
    // Memory waits for the reload. The committed rows already hold the repair.
    BzExpectUnchanged(beforeOwner, shop.Seller());
    BzExpectUnchanged(beforeWorker, shop.Buyer());
    const auto saved = LoadCharacterCore(shop.sellerId);
    REQUIRE(saved.Succeeded());
    CHECK(world.DurabilityOf(*saved.character, world.gear.itemId) == world.gear.durability);
    const auto pending = [](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        return std::count_if(sends.begin(), sends.end(), [](const auto& packet)
                             {
                                 return HasOpcode(packet, kSendMessageOpcode) &&
                                        PayloadMatchesString(packet, bahamut::protocol::map::kSendMessageTextOffset, "The repair result is pending. Inventory will refresh once it is confirmed.");
                             });
    };
    auto repairerSends = shop.runtime.DrainPendingSessionSends(shop.buyerId);
    repairerSends.insert(repairerSends.end(), result.clientSends.begin(), result.clientSends.end());
    const auto requesterSends = shop.runtime.DrainPendingSessionSends(shop.sellerId);
    CHECK(pending(requesterSends) == 1);
    CHECK(pending(repairerSends) == 1);
    // The script adds no refusal text on top of the pending notice.
    const auto messages = std::count_if(repairerSends.begin(), repairerSends.end(), [](const auto& packet)
                                        {
                                            return HasOpcode(packet, kSendMessageOpcode);
                                        });
    CHECK(messages == 1);
    CHECK(CountOpcode(requesterSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    CHECK(CountOpcode(repairerSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    shop.runtime.TickInventoryReload();
    CHECK(world.DurabilityOf(shop.Seller(), world.gear.itemId) == world.gear.durability);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageCurrencyCrystals, kGilId) == 310);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
}

TEST_CASE("Bazaar gil repair reserves identities through a lost save reply", "[map][repair][bazaar][database][map-runtime-bazaar]")
{
    PlayerRepairWorld world(false, 1000, true, 50, "new_gil");
    auto&             shop = *world.shop;
    world.List(100, false, false);
    const auto beforeOwner  = shop.Seller();
    const auto beforeWorker = shop.Buyer();
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    {
        BzLostAckDatabase                           backend(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
        backend.armed = true;
        world.Start(shop.buyerId, 22012, world.listedReady);
        REQUIRE_FALSE(backend.armed);
    }
    CHECK(world.host.GetGlobalString("repairProbeError").value_or("missing") == "purchase_unknown");
    BzExpectUnchanged(beforeOwner, shop.Seller());
    BzExpectUnchanged(beforeWorker, shop.Buyer());
    const auto savedWorker = LoadCharacterCore(shop.buyerId);
    REQUIRE(savedWorker.Succeeded());
    const auto& paid = BzPack(*savedWorker.character, kCharacterItemPackageCurrencyCrystals).items;
    REQUIRE(paid.size() == 1);
    shop.buyer.TrackServerItemIdForCleanup(paid[0].serverItemId);
    CHECK(paid[0].quantity == 100);
    CHECK(shop.Seller().nextGeneratedServerItemIdFloor > paid[0].serverItemId);
    CHECK(shop.Buyer().nextGeneratedServerItemIdFloor > paid[0].serverItemId);
    CHECK(NextRuntimeServerItemId(shop.Seller()) != paid[0].serverItemId);
    CHECK(NextRuntimeServerItemId(shop.Buyer()) != paid[0].serverItemId);
    for (const auto id : { shop.sellerId, shop.buyerId })
    {
        CHECK(shop.runtime.Sessions().GetSession(id)->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(id), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 0);
    }
    shop.runtime.TickInventoryReload();
    BzExpectSaved(shop.Seller(), shop.sellerId);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageCurrencyCrystals, kGilId) == 100);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, world.gear.repairItem) == 10 - std::max(1U, world.gear.repairItemQuantity));
    for (const auto id : { shop.sellerId, shop.buyerId })
    {
        CHECK(shop.runtime.Sessions().GetSession(id)->airshipInventoryStatus == AirshipInventoryStatus::Current);
        CHECK(CountOpcode(shop.runtime.DrainPendingSessionSends(id), bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
    }
    const auto settledOwner  = shop.Seller();
    const auto settledWorker = shop.Buyer();
    shop.runtime.TickInventoryReload();
    world.Ready(false, false);
    BzExpectUnchanged(settledOwner, shop.Seller());
    BzExpectUnchanged(settledWorker, shop.Buyer());
}

TEST_CASE("Player repair real sol2 spec passes for the request and Bazaar flows", "[map][inventory][repair][lua][database][map-runtime-bazaar]")
{
    sol::state spec;
    spec.open_libraries(sol::lib::base, sol::lib::table, sol::lib::string, sol::lib::math);
    auto                               fixture = spec.create_named_table("repairFixture");
    std::unique_ptr<PlayerRepairWorld> world;
    fixture.set_function("newWorld", [&](bool equipped, std::uint32_t gil, bool eligible, std::uint16_t level, const std::string& setup)
                         {
                             world = std::make_unique<PlayerRepairWorld>(equipped, gil, eligible, level, setup);
                         });
    const auto resultTable = [&](const MapRuntimeResult& result)
    {
        auto        out       = spec.create_table();
        std::size_t work      = 0;
        std::size_t inventory = 0;
        for (const auto& packet : result.clientSends)
        {
            work += HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) ? 1 : 0;
            inventory += HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryBeginChange) ? 1 : 0;
        }
        out["workPackets"]      = work;
        out["inventoryPackets"] = inventory;
        out["error"]            = world->host.GetGlobalString("repairProbeError").value_or("");
        return out;
    };
    fixture.set_function("mode", [&](std::int32_t mode, bool string, bool extra)
                         {
                             auto result = world->Mode(mode, string, extra);
                             // The mode publication is queued for the owner's session, not returned inline.
                             auto queued = world->shop->runtime.DrainPendingSessionSends(world->shop->sellerId);
                             result.clientSends.insert(result.clientSends.end(), queued.begin(), queued.end());
                             auto        out               = resultTable(result);
                             std::size_t repairTypePackets = 0;
                             if (!string && !extra && mode >= 0 && mode <= 3)
                             {
                                 const std::array values   = { bahamut::protocol::map::MakeSetActorPropertyByte(bahamut::hash::MurmurHash2("charaWork.eventSave.repairType"), static_cast<std::uint8_t>(mode)) };
                                 const auto       expected = bahamut::protocol::map::BuildSetActorPropertyValuesPacket(world->shop->sellerId, "charaWork/bazaar", values);
                                 REQUIRE(expected);
                                 repairTypePackets = static_cast<std::size_t>(std::count_if(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                                                                                            {
                                                                                                return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) && packet.payload == expected->payload;
                                                                                            }));
                             }
                             out["repairTypePackets"] = repairTypePackets;
                             return out;
                         });
    fixture.set_function("list", [&](std::uint32_t reward, bool item, bool bad)
                         {
                             return resultTable(world->List(reward, item, bad));
                         });
    fixture.set_function("ready", [&](bool badIdentity, bool failSave)
                         {
                             return resultTable(world->Ready(badIdentity, failSave));
                         });
    fixture.set_function("badReady", [&]
                         {
                             return resultTable(world->Ready(false, false, true));
                         });
    fixture.set_function("withdraw", [&]
                         {
                             const auto result = world->Start(world->shop->sellerId, kUndealCommand, world->listedWithdraw);
                             BzExpectSaved(world->shop->Seller(), world->shop->sellerId);
                             return resultTable(result);
                         });
    fixture.set_function("snapshot", [&]
                         {
                             auto        result          = spec.create_table();
                             const auto& owner           = world->shop->Seller();
                             const auto& worker          = world->shop->Buyer();
                             result["mode"]              = owner.bazaar.repairType;
                             result["listings"]          = BzPack(owner, kCharacterItemPackageBazaar).items.size();
                             result["ownerGil"]          = BzTotalOf(owner, kCharacterItemPackageCurrencyCrystals, kGilId);
                             result["workerGil"]         = BzTotalOf(worker, kCharacterItemPackageCurrencyCrystals, kGilId);
                             result["workerMaterial"]    = BzTotalOf(worker, kCharacterItemPackageNormal, world->gear.repairItem);
                             result["workerReward"]      = BzTotalOf(worker, kCharacterItemPackageNormal, kStackItem);
                             result["maximum"]           = world->gear.durability;
                             result["materialCost"]      = std::max(1U, world->gear.repairItemQuantity);
                             result["failedSaveReached"] = world->failedSaveReached;
                             std::uint32_t durability    = 0;
                             for (const auto& package : owner.itemPackages)
                             {
                                 for (const auto& item : package.items)
                                 {
                                     if (item.itemId == world->gear.itemId && item.modifiers)
                                     {
                                         durability = item.modifiers->durability;
                                     }
                                 }
                             }
                             result["durability"] = durability;
                             return result;
                         });
    const auto path   = ProjectScriptsRoot().parent_path() / "src/test/tests/fixtures/lua/player_repair_requests.lua";
    const auto loaded = spec.safe_script_file(path.string(), sol::script_pass_on_error);
    if (!loaded.valid())
    {
        const sol::error error = loaded;
        FAIL(error.what());
    }
    world.reset();
}

namespace
{

// The zone registry with the Limsa market ward, which takes the low Bazaar tax.
ZoneRegistry BzWardRegistry()
{
    auto zones  = MakeZoneRegistry();
    auto ward   = MakeZone(134);
    ward.isWard = true;
    REQUIRE(zones.AddZone(ward) == ZoneRegistryError::None);
    return zones;
}

// Makes the seller a market ward seller of the Limsa search.
void BzStandInWards(Shop& shop)
{
    auto* session                              = shop.runtime.Sessions().GetSession(shop.sellerId);
    session->zoneId                            = 134;
    session->character->currentPrivateArea     = std::nullopt;
    session->character->currentPrivateAreaType = 0;
    session->character->vars.push_back({ "marketDistrict", 2, 0 });
    // Deal told the zone about the seller sign.
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.sellerId));
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
}

struct BzSearchRow
{
    std::uint64_t listingId       = 0;
    std::uint32_t price           = 0;
    std::uint32_t listingQuantity = 0;
    bool          setSale         = false;
};

std::vector<bahamut::protocol::SubPacket> BzSearchBuy(Shop& shop, std::uint32_t session, const BzSearchRow& row, std::uint32_t quantity, bool opened = true)
{
    auto* requester = shop.runtime.Sessions().GetSession(session);
    REQUIRE(requester);
    requester->localVars.erase("itemSearchZone");
    if (opened)
    {
        requester->localVars["itemSearchZone"] = requester->zoneId;
    }
    std::vector<std::uint8_t> payload(0x40, 0);
    const auto                write = [&](std::size_t offset, std::uint64_t value, std::size_t width)
    {
        for (std::size_t i = 0; i != width; ++i)
        {
            payload[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
        }
    };
    write(0x00, row.listingId, 8);
    write(0x08, kStackItem, 4);
    write(0x10, row.price, 4);
    write(0x14, row.listingQuantity, 4);
    write(0x18, quantity, 4);
    write(0x1C, row.setSale ? 1 : 0, 1);
    write(0x1D, 1, 1);
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(0x01DE, session, payload);
    REQUIRE(packet);
    const auto result = ProcessClientPacket(shop.runtime, *packet);
    REQUIRE(result.Succeeded());
    return result.clientSends;
}

// A refusal is one message line and then the search close.
void BzExpectSearchRefusal(const std::vector<bahamut::protocol::SubPacket>& sends, std::uint16_t textId)
{
    REQUIRE(sends.size() == 2U);
    CHECK(sends[0].GameOpcode() == std::uint16_t{ 0x0166 });
    CHECK((sends[0].payload[4] | (sends[0].payload[5] << 8)) == textId);
    CHECK(sends[1].GameOpcode() == std::uint16_t{ 0x01E1 });
}

} // namespace

TEST_CASE("Item search direct purchase charges the buyer a fee and closes the search", "[map][bazaar][search][item-search][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Search Vendor", 200, { BzItem(0, kStackItem, 10) }), BzSeed("Search Shopper", 10000, {}), BzWardRegistry());
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 5, 1000), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 5, 1000)).applied);
               });
    const BzSearchRow row{ shop.DisplayedId(kCharacterItemPackageBazaar, 0), 5000, 5 };

    // Refused while the seller is outside the wards.
    static_cast<void>(shop.runtime.DrainPendingSessionSends(shop.buyerId));
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 2), 25111);
    BzStandInWards(shop);
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, { row.listingId + 1000, 5000, 5 }, 2), 25111);
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, { row.listingId, 4999, 5 }, 2), 25111);
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 0), 25111);
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 6), 25111);
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.sellerId, row, 2), 25111);
    CHECK(BzGil(shop.Buyer()) == 10000);
    CHECK(BzGil(shop.Seller()) == 200);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 5);

    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 2, false), 25111);

    const auto sends = BzSearchBuy(shop, shop.buyerId, row, 2);
    REQUIRE(sends.size() > 1U);
    CHECK(sends.back().GameOpcode() == std::uint16_t{ 0x01E1 });
    CHECK(CountOpcode(sends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U);
    CHECK(BzGil(shop.Buyer()) == 7900);
    CHECK(BzGil(shop.Seller()) == 2100);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 2);
    CHECK(BzTotalOf(shop.Seller(), kCharacterItemPackageBazaar, kStackItem) == 3);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);

    // The same request again echoes a row that no longer exists.
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 2), 25111);
    CHECK(BzGil(shop.Buyer()) == 7900);
    shop.Finish();
}

TEST_CASE("Item search direct purchase takes the fee and the tax from a ward sale", "[map][bazaar][search][item-search][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Search Dealer", 200, { BzItem(0, kStackItem, 1) }), BzSeed("Search Patron", 20000, {}), BzWardRegistry());
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 12, 1, 10000), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 12, 1, 10000)).applied);
               });
    BzStandInWards(shop);
    const BzSearchRow row{ shop.DisplayedId(kCharacterItemPackageBazaar, 0), 10000, 1 };

    const auto sends = BzSearchBuy(shop, shop.buyerId, row, 1);
    REQUIRE(sends.size() > 1U);
    CHECK(BzGil(shop.Buyer()) == 20000 - 10500);
    CHECK(BzGil(shop.Seller()) == 200 + 9500);
    CHECK(BzGil(shop.Buyer()) + BzGil(shop.Seller()) == 20200 - 1000);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

TEST_CASE("Item search direct purchase caps the fee and sells a lot only whole", "[map][bazaar][search][item-search][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries     = BzCatalog();
    const std::uint32_t gil = GENERATE(103999U, 104001U);
    Shop                shop(lua, BzSeed("Search Lot", 200, { BzItem(0, kStackItem, 5) }), BzSeed("Search Rich", gil, {}), BzWardRegistry());
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 13, 5, 100000), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 13, 5, 100000)).applied);
               });
    BzStandInWards(shop);
    const BzSearchRow row{ shop.DisplayedId(kCharacterItemPackageBazaar, 0), 100000, 5, true };

    BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 2), 25111);
    const auto sends = BzSearchBuy(shop, shop.buyerId, row, 5);
    if (gil < 104000U)
    {
        BzExpectSearchRefusal(sends, 40252);
        CHECK(BzGil(shop.Buyer()) == gil);
        CHECK(BzGil(shop.Seller()) == 200);
    }
    else
    {
        CHECK(BzGil(shop.Buyer()) == 1);
        CHECK(BzGil(shop.Seller()) == 95200);
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
        CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 5);
    }
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

TEST_CASE("Item search direct purchase refusals and repeats move no gil or items", "[map][bazaar][search][item-search][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();

    const auto                          capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    std::vector<CharacterInventoryItem> bag;
    std::uint32_t                       buyerGil = 10000;
    bool                                poor     = false;
    bool                                full     = false;
    SECTION("not enough gil for the price and fee")
    {
        buyerGil = 1049;
        poor     = true;
    }
    SECTION("full bag")
    {
        REQUIRE(capacity);
        bag.assign(*capacity, BzItem(0, kGearItem, 1));
        full = true;
    }
    SECTION("listing already sold")
    {
        buyerGil = 1050;
    }

    Shop shop(lua, BzSeed("Search Single", 200, { BzItem(0, kStackItem, 1) }), BzSeed("Search Checker", buyerGil, bag));
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 11, 1, 1000), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 11, 1, 1000)).applied);
               });
    BzStandInWards(shop);
    const BzSearchRow row{ shop.DisplayedId(kCharacterItemPackageBazaar, 0), 1000, 1 };
    const auto        sellerBefore = shop.Seller();
    const auto        buyerBefore  = shop.Buyer();

    // Nobody buys their own listing.
    BzExpectSearchRefusal(BzSearchBuy(shop, shop.sellerId, row, 1), 25111);
    BzExpectUnchanged(sellerBefore, shop.Seller());

    const auto sends = BzSearchBuy(shop, shop.buyerId, row, 1);
    if (poor || full)
    {
        BzExpectSearchRefusal(sends, poor ? 40252 : 25111);
        BzExpectUnchanged(sellerBefore, shop.Seller());
        BzExpectUnchanged(buyerBefore, shop.Buyer());
    }
    else
    {
        CHECK(BzGil(shop.Buyer()) == 0);
        CHECK(BzGil(shop.Seller()) == 1100);
        CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 1);
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
        CHECK(BzPack(shop.Seller(), kCharacterItemPackageNormal).items.empty());
        const auto sellerAfter = shop.Seller();
        const auto buyerAfter  = shop.Buyer();
        BzExpectSearchRefusal(BzSearchBuy(shop, shop.buyerId, row, 1), 25111);
        BzExpectUnchanged(sellerAfter, shop.Seller());
        BzExpectUnchanged(buyerAfter, shop.Buyer());
    }
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(shop.Seller(), shop.sellerId);
    shop.Finish();
}

TEST_CASE("Item search direct purchase sells one listing to one of two buyers", "[map][bazaar][search][item-search][database][map-runtime-bazaar]")
{
    FakeMapLuaRuntime lua;
    lua.itemDataEntries = BzCatalog();
    Shop shop(lua, BzSeed("Search Contested", 200, { BzItem(0, kStackItem, 1) }), BzSeed("Search Early", 5000, {}));
    auto rival = bahamut::test::TestChar::Create(BzSeed("Search Late", 5000, {}));
    REQUIRE(rival.Error().empty());
    shop.Login(rival.CharacterId());
    BzDispatch(lua, shop, shop.sellerId, kDealCommand, shop.DealParams(0, 11, 1, 1000), [&](const auto& handler)
               {
                   REQUIRE(handler(BzDealRequest(shop.sellerId, 0, 11, 1, 1000)).applied);
               });
    BzStandInWards(shop);
    static_cast<void>(shop.runtime.DrainPendingSessionSends(rival.CharacterId()));
    const BzSearchRow row{ shop.DisplayedId(kCharacterItemPackageBazaar, 0), 1000, 1 };
    const auto&       late       = *shop.runtime.Sessions().GetSession(rival.CharacterId())->character;
    const auto        lateBefore = late;

    CHECK(BzSearchBuy(shop, shop.buyerId, row, 1).back().GameOpcode() == std::uint16_t{ 0x01E1 });
    static_cast<void>(shop.runtime.DrainPendingSessionSends(rival.CharacterId()));
    BzExpectSearchRefusal(BzSearchBuy(shop, rival.CharacterId(), row, 1), 25111);

    CHECK(BzGil(shop.Buyer()) == 3950);
    CHECK(BzTotalOf(shop.Buyer(), kCharacterItemPackageNormal, kStackItem) == 1);
    CHECK(BzGil(shop.Seller()) == 1100);
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageBazaar).items.empty());
    CHECK(BzPack(shop.Seller(), kCharacterItemPackageNormal).items.empty());
    BzExpectUnchanged(lateBefore, late);
    BzExpectSaved(shop.Buyer(), shop.buyerId);
    BzExpectSaved(late, rival.CharacterId());
    BzExpectSaved(shop.Seller(), shop.sellerId);

    for (const auto& package : late.itemPackages)
    {
        for (const auto& item : package.items)
        {
            rival.TrackServerItemIdForCleanup(item.serverItemId);
        }
    }
    shop.Finish();
    REQUIRE(rival.Cleanup());
}

TEST_CASE("Retainer search star follows the listing on the summoned retainer", "[map][bazaar][retainer][search][item-search][lua][sol2][database][map-runtime-bazaar]")
{
    bahamut::lua::LuaHost host(ProjectScriptsRoot());
    REQUIRE(host.StartupSucceeded());
    LuaHostMapRuntime  lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{}, BzCatalog());
    Shop               shop(lua, BzSeed("Star Seller", 200, {}), BzSeed("Star Bystander", 0, {}));
    RetainerBazaarRows retainer(shop);
    const auto         start = BuildEventStartPacket(shop.sellerId, retainer.actor, retainer.actor, 0x410, 0x510, 3, "talkDefault", { 0x0F });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(shop.runtime, *start).Succeeded());

    // The star flags among a request's replies and the session's queued sends.
    bool       published = false;
    const auto stars     = [&](std::vector<bahamut::protocol::SubPacket> sends)
    {
        const auto pending = shop.runtime.DrainPendingSessionSends(shop.sellerId);
        sends.insert(sends.end(), pending.begin(), pending.end());
        published = false;
        std::vector<std::uint32_t> flags;
        for (const auto& packet : sends)
        {
            published = published || packet.GameOpcode() == std::uint16_t{ 0x016D };
            if (packet.GameOpcode() == std::uint16_t{ 0x018E })
            {
                CHECK(packet.header.sourceId == retainer.actor);
                REQUIRE(packet.payload.size() == 8U);
                CHECK(ReadUInt32At(packet.payload, 4) == 0U);
                flags.push_back(ReadUInt32At(packet.payload, 0));
            }
        }
        return flags;
    };
    const auto answer = [&](const std::vector<std::uint8_t>& params)
    {
        const auto packet = BuildEventUpdatePacket(shop.sellerId, retainer.actor, 0x410, 0x510, 0, 3, params);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(shop.runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        return stars(result.clientSends);
    };
    const auto search = [&](std::uint32_t itemId)
    {
        std::vector<std::uint8_t> payload(8, 0);
        for (std::size_t i = 0; i != 4; ++i)
        {
            payload[i] = static_cast<std::uint8_t>(itemId >> (8 * i));
        }
        const auto packet = bahamut::protocol::MakeGameMessageSubPacket(0x01D7, shop.sellerId, payload);
        REQUIRE(packet);
        auto* requester = shop.runtime.Sessions().GetSession(shop.sellerId);
        REQUIRE(requester);
        requester->localVars["itemSearchZone"] = requester->zoneId;
        return stars(ProcessClientPacket(shop.runtime, *packet).clientSends);
    };
    using Flags = std::vector<std::uint32_t>;

    answer(LuaNumberTail(2));
    answer(LuaNumberTail(0));
    CHECK(search(kStackItem) == Flags{});

    const bool loseReply = GENERATE(false, true);
    CAPTURE(loseReply);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase faults(BzSeed("Star Faults", 0, {}));
    if (loseReply)
    {
        faults.db.onNextCommit([]
                               {
                               },
                               true);
    }
    CHECK(answer(RetainerSaleParams(retainer.actor, 12, 4, 25)) == Flags{ 1 });
    // Only an acknowledged save publishes the packages.
    CHECK(published != loseReply);
    answer(LuaNumberTail(0));
    CHECK(search(kStackItem) == Flags{ 1 });
    CHECK(search(kGearItem) == Flags{ 0 });
    CHECK(search(kGearItem) == Flags{});
    CHECK(search(kStackItem) == Flags{ 1 });
    // A failed read keeps this item's star and clears an earlier item's.
    faults.db.onFailureOnce(std::string(kSelectRetainerRowSql), 2013U);
    CHECK(search(kStackItem) == Flags{});
    faults.db.onFailureOnce(std::string(kSelectRetainerRowSql), 2013U);
    CHECK(search(kGearItem) == Flags{ 0 });
    CHECK(search(kStackItem) == Flags{ 1 });
    // An unknown item changes nothing.
    CHECK(search(999) == Flags{});

    const auto item = BzPack(retainer.Read(), kCharacterItemPackageBazaar).items.front();
    CHECK(answer(RetainerWithdrawalParams(retainer.actor, item, item.serverItemId)) == Flags{ 0 });
    CHECK(shop.runtime.DrainPendingSessionSends(shop.buyerId).empty());
}
