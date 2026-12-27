#include "harness/starter_actions.h"
#include "map/map_runtime_movement.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "actor/actor_event_conditions.h"
#include "actor/actor_event_conditions_json.h"
#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "db/database.h"
#include "harness/test_char.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "lua/lua_handle_resolver.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/inventory_list.h"
#include "protocol/opcodes.h"
#include "retainer_meeting.h"
#include "session_lifecycle.h"

// The summoned retainer's binding, its 0x0131 package service, the Lua handle
// and the lifetime rules. Cases that read rows run against the writer database.

namespace
{

using namespace bahamut::map;
using bahamut::lua::LuaEntityKey;
using bahamut::lua::LuaHandleValue;
using bahamut::test::map_lua_runtime::LuaRuntimeNumber;

constexpr std::uint32_t kStackItem = 10007005U;
constexpr std::uint32_t kOtherItem = 10007006U;
constexpr std::uint32_t kThirdItem = 10007007U;
constexpr std::uint32_t kGilItem   = 1000001U;
constexpr std::uint32_t kZoneId    = 23001U;
constexpr char          kSeparator = '\x1f';
// actor_class 3001101 event_conditions (sql/actor_class.sql).
constexpr std::string_view kOrdinaryRetainerConditions =
    R"({"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],"pushWithCircleEventConditions":[{"radius":"6.0","outwards":"true","silent":"true","conditionName":"outChara"}]})";

template <typename... Args>
bool Exec(const std::string& query, Args&&... args)
{
    return static_cast<bool>(bahamut::db::PreparedStmt(query, std::forward<Args>(args)...));
}

CharacterCore SummonSeed(std::string name)
{
    auto core     = MakeCharacter();
    core.id       = 0;
    core.name     = std::move(name);
    core.position = CharacterPosition{ 10.0, 5.0, 0.0, 0.0 };
    core.itemPackages.clear();
    core.itemPackages.push_back({ kCharacterItemPackageNormal, {} });
    core.itemPackages.push_back({ kCharacterItemPackageBazaar, {} });
    core.itemPackages.push_back({ kCharacterItemPackageCurrencyCrystals, {} });
    core.activeEquipment.entries.clear();
    // A character with play time is not on its first login, so no starter gear is granted.
    core.playTime = 3600;
    return core;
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
        // High explicit ids keep fixtures clear of real auto-increment rows and
        // rise in creation order, which is the summon index order.
        static std::uint32_t next = 4210000000U;
        const std::uint32_t  id   = next++;
        // The retainer's own class row copies actor_class 3001101: its path and its
        // talk, notice and push conditions.
        const bool classRow = Exec("INSERT INTO actor_class (id, class_path, display_name_id, property_flags, event_conditions) VALUES (?, '/Chara/Npc/Retainer/OrdinaryRetainer', 1000049, 19, ?)", id, std::string(kOrdinaryRetainerConditions));
        const bool graphic  = classRow && Exec("INSERT INTO actor_class_graphic (id) VALUES (?)", id);
        const bool row      = graphic && Exec("INSERT INTO retainers (id, name, actor_class_id, place_name, level) VALUES (?, ?, ?, 1, 1)", id, std::string(name), id);
        const bool link     = row && Exec("INSERT INTO chara_retainers (character_id, retainer_id, rename_required) VALUES (?, ?, 0)", characterId, id);
        if (!link)
        {
            UNSCOPED_INFO("retainer fixture steps: class=" << classRow << " graphic=" << graphic << " row=" << row << " link=" << link);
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

    // Stores items through the retainer item save: package, slot, instance id, item and quantity.
    struct Stored
    {
        std::uint16_t package;
        std::uint16_t slot;
        std::uint64_t instanceId;
        std::uint32_t itemId;
        std::uint32_t quantity;
    };

    bool Store(std::initializer_list<Stored> rows)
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

ScriptActorLookupEntry Bell()
{
    ScriptActorLookupEntry entry;
    entry.actorNumber    = 33;
    entry.actorId        = MakeNpcActorId(kZoneId, entry.actorNumber);
    entry.spawn.zoneId   = kZoneId;
    entry.spawn.uniqueId = "RetainerBell";
    entry.spawn.position = CharacterPosition{ 0.0, 2.0, 0.0, 0.0 };
    return entry;
}

std::optional<bahamut::protocol::SubPacket> PackageRequest(std::uint32_t sessionId, std::uint32_t actorId, std::uint32_t packageId)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(actorId) || !payload.WriteUInt32(packageId))
    {
        return std::nullopt;
    }
    return bahamut::protocol::MakeGameMessageSubPacket(static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::ItemPackageRequest), sessionId, payload.Bytes());
}

bool IsOpcode(const bahamut::protocol::SubPacket& packet, bahamut::protocol::MapServerOpcode opcode)
{
    return packet.GameOpcode() == static_cast<std::uint16_t>(opcode);
}

struct Record
{
    std::uint64_t instanceId;
    std::uint32_t quantity;
    std::uint32_t itemId;
    std::uint16_t slot;

    friend bool operator==(const Record&, const Record&) = default;
};

// The item records of one inventory list packet: a single record for the x01
// packet, otherwise the count the x08 packet carries after its record area.
std::vector<Record> RecordsOf(const bahamut::protocol::SubPacket& packet)
{
    std::size_t count = 0;
    if (IsOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryListX01))
    {
        count = 1;
    }
    else if (IsOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryListX08))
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

// Two players of one zone and a runtime they are logged into.
struct SummonRig
{
    FakeMapLuaRuntime       lua;
    bahamut::test::TestChar owner;
    bahamut::test::TestChar other;
    ZoneRegistry            zones;
    SeededMapRuntime        runtime;
    std::uint32_t           ownerId;
    std::uint32_t           otherId;

    explicit SummonRig(ZoneRegistry registry = MakeZoneRegistry())
    : owner(bahamut::test::TestChar::Create(SummonSeed("Summon Owner")))
    , other(bahamut::test::TestChar::Create(SummonSeed("Summon Other")))
    , zones(std::move(registry))
    , runtime(zones, lua)
    , ownerId(owner.CharacterId())
    , otherId(other.CharacterId())
    {
        REQUIRE(owner.Error().empty());
        REQUIRE(other.Error().empty());
        Login(ownerId);
        Login(otherId);
        static_cast<void>(runtime.DrainPendingSessionSends(ownerId));
        static_cast<void>(runtime.DrainPendingSessionSends(otherId));
    }

    void Login(std::uint32_t id)
    {
        const auto login = BuildLanguageCodePacket(id, 1);
        REQUIRE(login);
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes);
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ id, true }), *bytes);
        CAPTURE(id, static_cast<int>(result.error), result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        const auto zoneIn = BuildZoneInCompletePacket(id, 1);
        REQUIRE(zoneIn);
        REQUIRE(ProcessClientPacket(runtime, *zoneIn).Succeeded());
    }

    MapSession& Owner()
    {
        return *runtime.Sessions().GetSession(ownerId);
    }

    EventRuntimeResult Summon(std::uint32_t index = 1)
    {
        EventRuntimeResult result = runtime.SpawnRetainer(ownerId, Bell(), index);
        UNSCOPED_INFO("summon error=" << static_cast<int>(result.error) << " repository=" << static_cast<int>(result.retainerRepositoryError) << " placement=" << static_cast<int>(result.retainerPlacementError) << " presentation=" << static_cast<int>(result.retainerPresentationError));
        return result;
    }

    MapSessionPlan Request(std::uint32_t requester, std::uint32_t actorId, std::uint32_t packageId)
    {
        const auto request = PackageRequest(requester, actorId, packageId);
        REQUIRE(request);
        return runtime.Sessions().ApplyItemPackageRequest(*request);
    }

    // The summoned state is gone: no binding, no meeting group, no presented actor.
    bool Unbound()
    {
        const MapSession& session = Owner();
        return !session.currentSpawnedRetainer.has_value() && !session.currentRetainerMeetingGroup.has_value() && !session.sentRetainerSpawn;
    }
};

