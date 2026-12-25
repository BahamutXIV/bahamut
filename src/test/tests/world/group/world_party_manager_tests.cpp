#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "group/party_manager.h"
#include "harness/require.h"

namespace bahamut::world
{

struct WorldPartyManagerTestAccess
{
    static WorldPartyResult AcceptDecision(WorldPartyManager& manager, const WorldRecruitmentCandidate& candidate, RecruitmentTime now)
    {
        return manager.AcceptRecruitmentDecision(candidate, now);
    }

    static void Cancel(WorldPartyManager& manager, const WorldRecruitmentCandidate& candidate, bool posterRestricted = false, bool applicantRestricted = false)
    {
        manager.CancelRecruitmentDecision(candidate, posterRestricted, applicantRestricted);
    }

    // Pure owner fixtures accept through the private interface; registry fixtures use IPC.
    static WorldRecruitmentAcceptance Accept(WorldPartyManager& manager, std::uint32_t actorId, const protocol::map::RecruitingAcceptedPacket& request, RecruitmentTime now, bool restricted = false)
    {
        auto                       prepared = manager.PrepareRecruitmentAcceptance(actorId, request, now);
        WorldRecruitmentAcceptance result;
        result.expiredInviteRelations = std::move(prepared.expiredInviteRelations);
        if (restricted)
        {
            manager.recruitmentJoins_.erase(actorId);
        }
        if (prepared.candidate)
        {
            if (restricted)
            {
                Cancel(manager, *prepared.candidate, false, true);
            }
            else
            {
                result.accepted = AcceptDecision(manager, *prepared.candidate, now).Succeeded();
            }
        }
        return result;
    }

    static WorldPartyResult Join(WorldPartyManager& manager, std::uint32_t actorId, std::string_view name, RecruitmentTime now, bool restricted = false)
    {
        auto prepared = manager.PrepareRecruitmentJoin(actorId, name, now);
        if (prepared.candidate)
        {
            if (!restricted)
            {
                return AcceptDecision(manager, *prepared.candidate, now);
            }
            Cancel(manager, *prepared.candidate, false, true);
        }
        return { WorldPartyOperation::PartyInviteAccepted, WorldPartyError::InvalidOperation, actorId, 0, {} };
    }

    static void AdmitMember(WorldPartyManager& manager, std::uint32_t leaderActorId, std::uint32_t memberActorId)
    {
        const auto* oldParty = manager.FindPartyForMember(memberActorId);
        REQUIRE(oldParty != nullptr);
        REQUIRE(oldParty->memberActorIds.size() == 1);
        manager.DeleteParty(oldParty->groupId);
        auto* party = manager.FindPartyForMember(leaderActorId);
        REQUIRE(party != nullptr);
        party->memberActorIds.push_back(memberActorId);
        manager.playerPartyLookup_[memberActorId] = party->groupId;
    }
};

} // namespace bahamut::world

namespace
{

bahamut::protocol::map::StartRecruitingRequestPacket RecruitmentRequest(std::uint8_t slots = 7)
{
    bahamut::protocol::map::StartRecruitingRequestPacket request;
    request.purposeId       = 16;
    request.locationId      = 100;
    request.subTaskId       = 200;
    request.comment         = "Seeking HEALERS";
    request.requirements[0] = { 0, 0, 10, 50, slots, 0 };
    return request;
}

std::uint64_t RecruitmentKey(const bahamut::protocol::map::RecruitmentSearchRow& row)
{
    return static_cast<std::uint64_t>(row.key[0]) | (static_cast<std::uint64_t>(row.key[1]) << 32);
}

} // namespace

TEST_CASE("Recruitment rows show the posted place, not the listed name", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    const RecruitmentTime now{};
    auto                  request = RecruitmentRequest(1);
    request.purposeId             = 20;
    request.locationId            = 0;
    request.subTaskId             = 3107616;
    REQUIRE(manager.StartRecruitment(1, request, now));
    const auto results = manager.SearchRecruitment({}, now);
    REQUIRE(results.rows.size() == 1);
    CHECK(results.rows[0].locationId == 0);
    const auto details = manager.RecruitmentDetails(RecruitmentKey(results.rows[0]), now);
    REQUIRE(details);
    CHECK(details->locationId == 0);
    CHECK(details->subTaskId == 3107616);
}

TEST_CASE("Recruitment search filters listings and returns their details", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    const RecruitmentTime now{};
    auto                  request = RecruitmentRequest(3);
    request.requirements[0].num   = 1;
    request.requirements[1]       = { 22, 17, 20, 30, 2, 0 };
    REQUIRE(manager.StartRecruitment(1, request, now));
    bahamut::protocol::map::RecruitmentSearchRequestPacket search;
    search.purposeId   = 16;
    search.locationId  = 200;
    search.discipleId  = 22;
    search.classjobId  = 17;
    search.level       = 25;
    search.classMode   = 2;
    search.text        = "healers";
    const auto results = manager.SearchRecruitment(search, now);
    REQUIRE(results.rows.size() == 1);
    CHECK(results.totalCount == 1);
    CHECK(results.rows[0].classjobId == 17);
    CHECK(results.rows[0].discipleId == 22);
    CHECK(results.rows[0].demand == 4);
    CHECK(results.rows[0].current == 1);
    CHECK(results.rows[0].locationId == 100);
    const auto details = manager.RecruitmentDetails(RecruitmentKey(results.rows[0]), now + std::chrono::seconds(5));
    REQUIRE(details);
    CHECK(details->comment == request.comment);
    CHECK(details->remainingSeconds == 3595);
    CHECK(details->recruiterName == "Recruiter One");
    search.purposeId = 17;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.purposeId  = 16;
    search.locationId = 201;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.locationId = 100;
    search.text       = "RECRUITER";
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
    search.text = "missing";
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.text.clear();
    request.requirements[0].num = 0;
    REQUIRE(manager.StartRecruitment(1, request, now));
    search.discipleId = 21;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.discipleId = 22;
    search.classjobId = 18;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.classjobId = 17;
    search.level      = 31;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.level = 19;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.level = 200;
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
    search.level      = 0;
    search.classjobId = 0;
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
}

TEST_CASE("Recruitment category search ignores the class word", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    const RecruitmentTime now{};
    auto                  request = RecruitmentRequest(1);
    // A solo player's listing: own class and level + 100, up to 200.
    request.requirements[0] = { 29, 30, 120, 200, 1, 0 };
    request.purposeId       = 16;
    CHECK_FALSE(manager.StartRecruitment(1, request, now));
    request.purposeId = 99;
    REQUIRE(manager.StartRecruitment(1, request, now));

    bahamut::protocol::map::RecruitmentSearchRequestPacket search;
    search.purposeId  = 99;
    search.level      = 200;
    search.classMode  = 1;
    search.discipleId = 29;
    search.classjobId = 29;
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
    search.discipleId = 39;
    search.classjobId = 39;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.discipleId = 11;
    search.classjobId = 11;
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
    search.classMode  = 2;
    search.discipleId = 29;
    search.classjobId = 29;
    CHECK(manager.SearchRecruitment(search, now).rows.empty());
    search.classjobId = 30;
    CHECK(manager.SearchRecruitment(search, now).rows.size() == 1);
}

