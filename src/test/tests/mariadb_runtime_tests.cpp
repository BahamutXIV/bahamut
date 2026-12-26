#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <httplib.h>

#include "actor/script/script_actor_init_params.h"
#include "auth/auth_engine.h"
#include "auth/auth_login_settings.h"
#include "auth/clock.h"
#include "auth/service_init.h"
#include "character/chara_make_handler.h"
#include "character/character_creator_utils.h"
#include "common/crypto/argon2_hasher.h"
#include "common/db/fake_database.h"
#include "data/enums/item.h"
#include "data/lobby_data.h"
#include "db/database.h"
#include "guildleve_journal.h"
#include "harness/require.h"
#include "harness/test_application.h"
#include "harness/test_char.h"
#include "inventory/armoire.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_persistence.h"
#include "lua/items.h"
#include "lua/map_lua_item_data.h"
#include "mob/ambient_mobs.h"
#include "mob/mob_parts.h"
#include "quest_journal.h"
#include "service/database_bootstrap.h"
#include "service/service_descriptor.h"
#include "session/session_auth.h"
#include "session_lifecycle.h"
#include "settings.h"
#include "social/linkshell_rank.h"
#include "tests/map/item_change_saves.h"
#include "zone/server_zone.h"
#include "zone/zone_definitions.h"
#include "zone/zone_private_areas.h"

#include "../../map/service_init.h"
#include "../../world/service_init.h"

namespace
{

class ScopedDatabaseCleanup
{
public:
    explicit ScopedDatabaseCleanup(std::function<void()> cleanup)
    : cleanup_(std::move(cleanup))
    {
    }

    ~ScopedDatabaseCleanup() noexcept
    {
        try
        {
            if (cleanup_)
            {
                cleanup_();
            }
        }
        catch (...)
        {
            // Cleanup must not replace the assertion that is already unwinding.
        }
    }

    void Release()
    {
        cleanup_ = {};
    }

private:
    std::function<void()> cleanup_;
};

std::optional<bahamut::ZoneEndpoint> GetDefaultMapEndpoint()
{
    std::optional<bahamut::ServiceDescriptor> descriptor =
        bahamut::GetServiceDescriptor(bahamut::ServiceKind::Map);
    if (!descriptor.has_value())
    {
        return std::nullopt;
    }

    return bahamut::ZoneEndpoint{
        std::string(descriptor->defaultEndpoint.address),
        descriptor->defaultEndpoint.port
    };
}

inline constexpr char          kSeedCharacterName[]               = "BahamutDatabaseSeed";
inline constexpr char          kSeedLobbyCharacterName[]          = "BahamutLobbySeed";
inline constexpr char          kSeedLobbyReservedName[]           = "BahamutReserved";
inline constexpr char          kSeedLobbySessionId[]              = "bahamut-database-session-seed";
inline constexpr char          kSeedLobbyUserName[]               = "bahamut_database_user";
inline constexpr char          kSeedMakeCharacterName[]           = "BahamutMakeSeed";
inline constexpr std::uint32_t kSeedZoneId                        = 999001;
inline constexpr std::uint32_t kSeedLobbyUserId                   = 999901;
inline constexpr std::uint32_t kSeedLobbyServerId                 = 65001;
inline constexpr std::uint32_t kSeedLobbyCharacterId              = 999903;
inline constexpr std::uint32_t kSeedMakeCharacterUserId           = 999902;
inline constexpr std::uint32_t kSeedMakeCharacterServerId         = 65002;
inline constexpr std::uint32_t kSeedMakeCharacterId               = 999904;
inline constexpr char          kSeedAuthUsername[]                = "bahamut_database_auth_user";
inline constexpr char          kSeedAuthPassword[]                = "hunter2hunter_database";
inline constexpr char          kSeedAuthClientIp[]                = "127.0.0.1";
inline constexpr char          kSeedReserveUniqueName[]           = "BahamutUniqueSeed";
inline constexpr std::uint32_t kSeedReserveUniqueServerId         = 65003;
inline constexpr std::uint32_t kSeedReserveUniqueOwnerUserId      = 999906;
inline constexpr std::uint32_t kSeedReserveUniqueOwnerCharacterId = 999907;
inline constexpr std::uint32_t kSeedReserveUniqueRivalUserId      = 999908;
inline constexpr char          kSeedDeleteUserName[]              = "bahamut_delete_user";
inline constexpr char          kSeedDeleteCharacterName[]         = "BahamutDeleteSeed";
inline constexpr char          kSeedDeleteOtherName[]             = "BahamutDeleteOther";
inline constexpr char          kSeedDeleteLinkshellName[]         = "BahamutDeleteShell";
inline constexpr std::uint32_t kSeedDeleteUserId                  = 999909;
inline constexpr std::uint32_t kSeedDeleteServerId                = 65004;
inline constexpr std::uint32_t kSeedDeleteCharacterId             = 999910;
inline constexpr std::uint32_t kSeedDeleteOtherCharacterId        = 999911;

constexpr unsigned int kDuplicateKeyErrorNumber = 1062;

struct SeededCharacterFixture
{
    std::uint32_t characterId        = 0;
    std::uint64_t normalServerItemId = 0;
    std::uint64_t keyServerItemId    = 0;
    std::uint64_t bazaarServerItemId = 0;
};

template <typename... Args>
void ExecuteQuery(const std::string& sql, std::string_view failureMessage, Args&&... args)
{
    std::unique_ptr<bahamut::db::ResultSet> result = bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...);
    BAHAMUT_REQUIRE(result != nullptr, failureMessage);
}

std::optional<std::uint64_t> QueryLastInsertId()
{
    std::unique_ptr<bahamut::db::ResultSet> rset = bahamut::db::PreparedStmt("SELECT LAST_INSERT_ID()");
    BAHAMUT_REQUIRE(rset != nullptr, "database fixture last-insert-id query should succeed");
    BAHAMUT_REQUIRE((rset != nullptr && rset->Next()), "database fixture should return last insert id");

    return rset->Get<std::uint64_t>(0);
}

std::optional<std::uint32_t> ReadOptionalUInt32(const bahamut::db::ResultSet& rset, const std::string& key)
{
    if (rset.IsNull(key))
    {
        return std::nullopt;
    }

    return rset.Get<std::uint32_t>(key);
}

template <typename... Args>
std::optional<std::uint64_t> QueryUInt64Scalar(
    const std::string& sql,
    std::string_view   missingMessage,
    Args&&... args)
{
    std::unique_ptr<bahamut::db::ResultSet> rset = bahamut::db::PreparedStmt(sql, std::forward<Args>(args)...);
    BAHAMUT_REQUIRE(rset != nullptr, missingMessage);
    BAHAMUT_REQUIRE((rset != nullptr && rset->Next()), missingMessage);

    return rset->Get<std::uint64_t>(0);
}

template <typename... Args>
std::optional<std::uint32_t> QueryUInt32Scalar(
    const std::string& sql,
    std::string_view   missingMessage,
    Args&&... args)
{
    std::optional<std::uint64_t> value = QueryUInt64Scalar(sql, missingMessage, std::forward<Args>(args)...);
    if (!value.has_value() || *value > std::numeric_limits<std::uint32_t>::max())
    {
        return std::nullopt;
    }

    return static_cast<std::uint32_t>(*value);
}

std::vector<std::uint64_t> QueryCharacterServerItems(std::uint32_t characterId, bool& succeeded)
{
    succeeded                                    = false;
    std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
        "SELECT item_instance_id FROM chara_inventory WHERE character_id = ?", characterId);
    BAHAMUT_REQUIRE(rows != nullptr, "database fixture character server item query should succeed");

    std::vector<std::uint64_t> serverItemIds;
    while (rows->Next())
    {
        BAHAMUT_REQUIRE(!rows->IsNull("item_instance_id"), "database fixture server item id should be numeric");

        serverItemIds.push_back(rows->Get<std::uint64_t>("item_instance_id"));
    }

    succeeded = true;
    return serverItemIds;
}

bool CleanupServerItem(std::uint64_t serverItemId)
{
    return (bahamut::db::PreparedStmt("DELETE FROM item_instance_dealing WHERE item_instance_id = ?", serverItemId) != nullptr) &&
           (bahamut::db::PreparedStmt("DELETE FROM item_instance_modifiers WHERE item_instance_id = ?", serverItemId) != nullptr) &&
           (bahamut::db::PreparedStmt("DELETE FROM item_instances WHERE id = ?", serverItemId) != nullptr);
}

bool CleanupCharacterRows(std::uint32_t characterId, const std::vector<std::uint64_t>& serverItemIds)
{
    bool succeeded = true;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_faction_credits WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_guildleve_offer WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_guildleve_offer_cycle WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_guildleve_allowance WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_inventory_equipment WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_inventory WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_npc_linkshells WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_linkshells WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_regional WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_history WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_local_crafts WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_local_appraisals WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_local_terminals WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_guildleve_local WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_scenario WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_quest_completed WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_vars WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_hotbar WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_timers WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_chocobo WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_status_effects WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_appearance WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_class_exp WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_class_levels WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_parametersave WHERE character_id = ?", characterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara WHERE id = ?", characterId) != nullptr) &&
                     succeeded;

    for (std::uint64_t serverItemId : serverItemIds)
    {
        succeeded = CleanupServerItem(serverItemId) && succeeded;
    }

    return succeeded;
}

bool CleanupCharacterFixture(std::uint32_t characterId)
{
    bool                       itemQuerySucceeded = false;
    std::vector<std::uint64_t> serverItemIds      = QueryCharacterServerItems(characterId, itemQuerySucceeded);
    if (!itemQuerySucceeded)
    {
        return false;
    }

    return CleanupCharacterRows(characterId, serverItemIds);
}

void CleanupCharacterAfterFailure(std::uint32_t characterId)
{
    std::vector<std::uint64_t> serverItemIds;
    auto                       rows = bahamut::db::PreparedStmt("SELECT item_instance_id FROM chara_inventory WHERE character_id = ?", characterId);
    if (rows)
    {
        while (rows->Next())
        {
            if (!rows->IsNull("item_instance_id"))
            {
                serverItemIds.push_back(rows->Get<std::uint64_t>("item_instance_id"));
            }
        }
    }
    (void)CleanupCharacterRows(characterId, serverItemIds);
}

void CleanupNamedCharactersAfterFailure(std::string_view name)
{
    auto rows = bahamut::db::PreparedStmt("SELECT id FROM chara WHERE name = ?", std::string(name));
    if (rows)
    {
        std::vector<std::uint32_t> ids;
        while (rows->Next())
        {
            if (!rows->IsNull("id"))
            {
                ids.push_back(rows->Get<std::uint32_t>("id"));
            }
        }
        for (std::uint32_t id : ids)
        {
            CleanupCharacterAfterFailure(id);
        }
    }
}

bool CleanupNamedFixtureRows()
{
    std::unique_ptr<bahamut::db::ResultSet> rows =
        bahamut::db::PreparedStmt("SELECT id FROM chara WHERE name = ?", std::string(kSeedCharacterName));
    BAHAMUT_REQUIRE(rows != nullptr, "database fixture named-row query should succeed");

    bool succeeded = true;
    while (rows->Next())
    {
        std::optional<std::uint32_t> characterId = ReadOptionalUInt32(*rows, "id");
        BAHAMUT_REQUIRE(characterId.has_value(), "database fixture character id should be numeric");

        succeeded = CleanupCharacterFixture(*characterId) && succeeded;
    }

    return succeeded;
}

bool CleanupServerZoneFixture()
{
    return (bahamut::db::PreparedStmt("DELETE FROM zones WHERE id = ?", kSeedZoneId) != nullptr);
}

bool CleanupLobbyFixture()
{
    bool succeeded = true;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM accounts_sessions WHERE id = ? OR account_id = ?", std::string(kSeedLobbySessionId), kSeedLobbyUserId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM reserved_names WHERE account_id = ? OR name = ?", kSeedLobbyUserId, std::string(kSeedLobbyReservedName)) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_hotbar WHERE character_id = ?", kSeedLobbyCharacterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_appearance WHERE character_id = ?", kSeedLobbyCharacterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_class_exp WHERE character_id = ?", kSeedLobbyCharacterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_class_levels WHERE character_id = ?", kSeedLobbyCharacterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara_parametersave WHERE character_id = ?", kSeedLobbyCharacterId) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM chara WHERE id = ? OR account_id = ? OR name = ?", kSeedLobbyCharacterId, kSeedLobbyUserId, std::string(kSeedLobbyCharacterName)) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM servers WHERE id = ? OR name = ?", kSeedLobbyServerId, std::string("BahamutDatabaseWorld")) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM accounts WHERE id = ? OR username = ?", kSeedLobbyUserId, std::string(kSeedLobbyUserName)) != nullptr) &&
                     succeeded;

    return succeeded;
}

bool CleanupAuthFixture()
{
    bool succeeded = true;
    succeeded      = (bahamut::db::PreparedStmt("DELETE accounts_sessions FROM accounts_sessions "
                                                "INNER JOIN accounts ON accounts_sessions.account_id = accounts.id "
                                                "WHERE accounts.username = ?",
                                                std::string(kSeedAuthUsername)) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE account_ip_record FROM account_ip_record "
                                                "INNER JOIN accounts ON account_ip_record.account_id = accounts.id "
                                                "WHERE accounts.username = ?",
                                                std::string(kSeedAuthUsername)) != nullptr) &&
                     succeeded;
    succeeded      = (bahamut::db::PreparedStmt("DELETE FROM accounts WHERE username = ?", std::string(kSeedAuthUsername)) != nullptr) &&
                     succeeded;

    return succeeded;
}

bool CleanupMakeCharacterFixture()
{
    bool succeeded = CleanupCharacterFixture(kSeedMakeCharacterId);

    std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
        "SELECT id FROM chara WHERE id = ? OR name = ?",
        kSeedMakeCharacterId,
        std::string(kSeedMakeCharacterName));
    BAHAMUT_REQUIRE(rows != nullptr, "database make-character fixture query should succeed");

    while (rows->Next())
    {
        std::optional<std::uint32_t> characterId = ReadOptionalUInt32(*rows, "id");
        BAHAMUT_REQUIRE(characterId.has_value(), "database make-character fixture id should be numeric");

        succeeded = CleanupCharacterFixture(*characterId) && succeeded;
    }

    return succeeded;
}

bool CleanupReserveUniquenessFixture()
{
    return (bahamut::db::PreparedStmt("DELETE FROM chara "
                                      "WHERE (name = ? AND server_id = ?) OR id = ? OR account_id = ? OR account_id = ?",
                                      std::string(kSeedReserveUniqueName),
                                      kSeedReserveUniqueServerId,
                                      kSeedReserveUniqueOwnerCharacterId,
                                      kSeedReserveUniqueOwnerUserId,
                                      kSeedReserveUniqueRivalUserId) != nullptr);
}

std::optional<bahamut::protocol::lobby::CharaInfo> MakeDatabaseCreateCharaInfo()
{
    bahamut::protocol::lobby::CharaInfo charaInfo;
    charaInfo.tribe                           = 12;
    charaInfo.initialTown                     = 2;
    charaInfo.currentClass                    = 23;
    charaInfo.guardian                        = 15;
    charaInfo.birthMonth                      = 6;
    charaInfo.birthDay                        = 21;
    charaInfo.appearance.size                 = 80;
    charaInfo.appearance.voice                = 14;
    charaInfo.appearance.skinColor            = 0x0678;
    charaInfo.appearance.hairStyle            = 0x1234;
    charaInfo.appearance.hairColor            = 0x0456;
    charaInfo.appearance.hairHighlightColor   = 5;
    charaInfo.appearance.hairVariation        = 6;
    charaInfo.appearance.eyeColor             = 0x09AB;
    charaInfo.appearance.faceType             = 7;
    charaInfo.appearance.faceEyebrows         = 10;
    charaInfo.appearance.faceEyeShape         = 11;
    charaInfo.appearance.faceIrisSize         = 1;
    charaInfo.appearance.faceNose             = 12;
    charaInfo.appearance.faceMouth            = 2;
    charaInfo.appearance.faceFeatures         = 13;
    charaInfo.appearance.ears                 = 3;
    charaInfo.appearance.characteristics      = 8;
    charaInfo.appearance.characteristicsColor = 9;

    return bahamut::lobby::ApplyInitialCharacterCreateState(charaInfo);
}

void SeedMakeCharacterReservation()
{
    {
        const auto checkedValue1 = CleanupMakeCharacterFixture();
        REQUIRE(checkedValue1);
    }
    ExecuteQuery(
        "INSERT INTO chara (id, account_id, slot, server_id, name, state) "
        "VALUES (?, ?, 13, ?, ?, 0)",
        "database make-character fixture should insert reserved character row",
        kSeedMakeCharacterId,
        kSeedMakeCharacterUserId,
        kSeedMakeCharacterServerId,
        std::string(kSeedMakeCharacterName));
}

void SeedLobbyFixture()
{
    REQUIRE(CleanupLobbyFixture());

    ExecuteQuery(
        "INSERT INTO accounts (id, username, password_hash) "
        "VALUES (?, ?, "
        "'$argon2id$v=19$m=65536,t=3,p=1$AAAAAAAAAAAAAAAAAAAAAA"
        "$AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA')",
        "database lobby fixture should insert account row",
        kSeedLobbyUserId,
        std::string(kSeedLobbyUserName));
    ExecuteQuery(
        "INSERT INTO servers "
        "(id, name, address, port, list_position, character_count, max_characters, is_active) "
        "VALUES (?, 'BahamutDatabaseWorld', '127.0.0.1', 55001, 32000, 3, 5000, 1)",
        "database lobby fixture should insert server row",
        kSeedLobbyServerId);
    ExecuteQuery(
        "INSERT INTO chara "
        "(id, account_id, slot, server_id, name, state, is_legacy, rename_required, current_zone_id, "
        "guardian, birth_day, birth_month, initial_town, tribe) "
        "VALUES (?, ?, 14, ?, ?, 2, 1, 0, 23001, 4, 8, 5, 2, 11)",
        "database lobby fixture should insert character row",
        kSeedLobbyCharacterId,
        kSeedLobbyUserId,
        kSeedLobbyServerId,
        std::string(kSeedLobbyCharacterName));
    ExecuteQuery(
        "INSERT INTO chara_parametersave "
        "(character_id, hp, mp, main_skill) "
        "VALUES (?, 321, 123, 22)",
        "database lobby fixture should insert parameter row",
        kSeedLobbyCharacterId);
    ExecuteQuery(
        "INSERT INTO chara_class_levels (character_id, thm) "
        "VALUES (?, 17)",
        "database lobby fixture should insert class level row",
        kSeedLobbyCharacterId);
    ExecuteQuery(
        "INSERT INTO reserved_names (account_id, name) VALUES (?, ?)",
        "database lobby fixture should insert reserved name row",
        kSeedLobbyUserId,
        std::string(kSeedLobbyReservedName));
    ExecuteQuery(
        "INSERT INTO accounts_sessions (id, account_id, expires_at) "
        "VALUES (?, ?, DATE_ADD(NOW(), INTERVAL 1 DAY))",
        "database lobby fixture should insert session row",
        std::string(kSeedLobbySessionId),
        kSeedLobbyUserId);
}

void SeedServerZoneFixture(const bahamut::ZoneEndpoint& endpoint)
{
    REQUIRE(CleanupServerZoneFixture());
    ExecuteQuery(
        "INSERT INTO zones "
        "(id, region_id, zone_name, place_name, server_ip, server_port, class_path, load_nav_mesh) "
        "VALUES (?, 1, 'database_fixture_zone', 'Database Fixture Zone', ?, ?, '/database/fixture', 0)",
        "database fixture should insert server zone row",
        kSeedZoneId,
        endpoint.serverIp,
        endpoint.serverPort);
}

void InitializeDatabaseCase()
{
    std::string settingsError;
    bool        settingsInitialized = false;
    try
    {
        bahamut::settings::Init(".");
        settingsInitialized = true;
    }
    catch (const std::exception& ex)
    {
        settingsError = ex.what();
    }
    BAHAMUT_REQUIRE(settingsInitialized, "settings::Init failed: " + settingsError);
    BAHAMUT_REQUIRE(bahamut::db::ValidateConnectionSettings(), "database connection settings should validate");
}