bool Refused(const MapSessionPlan& plan, MapSessionError error)
{
    return !plan.Succeeded() && plan.error == error && plan.clientSends.empty();
}

std::vector<std::uint8_t> Bytes(const bahamut::protocol::SubPacket& packet)
{
    return std::vector<std::uint8_t>(packet.payload.begin(), packet.payload.end());
}

// The reply to a request the requester may not read: 0x016D UpdateStart mode 2,
// 0x0146 PackageStart (retainer actor, real capacity, package), no item
// records, 0x0147 and 0x016E, all addressed from the retainer actor.
// xivl-decomp:docs/net/retainer-item-storage.md, "Silence versus a framed empty package".
void CheckEmptySnapshot(const MapSessionPlan& plan, std::uint16_t capacity, std::uint8_t package)
{
    CAPTURE(capacity, package);
    REQUIRE(plan.Succeeded());
    CHECK(plan.action == MapSessionAction::SendItemPackage);
    REQUIRE(plan.clientSends.size() == 4);
    CHECK(IsOpcode(plan.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange));
    CHECK(IsOpcode(plan.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin));
    CHECK(IsOpcode(plan.clientSends[2], bahamut::protocol::MapServerOpcode::InventorySetEnd));
    CHECK(IsOpcode(plan.clientSends[3], bahamut::protocol::MapServerOpcode::InventoryEndChange));
    for (const auto& packet : plan.clientSends)
    {
        CHECK(packet.header.sourceId == RetainerActorId());
    }
    const std::uint32_t actor = RetainerActorId();
    CHECK(Bytes(plan.clientSends[0]) == std::vector<std::uint8_t>{ 2, 0, 0, 0, 0, 0, 0, 0 });
    CHECK(Bytes(plan.clientSends[1]) == std::vector<std::uint8_t>{ static_cast<std::uint8_t>(actor), static_cast<std::uint8_t>(actor >> 8), static_cast<std::uint8_t>(actor >> 16), static_cast<std::uint8_t>(actor >> 24), static_cast<std::uint8_t>(capacity), static_cast<std::uint8_t>(capacity >> 8), package, 0 });
    CHECK(Bytes(plan.clientSends[3]) == std::vector<std::uint8_t>(8, 0));
}

} // namespace

TEST_CASE("a summon binds the retainer row to its owner and a second summon replaces the first", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer first;
    OwnedRetainer second;
    REQUIRE(first.Create(rig.ownerId, "SummonFirst"));
    REQUIRE(second.Create(rig.ownerId, "SummonSecond"));

    const EventRuntimeResult one = rig.Summon(1);
    REQUIRE(one.Succeeded());
    REQUIRE(rig.Owner().currentSpawnedRetainer.has_value());
    CHECK(rig.Owner().currentSpawnedRetainer->retainerId == first.Id());
    CHECK(rig.Owner().currentSpawnedRetainer->ownerCharacterId == rig.ownerId);
    CHECK(rig.Owner().currentSpawnedRetainer->actorId == RetainerActorId());
    CHECK(rig.Owner().currentSpawnedRetainer->customDisplayName == "SummonFirst");
    CHECK(rig.Owner().sentRetainerSpawn);
    REQUIRE_FALSE(one.clientSends.empty());
    CHECK(IsOpcode(one.clientSends.front(), bahamut::protocol::MapServerOpcode::GroupHeader));

    const EventRuntimeResult two = rig.Summon(2);
    REQUIRE(two.Succeeded());
    REQUIRE(rig.Owner().currentSpawnedRetainer.has_value());
    CHECK(rig.Owner().currentSpawnedRetainer->retainerId == second.Id());
    CHECK(rig.Owner().currentSpawnedRetainer->customDisplayName == "SummonSecond");
    // The first leaves before the second is presented.
    REQUIRE(two.clientSends.size() > 2);
    CHECK(IsOpcode(two.clientSends[0], bahamut::protocol::MapServerOpcode::DeleteGroup));
    CHECK(IsOpcode(two.clientSends[1], bahamut::protocol::MapServerOpcode::RemoveActor));
    CHECK(two.clientSends[1].header.sourceId == RetainerActorId());
    CHECK(IsOpcode(two.clientSends[2], bahamut::protocol::MapServerOpcode::GroupHeader));

    SECTION("a failed second summon keeps the first")
    {
        const EventRuntimeResult missing = rig.Summon(3);
        CHECK_FALSE(missing.Succeeded());
        REQUIRE(rig.Owner().currentSpawnedRetainer.has_value());
        CHECK(rig.Owner().currentSpawnedRetainer->retainerId == second.Id());
    }

    SECTION("another character's session carries no binding")
    {
        CHECK_FALSE(rig.runtime.Sessions().GetSession(rig.otherId)->currentSpawnedRetainer.has_value());
    }
}

TEST_CASE("the owner's package fetches are served from retainer storage", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonStore"));
    const std::uint64_t base = static_cast<std::uint64_t>(rig.ownerId) << 32;
    REQUIRE(retainer.Store({
        { kCharacterItemPackageNormal, 0, base + 701, kStackItem, 40 },
        { kCharacterItemPackageNormal, 1, base + 702, kOtherItem, 3 },
        { kCharacterItemPackageCurrencyCrystals, 0, base + 703, kGilItem, 5000 },
        { kCharacterItemPackageCurrencyCrystals, 1, base + 704, kThirdItem, 12 },
        { kCharacterItemPackageBazaar, 0, base + 705, kOtherItem, 2 },
    }));
    REQUIRE(rig.Summon().Succeeded());

    struct Expected
    {
        std::uint32_t       wirePackage;
        std::uint16_t       capacity;
        std::vector<Record> records;
    };

    const std::array<Expected, 3> expected = {
        // The client's Normal view is Lua package 1, wire 0: 150 retainer slots.
        Expected{ kCharacterItemPackageNormal, 150, { { base + 701, 40, kStackItem, 0 }, { base + 702, 3, kOtherItem, 1 } } },
        // The client's gil view is Lua package 100, wire 99: 320 slots, gil first.
        Expected{ kCharacterItemPackageCurrencyCrystals, 320, { { base + 703, 5000, kGilItem, 0 }, { base + 704, 12, kThirdItem, 1 } } },
        // The Bazaar is Lua package 8, wire 7: 10 slots.
        Expected{ kCharacterItemPackageBazaar, 10, { { base + 705, 2, kOtherItem, 0 } } },
    };

    for (const Expected& row : expected)
    {
        CAPTURE(row.wirePackage);
        const MapSessionPlan plan = rig.Request(rig.ownerId, RetainerActorId(), row.wirePackage);
        REQUIRE(plan.Succeeded());
        CHECK(plan.action == MapSessionAction::SendItemPackage);
        REQUIRE(plan.clientSends.size() == 5);
        CHECK(IsOpcode(plan.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange));
        // The owner's fetch carries no clear, so the three fetches do not erase one another.
        CHECK(Bytes(plan.clientSends[0]) == std::vector<std::uint8_t>(8, 0));
        CHECK(IsOpcode(plan.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin));
        CHECK(IsOpcode(plan.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd));
        CHECK(IsOpcode(plan.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange));
        for (const auto& packet : plan.clientSends)
        {
            CHECK(packet.header.sourceId == RetainerActorId());
        }
        // Set begin carries the actor, the capacity and the package.
        CHECK(ReadUInt32At(plan.clientSends[1].payload, 0) == RetainerActorId());
        CHECK(plan.clientSends[1].payload[4] + (plan.clientSends[1].payload[5] << 8) == row.capacity);
        CHECK(plan.clientSends[1].payload[6] + (plan.clientSends[1].payload[7] << 8) == static_cast<int>(row.wirePackage));
        CHECK(RecordsOf(plan.clientSends[2]) == row.records);
    }

    SECTION("an empty package is served as an empty list")
    {
        REQUIRE(retainer.Cleanup());
        OwnedRetainer empty;
        REQUIRE(empty.Create(rig.ownerId, "SummonEmpty"));
        REQUIRE(rig.Summon().Succeeded());
        const MapSessionPlan plan = rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageNormal);
        REQUIRE(plan.Succeeded());
        REQUIRE(plan.clientSends.size() == 4);
        CHECK(IsOpcode(plan.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin));
        CHECK(IsOpcode(plan.clientSends[2], bahamut::protocol::MapServerOpcode::InventorySetEnd));
    }

    SECTION("the character's own packages are still served for the character")
    {
        const MapSessionPlan plan = rig.Request(rig.ownerId, rig.ownerId, kCharacterItemPackageNormal);
        REQUIRE(plan.Succeeded());
        CHECK(ReadUInt32At(plan.clientSends[1].payload, 0) == rig.ownerId);
        CHECK(plan.clientSends[1].payload[4] + (plan.clientSends[1].payload[5] << 8) == 200);
    }
}

