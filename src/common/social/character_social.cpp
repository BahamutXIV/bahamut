#include "social/character_social.h"

#include "db/database.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <string>

namespace bahamut::social
{
namespace
{

[[nodiscard]] bool Commit()
{
    if (db::TransactionCommit())
    {
        return true;
    }
    static_cast<void>(db::TransactionRollback());
    return false;
}

} // namespace

LoadResult Load(std::uint32_t ownerId, bool friends)
{
    auto rows = db::PreparedStmt(
        std::string(friends ? kLoadFriendsSql : kLoadBlacklistSql), ownerId);
    if (rows == nullptr || rows->ColumnCount() < 4)
    {
        return {};
    }
    LoadResult result;
    while (rows->Next())
    {
        if (rows->IsNull("id") || rows->IsNull("slot") || rows->IsNull("name"))
        {
            return {};
        }
        Entry entry{ rows->Get<std::uint64_t>("id"), rows->Get<std::uint32_t>("slot"), rows->Get<std::string>("name"), {} };
        if (!rows->IsNull("target_character_id"))
        {
            entry.targetCharacterId = rows->Get<std::uint32_t>("target_character_id");
        }
        result.entries.push_back(std::move(entry));
    }
    result.succeeded = true;
    return result;
}

std::optional<Target> ResolveTarget(std::uint32_t ownerId, std::string_view name)
{
    auto rows = db::PreparedStmt(std::string(kResolveTargetSql), ownerId, std::string(name));
    if (rows == nullptr || rows->ColumnCount() < 2 || !rows->Next())
    {
        return {};
    }
    Target result{ rows->Get<std::uint32_t>("id"), rows->Get<std::string>("name") };
    if (result.characterId == 0 || rows->Next())
    {
        return {};
    }
    return result;
}

std::optional<Entry> Add(
    std::uint32_t ownerId, bool friends, const Target& target, const std::vector<Entry>& existing)
{
    const auto duplicate = std::find_if(existing.begin(), existing.end(), [&](const Entry& entry)
                                        {
                                            return entry.targetCharacterId == target.characterId;
                                        });
    if (duplicate != existing.end())
    {
        return *duplicate;
    }
    std::uint32_t slot = 0;
    while (std::any_of(existing.begin(), existing.end(), [slot](const Entry& entry)
                       {
                           return entry.slot == slot;
                       }))
    {
        if (slot == std::numeric_limits<std::uint32_t>::max())
        {
            return {};
        }
        ++slot;
    }
    if (!db::TransactionStart())
    {
        return {};
    }
    auto inserted = db::PreparedStmt(
        friends ? std::string("INSERT INTO chara_friend_list (character_id, slot, name, target_character_id) VALUES (?, ?, ?, ?)")
                : std::string("INSERT INTO chara_blacklist (character_id, slot, name, target_character_id) VALUES (?, ?, ?, ?)"),
        ownerId,
        slot,
        target.name,
        target.characterId);
    if (inserted == nullptr)
    {
        static_cast<void>(db::TransactionRollback());
        return {};
    }
    std::uint64_t id = slot;
    if (friends)
    {
        auto generated = db::PreparedStmt(std::string("SELECT LAST_INSERT_ID() AS id"));
        if (generated == nullptr || !generated->Next() || (id = generated->Get<std::uint64_t>("id")) == 0)
        {
            static_cast<void>(db::TransactionRollback());
            return {};
        }
    }
    if (!Commit())
    {
        return {};
    }
    return Entry{ id, slot, target.name, target.characterId };
}

bool Remove(std::uint32_t ownerId, bool friends, std::uint32_t slot)
{
    if (!db::TransactionStart())
    {
        return false;
    }
    auto removed = db::PreparedStmt(
        friends ? std::string("DELETE FROM chara_friend_list WHERE character_id = ? AND slot = ?")
                : std::string("DELETE FROM chara_blacklist WHERE character_id = ? AND slot = ?"),
        ownerId,
        slot);
    if (removed == nullptr)
    {
        static_cast<void>(db::TransactionRollback());
        return false;
    }
    return Commit();
}

} // namespace bahamut::social
