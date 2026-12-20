#include "linkshell_manager.h"

#include "db/transaction.h"
#include "hash/murmur2.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace bahamut::world
{
namespace
{

[[nodiscard]] std::optional<LinkshellRecord> MakeLinkshell(const db::ResultSet& rset)
{
    if (rset.IsNull("id") || rset.IsNull("name") || rset.IsNull("crest_icon") || rset.IsNull("master"))
    {
        return std::nullopt;
    }

    const std::uint64_t id = rset.Get<std::uint64_t>("id");
    if (id == 0)
    {
        return std::nullopt;
    }

    return LinkshellRecord{
        id,
        rset.Get<std::string>("name"),
        rset.Get<std::uint16_t>("crest_icon"),
        rset.Get<std::uint32_t>("master")
    };
}

[[nodiscard]] std::optional<LinkshellMemberRecord> MakeMembership(const db::ResultSet& rset)
{
    if (rset.IsNull("character_id") || rset.IsNull("linkshell_id") || rset.IsNull("rank"))
    {
        return std::nullopt;
    }

    const std::uint64_t linkshellId = rset.Get<std::uint64_t>("linkshell_id");
    if (linkshellId == 0)
    {
        return std::nullopt;
    }

    return LinkshellMemberRecord{
        rset.Get<std::uint32_t>("character_id"),
        linkshellId,
        rset.Get<std::uint8_t>("rank")
    };
}

[[nodiscard]] LinkshellLoadResult MakeLoadInvalidRowResult(std::string_view message)
{
    return {
        LinkshellRepositoryError::InvalidRow,
        { db::DbError::QueryFailed, std::string(message) },
        {}
    };
}

[[nodiscard]] LinkshellMembershipResult MakeMembershipInvalidRowResult(std::string_view message)
{
    return {
        LinkshellRepositoryError::InvalidRow,
        { db::DbError::QueryFailed, std::string(message) },
        {}
    };
}

[[nodiscard]] LinkshellCreateResult MakeCreateFailure(
    LinkshellRepositoryError error,
    db::DbStatus             status)
{
    return { error, std::move(status), 0, 0 };
}

[[nodiscard]] LinkshellCreateResult MakeCreateTransactionFailure(db::DbStatus status)
{
    return MakeCreateFailure(LinkshellRepositoryError::TransactionFailed, std::move(status));
}

[[nodiscard]] LinkshellMutationResult MakeMutationSuccess(const db::ResultSet& result)
{
    return { LinkshellRepositoryError::None, {}, result.RowsAffected() };
}

[[nodiscard]] LinkshellMutationResult MakeRequiredMutationResult(
    const db::ResultSet& result,
    std::string_view     context)
{
    if (result.RowsAffected() == 0)
    {
        return {
            LinkshellRepositoryError::NotFound,
            { db::DbError::QueryFailed, std::string(context) },
            0
        };
    }
    return MakeMutationSuccess(result);
}

[[nodiscard]] LinkshellMutationResult MakeMutationFailure(std::string_view context)
{
    return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, std::string(context) }, 0 };
}

[[nodiscard]] WorldLinkshellError MapRepositoryError(LinkshellRepositoryError error)
{
    switch (error)
    {
        case LinkshellRepositoryError::None:
            return WorldLinkshellError::None;
        case LinkshellRepositoryError::NotFound:
            return WorldLinkshellError::NotFound;
        case LinkshellRepositoryError::Unsupported:
            return WorldLinkshellError::Unsupported;
        case LinkshellRepositoryError::QueryFailed:
        case LinkshellRepositoryError::InvalidRow:
        case LinkshellRepositoryError::TransactionFailed:
            return WorldLinkshellError::RepositoryFailure;
    }

    return WorldLinkshellError::RepositoryFailure;
}

[[nodiscard]] std::uint32_t HashWorkProperty(std::string_view name)
{
    return hash::MurmurHash2(name);
}

} // namespace

bool LinkshellLoadResult::Succeeded() const
{
    return error == LinkshellRepositoryError::None && dbStatus.Succeeded() && linkshell.has_value();
}

bool LinkshellMembershipResult::Succeeded() const
{
    return error == LinkshellRepositoryError::None && dbStatus.Succeeded();
}

bool LinkshellExistsResult::Succeeded() const
{
    return error == LinkshellRepositoryError::None && dbStatus.Succeeded();
}

bool LinkshellCreateResult::Succeeded() const
{
    return error == LinkshellRepositoryError::None && dbStatus.Succeeded() && linkshellId != 0;
}

