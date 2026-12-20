#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "common/db/fake_database.h"

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "character/chara_make_handler.h"
#include "db/database.h"
#include "harness/test_char.h"
#include "inventory/item_operations.h"
#include "inventory/item_package.h"
#include "inventory/retainer_storage.h"
#include "parameter_data.h"
#include "session_lifecycle.h"

namespace
{

using namespace bahamut::map;
using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

constexpr std::uint32_t kStackableItem = 10007005U;
constexpr std::uint32_t kOtherItem     = 10007006U;
constexpr std::uint32_t kGearItem      = 4070001U;
constexpr std::uint32_t kGilItem       = 1000001U;
constexpr std::uint64_t kIdBase        = 0x6400000000ULL;
constexpr std::uint32_t kPlayerId      = 100U;
constexpr std::uint32_t kRetainerId    = 7U;

// Plan, save and apply in one call, as the runtime does in three steps.
RetainerTransferTransaction ExecuteRetainerTransfer(
    CharacterCore&                 player,
    RetainerStorage&               retainer,
    const RetainerTransferRequest& request)
{
    RetainerTransferTransaction transaction = PlanRetainerTransfer(player, retainer, request);
    if (!transaction.planned)
    {
        return transaction;
    }

    static_cast<void>(SaveRetainerTransfer(transaction));
    ApplyRetainerTransfer(player, retainer, transaction);
    return transaction;
}

CharacterInventoryItem MakeItem(std::uint64_t id, std::uint32_t itemId, std::uint32_t quantity, std::uint8_t quality = 1)
{
    CharacterInventoryItem item;
    item.serverItemId = id;
    item.itemId       = itemId;
    item.quantity     = quantity;
    item.quality      = quality;
    return item;
}

CharacterCore MakePlayer(std::vector<CharacterInventoryItem> normal, std::vector<CharacterInventoryItem> currency = {})
{
    CharacterCore player;
    player.id                             = kPlayerId;
    player.nextGeneratedServerItemIdFloor = kIdBase + 1000;
    player.itemPackages.push_back({ kCharacterItemPackageNormal, std::move(normal) });
    player.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, std::move(currency) });
    player.itemPackages.push_back({ kCharacterItemPackageBazaar, {} });
    return player;
}

RetainerStorage MakeRetainer(std::vector<CharacterInventoryItem> normal, std::vector<CharacterInventoryItem> currency = {})
{
    RetainerStorage retainer;
    retainer.retainerId = kRetainerId;
    retainer.itemPackages.push_back({ kCharacterItemPackageNormal, std::move(normal) });
    retainer.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, std::move(currency) });
    retainer.itemPackages.push_back({ kCharacterItemPackageBazaar, {} });
    return retainer;
}

RetainerTransferRequest MakeRequest(
    RetainerTransferDirection     direction,
    std::uint16_t                 packageId,
    std::uint16_t                 slot,
    const CharacterInventoryItem& item,
    std::uint32_t                 quantity,
    std::uint32_t                 maxStack = 99,
    bool                          isRare   = false)
{
    RetainerTransferRequest request;
    request.direction    = direction;
    request.packageId    = packageId;
    request.slot         = slot;
    request.serverItemId = item.serverItemId;
    request.quantity     = quantity;
    request.catalog      = { item.itemId, maxStack, isRare };
    return request;
}

bool SameItems(const CharacterItemPackage& left, const CharacterItemPackage& right)
{
    if (left.packageId != right.packageId || left.items.size() != right.items.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < left.items.size(); ++index)
    {
        const CharacterInventoryItem& a = left.items[index];
        const CharacterInventoryItem& b = right.items[index];
        if (a.serverItemId != b.serverItemId || a.itemId != b.itemId || a.quantity != b.quantity || a.quality != b.quality)
        {
            return false;
        }
    }
    return true;
}

bool SamePackages(const std::vector<CharacterItemPackage>& left, const std::vector<CharacterItemPackage>& right, std::initializer_list<std::uint16_t> ids)
{
    for (const std::uint16_t id : ids)
    {
        const auto a = std::find_if(left.begin(), left.end(), [id](const auto& package)
                                    {
                                        return package.packageId == id;
                                    });
        const auto b = std::find_if(right.begin(), right.end(), [id](const auto& package)
                                    {
                                        return package.packageId == id;
                                    });
        if (a == left.end() || b == right.end() || !SameItems(*a, *b))
        {
            return false;
        }
    }
    return true;
}

const CharacterItemPackage& PackageOf(const std::vector<CharacterItemPackage>& packages, std::uint16_t id)
{
    return *std::find_if(packages.begin(), packages.end(), [id](const auto& package)
                         {
                             return package.packageId == id;
                         });
}

// A retainer with a full Normal package of distinct items.
RetainerStorage MakeFullRetainer()
{
    std::vector<CharacterInventoryItem> items;
    for (std::uint32_t index = 0; index < 150; ++index)
    {
        items.push_back(MakeItem(kIdBase + 5000 + index, 20000000U + index, 1));
    }
    return MakeRetainer(std::move(items));
}

} // namespace

TEST_CASE("retainer packages have their own capacities", "[map][retainer][retainer-storage]")
{
    CHECK(GetRetainerItemPackageCapacity(kCharacterItemPackageNormal) == 150);
    CHECK(GetRetainerItemPackageCapacity(kCharacterItemPackageCurrencyCrystals) == 320);
    CHECK(GetRetainerItemPackageCapacity(kCharacterItemPackageBazaar) == 10);
    CHECK_FALSE(GetRetainerItemPackageCapacity(kCharacterItemPackageKeyItems).has_value());
    CHECK_FALSE(GetRetainerItemPackageCapacity(kCharacterItemPackageLoot).has_value());
    CHECK_FALSE(GetRetainerItemPackageCapacity(kCharacterItemPackageMeldRequest).has_value());
    CHECK_FALSE(GetRetainerItemPackageCapacity(kCharacterItemPackageEquipment).has_value());
    CHECK(GetCharacterItemPackageCapacity(kCharacterItemPackageNormal) == 200);
}

TEST_CASE("an entrusted partial stack splits into a new instance", "[map][retainer][retainer-storage]")
{
    const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40), MakeItem(kIdBase + 2, kOtherItem, 3) });
    const RetainerStorage retainer    = MakeRetainer({});
    const auto            request     = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 15);
    const auto            transaction = PlanRetainerTransfer(player, retainer, request);

    REQUIRE(transaction.planned);
    REQUIRE(transaction.playerAfter.items.size() == 2);
    CHECK(transaction.playerAfter.items[0].quantity == 25);
    CHECK(transaction.playerAfter.items[0].serverItemId == kIdBase + 1);
    REQUIRE(transaction.retainerAfter.items.size() == 1);
    CHECK(transaction.retainerAfter.items[0].quantity == 15);
    CHECK(transaction.retainerAfter.items[0].itemId == kStackableItem);
    CHECK(transaction.retainerAfter.items[0].serverItemId == kIdBase + 1000);
    CHECK(transaction.playerNextItemIdFloor == kIdBase + 1001);

    REQUIRE(transaction.playerChanges.size() == 1);
    CHECK(transaction.playerChanges[0].kind == ItemChangeKind::UpdateItemQuantity);
    CHECK(transaction.playerChanges[0].expectedQuantity == 40);
    REQUIRE(transaction.retainerChanges.size() == 1);
    CHECK(transaction.retainerChanges[0].kind == ItemChangeKind::AddItem);
    CHECK(transaction.retainerChanges[0].slot == 0);

    // Planning leaves the inputs alone.
    CHECK(player.itemPackages[0].items[0].quantity == 40);
    CHECK(retainer.itemPackages[0].items.empty());
}

TEST_CASE("a whole stack keeps its instance and compacts the source", "[map][retainer][retainer-storage]")
{
    const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40), MakeItem(kIdBase + 2, kOtherItem, 3), MakeItem(kIdBase + 3, kGearItem, 1) });
    const RetainerStorage retainer    = MakeRetainer({});
    const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 40));

    REQUIRE(transaction.planned);
    REQUIRE(transaction.retainerAfter.items.size() == 1);
    CHECK(transaction.retainerAfter.items[0].serverItemId == kIdBase + 1);
    CHECK(transaction.retainerAfter.items[0].quantity == 40);
    REQUIRE(transaction.playerAfter.items.size() == 2);
    CHECK(transaction.playerAfter.items[0].serverItemId == kIdBase + 2);
    CHECK(transaction.playerAfter.items[1].serverItemId == kIdBase + 3);
    CHECK(transaction.playerNextItemIdFloor == player.nextGeneratedServerItemIdFloor);

    REQUIRE(transaction.playerChanges.size() == 3);
    CHECK(transaction.playerChanges[0].kind == ItemChangeKind::RemoveItem);
    CHECK(transaction.playerChanges[0].expectedQuantity == 40);
    CHECK(transaction.playerChanges[0].unlinkEquipmentReferences);
    CHECK(transaction.playerChanges[1].kind == ItemChangeKind::UpdateItemSlot);
    CHECK(transaction.playerChanges[1].slot == 0);
    CHECK(transaction.playerChanges[1].item.serverItemId == kIdBase + 2);
    CHECK(transaction.playerChanges[2].slot == 1);
    REQUIRE(transaction.retainerChanges.size() == 1);
    CHECK(transaction.retainerChanges[0].kind == ItemChangeKind::AttachItem);
}

