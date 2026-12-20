#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "common/db/fake_database.h"
#include "harness/require.h"
#include "linkshell/linkshell_manager.h"

namespace
{

using bahamut::db::BoundValue;
using bahamut::db::testing::Cell;
using bahamut::db::testing::ParamAs;
using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

void EnqueueTransactionControl(ScopedFakeDatabase& fake)
{
    fake.db.enqueueUpdate(0);
}

const std::vector<std::string> kLinkshellColumns  = { "id", "name", "crest_icon", "master" };
const std::vector<std::string> kMembershipColumns = { "character_id", "linkshell_id", "rank" };

Row MakeLinkshellRow(
    std::uint64_t id,
    std::string   name,
    std::uint32_t crestIcon,
    std::uint32_t master)
{
    return Row{
        static_cast<std::int64_t>(id),
        std::move(name),
        static_cast<std::int64_t>(crestIcon),
        static_cast<std::int64_t>(master)
    };
}

Row MakeMembershipRow(
    std::uint32_t characterId,
    std::uint64_t linkshellId,
    std::uint32_t rank)
{
    return Row{
        static_cast<std::int64_t>(characterId),
        static_cast<std::int64_t>(linkshellId),
        static_cast<std::int64_t>(rank)
    };
}

TEST_CASE("Linkshell query load by name binds the table and maps the row", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kLinkshellColumns, { MakeLinkshellRow(0x200, "Bahamut Shell", 0x1234, 0xAA01) });

    bahamut::world::LinkshellLoadResult result = bahamut::world::LoadLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(result.Succeeded(), "linkshell name lookup should succeed");
    BAHAMUT_REQUIRE(result.linkshell.has_value(), "linkshell name lookup should return row");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "linkshell name lookup should run one query");

    const auto&                            params    = fake.db.calls[0].params;
    const bahamut::world::LinkshellRecord& linkshell = *result.linkshell;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::world::kLoadLinkshellByNameSql, "linkshell name lookup should use the linkshells query");
    BAHAMUT_REQUIRE(params.size() == 1, "linkshell name lookup should bind one parameter");
    BAHAMUT_REQUIRE(ParamAs<std::string>(params[0]) == "Bahamut Shell", "linkshell name lookup should bind name");
    BAHAMUT_REQUIRE(linkshell.id == 0x200, "linkshell name lookup should map id");
    BAHAMUT_REQUIRE(linkshell.name == "Bahamut Shell", "linkshell name lookup should map name");
    BAHAMUT_REQUIRE(linkshell.crestIcon == 0x1234, "linkshell name lookup should map crest");
    BAHAMUT_REQUIRE(linkshell.master == 0xAA01, "linkshell name lookup should map master");
}

TEST_CASE("Linkshell query load by id binds the table and maps the row", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kLinkshellColumns, { MakeLinkshellRow(0x200, "Bahamut Shell", 0x1001, 0xAA02) });

    bahamut::world::LinkshellLoadResult result = bahamut::world::LoadLinkshellById(0x200);

    BAHAMUT_REQUIRE(result.Succeeded(), "linkshell id lookup should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "linkshell id lookup should run one query");

    const auto& params = fake.db.calls[0].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::world::kLoadLinkshellByIdSql, "linkshell id lookup should use the linkshells query");
    BAHAMUT_REQUIRE(params.size() == 1, "linkshell id lookup should bind one parameter");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(params[0]) == 0x200, "linkshell id lookup should bind linkshell id");
    BAHAMUT_REQUIRE(result.linkshell->name == "Bahamut Shell", "linkshell id lookup should map linkshell name");
}

