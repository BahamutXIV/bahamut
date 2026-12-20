#pragma once

#include "db/database.h"
#include "group/world_group_cache.h"
#include "group/world_group_id_allocator.h"
#include "protocol/game/s2c/0x017a_synch_group_work_values.h"
#include "protocol/game/support/group_wire.h"
#include "social/linkshell_rank.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bahamut::world
{

inline constexpr std::string_view kLoadLinkshellByNameSql =
    "SELECT id, name, crest_icon, master FROM linkshells WHERE name = ? LIMIT 1";

inline constexpr std::string_view kLoadLinkshellByIdSql =
    "SELECT id, name, crest_icon, master FROM linkshells WHERE id = ? LIMIT 1";

inline constexpr std::string_view kLoadLinkshellMembersSql =
    "SELECT character_id, linkshell_id, rank FROM chara_linkshells WHERE linkshell_id = ?";

inline constexpr std::string_view kLoadPlayerLinkshellMembershipsSql =
    "SELECT character_id, linkshell_id, rank FROM chara_linkshells WHERE character_id = ? ORDER BY linkshell_id";

inline constexpr std::string_view kCreateLinkshellSql =
    "INSERT INTO linkshells (name, crest_icon, master, rank) VALUES (?, ?, ?, ?)";

inline constexpr std::string_view kLinkshellSelectLastInsertIdSql =
    "SELECT LAST_INSERT_ID()";

inline constexpr std::string_view kLinkshellExistsSql =
    "SELECT id FROM linkshells WHERE name = ? LIMIT 1";

inline constexpr std::string_view kAddLinkshellMemberSql =
    "INSERT INTO chara_linkshells (character_id, linkshell_id, rank) VALUES (?, ?, ?)";

inline constexpr std::string_view kRemoveLinkshellMemberSql =
    "DELETE FROM chara_linkshells WHERE character_id = ? AND linkshell_id = ?";

inline constexpr std::string_view kClearActiveLinkshellIfMatchingSql =
    "UPDATE chara SET current_active_linkshell = '' "
    "WHERE id = ? AND current_active_linkshell = ?";

inline constexpr std::string_view kChangeLinkshellCrestSql =
    "UPDATE linkshells SET crest_icon = ? WHERE id = ?";

inline constexpr std::string_view kChangeLinkshellRankSql =
    "UPDATE chara_linkshells SET rank = ? WHERE character_id = ? AND linkshell_id = ?";

inline constexpr std::string_view kSetActiveLinkshellSql =
    "UPDATE chara SET current_active_linkshell = ? WHERE id = ?";

inline constexpr std::string_view kClearDisbandedActiveLinkshellSql =
    "UPDATE chara SET current_active_linkshell = '' "
    "WHERE id IN (SELECT character_id FROM chara_linkshells WHERE linkshell_id = ?) "
    "AND current_active_linkshell = (SELECT name FROM linkshells WHERE id = ?)";

inline constexpr std::string_view kRemoveAllLinkshellMembersSql =
    "DELETE FROM chara_linkshells WHERE linkshell_id = ?";

inline constexpr std::string_view kDeleteLinkshellSql =
    "DELETE FROM linkshells WHERE id = ?";

enum class LinkshellRepositoryError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow,
    TransactionFailed,
    Unsupported
};

struct LinkshellRecord
{
    std::uint64_t id = 0;
    std::string   name;
    std::uint16_t crestIcon = 0;
    std::uint32_t master    = 0;
};

struct LinkshellMemberRecord
{
    std::uint32_t characterId = 0;
    std::uint64_t linkshellId = 0;
    std::uint8_t  rank        = 0;
};

struct LinkshellLoadResult
{
    LinkshellRepositoryError       error = LinkshellRepositoryError::None;
    db::DbStatus                   dbStatus;
    std::optional<LinkshellRecord> linkshell;

    [[nodiscard]] bool Succeeded() const;
};

struct LinkshellMembershipResult
{
    LinkshellRepositoryError           error = LinkshellRepositoryError::None;
    db::DbStatus                       dbStatus;
    std::vector<LinkshellMemberRecord> memberships;

    [[nodiscard]] bool Succeeded() const;
};

struct LinkshellExistsResult
{
    LinkshellRepositoryError error = LinkshellRepositoryError::None;
    db::DbStatus             dbStatus;
    bool                     exists = false;

    [[nodiscard]] bool Succeeded() const;
};

