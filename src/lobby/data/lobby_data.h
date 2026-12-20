#pragma once

#include "class_id.h"
#include "db/database.h"
#include "packets/support/chara_info.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{

[[nodiscard]] std::string ResolveWorldName(std::uint32_t worldId, std::string databaseName);

inline constexpr std::string_view kServersTableName            = "servers";
inline constexpr std::string_view kCharaTableName              = "chara";
inline constexpr std::string_view kCharaParameterSaveTableName = "chara_parametersave";
inline constexpr std::string_view kCharaRetainersTableName     = "chara_retainers";
inline constexpr std::string_view kReservedNamesTableName      = "reserved_names";
inline constexpr std::string_view kServerRetainersTableName    = "retainers";

inline constexpr std::string_view kGetActiveWorldsSql =
    "SELECT id, name, address, port, list_position, character_count, max_characters, is_active "
    "FROM servers WHERE is_active = true ORDER BY list_position, id";

inline constexpr std::string_view kGetCharactersForUserSql =
    "SELECT chara.id, slot, server_id, name, is_legacy, rename_required, current_zone_id, "
    "guardian, birth_month, birth_day, initial_town, tribe, main_skill, "
    "CASE main_skill "
    "WHEN 2 THEN pug WHEN 3 THEN gla WHEN 4 THEN mrd WHEN 7 THEN arc WHEN 8 THEN lnc "
    "WHEN 22 THEN thm WHEN 23 THEN cnj WHEN 29 THEN crp WHEN 30 THEN bsm WHEN 31 THEN arm "
    "WHEN 32 THEN gsm WHEN 33 THEN ltw WHEN 34 THEN wvr WHEN 35 THEN alc WHEN 36 THEN cul "
    "WHEN 39 THEN min WHEN 40 THEN btn WHEN 41 THEN fsh ELSE 0 END AS main_skill_level, "
    "chara_appearance.size, voice, skin_color, hair_style, hair_color, hair_highlight_color, "
    "hair_variation, eye_color, face_type, face_eyebrows, face_eye_shape, face_iris_size, face_nose, "
    "face_mouth, face_features, ears, characteristics, characteristics_color, main_hand, off_hand, "
    "head, body, hands, legs, feet, waist, neck, left_index, right_index, left_finger, right_finger, "
    "left_ear, right_ear "
    "FROM chara INNER JOIN chara_parametersave ON chara.id = chara_parametersave.character_id "
    "INNER JOIN chara_class_levels ON chara.id = chara_class_levels.character_id "
    "LEFT JOIN chara_appearance ON chara.id = chara_appearance.character_id "
    "WHERE chara.account_id = ? AND state = 2 ORDER BY slot";

inline constexpr std::string_view kGetSelectedWorldEndpointSql =
    "SELECT chara.id, chara.server_id, servers.name, servers.address, servers.port "
    "FROM chara INNER JOIN chara_parametersave ON chara.id = chara_parametersave.character_id "
    "INNER JOIN servers ON servers.id = chara.server_id "
    "WHERE chara.account_id = ? AND chara.id = ? AND chara.state = 2";

inline constexpr std::string_view kGetReservedNamesForUserSql =
    "SELECT name FROM reserved_names WHERE account_id = ?";

inline constexpr std::string_view kGetRetainersForUserSql =
    "SELECT chara_retainers.character_id, retainers.id, retainers.name, "
    "chara_retainers.rename_required "
    "FROM chara_retainers "
    "INNER JOIN retainers ON chara_retainers.retainer_id = retainers.id "
    "INNER JOIN chara ON chara.id = chara_retainers.character_id "
    "WHERE chara.account_id = ? AND chara.state = 2 "
    "ORDER BY chara_retainers.character_id, retainers.id";

enum class LobbyDataError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow
};

struct WorldListEntry
{
    std::uint32_t id = 0;
    std::string   name;
    std::string   address;
    std::uint16_t port          = 0;
    std::uint16_t listPosition  = 0;
    std::uint32_t numCharacters = 0;
    std::uint32_t maxCharacters = 0;
    bool          isActive      = false;
};

struct CharacterListEntry
{
    std::uint32_t                        id       = 0;
    std::uint16_t                        slot     = 0;
    std::uint16_t                        serverId = 0;
    std::string                          name;
    bool                                 isLegacy       = false;
    bool                                 renameRequired = false;
    std::uint32_t                        currentZoneId  = 0;
    std::uint8_t                         guardian       = 0;
    std::uint8_t                         birthMonth     = 0;
    std::uint8_t                         birthDay       = 0;
    std::uint8_t                         initialTown    = 0;
    std::uint8_t                         tribe          = 0;
    ClassId                              currentClass   = kNoClassId;
    std::uint16_t                        currentLevel   = 0;
    bool                                 hasAppearance  = false;
    protocol::lobby::CharaInfoAppearance appearance;
};

struct SelectedWorldEndpoint
{
    std::uint32_t characterId = 0;
    std::uint16_t serverId    = 0;
    std::string   worldName;
    std::string   address;
    std::uint16_t port = 0;
};

struct RetainerListEntry
{
    std::uint32_t characterId = 0;
    std::uint32_t id          = 0;
    std::string   name;
    bool          renameRequired = false;
};

struct WorldListResult
{
    LobbyDataError              error = LobbyDataError::None;
    db::DbStatus                dbStatus;
    std::vector<WorldListEntry> worlds;

    [[nodiscard]] bool Succeeded() const;
};

struct CharacterListResult
{
    LobbyDataError                  error = LobbyDataError::None;
    db::DbStatus                    dbStatus;
    std::vector<CharacterListEntry> characters;

    [[nodiscard]] bool Succeeded() const;
};

struct SelectedWorldEndpointResult
{
    LobbyDataError        error = LobbyDataError::None;
    db::DbStatus          dbStatus;
    SelectedWorldEndpoint endpoint;

    [[nodiscard]] bool Succeeded() const;
};

struct ReservedNamesResult
{
    LobbyDataError           error = LobbyDataError::None;
    db::DbStatus             dbStatus;
    std::vector<std::string> names;

    [[nodiscard]] bool Succeeded() const;
};

struct RetainerListResult
{
    LobbyDataError                 error = LobbyDataError::None;
    db::DbStatus                   dbStatus;
    std::vector<RetainerListEntry> retainers;

    [[nodiscard]] bool Succeeded() const;
};

// Reads the lobby data required to list worlds and characters.
[[nodiscard]] WorldListResult             GetActiveWorlds();
[[nodiscard]] CharacterListResult         GetCharactersForUser(std::uint32_t userId);
[[nodiscard]] ReservedNamesResult         GetReservedNamesForUser(std::uint32_t userId);
[[nodiscard]] RetainerListResult          GetRetainersForUser(std::uint32_t userId);
[[nodiscard]] SelectedWorldEndpointResult GetSelectedWorldEndpoint(
    std::uint32_t userId,
    std::uint32_t characterId);

} // namespace bahamut::lobby
