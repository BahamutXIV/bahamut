#include "world_linkshell_harness.h"

#include "db/query_validation.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bahamut::tests::harness
{
namespace
{

using bahamut::db::testing::InMemoryResultSet;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;

struct TransactionSnapshot
{
    std::unordered_map<std::string, bahamut::world::LinkshellRecord>                      recordsByName;
    std::unordered_map<std::uint64_t, bahamut::world::LinkshellRecord>                    recordsById;
    std::unordered_map<std::uint64_t, std::vector<bahamut::world::LinkshellMemberRecord>> membersByLinkshellId;
};

std::unordered_map<const void*, TransactionSnapshot> gTransactionSnapshots;

const std::vector<std::string> kLinkshellColumns  = { "id", "name", "crest_icon", "master" };
const std::vector<std::string> kMembershipColumns = { "character_id", "linkshell_id", "rank" };

Row LinkshellRow(const bahamut::world::LinkshellRecord& record)
{
    return Row{
        static_cast<std::int64_t>(record.id),
        record.name,
        static_cast<std::int64_t>(record.crestIcon),
        static_cast<std::int64_t>(record.master)
    };
}

Row MembershipRow(const bahamut::world::LinkshellMemberRecord& member)
{
    return Row{
        static_cast<std::int64_t>(member.characterId),
        static_cast<std::int64_t>(member.linkshellId),
        static_cast<std::int64_t>(member.rank)
    };
}

std::unique_ptr<bahamut::db::ResultSet> MakeSelect(
    const std::string& query, std::vector<std::string> columns, std::vector<Row> rows)
{
    return std::make_unique<InMemoryResultSet>(query, std::move(columns), std::move(rows));
}

std::unique_ptr<bahamut::db::ResultSet> MakeUpdate(const std::string& query, std::size_t rowsAffected)
{
    return std::make_unique<InMemoryResultSet>(query, rowsAffected);
}

} // namespace

std::unique_ptr<bahamut::db::ResultSet> FakeLinkshellDatabase::Fail(const std::string& query)
{
    (void)query;
    bahamut::db::detail::SetLastErrorNumber(0);
    return nullptr;
}

std::unique_ptr<bahamut::db::ResultSet> FakeLinkshellDatabase::Execute(
    const std::string& query, const std::vector<bahamut::db::BoundValue>& params)
{
    using bahamut::world::kAddLinkshellMemberSql;
    using bahamut::world::kChangeLinkshellCrestSql;
    using bahamut::world::kChangeLinkshellRankSql;
    using bahamut::world::kClearActiveLinkshellIfMatchingSql;
    using bahamut::world::kClearDisbandedActiveLinkshellSql;
    using bahamut::world::kCreateLinkshellSql;
    using bahamut::world::kDeleteLinkshellSql;
    using bahamut::world::kLinkshellExistsSql;
    using bahamut::world::kLinkshellSelectLastInsertIdSql;
    using bahamut::world::kLoadLinkshellByIdSql;
    using bahamut::world::kLoadLinkshellByNameSql;
    using bahamut::world::kLoadLinkshellMembersSql;
    using bahamut::world::kLoadPlayerLinkshellMembershipsSql;
    using bahamut::world::kRemoveAllLinkshellMembersSql;
    using bahamut::world::kRemoveLinkshellMemberSql;
    using bahamut::world::kSetActiveLinkshellSql;

    calls.push_back({ query, params });

    if (bahamut::db::detail::validateQueryLeadingKeyword(query) == bahamut::db::ResultSetType::Invalid ||
        !bahamut::db::detail::validateQueryContent(query))
    {
        bahamut::db::detail::SetLastErrorNumber(0);
        return nullptr;
    }

    const std::size_t expectedParamCount = bahamut::db::detail::countPlaceholders(query);
    if (params.size() != expectedParamCount)
    {
        throw std::runtime_error(
            "FakeLinkshellDatabase::Execute: parameter count mismatch for query '" + query + "': expected " +
            std::to_string(expectedParamCount) + ", provided " + std::to_string(params.size()));
    }

    if (query == "START TRANSACTION")
    {
        if (createBeginError)
        {
            return Fail(query);
        }
        gTransactionSnapshots[this] = TransactionSnapshot{ recordsByName, recordsById, membersByLinkshellId };
        bahamut::db::detail::SetLastErrorNumber(0);
        return MakeUpdate(query, 0);
    }
    if (query == "COMMIT")
    {
        if (createCommitError)
        {
            return Fail(query);
        }
        gTransactionSnapshots.erase(this);
        bahamut::db::detail::SetLastErrorNumber(0);
        return MakeUpdate(query, 0);
    }
    if (query == "ROLLBACK")
    {
        auto snapshot = gTransactionSnapshots.find(this);
        if (snapshot != gTransactionSnapshots.end())
        {
            recordsByName        = std::move(snapshot->second.recordsByName);
            recordsById          = std::move(snapshot->second.recordsById);
            membersByLinkshellId = std::move(snapshot->second.membersByLinkshellId);
            gTransactionSnapshots.erase(snapshot);
        }
        bahamut::db::detail::SetLastErrorNumber(0);
        return MakeUpdate(query, 0);
    }

    if (query == kLoadLinkshellByNameSql)
    {
        const std::string name = ParamAs<std::string>(params[0]);
        namesLoaded.push_back(name);
        if (loadByNameError)
        {
            return Fail(query);
        }

        auto found = recordsByName.find(name);
        if (found == recordsByName.end())
        {
            return MakeSelect(query, kLinkshellColumns, {});
        }

        return MakeSelect(query, kLinkshellColumns, { LinkshellRow(found->second) });
    }

    if (query == kLoadLinkshellByIdSql)
    {
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[0]);
        idsLoaded.push_back(linkshellId);
        if (loadByIdError)
        {
            return Fail(query);
        }

        auto found = recordsById.find(linkshellId);
        if (found == recordsById.end())
        {
            return MakeSelect(query, kLinkshellColumns, {});
        }

        return MakeSelect(query, kLinkshellColumns, { LinkshellRow(found->second) });
    }

    if (query == kLoadLinkshellMembersSql)
    {
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[0]);
        memberLoads.push_back(linkshellId);
        if (memberLoadError)
        {
            return Fail(query);
        }

        std::vector<Row> rows;
        for (const bahamut::world::LinkshellMemberRecord& member : membersByLinkshellId[linkshellId])
        {
            rows.push_back(MembershipRow(member));
        }
        return MakeSelect(query, kMembershipColumns, std::move(rows));
    }

    if (query == kLoadPlayerLinkshellMembershipsSql)
    {
        const std::uint32_t characterId = ParamAs<std::uint32_t>(params[0]);
        playerMembershipLoads.push_back(characterId);
        if (playerMembershipError)
        {
            return Fail(query);
        }

        std::vector<bahamut::world::LinkshellMemberRecord> memberships;
        for (const auto& [linkshellId, members] : membersByLinkshellId)
        {
            for (const bahamut::world::LinkshellMemberRecord& member : members)
            {
                if (member.characterId == characterId)
                {
                    memberships.push_back(member);
                }
            }
        }
        std::sort(
            memberships.begin(),
            memberships.end(),
            [](const bahamut::world::LinkshellMemberRecord& a, const bahamut::world::LinkshellMemberRecord& b)
            {
                return a.linkshellId < b.linkshellId;
            });

        std::vector<Row> rows;
        for (const bahamut::world::LinkshellMemberRecord& membership : memberships)
        {
            rows.push_back(MembershipRow(membership));
        }
        return MakeSelect(query, kMembershipColumns, std::move(rows));
    }

    if (query == kLinkshellExistsSql)
    {
        const std::string name = ParamAs<std::string>(params[0]);
        existsChecks.push_back(name);
        if (existsError)
        {
            return Fail(query);
        }

        auto found = recordsByName.find(name);
        if (found == recordsByName.end())
        {
            return MakeSelect(query, { "id" }, {});
        }

        return MakeSelect(query, { "id" }, { Row{ static_cast<std::int64_t>(found->second.id) } });
    }

    if (query == kCreateLinkshellSql)
    {
        const std::string   name              = ParamAs<std::string>(params[0]);
        const std::uint16_t crestIcon         = ParamAs<std::uint16_t>(params[1]);
        const std::uint32_t masterCharacterId = ParamAs<std::uint32_t>(params[2]);
        createRequests.push_back({ name, crestIcon, masterCharacterId });
        if (createInsertError)
        {
            return Fail(query);
        }

        bahamut::world::LinkshellRecord record{ nextCreatedId, name, crestIcon, masterCharacterId };
        recordsByName[record.name] = record;
        recordsById[record.id]     = record;
        return MakeUpdate(query, 1);
    }

    if (query == kLinkshellSelectLastInsertIdSql)
    {
        const std::uint64_t insertedId = nextCreatedId;
        ++nextCreatedId;
        return MakeSelect(query, { "id" }, { Row{ static_cast<std::int64_t>(insertedId) } });
    }

    if (query == kAddLinkshellMemberSql)
    {
        const std::uint32_t characterId = ParamAs<std::uint32_t>(params[0]);
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[1]);
        const std::uint8_t  rank        = ParamAs<std::uint8_t>(params[2]);

        const bool isFounderInsert = gTransactionSnapshots.contains(this);
        if (!isFounderInsert)
        {
            addRequests.push_back({ linkshellId, characterId, rank });
        }
        if (addError)
        {
            return Fail(query);
        }

        membersByLinkshellId[linkshellId].push_back({ characterId, linkshellId, rank });
        return MakeUpdate(query, 1);
    }

    if (query == kRemoveLinkshellMemberSql)
    {
        const std::uint32_t characterId = ParamAs<std::uint32_t>(params[0]);
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[1]);
        removeRequests.push_back({ linkshellId, characterId });
        if (removeError)
        {
            return Fail(query);
        }

        std::vector<bahamut::world::LinkshellMemberRecord>& members = membersByLinkshellId[linkshellId];
        std::erase_if(
            members,
            [characterId](const bahamut::world::LinkshellMemberRecord& member)
            {
                return member.characterId == characterId;
            });
        return MakeUpdate(query, 1);
    }

    if (query == kChangeLinkshellCrestSql)
    {
        const std::uint16_t crestIcon   = ParamAs<std::uint16_t>(params[0]);
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[1]);
        crestRequests.push_back({ linkshellId, crestIcon });
        if (crestError)
        {
            return Fail(query);
        }

        auto found = recordsById.find(linkshellId);
        if (found != recordsById.end())
        {
            recordsByName[found->second.name].crestIcon = crestIcon;
            found->second.crestIcon                     = crestIcon;
        }
        return MakeUpdate(query, 1);
    }

    if (query == kChangeLinkshellRankSql)
    {
        const std::uint8_t  rank        = ParamAs<std::uint8_t>(params[0]);
        const std::uint32_t characterId = ParamAs<std::uint32_t>(params[1]);
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[2]);
        rankRequests.push_back({ characterId, rank, linkshellId });
        if (rankError)
        {
            return Fail(query);
        }

        for (bahamut::world::LinkshellMemberRecord& member : membersByLinkshellId[linkshellId])
        {
            if (member.characterId == characterId)
            {
                member.rank = rank;
            }
        }
        return MakeUpdate(query, 1);
    }

    if (query == kSetActiveLinkshellSql)
    {
        const std::string   name        = ParamAs<std::string>(params[0]);
        const std::uint32_t characterId = ParamAs<std::uint32_t>(params[1]);
        activeRequests.push_back({ characterId, name });
        if (activeError)
        {
            return Fail(query);
        }

        return MakeUpdate(query, 1);
    }

    if (query == kClearActiveLinkshellIfMatchingSql)
    {
        return MakeUpdate(query, 1);
    }

    if (query == kClearDisbandedActiveLinkshellSql)
    {
        return MakeUpdate(query, 0);
    }

    if (query == kRemoveAllLinkshellMembersSql)
    {
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[0]);
        const std::size_t   removed     = membersByLinkshellId[linkshellId].size();
        membersByLinkshellId.erase(linkshellId);
        return MakeUpdate(query, removed);
    }

    if (query == kDeleteLinkshellSql)
    {
        const std::uint64_t linkshellId = ParamAs<std::uint64_t>(params[0]);
        deleteRequests.push_back(linkshellId);
        if (deleteError)
        {
            return Fail(query);
        }

        auto found = recordsById.find(linkshellId);
        if (found == recordsById.end())
        {
            return MakeUpdate(query, 0);
        }
        recordsByName.erase(found->second.name);
        recordsById.erase(found);
        return MakeUpdate(query, 1);
    }

    if (extra_.HasRegisteredResponse(query))
    {
        return extra_.Execute(query, params);
    }

    throw std::runtime_error("FakeLinkshellDatabase::Execute: unregistered query '" + query + "'");
}

std::string FakeLinkshellDatabase::GetVersion()
{
    return "FakeLinkshellDatabase 1.0";
}

std::string FakeLinkshellDatabase::GetDriverVersion()
{
    return "FakeLinkshellDatabase Driver 1.0";
}

void FakeLinkshellDatabase::onSelect(std::string query, std::vector<std::string> columnNames, std::vector<bahamut::db::testing::Row> rows)
{
    extra_.onSelect(std::move(query), std::move(columnNames), std::move(rows));
}

void FakeLinkshellDatabase::onUpdate(std::string query, std::size_t rowsAffected)
{
    extra_.onUpdate(std::move(query), rowsAffected);
}

void FakeLinkshellDatabase::onFailure(std::string query, unsigned int errnum)
{
    extra_.onFailure(std::move(query), errnum);
}

void AddLinkshell(
    FakeLinkshellDatabase&                             database,
    bahamut::world::LinkshellRecord                    record,
    std::vector<bahamut::world::LinkshellMemberRecord> members)
{
    database.recordsByName[record.name]      = record;
    database.recordsById[record.id]          = record;
    database.membersByLinkshellId[record.id] = std::move(members);
}

} // namespace bahamut::tests::harness
