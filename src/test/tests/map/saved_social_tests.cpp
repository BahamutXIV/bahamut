#include "map_runtime_tests_common.h"
#include "social/character_social.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedKeyedFakeDatabase;

constexpr std::string_view kInsertFriend =
    "INSERT INTO chara_friend_list (character_id, slot, name, target_character_id) VALUES (?, ?, ?, ?)";
constexpr std::string_view kInsertBlacklist =
    "INSERT INTO chara_blacklist (character_id, slot, name, target_character_id) VALUES (?, ?, ?, ?)";
constexpr std::string_view kRemoveFriend =
    "DELETE FROM chara_friend_list WHERE character_id = ? AND slot = ?";
constexpr std::string_view kRemoveBlacklist =
    "DELETE FROM chara_blacklist WHERE character_id = ? AND slot = ?";

std::optional<bahamut::protocol::SubPacket> BuildAddRemoveSocialPacket(
    std::uint32_t                      sessionId,
    bahamut::protocol::MapClientOpcode opcode,
    std::string_view                   name,
    std::string_view                   postNulBytes = {})
{
    bahamut::protocol::ByteWriter payload(bahamut::protocol::map::kSocialNameSize);
    if (!WriteString(payload, name))
    {
        return std::nullopt;
    }
    if (!postNulBytes.empty() && (!payload.WriteUInt8(0) || !WriteString(payload, postNulBytes)))
    {
        return std::nullopt;
    }
    while (payload.Size() < bahamut::protocol::map::kSocialNameSize)
    {
        if (!payload.WriteUInt8(0))
        {
            return std::nullopt;
        }
    }
    return bahamut::protocol::MakeGameMessageSubPacket(static_cast<std::uint16_t>(opcode), sessionId, payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildBlacklistRequestPacket(std::uint32_t                sessionId,
                                                                        std::optional<std::uint32_t> offset = std::nullopt)
{
    bahamut::protocol::ByteWriter payload(sizeof(std::uint32_t));
    if (offset.has_value() && !payload.WriteUInt32(*offset))
    {
        return std::nullopt;
    }
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::BlacklistRequest), sessionId, payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildFriendlistRequestPacket(std::uint32_t sessionId, std::uint32_t offset = 0)
{
    bahamut::protocol::ByteWriter payload(bahamut::protocol::map::kFriendlistRequestPayloadSize);
    if (!payload.WriteUInt32(offset) || !payload.WriteUInt32(0))
    {
        return std::nullopt;
    }
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendlistRequest), sessionId, payload.Bytes());
}

std::optional<bahamut::protocol::SubPacket> BuildFriendStatusRequestPacket(std::uint32_t sessionId)
{
    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendStatusRequest), sessionId, {});
}

void SetRows(ScopedKeyedFakeDatabase& repository, bool friends, std::vector<Row> rows = {})
{
    repository.db.onSelect(std::string(friends ? bahamut::social::kLoadFriendsSql : bahamut::social::kLoadBlacklistSql),
                           { "id", "slot", "name", "target_character_id" },
                           std::move(rows));
}

bool IsSuccess(const bahamut::protocol::SubPacket& packet, bool friends)
{
    return packet.payload.at(friends ? bahamut::protocol::map::kFriendlistIdSize + 1 : 0) != 0;
}

} // namespace