TEST_CASE("Recruitment expiry reports party state resets", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.RegisterSession(2);
    REQUIRE(manager.InviteByActorId(1, 2).Succeeded());
    REQUIRE(manager.HandleInviteResult(2, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
    REQUIRE(manager.RecruitmentState(2, now));
    CHECK(manager.TakeRecruitmentStateResets(now).empty());
    CHECK(manager.SearchRecruitment({}, now + kRecruitmentLifetime).rows.empty());
    CHECK(manager.TakeRecruitmentStateResets(now + kRecruitmentLifetime) == std::vector<std::uint32_t>{ 1, 2 });
    CHECK(manager.TakeRecruitmentStateResets(now + kRecruitmentLifetime).empty());
}

TEST_CASE("Recruitment start preserves a pending party invitation", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.RegisterSession(2);
    REQUIRE(manager.InviteByActorId(1, 2).Succeeded());
    const auto relation = manager.GetInviteRelation(1);
    REQUIRE(relation);
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
    REQUIRE(manager.RecruitmentState(1, now));
    CHECK(manager.GetInviteRelation(1)->groupId == relation->groupId);
    CHECK(manager.TakeRecruitmentStateResets(now).empty());
}

TEST_CASE("Recruitment search bounds results to thirty rows", "[world][recruitment][world-party-manager]")
{
    bahamut::world::WorldPartyManager     manager;
    const bahamut::world::RecruitmentTime now{};
    for (std::uint32_t actor = 1; actor <= 31; ++actor)
    {
        manager.SetSessionName(actor, "Recruiter " + std::to_string(actor));
        REQUIRE(manager.StartRecruitment(actor, RecruitmentRequest(), now));
    }
    const auto results = manager.SearchRecruitment({}, now);
    CHECK(results.totalCount == 31);
    REQUIRE(results.rows.size() == 30);
    CHECK(results.rows.front().recruiterName == "Recruiter 31");
    CHECK(results.rows.back().recruiterName == "Recruiter 2");
}

TEST_CASE("Recruitment joins consume one authorization", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.SetSessionName(2, "Applicant Two");
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(), now));
    const auto rows = manager.SearchRecruitment({}, now).rows;
    REQUIRE(rows.size() == 1);
    bahamut::protocol::map::RecruitingAcceptedPacket accept{ rows[0].key };
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    auto forged = accept;
    ++forged.key[4];
    CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 2, forged, now).accepted);
    CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 1, accept, now).accepted);
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, accept, now).accepted);
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, accept, now).accepted);
    REQUIRE(WorldPartyManagerTestAccess::Join(manager, 2, "recruiter one", now).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 2, accept, now).accepted);
    CHECK(manager.GetPartySnapshot(1)->memberActorIds == std::vector<std::uint32_t>{ 1, 2 });
    REQUIRE(manager.RecruitmentState(2, now));
    CHECK(manager.RecruitmentState(2, now)->key == rows[0].key);
}

TEST_CASE("Recruitment details count joined recruits per slot", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.SetSessionName(2, "Applicant Two");
    manager.SetSessionName(3, "Applicant Three");
    const RecruitmentTime now{};
    auto                  request = RecruitmentRequest(1);
    request.requirements[1]       = { 22, 17, 20, 30, 2, 0 };
    REQUIRE(manager.StartRecruitment(1, request, now));
    const auto rows = manager.SearchRecruitment({}, now).rows;
    REQUIRE(rows.size() == 1);
    const auto key     = RecruitmentKey(rows[0]);
    auto       details = manager.RecruitmentDetails(key, now);
    REQUIRE(details);
    // The leader is not a slot opening.
    CHECK(details->currentCounts == std::array<std::uint8_t, 4>{ 0, 0, 0, 0 });

    const bahamut::protocol::map::RecruitingAcceptedPacket accept{ rows[0].key };
    for (const std::uint32_t applicant : { 2U, 3U })
    {
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, applicant, accept, now).accepted);
        REQUIRE(WorldPartyManagerTestAccess::Join(manager, applicant, "Recruiter One", now).Succeeded());
    }
    details = manager.RecruitmentDetails(key, now);
    REQUIRE(details);
    CHECK(details->currentCounts == std::array<std::uint8_t, 4>{ 1, 1, 0, 0 });
}

TEST_CASE("Recruitment refuses stale and expired joins", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.SetSessionName(2, "Applicant Two");
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(), now));
    auto row = manager.SearchRecruitment({}, now).rows[0];
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Other Recruiter", now).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now + kRecruitmentJoinLifetime).Succeeded());
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(), now));
    CHECK_FALSE(manager.RecruitmentDetails(RecruitmentKey(row), now));
    CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    row = manager.SearchRecruitment({}, now).rows[0];
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now + kRecruitmentLifetime - std::chrono::seconds(5)).accepted);
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now + kRecruitmentLifetime).Succeeded());
    CHECK(manager.SearchRecruitment({}, now + kRecruitmentLifetime).rows.empty());
    CHECK_FALSE(manager.RecruitmentDetails(RecruitmentKey(row), now + kRecruitmentLifetime));
    CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now + kRecruitmentLifetime).accepted);
}

TEST_CASE("Recruitment clears on party lifecycle changes", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    for (int operation = 0; operation < 4; ++operation)
    {
        WorldPartyManager manager;
        manager.SetSessionName(1, "Recruiter One");
        manager.SetSessionName(2, "Member Two");
        manager.SetSessionName(3, "Applicant Three");
        REQUIRE(manager.InviteByActorId(1, 2).Succeeded());
        REQUIRE(manager.HandleInviteResult(2, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
        const RecruitmentTime now{};
        REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(6), now));
        const auto row = manager.SearchRecruitment({}, now).rows[0];
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 3, { row.key }, now).accepted);
        if (operation == 0)
        {
            REQUIRE(manager.Disband(1).Succeeded());
        }
        else if (operation == 1)
        {
            REQUIRE(manager.Leave(1).Succeeded());
        }
        else if (operation == 2)
        {
            REQUIRE(manager.PromoteByActorId(1, 2).Succeeded());
            REQUIRE(manager.PromoteByActorId(2, 1).Succeeded());
        }
        else
        {
            manager.UnregisterSession(1);
            manager.RegisterSession(1);
        }
        CHECK(manager.SearchRecruitment({}, now).rows.empty());
        CHECK_FALSE(manager.RecruitmentDetails(RecruitmentKey(row), now));
        CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 3, "Recruiter One", now).Succeeded());
    }
}

TEST_CASE("Recruitment double accept cannot overfill the last slot", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    for (const bool reverse : { false, true })
    {
        WorldPartyManager manager;
        for (std::uint32_t actor = 1; actor <= 9; ++actor)
        {
            manager.SetSessionName(actor, actor == 1 ? "Recruiter One" : "Applicant " + std::to_string(actor));
        }
        for (std::uint32_t actor = 2; actor <= 7; ++actor)
        {
            REQUIRE(manager.InviteByActorId(1, actor).Succeeded());
            REQUIRE(manager.HandleInviteResult(actor, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
        }
        // Retained offline members count toward the eight-member cap.
        manager.UnregisterSession(2);
        const RecruitmentTime now{};
        REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
        const auto row = manager.SearchRecruitment({}, now).rows[0];
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 8, { row.key }, now).accepted);
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 9, { row.key }, now).accepted);
        REQUIRE(WorldPartyManagerTestAccess::Join(manager, reverse ? 9 : 8, "Recruiter One", now).Succeeded());
        CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, reverse ? 8 : 9, "Recruiter One", now).Succeeded());
        CHECK(manager.GetPartySnapshot(1)->memberActorIds.size() == 8);
        CHECK(manager.SearchRecruitment({}, now).rows.empty());
        CHECK_FALSE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
        CHECK(manager.InviteByActorId(1, reverse ? 8 : 9).error == WorldPartyError::PartyFull);
    }
}

TEST_CASE("Recruitment rechecks target size and applicant identity", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    for (std::uint32_t actor = 1; actor <= 3; ++actor)
    {
        manager.SetSessionName(actor, actor == 1 ? "Recruiter One" : "Applicant " + std::to_string(actor));
    }
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
    auto row = manager.SearchRecruitment({}, now).rows[0];
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    manager.UnregisterSession(2);
    manager.RegisterSession(2);
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    REQUIRE(manager.InviteByActorId(3, 2).Succeeded());
    REQUIRE(manager.HandleInviteResult(2, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
    REQUIRE(manager.Leave(2).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 3, { row.key }, now).accepted);
    REQUIRE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 3, "Recruiter One", now).Succeeded());
    CHECK(manager.GetPartySnapshot(1)->memberActorIds.size() == 2);
}