TEST_CASE("Armoire catalog entries match the provisioned item and equipment metadata", "[core][database][armoire][misc][mariadb-runtime]")
{
    using namespace bahamut::map;
    InitializeDatabaseCase();
    INFO("compiled Armoire relation against provisioned item, equipment and recipe metadata");
    const auto items = QueryItems{}.GetItems();
    REQUIRE(items.Succeeded());
    const std::set<std::uint32_t>                                expectedEggCapIds{ 8012801, 8012802, 8012803, 8012804, 8012805 };
    const std::array<unsigned, 4>                                expectedGroupCounts{ 35, 65, 26, 4 };
    const std::map<std::uint32_t, std::pair<unsigned, unsigned>> expectedGoldenMappings{
        { 8013501, { 1, 0 } },
        { 8013635, { 3, 125 } },
        { 8010225, { 4, 150 } },
        { 8012101, { 4, 151 } },
        { 8070512, { 4, 152 } },
        { 8080512, { 4, 153 } }
    };
    std::set<std::uint32_t>                                nonExclusiveIds;
    std::set<std::uint32_t>                                uniqueIds;
    std::set<unsigned>                                     uniqueBits;
    std::array<unsigned, 4>                                groupCounts{};
    std::map<std::uint32_t, std::pair<unsigned, unsigned>> actualGoldenMappings;
    std::size_t                                            entryCount = 0;
    for (const auto& entry : kArmoireCatalog)
    {
        const auto catalogId = entry.catalogId;
        INFO(catalogId);
        ++entryCount;
        uniqueIds.insert(catalogId);
        uniqueBits.insert(entry.storageBit);
        REQUIRE(entry.category >= 1);
        REQUIRE(entry.category <= 4);
        ++groupCounts[entry.category - 1];
        REQUIRE((entry.storageBit <= 125 || (entry.storageBit >= 150 && entry.storageBit <= 153)));
        if (expectedGoldenMappings.contains(catalogId))
        {
            actualGoldenMappings.emplace(catalogId, std::pair<unsigned, unsigned>{ entry.category, entry.storageBit });
        }
        const auto found = std::find_if(items.entries.begin(), items.entries.end(), [catalogId](const auto& item)
                                        {
                                            return item.itemId == catalogId;
                                        });
        REQUIRE(found != items.entries.end());
        const auto& item     = *found;
        const bool  isEggCap = expectedEggCapIds.contains(catalogId);
        REQUIRE(item.isRare);
        REQUIRE(item.maxStack == 1);
        REQUIRE(item.isExclusive == !isEggCap);
        if (!item.isExclusive)
        {
            nonExclusiveIds.insert(catalogId);
        }

        auto metadata = bahamut::db::PreparedStmt(
            "SELECT equipment.materia_bind_permission, "
            "(SELECT COUNT(*) FROM recipe WHERE recipe.crafted_item = item.item_id) AS recipe_output_count "
            "FROM item LEFT JOIN equipment ON equipment.item_id = item.item_id WHERE item.item_id = ?",
            catalogId);
        REQUIRE(metadata != nullptr);
        REQUIRE(metadata->Type() == bahamut::db::ResultSetType::Select);
        REQUIRE(metadata->Next());
        REQUIRE(!metadata->IsNull("materia_bind_permission"));
        const auto recipeOutputCount     = metadata->Get<std::uint64_t>("recipe_output_count");
        const auto materiaBindPermission = metadata->Get<unsigned>("materia_bind_permission");
        REQUIRE(recipeOutputCount == 0);
        REQUIRE(materiaBindPermission == 0);
        REQUIRE(!metadata->Next());
    }
    const auto uniqueIdCount  = uniqueIds.size();
    const auto uniqueBitCount = uniqueBits.size();
    REQUIRE(entryCount == 130);
    REQUIRE(uniqueIdCount == 130);
    REQUIRE(uniqueBitCount == 130);
    REQUIRE(groupCounts == expectedGroupCounts);
    REQUIRE(actualGoldenMappings == expectedGoldenMappings);
    REQUIRE(nonExclusiveIds == expectedEggCapIds);
}

TEST_CASE("Database ambient mob projection retains class paths and init params", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    const auto items = bahamut::map::QueryItems{}.GetItems();
    BAHAMUT_REQUIRE(items.Succeeded(), "item catalog should load for ambient population validation");
    const bahamut::map::data::Population  population = bahamut::map::data::LoadMobPopulation(items.entries);
    const bahamut::map::AmbientMobsResult result =
        bahamut::map::QueryAmbientMobs{ population }.GetAmbientMobRows();
    BAHAMUT_REQUIRE(result.Succeeded(), (result.dbStatus.message.empty() ? "database ambient mob query should succeed" : result.dbStatus.message));

    const auto findRow = [&result](std::uint32_t bnpcId)
    {
        const auto it = std::find_if(
            result.rows.begin(),
            result.rows.end(),
            [bnpcId](const bahamut::map::AmbientMobRow& row)
            {
                return row.bnpcId == bnpcId;
            });
        return it == result.rows.end() ? nullptr : &*it;
    };

    const bahamut::map::AmbientMobRow* chigoe = findRow(128232);
    const bahamut::map::AmbientMobRow* sprite = findRow(128255);
    BAHAMUT_REQUIRE(result.rows.size() == 7170U, "database ambient query should return the selected source population");
    BAHAMUT_REQUIRE((chigoe != nullptr && sprite != nullptr), "database ambient query should return the selected Lower La Noscea rows");

    constexpr std::string_view kChigoeStandard =
        "/Chara/Npc/Monster/Chigoe/ChigoeStandard";
    constexpr std::string_view kSpriteStandard =
        "/Chara/Npc/Monster/Sprite/SpriteStandard";

    BAHAMUT_REQUIRE((chigoe->actorClassId == 2105601 && chigoe->classPath == kChigoeStandard), "selected Chigoe should retain its actor class and path");
    BAHAMUT_REQUIRE((sprite->actorClassId == 2106201 && sprite->classPath == kSpriteStandard), "selected Sprite should retain its actor class and path");
    BAHAMUT_REQUIRE((chigoe->poolOverrides.attack == 40U && sprite->poolOverrides.attack == 40U), "selected battle rows should carry normal effective attack overrides");

    bahamut::map::ZoneDefinition lowerLaNoscea;
    lowerLaNoscea.id       = 128;
    lowerLaNoscea.zoneName = "Lower La Noscea";
    lowerLaNoscea.regionId = 1;
    bahamut::map::ZoneRegistry zoneRegistry;
    BAHAMUT_REQUIRE(zoneRegistry.AddZone(std::move(lowerLaNoscea)) == bahamut::map::ZoneRegistryError::None, "database ambient test should register Lower La Noscea");
    const std::vector<bahamut::map::AmbientMobRow> selectedRows = {
        *chigoe,
        *sprite,
    };
    const std::vector<bahamut::map::AmbientMobSpawn> spawns =
        bahamut::map::BuildAmbientMobSpawns(selectedRows, {}, zoneRegistry);
    const auto findSpawn = [&spawns](std::uint32_t bnpcId)
    {
        const auto it = std::find_if(
            spawns.begin(),
            spawns.end(),
            [bnpcId](const bahamut::map::AmbientMobSpawn& spawn)
            {
                return spawn.bnpcId == bnpcId;
            });
        return it == spawns.end() ? nullptr : &*it;
    };

    const bahamut::map::AmbientMobSpawn* chigoeSpawn = findSpawn(128232);
    const bahamut::map::AmbientMobSpawn* spriteSpawn = findSpawn(128255);
    BAHAMUT_REQUIRE((chigoeSpawn != nullptr && spriteSpawn != nullptr), "database ambient projection should build both selected rows");

    // Hostile mobs announce the parts of their race, body included; both pools
    // detect players, so both carry the active aggro value.
    const auto expectedInitParams = [](
                                        std::string_view classPath,
                                        std::uint32_t    actorClassId,
                                        std::uint32_t    mobRaceId)
    {
        return bahamut::map::BuildScriptActorInitParams(
            classPath,
            actorClassId,
            bahamut::map::BuildBattleNpcInitReturnParams(bahamut::map::PartsForRace(mobRaceId), true));
    };
    BAHAMUT_REQUIRE((chigoeSpawn->spawn.className == "ChigoeStandard" && chigoeSpawn->spawn.classPath == "/chara/npc/monster/chigoe/ChigoeStandard"), "database ambient projection should normalize the selected Chigoe path");
    BAHAMUT_REQUIRE(chigoeSpawn->spawn.encodedInitParams == expectedInitParams("/chara/npc/monster/chigoe/ChigoeStandard", 2105601, chigoeSpawn->mobRaceId), "database ambient projection should encode selected Chigoe init params");
    BAHAMUT_REQUIRE((spriteSpawn->spawn.className == "SpriteStandard" && spriteSpawn->spawn.classPath == "/chara/npc/monster/sprite/SpriteStandard"), "database ambient projection should normalize the selected Sprite path");
    BAHAMUT_REQUIRE(spriteSpawn->spawn.encodedInitParams == expectedInitParams("/chara/npc/monster/sprite/SpriteStandard", 2106201, spriteSpawn->mobRaceId), "database ambient projection should encode selected Sprite init params");
    BAHAMUT_REQUIRE((chigoeSpawn->level == 4U && chigoeSpawn->maxLevel == 5U && spriteSpawn->level == 8U && spriteSpawn->maxLevel == 9U), "database ambient projection should retain selected level ranges");
}

void InsertClassProgressRows(std::uint32_t characterId)
{
    ExecuteQuery(
        "INSERT INTO chara_class_levels "
        "(character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh) "
        "VALUES (?, 1, 2, 3, 4, 5, 44, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18)",
        "database fixture should insert class levels",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_class_exp "
        "(character_id, pug, gla, mrd, arc, lnc, thm, cnj, crp, bsm, arm, gsm, ltw, wvr, alc, cul, min, btn, fsh) "
        "VALUES (?, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117)",
        "database fixture should insert class experience",
        characterId);
}

void InsertAppearanceRow(std::uint32_t characterId)
{
    ExecuteQuery(
        "INSERT INTO chara_appearance "
        "(character_id, base_id, size, voice, skin_color, hair_style, hair_color, hair_highlight_color, "
        "hair_variation, eye_color, face_type, face_eyebrows, face_eye_shape, face_iris_size, face_nose, "
        "face_mouth, face_features, ears, characteristics, characteristics_color, main_hand, off_hand, "
        "head, body, hands, legs, feet, waist, neck, left_finger, right_finger, left_ear, right_ear) "
        "VALUES (?, 4294967295, 2, 3, 4, 9, 5, 7, 8, 6, 3, 6, 5, 1, 4, 2, 3, 1, 1, 2, "
        "1000, 1001, 1002, 1003, 1005, 1004, 1006, 1007, 1008, 1009, 1010, 1011, 1012)",
        "database fixture should insert appearance row",
        characterId);
}

void InsertSideTableRows(std::uint32_t characterId)
{
    ExecuteQuery(
        "INSERT INTO chara_status_effects "
        "(character_id, status_id, magnitude, duration, tick, tier, extra) "
        "VALUES (?, 223129, 4294967296, 30000, 2500, 2, 1099511627776)",
        "database fixture should insert status effect row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_chocobo "
        "(character_id, has_chocobo, has_goobbue, chocobo_appearance, chocobo_name) "
        "VALUES (?, 1, 0, 7, 'Boko')",
        "database fixture should insert chocobo row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_timers "
        "(character_id, thousand_maws, dzemael_darkhold, bowl_of_embers_hard, bowl_of_embers, "
        "thornmarch, aurum_vale, cutters_cry, battle_aleport, battle_hyrstmill, "
        "battle_golden_bazaar, howling_eye_hard, howling_eye, castrum_novum, "
        "bowl_of_embers_extreme, rivenroad, rivenroad_hard, behests, company_behests, "
        "return_timer, skirmish) "
        "VALUES (?, 1000, 1001, 1002, 1003, 1004, 1005, 1006, 1007, 1008, 1009, "
        "1010, 1011, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1019)",
        "database fixture should insert timer row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_hotbar (character_id, class_id, hotbar_slot, command_id, recast_time) "
        "VALUES (?, 22, 3, 400, 1200)",
        "database fixture should insert hotbar row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_quest_scenario "
        "(character_id, slot, quest_id, current_phase, quest_data, quest_flags) "
        "VALUES (?, 2, 90001, 4, '{\"phase\":1}', 77)",
        "database fixture should insert scenario quest row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_quest_completed (character_id, quest_id) VALUES (?, 90005)",
        "database fixture should insert completed quest row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_vars (character_id, name, value, expiry) "
        "VALUES (?, 'bahamut.test.counter', 42, 0)",
        "database fixture should insert character var row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_quest_guildleve_local "
        "(character_id, slot, quest_id, quest_data, abandoned, completed) "
        "VALUES (?, 1, 91001, ?, 1, 0)",
        "database fixture should insert local guildleve row",
        characterId,
        std::string("{}"));
    ExecuteQuery(
        "INSERT INTO chara_quest_guildleve_regional "
        "(character_id, slot, guildleve_id, abandoned, completed, attempt_state) "
        "VALUES (?, 3, 120, 0, 1, 1)",
        "database fixture should insert regional guildleve row",
        characterId);
    ExecuteQuery(
        "INSERT INTO chara_npc_linkshells "
        "(character_id, npc_linkshell_id, is_calling, is_extra) VALUES (?, 42, 1, 0)",
        "database fixture should insert npc linkshell row",
        characterId);
}

std::optional<std::uint64_t> InsertServerItem(std::uint32_t itemId, std::uint32_t quantity, std::uint8_t quality)
{
    ExecuteQuery(
        "INSERT INTO item_instances (item_id, quantity, quality) VALUES (?, ?, ?)",
        "database fixture should insert server item",
        itemId,
        quantity,
        quality);

    std::optional<std::uint64_t> serverItemId = QueryLastInsertId();
    BAHAMUT_REQUIRE(serverItemId.has_value(), "database fixture server item id should be available");

    return serverItemId;
}

void InsertNormalItemState(std::uint32_t characterId, std::uint64_t serverItemId)
{
    ExecuteQuery(
        "INSERT INTO item_instance_modifiers "
        "(item_instance_id, durability, main_quality, sub_quality1, sub_quality2, sub_quality3, "
        "param1, param2, param3, spiritbind, materia1, materia2, materia3, materia4, materia5) "
        "VALUES (?, 1500, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27)",
        "database fixture should insert server item modifiers",
        serverItemId);
    ExecuteQuery(
        "INSERT INTO item_instance_dealing "
        "(item_instance_id, dealing_value, dealing_mode, dealing_attached1, dealing_attached2, dealing_attached3, dealing_tag, bazaar_mode) "
        "VALUES (?, 8, 9, 10, 11, 12, 13, 14)",
        "database fixture should insert server item dealing",
        serverItemId);
    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) "
        "VALUES (?, ?, 0, 0)",
        "database fixture should insert normal inventory row",
        characterId,
        serverItemId);
}

void InsertInventoryRows(SeededCharacterFixture& fixture)
{
    std::optional<std::uint64_t> normalServerItemId = InsertServerItem(6001, 2, 3);
    REQUIRE(normalServerItemId.has_value());

    fixture.normalServerItemId = *normalServerItemId;
    InsertNormalItemState(fixture.characterId, *normalServerItemId);

    std::optional<std::uint64_t> keyServerItemId = InsertServerItem(6002, 3, 4);
    REQUIRE(keyServerItemId.has_value());

    fixture.keyServerItemId = *keyServerItemId;
    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) "
        "VALUES (?, ?, 100, 0)",
        "database fixture should insert key item inventory row",
        fixture.characterId,
        *keyServerItemId);

    std::optional<std::uint64_t> bazaarServerItemId = InsertServerItem(6004, 1, 0);
    REQUIRE(bazaarServerItemId.has_value());

    fixture.bazaarServerItemId = *bazaarServerItemId;
    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) "
        "VALUES (?, ?, 7, 0)",
        "database fixture should insert bazaar inventory row",
        fixture.characterId,
        *bazaarServerItemId);
    ExecuteQuery(
        "INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) "
        "VALUES (?, 22, 0, ?)",
        "database fixture should insert active class equipment row",
        fixture.characterId,
        *normalServerItemId);
    ExecuteQuery(
        "INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) "
        "VALUES (?, 0, 10, ?)",
        "database fixture should insert shared equipment row",
        fixture.characterId,
        *normalServerItemId);
}

std::optional<SeededCharacterFixture> SeedDatabaseCharacterFixture()
{
    if (!CleanupNamedFixtureRows())
    {
        return std::nullopt;
    }

    SeededCharacterFixture fixture;
    ScopedDatabaseCleanup  fixtureCleanup([&fixture]()
                                          {
                                             CleanupNamedCharactersAfterFailure(kSeedCharacterName);
                                             if (fixture.characterId != 0)
                                             {
                                                 CleanupCharacterAfterFailure(fixture.characterId);
                                             }
                                             if (fixture.normalServerItemId != 0)
                                             {
                                                 (void)CleanupServerItem(fixture.normalServerItemId);
                                             }
                                             if (fixture.keyServerItemId != 0)
                                             {
                                                 (void)CleanupServerItem(fixture.keyServerItemId);
                                             }
                                             if (fixture.bazaarServerItemId != 0)
                                             {
                                                 (void)CleanupServerItem(fixture.bazaarServerItemId);
                                             }
                                          });

    ExecuteQuery(
        "INSERT INTO chara "
        "(account_id, slot, server_id, name, state, play_time, position_x, position_y, position_z, rotation, "
        "actor_state, current_zone_id, current_private_area, current_private_area_type, destination_zone_id, "
        "destination_spawn_type, guardian, birth_day, birth_month, initial_town, tribe, current_job, rest_bonus, "
        "achievement_points, homepoint, homepoint_inn) "
        "VALUES (999001, 15, 1, ?, 2, 900, 10.5, 20.25, 30.75, 1.5, "
        "3, 23001, 'seedRoom', 7, 0, 2, 4, 8, 5, 2, 11, 26, 1200, 44, 23001, 1)",
        "database fixture should insert character row",
        std::string(kSeedCharacterName));

    std::optional<std::uint64_t> characterId = QueryLastInsertId();
    REQUIRE(characterId.has_value());
    BAHAMUT_REQUIRE(*characterId <= std::numeric_limits<std::uint32_t>::max(), "database fixture character id should fit uint32");

    fixture.characterId = static_cast<std::uint32_t>(*characterId);
    ExecuteQuery(
        "INSERT INTO chara_parametersave "
        "(character_id, hp, mp, main_skill) "
        "VALUES (?, 321, 123, 22)",
        "database fixture should insert parameter row",
        fixture.characterId);
    InsertClassProgressRows(fixture.characterId);
    InsertAppearanceRow(fixture.characterId);
    InsertSideTableRows(fixture.characterId);
    InsertInventoryRows(fixture);

    fixtureCleanup.Release();
    return fixture;
}

TEST_CASE("Database server zone repositories return endpoint and zone definition rows", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup                fixtureCleanup([]
                                                        {
                                             (void)CleanupServerZoneFixture();
                                                        });
    std::optional<bahamut::ZoneEndpoint> endpoint = GetDefaultMapEndpoint();
    BAHAMUT_REQUIRE(endpoint.has_value(), "database runtime test should find default map endpoint");

    {
        INFO("database server zone fixture should be created");
        SeedServerZoneFixture(*endpoint);
    }

    bahamut::ServerZoneRecordsResult endpointRows = bahamut::GetServerZones();
    BAHAMUT_REQUIRE(endpointRows.Succeeded(), endpointRows.dbStatus.message);
    BAHAMUT_REQUIRE(!endpointRows.records.empty(), "database zones endpoint query should return rows");

    bahamut::map::QueryZoneDefinitions  zoneDefinitionsQuery(*endpoint);
    bahamut::map::ZoneDefinitionsResult definitions = zoneDefinitionsQuery.GetZoneDefinitions();
    BAHAMUT_REQUIRE(definitions.Succeeded(), definitions.dbStatus.message);
    BAHAMUT_REQUIRE(!definitions.zones.empty(), "database zones definition query should return concrete map zones");

    bool foundDefinitionInOwnership = false;

    {
        for (const bahamut::ServerZoneRecord& record : endpointRows.records)
        {
            if (record.id == definitions.zones[0].id && record.endpoint.has_value() && *record.endpoint == *endpoint)
            {
                foundDefinitionInOwnership = true;
                break;
            }
        }
    }

    BAHAMUT_REQUIRE(foundDefinitionInOwnership, "database map zone definition should also be assigned to the default map endpoint");

    bool cleanupSucceeded = CleanupServerZoneFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database server zone fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database zone definitions serve the Peasants Ward", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZoneDefinitions        repository;
    const bahamut::map::ZoneDefinitionsResult definitions = repository.GetZoneDefinitions();
    BAHAMUT_REQUIRE(definitions.Succeeded(), (definitions.dbStatus.message.empty() ? "database zone definitions query should succeed" : definitions.dbStatus.message));

    const auto peasantsWard = std::find_if(
        definitions.zones.begin(),
        definitions.zones.end(),
        [](const bahamut::map::ZoneDefinition& zone)
        {
            return zone.id == 161;
        });
    BAHAMUT_REQUIRE(peasantsWard != definitions.zones.end(), "database zone definitions should serve zone 161, the Peasants Ward");

    BAHAMUT_REQUIRE(peasantsWard->zoneName == "fst0Event01", "zone 161 should load as fst0Event01");
    BAHAMUT_REQUIRE(peasantsWard->regionId == 204, "zone 161 should carry the Gridania ward region 204");
    BAHAMUT_REQUIRE(peasantsWard->classPath == "/Area/Zone/ZoneMasterFstF0", "zone 161 should carry the ZoneMasterFstF0 class path");
    BAHAMUT_REQUIRE((peasantsWard->dayMusic == 51 && peasantsWard->nightMusic == 51 && peasantsWard->battleMusic == 13), "zone 161 should carry music 51/51/13");
    BAHAMUT_REQUIRE(!peasantsWard->loadNavMesh, "zone 161 should not load a navmesh");
}