struct LinkshellCreateResult
{
    LinkshellRepositoryError error = LinkshellRepositoryError::None;
    db::DbStatus             dbStatus;
    std::uint64_t            linkshellId  = 0;
    std::uint64_t            rowsAffected = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct LinkshellMutationResult
{
    LinkshellRepositoryError error = LinkshellRepositoryError::None;
    db::DbStatus             dbStatus;
    std::uint64_t            rowsAffected = 0;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LinkshellLoadResult       LoadLinkshellByName(std::string_view name);
[[nodiscard]] LinkshellLoadResult       LoadLinkshellById(std::uint64_t linkshellId);
[[nodiscard]] LinkshellMembershipResult LoadLinkshellMembers(std::uint64_t linkshellId);
[[nodiscard]] LinkshellMembershipResult LoadPlayerLinkshellMemberships(std::uint32_t characterId);
[[nodiscard]] LinkshellExistsResult     LinkshellExists(std::string_view name);
[[nodiscard]] LinkshellCreateResult     CreateLinkshell(
    std::string_view name,
    std::uint16_t    crestIcon,
    std::uint32_t    masterCharacterId,
    bool             selectActive = false);
[[nodiscard]] LinkshellMutationResult AddLinkshellMember(
    std::uint64_t linkshellId,
    std::uint32_t characterId,
    std::uint8_t  rank);
[[nodiscard]] LinkshellMutationResult RemoveLinkshellMemberAndClearActive(
    std::uint64_t    linkshellId,
    std::uint32_t    characterId,
    std::string_view linkshellName);
[[nodiscard]] LinkshellMutationResult ChangeLinkshellCrest(
    std::uint64_t linkshellId,
    std::uint16_t crestIcon);
[[nodiscard]] LinkshellMutationResult ChangeLinkshellRank(
    std::uint64_t linkshellId,
    std::uint32_t characterId,
    std::uint8_t  rank);
[[nodiscard]] LinkshellMutationResult DeleteLinkshell(std::uint64_t linkshellId);
[[nodiscard]] LinkshellMutationResult SetActiveLinkshell(
    std::uint32_t    characterId,
    std::string_view name);

inline constexpr std::uint32_t kLinkshellGroupType                 = protocol::game::support::GROUP_TYPE_LINKSHELL;
inline constexpr std::size_t   kLinkshellMaxAllowed                = 8;
inline constexpr std::int32_t  kLinkshellCreateResultSuccess       = 0;
inline constexpr std::int32_t  kLinkshellCreateResultAlreadyExists = 1;

// LinkshellResult codes for a disband. PopulaceLinkshellManager.lua branches on them.
inline constexpr std::int32_t kLinkshellDisbandResultSuccess = 0;
inline constexpr std::int32_t kLinkshellDisbandResultRefused = 1;
inline constexpr std::int32_t kLinkshellDisbandResultFailed  = 3;

enum class WorldLinkshellError
{
    None,
    NotFound,
    RepositoryFailure,
    Unsupported,
    InvalidOperation,
    NotMember,
    FullLinkshell,
    MaxMemberships
};

struct WorldLinkshellMember
{
    std::uint32_t characterId = 0;
    std::uint8_t  rank        = social::kLinkshellRankMember;
    std::string   name;
};

struct WorldLinkshellSnapshot
{
    std::uint64_t                     dbId    = 0;
    std::uint64_t                     groupId = 0;
    std::string                       name;
    std::uint16_t                     crestIcon         = 0;
    std::uint32_t                     masterCharacterId = 0;
    std::uint8_t                      rank              = social::kLinkshellRankMaster;
    std::vector<WorldLinkshellMember> members;
};

struct WorldLinkshellLoadResult
{
    WorldLinkshellError                   error           = WorldLinkshellError::None;
    LinkshellRepositoryError              repositoryError = LinkshellRepositoryError::None;
    std::optional<WorldLinkshellSnapshot> linkshell;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLinkshellMembershipLoadResult
{
    WorldLinkshellError                 error           = WorldLinkshellError::None;
    LinkshellRepositoryError            repositoryError = LinkshellRepositoryError::None;
    std::vector<WorldLinkshellSnapshot> linkshells;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLinkshellMutationResult
{
    WorldLinkshellError                   error           = WorldLinkshellError::None;
    LinkshellRepositoryError              repositoryError = LinkshellRepositoryError::None;
    std::optional<WorldLinkshellSnapshot> linkshell;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLinkshellCreateCheckResult
{
    WorldLinkshellError      error           = WorldLinkshellError::None;
    LinkshellRepositoryError repositoryError = LinkshellRepositoryError::None;
    std::int32_t             resultCode      = kLinkshellCreateResultSuccess;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLinkshellActiveResult
{
    WorldLinkshellError      error           = WorldLinkshellError::None;
    LinkshellRepositoryError repositoryError = LinkshellRepositoryError::None;
    std::uint64_t            groupId         = 0;

    [[nodiscard]] bool Succeeded() const;
};

struct WorldLinkshellCache
{
    WorldGroupRosterCache                      roster;
    std::vector<protocol::map::GroupWorkValue> initWorkValues;
};

class WorldLinkshellManager
{
public:
    explicit WorldLinkshellManager(
        std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator = nullptr);

    void SetCharacterName(std::uint32_t characterId, std::string_view name);

    [[nodiscard]] WorldLinkshellLoadResult           LoadLinkshellByName(std::string_view name);
    [[nodiscard]] WorldLinkshellLoadResult           LoadLinkshellById(std::uint64_t linkshellId);
    [[nodiscard]] WorldLinkshellMembershipLoadResult LoadPlayerLinkshellMemberships(std::uint32_t characterId);
    [[nodiscard]] WorldLinkshellCreateCheckResult    CanCreateLinkshell(std::string_view name);
    [[nodiscard]] WorldLinkshellMutationResult       CreateLinkshell(
        std::string_view name,
        std::uint16_t    crestIcon,
        std::uint32_t    masterCharacterId,
        bool             selectActive = false);
    [[nodiscard]] WorldLinkshellMutationResult DeleteLinkshell(std::string_view name);
    [[nodiscard]] WorldLinkshellMutationResult ChangeLinkshellCrest(
        std::string_view name,
        std::uint16_t    crestIcon);
    [[nodiscard]] WorldLinkshellMutationResult AddMemberToLinkshell(
        std::uint32_t    characterId,
        std::string_view name,
        std::uint8_t     rank = social::kLinkshellRankMember);
    [[nodiscard]] WorldLinkshellMutationResult RemoveMemberFromLinkshell(
        std::uint32_t    characterId,
        std::string_view name);
    [[nodiscard]] WorldLinkshellMutationResult ChangeMemberRank(
        std::uint32_t    characterId,
        std::string_view name,
        std::uint8_t     rank);
    [[nodiscard]] WorldLinkshellActiveResult SetActiveLinkshell(
        std::uint32_t    characterId,
        std::string_view name);
    [[nodiscard]] std::optional<std::uint32_t> FindMemberByName(
        std::string_view linkshellName,
        std::string_view memberName) const;

    [[nodiscard]] std::optional<WorldLinkshellSnapshot> GetLinkshellByName(std::string_view name) const;
    [[nodiscard]] std::optional<WorldLinkshellSnapshot> GetLinkshellByGroupId(std::uint64_t groupId) const;
    [[nodiscard]] std::size_t                           GetWorldGroupCount() const;

    // isOnline sets each roster row's online flag. Without it every member
    // reads online.
    [[nodiscard]] std::optional<WorldLinkshellCache> BuildLinkshellCache(
        std::uint32_t                             playerActorId,
        std::uint32_t                             locationCode,
        std::uint64_t                             groupId,
        const std::function<bool(std::uint32_t)>& isOnline = {}) const;

private:
    struct RuntimeLinkshell
    {
        LinkshellRecord                    record;
        std::uint64_t                      groupId = 0;
        std::uint8_t                       rank    = social::kLinkshellRankMaster;
        std::vector<LinkshellMemberRecord> members;
    };

    [[nodiscard]] WorldLinkshellLoadResult LoadFromRecord(const LinkshellRecord& record);
    [[nodiscard]] WorldLinkshellLoadResult MakeLoadFailure(
        WorldLinkshellError      error,
        LinkshellRepositoryError repositoryError = LinkshellRepositoryError::None) const;
    [[nodiscard]] WorldLinkshellMutationResult MakeMutationFailure(
        WorldLinkshellError      error,
        LinkshellRepositoryError repositoryError = LinkshellRepositoryError::None) const;
    [[nodiscard]] WorldLinkshellSnapshot Snapshot(const RuntimeLinkshell& linkshell) const;
    [[nodiscard]] WorldLinkshellCache    BuildCache(
        std::uint32_t                             playerActorId,
        std::uint32_t                             locationCode,
        const RuntimeLinkshell&                   linkshell,
        const std::function<bool(std::uint32_t)>& isOnline) const;
    [[nodiscard]] std::string             CharacterName(std::uint32_t characterId) const;
    [[nodiscard]] RuntimeLinkshell*       FindByName(std::string_view name);
    [[nodiscard]] const RuntimeLinkshell* FindByName(std::string_view name) const;
    [[nodiscard]] RuntimeLinkshell*       FindByDbId(std::uint64_t linkshellId);
    [[nodiscard]] const RuntimeLinkshell* FindByDbId(std::uint64_t linkshellId) const;
    [[nodiscard]] RuntimeLinkshell*       FindByGroupId(std::uint64_t groupId);
    [[nodiscard]] const RuntimeLinkshell* FindByGroupId(std::uint64_t groupId) const;
    [[nodiscard]] std::uint64_t           AllocateGroupId();

    void Store(RuntimeLinkshell linkshell);
    void Remove(RuntimeLinkshell& linkshell);
    void SortMembers(RuntimeLinkshell& linkshell) const;

    std::shared_ptr<WorldGroupIdAllocator>              groupIdAllocator_;
    std::unordered_map<std::uint64_t, RuntimeLinkshell> linkshellsByGroupId_;
    std::unordered_map<std::uint64_t, std::uint64_t>    groupIdsByDbId_;
    std::unordered_map<std::string, std::uint64_t>      groupIdsByName_;
    std::unordered_map<std::uint32_t, std::string>      characterNames_;
};

} // namespace bahamut::world
