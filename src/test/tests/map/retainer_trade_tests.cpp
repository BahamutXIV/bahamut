#include "harness/starter_actions.h"
#include "map/map_runtime_movement.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "common/db/fake_database.h"
#include "db/database.h"
#include "harness/test_application.h"
#include "harness/test_char.h"
#include "harness/test_player.h"
#include "inventory/bazaar.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "lua/lua_handle_resolver.h"
#include "lua/map_lua_item_data.h"
#include "parameter_data.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/inventory_list.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "retainer_meeting.h"
#include "session_lifecycle.h"

// Entrust (32) and retrieve (31) through the production retainer menu: the
// widget result reaches player:transferRetainerItem, which runs the
// one-transaction transfer for the summoned retainer, and the host applies a
// saved result into the session and queues the package updates.

namespace
{

using namespace bahamut::map;
using bahamut::db::testing::ScopedDatabaseInstall;
using bahamut::lua::LuaEntityKey;
using bahamut::lua::LuaHandleValue;
using bahamut::protocol::MapServerOpcode;
using bahamut::test::map_lua_runtime::LuaRuntimeNumber;

constexpr std::uint32_t kStackItem  = 10007005U;
constexpr std::uint32_t kOtherItem  = 10007006U;
constexpr std::uint32_t kUniqueItem = 10007007U;
constexpr std::uint32_t kGearItem   = 4070001U;
constexpr std::uint32_t kGilItem    = 1000001U;
constexpr std::uint32_t kZoneId     = 23001U;
// Storage package ids: the stock client's item reference carries them directly.
constexpr double kNormal   = 0.0;
constexpr double kGil      = 99.0;
constexpr double kRetrieve = 31.0;
constexpr double kEntrust  = 32.0;

constexpr std::string_view kOrdinaryRetainerConditions =
    R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],"pushWithCircleEventConditions":[{"radius":"6.0","outwards":"true","silent":"true","conditionName":"outChara"}]})";

template <typename... Args>
bool Exec(const std::string& query, Args&&... args)
{
    return static_cast<bool>(bahamut::db::PreparedStmt(query, std::forward<Args>(args)...));
}

std::optional<std::uint64_t> Count(const std::string& query, std::uint64_t id)
{
    auto rows = bahamut::db::PreparedStmt(query, id);
    if (!rows || !rows->Next())
    {
        return std::nullopt;
    }
    return rows->Get<std::uint64_t>("total");
}

CharacterInventoryItem Stack(std::uint32_t itemId, std::uint32_t quantity)
{
    CharacterInventoryItem item;
    item.itemId   = itemId;
    item.quantity = quantity;
    item.quality  = 1;
    return item;
}

CharacterCore Seed(std::string name, std::vector<CharacterInventoryItem> normal, std::vector<CharacterInventoryItem> currency = {})
{
    auto core     = MakeCharacter();
    core.id       = 0;
    core.name     = std::move(name);
    core.position = CharacterPosition{ 10.0, 5.0, 0.0, 0.0 };
    core.itemPackages.clear();
    core.itemPackages.push_back({ kCharacterItemPackageNormal, std::move(normal) });
    core.itemPackages.push_back({ kCharacterItemPackageBazaar, {} });
    core.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, std::move(currency) });
    core.activeEquipment.entries.clear();
    // A character with play time is not on its first login, so no starter gear is granted.
    core.playTime = 3600;
    return core;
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

// A retainers row linked to a character, with cleanup of everything it holds.
class OwnedRetainer
{
public:
    OwnedRetainer() = default;

    OwnedRetainer(const OwnedRetainer&)            = delete;
    OwnedRetainer& operator=(const OwnedRetainer&) = delete;

    ~OwnedRetainer()
    {
        static_cast<void>(Cleanup());
    }

    bool Create(std::uint32_t characterId, std::string_view name)
    {
        static std::uint32_t next     = 4220000000U;
        const std::uint32_t  id       = next++;
        const bool           classRow = Exec("INSERT INTO actor_class (id, class_path, display_name_id, property_flags, event_conditions) VALUES (?, '/Chara/Npc/Retainer/OrdinaryRetainer', 1000049, 19, ?)", id, std::string(kOrdinaryRetainerConditions));
        const bool           graphic  = classRow && Exec("INSERT INTO actor_class_graphic (id) VALUES (?)", id);
        const bool           row      = graphic && Exec("INSERT INTO retainers (id, name, actor_class_id, place_name, level) VALUES (?, ?, ?, 1, 1)", id, std::string(name), id);
        const bool           link     = row && Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", characterId, id);
        if (!link)
        {
            RemoveRows(id);
            return false;
        }
        id_ = id;
        return true;
    }

    std::uint32_t Id() const
    {
        return id_;
    }

    struct Stored
    {
        std::uint16_t package;
        std::uint16_t slot;
        std::uint64_t instanceId;
        std::uint32_t itemId;
        std::uint32_t quantity;
    };

    bool Store(const std::vector<Stored>& rows)
    {
        std::vector<ItemChange> operations;
        for (const Stored& row : rows)
        {
            ItemChange operation;
            operation.kind              = ItemChangeKind::AddItem;
            operation.packageId         = row.package;
            operation.slot              = row.slot;
            operation.item.serverItemId = row.instanceId;
            operation.item.itemId       = row.itemId;
            operation.item.quantity     = row.quantity;
            operation.item.quality      = 1;
            operations.push_back(std::move(operation));
        }
        return SaveRetainerItemChanges(id_, operations).Succeeded();
    }

    bool Unlink(std::uint32_t characterId)
    {
        return Exec("DELETE FROM chara_retainers WHERE character_id = ? AND retainer_id = ?", characterId, id_);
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
        return RemoveRows(id) && ok;
    }

private:
    static bool RemoveRows(std::uint32_t id)
    {
        bool ok = Exec("DELETE FROM chara_retainers WHERE retainer_id = ?", id);
        ok      = Exec("DELETE FROM retainers WHERE id = ?", id) && ok;
        ok      = Exec("DELETE FROM actor_class_graphic WHERE id = ?", id) && ok;
        return Exec("DELETE FROM actor_class WHERE id = ?", id) && ok;
    }

    std::uint32_t id_ = 0;
};

std::uint32_t RetainerActorId()
{
    return MakeNpcActorId(kZoneId, kRetainerActorNumber);
}

// A session of the test zone holding a summoned retainer bound to the character.
MapSession SummonedSession(std::uint32_t characterId, std::uint32_t retainerId)
{
    MapSession session    = bahamut::test::map_lua_runtime::MakeSession();
    session.character->id = characterId;
    if (retainerId != 0)
    {
        RetainerMeetingRetainerState summoned;
        summoned.retainerId            = retainerId;
        summoned.ownerCharacterId      = characterId;
        summoned.actorId               = RetainerActorId();
        summoned.customDisplayName     = "Trade";
        session.currentSpawnedRetainer = summoned;
        session.sentRetainerSpawn      = true;
    }
    return session;
}

MapLuaItemEntry Catalog(std::uint32_t itemId, std::uint32_t maxStack, bool isRare = false)
{
    MapLuaItemEntry entry;
    entry.itemId   = itemId;
    entry.maxStack = maxStack;
    entry.isRare   = isRare;
    return entry;
}

struct Reply
{
    bool                                      present = false;
    bool                                      value   = false;
    double                                    code    = 0.0;
    std::vector<bahamut::protocol::SubPacket> sends;
};

// Runs the production OrdinaryRetainer.lua through the real Lua host and sol2
// coroutines with the player loaded from the database and the retainer bound.
class TradeMenu
{
public:
    TradeMenu(CharacterCore player, std::uint32_t retainerId, std::vector<MapLuaItemEntry> items = {})
    : host_(bahamut::test::map_lua_runtime::ProjectScriptsRoot())
    , actor_{ RetainerActorId(), "OrdinaryRetainer", 3001101U, "chara/npc/retainer/OrdinaryRetainer", "OrdinaryRetainer" }
    , runtime_(host_, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{ actor_ }, std::move(items))
    , session_(SummonedSession(player.id, retainerId))
    {
        session_.character = std::move(player);
    }

    ~TradeMenu()
    {
        if (last_.eventCoroutineId != 0)
        {
            runtime_.ReleaseCoroutine(last_.eventCoroutineId);
        }
    }

    TradeMenu(const TradeMenu&)            = delete;
    TradeMenu& operator=(const TradeMenu&) = delete;

    MapSession& Session()
    {
        return session_;
    }

