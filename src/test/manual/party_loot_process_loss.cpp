#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "actor/script/script_actors.h"
#include "actor/static_actors.h"
#include "client_session.h"
#include "common/db/fake_database.h"
#include "data/datasets/zones/mobs/dataset.h"
#include "db/database.h"
#include "harness/event_packet_harness.h"
#include "harness/test_char.h"
#include "inventory/item_persistence.h"
#include "ipc.h"
#include "log/log.h"
#include "lua/items.h"
#include "lua/lua_host.h"
#include "map_engine.h"
#include "map_runtime.h"
#include "map_runtime_social.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/sub_packet.h"
#include "route/route_loader.h"
#include "service/service_descriptor.h"
#include "settings.h"
#include "tests/fixtures/map_engine_test_access.h"
#include "tests/map/item_change_saves.h"

#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <sol/sol.hpp>
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

// Standalone acceptance worker: never enters a service loop. Only the parent
// coordinator may terminate a disposable grant child at an observed barrier.
namespace
{

using Json = nlohmann::json;
using namespace bahamut;
using namespace bahamut::map;
std::string                role, selectedCase, token;
std::uint64_t              connectionId       = 0;
std::uint32_t              preservedCharacter = 0;
std::vector<std::uint64_t> preservedItems;

void Require(bool value, const char* message)
{
    if (!value)
    {
        throw std::runtime_error(message);
    }
}

void Emit(const char* phase, Json fields = Json::object())
{
    fields["phase"] = phase;
    fields["pid"]   = GetCurrentProcessId();
    fields["role"]  = role;
    fields["case"]  = selectedCase;
    fields["token"] = token;
    std::cout << "PROCESS_LOSS " << fields.dump() << std::endl;
}

Json Command()
{
    std::string line;
    Require(static_cast<bool>(std::getline(std::cin, line)), "control pipe closed; preserve fixture");
    auto result = Json::parse(line);
    Require(result.at("command") != "HOLD", "owner held run; preserve fixture");
    return result;
}

std::string Hash(std::string_view bytes)
{
    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned                                   size = 0;
    Require(EVP_Digest(bytes.data(), bytes.size(), digest.data(), &size, EVP_sha256(), nullptr) == 1,
            "SHA256 unavailable");
    static constexpr char hex[] = "0123456789abcdef";
    std::string           result;
    for (unsigned i = 0; i < size; ++i)
    {
        result += hex[digest[i] >> 4];
        result += hex[digest[i] & 15];
    }
    return result;
}

Json Facts(db::Database& database)
{
    auto row = database.Execute("SELECT CONNECTION_ID() AS c, @@in_transaction AS t", {});
    Require(row && row->Next(), "actual connector facts unavailable");
    auto id          = row->Get<std::uint64_t>("c");
    auto transaction = row->Get<std::uint32_t>("t");
    Require(id != 0 && transaction <= 1 && (connectionId == 0 || id == connectionId),
            "actual connector changed");
    return { { "connection", id }, { "in_transaction", transaction == 1 } };
}

// Columns are schema-derived and encoded byte for byte, with NULL distinct
// from empty or stored zero. Only fixed table names below reach this helper.
Json Rows(const std::string& table, const std::string& where, const std::vector<db::BoundValue>& params)
{
    auto schema = db::PreparedStmt(
        "SELECT COLUMN_NAME FROM information_schema.COLUMNS WHERE TABLE_NAME = ? AND TABLE_SCHEMA = ?",
        table,
        db::GetConnectionSettings().database);
    std::vector<std::string> columns;
    while (schema && schema->Next())
    {
        columns.push_back(schema->Get<std::string>(0));
    }
    Require(!columns.empty(), "snapshot schema unavailable");
    std::string query = "SELECT ";
    for (std::size_t i = 0; i < columns.size(); ++i)
    {
        Require(columns[i].find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string::npos,
                "unsupported schema identifier");
        if (i)
        {
            query += ',';
        }
        query += "HEX(CAST(`" + columns[i] + "` AS BINARY)) AS `" + columns[i] + "`";
    }
    query += " FROM `" + table + "` WHERE " + where;
    auto result = db::GetDatabase().Execute(query, params);
    Require(result && result->Type() == db::ResultSetType::Select, "raw snapshot query failed");
    std::vector<std::string> sorted;
    while (result->Next())
    {
        Json row = Json::object();
        for (const auto& column : columns)
        {
            row[column] = result->IsNull(column) ? Json(nullptr) : Json(result->Get<std::string>(column));
        }
        sorted.push_back(row.dump());
    }
    std::sort(sorted.begin(), sorted.end());
    Json rows = Json::array();
    for (const auto& row : sorted)
    {
        rows.push_back(Json::parse(row));
    }
    return rows;
}

std::vector<std::uint64_t> ItemIds(std::uint32_t character)
{
    auto rows = db::PreparedStmt("SELECT item_instance_id FROM chara_inventory WHERE character_id = ? ORDER BY item_instance_id", character);
    Require(rows != nullptr, "owned item IDs unavailable");
    std::vector<std::uint64_t> ids;
    while (rows->Next())
    {
        ids.push_back(rows->Get<std::uint64_t>("item_instance_id"));
    }
    return ids;
}

Json Snapshot(std::uint32_t character, const std::string& receipt, bool fenced)
{
    if (fenced)
    {
        Require(db::TransactionStart(), "fenced read START failed");
        auto lock = db::PreparedStmt("SELECT id FROM chara WHERE id = ? FOR UPDATE", character);
        Require(lock && lock->Next(), "post-loss character fence unavailable");
    }
    Json raw         = Json::object();
    raw["inventory"] = Rows("chara_inventory", "character_id = ?", { character });
    raw["vars"]      = Rows("chara_vars", "character_id = ?", { character });
    Json invariants  = { { "inventory", raw["inventory"] }, { "items", Json::object() } };
    for (auto id : ItemIds(character))
    {
        auto item = db::PreparedStmt("SELECT item_id, quantity FROM item_instances WHERE id = ?", id);
        Require(item && item->Next(), "owned server item disappeared");
        Json entry = {
            { "item", Rows("item_instances", "id = ?", { id }) },
            { "modifiers", Rows("item_instance_modifiers", "item_instance_id = ?", { id }) },
            { "dealing", Rows("item_instance_dealing", "item_instance_id = ?", { id }) }
        };
        raw["items"][std::to_string(id)] = entry;
        auto invariant                   = entry;
        if (item->Get<std::uint32_t>("item_id") == 10007005U)
        {
            for (auto& row : invariant["item"])
            {
                row["quantity"] = "skin quantity checked separately";
            }
        }
        invariants["items"][std::to_string(id)] = invariant;
    }
    auto quantity = db::PreparedStmt("SELECT COALESCE(SUM(i.quantity),0) AS q FROM chara_inventory c INNER JOIN item_instances i ON i.id=c.item_instance_id WHERE c.character_id=? AND i.item_id=?", character, 10007005U);
    Require(quantity && quantity->Next(), "skin quantity unavailable");
    Json marker = nullptr;
    if (!receipt.empty())
    {
        auto row = db::PreparedStmt("SELECT HEX(name) AS n, value, expiry FROM chara_vars WHERE character_id=? AND BINARY name=BINARY ?", character, receipt);
        Require(row != nullptr, "receipt read failed");
        if (row->Next())
        {
            marker = { { "name_hex", row->Get<std::string>("n") }, { "value", row->Get<std::int32_t>("value") }, { "expiry", row->Get<std::uint32_t>("expiry") } };
            Require(!row->Next(), "duplicate exact receipt");
        }
    }
    Json result = { { "raw", raw }, { "inventory_hash", Hash(raw["inventory"].dump() + raw["items"].dump()) }, { "inventory_invariants_hash", Hash(invariants.dump()) }, { "other_vars_hash", Hash(Rows("chara_vars", "character_id = ? AND BINARY name <> BINARY ?", { character, receipt }).dump()) }, { "quantity", quantity->Get<std::uint32_t>("q") }, { "marker", marker } };
    if (fenced)
    {
        Require(db::TransactionCommit(), "fenced read COMMIT failed");
    }
    result["connection"] = Facts(db::GetDatabase()).at("connection");
    result["fenced"]     = fenced;
    return result;
}

void Consume(std::uint32_t character)
{
    auto loaded = LoadCharacterCore(character);
    Require(loaded.Succeeded(), "consumption load failed");
    for (const auto& package : loaded.character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == 10007005U)
            {
                Require(item.quantity == 6U, "consumption expected quantity 6");
                ItemChange operation;
                operation.kind             = ItemChangeKind::UpdateItemQuantity;
                operation.packageId        = package.packageId;
                operation.item             = item;
                operation.item.quantity    = 5U;
                operation.expectedQuantity = 6U;
                Require(bahamut::test::SaveItemChange(character, operation).Succeeded(), "legitimate native consumption failed");
                return;
            }
        }
    }
    throw std::runtime_error("consumption skin missing");
}

