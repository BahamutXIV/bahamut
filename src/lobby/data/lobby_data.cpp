#include "data/lobby_data.h"

#include "settings.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace bahamut::lobby
{
namespace
{

[[nodiscard]] std::optional<WorldListEntry> MakeWorldListEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("address") || rset.IsNull("port") || rset.IsNull("list_position") || rset.IsNull("character_count") || rset.IsNull("max_characters") || rset.IsNull("is_active"))
    {
        return std::nullopt;
    }

    WorldListEntry entry;
    entry.id            = rset.Get<std::uint32_t>("id");
    entry.name          = ResolveWorldName(entry.id, rset.Get<std::string>("name"));
    entry.address       = rset.Get<std::string>("address");
    entry.port          = rset.Get<std::uint16_t>("port");
    entry.listPosition  = rset.Get<std::uint16_t>("list_position");
    entry.numCharacters = rset.Get<std::uint32_t>("character_count");
    entry.maxCharacters = rset.Get<std::uint32_t>("max_characters");
    entry.isActive      = rset.Get<bool>("is_active");
    return entry;
}

[[nodiscard]] std::optional<CharacterListEntry> MakeCharacterListEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("slot") || rset.IsNull("server_id") || rset.IsNull("name") || rset.IsNull("is_legacy") || rset.IsNull("rename_required") || rset.IsNull("current_zone_id") || rset.IsNull("guardian") || rset.IsNull("birth_month") || rset.IsNull("birth_day") || rset.IsNull("initial_town") || rset.IsNull("tribe") || rset.IsNull("main_skill") || rset.IsNull("main_skill_level"))
    {
        return std::nullopt;
    }

    CharacterListEntry entry;
    entry.id             = rset.Get<std::uint32_t>("id");
    entry.slot           = rset.Get<std::uint16_t>("slot");
    entry.serverId       = rset.Get<std::uint16_t>("server_id");
    entry.name           = rset.Get<std::string>("name");
    entry.isLegacy       = rset.Get<bool>("is_legacy");
    entry.renameRequired = rset.Get<bool>("rename_required");
    entry.currentZoneId  = rset.Get<std::uint32_t>("current_zone_id");
    entry.guardian       = rset.Get<std::uint8_t>("guardian");
    entry.birthMonth     = rset.Get<std::uint8_t>("birth_month");
    entry.birthDay       = rset.Get<std::uint8_t>("birth_day");
    entry.initialTown    = rset.Get<std::uint8_t>("initial_town");
    entry.tribe          = rset.Get<std::uint8_t>("tribe");
    entry.currentClass   = ClassIdFromValue(rset.Get<std::uint8_t>("main_skill"));
    entry.currentLevel   = rset.Get<std::uint16_t>("main_skill_level");

    // chara_appearance is LEFT JOINed: a NULL size means no appearance
    // row exists yet for this character.
    if (rset.IsNull("size"))
    {
        return entry;
    }

    if (rset.IsNull("voice") || rset.IsNull("skin_color") || rset.IsNull("hair_style") || rset.IsNull("hair_color") || rset.IsNull("hair_highlight_color") || rset.IsNull("hair_variation") || rset.IsNull("eye_color") || rset.IsNull("face_type") || rset.IsNull("face_eyebrows") || rset.IsNull("face_eye_shape") || rset.IsNull("face_iris_size") || rset.IsNull("face_nose") || rset.IsNull("face_mouth") || rset.IsNull("face_features") || rset.IsNull("ears") || rset.IsNull("characteristics") || rset.IsNull("characteristics_color") || rset.IsNull("main_hand") || rset.IsNull("off_hand") || rset.IsNull("head") || rset.IsNull("body") || rset.IsNull("hands") || rset.IsNull("legs") || rset.IsNull("feet") || rset.IsNull("waist") || rset.IsNull("neck") || rset.IsNull("left_index") || rset.IsNull("right_index") || rset.IsNull("left_finger") || rset.IsNull("right_finger") || rset.IsNull("left_ear") || rset.IsNull("right_ear"))
    {
        return std::nullopt;
    }

    entry.hasAppearance                   = true;
    entry.appearance.size                 = rset.Get<std::uint8_t>("size");
    entry.appearance.voice                = rset.Get<std::uint8_t>("voice");
    entry.appearance.skinColor            = rset.Get<std::uint16_t>("skin_color");
    entry.appearance.hairStyle            = rset.Get<std::uint16_t>("hair_style");
    entry.appearance.hairColor            = rset.Get<std::uint16_t>("hair_color");
    entry.appearance.hairHighlightColor   = rset.Get<std::uint16_t>("hair_highlight_color");
    entry.appearance.hairVariation        = rset.Get<std::uint16_t>("hair_variation");
    entry.appearance.eyeColor             = rset.Get<std::uint16_t>("eye_color");
    entry.appearance.faceType             = rset.Get<std::uint8_t>("face_type");
    entry.appearance.faceEyebrows         = rset.Get<std::uint8_t>("face_eyebrows");
    entry.appearance.faceEyeShape         = rset.Get<std::uint8_t>("face_eye_shape");
    entry.appearance.faceIrisSize         = rset.Get<std::uint8_t>("face_iris_size");
    entry.appearance.faceNose             = rset.Get<std::uint8_t>("face_nose");
    entry.appearance.faceMouth            = rset.Get<std::uint8_t>("face_mouth");
    entry.appearance.faceFeatures         = rset.Get<std::uint8_t>("face_features");
    entry.appearance.ears                 = rset.Get<std::uint8_t>("ears");
    entry.appearance.characteristics      = rset.Get<std::uint8_t>("characteristics");
    entry.appearance.characteristicsColor = rset.Get<std::uint8_t>("characteristics_color");
    entry.appearance.mainHand             = rset.Get<std::uint32_t>("main_hand");
    entry.appearance.offHand              = rset.Get<std::uint32_t>("off_hand");
    entry.appearance.head                 = rset.Get<std::uint32_t>("head");
    entry.appearance.body                 = rset.Get<std::uint32_t>("body");
    entry.appearance.hands                = rset.Get<std::uint32_t>("hands");
    entry.appearance.legs                 = rset.Get<std::uint32_t>("legs");
    entry.appearance.feet                 = rset.Get<std::uint32_t>("feet");
    entry.appearance.waist                = rset.Get<std::uint32_t>("waist");
    entry.appearance.neck                 = rset.Get<std::uint32_t>("neck");
    entry.appearance.leftIndex            = rset.Get<std::uint32_t>("left_index");
    entry.appearance.rightIndex           = rset.Get<std::uint32_t>("right_index");
    entry.appearance.leftFinger           = rset.Get<std::uint32_t>("left_finger");
    entry.appearance.rightFinger          = rset.Get<std::uint32_t>("right_finger");
    entry.appearance.leftEar              = rset.Get<std::uint32_t>("left_ear");
    entry.appearance.rightEar             = rset.Get<std::uint32_t>("right_ear");

    return entry;
}

