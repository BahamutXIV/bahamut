#include "faction_credits.h"

#include "db/database.h"

#include <string>

namespace bahamut::map
{

std::optional<FactionCredits> ReadFactionCredits(std::uint32_t characterId)
{
    auto rows = db::PreparedStmt(std::string(kReadFactionCreditsSql), characterId);
    if (rows == nullptr)
    {
        return std::nullopt;
    }
    FactionCredits result{};
    while (rows->Next())
    {
        if (rows->IsNull("faction_id") || rows->IsNull("credits"))
        {
            return std::nullopt;
        }
        const auto faction = rows->Get<std::uint32_t>("faction_id");
        const auto credits = rows->Get<std::uint32_t>("credits");
        if (faction < 1 || faction > kFactionCount || credits > kFactionCreditCap)
        {
            return std::nullopt;
        }
        result[faction - 1] = static_cast<std::uint16_t>(credits);
    }
    return result;
}

bool DebitFactionCredits(std::uint32_t characterId, std::uint8_t faction, std::uint16_t amount)
{
    if (faction < 1 || faction > kFactionCount || amount == 0)
    {
        return false;
    }
    auto debited = db::PreparedStmt(std::string(kDebitFactionCreditsSql), amount, characterId, faction, amount);
    return debited != nullptr && debited->RowsAffected() == 1;
}

bool AwardFactionCredits(std::uint32_t characterId, std::uint8_t faction, std::uint16_t amount)
{
    if (faction < 1 || faction > kFactionCount || amount == 0 || amount > kFactionCreditCap)
    {
        return false;
    }
    return db::PreparedStmt(std::string(kAwardFactionCreditsSql), characterId, faction, amount, kFactionCreditCap, amount) != nullptr;
}

std::optional<bool> IsFirstClaimedCompletion(std::uint32_t characterId, std::uint16_t guildleveId, std::uint16_t attemptCount)
{
    auto rows = db::PreparedStmt(std::string(kCountEarlierClaimedCompletionsSql), characterId, guildleveId, attemptCount);
    if (rows == nullptr || !rows->Next() || rows->IsNull("earlier"))
    {
        return std::nullopt;
    }
    return rows->Get<std::uint32_t>("earlier") == 0;
}

} // namespace bahamut::map