class CommitGate final : public db::Database
{
public:
    CommitGate(db::Database& real, std::uint32_t character, std::string receipt, unsigned& draws)
    : real_(real)
    , character_(character)
    , receipt_(std::move(receipt))
    , draws_(draws)
    {
    }

    std::unique_ptr<db::ResultSet> Execute(const std::string& query, const std::vector<db::BoundValue>& params) override
    {
        if (query == "COMMIT" && receiptWrites_ != 0)
        {
            Require(receiptWrites_ == 1 && !fired_, "ambiguous selected grant transaction");
            auto before = Facts(real_);
            Require(before.at("in_transaction") == true, "selected grant has no transaction");
            before["receipt_writes"]                   = receiptWrites_;
            before["application_transaction_sequence"] = sequence_;
            before["draws"]                            = draws_;
            Emit("PRE_COMMIT", before);
            Require(Command().at("command") == "continue" && selectedCase != "pre", "before-COMMIT child unexpectedly resumed");
            auto result = real_.Execute(query, params);
            Require(result && result->Type() == db::ResultSetType::Update && db::LastErrorNumber() == 0, "real grant COMMIT unacknowledged");
            auto after = Facts(real_);
            Require(after.at("in_transaction") == false, "real COMMIT left transaction open");
            after["receipt_writes"]                   = receiptWrites_;
            after["application_transaction_sequence"] = sequence_;
            after["draws"]                            = draws_;
            fired_                                    = true;
            receiptWrites_                            = 0;
            if (selectedCase == "post")
            {
                Emit("POST_COMMIT", after);
                static_cast<void>(Command());
                throw std::runtime_error("after-COMMIT child unexpectedly resumed");
            }
            Emit("COMMIT_ACK_LOST", after);
            db::detail::SetLastErrorNumber(2013U);
            return nullptr;
        }
        auto result = real_.Execute(query, params);
        if (query == "START TRANSACTION" && result)
        {
            ++sequence_;
            receiptWrites_ = 0;
        }
        if (query == "ROLLBACK")
        {
            receiptWrites_ = 0;
        }
        if (result && query == kSaveCharacterVarSql && params.size() == 6)
        {
            const auto* id   = std::get_if<std::uint32_t>(&params[0]);
            const auto* name = std::get_if<std::string>(&params[1]);
            if (id && name && *id == character_ && *name == receipt_)
            {
                Require(std::get<std::int32_t>(params[2]) == 1 && std::get<std::uint32_t>(params[3]) == 0 &&
                            std::get<std::int32_t>(params[4]) == 1 && std::get<std::uint32_t>(params[5]) == 0,
                        "unexpected selected receipt DML");
                ++receiptWrites_;
            }
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_.GetDriverVersion();
    }

private:
    db::Database& real_;
    std::uint32_t character_;
    std::string   receipt_;
    unsigned&     draws_;
    std::uint64_t sequence_      = 0;
    unsigned      receiptWrites_ = 0;
    bool          fired_         = false;
};

struct Publication
{
    ipc::SessionBegin begin;
    ipc::PartySync    party;
};

Publication Publish(const CharacterCore& character)
{
    // Typed World producer; its fixture fake closes before any real Map or
    // grant DB work.
    const ZoneEndpoint endpoint{ "127.0.0.1", 1989 };
    auto               routes = world::BuildRouteTable(std::vector<ServerZoneRecord>{ { 135U, endpoint } });
    Require(routes.Succeeded() && routes.table.has_value(), "typed fixture routes failed");
    world::WorldClientSessionRegistry world(world::WorldAdmissionConfig{ true, true, 1 });
    Publication                       publication;
    auto*                             previous = &db::GetDatabase();
    {
        db::testing::ScopedFakeDatabase fake;
        using db::testing::Row;
        fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::int64_t>(character.id) } });
        fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                              { Row{ std::int64_t{ 135 }, std::int64_t{ 0 }, character.name, std::string() } });
        fake.db.enqueueSelect({ "zone_id" });
        fake.db.enqueueUpdate(1);
        std::vector<std::uint8_t> payload(0x20, 0);
        const std::string         credential = "000000000901";
        std::copy(credential.begin(), credential.end(), payload.begin() + 4);
        auto sessionFrame = protocol::MakeDirectSubPacket(static_cast<std::uint16_t>(protocol::ClientSubPacketType::SessionId), 0, payload);
        Require(sessionFrame.has_value(), "typed fixture session-ID frame failed");
        auto admission = world.ApplySessionId(*sessionFrame, protocol::ConnectionType::Zone, 135U, *routes.table, "192.0.2.90");
        Require(admission.Succeeded() && admission.backendSend.has_value(), "typed World admission failed");
        auto* begin = std::get_if<ipc::SessionBegin>(&admission.backendSend->message);
        Require(begin != nullptr, "typed SessionBegin missing");
        auto decodedBegin = ipc::FromBytesWithHeader<ipc::SessionBegin>(ipc::ToBytesWithHeader(*begin));
        Require(decodedBegin.has_value(), "typed SessionBegin roundtrip failed");
        publication.begin = *decodedBegin;
        auto login        = protocol::MakeGameMessageSubPacket(static_cast<std::uint16_t>(protocol::WorldClientOpcode::Login), character.id, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
        Require(login.has_value(), "typed login packet failed");
        auto replay = world.BuildLoginReplayPlan(character.id, *login);
        Require(replay.Succeeded(), "typed PartySync producer failed");
        unsigned found = 0;
        for (const auto& send : replay.backendSends)
        {
            if (const auto* sync = std::get_if<ipc::PartySync>(&send.message); sync && sync->sessionId == character.id)
            {
                auto decoded = ipc::FromBytesWithHeader<ipc::PartySync>(ipc::ToBytesWithHeader(*sync));
                Require(decoded.has_value() && send.target == endpoint, "typed PartySync roundtrip failed");
                publication.party = *decoded;
                ++found;
            }
        }
        Require(found == 1 && publication.begin.worldRegistrationGeneration != 0 &&
                    publication.party.ownerActorId == character.id && publication.party.memberActorIds == std::vector<std::uint32_t>{ character.id },
                "typed singleton agreement missing");
    }
    Require(db::OverrideDatabase() == nullptr && &db::GetDatabase() == previous, "World fake escaped its fixture scope");
    return publication;
}