TEST_CASE("only the owner of a summoned retainer is served its packages", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonGuard"));
    const std::uint64_t base = static_cast<std::uint64_t>(rig.ownerId) << 32;
    REQUIRE(retainer.Store({ { kCharacterItemPackageNormal, 0, base + 801, kStackItem, 9 } }));

    SECTION("before a summon each retainer package is answered with an empty snapshot")
    {
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), 0), 150, 0);
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), 99), 320, 99);
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), 7), 10, 7);
        for (const std::uint32_t package : { 1U, 8U, 100U })
        {
            CHECK(Refused(rig.Request(rig.ownerId, RetainerActorId(), package), MapSessionError::MissingItemPackage));
        }
    }

    REQUIRE(rig.Summon().Succeeded());
    REQUIRE(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageNormal).Succeeded());

    SECTION("another player in the zone is answered with an empty snapshot, never the rows")
    {
        CheckEmptySnapshot(rig.Request(rig.otherId, RetainerActorId(), 0), 150, 0);
        CheckEmptySnapshot(rig.Request(rig.otherId, RetainerActorId(), 99), 320, 99);
        CheckEmptySnapshot(rig.Request(rig.otherId, RetainerActorId(), 7), 10, 7);
        // The client's Lua numbers are not wire packages, and an unknown id stays silent.
        for (const std::uint32_t package : { 1U, 8U, 100U, 254U })
        {
            CHECK(Refused(rig.Request(rig.otherId, RetainerActorId(), package), MapSessionError::MissingItemPackage));
        }
    }

    SECTION("a package the retainer does not own is refused")
    {
        for (const std::uint32_t package : { 1U, 4U, 5U, 8U, 100U, 254U })
        {
            CHECK(Refused(rig.Request(rig.ownerId, RetainerActorId(), package), MapSessionError::MissingItemPackage));
        }
    }

    SECTION("another actor id is not the summoned retainer")
    {
        CHECK(Refused(rig.Request(rig.ownerId, RetainerActorId() + 1, kCharacterItemPackageNormal), MapSessionError::MissingActor));
        CHECK(Refused(rig.Request(rig.ownerId, MakeNpcActorId(kZoneId + 1, kRetainerActorNumber), kCharacterItemPackageNormal), MapSessionError::MissingActor));
    }

    SECTION("a retainer the character no longer holds is answered with an empty snapshot")
    {
        REQUIRE(retainer.Unlink(rig.ownerId));
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageNormal), 150, 0);
    }

    SECTION("a binding recorded for another character is answered with an empty snapshot")
    {
        rig.Owner().currentSpawnedRetainer->ownerCharacterId = rig.otherId;
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageCurrencyCrystals), 320, 99);
    }

    SECTION("a despawn from the bell menu or choice 5 replaces the cached rows with an empty snapshot")
    {
        REQUIRE(rig.runtime.DespawnRetainer(rig.ownerId).Succeeded());
        CHECK(rig.Unbound());
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageBazaar), 10, 7);
    }

    SECTION("bytes after the package byte are ignored")
    {
        const MapSessionPlan plan = rig.Request(rig.ownerId, RetainerActorId(), 0xAB010063U);
        REQUIRE(plan.Succeeded());
        CHECK(plan.clientSends[1].payload[4] + (plan.clientSends[1].payload[5] << 8) == 320);
        CHECK(plan.clientSends[1].payload[6] == 99);
    }
}

TEST_CASE("only the summoning session may start an event on the retainer", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonEvent"));
    REQUIRE(rig.Summon().Succeeded());

    const auto start = [&](std::uint32_t session)
    {
        const auto packet = BuildEventStartPacket(session, RetainerActorId(), RetainerActorId(), 0, 0, 0, "talkDefault", { 0x0F });
        REQUIRE(packet);
        return rig.runtime.Sessions().ApplyEventStart(*packet);
    };

    CHECK(start(rig.ownerId).action == MapSessionAction::EventStarted);
    CHECK(start(rig.otherId).action == MapSessionAction::EventStartIgnored);
}

TEST_CASE("the summoned retainer leaves with the bell and the zone and content and the session", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonLife"));

    SECTION("a despawn sends the group and actor removal and clears the binding")
    {
        REQUIRE(rig.Summon().Succeeded());
        const EventRuntimeResult gone = rig.runtime.DespawnRetainer(rig.ownerId);
        REQUIRE(gone.Succeeded());
        REQUIRE(gone.clientSends.size() == 2);
        CHECK(IsOpcode(gone.clientSends[0], bahamut::protocol::MapServerOpcode::DeleteGroup));
        CHECK(IsOpcode(gone.clientSends[1], bahamut::protocol::MapServerOpcode::RemoveActor));
        CHECK(rig.Unbound());
    }

    SECTION("a zone change clears the binding")
    {
        REQUIRE(rig.Summon().Succeeded());
        MapLuaRuntimeAction zoneChange;
        zoneChange.kind                = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
        zoneChange.actorId             = rig.ownerId;
        zoneChange.destinationZoneId   = kZoneId;
        zoneChange.destinationPosition = CharacterPosition{ 3.0, 4.0, 5.0, 0.0 };
        rig.lua.eventRuntimeActions    = { zoneChange };
        const auto event               = BuildEventStartPacket(rig.ownerId, rig.ownerId, MakeNpcActorId(kZoneId, 1), 0, 0, 3, "talkDefault", { 0x0F });
        REQUIRE(event);
        const MapRuntimeResult result = ProcessClientPacket(rig.runtime, *event);
        CAPTURE(static_cast<int>(result.error), result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        CHECK_FALSE(result.zoneInPlans.empty());
        CHECK(rig.Unbound());
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageNormal), 150, 0);
    }

    SECTION("entering content clears the binding")
    {
        REQUIRE(rig.Summon().Succeeded());
        MapLuaRuntimeAction createContentArea;
        createContentArea.kind                     = MapLuaRuntimeActionKind::ZoneCreateContentArea;
        createContentArea.actorId                  = MakeDirectorActorId(kZoneId, 0);
        createContentArea.memberActorId            = rig.ownerId;
        createContentArea.contentAreaClassPath     = "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent";
        createContentArea.contentAreaContentScript = "man0l01";
        createContentArea.contentAreaName          = "SimpleContent30002";
        createContentArea.directorPath             = "Quest/QuestDirectorMan0l001";
        MapLuaRuntimeAction enter;
        enter.kind                  = MapLuaRuntimeActionKind::WorldManagerDoZoneChangeContent;
        enter.actorId               = rig.ownerId;
        enter.contentAreaId         = 0;
        enter.hasContentAreaId      = true;
        enter.spawnType             = 16;
        enter.destinationPosition   = CharacterPosition{ -5.0, 16.35, 6.0, 0.5 };
        rig.lua.eventRuntimeActions = { createContentArea, enter };
        const auto event            = BuildEventStartPacket(rig.ownerId, rig.ownerId, MakeNpcActorId(kZoneId, 1), 0, 0, 3, "talkDefault", { 0x0F });
        REQUIRE(event);
        const MapRuntimeResult result = ProcessClientPacket(rig.runtime, *event);
        CAPTURE(static_cast<int>(result.error), result.luaRuntimeStatus.message);
        REQUIRE(result.Succeeded());
        REQUIRE_FALSE(result.zoneInPlans.empty());
        CHECK(result.zoneInPlans.back().kind == ZoneInKind::ContentTransfer);
        CHECK(rig.Unbound());
    }

    SECTION("a logout ends the session and a new login carries no binding")
    {
        REQUIRE(rig.Summon().Succeeded());
        static_cast<void>(rig.runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ rig.ownerId, MakeDestination(0) }));
        CHECK(rig.runtime.Sessions().GetSession(rig.ownerId) == nullptr);
        rig.Login(rig.ownerId);
        CHECK(rig.Unbound());
        CheckEmptySnapshot(rig.Request(rig.ownerId, RetainerActorId(), kCharacterItemPackageNormal), 150, 0);
    }
}

