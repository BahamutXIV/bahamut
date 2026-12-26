#include "harness/starter_actions.h"
#include "map_packet_processor.h"
#include "map_runtime_tests_common.h"
#include "map_session_container.h"
#include "player_title_selection.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace
{

using namespace bahamut::map;

struct TitleFixture
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacter() };
    MapSession                                                session;
    MapSessionContainer                                       registry;

    TitleFixture()
    {
        session.character = dbInterface.db.character();
        REQUIRE(bahamut::db::PreparedStmt(
            "INSERT INTO chara_achievements (character_id, achievement_id, completed_at, progress, title_claimed_at) "
            "VALUES (?, 197, 1, 1, 1), (?, 198, NULL, 1, NULL)",
            session.character->id,
            session.character->id));
    }

    std::uint32_t StoredTitle()
    {
        auto rows = bahamut::db::PreparedStmt("SELECT current_title FROM chara WHERE id = ?", session.character->id);
        REQUIRE(rows);
        REQUIRE(rows->Next());
        return rows->Get<std::uint32_t>("current_title");
    }
};

bahamut::protocol::SubPacket TitleRequest(std::uint32_t title)
{
    std::array<std::uint8_t, 24> record{};
    for (std::size_t byte = 0; byte < 4; ++byte)
    {
        record[byte] = static_cast<std::uint8_t>(title >> (8 * byte));
    }
    const auto request = bahamut::protocol::MakeGameMessageSubPacket(0x0134, 0x100, record);
    REQUIRE(request);
    return *request;
}

TEST_CASE("Saved title selection sends the new title to the owner and visible peers only", "[map][database][player-title-selection]")
{
    TitleFixture     fixture;
    const auto       zones = MakeZoneRegistry({ 23001, 23002 });
    SeededMapRuntime runtime(zones);
    auto             peer = MakeCharacter();
    peer.id               = 0x200;
    fixture.dbInterface.db.AddCharacter(peer);
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200));
    const auto exclusion = GENERATE(0U, 1U, 2U, 3U, 4U);
    INFO("Excluded audience: unknown actor, other zone, private area, distance, content instance: " << exclusion);
    auto outsider = MakeCharacter(exclusion == 1U ? 23002 : 23001);
    outsider.id   = 0x300;
    if (exclusion == 2U)
    {
        outsider.currentPrivateArea     = "PrivateAreaMasterPast";
        outsider.currentPrivateAreaType = 1;
    }
    if (exclusion == 3U)
    {
        outsider.position.x = 1000.000;
    }
    fixture.dbInterface.db.AddCharacter(outsider);
    REQUIRE(LoginHarnessPlayer(runtime, 0x300));
    const auto ack = BuildZoneInCompletePacket(0x300, 1);
    REQUIRE(ack);
    REQUIRE(ProcessClientPacket(runtime, *ack).Succeeded());
    auto* excluded = runtime.Sessions().GetSession(0x300);
    REQUIRE(excluded);
    excluded->knownPlayerActorIds = exclusion == 0U ? std::vector<std::uint32_t>{} : std::vector<std::uint32_t>{ 0x100 };
    if (exclusion == 4U)
    {
        excluded->character->currentContentInstanceId = 1;
    }
    for (const auto id : { 0x100U, 0x200U, 0x300U })
    {
        static_cast<void>(runtime.ProcessDrainPendingSends(id));
    }
    auto* owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner);
    for (const auto title : { 200U, 0U })
    {
        const auto previous = owner->character->currentTitle;
        fixture.dbInterface.db.onNextCommit([&]
                                            {
                                                INFO("Neither the live title nor queued publication changes before COMMIT returns");
                                                REQUIRE(owner->character->currentTitle == previous);
                                                REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
                                                REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
                                            });
        const auto selected = ProcessClientPacket(runtime, TitleRequest(title));
        INFO("Saved title or clear reaches the owner and a visible knower: " << title);
        REQUIRE(selected.Succeeded());
        REQUIRE(selected.clientSends.size() == 1U);
        const auto& packet = selected.clientSends.front();
        REQUIRE(packet.GameOpcode() == 0x019DU);
        REQUIRE(packet.header.sourceId == 0x100U);
        REQUIRE(packet.header.targetId == 0x100U);
        const std::vector<std::uint8_t> expected{ static_cast<std::uint8_t>(title), 0, 0, 0, 0, 0, 0, 0 };
        REQUIRE(packet.payload == expected);
        const auto delivered = runtime.ProcessDrainPendingSends(0x200);
        REQUIRE(delivered.clientSends.size() == 1U);
        REQUIRE(delivered.clientSends.front().header.sourceId == 0x100U);
        REQUIRE(delivered.clientSends.front().header.targetId == 0x200U);
        REQUIRE(delivered.clientSends.front().GameOpcode() == 0x019DU);
        REQUIRE(delivered.clientSends.front().payload == expected);
        REQUIRE(runtime.ProcessDrainPendingSends(0x300).clientSends.empty());
    }
}