TEST_CASE("Party invitations recheck the cap after a recruitment join", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    for (std::uint32_t actor = 1; actor <= 9; ++actor)
    {
        manager.SetSessionName(actor, actor == 1 ? "Recruiter One" : "Applicant " + std::to_string(actor));
    }
    for (std::uint32_t actor = 2; actor <= 7; ++actor)
    {
        REQUIRE(manager.InviteByActorId(1, actor).Succeeded());
        REQUIRE(manager.HandleInviteResult(actor, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
    }
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(1), now));
    const auto row = manager.SearchRecruitment({}, now).rows[0];
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 9, { row.key }, now).accepted);
    REQUIRE(manager.InviteByActorId(1, 8).Succeeded());
    REQUIRE(WorldPartyManagerTestAccess::Join(manager, 9, "Recruiter One", now).Succeeded());
    CHECK(manager.HandleInviteResult(8, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).error == WorldPartyError::PartyFull);
    CHECK(manager.GetPartySnapshot(1)->memberActorIds.size() == 8);
}

TEST_CASE("Recruitment content refusal consumes the join authorization", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    manager.SetSessionName(1, "Recruiter One");
    manager.SetSessionName(2, "Applicant Two");
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(), now));
    const auto row = manager.SearchRecruitment({}, now).rows[0];
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    SECTION("content begins before join")
    {
        CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now, true).Succeeded());
    }
    SECTION("content begins before another acceptance")
    {
        CHECK_FALSE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now, true).accepted);
    }
    CHECK_FALSE(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
    CHECK(manager.GetPartySnapshot(1)->memberActorIds == std::vector<std::uint32_t>{ 1 });
    CHECK(manager.GetPartySnapshot(2)->memberActorIds == std::vector<std::uint32_t>{ 2 });
    REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 2, { row.key }, now).accepted);
    CHECK(WorldPartyManagerTestAccess::Join(manager, 2, "Recruiter One", now).Succeeded());
}

namespace
{

TEST_CASE("Party manager unregistering a solo session retains its membership", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    const auto                        registered = manager.RegisterSession(0x100);
    BAHAMUT_REQUIRE((manager.HasSession(0x100) && registered.dirtyParties.size() == 1), "registered session should return its current party");
    const auto departed = manager.UnregisterSession(0x100);
    const auto retained = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE(!manager.HasSession(0x100), "unregister should end live registration");
    BAHAMUT_REQUIRE((retained.has_value() && retained->groupId == registered.dirtyParties[0].groupId && retained->leaderActorId == 0x100 && retained->memberActorIds == std::vector<std::uint32_t>{ 0x100 }), "solo membership and recorded leader should survive offline");
    BAHAMUT_REQUIRE((departed.dirtyParties.size() == 1 && departed.dirtyParties[0].groupId == retained->groupId), "final unregister should return the retained dirty party");
}

TEST_CASE("Party manager unregister retains the name without a live lookup", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    manager.SetSessionName(0x100, "Aldric");
    BAHAMUT_REQUIRE(manager.FindSessionByName("Aldric").value_or(0) == 0x100, "named live session should be resolvable");
    manager.UnregisterSession(0x100);
    BAHAMUT_REQUIRE((manager.GetSessionName(0x100).value_or("") == "Aldric" && !manager.FindSessionByName("Aldric").has_value() && !manager.HasSession(0x100)), "offline membership should retain its name without a live lookup");
    manager.RegisterSession(0x100);
    BAHAMUT_REQUIRE(manager.FindSessionByName("Aldric").value_or(0) == 0x100, "reattachment should restore the cached live name lookup");
}

TEST_CASE("Party manager unregistering the leader reassigns leadership and retains the party", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    manager.RegisterSession(0x100);
    manager.RegisterSession(0x200);
    const auto invited  = manager.InviteByActorId(0x100, 0x200);
    const auto accepted = manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    const auto formed   = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE((invited.Succeeded() && accepted.Succeeded() && formed.has_value() && formed->memberActorIds.size() == 2), "accepted invite should form a two-member party");
    manager.UnregisterSession(0x100);
    const auto afterLeader = manager.GetPartySnapshot(0x200);
    BAHAMUT_REQUIRE((!manager.HasSession(0x100) && afterLeader.has_value() && afterLeader->groupId == formed->groupId && afterLeader->leaderActorId == 0x200 && afterLeader->memberActorIds == formed->memberActorIds), "connected member should inherit leadership without dropping membership");
    manager.UnregisterSession(0x200);
    const auto allOffline = manager.GetPartySnapshot(0x200);
    BAHAMUT_REQUIRE((!manager.HasSession(0x200) && allOffline.has_value() && allOffline->groupId == formed->groupId && allOffline->leaderActorId == 0x200 && allOffline->memberActorIds == formed->memberActorIds), "all-offline party should retain its order, group and recorded leader");
}

TEST_CASE("Party manager unregistering an unknown session is a no-op", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    manager.RegisterSession(0x100);
    const auto before  = manager.GetPartySnapshot(0x100);
    const auto unknown = manager.UnregisterSession(0x999);
    const auto after   = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE((unknown.Succeeded() && unknown.dirtyParties.empty() && !manager.HasSession(0x999) && !manager.GetPartySnapshot(0x999).has_value()), "unknown unregister should change no state");
    BAHAMUT_REQUIRE((after.has_value() && before.has_value() && after->groupId == before->groupId && after->memberActorIds == before->memberActorIds && manager.HasSession(0x100)), "unknown unregister should preserve the registered party");
}

// Builds a party of leaderActorId plus each of memberActorIds, in order, via
// invite/accept and requires every step to succeed.
void FormParty(
    bahamut::world::WorldPartyManager&   manager,
    std::uint32_t                        leaderActorId,
    std::initializer_list<std::uint32_t> memberActorIds)
{
    manager.RegisterSession(leaderActorId);
    for (std::uint32_t memberActorId : memberActorIds)
    {
        manager.RegisterSession(memberActorId);
        bahamut::world::WorldPartyResult invited = manager.InviteByActorId(leaderActorId, memberActorId);
        BAHAMUT_REQUIRE(invited.Succeeded(), "party setup invite should succeed");

        bahamut::world::WorldPartyResult accepted =
            manager.HandleInviteResult(memberActorId, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
        BAHAMUT_REQUIRE(accepted.Succeeded(), "party setup invite acceptance should succeed");
    }
}

TEST_CASE("Party manager promote rejects a non-leader and accepts the leader", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });

    bahamut::world::WorldPartyResult                  rejected      = manager.PromoteByActorId(0x200, 0x300);
    std::optional<bahamut::world::WorldPartySnapshot> afterRejected = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE((!rejected.Succeeded() && rejected.error == bahamut::world::WorldPartyError::NotLeader), "non-leader promote should be rejected with NotLeader");
    BAHAMUT_REQUIRE((afterRejected.has_value() && afterRejected->leaderActorId == 0x100), "rejected promote should not change leadership");

    bahamut::world::WorldPartyResult                  accepted      = manager.PromoteByActorId(0x100, 0x300);
    std::optional<bahamut::world::WorldPartySnapshot> afterAccepted = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE(accepted.Succeeded(), "leader promote should succeed");
    BAHAMUT_REQUIRE((afterAccepted.has_value() && afterAccepted->leaderActorId == 0x300), "accepted promote should transfer leadership");
}