namespace
{

std::string PackageMethod(std::uint16_t packageId, std::string_view method)
{
    std::string name = "itemPackages";
    name.push_back(kSeparator);
    name += std::to_string(packageId);
    name.push_back(kSeparator);
    name += method;
    return name;
}

// One session of the test zone, optionally holding a summoned retainer bound to characterId.
struct HandleRig
{
    MapSession session = bahamut::test::map_lua_runtime::MakeSession();

    explicit HandleRig(std::uint32_t characterId, std::uint32_t retainerId = 0)
    {
        session.character->id = characterId;
        if (retainerId != 0)
        {
            RetainerMeetingRetainerState summoned;
            summoned.retainerId            = retainerId;
            summoned.ownerCharacterId      = characterId;
            summoned.actorId               = RetainerActorId();
            summoned.customDisplayName     = "Handle";
            session.currentSpawnedRetainer = summoned;
            session.sentRetainerSpawn      = true;
        }
    }

    MapLuaHandleResolver Resolver() const
    {
        MapLuaDispatchContext context{ session, session.zoneId, 1, 0, {}, {}, {}, {}, std::nullopt };
        return MapLuaHandleResolver(std::move(context));
    }
};

std::optional<LuaHandleValue> Call(const MapLuaHandleResolver& resolver, std::uint32_t actorId, std::string_view name, std::vector<LuaHandleValue> arguments = {})
{
    return resolver.CallEntityMethod(LuaEntityKey{ actorId }, name, arguments);
}

double Number(const LuaHandleValue& value)
{
    return std::get<double>(value.value);
}

bool Flag(const LuaHandleValue& value, const char* field)
{
    return std::get<bool>(value.AsTable()->fields.at(field).value);
}

std::vector<std::string> RecordedNames(const MapLuaHandleResolver& resolver)
{
    std::vector<std::string> names;
    for (const auto& call : resolver.RecordedCalls())
    {
        names.push_back(call.name);
    }
    return names;
}

} // namespace

TEST_CASE("spawnRetainer hands the script the retainer handle before the spawn applies", "[map][retainer][summon][lua][retainer-summon]")
{
    HandleRig                  rig(100U);
    const MapLuaHandleResolver resolver = rig.Resolver();
    const LuaHandleValue       bell     = LuaHandleValue(static_cast<double>(MakeNpcActorId(kZoneId, 33)));
    const auto                 handle   = Call(resolver, 100U, "spawnRetainer", { bell, LuaHandleValue(1.0) });

    REQUIRE(handle.has_value());
    const auto* reference = std::get_if<bahamut::lua::LuaHandleReference>(&handle->value);
    REQUIRE(reference != nullptr);
    CHECK(reference->key.entity.actorId == RetainerActorId());
    CHECK(RecordedNames(resolver) == std::vector<std::string>{ "spawnRetainer" });

    const auto entity = resolver.ResolveEntity(LuaEntityKey{ RetainerActorId() });
    REQUIRE(entity.has_value());
    REQUIRE(entity->AsTable() != nullptr);
    CHECK(std::get<std::string>(entity->AsTable()->fields.at("className").value) == "Retainer");
    CHECK(std::holds_alternative<bahamut::lua::LuaHandleMethod>(entity->AsTable()->fields.at("getItemPackage").value));
    CHECK(entity->AsTable()->fields.count("retainerId") == 0);

    SECTION("a call without an index returns no handle")
    {
        const HandleRig            plain(100U);
        const MapLuaHandleResolver other = plain.Resolver();
        const auto                 none  = Call(other, 100U, "spawnRetainer", { bell });
        REQUIRE(none.has_value());
        CHECK(none->IsNil());
        CHECK_FALSE(other.ResolveEntity(LuaEntityKey{ RetainerActorId() }).has_value());
    }

    SECTION("a dispatch that asked for no spawn has no retainer handle")
    {
        const HandleRig            plain(100U);
        const MapLuaHandleResolver other = plain.Resolver();
        CHECK_FALSE(other.ResolveEntity(LuaEntityKey{ RetainerActorId() }).has_value());
    }
}