TEST_CASE("Database zone definitions serve the Sailors Ward", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZoneDefinitions        repository;
    const bahamut::map::ZoneDefinitionsResult definitions = repository.GetZoneDefinitions();
    BAHAMUT_REQUIRE(definitions.Succeeded(), (definitions.dbStatus.message.empty() ? "database zone definitions query should succeed" : definitions.dbStatus.message));

    const auto sailorsWard = std::find_if(
        definitions.zones.begin(),
        definitions.zones.end(),
        [](const bahamut::map::ZoneDefinition& zone)
        {
            return zone.id == 140;
        });
    BAHAMUT_REQUIRE(sailorsWard != definitions.zones.end(), "database zone definitions should serve zone 140, the Sailors Ward");

    BAHAMUT_REQUIRE(sailorsWard->zoneName == "sea0Event01", "zone 140 should load as sea0Event01");
    BAHAMUT_REQUIRE(sailorsWard->regionId == 202, "zone 140 should carry the Limsa Lominsa ward region 202");
    BAHAMUT_REQUIRE(sailorsWard->classPath == "/Area/Zone/ZoneMasterSeaS0", "zone 140 should carry the ZoneMasterSeaS0 class path");
    BAHAMUT_REQUIRE((sailorsWard->dayMusic == 59 && sailorsWard->nightMusic == 59 && sailorsWard->battleMusic == 0), "zone 140 should carry music 59/59/0");
    BAHAMUT_REQUIRE(!sailorsWard->loadNavMesh, "zone 140 should not load a navmesh");
}

// sql/zone_private_areas.sql rows 93 and 94: An Officer and a Wise Man's clearing and Bridge instances.
TEST_CASE("Database zone private areas serve the officer instances", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZonePrivateAreas        repository;
    const bahamut::map::ZonePrivateAreasResult result = repository.GetZonePrivateAreas();
    BAHAMUT_REQUIRE(result.Succeeded(), (result.dbStatus.message.empty() ? "database zone private areas query should succeed" : result.dbStatus.message));

    const auto findArea = [&result](std::uint32_t parentZoneId)
    {
        const auto it = std::find_if(
            result.privateAreas.begin(),
            result.privateAreas.end(),
            [parentZoneId](const bahamut::map::ZonePrivateArea& area)
            {
                return area.parentZoneId == parentZoneId && area.privateAreaName == "PrivateAreaMasterPast" && area.privateAreaType == 1;
            });
        return it == result.privateAreas.end() ? nullptr : &*it;
    };

    const bahamut::map::ZonePrivateArea* clearing = findArea(130);
    BAHAMUT_REQUIRE(clearing != nullptr, "zone 130 should serve PrivateAreaMasterPast level 1");
    BAHAMUT_REQUIRE(clearing->classPath == "/Area/PrivateArea/PrivateAreaMasterPast", "the clearing should carry the PrivateAreaMasterPast class path");
    BAHAMUT_REQUIRE((clearing->dayMusic == 53 && clearing->nightMusic == 0 && clearing->battleMusic == 0), "the clearing should carry music 53/0/0");

    const bahamut::map::ZonePrivateArea* bridge = findArea(140);
    BAHAMUT_REQUIRE(bridge != nullptr, "zone 140 should serve PrivateAreaMasterPast level 1");
    BAHAMUT_REQUIRE(bridge->classPath == "/Area/PrivateArea/PrivateAreaMasterPast", "the Bridge should carry the PrivateAreaMasterPast class path");
    BAHAMUT_REQUIRE((bridge->dayMusic == 59 && bridge->nightMusic == 0 && bridge->battleMusic == 0), "the Bridge should carry music 59/0/0");
}

// sql/zone_lines.sql rows 3 and 4 as served; the columns are float, so values compare within a tolerance.
TEST_CASE("Database zone lines serve Mor Dhona", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZoneLines        repository;
    const bahamut::map::ZoneLinesResult result = repository.GetZoneLines();
    BAHAMUT_REQUIRE(result.Succeeded(), (result.dbStatus.message.empty() ? "database zone lines query should succeed" : result.dbStatus.message));

    const auto findLine = [&result](std::uint32_t sourceZoneId, std::uint32_t destinationZoneId)
    {
        const auto it = std::find_if(
            result.lines.begin(),
            result.lines.end(),
            [sourceZoneId, destinationZoneId](const bahamut::map::ZoneLine& line)
            {
                return line.sourceZoneId == sourceZoneId && line.destinationZoneId == destinationZoneId;
            });
        return it == result.lines.end() ? nullptr : &*it;
    };
    const auto closeTo = [](double actual, double expected)
    {
        return std::abs(actual - expected) < 0.001;
    };
    const auto countLines = [&result](std::uint32_t sourceZoneId, std::uint32_t destinationZoneId)
    {
        return std::count_if(
            result.lines.begin(),
            result.lines.end(),
            [sourceZoneId, destinationZoneId](const bahamut::map::ZoneLine& line)
            {
                return line.sourceZoneId == sourceZoneId && line.destinationZoneId == destinationZoneId;
            });
    };

    const bahamut::map::ZoneLine* toMorDhona = findLine(153, 190);
    const bahamut::map::ZoneLine* toShroud   = findLine(190, 153);
    BAHAMUT_REQUIRE((toMorDhona != nullptr && countLines(153, 190) == 1), "database zone lines should serve one West Shroud to Mor Dhona line");
    BAHAMUT_REQUIRE((toShroud != nullptr && countLines(190, 153) == 1), "database zone lines should serve one Mor Dhona to West Shroud line");

    BAHAMUT_REQUIRE((closeTo(toMorDhona->sourceBox.x1, -2840.0) && closeTo(toMorDhona->sourceBox.z1, -420.0) && closeTo(toMorDhona->sourceBox.x2, -2784.0) && closeTo(toMorDhona->sourceBox.z2, -364.0)), "the West Shroud line should carry box x -2840..-2784, z -420..-364");
    BAHAMUT_REQUIRE((toMorDhona->heightMin.has_value() && closeTo(*toMorDhona->heightMin, -45.0) && toMorDhona->heightMax.has_value() && closeTo(*toMorDhona->heightMax, 15.0)), "the West Shroud line should carry the -45..15 height band");
    BAHAMUT_REQUIRE(toMorDhona->spawnType == 15, "the West Shroud line should carry spawn type 15");
    BAHAMUT_REQUIRE((closeTo(toMorDhona->destinationX, 870.0) && closeTo(toMorDhona->destinationY, 32.6) && closeTo(toMorDhona->destinationZ, -220.0) && closeTo(toMorDhona->destinationRotation, -1.571)), "the West Shroud line should land at (870, 32.6, -220) facing -1.571");
    BAHAMUT_REQUIRE(closeTo(toMorDhona->lateralSpread, 1.5), "the West Shroud line should carry spread 1.5");
    BAHAMUT_REQUIRE((closeTo(toShroud->sourceBox.x1, 906.0) && closeTo(toShroud->sourceBox.z1, -248.0) && closeTo(toShroud->sourceBox.x2, 962.0) && closeTo(toShroud->sourceBox.z2, -192.0)), "the Mor Dhona line should carry box x 906..962, z -248..-192");
    BAHAMUT_REQUIRE((toShroud->heightMin.has_value() && closeTo(*toShroud->heightMin, 20.0) && toShroud->heightMax.has_value() && closeTo(*toShroud->heightMax, 55.0)), "the Mor Dhona line should carry the 20..55 height band");
    BAHAMUT_REQUIRE(toShroud->spawnType == 15, "the Mor Dhona line should carry spawn type 15");
    BAHAMUT_REQUIRE((closeTo(toShroud->destinationX, -2743.016) && closeTo(toShroud->destinationY, -36.478) && closeTo(toShroud->destinationZ, -388.268) && closeTo(toShroud->destinationRotation, 2.203)), "the Mor Dhona line should land at (-2743.016, -36.478, -388.268) facing 2.203");
    BAHAMUT_REQUIRE(closeTo(toShroud->lateralSpread, 1.5), "the Mor Dhona line should carry spread 1.5");

    // Every served landing, across its lateral spread, must stay clear of the reverse line.
    bahamut::map::ZoneLineRegistry registry;
    registry.AddLine(*toMorDhona);
    registry.AddLine(*toShroud);
    for (const bahamut::map::ZoneLine* line : { toMorDhona, toShroud })
    {
        for (const double lateralSample : { -1.0, 0.0, 1.0 })
        {
            const bahamut::map::CharacterPosition landing = bahamut::map::ZoneLineLanding(*line, lateralSample);
            const bahamut::map::ZoneLineAction    action =
                registry.Evaluate(line->destinationZoneId, landing.x, landing.z, landing.y);
            BAHAMUT_REQUIRE(action.kind == bahamut::map::ZoneLineActionKind::None, "the zone " + std::to_string(line->destinationZoneId) + " landing should not re-fire the reverse line");
        }
    }
}

// sql/zone_lines.sql rows 5 to 7 as served: each Grand Company office exits to its city.
TEST_CASE("Database zone lines serve the Grand Company offices", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZoneLines        repository;
    const bahamut::map::ZoneLinesResult result = repository.GetZoneLines();
    BAHAMUT_REQUIRE(result.Succeeded(), (result.dbStatus.message.empty() ? "database zone lines query should succeed" : result.dbStatus.message));

    struct Office
    {
        std::uint32_t officeZoneId;
        std::uint32_t cityZoneId;
        double        x, y, z, rotation;
    };

    const Office offices[] = {
        { 232, 230, -420.0, 41.0, 435.0, -3.14 },
        { 233, 175, -210.0, 190.0, 25.0, 0.65 },
        { 234, 206, -180.0, 22.0, -1408.0, 1.5 },
    };
    const auto closeTo = [](double actual, double expected)
    {
        return std::abs(actual - expected) < 0.001;
    };

    bahamut::map::ZoneLineRegistry registry;
    for (const bahamut::map::ZoneLine& line : result.lines)
    {
        registry.AddLine(line);
    }

    for (const Office& office : offices)
    {
        const bahamut::map::ZoneLine* served = nullptr;
        std::size_t                   count  = 0;
        for (const bahamut::map::ZoneLine& line : result.lines)
        {
            if (line.sourceZoneId == office.officeZoneId && line.destinationZoneId == office.cityZoneId)
            {
                served = &line;
                ++count;
            }
        }
        BAHAMUT_REQUIRE((served != nullptr && count == 1), "database zone lines should serve one line from office zone " + std::to_string(office.officeZoneId) + " to zone " + std::to_string(office.cityZoneId));

        BAHAMUT_REQUIRE((closeTo(served->sourceBox.x1, 154.0) && closeTo(served->sourceBox.z1, -153.0) && closeTo(served->sourceBox.x2, 166.0) && closeTo(served->sourceBox.z2, -143.0) && served->heightMin.has_value() && closeTo(*served->heightMin, -2.0) && served->heightMax.has_value() && closeTo(*served->heightMax, 3.0) && served->spawnType == 15 && closeTo(served->lateralSpread, 2.0)), "an office line should carry box x 154..166, z -153..-143, band -2..3, spawn type 15, spread 2");
        BAHAMUT_REQUIRE((closeTo(served->destinationX, office.x) && closeTo(served->destinationY, office.y) && closeTo(served->destinationZ, office.z) && closeTo(served->destinationRotation, office.rotation)), "an office line should land at its city destination");

        // The office entry landing (160, 0, -155) must not fire the exit; the box centre must.
        BAHAMUT_REQUIRE(registry.Evaluate(office.officeZoneId, 160.0, -155.0, 0.0).kind == bahamut::map::ZoneLineActionKind::None, "the office entry landing should not fire the exit");
        const bahamut::map::ZoneLineAction inside = registry.Evaluate(office.officeZoneId, 160.0, -148.0, 0.0);
        BAHAMUT_REQUIRE((inside.kind == bahamut::map::ZoneLineActionKind::ZoneChange && inside.destinationZoneId == office.cityZoneId), "a position inside the office box should fire toward its city");
    }
}

// sql/zone_lines.sql rows 8 to 13 as served. The Shroud line lands in 145, the
// zone that holds the Millers' Glade trigger, not the neighbouring 143.
TEST_CASE("Database zone lines serve the overland borders", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::QueryZoneLines        repository;
    const bahamut::map::ZoneLinesResult result = repository.GetZoneLines();
    BAHAMUT_REQUIRE(result.Succeeded(), (result.dbStatus.message.empty() ? "database zone lines query should succeed" : result.dbStatus.message));

    struct Border
    {
        std::uint32_t sourceZoneId;
        std::uint32_t destinationZoneId;
        double        ownerX, ownerY, ownerZ;
        double        x, y, z, rotation;
    };

    // Owner-recorded crossing positions and the landings the rows carry.
    const Border borders[] = {
        { 152, 145, -1630.969, 20.086, -1922.723, 1856.0, 144.0, 1821.0, -3.0 },
        { 145, 152, 1823.287, 149.470, 1855.698, -1590.0, 20.56, -1902.0, 0.509 },
        { 147, 190, 152.106, 133.449, 2739.428, 245.0, 43.54, -895.0, -1.491 },
        { 190, 147, 277.739, 44.154, -919.196, 112.0, 126.9, 2721.0, -1.971 },
        { 190, 173, -412.455, 7.943, 855.482, -22.0, 264.74, -2812.0, -1.012 },
        { 173, 190, 17.979, 265.063, -2833.891, -384.0, 8.15, 830.0, 2.41 },
    };
    const auto closeTo = [](double actual, double expected)
    {
        return std::abs(actual - expected) < 0.001;
    };

    bahamut::map::ZoneLineRegistry registry;
    for (const bahamut::map::ZoneLine& line : result.lines)
    {
        registry.AddLine(line);
    }

    for (const Border& border : borders)
    {
        const std::string             pair   = std::to_string(border.sourceZoneId) + " -> " + std::to_string(border.destinationZoneId);
        const bahamut::map::ZoneLine* served = nullptr;
        std::size_t                   count  = 0;
        for (const bahamut::map::ZoneLine& line : result.lines)
        {
            if (line.sourceZoneId == border.sourceZoneId && line.destinationZoneId == border.destinationZoneId)
            {
                served = &line;
                ++count;
            }
        }
        BAHAMUT_REQUIRE((served != nullptr && count == 1), "database zone lines should serve one " + pair + " line");
        BAHAMUT_REQUIRE((served->spawnType == 15 && closeTo(served->lateralSpread, 1.5)), "the " + pair + " line should carry spawn type 15 and spread 1.5");
        BAHAMUT_REQUIRE((closeTo(served->destinationX, border.x) && closeTo(served->destinationY, border.y) && closeTo(served->destinationZ, border.z) && closeTo(served->destinationRotation, border.rotation)), "the " + pair + " line should carry its landing");

        const bahamut::map::ZoneLineAction atOwner =
            registry.Evaluate(border.sourceZoneId, border.ownerX, border.ownerZ, border.ownerY);
        BAHAMUT_REQUIRE((atOwner.kind == bahamut::map::ZoneLineActionKind::ZoneChange && atOwner.destinationZoneId == border.destinationZoneId), "the owner-recorded " + pair + " crossing position should fire its line");

        // Every landing, across its lateral spread and 10 yalms on along its facing, stays clear of every line.
        for (const double lateralSample : { -1.0, 0.0, 1.0 })
        {
            const bahamut::map::CharacterPosition landing = bahamut::map::ZoneLineLanding(*served, lateralSample);
            const double                          aheadX  = landing.x + std::sin(landing.rotation) * 10.0;
            const double                          aheadZ  = landing.z + std::cos(landing.rotation) * 10.0;
            BAHAMUT_REQUIRE(registry.Evaluate(border.destinationZoneId, landing.x, landing.z, landing.y).kind == bahamut::map::ZoneLineActionKind::None, "the " + pair + " landing should not fire a line");
            BAHAMUT_REQUIRE(registry.Evaluate(border.destinationZoneId, aheadX, aheadZ, landing.y, true, landing.x, landing.z).kind == bahamut::map::ZoneLineActionKind::None, "walking on from the " + pair + " landing should not fire a line");
        }
    }
}

// The name packet sends displayNameId when a spawn has no custom name
// (script_actor_spawn.cpp), so the soil points' "???" rides on class display 4000257.
TEST_CASE("Database Silvertear Soil replays spawn with no custom display name", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    bahamut::map::ZoneRegistry zoneRegistry;
    for (const auto& [zoneId, zoneName] : { std::pair<std::uint32_t, const char*>{ 190, "Mor Dhona" },
                                            std::pair<std::uint32_t, const char*>{ 181, "Merchants Ward" } })
    {
        bahamut::map::ZoneDefinition zone;
        zone.id       = zoneId;
        zone.zoneName = zoneName;
        zone.regionId = 1;
        BAHAMUT_REQUIRE(zoneRegistry.AddZone(std::move(zone)) == bahamut::map::ZoneRegistryError::None, "database soil test should register its zones");
    }

    bahamut::map::QueryScriptActors                 repository;
    const bahamut::map::ActorSpawnDefinitionsResult morDhona =
        repository.GetActorSpawnDefinitions(zoneRegistry, 190);
    const bahamut::map::ActorSpawnDefinitionsResult merchantsWard =
        repository.GetActorSpawnDefinitions(zoneRegistry, 181);
    BAHAMUT_REQUIRE(morDhona.Succeeded(), (morDhona.dbStatus.message.empty() ? "database zone 190 spawn query should succeed" : morDhona.dbStatus.message));
    BAHAMUT_REQUIRE(merchantsWard.Succeeded(), (merchantsWard.dbStatus.message.empty() ? "database zone 181 spawn query should succeed" : merchantsWard.dbStatus.message));

    const auto findDefinition = [](const bahamut::map::ActorSpawnDefinitionsResult& result, std::string_view uniqueId)
    {
        const auto it = std::find_if(
            result.definitions.begin(),
            result.definitions.end(),
            [uniqueId](const bahamut::map::ScriptActorSpawnDefinition& definition)
            {
                return definition.uniqueId == uniqueId;
            });
        return it == result.definitions.end() ? nullptr : &*it;
    };
    const auto hasCondition = [](const auto& conditions, std::string_view name)
    {
        return std::any_of(
            conditions.begin(),
            conditions.end(),
            [name](const auto& condition)
            {
                return condition.conditionName == name;
            });
    };

    const std::string populaceClassPath =
        bahamut::map::BuildScriptActorClientClassPath("/Chara/Npc/Populace/PopulaceStandard");
    for (int point = 1; point <= 5; ++point)
    {
        const std::string                               uniqueId = "Man304_Soil_" + std::to_string(point);
        const bahamut::map::ScriptActorSpawnDefinition* soil     = findDefinition(morDhona, uniqueId);
        BAHAMUT_REQUIRE(soil != nullptr, uniqueId + " should spawn in zone 190");
        BAHAMUT_REQUIRE(soil->classPath == populaceClassPath, uniqueId + " should carry the PopulaceStandard class path");
        BAHAMUT_REQUIRE(soil->displayNameId == 4000257, uniqueId + " should carry display name id 4000257");
        BAHAMUT_REQUIRE(!soil->customDisplayName.has_value(), uniqueId + " should carry no custom display name");
        BAHAMUT_REQUIRE((soil->eventConditions.has_value() && hasCondition(soil->eventConditions->talkEventConditions, "talkDefault")), uniqueId + " should carry a talkDefault condition");
    }

    const bahamut::map::ScriptActorSpawnDefinition* trigger =
        findDefinition(merchantsWard, "Man304_Ws_Hall_Trig");
    BAHAMUT_REQUIRE(trigger != nullptr, "Man304_Ws_Hall_Trig should spawn in zone 181");
    BAHAMUT_REQUIRE(trigger->displayNameId == 0, "Man304_Ws_Hall_Trig should carry display name id 0");
    BAHAMUT_REQUIRE((trigger->eventConditions.has_value() && hasCondition(trigger->eventConditions->pushWithCircleEventConditions, "pushDefault")), "Man304_Ws_Hall_Trig should carry a pushDefault circle");

    // Disarmed by default so only a quest arms it, with the marker's 3.0 radius.
    const auto& circles = trigger->eventConditions->pushWithCircleEventConditions;
    const auto  circle  = std::find_if(
        circles.begin(),
        circles.end(),
        [](const auto& condition)
        {
            return condition.conditionName == "pushDefault";
        });
    BAHAMUT_REQUIRE(circle->radius == 3.0F, "Man304_Ws_Hall_Trig should push within radius 3.0");
    BAHAMUT_REQUIRE(!circle->isEnabled, "Man304_Ws_Hall_Trig should ship disarmed");
}