std::unique_ptr<MapEngine> Engine(const std::filesystem::path& scripts)
{
    auto descriptor = GetServiceDescriptor(ServiceKind::Map);
    Require(descriptor.has_value(), "Map descriptor unavailable");
    MapConfig config;
    config.descriptor       = *descriptor;
    config.staticActorsPath = ResolveDefaultStaticActorsManifestPath();
    auto engine             = std::make_unique<MapEngine>(std::move(config));
    MapEngineTestAccess::SetScriptsRoot(*engine, scripts);
    Require(engine->Initialize() == 0 && engine->Runtime() && MapEngineTestAccess::LuaHost(*engine), "real Map/Lua init failed");
    return engine;
}

Json Npc(MapRuntime& runtime)
{
    QueryScriptActors query;
    auto              actors = query.GetScriptActors();
    Require(actors.Succeeded(), "actual NPC catalog query failed");
    auto lookup = BuildScriptActorLookup(actors.spawns, runtime.Zones());
    Require(lookup.Succeeded(), "actual NPC lookup failed");
    for (const auto& entry : lookup.lookup.Entries())
    {
        if (entry.spawn.zoneId == 135U && entry.spawn.privateAreaName.empty() && entry.spawn.className != "Monster")
        {
            std::string name = entry.spawn.uniqueId;
            std::replace(name.begin(), name.end(), '-', '_');
            if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos)
            {
                continue;
            }
            auto path = "zones/Upper_La_Noscea/npcs/" + name + ".lua";
            if (!std::filesystem::is_regular_file(std::filesystem::path("scripts") / path))
            {
                continue;
            }
            return { { "actor", entry.actorId }, { "path", path }, { "class", entry.spawn.actorClassId }, { "x", entry.spawn.position.x }, { "y", entry.spawn.position.y }, { "z", entry.spawn.position.z } };
        }
    }
    throw std::runtime_error("supported existing zone-135 NPC missing");
}