TEST_CASE("the retainer handle reads the summoned retainer's stored packages", "[map][retainer][summon][lua][database][retainer-summon]")
{
    bahamut::test::TestChar owner = bahamut::test::TestChar::Create(SummonSeed("Handle Owner"));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "HandleStore"));
    const std::uint64_t base = static_cast<std::uint64_t>(owner.CharacterId()) << 32;
    REQUIRE(retainer.Store({
        { kCharacterItemPackageNormal, 0, base + 901, kStackItem, 40 },
        { kCharacterItemPackageNormal, 1, base + 902, kOtherItem, 3 },
        { kCharacterItemPackageCurrencyCrystals, 0, base + 903, kGilItem, 5000 },
        { kCharacterItemPackageBazaar, 0, base + 904, kThirdItem, 2 },
    }));
    HandleRig                  rig(owner.CharacterId(), retainer.Id());
    const MapLuaHandleResolver resolver = rig.Resolver();
    const std::uint32_t        actor    = RetainerActorId();

    const auto entity = resolver.ResolveEntity(LuaEntityKey{ actor });
    REQUIRE(entity.has_value());
    CHECK(Number(entity->AsTable()->fields.at("retainerId")) == retainer.Id());

    SECTION("getItemPackage names the package and rejects one the retainer lacks")
    {
        const auto normal = Call(resolver, actor, "getItemPackage", { LuaHandleValue(0.0) });
        REQUIRE(normal.has_value());
        CAPTURE(normal->value.index());
        const auto* reference = std::get_if<bahamut::lua::LuaHandleReference>(&normal->value);
        REQUIRE(reference != nullptr);
        CHECK(reference->key.entity.actorId == actor);
        REQUIRE(reference->path.size() == 2);
        CHECK(std::get<std::string>(reference->path[0]) == "itemPackages");
        CHECK(std::get<std::string>(reference->path[1]) == "0");

        // The handle uses the storage numbering 0, 99 and 7; the client's Lua
        // packages 1, 100 and 8 reach the server as these less one, so they
        // name nothing here.
        // xivl-decomp:docs/net/retainer-item-storage.md, "Package request".
        for (const double known : { 7.0, 99.0 })
        {
            const auto found = Call(resolver, actor, "getItemPackage", { LuaHandleValue(known) });
            REQUIRE(found.has_value());
            CHECK_FALSE(found->IsNil());
        }
        for (const double unknown : { 1.0, 4.0, 5.0, 8.0, 100.0 })
        {
            const auto missing = Call(resolver, actor, "getItemPackage", { LuaHandleValue(unknown) });
            REQUIRE(missing.has_value());
            CHECK(missing->IsNil());
        }
    }

    SECTION("reads return the stored counts and slots")
    {
        const auto count = [&](std::uint16_t package, std::uint32_t item)
        {
            return Number(*Call(resolver, actor, PackageMethod(package, "getItemCount"), { LuaHandleValue(static_cast<double>(item)) }));
        };
        CHECK(count(kCharacterItemPackageNormal, kStackItem) == 40.0);
        CHECK(count(kCharacterItemPackageNormal, kThirdItem) == 0.0);
        CHECK(count(kCharacterItemPackageCurrencyCrystals, kGilItem) == 5000.0);
        CHECK(count(kCharacterItemPackageBazaar, kThirdItem) == 2.0);
        CHECK(std::get<bool>(Call(resolver, actor, PackageMethod(kCharacterItemPackageNormal, "hasItem"), { LuaHandleValue(static_cast<double>(kStackItem)), LuaHandleValue(40.0) })->value));
        CHECK_FALSE(std::get<bool>(Call(resolver, actor, PackageMethod(kCharacterItemPackageNormal, "hasItem"), { LuaHandleValue(static_cast<double>(kStackItem)), LuaHandleValue(41.0) })->value));

        const auto stack = Call(resolver, actor, PackageMethod(kCharacterItemPackageNormal, "getItemAtSlot"), { LuaHandleValue(1.0) });
        REQUIRE(stack.has_value());
        REQUIRE(stack->AsTable() != nullptr);
        CHECK(Number(stack->AsTable()->fields.at("itemId")) == kOtherItem);
        CHECK(Number(stack->AsTable()->fields.at("quantity")) == 3.0);
        CHECK(Number(stack->AsTable()->fields.at("slot")) == 1.0);
        CHECK(std::get<std::string>(stack->AsTable()->fields.at("serverItemId").value) == std::to_string(base + 902));
        CHECK(Call(resolver, actor, PackageMethod(kCharacterItemPackageNormal, "getItemAtSlot"), { LuaHandleValue(2.0) })->IsNil());
    }

    SECTION("the handle exposes no write method, so a script cannot take one half of a trade")
    {
        const auto& package = entity->AsTable()->fields.at("itemPackages").AsTable()->fields.at("0").AsTable()->fields;
        for (const char* method : { "addItem", "addItems", "removeItem", "removeItemAtSlot", "SendUpdatePackets" })
        {
            CAPTURE(method);
            CHECK(package.count(method) == 0);
        }

        for (const char* method : { "addItem", "addItems", "removeItem", "removeItemAtSlot", "SendUpdatePackets" })
        {
            CAPTURE(method);
            CHECK_FALSE(Call(resolver, actor, PackageMethod(kCharacterItemPackageNormal, method), { LuaHandleValue(static_cast<double>(kStackItem)), LuaHandleValue(1.0) }).has_value());
        }
        const RetainerStorageLoadResult after = LoadRetainerStorage(retainer.Id());
        REQUIRE(after.Succeeded());
        const CharacterItemPackage* normal = FindRetainerItemPackage(*after.storage, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        REQUIRE(normal->items.size() == 2);
        CHECK(normal->items[0].quantity == 40);
        CHECK(normal->items[1].quantity == 3);
    }

    SECTION("a retainer bound to another character reads nothing")
    {
        rig.session.currentSpawnedRetainer->ownerCharacterId = owner.CharacterId() + 1;
        const MapLuaHandleResolver foreign                   = rig.Resolver();
        CHECK_FALSE(Call(foreign, actor, PackageMethod(kCharacterItemPackageNormal, "getItemCount"), { LuaHandleValue(static_cast<double>(kStackItem)) }).has_value());
    }

    SECTION("a retainer the character released reads nothing")
    {
        REQUIRE(retainer.Unlink(owner.CharacterId()));
        const MapLuaHandleResolver released = rig.Resolver();
        CHECK_FALSE(Call(released, actor, PackageMethod(kCharacterItemPackageNormal, "getItemCount"), { LuaHandleValue(static_cast<double>(kStackItem)) }).has_value());
    }

    SECTION("a despawned retainer has no handle")
    {
        rig.session.currentSpawnedRetainer.reset();
        rig.session.sentRetainerSpawn   = false;
        const MapLuaHandleResolver gone = rig.Resolver();
        CHECK_FALSE(gone.ResolveEntity(LuaEntityKey{ actor }).has_value());
        CHECK_FALSE(Call(gone, actor, PackageMethod(kCharacterItemPackageNormal, "getItemCount"), { LuaHandleValue(static_cast<double>(kStackItem)) }).has_value());
    }

    REQUIRE(retainer.Cleanup());
}

TEST_CASE("a saved release queues the retainer's despawn", "[map][retainer][summon][lua][database][retainer-summon]")
{
    bahamut::test::TestChar owner = bahamut::test::TestChar::Create(SummonSeed("Release Owner"));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "ReleaseBind"));
    HandleRig rig(owner.CharacterId(), retainer.Id());

    SECTION("an empty retainer is released and despawned natively")
    {
        const MapLuaHandleResolver resolver = rig.Resolver();
        const auto                 released = Call(resolver, owner.CharacterId(), "releaseRetainer");
        REQUIRE(released.has_value());
        CHECK(Flag(*released, "applied"));
        CHECK(RecordedNames(resolver) == std::vector<std::string>{ "despawnRetainer", "refreshRetainerRoster" });
    }

    SECTION("a retainer holding items is kept and stays summoned")
    {
        REQUIRE(retainer.Store({ { kCharacterItemPackageNormal, 0, (static_cast<std::uint64_t>(owner.CharacterId()) << 32) + 951, kStackItem, 1 } }));
        const MapLuaHandleResolver resolver = rig.Resolver();
        const auto                 refused  = Call(resolver, owner.CharacterId(), "releaseRetainer");
        REQUIRE(refused.has_value());
        CHECK_FALSE(Flag(*refused, "applied"));
        CHECK(RecordedNames(resolver).empty());
    }

    REQUIRE(retainer.Cleanup());
}

namespace
{

MapLuaRuntimeActionArgument Num(double value)
{
    return LuaRuntimeNumber(value);
}

bool HasAction(const MapLuaRuntimeStatus& status, MapLuaRuntimeActionKind kind)
{
    return std::any_of(status.runtimeActions.begin(), status.runtimeActions.end(), [&](const auto& action)
                       {
                           return action.kind == kind;
                       });
}

bool HasClientCall(const MapLuaRuntimeStatus& status, std::string_view name, std::optional<double> mode = std::nullopt)
{
    return std::any_of(status.runtimeActions.begin(), status.runtimeActions.end(), [&](const auto& action)
                       {
                           if (action.kind != MapLuaRuntimeActionKind::RunEventFunction || action.eventFunctionName != name)
                           {
                               return false;
                           }
                           return !mode.has_value() || (!action.luaParams.empty() && action.luaParams.front().numberValue == *mode);
                       });
}

// Runs the production OrdinaryRetainer.lua through the real Lua host and sol2
// coroutines with the summoned retainer bound to the script's actor.
class RetainerMenu
{
public:
    RetainerMenu(std::uint32_t characterId, std::uint32_t retainerId)
    : host_(bahamut::test::map_lua_runtime::ProjectScriptsRoot())
    , actor_{ RetainerActorId(), "OrdinaryRetainer", 3001101U, "chara/npc/retainer/OrdinaryRetainer", "OrdinaryRetainer" }
    , runtime_(host_, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{ actor_ })
    , session_(HandleRig(characterId, retainerId).session)
    {
    }

    ~RetainerMenu()
    {
        if (last_.eventCoroutineId != 0)
        {
            runtime_.ReleaseCoroutine(last_.eventCoroutineId);
        }
    }

    RetainerMenu(const RetainerMenu&)            = delete;
    RetainerMenu& operator=(const RetainerMenu&) = delete;

    const MapLuaRuntimeStatus& Start()
    {
        session_.currentEventOwner = actor_.actorId;
        session_.currentEventType  = 0;
        session_.currentEventName  = "talkDefault";
        last_                      = runtime_.CallEventStartedHook(session_, kZoneId, "sea0Field01");
        return last_;
    }

    const MapLuaRuntimeStatus& Answer(MapLuaRuntimeActionArgument value)
    {
        const std::array<MapLuaRuntimeActionArgument, 1> arguments = { std::move(value) };
        last_                                                      = runtime_.ResumeEventCoroutine(session_, kZoneId, "sea0Field01", last_.eventCoroutineId, arguments);
        return last_;
    }

    const MapLuaRuntimeStatus& AnswerMany(std::span<const MapLuaRuntimeActionArgument> values)
    {
        last_ = runtime_.ResumeEventCoroutine(session_, kZoneId, "sea0Field01", last_.eventCoroutineId, values);
        return last_;
    }

private:
    bahamut::lua::LuaHost  host_;
    MapLuaStaticActorEntry actor_;
    LuaHostMapRuntime      runtime_;
    MapSession             session_;
    MapLuaRuntimeStatus    last_;
};

} // namespace