// DoorStandard binds its "door" trigger box to the (layout, instance) pair in
// the init tail; a spawn without its spawn row sends 0/0 and the door stays shut.
TEST_CASE("Database hall door replays carry the layout instance", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();

    struct HallDoor
    {
        std::uint32_t    zoneId;
        std::string_view uniqueId;
        std::uint32_t    layout;
        std::uint32_t    instance;
    };

    // The Sands hall is layout 5013 (prv_w0_mlt01), the ward hall its twin 5023 (prv_f0_mlt01).
    constexpr HallDoor kDoors[] = {
        { 181, "Man300_Ws_Door1", 5013, 399 },
        { 181, "Man300_Ws_Door2", 5013, 398 },
        { 181, "Merchward_Mapobj_Door1", 5013, 399 },
        { 181, "Merchward_Mapobj_Door2", 5013, 398 },
        { 181, "Man206_Ws_Door1", 5013, 399 },
        { 181, "Man206_Ws_Door2", 5013, 398 },
        { 161, "Man300_Pw_Door1", 5023, 461 },
        { 161, "Man300_Pw_Door2", 5023, 462 },
        { 161, "Man300_Pw2_Door1", 5023, 461 },
        { 161, "Man300_Pw2_Door2", 5023, 462 },
    };

    bahamut::map::ZoneRegistry zoneRegistry;
    for (const auto& [zoneId, zoneName] : { std::pair<std::uint32_t, const char*>{ 181, "Merchants Ward" },
                                            std::pair<std::uint32_t, const char*>{ 161, "Peasants Ward" } })
    {
        bahamut::map::ZoneDefinition zone;
        zone.id       = zoneId;
        zone.zoneName = zoneName;
        zone.regionId = 1;
        BAHAMUT_REQUIRE(zoneRegistry.AddZone(std::move(zone)) == bahamut::map::ZoneRegistryError::None, "database hall door test should register its zones");
    }

    bahamut::map::QueryScriptActors                 repository;
    const bahamut::map::ActorSpawnDefinitionsResult merchantsWard =
        repository.GetActorSpawnDefinitions(zoneRegistry, 181);
    const bahamut::map::ActorSpawnDefinitionsResult peasantsWard =
        repository.GetActorSpawnDefinitions(zoneRegistry, 161);
    BAHAMUT_REQUIRE(merchantsWard.Succeeded(), (merchantsWard.dbStatus.message.empty() ? "database zone 181 spawn query should succeed" : merchantsWard.dbStatus.message));
    BAHAMUT_REQUIRE(peasantsWard.Succeeded(), (peasantsWard.dbStatus.message.empty() ? "database zone 161 spawn query should succeed" : peasantsWard.dbStatus.message));

    for (const HallDoor& door : kDoors)
    {
        const bahamut::map::ActorSpawnDefinitionsResult& result = door.zoneId == 181 ? merchantsWard : peasantsWard;
        const auto                                       found  = std::find_if(
            result.definitions.begin(),
            result.definitions.end(),
            [&door](const bahamut::map::ScriptActorSpawnDefinition& definition)
            {
                return definition.uniqueId == door.uniqueId;
            });
        const std::string label = std::string(door.uniqueId);
        BAHAMUT_REQUIRE(found != result.definitions.end(), label + " should spawn in zone " + std::to_string(door.zoneId));
        BAHAMUT_REQUIRE(found->actorClassId == 5900001, label + " should spawn the DoorStandard class");
        BAHAMUT_REQUIRE(found->mapObjectProperties.has_value(), label + " should carry BG-object properties");
        BAHAMUT_REQUIRE(found->mapObjectProperties->layout == door.layout, label + " should carry layout " + std::to_string(door.layout));
        BAHAMUT_REQUIRE(found->mapObjectProperties->instance == door.instance, label + " should carry instance " + std::to_string(door.instance));

        const std::vector<std::uint8_t> doorTail =
            bahamut::map::BuildDoorStandardInitReturnParams(door.layout, door.instance);
        BAHAMUT_REQUIRE(found->encodedInitParams == bahamut::map::BuildScriptActorInitParams(found->classPath, found->actorClassId, doorTail), label + " init params should encode the door tail for its pair");
    }
}

TEST_CASE("Database character core repository returns the active character", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    std::unique_ptr<bahamut::db::ResultSet> rows = bahamut::db::PreparedStmt(
        "SELECT chara.id FROM chara INNER JOIN chara_parametersave "
        "ON chara.id = chara_parametersave.character_id "
        "WHERE chara.state = 2 LIMIT 1");
    BAHAMUT_REQUIRE(rows != nullptr, "database active character query should succeed");

    if (!rows->Next())
    {
        std::cout << "Skipping database character core repository check; no active character rows found.\n";
        return;
    }

    std::optional<std::uint32_t> characterId = ReadOptionalUInt32(*rows, "id");
    BAHAMUT_REQUIRE(characterId.has_value(), "database active character id should be numeric");

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(*characterId);
    BAHAMUT_REQUIRE(result.Succeeded(), result.dbStatus.message);
    BAHAMUT_REQUIRE(result.character.has_value(), "database character core repository should return character");
    BAHAMUT_REQUIRE(result.character->id == *characterId, "database character core repository should preserve character id");
}