CharacterCore Seed()
{
    CharacterCore seed;
    seed.name                      = "Loot Terminal";
    seed.currentZoneId             = 135U;
    seed.tribe                     = 1;
    seed.classLevels.thm           = 17; // retained MakeCharacter seed beneath the ARC override
    seed.parameters.mainSkill      = bahamut::ClassId::Arc;
    seed.parameters.mainSkillLevel = seed.classLevels.arc = 50;
    seed.itemPackages.push_back({ kCharacterItemPackageNormal, { { 9100U, 4070001U, 1U, 1U }, { 9101U, 3920016U, 99U, 1U }, { 0U, 10007005U, 5U, 1U } } });
    seed.activeEquipment.entries = { { 0U, 9100U, 4070001U, 0U }, { 5U, 9101U, 3920016U, 1U } };
    seed.activeEquipment.classId = bahamut::ClassId::Arc;
    return seed;
}

// Hash unrelated values without writing those rows into the receipt. The
// credential table is excluded: this fixture's World publication is scoped
// and fake, and TestChar's absent-before state/exact-character cleanup owns it.
Json Unrelated(std::uint32_t character, const std::vector<std::uint64_t>& items)
{
    static const std::array<const char*, 32> tables = { "chara", "chara_parametersave", "chara_class_levels", "chara_class_exp", "chara_custom_attributes", "chara_appearance", "chara_status_effects", "chara_chocobo", "chara_companion", "chara_timers", "chara_hotbar", "chara_quest_scenario", "chara_quest_completed", "chara_aetherytes", "chara_commands", "chara_quest_guildleve_local", "chara_quest_guildleve_regional", "chara_npc_linkshells", "chara_vars", "chara_jail", "chara_inventory", "chara_inventory_equipment", "chara_achievements", "chara_linkshells", "chara_friend_list", "chara_blacklist", "chara_quest_guildleve_history", "chara_guildleve_allowance", "chara_guildleve_offer", "chara_guildleve_offer_cycle", "chara_faction_credits", "chara_retainers" };
    Json                                     hashes = Json::object();
    for (const auto* table : tables)
    {
        hashes[table] = Hash(Rows(table, std::string(table) == "chara" ? "id <> ?" : "character_id <> ?", { character }).dump());
    }
    std::string                 marks;
    std::vector<db::BoundValue> params;
    for (auto item : items)
    {
        if (!marks.empty())
        {
            marks += ',';
        }
        marks += '?';
        params.emplace_back(item);
    }
    Require(!marks.empty(), "owned inventory ledger empty");
    for (const auto* table : { "item_instances", "item_instance_modifiers", "item_instance_dealing" })
    {
        hashes[table] = Hash(Rows(table, (std::string(table) == "item_instances" ? "id" : "item_instance_id") + std::string(" NOT IN (") + marks + ')', params).dump());
    }
    return hashes;
}