TEST_CASE("A saved title appears on relog and in a late peer spawn", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    const auto   saved = GENERATE(0U, 200U, 201U, 821U);
    REQUIRE(bahamut::db::PreparedStmt(std::string(kSaveSelectedPlayerTitleSql), saved, 0x100U));
    const auto       zones = MakeZoneRegistry();
    SeededMapRuntime runtime(zones);
    auto             expected = saved == 200U ? 200U : 0U;
    INFO("Admission publishes the saved title after normalization: " << saved);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    auto* owner = runtime.Sessions().GetSession(0x100);
    REQUIRE(owner);
    REQUIRE(fixture.StoredTitle() == expected);
    const auto loginPacket = BuildLanguageCodePacket(0x100, 1);
    REQUIRE(loginPacket);
    const auto login = ProcessClientPacket(runtime, *loginPacket);
    REQUIRE(login.Succeeded());
    for (const auto* packets : { &login.clientSends, &login.zoneInClientSends })
    {
        for (const auto& packet : *packets)
        {
            if (packet.GameOpcode() == 0x019DU)
            {
                REQUIRE(ReadUInt32At(packet.payload, 0) == expected);
            }
        }
    }
    REQUIRE(CountOpcode(login.clientSends, bahamut::protocol::MapServerOpcode::SetPlayerTitle) == 0U);
    REQUIRE(CountOpcode(login.zoneInClientSends, bahamut::protocol::MapServerOpcode::SetPlayerTitle) == (expected == 0U ? 0U : 1U));
    const auto ack = BuildZoneInCompletePacket(0x100, 1);
    REQUIRE(ack);
    REQUIRE(ProcessClientPacket(runtime, *ack).Succeeded());
    if (saved == 200U)
    {
        const bool clearBeforePeer = GENERATE(false, true);
        if (clearBeforePeer)
        {
            INFO("A saved clear before peer arrival leaves no title packet in the peer spawn");
            REQUIRE(ProcessClientPacket(runtime, TitleRequest(0U)).Succeeded());
            REQUIRE(fixture.StoredTitle() == 0U);
            expected = 0U;
        }
    }
    auto peer = MakeCharacter();
    peer.id   = 0x200;
    fixture.dbInterface.db.AddCharacter(peer);
    REQUIRE(LoginHarnessPlayer(runtime, 0x200));
    const auto peerAck = BuildZoneInCompletePacket(0x200, 1);
    REQUIRE(peerAck);
    const auto arrival = ProcessClientPacket(runtime, *peerAck);
    REQUIRE(arrival.Succeeded());
    const auto delivered = runtime.ProcessDrainPendingSends(0x200);
    const auto spawn     = std::find_if(delivered.clientSends.begin(), delivered.clientSends.end(), [](const auto& packet)
                                        {
                                        return packet.GameOpcode() == 0x019DU && packet.header.sourceId == 0x100U;
                                        });
    if (expected != 0U)
    {
        INFO("A newly visible peer receives the owner's nonzero stored title in the spawn bundle");
        REQUIRE(spawn != delivered.clientSends.end());
        REQUIRE(spawn->header.targetId == 0x200U);
        REQUIRE(ReadUInt32At(spawn->payload, 0) == 200U);
    }
    else
    {
        INFO("A zero, normalized or cleared title sends nothing at peer spawn");
        REQUIRE(spawn == delivered.clientSends.end());
    }
    const auto earned = runtime.AchievementEarned(0x100, 0x100, 198U);
    INFO("An earned notice does not select the newly available title");
    REQUIRE(earned.clientSends.size() == 1U);
    REQUIRE(earned.clientSends.front().GameOpcode() == 0x019EU);
    REQUIRE(owner->character->currentTitle == expected);
    REQUIRE(fixture.StoredTitle() == expected);
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
}