TEST_CASE("Database seeded character core repository maps hotbar vars and equipment", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    std::optional<SeededCharacterFixture> fixture = SeedDatabaseCharacterFixture();
    ScopedDatabaseCleanup                 fixtureCleanup([&fixture]
                                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "database seeded character fixture should be created");

    bahamut::map::CharacterLoadResult result = bahamut::map::LoadCharacterCore(fixture->characterId);

    BAHAMUT_REQUIRE(result.Succeeded(), result.dbStatus.message);
    BAHAMUT_REQUIRE(result.character.has_value(), "database seeded character should load");
    BAHAMUT_REQUIRE(result.character->id == fixture->characterId, "database seeded character should preserve id");
    BAHAMUT_REQUIRE(result.character->name == kSeedCharacterName, "database seeded character should preserve name");
    BAHAMUT_REQUIRE(result.character->position.x == 10.5, "database seeded character should map position");
    BAHAMUT_REQUIRE((result.character->currentPrivateArea.has_value() && *result.character->currentPrivateArea == "seedRoom"), "database seeded character should map private area");
    BAHAMUT_REQUIRE(result.character->parameters.mainSkill == bahamut::ClassId::Thm, "database seeded character should map active class");
    BAHAMUT_REQUIRE(result.character->currentJob == bahamut::ClassId::Blm, "database seeded character should map active job");
    BAHAMUT_REQUIRE(result.character->parameters.mainSkillLevel == 44, "database seeded character should derive active class level");
    BAHAMUT_REQUIRE(result.character->statusEffects.size() == 1, "database seeded character should map status effects");
    BAHAMUT_REQUIRE(result.character->statusEffects[0].ClientStatusId() == 23129, "database seeded character should expose client status id");
    BAHAMUT_REQUIRE(result.character->hotbar.entries.size() == 1, "database seeded character should map hotbar");
    BAHAMUT_REQUIRE(result.character->scenarioQuests.size() == 1, "database seeded character should map scenario quest");
    BAHAMUT_REQUIRE(result.character->completedQuests.size() == 1, "database seeded character should map completed quest");
    BAHAMUT_REQUIRE(result.character->completedQuests[0] == 90005, "database seeded character should preserve completed quest id");
    BAHAMUT_REQUIRE(result.character->localGuildleves.size() == 1, "database seeded character should map local guildleve");
    BAHAMUT_REQUIRE(result.character->regionalGuildleves.size() == 1, "database seeded character should map regional guildleve");
    BAHAMUT_REQUIRE(result.character->npcLinkshells.size() == 1, "database seeded character should map npc linkshell");
    BAHAMUT_REQUIRE(result.character->itemPackages.size() == bahamut::map::kCharacterLoadedItemPackages.size(), "database seeded character should load item package set");
    BAHAMUT_REQUIRE(result.character->activeEquipment.entries.size() == 2, "database seeded character should map equipment rows");
    BAHAMUT_REQUIRE(result.character->vars.size() == 1, "database seeded character should map character vars");
    BAHAMUT_REQUIRE(result.character->vars[0].name == "bahamut.test.counter", "database seeded character var should preserve name");
    BAHAMUT_REQUIRE(result.character->vars[0].value == 42, "database seeded character var should preserve value");
    BAHAMUT_REQUIRE(result.character->vars[0].expiry == 0, "database seeded character var should preserve zero expiry");

    {
        const bahamut::map::CharacterItemPackage& normalPackage = result.character->itemPackages[0];
        const bahamut::map::CharacterItemPackage& keyPackage    = result.character->itemPackages[1];
        const bahamut::map::CharacterItemPackage& bazaarPackage = result.character->itemPackages[3];

        BAHAMUT_REQUIRE(normalPackage.packageId == bahamut::map::kCharacterItemPackageNormal, "database seeded character should load normal package first");
        BAHAMUT_REQUIRE(normalPackage.items.size() == 1, "database seeded character should map normal item");
        BAHAMUT_REQUIRE(keyPackage.packageId == bahamut::map::kCharacterItemPackageKeyItems, "database seeded character should load key item package second");
        BAHAMUT_REQUIRE(keyPackage.items.size() == 1, "database seeded character should map key item");
        BAHAMUT_REQUIRE(bazaarPackage.packageId == bahamut::map::kCharacterItemPackageBazaar, "database seeded character should load bazaar package fourth");
        BAHAMUT_REQUIRE(bazaarPackage.items.size() == 1, "database seeded character should map bazaar item");
        BAHAMUT_REQUIRE(result.character->activeEquipment.classId == bahamut::ClassId::Thm, "database seeded equipment should track active class");
        BAHAMUT_REQUIRE(result.character->activeEquipment.entries[0].equipSlot == 0, "database seeded equipment should include active class row");
        BAHAMUT_REQUIRE((result.character->activeEquipment.entries[0].normalItemIndex.has_value() && *result.character->activeEquipment.entries[0].normalItemIndex == 0), "database seeded active equipment should resolve normal item");
        BAHAMUT_REQUIRE(result.character->activeEquipment.entries[1].equipSlot == 10, "database seeded equipment should preserve slot ordering");
        BAHAMUT_REQUIRE((result.character->activeEquipment.entries[1].normalItemIndex.has_value() && *result.character->activeEquipment.entries[1].normalItemIndex == 0), "database seeded shared equipment should resolve normal item");
    }

    {
        const bahamut::map::CharacterInventoryItem& normalItem = result.character->itemPackages[0].items[0];
        const bahamut::map::CharacterInventoryItem& keyItem    = result.character->itemPackages[1].items[0];

        BAHAMUT_REQUIRE(normalItem.serverItemId == fixture->normalServerItemId, "database seeded normal item should preserve server item id");
        BAHAMUT_REQUIRE(normalItem.itemId == 6001, "database seeded normal item should preserve catalog item id");
        BAHAMUT_REQUIRE(normalItem.modifiers.has_value(), "database seeded normal item should map modifiers");
        BAHAMUT_REQUIRE(normalItem.modifiers->durability == 1500, "database seeded normal item should map durability");
        BAHAMUT_REQUIRE(normalItem.modifiers->materia[4] == 27, "database seeded normal item should map materia");
        BAHAMUT_REQUIRE(normalItem.dealing.has_value(), "database seeded normal item should map dealing");
        BAHAMUT_REQUIRE(normalItem.dealing->bazaarMode == 14, "database seeded normal item should map bazaar mode");
        BAHAMUT_REQUIRE(keyItem.serverItemId == fixture->keyServerItemId, "database seeded key item should preserve server item id");
        BAHAMUT_REQUIRE(!keyItem.modifiers.has_value(), "database seeded key item should keep missing modifiers empty");
        BAHAMUT_REQUIRE(!keyItem.dealing.has_value(), "database seeded key item should keep missing dealing empty");
    }

    bool cleanupSucceeded = CleanupCharacterFixture(fixture->characterId);
    BAHAMUT_REQUIRE(cleanupSucceeded, "database seeded character fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database CompleteScenarioQuest twice leaves one completed quest row", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    std::optional<SeededCharacterFixture> fixture = SeedDatabaseCharacterFixture();
    ScopedDatabaseCleanup                 fixtureCleanup([&fixture]
                                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "database quest-completed idempotence fixture should be created");

    constexpr std::uint32_t kRepeatQuestId = 90099;

    bahamut::map::CharacterSaveResult firstComplete =
        bahamut::map::CompleteScenarioQuest(fixture->characterId, kRepeatQuestId);
    bahamut::map::CharacterSaveResult secondComplete =
        bahamut::map::CompleteScenarioQuest(fixture->characterId, kRepeatQuestId);

    BAHAMUT_REQUIRE(firstComplete.Succeeded(), firstComplete.dbStatus.message);
    BAHAMUT_REQUIRE(secondComplete.Succeeded(), secondComplete.dbStatus.message);

    {
        std::optional<std::uint32_t> rowCount = QueryUInt32Scalar(
            "SELECT COUNT(*) FROM chara_quest_completed WHERE character_id = ? AND quest_id = ?",
            "database quest-completed idempotence row count should be available",
            fixture->characterId,
            kRepeatQuestId);

        BAHAMUT_REQUIRE((rowCount.has_value() && *rowCount == 1), "database repeated CompleteScenarioQuest should leave exactly one row");
    }

    {
        bahamut::map::CharacterLoadResult loadResult = bahamut::map::LoadCharacterCore(fixture->characterId);
        const std::size_t                 matchingEntries =
            loadResult.character.has_value()
                ? static_cast<std::size_t>(std::count(
                      loadResult.character->completedQuests.begin(),
                      loadResult.character->completedQuests.end(),
                      kRepeatQuestId))
                : 0;

        BAHAMUT_REQUIRE(loadResult.Succeeded(), loadResult.dbStatus.message);
        BAHAMUT_REQUIRE(loadResult.character.has_value(), "database quest-completed idempotence character should load");
        BAHAMUT_REQUIRE(matchingEntries == 1, "database repeated CompleteScenarioQuest should hydrate exactly one completed quest entry");
    }

    bool cleanupSucceeded = CleanupCharacterFixture(fixture->characterId);
    BAHAMUT_REQUIRE(cleanupSucceeded, "database quest-completed idempotence fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database Guildleve publisher allowances follow grant boundaries and clock rollback", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    using namespace bahamut::map;
    const auto            fixture = SeedDatabaseCharacterFixture();
    ScopedDatabaseCleanup fixtureCleanup([&fixture]
                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "Guildleve publisher fixture should be created");
    const auto id = fixture->characterId;
    ExecuteQuery("INSERT INTO chara_quest_guildleve_regional (character_id, slot, guildleve_id) VALUES (?, 0, 12487)",
                 "Guildleve fixture should retain inherited Accepted 12487",
                 id);

    {
        const auto first  = OpenGuildlevePublisher(id, 1000457, 30, {}, 100000, 540 * 60).visit;
        const auto repeat = OpenGuildlevePublisher(id, 1000457, 30, {}, 100001, 540 * 60).visit;
        BAHAMUT_REQUIRE((first.saveResult.Succeeded() && repeat.saveResult.Succeeded() && first.allowance == 8 && repeat.allowance == 8 && first.nextBoundaryUtc == 140400 && repeat.nextBoundaryUtc == 140400), "first publisher visit initializes eight once and reports the native boundary");
    }

    {
        ExecuteQuery("UPDATE chara_guildleve_allowance SET allowance = 98 WHERE character_id = ?", "Guildleve fixture should prepare the allowance cap", id);
        const auto boundary = OpenGuildlevePublisher(id, 1000457, 30, {}, 140400, 540 * 60).visit;
        BAHAMUT_REQUIRE((boundary.saveResult.Succeeded() && boundary.allowance == 99 && boundary.nextBoundaryUtc == 183600), "exact global boundary grants four and caps at 99");
    }

    {
        ExecuteQuery("UPDATE chara_guildleve_allowance SET allowance = 98 WHERE character_id = ?", "Guildleve fixture should spend one at cap", id);
        const auto repeat   = OpenGuildlevePublisher(id, 1000457, 30, {}, 140401, 540 * 60).visit;
        const auto rollback = OpenGuildlevePublisher(id, 1000457, 30, {}, 100000, 540 * 60).visit;
        BAHAMUT_REQUIRE((repeat.saveResult.Succeeded() && rollback.saveResult.Succeeded() && repeat.allowance == 98 && rollback.allowance == 98), "reopen and clock rollback do not release a hidden grant bank");
    }

    {
        ExecuteQuery("UPDATE chara_guildleve_allowance SET allowance = 0, last_boundary_utc = 97200 WHERE character_id = ?", "Guildleve fixture should prepare a startup phase transition", id);
        const auto skipped = OpenGuildlevePublisher(id, 1000457, 30, {}, 104400, -300 * 60).visit;
        const auto first   = OpenGuildlevePublisher(id, 1000457, 30, {}, 147600, -300 * 60).visit;
        const auto restart = OpenGuildlevePublisher(id, 1000457, 30, {}, 147600, -300 * 60).visit;
        BAHAMUT_REQUIRE((skipped.saveResult.Succeeded() && skipped.allowance == 0 && skipped.nextBoundaryUtc == 147600 && first.saveResult.Succeeded() && first.allowance == 4 && restart.saveResult.Succeeded() && restart.allowance == 4), "phase change skips 05:00 UTC after JST 03:00 and processes fixed EST 17:00 once");
    }

    {
        const auto retained = QueryUInt32Scalar("SELECT COUNT(*) FROM chara_quest_guildleve_regional WHERE character_id = ? AND guildleve_id = 12487 AND slot = 0 AND attempt_state = 0 AND attempt_count = 1 AND abandoned = 0 AND completed = 0",
                                                "inherited Accepted 12487 should remain exact",
                                                id);
        const auto balance  = QueryUInt32Scalar("SELECT allowance FROM chara_guildleve_allowance WHERE character_id = ?", "shared Guildleve balance should be available", id);
        BAHAMUT_REQUIRE((retained == 1 && balance == 4), "publisher accrual preserves Accepted entries without admission debit");
    }
    const bool cleaned = CleanupCharacterFixture(id);
    BAHAMUT_REQUIRE(cleaned, "Guildleve publisher fixture should be cleaned up");
    fixtureCleanup.Release();
}

namespace
{

inline constexpr char          kSeedGuildleveOtherName[] = "BahamutGlOther";
inline constexpr std::uint32_t kLocalPublisherId         = 1000455;
inline constexpr std::uint32_t kLocalGuildleveId         = 120005;
inline constexpr std::uint16_t kLocalPackId              = static_cast<std::uint16_t>((30U << 8U) | 1U);
inline constexpr std::uint8_t  kLocalOriginalPosition    = 4;
inline constexpr std::uint64_t kLocalOfferGeneration     = 42;
inline constexpr std::uint32_t kLocalOtherCommissionId   = 2000000001;
inline constexpr std::uint32_t kLocalAttemptStateFailed  = 3;
inline constexpr std::uint32_t kLocalFailedAttemptsLeft  = 2;

// Same exact published row the quest-journal unit cases use.
bahamut::map::MapLuaLocalGuildleveEntry MakeLocalGuildleveDefinition()
{
    bahamut::map::MapLuaLocalGuildleveEntry source;
    source.guildleveId         = kLocalGuildleveId;
    source.recommendedClass    = 30;
    source.issuingLocation     = 1051;
    source.guildleveLocation   = 1014;
    source.deliveryDisplayName = 1400065;
    source.unknown             = { 361, 362, 363, 364 };
    source.variants            = { bahamut::map::MapLuaLocalGuildleveVariant{ 1, 4030001, 2, 4, 1, 6020004, 1 },
                                   { 2, 4030001, 3, 5, 1, 8032501, 1 },
                                   { 3, 4030001, 4, 6, 1, 8070320, 1 },
                                   { 4, 4030001, 5, 7, 1, 8080615, 1 } };
    return source;
}

bahamut::map::MapLuaRecipeEntry MakeLocalGuildleveRecipe()
{
    return { 427, 4030001, 1, 1000003, 2, 1000006, 1, { 10002011, 10007101, 10006001 }, "B", 1 };
}

void SeedLocalGuildleveOffer(std::uint32_t characterId)
{
    // The shared fixture's legacy quest 91001 carries no attempt metadata, which local acceptance refuses.
    ExecuteQuery("DELETE FROM chara_quest_guildleve_local WHERE character_id = ?",
                 "Guildleve fixture should drop the legacy local row",
                 characterId);
    ExecuteQuery("INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, 8, 0)",
                 "Guildleve fixture should insert the shared allowance",
                 characterId);
    ExecuteQuery("INSERT INTO chara_guildleve_offer (character_id, publisher_id, category, pack_id, slot, guildleve_id, generation) "
                 "VALUES (?, ?, 2, ?, ?, ?, ?)",
                 "Guildleve fixture should insert the local offer",
                 characterId,
                 kLocalPublisherId,
                 static_cast<std::uint32_t>(kLocalPackId),
                 static_cast<std::uint32_t>(kLocalOriginalPosition - 1),
                 kLocalGuildleveId,
                 kLocalOfferGeneration);
}

std::uint32_t CountRows(const std::string& table, std::uint32_t characterId)
{
    const auto count = QueryUInt32Scalar("SELECT COUNT(*) FROM " + table + " WHERE character_id = ?", "Guildleve fixture row count should be available", characterId);
    BAHAMUT_REQUIRE(count.has_value(), "Guildleve fixture row count should fit uint32");
    return *count;
}

std::uint32_t CountItemInstances(std::uint64_t serverItemId)
{
    const auto count = QueryUInt32Scalar("SELECT COUNT(*) FROM item_instances WHERE id = ?", "Guildleve fixture item count should be available", serverItemId);
    BAHAMUT_REQUIRE(count.has_value(), "Guildleve fixture item count should fit uint32");
    return *count;
}

// A free instance id for an AddItem operation: the allocator row is created and removed again.
std::uint64_t ReserveFreeServerItemId()
{
    const auto serverItemId = InsertServerItem(6001, 1, 1);
    BAHAMUT_REQUIRE(serverItemId.has_value(), "Guildleve fixture should allocate an item instance id");
    BAHAMUT_REQUIRE(CleanupServerItem(*serverItemId), "Guildleve fixture should release the allocated item instance id");
    return *serverItemId;
}

std::uint32_t InsertGuildleveOtherCharacter()
{
    CleanupNamedCharactersAfterFailure(kSeedGuildleveOtherName);
    ExecuteQuery(
        "INSERT INTO chara "
        "(account_id, slot, server_id, name, state, play_time, position_x, position_y, position_z, rotation, "
        "actor_state, current_zone_id, current_private_area, current_private_area_type, destination_zone_id, "
        "destination_spawn_type, guardian, birth_day, birth_month, initial_town, tribe, current_job, rest_bonus, "
        "achievement_points, homepoint, homepoint_inn) "
        "VALUES (999912, 15, 1, ?, 2, 900, 10.5, 20.25, 30.75, 1.5, "
        "3, 23001, 'seedRoom', 7, 0, 2, 4, 8, 5, 2, 11, 26, 1200, 44, 23001, 1)",
        "Guildleve fixture should insert the unrelated character",
        std::string(kSeedGuildleveOtherName));
    const auto characterId = QueryLastInsertId();
    BAHAMUT_REQUIRE((characterId.has_value() && *characterId <= std::numeric_limits<std::uint32_t>::max()), "Guildleve unrelated character id should fit uint32");
    return static_cast<std::uint32_t>(*characterId);
}

// Local craft, appraisal and terminal rows plus one inventory item for a character the cleanup must not touch.
std::uint64_t SeedGuildleveOtherRows(std::uint32_t characterId)
{
    ExecuteQuery("INSERT INTO chara_quest_guildleve_local_crafts "
                 "(character_id, guildleve_id, variant, attempt_generation, craft_sequence, recipe_id, token, outcome) VALUES (?, ?, 4, 1, 1, 427, '1', 0)",
                 "Guildleve unrelated craft row should insert",
                 characterId,
                 kLocalGuildleveId);
    ExecuteQuery("INSERT INTO chara_quest_guildleve_local_appraisals "
                 "(character_id, commission_id, guildleve_id, variant, attempt_generation, craft_sequence, appraisal_increment, reward_item_id, reward_quantity) "
                 "VALUES (?, ?, ?, 4, 1, 1, 7, 8080615, 1)",
                 "Guildleve unrelated appraisal row should insert",
                 characterId,
                 kLocalOtherCommissionId,
                 kLocalGuildleveId);
    ExecuteQuery("INSERT INTO chara_quest_guildleve_local_terminals "
                 "(commission_id, character_id, slot, quest_id, abandoned, completed, variant, first_attempt_generation, attempt_generation, "
                 "attempt_state, attempts_remaining, terminal_outcome, reward_item_id, reward_quantity) "
                 "VALUES (?, ?, 0, ?, 0, 0, 4, 1, 1, 2, 6, 1, 8080615, 1)",
                 "Guildleve unrelated terminal row should insert",
                 kLocalOtherCommissionId,
                 characterId,
                 kLocalGuildleveId);
    const auto serverItemId = InsertServerItem(6001, 1, 1);
    BAHAMUT_REQUIRE(serverItemId.has_value(), "Guildleve unrelated item should insert");
    ExecuteQuery("INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) VALUES (?, ?, 0, 0)",
                 "Guildleve unrelated inventory row should insert",
                 characterId,
                 *serverItemId);
    return *serverItemId;
}

bahamut::map::LocalGuildleveCraftResultUpdate MakeLocalCraftResult(const bahamut::map::LocalGuildleveCraftSnapshot& reserved,
                                                                   const bahamut::map::MapLuaRecipeEntry&           recipe,
                                                                   const bahamut::map::MapLuaLocalGuildleveEntry&   source,
                                                                   std::uint32_t                                    objectiveQuantity)
{
    const auto& variant = source.variants[kLocalOriginalPosition - 1];
    return { reserved.journal, reserved.receipts.front(), recipe.resultQuantity, 36.75, objectiveQuantity, variant.rewardItemId, variant.rewardQuantity };
}

bahamut::map::ItemChange MakeLocalAddItem(std::uint64_t serverItemId, std::uint32_t itemId, std::uint32_t quantity, std::uint16_t slot)
{
    bahamut::map::ItemChange operation;
    operation.kind              = bahamut::map::ItemChangeKind::AddItem;
    operation.packageId         = bahamut::map::kCharacterItemPackageNormal;
    operation.slot              = slot;
    operation.item.serverItemId = serverItemId;
    operation.item.itemId       = itemId;
    operation.item.quantity     = quantity;
    operation.item.quality      = 1;
    return operation;
}

// Holds the character-row lock on its own connection until released, the lock every Guildleve owner takes first.
class CharacterLockHolder
{
public:
    explicit CharacterLockHolder(std::uint32_t characterId)
    : worker_(std::async(std::launch::async, [this, characterId]
                         {
                             bool locked = bahamut::db::TransactionStart();
                             if (locked)
                             {
                                 auto row = bahamut::db::PreparedStmt("SELECT id FROM chara WHERE id = ? FOR UPDATE", characterId);
                                 locked   = row != nullptr && row->Next();
                             }
                             locked_.store(locked);
                             ready_.store(true);
                             while (locked && !release_.load())
                             {
                                 std::this_thread::sleep_for(std::chrono::milliseconds(5));
                             }
                             if (locked)
                             {
                                 (void)bahamut::db::TransactionCommit();
                             }
                         }))
    {
        while (!ready_.load())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        BAHAMUT_REQUIRE(locked_.load(), "the competing connection should take the character lock");
    }

    ~CharacterLockHolder()
    {
        Release();
    }

    CharacterLockHolder(const CharacterLockHolder&)            = delete;
    CharacterLockHolder& operator=(const CharacterLockHolder&) = delete;

    void Release()
    {
        release_.store(true);
        if (worker_.valid())
        {
            worker_.wait();
        }
    }

private:
    std::atomic<bool> ready_{ false };
    std::atomic<bool> locked_{ false };
    std::atomic<bool> release_{ false };
    std::future<void> worker_;
};

// Counts the character-lock statement (the first statement of every Guildleve owner) as it is issued,
// before forwarding it to the real backend where it blocks behind the holder.
class LockStatementSignalDatabase final : public bahamut::db::Database
{
public:
    explicit LockStatementSignalDatabase(bahamut::db::Database& inner)
    : inner_(inner)
    {
    }

    std::uint32_t Issued() const
    {
        return issued_.load();
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        if (query == "SELECT id FROM chara WHERE id = ? FOR UPDATE")
        {
            issued_.fetch_add(1);
        }
        return inner_.Execute(query, params);
    }

    std::string GetVersion() override
    {
        return inner_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return inner_.GetDriverVersion();
    }

private:
    bahamut::db::Database&     inner_;
    std::atomic<std::uint32_t> issued_{ 0 };
};

// Waits until `count` owners have issued the character-lock statement.
void WaitForLockStatements(const LockStatementSignalDatabase& signal, std::uint32_t count)
{
    for (int attempt = 0; attempt < 2000 && signal.Issued() < count; ++attempt)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    BAHAMUT_REQUIRE(signal.Issued() == count, "every Guildleve owner should issue the character-lock statement");
}

// Releases the lock holder on every exit path; declared after the owner futures so it runs before they join.
class ScopedLockRelease
{
public:
    explicit ScopedLockRelease(CharacterLockHolder& holder)
    : holder_(holder)
    {
    }

    ~ScopedLockRelease()
    {
        holder_.Release();
    }

    ScopedLockRelease(const ScopedLockRelease&)            = delete;
    ScopedLockRelease& operator=(const ScopedLockRelease&) = delete;

private:
    CharacterLockHolder& holder_;
};

template <typename Future>
bool StillBlocked(Future& future)
{
    // Bounded wait after the lock statement was issued: a lock-free owner would have returned by now.
    return future.wait_for(std::chrono::milliseconds(300)) == std::future_status::timeout;
}

// Forwards every statement to the real backend but reports one COMMIT as failed after it ran,
// which is the lost-acknowledgement case.
class LostCommitAcknowledgementDatabase final : public bahamut::db::Database
{
public:
    explicit LostCommitAcknowledgementDatabase(bahamut::db::Database& inner)
    : inner_(inner)
    {
    }

    void Arm()
    {
        armed_.store(true);
    }

    bool Fired() const
    {
        return fired_.load();
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& query, const std::vector<bahamut::db::BoundValue>& params) override
    {
        auto result = inner_.Execute(query, params);
        if (query == "COMMIT")
        {
            bool expected = true;
            if (armed_.compare_exchange_strong(expected, false))
            {
                fired_.store(true);
                return nullptr;
            }
        }
        return result;
    }

    std::string GetVersion() override
    {
        return inner_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return inner_.GetDriverVersion();
    }

private:
    bahamut::db::Database& inner_;
    std::atomic<bool>      armed_{ false };
    std::atomic<bool>      fired_{ false };
};

} // namespace

TEST_CASE("Database local Guildleve cleanup removes generated and consumed item instances", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    using namespace bahamut::map;
    // The run's character is a real TestChar, so TestChar::Cleanup is the teardown under test.
    auto                  chara        = bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(2, 0, "BahamutGlLocal"));
    std::uint32_t         otherId      = 0;
    std::uint64_t         otherItemId  = 0;
    std::uint64_t         outputItemId = 0;
    std::uint64_t         rewardItemId = 0;
    ScopedDatabaseCleanup otherCleanup([&]
                                       {
                                           if (otherId != 0)
                                           {
                                               CleanupCharacterAfterFailure(otherId);
                                           }
                                           if (otherItemId != 0)
                                           {
                                               (void)CleanupServerItem(otherItemId);
                                           }
                                           if (outputItemId != 0)
                                           {
                                               (void)CleanupServerItem(outputItemId);
                                           }
                                           if (rewardItemId != 0)
                                           {
                                               (void)CleanupServerItem(rewardItemId);
                                           }
                                       });
    BAHAMUT_REQUIRE(chara.CharacterId() != 0, "local Guildleve cleanup fixture should be created");
    const auto id = chara.CharacterId();
    otherId       = InsertGuildleveOtherCharacter();
    otherItemId   = SeedGuildleveOtherRows(otherId);
    SeedLocalGuildleveOffer(id);

    const auto       source      = MakeLocalGuildleveDefinition();
    const std::array definitions = { source };
    // One craft yields the whole objective, so the result is terminal-ready.
    const auto objective  = source.variants[kLocalOriginalPosition - 1].objectiveQuantity;
    auto       recipe     = MakeLocalGuildleveRecipe();
    recipe.resultQuantity = objective;

    const auto accepted = AcceptLocalGuildlevePublisherOffer(id, kLocalPublisherId, kLocalPackId, kLocalOriginalPosition, kLocalGuildleveId, kLocalOfferGeneration, 0, false, definitions);
    BAHAMUT_REQUIRE((accepted.applied && accepted.charged && accepted.journal.attempt.has_value()), "local Guildleve cleanup case should accept the offer");
    const auto reserved = ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, accepted.journal.attempt->generation, recipe, "7001", definitions);
    BAHAMUT_REQUIRE((reserved.applied && reserved.receipts.size() == 1), "local Guildleve cleanup case should reserve one craft");

    outputItemId             = ReserveFreeServerItemId();
    const auto       update  = MakeLocalCraftResult(reserved, recipe, source, objective);
    const std::array outputs = { MakeLocalAddItem(outputItemId, recipe.resultItemId, recipe.resultQuantity, 9) };
    const auto       saved   = bahamut::test::SaveLocalCraftResult(id, update, outputs);
    BAHAMUT_REQUIRE((saved.save.Succeeded() && saved.outcome == InventorySaveResult::Saved), "local Guildleve cleanup case should save the craft result");

    const auto ready = ReadLocalGuildleveCraftSnapshot(id, kLocalGuildleveId, definitions);
    BAHAMUT_REQUIRE((ready.applied && ready.journal.attempt.has_value() && ready.appraisalReady), "local Guildleve cleanup case should read the saved appraisal");
    rewardItemId = ReserveFreeServerItemId();
    const LocalGuildleveTerminalReceipt expected{ ready.commissionId, ready.journal, ready.firstGeneration, LocalGuildleveTerminalReceipt::Outcome::Delivered, ready.rewardItemId, ready.plannedRewardQuantity };
    const std::array                    grant      = { MakeLocalAddItem(rewardItemId, ready.rewardItemId, static_cast<std::uint32_t>(ready.plannedRewardQuantity), 10) };
    InventorySaveResult                 resultCode = InventorySaveResult::NotSaved;
    bool                                replayed   = false;
    const auto                          delivered  = SaveLocalGuildleveTerminal(id, expected, definitions, grant, resultCode, replayed);
    BAHAMUT_REQUIRE((delivered.Succeeded() && resultCode == InventorySaveResult::Saved && !replayed), "local Guildleve cleanup case should archive the terminal");

    BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_crafts", id) == 1 && CountRows("chara_quest_guildleve_local_appraisals", id) == 1 && CountRows("chara_quest_guildleve_local_terminals", id) == 1), "local Guildleve run should leave one craft, appraisal and terminal row");
    BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_history", id) == 1, "delivery should record one history row");

    // Delivery consumes the produced output; the instance row is then reachable only through the fixture's tracking.
    ExecuteQuery("DELETE FROM chara_inventory WHERE character_id = ? AND item_instance_id = ?", "local Guildleve output should leave the inventory", id, outputItemId);
    BAHAMUT_REQUIRE(CountItemInstances(outputItemId) == 1, "consumed output instance should still exist before teardown");
    // Inventory, acquisition and gather links are enumerated by TestChar itself; a consumed local output has none, so it is tracked explicitly.
    chara.TrackServerItemIdForCleanup(outputItemId);
    BAHAMUT_REQUIRE(chara.Cleanup(), "local Guildleve TestChar teardown should succeed");

    BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_crafts", id) == 0 && CountRows("chara_quest_guildleve_local_appraisals", id) == 0 && CountRows("chara_quest_guildleve_local_terminals", id) == 0), "teardown should remove the local craft, appraisal and terminal rows");
    BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_history", id) == 0, "teardown should remove the delivery history row");
    BAHAMUT_REQUIRE((CountItemInstances(outputItemId) == 0 && CountItemInstances(rewardItemId) == 0), "teardown should remove generated and consumed item instances");
    BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_crafts", otherId) == 1 && CountRows("chara_quest_guildleve_local_appraisals", otherId) == 1 && CountRows("chara_quest_guildleve_local_terminals", otherId) == 1), "teardown should preserve the unrelated character's local rows");
    BAHAMUT_REQUIRE((CountRows("chara_inventory", otherId) == 1 && CountItemInstances(otherItemId) == 1), "teardown should preserve the unrelated character's items");

    BAHAMUT_REQUIRE(CleanupCharacterFixture(otherId), "unrelated Guildleve character should be cleaned up");
    BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_crafts", otherId) == 0 && CountRows("chara_quest_guildleve_local_appraisals", otherId) == 0 && CountRows("chara_quest_guildleve_local_terminals", otherId) == 0), "fixture cleanup should remove local rows for any character");
    BAHAMUT_REQUIRE(CountItemInstances(otherItemId) == 0, "fixture cleanup should remove the unrelated character's item");
    otherCleanup.Release();
}