TEST_CASE("saved social loads retain every row before the wire projection", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    std::vector<Row>        friends;
    std::vector<Row>        blacklist;
    const std::string       unresolvedName(100, 'u');
    for (std::uint64_t i = 0; i < 52; ++i)
    {
        const auto name   = i == 51 ? unresolvedName : "Saved" + std::to_string(i);
        const auto target = i == 51 ? bahamut::db::testing::Cell(std::monostate{})
                                    : bahamut::db::testing::Cell(std::uint64_t(5000 + i));
        friends.push_back({ std::uint64_t(101 + i), std::uint64_t(3 + i * 2), name, target });
        blacklist.push_back({ std::uint64_t(3 + i * 2), std::uint64_t(3 + i * 2), name, target });
    }
    SetRows(repository, true, friends);
    SetRows(repository, false, blacklist);
    const auto friendPacket    = BuildFriendlistRequestPacket(0x100);
    const auto blacklistPacket = BuildBlacklistRequestPacket(0x100);
    REQUIRE(friendPacket.has_value());
    REQUIRE(blacklistPacket.has_value());
    const auto friendPlan    = registry.ApplyFriendlistRequest(*friendPacket);
    const auto blacklistPlan = registry.ApplyBlacklistRequest(*blacklistPacket);
    REQUIRE(friendPlan.Succeeded());
    REQUIRE(blacklistPlan.Succeeded());
    REQUIRE(friendPlan.clientSends.size() == 1);
    REQUIRE(blacklistPlan.clientSends.size() == 1);
    CHECK(ReadUInt32At(friendPlan.clientSends[0].payload, bahamut::protocol::map::kSendFriendlistCountOffset) == bahamut::protocol::map::kSendFriendlistMaxNames);
    CHECK(ReadUInt32At(blacklistPlan.clientSends[0].payload, bahamut::protocol::map::kSendBlacklistCountOffset) == 50);
    const auto* session = registry.GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->friendlistEntries.size() == 52);
    REQUIRE(session->blacklistEntries.size() == 52);
    CHECK(session->friendlistEntries[0].id == 101);
    CHECK(session->friendlistEntries[0].targetCharacterId == 5000);
    CHECK(session->friendlistEntries[0].slot == 3);
    CHECK(session->friendlistEntries.back().slot == 105);
    CHECK(session->friendlistEntries.back().name == unresolvedName);
    CHECK_FALSE(session->friendlistEntries.back().targetCharacterId.has_value());
    CHECK(session->blacklistEntries.back().name == unresolvedName);
    for (const auto& call : repository.db.calls)
    {
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(call.params.at(0)) == character.CharacterId());
    }
}

TEST_CASE("social list requests select the page at the requested offset", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    std::vector<Row>        friends;
    std::vector<Row>        blacklist;
    for (std::uint64_t i = 0; i < 52; ++i)
    {
        const auto name = "Saved" + std::to_string(i);
        friends.push_back({ std::uint64_t(101 + i), std::uint64_t(3 + i * 2), name, bahamut::db::testing::Cell(std::uint64_t(5000 + i)) });
        blacklist.push_back({ std::uint64_t(3 + i * 2), std::uint64_t(3 + i * 2), name, bahamut::db::testing::Cell(std::uint64_t(5000 + i)) });
    }
    SetRows(repository, true, friends);
    SetRows(repository, false, blacklist);

    const auto nameAt = [](const bahamut::protocol::SubPacket& packet, std::size_t position, std::size_t length)
    {
        return std::string(packet.payload.begin() + static_cast<std::ptrdiff_t>(position),
                           packet.payload.begin() + static_cast<std::ptrdiff_t>(position + length));
    };

    for (const std::uint32_t offset : { 0u, 50u, 52u, 60u })
    {
        INFO(offset);
        const std::size_t expected         = offset >= 52 ? 0 : std::min<std::size_t>(50, 52 - offset);
        const std::size_t friendExpected   = offset >= 52 ? 0 : std::min<std::size_t>(bahamut::protocol::map::kSendFriendlistMaxNames, 52 - offset);
        const auto        friendRequest    = BuildFriendlistRequestPacket(0x100, offset);
        const auto        blacklistRequest = BuildBlacklistRequestPacket(0x100, offset);
        REQUIRE(friendRequest.has_value());
        REQUIRE(blacklistRequest.has_value());
        const auto friendPlan    = registry.ApplyFriendlistRequest(*friendRequest);
        const auto blacklistPlan = registry.ApplyBlacklistRequest(*blacklistRequest);
        REQUIRE(friendPlan.Succeeded());
        REQUIRE(blacklistPlan.Succeeded());
        REQUIRE(friendPlan.clientSends.size() == 1);
        REQUIRE(blacklistPlan.clientSends.size() == 1);
        CHECK(ReadUInt32At(friendPlan.clientSends[0].payload, bahamut::protocol::map::kSendFriendlistCountOffset) == friendExpected);
        CHECK(ReadUInt32At(blacklistPlan.clientSends[0].payload, bahamut::protocol::map::kSendBlacklistCountOffset) == expected);
        const std::size_t friendNext = offset + friendExpected < 52 ? offset + friendExpected : 0;
        const std::size_t listNext   = offset + expected < 52 ? offset + expected : 0;
        CHECK(ReadUInt32At(friendPlan.clientSends[0].payload, 0) == friendNext);
        CHECK(ReadUInt32At(blacklistPlan.clientSends[0].payload, 0) == listNext);
        if (expected > 0)
        {
            const std::string first = "Saved" + std::to_string(offset);
            CHECK(nameAt(friendPlan.clientSends[0], bahamut::protocol::map::kSendFriendlistEntriesOffset, first.size()) == first);
            CHECK(nameAt(blacklistPlan.clientSends[0], bahamut::protocol::map::kSendBlacklistNamesOffset, first.size()) == first);
        }
        if (offset == 50)
        {
            const std::string second = "Saved51";
            CHECK(nameAt(blacklistPlan.clientSends[0],
                         bahamut::protocol::map::kSendBlacklistNamesOffset + bahamut::protocol::map::kSocialNameSize,
                         second.size()) == second);
        }
    }

    // A blacklist request without a body still sends the first page.
    const auto bare = BuildBlacklistRequestPacket(0x100);
    REQUIRE(bare.has_value());
    const auto barePlan = registry.ApplyBlacklistRequest(*bare);
    REQUIRE(barePlan.Succeeded());
    CHECK(ReadUInt32At(barePlan.clientSends[0].payload, bahamut::protocol::map::kSendBlacklistCountOffset) == 50);
}