TEST_CASE("A refused title selection sends the owner a correction", "[map][database][player-title-selection]")
{
    TitleFixture     fixture;
    const auto       zones = MakeZoneRegistry();
    SeededMapRuntime runtime(zones);
    auto             peer = MakeCharacter();
    peer.id               = 0x200;
    fixture.dbInterface.db.AddCharacter(peer);
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200));
    for (const auto title : { 200U, 0U })
    {
        INFO("The script/GM entry point must use the saved owner: " << title);
        const auto selected = runtime.SetPlayerTitle(0x100, 0x100, title);
        REQUIRE(selected.Succeeded());
        REQUIRE(fixture.StoredTitle() == title);
        REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.size() == 1U);
        const auto writes  = fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size();
        const auto refused = ProcessClientPacket(runtime, TitleRequest(201U));
        INFO("Refusal corrects only the requester and never writes or broadcasts");
        REQUIRE(refused.clientSends.size() == 1U);
        const auto& correction = refused.clientSends.front();
        REQUIRE(correction.GameOpcode() == 0x019DU);
        REQUIRE(correction.header.sourceId == 0x100U);
        REQUIRE(correction.header.targetId == 0x100U);
        const std::vector<std::uint8_t> expected{ static_cast<std::uint8_t>(title), 0, 0, 0, 0, 0, 0, 0 };
        REQUIRE(correction.payload == expected);
        REQUIRE(runtime.Sessions().GetSession(0x100)->character->currentTitle == title);
        REQUIRE(fixture.StoredTitle() == title);
        REQUIRE(fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size() == writes);
        REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
    }
    INFO("A script selecting another live player uses that player's saved owner and queues its reply");
    const auto scripted = runtime.SetPlayerTitle(0x200, 0x100, 200U);
    REQUIRE(scripted.clientSends.empty());
    REQUIRE(fixture.StoredTitle() == 200U);
    REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.size() == 1U);
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.size() == 1U);
    fixture.dbInterface.db.onNextCommit([]
                                        {
                                        },
                                        true);
    const auto failed = ProcessClientPacket(runtime, TitleRequest(0U));
    INFO("A lost save reply stays silent to both clients until requester-only reload");
    REQUIRE(failed.clientSends.empty());
    REQUIRE(runtime.Sessions().GetSession(0x100)->character->currentTitle == 200U);
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
    const auto calls = fixture.dbInterface.db.calls().size();
    const auto held  = ProcessClientPacket(runtime, TitleRequest(201U));
    INFO("A held request traverses the event loop without publishing to either client or touching persistence");
    REQUIRE(held.Succeeded());
    REQUIRE(held.clientSends.empty());
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
    REQUIRE(fixture.dbInterface.db.calls().size() == calls);
    INFO("A held script selection reports failure instead of a silent success");
    const auto heldScript = runtime.SetPlayerTitle(0x100, 0x100, 201U);
    REQUIRE(heldScript.error == EventRuntimeError::CharacterRepositoryFailed);
    REQUIRE(heldScript.clientSends.empty());
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
    REQUIRE(fixture.dbInterface.db.calls().size() == calls);
    runtime.TickInventoryReload();
    const auto recovered = runtime.ProcessDrainPendingSends(0x100);
    REQUIRE(recovered.clientSends.size() == 1U);
    REQUIRE(recovered.clientSends.front().header.targetId == 0x100U);
    REQUIRE(recovered.clientSends.front().GameOpcode() == 0x019DU);
    REQUIRE(recovered.clientSends.front().payload == std::vector<std::uint8_t>(8, 0));
    REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
}