TEST_CASE("Database local Guildleve competing writers serialize on the character lock", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    using namespace bahamut::map;
    const auto            fixture = SeedDatabaseCharacterFixture();
    ScopedDatabaseCleanup fixtureCleanup([&fixture]
                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "local Guildleve serialization fixture should be created");
    const auto id = fixture->characterId;
    SeedLocalGuildleveOffer(id);

    const auto       source      = MakeLocalGuildleveDefinition();
    const std::array definitions = { source };
    const auto       recipe      = MakeLocalGuildleveRecipe();
    const auto       maximum     = source.variants[kLocalOriginalPosition - 1].numberOfAttempts;

    const auto accepted = AcceptLocalGuildlevePublisherOffer(id, kLocalPublisherId, kLocalPackId, kLocalOriginalPosition, kLocalGuildleveId, kLocalOfferGeneration, 0, false, definitions);
    BAHAMUT_REQUIRE((accepted.applied && accepted.charged && accepted.allowance == 7 && accepted.journal.attempt.has_value()), "local Guildleve serialization case should accept the offer");
    const auto generation = accepted.journal.attempt->generation;

    // Another connection holds the character lock, so each owner must queue behind lockGuildleveCharacter.

    SECTION("two competing reserves: exactly one spends the attempt")
    {
        const auto reserve = [&](std::string token)
        {
            return ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, generation, recipe, token, definitions);
        };
        CharacterLockHolder                         holder(id);
        LockStatementSignalDatabase                 signal(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&signal);
        std::future<LocalGuildleveCraftSnapshot>    firstFuture;
        std::future<LocalGuildleveCraftSnapshot>    secondFuture;
        ScopedLockRelease                           releaseOnExit(holder);
        firstFuture  = std::async(std::launch::async, reserve, std::string("8001"));
        secondFuture = std::async(std::launch::async, reserve, std::string("8002"));
        WaitForLockStatements(signal, 2);
        BAHAMUT_REQUIRE((StillBlocked(firstFuture) && StillBlocked(secondFuture)), "both reserves should wait for the character lock");
        BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_local_crafts", id) == 0, "no reserve should write before the lock is released");
        holder.Release();
        const auto first  = firstFuture.get();
        const auto second = secondFuture.get();
        BAHAMUT_REQUIRE(first.applied != second.applied, "exactly one competing reserve should apply");
        BAHAMUT_REQUIRE((!first.unknown && !second.unknown), "neither competing reserve should be unknown");
        const std::string winner = first.applied ? "8001" : "8002";
        BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_local_crafts", id) == 1, "one competing reserve should leave exactly one receipt");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_quest_guildleve_local_crafts WHERE character_id = ? AND outcome = 0 AND BINARY token = BINARY ?", "winning receipt should be queryable", id, winner) == 1, "the winning token should own the open receipt");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT attempts_remaining FROM chara_quest_guildleve_local WHERE character_id = ? AND quest_id = ?", "attempt counter should be queryable", id, kLocalGuildleveId) == maximum - 1, "exactly one attempt should be spent");
    }

    SECTION("reserve versus paid Retry: the stale reserve loses and the debit happens once")
    {
        const auto opening = ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, generation, recipe, "8101", definitions);
        BAHAMUT_REQUIRE(opening.applied, "local Guildleve Retry case should open a receipt");
        ExecuteQuery("UPDATE chara_quest_guildleve_local SET attempt_state = ?, attempts_remaining = ? WHERE character_id = ? AND quest_id = ?",
                     "local Guildleve Retry case should fail the attempt",
                     kLocalAttemptStateFailed,
                     kLocalFailedAttemptsLeft,
                     id,
                     kLocalGuildleveId);

        const auto retry = [&]
        {
            return AcceptLocalGuildlevePublisherOffer(id, kLocalPublisherId, kLocalPackId, kLocalOriginalPosition, kLocalGuildleveId, kLocalOfferGeneration, generation, true, definitions);
        };
        const auto staleReserve = [&]
        {
            return ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, generation, recipe, "8102", definitions);
        };
        CharacterLockHolder                            holder(id);
        LockStatementSignalDatabase                    signal(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall    installed(&signal);
        std::future<LocalGuildlevePublisherAcceptance> retryA;
        std::future<LocalGuildlevePublisherAcceptance> retryB;
        std::future<LocalGuildleveCraftSnapshot>       reserve;
        ScopedLockRelease                              releaseOnExit(holder);
        retryA  = std::async(std::launch::async, retry);
        retryB  = std::async(std::launch::async, retry);
        reserve = std::async(std::launch::async, staleReserve);
        WaitForLockStatements(signal, 3);
        BAHAMUT_REQUIRE((StillBlocked(retryA) && StillBlocked(retryB) && StillBlocked(reserve)), "Retry and reserve should wait for the character lock");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT allowance FROM chara_guildleve_allowance WHERE character_id = ?", "allowance should be queryable", id) == 7, "no Retry should debit before the lock is released");
        holder.Release();
        const auto firstRetry  = retryA.get();
        const auto secondRetry = retryB.get();
        const auto lost        = reserve.get();
        BAHAMUT_REQUIRE((firstRetry.applied && secondRetry.applied), "both Retry requests should resolve to the new Accepted attempt");
        BAHAMUT_REQUIRE(firstRetry.charged != secondRetry.charged, "exactly one Retry should be charged");
        BAHAMUT_REQUIRE((!lost.applied && !lost.unknown), "the reserve against the failed generation should lose");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT allowance FROM chara_guildleve_allowance WHERE character_id = ?", "allowance should be queryable", id) == 6, "acceptance and one Retry should debit the allowance exactly twice");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_quest_guildleve_local WHERE character_id = ? AND quest_id = ? AND attempt_generation = ? AND attempt_state = 0 AND attempts_remaining = ?", "retried attempt should be queryable", id, kLocalGuildleveId, generation + 1, maximum) == 1, "Retry should install one fresh Accepted generation");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_quest_guildleve_local_crafts WHERE character_id = ? AND outcome = 0", "open receipts should be queryable", id) == 0, "Retry should close the old open receipt");
        BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_local_crafts", id) == 1, "the losing reserve should leave no receipt");
    }

    BAHAMUT_REQUIRE(CleanupCharacterFixture(id), "local Guildleve serialization fixture should be cleaned up");
    BAHAMUT_REQUIRE((CleanupServerItem(fixture->normalServerItemId) && CleanupServerItem(fixture->keyServerItemId) && CleanupServerItem(fixture->bazaarServerItemId)), "seed items should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database local Guildleve reload after a lost save reply reads the stored appraisal", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    using namespace bahamut::map;
    const auto            fixture      = SeedDatabaseCharacterFixture();
    std::uint64_t         outputItemId = 0;
    ScopedDatabaseCleanup fixtureCleanup([&]
                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                             if (outputItemId != 0)
                                             {
                                                 (void)CleanupServerItem(outputItemId);
                                             }
                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "local Guildleve lost-save-reply fixture should be created");
    const auto id = fixture->characterId;
    SeedLocalGuildleveOffer(id);

    const auto       source      = MakeLocalGuildleveDefinition();
    const std::array definitions = { source };
    const auto       recipe      = MakeLocalGuildleveRecipe();
    const auto       accepted    = AcceptLocalGuildlevePublisherOffer(id, kLocalPublisherId, kLocalPackId, kLocalOriginalPosition, kLocalGuildleveId, kLocalOfferGeneration, 0, false, definitions);
    BAHAMUT_REQUIRE((accepted.applied && accepted.journal.attempt.has_value()), "local Guildleve lost-save-reply case should accept the offer");
    const auto reserved = ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, accepted.journal.attempt->generation, recipe, "9001", definitions);
    BAHAMUT_REQUIRE((reserved.applied && reserved.receipts.size() == 1), "local Guildleve lost-save-reply case should reserve one craft");

    outputItemId             = ReserveFreeServerItemId();
    const auto       update  = MakeLocalCraftResult(reserved, recipe, source, source.variants[kLocalOriginalPosition - 1].objectiveQuantity);
    const std::array outputs = { MakeLocalAddItem(outputItemId, recipe.resultItemId, recipe.resultQuantity, 9) };

    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    bool                fired      = false;
    {
        LostCommitAcknowledgementDatabase           lossy(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&lossy);
        lossy.Arm();
        const auto lost = bahamut::test::SaveLocalCraftResult(id, update, outputs);
        resultCode      = lost.outcome;
        fired           = lossy.Fired();
        BAHAMUT_REQUIRE(!lost.save.Succeeded(), "a lost save reply should not report success");
    }
    BAHAMUT_REQUIRE(fired, "the save reply should have been dropped");
    BAHAMUT_REQUIRE(resultCode == InventorySaveResult::Unknown, "a lost save reply should be unknown");

    // The statement ran, so the saved owner holds the result exactly once.
    const auto saved = ReadLocalGuildleveCraftSnapshot(id, kLocalGuildleveId, definitions);
    BAHAMUT_REQUIRE((saved.applied && saved.receipts.size() == 1), "reload should read the one saved receipt");
    BAHAMUT_REQUIRE((saved.receipts.front().outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded && saved.receipts.front().outputQuantity == recipe.resultQuantity && saved.receipts.front().finalQuality == 36.75), "reload should read the saved result");
    BAHAMUT_REQUIRE((saved.appraisalReady && saved.appraisalRating == 7), "reload should read the stored appraisal");
    BAHAMUT_REQUIRE(CountRows("chara_quest_guildleve_local_appraisals", id) == 1, "the lost-reply save should store one appraisal");
    BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_inventory WHERE character_id = ? AND item_instance_id = ?", "output row should be queryable", id, outputItemId) == 1, "the lost-reply save should store the output once");

    // Replaying the same result is refused and grants nothing more.
    const auto replay = bahamut::test::SaveLocalCraftResult(id, update, outputs);
    BAHAMUT_REQUIRE((!replay.save.Succeeded() && replay.outcome == InventorySaveResult::NotSaved), "a replayed result should be refused");
    BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_appraisals", id) == 1 && CountItemInstances(outputItemId) == 1), "a replayed result should not duplicate the appraisal or output");

    BAHAMUT_REQUIRE(CleanupCharacterFixture(id), "local Guildleve lost-save-reply fixture should be cleaned up");
    BAHAMUT_REQUIRE(CountItemInstances(outputItemId) == 0, "the lost-save-reply output instance should be cleaned up");
    BAHAMUT_REQUIRE((CleanupServerItem(fixture->normalServerItemId) && CleanupServerItem(fixture->keyServerItemId) && CleanupServerItem(fixture->bazaarServerItemId)), "seed items should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database local Guildleve delivery after a lost save reply keeps the frozen reward and roll", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    using namespace bahamut::map;
    const auto            fixture      = SeedDatabaseCharacterFixture();
    std::uint64_t         outputItemId = 0;
    std::uint64_t         rewardItemId = 0;
    ScopedDatabaseCleanup fixtureCleanup([&]
                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                             if (outputItemId != 0)
                                             {
                                                 (void)CleanupServerItem(outputItemId);
                                             }
                                             if (rewardItemId != 0)
                                             {
                                                 (void)CleanupServerItem(rewardItemId);
                                             }
                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "local Guildleve lost-delivery-reply fixture should be created");
    const auto id = fixture->characterId;
    SeedLocalGuildleveOffer(id);

    const auto       source      = MakeLocalGuildleveDefinition();
    const std::array definitions = { source };
    // One craft yields the whole objective, so the result is terminal-ready.
    const auto& variant   = source.variants[kLocalOriginalPosition - 1];
    auto        recipe    = MakeLocalGuildleveRecipe();
    recipe.resultQuantity = variant.objectiveQuantity;

    const auto accepted = AcceptLocalGuildlevePublisherOffer(id, kLocalPublisherId, kLocalPackId, kLocalOriginalPosition, kLocalGuildleveId, kLocalOfferGeneration, 0, false, definitions);
    BAHAMUT_REQUIRE((accepted.applied && accepted.journal.attempt.has_value()), "local Guildleve lost-delivery-reply case should accept the offer");
    const auto reserved = ReserveLocalGuildleveCraft(id, kLocalGuildleveId, kLocalOriginalPosition, accepted.journal.attempt->generation, recipe, "9101", definitions);
    BAHAMUT_REQUIRE((reserved.applied && reserved.receipts.size() == 1), "local Guildleve lost-delivery-reply case should reserve one craft");

    // Quality 1000 at multiplier 1.5 appraises at 300, which takes the extra-reward roll; a draw of 0 selects it.
    outputItemId               = ReserveFreeServerItemId();
    auto update                = MakeLocalCraftResult(reserved, recipe, source, variant.objectiveQuantity);
    update.finalQuality        = 1000.0;
    update.appraisalMultiplier = 1.5;
    update.extraRewardDraw     = []
    {
        return std::uint32_t{ 0 };
    };
    const std::array outputs = { MakeLocalAddItem(outputItemId, recipe.resultItemId, recipe.resultQuantity, 9) };
    const auto       crafted = bahamut::test::SaveLocalCraftResult(id, update, outputs);
    BAHAMUT_REQUIRE((crafted.save.Succeeded() && crafted.outcome == InventorySaveResult::Saved), "local Guildleve lost-delivery-reply case should save the craft result");

    const auto ready = ReadLocalGuildleveCraftSnapshot(id, kLocalGuildleveId, definitions);
    BAHAMUT_REQUIRE((ready.applied && ready.journal.attempt.has_value() && ready.appraisalReady && ready.rewardFrozen), "the saved result should freeze the reward");
    BAHAMUT_REQUIRE((ready.appraisalRating == 300 && ready.extraRewardSelected == std::optional<bool>{ true }), "the saved result should store the rating and the roll");
    BAHAMUT_REQUIRE((ready.rewardItemId == variant.rewardItemId && ready.rewardQuantity == variant.rewardQuantity && ready.plannedRewardQuantity == 3ULL * variant.rewardQuantity), "the stored roll should plan three reward units per frozen unit");

    rewardItemId = ReserveFreeServerItemId();
    const LocalGuildleveTerminalReceipt expected{ ready.commissionId, ready.journal, ready.firstGeneration, LocalGuildleveTerminalReceipt::Outcome::Delivered, ready.rewardItemId, ready.plannedRewardQuantity };
    const std::array                    grant      = { MakeLocalAddItem(rewardItemId, ready.rewardItemId, static_cast<std::uint32_t>(ready.plannedRewardQuantity), 10) };
    InventorySaveResult                 resultCode = InventorySaveResult::NotSaved;
    bool                                replayed   = false;
    bool                                fired      = false;
    {
        LostCommitAcknowledgementDatabase           lossy(bahamut::db::GetDatabase());
        bahamut::db::testing::ScopedDatabaseInstall installed(&lossy);
        lossy.Arm();
        const auto lost = SaveLocalGuildleveTerminal(id, expected, definitions, grant, resultCode, replayed);
        fired           = lossy.Fired();
        BAHAMUT_REQUIRE(!lost.Succeeded(), "a lost delivery reply should not report success");
    }
    BAHAMUT_REQUIRE(fired, "the delivery reply should have been dropped");
    BAHAMUT_REQUIRE(resultCode == InventorySaveResult::Unknown, "a lost delivery reply should be unknown");

    // The statements ran, so the archive holds the frozen reward and the rolled quantity exactly once.
    const auto deliveredOnce = [&](std::string_view when)
    {
        CAPTURE(when);
        std::optional<LocalGuildleveTerminalReceipt> archived;
        BAHAMUT_REQUIRE((ReadLocalGuildleveTerminalReceipt(id, expected.commissionId, definitions, archived) && archived.has_value()), "the delivery should be archived");
        BAHAMUT_REQUIRE((archived->outcome == LocalGuildleveTerminalReceipt::Outcome::Delivered && archived->rewardItemId == ready.rewardItemId && archived->rewardQuantity == ready.plannedRewardQuantity), "the archive should keep the frozen reward and rolled quantity");
        BAHAMUT_REQUIRE((CountRows("chara_quest_guildleve_local_terminals", id) == 1 && CountRows("chara_quest_guildleve_local", id) == 0 && CountRows("chara_quest_guildleve_history", id) == 1), "the delivery should leave one terminal and history row and no live journal row");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_quest_guildleve_local_appraisals WHERE character_id = ? AND appraisal_increment = 300 AND reward_item_id = ? AND reward_quantity = ? AND extra_reward_selected = 1", "stored appraisal should be queryable", id, variant.rewardItemId, variant.rewardQuantity) == 1, "the stored appraisal should keep the frozen reward and roll");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT COUNT(*) FROM chara_inventory WHERE character_id = ? AND item_instance_id = ?", "reward row should be queryable", id, rewardItemId) == 1, "the delivery should store the reward row once");
        BAHAMUT_REQUIRE(QueryUInt32Scalar("SELECT quantity FROM item_instances WHERE id = ?", "reward quantity should be queryable", rewardItemId) == ready.plannedRewardQuantity, "the delivery should grant the rolled quantity once");
    };
    deliveredOnce("after the lost reply");

    // Retrying the same delivery reports a replay and grants nothing more.
    const auto retry = SaveLocalGuildleveTerminal(id, expected, definitions, grant, resultCode, replayed);
    BAHAMUT_REQUIRE((retry.Succeeded() && resultCode == InventorySaveResult::Saved && replayed), "a retried delivery should replay the archive");
    deliveredOnce("after the retry");

    BAHAMUT_REQUIRE(CleanupCharacterFixture(id), "local Guildleve lost-delivery-reply fixture should be cleaned up");
    BAHAMUT_REQUIRE((CountItemInstances(outputItemId) == 0 && CountItemInstances(rewardItemId) == 0), "the output and reward instances should be cleaned up");
    BAHAMUT_REQUIRE((CleanupServerItem(fixture->normalServerItemId) && CleanupServerItem(fixture->keyServerItemId) && CleanupServerItem(fixture->bazaarServerItemId)), "seed items should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database server item id floor reclaims an orphan item id", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    std::optional<SeededCharacterFixture> fixture = SeedDatabaseCharacterFixture();
    ScopedDatabaseCleanup                 fixtureCleanup([&fixture]
                                                         {
                                             if (fixture)
                                             {
                                                 CleanupCharacterAfterFailure(fixture->characterId);
                                                 (void)CleanupServerItem(fixture->normalServerItemId);
                                                 (void)CleanupServerItem(fixture->keyServerItemId);
                                                 (void)CleanupServerItem(fixture->bazaarServerItemId);
                                             }
                                                         });
    BAHAMUT_REQUIRE(fixture.has_value(), "database orphan-reclaim fixture should be created");

    const std::uint64_t namespaceBase =
        static_cast<std::uint64_t>(fixture->characterId) << 32;
    const std::uint64_t   orphanServerItemId = namespaceBase + 1ULL;
    ScopedDatabaseCleanup orphanCleanup([&]
                                        {
                                            (void)CleanupServerItem(orphanServerItemId);
                                        });
    ExecuteQuery(
        "INSERT INTO item_instances (id, item_id, quantity, quality) VALUES (?, 6099, 1, 0)",
        "database orphan-reclaim fixture should insert orphaned server item",
        orphanServerItemId);

    bahamut::map::CharacterLoadResult result =
        bahamut::map::LoadCharacterCore(fixture->characterId);

    BAHAMUT_REQUIRE(result.Succeeded(), result.dbStatus.message);
    BAHAMUT_REQUIRE(result.character.has_value(), "database orphan-reclaim character should load");
    BAHAMUT_REQUIRE(result.character->nextGeneratedServerItemIdFloor == orphanServerItemId + 1ULL, "generated id floor should seed one past the persisted orphan id");

    const bool cleanupSucceeded = CleanupServerItem(orphanServerItemId) && CleanupCharacterFixture(fixture->characterId);
    BAHAMUT_REQUIRE(cleanupSucceeded, "database orphan-reclaim fixture should be cleaned up");
    fixtureCleanup.Release();
    orphanCleanup.Release();
}

TEST_CASE("Database make character repository persists the new character rows", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             CleanupCharacterAfterFailure(kSeedMakeCharacterId);
                                             CleanupNamedCharactersAfterFailure(kSeedMakeCharacterName);
                                         });
    {
        INFO("database make-character reservation fixture should be created");
        SeedMakeCharacterReservation();
    }

    std::optional<bahamut::protocol::lobby::CharaInfo> charaInfo = MakeDatabaseCreateCharaInfo();
    BAHAMUT_REQUIRE(charaInfo.has_value(), "database make-character CharaInfo should be source-shaped");

    std::optional<std::uint64_t> expectedHotbarRows = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM actions WHERE class_job = ? AND level = 1",
        "database make-character should count default actions",
        charaInfo->currentClass);
    BAHAMUT_REQUIRE(expectedHotbarRows.has_value(), "database make-character default action count should be numeric");
    if (*expectedHotbarRows == 0)
    {
        expectedHotbarRows = static_cast<std::uint64_t>(
            bahamut::lobby::GetLevelOneDefaultActionIdsForClass(charaInfo->currentClass).size());
    }

    const bool sharedLinkshellEnabled =
        bahamut::settings::Contains("lobby.SHARED_LINKSHELL_ENABLED") &&
        bahamut::settings::Get<bool>("lobby.SHARED_LINKSHELL_ENABLED");
    const std::string sharedLinkshellKey =
        sharedLinkshellEnabled ? bahamut::settings::Get<std::string>("lobby.SHARED_LINKSHELL_KEY") : std::string();
    const std::optional<std::uint64_t> sharedLinkshellsBefore = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM linkshells WHERE policy_key = ?",
        "database make-character should count shared linkshells",
        sharedLinkshellKey);

    ScopedDatabaseCleanup linkshellCleanup([&]
                                           {
                                               if (sharedLinkshellEnabled && sharedLinkshellsBefore.value_or(1) == 0)
                                               {
                                                   CleanupCharacterAfterFailure(kSeedMakeCharacterId);
                                                   (void)bahamut::db::PreparedStmt("DELETE FROM linkshells WHERE policy_key = ?", sharedLinkshellKey);
                                               }
                                           });

    bahamut::lobby::LobbyCharaMakeResult made = bahamut::lobby::MakeCharacter(
        kSeedMakeCharacterUserId,
        kSeedMakeCharacterId,
        *charaInfo);

    BAHAMUT_REQUIRE(made.Succeeded(), made.dbStatus.message);
    BAHAMUT_REQUIRE(made.rowsAffected >= 5, "database make-character should affect the sourced base row groups");

    std::unique_ptr<bahamut::db::ResultSet> characterRows = bahamut::db::PreparedStmt(
        "SELECT state, current_zone_id, guardian, birth_day, birth_month, initial_town, tribe "
        "FROM chara WHERE id = ?",
        kSeedMakeCharacterId);
    BAHAMUT_REQUIRE(characterRows != nullptr, "database make-character row query should succeed");

    if (characterRows != nullptr && characterRows->Next())
    {
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("state") == 2, "database make-character should activate the reserved character");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("current_zone_id") == charaInfo->zoneId, "database make-character should persist initial zone");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("guardian") == charaInfo->guardian, "database make-character should persist guardian");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("birth_day") == charaInfo->birthDay, "database make-character should persist birth day");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("birth_month") == charaInfo->birthMonth, "database make-character should persist birth month");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("initial_town") == charaInfo->initialTown, "database make-character should persist initial town");
        BAHAMUT_REQUIRE(characterRows->Get<std::uint32_t>("tribe") == charaInfo->tribe, "database make-character should persist tribe");
    }
    else
    {
        BAHAMUT_REQUIRE(false, "database make-character should keep one character row");
    }

    std::optional<std::uint64_t> appearanceRows = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara_appearance WHERE character_id = ? AND main_hand = ?",
        "database make-character should count appearance rows",
        kSeedMakeCharacterId,
        charaInfo->weapon1);
    std::optional<std::uint32_t> classLevel = QueryUInt32Scalar(
        "SELECT cnj FROM chara_class_levels WHERE character_id = ?",
        "database make-character should select class level",
        kSeedMakeCharacterId);
    std::optional<std::uint64_t> classExpRows = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara_class_exp WHERE character_id = ?",
        "database make-character should count class experience rows",
        kSeedMakeCharacterId);
    std::optional<std::uint32_t> mainSkill = QueryUInt32Scalar(
        "SELECT main_skill FROM chara_parametersave WHERE character_id = ?",
        "database make-character should select main skill",
        kSeedMakeCharacterId);
    std::optional<std::uint64_t> hotbarRows = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara_hotbar WHERE character_id = ? AND class_id = ?",
        "database make-character should count hotbar rows",
        kSeedMakeCharacterId,
        charaInfo->currentClass);

    BAHAMUT_REQUIRE((appearanceRows.has_value() && *appearanceRows == 1), "database make-character should insert one appearance row");
    BAHAMUT_REQUIRE((classLevel.has_value() && *classLevel == 1), "database make-character should set the active class to level one");
    BAHAMUT_REQUIRE((classExpRows.has_value() && *classExpRows == 1), "database make-character should insert one class experience row");
    BAHAMUT_REQUIRE((mainSkill.has_value() && *mainSkill == charaInfo->currentClass), "database make-character should persist active main skill");
    BAHAMUT_REQUIRE((hotbarRows.has_value() && *hotbarRows == *expectedHotbarRows), "database make-character should mirror default action count into hotbar rows");

    std::optional<std::uint64_t> sharedMemberships = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara_linkshells "
        "JOIN linkshells ON linkshells.id = chara_linkshells.linkshell_id "
        "WHERE chara_linkshells.character_id = ? AND linkshells.policy_key = ? "
        "AND chara_linkshells.`rank` = ?",
        "database make-character should count shared linkshell memberships",
        kSeedMakeCharacterId,
        sharedLinkshellKey,
        static_cast<std::uint32_t>(bahamut::social::kLinkshellRankMember));
    BAHAMUT_REQUIRE((sharedMemberships.has_value() && *sharedMemberships == (sharedLinkshellEnabled ? 1U : 0U)), "database make-character should enroll the character in the shared linkshell when enabled");

    const bool cleanupSucceeded = CleanupMakeCharacterFixture();
    if (sharedLinkshellEnabled && sharedLinkshellsBefore.value_or(1) == 0)
    {
        ExecuteQuery(
            "DELETE FROM linkshells WHERE policy_key = ?",
            "database make-character fixture should delete the shared linkshell it created",
            sharedLinkshellKey);
    }
    BAHAMUT_REQUIRE(cleanupSucceeded, "database make-character fixture should be cleaned up");
    fixtureCleanup.Release();
    linkshellCleanup.Release();
}