TEST_CASE("stacks merge where the catalog stack limit allows", "[map][retainer][retainer-storage]")
{
    SECTION("a partial transfer fills the existing stack and splits the rest")
    {
        const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
        const RetainerStorage retainer    = MakeRetainer({ MakeItem(kIdBase + 50, kStackableItem, 90) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 20));

        REQUIRE(transaction.planned);
        REQUIRE(transaction.retainerAfter.items.size() == 2);
        CHECK(transaction.retainerAfter.items[0].quantity == 99);
        CHECK(transaction.retainerAfter.items[1].quantity == 11);
        CHECK(transaction.retainerAfter.items[1].serverItemId == kIdBase + 1000);
        CHECK(transaction.playerAfter.items[0].quantity == 20);
        REQUIRE(transaction.retainerChanges.size() == 2);
        CHECK(transaction.retainerChanges[0].kind == ItemChangeKind::UpdateItemQuantity);
        CHECK(transaction.retainerChanges[0].expectedQuantity == 90);
        CHECK(transaction.retainerChanges[1].kind == ItemChangeKind::AddItem);
    }

    SECTION("a whole stack that fits merges away and creates no instance")
    {
        const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 5) });
        const RetainerStorage retainer    = MakeRetainer({ MakeItem(kIdBase + 50, kStackableItem, 10) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 5));

        REQUIRE(transaction.planned);
        CHECK(transaction.playerAfter.items.empty());
        REQUIRE(transaction.retainerAfter.items.size() == 1);
        CHECK(transaction.retainerAfter.items[0].quantity == 15);
        CHECK(transaction.playerNextItemIdFloor == player.nextGeneratedServerItemIdFloor);
        REQUIRE(transaction.playerChanges.size() == 1);
        CHECK(transaction.playerChanges[0].kind == ItemChangeKind::RemoveItem);
        REQUIRE(transaction.removedItems.size() == 1);
        CHECK(transaction.removedItems[0].serverItemId == kIdBase + 1);
        CHECK(transaction.removedItems[0].quantity == 5);
    }

    SECTION("a whole stack that merges partly removes its source and creates the remainder")
    {
        const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
        const RetainerStorage retainer    = MakeRetainer({ MakeItem(kIdBase + 50, kStackableItem, 90) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 40));

        REQUIRE(transaction.planned);
        REQUIRE(transaction.retainerAfter.items.size() == 2);
        CHECK(transaction.retainerAfter.items[0].quantity == 99);
        CHECK(transaction.retainerAfter.items[1].quantity == 31);
        CHECK(transaction.retainerAfter.items[1].serverItemId == kIdBase + 1000);
        REQUIRE(transaction.removedItems.size() == 1);
        CHECK(transaction.removedItems[0].serverItemId == kIdBase + 1);
    }

    SECTION("a split or a moved instance removes nothing")
    {
        const CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
        const RetainerStorage retainer = MakeRetainer({});
        CHECK(PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 15)).removedItems.empty());
        CHECK(PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 40)).removedItems.empty());
    }

    SECTION("a different quality does not merge")
    {
        const CharacterCore   player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 5, 1) });
        const RetainerStorage retainer    = MakeRetainer({ MakeItem(kIdBase + 50, kStackableItem, 10, 2) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 5));

        REQUIRE(transaction.planned);
        CHECK(transaction.retainerAfter.items.size() == 2);
        CHECK(transaction.retainerAfter.items[1].serverItemId == kIdBase + 1);
    }
}

TEST_CASE("gil moves between the crystals-and-gil packages", "[map][retainer][retainer-storage]")
{
    const auto gil = [](std::uint64_t id, std::uint32_t quantity)
    {
        return MakeItem(id, kGilItem, quantity);
    };

    SECTION("a partial entrust creates the retainer's gil row")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, 5000) });
        const RetainerStorage retainer    = MakeRetainer({});
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, player.itemPackages[1].items[0], 1200, 0));

        REQUIRE(transaction.planned);
        CHECK(transaction.playerAfter.items[0].quantity == 3800);
        REQUIRE(transaction.retainerAfter.items.size() == 1);
        CHECK(transaction.retainerAfter.items[0].quantity == 1200);
        CHECK(transaction.retainerAfter.items[0].serverItemId == kIdBase + 1000);
    }

    SECTION("a retrieve adds to the player's row")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, 3800) });
        const RetainerStorage retainer    = MakeRetainer({}, { gil(kIdBase + 60, 1200) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Retrieve, kCharacterItemPackageCurrencyCrystals, 0, retainer.itemPackages[1].items[0], 1200, 0));

        REQUIRE(transaction.planned);
        CHECK(transaction.playerAfter.items[0].quantity == 5000);
        CHECK(transaction.retainerAfter.items.empty());
        REQUIRE(transaction.playerChanges.size() == 1);
        CHECK(transaction.playerChanges[0].kind == ItemChangeKind::UpdateItemQuantity);
        CHECK(transaction.playerChanges[0].expectedQuantity == 3800);
    }

    SECTION("the item's stack limit refuses an overflow and leaves both sides unchanged")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, 900) });
        const RetainerStorage retainer    = MakeRetainer({}, { gil(kIdBase + 60, 200) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Retrieve, kCharacterItemPackageCurrencyCrystals, 0, retainer.itemPackages[1].items[0], 200, 1000));

        CHECK_FALSE(transaction.planned);
        CHECK(transaction.error == RetainerTransferError::StackLimit);
        CHECK(transaction.playerChanges.empty());
        CHECK(transaction.retainerChanges.empty());
    }
}

TEST_CASE("refused transfers name their reason and write nothing", "[map][retainer][retainer-storage]")
{
    const auto refused = [](const CharacterCore& player, const RetainerStorage& retainer, const RetainerTransferRequest& request)
    {
        const auto transaction = PlanRetainerTransfer(player, retainer, request);
        CHECK_FALSE(transaction.planned);
        CHECK(transaction.playerChanges.empty());
        CHECK(transaction.retainerChanges.empty());
        return transaction.error;
    };

    const CharacterInventoryItem stack  = MakeItem(kIdBase + 1, kStackableItem, 10);
    const CharacterCore          player = MakePlayer({ stack });

    SECTION("insufficient quantity")
    {
        CHECK(refused(player, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 11)) == RetainerTransferError::InsufficientQuantity);
    }

    SECTION("zero quantity")
    {
        CHECK(refused(player, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 0)) == RetainerTransferError::InvalidRequest);
    }

    SECTION("a stale slot cannot move the item that compacted into it")
    {
        CharacterInventoryItem other = stack;
        other.serverItemId           = kIdBase + 2;
        CHECK(refused(player, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, other, 5)) == RetainerTransferError::StaleSource);
        CHECK(refused(player, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 3, stack, 5)) == RetainerTransferError::StaleSource);
    }

    SECTION("an Exclusive item is refused on entrust only")
    {
        auto entrust                = MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 5);
        entrust.catalog.isExclusive = true;
        CHECK(refused(player, MakeRetainer({}), entrust) == RetainerTransferError::Exclusive);

        auto retrieve                = MakeRequest(RetainerTransferDirection::Retrieve, 0, 0, stack, 5);
        retrieve.catalog.isExclusive = true;
        const auto transaction       = PlanRetainerTransfer(MakePlayer({}), MakeRetainer({ stack }), retrieve);
        CHECK(transaction.planned);
        CHECK(transaction.error == RetainerTransferError::None);
    }

    SECTION("a catalog entry for another item")
    {
        auto request           = MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 5);
        request.catalog.itemId = kOtherItem;
        CHECK(refused(player, MakeRetainer({}), request) == RetainerTransferError::InvalidRequest);
    }

    SECTION("bazaar, meld, loot, key item and equipment packages never move")
    {
        for (const std::uint16_t packageId : { kCharacterItemPackageBazaar,
                                               kCharacterItemPackageMeldRequest,
                                               kCharacterItemPackageLoot,
                                               kCharacterItemPackageKeyItems,
                                               kCharacterItemPackageEquipment })
        {
            INFO(packageId);
            CharacterCore withBazaar = player;
            withBazaar.itemPackages.push_back({ packageId, { MakeItem(kIdBase + 9, kStackableItem, 1) } });
            CHECK(refused(withBazaar, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, packageId, 0, MakeItem(kIdBase + 9, kStackableItem, 1), 1)) == RetainerTransferError::PackageNotTransferable);
            CHECK(refused(withBazaar, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Retrieve, packageId, 0, MakeItem(kIdBase + 9, kStackableItem, 1), 1)) == RetainerTransferError::PackageNotTransferable);
        }
    }

    SECTION("a full retainer package")
    {
        const RetainerStorage full = MakeFullRetainer();
        CHECK(refused(player, full, MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 10)) == RetainerTransferError::Full);
        CHECK(refused(player, full, MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 4)) == RetainerTransferError::Full);
    }

    SECTION("a full retainer package still takes a merge")
    {
        RetainerStorage full          = MakeFullRetainer();
        full.itemPackages[0].items[0] = MakeItem(kIdBase + 5000, kStackableItem, 50);
        const auto transaction        = PlanRetainerTransfer(player, full, MakeRequest(RetainerTransferDirection::Entrust, 0, 0, stack, 10));
        CHECK(transaction.planned);
        CHECK(transaction.retainerAfter.items.size() == 150);
        CHECK(transaction.retainerAfter.items[0].quantity == 60);
    }

    SECTION("a full player package on retrieve")
    {
        std::vector<CharacterInventoryItem> items;
        for (std::uint32_t index = 0; index < 200; ++index)
        {
            items.push_back(MakeItem(kIdBase + 5000 + index, 20000000U + index, 1));
        }
        const CharacterCore   fullPlayer = MakePlayer(std::move(items));
        const RetainerStorage retainer   = MakeRetainer({ stack });
        CHECK(refused(fullPlayer, retainer, MakeRequest(RetainerTransferDirection::Retrieve, 0, 0, stack, 5)) == RetainerTransferError::Full);
    }

    SECTION("a rare item the destination already holds")
    {
        const CharacterInventoryItem rare   = MakeItem(kIdBase + 3, kOtherItem, 1);
        const CharacterCore          holder = MakePlayer({ rare });
        const RetainerStorage        stored = MakeRetainer({ MakeItem(kIdBase + 70, kOtherItem, 1) });
        CHECK(refused(holder, stored, MakeRequest(RetainerTransferDirection::Entrust, 0, 0, rare, 1, 1, true)) == RetainerTransferError::AlreadyHasUnique);
        CHECK(refused(MakePlayer({ rare }), MakeRetainer({ MakeItem(kIdBase + 70, kOtherItem, 1) }), MakeRequest(RetainerTransferDirection::Retrieve, 0, 0, MakeItem(kIdBase + 70, kOtherItem, 1), 1, 1, true)) == RetainerTransferError::AlreadyHasUnique);
    }

    SECTION("a modified item cannot split")
    {
        CharacterInventoryItem gear = MakeItem(kIdBase + 4, kGearItem, 2);
        gear.modifiers              = CharacterItemModifiers{};
        CHECK(refused(MakePlayer({ gear }), MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, gear, 1)) == RetainerTransferError::ModifiedPartial);
    }

    SECTION("a listed item")
    {
        CharacterInventoryItem listed = MakeItem(kIdBase + 4, kStackableItem, 2);
        listed.dealing                = CharacterItemDealing{};
        CHECK(refused(MakePlayer({ listed }), MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, listed, 2)) == RetainerTransferError::Listed);
    }

    SECTION("an equipped item")
    {
        CharacterCore equipped = MakePlayer({ MakeItem(kIdBase + 4, kGearItem, 1) });
        equipped.activeEquipment.entries.push_back({ 1, kIdBase + 4, kGearItem, std::nullopt });
        CHECK(refused(equipped, MakeRetainer({}), MakeRequest(RetainerTransferDirection::Entrust, 0, 0, MakeItem(kIdBase + 4, kGearItem, 1), 1)) == RetainerTransferError::Equipped);
    }
}

