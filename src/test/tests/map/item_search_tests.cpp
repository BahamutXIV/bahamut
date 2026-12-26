#include "map_runtime_tests_common.h"

#include "inventory/bazaar.h"
#include "protocol/game/s2c/0x01db_retainer_result_body.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace
{

using namespace bahamut::map;
using Packets = std::vector<bahamut::protocol::SubPacket>;

constexpr std::uint32_t kSwordItem = 4030001;
constexpr std::uint32_t kCapItem   = 8030001;
constexpr std::uint32_t kSwordKind = 5006;
constexpr std::uint32_t kCapKind   = 7016;

CharacterInventoryItem Listed(std::uint64_t serverItemId, std::uint32_t itemId, std::uint32_t quantity, std::uint32_t price, std::uint8_t mode)
{
    CharacterInventoryItem item{ serverItemId, itemId, quantity, 1, std::nullopt, std::nullopt };
    item.dealing                   = CharacterItemDealing{};
    item.dealing->dealingMode      = kBazaarDealingMode;
    item.dealing->dealingTag       = kBazaarDealingTag;
    item.dealing->dealingAttached2 = price;
    item.dealing->bazaarMode       = mode;
    return item;
}

MapLuaItemEntry Catalog(std::uint32_t itemId, std::string name, std::uint32_t kind, std::int32_t level)
{
    MapLuaItemEntry entry;
    entry.itemId         = itemId;
    entry.name           = std::move(name);
    entry.kind           = static_cast<std::int32_t>(kind);
    entry.equipmentLevel = level;
    return entry;
}

// Puts the session in the Limsa wards as a seller.
void StandInWards(MapSession& session, std::int32_t district, std::vector<CharacterInventoryItem> listings)
{
    session.zoneId                            = 134;
    session.zoneInComplete                    = true;
    session.character->currentPrivateArea     = std::nullopt;
    session.character->currentPrivateAreaType = 0;
    session.character->vars.push_back({ "marketDistrict", district, 0 });
    std::erase_if(session.character->itemPackages, [](const auto& package)
                  {
                      return package.packageId == kCharacterItemPackageBazaar;
                  });
    session.character->itemPackages.push_back({ kCharacterItemPackageBazaar, std::move(listings) });
}

// The logged-in player, standing in the Limsa wards under the second district.
struct Market
{
    PrimedMapRuntime<FakeMapLuaRuntime> primed{ MakeCharacter(), { 23001, 133, 134 } };
    MapSession*                         session = nullptr;
    bool                                opened  = true;

    explicit Market(std::vector<CharacterInventoryItem> listings)
    {
        primed.luaRuntime.itemDataEntries = { Catalog(kSwordItem, "Bronze Gladius", kSwordKind, 7), Catalog(kCapItem, "Hempen Doublet", kCapKind, 30) };
        session                           = primed.runtime.Sessions().GetSession(0x100);
        REQUIRE(session);
        StandInWards(*session, 2, std::move(listings));
        session->character->parameters.hp = 100U;
    }

    Packets Request(std::uint16_t opcode, std::size_t size, const std::vector<std::pair<std::size_t, std::uint32_t>>& words, const std::string& text = {})
    {
        std::vector<std::uint8_t> payload(size, 0);
        for (const auto& [offset, value] : words)
        {
            for (std::size_t i = 0; i != 4; ++i)
            {
                payload[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
            }
        }
        if (!text.empty())
        {
            std::copy(text.begin(), text.end(), payload.begin() + 0x18);
        }
        session->localVars.erase("itemSearchZone");
        if (opened)
        {
            session->localVars["itemSearchZone"] = session->zoneId;
        }
        const auto packet = bahamut::protocol::MakeGameMessageSubPacket(opcode, 0x100, payload);
        REQUIRE(packet);
        const auto result = ProcessClientPacket(primed.runtime, *packet);
        REQUIRE(result.Succeeded());
        return result.clientSends;
    }

    Packets List(std::uint32_t kind, std::uint32_t city = 202, std::uint32_t district = 1, std::uint32_t maximum = 255, std::uint32_t minimum = 1)
    {
        return Request(0x01D8, 24, { { 0, city }, { 4, district }, { 8, kind }, { 12, maximum }, { 16, minimum } });
    }
};

std::vector<std::uint16_t> Opcodes(const Packets& packets)
{
    std::vector<std::uint16_t> opcodes;
    for (const auto& packet : packets)
    {
        opcodes.push_back(packet.GameOpcode().value_or(0));
    }
    return opcodes;
}

// Item ids of a begin, rows, end list reply.
std::vector<std::uint32_t> ListedItems(const Packets& packets)
{
    REQUIRE(Opcodes(packets) == std::vector<std::uint16_t>{ 0x01D7, 0x01D8, 0x01D9 });
    std::vector<std::uint32_t> items;
    const auto&                body = packets[1].payload;
    for (std::uint32_t i = 0; i != ReadUInt32At(body, 0); ++i)
    {
        items.push_back(ReadUInt32At(body, 4 + 4 * i));
        CHECK(ReadUInt32At(body, 0x104 + 4 * i) == 1U);
    }
    return items;
}

} // namespace

TEST_CASE("item search list returns each matching item once and always ends", "[map][search][item-search]")
{
    Market market({ Listed(1, kSwordItem, 1, 900, 11), Listed(2, kSwordItem, 1, 700, 11), Listed(3, kCapItem, 1, 50, 11) });

    CHECK(ListedItems(market.List(kSwordKind)) == std::vector<std::uint32_t>{ kSwordItem });
    CHECK(ListedItems(market.List(9999)).empty());
    CHECK(ListedItems(market.List(kSwordKind, 204)).empty());
    CHECK(ListedItems(market.List(kSwordKind, 1)).empty());
    // Level bounds apply in the three tailoring districts only.
    CHECK(ListedItems(market.List(kCapKind, 202, 6, 20, 1)).empty());
    CHECK(ListedItems(market.List(kCapKind, 202, 7, 40, 21)) == std::vector<std::uint32_t>{ kCapItem });
    CHECK(ListedItems(market.List(kCapKind, 202, 9, 20, 1)) == std::vector<std::uint32_t>{ kCapItem });
}

TEST_CASE("item search matches text against item names", "[map][search][item-search]")
{
    Market     market({ Listed(1, kSwordItem, 1, 900, 11), Listed(2, kCapItem, 1, 50, 11) });
    const auto search = [&](const std::string& text)
    {
        return ListedItems(market.Request(0x01DF, 280, { { 0, 202 } }, text));
    };
    CHECK(search("GLAD") == std::vector<std::uint32_t>{ kSwordItem });
    CHECK(search("nothing").empty());
    CHECK(search("").empty());
}

TEST_CASE("item search covers only sellers in the city wards with a named district", "[map][search][item-search]")
{
    Market market({ Listed(1, kSwordItem, 1, 900, 11) });
    REQUIRE(ListedItems(market.List(kSwordKind)).size() == 1U);
    auto& district = market.session->character->vars.back();
    district.value = 20;
    CHECK(ListedItems(market.List(kSwordKind)).empty());
    district.value         = 2;
    market.session->zoneId = 133;
    CHECK(ListedItems(market.List(kSwordKind)).empty());
}

TEST_CASE("item search refuses a city other than the requester's", "[map][search][item-search]")
{
    Market         market({});
    ZoneDefinition gridania = MakeZone(150);
    gridania.regionId       = 103;
    REQUIRE(market.primed.zoneRegistry.AddZone(gridania) == ZoneRegistryError::None);
    CharacterCore other = MakeCharacter();
    other.id            = 0x101;
    std::vector<bahamut::test::TestChar> fixtures;
    fixtures.push_back(bahamut::test::TestChar::Create(std::move(other)));
    PrimeSecondSession(fixtures, market.primed.runtime, 0x101);
    MapSession* seller = market.primed.runtime.Sessions().GetSession(0x101);
    REQUIRE(seller);
    StandInWards(*seller, 1, { Listed(1, kSwordItem, 1, 900, 11) });
    market.session = market.primed.runtime.Sessions().GetSession(0x100);

    market.session->zoneId = 23001;
    CHECK(ListedItems(market.List(kSwordKind)) == std::vector<std::uint32_t>{ kSwordItem });
    market.session->zoneId = 150;
    CHECK(ListedItems(market.List(kSwordKind)).empty());
    CHECK(ListedItems(market.Request(0x01DF, 280, { { 0, 202 } }, "gladius")).empty());
    CHECK(Opcodes(market.Request(0x01D9, 16, { { 0, 202 }, { 4, kSwordKind }, { 8, kSwordItem } })) ==
          std::vector<std::uint16_t>{ 0x01DA, 0x01DC });
}

TEST_CASE("item search price rows carry the listing and are ordered by unit price", "[map][search][item-search]")
{
    // A stack at 30 each, a lot of 4 for 100, one single at 900.
    Market     market({ Listed(1, kSwordItem, 1, 900, 11), Listed(2, kSwordItem, 5, 30, 12), Listed(3, kSwordItem, 4, 100, 13) });
    const auto price = [&](std::uint32_t itemId)
    {
        return market.Request(0x01D9, 16, { { 0, 202 }, { 4, kSwordKind }, { 8, itemId } });
    };

    const auto packets = price(kSwordItem);
    REQUIRE(Opcodes(packets) == std::vector<std::uint16_t>{ 0x01DA, 0x01DB, 0x01DC });
    CHECK(ReadUInt32At(packets[0].payload, 0x10) == 1U);
    const auto& body = packets[1].payload;
    REQUIRE(ReadUInt32At(body, 0x0C) == 3U);
    REQUIRE(body.size() == 0x10U + 3U * 0x80U);
    const auto row = [&](std::size_t index, std::size_t offset)
    {
        return ReadUInt32At(body, 0x10 + index * 0x80 + offset);
    };
    CHECK(row(0, 0x00) == 3U);
    CHECK(row(0, 0x04) == 0U);
    CHECK(row(0, 0x08) == kSwordItem);
    CHECK(row(0, 0x0C) == 1U);
    CHECK(row(0, 0x10) == 100U);
    CHECK(row(0, 0x14) == 4U);
    CHECK(body[0x10 + 0x18] == 1);
    CHECK(body[0x10 + 0x19] == 1);
    CHECK(PayloadMatchesString(packets[1], 0x10 + 0x1C, market.session->character->name));
    CHECK(row(1, 0x10) == 150U);
    CHECK(row(1, 0x14) == 5U);
    CHECK(body[0x10 + 0x80 + 0x18] == 0);
    CHECK(row(2, 0x10) == 900U);

    CHECK(Opcodes(price(kCapItem)) == std::vector<std::uint16_t>{ 0x01DA, 0x01DC });
}

TEST_CASE("item search price reply stops at the client cache size", "[map][search][item-search]")
{
    std::vector<CharacterInventoryItem> listings;
    for (std::uint32_t i = 0; i != 23; ++i)
    {
        listings.push_back(Listed(i + 1, kSwordItem, 1, 100 + i, 11));
    }
    Market     market(std::move(listings));
    const auto packets = market.Request(0x01D9, 16, { { 0, 202 }, { 4, kSwordKind }, { 8, kSwordItem } });
    REQUIRE(Opcodes(packets) == std::vector<std::uint16_t>{ 0x01DA, 0x01DB, 0x01DB, 0x01DB, 0x01DC });
    CHECK(ReadUInt32At(packets[1].payload, 0x0C) + ReadUInt32At(packets[2].payload, 0x0C) + ReadUInt32At(packets[3].payload, 0x0C) == 20U);
}

TEST_CASE("item search serves only a living requester who opened it in this zone", "[map][search][item-search]")
{
    Market market({ Listed(1, kSwordItem, 1, 900, 11) });
    REQUIRE(ListedItems(market.List(kSwordKind)).size() == 1U);

    market.opened = false;
    CHECK(ListedItems(market.List(kSwordKind)).empty());
    CHECK(ListedItems(market.Request(0x01DF, 280, { { 0, 202 } }, "gladius")).empty());
    CHECK(Opcodes(market.Request(0x01D9, 16, { { 0, 202 }, { 4, kSwordKind }, { 8, kSwordItem } })) ==
          std::vector<std::uint16_t>{ 0x01DA, 0x01DC });

    market.opened                            = true;
    market.session->character->parameters.hp = 0U;
    CHECK(ListedItems(market.List(kSwordKind)).empty());
}

TEST_CASE("item search history ends without rows", "[map][search][item-search]")
{
    Market     market({ Listed(1, kSwordItem, 1, 900, 11) });
    const auto packets = market.Request(0x01DA, 16, { { 0, 202 }, { 4, kSwordKind }, { 8, kSwordItem } });
    REQUIRE(Opcodes(packets) == std::vector<std::uint16_t>{ 0x01DD });
    CHECK(packets[0].payload[0x0C] == 0);
    CHECK(packets[0].payload[0x0E] == 2);
}

TEST_CASE("item search purchase answers a listing that is not there with a refusal and a close", "[map][search][item-search]")
{
    Market market({});
    // Without a gil entry the request would stop before the listing lookup.
    market.primed.luaRuntime.itemDataEntries.push_back(Catalog(1000001, "Gil", 0, 0));
    static_cast<void>(market.primed.runtime.DrainPendingSessionSends(0x100));
    const auto packets = market.Request(0x01DE, 64, { { 0, 77 }, { 8, kSwordItem }, { 24, 1 } });
    CHECK(Opcodes(packets) == std::vector<std::uint16_t>{ 0x0166, 0x01E1 });
}

TEST_CASE("item search price rows refuse a zero quantity", "[map][search][item-search]")
{
    std::vector<bahamut::protocol::map::ItemSearchPriceRow> rows(1);
    CHECK_FALSE(bahamut::protocol::map::BuildRetainerResultBodyPacket(0x100, rows));
    rows[0].quantity = 1;
    CHECK(bahamut::protocol::map::BuildRetainerResultBodyPacket(0x100, rows));
}