bool LinkshellMutationResult::Succeeded() const
{
    return error == LinkshellRepositoryError::None && dbStatus.Succeeded();
}

LinkshellLoadResult LoadLinkshellByName(std::string_view name)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadLinkshellByNameSql), std::string(name));
    if (rset == nullptr)
    {
        return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, "linkshell name lookup failed" }, {} };
    }

    if (!rset->Next())
    {
        return { LinkshellRepositoryError::NotFound, {}, {} };
    }

    std::optional<LinkshellRecord> linkshell = MakeLinkshell(*rset);
    if (!linkshell.has_value())
    {
        return MakeLoadInvalidRowResult("linkshell name query returned an invalid row");
    }

    return { LinkshellRepositoryError::None, {}, *linkshell };
}

LinkshellLoadResult LoadLinkshellById(std::uint64_t linkshellId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadLinkshellByIdSql), linkshellId);
    if (rset == nullptr)
    {
        return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, "linkshell id lookup failed" }, {} };
    }

    if (!rset->Next())
    {
        return { LinkshellRepositoryError::NotFound, {}, {} };
    }

    std::optional<LinkshellRecord> linkshell = MakeLinkshell(*rset);
    if (!linkshell.has_value())
    {
        return MakeLoadInvalidRowResult("linkshell id query returned an invalid row");
    }

    return { LinkshellRepositoryError::None, {}, *linkshell };
}

LinkshellMembershipResult LoadLinkshellMembers(std::uint64_t linkshellId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadLinkshellMembersSql), linkshellId);
    if (rset == nullptr)
    {
        return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, "linkshell member query failed" }, {} };
    }

    LinkshellMembershipResult result;

    while (rset->Next())
    {
        std::optional<LinkshellMemberRecord> membership = MakeMembership(*rset);
        if (!membership.has_value())
        {
            return MakeMembershipInvalidRowResult("linkshell member query returned an invalid row");
        }

        result.memberships.push_back(*membership);
    }

    return result;
}

LinkshellMembershipResult LoadPlayerLinkshellMemberships(std::uint32_t characterId)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLoadPlayerLinkshellMembershipsSql), characterId);
    if (rset == nullptr)
    {
        return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, "player linkshell membership query failed" }, {} };
    }

    LinkshellMembershipResult result;

    while (rset->Next())
    {
        std::optional<LinkshellMemberRecord> membership = MakeMembership(*rset);
        if (!membership.has_value())
        {
            return MakeMembershipInvalidRowResult("player linkshell membership query returned an invalid row");
        }

        result.memberships.push_back(*membership);
    }

    return result;
}

LinkshellExistsResult LinkshellExists(std::string_view name)
{
    std::unique_ptr<db::ResultSet> rset = db::PreparedStmt(std::string(kLinkshellExistsSql), std::string(name));
    if (rset == nullptr)
    {
        return { LinkshellRepositoryError::QueryFailed, { db::DbError::QueryFailed, "linkshell exists query failed" }, false };
    }

    return { LinkshellRepositoryError::None, {}, rset->Next() };
}