TEST_CASE("social save and removal failures publish no success or World change", "[map][social][saved-social]")
{
    for (const bool friends : { false, true })
    {
        for (const bool commitFailure : { false, true })
        {
            INFO(friends);
            INFO(commitFailure);
            auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
            auto                              zones     = MakeZoneRegistry();
            bahamut::map::MapSessionContainer registry;
            REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
            ScopedKeyedFakeDatabase repository;
            SetRows(repository, friends);
            repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql),
                                   { "id", "name" },
                                   { Row{ std::uint64_t(5000), std::string("SavedTarget") } });
            const auto insertSql = std::string(friends ? kInsertFriend : kInsertBlacklist);
            if (commitFailure)
            {
                repository.db.onUpdate(insertSql, 1);
                repository.db.onFailure("COMMIT", 1);
            }
            else
            {
                repository.db.onFailure(insertSql, 1);
            }
            repository.db.onSelect("SELECT LAST_INSERT_ID() AS id", { "id" }, { Row{ std::uint64_t(101) } });
            const auto packet = BuildAddRemoveSocialPacket(0x100, friends ? bahamut::protocol::MapClientOpcode::AddFriendlist : bahamut::protocol::MapClientOpcode::AddBlacklist, "SavedTarget");
            REQUIRE(packet.has_value());
            const auto plan = friends ? registry.ApplyAddFriendlist(*packet) : registry.ApplyAddBlacklist(*packet);
            REQUIRE(plan.Succeeded());
            REQUIRE(plan.clientSends.size() == 1);
            CHECK_FALSE(IsSuccess(plan.clientSends[0], friends));
            CHECK(plan.backendSends.empty());
            const auto* session = registry.GetSession(0x100);
            REQUIRE(session != nullptr);
            CHECK(session->friendlistEntries.empty());
            CHECK(session->blacklistEntries.empty());
            CHECK(std::any_of(repository.db.calls.begin(), repository.db.calls.end(), [](const auto& call)
                              {
                                  return call.query == "ROLLBACK";
                              }));

            // A failed removal retains the loaded saved row and its identity.
            auto* mutableSession             = registry.GetSession(0x100);
            mutableSession->friendlistLoaded = false;
            mutableSession->blacklistLoaded  = false;
            SetRows(repository, friends, { Row{ std::uint64_t(101), std::uint64_t(9), std::string("SavedTarget"), std::uint64_t(5000) } });
            const auto removeSql = std::string(friends ? kRemoveFriend : kRemoveBlacklist);
            if (commitFailure)
            {
                repository.db.onUpdate(removeSql, 1);
            }
            else
            {
                repository.db.onFailure(removeSql, 1);
            }
            const auto remove = BuildAddRemoveSocialPacket(0x100, friends ? bahamut::protocol::MapClientOpcode::RemoveFriendlist : bahamut::protocol::MapClientOpcode::RemoveBlacklist, "SavedTarget");
            REQUIRE(remove.has_value());
            const auto removed = friends ? registry.ApplyRemoveFriendlist(*remove) : registry.ApplyRemoveBlacklist(*remove);
            REQUIRE(removed.clientSends.size() == 1);
            CHECK(removed.clientSends[0].payload[0] == 0);
            CHECK(removed.backendSends.empty());
            CHECK((friends ? session->friendlistEntries.size() : session->blacklistEntries.size()) == 1);
            const auto call = std::find_if(repository.db.calls.begin(), repository.db.calls.end(), [&](const auto& candidate)
                                           {
                                               return candidate.query == removeSql;
                                           });
            REQUIRE(call != repository.db.calls.end());
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(call->params[0]) == character.CharacterId());
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(call->params[1]) == 9);
        }
    }
}