TEST_CASE("Party manager oust rejects a non-leader and accepts the leader", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });

    bahamut::world::WorldPartyResult                  rejected      = manager.OustByActorId(0x200, 0x300);
    std::optional<bahamut::world::WorldPartySnapshot> afterRejected = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE((!rejected.Succeeded() && rejected.error == bahamut::world::WorldPartyError::NotLeader), "non-leader oust should be rejected with NotLeader");
    BAHAMUT_REQUIRE((afterRejected.has_value() && afterRejected->memberActorIds.size() == 3), "rejected oust should not change membership");

    bahamut::world::WorldPartyResult                  accepted      = manager.OustByActorId(0x100, 0x300);
    std::optional<bahamut::world::WorldPartySnapshot> afterAccepted = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE(accepted.Succeeded(), "leader oust should succeed");
    BAHAMUT_REQUIRE((afterAccepted.has_value() && afterAccepted->memberActorIds.size() == 2), "accepted oust should remove the member");
}

TEST_CASE("Party manager disband rejects a non-leader and accepts the leader", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });

    bahamut::world::WorldPartyResult                  rejected      = manager.Disband(0x200);
    std::optional<bahamut::world::WorldPartySnapshot> afterRejected = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE((!rejected.Succeeded() && rejected.error == bahamut::world::WorldPartyError::NotLeader), "non-leader disband should be rejected with NotLeader");
    BAHAMUT_REQUIRE((afterRejected.has_value() && afterRejected->memberActorIds.size() == 3), "rejected disband should not change membership");

    bahamut::world::WorldPartyResult accepted = manager.Disband(0x100);
    BAHAMUT_REQUIRE(accepted.Succeeded(), "leader disband should succeed");
    BAHAMUT_REQUIRE((manager.GetPartySnapshot(0x100).has_value() && manager.GetPartySnapshot(0x100)->memberActorIds.size() == 1), "accepted disband should return the requester to a solo party");
}

TEST_CASE("Party manager invite rejects a non-leader and accepts the leader", "[world][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200 });

    manager.RegisterSession(0x300);

    bahamut::world::WorldPartyResult rejected = manager.InviteByActorId(0x200, 0x300);
    BAHAMUT_REQUIRE((!rejected.Succeeded() && rejected.error == bahamut::world::WorldPartyError::NotLeader), "non-leader invite should be rejected with NotLeader");

    bahamut::world::WorldPartyResult acceptedInviteResult =
        manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    BAHAMUT_REQUIRE((!acceptedInviteResult.Succeeded() && acceptedInviteResult.error == bahamut::world::WorldPartyError::MissingPendingInvite), "rejected invite should not leave a pending invite for the target");

    bahamut::world::WorldPartyResult accepted = manager.InviteByActorId(0x100, 0x300);
    BAHAMUT_REQUIRE(accepted.Succeeded(), "leader invite should succeed");

    bahamut::world::WorldPartyResult joined =
        manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    std::optional<bahamut::world::WorldPartySnapshot> afterJoined = manager.GetPartySnapshot(0x100);
    BAHAMUT_REQUIRE(joined.Succeeded(), "leader invite acceptance should succeed");
    BAHAMUT_REQUIRE((afterJoined.has_value() && afterJoined->memberActorIds.size() == 3), "accepted leader invite should grow the party");
}

} // namespace

TEST_CASE("party invite opens one relation per invitee and results consume it", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    manager.RegisterSession(0x15);
    manager.RegisterSession(0x0F);
    manager.RegisterSession(0x30);

    const bahamut::world::WorldPartyResult invited = manager.InviteByActorId(0x15, 0x0F);
    REQUIRE(invited.Succeeded());
    REQUIRE(invited.inviteRelation.has_value());
    const bahamut::world::WorldPartyInviteRelation relation = *invited.inviteRelation;
    CHECK(relation.inviterActorId == 0x15);
    CHECK(relation.inviteeActorId == 0x0F);
    CHECK((relation.groupId & bahamut::world::kWorldGroupIdHighBit) != 0);
    CHECK(manager.GetInviteRelation(0x15).has_value());
    CHECK(manager.GetInviteRelation(0x0F).has_value());
    CHECK(manager.GetInviteRelationByGroupId(relation.groupId).has_value());

    CHECK(manager.InviteByActorId(0x30, 0x0F).error == bahamut::world::WorldPartyError::PendingInvite);
    CHECK(manager.InviteByActorId(0x30, 0x30).error == bahamut::world::WorldPartyError::InvalidOperation);
    const bahamut::world::WorldPartyResult second = manager.InviteByActorId(0x15, 0x30);
    REQUIRE(second.Succeeded());
    REQUIRE(second.inviteRelation.has_value());
    CHECK(second.inviteRelation->groupId != relation.groupId);
    CHECK(manager.InviteByActorId(0x0F, 0x30).error == bahamut::world::WorldPartyError::PendingInvite);
    REQUIRE(manager.HandleInviteResult(0x30, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 2).Succeeded());

    const bahamut::world::WorldPartyResult refused =
        manager.HandleInviteResult(0x0F, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 2);
    REQUIRE(refused.Succeeded());
    CHECK(refused.operation == bahamut::world::WorldPartyOperation::PartyInviteRejected);
    REQUIRE(refused.inviteRelation.has_value());
    CHECK(refused.inviteRelation->groupId == relation.groupId);
    CHECK(!manager.GetInviteRelation(0x15).has_value());
    CHECK(!manager.GetInviteRelation(0x0F).has_value());

    const bahamut::world::WorldPartyResult reinvited = manager.InviteByActorId(0x15, 0x0F);
    REQUIRE(reinvited.Succeeded());
    REQUIRE(reinvited.inviteRelation.has_value());
    CHECK(reinvited.inviteRelation->groupId != relation.groupId);

    const bahamut::world::WorldPartyResult accepted =
        manager.HandleInviteResult(0x0F, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    REQUIRE(accepted.Succeeded());
    CHECK(accepted.operation == bahamut::world::WorldPartyOperation::PartyInviteAccepted);
    REQUIRE(accepted.inviteRelation.has_value());
    CHECK(accepted.inviteRelation->groupId == reinvited.inviteRelation->groupId);
    CHECK(accepted.dirtyParties.size() == 1);
    CHECK(!manager.GetInviteRelation(0x0F).has_value());
}

TEST_CASE("party invite relation ends when either participant unregisters", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    manager.RegisterSession(0x15);
    manager.RegisterSession(0x0F);

    REQUIRE(manager.InviteByActorId(0x15, 0x0F).Succeeded());
    manager.UnregisterSession(0x15);

    CHECK(!manager.GetInviteRelation(0x0F).has_value());
    CHECK(manager.HandleInviteResult(0x0F, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).error ==
          bahamut::world::WorldPartyError::MissingPendingInvite);
}

TEST_CASE("party acceptance retains its original party and leader", "[world][party][world-party-manager]")
{
    for (const bool changeParty : { false, true })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200 });
        manager.RegisterSession(0x300);
        REQUIRE(manager.InviteByActorId(0x100, 0x300).Succeeded());
        if (changeParty)
        {
            REQUIRE(manager.Disband(0x100).Succeeded());
        }
        else
        {
            REQUIRE(manager.PromoteByActorId(0x100, 0x200).Succeeded());
        }
        const auto accepted = manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
        CHECK_FALSE(accepted.Succeeded());
        const auto invitee = manager.GetPartySnapshot(0x300);
        REQUIRE(invitee.has_value());
        CHECK(invitee->memberActorIds == std::vector<std::uint32_t>{ 0x300 });
        CHECK_FALSE(manager.GetInviteRelation(0x300).has_value());
    }
}