[[nodiscard]] std::optional<SelectedWorldEndpoint> MakeSelectedWorldEndpoint(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("server_id") || rset.IsNull("name") || rset.IsNull("address") || rset.IsNull("port"))
    {
        return std::nullopt;
    }

    SelectedWorldEndpoint endpoint;
    endpoint.characterId = rset.Get<std::uint32_t>("id");
    endpoint.serverId    = rset.Get<std::uint16_t>("server_id");
    endpoint.worldName   = ResolveWorldName(endpoint.serverId, rset.Get<std::string>("name"));
    endpoint.address     = rset.Get<std::string>("address");
    endpoint.port        = rset.Get<std::uint16_t>("port");
    return endpoint;
}

[[nodiscard]] std::optional<RetainerListEntry> MakeRetainerListEntry(const db::ResultSet& rset)
{
    if (rset.IsNull("character_id") || rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("rename_required"))
    {
        return std::nullopt;
    }

    RetainerListEntry entry;
    entry.characterId    = rset.Get<std::uint32_t>("character_id");
    entry.id             = rset.Get<std::uint32_t>("id");
    entry.name           = rset.Get<std::string>("name");
    entry.renameRequired = rset.Get<bool>("rename_required");
    return entry;
}

} // namespace

std::string ResolveWorldName(std::uint32_t worldId, std::string databaseName)
{
    // A lobby may advertise other worlds whose names remain database-owned.
    if (worldId == settings::Get<std::uint32_t>("network.WORLD_SERVER_ID"))
    {
        return settings::Get<std::string>("main.SERVER_NAME");
    }
    return databaseName;
}

