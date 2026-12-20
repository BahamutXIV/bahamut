#pragma once

#include "actor/character_state.h"
#include "db/database.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// Matches the actor_class_graphic id and packed appearance columns.
inline constexpr std::string_view kGetBattleNpcAppearanceSql =
    "SELECT id, base, size, hair_style, hair_highlight_color, hair_variation, "
    "face_type, characteristics, characteristics_color, face_eyebrows, "
    "face_iris_size, face_eye_shape, face_nose, face_features, face_mouth, ears, "
    "hair_color, skin_color, eye_color, voice, main_hand, off_hand, sp_main_hand, "
    "sp_off_hand, throwing, pack, pouch, head, body, legs, hands, feet, waist, "
    "neck, left_ear, right_ear, left_index, right_index, left_finger, right_finger "
    "FROM actor_class_graphic "
    "ORDER BY id";

// Maps an actor class id to its wire appearance.
struct MapBattleNpcAppearanceEntry
{
    std::uint32_t       actorClassId = 0;
    CharacterAppearance appearance;
};

enum class BattleNpcAppearancesError
{
    None,
    QueryFailed,
    InvalidRow
};

struct BattleNpcAppearancesResult
{
    BattleNpcAppearancesError                error = BattleNpcAppearancesError::None;
    db::DbStatus                             dbStatus;
    std::vector<MapBattleNpcAppearanceEntry> entries;

    [[nodiscard]] bool Succeeded() const;
};

// Loads packed appearances keyed by actor class id.
class QueryBattleNpcAppearances
{
public:
    [[nodiscard]] BattleNpcAppearancesResult GetBattleNpcAppearances();
};

} // namespace bahamut::map