TEST_CASE("party registration replacement invalidates either invite participant", "[world][party][world-party-manager]")
{
    for (const std::uint32_t replaced : { 0x100U, 0x200U })
    {
        bahamut::world::WorldPartyManager manager;
        manager.RegisterSession(0x100);
        manager.RegisterSession(0x200);
        REQUIRE(manager.InviteByActorId(0x100, 0x200).Succeeded());
        const auto originalParty = manager.GetPartySnapshot(replaced);
        REQUIRE(originalParty.has_value());
        const auto departed = manager.UnregisterSession(replaced);
        REQUIRE(departed.dirtyParties.size() == 1);
        CHECK(departed.dirtyParties[0].groupId == originalParty->groupId);
        CHECK_FALSE(manager.GetInviteRelation(0x100).has_value());
        CHECK_FALSE(manager.GetInviteRelation(0x200).has_value());
        const auto returned = manager.RegisterSession(replaced);
        REQUIRE(returned.dirtyParties.size() == 1);
        CHECK(returned.dirtyParties[0].groupId == originalParty->groupId);
        CHECK(manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).error ==
              bahamut::world::WorldPartyError::MissingPendingInvite);
        CHECK_FALSE(manager.GetInviteRelation(0x200).has_value());
        CHECK(manager.GetPartySnapshot(0x100)->groupId != manager.GetPartySnapshot(0x200)->groupId);
        REQUIRE(manager.InviteByActorId(0x100, 0x200).Succeeded());
        REQUIRE(manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
        CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x200 });
    }
}

TEST_CASE("party invitation retains the invitee party and leadership lifetime", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200 });
    manager.RegisterSession(0x300);
    const auto invite = manager.InviteByActorId(0x100, 0x300);
    REQUIRE(invite.Succeeded());
    REQUIRE(invite.inviteRelation.has_value());

    SECTION("invitee changes their singleton party")
    {
        REQUIRE(manager.Leave(0x300).Succeeded());
    }
    SECTION("leadership changes away and back")
    {
        REQUIRE(manager.PromoteByActorId(0x100, 0x200).Succeeded());
        REQUIRE(manager.PromoteByActorId(0x200, 0x100).Succeeded());
    }
    SECTION("inviter registration changes without teardown")
    {
        manager.RegisterSession(0x100, 999);
    }
    SECTION("invitee registration changes without teardown")
    {
        manager.RegisterSession(0x300, 999);
    }
    const auto result = manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    CHECK(result.error == bahamut::world::WorldPartyError::InvalidOperation);
    REQUIRE(result.inviteRelation.has_value());
    CHECK(result.inviteRelation->groupId == invite.inviteRelation->groupId);
    CHECK(result.dirtyParties.empty());
    CHECK_FALSE(manager.GetInviteRelation(0x300).has_value());
    CHECK(manager.GetPartySnapshot(0x300)->memberActorIds == std::vector<std::uint32_t>{ 0x300 });
}

TEST_CASE("duplicate party invites never replace the current relation", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    for (const std::uint32_t actor : { 0x100U, 0x200U, 0x300U })
    {
        manager.RegisterSession(actor);
    }
    const auto original = manager.InviteByActorId(0x100, 0x300);
    REQUIRE(original.Succeeded());
    REQUIRE(original.inviteRelation.has_value());
    CHECK(manager.InviteByActorId(0x200, 0x300).error == bahamut::world::WorldPartyError::PendingInvite);
    CHECK(manager.InviteByActorId(0x100, 0x300).error == bahamut::world::WorldPartyError::PendingInvite);
    CHECK(manager.GetInviteRelation(0x300)->groupId == original.inviteRelation->groupId);
    const auto accepted = manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    REQUIRE(accepted.Succeeded());
    CHECK(accepted.inviteRelation->groupId == original.inviteRelation->groupId);
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x300 });
    CHECK(manager.GetPartySnapshot(0x200)->memberActorIds == std::vector<std::uint32_t>{ 0x200 });
    CHECK(manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).error ==
          bahamut::world::WorldPartyError::MissingPendingInvite);
}

TEST_CASE("party final disconnect retains order and skips offline successors", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });
    manager.SetSessionName(0x100, "Leader");
    manager.SetSessionName(0x200, "Earlier");
    manager.SetSessionName(0x300, "Later");
    const auto formed = manager.GetPartySnapshot(0x100);
    REQUIRE(formed.has_value());

    const auto earlierLeft = manager.UnregisterSession(0x200);
    REQUIRE(earlierLeft.dirtyParties.size() == 1);
    CHECK(earlierLeft.dirtyParties[0].groupId == formed->groupId);
    CHECK(earlierLeft.dirtyParties[0].memberActorIds == formed->memberActorIds);
    CHECK(earlierLeft.dirtyParties[0].leaderActorId == 0x100);
    CHECK_FALSE(manager.HasSession(0x200));
    CHECK(manager.GetSessionName(0x200).value_or("") == "Earlier");
    CHECK_FALSE(manager.FindSessionByName("Earlier").has_value());

    const auto leaderLeft = manager.UnregisterSession(0x100);
    REQUIRE(leaderLeft.dirtyParties.size() == 1);
    CHECK(leaderLeft.dirtyParties[0].groupId == formed->groupId);
    CHECK(leaderLeft.dirtyParties[0].memberActorIds == formed->memberActorIds);
    CHECK(leaderLeft.dirtyParties[0].leaderActorId == 0x300);
    const auto byGroup = manager.GetPartySnapshotByGroupId(formed->groupId);
    REQUIRE(byGroup.has_value());
    CHECK(byGroup->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x200, 0x300 });
    CHECK(byGroup->leaderActorId == 0x300);

    const auto returned = manager.RegisterSession(0x100, 1001);
    REQUIRE(returned.dirtyParties.size() == 1);
    CHECK(returned.dirtyParties[0].groupId == formed->groupId);
    CHECK(returned.dirtyParties[0].leaderActorId == 0x300);
    CHECK(manager.FindSessionByName("Leader").value_or(0) == 0x100);
    CHECK_FALSE(manager.HasSession(0x200));
    CHECK(manager.UnregisterSession(0x200).dirtyParties.empty());
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == formed->memberActorIds);
    CHECK(manager.GetPartySnapshot(0x100)->leaderActorId == 0x300);
}

TEST_CASE("all-offline party return order elects once without reclaim", "[world][party][world-party-manager]")
{
    for (const std::uint32_t first : { 0x100U, 0x200U })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200, 0x300 });
        const auto formed = manager.GetPartySnapshot(0x100);
        REQUIRE(formed.has_value());
        manager.UnregisterSession(0x200);
        manager.UnregisterSession(0x300);
        const auto lastLeft = manager.UnregisterSession(0x100);
        REQUIRE(lastLeft.dirtyParties.size() == 1);
        CHECK(lastLeft.dirtyParties[0].groupId == formed->groupId);
        CHECK(lastLeft.dirtyParties[0].leaderActorId == 0x100);
        CHECK(lastLeft.dirtyParties[0].memberActorIds == formed->memberActorIds);
        for (const std::uint32_t member : formed->memberActorIds)
        {
            CHECK_FALSE(manager.HasSession(member));
            REQUIRE(manager.GetPartySnapshot(member).has_value());
            CHECK(manager.GetPartySnapshot(member)->groupId == formed->groupId);
        }

        const std::uint32_t second      = first == 0x100 ? 0x200 : 0x100;
        const auto          firstReturn = manager.RegisterSession(first);
        REQUIRE(firstReturn.dirtyParties.size() == 1);
        CHECK(firstReturn.dirtyParties[0].leaderActorId == first);
        CHECK(firstReturn.dirtyParties[0].groupId == formed->groupId);
        const auto secondReturn = manager.RegisterSession(second);
        REQUIRE(secondReturn.dirtyParties.size() == 1);
        CHECK(secondReturn.dirtyParties[0].leaderActorId == first);
        CHECK(secondReturn.dirtyParties[0].memberActorIds == formed->memberActorIds);
        CHECK(manager.RegisterSession(first).dirtyParties.empty());
        CHECK(manager.RegisterSession(second).dirtyParties.empty());
        CHECK(manager.GetPartySnapshot(second)->leaderActorId == first);
        CHECK_FALSE(manager.HasSession(0x300));
    }
}