namespace
{

const std::vector<std::string> kImageColumns = { "slot", "server_id", "item_id", "quantity", "quality", "modifierId", "durability", "main_quality", "sub_quality1", "sub_quality2", "sub_quality3", "param1", "param2", "param3", "spiritbind", "materia1", "materia2", "materia3", "materia4", "materia5", "dealing_value", "dealing_mode", "dealing_attached1", "dealing_attached2", "dealing_attached3", "dealing_tag", "bazaar_mode", "catalog_durability" };

Row ImageRow(std::size_t slot, const CharacterInventoryItem& item)
{
    Row row{ static_cast<std::int64_t>(slot),
             static_cast<std::int64_t>(item.serverItemId),
             static_cast<std::int64_t>(item.itemId),
             static_cast<std::int64_t>(item.quantity),
             static_cast<std::int64_t>(item.quality) };
    if (item.modifiers.has_value())
    {
        const CharacterItemModifiers& m = *item.modifiers;
        row.push_back(static_cast<std::int64_t>(item.serverItemId));
        row.push_back(static_cast<std::int64_t>(m.durability));
        row.push_back(static_cast<std::int64_t>(m.mainQuality));
        for (const auto quality : m.subQuality)
        {
            row.push_back(static_cast<std::int64_t>(quality));
        }
        row.push_back(static_cast<std::int64_t>(m.param1));
        row.push_back(static_cast<std::int64_t>(m.param2));
        row.push_back(static_cast<std::int64_t>(m.param3));
        row.push_back(static_cast<std::int64_t>(m.spiritbind));
        for (const auto materia : m.materia)
        {
            row.push_back(static_cast<std::int64_t>(materia));
        }
    }
    else
    {
        row.insert(row.end(), 15, Cell{});
    }
    if (item.dealing.has_value())
    {
        const CharacterItemDealing& d = *item.dealing;
        row.push_back(static_cast<std::int64_t>(d.dealingValue));
        row.push_back(static_cast<std::int64_t>(d.dealingMode));
        row.push_back(static_cast<std::int64_t>(d.dealingAttached1));
        row.push_back(static_cast<std::int64_t>(d.dealingAttached2));
        row.push_back(static_cast<std::int64_t>(d.dealingAttached3));
        row.push_back(static_cast<std::int64_t>(d.dealingTag));
        row.push_back(static_cast<std::int64_t>(d.bazaarMode));
    }
    else
    {
        row.insert(row.end(), 7, Cell{});
    }
    row.push_back(Cell{}); // no catalog durability
    return row;
}

void EnqueueImage(ScopedFakeDatabase& fake, const CharacterItemPackage& package)
{
    std::vector<Row> rows;
    for (std::size_t slot = 0; slot < package.items.size(); ++slot)
    {
        rows.push_back(ImageRow(slot, package.items[slot]));
    }
    fake.db.enqueueSelect(kImageColumns, std::move(rows));
}

// An entrust from the Normal package also locks the moved item's equipment row.
void EnqueueLocks(ScopedFakeDatabase& fake, const RetainerTransferTransaction& transaction, bool equipmentCheck = true, bool equipped = false)
{
    fake.db.enqueueUpdate(0); // START TRANSACTION
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(transaction.characterId) } });
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(transaction.retainerId) } });
    if (equipmentCheck && transaction.request.direction == RetainerTransferDirection::Entrust && transaction.request.packageId == kCharacterItemPackageNormal)
    {
        std::vector<Row> rows;
        if (equipped)
        {
            rows.push_back(Row{ static_cast<std::int64_t>(transaction.request.serverItemId) });
        }
        fake.db.enqueueSelect({ "item_instance_id" }, std::move(rows));
    }
}

std::size_t WriteStatementCount(const ItemChange& operation, bool retainerSide)
{
    switch (operation.kind)
    {
        case ItemChangeKind::AddItem:
            return 2 + (operation.item.modifiers.has_value() ? 1 : 0);
        case ItemChangeKind::RemoveItem:
            return 1 + (!retainerSide && operation.unlinkEquipmentReferences ? 1 : 0);
        default:
            return 1;
    }
}

void EnqueueWrites(ScopedFakeDatabase& fake, const RetainerTransferTransaction& transaction)
{
    for (int phase = 0; phase < 2; ++phase)
    {
        for (const bool retainerSide : { false, true })
        {
            for (const ItemChange& operation : retainerSide ? transaction.retainerChanges : transaction.playerChanges)
            {
                const bool attach = operation.kind == ItemChangeKind::AttachItem || operation.kind == ItemChangeKind::AddItem;
                if ((phase == 1) != attach)
                {
                    continue;
                }
                for (std::size_t index = 0; index < WriteStatementCount(operation, retainerSide); ++index)
                {
                    fake.db.enqueueUpdate(1);
                }
            }
        }
    }
    for (const CharacterInventoryItem& removed : transaction.removedItems)
    {
        for (std::size_t index = 0; index < (removed.modifiers.has_value() ? 2U : 1U); ++index)
        {
            fake.db.enqueueUpdate(1);
        }
    }
}

// Everything up to and including the checks that precede COMMIT.
void EnqueueTransferThroughVerify(ScopedFakeDatabase& fake, const RetainerTransferTransaction& transaction)
{
    EnqueueLocks(fake, transaction);
    EnqueueImage(fake, transaction.playerBefore);
    EnqueueImage(fake, transaction.retainerBefore);
    EnqueueWrites(fake, transaction);
    EnqueueImage(fake, transaction.playerAfter);
    EnqueueImage(fake, transaction.retainerAfter);
}

std::size_t CountCalls(const ScopedFakeDatabase& fake, std::string_view query)
{
    return static_cast<std::size_t>(std::count_if(fake.db.calls.begin(), fake.db.calls.end(), [&](const auto& call)
                                                  {
                                                      return call.query == query;
                                                  }));
}

bool HasWrite(const ScopedFakeDatabase& fake)
{
    return std::any_of(fake.db.calls.begin(), fake.db.calls.end(), [](const auto& call)
                       {
                           return call.query.rfind("INSERT", 0) == 0 || call.query.rfind("UPDATE", 0) == 0 || call.query.rfind("DELETE", 0) == 0;
                       });
}

} // namespace

TEST_CASE("the gil stack limit applies to a new destination row", "[map][retainer][retainer-storage]")
{
    // sql/item.sql gives gil (1000001) a max_stack of 999999999.
    constexpr std::uint32_t kGilLimit = 999999999U;
    const auto              gil       = [](std::uint64_t id, std::uint32_t quantity)
    {
        return MakeItem(id, kGilItem, quantity);
    };

    SECTION("one over the limit into an empty destination is refused and writes nothing")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, kGilLimit + 1U) });
        const RetainerStorage retainer    = MakeRetainer({});
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, player.itemPackages[1].items[0], kGilLimit + 1U, kGilLimit));
        CHECK_FALSE(transaction.planned);
        CHECK(transaction.error == RetainerTransferError::StackLimit);
        CHECK(transaction.playerChanges.empty());
        CHECK(transaction.retainerChanges.empty());
    }

    SECTION("the limit itself fits an empty destination")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, kGilLimit) });
        const RetainerStorage retainer    = MakeRetainer({});
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, player.itemPackages[1].items[0], kGilLimit, kGilLimit));
        REQUIRE(transaction.planned);
        CHECK(transaction.retainerAfter.items[0].quantity == kGilLimit);
    }

    SECTION("a split that creates the destination row obeys the limit")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, kGilLimit) });
        const RetainerStorage retainer    = MakeRetainer({});
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, player.itemPackages[1].items[0], 1, kGilLimit));
        REQUIRE(transaction.planned);
        CHECK(transaction.retainerAfter.items[0].quantity == 1);
    }

    SECTION("one more into a full stack is refused")
    {
        const CharacterCore   player      = MakePlayer({}, { gil(kIdBase + 1, 1) });
        const RetainerStorage retainer    = MakeRetainer({}, { gil(kIdBase + 60, kGilLimit) });
        const auto            transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, player.itemPackages[1].items[0], 1, kGilLimit));
        CHECK(transaction.error == RetainerTransferError::StackLimit);
    }
}

TEST_CASE("retainer storage loads every package from its rows", "[map][retainer][fake][retainer-storage]")
{
    const std::vector<std::string> columns = { "item_instance_id", "slot", "item_id", "modifierId", "quantity", "quality", "dealing_value", "dealing_mode", "dealing_attached1", "dealing_attached2", "dealing_attached3", "dealing_tag", "bazaar_mode", "durability", "main_quality", "sub_quality1", "sub_quality2", "sub_quality3", "param1", "param2", "param3", "spiritbind", "materia1", "materia2", "materia3", "materia4", "materia5", "catalog_durability" };
    const auto                     row     = [](std::int64_t id, std::int64_t slot, std::int64_t itemId, std::int64_t quantity)
    {
        Row cells(28, Cell{});
        cells[0] = id;
        cells[1] = slot;
        cells[2] = itemId;
        cells[4] = quantity;
        cells[5] = std::int64_t{ 1 };
        return cells;
    };

    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } });
    fake.db.enqueueSelect(columns, { row(11, 0, kStackableItem, 40), row(12, 1, kOtherItem, 2) });
    fake.db.enqueueSelect(columns, { row(13, 0, kGilItem, 900) });
    fake.db.enqueueSelect(columns, {});

    const RetainerStorageLoadResult loaded = LoadRetainerStorage(kRetainerId);
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.storage->itemPackages.size() == 3);
    CHECK(loaded.storage->retainerId == kRetainerId);
    CHECK(PackageOf(loaded.storage->itemPackages, kCharacterItemPackageNormal).items.size() == 2);
    CHECK(PackageOf(loaded.storage->itemPackages, kCharacterItemPackageNormal).items[1].serverItemId == 12);
    CHECK(PackageOf(loaded.storage->itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == 900);
    CHECK(PackageOf(loaded.storage->itemPackages, kCharacterItemPackageBazaar).items.empty());

    REQUIRE(fake.db.calls.size() == 4);
    CHECK(fake.db.calls[0].query == kSelectRetainerRowSql);
    for (std::size_t index = 0; index < kRetainerLoadedItemPackages.size(); ++index)
    {
        CHECK(fake.db.calls[index + 1].query == kGetRetainerItemPackageSql);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[index + 1].params[0]) == kRetainerId);
        CHECK(ParamAs<std::uint16_t>(fake.db.calls[index + 1].params[1]) == kRetainerLoadedItemPackages[index]);
    }

    SECTION("an unknown retainer is not found")
    {
        ScopedFakeDatabase missing;
        missing.db.enqueueSelect({ "id" }, {});
        const auto result = LoadRetainerStorage(kRetainerId);
        CHECK(result.error == CharacterRepositoryError::NotFound);
        CHECK_FALSE(result.Succeeded());
    }

    SECTION("a slot gap is an invalid row")
    {
        ScopedFakeDatabase gap;
        gap.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } });
        gap.db.enqueueSelect(columns, { row(11, 0, kStackableItem, 40), row(12, 2, kOtherItem, 2) });
        const auto result = LoadRetainerStorage(kRetainerId);
        CHECK(result.error == CharacterRepositoryError::InvalidRow);
    }

    SECTION("a package over capacity is an invalid row")
    {
        ScopedFakeDatabase over;
        over.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(kRetainerId) } });
        over.db.enqueueSelect(columns, {});
        over.db.enqueueSelect(columns, {});
        std::vector<Row> eleven;
        for (std::int64_t slot = 0; slot < 11; ++slot)
        {
            eleven.push_back(row(100 + slot, slot, kOtherItem, 1));
        }
        over.db.enqueueSelect(columns, std::move(eleven));
        const auto result = LoadRetainerStorage(kRetainerId);
        CHECK(result.error == CharacterRepositoryError::InvalidRow);
    }
}