void Steward(const std::filesystem::path& scripts)
{
    auto       engine = Engine(scripts);
    const auto npc    = Npc(*engine->Runtime());
    Emit("STEWARD_READY", { { "npc", npc } });
    // Raw owning pointer deliberately survives exception unwinding. Only the
    // successful explicit cleanup branch destroys this fixture.
    test::TestChar*            fixture = nullptr;
    std::vector<std::uint64_t> ids;
    Json                       unrelated;
    for (;;)
    {
        auto       command = Command();
        const auto action  = command.at("command").get<std::string>();
        if (action == "finish")
        {
            Require(!fixture, "fixture cleanup incomplete");
            Emit("COMPLETE");
            return;
        }
        if (action == "create")
        {
            Require(!fixture, "overlapping owned fixture");
            fixture            = new test::TestChar(test::TestChar::Create(Seed()));
            preservedCharacter = fixture->CharacterId();
            ids                = ItemIds(fixture->CharacterId());
            preservedItems     = ids;
            Require(ids.size() == 3, "seed item ledger mismatch");
            unrelated = Unrelated(fixture->CharacterId(), ids);
            Emit("FIXTURE", { { "character", fixture->CharacterId() }, { "items", ids }, { "npc", npc }, { "initial", Snapshot(fixture->CharacterId(), "", false) }, { "unrelated", unrelated } });
            continue;
        }
        Require(fixture != nullptr && command.at("character") == fixture->CharacterId(), "command escaped owned fixture");
        auto receipt = command.value("receipt", std::string());
        if (action == "consume")
        {
            Consume(fixture->CharacterId());
        }
        if (action == "snapshot" || action == "fence" || action == "consume")
        {
            Require(ItemIds(fixture->CharacterId()) == ids, "unexpected server item allocation");
            Emit("SNAPSHOT", Snapshot(fixture->CharacterId(), receipt, action == "fence"));
        }
        else if (action == "cleanup")
        {
            Require(ItemIds(fixture->CharacterId()) == ids && Unrelated(fixture->CharacterId(), ids) == unrelated, "unrelated values changed before cleanup");
            Require(fixture->Cleanup(), "exact TestChar cleanup failed");
            Require(Unrelated(fixture->CharacterId(), ids) == unrelated && ItemIds(fixture->CharacterId()).empty() &&
                        Rows("chara", "id = ?", { fixture->CharacterId() }).empty() && Rows("chara_vars", "character_id = ?", { fixture->CharacterId() }).empty(),
                    "cleanup preservation failed");
            delete fixture;
            fixture            = nullptr;
            preservedCharacter = 0;
            preservedItems.clear();
            Emit("CLEANED", { { "unrelated", unrelated }, { "items", ids } });
        }
        else
        {
            throw std::runtime_error("unsupported steward command");
        }
    }
}

class SqlTrace final : public db::Database
{
public:
    explicit SqlTrace(db::Database& real)
    : real_(real)
    {
    }

