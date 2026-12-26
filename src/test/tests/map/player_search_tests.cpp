#include "map_runtime_tests_common.h"

#include "harness/test_char.h"
#include "protocol/game/c2s/0x01dd_player_search_request.h"
#include "protocol/game/s2c/0x01df_player_search_info_result.h"
#include "protocol/game/s2c/0x01e0_player_search_comment_result.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>

namespace
{

bahamut::protocol::SubPacket SearchPacket(std::initializer_list<std::uint8_t> tags = {})
{
    std::vector<std::uint8_t> data(264, 0);
    data[4] = static_cast<std::uint8_t>(tags.size());
    std::copy(tags.begin(), tags.end(), data.begin() + 8);
    return *bahamut::protocol::MakeGameMessageSubPacket(0x01DD, 0x100, data);
}

bahamut::ipc::SocialPresenceRequest StartSearch(bahamut::map::MapSessionContainer&  registry,
                                                const bahamut::protocol::SubPacket& packet)
{
    const auto plan = bahamut::map::ProcessMapBackendSubPacket(packet, registry);
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.backendSends.size() == 1);
    auto request               = std::get<bahamut::ipc::SocialPresenceRequest>(plan.backendSends[0]);
    request.targetCharacterIds = { 0x100 };
    request.requesterName      = "Aldric";
    return request;
}

void ReadySearchSession(bahamut::map::MapSessionContainer& registry)
{
    auto* session = registry.GetSession(0x100);
    REQUIRE(session);
    session->zoneInComplete  = true;
    session->blacklistLoaded = true;
}

void CheckCompleted(const bahamut::map::MapSessionPlan& plan, std::size_t rowCount)
{
    REQUIRE(plan.Succeeded());
    REQUIRE(plan.clientSends.size() >= 2);
    const auto token = ReadUInt32At(plan.clientSends[0].payload, 0);
    REQUIRE(token != 0);
    CHECK(plan.clientSends[0].GameOpcode() == 0x01DF);
    CHECK(plan.clientSends[0].payload[10] == 1);
    std::size_t rows            = 0;
    bool        commentsStarted = false;
    for (std::size_t i = 0; i < plan.clientSends.size(); ++i)
    {
        const auto& packet = plan.clientSends[i];
        CHECK(ReadUInt32At(packet.payload, 0) == token);
        if (packet.GameOpcode() == 0x01DF)
        {
            CHECK_FALSE(commentsStarted);
            CHECK(packet.payload[10] == (i == 0 ? 1 : 0));
            rows += packet.payload[8];
            CHECK(packet.payload[8] <= 10);
        }
        else
        {
            commentsStarted = true;
            CHECK(packet.GameOpcode() == 0x01E0);
            CHECK(packet.payload[6] == (i + 1 == plan.clientSends.size() ? 2 : 0));
        }
    }
    CHECK(rows == rowCount);
    CHECK(plan.clientSends.back().payload[6] == 2);
}

} // namespace

TEST_CASE("player search returns a named online player and completes", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto request = StartSearch(registry, SearchPacket());
    const auto rows    = registry.CollectPlayerSearchRows(request);
    REQUIRE(rows.searchRows.size() == 1);
    CHECK(rows.searchRows[0].name == "Aldric");
    CHECK(rows.searchRows[0].status == 1);
    const auto result = registry.ApplySocialPresenceResult(rows);
    CheckCompleted(result, 1);
    CHECK(PayloadMatchesString(result.clientSends[0], 24, "Aldric"));
}

TEST_CASE("player search filters class level area and status selectors", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    registry.GetSession(0x100)->searchProfile.status = 4;
    const auto hit                                   = StartSearch(registry, SearchPacket({ 1, 22, 2, 17, 17, 6, 0xD9, 0x59, 7, 4, 0 }));
    const auto hitResult                             = registry.CollectPlayerSearchRows(hit);
    REQUIRE(hitResult.searchRows.size() == 1);
    CheckCompleted(registry.ApplySocialPresenceResult(hitResult), 1);
    for (const auto& packet : { SearchPacket({ 1, 3 }), SearchPacket({ 2, 18, 50 }), SearchPacket({ 6, 0xDA, 0x59 }), SearchPacket({ 7, 1, 0 }) })
    {
        registry.GetSession(0x100)->nextPlayerSearchAllowedAt = {};
        const auto request                                    = StartSearch(registry, packet);
        const auto result                                     = registry.CollectPlayerSearchRows(request);
        CHECK(result.searchRows.empty());
        CheckCompleted(registry.ApplySocialPresenceResult(result), 0);
    }
}