TEST_CASE("a saved transfer detaches before it attaches and is applied", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore       player      = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40), MakeItem(kIdBase + 2, kOtherItem, 3) });
    RetainerStorage     retainer    = MakeRetainer({});
    const CharacterCore before      = player;
    auto                transaction = PlanRetainerTransfer(player, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 40));
    REQUIRE(transaction.planned);

    ScopedFakeDatabase fake;
    EnqueueTransferThroughVerify(fake, transaction);
    fake.db.enqueueUpdate(0); // COMMIT

    const CharacterSaveResult saved = SaveRetainerTransfer(transaction);
    REQUIRE(saved.Succeeded());
    CHECK(transaction.resultCode == InventorySaveResult::Saved);
    CHECK(transaction.Saved());

    // START, two row locks, the equipment lock, two before images, writes, two after images, COMMIT.
    REQUIRE(fake.db.calls.size() == 3 + 1 + 2 + 4 + 2 + 1);
    CHECK(fake.db.calls[0].query == "START TRANSACTION");
    CHECK(fake.db.calls[1].query == kLockCharacterRowSql);
    CHECK(fake.db.calls[2].query == kLockRetainerRowSql);
    CHECK(fake.db.calls[3].query == kLockEquippedItemSql);
    CHECK(ParamAs<std::uint64_t>(fake.db.calls[3].params[1]) == kIdBase + 1);
    CHECK(fake.db.calls[4].query == kGetCharacterPackageImageSql);
    CHECK(fake.db.calls[5].query == kGetRetainerPackageImageSql);
    CHECK(fake.db.calls[6].query == kDeleteGuardedCharacterInventoryItemSql);
    CHECK(fake.db.calls[7].query == kUnlinkCharacterInventoryEquipmentSql);
    CHECK(fake.db.calls[8].query == kUpdateCharacterInventorySlotSql);
    CHECK(fake.db.calls[9].query == kInsertRetainerInventoryItemSql);
    CHECK(ParamAs<std::uint32_t>(fake.db.calls[9].params[0]) == kRetainerId);
    CHECK(ParamAs<std::uint64_t>(fake.db.calls[9].params[2]) == kIdBase + 1);
    CHECK(fake.db.calls.back().query == "COMMIT");

    // Nothing is applied until the caller asks for it.
    CHECK(SamePackages(player.itemPackages, before.itemPackages, { kCharacterItemPackageNormal }));
    ApplyRetainerTransfer(player, retainer, transaction);
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].serverItemId == kIdBase + 2);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items[0].serverItemId == kIdBase + 1);
}

TEST_CASE("a write failure between the two owners leaves both unchanged", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
    RetainerStorage retainer = MakeRetainer({});
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 15);
    const auto      planned  = PlanRetainerTransfer(player, retainer, request);
    REQUIRE(planned.planned);

    ScopedFakeDatabase fake;
    EnqueueLocks(fake, planned);
    EnqueueImage(fake, planned.playerBefore);
    EnqueueImage(fake, planned.retainerBefore);
    fake.db.enqueueUpdate(1);     // the player's quantity decrement
    fake.db.enqueueUpdate(1);     // the retainer's new item_instances row
    fake.db.enqueueFailure(1213); // the retainer's link
    fake.db.enqueueUpdate(0);     // ROLLBACK

    const RetainerTransferTransaction transaction = ExecuteRetainerTransfer(player, retainer, request);
    CHECK_FALSE(transaction.Saved());
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK(transaction.error == RetainerTransferError::RepositoryFailed);
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(CountCalls(fake, "ROLLBACK") == 1);
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 40);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items.empty());
    CHECK(player.nextGeneratedServerItemIdFloor == kIdBase + 1000);
}

TEST_CASE("a changed stored package stops the transfer before any write", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
    RetainerStorage retainer = MakeRetainer({});
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 15);
    const auto      planned  = PlanRetainerTransfer(player, retainer, request);
    REQUIRE(planned.planned);

    ScopedFakeDatabase fake;
    EnqueueLocks(fake, planned);
    CharacterItemPackage drifted = planned.playerBefore;
    drifted.items[0].quantity    = 41;
    EnqueueImage(fake, drifted);
    EnqueueImage(fake, planned.retainerBefore);
    fake.db.enqueueUpdate(0); // ROLLBACK

    const RetainerTransferTransaction transaction = ExecuteRetainerTransfer(player, retainer, request);
    CHECK(transaction.error == RetainerTransferError::StaleState);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK_FALSE(HasWrite(fake));
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 40);
}

TEST_CASE("changed item metadata stops the transfer before any write", "[map][retainer][fake][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(kIdBase + 4, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    gear.modifiers->spiritbind  = 12;
    CharacterCore   player      = MakePlayer({ gear });
    RetainerStorage retainer    = MakeRetainer({});
    const auto      request     = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, gear, 1, 1);
    const auto      planned     = PlanRetainerTransfer(player, retainer, request);
    REQUIRE(planned.planned);

    CharacterItemPackage drifted = planned.playerBefore;
    SECTION("durability")
    {
        drifted.items[0].modifiers->durability = 300;
    }
    SECTION("materia")
    {
        drifted.items[0].modifiers->materia[2] = 0x0102;
    }
    SECTION("the modifier row is gone")
    {
        drifted.items[0].modifiers.reset();
    }
    SECTION("a dealing row appeared")
    {
        drifted.items[0].dealing = CharacterItemDealing{};
    }

    ScopedFakeDatabase fake;
    EnqueueLocks(fake, planned);
    EnqueueImage(fake, drifted);
    EnqueueImage(fake, planned.retainerBefore);
    fake.db.enqueueUpdate(0); // ROLLBACK

    const auto transaction = ExecuteRetainerTransfer(player, retainer, request);
    CHECK(transaction.error == RetainerTransferError::StaleState);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK_FALSE(HasWrite(fake));
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
}

TEST_CASE("an item equipped after planning is refused under the lock", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 4, kGearItem, 1) });
    RetainerStorage retainer = MakeRetainer({});
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 1, 1);
    const auto      planned  = PlanRetainerTransfer(player, retainer, request);
    REQUIRE(planned.planned);

    ScopedFakeDatabase fake;
    EnqueueLocks(fake, planned, true, true);
    fake.db.enqueueUpdate(0); // ROLLBACK

    const auto transaction = ExecuteRetainerTransfer(player, retainer, request);
    CHECK(transaction.error == RetainerTransferError::Equipped);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK_FALSE(transaction.Saved());
    CHECK_FALSE(HasWrite(fake));
    CHECK(CountCalls(fake, "COMMIT") == 0);
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
}

TEST_CASE("reconciliation does not accept changed item metadata", "[map][retainer][fake][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(kIdBase + 4, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    CharacterCore   player      = MakePlayer({ gear });
    RetainerStorage retainer    = MakeRetainer({});
    const auto      request     = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, gear, 1, 1);

    RetainerTransferTransaction transaction;
    {
        ScopedFakeDatabase fake;
        const auto         planned = PlanRetainerTransfer(player, retainer, request);
        EnqueueTransferThroughVerify(fake, planned);
        fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
        fake.db.enqueueUpdate(0);     // ROLLBACK
        transaction = ExecuteRetainerTransfer(player, retainer, request);
    }
    REQUIRE(transaction.resultCode == InventorySaveResult::Unknown);

    // The stored rows the reconciliation reads.
    CharacterItemPackage playerImage   = transaction.playerAfter;
    CharacterItemPackage retainerImage = transaction.retainerAfter;
    SECTION("the saved image with a changed durability")
    {
        retainerImage.items[0].modifiers->durability = 300;
    }
    SECTION("the saved image with the modifier row gone")
    {
        retainerImage.items[0].modifiers.reset();
    }
    SECTION("the unsaved image with a changed durability")
    {
        playerImage                                = transaction.playerBefore;
        retainerImage                              = transaction.retainerBefore;
        playerImage.items[0].modifiers->durability = 300;
    }

    ScopedFakeDatabase fake;
    EnqueueLocks(fake, transaction, false);
    EnqueueImage(fake, playerImage);
    EnqueueImage(fake, retainerImage);
    fake.db.enqueueUpdate(0); // COMMIT
    static_cast<void>(SaveRetainerTransfer(transaction));
    CHECK(transaction.resultCode == InventorySaveResult::Unknown);
    CHECK_FALSE(transaction.Saved());
    CHECK_FALSE(HasWrite(fake));
}

TEST_CASE("a lost save reply is unknown and applies nothing and reconciles from the rows", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 40) });
    RetainerStorage retainer = MakeRetainer({});
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 15);

    RetainerTransferTransaction transaction;
    {
        ScopedFakeDatabase fake;
        const auto         planned = PlanRetainerTransfer(player, retainer, request);
        EnqueueTransferThroughVerify(fake, planned);
        fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
        fake.db.enqueueUpdate(0);     // ROLLBACK
        transaction = ExecuteRetainerTransfer(player, retainer, request);
        CHECK(CountCalls(fake, "COMMIT") == 1);
    }

    CHECK(transaction.resultCode == InventorySaveResult::Unknown);
    CHECK_FALSE(transaction.Saved());
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 40);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items.empty());
    ApplyRetainerTransfer(player, retainer, transaction);
    CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 40);

    const auto reconcile = [&](RetainerTransferTransaction& held, const CharacterItemPackage& playerImage, const CharacterItemPackage& retainerImage)
    {
        ScopedFakeDatabase fake;
        EnqueueLocks(fake, held, false);
        EnqueueImage(fake, playerImage);
        EnqueueImage(fake, retainerImage);
        fake.db.enqueueUpdate(0); // COMMIT
        static_cast<void>(SaveRetainerTransfer(held));
        CHECK_FALSE(HasWrite(fake));
        CHECK(fake.db.calls.size() == 6);
    };

    SECTION("rows in the after image save the transaction")
    {
        reconcile(transaction, transaction.playerAfter, transaction.retainerAfter);
        CHECK(transaction.resultCode == InventorySaveResult::Saved);
        CHECK(transaction.Saved());
        ApplyRetainerTransfer(player, retainer, transaction);
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 25);
        CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 15);
    }

    SECTION("rows in the before image prove the transfer did not happen")
    {
        reconcile(transaction, transaction.playerBefore, transaction.retainerBefore);
        CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
        CHECK_FALSE(transaction.Saved());
        ApplyRetainerTransfer(player, retainer, transaction);
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 40);
    }

    SECTION("rows in neither image stay unknown")
    {
        CharacterItemPackage other = transaction.playerBefore;
        other.items[0].quantity    = 3;
        reconcile(transaction, other, transaction.retainerBefore);
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
    }
}