    std::unique_ptr<db::ResultSet> Execute(const std::string& query, const std::vector<db::BoundValue>& params) override
    {
        queries.push_back(query);
        if (query.rfind("INSERT", 0) == 0 || query.rfind("UPDATE", 0) == 0 || query.rfind("DELETE", 0) == 0)
        {
            ++writes;
        }
        auto rows = real_.Execute(query, params);
        if (query == kDeleteCharacterVarsByPrefixSql)
        {
            Require(params.size() == 2 && std::holds_alternative<std::uint32_t>(params[0]) && std::holds_alternative<std::string>(params[1]),
                    "actual prefix-delete parameters differ");
            prefixDeletes.push_back({ { "character", std::get<std::uint32_t>(params[0]) }, { "pattern", std::get<std::string>(params[1]) }, { "returned_update", rows && rows->Type() == db::ResultSetType::Update }, { "rows_affected", rows ? Json(rows->RowsAffected()) : Json(nullptr) } });
        }
        if (query == "COMMIT" && rows)
        {
            ++commitAcknowledgements;
        }
        return rows;
    }

    std::string GetVersion() override
    {
        return real_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_.GetDriverVersion();
    }

    std::vector<std::string> queries;
    unsigned                 writes                 = 0;
    Json                     prefixDeletes          = Json::array();
    unsigned                 commitAcknowledgements = 0;

private:
    db::Database& real_;
};

void LuaSequence(MapEngine& engine, std::uint32_t character, const Json& npc, const std::string& receipt, unsigned& draws, std::size_t expectedPending)
{
    auto& runtime = *engine.Runtime();
    Require(Npc(runtime) == npc, "actual NPC identity changed");
    sol::state_view lua(MapEngineTestAccess::LuaHost(engine)->RawState());
    lua["PARTY_LOOT_ACCEPTANCE_MARKER"] = receipt;
    auto baseline                       = Snapshot(character, receipt, true);
    for (const auto* mode : { "canonical", "mixed", "unicode", "clear_o", "clear_percent", "clear_underscore", "clear_empty" })
    {
        auto* session = runtime.Sessions().GetSession(character);
        Require(session && session->character, "Lua admitted player missing");
        session->character->position.x    = npc.at("x");
        session->character->position.y    = npc.at("y");
        session->character->position.z    = npc.at("z");
        session->zoneInComplete           = true;
        const auto oldCount               = lua["PARTY_LOOT_CALLBACK_COUNT"].get_or(0);
        lua["PARTY_LOOT_ACCEPTANCE_MODE"] = mode;
        auto packet                       = tests::harness::BuildEventStartPacket(character, npc.at("actor").get<std::uint32_t>(), npc.at("actor").get<std::uint32_t>(), 0x410U, 0x510U, 1U, "talkDefault", { 0x0F });
        Require(packet.has_value(), "actual EventStart packet failed");
        auto bytes = protocol::SerializeSubPacket(*packet);
        Require(bytes.has_value(), "actual EventStart serialization failed");
        SqlTrace         trace(db::GetDatabase());
        MapRuntimeResult result;
        {
            db::testing::ScopedDatabaseInstall install(&trace);
            result = runtime.ProcessClientPacketStream(*bytes);
        }
        const Json observed = { { "callback_count", lua["PARTY_LOOT_CALLBACK_COUNT"].get_or(0) }, { "old_count", oldCount }, { "marker_read", lua["PARTY_LOOT_MARKER_READ"].get_or(-1) }, { "executed", result.luaRuntimeStatus.executed }, { "function", result.luaRuntimeStatus.functionName }, { "script", result.luaRuntimeStatus.scriptPath }, { "message", result.luaRuntimeStatus.message }, { "error", static_cast<int>(result.error) } };
        Require(lua["PARTY_LOOT_CALLBACK_COUNT"].get_or(0) == oldCount + 1 && lua["PARTY_LOOT_MARKER_READ"].get_or(-1) == 0,
                ("actual Lua callback was not reached: " + observed.dump()).c_str());
        const bool refused = std::string(mode) == "canonical" || std::string(mode) == "mixed" || std::string(mode) == "unicode" || std::string(mode) == "clear_empty";
        Require(result.Succeeded() != refused, "native Lua action sink resultCode differs");
        const bool set      = std::string(mode) == "canonical" || std::string(mode) == "mixed" || std::string(mode) == "unicode";
        Json       actions  = Json::array();
        unsigned   matching = 0;
        for (const auto& action : result.luaRuntimeStatus.runtimeActions)
        {
            actions.push_back({ { "kind", static_cast<int>(action.kind) }, { "name", action.varName }, { "value", action.varValue } });
            if (action.kind == (set ? MapLuaRuntimeActionKind::PlayerSetVar : MapLuaRuntimeActionKind::PlayerClearVarsWithPrefix))
            {
                ++matching;
            }
        }
        if (refused)
        {
            Require(matching == 1 && result.luaRuntimeStatus.executed && result.luaRuntimeStatus.functionName == "onEventStarted" &&
                        result.luaRuntimeStatus.error == MapLuaRuntimeError::ActionFailed && trace.writes == 0,
                    "Lua action was captured without expected native refusal");
        }
        else
        {
            // Successful normal NPC dispatch does not retain hook actions.
            // Observe the actual delegated native sink and its COMMIT instead.
            const std::string prefix         = std::string(mode) == "clear_o" ? "o" : std::string(mode) == "clear_percent" ? "%"
                                                                                                                           : "_";
            const Json        expectedDelete = { { "character", character }, { "pattern", prefix + "%" }, { "returned_update", true }, { "rows_affected", 0 } };
            Require(trace.prefixDeletes == Json::array({ expectedDelete }) && trace.writes == 1 && trace.commitAcknowledgements == 1 &&
                        std::count(trace.queries.begin(), trace.queries.end(), "START TRANSACTION") == 1 &&
                        std::count(trace.queries.begin(), trace.queries.end(), "COMMIT") == 1 &&
                        std::count(trace.queries.begin(), trace.queries.end(), "ROLLBACK") == 0,
                    "actual guarded prefix-delete sink did not commit unchanged");
        }
        auto after = Snapshot(character, receipt, true);
        Require(after.at("raw") == baseline.at("raw") && runtime.PendingNormalLootCount() == expectedPending, "Lua alias/clear changed saved bytes or settled transaction");
        Emit("LUA_STEP", { { "mode", mode }, { "callback_count", oldCount + 1 }, { "marker_read", 0 }, { "native_success", result.Succeeded() }, { "lua_script", result.luaRuntimeStatus.scriptPath }, { "lua_error", result.luaRuntimeStatus.message }, { "actions", actions }, { "actual_sql", trace.queries }, { "actual_prefix_deletes", trace.prefixDeletes }, { "commit_acknowledgements", trace.commitAcknowledgements }, { "dml_count", trace.writes }, { "snapshot", after }, { "pending", expectedPending }, { "draws", draws } });
    }
}