TEST_CASE("social replies name the stored entry the client holds", "[map][social][saved-social]")
{
    for (const bool friends : { false, true })
    {
        INFO(friends);
        auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
        auto                              zones     = MakeZoneRegistry();
        bahamut::map::MapSessionContainer registry;
        REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
        ScopedKeyedFakeDatabase repository;
        SetRows(repository, friends, { Row{ std::uint64_t(101), std::uint64_t(9), std::string("SavedTarget"), std::uint64_t(5000) } });
        repository.db.onUpdate(std::string(friends ? kRemoveFriend : kRemoveBlacklist), 1);
        const auto opcode     = friends ? bahamut::protocol::MapClientOpcode::RemoveFriendlist : bahamut::protocol::MapClientOpcode::RemoveBlacklist;
        const auto removeName = [&](const std::string& typed)
        {
            const auto remove = BuildAddRemoveSocialPacket(0x100, opcode, typed);
            REQUIRE(remove.has_value());
            const auto plan = friends ? registry.ApplyRemoveFriendlist(*remove) : registry.ApplyRemoveBlacklist(*remove);
            REQUIRE(plan.clientSends.size() == 1);
            const auto& payload = plan.clientSends[0].payload;
            return std::pair{ payload.at(0), std::string(reinterpret_cast<const char*>(payload.data()) + 1) };
        };

        CHECK(removeName("Nobody") == std::pair{ std::uint8_t{ 0 }, std::string("Nobody") });
        CHECK(removeName("savedtarget") == std::pair{ std::uint8_t{ 1 }, std::string("SavedTarget") });
    }
}

TEST_CASE("friend status pages from the requested offset", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    std::vector<Row>        friends;
    for (std::uint64_t i = 0; i < 105; ++i)
    {
        friends.push_back({ std::uint64_t(101 + i), std::uint64_t(3 + i), "Saved" + std::to_string(i), std::uint64_t(5000 + i) });
    }
    SetRows(repository, true, friends);

    for (const std::uint32_t offset : { 0u, 101u })
    {
        INFO(offset);
        bahamut::protocol::ByteWriter body(sizeof(std::uint32_t));
        REQUIRE(body.WriteUInt32(offset));
        const auto request = bahamut::protocol::MakeGameMessageSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::FriendStatusRequest), 0x100, body.Bytes());
        REQUIRE(request.has_value());
        const auto pending  = registry.ApplyFriendStatusRequest(*request);
        const auto presence = std::get<bahamut::ipc::SocialPresenceRequest>(pending.backendSends.at(0));
        const auto reply    = registry.ApplySocialPresenceResult(
            { 0x100, presence.sessionGeneration, presence.requestId, std::vector<std::uint8_t>(105, 0) });
        REQUIRE(reply.clientSends.size() == 1);
        const auto& payload = reply.clientSends[0].payload;
        CHECK(ReadUInt32At(payload, 0) == (offset == 0 ? 101U : 0U));
        CHECK(ReadUInt32At(payload, bahamut::protocol::map::kFriendStatusCountOffset) == (offset == 0 ? 101U : 4U));
        CHECK(ReadUInt64At(payload, bahamut::protocol::map::kFriendStatusEntriesOffset) == 101U + offset);
    }
}