bool WorldListResult::Succeeded() const
{
    return error == LobbyDataError::None && dbStatus.Succeeded();
}

bool CharacterListResult::Succeeded() const
{
    return error == LobbyDataError::None && dbStatus.Succeeded();
}

bool SelectedWorldEndpointResult::Succeeded() const
{
    return error == LobbyDataError::None && dbStatus.Succeeded();
}

bool ReservedNamesResult::Succeeded() const
{
    return error == LobbyDataError::None && dbStatus.Succeeded();
}

bool RetainerListResult::Succeeded() const
{
    return error == LobbyDataError::None && dbStatus.Succeeded();
}

WorldListResult GetActiveWorlds()
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetActiveWorldsSql));
    if (rset == nullptr)
    {
        return { LobbyDataError::QueryFailed, { db::DbError::QueryFailed, "active worlds query failed" }, {} };
    }

    WorldListResult result;
    while (rset->Next())
    {
        std::optional<WorldListEntry> entry = MakeWorldListEntry(*rset);
        if (!entry.has_value())
        {
            return { LobbyDataError::InvalidRow,
                     { db::DbError::QueryFailed, "active worlds query returned an invalid row" },
                     {} };
        }

        result.worlds.push_back(*entry);
    }

    return result;
}

CharacterListResult GetCharactersForUser(std::uint32_t userId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetCharactersForUserSql), userId);
    if (rset == nullptr)
    {
        return { LobbyDataError::QueryFailed, { db::DbError::QueryFailed, "characters query failed" }, {} };
    }

    CharacterListResult result;
    while (rset->Next())
    {
        std::optional<CharacterListEntry> entry = MakeCharacterListEntry(*rset);
        if (!entry.has_value())
        {
            return { LobbyDataError::InvalidRow,
                     { db::DbError::QueryFailed, "characters query returned an invalid row" },
                     {} };
        }

        result.characters.push_back(*entry);
    }

    return result;
}

ReservedNamesResult GetReservedNamesForUser(std::uint32_t userId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetReservedNamesForUserSql), userId);
    if (rset == nullptr)
    {
        return { LobbyDataError::QueryFailed, { db::DbError::QueryFailed, "reserved names query failed" }, {} };
    }

    ReservedNamesResult result;
    while (rset->Next())
    {
        if (rset->IsNull("name"))
        {
            return { LobbyDataError::InvalidRow,
                     { db::DbError::QueryFailed, "reserved names query returned an invalid row" },
                     {} };
        }

        result.names.push_back(rset->Get<std::string>("name"));
    }

    return result;
}

RetainerListResult GetRetainersForUser(std::uint32_t userId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetRetainersForUserSql), userId);
    if (rset == nullptr)
    {
        return { LobbyDataError::QueryFailed, { db::DbError::QueryFailed, "retainers query failed" }, {} };
    }

    RetainerListResult result;
    while (rset->Next())
    {
        std::optional<RetainerListEntry> entry = MakeRetainerListEntry(*rset);
        if (!entry.has_value())
        {
            return { LobbyDataError::InvalidRow,
                     { db::DbError::QueryFailed, "retainers query returned an invalid row" },
                     {} };
        }

        result.retainers.push_back(*entry);
    }

    return result;
}

SelectedWorldEndpointResult GetSelectedWorldEndpoint(
    std::uint32_t userId,
    std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kGetSelectedWorldEndpointSql), userId, characterId);
    if (rset == nullptr)
    {
        return { LobbyDataError::QueryFailed, { db::DbError::QueryFailed, "selected world endpoint query failed" }, {} };
    }

    if (!rset->Next())
    {
        return { LobbyDataError::NotFound, {}, {} };
    }

    std::optional<SelectedWorldEndpoint> endpoint = MakeSelectedWorldEndpoint(*rset);
    if (!endpoint.has_value())
    {
        return { LobbyDataError::InvalidRow,
                 { db::DbError::QueryFailed, "selected world endpoint query returned an invalid row" },
                 {} };
    }

    return { LobbyDataError::None, {}, *endpoint };
}

} // namespace bahamut::lobby