TEST_CASE("the production retainer menu opens the package view and returns the retainer to the bell", "[map][retainer][summon][lua][sol2][database][retainer-summon]")
{
    bahamut::test::TestChar owner = bahamut::test::TestChar::Create(SummonSeed("Menu Owner"));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "MenuStore"));
    REQUIRE(retainer.Store({ { kCharacterItemPackageNormal, 0, (static_cast<std::uint64_t>(owner.CharacterId()) << 32) + 961, kStackItem, 7 } }));

    RetainerMenu               menu(owner.CharacterId(), retainer.Id());
    const MapLuaRuntimeStatus& opened = menu.Start();
    INFO(opened.message);
    REQUIRE(opened.Succeeded());
    REQUIRE(HasClientCall(opened, "eventTalkRetainerMenu"));

    SECTION("the item trade choice opens the package view and walks it to the end")
    {
        const MapLuaRuntimeStatus& trade = menu.Answer(Num(1.0));
        INFO(trade.message);
        REQUIRE(trade.Succeeded());
        CHECK(HasClientCall(trade, "eventTalkRetainerItemTrade", 1.0));

        const MapLuaRuntimeStatus& list = menu.Answer(Num(1.0));
        INFO(list.message);
        REQUIRE(list.Succeeded());
        CHECK(HasClientCall(list, "eventTalkRetainerItemTrade", 2.0));

        // Result 100 ends the trade loop after the client is told the result.
        const MapLuaRuntimeStatus& done = menu.Answer(Num(100.0));
        INFO(done.message);
        REQUIRE(done.Succeeded());
        CHECK(HasClientCall(done, "eventReturnResult"));

        const MapLuaRuntimeStatus& closed = menu.Answer(Num(0.0));
        REQUIRE(closed.Succeeded());
        CHECK(HasClientCall(closed, "eventTalkRetainerItemTrade", 3.0));

        const MapLuaRuntimeStatus& back = menu.Answer(Num(0.0));
        REQUIRE(back.Succeeded());
        CHECK(HasClientCall(back, "eventTalkRetainerMenu"));
    }

    SECTION("choice 5 returns the retainer and ends the event without another menu")
    {
        const MapLuaRuntimeStatus& away = menu.Answer(Num(5.0));
        INFO(away.message);
        REQUIRE(away.Succeeded());
        CHECK(HasAction(away, MapLuaRuntimeActionKind::DespawnRetainer));
        CHECK(HasAction(away, MapLuaRuntimeActionKind::EndEvent));
        CHECK_FALSE(HasClientCall(away, "eventTalkRetainerMenu"));
    }

    SECTION("leaving the menu ends the event")
    {
        const MapLuaRuntimeStatus& left = menu.Answer(Num(-1.0));
        REQUIRE(left.Succeeded());
        CHECK(HasAction(left, MapLuaRuntimeActionKind::EndEvent));
    }

    REQUIRE(retainer.Cleanup());
}

namespace
{

bool SamePayloads(const bahamut::protocol::SubPacket& left, const bahamut::protocol::SubPacket& right)
{
    return left.GameOpcode() == right.GameOpcode() && left.payload == right.payload;
}

// Two players of one zone on the real Lua host, so events reach production scripts.
struct LuaRig
{
    bahamut::lua::LuaHost   host;
    LuaHostMapRuntime       lua;
    bahamut::test::TestChar owner;
    bahamut::test::TestChar other;
    ZoneRegistry            zones;
    SeededMapRuntime        runtime;
    std::uint32_t           ownerId;
    std::uint32_t           otherId;

    explicit LuaRig(ZoneRegistry registry = MakeZoneRegistry())
    : host(bahamut::test::map_lua_runtime::ProjectScriptsRoot())
    , lua(host, std::vector<MapLuaStaticActorEntry>{}, std::vector<MapLuaStaticActorEntry>{})
    , owner(bahamut::test::TestChar::Create(SummonSeed("Route Owner")))
    , other(bahamut::test::TestChar::Create(SummonSeed("Route Other")))
    , zones(std::move(registry))
    , runtime(zones, lua)
    , ownerId(owner.CharacterId())
    , otherId(other.CharacterId())
    {
        REQUIRE(owner.Error().empty());
        REQUIRE(other.Error().empty());
        Login(ownerId);
        Login(otherId);
    }

    void Login(std::uint32_t id)
    {
        const auto login = BuildLanguageCodePacket(id, 1);
        REQUIRE(login);
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes);
        const auto result = RunControlThenClientStream(runtime, runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ id, true }), *bytes);
        REQUIRE(result.Succeeded());
        const auto zoneIn = BuildZoneInCompletePacket(id, 1);
        REQUIRE(zoneIn);
        REQUIRE(ProcessClientPacket(runtime, *zoneIn).Succeeded());
        static_cast<void>(runtime.DrainPendingSessionSends(id));
    }

    MapRuntimeResult Start(std::uint32_t session, std::uint8_t eventType, std::string_view name)
    {
        const auto packet = BuildEventStartPacket(session, RetainerActorId(), RetainerActorId(), 0x410, 0x510, eventType, name, { 0x0F });
        REQUIRE(packet);
        return ProcessClientPacket(runtime, *packet);
    }
};

bool CarriesText(const bahamut::protocol::SubPacket& packet, std::string_view text)
{
    return std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
}

bool CallsClientFunction(const MapRuntimeResult& result, std::string_view name)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [&](const auto& packet)
                       {
                           return IsOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) && CarriesText(packet, name);
                       });
}

bool Ends(const MapRuntimeResult& result)
{
    return std::any_of(result.clientSends.begin(), result.clientSends.end(), [](const auto& packet)
                       {
                           return IsOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                       });
}

} // namespace

namespace
{

ZoneRegistry MakeCrossingZones()
{
    ZoneRegistry   registry;
    ZoneDefinition start       = MakeZone(kZoneId, "sea0Field01");
    start.regionId             = 101;
    ZoneDefinition destination = MakeZone(24002, "sea0Field02");
    destination.regionId       = 101;
    static_cast<void>(registry.AddZone(std::move(start)));
    static_cast<void>(registry.AddZone(std::move(destination)));
    return registry;
}

SeamlessBoundaryRegistry MakeCrossingBoundary()
{
    SeamlessBoundary boundary;
    boundary.id       = 13;
    boundary.regionId = 101;
    boundary.zoneId1  = kZoneId;
    boundary.zoneId2  = 24002;
    boundary.zone1Box = { 0.0, 0.0, 10.0, 10.0 };
    boundary.zone2Box = { 20.0, 20.0, 30.0, 30.0 };
    boundary.mergeBox = { 10.0, 10.0, 20.0, 20.0 };
    return MakeSeamlessBoundaryRegistry({ boundary });
}

} // namespace

TEST_CASE("a summon presents the class's event conditions as the normal NPC spawn sends them", "[map][retainer][summon][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonConditions"));

    const auto conditions = ParseActorEventConditions(kOrdinaryRetainerConditions);
    REQUIRE(conditions.has_value());
    const auto definitions = BuildActorEventConditionPacketPlan(RetainerActorId(), *conditions);
    const auto statuses    = BuildActorEventStatusPacketPlan(RetainerActorId(), *conditions);
    REQUIRE(definitions.Succeeded());
    REQUIRE(statuses.Succeeded());
    // Talk, notice and one push circle.
    REQUIRE(definitions.entries.size() == 3);
    REQUIRE(statuses.entries.size() == 3);

    const EventRuntimeResult summoned = rig.Summon();
    REQUIRE(summoned.Succeeded());

    const auto addActor = std::find_if(summoned.clientSends.begin(), summoned.clientSends.end(), [](const auto& packet)
                                       {
                                           return IsOpcode(packet, bahamut::protocol::MapServerOpcode::AddActor);
                                       });
    REQUIRE(addActor != summoned.clientSends.end());
    // The definitions follow the add-actor packet one for one.
    for (std::size_t index = 0; index < definitions.entries.size(); ++index)
    {
        REQUIRE(addActor + 1 + static_cast<std::ptrdiff_t>(index) < summoned.clientSends.end());
        CHECK(SamePayloads(*(addActor + 1 + static_cast<std::ptrdiff_t>(index)), *definitions.entries[index].packet));
    }
    // The enabled statuses close the retainer's presentation.
    const auto lastStatus = std::search(summoned.clientSends.begin(), summoned.clientSends.end(), statuses.entries.begin(), statuses.entries.end(), [](const auto& packet, const auto& entry)
                                        {
                                            return SamePayloads(packet, *entry.packet);
                                        });
    REQUIRE(lastStatus != summoned.clientSends.end());
    CHECK(lastStatus > addActor);
}