TEST_CASE("Linkshell query maps player membership rows", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(
        kMembershipColumns,
        { MakeMembershipRow(0x101, 0x200, bahamut::social::kLinkshellRankMaster),
          MakeMembershipRow(0x101, 0x201, bahamut::social::kLinkshellRankMember) });

    bahamut::world::LinkshellMembershipResult result =
        bahamut::world::LoadPlayerLinkshellMemberships(0x101);

    BAHAMUT_REQUIRE(result.Succeeded(), "player linkshell membership lookup should succeed");
    BAHAMUT_REQUIRE(result.memberships.size() == 2, "player linkshell membership should map rows");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "player linkshell membership should run one query");

    const auto& params = fake.db.calls[0].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::world::kLoadPlayerLinkshellMembershipsSql, "player linkshell membership should use the chara_linkshells query");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(params[0]) == 0x101, "player linkshell membership should bind character id");
    BAHAMUT_REQUIRE(result.memberships[0].linkshellId == 0x200, "player linkshell membership should map first linkshell");
    BAHAMUT_REQUIRE(result.memberships[0].rank == bahamut::social::kLinkshellRankMaster, "player linkshell membership should map master rank");
    BAHAMUT_REQUIRE(result.memberships[1].rank == bahamut::social::kLinkshellRankMember, "player linkshell membership should map member rank");
}

TEST_CASE("Linkshell query maps member rows", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kMembershipColumns, { MakeMembershipRow(0x101, 0x200, bahamut::social::kLinkshellRankLeader) });

    bahamut::world::LinkshellMembershipResult result =
        bahamut::world::LoadLinkshellMembers(0x200);

    BAHAMUT_REQUIRE(result.Succeeded(), "linkshell member lookup should succeed");
    BAHAMUT_REQUIRE(result.memberships.size() == 1, "linkshell member lookup should map row");

    const auto& params = fake.db.calls[0].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::world::kLoadLinkshellMembersSql, "linkshell member lookup should use the member query");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(params[0]) == 0x200, "linkshell member lookup should bind linkshell id");
    BAHAMUT_REQUIRE(result.memberships[0].characterId == 0x101, "linkshell member lookup should map character id");
}

TEST_CASE("Linkshell query maps a missing linkshell to NotFound", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect(kLinkshellColumns, {});

    bahamut::world::LinkshellLoadResult result = bahamut::world::LoadLinkshellByName("Missing Shell");

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing linkshell should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::LinkshellRepositoryError::NotFound, "missing linkshell should report not found");
    BAHAMUT_REQUIRE(result.dbStatus.Succeeded(), "missing linkshell should preserve db success");
    BAHAMUT_REQUIRE(!result.linkshell.has_value(), "missing linkshell should not return row");
}

TEST_CASE("Linkshell query maps an invalid linkshell row to InvalidRow", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    Row                invalidRow = MakeLinkshellRow(0x200, "Bahamut Shell", 0x1234, 0xAA01);
    invalidRow[3]                 = Cell{}; // null master: a required column missing from the row
    fake.db.enqueueSelect(kLinkshellColumns, { invalidRow });

    bahamut::world::LinkshellLoadResult result = bahamut::world::LoadLinkshellByName("Bahamut Shell");

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid linkshell row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::LinkshellRepositoryError::InvalidRow, "invalid linkshell row should report invalid row");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "invalid linkshell row should use query failed db status");
}

TEST_CASE("Linkshell query maps an invalid membership row to InvalidRow", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    Row                invalidRow = MakeMembershipRow(0x101, 0x200, bahamut::social::kLinkshellRankMaster);
    invalidRow[2]                 = Cell{}; // null rank: a required column missing from the row
    fake.db.enqueueSelect(kMembershipColumns, { invalidRow });

    bahamut::world::LinkshellMembershipResult result =
        bahamut::world::LoadPlayerLinkshellMemberships(0x101);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid membership row should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::LinkshellRepositoryError::InvalidRow, "invalid membership row should report invalid row");
}

TEST_CASE("Linkshell query maps a query failure to QueryFailed", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::world::LinkshellLoadResult result = bahamut::world::LoadLinkshellById(0x200);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed linkshell query should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed linkshell query should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed linkshell query should preserve db status");
}

TEST_CASE("Linkshell exists uses the name lookup", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } });

    bahamut::world::LinkshellExistsResult result =
        bahamut::world::LinkshellExists("Bahamut Shell");

    BAHAMUT_REQUIRE(result.Succeeded(), "linkshell exists lookup should succeed");
    BAHAMUT_REQUIRE(result.exists, "linkshell exists lookup should detect row");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 1, "linkshell exists should run one query");

    const auto& params = fake.db.calls[0].params;

    BAHAMUT_REQUIRE(fake.db.calls[0].query == bahamut::world::kLinkshellExistsSql, "linkshell exists should use the linkshells table");
    BAHAMUT_REQUIRE(ParamAs<std::string>(params[0]) == "Bahamut Shell", "linkshell exists should bind name");
}