TEST_CASE("blacklist add names the stored entry and refuses a second case", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    SetRows(repository, false);
    repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql),
                           { "id", "name" },
                           { Row{ std::uint64_t(5000), std::string("SavedTarget") } });
    repository.db.onUpdate(std::string(kInsertBlacklist), 1);
    repository.db.onSelect("SELECT LAST_INSERT_ID() AS id", { "id" }, { Row{ std::uint64_t(101) } });

    const auto add = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddBlacklist, "savedtarget");
    REQUIRE(add.has_value());
    const auto stored = bahamut::protocol::map::BuildBlacklistAddedPacket(0x100, true, "SavedTarget");
    const auto listed = bahamut::protocol::map::BuildBlacklistAddedPacket(0x100, false, "savedtarget");
    REQUIRE(stored.has_value());
    REQUIRE(listed.has_value());
    CHECK(registry.ApplyAddBlacklist(*add).clientSends.at(0).payload == stored->payload);
    CHECK(registry.ApplyAddBlacklist(*add).clientSends.at(0).payload == listed->payload);
    CHECK(registry.GetSession(0x100)->blacklistEntries.size() == 1);
}

TEST_CASE("the status sent with a friend add names no next page", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    std::vector<Row>        friends;
    for (std::uint64_t i = 0; i < 105; ++i)
    {
        friends.push_back({ std::uint64_t(101 + i), std::uint64_t(3 + i), "Saved" + std::to_string(i), std::uint64_t(5000 + i) });
    }
    SetRows(repository, true, friends);
    repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql),
                           { "id", "name" },
                           { Row{ std::uint64_t(9000), std::string("SavedTarget") } });
    repository.db.onUpdate(std::string(kInsertFriend), 1);
    repository.db.onSelect("SELECT LAST_INSERT_ID() AS id", { "id" }, { Row{ std::uint64_t(900) } });

    const auto add = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddFriendlist, "SavedTarget");
    REQUIRE(add.has_value());
    const auto added    = registry.ApplyAddFriendlist(*add);
    const auto presence = std::get<bahamut::ipc::SocialPresenceRequest>(added.backendSends.at(0));
    const auto reply    = registry.ApplySocialPresenceResult(
        { 0x100, presence.sessionGeneration, presence.requestId, std::vector<std::uint8_t>(presence.targetCharacterIds.size(), 0) });
    REQUIRE(reply.clientSends.size() == 2);
    CHECK(HasOpcode(reply.clientSends[1], bahamut::protocol::MapServerOpcode::FriendStatus));
    CHECK(ReadUInt32At(reply.clientSends[1].payload, 0) == 0);
}