LinkshellCreateResult CreateLinkshell(
    std::string_view name,
    std::uint16_t    crestIcon,
    std::uint32_t    masterCharacterId,
    bool             selectActive)
{
    LinkshellCreateResult workFailure;
    std::uint64_t         linkshellId  = 0;
    std::uint64_t         rowsAffected = 0;
    const bool            committed    = db::RunTransaction(
        [&]()
        {
            std::unique_ptr<db::ResultSet> inserted = db::PreparedStmt(
                std::string(kCreateLinkshellSql),
                std::string(name),
                crestIcon,
                masterCharacterId,
                social::kLinkshellRankMaster);
            if (inserted == nullptr)
            {
                workFailure = MakeCreateFailure(
                    LinkshellRepositoryError::QueryFailed,
                    { db::DbError::QueryFailed, "linkshell insert failed" });
                throw db::TransactionAbort{};
            }

            // The transaction holds the connection lock across both statements, so
            // the insert and this connection-scoped LAST_INSERT_ID() read are
            // already atomic.
            std::unique_ptr<db::ResultSet> lastId = db::PreparedStmt(std::string(kLinkshellSelectLastInsertIdSql));
            if (lastId == nullptr || !lastId->Next())
            {
                workFailure = MakeCreateFailure(
                    LinkshellRepositoryError::QueryFailed,
                    { db::DbError::QueryFailed, "last insert id query failed" });
                throw db::TransactionAbort{};
            }

            linkshellId = lastId->Get<std::uint64_t>(0);
            if (linkshellId == 0)
            {
                workFailure = MakeCreateFailure(
                    LinkshellRepositoryError::InvalidRow,
                    { db::DbError::QueryFailed, "last insert id query returned an invalid linkshell id" });
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> memberInserted = db::PreparedStmt(
                std::string(kAddLinkshellMemberSql),
                masterCharacterId,
                linkshellId,
                social::kLinkshellRankMaster);
            if (memberInserted == nullptr)
            {
                workFailure = MakeCreateFailure(
                    LinkshellRepositoryError::QueryFailed,
                    { db::DbError::QueryFailed, "linkshell founder member insert failed" });
                throw db::TransactionAbort{};
            }

            if (selectActive)
            {
                auto active = db::PreparedStmt(std::string(kSetActiveLinkshellSql), std::string(name), masterCharacterId);
                if (active == nullptr)
                {
                    workFailure = MakeCreateFailure(LinkshellRepositoryError::QueryFailed,
                                                    { db::DbError::QueryFailed, "linkshell active selection failed" });
                    throw db::TransactionAbort{};
                }
            }
            rowsAffected = inserted->RowsAffected() + memberInserted->RowsAffected();
        });

    // A recorded work failure (error set) takes precedence and was already
    // rolled back; only a begin/commit failure with nothing recorded maps to
    // TransactionFailed.
    if (workFailure.error != LinkshellRepositoryError::None)
    {
        return workFailure;
    }
    if (!committed)
    {
        return MakeCreateTransactionFailure({ db::DbError::TransactionFailed, "create linkshell transaction failed" });
    }

    return { LinkshellRepositoryError::None, {}, linkshellId, rowsAffected };
}

LinkshellMutationResult AddLinkshellMember(
    std::uint64_t linkshellId,
    std::uint32_t characterId,
    std::uint8_t  rank)
{
    std::unique_ptr<db::ResultSet> result = db::PreparedStmt(
        std::string(kAddLinkshellMemberSql), characterId, linkshellId, rank);
    if (result == nullptr)
    {
        return MakeMutationFailure("add linkshell member failed");
    }

    return MakeRequiredMutationResult(*result, "add linkshell member changed no row");
}

LinkshellMutationResult RemoveLinkshellMemberAndClearActive(
    std::uint64_t    linkshellId,
    std::uint32_t    characterId,
    std::string_view linkshellName)
{
    LinkshellMutationResult workResult;
    const bool              committed = db::RunTransaction(
        [&]()
        {
            std::unique_ptr<db::ResultSet> removed = db::PreparedStmt(
                std::string(kRemoveLinkshellMemberSql), characterId, linkshellId);
            if (removed == nullptr || removed->RowsAffected() != 1)
            {
                workResult = MakeMutationFailure("remove linkshell member failed");
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> cleared = db::PreparedStmt(
                std::string(kClearActiveLinkshellIfMatchingSql),
                characterId,
                std::string(linkshellName));
            if (cleared == nullptr)
            {
                workResult = MakeMutationFailure("clear removed active linkshell failed");
                throw db::TransactionAbort{};
            }
            workResult.rowsAffected = removed->RowsAffected() + cleared->RowsAffected();
        });

    if (workResult.error != LinkshellRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return {
            LinkshellRepositoryError::TransactionFailed,
            { db::DbError::TransactionFailed, "remove linkshell member transaction failed" },
            0
        };
    }
    return workResult;
}

LinkshellMutationResult ChangeLinkshellCrest(
    std::uint64_t linkshellId,
    std::uint16_t crestIcon)
{
    std::unique_ptr<db::ResultSet> result = db::PreparedStmt(
        std::string(kChangeLinkshellCrestSql), crestIcon, linkshellId);
    if (result == nullptr)
    {
        return MakeMutationFailure("change linkshell crest failed");
    }

    return MakeMutationSuccess(*result);
}

LinkshellMutationResult ChangeLinkshellRank(
    std::uint64_t linkshellId,
    std::uint32_t characterId,
    std::uint8_t  rank)
{
    std::unique_ptr<db::ResultSet> result = db::PreparedStmt(
        std::string(kChangeLinkshellRankSql), rank, characterId, linkshellId);
    if (result == nullptr)
    {
        return MakeMutationFailure("change linkshell rank failed");
    }

    return MakeMutationSuccess(*result);
}

LinkshellMutationResult DeleteLinkshell(std::uint64_t linkshellId)
{
    LinkshellMutationResult workResult;
    const bool              committed = db::RunTransaction(
        [&]()
        {
            // Active choices are cleared first because the clear reads the shell
            // name and its member rows.
            std::unique_ptr<db::ResultSet> cleared = db::PreparedStmt(
                std::string(kClearDisbandedActiveLinkshellSql), linkshellId, linkshellId);
            if (cleared == nullptr)
            {
                workResult = MakeMutationFailure("clear disbanded active linkshell failed");
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> members = db::PreparedStmt(
                std::string(kRemoveAllLinkshellMembersSql), linkshellId);
            if (members == nullptr)
            {
                workResult = MakeMutationFailure("remove disbanded linkshell members failed");
                throw db::TransactionAbort{};
            }

            std::unique_ptr<db::ResultSet> deleted = db::PreparedStmt(
                std::string(kDeleteLinkshellSql), linkshellId);
            if (deleted == nullptr)
            {
                workResult = MakeMutationFailure("delete linkshell failed");
                throw db::TransactionAbort{};
            }
            if (deleted->RowsAffected() == 0)
            {
                workResult = MakeRequiredMutationResult(*deleted, "delete linkshell changed no row");
                throw db::TransactionAbort{};
            }
            workResult.rowsAffected =
                cleared->RowsAffected() + members->RowsAffected() + deleted->RowsAffected();
        });

    if (workResult.error != LinkshellRepositoryError::None)
    {
        return workResult;
    }
    if (!committed)
    {
        return {
            LinkshellRepositoryError::TransactionFailed,
            { db::DbError::TransactionFailed, "delete linkshell transaction failed" },
            0
        };
    }
    return workResult;
}

LinkshellMutationResult SetActiveLinkshell(
    std::uint32_t    characterId,
    std::string_view name)
{
    std::unique_ptr<db::ResultSet> result = db::PreparedStmt(
        std::string(kSetActiveLinkshellSql), std::string(name), characterId);
    if (result == nullptr)
    {
        return MakeMutationFailure("set active linkshell failed");
    }

    return MakeMutationSuccess(*result);
}

bool WorldLinkshellLoadResult::Succeeded() const
{
    return error == WorldLinkshellError::None && linkshell.has_value();
}

bool WorldLinkshellMembershipLoadResult::Succeeded() const
{
    return error == WorldLinkshellError::None;
}

bool WorldLinkshellMutationResult::Succeeded() const
{
    return error == WorldLinkshellError::None;
}

bool WorldLinkshellCreateCheckResult::Succeeded() const
{
    return error == WorldLinkshellError::None;
}

bool WorldLinkshellActiveResult::Succeeded() const
{
    return error == WorldLinkshellError::None;
}

WorldLinkshellManager::WorldLinkshellManager(
    std::shared_ptr<WorldGroupIdAllocator> groupIdAllocator)
: groupIdAllocator_(std::move(groupIdAllocator))
{
    if (groupIdAllocator_ == nullptr)
    {
        groupIdAllocator_ = std::make_shared<WorldGroupIdAllocator>();
    }
}

void WorldLinkshellManager::SetCharacterName(std::uint32_t characterId, std::string_view name)
{
    characterNames_[characterId] = std::string(name);

    for (auto& entry : linkshellsByGroupId_)
    {
        SortMembers(entry.second);
    }
}

WorldLinkshellLoadResult WorldLinkshellManager::LoadLinkshellByName(std::string_view name)
{
    if (const RuntimeLinkshell* cached = FindByName(name); cached != nullptr)
    {
        return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*cached) };
    }

    LinkshellLoadResult loaded = bahamut::world::LoadLinkshellByName(name);
    if (!loaded.Succeeded())
    {
        return MakeLoadFailure(MapRepositoryError(loaded.error), loaded.error);
    }

    return LoadFromRecord(*loaded.linkshell);
}

WorldLinkshellLoadResult WorldLinkshellManager::LoadLinkshellById(std::uint64_t linkshellId)
{
    if (const RuntimeLinkshell* cached = FindByDbId(linkshellId); cached != nullptr)
    {
        return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*cached) };
    }

    LinkshellLoadResult loaded = bahamut::world::LoadLinkshellById(linkshellId);
    if (!loaded.Succeeded())
    {
        return MakeLoadFailure(MapRepositoryError(loaded.error), loaded.error);
    }

    return LoadFromRecord(*loaded.linkshell);
}