TEST_CASE("Database make character only finishes the account's own reservation", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    // The GM level variant carries its own state guard.
    bahamut::settings::Set("lobby.NEW_CHARACTER_GM_LEVEL_5", false);
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             CleanupCharacterAfterFailure(kSeedMakeCharacterId);
                                             CleanupNamedCharactersAfterFailure(kSeedMakeCharacterName);
                                         });
    SeedMakeCharacterReservation();

    bahamut::lobby::LobbyReservedCharacterResult reserved =
        bahamut::lobby::GetReservedCharacter(kSeedMakeCharacterUserId, kSeedMakeCharacterId);
    BAHAMUT_REQUIRE(reserved.Succeeded(), "database reservation lookup should find the account's reserved row");
    BAHAMUT_REQUIRE((reserved.characterId == kSeedMakeCharacterId && reserved.slot == 13 && reserved.worldId == kSeedMakeCharacterServerId && reserved.name == kSeedMakeCharacterName), "database reservation lookup should return the stored row");
    BAHAMUT_REQUIRE(
        bahamut::lobby::GetReservedCharacter(kSeedMakeCharacterUserId + 1, kSeedMakeCharacterId).error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound,
        "database reservation lookup should refuse another account");

    ExecuteQuery(
        "UPDATE chara SET state = 2 WHERE id = ?",
        "database make-character fixture should activate the row",
        kSeedMakeCharacterId);
    BAHAMUT_REQUIRE(
        bahamut::lobby::GetReservedCharacter(kSeedMakeCharacterUserId, kSeedMakeCharacterId).error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound,
        "database reservation lookup should refuse a finished character");

    std::optional<bahamut::protocol::lobby::CharaInfo> charaInfo = MakeDatabaseCreateCharaInfo();
    BAHAMUT_REQUIRE(charaInfo.has_value(), "database make-character CharaInfo should be source-shaped");

    bahamut::lobby::LobbyCharaMakeResult made = bahamut::lobby::MakeCharacter(
        kSeedMakeCharacterUserId,
        kSeedMakeCharacterId,
        *charaInfo);
    BAHAMUT_REQUIRE(made.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "database make-character should refuse a finished character");

    std::optional<std::uint64_t> untouchedRows = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara WHERE id = ? AND current_zone_id = 0 AND initial_town = 0 AND tribe = 0 "
        "AND birth_day = 0 AND birth_month = 0",
        "database make-character should count untouched rows",
        kSeedMakeCharacterId);
    BAHAMUT_REQUIRE((untouchedRows.has_value() && *untouchedRows == 1), "database make-character should leave a finished character unchanged");

    BAHAMUT_REQUIRE(CleanupMakeCharacterFixture(), "database make-character fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database reserve character name enforces name uniqueness", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             (void)CleanupReserveUniquenessFixture();
                                         });
    BAHAMUT_REQUIRE(CleanupReserveUniquenessFixture(), "database reserve-uniqueness fixture should start clean");

    ExecuteQuery(
        "INSERT INTO chara (id, account_id, slot, server_id, name, state) "
        "VALUES (?, ?, 15, ?, ?, 2)",
        "database reserve-uniqueness fixture should insert owning character",
        kSeedReserveUniqueOwnerCharacterId,
        kSeedReserveUniqueOwnerUserId,
        kSeedReserveUniqueServerId,
        std::string(kSeedReserveUniqueName));

    bahamut::lobby::LobbyCharacterReserveResult reserved = bahamut::lobby::ReserveCharacter(
        kSeedReserveUniqueRivalUserId,
        15,
        kSeedReserveUniqueServerId,
        kSeedReserveUniqueName);
    BAHAMUT_REQUIRE(reserved.error == bahamut::lobby::LobbyCharaMakeQueryError::NameTaken, "database reserve should reject a rival-owned name as NameTaken");
    BAHAMUT_REQUIRE(reserved.characterId == 0, "database reserve rejection should not create a character row");

    std::optional<std::uint64_t> nameRowCount = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM chara WHERE server_id = ? AND name = ?",
        "database reserve-uniqueness should count rows for the contested name",
        kSeedReserveUniqueServerId,
        std::string(kSeedReserveUniqueName));
    BAHAMUT_REQUIRE((nameRowCount.has_value() && *nameRowCount == 1), "database reserve rejection should leave exactly the owning row");

    std::unique_ptr<bahamut::db::ResultSet> duplicate = bahamut::db::PreparedStmt(
        "INSERT INTO chara (account_id, slot, server_id, name, state) "
        "VALUES (?, 16, ?, ?, 2)",
        kSeedReserveUniqueRivalUserId,
        kSeedReserveUniqueServerId,
        std::string(kSeedReserveUniqueName));
    BAHAMUT_REQUIRE(duplicate == nullptr, "database duplicate-name INSERT should fail against the unique index");
    BAHAMUT_REQUIRE(bahamut::db::LastErrorNumber() == kDuplicateKeyErrorNumber, "database duplicate-name INSERT should report MySQL error 1062");

    bool cleanupSucceeded = CleanupReserveUniquenessFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database reserve-uniqueness fixture should be cleaned up");
    fixtureCleanup.Release();
}

// Seed rows for the delete test: table, extra columns after character_id, and their values.
struct DeleteSeedRow
{
    const char* table;
    const char* columns;
    const char* values;
};

constexpr DeleteSeedRow kDeleteSeedRows[] = {
    { "chara_achievements", "achievement_id", "1" },
    { "chara_aetherytes", "aetheryte_id", "1" },
    { "chara_airship_bookings",
      "booking_id, version, last_operation_id, last_operation_kind, state, booked_utc_ms, departure_utc_ms, updated_utc_ms, "
      "origin_zone_id, attendant_actor_class_id, destination_zone_id, destination_choice, departure_scene, arrival_scene, "
      "destination_x, destination_y, destination_z, destination_rotation, highest_class_level, quoted_gil_fare, payment_kind, "
      "payment_package_id, payment_item_id, payment_amount, payment_format_version, payment_parts",
      "'0123456789abcdef0123456789abcdef', 1, 'fedcba9876543210fedcba9876543210', 1, 1, 1, 1, 1, 1, 1, 1, 1, 'seed', 'seed', "
      "0, 0, 0, 0, 1, 2500, 0, 99, 1000001, 2500, 1, '[]'" },
    { "chara_appearance",
      "base_id, skin_color, hair_style, hair_color, hair_variation, eye_color, face_features, main_hand, off_hand, "
      "head, body, hands, legs, feet, waist",
      "1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1" },
    { "chara_armoire", "item_id", "8013501" },
    { "chara_chocobo", "", "" },
    { "chara_class_exp", "", "" },
    { "chara_class_levels", "", "" },
    { "chara_commands", "command_id", "1" },
    { "chara_companion", "", "" },
    { "chara_custom_attributes", "class_id", "1" },
    { "chara_faction_credits", "faction_id, credits", "1, 10" },
    { "chara_guildleve_allowance", "", "" },
    { "chara_guildleve_offer", "publisher_id, category, slot, guildleve_id, generation", "1, 0, 0, 1, 1" },
    { "chara_guildleve_offer_cycle", "publisher_id, category, last_boundary_utc", "1, 0, 0" },
    { "chara_hotbar", "class_id, hotbar_slot, command_id", "1, 1, 1" },
    { "chara_jail", "zone_id", "1" },
    { "chara_linkshells", "linkshell_id", "1" },
    { "chara_npc_linkshells", "npc_linkshell_id", "1" },
    { "chara_parametersave", "hp, mp, main_skill", "1, 1, 1" },
    { "chara_quest_completed", "quest_id", "1" },
    { "chara_quest_guildleve_evidence", "guildleve_id, attempt_count, stage_index", "1, 1, 1" },
    { "chara_quest_guildleve_gather_action",
      "guildleve_id, attempt_count, dol_session_id, step_sequence, source_actor_id, gathering_point_id, aim_slot, action_mode, "
      "item_id, quantity, quality",
      "1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0" },
    { "chara_quest_guildleve_history", "guildleve_id", "1" },
    { "chara_quest_guildleve_item_acquisition", "guildleve_id, attempt_count, battle_npc_id, aim_slot, item_id", "1, 1, 1, 0, 1" },
    { "chara_quest_guildleve_local", "slot, quest_id", "1, 1" },
    { "chara_quest_guildleve_local_appraisals",
      "commission_id, guildleve_id, variant, attempt_generation, craft_sequence, appraisal_increment, reward_item_id, "
      "reward_quantity",
      "1, 1, 1, 1, 1, 0, 0, 0" },
    { "chara_quest_guildleve_local_crafts", "guildleve_id, variant, attempt_generation, craft_sequence, recipe_id, token, outcome", "1, 1, 1, 1, 1, '1', 0" },
    // commission_id is the table's whole key, so it takes a value no other fixture uses.
    { "chara_quest_guildleve_local_terminals",
      "commission_id, slot, quest_id, abandoned, completed, variant, first_attempt_generation, attempt_generation, "
      "attempt_state, attempts_remaining, terminal_outcome, reward_item_id, reward_quantity",
      "4294967000, 0, 1, 0, 0, 1, 1, 1, 2, 0, 0, 0, 0" },
    { "chara_quest_guildleve_regional", "slot, guildleve_id", "1, 1" },
    { "chara_quest_scenario", "slot, quest_id", "1, 1" },
    { "chara_retainers", "retainer_id", "1" },
    { "chara_status_effects", "status_id, magnitude, duration, tick, tier, extra", "1, 1, 1, 1, 1, 1" },
    { "chara_timers", "", "" },
    { "chara_vars", "name", "'seed'" },
};

constexpr std::uint64_t DeleteSeedItemBase(std::uint32_t characterId)
{
    return static_cast<std::uint64_t>(characterId) << 32;
}

bool CleanupDeleteCharacterFixture()
{
    bool succeeded = true;
    for (const DeleteSeedRow& row : kDeleteSeedRows)
    {
        succeeded = (bahamut::db::PreparedStmt(std::string("DELETE FROM ") + row.table + " WHERE character_id = ? OR character_id = ?", kSeedDeleteCharacterId, kSeedDeleteOtherCharacterId) != nullptr) &&
                    succeeded;
    }

    for (const char* table : { "chara_inventory", "chara_inventory_equipment", "world_admission_credentials" })
    {
        succeeded = (bahamut::db::PreparedStmt(std::string("DELETE FROM ") + table + " WHERE character_id = ? OR character_id = ?", kSeedDeleteCharacterId, kSeedDeleteOtherCharacterId) != nullptr) &&
                    succeeded;
    }

    for (const char* table : { "chara_friend_list", "chara_blacklist" })
    {
        succeeded = (bahamut::db::PreparedStmt(std::string("DELETE FROM ") + table +
                                                   " WHERE character_id IN (?, ?) OR target_character_id IN (?, ?)",
                                               kSeedDeleteCharacterId,
                                               kSeedDeleteOtherCharacterId,
                                               kSeedDeleteCharacterId,
                                               kSeedDeleteOtherCharacterId) != nullptr) &&
                    succeeded;
    }

    for (const char* tableAndColumn : { "item_instances id", "item_instance_modifiers item_instance_id", "item_instance_dealing item_instance_id" })
    {
        const std::string spec(tableAndColumn);
        const std::size_t space  = spec.find(' ');
        const std::string table  = spec.substr(0, space);
        const std::string column = spec.substr(space + 1);
        succeeded                = (bahamut::db::PreparedStmt("DELETE FROM " + table + " WHERE " + column + " BETWEEN ? AND ? OR " + column + " BETWEEN ? AND ?", DeleteSeedItemBase(kSeedDeleteCharacterId), DeleteSeedItemBase(kSeedDeleteCharacterId) + 0xFFFFFFFFULL, DeleteSeedItemBase(kSeedDeleteOtherCharacterId), DeleteSeedItemBase(kSeedDeleteOtherCharacterId) + 0xFFFFFFFFULL) != nullptr) &&
                                   succeeded;
    }

    succeeded = (bahamut::db::PreparedStmt("DELETE FROM linkshells WHERE name = ?", std::string(kSeedDeleteLinkshellName)) != nullptr) &&
                succeeded;
    succeeded = (bahamut::db::PreparedStmt("DELETE FROM chara WHERE id IN (?, ?) OR account_id = ? OR (server_id = ? AND name IN (?, ?))", kSeedDeleteCharacterId, kSeedDeleteOtherCharacterId, kSeedDeleteUserId, kSeedDeleteServerId, std::string(kSeedDeleteCharacterName), std::string(kSeedDeleteOtherName)) != nullptr) &&
                succeeded;
    succeeded = (bahamut::db::PreparedStmt("DELETE FROM servers WHERE id = ?", kSeedDeleteServerId) != nullptr) &&
                succeeded;
    succeeded = (bahamut::db::PreparedStmt("DELETE FROM accounts WHERE id = ? OR username = ?", kSeedDeleteUserId, std::string(kSeedDeleteUserName)) != nullptr) &&
                succeeded;

    return succeeded;
}

void SeedDeleteCharacterFixture()
{
    REQUIRE(CleanupDeleteCharacterFixture());

    const std::uint64_t itemA = DeleteSeedItemBase(kSeedDeleteCharacterId) + 1;
    const std::uint64_t itemB = DeleteSeedItemBase(kSeedDeleteCharacterId) + 2;
    const std::uint64_t itemC = DeleteSeedItemBase(kSeedDeleteCharacterId) + 3;

    ExecuteQuery(
        "INSERT INTO accounts (id, username, password_hash) "
        "VALUES (?, ?, "
        "'$argon2id$v=19$m=65536,t=3,p=1$AAAAAAAAAAAAAAAAAAAAAA"
        "$AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA')",
        "database delete fixture should insert account row",
        kSeedDeleteUserId,
        std::string(kSeedDeleteUserName));
    ExecuteQuery(
        "INSERT INTO servers "
        "(id, name, address, port, list_position, character_count, max_characters, is_active) "
        "VALUES (?, 'BahamutDeleteWorld', '127.0.0.1', 55004, 32000, 2, 5000, 1)",
        "database delete fixture should insert server row",
        kSeedDeleteServerId);
    ExecuteQuery(
        "INSERT INTO chara (id, account_id, slot, server_id, name, state) VALUES (?, ?, 1, ?, ?, 2)",
        "database delete fixture should insert the doomed character",
        kSeedDeleteCharacterId,
        kSeedDeleteUserId,
        kSeedDeleteServerId,
        std::string(kSeedDeleteCharacterName));
    ExecuteQuery(
        "INSERT INTO chara (id, account_id, slot, server_id, name, state) VALUES (?, ?, 2, ?, ?, 2)",
        "database delete fixture should insert the bystander character",
        kSeedDeleteOtherCharacterId,
        kSeedDeleteUserId,
        kSeedDeleteServerId,
        std::string(kSeedDeleteOtherName));

    for (const DeleteSeedRow& row : kDeleteSeedRows)
    {
        const std::string columns = std::string(row.columns).empty() ? "" : std::string(", ") + row.columns;
        const std::string values  = std::string(row.values).empty() ? "" : std::string(", ") + row.values;
        ExecuteQuery(
            std::string("INSERT INTO ") + row.table + " (character_id" + columns +
                ") VALUES (?" + values + ")",
            "database delete fixture should insert a character table row",
            kSeedDeleteCharacterId);
    }

    ExecuteQuery(
        "INSERT INTO world_admission_credentials "
        "(character_id, session_key_hash, account_id, server_id, channel, issued_at, expires_at) "
        "VALUES (?, UNHEX(REPEAT('AB', 32)), ?, ?, 1, NOW(6), DATE_ADD(NOW(6), INTERVAL 1 DAY))",
        "database delete fixture should insert an admission credential",
        kSeedDeleteCharacterId,
        kSeedDeleteUserId,
        kSeedDeleteServerId);

    // itemA: inventory only, itemB: equipment only, itemC: shared with the bystander.
    for (const std::uint64_t item : { itemA, itemB, itemC })
    {
        ExecuteQuery(
            "INSERT INTO item_instances (id, item_id, quantity, quality) VALUES (?, 1, 1, 0)",
            "database delete fixture should insert an item",
            item);
        ExecuteQuery(
            "INSERT INTO item_instance_modifiers (item_instance_id) VALUES (?)",
            "database delete fixture should insert item modifiers",
            item);
        ExecuteQuery(
            "INSERT INTO item_instance_dealing (item_instance_id) VALUES (?)",
            "database delete fixture should insert item dealing",
            item);
    }

    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) VALUES (?, ?, 0, 0)",
        "database delete fixture should insert inventory row A",
        kSeedDeleteCharacterId,
        itemA);
    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) VALUES (?, ?, 0, 1)",
        "database delete fixture should insert inventory row C",
        kSeedDeleteCharacterId,
        itemC);
    ExecuteQuery(
        "INSERT INTO chara_inventory (character_id, item_instance_id, item_package, slot) VALUES (?, ?, 0, 0)",
        "database delete fixture should insert the bystander inventory row",
        kSeedDeleteOtherCharacterId,
        itemC);
    ExecuteQuery(
        "INSERT INTO chara_inventory_equipment (character_id, class_id, equip_slot, item_instance_id) "
        "VALUES (?, 1, 1, ?)",
        "database delete fixture should insert the equipment row",
        kSeedDeleteCharacterId,
        itemB);
    ExecuteQuery(
        "INSERT INTO chara_friend_list (character_id, slot, name, target_character_id) VALUES (?, 1, 'Other', ?)",
        "database delete fixture should insert the doomed friend row",
        kSeedDeleteCharacterId,
        kSeedDeleteOtherCharacterId);
    ExecuteQuery(
        "INSERT INTO chara_friend_list (character_id, slot, name, target_character_id) VALUES (?, 1, 'Seed', ?)",
        "database delete fixture should insert the bystander friend row",
        kSeedDeleteOtherCharacterId,
        kSeedDeleteCharacterId);
    ExecuteQuery(
        "INSERT INTO chara_blacklist (character_id, slot, name, target_character_id) VALUES (?, 1, 'Seed', ?)",
        "database delete fixture should insert the bystander blacklist row",
        kSeedDeleteOtherCharacterId,
        kSeedDeleteCharacterId);
    ExecuteQuery(
        "INSERT INTO chara_blacklist (character_id, slot, name, target_character_id) VALUES (?, 1, 'Other', ?)",
        "database delete fixture should insert the doomed blacklist row",
        kSeedDeleteCharacterId,
        kSeedDeleteOtherCharacterId);
    ExecuteQuery(
        "INSERT INTO linkshells (name, crest_icon, master, `rank`) VALUES (?, 1, ?, 1)",
        "database delete fixture should insert a linkshell mastered by the doomed character",
        std::string(kSeedDeleteLinkshellName),
        kSeedDeleteCharacterId);
}