void GrantOrRestart(const std::filesystem::path& scripts, std::uint32_t character)
{
    auto loaded = LoadCharacterCore(character);
    Require(loaded.Succeeded(), "owned character load failed");
    auto  publication = Publish(*loaded.character);
    auto  engine      = Engine(scripts);
    auto& runtime     = *engine->Runtime();
    Require(runtime.ProcessSessionBegin(publication.begin).Succeeded() && runtime.Social().ProcessPartySync(publication.party).Succeeded(), "real native typed admission failed");
    unsigned draws = 0;
    runtime.SetNormalLootDraw([&]
                              {
                                  ++draws;
                                  return 0.0;
                              });
    auto setup = Command();
    Require(setup.at("command") == "setup", "setup command missing");
    auto npc = setup.at("npc");
    if (role == "restart")
    {
        auto receipt = setup.at("receipt").get<std::string>();
        auto before  = Snapshot(character, receipt, true);
        Require(before.at("quantity") == (selectedCase == "pre" ? 5 : 6) && runtime.PendingNormalLootCount() == 0, "fresh admission restored an old transaction or wrong inventory");
        if (selectedCase == "post")
        {
            Consume(character);
            LuaSequence(*engine, character, npc, receipt, draws, 0);
        }
        runtime.RetryNormalLoot();
        runtime.TickMobs(1000U);
        Require(draws == 0 && runtime.PendingNormalLootCount() == 0, "restart rerolled/restored old outcome");
        auto after = Snapshot(character, receipt, true);
        Require(after.at("quantity") == 5 && after.at("marker") == before.at("marker"), "restart changed orphan receipt");
        Emit("RESTART_RESULT", { { "admitted", before }, { "final", after }, { "draws", draws }, { "pending", 0 }, { "restored_transaction", false } });
        return;
    }
    QueryItems catalog;
    auto       items = catalog.GetItems();
    Require(items.Succeeded(), "actual item catalog unavailable");
    auto skin = std::find_if(items.entries.begin(), items.entries.end(), [](const auto& item)
                             {
                                 return item.itemId == 10007005U;
                             });
    Require(skin != items.entries.end() && skin->maxStack == 99U && !skin->isRare && !skin->isExclusive,
            "frozen skin item policy changed");
    std::vector<std::uint32_t> selected;
    for (auto id : runtime.Mobs().MobIds())
    {
        if (auto* mob = runtime.Mobs().Get(id); mob && mob->zoneId == 135U && mob->classId == 2103103U && mob->loot)
        {
            Require(mob->loot->drops.size() == 1 && mob->loot->drops[0].itemId == 10007005U && mob->loot->drops[0].quantity == 1U && mob->loot->drops[0].chancePercent == 5.0, "frozen mapped loot calibration changed");
            selected.push_back(id);
        }
    }
    Require(selected.size() == 10, "frozen ten-Gigantoad population changed");
    auto  actor                                    = selected.front();
    auto* mob                                      = runtime.Mobs().Get(actor);
    runtime.Mobs().GetOrCreate(actor).noExperience = true;
    auto receipt                                   = runtime.NormalLootReceiptName(actor, mob->registrationGeneration);
    Require(receipt.size() == 61, "native receipt identity malformed");
    Emit("TARGET", { { "character", character }, { "actor", actor }, { "generation", mob->registrationGeneration }, { "receipt", receipt } });
    Require(Command().at("command") == "run", "run command missing");
    auto* session = runtime.Sessions().GetSession(character);
    Require(session && session->character, "real admitted player missing");
    session->zoneInComplete           = true;
    session->character->position      = mob->position;
    session->character->actorState    = protocol::map::kSetActorStateActive;
    session->character->parameters.hp = session->character->parameters.hpMax = 10000U;
    session->isAutoAttackEnabled                                             = true;
    session->attackTarget                                                    = actor;
    auto&      real                                                          = db::GetDatabase();
    CommitGate gate(real, character, receipt, draws);
    {
        db::testing::ScopedDatabaseInstall install(&gate);
        for (std::uint64_t tick = 4000U; tick <= 1600000U && mob->hp > 0; tick += 4000U)
        {
            Require(runtime.TickBattleCommandsAt(character, tick).Succeeded(), "real Lua auto-attack death failed");
        }
    }
    Require(mob->hp == 0 && draws == 1 && runtime.PendingNormalLootCount() == 1 && session->normalLootInventoryUnknown,
            "real COMMIT ACK loss did not retain one captured transaction");
    session->isAutoAttackEnabled = false;
    Emit("UNRESOLVED", { { "draws", draws }, { "pending", 1 } });
    Require(Command().at("command") == "lua", "combined sequence command missing");
    Require(Snapshot(character, receipt, true).at("quantity") == 5, "legitimate consumption not saved");
    LuaSequence(*engine, character, npc, receipt, draws, 1);
    runtime.RetryNormalLoot();
    Require(draws == 1 && runtime.PendingNormalLootCount() == 0 && !session->normalLootInventoryUnknown, "same retained retry did not settle once");
    std::uint32_t ramQuantity = 0;
    for (const auto& package : session->character->itemPackages)
    {
        for (const auto& item : package.items)
        {
            if (item.itemId == 10007005U)
            {
                ramQuantity += item.quantity;
            }
        }
    }
    Require(ramQuantity == 5, "retained retry replayed original grant image");
    auto final = Snapshot(character, receipt, true);
    Require(final.at("quantity") == 5 && final.at("marker").is_null(), "terminal cleanup/current saved state failed");
    runtime.RetryNormalLoot();
    Require(draws == 1 && Snapshot(character, receipt, true).at("raw") == final.at("raw"), "second retry reissued/recreated marker");
    Emit("COMBINED_RESULT", { { "draws", draws }, { "pending", 0 }, { "ram_quantity", ramQuantity }, { "final", final } });
}

} // namespace