TEST_CASE("the owner's events on the summoned retainer reach OrdinaryRetainer.lua", "[map][retainer][summon][lua][sol2][database][retainer-summon]")
{
    LuaRig        rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonRoute"));
    REQUIRE(rig.runtime.SpawnRetainer(rig.ownerId, Bell(), 1).Succeeded());

    SECTION("a talk by the owner opens the retainer menu")
    {
        const MapRuntimeResult talk = rig.Start(rig.ownerId, 3, "talkDefault");
        REQUIRE(talk.Succeeded());
        CHECK(CallsClientFunction(talk, "eventTalkRetainerMenu"));
    }

    SECTION("a push by the owner reaches the script, which ends it without a menu")
    {
        const MapRuntimeResult push = rig.Start(rig.ownerId, 2, "outChara");
        REQUIRE(push.Succeeded());
        CHECK_FALSE(CallsClientFunction(push, "eventTalkRetainerMenu"));
        CHECK(Ends(push));
    }

    SECTION("another player in the zone is refused")
    {
        for (const auto& [type, name] : { std::pair<std::uint8_t, std::string_view>{ 3, "talkDefault" }, { 2, "outChara" } })
        {
            const MapRuntimeResult refused = rig.Start(rig.otherId, type, name);
            CHECK_FALSE(CallsClientFunction(refused, "eventTalkRetainerMenu"));
            CHECK_FALSE(Ends(refused));
        }
    }

    SECTION("after a despawn the owner's talk reaches nothing")
    {
        REQUIRE(rig.runtime.DespawnRetainer(rig.ownerId).Succeeded());
        const MapRuntimeResult talk = rig.Start(rig.ownerId, 3, "talkDefault");
        CHECK_FALSE(CallsClientFunction(talk, "eventTalkRetainerMenu"));
    }
}

TEST_CASE("the retainer menu refuses a trade result that names no stored item", "[map][retainer][summon][lua][sol2][database][retainer-summon]")
{
    bahamut::test::TestChar owner = bahamut::test::TestChar::Create(SummonSeed("Trade Owner"));
    REQUIRE(owner.Error().empty());
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(owner.CharacterId(), "TradeStore"));
    const std::uint64_t base = static_cast<std::uint64_t>(owner.CharacterId()) << 32;
    REQUIRE(retainer.Store({ { kCharacterItemPackageNormal, 0, base + 971, kStackItem, 7 } }));

    RetainerMenu menu(owner.CharacterId(), retainer.Id());
    REQUIRE(menu.Start().Succeeded());
    REQUIRE(HasClientCall(menu.Answer(Num(1.0)), "eventTalkRetainerItemTrade", 1.0));
    REQUIRE(HasClientCall(menu.Answer(Num(1.0)), "eventTalkRetainerItemTrade", 2.0));

    // (code, package, index, count) with an index past the stored items; the
    // transfer itself is covered by retainer_trade_tests.cpp.
    for (const double result : { 31.0, 32.0 })
    {
        CAPTURE(result);
        const std::array<MapLuaRuntimeActionArgument, 4> reply  = { Num(result), Num(1.0), Num(5.0), Num(3.0) };
        const MapLuaRuntimeStatus&                       status = menu.AnswerMany(reply);
        INFO(status.message);
        REQUIRE(status.Succeeded());
        // Only the client reply is produced: no inventory or other operation is recorded.
        REQUIRE_FALSE(status.runtimeActions.empty());
        for (const auto& action : status.runtimeActions)
        {
            CHECK(action.kind == MapLuaRuntimeActionKind::RunEventFunction);
        }
        const auto returned = std::find_if(status.runtimeActions.begin(), status.runtimeActions.end(), [](const auto& action)
                                           {
                                               return action.eventFunctionName == "eventReturnResult";
                                           });
        REQUIRE(returned != status.runtimeActions.end());
        REQUIRE(returned->luaParams.size() >= 2);
        CHECK(returned->luaParams[0].numberValue == result);
        CHECK(returned->luaParams[1].type == MapLuaRuntimeActionArgumentType::Boolean);
        CHECK_FALSE(returned->luaParams[1].boolValue);
        // Once the client has the reply, the trade loop asks for the next result.
        CHECK(HasClientCall(menu.Answer(Num(0.0)), "eventTalkRetainerItemTrade", 2.0));
    }

    const RetainerStorageLoadResult after = LoadRetainerStorage(retainer.Id());
    REQUIRE(after.Succeeded());
    const CharacterItemPackage* normal = FindRetainerItemPackage(*after.storage, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    REQUIRE(normal->items.size() == 1);
    CHECK(normal->items[0].quantity == 7);
    CHECK(normal->items[0].serverItemId == base + 971);

    REQUIRE(retainer.Cleanup());
}

TEST_CASE("a seamless crossing despawns the summoned retainer and drops every reference to it", "[map][retainer][summon][database][retainer-summon]")
{
    const SeamlessBoundaryRegistry seamless = MakeCrossingBoundary();

    SummonRig rig(MakeCrossingZones());
    rig.runtime.Movement().SetSeamlessBoundaryRegistry(seamless);
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonSeam"));
    REQUIRE(rig.Summon().Succeeded());

    // The retainer is targeted and owns a started event with a parked wait.
    const std::uint32_t actor         = RetainerActorId();
    MapSession&         owner         = rig.Owner();
    owner.currentTarget               = actor;
    owner.currentLockedTarget         = actor;
    owner.currentEventOwner           = actor;
    owner.currentEventTriggerActor    = actor;
    owner.currentEventName            = "talkDefault";
    owner.lastEventUpdateEventOwner   = actor;
    owner.lastEventUpdateTriggerActor = actor;
    MapEventCoroutineWait wait;
    wait.actorId             = actor;
    wait.eventOwner          = actor;
    wait.eventTriggerActor   = actor;
    owner.eventCoroutineWait = wait;

    const auto move = BuildPositionUpdatePacket(rig.ownerId, 25.0F, 5.0F, 25.0F, 1.5F, 2);
    REQUIRE(move);
    const MapRuntimeResult crossing = ProcessClientPacket(rig.runtime, *move);
    CAPTURE(static_cast<int>(crossing.error));
    REQUIRE(crossing.Succeeded());

    MapSession& crossed = rig.Owner();
    REQUIRE(crossed.zoneId == 24002);
    CHECK(rig.Unbound());
    // The client is told to drop the group and the actor.
    const auto removed = std::find_if(crossing.clientSends.begin(), crossing.clientSends.end(), [&](const auto& packet)
                                      {
                                          return IsOpcode(packet, bahamut::protocol::MapServerOpcode::RemoveActor) && ReadUInt32At(packet.payload, 0) == actor;
                                      });
    CHECK(removed != crossing.clientSends.end());
    CHECK(std::any_of(crossing.clientSends.begin(), crossing.clientSends.end(), [](const auto& packet)
                      {
                          return IsOpcode(packet, bahamut::protocol::MapServerOpcode::DeleteGroup);
                      }));
    // No reference keeps the actor streamed in.
    CHECK(crossed.currentTarget != actor);
    CHECK(crossed.currentLockedTarget != actor);
    CHECK(crossed.currentEventOwner != actor);
    CHECK(crossed.currentEventTriggerActor != actor);
    CHECK(crossed.lastEventUpdateEventOwner != actor);
    CHECK(crossed.lastEventUpdateTriggerActor != actor);
    CHECK_FALSE(crossed.eventCoroutineWait.has_value());
    CHECK(Refused(rig.Request(rig.ownerId, actor, kCharacterItemPackageNormal), MapSessionError::MissingActor));
}