TEST_CASE("offline retained members have no requester or invitation authority", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });
    manager.SetSessionName(0x100, "Offline");
    manager.SetSessionName(0x200, "Connected");
    manager.SetSessionName(0x400, "Invitee");
    const auto formed = manager.GetPartySnapshot(0x100);
    REQUIRE(formed.has_value());
    manager.UnregisterSession(0x100);
    const auto missing = bahamut::world::WorldPartyError::MissingSession;
    CHECK(manager.PromoteByName(0x100, "Connected").error == missing);
    CHECK(manager.PromoteByActorId(0x100, 0x200).error == missing);
    CHECK(manager.OustByName(0x100, "Connected").error == missing);
    CHECK(manager.OustByActorId(0x100, 0x200).error == missing);
    CHECK(manager.Leave(0x100).error == missing);
    CHECK(manager.Disband(0x100).error == missing);
    CHECK(manager.InviteByName(0x100, "Invitee").error == missing);
    CHECK(manager.InviteByActorId(0x100, 0x400).error == missing);
    CHECK(manager.InviteByName(0x400, "Offline").error == missing);
    CHECK(manager.InviteByActorId(0x400, 0x100).error == missing);
    CHECK_FALSE(manager.GetInviteRelation(0x100).has_value());
    CHECK_FALSE(manager.GetInviteRelation(0x400).has_value());
    const auto after = manager.GetPartySnapshot(0x200);
    REQUIRE(after.has_value());
    CHECK(after->groupId == formed->groupId);
    CHECK(after->memberActorIds == formed->memberActorIds);
    CHECK(after->leaderActorId == 0x200);

    const auto promoted = manager.PromoteByName(0x200, "Offline");
    REQUIRE(promoted.Succeeded());
    REQUIRE(promoted.dirtyParties.size() == 1);
    CHECK(promoted.dirtyParties[0].leaderActorId == 0x100);
    CHECK_FALSE(manager.HasSession(0x100));
    CHECK(manager.RegisterSession(0x200).dirtyParties.empty());
    CHECK(manager.RegisterSession(0x200, 2001).dirtyParties.empty());
    manager.SetSessionName(0x200, "Renamed");
    CHECK_FALSE(manager.FindSessionByName("Connected").has_value());
    CHECK(manager.FindSessionByName("Renamed").value_or(0) == 0x200);
    CHECK(manager.GetPartySnapshot(0x200)->leaderActorId == 0x100);
    CHECK(manager.PromoteByActorId(0x200, 0x300).error == bahamut::world::WorldPartyError::NotLeader);
    const auto returned = manager.RegisterSession(0x100);
    REQUIRE(returned.dirtyParties.size() == 1);
    CHECK(returned.dirtyParties[0].leaderActorId == 0x100);
    CHECK(manager.FindSessionByName("Offline").value_or(0) == 0x100);
}

TEST_CASE("repeated party registration and name updates preserve a live invitation", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200 });
    manager.RegisterSession(0x300);
    const auto invited = manager.InviteByActorId(0x100, 0x300);
    REQUIRE(invited.Succeeded());
    REQUIRE(invited.inviteRelation.has_value());
    CHECK(manager.RegisterSession(0x100).dirtyParties.empty());
    CHECK(manager.RegisterSession(0x300).dirtyParties.empty());
    manager.SetSessionName(0x100, "Inviter");
    manager.SetSessionName(0x300, "Invitee");
    const auto pending = manager.GetInviteRelation(0x300);
    REQUIRE(pending.has_value());
    CHECK(pending->groupId == invited.inviteRelation->groupId);
    const auto accepted = manager.HandleInviteResult(0x300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    REQUIRE(accepted.Succeeded());
    CHECK(accepted.inviteRelation->groupId == invited.inviteRelation->groupId);
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x200, 0x300 });
}

TEST_CASE("named and actor kicks sever offline membership before reconnect", "[world][party][world-party-manager]")
{
    for (const bool byName : { false, true })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200, 0x300 });
        manager.SetSessionName(0x200, "Offline");
        const auto formed = manager.GetPartySnapshot(0x100);
        REQUIRE(formed.has_value());
        manager.UnregisterSession(0x200);
        const auto ousted = byName ? manager.OustByName(0x100, "Offline") : manager.OustByActorId(0x100, 0x200);
        REQUIRE(ousted.Succeeded());
        REQUIRE(ousted.dirtyParties.size() == 2);
        CHECK_FALSE(manager.HasSession(0x200));
        const auto shared  = manager.GetPartySnapshotByGroupId(formed->groupId);
        const auto removed = manager.GetPartySnapshot(0x200);
        REQUIRE(shared.has_value());
        REQUIRE(removed.has_value());
        CHECK(shared->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x300 });
        CHECK(removed->groupId != formed->groupId);
        CHECK(removed->memberActorIds == std::vector<std::uint32_t>{ 0x200 });
        const auto returned = manager.RegisterSession(0x200);
        REQUIRE(returned.dirtyParties.size() == 1);
        CHECK(returned.dirtyParties[0].groupId == removed->groupId);
        CHECK(returned.dirtyParties[0].memberActorIds == std::vector<std::uint32_t>{ 0x200 });
        CHECK(manager.FindSessionByName("Offline").value_or(0) == 0x200);
        CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == shared->memberActorIds);
    }
}

TEST_CASE("party disband severs every offline member from the original group", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300 });
    const auto formed = manager.GetPartySnapshot(0x100);
    REQUIRE(formed.has_value());
    manager.UnregisterSession(0x200);
    manager.UnregisterSession(0x300);
    const auto disbanded = manager.Disband(0x100);
    REQUIRE(disbanded.Succeeded());
    CHECK(disbanded.dirtyParties.size() == 3);
    CHECK_FALSE(manager.GetPartySnapshotByGroupId(formed->groupId).has_value());
    for (const std::uint32_t member : formed->memberActorIds)
    {
        const auto singleton = manager.GetPartySnapshot(member);
        REQUIRE(singleton.has_value());
        CHECK(singleton->groupId != formed->groupId);
        CHECK(singleton->memberActorIds == std::vector<std::uint32_t>{ member });
        if (member != 0x100)
        {
            CHECK_FALSE(manager.HasSession(member));
            const auto returned = manager.RegisterSession(member);
            REQUIRE(returned.dirtyParties.size() == 1);
            CHECK(returned.dirtyParties[0].groupId == singleton->groupId);
            CHECK(returned.dirtyParties[0].memberActorIds == std::vector<std::uint32_t>{ member });
        }
    }
    CHECK(manager.GetPartySnapshot(0x100)->groupId != manager.GetPartySnapshot(0x200)->groupId);
    CHECK(manager.GetPartySnapshot(0x200)->groupId != manager.GetPartySnapshot(0x300)->groupId);
}

TEST_CASE("actual leader removal records no offline successor until first return", "[world][party][world-party-manager]")
{
    for (const bool selfOust : { false, true })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200, 0x300 });
        const auto formed = manager.GetPartySnapshot(0x100);
        REQUIRE(formed.has_value());
        manager.UnregisterSession(0x200);
        manager.UnregisterSession(0x300);
        const auto removed = selfOust ? manager.OustByActorId(0x100, 0x100) : manager.Leave(0x100);
        REQUIRE(removed.Succeeded());
        REQUIRE(removed.dirtyParties.size() == 2);
        const auto shared    = manager.GetPartySnapshotByGroupId(formed->groupId);
        const auto singleton = manager.GetPartySnapshot(0x100);
        REQUIRE(shared.has_value());
        REQUIRE(singleton.has_value());
        CHECK(shared->leaderActorId == 0);
        CHECK(shared->memberActorIds == std::vector<std::uint32_t>{ 0x200, 0x300 });
        CHECK(singleton->groupId != formed->groupId);
        CHECK(singleton->memberActorIds == std::vector<std::uint32_t>{ 0x100 });
        manager.UnregisterSession(0x100);
        const auto formerReturn = manager.RegisterSession(0x100);
        REQUIRE(formerReturn.dirtyParties.size() == 1);
        CHECK(formerReturn.dirtyParties[0].groupId == singleton->groupId);
        CHECK(manager.GetPartySnapshotByGroupId(formed->groupId)->leaderActorId == 0);
        const auto firstReturn = manager.RegisterSession(0x300);
        REQUIRE(firstReturn.dirtyParties.size() == 1);
        CHECK(firstReturn.dirtyParties[0].groupId == formed->groupId);
        CHECK(firstReturn.dirtyParties[0].leaderActorId == 0x300);
        CHECK(firstReturn.dirtyParties[0].memberActorIds == shared->memberActorIds);
        const auto laterReturn = manager.RegisterSession(0x200);
        REQUIRE(laterReturn.dirtyParties.size() == 1);
        CHECK(laterReturn.dirtyParties[0].leaderActorId == 0x300);
        CHECK(laterReturn.dirtyParties[0].memberActorIds == shared->memberActorIds);
    }
}