TEST_CASE("Database delete character removes every character row", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             (void)CleanupDeleteCharacterFixture();
                                         });
    {
        INFO("database delete fixture should be created");
        SeedDeleteCharacterFixture();
    }

    const std::uint64_t itemA = DeleteSeedItemBase(kSeedDeleteCharacterId) + 1;
    const std::uint64_t itemB = DeleteSeedItemBase(kSeedDeleteCharacterId) + 2;
    const std::uint64_t itemC = DeleteSeedItemBase(kSeedDeleteCharacterId) + 3;

    std::vector<std::string> characterTables = { "chara_inventory", "chara_inventory_equipment", "world_admission_credentials", "chara_friend_list", "chara_blacklist" };
    for (const DeleteSeedRow& row : kDeleteSeedRows)
    {
        characterTables.emplace_back(row.table);
    }

    const auto countRows = [](const std::string& table, std::uint32_t characterId) -> std::uint64_t
    {
        return QueryUInt64Scalar(
                   "SELECT COUNT(*) FROM " + table + " WHERE character_id = ?",
                   "database delete test should count character table rows",
                   characterId)
            .value_or(~std::uint64_t{ 0 });
    };
    const auto countItem = [](const char* table, const char* column, std::uint64_t id) -> std::uint64_t
    {
        return QueryUInt64Scalar(
                   std::string("SELECT COUNT(*) FROM ") + table + " WHERE " + column + " = ?",
                   "database delete test should count item rows",
                   id)
            .value_or(~std::uint64_t{ 0 });
    };

    for (const std::string& table : characterTables)
    {
        {
            const auto checkedValue2 = countRows(table, kSeedDeleteCharacterId);
            BAHAMUT_REQUIRE(checkedValue2 >= 1, "database delete seed should populate every character table");
        }
    }

    bahamut::lobby::LobbyCharacterSimpleMutationResult foreign = bahamut::lobby::DeleteCharacter(
        kSeedDeleteUserId + 1, kSeedDeleteCharacterId, kSeedDeleteCharacterName);
    BAHAMUT_REQUIRE(foreign.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "database delete should reject another account");
    {
        const auto checkedValue3 = countRows("chara_inventory", kSeedDeleteCharacterId);
        BAHAMUT_REQUIRE(checkedValue3 == 2, "database delete should keep dependents when ownership fails");
    }

    {
        INFO("Armoire entitlement is seeded before character deletion");
        REQUIRE(countRows("chara_armoire", kSeedDeleteCharacterId) == 1);
    }

    bahamut::lobby::LobbyCharacterSimpleMutationResult deleted = bahamut::lobby::DeleteCharacter(
        kSeedDeleteUserId, kSeedDeleteCharacterId, kSeedDeleteCharacterName);
    BAHAMUT_REQUIRE((deleted.Succeeded() && deleted.rowsAffected == 1), "database delete should succeed for the owner");

    {
        INFO("Character deletion removes the Armoire entitlement");
        REQUIRE(countRows("chara_armoire", kSeedDeleteCharacterId) == 0);
    }

    for (const std::string& table : characterTables)
    {
        {
            const auto checkedValue4 = countRows(table, kSeedDeleteCharacterId);
            BAHAMUT_REQUIRE(checkedValue4 == 0, "database delete should empty every character table");
        }
    }

    {
        const auto checkedValue5 = QueryUInt64Scalar("SELECT COUNT(*) FROM chara WHERE id = ?", "database delete test should count chara rows", kSeedDeleteCharacterId);
        BAHAMUT_REQUIRE(checkedValue5.value_or(1) == 0, "database delete should remove the chara row");
    }
    {
        const auto checkedValue6 = QueryUInt64Scalar("SELECT COUNT(*) FROM chara_friend_list WHERE target_character_id = ?", "database delete test should count friend targets", kSeedDeleteCharacterId);
        BAHAMUT_REQUIRE(checkedValue6.value_or(1) == 0, "database delete should remove friend rows that target the character");
    }
    {
        const auto checkedValue7 = QueryUInt64Scalar("SELECT COUNT(*) FROM chara_blacklist WHERE target_character_id = ?", "database delete test should count blacklist targets", kSeedDeleteCharacterId);
        BAHAMUT_REQUIRE(checkedValue7.value_or(1) == 0, "database delete should remove blacklist rows that target the character");
    }
    {
        const auto checkedValue8 = QueryUInt64Scalar("SELECT master FROM linkshells WHERE name = ?", "database delete test should read the linkshell master", std::string(kSeedDeleteLinkshellName));
        BAHAMUT_REQUIRE(checkedValue8.value_or(1) == 0, "database delete should clear the linkshell master");
    }

    for (const std::uint64_t item : { itemA, itemB })
    {
        {
            const auto checkedValue9 = countItem("item_instances", "id", item);
            BAHAMUT_REQUIRE(checkedValue9 == 0, "database delete should remove owned item instances");
        }
        {
            const auto checkedValue10 = countItem("item_instance_modifiers", "item_instance_id", item);
            BAHAMUT_REQUIRE(checkedValue10 == 0, "database delete should remove owned item modifiers");
        }
        {
            const auto checkedValue11 = countItem("item_instance_dealing", "item_instance_id", item);
            BAHAMUT_REQUIRE(checkedValue11 == 0, "database delete should remove owned item dealing rows");
        }
    }

    {
        const auto checkedValue12 = countItem("item_instances", "id", itemC);
        BAHAMUT_REQUIRE(checkedValue12 == 1, "database delete should keep an item another character holds");
    }
    {
        const auto checkedValue13 = countItem("item_instance_modifiers", "item_instance_id", itemC);
        BAHAMUT_REQUIRE(checkedValue13 == 1, "database delete should keep modifiers of a shared item");
    }
    {
        const auto checkedValue14 = countRows("chara_inventory", kSeedDeleteOtherCharacterId);
        BAHAMUT_REQUIRE(checkedValue14 == 1, "database delete should keep the bystander inventory");
    }
    {
        const auto checkedValue15 = QueryUInt64Scalar("SELECT COUNT(*) FROM chara WHERE id = ?", "database delete test should count the bystander", kSeedDeleteOtherCharacterId);
        BAHAMUT_REQUIRE(checkedValue15.value_or(0) == 1, "database delete should keep the bystander character");
    }

    bahamut::lobby::LobbyCharacterSimpleMutationResult again = bahamut::lobby::DeleteCharacter(
        kSeedDeleteUserId, kSeedDeleteCharacterId, kSeedDeleteCharacterName);
    BAHAMUT_REQUIRE(again.error == bahamut::lobby::LobbyCharaMakeQueryError::NotFound, "database delete of a deleted character should report not found");

    bahamut::lobby::LobbyCharacterReserveResult reserved = bahamut::lobby::ReserveCharacter(
        kSeedDeleteUserId, 1, kSeedDeleteServerId, kSeedDeleteCharacterName);
    BAHAMUT_REQUIRE(reserved.Succeeded(), "database delete should free the name for a new reservation");

    const bool cleanupSucceeded = CleanupDeleteCharacterFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database delete fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database lobby repositories map session world and character rows", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             (void)CleanupLobbyFixture();
                                         });
    {
        INFO("database lobby fixture should be created");
        SeedLobbyFixture();
    }

    bahamut::lobby::SessionLookupResult session = bahamut::lobby::GetUserIdFromSession(kSeedLobbySessionId);
    BAHAMUT_REQUIRE(session.Succeeded(), session.dbStatus.message);
    BAHAMUT_REQUIRE(session.userId == kSeedLobbyUserId, "database lobby session should map user id");

    bahamut::lobby::SessionLookupResult missingSession =
        bahamut::lobby::GetUserIdFromSession("missing-database-session");
    BAHAMUT_REQUIRE(!missingSession.Succeeded(), "database lobby missing session should fail lookup");
    BAHAMUT_REQUIRE(missingSession.error == bahamut::lobby::SessionLookupError::MissingOrExpiredSession, "database lobby missing session should use missing-or-expired error");

    bahamut::lobby::WorldListResult worlds = bahamut::lobby::GetActiveWorlds();
    BAHAMUT_REQUIRE(worlds.Succeeded(), worlds.dbStatus.message);

    bool foundWorld = false;
    for (const bahamut::lobby::WorldListEntry& world : worlds.worlds)
    {
        if (world.id == kSeedLobbyServerId)
        {
            BAHAMUT_REQUIRE(world.name == "BahamutDatabaseWorld", "database lobby world should map name");
            BAHAMUT_REQUIRE(world.address == "127.0.0.1", "database lobby world should map address");
            BAHAMUT_REQUIRE(world.port == 55001, "database lobby world should map port");
            BAHAMUT_REQUIRE(world.listPosition == 32000, "database lobby world should map list position");
            BAHAMUT_REQUIRE(world.numCharacters == 3, "database lobby world should map character count");
            BAHAMUT_REQUIRE(world.maxCharacters == 5000, "database lobby world should map max characters");
            BAHAMUT_REQUIRE(world.isActive, "database lobby world should map active flag");
            foundWorld = true;
            break;
        }
    }
    BAHAMUT_REQUIRE(foundWorld, "database lobby world list should include fixture server");

    bahamut::lobby::CharacterListResult characters =
        bahamut::lobby::GetCharactersForUser(kSeedLobbyUserId);
    BAHAMUT_REQUIRE(characters.Succeeded(), characters.dbStatus.message);
    BAHAMUT_REQUIRE(characters.characters.size() == 1, "database lobby character list should include one fixture character");

    if (!characters.characters.empty())
    {
        const bahamut::lobby::CharacterListEntry& character = characters.characters.front();
        BAHAMUT_REQUIRE(character.id == kSeedLobbyCharacterId, "database lobby character should map id");
        BAHAMUT_REQUIRE(character.slot == 14, "database lobby character should map slot");
        BAHAMUT_REQUIRE(character.serverId == kSeedLobbyServerId, "database lobby character should map server id");
        BAHAMUT_REQUIRE(character.name == kSeedLobbyCharacterName, "database lobby character should map name");
        BAHAMUT_REQUIRE(character.isLegacy, "database lobby character should map legacy flag");
        BAHAMUT_REQUIRE(!character.renameRequired, "database lobby character should map rename flag");
        BAHAMUT_REQUIRE(character.currentZoneId == 23001, "database lobby character should map current zone");
        BAHAMUT_REQUIRE(character.currentClass == bahamut::ClassId::Thm, "database lobby character should map current class");
        BAHAMUT_REQUIRE(character.currentLevel == 17, "database lobby character should map current level");
    }

    bahamut::lobby::SelectedWorldEndpointResult endpoint =
        bahamut::lobby::GetSelectedWorldEndpoint(kSeedLobbyUserId, kSeedLobbyCharacterId);
    BAHAMUT_REQUIRE(endpoint.Succeeded(), endpoint.dbStatus.message);
    BAHAMUT_REQUIRE(endpoint.endpoint.characterId == kSeedLobbyCharacterId, "database lobby selected endpoint should map character id");
    BAHAMUT_REQUIRE(endpoint.endpoint.serverId == kSeedLobbyServerId, "database lobby selected endpoint should map server id");
    BAHAMUT_REQUIRE(endpoint.endpoint.worldName == "BahamutDatabaseWorld", "database lobby selected endpoint should map world name");
    BAHAMUT_REQUIRE(endpoint.endpoint.address == "127.0.0.1", "database lobby selected endpoint should map address");
    BAHAMUT_REQUIRE(endpoint.endpoint.port == 55001, "database lobby selected endpoint should map port");

    bahamut::lobby::ReservedNamesResult reservedNames =
        bahamut::lobby::GetReservedNamesForUser(kSeedLobbyUserId);
    BAHAMUT_REQUIRE(reservedNames.Succeeded(), reservedNames.dbStatus.message);
    BAHAMUT_REQUIRE(reservedNames.names.size() == 1, "database lobby reserved names should include one fixture name");
    BAHAMUT_REQUIRE((!reservedNames.names.empty() && reservedNames.names.front() == kSeedLobbyReservedName), "database lobby reserved name should map value");

    bahamut::DatabaseBootstrapResult init = bahamut::PrepareServiceDatabase();
    BAHAMUT_REQUIRE(init.Succeeded(), init.databaseStatus.message);

    bool cleanupSucceeded = CleanupLobbyFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database lobby fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database auth init serves a login that includes a session id", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup fixtureCleanup([]
                                         {
                                             (void)CleanupAuthFixture();
                                         });
    BAHAMUT_REQUIRE(CleanupAuthFixture(), "database auth fixture should start clean");

    bahamut::auth::AuthRuntimeInit init = bahamut::auth::InitAuthRuntime();
    BAHAMUT_REQUIRE(init.Succeeded(), init.databaseStatus.message);

    BAHAMUT_REQUIRE(init.sessionIdGenerator != nullptr, "database auth init should create session id generator");

    bahamut::crypto::Argon2Hasher hasher;
    bahamut::auth::SystemClock    clock;

    bahamut::auth::AuthConfig engineConfig;
    engineConfig.bindHost           = "127.0.0.1";
    engineConfig.bindPort           = 0;
    engineConfig.sessionIdGenerator = init.sessionIdGenerator.get();
    engineConfig.hasher             = &hasher;
    engineConfig.clock              = &clock;
    engineConfig.login.logUserIp    = true;

    bahamut::auth::AuthEngine engine(std::move(engineConfig));
    BAHAMUT_REQUIRE(engine.ListenInBackground(), "database auth engine should bind and listen");

    const std::uint16_t port = engine.BoundPort();
    BAHAMUT_REQUIRE(port != 0, "database auth engine should report bound port");

    std::string requestBody = std::string("{\"username\":\"") + kSeedAuthUsername + "\",\"password\":\"" + kSeedAuthPassword + "\"}";

    httplib::Client client("127.0.0.1", port);
    client.set_connection_timeout(5);
    client.set_read_timeout(15);

    auto registerResponse = client.Post(
        "/api/v1/accounts",
        requestBody,
        "application/json");
    BAHAMUT_REQUIRE(static_cast<bool>(registerResponse), "database auth POST /api/v1/accounts should respond");
    if (registerResponse)
    {
        BAHAMUT_REQUIRE(registerResponse->status == 201, "database auth register should return 201");
        BAHAMUT_REQUIRE(registerResponse->body.find(std::string("\"username\":\"") + kSeedAuthUsername + "\"") != std::string::npos, "database auth register response should echo username");
    }

    auto loginResponse = client.Post(
        "/api/v1/sessions",
        requestBody,
        "application/json");
    BAHAMUT_REQUIRE(static_cast<bool>(loginResponse), "database auth POST /api/v1/sessions should respond");

    std::string sessionId;
    if (loginResponse)
    {
        BAHAMUT_REQUIRE(loginResponse->status == 200, "database auth login should return 200");

        const std::string& body    = loginResponse->body;
        const std::string  key     = "\"session_id\":\"";
        const std::size_t  idStart = body.find(key);
        BAHAMUT_REQUIRE(idStart != std::string::npos, "database auth login should include session_id");
        {
            const std::size_t valueStart = idStart + key.size();
            const std::size_t valueEnd   = body.find('"', valueStart);
            BAHAMUT_REQUIRE(valueEnd != std::string::npos, "database auth login session_id should be quoted");
            {
                sessionId = body.substr(valueStart, valueEnd - valueStart);
            }
        }
    }

    BAHAMUT_REQUIRE(sessionId.size() == 56, "database auth login session_id should be 56 chars");
    if (sessionId.size() == 56)
    {
        bool allHex = true;
        for (char ch : sessionId)
        {
            const bool isHex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
            if (!isHex)
            {
                allHex = false;
                break;
            }
        }
        BAHAMUT_REQUIRE(allHex, "database auth login session_id should be hex");
    }

    std::optional<std::uint64_t> auditRowCount = QueryUInt64Scalar(
        "SELECT COUNT(*) FROM account_ip_record "
        "INNER JOIN accounts ON account_ip_record.account_id = accounts.id "
        "WHERE accounts.username = ? AND account_ip_record.outcome = 'success'",
        "database auth audit row count should be available",
        std::string(kSeedAuthUsername));
    BAHAMUT_REQUIRE((auditRowCount.has_value() && *auditRowCount >= 1), "database auth audit should have at least one success row");

    engine.Stop();

    bool cleanupSucceeded = CleanupAuthFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database auth fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database world init builds the route table from the default map endpoint", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup                fixtureCleanup([]
                                                        {
                                             (void)CleanupServerZoneFixture();
                                                        });
    std::optional<bahamut::ZoneEndpoint> endpoint = GetDefaultMapEndpoint();
    BAHAMUT_REQUIRE(endpoint.has_value(), "database world init should find default map endpoint");

    {
        INFO("database world init fixture should be created");
        SeedServerZoneFixture(*endpoint);
    }

    bahamut::world::WorldRuntimeInit init = bahamut::world::InitWorldRuntime();

    BAHAMUT_REQUIRE(init.Succeeded(), (init.databaseStatus.Succeeded() ? init.routeTableLoad.dbStatus.message : init.databaseStatus.message));
    BAHAMUT_REQUIRE(init.routeTableLoad.table.has_value(), "database world init should return route table");

    {
        const bahamut::world::RouteTable& routeTable = *init.routeTableLoad.table;
        BAHAMUT_REQUIRE(routeTable.ZoneCount() > 0, "database world route table should contain zones");
        BAHAMUT_REQUIRE(routeTable.ZoneServerCount() > 0, "database world route table should contain map endpoints");
    }

    bool cleanupSucceeded = CleanupServerZoneFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database world init fixture should be cleaned up");
    fixtureCleanup.Release();
}

TEST_CASE("Database map init builds the zone registry and script actor lookup", "[core][database][misc][mariadb-runtime]")
{
    InitializeDatabaseCase();
    ScopedDatabaseCleanup                fixtureCleanup([]
                                                        {
                                             (void)CleanupServerZoneFixture();
                                                        });
    std::optional<bahamut::ZoneEndpoint> endpoint = GetDefaultMapEndpoint();
    BAHAMUT_REQUIRE(endpoint.has_value(), "database map init should find default map endpoint");

    {
        INFO("database map init fixture should be created");
        SeedServerZoneFixture(*endpoint);
    }

    bahamut::map::MapRuntimeInit init = bahamut::map::InitMapRuntime(*endpoint);

    BAHAMUT_REQUIRE(init.Succeeded(), (init.databaseStatus.Succeeded() ? init.zoneDefinitions.dbStatus.message : init.databaseStatus.message));
    BAHAMUT_REQUIRE(init.zoneOwnershipLoad.ownership.has_value(), "database map init should return zone ownership");
    BAHAMUT_REQUIRE(init.zoneRegistry.registry.has_value(), "database map init should return zone registry");

    {
        const bahamut::map::ZoneOwnership& ownership = *init.zoneOwnershipLoad.ownership;
        const bahamut::map::ZoneRegistry&  registry  = *init.zoneRegistry.registry;

        BAHAMUT_REQUIRE(!init.zoneDefinitions.zones.empty(), "database map init should load concrete zone definitions");
        BAHAMUT_REQUIRE(registry.ZoneCount() == init.zoneDefinitions.zones.size(), "database map registry should index every concrete zone definition");

        for (const bahamut::map::ZoneDefinition& zone : registry.Zones())
        {
            BAHAMUT_REQUIRE(ownership.OwnsZone(zone.id), "database map concrete zone should be owned by the map endpoint");
        }

        BAHAMUT_REQUIRE(init.scriptActorLookup.Succeeded(), "database map init should build the script actor lookup");
        {
            constexpr std::uint32_t kRetainerBellActorClassId = 1200027;

            bool foundBell = false;
            for (const bahamut::map::ScriptActorLookupEntry& entry :
                 init.scriptActorLookup.lookup.Entries())
            {
                if (entry.spawn.actorClassId == kRetainerBellActorClassId)
                {
                    foundBell = true;
                    BAHAMUT_REQUIRE(entry.actorId != 0, "database map retainer bell should resolve to a nonzero actor id");
                    BAHAMUT_REQUIRE(init.scriptActorLookup.lookup.FindByActorId(entry.actorId) != nullptr, "database map retainer bell should be findable by its actor id");
                    break;
                }
            }

            BAHAMUT_REQUIRE(foundBell, "database map init should carry at least one retainer bell spawn");
        }
    }

    bool cleanupSucceeded = CleanupServerZoneFixture();
    BAHAMUT_REQUIRE(cleanupSucceeded, "database map init fixture should be cleaned up");
    fixtureCleanup.Release();
}

} // namespace