TEST_CASE("Title selection dispatch saves the choice and handles refused and held requests", "[map][database][player-title-selection]")
{
    TitleFixture     fixture;
    const auto       zones = MakeZoneRegistry();
    SeededMapRuntime runtime(zones);
    auto&            registry   = runtime.Sessions();
    const auto       requestFor = [](std::uint32_t title)
    {
        std::array<std::uint8_t, 24> record{};
        for (std::size_t byte = 0; byte < 4; ++byte)
        {
            record[byte] = static_cast<std::uint8_t>(title >> (8 * byte));
        }
        record[5]    = 2; // Opaque bytes resemble the other actor's ID, 0x200.
        auto request = bahamut::protocol::MakeGameMessageSubPacket(0x0134, 0x100, record);
        REQUIRE(request);
        request->header.targetId = 0x200;
        return *request;
    };
    auto       request              = requestFor(200U);
    const auto callsBeforeAdmission = fixture.dbInterface.db.calls().size();
    const auto unauthenticated      = ProcessMapBackendSubPacket(request, registry);
    INFO("A request without an admitted session cannot select or query a character");
    REQUIRE(unauthenticated.error == MapPacketProcessorError::MissingSession);
    REQUIRE(fixture.dbInterface.db.calls().size() == callsBeforeAdmission);
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    auto* session = registry.GetSession(0x100);
    REQUIRE(session);

    SECTION("authenticated selection, clear and refusal correction")
    {
        auto peer = MakeCharacter();
        peer.id   = 0x200;
        fixture.dbInterface.db.AddCharacter(peer);
        REQUIRE(registry.ApplySessionBegin({ 0x200, true }, zones).Succeeded());
        bool committed = false;
        fixture.dbInterface.db.onNextCommit([&]
                                            {
                                                committed = true;
                                                INFO("COMMIT still observes the old live title and no pending publication");
                                                REQUIRE(session->character->currentTitle == 0U);
                                                REQUIRE(session->playerTitleSelectionHeld);
                                                REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
                                                REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
                                            });
        const auto selected = ProcessMapBackendSubPacket(request, registry);
        INFO("The packet route uses the saved owner and the authenticated character");
        REQUIRE(selected.Succeeded());
        REQUIRE(selected.events.front().action == MapSessionAction::PlayerTitleRequested);
        REQUIRE(committed);
        REQUIRE(session->character->currentTitle == 200U);
        REQUIRE(fixture.StoredTitle() == 200U);
        REQUIRE(registry.GetSession(0x200)->character->currentTitle == 0U);
        const auto writes = fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql);
        REQUIRE(writes.size() == 1U);
        REQUIRE(fixture.dbInterface.db.ParamAt<std::uint32_t>(writes.front(), 1) == 0x100U);
        REQUIRE(selected.clientSends.empty());
        REQUIRE(selected.backendSends.empty());

        for (const auto refusedTitle : { 201U, 821U })
        {
            INFO("Unavailable or unknown selection sends only the requester's authoritative title: " << refusedTitle);
            const auto refused = ProcessMapBackendSubPacket(requestFor(refusedTitle), registry);
            REQUIRE(refused.Succeeded());
            REQUIRE(refused.events.front().action == MapSessionAction::None);
            REQUIRE(refused.clientSends.size() == 1U);
            const auto& correction = refused.clientSends.front();
            REQUIRE(correction.GameOpcode() == 0x019DU);
            REQUIRE(correction.header.sourceId == 0x100U);
            REQUIRE(correction.header.targetId == 0x100U);
            REQUIRE((correction.payload == std::vector<std::uint8_t>{ 0xC8, 0, 0, 0, 0, 0, 0, 0 }));
            REQUIRE(session->character->currentTitle == 200U);
            REQUIRE(fixture.StoredTitle() == 200U);
            REQUIRE(fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size() == 1U);
            REQUIRE(refused.backendSends.empty());
        }
        const auto cleared = ProcessMapBackendSubPacket(requestFor(0U), registry);
        INFO("Zero reaches the same saved owner without an availability requirement");
        REQUIRE(cleared.Succeeded());
        REQUIRE(cleared.events.front().action == MapSessionAction::PlayerTitleRequested);
        REQUIRE(session->character->currentTitle == 0U);
        REQUIRE(fixture.StoredTitle() == 0U);
        REQUIRE(cleared.clientSends.empty());
        const auto refused = ProcessMapBackendSubPacket(requestFor(201U), registry);
        REQUIRE(refused.events.front().action == MapSessionAction::None);
        REQUIRE(refused.clientSends.size() == 1U);
        REQUIRE(refused.clientSends.front().GameOpcode() == 0x019DU);
        REQUIRE(refused.clientSends.front().header.targetId == 0x100U);
        REQUIRE(refused.clientSends.front().payload == std::vector<std::uint8_t>(8, 0));
    }

    SECTION("missing character and truncated records")
    {
        const auto calls = fixture.dbInterface.db.calls().size();
        request.payload.resize(23);
        INFO("Dispatch rejects the incomplete record before touching title persistence");
        REQUIRE(ProcessMapBackendSubPacket(request, registry).error == MapPacketProcessorError::InvalidPacket);
        session->character.reset();
        INFO("An admitted transport without a character cannot select a title");
        REQUIRE(ProcessMapBackendSubPacket(requestFor(200U), registry).error == MapPacketProcessorError::MissingCharacter);
        REQUIRE(fixture.dbInterface.db.calls().size() == calls);
    }

    SECTION("save failure holds replies until the reload tick succeeds")
    {
        const bool lostSaveReply = GENERATE(false, true);
        INFO("Failure mechanism: " << (lostSaveReply ? "lost save reply" : "UPDATE rollback"));
        REQUIRE(ProcessMapBackendSubPacket(request, registry).Succeeded());
        if (lostSaveReply)
        {
            fixture.dbInterface.db.onNextCommit([]
                                                {
                                                },
                                                true);
        }
        else
        {
            fixture.dbInterface.db.onFailureOnce(std::string(kSaveSelectedPlayerTitleSql), 1064U);
        }
        const auto failed = ProcessMapBackendSubPacket(requestFor(0U), registry);
        REQUIRE(failed.Succeeded());
        REQUIRE(failed.events.front().action == MapSessionAction::None);
        REQUIRE(failed.clientSends.empty());
        REQUIRE(failed.backendSends.empty());
        REQUIRE(session->character->currentTitle == 200U);
        REQUIRE(session->playerTitleSelectionHeld);
        const auto calls = fixture.dbInterface.db.calls().size();
        const auto held  = ProcessMapBackendSubPacket(requestFor(201U), registry);
        REQUIRE(held.events.front().action == MapSessionAction::None);
        REQUIRE(held.clientSends.empty());
        REQUIRE(fixture.dbInterface.db.calls().size() == calls);
        fixture.dbInterface.db.onFailureOnce(std::string(kLoadSelectedPlayerTitleSql), 1064U);
        runtime.TickInventoryReload();
        REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
        REQUIRE(session->playerTitleSelectionHeld);
        runtime.TickInventoryReload();
        const auto recovered = runtime.ProcessDrainPendingSends(0x100);
        REQUIRE_FALSE(session->playerTitleSelectionHeld);
        REQUIRE(session->character->currentTitle == (lostSaveReply ? 0U : 200U));
        REQUIRE(fixture.StoredTitle() == (lostSaveReply ? 0U : 200U));
        REQUIRE(recovered.clientSends.size() == 1U);
        const auto& correction = recovered.clientSends.front();
        REQUIRE(correction.GameOpcode() == 0x019DU);
        REQUIRE(correction.header.sourceId == 0x100U);
        REQUIRE(correction.header.targetId == 0x100U);
        const std::vector<std::uint8_t> expected{ static_cast<std::uint8_t>(lostSaveReply ? 0 : 0xC8), 0, 0, 0, 0, 0, 0, 0 };
        REQUIRE(correction.payload == expected);
        runtime.TickInventoryReload();
        REQUIRE(runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
    }
}