TEST_CASE("actual leader removal chooses a connected member after an offline member", "[world][party][world-party-manager]")
{
    for (const bool selfOust : { false, true })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200, 0x300 });
        const auto formed = manager.GetPartySnapshot(0x100);
        REQUIRE(formed.has_value());
        manager.UnregisterSession(0x200);
        const auto removed = selfOust ? manager.OustByActorId(0x100, 0x100) : manager.Leave(0x100);
        REQUIRE(removed.Succeeded());
        const auto shared = manager.GetPartySnapshotByGroupId(formed->groupId);
        REQUIRE(shared.has_value());
        CHECK(shared->memberActorIds == std::vector<std::uint32_t>{ 0x200, 0x300 });
        CHECK(shared->leaderActorId == 0x300);
        const auto returned = manager.RegisterSession(0x200);
        REQUIRE(returned.dirtyParties.size() == 1);
        CHECK(returned.dirtyParties[0].groupId == formed->groupId);
        CHECK(returned.dirtyParties[0].leaderActorId == 0x300);
    }
}

TEST_CASE("party cap refuses invitations at eight including offline members", "[world][party][world-party-manager]")
{
    for (const bool byName : { false, true })
    {
        bahamut::world::WorldPartyManager manager;
        FormParty(manager, 0x100, { 0x200, 0x300, 0x400, 0x500, 0x600, 0x700, 0x800 });
        manager.UnregisterSession(0x800);
        manager.SetSessionName(0x900, "Invitee");
        const auto before = manager.GetPartySnapshot(0x100);
        REQUIRE(before.has_value());
        REQUIRE(before->memberActorIds.size() == 8);
        const auto refused = byName ? manager.InviteByName(0x100, "Invitee") : manager.InviteByActorId(0x100, 0x900);
        CHECK(refused.error == bahamut::world::WorldPartyError::PartyFull);
        CHECK_FALSE(refused.inviteRelation.has_value());
        CHECK(refused.dirtyParties.empty());
        CHECK_FALSE(manager.GetInviteRelation(0x100).has_value());
        CHECK_FALSE(manager.GetInviteRelation(0x900).has_value());
        CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == before->memberActorIds);
        REQUIRE(manager.OustByActorId(0x100, 0x800).Succeeded());
        REQUIRE(manager.InviteByActorId(0x100, 0x900).Succeeded());
        REQUIRE(manager.HandleInviteResult(0x900, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
        CHECK(manager.GetPartySnapshot(0x100)->memberActorIds.size() == 8);
    }
}

TEST_CASE("party leader holds open invites up to the party cap", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    for (std::uint32_t actor = 1; actor <= 9; ++actor)
    {
        manager.RegisterSession(actor);
    }
    manager.RegisterSession(0x20);
    manager.RegisterSession(0x21);

    // Each open invite holds a seat: the leader plus seven invites fill eight.
    for (std::uint32_t actor = 2; actor <= 8; ++actor)
    {
        REQUIRE(manager.InviteByActorId(1, actor).Succeeded());
    }
    const auto full = manager.InviteByActorId(1, 9);
    CHECK(full.error == bahamut::world::WorldPartyError::PartyFull);
    CHECK_FALSE(full.inviteRelation.has_value());
    CHECK_FALSE(manager.GetInviteRelation(9).has_value());

    REQUIRE(manager.InviteByActorId(0x20, 0x21).Succeeded());
    CHECK(manager.InviteByActorId(1, 0x20).error == bahamut::world::WorldPartyError::PendingInvite);
    CHECK(manager.InviteByActorId(0x20, 1).error == bahamut::world::WorldPartyError::PendingInvite);
    CHECK(manager.InviteByActorId(2, 9).error == bahamut::world::WorldPartyError::PendingInvite);

    REQUIRE(manager.HandleInviteResult(2, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 2).Succeeded());
    REQUIRE(manager.InviteByActorId(1, 9).Succeeded());
    REQUIRE(manager.HandleInviteResult(3, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
    CHECK(manager.GetPartySnapshot(1)->memberActorIds.size() == 2);
    CHECK(manager.InviteByActorId(1, 2).error == bahamut::world::WorldPartyError::PartyFull);
}

TEST_CASE("party acceptance rechecks capacity before changing either roster", "[world][party][world-party-manager]")
{
    bahamut::world::WorldPartyManager manager;
    FormParty(manager, 0x100, { 0x200, 0x300, 0x400, 0x500, 0x600, 0x700 });
    manager.RegisterSession(0x800);
    manager.RegisterSession(0x900);
    const auto offered = manager.InviteByActorId(0x100, 0x900);
    REQUIRE(offered.Succeeded());
    REQUIRE(offered.inviteRelation.has_value());
    const auto inviteeBefore = manager.GetPartySnapshot(0x900);
    REQUIRE(inviteeBefore.has_value());

    // Model a roster filled outside the invite after the offer.
    bahamut::world::WorldPartyManagerTestAccess::AdmitMember(manager, 0x100, 0x800);
    manager.UnregisterSession(0x800);
    const auto full = manager.GetPartySnapshot(0x100);
    REQUIRE(full.has_value());
    REQUIRE(full->memberActorIds.size() == 8);
    const auto refused = manager.HandleInviteResult(0x900, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    CHECK(refused.error == bahamut::world::WorldPartyError::PartyFull);
    CHECK(refused.dirtyParties.empty());
    REQUIRE(refused.inviteRelation.has_value());
    CHECK(refused.inviteRelation->groupId == offered.inviteRelation->groupId);
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == full->memberActorIds);
    CHECK(manager.GetPartySnapshot(0x900)->groupId == inviteeBefore->groupId);
    CHECK(manager.GetPartySnapshot(0x900)->memberActorIds == inviteeBefore->memberActorIds);
    CHECK_FALSE(manager.GetInviteRelation(0x100).has_value());
    CHECK_FALSE(manager.GetInviteRelation(0x900).has_value());
    REQUIRE(manager.OustByActorId(0x100, 0x800).Succeeded());
    REQUIRE(manager.InviteByActorId(0x100, 0x900).Succeeded());
    REQUIRE(manager.HandleInviteResult(0x900, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds.size() == 8);
}

TEST_CASE("party invitation expires at sixty seconds and releases both participants", "[world][party][world-party-manager]")
{
    using Manager = bahamut::world::WorldPartyManager;
    Manager::Clock::time_point now{};
    const auto                 readNow = [&now]
    {
        return now;
    };
    Manager manager(nullptr, readNow);
    for (const std::uint32_t actor : { 0x100U, 0x200U, 0x300U, 0x400U })
    {
        manager.RegisterSession(actor);
    }
    const auto offered = manager.InviteByActorId(0x100, 0x200);
    REQUIRE(offered.Succeeded());
    REQUIRE(offered.inviteRelation.has_value());
    now += std::chrono::milliseconds(59999);
    CHECK(manager.GetInviteRelation(0x100).has_value());
    CHECK(manager.GetInviteRelation(0x200).has_value());
    CHECK(manager.GetInviteRelationByGroupId(offered.inviteRelation->groupId).has_value());
    CHECK(manager.InviteByActorId(0x300, 0x200).error == bahamut::world::WorldPartyError::PendingInvite);

    now += std::chrono::milliseconds(1);
    CHECK_FALSE(manager.GetInviteRelationByGroupId(offered.inviteRelation->groupId).has_value());
    const auto expired = manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    CHECK(expired.error == bahamut::world::WorldPartyError::InviteExpired);
    CHECK(expired.dirtyParties.empty());
    CHECK_FALSE(expired.inviteRelation.has_value());
    REQUIRE(expired.expiredInviteRelations.size() == 1);
    CHECK(expired.expiredInviteRelations[0].groupId == offered.inviteRelation->groupId);
    CHECK_FALSE(manager.GetInviteRelation(0x100).has_value());
    CHECK_FALSE(manager.GetInviteRelation(0x200).has_value());
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100 });
    CHECK(manager.GetPartySnapshot(0x200)->memberActorIds == std::vector<std::uint32_t>{ 0x200 });
    REQUIRE(manager.InviteByActorId(0x100, 0x300).Succeeded());
    REQUIRE(manager.InviteByActorId(0x400, 0x200).Succeeded());
}

TEST_CASE("party re-invite after expiry preserves uncorrelated answer behavior", "[world][party][world-party-manager]")
{
    using Manager = bahamut::world::WorldPartyManager;
    Manager::Clock::time_point now{};
    const auto                 readNow = [&now]
    {
        return now;
    };
    Manager manager(nullptr, readNow);
    manager.SetSessionName(0x100, "Inviter");
    manager.SetSessionName(0x200, "Invitee");
    const auto original = manager.InviteByName(0x100, "Invitee");
    REQUIRE(original.Succeeded());
    REQUIRE(original.inviteRelation.has_value());
    now += std::chrono::seconds(60);
    const auto replacement = manager.InviteByName(0x100, "Invitee");
    REQUIRE(replacement.Succeeded());
    REQUIRE(replacement.inviteRelation.has_value());
    REQUIRE(replacement.expiredInviteRelations.size() == 1);
    CHECK(replacement.expiredInviteRelations[0].groupId == original.inviteRelation->groupId);
    CHECK(replacement.inviteRelation->groupId != original.inviteRelation->groupId);
    CHECK(manager.GetInviteRelation(0x100)->groupId == replacement.inviteRelation->groupId);

    const auto answer = manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    REQUIRE(answer.Succeeded());
    REQUIRE(answer.inviteRelation.has_value());
    CHECK(answer.inviteRelation->groupId == replacement.inviteRelation->groupId);
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x200 });
}