TEST_CASE("Linkshell exists reports a missing linkshell and a failure", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase missingFake;
    missingFake.db.enqueueSelect({ "id" }, {});

    bahamut::world::LinkshellExistsResult missing =
        bahamut::world::LinkshellExists("Missing Shell");

    ScopedFakeDatabase failedFake;
    failedFake.db.enqueueFailure(0);

    bahamut::world::LinkshellExistsResult failed =
        bahamut::world::LinkshellExists("Bahamut Shell");

    BAHAMUT_REQUIRE(missing.Succeeded(), "missing linkshell exists should still succeed");
    BAHAMUT_REQUIRE(!missing.exists, "missing linkshell exists should return false");
    BAHAMUT_REQUIRE(!failed.Succeeded(), "failed linkshell exists should not succeed");
    BAHAMUT_REQUIRE(failed.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed linkshell exists should report query failed");
}

TEST_CASE("Linkshell create inserts the founder and commits the transaction", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);                                              // START TRANSACTION
    fake.db.enqueueUpdate(1);                                                     // insert linkshell
    fake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } }); // last insert id
    fake.db.enqueueUpdate(1);                                                     // insert founder member
    EnqueueTransactionControl(fake);                                              // COMMIT

    bahamut::world::LinkshellCreateResult result =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    BAHAMUT_REQUIRE(result.Succeeded(), "create linkshell should succeed");
    BAHAMUT_REQUIRE(result.linkshellId == 0x200, "create linkshell should return last insert id");
    BAHAMUT_REQUIRE(result.rowsAffected == 2, "create linkshell should accumulate inserted row counts");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "create linkshell should begin, insert shell, read last id, insert founder, commit");
    BAHAMUT_REQUIRE(fake.db.calls.front().query == "START TRANSACTION", "create linkshell should begin before inserts");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "create linkshell should commit after founder member");

    const auto& insert  = fake.db.calls[1];
    const auto& founder = fake.db.calls[3];

    BAHAMUT_REQUIRE(insert.query == bahamut::world::kCreateLinkshellSql, "create linkshell should use the linkshells insert");
    BAHAMUT_REQUIRE(insert.params.size() == 4, "create linkshell should bind four values");
    BAHAMUT_REQUIRE(ParamAs<std::string>(insert.params[0]) == "Bahamut Shell", "create linkshell should bind name");
    BAHAMUT_REQUIRE(ParamAs<std::uint16_t>(insert.params[1]) == 0x1234, "create linkshell should bind crest");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(insert.params[2]) == 0xAA01, "create linkshell should bind master");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(insert.params[3]) == bahamut::social::kLinkshellRankMaster, "create linkshell should bind master rank");
    BAHAMUT_REQUIRE(fake.db.calls[2].query == bahamut::world::kLinkshellSelectLastInsertIdSql, "create linkshell should reuse last insert id query");
    BAHAMUT_REQUIRE(founder.query == bahamut::world::kAddLinkshellMemberSql, "create linkshell should insert founder membership inside the transaction");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(founder.params[0]) == 0xAA01, "create linkshell should bind founder character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(founder.params[1]) == 0x200, "create linkshell should bind created linkshell id");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(founder.params[2]) == bahamut::social::kLinkshellRankMaster, "create linkshell should bind founder master rank");
}