TEST_CASE("friend replies use opaque saved IDs and reject removed or stale requests", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    bahamut::ipc::PeerNonce           peerNonce{};
    peerNonce[0] = 1;
    const bahamut::ipc::IpcScope scope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 2, peerNonce };
    REQUIRE(registry.ApplySessionBegin({ 0x100, true, 0, 77 }, zones, {}, scope).Succeeded());
    ScopedKeyedFakeDatabase repository;
    SetRows(repository, true);
    repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql),
                           { "id", "name" },
                           { Row{ std::uint64_t(5000), std::string("SavedTarget") } });
    repository.db.onUpdate(std::string(kInsertFriend), 1);
    repository.db.onSelect("SELECT LAST_INSERT_ID() AS id", { "id" }, { Row{ std::uint64_t(101) } });
    repository.db.onUpdate(std::string(kRemoveFriend), 1);
    const auto packet = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddFriendlist, "SavedTarget");
    REQUIRE(packet.has_value());
    const auto added = registry.ApplyAddFriendlist(*packet);
    CHECK(added.clientSends.empty());
    REQUIRE(added.backendSends.size() == 1);
    REQUIRE(added.scopedBackendSends.size() == 1);
    CHECK(added.scopedBackendSends[0].scope == scope);
    const auto request = std::get<bahamut::ipc::SocialPresenceRequest>(added.backendSends[0]);
    REQUIRE(request.targetCharacterIds == std::vector<std::uint32_t>{ 5000 });
    const auto commit = std::find_if(repository.db.calls.begin(), repository.db.calls.end(), [](const auto& call)
                                     {
                                         return call.query == "COMMIT";
                                     });
    REQUIRE(commit != repository.db.calls.end());
    const auto duplicate = registry.ApplyAddFriendlist(*packet);
    REQUIRE(duplicate.backendSends.size() == 1);
    REQUIRE(duplicate.scopedBackendSends.size() == 1);
    CHECK(duplicate.scopedBackendSends[0].scope == scope);
    const auto duplicateRequest = std::get<bahamut::ipc::SocialPresenceRequest>(duplicate.backendSends[0]);
    const auto reply            = registry.ApplySocialPresenceResult({ 0x100, request.sessionGeneration, request.requestId, { 1 } });
    REQUIRE(reply.clientSends.size() == 2);
    CHECK(reply.scope == scope);
    CHECK(ReadUInt64At(reply.clientSends[0].payload, 0) == 101);
    CHECK(reply.clientSends[0].payload[8] == 1);
    CHECK(ReadUInt64At(reply.clientSends[1].payload, bahamut::protocol::map::kFriendStatusEntriesOffset) == 101);
    CHECK(registry.ApplySocialPresenceResult({ 0x100, duplicateRequest.sessionGeneration, duplicateRequest.requestId, { 1 } }).clientSends.size() == 2);
    CHECK(registry.ApplySocialPresenceResult({ 0x100, request.sessionGeneration, request.requestId, { 1 } }).clientSends.empty());
    const auto statusPacket = BuildFriendStatusRequestPacket(0x100);
    REQUIRE(statusPacket.has_value());
    const auto pending = registry.ApplyFriendStatusRequest(*statusPacket);
    REQUIRE(pending.scopedBackendSends.size() == 1);
    CHECK(pending.scopedBackendSends[0].scope == scope);
    const auto later  = std::get<bahamut::ipc::SocialPresenceRequest>(pending.backendSends.at(0));
    const auto remove = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::RemoveFriendlist, "SavedTarget");
    REQUIRE(remove.has_value());
    CHECK(registry.ApplyRemoveFriendlist(*remove).clientSends[0].payload[0] == 1);
    CHECK(registry.ApplySocialPresenceResult({ 0x100, later.sessionGeneration, later.requestId, { 1 } }).clientSends.empty());
}

TEST_CASE("removing another friend preserves a correlated saved add acknowledgement", "[map][social][saved-social]")
{
    for (const bool removeAdded : { false, true })
    {
        INFO(removeAdded);
        auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
        auto                              zones     = MakeZoneRegistry();
        bahamut::map::MapSessionContainer registry;
        REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
        ScopedKeyedFakeDatabase repository;
        SetRows(repository, true, { Row{ std::uint64_t(100), std::uint64_t(3), std::string("ExistingFriend"), std::uint64_t(4000) } });
        repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql),
                               { "id", "name" },
                               { Row{ std::uint64_t(5000), std::string("SavedTarget") } });
        repository.db.onUpdate(std::string(kInsertFriend), 1);
        repository.db.onSelect("SELECT LAST_INSERT_ID() AS id", { "id" }, { Row{ std::uint64_t(101) } });
        repository.db.onUpdate(std::string(kRemoveFriend), 1);
        const auto add = BuildAddRemoveSocialPacket(0x100,
                                                    bahamut::protocol::MapClientOpcode::AddFriendlist,
                                                    "SavedTarget");
        REQUIRE(add.has_value());
        const auto added = registry.ApplyAddFriendlist(*add);
        REQUIRE(added.backendSends.size() == 1);
        const auto request = std::get<bahamut::ipc::SocialPresenceRequest>(added.backendSends[0]);
        REQUIRE(request.targetCharacterIds == std::vector<std::uint32_t>{ 4000, 5000 });
        const auto remove = BuildAddRemoveSocialPacket(0x100,
                                                       bahamut::protocol::MapClientOpcode::RemoveFriendlist,
                                                       removeAdded ? "SavedTarget" : "ExistingFriend");
        REQUIRE(remove.has_value());
        REQUIRE(registry.ApplyRemoveFriendlist(*remove).clientSends.at(0).payload.at(0) == 1);
        const auto reply = registry.ApplySocialPresenceResult({ 0x100, request.sessionGeneration, request.requestId, { 0, 1 } });
        REQUIRE(reply.Succeeded());
        REQUIRE(reply.clientSends.size() == (removeAdded ? 1 : 2));
        if (!removeAdded)
        {
            CHECK(HasOpcode(reply.clientSends[0], bahamut::protocol::MapServerOpcode::FriendlistAdded));
            CHECK(IsSuccess(reply.clientSends[0], true));
            CHECK(ReadUInt64At(reply.clientSends[0].payload, 0) == 101);
            CHECK(reply.clientSends[0].payload[8] == 1);
        }
        const auto& status = reply.clientSends.back();
        CHECK(HasOpcode(status, bahamut::protocol::MapServerOpcode::FriendStatus));
        CHECK(ReadUInt64At(status.payload, bahamut::protocol::map::kFriendStatusEntriesOffset) ==
              (removeAdded ? 100 : 101));
        CHECK(registry.ApplySocialPresenceResult({ 0x100, request.sessionGeneration, request.requestId, { 0, 1 } }).clientSends.empty());
        CHECK(registry.GetSession(0x100)->friendlistEntries.size() == 1);
    }
}

