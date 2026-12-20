#pragma once

#include "actor/character_persistence.h"
#include "actor/character_state.h"
#include "db/database.h"
#include "session/session_types.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

// The spawn type the trial's own Return to the public area uses.
inline constexpr std::uint8_t kContentReturnSpawnType = 15;

// Content private areas live only inside the session that created them, so a
// persisted one can never be resolved again once that session ends.
[[nodiscard]] bool IsContentPrivateAreaName(std::string_view areaName);

// Records the public position a character entering a content area returns to.
// A character already inside a content area keeps the point it recorded first.
void RecordContentReturnPoint(CharacterCore& character, std::uint32_t zoneId, const CharacterPosition& position);

// Sends a character that left a content area without returning to its recorded
// point and consumes the point. The return zone becomes the destination and the
// current zone is kept, so the zone-in performs the move. Returns false and
// changes nothing when no point is recorded.
[[nodiscard]] bool RestoreContentReturnPoint(CharacterCore& character);

inline constexpr std::string_view kSaveSupportDeskTicketSql =
    "INSERT INTO supportdesk_tickets (name, title, body, language_code) "
    "VALUES (?, ?, ?, ?)";

enum class SupportDeskRepositoryError
{
    None,
    QueryFailed
};

struct SupportDeskTicket
{
    std::string   playerName;
    std::string   title;
    std::string   body;
    std::uint32_t languageCode = 0;
};

struct SupportDeskTicketSaveResult
{
    SupportDeskRepositoryError error = SupportDeskRepositoryError::None;
    db::DbStatus               dbStatus;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] SupportDeskTicketSaveResult SaveSupportTicket(const SupportDeskTicket& ticket);

} // namespace bahamut::map