TEST_CASE("Selecting and clearing a saved title persists it", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    auto&        session            = fixture.session;
    bool         sawOldLiveAtCommit = false;
    fixture.dbInterface.db.onNextCommit([&]
                                        {
                                            sawOldLiveAtCommit = session.character->currentTitle == 0 && session.playerTitleSelectionHeld;
                                        });
    for (const auto title : { 200U, 200U, 0U })
    {
        const auto result = SelectPlayerTitle(session, title);
        REQUIRE(result.status == PlayerTitleSelectionStatus::Applied);
        CHECK(result.currentTitle == title);
        CHECK(session.character->currentTitle == title);
        CHECK(fixture.StoredTitle() == title);
        const auto reloaded = LoadCharacterCore(session.character->id);
        REQUIRE(reloaded.Succeeded());
        CHECK(reloaded.character->currentTitle == title);
    }
    CHECK(sawOldLiveAtCommit);
    const auto writes = fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql);
    REQUIRE(writes.size() == 2);
    CHECK(fixture.dbInterface.db.ParamAt<std::uint32_t>(writes[0], 0) == 200U);
    CHECK(fixture.dbInterface.db.ParamAt<std::uint32_t>(writes[0], 1) == session.character->id);
    CHECK(fixture.dbInterface.db.ParamAt<std::uint32_t>(writes[1], 0) == 0U);
}

