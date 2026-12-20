#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace bahamut::map
{

inline constexpr std::uint16_t kFactionCreditCap = 9999;
inline constexpr std::uint8_t  kFactionCount     = 3;

using FactionCredits = std::array<std::uint16_t, kFactionCount>;

inline constexpr std::string_view kReadFactionCreditsSql =
    "SELECT faction_id, credits FROM chara_faction_credits WHERE character_id = ?";
inline constexpr std::string_view kDebitFactionCreditsSql =
    "UPDATE chara_faction_credits SET credits = credits - ? WHERE character_id = ? AND faction_id = ? AND credits >= ?";
inline constexpr std::string_view kAwardFactionCreditsSql =
    "INSERT INTO chara_faction_credits (character_id, faction_id, credits) VALUES (?, ?, ?) "
    "ON DUPLICATE KEY UPDATE credits = LEAST(?, credits + ?)";
inline constexpr std::string_view kCountEarlierClaimedCompletionsSql =
    "SELECT COUNT(*) AS earlier FROM chara_quest_guildleve_history "
    "WHERE character_id = ? AND guildleve_id = ? AND outcome = 2 AND claimed = 1 AND attempt_count <> ?";

// None of these helpers opens or ends a transaction. The debit and award writes
// need the caller's open transaction holding the guildleve character lock. The
// reads may also run alone for display.

// Balances by faction 1..3, or nullopt when a row is malformed or the read fails.
[[nodiscard]] std::optional<FactionCredits> ReadFactionCredits(std::uint32_t characterId);
// Takes `amount` from the faction's balance. False when the balance is short or the write fails.
[[nodiscard]] bool DebitFactionCredits(std::uint32_t characterId, std::uint8_t faction, std::uint16_t amount);
// Adds `amount`, never above kFactionCreditCap. False when the write fails.
[[nodiscard]] bool AwardFactionCredits(std::uint32_t characterId, std::uint8_t faction, std::uint16_t amount);
// True when no earlier attempt of the leve was claimed as Completed.
[[nodiscard]] std::optional<bool> IsFirstClaimedCompletion(std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount);

} // namespace bahamut::map