TEST_CASE("a merge deletes the removed instance after the detaches inside the same transaction", "[map][retainer][fake][retainer-storage]")
{
    CharacterCore   player   = MakePlayer({ MakeItem(kIdBase + 1, kStackableItem, 5) });
    RetainerStorage retainer = MakeRetainer({ MakeItem(kIdBase + 50, kStackableItem, 10) });
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, player.itemPackages[0].items[0], 5);
    const auto      planned  = PlanRetainerTransfer(player, retainer, request);
    REQUIRE(planned.planned);

    SECTION("saved")
    {
        ScopedFakeDatabase fake;
        EnqueueTransferThroughVerify(fake, planned);
        fake.db.enqueueUpdate(0); // COMMIT

        const auto transaction = ExecuteRetainerTransfer(player, retainer, request);
        REQUIRE(transaction.Saved());
        REQUIRE(fake.db.calls.size() == 13);
        CHECK(fake.db.calls[6].query == kDeleteGuardedCharacterInventoryItemSql);
        CHECK(fake.db.calls[7].query == kUnlinkCharacterInventoryEquipmentSql);
        CHECK(fake.db.calls[8].query == kUpdateRetainerItemQuantitySql);
        CHECK(fake.db.calls[9].query == kDeleteOrphanedItemInstanceSql);
        CHECK(ParamAs<std::uint64_t>(fake.db.calls[9].params[0]) == kIdBase + 1);
        CHECK(ParamAs<std::uint32_t>(fake.db.calls[9].params[1]) == 5);
        CHECK(fake.db.calls[12].query == "COMMIT");
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items.empty());
        CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 15);
    }

    SECTION("a refused instance delete rolls everything back")
    {
        ScopedFakeDatabase fake;
        EnqueueLocks(fake, planned);
        EnqueueImage(fake, planned.playerBefore);
        EnqueueImage(fake, planned.retainerBefore);
        fake.db.enqueueUpdate(1); // detach
        fake.db.enqueueUpdate(1); // unlink
        fake.db.enqueueUpdate(1); // retainer quantity
        fake.db.enqueueUpdate(0); // the instance delete finds a changed row
        fake.db.enqueueUpdate(0); // ROLLBACK

        const auto transaction = ExecuteRetainerTransfer(player, retainer, request);
        CHECK_FALSE(transaction.Saved());
        CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
        CHECK(CountCalls(fake, "COMMIT") == 0);
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 5);
        CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 10);
    }

    SECTION("a lost save reply publishes nothing")
    {
        ScopedFakeDatabase fake;
        EnqueueTransferThroughVerify(fake, planned);
        fake.db.enqueueFailure(2013); // COMMIT: the reply is lost
        fake.db.enqueueUpdate(0);     // ROLLBACK

        const auto transaction = ExecuteRetainerTransfer(player, retainer, request);
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
        CHECK(PackageOf(player.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 5);
        CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 10);
    }
}

namespace
{

class RetainerObservation final : public bahamut::db::Database
{
public:
    RetainerObservation()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        queries.push_back(query);
        if (query == failedQuery)
        {
            failedQuery.clear();
            bahamut::db::detail::SetLastErrorNumber(1213U);
            return nullptr;
        }
        if (query == "COMMIT" && dropCommit)
        {
            dropCommit = false;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr; // the server never saw COMMIT
        }
        auto result = real_->Execute(query, params);
        if (query == "COMMIT" && loseCommit && result)
        {
            loseCommit = false;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr; // the server saved; only its reply is lost
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    std::vector<std::string> queries;
    std::string              failedQuery;
    bool                     loseCommit = false;
    bool                     dropCommit = false;

private:
    bahamut::db::Database* real_;
};

template <typename... Args>
bool Exec(const std::string& query, Args&&... args)
{
    return static_cast<bool>(bahamut::db::PreparedStmt(query, std::forward<Args>(args)...));
}

std::optional<std::uint64_t> ScalarCount(const std::string& query, std::uint64_t id)
{
    auto rows = bahamut::db::PreparedStmt(query, id);
    if (!rows || !rows->Next())
    {
        return std::nullopt;
    }
    return rows->Get<std::uint64_t>("total");
}

// A retainers row with cleanup of everything it holds.
class RetainerFixture
{
public:
    RetainerFixture() = default;

    RetainerFixture(const RetainerFixture&)            = delete;
    RetainerFixture& operator=(const RetainerFixture&) = delete;

    ~RetainerFixture()
    {
        static_cast<void>(Cleanup());
    }

    bool Create()
    {
        // High explicit ids keep fixtures clear of real auto-increment rows.
        static std::uint32_t next = 4200000000U;
        const std::uint32_t  id   = next++;
        if (!Exec("INSERT INTO retainers (id, name, actor_class_id, place_name, level) VALUES (?, 'RtStorage', 3001101, 1, 1)", id))
        {
            return false;
        }
        id_ = id;
        return true;
    }

    std::uint32_t Id() const
    {
        return id_;
    }

    bool Cleanup()
    {
        if (id_ == 0)
        {
            return true;
        }
        const std::uint32_t id = id_;
        id_                    = 0;
        std::vector<std::uint64_t> items;
        auto                       rows = bahamut::db::PreparedStmt("SELECT item_instance_id FROM retainer_inventory WHERE retainer_id = ?", id);
        if (!rows)
        {
            return false;
        }
        while (rows->Next())
        {
            items.push_back(rows->Get<std::uint64_t>("item_instance_id"));
        }
        bool ok = true;
        for (const std::uint64_t item : items)
        {
            ok = Exec("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", item) && ok;
            ok = Exec("DELETE FROM item_instance_dealing WHERE item_instance_id = ?", item) && ok;
            ok = Exec("DELETE FROM item_instances WHERE id = ?", item) && ok;
        }
        ok = Exec("DELETE FROM retainer_inventory WHERE retainer_id = ?", id) && ok;
        ok = Exec("DELETE FROM chara_retainers WHERE retainer_id = ?", id) && ok;
        ok = Exec("DELETE FROM retainers WHERE id = ?", id) && ok;
        return ok;
    }

private:
    std::uint32_t id_ = 0;
};

CharacterCore SeedPlayer(std::vector<CharacterInventoryItem> normal, std::vector<CharacterInventoryItem> currency = {})
{
    CharacterCore seed;
    seed.name                      = "Retainer Storage";
    seed.currentZoneId             = 23001U;
    seed.tribe                     = 1U;
    seed.parameters.mainSkill      = bahamut::ClassId::Thm;
    seed.parameters.mainSkillLevel = seed.classLevels.thm = 25U;
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, std::move(normal) });
    seed.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, std::move(currency) });
    return seed;
}

CharacterCore LoadPlayer(std::uint32_t characterId)
{
    CharacterLoadResult loaded = LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    return std::move(*loaded.character);
}

RetainerStorage LoadStorage(std::uint32_t retainerId)
{
    RetainerStorageLoadResult loaded = LoadRetainerStorage(retainerId);
    REQUIRE(loaded.Succeeded());
    return std::move(*loaded.storage);
}

// The state a relog would see equals the applied working state.
void CheckRelog(const CharacterCore& player, const RetainerStorage& retainer, std::initializer_list<std::uint16_t> playerPackages)
{
    const CharacterCore   reloadedPlayer   = LoadPlayer(player.id);
    const RetainerStorage reloadedRetainer = LoadStorage(retainer.retainerId);
    CHECK(SamePackages(player.itemPackages, reloadedPlayer.itemPackages, playerPackages));
    CHECK(SamePackages(retainer.itemPackages, reloadedRetainer.itemPackages, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals, kCharacterItemPackageBazaar }));
}

} // namespace

