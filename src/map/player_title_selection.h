#pragma once

#include "actor/character_persistence.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::map
{

struct MapSession;

inline constexpr std::string_view kLoadSelectedPlayerTitleSql =
    "SELECT current_title FROM chara WHERE id = ? FOR UPDATE";
inline constexpr std::string_view kLoadTitleCompletionsSql =
    "SELECT achievement_id FROM chara_achievements "
    "WHERE character_id = ? AND completed_at IS NOT NULL AND title_claimed_at IS NOT NULL";
inline constexpr std::string_view kSaveSelectedPlayerTitleSql =
    "UPDATE chara SET current_title = ? WHERE id = ?";

enum class PlayerTitleSelectionStatus
{
    Applied,
    Refused,
    PersistenceFailed,
    Held
};

struct PlayerTitleSelectionResult
{
    PlayerTitleSelectionStatus status = PlayerTitleSelectionStatus::Held;
    CharacterSaveResult        save;
    // Absent while durability is unknown. Refusal supplies the stored correction value.
    std::optional<std::uint32_t> currentTitle;
};

// Selection and reload own their transaction and require an admitted session.
[[nodiscard]] PlayerTitleSelectionResult SelectPlayerTitle(MapSession& session, std::uint32_t title);
[[nodiscard]] PlayerTitleSelectionResult RecoverPlayerTitleSelection(MapSession& session);
// Call after the admission snapshot transaction, before installing the session.
// Failure must abort character admission without exposing the saved title.
[[nodiscard]] CharacterSaveResult NormalizeLoadedPlayerTitle(CharacterCore& character);

} // namespace bahamut::map