TEST_CASE("player search excludes players blocked in either direction", "[map][search][player-search]")
{
    auto character                           = bahamut::test::TestChar::Create(MakeCharacter());
    auto targetCharacter                     = MakeCharacter();
    targetCharacter.id                       = 0x101;
    targetCharacter.name                     = "Target Player";
    auto                              target = bahamut::test::TestChar::Create(targetCharacter);
    auto                              zones  = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    REQUIRE(registry.ApplySessionBegin({ 0x101, true }, zones).Succeeded());
    ReadySearchSession(registry);
    auto* requester            = registry.GetSession(0x100);
    auto* candidate            = registry.GetSession(0x101);
    candidate->zoneInComplete  = true;
    candidate->blacklistLoaded = true;
    auto request               = StartSearch(registry, SearchPacket());
    request.targetCharacterIds = { 0x101 };
    REQUIRE(registry.CollectPlayerSearchRows(request).searchRows.size() == 1);
    SECTION("requester blocks target")
    {
        requester->blacklistEntries.push_back({ 0, 0, "old name", 0x101 });
        const auto result = registry.CollectPlayerSearchRows(request);
        REQUIRE(result.searchRows.size() == 1);
        CHECK(candidate->blacklistEntries.empty());
        CheckCompleted(registry.ApplySocialPresenceResult(result), 0);
    }
    SECTION("target blocks requester")
    {
        candidate->blacklistEntries.push_back({ 0, 0, "aLDRIC", std::nullopt });
        CHECK(requester->blacklistEntries.empty());
        const auto result = registry.CollectPlayerSearchRows(request);
        CHECK(result.searchRows.empty());
        CheckCompleted(registry.ApplySocialPresenceResult(result), 0);
    }
}

TEST_CASE("player search completes multiple row and comment chunks", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto request = StartSearch(registry, SearchPacket());
    auto       reply   = registry.CollectPlayerSearchRows(request);
    REQUIRE(reply.searchRows.size() == 1);
    reply.searchRows.resize(21, reply.searchRows[0]);
    for (auto& row : reply.searchRows)
    {
        row.comment.assign(511, 'x');
    }
    const auto result = registry.ApplySocialPresenceResult(reply);
    CheckCompleted(result, 21);
    REQUIRE(result.clientSends.size() == 24);
    for (std::size_t i = 3; i < result.clientSends.size(); ++i)
    {
        CHECK(result.clientSends[i].payload[4] == 1);
        CHECK(result.clientSends[i].payload[12] == i - 3);
    }
}

TEST_CASE("player search empty directory completes the stream", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    auto request = StartSearch(registry, SearchPacket());
    request.targetCharacterIds.clear();
    CheckCompleted(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(request)), 0);
}

TEST_CASE("player search rejects malformed routes and stale replies", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto malformed = bahamut::map::ProcessMapBackendSubPacket(SearchPacket({ 7, 1 }), registry);
    CHECK_FALSE(malformed.Succeeded());
    CHECK(malformed.clientSends.empty());
    CHECK(malformed.backendSends.empty());
    auto current = registry.CollectPlayerSearchRows(StartSearch(registry, SearchPacket()));
    auto old     = current;
    ++old.requestId;
    CHECK(registry.ApplySocialPresenceResult(old).clientSends.empty());
    ++current.sessionGeneration;
    CHECK(registry.ApplySocialPresenceResult(current).clientSends.empty());
    --current.sessionGeneration;
    CheckCompleted(registry.ApplySocialPresenceResult(current), 1);
    CHECK(registry.ApplySocialPresenceResult(current).clientSends.empty());
}

TEST_CASE("player search ignores a second request while pending", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto request                 = StartSearch(registry, SearchPacket());
    auto*      session                 = registry.GetSession(0x100);
    session->nextPlayerSearchAllowedAt = {};
    const auto nextId                  = session->nextFriendPresenceRequestId;
    const auto ignored                 = bahamut::map::ProcessMapBackendSubPacket(SearchPacket(), registry);
    CHECK(ignored.Succeeded());
    CHECK(ignored.backendSends.empty());
    CHECK(ignored.clientSends.empty());
    CHECK(session->pendingPlayerSearchRequestId == request.requestId);
    CHECK(session->nextFriendPresenceRequestId == nextId);
    CheckCompleted(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(request)), 1);
}

TEST_CASE("player search abandons an unanswered request after its timeout", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto lost                       = StartSearch(registry, SearchPacket());
    auto*      session                    = registry.GetSession(0x100);
    session->nextPlayerSearchAllowedAt    = {};
    session->pendingPlayerSearchStartedAt = std::chrono::steady_clock::now() - bahamut::map::kPlayerSearchPendingTimeout;
    const auto next                       = StartSearch(registry, SearchPacket());
    CHECK(next.requestId != lost.requestId);
    CHECK(session->pendingPlayerSearchRequestId == next.requestId);
    CHECK(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(lost)).clientSends.empty());
    CheckCompleted(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(next)), 1);
}