WorldLinkshellMembershipLoadResult WorldLinkshellManager::LoadPlayerLinkshellMemberships(
    std::uint32_t characterId)
{
    LinkshellMembershipResult memberships =
        bahamut::world::LoadPlayerLinkshellMemberships(characterId);
    if (!memberships.Succeeded())
    {
        return { MapRepositoryError(memberships.error), memberships.error, {} };
    }

    WorldLinkshellMembershipLoadResult result;
    result.linkshells.reserve(memberships.memberships.size());
    for (const LinkshellMemberRecord& membership : memberships.memberships)
    {
        WorldLinkshellLoadResult loaded = LoadLinkshellById(membership.linkshellId);
        if (!loaded.Succeeded())
        {
            return { loaded.error, loaded.repositoryError, {} };
        }

        result.linkshells.push_back(*loaded.linkshell);
    }

    return result;
}

WorldLinkshellCreateCheckResult WorldLinkshellManager::CanCreateLinkshell(std::string_view name)
{
    LinkshellExistsResult exists = bahamut::world::LinkshellExists(name);
    if (!exists.Succeeded())
    {
        return { MapRepositoryError(exists.error), exists.error, kLinkshellCreateResultSuccess };
    }

    if (exists.exists)
    {
        return { WorldLinkshellError::None, LinkshellRepositoryError::None, kLinkshellCreateResultAlreadyExists };
    }

    return {};
}

