#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::social
{

inline constexpr std::string_view kLoadFriendsSql =
    "SELECT id, slot, name, target_character_id FROM chara_friend_list WHERE character_id = ? ORDER BY slot, id";
inline constexpr std::string_view kLoadBlacklistSql =
    "SELECT slot AS id, slot, name, target_character_id FROM chara_blacklist WHERE character_id = ? ORDER BY slot";
inline constexpr std::string_view kResolveTargetSql =
    "SELECT target.id, target.name FROM chara owner JOIN chara target ON target.server_id = owner.server_id "
    "WHERE owner.id = ? AND owner.state = 2 AND target.state = 2 AND target.name = ?";

struct Entry
{
    std::uint64_t                id   = 0;
    std::uint32_t                slot = 0;
    std::string                  name;
    std::optional<std::uint32_t> targetCharacterId;
};

struct LoadResult
{
    bool               succeeded = false;
    std::vector<Entry> entries;
};

struct Target
{
    std::uint32_t characterId = 0;
    std::string   name;
};

[[nodiscard]] LoadResult            Load(std::uint32_t ownerId, bool friends);
[[nodiscard]] std::optional<Target> ResolveTarget(std::uint32_t ownerId, std::string_view name);
[[nodiscard]] std::optional<Entry>  Add(
    std::uint32_t ownerId, bool friends, const Target& target, const std::vector<Entry>& existing);
[[nodiscard]] bool Remove(std::uint32_t ownerId, bool friends, std::uint32_t slot);

} // namespace bahamut::social