TEST_CASE("retainer storage saves and loads through the database", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({}));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    const std::uint64_t    base = static_cast<std::uint64_t>(player.CharacterId()) << 32;
    CharacterInventoryItem gear = MakeItem(base + 501, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 777;
    gear.modifiers->materia[2]  = 0x0102;

    std::vector<ItemChange> operations;
    const auto              add = [&](std::uint16_t packageId, std::uint16_t slot, const CharacterInventoryItem& item)
    {
        ItemChange operation;
        operation.kind      = ItemChangeKind::AddItem;
        operation.packageId = packageId;
        operation.slot      = slot;
        operation.item      = item;
        operations.push_back(std::move(operation));
    };
    add(kCharacterItemPackageNormal, 0, MakeItem(base + 500, kStackableItem, 40));
    add(kCharacterItemPackageNormal, 1, gear);
    add(kCharacterItemPackageCurrencyCrystals, 0, MakeItem(base + 502, kGilItem, 900));
    add(kCharacterItemPackageBazaar, 0, MakeItem(base + 503, kOtherItem, 2));
    for (const auto& operation : operations)
    {
        player.TrackServerItemIdForCleanup(operation.item.serverItemId);
    }

    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    REQUIRE(SaveRetainerItemChanges(fixture.Id(), operations, &resultCode).Succeeded());
    CHECK(resultCode == InventorySaveResult::Saved);

    const RetainerStorage loaded = LoadStorage(fixture.Id());
    REQUIRE(loaded.itemPackages.size() == 3);
    const auto& normal = PackageOf(loaded.itemPackages, kCharacterItemPackageNormal);
    REQUIRE(normal.items.size() == 2);
    CHECK(normal.items[0].serverItemId == base + 500);
    CHECK(normal.items[0].quantity == 40);
    CHECK(normal.items[1].serverItemId == base + 501);
    REQUIRE(normal.items[1].modifiers.has_value());
    CHECK(normal.items[1].modifiers->durability == 777);
    CHECK(normal.items[1].modifiers->materia[2] == 0x0102);
    CHECK(PackageOf(loaded.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == 900);
    CHECK(PackageOf(loaded.itemPackages, kCharacterItemPackageBazaar).items[0].itemId == kOtherItem);

    SECTION("a second retainer id keeps its own rows")
    {
        RetainerFixture other;
        REQUIRE(other.Create());
        CHECK(LoadStorage(other.Id()).itemPackages[0].items.empty());
    }

    SECTION("an unknown retainer does not load")
    {
        REQUIRE(fixture.Cleanup());
        CHECK(LoadRetainerStorage(fixture.Id()).error == CharacterRepositoryError::NotFound);
    }

    SECTION("a duplicate slot rolls the whole save back")
    {
        std::vector<ItemChange> clash;
        for (const std::uint64_t id : { base + 510, base + 511 })
        {
            ItemChange operation;
            operation.kind      = ItemChangeKind::AddItem;
            operation.packageId = kCharacterItemPackageNormal;
            operation.slot      = 5;
            operation.item      = MakeItem(id, kOtherItem, 1);
            clash.push_back(operation);
            player.TrackServerItemIdForCleanup(id);
        }
        InventorySaveResult clashResultCode = InventorySaveResult::Saved;
        CHECK_FALSE(SaveRetainerItemChanges(fixture.Id(), clash, &clashResultCode).Succeeded());
        CHECK(clashResultCode == InventorySaveResult::NotSaved);
        CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", base + 510) == 0);
        CHECK(LoadStorage(fixture.Id()).itemPackages[0].items.size() == 2);
    }

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("entrust and retrieve persist split stacks and merges and gil across a relog", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer(
        { MakeItem(0, kStackableItem, 40), MakeItem(0, kOtherItem, 7) },
        { MakeItem(0, kGilItem, 5000) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      normal   = [&]() -> const CharacterItemPackage&
    {
        return PackageOf(working.itemPackages, kCharacterItemPackageNormal);
    };
    const auto stored = [&]() -> const CharacterItemPackage&
    {
        return PackageOf(retainer.itemPackages, kCharacterItemPackageNormal);
    };
    const auto transfer = [&](RetainerTransferDirection direction, std::uint16_t packageId, std::uint16_t slot, std::uint32_t quantity, std::uint32_t maxStack)
    {
        const CharacterItemPackage& source = direction == RetainerTransferDirection::Entrust ? PackageOf(working.itemPackages, packageId) : PackageOf(retainer.itemPackages, packageId);
        const auto                  result = ExecuteRetainerTransfer(working, retainer, MakeRequest(direction, packageId, slot, source.items[slot], quantity, maxStack));
        for (const auto* items : { &result.playerBefore.items, &result.retainerBefore.items, &result.playerAfter.items, &result.retainerAfter.items })
        {
            for (const auto& item : *items)
            {
                player.TrackServerItemIdForCleanup(item.serverItemId);
            }
        }
        return result;
    };

    REQUIRE(normal().items.size() == 2);
    const std::uint64_t stackId = normal().items[0].serverItemId;

    // A split stack creates a new instance and the player keeps the old one.
    auto result = transfer(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, 15, 99);
    REQUIRE(result.Saved());
    CHECK(normal().items[0].quantity == 25);
    CHECK(normal().items[0].serverItemId == stackId);
    REQUIRE(stored().items.size() == 1);
    CHECK(stored().items[0].quantity == 15);
    CHECK(stored().items[0].serverItemId != stackId);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    // The rest of the stack merges into the retainer's and compacts the player's slots.
    result = transfer(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, 25, 99);
    REQUIRE(result.Saved());
    REQUIRE(normal().items.size() == 1);
    CHECK(normal().items[0].itemId == kOtherItem);
    REQUIRE(stored().items.size() == 1);
    CHECK(stored().items[0].quantity == 40);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE character_id = ? AND item_package = 0 AND slot = 0", player.CharacterId()) == 1);

    // A retrieve splits a new instance into the player's package.
    result = transfer(RetainerTransferDirection::Retrieve, kCharacterItemPackageNormal, 0, 10, 99);
    REQUIRE(result.Saved());
    REQUIRE(normal().items.size() == 2);
    CHECK(normal().items[1].itemId == kStackableItem);
    CHECK(normal().items[1].quantity == 10);
    CHECK(stored().items[0].quantity == 30);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    // Retrieving the remainder merges into the player's stack and empties the retainer.
    result = transfer(RetainerTransferDirection::Retrieve, kCharacterItemPackageNormal, 0, 30, 99);
    REQUIRE(result.Saved());
    CHECK(normal().items[1].quantity == 40);
    CHECK(stored().items.empty());
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);

    // Gil follows the same rules in package 99.
    const auto gilOf = [](const CharacterItemPackage& package)
    {
        return package.items.empty() ? 0U : package.items[0].quantity;
    };
    const auto gilPackage = [&](std::vector<CharacterItemPackage>& packages) -> const CharacterItemPackage&
    {
        return PackageOf(packages, kCharacterItemPackageCurrencyCrystals);
    };
    result = transfer(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, 1200, 0);
    REQUIRE(result.Saved());
    CHECK(gilOf(gilPackage(working.itemPackages)) == 3800);
    CHECK(gilOf(gilPackage(retainer.itemPackages)) == 1200);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    result = transfer(RetainerTransferDirection::Retrieve, kCharacterItemPackageCurrencyCrystals, 0, 1200, 0);
    REQUIRE(result.Saved());
    CHECK(gilOf(gilPackage(working.itemPackages)) == 5000);
    CHECK(gilPackage(retainer.itemPackages).items.empty());
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    // Moving all of it hands the instance over without a copy.
    const std::uint64_t gilId = gilPackage(working.itemPackages).items[0].serverItemId;
    result                    = transfer(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, 5000, 0);
    REQUIRE(result.Saved());
    CHECK(gilPackage(working.itemPackages).items.empty());
    REQUIRE(gilPackage(retainer.itemPackages).items.size() == 1);
    CHECK(gilPackage(retainer.itemPackages).items[0].serverItemId == gilId);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("a whole modified item keeps its instance and modifiers", "[map][retainer][database][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    gear.modifiers->spiritbind  = 12;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kOtherItem, 2), gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto&     held     = PackageOf(working.itemPackages, kCharacterItemPackageNormal).items;
    const auto      gearIt   = std::find_if(held.begin(), held.end(), [](const auto& item)
                                            {
                                         return item.itemId == kGearItem;
                                            });
    REQUIRE(gearIt != held.end());
    const std::uint64_t gearId = gearIt->serverItemId;
    const auto          slot   = static_cast<std::uint16_t>(gearIt - held.begin());

    const auto result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, slot, *gearIt, 1, 1));
    REQUIRE(result.Saved());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", gearId) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE item_instance_id = ?", gearId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instance_modifiers WHERE item_instance_id = ?", gearId) == 1);

    const RetainerStorage reloaded = LoadStorage(fixture.Id());
    const auto&           stored   = PackageOf(reloaded.itemPackages, kCharacterItemPackageNormal);
    REQUIRE(stored.items.size() == 1);
    CHECK(stored.items[0].serverItemId == gearId);
    REQUIRE(stored.items[0].modifiers.has_value());
    CHECK(stored.items[0].modifiers->durability == 321);
    CHECK(stored.items[0].modifiers->spiritbind == 12);

    const auto back = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Retrieve, kCharacterItemPackageNormal, 0, stored.items[0], 1, 1));
    REQUIRE(back.Saved());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE item_instance_id = ?", gearId) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", gearId) == 1);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal });

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("a failed retainer write rolls back the player's write", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 40) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore       working      = LoadPlayer(player.CharacterId());
    RetainerStorage     retainer     = LoadStorage(fixture.Id());
    const CharacterCore beforePlayer = working;
    const auto          request      = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, working.itemPackages[0].items[0], 15);
    const auto          planned      = PlanRetainerTransfer(working, retainer, request);
    REQUIRE(planned.planned);
    const std::uint64_t newId = planned.retainerAfter.items[0].serverItemId;
    player.TrackServerItemIdForCleanup(newId);

    RetainerObservation database;
    database.failedQuery = std::string(kInsertRetainerInventoryItemSql);
    RetainerTransferTransaction transaction;
    {
        bahamut::db::testing::ScopedDatabaseInstall scope(&database);
        transaction = ExecuteRetainerTransfer(working, retainer, request);
    }

    CHECK_FALSE(transaction.Saved());
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK(transaction.error == RetainerTransferError::RepositoryFailed);
    CHECK(SamePackages(working.itemPackages, beforePlayer.itemPackages, { kCharacterItemPackageNormal }));
    CHECK(retainer.itemPackages[0].items.empty());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", newId) == 0);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    CHECK(LoadPlayer(player.CharacterId()).itemPackages[0].items[0].quantity == 40);

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("a lost save reply is unknown until the stored rows decide", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 40) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      request  = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, working.itemPackages[0].items[0], 15);

    SECTION("the server saved")
    {
        RetainerObservation database;
        database.loseCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, request);
        }
        player.TrackServerItemIdForCleanup(transaction.retainerAfter.items[0].serverItemId);

        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
        CHECK(working.itemPackages[0].items[0].quantity == 40);
        CHECK(retainer.itemPackages[0].items.empty());

        // Reading the rows never writes again.
        RetainerObservation reader;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&reader);
            static_cast<void>(SaveRetainerTransfer(transaction));
        }
        CHECK(transaction.resultCode == InventorySaveResult::Saved);
        CHECK(std::none_of(reader.queries.begin(), reader.queries.end(), [](const std::string& query)
                           {
                               return query.rfind("INSERT", 0) == 0 || query.rfind("UPDATE", 0) == 0 || query.rfind("DELETE", 0) == 0;
                           }));
        ApplyRetainerTransfer(working, retainer, transaction);
        CHECK(working.itemPackages[0].items[0].quantity == 25);
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    }

    SECTION("the server never saw the save")
    {
        RetainerObservation database;
        database.dropCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, request);
        }
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK(working.itemPackages[0].items[0].quantity == 40);

        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
        CHECK_FALSE(transaction.Saved());
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
        CHECK(LoadPlayer(player.CharacterId()).itemPackages[0].items[0].quantity == 40);

        // A fresh plan after the proven non-save succeeds.
        const auto again = ExecuteRetainerTransfer(working, retainer, request);
        player.TrackServerItemIdForCleanup(again.retainerAfter.items[0].serverItemId);
        CHECK(again.Saved());
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    }

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("a transfer planned from stale state is refused before any write", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 40) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      item     = working.itemPackages[0].items[0];
    REQUIRE(Exec("UPDATE item_instances SET quantity = 41 WHERE id = ?", item.serverItemId));

    const auto transaction = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 15));
    CHECK(transaction.error == RetainerTransferError::StaleState);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK(working.itemPackages[0].items[0].quantity == 40);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);
    CHECK(LoadPlayer(player.CharacterId()).itemPackages[0].items[0].quantity == 41);

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("character delete removes the character's retainers and their items", "[map][retainer][database][retainer-storage]")
{
    auto owner = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 40) }));
    auto other = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kOtherItem, 3) }));
    REQUIRE(owner.Error().empty());
    REQUIRE(other.Error().empty());
    RetainerFixture ownerRetainer;
    RetainerFixture otherRetainer;
    REQUIRE(ownerRetainer.Create());
    REQUIRE(otherRetainer.Create());

    const auto link = [](std::uint32_t characterId, std::uint32_t retainerId)
    {
        return Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", characterId, retainerId);
    };
    REQUIRE(link(owner.CharacterId(), ownerRetainer.Id()));
    REQUIRE(link(other.CharacterId(), otherRetainer.Id()));

    CharacterCore   ownerWorking = LoadPlayer(owner.CharacterId());
    RetainerStorage ownerStorage = LoadStorage(ownerRetainer.Id());
    CharacterCore   otherWorking = LoadPlayer(other.CharacterId());
    RetainerStorage otherStorage = LoadStorage(otherRetainer.Id());
    const auto      ownerResult  = ExecuteRetainerTransfer(ownerWorking, ownerStorage, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, ownerWorking.itemPackages[0].items[0], 15));
    const auto      otherResult  = ExecuteRetainerTransfer(otherWorking, otherStorage, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, otherWorking.itemPackages[0].items[0], 3, 99));
    REQUIRE(ownerResult.Saved());
    REQUIRE(otherResult.Saved());
    const std::uint64_t ownerItem = ownerStorage.itemPackages[0].items[0].serverItemId;
    const std::uint64_t otherItem = otherStorage.itemPackages[0].items[0].serverItemId;
    owner.TrackServerItemIdForCleanup(ownerItem);

    for (const std::string_view sql : bahamut::lobby::kDeleteCharacterDependentSql)
    {
        const std::size_t                          placeholders = static_cast<std::size_t>(std::count(sql.begin(), sql.end(), '?'));
        const std::vector<bahamut::db::BoundValue> params(placeholders, bahamut::db::BoundValue{ owner.CharacterId() });
        REQUIRE(static_cast<bool>(bahamut::db::GetDatabase().Execute(std::string(sql), params)));
    }

    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", ownerRetainer.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", ownerRetainer.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_retainers WHERE character_id = ?", owner.CharacterId()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", ownerItem) == 0);

    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", otherRetainer.Id()) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", otherRetainer.Id()) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", otherItem) == 1);

    REQUIRE(ownerRetainer.Cleanup());
    REQUIRE(otherRetainer.Cleanup());
    REQUIRE(owner.Cleanup());
    REQUIRE(other.Cleanup());
}