WorldLinkshellMutationResult WorldLinkshellManager::CreateLinkshell(
    std::string_view name,
    std::uint16_t    crestIcon,
    std::uint32_t    masterCharacterId,
    bool             selectActive)
{
    LinkshellCreateResult created =
        bahamut::world::CreateLinkshell(name, crestIcon, masterCharacterId, selectActive);
    if (!created.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(created.error), created.error);
    }

    RuntimeLinkshell linkshell;
    linkshell.record = {
        created.linkshellId,
        std::string(name),
        crestIcon,
        masterCharacterId
    };
    linkshell.groupId = AllocateGroupId();
    linkshell.members.push_back({ masterCharacterId, created.linkshellId, social::kLinkshellRankMaster });
    SortMembers(linkshell);

    std::uint64_t groupId = linkshell.groupId;
    Store(std::move(linkshell));
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*FindByGroupId(groupId)) };
}

WorldLinkshellMutationResult WorldLinkshellManager::DeleteLinkshell(std::string_view name)
{
    RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
        if (!loaded.Succeeded())
        {
            return MakeMutationFailure(loaded.error, loaded.repositoryError);
        }

        linkshell = FindByName(name);
    }

    if (linkshell == nullptr)
    {
        return MakeMutationFailure(WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound);
    }

    LinkshellMutationResult deleted = bahamut::world::DeleteLinkshell(linkshell->record.id);
    if (!deleted.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(deleted.error), deleted.error);
    }

    WorldLinkshellSnapshot snapshot = Snapshot(*linkshell);
    Remove(*linkshell);
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, std::move(snapshot) };
}

WorldLinkshellMutationResult WorldLinkshellManager::ChangeLinkshellCrest(
    std::string_view name,
    std::uint16_t    crestIcon)
{
    RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
        if (!loaded.Succeeded())
        {
            return MakeMutationFailure(loaded.error, loaded.repositoryError);
        }

        linkshell = FindByName(name);
    }

    if (linkshell == nullptr)
    {
        return MakeMutationFailure(WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound);
    }

    LinkshellMutationResult changed =
        bahamut::world::ChangeLinkshellCrest(linkshell->record.id, crestIcon);
    if (!changed.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(changed.error), changed.error);
    }

    linkshell->record.crestIcon = crestIcon;
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*linkshell) };
}

WorldLinkshellMutationResult WorldLinkshellManager::AddMemberToLinkshell(
    std::uint32_t    characterId,
    std::string_view name,
    std::uint8_t     rank)
{
    WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
    if (!loaded.Succeeded())
    {
        return MakeMutationFailure(loaded.error, loaded.repositoryError);
    }

    RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        return MakeMutationFailure(WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound);
    }

    if (linkshell->members.size() >= social::kLinkshellMaxMembers)
    {
        return MakeMutationFailure(WorldLinkshellError::FullLinkshell);
    }

    auto alreadyMember = std::find_if(
        linkshell->members.begin(),
        linkshell->members.end(),
        [characterId](const LinkshellMemberRecord& member)
        {
            return member.characterId == characterId;
        });
    if (alreadyMember != linkshell->members.end())
    {
        return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*linkshell) };
    }

    LinkshellMutationResult added =
        bahamut::world::AddLinkshellMember(linkshell->record.id, characterId, rank);
    if (!added.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(added.error), added.error);
    }

    linkshell->members.push_back({ characterId, linkshell->record.id, rank });
    SortMembers(*linkshell);
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*linkshell) };
}

