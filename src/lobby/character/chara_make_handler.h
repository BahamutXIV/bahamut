#pragma once

#include "db/database.h"
#include "lobby_error.h"
#include "packets/c2s/0x000b_character_modify.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/support/chara_info.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::lobby
{

inline constexpr std::string_view kGetCharaMakeWorldSql =
    "SELECT id, name, is_active FROM servers WHERE id = ?";

inline constexpr std::string_view kGetCharaMakeCharacterWorldSql =
    "SELECT id, server_id, name FROM chara WHERE id = ?";

inline constexpr std::string_view kFindReserveCharacterNameConflictSql =
    "SELECT id FROM chara WHERE (name = ? AND server_id = ? AND (account_id != ? OR state != 0)) LIMIT 1";

inline constexpr std::string_view kGetReservedCharacterForUserSql =
    "SELECT id FROM chara WHERE account_id = ? AND state = 0 LIMIT 1";

// Binds the account so a make can only resume that account's own reservation.
inline constexpr std::string_view kGetReservedCharacterByIdSql =
    "SELECT id, slot, server_id, name FROM chara WHERE id = ? AND account_id = ? AND state = 0";

inline constexpr std::string_view kUpdateReservedCharacterSql =
    "UPDATE chara SET server_id = ?, name = ? WHERE id = ?";

inline constexpr std::string_view kInsertReservedCharacterSql =
    "INSERT INTO chara(account_id, slot, server_id, name, state) VALUES(?, ?, ?, ?, 0)";

// Characters counted per account to cap new reservations: state 0 reserved and 2
// active. The state 1 filter only matters for rows left by an earlier soft delete.
inline constexpr std::string_view kCountUserCharactersSql =
    "SELECT COUNT(*) FROM chara WHERE account_id = ? AND state != 1";

inline constexpr std::uint32_t kMaxCharactersPerAccount =
    static_cast<std::uint32_t>(protocol::lobby::kCharacterListSlotCount);

inline constexpr std::string_view kSelectLastInsertIdSql =
    "SELECT LAST_INSERT_ID()";

inline constexpr std::string_view kFindRenameCharacterNameConflictSql =
    "SELECT id FROM chara WHERE name = ? AND server_id = ? LIMIT 1";

inline constexpr std::string_view kRenameCharacterSql =
    "UPDATE chara SET name = ?, rename_required = 0 WHERE id = ? AND account_id = ?";

// Hard delete of one character. The lock select proves ownership before any dependent
// row is touched, then kDeleteCharacterDependentSql runs, then the chara row goes last.
// Both chara statements bind (id, name, account_id).
inline constexpr std::string_view kLockOwnedCharacterSql =
    "SELECT id FROM chara WHERE id = ? AND name = ? AND account_id = ? FOR UPDATE";

inline constexpr std::string_view kDeleteCharacterSql =
    "DELETE FROM chara WHERE id = ? AND name = ? AND account_id = ?";

// Every row that belongs to the character, in execution order. Each '?' binds the
// character id. A new table keyed by character_id must be added here (a drift test
// checks sql/). Items have no owner column, so they are reached through the inventory
// and equipment rows and must go first. An item another character also references is
// kept. The character's unshared retainers go with their inventory rows and items,
// after the retainer links they are found through. A retainer another character
// is also linked to keeps its row, inventory and items. Other shared parents (linkshells, items of
// other owners) are never deleted: only membership rows go, and linkshells.master is
// reset to 0.
inline constexpr std::string_view kDeleteCharacterDependentSql[] = {
    "DELETE FROM item_instance_dealing WHERE item_instance_id IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id = ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id = ?) "
    "AND item_instance_id NOT IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id <> ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id <> ?)",
    "DELETE FROM item_instance_modifiers WHERE item_instance_id IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id = ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id = ?) "
    "AND item_instance_id NOT IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id <> ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id <> ?)",
    "DELETE FROM item_instances WHERE id IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id = ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id = ?) "
    "AND id NOT IN "
    "(SELECT item_instance_id FROM chara_inventory WHERE character_id <> ? "
    "UNION SELECT item_instance_id FROM chara_inventory_equipment WHERE character_id <> ?)",
    "DELETE FROM item_instance_dealing WHERE item_instance_id IN "
    "(SELECT item_instance_id FROM retainer_inventory WHERE retainer_id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?) "
    "AND retainer_id NOT IN (SELECT retainer_id FROM chara_retainers WHERE character_id <> ?))",
    "DELETE FROM item_instance_modifiers WHERE item_instance_id IN "
    "(SELECT item_instance_id FROM retainer_inventory WHERE retainer_id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?) "
    "AND retainer_id NOT IN (SELECT retainer_id FROM chara_retainers WHERE character_id <> ?))",
    "DELETE FROM item_instances WHERE id IN "
    "(SELECT item_instance_id FROM retainer_inventory WHERE retainer_id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?) "
    "AND retainer_id NOT IN (SELECT retainer_id FROM chara_retainers WHERE character_id <> ?))",
    "DELETE FROM retainer_inventory WHERE retainer_id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?) "
    "AND retainer_id NOT IN (SELECT retainer_id FROM chara_retainers WHERE character_id <> ?)",
    "DELETE FROM retainers WHERE id IN "
    "(SELECT retainer_id FROM chara_retainers WHERE character_id = ?) "
    "AND id NOT IN (SELECT retainer_id FROM chara_retainers WHERE character_id <> ?)",
    "DELETE FROM chara_inventory_equipment WHERE character_id = ?",
    "DELETE FROM chara_inventory WHERE character_id = ?",
    "DELETE FROM chara_achievements WHERE character_id = ?",
    "DELETE FROM chara_aetherytes WHERE character_id = ?",
    "DELETE FROM chara_airship_bookings WHERE character_id = ?",
    "DELETE FROM chara_appearance WHERE character_id = ?",
    "DELETE FROM chara_armoire WHERE character_id = ?",
    "DELETE FROM chara_chocobo WHERE character_id = ?",
    "DELETE FROM chara_class_exp WHERE character_id = ?",
    "DELETE FROM chara_class_levels WHERE character_id = ?",
    "DELETE FROM chara_commands WHERE character_id = ?",
    "DELETE FROM chara_companion WHERE character_id = ?",
    "DELETE FROM chara_custom_attributes WHERE character_id = ?",
    "DELETE FROM chara_faction_credits WHERE character_id = ?",
    "DELETE FROM chara_guildleve_allowance WHERE character_id = ?",
    "DELETE FROM chara_guildleve_offer WHERE character_id = ?",
    "DELETE FROM chara_guildleve_offer_cycle WHERE character_id = ?",
    "DELETE FROM chara_hotbar WHERE character_id = ?",
    "DELETE FROM chara_jail WHERE character_id = ?",
    "DELETE FROM chara_npc_linkshells WHERE character_id = ?",
    "DELETE FROM chara_parametersave WHERE character_id = ?",
    "DELETE FROM chara_quest_completed WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_evidence WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_gather_action WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_history WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_item_acquisition WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_local WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_local_appraisals WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_local_crafts WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_local_terminals WHERE character_id = ?",
    "DELETE FROM chara_quest_guildleve_regional WHERE character_id = ?",
    "DELETE FROM chara_quest_scenario WHERE character_id = ?",
    "DELETE FROM chara_retainers WHERE character_id = ?",
    "DELETE FROM chara_sessions WHERE character_id = ?",
    "DELETE FROM chara_status_effects WHERE character_id = ?",
    "DELETE FROM chara_timers WHERE character_id = ?",
    "DELETE FROM chara_vars WHERE character_id = ?",
    "DELETE FROM world_admission_credentials WHERE character_id = ?",
    "DELETE FROM chara_linkshells WHERE character_id = ?",
    "DELETE FROM chara_friend_list WHERE character_id = ? OR target_character_id = ?",
    "DELETE FROM chara_blacklist WHERE character_id = ? OR target_character_id = ?",
    "UPDATE linkshells SET master = 0 WHERE master = ?",
};

inline constexpr std::string_view kMakeCharacterCoreSql =
    "UPDATE chara SET state = 2, current_zone_id = ?, position_x = ?, position_y = ?, position_z = ?, "
    "rotation = ?, guardian = ?, birth_day = ?, birth_month = ?, initial_town = ?, tribe = ? "
    "WHERE account_id = ? AND id = ? AND state = 0";

inline constexpr std::string_view kMakeCharacterCoreWithGmLevelSql =
    "UPDATE chara SET gm_level = ?, state = 2, current_zone_id = ?, position_x = ?, position_y = ?, position_z = ?, "
    "rotation = ?, guardian = ?, birth_day = ?, birth_month = ?, initial_town = ?, tribe = ? "
    "WHERE account_id = ? AND id = ? AND state = 0";

// base_id is seeded to 4294967295 (UINT32_MAX): the "no explicit base model"
// sentinel; the client derives the base model from tribe.
inline constexpr std::string_view kInsertMakeCharacterAppearanceSql =
    "INSERT INTO chara_appearance "
    "(character_id, base_id, size, voice, skin_color, hair_style, hair_color, hair_highlight_color, "
    "hair_variation, eye_color, face_type, face_eyebrows, face_eye_shape, face_iris_size, face_nose, "
    "face_mouth, face_features, ears, characteristics, characteristics_color, main_hand, off_hand, "
    "head, body, hands, legs, feet, waist) "
    "VALUES "
    "(?, 4294967295, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

inline constexpr std::string_view kInsertMakeCharacterClassExpSql =
    "INSERT INTO chara_class_exp(character_id) VALUES(?)";

// Creation seed values: hp 1900, mp 115, and the selected main skill.
inline constexpr std::string_view kInsertMakeCharacterParameterSaveSql =
    "INSERT INTO chara_parametersave(character_id, hp, mp, main_skill) "
    "VALUES(?, 1900, 115, ?)";

inline constexpr std::string_view kGetMakeCharacterDefaultActionsSql =
    "SELECT id FROM actions WHERE class_job = ? AND level = 1 ORDER BY id DESC";

inline constexpr std::string_view kInsertMakeCharacterHotbarSql =
    "INSERT INTO chara_hotbar (character_id, class_id, hotbar_slot, command_id, recast_time) "
    "VALUES (?, ?, ?, ?, 0)";

// Shared linkshell enrollment at creation, keyed by lobby.SHARED_LINKSHELL_KEY.
// On a duplicate policy_key, LAST_INSERT_ID(id) makes kSelectLastInsertIdSql
// return the existing row, so one read serves both the insert and the reuse.
inline constexpr std::string_view kEnsureSharedLinkshellSql =
    "INSERT INTO linkshells (policy_key, name, crest_icon, master, rank) "
    "VALUES (?, ?, 0, 0, ?) "
    "ON DUPLICATE KEY UPDATE id = LAST_INSERT_ID(id)";

inline constexpr std::string_view kCountSharedLinkshellMembersSql =
    "SELECT COUNT(*) AS member_count FROM chara_linkshells WHERE linkshell_id = ? FOR UPDATE";

inline constexpr std::string_view kInsertSharedLinkshellMemberSql =
    "INSERT INTO chara_linkshells (character_id, linkshell_id, rank) VALUES (?, ?, ?)";

enum class LobbyCharaMakeQueryError
{
    None,
    NotFound,
    NameTaken,
    CharacterLimitReached,
    QueryFailed,
    InvalidRow,
    TransactionFailed
};

struct LobbyCharaMakeWorld
{
    std::uint32_t id = 0;
    std::string   name;
    bool          isActive = false;
};

struct LobbyCharaMakeCharacter
{
    std::uint32_t id       = 0;
    std::uint16_t serverId = 0;
    std::string   name;
};

struct LobbyCharaMakeWorldResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    LobbyCharaMakeWorld      world;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyCharaMakeCharacterResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    LobbyCharaMakeCharacter  character;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyReservedCharacterResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    std::uint32_t            characterId = 0;
    std::uint8_t             slot        = 0;
    std::uint32_t            worldId     = 0;
    std::string              name;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyCharacterReserveResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    std::uint32_t            characterId = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyCharacterSimpleMutationResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    std::uint64_t            rowsAffected = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyCharaMakeResult
{
    LobbyCharaMakeQueryError error = LobbyCharaMakeQueryError::None;
    db::DbStatus             dbStatus;
    std::uint64_t            rowsAffected = 0;

    [[nodiscard]] bool Succeeded() const;
};

// Reads and writes character modification data.
[[nodiscard]] LobbyCharaMakeWorldResult     GetWorld(std::uint32_t worldId);
[[nodiscard]] LobbyCharaMakeCharacterResult GetCharacterWorld(std::uint32_t characterId);
[[nodiscard]] LobbyReservedCharacterResult  GetReservedCharacter(
    std::uint32_t userId,
    std::uint32_t characterId);
[[nodiscard]] LobbyCharacterReserveResult ReserveCharacter(
    std::uint32_t    userId,
    std::uint8_t     slot,
    std::uint32_t    worldId,
    std::string_view name);
[[nodiscard]] LobbyCharacterSimpleMutationResult RenameCharacter(
    std::uint32_t    userId,
    std::uint32_t    characterId,
    std::uint32_t    worldId,
    std::string_view name);
[[nodiscard]] LobbyCharacterSimpleMutationResult DeleteCharacter(
    std::uint32_t    userId,
    std::uint32_t    characterId,
    std::string_view name);
[[nodiscard]] LobbyCharaMakeResult MakeCharacter(
    std::uint32_t                     userId,
    std::uint32_t                     characterId,
    const protocol::lobby::CharaInfo& charaInfo);

enum class LobbyCharaMakeAction
{
    None,
    Reserve,
    Make,
    Rename,
    Delete,
    RenameRetainer,
    Unknown
};

enum class LobbyCharaMakeMutationError
{
    None,
    InvalidWorld,
    NameTaken,
    QueryFailed,
    InvalidRow,
    UnsupportedCommand,
    MissingReservation,
    InvalidCharaInfo,
    InvalidName,
    CharacterLimitReached
};

struct LobbyCharaMakeCommand
{
    LobbyCharaMakeAction                   action = LobbyCharaMakeAction::None;
    protocol::lobby::CharacterModifyPacket packet;
};

struct LobbyCharaMakeMutationResult
{
    LobbyCharaMakeMutationError error = LobbyCharaMakeMutationError::None;
    db::DbStatus                dbStatus;
    std::uint32_t               pid = 0;
    std::uint32_t               cid = 0;
    std::string                 name;
    std::string                 worldName;

    [[nodiscard]] bool Succeeded() const;
};

struct LobbyCharaMakeHandlerResult
{
    LobbyError                           error      = LobbyError::None;
    protocol::PacketParseError           parseError = protocol::PacketParseError::None;
    std::optional<LobbyCharaMakeCommand> command;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbyCharaMakeHandlerResult HandleCharacterModifyPacket(
    const protocol::SubPacket& subPacket);

// Character name policy: a forename and surname of English letters only, split by a
// single space, each part 3-15 letters with no combined cap
// (xivl-decomp:docs/input/character-name-entry.md). No digits, punctuation, or other
// characters. Per-server uniqueness is enforced separately by the (server_id, name)
// index. The client validates this before sending, so a server-side rejection here
// only fires for a non-conforming client.
[[nodiscard]] bool IsValidCharacterName(std::string_view name);

} // namespace bahamut::lobby