namespace
{

std::uint64_t InstanceCount(std::uint32_t itemId)
{
    auto rows = bahamut::db::PreparedStmt("SELECT COUNT(*) AS total FROM item_instances WHERE item_id = ?", itemId);
    REQUIRE((rows && rows->Next()));
    return rows->Get<std::uint64_t>("total");
}

} // namespace

TEST_CASE("a whole-stack merge leaves no orphaned item instance", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 5) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore       working = LoadPlayer(player.CharacterId());
    RetainerStorage     retainer;
    const std::uint64_t base = static_cast<std::uint64_t>(player.CharacterId()) << 32;

    // The retainer already holds a stack of the same item.
    ItemChange add;
    add.kind      = ItemChangeKind::AddItem;
    add.packageId = kCharacterItemPackageNormal;
    add.slot      = 0;
    add.item      = MakeItem(base + 600, kStackableItem, 10);
    player.TrackServerItemIdForCleanup(add.item.serverItemId);
    REQUIRE(SaveRetainerItemChanges(fixture.Id(), std::span(&add, 1)).Succeeded());
    retainer = LoadStorage(fixture.Id());

    const auto stackOf = [](const std::vector<CharacterItemPackage>& packages)
    {
        return PackageOf(packages, kCharacterItemPackageNormal).items;
    };
    const auto wholeMove = [&](RetainerTransferDirection direction, const CharacterInventoryItem& item)
    {
        return MakeRequest(direction, kCharacterItemPackageNormal, 0, item, item.quantity);
    };

    const std::uint64_t before  = InstanceCount(kStackableItem);
    const std::uint64_t movedId = stackOf(working.itemPackages)[0].serverItemId;

    SECTION("entrust and retrieve each remove the merged-away row")
    {
        auto result = ExecuteRetainerTransfer(working, retainer, wholeMove(RetainerTransferDirection::Entrust, stackOf(working.itemPackages)[0]));
        REQUIRE(result.Saved());
        CHECK(InstanceCount(kStackableItem) == before - 1);
        CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", movedId) == 0);
        REQUIRE(stackOf(retainer.itemPackages).size() == 1);
        CHECK(stackOf(retainer.itemPackages)[0].quantity == 15);
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });

        // A partial retrieve splits a new player row, so the count returns to its start.
        result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Retrieve, kCharacterItemPackageNormal, 0, stackOf(retainer.itemPackages)[0], 4));
        REQUIRE(result.Saved());
        player.TrackServerItemIdForCleanup(stackOf(working.itemPackages)[0].serverItemId);
        CHECK(InstanceCount(kStackableItem) == before);

        // Retrieving the rest merges into that row and removes the retainer's.
        result = ExecuteRetainerTransfer(working, retainer, wholeMove(RetainerTransferDirection::Retrieve, stackOf(retainer.itemPackages)[0]));
        REQUIRE(result.Saved());
        CHECK(stackOf(retainer.itemPackages).empty());
        CHECK(stackOf(working.itemPackages)[0].quantity == 15);
        CHECK(InstanceCount(kStackableItem) == before - 1);
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    }

    SECTION("a lost save reply publishes nothing and the rows decide the count")
    {
        RetainerObservation database;
        database.loseCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, wholeMove(RetainerTransferDirection::Entrust, stackOf(working.itemPackages)[0]));
        }
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
        CHECK(stackOf(working.itemPackages).size() == 1);
        CHECK(stackOf(working.itemPackages)[0].quantity == 5);
        CHECK(stackOf(retainer.itemPackages)[0].quantity == 10);

        // The server did save, so the merged-away row is already gone.
        CHECK(InstanceCount(kStackableItem) == before - 1);
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::Saved);
        ApplyRetainerTransfer(working, retainer, transaction);
        CHECK(stackOf(working.itemPackages).empty());
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    }

    SECTION("a save the server never saw leaves every row")
    {
        RetainerObservation database;
        database.dropCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, wholeMove(RetainerTransferDirection::Entrust, stackOf(working.itemPackages)[0]));
        }
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK(stackOf(working.itemPackages)[0].quantity == 5);
        CHECK(InstanceCount(kStackableItem) == before);
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
        CHECK(InstanceCount(kStackableItem) == before);
        CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", movedId) == 1);
        CheckRelog(working, retainer, { kCharacterItemPackageNormal });
    }

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("changed stored metadata stops a transfer planned before the change", "[map][retainer][database][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    gear.modifiers->spiritbind  = 12;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working     = LoadPlayer(player.CharacterId());
    RetainerStorage retainer    = LoadStorage(fixture.Id());
    const auto      item        = working.itemPackages[0].items[0];
    const auto      request     = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 1, 1);
    auto            transaction = PlanRetainerTransfer(working, retainer, request);
    REQUIRE(transaction.planned);

    SECTION("durability")
    {
        REQUIRE(Exec("UPDATE item_instance_modifiers SET durability = durability - 1 WHERE item_instance_id = ?", item.serverItemId));
    }
    SECTION("materia")
    {
        REQUIRE(Exec("UPDATE item_instance_modifiers SET materia2 = 258 WHERE item_instance_id = ?", item.serverItemId));
    }
    SECTION("the modifier row is removed")
    {
        REQUIRE(Exec("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", item.serverItemId));
    }
    SECTION("a dealing row appears")
    {
        REQUIRE(Exec("INSERT INTO item_instance_dealing (item_instance_id) VALUES (?)", item.serverItemId));
    }

    static_cast<void>(SaveRetainerTransfer(transaction));
    CHECK(transaction.error == RetainerTransferError::StaleState);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    ApplyRetainerTransfer(working, retainer, transaction);
    CHECK(working.itemPackages[0].items.size() == 1);
    CHECK(retainer.itemPackages[0].items.empty());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", item.serverItemId) == 1);

    REQUIRE(Exec("DELETE FROM item_instance_dealing WHERE item_instance_id = ?", item.serverItemId));
    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("the catalog gil limit holds for a new retainer row in the database", "[map][retainer][database][retainer-storage]")
{
    std::uint32_t limit = 0;
    {
        auto rows = bahamut::db::PreparedStmt("SELECT max_stack FROM item WHERE item_id = ?", kGilItem);
        REQUIRE((rows && rows->Next()));
        limit = rows->Get<std::uint32_t>("max_stack");
    }
    REQUIRE(limit == 999999999U);

    auto player = bahamut::test::TestChar::Create(SeedPlayer({}, { MakeItem(0, kGilItem, limit + 1U) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto&     held     = PackageOf(working.itemPackages, kCharacterItemPackageCurrencyCrystals);
    REQUIRE(held.items.size() == 1);
    const auto gilRow = held.items[0];

    auto result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, gilRow, limit + 1U, limit));
    CHECK_FALSE(result.Saved());
    CHECK(result.error == RetainerTransferError::StackLimit);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);
    CHECK(PackageOf(working.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == limit + 1U);

    // The limit itself is a legal row, and the remainder stays with the player.
    result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, gilRow, limit, limit));
    player.TrackServerItemIdForCleanup(result.retainerAfter.items.empty() ? 0 : result.retainerAfter.items[0].serverItemId);
    REQUIRE(result.Saved());
    CHECK(PackageOf(working.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == 1);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == limit);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals });

    // One more gil cannot join the full stack.
    result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageCurrencyCrystals, 0, PackageOf(working.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0], 1, limit));
    CHECK(result.error == RetainerTransferError::StackLimit);
    CHECK(PackageOf(retainer.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0].quantity == limit);

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("character delete keeps a retainer another character still holds", "[map][retainer][database][retainer-storage]")
{
    auto first  = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 40) }));
    auto second = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kOtherItem, 3) }));
    REQUIRE(first.Error().empty());
    REQUIRE(second.Error().empty());
    RetainerFixture shared;
    REQUIRE(shared.Create());
    REQUIRE(Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", first.CharacterId(), shared.Id()));
    REQUIRE(Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", second.CharacterId(), shared.Id()));

    CharacterCore   firstWorking = LoadPlayer(first.CharacterId());
    RetainerStorage storage      = LoadStorage(shared.Id());
    const auto      entrusted    = ExecuteRetainerTransfer(firstWorking, storage, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, firstWorking.itemPackages[0].items[0], 15));
    REQUIRE(entrusted.Saved());
    const auto&         stored = PackageOf(storage.itemPackages, kCharacterItemPackageNormal).items[0];
    const std::uint64_t itemId = stored.serverItemId;
    first.TrackServerItemIdForCleanup(itemId);
    // A modifier row and a dealing row would go with an unshared retainer.
    REQUIRE(Exec("INSERT INTO item_instance_modifiers (item_instance_id, durability, main_quality, sub_quality1, sub_quality2, sub_quality3, param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5) VALUES (?, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)", itemId));

    const auto deleteCharacter = [](std::uint32_t characterId)
    {
        for (const std::string_view sql : bahamut::lobby::kDeleteCharacterDependentSql)
        {
            const std::size_t                          placeholders = static_cast<std::size_t>(std::count(sql.begin(), sql.end(), '?'));
            const std::vector<bahamut::db::BoundValue> params(placeholders, bahamut::db::BoundValue{ characterId });
            REQUIRE(static_cast<bool>(bahamut::db::GetDatabase().Execute(std::string(sql), params)));
        }
    };

    deleteCharacter(first.CharacterId());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", shared.Id()) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", shared.Id()) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", itemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instance_modifiers WHERE item_instance_id = ?", itemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_retainers WHERE retainer_id = ?", shared.Id()) == 1);
    const RetainerStorage reloaded = LoadStorage(shared.Id());
    REQUIRE(PackageOf(reloaded.itemPackages, kCharacterItemPackageNormal).items.size() == 1);
    CHECK(PackageOf(reloaded.itemPackages, kCharacterItemPackageNormal).items[0].quantity == 15);

    // Once the last owner goes, the retainer and everything it held go too.
    deleteCharacter(second.CharacterId());
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", shared.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", shared.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", itemId) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM item_instance_modifiers WHERE item_instance_id = ?", itemId) == 0);

    REQUIRE(shared.Cleanup());
    REQUIRE(first.Cleanup());
    REQUIRE(second.Cleanup());
}