WorldLinkshellMutationResult WorldLinkshellManager::RemoveMemberFromLinkshell(
    std::uint32_t    characterId,
    std::string_view name)
{
    RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
        if (!loaded.Succeeded())
        {
            return MakeMutationFailure(loaded.error, loaded.repositoryError);
        }

        linkshell = FindByName(name);
    }

    if (linkshell == nullptr)
    {
        return MakeMutationFailure(WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound);
    }

    auto found = std::find_if(
        linkshell->members.begin(),
        linkshell->members.end(),
        [characterId](const LinkshellMemberRecord& member)
        {
            return member.characterId == characterId;
        });
    if (found == linkshell->members.end())
    {
        return MakeMutationFailure(WorldLinkshellError::NotMember);
    }

    LinkshellMutationResult removed =
        bahamut::world::RemoveLinkshellMemberAndClearActive(
            linkshell->record.id, characterId, linkshell->record.name);
    if (!removed.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(removed.error), removed.error);
    }

    linkshell->members.erase(found);
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*linkshell) };
}

WorldLinkshellMutationResult WorldLinkshellManager::ChangeMemberRank(
    std::uint32_t    characterId,
    std::string_view name,
    std::uint8_t     rank)
{
    RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
        if (!loaded.Succeeded())
        {
            return MakeMutationFailure(loaded.error, loaded.repositoryError);
        }

        linkshell = FindByName(name);
    }

    if (linkshell == nullptr)
    {
        return MakeMutationFailure(WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound);
    }

    auto found = std::find_if(
        linkshell->members.begin(),
        linkshell->members.end(),
        [characterId](const LinkshellMemberRecord& member)
        {
            return member.characterId == characterId;
        });
    if (found == linkshell->members.end())
    {
        return MakeMutationFailure(WorldLinkshellError::NotMember);
    }

    LinkshellMutationResult changed =
        bahamut::world::ChangeLinkshellRank(linkshell->record.id, characterId, rank);
    if (!changed.Succeeded())
    {
        return MakeMutationFailure(MapRepositoryError(changed.error), changed.error);
    }

    found->rank = rank;
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*linkshell) };
}

WorldLinkshellActiveResult WorldLinkshellManager::SetActiveLinkshell(
    std::uint32_t    characterId,
    std::string_view name)
{
    if (name.empty())
    {
        LinkshellMutationResult changed = bahamut::world::SetActiveLinkshell(characterId, "");
        if (!changed.Succeeded())
        {
            return { MapRepositoryError(changed.error), changed.error, 0 };
        }

        return {};
    }

    WorldLinkshellLoadResult loaded = LoadLinkshellByName(name);
    if (!loaded.Succeeded())
    {
        return { loaded.error, loaded.repositoryError, 0 };
    }

    const RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        return { WorldLinkshellError::NotFound, LinkshellRepositoryError::NotFound, 0 };
    }

    const auto found = std::find_if(
        linkshell->members.begin(),
        linkshell->members.end(),
        [characterId](const LinkshellMemberRecord& member)
        {
            return member.characterId == characterId;
        });
    if (found == linkshell->members.end())
    {
        return { WorldLinkshellError::NotMember, LinkshellRepositoryError::None, 0 };
    }

    LinkshellMutationResult changed = bahamut::world::SetActiveLinkshell(characterId, name);
    if (!changed.Succeeded())
    {
        return { MapRepositoryError(changed.error), changed.error, 0 };
    }

    return { WorldLinkshellError::None, LinkshellRepositoryError::None, linkshell->groupId };
}

std::optional<std::uint32_t> WorldLinkshellManager::FindMemberByName(
    std::string_view linkshellName,
    std::string_view memberName) const
{
    const RuntimeLinkshell* linkshell = FindByName(linkshellName);
    if (linkshell == nullptr)
    {
        return std::nullopt;
    }

    for (const LinkshellMemberRecord& member : linkshell->members)
    {
        if (CharacterName(member.characterId) == memberName)
        {
            return member.characterId;
        }
    }

    return std::nullopt;
}