    // The menu's item trade choice, then the widget open and waiting for a result.
    void Open()
    {
        StartMenu();
        Answer(1.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemTrade", 1.0));
        Answer(1.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemTrade", 2.0));
        session_.pendingClientSends.clear();
    }

    // The menu's bazaar choice, then the item list waiting for a selection.
    void OpenList()
    {
        StartMenu();
        Answer(2.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemList", 1.0));
        Answer(1.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemList", 2.0));
        session_.pendingClientSends.clear();
    }

    // A discard selection as the stock list caller returns it. The list stays
    // open after a saved discard and closes after a refused one.
    Reply Discard(double package, double index, double count)
    {
        const std::vector<MapLuaRuntimeActionArgument> values = {
            LuaRuntimeNumber(13.0),
            ItemRef(RetainerActorId(), static_cast<std::uint8_t>(index), static_cast<std::uint8_t>(package)),
            LuaRuntimeNumber(0.0),
            LuaRuntimeNumber(0.0),
            LuaRuntimeNumber(package + 1.0),
            LuaRuntimeNumber(0.0),
            LuaRuntimeNumber(count),
            LuaRuntimeNumber(0.0),
        };
        const Reply reply = Resume(values);
        Answer(0.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemList", reply.value ? 2.0 : 3.0));
        return reply;
    }

    void StartMenu()
    {
        session_.currentEventOwner = actor_.actorId;
        session_.currentEventType  = 0;
        session_.currentEventName  = "talkDefault";
        last_                      = runtime_.CallEventStartedHook(session_, kZoneId, "sea0Field01");
        INFO(last_.message);
        REQUIRE(last_.Succeeded());
        REQUIRE(HasClientCall("eventTalkRetainerMenu"));
    }

    // One widget result as the stock client's caller returns it: the code, the
    // selected item reference (resolved on the retainer for 31 and on the
    // player for 32; actorId, unknown, slot and storage package), the widget
    // package and the count. refActor overrides the reference's owner.
    Reply Trade(double code, double package, double index, double count, std::optional<std::uint32_t> refActor = std::nullopt)
    {
        const std::uint32_t actor         = refActor.value_or(code == 32.0 ? session_.character->id : RetainerActorId());
        const double        widgetPackage = package == 99.0 ? 100.0 : package + 1.0;
        return TradeRaw({ LuaRuntimeNumber(code), ItemRef(actor, static_cast<std::uint8_t>(index), static_cast<std::uint8_t>(package)), LuaRuntimeNumber(widgetPackage), LuaRuntimeNumber(count) });
    }

    // Any result tuple, answered like the client: the server's reply and the
    // packets queued with it, then the next wait for a result.
    Reply TradeRaw(const std::vector<MapLuaRuntimeActionArgument>& values)
    {
        const Reply reply = Resume(values);
        Answer(0.0);
        REQUIRE(HasClientCall("eventTalkRetainerItemTrade", 2.0));
        return reply;
    }

    Reply Resume(const std::vector<MapLuaRuntimeActionArgument>& values)
    {
        last_ = runtime_.ResumeEventCoroutine(session_, kZoneId, "sea0Field01", last_.eventCoroutineId, values);
        INFO(last_.message);
        REQUIRE(last_.Succeeded());

        Reply reply;
        for (const MapLuaRuntimeAction& action : last_.runtimeActions)
        {
            if (action.kind == MapLuaRuntimeActionKind::RunEventFunction && action.eventFunctionName == "eventReturnResult")
            {
                REQUIRE(action.luaParams.size() >= 2);
                REQUIRE(action.luaParams[1].type == MapLuaRuntimeActionArgumentType::Boolean);
                reply.present = true;
                reply.code    = action.luaParams[0].numberValue;
                reply.value   = action.luaParams[1].boolValue;
            }
        }
        reply.sends = std::move(session_.pendingClientSends);
        session_.pendingClientSends.clear();
        return reply;
    }

    static MapLuaRuntimeActionArgument ItemRef(std::uint32_t actorId, std::uint8_t slot, std::uint8_t package)
    {
        MapLuaRuntimeActionArgument argument;
        argument.type             = MapLuaRuntimeActionArgumentType::ItemRef;
        argument.actorId          = actorId;
        argument.itemRefUnknown   = 0x71;
        argument.itemRefSlot      = slot;
        argument.itemRefPackageId = package;
        return argument;
    }

private:
    void Answer(double value)
    {
        const std::array<MapLuaRuntimeActionArgument, 1> arguments = { LuaRuntimeNumber(value) };
        last_                                                      = runtime_.ResumeEventCoroutine(session_, kZoneId, "sea0Field01", last_.eventCoroutineId, arguments);
        INFO(last_.message);
        REQUIRE(last_.Succeeded());
    }

    bool HasClientCall(std::string_view name, std::optional<double> mode = std::nullopt) const
    {
        return std::any_of(last_.runtimeActions.begin(), last_.runtimeActions.end(), [&](const auto& action)
                           {
                               if (action.kind != MapLuaRuntimeActionKind::RunEventFunction || action.eventFunctionName != name)
                               {
                                   return false;
                               }
                               return !mode.has_value() || (!action.luaParams.empty() && action.luaParams.front().numberValue == *mode);
                           });
    }

    bahamut::lua::LuaHost  host_;
    MapLuaStaticActorEntry actor_;
    LuaHostMapRuntime      runtime_;
    MapSession             session_;
    MapLuaRuntimeStatus    last_;
};

struct Record
{
    std::uint64_t instanceId;
    std::uint32_t quantity;
    std::uint32_t itemId;
    std::uint16_t slot;

    friend bool operator==(const Record&, const Record&) = default;
};

// The item records of one inventory list packet: one record for the x01
// packet, otherwise the count the x08 packet carries after its record area.
std::vector<Record> RecordsOf(const bahamut::protocol::SubPacket& packet)
{
    std::size_t count = 0;
    if (packet.GameOpcode() == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX01))
    {
        count = 1;
    }
    else if (packet.GameOpcode() == static_cast<std::uint16_t>(MapServerOpcode::InventoryListX08))
    {
        count = ReadUInt32At(packet.payload, 0x380);
    }
    std::vector<Record> records;
    for (std::size_t index = 0; index < count; ++index)
    {
        const std::size_t base = index * bahamut::protocol::map::kInventoryItemRecordSize;
        records.push_back({ ReadUInt64At(packet.payload, base),
                            ReadUInt32At(packet.payload, base + 8),
                            ReadUInt32At(packet.payload, base + 12),
                            static_cast<std::uint16_t>(packet.payload[base + 16] | (packet.payload[base + 17] << 8)) });
    }
    return records;
}

std::vector<std::uint16_t> Opcodes(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    std::vector<std::uint16_t> opcodes;
    for (const auto& packet : sends)
    {
        opcodes.push_back(packet.GameOpcode().value_or(0));
    }
    return opcodes;
}

std::vector<std::uint16_t> Sequence(std::initializer_list<MapServerOpcode> opcodes)
{
    std::vector<std::uint16_t> sequence;
    for (const MapServerOpcode opcode : opcodes)
    {
        sequence.push_back(static_cast<std::uint16_t>(opcode));
    }
    return sequence;
}

std::uint16_t U16At(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    return static_cast<std::uint16_t>(packet.payload[offset] | (packet.payload[offset + 1] << 8));
}

std::vector<std::uint8_t> Bytes(const bahamut::protocol::SubPacket& packet)
{
    return std::vector<std::uint8_t>(packet.payload.begin(), packet.payload.end());
}

// 0x016D UpdateStart: the mode byte, then padding.
std::vector<std::uint8_t> UpdateStartBytes(std::uint8_t mode)
{
    return { mode, 0, 0, 0, 0, 0, 0, 0 };
}

// 0x0146 PackageStart: actor u32, capacity u16, package, padding.
std::vector<std::uint8_t> PackageStartBytes(std::uint32_t actor, std::uint16_t capacity, std::uint8_t package)
{
    return { static_cast<std::uint8_t>(actor), static_cast<std::uint8_t>(actor >> 8), static_cast<std::uint8_t>(actor >> 16), static_cast<std::uint8_t>(actor >> 24), static_cast<std::uint8_t>(capacity), static_cast<std::uint8_t>(capacity >> 8), package, 0 };
}

const CharacterItemPackage& PackageOf(const std::vector<CharacterItemPackage>& packages, std::uint16_t id)
{
    return *std::find_if(packages.begin(), packages.end(), [id](const auto& package)
                         {
                             return package.packageId == id;
                         });
}

bool SameItems(const CharacterItemPackage& left, const CharacterItemPackage& right)
{
    if (left.items.size() != right.items.size())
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

// The state a relog would see equals the session's working state.
void CheckRelog(TradeMenu& menu)
{
    const CharacterCore reloaded = LoadPlayer(menu.Session().character->id);
    for (const std::uint16_t package : { kCharacterItemPackageNormal, kCharacterItemPackageCurrencyCrystals })
    {
        CAPTURE(package);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, package), PackageOf(reloaded.itemPackages, package)));
    }
}

// Every instance either side holds now, so cleanup finds runtime-created rows.
void TrackAll(bahamut::test::TestChar& owner, std::uint32_t retainerId)
{
    const CharacterCore   player   = LoadPlayer(owner.CharacterId());
    const RetainerStorage retainer = LoadStorage(retainerId);
    for (const CharacterItemPackage& package : player.itemPackages)
    {
        for (const CharacterInventoryItem& item : package.items)
        {
            owner.TrackServerItemIdForCleanup(item.serverItemId);
        }
    }
    for (const CharacterItemPackage& package : retainer.itemPackages)
    {
        for (const CharacterInventoryItem& item : package.items)
        {
            owner.TrackServerItemIdForCleanup(item.serverItemId);
        }
    }
}

// Both owners' packages as the database holds them.
struct Stored
{
    CharacterItemPackage player;
    CharacterItemPackage retainer;
};

Stored ReadStored(std::uint32_t characterId, std::uint32_t retainerId, std::uint16_t package)
{
    const CharacterCore   player   = LoadPlayer(characterId);
    const RetainerStorage retainer = LoadStorage(retainerId);
    return { PackageOf(player.itemPackages, package), *FindRetainerItemPackage(retainer, package) };
}

class RetainerObservation final : public bahamut::db::Database
{
public:
    RetainerObservation()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (query == failedQuery)
        {
            failedQuery.clear();
            bahamut::db::detail::SetLastErrorNumber(1213U);
            return nullptr;
        }
        if (query == "COMMIT" && dropCommit)
        {
            dropCommit = false;
            blackout   = stayDown;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr; // the server never saw COMMIT
        }
        if (blackout && query != "ROLLBACK")
        {
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr; // the connection stays down
        }
        auto result = real_->Execute(query, params);
        if (query == "COMMIT" && loseCommit && result)
        {
            loseCommit = false;
            blackout   = stayDown;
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

    std::string failedQuery;
    bool        loseCommit = false;
    bool        dropCommit = false;
    // After the lost save reply every query fails too, so nothing can reconcile.
    bool stayDown = false;
    bool blackout = false;

private:
    bahamut::db::Database* real_;
};

} // namespace

TEST_CASE("the retainer menu entrusts and retrieves whole stacks", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Whole", { Stack(kStackItem, 5), Stack(kOtherItem, 3) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeWhole"));