TEST_CASE("missing social targets and failed loads remain empty", "[map][social][saved-social]")
{
    auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
    auto                              zones     = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    ScopedKeyedFakeDatabase repository;
    repository.db.onFailure(std::string(bahamut::social::kLoadFriendsSql), 1);
    const auto list = BuildFriendlistRequestPacket(0x100);
    REQUIRE(list.has_value());
    CHECK_FALSE(registry.ApplyFriendlistRequest(*list).Succeeded());
    CHECK_FALSE(registry.GetSession(0x100)->friendlistLoaded);
    SetRows(repository, true);
    repository.db.onSelect(std::string(bahamut::social::kResolveTargetSql), { "id", "name" });
    const auto add = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddFriendlist, "MissingTarget");
    REQUIRE(add.has_value());
    const auto result = registry.ApplyAddFriendlist(*add);
    REQUIRE(result.clientSends.size() == 1);
    CHECK_FALSE(IsSuccess(result.clientSends[0], true));
    CHECK(result.backendSends.empty());
    const auto empty = registry.ApplyFriendlistRequest(*list);
    REQUIRE(empty.clientSends.size() == 1);
    CHECK(ReadUInt32At(empty.clientSends[0].payload, bahamut::protocol::map::kSendFriendlistCountOffset) == 0);
    CHECK(std::none_of(repository.db.calls.begin(), repository.db.calls.end(), [](const auto& call)
                       {
                           return call.query == kInsertFriend;
                       }));
}