int main(int argc, char** argv)
{
    try
    {
        Require(argc == 6, "arguments: role case token scripts-root character-id");
        role         = argv[1];
        selectedCase = argv[2];
        token        = argv[3];
        Require(role == "steward" || role == "grant" || role == "restart", "unsupported owned role");
        Require(selectedCase == "all" || selectedCase == "pre" || selectedCase == "post" || selectedCase == "lua", "unsupported case");
        settings::Init(".");
        auto facts                 = Facts(db::GetDatabase());
        connectionId               = facts.at("connection");
        facts["schema"]            = db::GetConnectionSettings().database;
        facts["target"]            = db::FormatConnectionLogTarget();
        facts["connector_version"] = db::GetDatabase().GetDriverVersion();
        facts["server_version"]    = db::GetDatabase().GetVersion();
        Emit("CONNECTED", facts);
        if (role == "steward")
        {
            Steward(argv[4]);
        }
        else
        {
            GrantOrRestart(argv[4], static_cast<std::uint32_t>(std::stoul(argv[5])));
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        Emit("HELD", { { "reason", error.what() }, { "preserved_character", preservedCharacter }, { "preserved_item_ids", preservedItems }, { "runtime_acceptance", false } });
        // In particular, do not destroy a steward-owned TestChar after a failed
        // assertion or pipe EOF: leave exact ledger rows for explicit root cleanup.
        std::_Exit(2);
    }
}