    CharacterCore player = LoadPlayer(owner.CharacterId());
    const auto    first  = player.itemPackages[0].items[0];
    const auto    second = player.itemPackages[0].items[1];
    TradeMenu     menu(std::move(player), retainer.Id());
    menu.Open();
    const std::uint32_t me = owner.CharacterId();

    // Entrust the first stack: the player's Normal package compacts, the
    // retainer's first slot holds the same instance.
    const Reply entrust = menu.Trade(kEntrust, kNormal, 0, 5);
    REQUIRE(entrust.present);
    CHECK(entrust.code == kEntrust);
    CHECK(entrust.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].serverItemId == second.serverItemId);
        REQUIRE(stored.retainer.items.size() == 1);
        CHECK(stored.retainer.items[0].serverItemId == first.serverItemId);
        CHECK(stored.retainer.items[0].quantity == 5);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), stored.player));
    }
    // The player's list, the tail slot the compaction freed, then the retainer's view.
    CHECK(Opcodes(entrust.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventoryRemoveX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
    REQUIRE(entrust.sends.size() == 11);
    CHECK(RecordsOf(entrust.sends[2]) == std::vector<Record>{ { second.serverItemId, 3, kOtherItem, 0 } });
    CHECK(U16At(entrust.sends[3], 0) == 1); // the vacated tail slot
    CHECK(RecordsOf(entrust.sends[8]) == std::vector<Record>{ { first.serverItemId, 5, kStackItem, 0 } });
    for (std::size_t index = 0; index < 6; ++index)
    {
        CHECK(entrust.sends[index].header.sourceId == me);
    }
    for (std::size_t index = 6; index < 11; ++index)
    {
        CHECK(entrust.sends[index].header.sourceId == RetainerActorId());
    }
    // The player's bag is a delta (mode 0) and the retainer's package a
    // replacement (mode 2): its records are the whole package, so unmentioned
    // slots need no removal. The set begins carry the owner, the real capacity
    // and the wire package.
    // xivl-decomp:docs/net/retainer-item-storage.md, "Refresh and packet ordering".
    CHECK(Bytes(entrust.sends[0]) == UpdateStartBytes(0));
    CHECK(Bytes(entrust.sends[1]) == PackageStartBytes(me, 200, 0));
    CHECK(Bytes(entrust.sends[6]) == UpdateStartBytes(2));
    CHECK(Bytes(entrust.sends[7]) == PackageStartBytes(RetainerActorId(), 150, 0));
    CHECK(Bytes(entrust.sends[5]) == std::vector<std::uint8_t>(8, 0));
    CHECK(Bytes(entrust.sends[10]) == std::vector<std::uint8_t>(8, 0));
    CHECK(ReadUInt32At(entrust.sends[1].payload, 0) == me);
    CHECK(U16At(entrust.sends[1], 4) == 200);
    CHECK(U16At(entrust.sends[1], 6) == kCharacterItemPackageNormal);
    CHECK(ReadUInt32At(entrust.sends[7].payload, 0) == RetainerActorId());
    CHECK(U16At(entrust.sends[7], 4) == 150);
    CHECK(U16At(entrust.sends[7], 6) == kCharacterItemPackageNormal);

    // Retrieve it again: it joins the end of the player's package and the retainer's empties.
    const Reply retrieve = menu.Trade(kRetrieve, kNormal, 0, 5);
    REQUIRE(retrieve.present);
    CHECK(retrieve.code == kRetrieve);
    CHECK(retrieve.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 2);
        CHECK(stored.player.items[0].serverItemId == second.serverItemId);
        CHECK(stored.player.items[1].serverItemId == first.serverItemId);
        CHECK(stored.retainer.items.empty());
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), stored.player));
    }
    CHECK(Opcodes(retrieve.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX08, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
    REQUIRE(retrieve.sends.size() == 9);
    CHECK(RecordsOf(retrieve.sends[2]) == std::vector<Record>{ { second.serverItemId, 3, kOtherItem, 0 }, { first.serverItemId, 5, kStackItem, 1 } });
    // The retainer's emptied package is a mode 2 snapshot with no records and
    // its capacity intact; a removal for the vacated slot would be redundant.
    CHECK(Bytes(retrieve.sends[0]) == UpdateStartBytes(0));
    CHECK(Bytes(retrieve.sends[5]) == UpdateStartBytes(2));
    CHECK(Bytes(retrieve.sends[6]) == PackageStartBytes(RetainerActorId(), 150, 0));
    CHECK(retrieve.sends[5].header.sourceId == RetainerActorId());

    CheckRelog(menu);
    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("the retainer item list discards a whole stack and refuses anything else", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("List Discard", { Stack(kOtherItem, 2) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "ListDiscard"));
    const std::uint32_t me   = owner.CharacterId();
    const std::uint64_t base = static_cast<std::uint64_t>(me) << 32;
    REQUIRE(retainer.Store({ { kCharacterItemPackageNormal, 0, base + 981, kStackItem, 5 },
                             { kCharacterItemPackageNormal, 1, base + 982, kOtherItem, 3 },
                             { kCharacterItemPackageCurrencyCrystals, 0, base + 983, kGilItem, 40 } }));

    TradeMenu menu(LoadPlayer(me), retainer.Id());
    menu.OpenList();

    const Reply discarded = menu.Discard(kNormal, 0, 5);
    REQUIRE(discarded.present);
    CHECK(discarded.code == 13.0);
    CHECK(discarded.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.retainer.items.size() == 1);
        CHECK(stored.retainer.items[0].serverItemId == base + 982);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].quantity == 2);
    }
    CHECK(Count("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", base + 981) == 0U);
    // Only the retainer's package is republished.
    CHECK(Opcodes(discarded.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
    for (const auto& packet : discarded.sends)
    {
        CHECK(packet.header.sourceId == RetainerActorId());
    }

    // A count that is not the stored stack is refused and closes the list.
    const Reply partial = menu.Discard(kNormal, 0, 2);
    REQUIRE(partial.present);
    CHECK_FALSE(partial.value);
    CHECK(partial.sends.empty());

    TradeMenu money(LoadPlayer(me), retainer.Id());
    money.OpenList();
    const Reply gil = money.Discard(kGil, 0, 40);
    REQUIRE(gil.present);
    CHECK_FALSE(gil.value);
    CHECK(gil.sends.empty());

    const RetainerStorage after = LoadStorage(retainer.Id());
    REQUIRE(FindRetainerItemPackage(after, kCharacterItemPackageNormal)->items.size() == 1);
    CHECK(FindRetainerItemPackage(after, kCharacterItemPackageNormal)->items[0].quantity == 3);
    CHECK(FindRetainerItemPackage(after, kCharacterItemPackageCurrencyCrystals)->items.size() == 1);

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("the retainer menu splits and merges stacks", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Split", { Stack(kStackItem, 40) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeSplit"));

    CharacterCore player = LoadPlayer(owner.CharacterId());
    const auto    stack  = player.itemPackages[0].items[0];
    TradeMenu     menu(std::move(player), retainer.Id(), { Catalog(kStackItem, 99) });
    menu.Open();
    const std::uint32_t me = owner.CharacterId();

    // A partial entrust leaves the instance in place and creates the retainer's row.
    const Reply entrust = menu.Trade(kEntrust, kNormal, 0, 15);
    REQUIRE(entrust.value);
    std::uint64_t created = 0;
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].serverItemId == stack.serverItemId);
        CHECK(stored.player.items[0].quantity == 25);
        REQUIRE(stored.retainer.items.size() == 1);
        created = stored.retainer.items[0].serverItemId;
        CHECK(created != stack.serverItemId);
        CHECK(stored.retainer.items[0].quantity == 15);
        CHECK(stored.retainer.items[0].itemId == kStackItem);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), stored.player));
    }
    owner.TrackServerItemIdForCleanup(created);
    CHECK(Opcodes(entrust.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
    REQUIRE(entrust.sends.size() == 10);
    CHECK(RecordsOf(entrust.sends[2]) == std::vector<Record>{ { stack.serverItemId, 25, kStackItem, 0 } });
    CHECK(RecordsOf(entrust.sends[7]) == std::vector<Record>{ { created, 15, kStackItem, 0 } });

    // A partial retrieve merges into the player's stack below the catalog limit.
    const Reply retrieve = menu.Trade(kRetrieve, kNormal, 0, 5);
    REQUIRE(retrieve.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].quantity == 30);
        REQUIRE(stored.retainer.items.size() == 1);
        CHECK(stored.retainer.items[0].serverItemId == created);
        CHECK(stored.retainer.items[0].quantity == 10);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), stored.player));
    }
    REQUIRE(retrieve.sends.size() == 10);
    CHECK(RecordsOf(retrieve.sends[2]) == std::vector<Record>{ { stack.serverItemId, 30, kStackItem, 0 } });
    CHECK(RecordsOf(retrieve.sends[7]) == std::vector<Record>{ { created, 10, kStackItem, 0 } });

    // The rest returns the retainer's instance to nothing: it merges away.
    const Reply rest = menu.Trade(kRetrieve, kNormal, 0, 10);
    REQUIRE(rest.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].quantity == 40);
        CHECK(stored.retainer.items.empty());
        CHECK(Count("SELECT COUNT(*) AS total FROM item_instances WHERE id = ?", created) == 0);
    }

    CheckRelog(menu);
    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("the retainer menu moves gil through the money package", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Gil", {}, { Stack(kGilItem, 5000) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeGil"));

    CharacterCore player = LoadPlayer(owner.CharacterId());
    const auto    gil    = PackageOf(player.itemPackages, kCharacterItemPackageCurrencyCrystals).items[0];
    TradeMenu     menu(std::move(player), retainer.Id(), { Catalog(kGilItem, 9999) });
    menu.Open();
    const std::uint32_t me = owner.CharacterId();

    // Package 100 in the client view is package 99 in storage; no fee is taken.
    const Reply entrust = menu.Trade(kEntrust, kGil, 0, 1200);
    REQUIRE(entrust.value);
    std::uint64_t retainerGil = 0;
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageCurrencyCrystals);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].serverItemId == gil.serverItemId);
        CHECK(stored.player.items[0].quantity == 3800);
        REQUIRE(stored.retainer.items.size() == 1);
        retainerGil = stored.retainer.items[0].serverItemId;
        CHECK(stored.retainer.items[0].itemId == kGilItem);
        CHECK(stored.retainer.items[0].quantity == 1200);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageCurrencyCrystals), stored.player));
    }
    owner.TrackServerItemIdForCleanup(retainerGil);
    REQUIRE(entrust.sends.size() == 10);
    CHECK(RecordsOf(entrust.sends[2]) == std::vector<Record>{ { gil.serverItemId, 3800, kGilItem, 0 } });
    CHECK(RecordsOf(entrust.sends[7]) == std::vector<Record>{ { retainerGil, 1200, kGilItem, 0 } });
    // Gil publishes package 99 for both owners: the player's as a delta and the
    // retainer's as a replacement, each at 320 slots.
    CHECK(Bytes(entrust.sends[0]) == UpdateStartBytes(0));
    CHECK(Bytes(entrust.sends[1]) == PackageStartBytes(me, 320, 99));
    CHECK(Bytes(entrust.sends[5]) == UpdateStartBytes(2));
    CHECK(Bytes(entrust.sends[6]) == PackageStartBytes(RetainerActorId(), 320, 99));
    CHECK(entrust.sends[5].header.sourceId == RetainerActorId());

    // Retrieving it all accumulates into the player's gil row and empties the retainer's.
    const Reply retrieve = menu.Trade(kRetrieve, kGil, 0, 1200);
    REQUIRE(retrieve.value);
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageCurrencyCrystals);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].quantity == 5000);
        CHECK(stored.retainer.items.empty());
    }
    // The player's gil row is a package 99 delta (mode 0) and the emptied
    // retainer package a package 99 replacement (mode 2) with no records.
    CHECK(Opcodes(retrieve.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
    REQUIRE(retrieve.sends.size() == 9);
    CHECK(Bytes(retrieve.sends[0]) == UpdateStartBytes(0));
    CHECK(Bytes(retrieve.sends[1]) == PackageStartBytes(me, 320, 99));
    CHECK(RecordsOf(retrieve.sends[2]) == std::vector<Record>{ { gil.serverItemId, 5000, kGilItem, 0 } });
    CHECK(Bytes(retrieve.sends[4]) == std::vector<std::uint8_t>(8, 0));
    CHECK(Bytes(retrieve.sends[5]) == UpdateStartBytes(2));
    CHECK(Bytes(retrieve.sends[6]) == PackageStartBytes(RetainerActorId(), 320, 99));
    CHECK(Bytes(retrieve.sends[8]) == std::vector<std::uint8_t>(8, 0));
    for (std::size_t index = 0; index < 5; ++index)
    {
        CHECK(retrieve.sends[index].header.sourceId == me);
    }
    for (std::size_t index = 5; index < 9; ++index)
    {
        CHECK(retrieve.sends[index].header.sourceId == RetainerActorId());
    }

    SECTION("the gil stack limit refuses an overflow and changes nothing")
    {
        REQUIRE(menu.Trade(kEntrust, kGil, 0, 4000).value);
        // 4000 + 1000 left is fine, but pulling 4000 back onto 1000 passes the limit of 4500.
        TradeMenu limited(LoadPlayer(me), retainer.Id(), { Catalog(kGilItem, 4500) });
        limited.Open();
        const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageCurrencyCrystals);
        const Reply  over   = limited.Trade(kRetrieve, kGil, 0, 4000);
        REQUIRE(over.present);
        CHECK_FALSE(over.value);
        CHECK(over.sends.empty());
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageCurrencyCrystals);
        CHECK(SameItems(before.player, after.player));
        CHECK(SameItems(before.retainer, after.retainer));
        TrackAll(owner, retainer.Id());
    }

    CheckRelog(menu);
    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("the retainer menu refuses a trade the rules forbid and changes nothing", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Refuse", { Stack(kStackItem, 5), Stack(kUniqueItem, 1), Stack(kGearItem, 1) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeRefuse"));
    const std::uint32_t me   = owner.CharacterId();
    const std::uint64_t base = static_cast<std::uint64_t>(me) << 32;
    REQUIRE(retainer.Store(std::vector<OwnedRetainer::Stored>{
        { kCharacterItemPackageNormal, 0, base + 801, kUniqueItem, 1 },
        { kCharacterItemPackageNormal, 1, base + 802, kOtherItem, 4 },
        { kCharacterItemPackageBazaar, 0, base + 803, kOtherItem, 2 },
    }));

    CharacterCore player = LoadPlayer(me);
    // The gear is worn in the active loadout.
    REQUIRE(Exec("INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) VALUES (?, ?, 1, ?)", me, bahamut::ClassIdValue<std::uint8_t>(player.parameters.mainSkill), player.itemPackages[0].items[2].serverItemId));
    player = LoadPlayer(me);
    REQUIRE_FALSE(player.activeEquipment.entries.empty());

    TradeMenu menu(std::move(player), retainer.Id(), { Catalog(kStackItem, 99), Catalog(kUniqueItem, 1, true), Catalog(kOtherItem, 99) });
    menu.Open();

    const Stored before  = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    const auto   refused = [&](double code, double package, double index, double count, std::optional<std::uint32_t> refActor = std::nullopt)
    {
        CAPTURE(code, package, index, count);
        const Reply reply = menu.Trade(code, package, index, count, refActor);
        CHECK(reply.present);
        CHECK(reply.code == code);
        CHECK_FALSE(reply.value);
        CHECK(reply.sends.empty());
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(before.player, after.player));
        CHECK(SameItems(before.retainer, after.retainer));
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), before.player));
    };

    SECTION("a stale index")
    {
        refused(kEntrust, kNormal, 3, 1);
        refused(kRetrieve, kNormal, 2, 1);
        refused(kEntrust, kNormal, 200, 1);
    }

    SECTION("a count the stack cannot cover or no count")
    {
        refused(kEntrust, kNormal, 0, 6);
        refused(kRetrieve, kNormal, 1, 5);
        refused(kEntrust, kNormal, 0, 0);
    }

    SECTION("a unique item the destination already holds")
    {
        refused(kEntrust, kNormal, 1, 1);
        refused(kRetrieve, kNormal, 0, 1);
    }

    SECTION("an item worn in the active loadout")
    {
        refused(kEntrust, kNormal, 2, 1);
    }

    SECTION("the Bazaar and meld-request packages never move")
    {
        refused(kRetrieve, static_cast<double>(kCharacterItemPackageBazaar), 0, 1);
        refused(kEntrust, static_cast<double>(kCharacterItemPackageBazaar), 0, 1);
        refused(kEntrust, static_cast<double>(kCharacterItemPackageMeldRequest), 0, 1);
    }

    SECTION("an item reference resolved on the other owner")
    {
        refused(kEntrust, kNormal, 0, 1, RetainerActorId());
        refused(kRetrieve, kNormal, 1, 1, me);
        refused(kEntrust, kNormal, 0, 1, me + 1);
    }

    CHECK(Count("SELECT COUNT(*) AS total FROM chara_inventory_equipment WHERE item_instance_id = ?", before.player.items[2].serverItemId) == 1);
    REQUIRE(Exec("DELETE FROM chara_inventory_equipment WHERE character_id = ?", me));
    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("an Exclusive item is refused on entrust and still comes back on retrieve", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Exclusive", { Stack(kStackItem, 5), Stack(kOtherItem, 2) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeExclusive"));
    const std::uint32_t me   = owner.CharacterId();
    const std::uint64_t base = static_cast<std::uint64_t>(me) << 32;
    REQUIRE(retainer.Store(std::vector<OwnedRetainer::Stored>{ { kCharacterItemPackageNormal, 0, base + 811, kUniqueItem, 4 } }));

    MapLuaItemEntry exclusive = Catalog(kStackItem, 99);
    exclusive.isExclusive     = true;
    MapLuaItemEntry heldBack  = Catalog(kUniqueItem, 99);
    heldBack.isExclusive      = true;
    TradeMenu menu(LoadPlayer(me), retainer.Id(), { exclusive, heldBack, Catalog(kOtherItem, 99) });
    menu.Open();

    const Stored before  = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    const Reply  refused = menu.Trade(kEntrust, kNormal, 0, 5);
    REQUIRE(refused.present);
    CHECK(refused.code == kEntrust);
    CHECK_FALSE(refused.value);
    CHECK(refused.sends.empty());
    {
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(before.player, after.player));
        CHECK(SameItems(before.retainer, after.retainer));
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), before.player));
    }

    // A partial entrust of the same item is refused as well.
    CHECK_FALSE(menu.Trade(kEntrust, kNormal, 0, 1).value);

    // A tradable item beside it still moves.
    const Reply other = menu.Trade(kEntrust, kNormal, 1, 2);
    CHECK(other.value);
    CHECK_FALSE(other.sends.empty());

    // Retrieve does not consult the flag.
    const Reply retrieve = menu.Trade(kRetrieve, kNormal, 0, 4);
    REQUIRE(retrieve.present);
    CHECK(retrieve.value);
    CHECK_FALSE(retrieve.sends.empty());
    {
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(after.player.items.size() == 2);
        CHECK(after.player.items[1].itemId == kUniqueItem);
        CHECK(after.player.items[1].quantity == 4);
    }

    CheckRelog(menu);
    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("the retainer's mode 2 frame carries every item left in its package", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Whole Frame", { Stack(kStackItem, 5) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeFrame"));
    const std::uint32_t me   = owner.CharacterId();
    const std::uint64_t base = static_cast<std::uint64_t>(me) << 32;
    REQUIRE(retainer.Store(std::vector<OwnedRetainer::Stored>{
        { kCharacterItemPackageNormal, 0, base + 821, kOtherItem, 4 },
        { kCharacterItemPackageNormal, 1, base + 822, kUniqueItem, 2 },
        { kCharacterItemPackageNormal, 2, base + 823, kGearItem, 1 },
    }));

    TradeMenu menu(LoadPlayer(me), retainer.Id());
    menu.Open();

    // Retrieving the middle stack leaves two items, which compact to slots 0 and 1.
    // A replacement that named only the changed slot would drop the other.
    const Reply retrieve = menu.Trade(kRetrieve, kNormal, 1, 2);
    REQUIRE(retrieve.value);
    REQUIRE(retrieve.sends.size() == 10);
    CHECK(Bytes(retrieve.sends[5]) == UpdateStartBytes(2));
    CHECK(Bytes(retrieve.sends[6]) == PackageStartBytes(RetainerActorId(), 150, 0));
    CHECK(RecordsOf(retrieve.sends[7]) == std::vector<Record>{ { base + 821, 4, kOtherItem, 0 }, { base + 823, 1, kGearItem, 1 } });

    // An entrust adds one and still names the whole package.
    const Reply entrust = menu.Trade(kEntrust, kNormal, 0, 5);
    REQUIRE(entrust.value);
    const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    REQUIRE(stored.retainer.items.size() == 3);
    std::vector<Record> expected;
    for (std::size_t index = 0; index < stored.retainer.items.size(); ++index)
    {
        const CharacterInventoryItem& item = stored.retainer.items[index];
        expected.push_back({ item.serverItemId, item.quantity, item.itemId, static_cast<std::uint16_t>(index) });
    }
    std::vector<Record> sent;
    for (const auto& packet : entrust.sends)
    {
        if (packet.header.sourceId == RetainerActorId())
        {
            for (const Record& record : RecordsOf(packet))
            {
                sent.push_back(record);
            }
        }
    }
    CHECK(sent == expected);

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("a full retainer package refuses an entrust and still takes a merge", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Full", { Stack(kStackItem, 5), Stack(kOtherItem, 2) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeFull"));
    const std::uint32_t me   = owner.CharacterId();
    const std::uint64_t base = static_cast<std::uint64_t>(me) << 32;

    std::vector<OwnedRetainer::Stored> rows;
    rows.push_back({ kCharacterItemPackageNormal, 0, base + 900, kStackItem, 10 });
    for (std::uint16_t slot = 1; slot < 150; ++slot)
    {
        rows.push_back({ kCharacterItemPackageNormal, slot, base + 900 + slot, 20000000U + slot, 1 });
    }
    REQUIRE(retainer.Store(rows));

    TradeMenu menu(LoadPlayer(me), retainer.Id(), { Catalog(kStackItem, 99), Catalog(kOtherItem, 99) });
    menu.Open();

    // A new row does not fit.
    const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    const Reply  full   = menu.Trade(kEntrust, kNormal, 1, 2);
    REQUIRE(full.present);
    CHECK_FALSE(full.value);
    CHECK(full.sends.empty());
    {
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(before.player, after.player));
        CHECK(SameItems(before.retainer, after.retainer));
    }

    // A merge into an existing stack needs no new row.
    const Reply merge = menu.Trade(kEntrust, kNormal, 0, 5);
    REQUIRE(merge.present);
    CHECK(merge.value);
    {
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(after.retainer.items.size() == 150);
        CHECK(after.retainer.items[0].quantity == 15);
        REQUIRE(after.player.items.size() == 1);
    }

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("a failed write leaves both owners unchanged and replies false", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Fail", { Stack(kStackItem, 40) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeFail"));
    const std::uint32_t me = owner.CharacterId();

    TradeMenu menu(LoadPlayer(me), retainer.Id(), { Catalog(kStackItem, 99) });
    menu.Open();
    const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);

    RetainerObservation database;
    database.failedQuery = std::string(kInsertRetainerInventoryItemSql);
    Reply reply;
    {
        ScopedDatabaseInstall scope(&database);
        reply = menu.Trade(kEntrust, kNormal, 0, 15);
    }
    REQUIRE(reply.present);
    CHECK_FALSE(reply.value);
    CHECK(reply.sends.empty());
    const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    CHECK(SameItems(before.player, after.player));
    CHECK(SameItems(before.retainer, after.retainer));
    CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), before.player));
    CHECK(after.retainer.items.empty());
    CHECK(Count("SELECT COUNT(*) AS total FROM retainer_inventory WHERE retainer_id = ?", retainer.Id()) == 0);

    // The same trade then succeeds: nothing was left half done.
    const Reply again = menu.Trade(kEntrust, kNormal, 0, 15);
    REQUIRE(again.present);
    CHECK(again.value);

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("a lost save reply replies false and holds the session and reconciles from the rows", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Lost", { Stack(kStackItem, 40) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeLost"));
    const std::uint32_t me = owner.CharacterId();

    TradeMenu menu(LoadPlayer(me), retainer.Id(), { Catalog(kStackItem, 99) });
    menu.Open();
    const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);

    RetainerObservation database;
    SECTION("the server saved: the rows decide Saved and the session applies it")
    {
        database.loseCommit = true;
        Reply reply;
        {
            ScopedDatabaseInstall scope(&database);
            reply = menu.Trade(kEntrust, kNormal, 0, 15);
        }
        REQUIRE(reply.present);
        CHECK_FALSE(reply.value); // the lost reply is Unknown, whatever the rows then show
        CHECK(menu.Session().airshipInventoryStatus == AirshipInventoryStatus::Current);
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(after.retainer.items.size() == 1);
        CHECK(after.retainer.items[0].quantity == 15);
        REQUIRE(after.player.items.size() == 1);
        CHECK(after.player.items[0].quantity == 25);
        // The reconciled move is applied and published exactly once.
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), after.player));
        CHECK(Opcodes(reply.sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
        REQUIRE(reply.sends.size() == 10);
        CHECK(RecordsOf(reply.sends[2]) == std::vector<Record>{ { before.player.items[0].serverItemId, 25, kStackItem, 0 } });
        CHECK(RecordsOf(reply.sends[7]) == std::vector<Record>{ { after.retainer.items[0].serverItemId, 15, kStackItem, 0 } });
        CheckRelog(menu);

        // The next trade plans from the applied image and applies once.
        const Reply next = menu.Trade(kEntrust, kNormal, 0, 10);
        CHECK(next.value);
        const Stored later = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(later.retainer.items.size() == 1);
        CHECK(later.retainer.items[0].quantity == 25);
        CHECK(later.player.items[0].quantity == 15);
    }

    SECTION("the server never saw the save: the rows decide NotSaved and the session keeps its image")
    {
        database.dropCommit = true;
        Reply reply;
        {
            ScopedDatabaseInstall scope(&database);
            reply = menu.Trade(kEntrust, kNormal, 0, 15);
        }
        REQUIRE(reply.present);
        CHECK_FALSE(reply.value);
        CHECK(reply.sends.empty());
        CHECK(menu.Session().airshipInventoryStatus == AirshipInventoryStatus::Current);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), before.player));
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(before.player, after.player));
        CHECK(after.retainer.items.empty());

        // Released, the same trade applies.
        const Reply again = menu.Trade(kEntrust, kNormal, 0, 15);
        CHECK(again.value);
    }

    SECTION("the rows cannot be read: the session stays held and every transfer is refused")
    {
        database.loseCommit = true;
        database.stayDown   = true;
        Reply reply;
        {
            ScopedDatabaseInstall scope(&database);
            reply = menu.Trade(kEntrust, kNormal, 0, 15);
        }
        REQUIRE(reply.present);
        CHECK_FALSE(reply.value);
        CHECK(reply.sends.empty());
        CHECK(menu.Session().airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        CHECK(menu.Session().pendingRetainerTransfer != nullptr);
        CHECK(SameItems(PackageOf(menu.Session().character->itemPackages, kCharacterItemPackageNormal), before.player));

        const Reply refused = menu.Trade(kEntrust, kNormal, 0, 10);
        CHECK_FALSE(refused.value);
        CHECK(refused.sends.empty());
        const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(after.retainer.items.size() == 1);
        CHECK(after.retainer.items[0].quantity == 15);
    }

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("an inventory reload hold refuses a transfer until it clears", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Held", { Stack(kStackItem, 5) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeHeld"));
    const std::uint32_t me = owner.CharacterId();

    TradeMenu menu(LoadPlayer(me), retainer.Id(), { Catalog(kStackItem, 99) });
    menu.Open();
    const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);

    SECTION("an unknown operation on another package")
    {
        menu.Session().airshipInventoryStatus = AirshipInventoryStatus::OutcomeUnknown;
    }
    SECTION("a pending reload flag")
    {
        menu.Session().foodReloadPending = true;
    }

    const Reply held = menu.Trade(kEntrust, kNormal, 0, 5);
    REQUIRE(held.present);
    CHECK_FALSE(held.value);
    CHECK(held.sends.empty());
    const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    CHECK(SameItems(before.player, after.player));
    CHECK(after.retainer.items.empty());

    menu.Session().airshipInventoryStatus = AirshipInventoryStatus::Current;
    menu.Session().foodReloadPending      = false;
    // The held trade did not disturb the displayed view: the same selection now applies.
    const Reply released = menu.Trade(kEntrust, kNormal, 0, 5);
    CHECK(released.value);

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("a selection made against a compacted slot is refused and not moved onto the replacement", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Stale", { Stack(kStackItem, 5), Stack(kOtherItem, 3) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeStale"));
    const std::uint32_t me = owner.CharacterId();

    CharacterCore player  = LoadPlayer(me);
    const auto    shown   = player.itemPackages[0].items[0];
    const auto    shifted = player.itemPackages[0].items[1];
    TradeMenu     menu(std::move(player), retainer.Id(), { Catalog(kStackItem, 99), Catalog(kOtherItem, 99) });
    menu.Open(); // the widget now displays the first stack in slot 0

    // The first stack leaves by another route and the second compacts into slot 0.
    REQUIRE(Exec("DELETE FROM chara_inventory WHERE character_id = ? AND item_package = 0 AND item_instance_id = ?", me, shown.serverItemId));
    REQUIRE(Exec("UPDATE chara_inventory SET slot = 0 WHERE character_id = ? AND item_package = 0 AND item_instance_id = ?", me, shifted.serverItemId));
    owner.TrackServerItemIdForCleanup(shown.serverItemId);
    auto& items = menu.Session().character->itemPackages[0].items;
    items.erase(items.begin());
    const Stored before = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    REQUIRE(before.player.items.size() == 1);
    REQUIRE(before.player.items[0].serverItemId == shifted.serverItemId);

    const Reply reply = menu.Trade(kEntrust, kNormal, 0, 3);
    REQUIRE(reply.present);
    CHECK_FALSE(reply.value);
    CHECK(reply.sends.empty());
    const Stored after = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
    CHECK(SameItems(before.player, after.player));
    CHECK(after.retainer.items.empty());

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("a trade result without an item reference is refused", "[map][retainer][trade][lua][sol2][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Shape", { Stack(kStackItem, 5) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeShape"));
    const std::uint32_t me = owner.CharacterId();

    TradeMenu menu(LoadPlayer(me), retainer.Id(), { Catalog(kStackItem, 99) });
    menu.Open();

    // Four numbers: the widget's own tuple, which the caller never returns.
    const Reply numbers = menu.TradeRaw({ LuaRuntimeNumber(kEntrust), LuaRuntimeNumber(1.0), LuaRuntimeNumber(0.0), LuaRuntimeNumber(5.0) });
    REQUIRE(numbers.present);
    CHECK_FALSE(numbers.value);
    CHECK(numbers.sends.empty());
    CHECK(ReadStored(me, retainer.Id(), kCharacterItemPackageNormal).retainer.items.empty());

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("only the owner's summoned retainer takes a trade", "[map][retainer][trade][lua][database][retainer-trade]")
{
    auto owner = bahamut::test::TestChar::Create(Seed("Trade Owner", { Stack(kStackItem, 5) }));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeOwner"));
    const std::uint32_t me = owner.CharacterId();

    MapSession session        = SummonedSession(me, retainer.Id());
    session.character         = LoadPlayer(me);
    session.currentEventOwner = RetainerActorId();
    const std::string shown   = std::to_string(session.character->itemPackages[0].items[0].serverItemId);

    const auto trade = [&](const MapSession& state)
    {
        MapLuaDispatchContext             context{ state, state.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
        const MapLuaHandleResolver        resolver(std::move(context));
        const LuaHandleValue              itemRef   = LuaHandleValue::Table({ { "actorId", LuaHandleValue(static_cast<double>(me)) }, { "unknown", LuaHandleValue(113.0) }, { "itemPackage", LuaHandleValue(0.0) }, { "slot", LuaHandleValue(0.0) } });
        const std::vector<LuaHandleValue> arguments = { LuaHandleValue(true), itemRef, LuaHandleValue(5.0), LuaHandleValue(shown) };
        const auto                        result    = resolver.CallEntityMethod(LuaEntityKey{ me }, "transferRetainerItem", arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        const LuaHandleValue& transferred = result->AsTable()->fields.at("transferred");
        REQUIRE(std::holds_alternative<bool>(transferred.value));
        return std::make_pair(std::get<bool>(transferred.value), resolver.SavedRetainerTransfers().size());
    };
    const auto untouched = [&]()
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        return stored.player.items.size() == 1 && stored.retainer.items.empty();
    };

    SECTION("no summoned retainer")
    {
        session.currentSpawnedRetainer.reset();
        session.sentRetainerSpawn = false;
        CHECK(trade(session) == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("a retainer bound to another character")
    {
        session.currentSpawnedRetainer->ownerCharacterId = me + 1;
        CHECK(trade(session) == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("a retainer the character has released")
    {
        REQUIRE(retainer.Unlink(me));
        CHECK(trade(session) == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("an event that is not the retainer's")
    {
        session.currentEventOwner = RetainerActorId() + 1;
        CHECK(trade(session) == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("a displayed instance the slot no longer holds")
    {
        session.character->itemPackages[0].items[0].serverItemId += 1;
        CHECK(trade(session) == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("a release while a transfer awaits reconciliation")
    {
        session.pendingRetainerTransfer = std::make_shared<RetainerTransferTransaction>();
        MapLuaDispatchContext      context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
        const MapLuaHandleResolver resolver(std::move(context));
        const auto                 released = resolver.CallEntityMethod(LuaEntityKey{ me }, "releaseRetainer", {});
        REQUIRE(released.has_value());
        REQUIRE(released->AsTable() != nullptr);
        const auto& fields = released->AsTable()->fields;
        CHECK(std::get<bool>(fields.at("applied").value) == false);
        CHECK(std::get<std::string>(fields.at("error").value) == "transfer_pending");
        CHECK(std::get<std::string>(fields.at("outcome").value) == "not_saved");
        CHECK(Count("SELECT COUNT(*) AS total FROM retainers WHERE id = ?", retainer.Id()) == 1);
        CHECK(Count("SELECT COUNT(*) AS total FROM chara_retainers WHERE retainer_id = ?", retainer.Id()) == 1);
    }

    SECTION("the owner's own event saves")
    {
        CHECK(trade(session) == std::make_pair(true, std::size_t{ 1 }));
        CHECK_FALSE(untouched());
    }

    TrackAll(owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(owner.Cleanup());
}

TEST_CASE("reload reconciles a pending retainer transfer and publishes both packages once", "[map][retainer][trade][inventory][database][retainer-trade]")
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    constexpr std::uint32_t        kSession = 0x100;

    bahamut::test::PlayerSpec spec;
    spec.name          = "Trade Tick";
    CharacterCore core = bahamut::test::MakeTestCharacter(spec);
    core.playTime      = 3600;
    core.activeEquipment.entries.clear();
    core.itemPackages.clear();
    core.itemPackages.push_back({ kCharacterItemPackageNormal, { Stack(kStackItem, 5), Stack(kOtherItem, 3) } });
    core.itemPackages.push_back({ kCharacterItemPackageBazaar, {} });
    core.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, {} });
    app.RegisterCharacter(std::move(core));
    bahamut::test::TestPlayer player(app, kSession);
    REQUIRE(player.Login().succeeded);

    MapSession* session = app.Runtime().Sessions().GetSession(kSession);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const std::uint32_t me = session->character->id;
    OwnedRetainer       retainer;
    REQUIRE(retainer.Create(me, "TradeTick"));
    static_cast<void>(app.Runtime().DrainPendingSessionSends(kSession));

    const CharacterItemPackage& normal = *FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(normal.items.size() == 2);
    const CharacterInventoryItem first  = normal.items[0];
    const CharacterInventoryItem second = normal.items[1];

    // A whole-stack entrust whose save reply was lost with the connection down.
    RetainerObservation database;
    auto                transaction = std::make_shared<RetainerTransferTransaction>();
    bool                replaced    = false;
    SECTION("the server saved")
    {
        database.loseCommit = true;
    }
    SECTION("the server never saw the save")
    {
        database.dropCommit = true;
    }
    SECTION("the server saved after the retainer was replaced")
    {
        database.loseCommit = true;
        replaced            = true;
    }
    const bool saved  = database.loseCommit;
    database.stayDown = true;
    {
        RetainerStorage         storage = LoadStorage(retainer.Id());
        RetainerTransferRequest request;
        request.direction    = RetainerTransferDirection::Entrust;
        request.packageId    = kCharacterItemPackageNormal;
        request.slot         = 0;
        request.serverItemId = first.serverItemId;
        request.quantity     = 5;
        request.catalog      = { kStackItem, 99, false };
        *transaction         = PlanRetainerTransfer(*session->character, storage, request);
        REQUIRE(transaction->planned);
        ScopedDatabaseInstall scope(&database);
        static_cast<void>(SaveRetainerTransfer(*transaction));
        REQUIRE(transaction->resultCode == InventorySaveResult::Unknown);

        session->pendingRetainerTransfer        = transaction;
        session->pendingRetainerTransferActorId = RetainerActorId();
        {
            RetainerMeetingRetainerState summoned;
            summoned.retainerId             = retainer.Id();
            summoned.ownerCharacterId       = me;
            summoned.actorId                = RetainerActorId();
            session->currentSpawnedRetainer = summoned;
        }
        session->airshipInventoryStatus = AirshipInventoryStatus::CacheResyncRequired;

        // Unreadable: the hold stays, nothing is published, and the generic
        // player-only reload refuses to release it.
        app.Runtime().TickInventoryReload();
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        CHECK(session->pendingRetainerTransfer != nullptr);
        CHECK(app.Runtime().DrainPendingSessionSends(kSession).empty());
        database.blackout = false;
        CHECK(app.Runtime().Movement().EnsureAirshipRecovered(kSession).resultCode == AirshipSaveResult::Unknown);
        CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
        CHECK(session->pendingRetainerTransfer != nullptr);
        CHECK(app.Runtime().DrainPendingSessionSends(kSession).empty());
        CHECK(SameItems(*FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal), normal));
    }

    if (replaced)
    {
        // Despawned, then another retainer summoned under the same actor id.
        session->currentSpawnedRetainer->retainerId += 1;
    }

    // Readable on a later tick.
    app.Runtime().TickInventoryReload();
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
    CHECK(session->pendingRetainerTransfer == nullptr);
    const std::vector<bahamut::protocol::SubPacket> sends = app.Runtime().DrainPendingSessionSends(kSession);
    if (saved && replaced)
    {
        // Only the player's side: the actor id now shows another retainer.
        CHECK(Opcodes(sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventoryRemoveX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
        REQUIRE(sends.size() == 6);
        CHECK(RecordsOf(sends[2]) == std::vector<Record>{ { second.serverItemId, 3, kOtherItem, 0 } });
        CHECK(U16At(sends[3], 0) == 1);
    }
    else if (saved)
    {
        CHECK(Opcodes(sends) == Sequence({ MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventoryRemoveX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange, MapServerOpcode::InventoryBeginChange, MapServerOpcode::InventorySetBegin, MapServerOpcode::InventoryListX01, MapServerOpcode::InventorySetEnd, MapServerOpcode::InventoryEndChange }));
        REQUIRE(sends.size() == 11);
        CHECK(RecordsOf(sends[2]) == std::vector<Record>{ { second.serverItemId, 3, kOtherItem, 0 } });
        CHECK(U16At(sends[3], 0) == 1); // the player's vacated slot
        CHECK(RecordsOf(sends[8]) == std::vector<Record>{ { first.serverItemId, 5, kStackItem, 0 } });
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(*FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal), stored.player));
        REQUIRE(stored.retainer.items.size() == 1);
        CHECK(stored.retainer.items[0].serverItemId == first.serverItemId);
        CHECK(stored.player.items.size() == 1);
    }
    else
    {
        CHECK(sends.empty());
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        CHECK(SameItems(*FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal), normal));
        CHECK(SameItems(stored.player, normal));
        CHECK(stored.retainer.items.empty());
    }

    // The hold was released once: another tick publishes nothing more.
    app.Runtime().TickInventoryReload();
    CHECK(app.Runtime().DrainPendingSessionSends(kSession).empty());
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::Current);

    REQUIRE(retainer.Cleanup());
}

namespace
{

namespace support = bahamut::protocol::game::support;

std::vector<MapLuaItemEntry> BellCatalog()
{
    std::vector<MapLuaItemEntry> items = { Catalog(kStackItem, 99), Catalog(kOtherItem, 99) };
    for (MapLuaItemEntry& item : items)
    {
        item.category = "Normal/Material";
    }
    return items;
}

// The production RetainerFurniture bell and OrdinaryRetainer scripts on the
// real Lua host, with one logged-in owner whose retainer rows are real.
struct BellRig
{
    bahamut::lua::LuaHost        host;
    ZoneRegistry                 zones;
    ScriptActorLookupBuildResult lookup;
    std::uint32_t                bell;
    LuaHostMapRuntime            lua;
    bahamut::test::TestChar      owner;
    SeededMapRuntime             runtime;
    std::uint32_t                ownerId;

    static ScriptActorLookupBuildResult BuildBellLookup(const ZoneRegistry& registry)
    {
        ScriptActorSpawn spawn;
        spawn.spawnId                                = 33;
        spawn.actorClassId                           = 1200027;
        spawn.uniqueId                               = "RetainerBell";
        spawn.zoneId                                 = kZoneId;
        spawn.position                               = CharacterPosition{ 0.0, 2.0, 0.0, 0.0 };
        spawn.classPath                              = "/Chara/Npc/Object/RetainerFurniture";
        spawn.className                              = "RetainerFurniture";
        const std::array<ScriptActorSpawn, 1> spawns = { spawn };
        return BuildScriptActorLookup(spawns, registry);
    }

    explicit BellRig(CharacterCore seed)
    : host(bahamut::test::map_lua_runtime::ProjectScriptsRoot())
    , zones(MakeZoneRegistry())
    , lookup(BuildBellLookup(zones))
    , bell(lookup.Succeeded() ? lookup.lookup.Entries()[0].actorId : 0U)
    , lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{ { bell, "RetainerBell", 1200027U, "chara/npc/object/RetainerFurniture", "RetainerFurniture" } }, BellCatalog())
    , owner(bahamut::test::TestChar::Create(std::move(seed)))
    , runtime(zones, lua)
    , ownerId(owner.CharacterId())
    {
        REQUIRE(lookup.Succeeded());
        REQUIRE(owner.Error().empty());
        runtime.SetRetainerRuntime(lookup.lookup);
        const auto login = BuildLanguageCodePacket(ownerId, 1);
        REQUIRE(login);
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes);
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ ownerId, true }), *bytes);
        REQUIRE(result.Succeeded());
        const auto zoneIn = BuildZoneInCompletePacket(ownerId, 1, 0);
        REQUIRE(zoneIn);
        REQUIRE(ProcessClientPacket(runtime, *zoneIn).Succeeded());
        static_cast<void>(runtime.DrainPendingSessionSends(ownerId));
    }

    BellRig(const BellRig&)            = delete;
    BellRig& operator=(const BellRig&) = delete;

    MapSession& Session()
    {
        return *runtime.Sessions().GetSession(ownerId);
    }

    // Talks to the bell: the retainer number, the bell ring and the summon, up
    // to the retainer menu the bell's own coroutine owns.
    void OpenMenu()
    {
        const auto start = BuildEventStartPacket(ownerId, bell, bell, 0x410, 0x510, 3, "talkDefault", { 0x0F });
        REQUIRE(start);
        const auto started = ProcessClientPacket(runtime, *start);
        INFO(started.luaRuntimeStatus.message);
        REQUIRE(started.Succeeded());
        Update(LuaNumberTail(1));
        const MapRuntimeResult menu = Update({ 0x0F });
        REQUIRE(Session().currentSpawnedRetainer.has_value());
        REQUIRE(Session().sentRetainerSpawn);
        REQUIRE(Session().currentEventOwner == bell);
        REQUIRE(std::any_of(menu.clientSends.begin(), menu.clientSends.end(), [](const auto& packet)
                            {
                                return PayloadMatchesString(packet, 0x29, "eventTalkRetainerMenu");
                            }));
    }

    MapRuntimeResult Update(const std::vector<std::uint8_t>& tail)
    {
        const auto packet = BuildEventUpdatePacket(ownerId, bell, 0x410, 0x510, 0, 3, tail);
        REQUIRE(packet);
        MapRuntimeResult result = ProcessClientPacket(runtime, *packet);
        INFO(result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        return result;
    }

    // One storage widget result as the stock client's caller returns it.
    MapRuntimeResult Trade(std::int32_t code, std::uint32_t refActor, std::uint8_t slot, std::uint16_t package, std::int32_t count)
    {
        std::vector<std::uint8_t> params;
        support::AppendLuaInt32(params, code);
        support::AppendLuaItemRef(params, refActor, 0x71, slot, static_cast<std::uint8_t>(package));
        support::AppendLuaInt32(params, package == 99 ? 100 : package + 1);
        support::AppendLuaInt32(params, count);
        support::AppendLuaEnd(params);
        return Update(params);
    }

    // The list widget's sale (21) or withdrawal (22) tuple for the retainer's item.
    MapRuntimeResult List(std::int32_t code, std::uint8_t slot, std::uint16_t package, std::int32_t mode, std::int32_t quantity, std::int32_t price, std::optional<std::uint64_t> identity)
    {
        std::vector<std::uint8_t> params;
        support::AppendLuaInt32(params, code);
        support::AppendLuaItemRef(params, RetainerActorId(), 0x71, slot, static_cast<std::uint8_t>(package));
        support::AppendLuaInt32(params, mode);
        support::AppendLuaInt32(params, code == 21 ? static_cast<std::int32_t>(kGilItem) : 0);
        support::AppendLuaInt32(params, code == 21 ? 1 : package + 1);
        support::AppendLuaInt32(params, 0);
        support::AppendLuaInt32(params, quantity);
        support::AppendLuaInt32(params, price);
        support::AppendLuaInt32(params, static_cast<std::int32_t>(kStackItem));
        if (identity.has_value())
        {
            params.push_back(support::LUA_PARAM_TYPE9);
            for (const std::uint64_t value : { *identity, std::uint64_t{ 0 } })
            {
                for (int shift = 56; shift >= 0; shift -= 8)
                {
                    params.push_back(static_cast<std::uint8_t>(value >> shift));
                }
            }
        }
        support::AppendLuaEnd(params);
        return Update(params);
    }

    // Everything one step published to the client, returned or queued.
    std::vector<bahamut::protocol::SubPacket> Published(const MapRuntimeResult& result)
    {
        std::vector<bahamut::protocol::SubPacket> sends = result.clientSends;
        for (bahamut::protocol::SubPacket& packet : runtime.DrainPendingSessionSends(ownerId))
        {
            sends.push_back(std::move(packet));
        }
        return sends;
    }
};

// The (code, applied) pair the client was told for a widget result.
std::pair<int, bool> ReturnedResult(const MapRuntimeResult& result)
{
    const auto reply = std::find_if(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                                    {
                                        return PayloadMatchesString(packet, 0x29, "eventReturnResult");
                                    });
    REQUIRE(reply != result.clientSends.end());
    REQUIRE(reply->payload.size() > 0x4F);
    return { reply->payload[0x4D], reply->payload[0x4E] == support::LUA_PARAM_TRUE };
}

// Whether one inventory list packet from the source carries exactly these records.
bool PublishedList(const std::vector<bahamut::protocol::SubPacket>& sends, std::uint32_t source, const std::vector<Record>& expected)
{
    return std::any_of(sends.begin(), sends.end(), [&](const auto& packet)
                       {
                           return packet.header.sourceId == source && !RecordsOf(packet).empty() && RecordsOf(packet) == expected;
                       });
}

// A framed package start from the source with no item records.
bool PublishedEmptySnapshot(const std::vector<bahamut::protocol::SubPacket>& sends, std::uint32_t source)
{
    const bool framed  = std::any_of(sends.begin(), sends.end(), [&](const auto& packet)
                                     {
                                        return packet.header.sourceId == source && packet.GameOpcode() == static_cast<std::uint16_t>(MapServerOpcode::InventorySetBegin);
                                     });
    const bool records = std::any_of(sends.begin(), sends.end(), [&](const auto& packet)
                                     {
                                         return packet.header.sourceId == source && !RecordsOf(packet).empty();
                                     });
    return framed && !records;
}

CharacterCore RetainerImage(std::uint32_t retainerId)
{
    CharacterCore core;
    core.id           = retainerId;
    core.itemPackages = LoadStorage(retainerId).itemPackages;
    return core;
}

std::uint32_t TotalOf(const CharacterItemPackage& package, std::uint32_t itemId)
{
    std::uint32_t total = 0;
    for (const CharacterInventoryItem& item : package.items)
    {
        total += item.itemId == itemId ? item.quantity : 0U;
    }
    return total;
}

} // namespace

TEST_CASE("the production retainer bell stores and lists and withdraws through its summoned retainer", "[map][retainer][trade][bazaar][lua][sol2][database][retainer-trade]")
{
    BellRig       rig(Seed("Bell Storage", { Stack(kStackItem, 5), Stack(kOtherItem, 3) }));
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "BellStore"));
    const std::uint32_t me            = rig.ownerId;
    const std::uint32_t retainerActor = RetainerActorId();

    rig.OpenMenu();
    CharacterInventoryItem first;
    CharacterInventoryItem second;
    {
        const CharacterItemPackage* normal = FindCharacterItemPackage(*rig.Session().character, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        REQUIRE(normal->items.size() == 2);
        first  = normal->items[0];
        second = normal->items[1];
    }

    // Menu 1: the bell's own coroutine opens the item trade widget.
    rig.Update(LuaNumberTail(1));
    rig.Update(LuaNumberTail(1));
    CHECK(rig.Session().currentEventOwner == rig.bell);

    // Entrust (32): both owners' packages change and are published.
    const MapRuntimeResult entrusted = rig.Trade(32, me, 0, kCharacterItemPackageNormal, 5);
    CHECK(ReturnedResult(entrusted) == std::make_pair(32, true));
    {
        const auto sends = rig.Published(entrusted);
        CHECK(PublishedList(sends, me, { { second.serverItemId, 3, kOtherItem, 0 } }));
        CHECK(PublishedList(sends, retainerActor, { { first.serverItemId, 5, kStackItem, 0 } }));
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 1);
        CHECK(stored.player.items[0].serverItemId == second.serverItemId);
        REQUIRE(stored.retainer.items.size() == 1);
        CHECK(stored.retainer.items[0].serverItemId == first.serverItemId);
        CHECK(SameItems(*FindCharacterItemPackage(*rig.Session().character, kCharacterItemPackageNormal), stored.player));
    }
    rig.Update(LuaNumberTail(0));

    // Retrieve (31) brings the stack back to the end of the player's package.
    const MapRuntimeResult retrieved = rig.Trade(31, retainerActor, 0, kCharacterItemPackageNormal, 5);
    CHECK(ReturnedResult(retrieved) == std::make_pair(31, true));
    {
        const auto sends = rig.Published(retrieved);
        CHECK(PublishedList(sends, me, { { second.serverItemId, 3, kOtherItem, 0 }, { first.serverItemId, 5, kStackItem, 1 } }));
        CHECK(PublishedEmptySnapshot(sends, retainerActor));
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        REQUIRE(stored.player.items.size() == 2);
        CHECK(stored.player.items[1].serverItemId == first.serverItemId);
        CHECK(stored.retainer.items.empty());
        CHECK(SameItems(*FindCharacterItemPackage(*rig.Session().character, kCharacterItemPackageNormal), stored.player));
    }
    rig.Update(LuaNumberTail(0));

    // Entrust the stack again for the listing, then close the trade and return to the menu.
    const MapRuntimeResult again = rig.Trade(32, me, 1, kCharacterItemPackageNormal, 5);
    CHECK(ReturnedResult(again) == std::make_pair(32, true));
    static_cast<void>(rig.Published(again));
    rig.Update(LuaNumberTail(0));
    rig.Update(LuaNumberTail(100));
    rig.Update(LuaNumberTail(0));
    rig.Update(LuaNumberTail(0));

    // Menu 2: a sale (21) lists four of the retainer's five.
    rig.Update(LuaNumberTail(2));
    rig.Update(LuaNumberTail(0));
    const CharacterCore    beforeListing = RetainerImage(retainer.Id());
    const MapRuntimeResult listed        = rig.List(21, 0, kCharacterItemPackageNormal, 12, 4, 25, std::nullopt);
    CHECK(ReturnedResult(listed) == std::make_pair(21, true));
    const CharacterCore saved = RetainerImage(retainer.Id());
    REQUIRE(FindCharacterItemPackage(saved, kCharacterItemPackageBazaar) != nullptr);
    REQUIRE(FindCharacterItemPackage(saved, kCharacterItemPackageBazaar)->items.size() == 1);
    const CharacterInventoryItem listing = FindCharacterItemPackage(saved, kCharacterItemPackageBazaar)->items.front();
    CHECK(listing.quantity == 4);
    REQUIRE(listing.dealing.has_value());
    CHECK(listing.dealing->bazaarMode == 12);
    CHECK(listing.dealing->dealingAttached2 == 25);
    CHECK(TotalOf(*FindCharacterItemPackage(saved, kCharacterItemPackageNormal), kStackItem) == 1);
    {
        const auto                                sends = rig.Published(listed);
        std::vector<bahamut::protocol::SubPacket> expected;
        REQUIRE(BuildBazaarInventoryPublication(retainerActor, saved, beforeListing, expected, true));
        REQUIRE_FALSE(expected.empty());
        for (const auto& packet : expected)
        {
            CHECK(std::any_of(sends.begin(), sends.end(), [&](const auto& sent)
                              {
                                  return sent.payload == packet.payload;
                              }));
        }
    }
    rig.Update(LuaNumberTail(0));

    // A withdrawal (22) is settled natively and returns the listed stack to Normal.
    const MapRuntimeResult withdrawn = rig.List(22, 0, kCharacterItemPackageBazaar, 12, 4, 25, listing.serverItemId);
    CHECK(ReturnedResult(withdrawn) == std::make_pair(22, true));
    {
        const CharacterCore restored = RetainerImage(retainer.Id());
        REQUIRE(FindCharacterItemPackage(restored, kCharacterItemPackageBazaar) != nullptr);
        CHECK(FindCharacterItemPackage(restored, kCharacterItemPackageBazaar)->items.empty());
        CHECK(TotalOf(*FindCharacterItemPackage(restored, kCharacterItemPackageNormal), kStackItem) == 5);
        std::vector<bahamut::protocol::SubPacket> expected;
        const auto                                sends = rig.Published(withdrawn);
        REQUIRE(BuildBazaarInventoryPublication(retainerActor, restored, saved, expected, true));
        REQUIRE_FALSE(expected.empty());
        for (const auto& packet : expected)
        {
            CHECK(std::any_of(sends.begin(), sends.end(), [&](const auto& sent)
                              {
                                  return sent.payload == packet.payload;
                              }));
        }
    }

    // The player's session image equals what a relog would load.
    const CharacterCore reloaded = LoadPlayer(me);
    CHECK(SameItems(*FindCharacterItemPackage(*rig.Session().character, kCharacterItemPackageNormal), PackageOf(reloaded.itemPackages, kCharacterItemPackageNormal)));

    TrackAll(rig.owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(rig.owner.Cleanup());
}

TEST_CASE("a bell event reaches only the storage of the retainer it summoned for its owner", "[map][retainer][trade][lua][database][retainer-trade]")
{
    BellRig       rig(Seed("Bell Admission", { Stack(kStackItem, 5) }));
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "BellAdmit"));
    const std::uint32_t me    = rig.ownerId;
    const auto*         entry = rig.lookup.lookup.FindByActorId(rig.bell);
    REQUIRE(entry != nullptr);
    REQUIRE(rig.runtime.SpawnRetainer(me, *entry, 1).Succeeded());
    MapSession& session = rig.Session();
    REQUIRE(session.currentSpawnedRetainer.has_value());
    const std::string shown = std::to_string(FindCharacterItemPackage(*session.character, kCharacterItemPackageNormal)->items[0].serverItemId);

    const auto trade = [&]
    {
        MapLuaDispatchContext             context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
        const MapLuaHandleResolver        resolver(std::move(context));
        const LuaHandleValue              itemRef   = LuaHandleValue::Table({ { "actorId", LuaHandleValue(static_cast<double>(me)) }, { "unknown", LuaHandleValue(113.0) }, { "itemPackage", LuaHandleValue(0.0) }, { "slot", LuaHandleValue(0.0) } });
        const std::vector<LuaHandleValue> arguments = { LuaHandleValue(true), itemRef, LuaHandleValue(5.0), LuaHandleValue(shown) };
        const auto                        result    = resolver.CallEntityMethod(LuaEntityKey{ me }, "transferRetainerItem", arguments);
        REQUIRE(result.has_value());
        REQUIRE(result->AsTable() != nullptr);
        return std::make_pair(std::get<bool>(result->AsTable()->fields.at("transferred").value), resolver.SavedRetainerTransfers().size());
    };
    const auto untouched = [&]
    {
        const Stored stored = ReadStored(me, retainer.Id(), kCharacterItemPackageNormal);
        return stored.player.items.size() == 1 && stored.retainer.items.empty();
    };

    SECTION("an event that is neither the retainer's nor its bell's")
    {
        session.currentEventOwner = rig.bell + 1;
        CHECK(trade() == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("the bell of a retainer bound to another character")
    {
        session.currentEventOwner                        = rig.bell;
        session.currentSpawnedRetainer->ownerCharacterId = me + 1;
        CHECK(trade() == std::make_pair(false, std::size_t{ 0 }));
        CHECK(untouched());
    }

    SECTION("the summoning bell's own event saves")
    {
        session.currentEventOwner = rig.bell;
        CHECK(trade() == std::make_pair(true, std::size_t{ 1 }));
        CHECK_FALSE(untouched());
    }

    SECTION("the retainer's own event saves")
    {
        session.currentEventOwner = RetainerActorId();
        CHECK(trade() == std::make_pair(true, std::size_t{ 1 }));
        CHECK_FALSE(untouched());
    }

    TrackAll(rig.owner, retainer.Id());
    REQUIRE(retainer.Cleanup());
    REQUIRE(rig.owner.Cleanup());
}