TEST_CASE("party invitation can be accepted just before expiry", "[world][party][world-party-manager]")
{
    using Manager = bahamut::world::WorldPartyManager;
    Manager::Clock::time_point now{};
    const auto                 readNow = [&now]
    {
        return now;
    };
    Manager manager(nullptr, readNow);
    manager.RegisterSession(0x100);
    manager.RegisterSession(0x200);
    REQUIRE(manager.InviteByActorId(0x100, 0x200).Succeeded());
    now += std::chrono::milliseconds(59999);
    const auto accepted = manager.HandleInviteResult(0x200, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1);
    REQUIRE(accepted.Succeeded());
    CHECK(accepted.expiredInviteRelations.empty());
    CHECK(manager.GetPartySnapshot(0x100)->memberActorIds == std::vector<std::uint32_t>{ 0x100, 0x200 });
}

TEST_CASE("recruitment decisions consume one authority and remove only their listing", "[world][recruitment][world-party-manager]")
{
    using namespace bahamut::world;
    WorldPartyManager manager;
    for (const auto actor : { 1U, 2U, 3U, 4U })
    {
        manager.SetSessionName(actor, actor == 1 ? "Recruiter One" : "Applicant " + std::to_string(actor));
    }
    const RecruitmentTime now{};
    REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(2), now));
    const auto row      = manager.SearchRecruitment({}, now).rows.at(0);
    auto       accepted = manager.PrepareRecruitmentAcceptance(2, { row.key }, now);
    REQUIRE(accepted.candidate);
    CHECK_FALSE(manager.PrepareRecruitmentJoin(2, "Recruiter One", now).candidate);
    REQUIRE(WorldPartyManagerTestAccess::AcceptDecision(manager, *accepted.candidate, now).Succeeded());
    CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *accepted.candidate, now).Succeeded());
    auto joining = manager.PrepareRecruitmentJoin(2, "Recruiter One", now);
    REQUIRE(joining.candidate);
    CHECK_FALSE(manager.PrepareRecruitmentJoin(2, "Recruiter One", now).candidate);
    CHECK(manager.GetPartySnapshot(1)->memberActorIds == std::vector<std::uint32_t>{ 1 });

    SECTION("cancel never restores the consumed authority")
    {
        WorldPartyManagerTestAccess::Cancel(manager, *joining.candidate);
        CHECK_FALSE(manager.PrepareRecruitmentJoin(2, "Recruiter One", now).candidate);
        CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *joining.candidate, now).Succeeded());
    }
    SECTION("the original authorization deadline survives preparation")
    {
        CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *joining.candidate, now + kRecruitmentJoinLifetime).Succeeded());
    }
    SECTION("leadership changes invalidate a prepared decision")
    {
        WorldPartyManagerTestAccess::AdmitMember(manager, 1, 3);
        REQUIRE(manager.PromoteByActorId(1, 3).Succeeded());
        CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *joining.candidate, now).Succeeded());
    }
    SECTION("a filled listing invalidates a prepared decision")
    {
        WorldPartyManagerTestAccess::AdmitMember(manager, 1, 3);
        WorldPartyManagerTestAccess::AdmitMember(manager, 1, 4);
        CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *joining.candidate, now).Succeeded());
    }
    SECTION("a changed singleton group invalidates a prepared decision")
    {
        REQUIRE(manager.InviteByActorId(3, 2).Succeeded());
        REQUIRE(manager.HandleInviteResult(2, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1).Succeeded());
        REQUIRE(manager.Leave(2).Succeeded());
        CHECK_FALSE(WorldPartyManagerTestAccess::AcceptDecision(manager, *joining.candidate, now).Succeeded());
    }
    SECTION("an old poster denial preserves replacement listing and authority")
    {
        REQUIRE(manager.StartRecruitment(1, RecruitmentRequest(2), now));
        const auto replacement = manager.SearchRecruitment({}, now).rows.at(0);
        REQUIRE(replacement.key != row.key);
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 3, { replacement.key }, now).accepted);
        WorldPartyManagerTestAccess::Cancel(manager, *joining.candidate, true);
        REQUIRE(manager.RecruitmentState(1, now));
        CHECK(manager.RecruitmentState(1, now)->key == replacement.key);
        CHECK(WorldPartyManagerTestAccess::Join(manager, 3, "Recruiter One", now).Succeeded());
    }
    SECTION("applicant denial preserves the poster and other authorizations")
    {
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 3, { row.key }, now).accepted);
        WorldPartyManagerTestAccess::Cancel(manager, *joining.candidate, false, true);
        REQUIRE(manager.RecruitmentState(1, now));
        CHECK(WorldPartyManagerTestAccess::Join(manager, 3, "Recruiter One", now).Succeeded());
    }
    SECTION("poster denial removes that listing and its dependent joins")
    {
        REQUIRE(WorldPartyManagerTestAccess::Accept(manager, 3, { row.key }, now).accepted);
        WorldPartyManagerTestAccess::Cancel(manager, *joining.candidate, true);
        CHECK_FALSE(manager.RecruitmentState(1, now));
        CHECK_FALSE(manager.PrepareRecruitmentJoin(3, "Recruiter One", now).candidate);
    }
}