TEST_CASE("a crossing or transfer during retainer talk ends the event and frees later starts", "[map][retainer][summon][lua][sol2][database][retainer-summon]")
{
    const std::uint32_t npc        = MakeNpcActorId(24002, 5);
    const auto          laterStart = [&](auto& rig)
    {
        const auto packet = BuildEventStartPacket(rig.ownerId, npc, npc, 0x410, 0x510, 3, "talkDefault", { 0x0F });
        REQUIRE(packet);
        return rig.runtime.Sessions().ApplyEventStart(*packet);
    };

    SECTION("a seamless crossing mid-menu sends EndEvent before the actor removal")
    {
        const SeamlessBoundaryRegistry seamless = MakeCrossingBoundary();
        LuaRig                         rig(MakeCrossingZones());
        rig.runtime.Movement().SetSeamlessBoundaryRegistry(seamless);
        OwnedRetainer retainer;
        REQUIRE(retainer.Create(rig.ownerId, "SummonSeamTalk"));
        REQUIRE(rig.runtime.SpawnRetainer(rig.ownerId, Bell(), 1).Succeeded());
        REQUIRE(CallsClientFunction(rig.Start(rig.ownerId, 3, "talkDefault"), "eventTalkRetainerMenu"));
        MapSession& session = *rig.runtime.Sessions().GetSession(rig.ownerId);
        REQUIRE(session.eventCoroutineWait.has_value());
        REQUIRE(session.eventCoroutineWait->coroutineId != 0);

        const auto move = BuildPositionUpdatePacket(rig.ownerId, 25.0F, 5.0F, 25.0F, 1.5F, 2);
        REQUIRE(move);
        const MapRuntimeResult crossing = ProcessClientPacket(rig.runtime, *move);
        REQUIRE(crossing.Succeeded());

        const auto endEvent = std::find_if(crossing.clientSends.begin(), crossing.clientSends.end(), [](const auto& packet)
                                           {
                                               return IsOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                                           });
        const auto removed  = std::find_if(crossing.clientSends.begin(), crossing.clientSends.end(), [](const auto& packet)
                                           {
                                              return IsOpcode(packet, bahamut::protocol::MapServerOpcode::RemoveActor);
                                           });
        REQUIRE(endEvent != crossing.clientSends.end());
        REQUIRE(removed != crossing.clientSends.end());
        CHECK(endEvent < removed);
        CHECK_FALSE(session.eventCoroutineWait.has_value());
        CHECK(session.currentEventOwner == 0);
        CHECK(laterStart(rig).action == MapSessionAction::EventStarted);
    }

    SECTION("a zone-line transfer during retainer talk clears the wait so later starts run")
    {
        LuaRig   rig(MakeCrossingZones());
        ZoneLine line;
        line.id                = 1;
        line.sourceZoneId      = kZoneId;
        line.sourceBox         = { 20.0, 20.0, 30.0, 30.0 };
        line.destinationZoneId = 24002;
        line.spawnType         = 15;
        line.destinationX      = 25.0;
        line.destinationZ      = 25.0;
        const auto lines       = MakeZoneLineRegistry({ line });
        rig.runtime.Movement().SetZoneLineRegistry(lines);
        OwnedRetainer retainer;
        REQUIRE(retainer.Create(rig.ownerId, "SummonLineTalk"));
        REQUIRE(rig.runtime.SpawnRetainer(rig.ownerId, Bell(), 1).Succeeded());
        REQUIRE(CallsClientFunction(rig.Start(rig.ownerId, 3, "talkDefault"), "eventTalkRetainerMenu"));
        MapSession& session = *rig.runtime.Sessions().GetSession(rig.ownerId);
        REQUIRE(session.eventCoroutineWait.has_value());
        // The parked menu blocks any other event start until it is cleared.
        CHECK(laterStart(rig).action == MapSessionAction::EventStartIgnored);

        const auto move = BuildPositionUpdatePacket(rig.ownerId, 25.0F, 5.0F, 25.0F, 1.5F, 2);
        REQUIRE(move);
        const MapRuntimeResult transfer = ProcessClientPacket(rig.runtime, *move);
        CAPTURE(static_cast<int>(transfer.error));
        REQUIRE(transfer.Succeeded());
        REQUIRE(session.zoneId == 24002);
        CHECK(std::any_of(transfer.clientSends.begin(), transfer.clientSends.end(), [](const auto& packet)
                          {
                              return IsOpcode(packet, bahamut::protocol::MapServerOpcode::EndEvent);
                          }));
        CHECK_FALSE(session.eventCoroutineWait.has_value());
        CHECK(session.currentEventOwner == 0);
        CHECK_FALSE(session.currentSpawnedRetainer.has_value());
        const auto ack = BuildZoneInCompletePacket(rig.ownerId, 1);
        REQUIRE(ack);
        REQUIRE(ProcessClientPacket(rig.runtime, *ack).Succeeded());
        CHECK(laterStart(rig).action == MapSessionAction::EventStarted);
    }
}

TEST_CASE("a retainer summoned after a search is starred once its spawn completes", "[map][retainer][summon][item-search][database][retainer-summon]")
{
    SummonRig     rig;
    OwnedRetainer retainer;
    REQUIRE(retainer.Create(rig.ownerId, "SummonStar"));
    const std::uint64_t base = static_cast<std::uint64_t>(rig.ownerId) << 32;
    REQUIRE(retainer.Store({ { kCharacterItemPackageBazaar, 0, base + 981, kStackItem, 1 } }));
    REQUIRE(Exec("INSERT INTO item_instance_dealing (item_instance_id, bazaar_mode) VALUES (?, ?)", base + 981, 11U));
    MapLuaItemEntry entry;
    entry.itemId            = kStackItem;
    rig.lua.itemDataEntries = { entry };
    const auto isStar       = [](const auto& packet)
    {
        return IsOpcode(packet, bahamut::protocol::MapServerOpcode::SetRetainerStar);
    };

    std::vector<std::uint8_t> payload(8, 0);
    for (std::size_t i = 0; i != 4; ++i)
    {
        payload[i] = static_cast<std::uint8_t>(kStackItem >> (8 * i));
    }
    const auto request = bahamut::protocol::MakeGameMessageSubPacket(0x01D7, rig.ownerId, payload);
    REQUIRE(request);
    rig.Owner().character->parameters.hp    = 100U;
    rig.Owner().localVars["itemSearchZone"] = rig.Owner().zoneId;
    const MapRuntimeResult searched         = ProcessClientPacket(rig.runtime, *request);
    REQUIRE(searched.Succeeded());
    CHECK(searched.clientSends.empty());

    // A second summon is a new actor, so it is starred again.
    for (int summon = 0; summon != 2; ++summon)
    {
        const EventRuntimeResult spawned = rig.Summon();
        REQUIRE(spawned.Succeeded());
        REQUIRE(std::count_if(spawned.clientSends.begin(), spawned.clientSends.end(), isStar) == 1);
        const auto star        = std::find_if(spawned.clientSends.begin(), spawned.clientSends.end(), isStar);
        const auto instantiate = std::find_if(spawned.clientSends.begin(), spawned.clientSends.end(), [](const auto& packet)
                                              {
                                                  return IsOpcode(packet, bahamut::protocol::MapServerOpcode::ActorInstantiate);
                                              });
        REQUIRE(instantiate != spawned.clientSends.end());
        CHECK(instantiate < star);
        CHECK(star->header.sourceId == RetainerActorId());
        CHECK(Bytes(*star) == std::vector<std::uint8_t>{ 1, 0, 0, 0, 0, 0, 0, 0 });
    }
    CHECK(rig.runtime.DrainPendingSessionSends(rig.otherId).empty());
}