TEST_CASE("Linkshell create rejects an invalid last id and rolls back on failures", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase invalidFake;
    EnqueueTransactionControl(invalidFake);
    invalidFake.db.enqueueUpdate(1);
    invalidFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0) } });
    EnqueueTransactionControl(invalidFake); // ROLLBACK

    bahamut::world::LinkshellCreateResult invalid =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    ScopedFakeDatabase insertFailedFake;
    EnqueueTransactionControl(insertFailedFake);
    insertFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(insertFailedFake); // ROLLBACK

    bahamut::world::LinkshellCreateResult insertFailed =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    ScopedFakeDatabase readFailedFake;
    EnqueueTransactionControl(readFailedFake);
    readFailedFake.db.enqueueUpdate(1);
    readFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(readFailedFake); // ROLLBACK

    bahamut::world::LinkshellCreateResult readFailed =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    ScopedFakeDatabase memberFailedFake;
    EnqueueTransactionControl(memberFailedFake);
    memberFailedFake.db.enqueueUpdate(1);
    memberFailedFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } });
    memberFailedFake.db.enqueueFailure(0);
    EnqueueTransactionControl(memberFailedFake); // ROLLBACK

    bahamut::world::LinkshellCreateResult memberFailed =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    BAHAMUT_REQUIRE(!invalid.Succeeded(), "invalid create last id should not succeed");
    BAHAMUT_REQUIRE(invalid.error == bahamut::world::LinkshellRepositoryError::InvalidRow, "invalid create last id should report invalid row");
    BAHAMUT_REQUIRE(invalidFake.db.calls.back().query == "ROLLBACK", "invalid create last id should roll back");
    BAHAMUT_REQUIRE(!insertFailed.Succeeded(), "failed create insert should not succeed");
    BAHAMUT_REQUIRE(insertFailed.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed create insert should report query failed");
    BAHAMUT_REQUIRE(insertFailedFake.db.calls.size() == 3, "failed create insert should not read last insert id");
    BAHAMUT_REQUIRE(insertFailedFake.db.calls.back().query == "ROLLBACK", "failed create insert should roll back");
    BAHAMUT_REQUIRE(!readFailed.Succeeded(), "failed create last-id read should not succeed");
    BAHAMUT_REQUIRE(readFailed.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed create last-id read should report query failed");
    BAHAMUT_REQUIRE(readFailedFake.db.calls.back().query == "ROLLBACK", "failed create last-id read should roll back");
    BAHAMUT_REQUIRE(!memberFailed.Succeeded(), "failed create founder insert should not succeed");
    BAHAMUT_REQUIRE(memberFailed.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed create founder insert should report query failed");
    BAHAMUT_REQUIRE(memberFailedFake.db.calls.back().query == "ROLLBACK", "failed create founder insert should roll back");
}

TEST_CASE("Linkshell create reports transaction failures", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase beginFailedFake;
    beginFailedFake.db.enqueueFailure(0); // START TRANSACTION fails

    bahamut::world::LinkshellCreateResult beginFailed =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    ScopedFakeDatabase commitFailedFake;
    EnqueueTransactionControl(commitFailedFake);
    commitFailedFake.db.enqueueUpdate(1);
    commitFailedFake.db.enqueueSelect({ "id" }, { Row{ static_cast<std::int64_t>(0x200) } });
    commitFailedFake.db.enqueueUpdate(1);
    commitFailedFake.db.enqueueFailure(0);       // COMMIT fails
    EnqueueTransactionControl(commitFailedFake); // ROLLBACK after the failed commit

    bahamut::world::LinkshellCreateResult commitFailed =
        bahamut::world::CreateLinkshell("Bahamut Shell", 0x1234, 0xAA01);

    BAHAMUT_REQUIRE(!beginFailed.Succeeded(), "create linkshell begin failure should not succeed");
    BAHAMUT_REQUIRE(beginFailed.error == bahamut::world::LinkshellRepositoryError::TransactionFailed, "create linkshell begin failure should report transaction failed");
    BAHAMUT_REQUIRE(beginFailedFake.db.calls.size() == 1, "create linkshell begin failure should not execute inserts");
    BAHAMUT_REQUIRE(!commitFailed.Succeeded(), "create linkshell commit failure should not succeed");
    BAHAMUT_REQUIRE(commitFailed.error == bahamut::world::LinkshellRepositoryError::TransactionFailed, "create linkshell commit failure should report transaction failed");
    BAHAMUT_REQUIRE(commitFailedFake.db.calls.back().query == "ROLLBACK", "create linkshell commit failure should attempt rollback");
}

TEST_CASE("Linkshell member and active mutations use their tables", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);
    fake.db.enqueueUpdate(1);

    bahamut::world::LinkshellMutationResult add =
        bahamut::world::AddLinkshellMember(0x200, 0x101, bahamut::social::kLinkshellRankMember);
    bahamut::world::LinkshellMutationResult crest =
        bahamut::world::ChangeLinkshellCrest(0x200, 0x1234);
    bahamut::world::LinkshellMutationResult rank =
        bahamut::world::ChangeLinkshellRank(0x200, 0x101, bahamut::social::kLinkshellRankLeader);
    bahamut::world::LinkshellMutationResult active =
        bahamut::world::SetActiveLinkshell(0x101, "Bahamut Shell");

    BAHAMUT_REQUIRE(add.Succeeded(), "add linkshell member should succeed");
    BAHAMUT_REQUIRE(crest.Succeeded(), "change linkshell crest should succeed");
    BAHAMUT_REQUIRE(rank.Succeeded(), "change linkshell rank should succeed");
    BAHAMUT_REQUIRE(active.Succeeded(), "set active linkshell should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "linkshell mutations should execute four queries");

    const auto& addQuery    = fake.db.calls[0];
    const auto& crestQuery  = fake.db.calls[1];
    const auto& rankQuery   = fake.db.calls[2];
    const auto& activeQuery = fake.db.calls[3];

    BAHAMUT_REQUIRE(addQuery.query == bahamut::world::kAddLinkshellMemberSql, "add linkshell member should use chara_linkshells insert");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(addQuery.params[0]) == 0x101, "add linkshell member should bind character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(addQuery.params[1]) == 0x200, "add linkshell member should bind linkshell id");
    BAHAMUT_REQUIRE(crestQuery.query == bahamut::world::kChangeLinkshellCrestSql, "change linkshell crest should use linkshells update");
    BAHAMUT_REQUIRE(rankQuery.query == bahamut::world::kChangeLinkshellRankSql, "change linkshell rank should scope the update by linkshell id");
    BAHAMUT_REQUIRE(rankQuery.params.size() == 3, "change linkshell rank should bind rank, character, and linkshell");
    BAHAMUT_REQUIRE(ParamAs<std::uint8_t>(rankQuery.params[0]) == bahamut::social::kLinkshellRankLeader, "change linkshell rank should bind the new rank first");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(rankQuery.params[1]) == 0x101, "change linkshell rank should bind the target character id");
    BAHAMUT_REQUIRE(ParamAs<std::uint64_t>(rankQuery.params[2]) == 0x200, "change linkshell rank should bind the resolved linkshell id");
    BAHAMUT_REQUIRE(activeQuery.query == bahamut::world::kSetActiveLinkshellSql, "set active linkshell should use chara currentActiveLinkshell update");
    BAHAMUT_REQUIRE(ParamAs<std::string>(activeQuery.params[0]) == "Bahamut Shell", "set active linkshell should bind active name");
    BAHAMUT_REQUIRE(ParamAs<std::uint32_t>(activeQuery.params[1]) == 0x101, "set active linkshell should bind character id");
}

TEST_CASE("Linkshell mutation failure maps to QueryFailed", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueFailure(0);

    bahamut::world::LinkshellMutationResult result =
        bahamut::world::AddLinkshellMember(0x200, 0x101, bahamut::social::kLinkshellRankMember);

    BAHAMUT_REQUIRE(!result.Succeeded(), "failed linkshell mutation should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::world::LinkshellRepositoryError::QueryFailed, "failed linkshell mutation should report query failed");
    BAHAMUT_REQUIRE(result.dbStatus.error == bahamut::db::DbError::QueryFailed, "failed linkshell mutation should preserve db status");
}

TEST_CASE("Idempotent linkshell updates accept unchanged rows", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(0);

    const bahamut::world::LinkshellMutationResult crest =
        bahamut::world::ChangeLinkshellCrest(0x200, 0x1234);
    const bahamut::world::LinkshellMutationResult rank =
        bahamut::world::ChangeLinkshellRank(
            0x200, 0x101, bahamut::social::kLinkshellRankMember);
    const bahamut::world::LinkshellMutationResult active =
        bahamut::world::SetActiveLinkshell(0x101, "Bahamut Shell");

    BAHAMUT_REQUIRE(crest.Succeeded(), "repeated crest update should be idempotent");
    BAHAMUT_REQUIRE(rank.Succeeded(), "repeated rank update should be idempotent");
    BAHAMUT_REQUIRE(active.Succeeded(), "repeated active-shell update should be idempotent");
}

TEST_CASE("Linkshell member removal clears a matching active choice atomically", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1); // membership delete
    fake.db.enqueueUpdate(1); // matching active choice clear
    EnqueueTransactionControl(fake);

    bahamut::world::LinkshellMutationResult result =
        bahamut::world::RemoveLinkshellMemberAndClearActive(
            0x200, 0x101, "Bahamut Shell");
    BAHAMUT_REQUIRE(result.Succeeded(), "member removal and active clear should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "member removal and active clear should share one transaction");

    const auto& removed = fake.db.calls[1];
    const auto& cleared = fake.db.calls[2];
    BAHAMUT_REQUIRE(removed.query == bahamut::world::kRemoveLinkshellMemberSql, "member removal should delete saved membership");
    BAHAMUT_REQUIRE(cleared.query == bahamut::world::kClearActiveLinkshellIfMatchingSql, "member removal should clear matching active shell");
    BAHAMUT_REQUIRE((ParamAs<std::uint32_t>(cleared.params[0]) == 0x101 && ParamAs<std::string>(cleared.params[1]) == "Bahamut Shell"), "active clear should be scoped to the removed member and shell");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "member removal and active clear should commit together");
}

TEST_CASE("Linkshell delete clears active members and the row atomically", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(1); // matching active choices clear
    fake.db.enqueueUpdate(2); // memberships delete
    fake.db.enqueueUpdate(1); // linkshell row delete
    EnqueueTransactionControl(fake);

    bahamut::world::LinkshellMutationResult result =
        bahamut::world::DeleteLinkshell(0x200);
    BAHAMUT_REQUIRE(result.Succeeded(), "delete linkshell should succeed");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "delete linkshell should run in one transaction");

    const auto& cleared = fake.db.calls[1];
    const auto& members = fake.db.calls[2];
    const auto& deleted = fake.db.calls[3];
    BAHAMUT_REQUIRE((cleared.query == bahamut::world::kClearDisbandedActiveLinkshellSql && ParamAs<std::uint64_t>(cleared.params[0]) == 0x200 && ParamAs<std::uint64_t>(cleared.params[1]) == 0x200), "delete linkshell should first clear members' matching active choice");
    BAHAMUT_REQUIRE((members.query == bahamut::world::kRemoveAllLinkshellMembersSql && ParamAs<std::uint64_t>(members.params[0]) == 0x200), "delete linkshell should remove every membership");
    BAHAMUT_REQUIRE((deleted.query == bahamut::world::kDeleteLinkshellSql && ParamAs<std::uint64_t>(deleted.params[0]) == 0x200), "delete linkshell should remove the linkshell row");
    BAHAMUT_REQUIRE(fake.db.calls.back().query == "COMMIT", "delete linkshell should commit once");
    BAHAMUT_REQUIRE(result.rowsAffected == 4, "delete linkshell should report every changed row");
}

TEST_CASE("Linkshell delete of a missing linkshell rolls back", "[world][world-linkshell-query]")
{
    ScopedFakeDatabase fake;
    EnqueueTransactionControl(fake);
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(0);
    fake.db.enqueueUpdate(0);        // no linkshell row
    EnqueueTransactionControl(fake); // ROLLBACK

    bahamut::world::LinkshellMutationResult result =
        bahamut::world::DeleteLinkshell(0x200);

    BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::world::LinkshellRepositoryError::NotFound), "delete of a missing linkshell should report not found");
    BAHAMUT_REQUIRE((!fake.db.calls.empty() && fake.db.calls.back().query == "ROLLBACK"), "delete of a missing linkshell should roll back");
}

} // namespace