std::optional<WorldLinkshellSnapshot> WorldLinkshellManager::GetLinkshellByName(
    std::string_view name) const
{
    const RuntimeLinkshell* linkshell = FindByName(name);
    if (linkshell == nullptr)
    {
        return std::nullopt;
    }

    return Snapshot(*linkshell);
}

std::optional<WorldLinkshellSnapshot> WorldLinkshellManager::GetLinkshellByGroupId(
    std::uint64_t groupId) const
{
    const RuntimeLinkshell* linkshell = FindByGroupId(groupId);
    if (linkshell == nullptr)
    {
        return std::nullopt;
    }

    return Snapshot(*linkshell);
}

std::size_t WorldLinkshellManager::GetWorldGroupCount() const
{
    return linkshellsByGroupId_.size();
}

std::optional<WorldLinkshellCache> WorldLinkshellManager::BuildLinkshellCache(
    std::uint32_t                             playerActorId,
    std::uint32_t                             locationCode,
    std::uint64_t                             groupId,
    const std::function<bool(std::uint32_t)>& isOnline) const
{
    const RuntimeLinkshell* linkshell = FindByGroupId(groupId);
    if (linkshell == nullptr)
    {
        return std::nullopt;
    }

    return BuildCache(playerActorId, locationCode, *linkshell, isOnline);
}

WorldLinkshellLoadResult WorldLinkshellManager::LoadFromRecord(const LinkshellRecord& record)
{
    if (const RuntimeLinkshell* cached = FindByDbId(record.id); cached != nullptr)
    {
        return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*cached) };
    }

    LinkshellMembershipResult members = bahamut::world::LoadLinkshellMembers(record.id);
    if (!members.Succeeded())
    {
        return MakeLoadFailure(MapRepositoryError(members.error), members.error);
    }

    RuntimeLinkshell linkshell;
    linkshell.record  = record;
    linkshell.groupId = AllocateGroupId();
    linkshell.members = members.memberships;
    SortMembers(linkshell);

    std::uint64_t groupId = linkshell.groupId;
    Store(std::move(linkshell));
    return { WorldLinkshellError::None, LinkshellRepositoryError::None, Snapshot(*FindByGroupId(groupId)) };
}

WorldLinkshellLoadResult WorldLinkshellManager::MakeLoadFailure(
    WorldLinkshellError      error,
    LinkshellRepositoryError repositoryError) const
{
    return { error, repositoryError, {} };
}

WorldLinkshellMutationResult WorldLinkshellManager::MakeMutationFailure(
    WorldLinkshellError      error,
    LinkshellRepositoryError repositoryError) const
{
    return { error, repositoryError, {} };
}

WorldLinkshellSnapshot WorldLinkshellManager::Snapshot(const RuntimeLinkshell& linkshell) const
{
    WorldLinkshellSnapshot snapshot;
    snapshot.dbId              = linkshell.record.id;
    snapshot.groupId           = linkshell.groupId;
    snapshot.name              = linkshell.record.name;
    snapshot.crestIcon         = linkshell.record.crestIcon;
    snapshot.masterCharacterId = linkshell.record.master;
    snapshot.rank              = linkshell.rank;
    snapshot.members.reserve(linkshell.members.size());

    for (const LinkshellMemberRecord& member : linkshell.members)
    {
        snapshot.members.push_back(
            WorldLinkshellMember{
                member.characterId,
                member.rank,
                CharacterName(member.characterId) });
    }

    return snapshot;
}

WorldLinkshellCache WorldLinkshellManager::BuildCache(
    std::uint32_t                             playerActorId,
    std::uint32_t                             locationCode,
    const RuntimeLinkshell&                   linkshell,
    const std::function<bool(std::uint32_t)>& isOnline) const
{
    WorldLinkshellSnapshot snapshot = Snapshot(linkshell);

    WorldLinkshellCache cache;
    cache.roster.playerActorId       = playerActorId;
    cache.roster.locationCode        = locationCode;
    cache.roster.sequenceId          = 0;
    cache.roster.group.groupId       = snapshot.groupId;
    cache.roster.group.typeId        = kLinkshellGroupType;
    cache.roster.group.localizedName = -1;
    cache.roster.group.groupName     = snapshot.name;
    cache.roster.group.memberCount   = static_cast<std::uint32_t>(snapshot.members.size());
    cache.roster.members.reserve(snapshot.members.size());

    // A logged-out member's row carries online 0.

    for (const WorldLinkshellMember& member : snapshot.members)
    {
        cache.roster.members.push_back(
            protocol::map::GroupMember{
                member.characterId,
                -1,
                0,
                false,
                !isOnline || isOnline(member.characterId),
                member.name });
    }

    cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt64(
        HashWorkProperty("work._globalSave.master"),
        snapshot.masterCharacterId));
    cache.initWorkValues.push_back(protocol::map::MakeGroupWorkUInt16(
        HashWorkProperty("work._globalSave.crestIcon[0]"),
        snapshot.crestIcon));
    cache.initWorkValues.push_back(protocol::map::MakeGroupWorkByte(
        HashWorkProperty("work._globalSave.rank"),
        snapshot.rank));

    // Client rank gates use roster indexes: xivl-client-structs:docs/linkshell-rank-work-contract.md.
    for (std::size_t index = 0; index < snapshot.members.size(); ++index)
    {
        std::string propertyName =
            "work._memberSave[" + std::to_string(index) + "].rank";
        cache.initWorkValues.push_back(protocol::map::MakeGroupWorkByte(
            HashWorkProperty(propertyName),
            snapshot.members[index].rank));
    }

    return cache;
}