TEST_CASE("a deleted durability-only modifier row stops the transfer", "[map][retainer][database][retainer-storage]")
{
    std::uint32_t catalogDurability = 0;
    {
        auto rows = bahamut::db::PreparedStmt("SELECT durability FROM item WHERE item_id = ?", kGearItem);
        REQUIRE((rows && rows->Next()));
        catalogDurability = rows->Get<std::uint32_t>("durability");
    }
    // The deleted row must not look like the catalog default.
    constexpr std::uint32_t kDurability = 321;
    REQUIRE(catalogDurability != kDurability);

    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = kDurability;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      item     = working.itemPackages[0].items[0];
    REQUIRE(item.modifiers.has_value());
    const auto request = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 1, 1);

    SECTION("before the save")
    {
        auto transaction = PlanRetainerTransfer(working, retainer, request);
        REQUIRE(transaction.planned);
        REQUIRE(Exec("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", item.serverItemId));
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.error == RetainerTransferError::StaleState);
        CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
        CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);
    }

    SECTION("a saved transfer whose row changes before reconciliation stays unknown")
    {
        RetainerObservation database;
        database.loseCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, request);
        }
        REQUIRE(transaction.resultCode == InventorySaveResult::Unknown);
        REQUIRE(Exec("UPDATE item_instance_modifiers SET durability = 300 WHERE item_instance_id = ?", item.serverItemId));
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
        ApplyRetainerTransfer(working, retainer, transaction);
        CHECK(working.itemPackages[0].items.size() == 1);
        CHECK(retainer.itemPackages[0].items.empty());
    }

    SECTION("a saved transfer whose row is deleted before reconciliation stays unknown")
    {
        RetainerObservation database;
        database.loseCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, request);
        }
        REQUIRE(transaction.resultCode == InventorySaveResult::Unknown);
        REQUIRE(Exec("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", item.serverItemId));
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
    }

    SECTION("an unsaved transfer whose row is deleted before reconciliation stays unknown")
    {
        RetainerObservation database;
        database.dropCommit = true;
        RetainerTransferTransaction transaction;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            transaction = ExecuteRetainerTransfer(working, retainer, request);
        }
        REQUIRE(transaction.resultCode == InventorySaveResult::Unknown);
        REQUIRE(Exec("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", item.serverItemId));
        static_cast<void>(SaveRetainerTransfer(transaction));
        CHECK(transaction.resultCode == InventorySaveResult::Unknown);
        CHECK_FALSE(transaction.Saved());
    }

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("an item equipped after planning is not entrusted", "[map][retainer][database][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working     = LoadPlayer(player.CharacterId());
    RetainerStorage retainer    = LoadStorage(fixture.Id());
    const auto      item        = working.itemPackages[0].items[0];
    auto            transaction = PlanRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 1, 1));
    REQUIRE(transaction.planned);

    // The equip lands after the plan, so neither stored package image changes.
    std::uint16_t equipClass = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
    SECTION("the stored main class")
    {
        equipClass = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
    }
    SECTION("the shared class 0 loadout")
    {
        equipClass = 0;
    }
    REQUIRE(Exec("INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, ?, 1, ?)", player.CharacterId(), equipClass, item.serverItemId));

    static_cast<void>(SaveRetainerTransfer(transaction));
    CHECK(transaction.error == RetainerTransferError::Equipped);
    CHECK(transaction.resultCode == InventorySaveResult::NotSaved);
    CHECK_FALSE(transaction.Saved());
    ApplyRetainerTransfer(working, retainer, transaction);
    CHECK(working.itemPackages[0].items.size() == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", item.serverItemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", fixture.Id()) == 0);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId) == 1);

    REQUIRE(Exec("DELETE FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId));
    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("an item equipped only for another class is entrusted and its reference removed", "[map][retainer][database][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      item     = working.itemPackages[0].items[0];

    // The seeded main class is not class 3, so that loadout is inactive.
    REQUIRE(ScalarCount("SELECT COUNT(*) AS total FROM chara_parametersave WHERE character_id = ? AND main_skill = 22", player.CharacterId()) == 1);
    REQUIRE(Exec("INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, 3, 1, ?)", player.CharacterId(), item.serverItemId));

    const auto result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 1, 1));
    REQUIRE(result.Saved());
    CHECK(working.itemPackages[0].items.empty());
    REQUIRE(retainer.itemPackages[0].items.size() == 1);
    CHECK(retainer.itemPackages[0].items[0].serverItemId == item.serverItemId);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE item_instance_id = ?", item.serverItemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", item.serverItemId) == 0);
    // A discard unlinks every loadout reference, so none dangles after the move.
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId) == 0);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal });

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("after a persisted class switch the previous class's weapon is entrusted", "[map][retainer][database][retainer-storage]")
{
    CharacterInventoryItem gear = MakeItem(0, kGearItem, 1);
    gear.modifiers              = CharacterItemModifiers{};
    gear.modifiers->durability  = 321;
    auto player                 = bahamut::test::TestChar::Create(SeedPlayer({ gear }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    // The weapon is worn for the stored main class, thaumaturge.
    CharacterCore working = LoadPlayer(player.CharacterId());
    const auto    item    = working.itemPackages[0].items[0];
    REQUIRE(Exec("INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, ?, 1, ?)", player.CharacterId(), static_cast<std::uint8_t>(bahamut::ClassId::Thm), item.serverItemId));
    working                  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    REQUIRE_FALSE(working.activeEquipment.entries.empty());

    const auto request = MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 1, 1);
    {
        const auto worn = PlanRetainerTransfer(working, retainer, request);
        CHECK_FALSE(worn.planned);
        CHECK(worn.error == RetainerTransferError::Equipped);
    }

    // The class switch persists the new main class; the reload wears gladiator gear.
    REQUIRE(SavePlayerClassJob(player.CharacterId(), bahamut::ClassId::Gla, bahamut::kNoClassId).Succeeded());
    working = LoadPlayer(player.CharacterId());
    CHECK(working.parameters.mainSkill == bahamut::ClassId::Gla);
    CHECK(working.activeEquipment.entries.empty());

    const auto result = ExecuteRetainerTransfer(working, retainer, request);
    REQUIRE(result.Saved());
    CHECK(working.itemPackages[0].items.empty());
    REQUIRE(retainer.itemPackages[0].items.size() == 1);
    CHECK(retainer.itemPackages[0].items[0].serverItemId == item.serverItemId);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM retainer_inventory WHERE item_instance_id = ?", item.serverItemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", item.serverItemId) == 0);
    // The thaumaturge loadout no longer points at the moved instance.
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId) == 0);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal });

    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}

TEST_CASE("a partial entrust of a stack an inactive loadout references keeps that reference", "[map][retainer][database][retainer-storage]")
{
    auto player = bahamut::test::TestChar::Create(SeedPlayer({ MakeItem(0, kStackableItem, 5) }));
    REQUIRE(player.Error().empty());
    RetainerFixture fixture;
    REQUIRE(fixture.Create());

    CharacterCore   working  = LoadPlayer(player.CharacterId());
    RetainerStorage retainer = LoadStorage(fixture.Id());
    const auto      item     = working.itemPackages[0].items[0];

    // Class 3 is not the seeded main class, so that loadout is inactive.
    REQUIRE(ScalarCount("SELECT COUNT(*) AS total FROM chara_parametersave WHERE character_id = ? AND main_skill = 22", player.CharacterId()) == 1);
    REQUIRE(Exec("INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, 3, 1, ?)", player.CharacterId(), item.serverItemId));

    const auto result = ExecuteRetainerTransfer(working, retainer, MakeRequest(RetainerTransferDirection::Entrust, kCharacterItemPackageNormal, 0, item, 2, 99));
    REQUIRE(result.Saved());
    player.TrackServerItemIdForCleanup(result.retainerAfter.items[0].serverItemId);
    REQUIRE(working.itemPackages[0].items.size() == 1);
    CHECK(working.itemPackages[0].items[0].serverItemId == item.serverItemId);
    CHECK(working.itemPackages[0].items[0].quantity == 3);
    REQUIRE(retainer.itemPackages[0].items.size() == 1);
    CHECK(retainer.itemPackages[0].items[0].quantity == 2);
    CHECK(retainer.itemPackages[0].items[0].serverItemId != item.serverItemId);
    // The remaining stack is still the instance the loadout names.
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory WHERE item_instance_id = ?", item.serverItemId) == 1);
    CHECK(ScalarCount("SELECT COUNT(*) AS total FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId) == 1);
    CheckRelog(working, retainer, { kCharacterItemPackageNormal });

    REQUIRE(Exec("DELETE FROM chara_inventory_equipment WHERE item_instance_id = ?", item.serverItemId));
    REQUIRE(fixture.Cleanup());
    REQUIRE(player.Cleanup());
}