TEST_CASE("Selecting an unavailable title is refused and keeps the saved title", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    const auto   cleared = SelectPlayerTitle(fixture.session, 201U);
    CHECK(cleared.status == PlayerTitleSelectionStatus::Refused);
    CHECK(cleared.currentTitle == 0U);
    CHECK(fixture.session.character->currentTitle == 0U);
    CHECK(fixture.StoredTitle() == 0U);
    REQUIRE(SelectPlayerTitle(fixture.session, 200U).status == PlayerTitleSelectionStatus::Applied);
    for (const auto title : { 201U, 821U, 0xFFFFFFFFU })
    {
        const auto result = SelectPlayerTitle(fixture.session, title);
        CHECK(result.status == PlayerTitleSelectionStatus::Refused);
        CHECK(result.currentTitle == 200U);
        CHECK(fixture.session.character->currentTitle == 200U);
        CHECK(fixture.StoredTitle() == 200U);
    }
    CHECK(fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size() == 1);
}

TEST_CASE("A listed achievement makes its parent's title selectable once collected", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    CHECK(SelectPlayerTitle(fixture.session, 400U).status == PlayerTitleSelectionStatus::Refused);
    REQUIRE(bahamut::db::PreparedStmt(
        "INSERT INTO chara_achievements (character_id, achievement_id, completed_at, progress) VALUES (?, 226, 1, 1)",
        fixture.session.character->id));
    CHECK(SelectPlayerTitle(fixture.session, 400U).status == PlayerTitleSelectionStatus::Refused);
    REQUIRE(bahamut::db::PreparedStmt(
        "UPDATE chara_achievements SET title_claimed_at = 1 WHERE character_id = ? AND achievement_id = 226",
        fixture.session.character->id));
    CHECK(SelectPlayerTitle(fixture.session, 400U).status == PlayerTitleSelectionStatus::Applied);
    CHECK(fixture.StoredTitle() == 400U);
}

TEST_CASE("Titles completed before title claims stay selected and selectable", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    const auto   id = fixture.session.character->id;
    // 106 was never selected. 226 holds the stored title 400.
    REQUIRE(bahamut::db::PreparedStmt(
        "INSERT INTO chara_achievements (character_id, achievement_id, completed_at, progress) VALUES (?, 106, 1, 1), (?, 226, 1, 1)",
        id,
        id));
    REQUIRE(bahamut::db::PreparedStmt(std::string(kSaveSelectedPlayerTitleSql), 400U, id));
    // The row update of tools/migrations/033_achievement_title_claims.py, on this character.
    REQUIRE(bahamut::db::PreparedStmt(
        "UPDATE chara_achievements SET title_claimed_at = UNIX_TIMESTAMP() "
        "WHERE completed_at IS NOT NULL AND title_claimed_at IS NULL AND character_id = ?",
        id));
    REQUIRE(NormalizeLoadedPlayerTitle(*fixture.session.character).Succeeded());
    CHECK(fixture.session.character->currentTitle == 400U);
    CHECK(fixture.StoredTitle() == 400U);
    CHECK(SelectPlayerTitle(fixture.session, 200U).status == PlayerTitleSelectionStatus::Applied);
}