std::string WorldLinkshellManager::CharacterName(std::uint32_t characterId) const
{
    auto found = characterNames_.find(characterId);
    if (found == characterNames_.end())
    {
        return {};
    }

    return found->second;
}

WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByName(
    std::string_view name)
{
    auto foundGroupId = groupIdsByName_.find(std::string(name));
    if (foundGroupId == groupIdsByName_.end())
    {
        return nullptr;
    }

    return FindByGroupId(foundGroupId->second);
}

const WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByName(
    std::string_view name) const
{
    auto foundGroupId = groupIdsByName_.find(std::string(name));
    if (foundGroupId == groupIdsByName_.end())
    {
        return nullptr;
    }

    return FindByGroupId(foundGroupId->second);
}

WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByDbId(
    std::uint64_t linkshellId)
{
    auto foundGroupId = groupIdsByDbId_.find(linkshellId);
    if (foundGroupId == groupIdsByDbId_.end())
    {
        return nullptr;
    }

    return FindByGroupId(foundGroupId->second);
}

const WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByDbId(
    std::uint64_t linkshellId) const
{
    auto foundGroupId = groupIdsByDbId_.find(linkshellId);
    if (foundGroupId == groupIdsByDbId_.end())
    {
        return nullptr;
    }

    return FindByGroupId(foundGroupId->second);
}

WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByGroupId(
    std::uint64_t groupId)
{
    auto found = linkshellsByGroupId_.find(groupId);
    if (found == linkshellsByGroupId_.end())
    {
        return nullptr;
    }

    return &found->second;
}

const WorldLinkshellManager::RuntimeLinkshell* WorldLinkshellManager::FindByGroupId(
    std::uint64_t groupId) const
{
    auto found = linkshellsByGroupId_.find(groupId);
    if (found == linkshellsByGroupId_.end())
    {
        return nullptr;
    }

    return &found->second;
}

std::uint64_t WorldLinkshellManager::AllocateGroupId()
{
    return groupIdAllocator_->Allocate();
}

void WorldLinkshellManager::Store(RuntimeLinkshell linkshell)
{
    const std::uint64_t groupId = linkshell.groupId;
    const std::uint64_t dbId    = linkshell.record.id;
    const std::string   name    = linkshell.record.name;

    linkshellsByGroupId_[groupId] = std::move(linkshell);
    groupIdsByDbId_[dbId]         = groupId;
    groupIdsByName_[name]         = groupId;
}

void WorldLinkshellManager::Remove(RuntimeLinkshell& linkshell)
{
    const std::uint64_t groupId = linkshell.groupId;
    const std::uint64_t dbId    = linkshell.record.id;
    const std::string   name    = linkshell.record.name;

    groupIdsByDbId_.erase(dbId);
    groupIdsByName_.erase(name);
    linkshellsByGroupId_.erase(groupId);
}

void WorldLinkshellManager::SortMembers(RuntimeLinkshell& linkshell) const
{
    std::sort(
        linkshell.members.begin(),
        linkshell.members.end(),
        [this](const LinkshellMemberRecord& left, const LinkshellMemberRecord& right)
        {
            const std::string leftName  = CharacterName(left.characterId);
            const std::string rightName = CharacterName(right.characterId);
            if (!leftName.empty() || !rightName.empty())
            {
                return leftName < rightName;
            }

            return left.characterId < right.characterId;
        });
}

} // namespace bahamut::world