TEST_CASE("saved friends and multiple blacklist rows survive owner relog", "[map][social][saved-social]")
{
    auto owner           = bahamut::test::TestChar::Create(MakeCharacter());
    auto targetCharacter = MakeCharacter();
    targetCharacter.id   = 0x41001;
    targetCharacter.name = "SavedTarget";
    auto target          = bahamut::test::TestChar::Create(targetCharacter);
    auto otherCharacter  = MakeCharacter();
    otherCharacter.id    = 0x200;
    otherCharacter.name  = "OtherOwner";
    auto other           = bahamut::test::TestChar::Create(otherCharacter);
    REQUIRE(bahamut::db::PreparedStmt(std::string(
                                          "UPDATE chara target JOIN chara owner ON owner.id = ? SET target.server_id = owner.server_id WHERE target.id = ?"),
                                      owner.CharacterId(),
                                      target.CharacterId()) != nullptr);
    REQUIRE(bahamut::db::PreparedStmt(std::string(
                                          "UPDATE chara target JOIN chara owner ON owner.id = ? SET target.server_id = owner.server_id WHERE target.id = ?"),
                                      owner.CharacterId(),
                                      other.CharacterId()) != nullptr);
    auto                              zones = MakeZoneRegistry();
    bahamut::map::MapSessionContainer registry;
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    REQUIRE(registry.ApplySessionBegin({ 0x200, true }, zones).Succeeded());
    const auto friendAdd     = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddFriendlist, "savedtarget");
    const auto blockedTarget = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddBlacklist, "SavedTarget");
    const auto blockedOther  = BuildAddRemoveSocialPacket(0x100, bahamut::protocol::MapClientOpcode::AddBlacklist, "OtherOwner");
    REQUIRE(friendAdd.has_value());
    REQUIRE(blockedTarget.has_value());
    REQUIRE(blockedOther.has_value());
    REQUIRE(registry.ApplyAddFriendlist(*friendAdd).backendSends.size() == 1);
    const auto blockedTargetResult = registry.ApplyAddBlacklist(*blockedTarget);
    const auto blockedOtherResult  = registry.ApplyAddBlacklist(*blockedOther);
    REQUIRE(blockedTargetResult.clientSends.size() == 1);
    REQUIRE(blockedOtherResult.clientSends.size() == 1);
    CHECK(blockedTargetResult.clientSends[0].payload[0] == 1);
    CHECK(blockedOtherResult.clientSends[0].payload[0] == 1);
    CHECK(blockedTargetResult.backendSends.empty());
    CHECK(blockedOtherResult.backendSends.empty());
    const auto savedId = registry.GetSession(0x100)->friendlistEntries[0].id;
    CHECK(savedId != target.CharacterId());
    CHECK(registry.GetSession(0x100)->friendlistEntries[0].targetCharacterId == target.CharacterId());
    REQUIRE(registry.ApplySessionEnd({ 0x100, MakeDestination(0) }).Succeeded());
    REQUIRE(registry.ApplySessionBegin({ 0x100, true }, zones).Succeeded());
    const auto friendList = BuildFriendlistRequestPacket(0x100);
    const auto blacklist  = BuildBlacklistRequestPacket(0x100);
    const auto otherList  = BuildFriendlistRequestPacket(0x200);
    REQUIRE(friendList.has_value());
    REQUIRE(blacklist.has_value());
    REQUIRE(otherList.has_value());
    REQUIRE(registry.ApplyFriendlistRequest(*friendList).Succeeded());
    REQUIRE(registry.ApplyBlacklistRequest(*blacklist).Succeeded());
    CHECK(registry.GetSession(0x100)->friendlistEntries[0].id == savedId);
    CHECK(registry.GetSession(0x100)->blacklistEntries.size() == 2);
    const auto isolated = registry.ApplyFriendlistRequest(*otherList);
    REQUIRE(isolated.clientSends.size() == 1);
    CHECK(ReadUInt32At(isolated.clientSends[0].payload, bahamut::protocol::map::kSendFriendlistCountOffset) == 0);
}

TEST_CASE("social removal decodes the name up to the first NUL and deletes the saved row", "[map][social][saved-social]")
{
    for (const bool friends : { true, false })
    {
        auto                              character = bahamut::test::TestChar::Create(MakeCharacter());
        auto                              zones     = MakeZoneRegistry();
        bahamut::map::MapSessionContainer registry;
        bahamut::ipc::PeerNonce           peerNonce{};
        peerNonce[0] = 1;
        const bahamut::ipc::IpcScope scope{ bahamut::ipc::MessageScope::Session, 0x100, 77, 2, peerNonce };
        REQUIRE(registry.ApplySessionBegin({ 0x100, true, 0, 77 }, zones, {}, scope).Succeeded());
        ScopedKeyedFakeDatabase repository;
        SetRows(repository, friends, { Row{ std::uint64_t(101), std::uint64_t(1), std::string("SavedTarget"), std::uint64_t(5000) } });
        const std::string removeSql(friends ? kRemoveFriend : kRemoveBlacklist);
        repository.db.onUpdate(removeSql, 1);

        const auto remove = BuildAddRemoveSocialPacket(
            0x100,
            friends ? bahamut::protocol::MapClientOpcode::RemoveFriendlist : bahamut::protocol::MapClientOpcode::RemoveBlacklist,
            "SavedTarget",
            "X");
        REQUIRE(remove.has_value());
        const auto removed = friends ? registry.ApplyRemoveFriendlist(*remove) : registry.ApplyRemoveBlacklist(*remove);
        REQUIRE(removed.clientSends.size() == 1);
        // Both removal replies carry the success byte first; IsSuccess reads the add-reply layout.
        CHECK(HasOpcode(removed.clientSends[0],
                        friends ? bahamut::protocol::MapServerOpcode::FriendlistRemoved
                                : bahamut::protocol::MapServerOpcode::BlacklistRemoved));
        CHECK(removed.clientSends[0].payload.at(0) == 1);
        const auto deleted = std::find_if(repository.db.calls.begin(), repository.db.calls.end(), [&](const auto& call)
                                          {
                                              return call.query == removeSql;
                                          });
        CHECK(deleted != repository.db.calls.end());
    }
}