TEST_CASE("A failed title save holds selection until a reload recovers it", "[map][database][player-title-selection]")
{
    const bool   lostSaveReply = GENERATE(false, true);
    TitleFixture fixture;
    auto&        session = fixture.session;
    REQUIRE(SelectPlayerTitle(session, 200U).status == PlayerTitleSelectionStatus::Applied);
    if (lostSaveReply)
    {
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
    }
    else
    {
        fixture.dbInterface.db.onFailureOnce(std::string(kSaveSelectedPlayerTitleSql), 1064U);
    }
    const auto failed = SelectPlayerTitle(session, 0U);
    CHECK(failed.status == PlayerTitleSelectionStatus::PersistenceFailed);
    CHECK_FALSE(failed.currentTitle.has_value());
    CHECK(session.character->currentTitle == 200U);
    CHECK(fixture.StoredTitle() == (lostSaveReply ? 0U : 200U));
    const auto calls = fixture.dbInterface.db.calls().size();
    CHECK(SelectPlayerTitle(session, 201U).status == PlayerTitleSelectionStatus::Held);
    CHECK(fixture.dbInterface.db.calls().size() == calls);
    fixture.dbInterface.db.onFailureOnce(std::string(kLoadSelectedPlayerTitleSql), 1064U);
    CHECK(RecoverPlayerTitleSelection(session).status == PlayerTitleSelectionStatus::PersistenceFailed);
    CHECK(session.character->currentTitle == 200U);
    CHECK(session.playerTitleSelectionHeld);
    const auto recovered = RecoverPlayerTitleSelection(session);
    REQUIRE(recovered.status == PlayerTitleSelectionStatus::Applied);
    CHECK(recovered.currentTitle == (lostSaveReply ? 0U : 200U));
    CHECK(session.character->currentTitle == (lostSaveReply ? 0U : 200U));
    CHECK_FALSE(session.playerTitleSelectionHeld);
    CHECK(SelectPlayerTitle(session, 200U).status == PlayerTitleSelectionStatus::Applied);
    const auto reloaded = LoadCharacterCore(session.character->id);
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->currentTitle == 200U);
}

TEST_CASE("Login clears an invalid saved title", "[map][database][player-title-selection]")
{
    TitleFixture fixture;
    const auto   saved = GENERATE(821U, 201U, 200U);
    REQUIRE(bahamut::db::PreparedStmt(std::string(kSaveSelectedPlayerTitleSql), saved, fixture.session.character->id));
    const auto writesBeforeLogin = fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size();
    const auto expected          = saved == 200U ? 200U : 0U;
    const auto id                = fixture.session.character->id;
    const auto loaded            = fixture.registry.ApplySessionBegin({ id, true }, MakeZoneRegistry());
    REQUIRE(loaded.Succeeded());
    REQUIRE(fixture.registry.GetSession(id));
    CHECK(fixture.registry.GetSession(id)->character->currentTitle == expected);
    CHECK(fixture.StoredTitle() == expected);
    if (saved == 200U)
    {
        CHECK(fixture.dbInterface.db.callsMatching(kSaveSelectedPlayerTitleSql).size() == writesBeforeLogin);
    }
    const auto reloaded = LoadCharacterCore(fixture.session.character->id);
    REQUIRE(reloaded.Succeeded());
    CHECK(reloaded.character->currentTitle == expected);
    CHECK(fixture.StoredTitle() == expected);
}

TEST_CASE("A failed clear of an invalid saved title fails login until a retry clears it", "[map][database][player-title-selection]")
{
    const bool   lostSaveReply = GENERATE(false, true);
    TitleFixture fixture;
    REQUIRE(bahamut::db::PreparedStmt(std::string(kSaveSelectedPlayerTitleSql), 821U, fixture.session.character->id));
    if (lostSaveReply)
    {
        fixture.dbInterface.db.onNextRealQuery(std::string(kSaveSelectedPlayerTitleSql), [&]
                                               {
                                                   fixture.dbInterface.db.onNextCommit([]
                                                                                       {
                                                                                       },
                                                                                       true);
                                               });
    }
    else
    {
        fixture.dbInterface.db.onFailureOnce(std::string(kSaveSelectedPlayerTitleSql), 1064U);
    }
    const auto id     = fixture.session.character->id;
    const auto failed = fixture.registry.ApplySessionBegin({ id, true }, MakeZoneRegistry());
    CHECK_FALSE(failed.Succeeded());
    CHECK_FALSE(fixture.registry.Contains(id));
    CHECK(fixture.StoredTitle() == (lostSaveReply ? 0U : 821U));
    const auto retried = fixture.registry.ApplySessionBegin({ id, true }, MakeZoneRegistry());
    REQUIRE(retried.Succeeded());
    REQUIRE(fixture.registry.GetSession(id));
    CHECK(fixture.registry.GetSession(id)->character->currentTitle == 0U);
    CHECK(fixture.StoredTitle() == 0U);
}

} // namespace