TEST_CASE("player search cooldown rejects repeats until its deadline", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    const auto before  = std::chrono::steady_clock::now();
    const auto request = StartSearch(registry, SearchPacket());
    const auto after   = std::chrono::steady_clock::now();
    auto*      session = registry.GetSession(0x100);
    CHECK(session->nextPlayerSearchAllowedAt >= before + bahamut::map::kPlayerSearchCooldown);
    CHECK(session->nextPlayerSearchAllowedAt <= after + bahamut::map::kPlayerSearchCooldown);
    CheckCompleted(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(request)), 1);
    REQUIRE(session->pendingPlayerSearchRequestId == 0);
    session->nextPlayerSearchAllowedAt = std::chrono::steady_clock::time_point::max();
    const auto nextId                  = session->nextFriendPresenceRequestId;
    const auto refused                 = bahamut::map::ProcessMapBackendSubPacket(SearchPacket(), registry);
    CHECK(refused.Succeeded());
    CHECK(refused.backendSends.empty());
    REQUIRE(refused.clientSends.size() == 2);
    CHECK(refused.clientSends[0].GameOpcode() == 0x01DF);
    CHECK(refused.clientSends[0].payload[8] == 0);
    CHECK(refused.clientSends[0].payload[10] == 1);
    CHECK(refused.clientSends[1].GameOpcode() == 0x01E0);
    CHECK(refused.clientSends[1].payload[4] == 0);
    CHECK(refused.clientSends[1].payload[6] == 4);
    CHECK(ReadUInt32At(refused.clientSends[0].payload, 0) != 0);
    CHECK(ReadUInt32At(refused.clientSends[0].payload, 0) == ReadUInt32At(refused.clientSends[1].payload, 0));
    CHECK(session->pendingPlayerSearchRequestId == 0);
    CHECK(session->nextFriendPresenceRequestId == nextId);
    session->nextPlayerSearchAllowedAt = std::chrono::steady_clock::now() - bahamut::map::kPlayerSearchCooldown;
    const auto next                    = StartSearch(registry, SearchPacket());
    CHECK(next.requestId != request.requestId);
    CheckCompleted(registry.ApplySocialPresenceResult(registry.CollectPlayerSearchRows(next)), 1);
}

TEST_CASE("player search profile updates route without inventing an acknowledgement", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    std::vector<std::uint8_t> data(552, 0);
    data[8]           = 22;
    data[0x0B]        = 9;
    data[0x0E]        = 4;
    data[0x14]        = 'x';
    data[0x214]       = 22;
    const auto packet = bahamut::protocol::MakeGameMessageSubPacket(0x01DC, 0x100, data);
    REQUIRE(packet);
    const auto result = bahamut::map::ProcessMapBackendSubPacket(*packet, registry);
    REQUIRE(result.Succeeded());
    CHECK(result.clientSends.empty());
    CHECK(result.backendSends.empty());
    CHECK(registry.GetSession(0x100)->searchProfile.comment == "x");
    CHECK(registry.GetSession(0x100)->searchProfile.status == 4);
}

TEST_CASE("player search backend failure terminates the client stream", "[map][search][player-search]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);
    auto reply         = registry.CollectPlayerSearchRows(StartSearch(registry, SearchPacket()));
    reply.searchFailed = true;
    const auto result  = registry.ApplySocialPresenceResult(reply);
    REQUIRE(result.Succeeded());
    REQUIRE(result.clientSends.size() == 2);
    CHECK(result.clientSends[0].payload[8] == 0);
    CHECK(result.clientSends[0].payload[10] == 1);
    CHECK(result.clientSends[1].payload[4] == 0);
    CHECK(result.clientSends[1].payload[6] == 4);
    CHECK(ReadUInt32At(result.clientSends[0].payload, 0) == ReadUInt32At(result.clientSends[1].payload, 0));
}

TEST_CASE("player search shows a job over its base class", "[map][search][player-search]")
{
    auto core                                   = MakeCharacter();
    core.parameters.mainSkill                   = bahamut::ClassId::Cnj;
    core.currentJob                             = bahamut::ClassId::Whm;
    core.classLevels.cnj                        = 50;
    auto                              character = bahamut::test::TestChar::Create(std::move(core));
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ReadySearchSession(registry);

    const auto rows = registry.CollectPlayerSearchRows(StartSearch(registry, SearchPacket()));
    REQUIRE(rows.searchRows.size() == 1);
    CHECK(rows.searchRows[0].currentClass == 23);
    CHECK(rows.searchRows[0].jobClasses[0] == 27);
    for (std::size_t i = 0; i + 1 < rows.searchRows[0].classLevels.size(); i += 2)
    {
        CHECK(rows.searchRows[0].classLevels[i] != 27);
    }
    const auto result = registry.ApplySocialPresenceResult(rows);
    CheckCompleted(result, 1);
    CHECK(result.clientSends[0].payload[12 + 0x0A] == 23);
    CHECK(result.clientSends[0].payload[12 + 0x54] == 27);

    registry.GetSession(0x100)->nextPlayerSearchAllowedAt = {};
    const auto filtered                                   = StartSearch(registry, SearchPacket({ 1, 23, 2, 50, 50, 3, 1 }));
    CHECK(registry.CollectPlayerSearchRows(filtered).searchRows.size() == 1);
}
