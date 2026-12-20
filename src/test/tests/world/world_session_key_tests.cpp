#include "harness/scoped_ipc_fixture.h"
#include <catch2/catch_test_macros.hpp>
#include <concurrentqueue.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include "client_session.h"
#include "common/db/fake_database.h"
#include "crypto/world_session_key.h"
#include "data/world_session_key.h"
#include "harness/require.h"
#include "ipc_server.h"
#include "listener_handlers.h"
#include "protocol/base_packet.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "route/character_zone.h"
#include "route/route_table.h"
#include "world_engine.h"
#include "world_packet_processor.h"
#include "world_peer.h"
#include "world_session_key.h"
#include "zone/zone_record.h"

namespace
{

using bahamut::db::testing::Row;
using bahamut::db::testing::ScopedFakeDatabase;

constexpr std::uint32_t    kCredential                = 777;
constexpr std::uint32_t    kCharacterId               = 4200;
constexpr std::uint32_t    kClientAssertedCharacterId = 4300;
constexpr std::uint16_t    kServerId                  = 1;
constexpr std::uint16_t    kOtherServerId             = 2;
constexpr std::string_view kExpectedFindWorldSessionKeySql =
    "SELECT character_id FROM world_admission_credentials "
    "WHERE session_key_hash = ? AND server_id = ? AND channel = ? "
    "AND expires_at > CURRENT_TIMESTAMP(6) LIMIT 1";
constexpr std::string_view kExpectedConsumeWorldSessionKeySql =
    "DELETE FROM world_admission_credentials WHERE session_key_hash = ? AND character_id = ? "
    "AND server_id = ? AND channel = ? AND expires_at > CURRENT_TIMESTAMP(6)";

class FixedCredentialGenerator final : public bahamut::crypto::IWorldSessionKeyGenerator
{
public:
    [[nodiscard]] std::optional<std::uint32_t> Generate() override
    {
        return kCredential;
    }
};

bahamut::world::RouteTable MakeRouteTable()
{
    const std::vector<bahamut::ServerZoneRecord> records = {
        { 193, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } }
    };
    return std::move(*bahamut::world::BuildRouteTable(records).table);
}

std::optional<bahamut::protocol::SubPacket> MakeSessionFrame(
    std::uint32_t credential,
    std::uint32_t assertedCharacterId = 0)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    std::string               digits = std::to_string(credential);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 0x04);
    std::optional<bahamut::protocol::SubPacket> sessionFrame =
        bahamut::protocol::MakeDirectSubPacket(
            static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId),
            0,
            payload);
    if (sessionFrame.has_value() && assertedCharacterId != 0)
    {
        sessionFrame->header.sourceId = assertedCharacterId;
        sessionFrame->header.targetId = assertedCharacterId;
    }
    return sessionFrame;
}

bahamut::world::WorldClientSessionRegistry MakeRegistry(
    std::uint16_t serverId = kServerId)
{
    return bahamut::world::WorldClientSessionRegistry(
        bahamut::world::WorldAdmissionConfig{ true, false, serverId });
}

void EnqueueAdmissionLookup(ScopedFakeDatabase& fake, bool found = true)
{
    fake.db.enqueueSelect(
        { "character_id" },
        found ? std::vector<Row>{ Row{ static_cast<std::int64_t>(kCharacterId) } }
              : std::vector<Row>{});
}

TEST_CASE("World session key rejects a forged credential", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake, false);
    auto registry     = MakeRegistry();
    auto routeTable   = MakeRouteTable();
    auto sessionFrame = MakeSessionFrame(kCredential);

    const auto plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.1");

    BAHAMUT_REQUIRE(!plan.Succeeded(), "forged credential should be rejected");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::AdmissionRejected, "forged credential should report admission rejection");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Zone) == 0, "forged credential should not create identity");
}

TEST_CASE("World session key rejects a credential for the wrong world binding", "[world][world-session-key]")
{
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(2);
        fake.db.enqueueUpdate(0);
        FixedCredentialGenerator generator;
        const auto               issued = bahamut::lobby::IssueWorldSessionKey(
            generator,
            42,
            kCharacterId,
            kServerId,
            std::chrono::seconds(60));
        BAHAMUT_REQUIRE(issued.Succeeded(), "the fixture credential should be issued");
        BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "credential issuance should reach the bound row insert");

        const auto& insertParams = fake.db.calls[2].params;
        BAHAMUT_REQUIRE((std::get<std::uint16_t>(insertParams[3]) == kServerId && std::get<std::uint16_t>(insertParams[8]) == kServerId), "both issued channel rows should bind the credential to its world");
    }

    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake, false);
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);

    auto wrongRegistry   = MakeRegistry(kOtherServerId);
    auto correctRegistry = MakeRegistry();
    auto routeTable      = MakeRouteTable();
    auto sessionFrame    = MakeSessionFrame(kCredential, kClientAssertedCharacterId);

    const auto wrongWorld = wrongRegistry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.8");
    const auto correctWorld = correctRegistry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.9");

    const bool wrongLookupBoundToOtherWorld =
        fake.db.calls.size() == 3 &&
        fake.db.calls[0].query == kExpectedFindWorldSessionKeySql &&
        std::get<std::uint16_t>(fake.db.calls[0].params[1]) == kOtherServerId &&
        std::get<std::uint8_t>(fake.db.calls[0].params[2]) ==
            static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone);
    const bool acceptedLookupBoundToIssuedWorld =
        fake.db.calls.size() == 3 &&
        fake.db.calls[1].query == kExpectedFindWorldSessionKeySql &&
        std::get<std::uint16_t>(fake.db.calls[1].params[1]) == kServerId &&
        std::get<std::uint8_t>(fake.db.calls[1].params[2]) ==
            static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone);
    const bool consumeBoundToDatabaseIdentity =
        fake.db.calls.size() == 3 &&
        fake.db.calls[2].query == kExpectedConsumeWorldSessionKeySql &&
        std::get<std::uint32_t>(fake.db.calls[2].params[1]) == kCharacterId &&
        std::get<std::uint16_t>(fake.db.calls[2].params[2]) == kServerId &&
        std::get<std::uint8_t>(fake.db.calls[2].params[3]) ==
            static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone);

    BAHAMUT_REQUIRE(!wrongWorld.Succeeded(), "a credential issued for another world binding should be rejected");
    BAHAMUT_REQUIRE(wrongWorld.error == bahamut::world::WorldClientSessionError::AdmissionRejected, "a wrong-world credential should report admission rejection");
    BAHAMUT_REQUIRE(wrongWorld.sessionId == 0, "a wrong-world rejection should publish no client-asserted identity");
    BAHAMUT_REQUIRE((wrongWorld.clientSends.empty() && !wrongWorld.backendSend.has_value()), "a wrong-world rejection should publish no response or SessionBegin");
    BAHAMUT_REQUIRE(wrongLookupBoundToOtherWorld, "a wrong-world lookup should bind the configured world and channel");
    BAHAMUT_REQUIRE(acceptedLookupBoundToIssuedWorld, "the accepted lookup should bind the world recorded at issuance");
    BAHAMUT_REQUIRE(consumeBoundToDatabaseIdentity, "consume should bind the database character and issued world");
    BAHAMUT_REQUIRE(wrongRegistry.Count(bahamut::world::WorldClientChannel::Zone) == 0, "a wrong-world rejection should create no registry identity");
    BAHAMUT_REQUIRE(correctWorld.Succeeded(), "the same credential should be accepted for its issued world binding");
    BAHAMUT_REQUIRE(correctWorld.sessionId == kCharacterId, "admission identity should come from the database row");
    BAHAMUT_REQUIRE(correctWorld.admissionCredential == kCredential, "the client credential should remain distinct from the admitted identity");
    BAHAMUT_REQUIRE(correctRegistry.Contains(bahamut::world::WorldClientChannel::Zone, kCharacterId), "the database character should own the admitted registry entry");
    BAHAMUT_REQUIRE(!correctRegistry.Contains(bahamut::world::WorldClientChannel::Zone, kClientAssertedCharacterId), "the session-ID frame header assertion should own no registry authority");
    BAHAMUT_REQUIRE(!correctRegistry.Contains(bahamut::world::WorldClientChannel::Zone, kCredential), "the bearer credential should own no registry authority");
}

TEST_CASE("World production init rejects a forged credential", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake, false);
    bahamut::world::WorldConfig config;
    config.serverId   = kServerId;
    auto registry     = bahamut::world::ComposeWorldClientSessionRegistry(config);
    auto routeTable   = MakeRouteTable();
    auto sessionFrame = MakeSessionFrame(kCredential);

    const auto plan = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.7");

    BAHAMUT_REQUIRE(!plan.Succeeded(), "production defaults should reject a forged credential");
    BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::AdmissionRejected, "production init should enable world admission");
    BAHAMUT_REQUIRE(registry.HasLinkshellManager(), "production init should install the saved linkshell manager");
    BAHAMUT_REQUIRE(registry.HasRetainerManager(), "production init should install the retainer group manager");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Zone) == 0, "production rejection should not create identity");
}

TEST_CASE("World session key admits a valid credential only once", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(0);
    auto registry     = MakeRegistry();
    auto routeTable   = MakeRouteTable();
    auto sessionFrame = MakeSessionFrame(kCredential);

    const auto first = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.2");
    static_cast<void>(registry.ApplyClientDisconnect(kCharacterId));
    const auto replay = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.2");

    BAHAMUT_REQUIRE(first.Succeeded(), "valid credential should admit once");
    BAHAMUT_REQUIRE(first.sessionId == kCharacterId, "admission should resolve character identity");
    BAHAMUT_REQUIRE(!replay.Succeeded(), "credential replay should be rejected");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Zone) == 0, "replay should not restore registry identity");
}

TEST_CASE("World session key one issuance completes both channels", "[world][world-session-key]")
{
    {
        ScopedFakeDatabase fake;
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(0);
        fake.db.enqueueUpdate(2);
        fake.db.enqueueUpdate(0);
        FixedCredentialGenerator generator;
        const auto               issued = bahamut::lobby::IssueWorldSessionKey(
            generator,
            42,
            kCharacterId,
            kServerId,
            std::chrono::seconds(60));
        BAHAMUT_REQUIRE(issued.Succeeded(), "one admission issuance should succeed");
        BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "issuance should transact delete and two-row insert");

        const auto& insertParams = fake.db.calls[2].params;
        const auto  zoneDigest   = std::get<std::shared_ptr<bahamut::db::BlobWrapper>>(insertParams[0]);
        const auto  chatDigest   = std::get<std::shared_ptr<bahamut::db::BlobWrapper>>(insertParams[5]);
        BAHAMUT_REQUIRE(zoneDigest->size == bahamut::crypto::kWorldSessionKeyDigestSize, "issuance should store a SHA-256 digest");
        BAHAMUT_REQUIRE(zoneDigest->toString() == chatDigest->toString(), "zone and chat rows should share one credential digest");
    }

    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    auto registry     = MakeRegistry();
    auto routeTable   = MakeRouteTable();
    auto sessionFrame = MakeSessionFrame(kCredential);

    const auto zone = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.3");
    const auto chat = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable,
        "192.0.2.3");

    BAHAMUT_REQUIRE((zone.Succeeded() && chat.Succeeded()), "one issued credential should complete zone and chat");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Zone, kCharacterId), "zone row should admit zone identity");
    BAHAMUT_REQUIRE(registry.Contains(bahamut::world::WorldClientChannel::Chat, kCharacterId), "chat row should admit chat identity");
}

TEST_CASE("World session key rejects an expired credential", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake, false);
    auto       registry     = MakeRegistry();
    auto       routeTable   = MakeRouteTable();
    auto       sessionFrame = MakeSessionFrame(kCredential);
    const auto plan         = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable,
        "192.0.2.4");
    BAHAMUT_REQUIRE(!plan.Succeeded(), "expired credential should be rejected");
    BAHAMUT_REQUIRE(registry.Count(bahamut::world::WorldClientChannel::Chat) == 0, "expired credential should not create chat identity");
}

TEST_CASE("World session key already active channel waits for the save", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    auto registry           = MakeRegistry();
    auto routeTable         = MakeRouteTable();
    auto firstSessionFrame  = MakeSessionFrame(kCredential);
    auto secondSessionFrame = MakeSessionFrame(kCredential + 1);

    const auto first = registry.ApplySessionId(
        *firstSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.5");
    REQUIRE(first.backendSend.has_value());
    REQUIRE(registry.GetZoneSession(kCharacterId) != nullptr);
    const auto before = *registry.GetZoneSession(kCharacterId);
    REQUIRE(registry.GetPartySnapshot(kCharacterId).has_value());
    const auto second = registry.ApplySessionId(
        *secondSessionFrame,
        bahamut::protocol::ConnectionType::Zone,
        193,
        routeTable,
        "192.0.2.5");

    BAHAMUT_REQUIRE(first.Succeeded(), "first active channel should admit");
    BAHAMUT_REQUIRE((second.Succeeded() && second.action == bahamut::world::WorldClientSessionAction::WaitingForSave), "fresh credential should wait for the original map save");
    BAHAMUT_REQUIRE((second.backendSend.has_value() && std::holds_alternative<bahamut::ipc::SessionEnd>(second.backendSend->message) && second.clientSends.empty()), "replacement should end the old owner without starting another");
    BAHAMUT_REQUIRE((registry.GetZoneSession(kCharacterId) == nullptr && registry.GetRetiringMapOwner(kCharacterId)->registrationGeneration == before.registrationGeneration && registry.GetRetiringMapOwner(kCharacterId)->currentRoute == before.currentRoute), "replacement should preserve the retiring map registration");
    BAHAMUT_REQUIRE(std::get<bahamut::ipc::SessionBegin>(first.backendSend->message).worldRegistrationGeneration == before.registrationGeneration, "accepted Begin should carry the stored World identity");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 4, "waiting replacement should consume its own credential once");
}

TEST_CASE("World session key repeated failures trip the source throttle", "[world][world-session-key]")
{
    ScopedFakeDatabase fake;
    for (std::uint32_t attempt = 0; attempt < 5; ++attempt)
    {
        EnqueueAdmissionLookup(fake, false);
    }
    auto registry     = MakeRegistry();
    auto routeTable   = MakeRouteTable();
    auto sessionFrame = MakeSessionFrame(kCredential);

    for (std::uint32_t attempt = 0; attempt < 5; ++attempt)
    {
        const auto plan = registry.ApplySessionId(
            *sessionFrame,
            bahamut::protocol::ConnectionType::Chat,
            0,
            routeTable,
            "192.0.2.6");
        BAHAMUT_REQUIRE(plan.error == bahamut::world::WorldClientSessionError::AdmissionRejected, "pre-limit failure should be a normal rejection");
    }

    const auto throttled = registry.ApplySessionId(
        *sessionFrame,
        bahamut::protocol::ConnectionType::Chat,
        0,
        routeTable,
        "192.0.2.6");
    BAHAMUT_REQUIRE(throttled.error == bahamut::world::WorldClientSessionError::AdmissionThrottled, "sixth failure in the credential lifetime should be throttled");
    BAHAMUT_REQUIRE(fake.db.calls.size() == 5, "throttled attempt should not reach the database");
}

} // namespace

TEST_CASE("required admission reconnects retained party through production Login", "[world][party][admission][world-session-key]")
{
    using bahamut::db::testing::ParamAs;
    ScopedFakeDatabase                         fake;
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldAdmissionConfig{ true, true, kServerId });
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routes);
    const auto dispatch = [&](const bahamut::protocol::SubPacket&             packet,
                              std::optional<bahamut::world::WorldPeerChannel> identity = std::nullopt)
    {
        const auto base = bahamut::protocol::MakeBasePacket(
            bahamut::protocol::ConnectionType::Zone, packet.IsGameMessage(), std::vector<bahamut::protocol::SubPacket>{ packet }, 193);
        REQUIRE(base.has_value());
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes.has_value());
        return bahamut::world::ProcessWorldClientBasePacket(
            *bytes, registry, routes, 184, identity, "192.0.2.81");
    };
    const auto enqueueProfileAdmission = [&](std::uint32_t characterId, const std::string& name, std::size_t consumed = 1)
    {
        fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::uint64_t>(characterId) } });
        fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                              { Row{ std::uint64_t{ 193 }, std::uint64_t{ 0 }, name, std::string{} } });
        fake.db.enqueueSelect({ "zone_id" });
        fake.db.enqueueUpdate(consumed);
    };
    const auto checkAdmissionCalls = [&](std::size_t start, std::uint32_t credential, std::uint32_t characterId)
    {
        REQUIRE(fake.db.calls.size() == start + 4);
        const auto& lookup  = fake.db.calls[start];
        const auto& profile = fake.db.calls[start + 1];
        const auto& jail    = fake.db.calls[start + 2];
        const auto& consume = fake.db.calls[start + 3];
        CHECK(lookup.query == kExpectedFindWorldSessionKeySql);
        CHECK(profile.query == bahamut::world::kLoadCharacterZoneSql);
        CHECK(jail.query == bahamut::world::kLoadCharacterJailSql);
        CHECK(consume.query == kExpectedConsumeWorldSessionKeySql);
        REQUIRE(lookup.params.size() == 3);
        REQUIRE(profile.params.size() == 1);
        REQUIRE(jail.params.size() == 1);
        REQUIRE(consume.params.size() == 4);
        CHECK(ParamAs<std::uint16_t>(lookup.params[1]) == kServerId);
        CHECK(ParamAs<std::uint8_t>(lookup.params[2]) == static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone));
        CHECK(ParamAs<std::uint32_t>(profile.params[0]) == characterId);
        CHECK(ParamAs<std::uint32_t>(jail.params[0]) == characterId);
        CHECK(ParamAs<std::uint32_t>(consume.params[1]) == characterId);
        CHECK(ParamAs<std::uint16_t>(consume.params[2]) == kServerId);
        CHECK(ParamAs<std::uint8_t>(consume.params[3]) == static_cast<std::uint8_t>(bahamut::protocol::ConnectionType::Zone));
        const auto digest = bahamut::crypto::HashWorldSessionKey(credential);
        REQUIRE(digest.has_value());
        const std::string expected(reinterpret_cast<const char*>(digest->data()), digest->size());
        const auto        lookupDigest  = ParamAs<std::shared_ptr<bahamut::db::BlobWrapper>>(lookup.params[0]);
        const auto        consumeDigest = ParamAs<std::shared_ptr<bahamut::db::BlobWrapper>>(consume.params[0]);
        REQUIRE(lookupDigest != nullptr);
        REQUIRE(consumeDigest != nullptr);
        REQUIRE(lookupDigest->size == digest->size());
        REQUIRE(consumeDigest->size == digest->size());
        CHECK(std::string(lookupDigest->data.get(), lookupDigest->size) == expected);
        CHECK(std::string(consumeDigest->data.get(), consumeDigest->size) == expected);
    };
    enqueueProfileAdmission(4200, "Original Leader");
    const auto firstSessionFrame = MakeSessionFrame(1111);
    REQUIRE(firstSessionFrame.has_value());
    const auto first = dispatch(*firstSessionFrame);
    REQUIRE(first.Succeeded());
    REQUIRE(first.establishedIdentity.has_value());
    CHECK(first.establishedIdentity->ownedSessionId == 4200);
    CHECK(first.establishedIdentity->admissionCredential == 1111);
    REQUIRE(first.backendSends.size() == 1);
    REQUIRE(std::holds_alternative<bahamut::ipc::SessionBegin>(first.backendSends[0].message));
    CHECK(registry.GetZoneSession(4200)->currentZoneId == 193);
    CHECK((registry.GetZoneSession(4200)->currentRoute == bahamut::ZoneEndpoint{ "127.0.0.1", 1989 }));
    checkAdmissionCalls(0, 1111, 4200);
    const auto oldGeneration = registry.GetZoneSession(4200)->registrationGeneration;
    const auto secondStart   = fake.db.calls.size();
    enqueueProfileAdmission(4300, "Remaining Leader");
    const auto secondSessionFrame = MakeSessionFrame(2222);
    REQUIRE(secondSessionFrame.has_value());
    const auto second = dispatch(*secondSessionFrame);
    REQUIRE(second.Succeeded());
    REQUIRE(second.establishedIdentity.has_value());
    checkAdmissionCalls(secondStart, 2222, 4300);
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto group = registry.GetPartySnapshot(4200);
    REQUIRE(group.has_value());
    const auto beforeDeparture = *registry.GetZoneSession(4200);
    REQUIRE(beforeDeparture.partyEntryToken.has_value());
    const auto queuedBeforeDeparture = registry.BuildSelectedGroupChatPlan(4300,
                                                                           { *registry.GetZoneSession(4300)->partyEntryToken, "ended registration" });
    REQUIRE(queuedBeforeDeparture.Succeeded());
    REQUIRE(queuedBeforeDeparture.clientPacketSends.size() == 1);
    REQUIRE(registry.ApplyClientDisconnect(4200).Succeeded());
    REQUIRE(registry.GetRetiringMapOwner(4200) != nullptr);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4200, 0, 0, oldGeneration }, routes).Succeeded());
    const auto checkRetained = [&]
    {
        CHECK(registry.GetZoneSession(4200) == nullptr);
        const auto retained = registry.GetPartySnapshot(4200);
        REQUIRE(retained.has_value());
        CHECK(retained->groupId == group->groupId);
        CHECK(retained->memberActorIds == group->memberActorIds);
        CHECK(retained->leaderActorId == 4300);
        CHECK(registry.GetSessionName(4200) == "Original Leader");
    };
    checkRetained();

    for (const std::uint32_t credential : { 1111U, 9999U })
    {
        fake.db.enqueueSelect({ "character_id" });
        const auto rejectedSessionFrame = MakeSessionFrame(credential, 4200);
        REQUIRE(rejectedSessionFrame.has_value());
        const auto rejected = dispatch(*rejectedSessionFrame);
        CHECK_FALSE(rejected.Succeeded());
        CHECK_FALSE(rejected.establishedIdentity.has_value());
        CHECK(rejected.backendSends.empty());
        checkRetained();
    }
    const auto failedConsumeStart = fake.db.calls.size();
    enqueueProfileAdmission(4200, "Rejected Rename", 0);
    const auto failedConsumeSessionFrame = MakeSessionFrame(3333);
    REQUIRE(failedConsumeSessionFrame.has_value());
    CHECK_FALSE(dispatch(*failedConsumeSessionFrame).Succeeded());
    checkAdmissionCalls(failedConsumeStart, 3333, 4200);
    checkRetained();

    fake.db.enqueueSelect({ "character_id" }, { Row{ std::uint64_t{ 4200 } } });
    fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" });
    const auto missingProfileSessionFrame = MakeSessionFrame(3334);
    REQUIRE(missingProfileSessionFrame.has_value());
    CHECK_FALSE(dispatch(*missingProfileSessionFrame).Succeeded());
    checkRetained();

    // A valid foreign credential owns its DB character despite a forged header.
    const auto foreignStart = fake.db.calls.size();
    enqueueProfileAdmission(4500, "Foreign Character");
    const auto foreignSessionFrame = MakeSessionFrame(4444, 4200);
    REQUIRE(foreignSessionFrame.has_value());
    const auto foreign = dispatch(*foreignSessionFrame);
    REQUIRE(foreign.Succeeded());
    REQUIRE(foreign.establishedIdentity.has_value());
    CHECK(foreign.establishedIdentity->ownedSessionId == 4500);
    checkAdmissionCalls(foreignStart, 4444, 4500);
    CHECK(registry.GetPartySnapshot(4500)->groupId != group->groupId);
    checkRetained();
    auto forgedLogin = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4200, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    REQUIRE(forgedLogin.has_value());
    forgedLogin->header.targetId = 4200;
    const auto forged            = dispatch(*forgedLogin, foreign.establishedIdentity);
    CHECK(forged.error == bahamut::world::WorldPacketProcessorError::SessionIdentityMismatch);
    CHECK(forged.clientPacketSends.empty());
    CHECK(forged.backendSends.empty());
    checkRetained();

    const auto reconnectStart = fake.db.calls.size();
    enqueueProfileAdmission(4200, "Returned Leader");
    const auto freshSessionFrame = MakeSessionFrame(5555, 4300);
    REQUIRE(freshSessionFrame.has_value());
    const auto fresh = dispatch(*freshSessionFrame);
    REQUIRE(fresh.Succeeded());
    REQUIRE(fresh.establishedIdentity.has_value());
    CHECK(fresh.establishedIdentity->ownedSessionId == 4200);
    CHECK(fresh.establishedIdentity->admissionCredential == 5555);
    CHECK(registry.GetZoneSession(4200)->registrationGeneration != oldGeneration);
    CHECK(registry.GetSessionName(4200) == "Returned Leader");
    CHECK(registry.GetPartySnapshot(4200)->groupId == group->groupId);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == group->memberActorIds);
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4300);
    checkAdmissionCalls(reconnectStart, 5555, 4200);
    const auto queryCount = fake.db.calls.size();
    const auto login      = dispatch(*forgedLogin, fresh.establishedIdentity);
    REQUIRE(login.Succeeded());
    CHECK(fake.db.calls.size() == queryCount);
    REQUIRE(login.backendSends.size() == 2);
    const auto* sync = std::get_if<bahamut::ipc::PartySync>(&login.backendSends[0].message);
    REQUIRE(sync != nullptr);
    CHECK(sync->partyGroupId == group->groupId);
    CHECK(sync->ownerActorId == 4300);
    CHECK(sync->memberActorIds == group->memberActorIds);
    const auto* relay = std::get_if<bahamut::ipc::ClientPacketRelay>(&login.backendSends[1].message);
    REQUIRE(relay != nullptr);
    CHECK(relay->sessionId == 4200);
    REQUIRE(std::count_if(login.clientPacketSends.begin(), login.clientPacketSends.end(), [](const auto& send)
                          {
                              return send.packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage);
                          }) == 11U);
    for (std::uint32_t target : { 4200U, 4300U })
    {
        const auto header = std::find_if(login.clientPacketSends.begin(), login.clientPacketSends.end(), [target](const auto& send)
                                         {
                                             return send.targetSessionId == target && send.packet.GameOpcode() ==
                                                                                          static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::GroupHeader);
                                         });
        REQUIRE(header != login.clientPacketSends.end());
        CHECK(registry.GetZoneSession(target)->partyEntryToken == bahamut::protocol::map::ReadGroupHeaderSelectedEntryToken(header->packet));
        CHECK(std::count_if(login.clientPacketSends.begin(), login.clientPacketSends.end(), [target](const auto& send)
                            {
                                return send.targetSessionId == target && send.packet.GameOpcode() ==
                                                                             static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues);
                            }) == 1);
    }
    CHECK(registry.GetZoneSession(4200)->partyEntryToken == beforeDeparture.partyEntryToken);
    CHECK(registry.GetZoneSession(4200)->partyMembershipGeneration == beforeDeparture.partyMembershipGeneration);
    CHECK_FALSE(bahamut::world::IsWorldClientPacketSendAuthorized(queuedBeforeDeparture.clientPacketSends[0], registry));
    const auto currentChat = registry.BuildSelectedGroupChatPlan(4300,
                                                                 { *registry.GetZoneSession(4300)->partyEntryToken, "fresh registration" });
    REQUIRE(currentChat.Succeeded());
    REQUIRE(currentChat.clientPacketSends.size() == 1);
    CHECK(bahamut::world::IsWorldClientPacketSendAuthorized(currentChat.clientPacketSends[0], registry));
}

TEST_CASE("failed mixed Login frame restores all projected party registrations", "[world][party][admission][world-session-key]")
{
    ScopedFakeDatabase                         fake;
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry(
        bahamut::world::WorldAdmissionConfig{ true, true, kServerId });
    bahamut::tests::harness::ScopedWorldEndpoint::BindRegistry(registry, routes);
    const auto encode = [](const std::vector<bahamut::protocol::SubPacket>& packets)
    {
        const auto base = bahamut::protocol::MakeBasePacket(
            bahamut::protocol::ConnectionType::Zone, true, packets, 193);
        REQUIRE(base.has_value());
        const auto bytes = bahamut::protocol::SerializeBasePacket(*base);
        REQUIRE(bytes.has_value());
        return *bytes;
    };
    const auto enqueueProfile = [&](std::uint32_t characterId)
    {
        fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                              { Row{ std::uint64_t{ 193 }, std::uint64_t{ 0 }, std::to_string(characterId), std::string{} } });
        fake.db.enqueueSelect({ "zone_id" });
    };
    const auto admit = [&](std::uint32_t characterId, std::uint32_t credential)
    {
        fake.db.enqueueSelect({ "character_id" }, { Row{ static_cast<std::uint64_t>(characterId) } });
        enqueueProfile(characterId);
        fake.db.enqueueUpdate(1);
        const auto sessionFrame = MakeSessionFrame(credential);
        REQUIRE(sessionFrame.has_value());
        const auto admitted = bahamut::world::ProcessWorldClientBasePacket(
            encode({ *sessionFrame }), registry, routes, 184, std::nullopt, "192.0.2.82");
        REQUIRE(admitted.Succeeded());
        REQUIRE(admitted.establishedIdentity.has_value());
        CHECK(admitted.establishedIdentity->ownedSessionId == characterId);
        return *admitted.establishedIdentity;
    };
    static_cast<void>(admit(4200, 801));
    static_cast<void>(admit(4300, 802));
    REQUIRE(registry.ApplyBackendPartyInvite({ 4200, 1, "", 4300 }).Succeeded());
    REQUIRE(bahamut::tests::harness::CompletePartyInvite(registry, { 4300, bahamut::protocol::game::support::GROUP_TYPE_PARTY, 1 }).Succeeded());
    const auto group = registry.GetPartySnapshot(4200);
    REQUIRE(group.has_value());
    const auto endA = registry.ApplyClientDisconnect(4200);
    const auto endB = registry.ApplyClientDisconnect(4300);
    REQUIRE(endA.backendSend.has_value());
    REQUIRE(endB.backendSend.has_value());
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4200, 0, 0, std::get<bahamut::ipc::SessionEnd>(endA.backendSend->message).worldRegistrationGeneration }, routes).Succeeded());
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ 4300, 0, 0, std::get<bahamut::ipc::SessionEnd>(endB.backendSend->message).worldRegistrationGeneration }, routes).Succeeded());
    const auto peerB = admit(4300, 803);
    auto       peerA = admit(4200, 804);
    REQUIRE_FALSE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
    REQUIRE_FALSE(registry.GetZoneSession(4300)->partyEntryToken.has_value());
    const auto login = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::WorldClientOpcode::Login), 4200, std::vector<std::uint8_t>{ 0, 0, 0, 0, 1, 0, 0, 0 });
    const auto unsupported = bahamut::protocol::MakeDirectSubPacket(0x0009, 0, {});
    REQUIRE(login.has_value());
    REQUIRE(unsupported.has_value());
    std::vector<bahamut::protocol::SubPacket> packets{ *login };
    std::optional<std::uint64_t>              replacedGeneration;
    const auto                                replaceA = [&]
    {
        const auto firstLogin = bahamut::world::ProcessWorldClientBasePacket(
            encode({ *login }), registry, routes, 184, peerA, "192.0.2.82");
        REQUIRE(firstLogin.Succeeded());
        REQUIRE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
        replacedGeneration   = registry.GetZoneSession(4200)->registrationGeneration;
        const auto departure = registry.ApplyClientDisconnect(4200);
        REQUIRE(departure.backendSend.has_value());
        const auto& end = std::get<bahamut::ipc::SessionEnd>(departure.backendSend->message);
        REQUIRE(registry.ApplyBackendSessionEndConfirm(
                            { end.sessionId, 0, end.destination.destinationZoneId, end.worldRegistrationGeneration }, routes)
                    .Succeeded());
        REQUIRE(registry.GetRetiringMapOwner(4200) == nullptr);
        peerA = admit(4200, 805);
        REQUIRE(registry.GetZoneSession(4200)->registrationGeneration != *replacedGeneration);
        REQUIRE_FALSE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
    };
    SECTION("one Login is followed by an unsupported subpacket")
    {
    }
    SECTION("repeated Login retains the original authorization snapshots")
    {
        packets.push_back(*login);
    }
    SECTION("a same-peer session-ID frame preserves the actor registration before failure")
    {
        const auto firstLogin = bahamut::world::ProcessWorldClientBasePacket(
            encode({ *login }), registry, routes, 184, peerA, "192.0.2.82");
        REQUIRE(firstLogin.Succeeded());
        REQUIRE(registry.GetZoneSession(4200)->partyEntryToken.has_value());
        const auto repeatedFrame = MakeSessionFrame(804);
        REQUIRE(repeatedFrame.has_value());
        packets.push_back(*repeatedFrame);
    }
    SECTION("Login before session-ID frame rolls back the confirmed replacement registration")
    {
        replaceA();
        const auto repeatedFrame = MakeSessionFrame(805);
        REQUIRE(repeatedFrame.has_value());
        packets.push_back(*repeatedFrame);
    }
    SECTION("Login after session-ID frame rolls back the confirmed replacement registration")
    {
        replaceA();
        const auto repeatedFrame = MakeSessionFrame(805);
        REQUIRE(repeatedFrame.has_value());
        packets.clear();
        packets.push_back(*repeatedFrame);
        packets.push_back(*login);
    }
    packets.push_back(*unsupported);
    const auto                                                                     beforeA = *registry.GetZoneSession(4200);
    const auto                                                                     beforeB = *registry.GetZoneSession(4300);
    const bahamut::net::TcpPeer                                                    currentPeer{ "127.0.0.1", 6980 };
    const auto                                                                     currentKey = bahamut::net::FormatTcpPeer(currentPeer);
    std::unordered_map<std::string, std::uint32_t>                                 sessions   = { { currentKey, 4200 }, { "peer-b", 4300 } };
    std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peers      = { { currentKey, peerA }, { "peer-b", peerB } };
    bahamut::world::PendingWorldClientPackets                                      pending;
    std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> backend;
    std::unordered_map<std::string, bahamut::world::WorldPeerActivity>             activity;
    bahamut::tests::harness::ScopedWorldEndpoint                                   endpoint(routes);
    bahamut::world::WorldIpcContext                                                context{ registry, routes, sessions, peers, backend };
    endpoint.Establish(context);
    auto&      ipc      = endpoint.server;
    const auto response = bahamut::world::BuildWorldResponse(
        currentPeer, encode(packets), registry, routes, 184, sessions, peers, pending, backend, activity, ipc);
    CHECK_FALSE(response.has_value());
    CHECK(pending.empty());
    CHECK(backend.empty());
    CHECK(endpoint.TakePublished().empty());
    const auto afterA = *registry.GetZoneSession(4200);
    const auto afterB = *registry.GetZoneSession(4300);
    CHECK(afterA.registrationGeneration == beforeA.registrationGeneration);
    if (replacedGeneration.has_value())
    {
        CHECK(afterA.registrationGeneration != *replacedGeneration);
        CHECK_FALSE(afterA.partyEntryToken.has_value());
        CHECK(afterA.partyMembershipGeneration == 0);
        CHECK(afterA.partyGroupId == 0);
    }
    else
    {
        CHECK(afterA.partyEntryToken == beforeA.partyEntryToken);
        CHECK(afterA.partyMembershipGeneration == beforeA.partyMembershipGeneration);
        CHECK(afterA.partyGroupId == beforeA.partyGroupId);
    }
    CHECK(afterA.playerLinkshellEntryTokens == beforeA.playerLinkshellEntryTokens);
    CHECK(afterA.playerLinkshellMembershipGenerations == beforeA.playerLinkshellMembershipGenerations);
    CHECK(afterA.playerLinkshellSlots == beforeA.playerLinkshellSlots);
    CHECK(afterB.registrationGeneration == beforeB.registrationGeneration);
    CHECK(afterB.partyEntryToken == beforeB.partyEntryToken);
    CHECK(afterB.partyMembershipGeneration == beforeB.partyMembershipGeneration);
    CHECK(afterB.partyGroupId == beforeB.partyGroupId);
    CHECK(afterB.playerLinkshellEntryTokens == beforeB.playerLinkshellEntryTokens);
    CHECK(afterB.playerLinkshellMembershipGenerations == beforeB.playerLinkshellMembershipGenerations);
    CHECK(afterB.playerLinkshellSlots == beforeB.playerLinkshellSlots);
    CHECK(registry.GetPartySnapshot(4200)->groupId == group->groupId);
    CHECK(registry.GetPartySnapshot(4200)->memberActorIds == group->memberActorIds);
    CHECK(registry.GetPartySnapshot(4200)->leaderActorId == 4300);
    const auto freshLogin = bahamut::world::ProcessWorldClientBasePacket(
        encode({ *login }), registry, routes, 184, peers.at(currentKey), "192.0.2.82");
    REQUIRE(freshLogin.Succeeded());
    REQUIRE(freshLogin.backendSends.size() == 2);
    REQUIRE(std::count_if(freshLogin.clientPacketSends.begin(), freshLogin.clientPacketSends.end(), [](const auto& send)
                          {
                              return send.packet.GameOpcode() != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SendMessage);
                          }) == 11U);
    CHECK(registry.GetZoneSession(4200)->partyEntryToken.has_value());
    CHECK(registry.GetZoneSession(4300)->partyEntryToken.has_value());
    CHECK(registry.GetZoneSession(4200)->partyGroupId == group->groupId);
    CHECK(registry.GetZoneSession(4300)->partyGroupId == group->groupId);
}

TEST_CASE("World reserves identity before Begin and consumes only accepted Zone admission", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry     = MakeRegistry();
    auto               routes       = MakeRouteTable();
    const auto         sessionFrame = MakeSessionFrame(kCredential);
    REQUIRE(sessionFrame.has_value());
    EnqueueAdmissionLookup(fake);
    bahamut::world::WorldClientSessionPlan rejected;
    SECTION("missing route leaves the reservation unpublished")
    {
        rejected = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 999, routes, "192.0.2.70");
        CHECK(rejected.error == bahamut::world::WorldClientSessionError::MissingRoute);
        CHECK(fake.db.calls.size() == 1);
    }
    SECTION("failed credential consumption leaves the reservation unpublished")
    {
        fake.db.enqueueUpdate(0);
        rejected = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.70");
        CHECK(rejected.error == bahamut::world::WorldClientSessionError::AdmissionRejected);
        CHECK(fake.db.calls.size() == 2);
    }
    CHECK_FALSE(rejected.Succeeded());
    CHECK_FALSE(rejected.backendSend.has_value());
    CHECK(rejected.clientSends.empty());
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
    CHECK_FALSE(registry.GetPartySnapshot(kCharacterId).has_value());

    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto zone = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.70");
    REQUIRE(zone.Succeeded());
    REQUIRE(zone.backendSend.has_value());
    const auto& begin   = std::get<bahamut::ipc::SessionBegin>(zone.backendSend->message);
    const auto* session = registry.GetZoneSession(kCharacterId);
    REQUIRE(session != nullptr);
    CHECK(begin.worldRegistrationGeneration == session->registrationGeneration);
    CHECK(begin.worldRegistrationGeneration == 1);
    REQUIRE(registry.GetPartySnapshot(kCharacterId).has_value());
    const auto before      = *session;
    const auto partyBefore = *registry.GetPartySnapshot(kCharacterId);

    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto chat = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Chat, 0, routes, "192.0.2.70");
    REQUIRE(chat.Succeeded());
    CHECK_FALSE(chat.backendSend.has_value());
    CHECK(registry.GetZoneSession(kCharacterId)->registrationGeneration == before.registrationGeneration);
    CHECK(registry.GetZoneSession(kCharacterId)->currentRoute == before.currentRoute);
    CHECK(registry.GetPartySnapshot(kCharacterId)->groupId == partyBefore.groupId);

    const auto teardown = registry.ApplyClientDisconnect(kCharacterId);
    REQUIRE(teardown.backendSend.has_value());
    CHECK(std::get<bahamut::ipc::SessionEnd>(teardown.backendSend->message).worldRegistrationGeneration == begin.worldRegistrationGeneration);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, begin.worldRegistrationGeneration }, routes).Succeeded());
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto next = registry.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.70");
    REQUIRE(next.Succeeded());
    REQUIRE(next.backendSend.has_value());
    const auto& nextBegin = std::get<bahamut::ipc::SessionBegin>(next.backendSend->message);
    CHECK(nextBegin.worldRegistrationGeneration == begin.worldRegistrationGeneration + 1);
    CHECK(nextBegin.worldRegistrationGeneration == registry.GetZoneSession(kCharacterId)->registrationGeneration);
}

TEST_CASE("duplicate login reloads only after confirmed map save", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase                         fake;
    const auto                                 routes = MakeRouteTable();
    bahamut::world::WorldClientSessionRegistry registry({ true, true, kServerId });
    const auto                                 profile = [&](const std::string& name)
    {
        fake.db.enqueueSelect({ "current_zone_id", "destination_zone_id", "name", "current_active_linkshell" },
                              { Row{ std::uint64_t{ 193 }, std::uint64_t{ 0 }, name, std::string{} } });
        fake.db.enqueueSelect({ "zone_id" });
    };
    EnqueueAdmissionLookup(fake);
    profile("Original Character");
    fake.db.enqueueUpdate(1);
    const auto first = registry.ApplySessionId(*MakeSessionFrame(777), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.90");
    REQUIRE(first.backendSend.has_value());
    const auto                             oldGeneration = std::get<bahamut::ipc::SessionBegin>(first.backendSend->message).worldRegistrationGeneration;
    const bahamut::world::WorldPeerChannel oldIdentity{ first.channel, first.sessionId, first.admissionCredential, first.connectionGeneration };

    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto waiting = registry.ApplySessionId(*MakeSessionFrame(778), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.90");
    REQUIRE(waiting.Succeeded());
    CHECK(waiting.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK(waiting.clientSends.empty());
    REQUIRE(waiting.backendSend.has_value());
    CHECK(std::holds_alternative<bahamut::ipc::SessionEnd>(waiting.backendSend->message));
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    CHECK_FALSE(registry.IsCurrentPeer(oldIdentity));
    CHECK(registry.IsCurrentPeer(identity));
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
    CHECK(fake.db.calls.size() == 6);
    CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 1, 0, oldGeneration }, routes).Succeeded());
    CHECK(registry.GetRetiringMapOwner(kCharacterId) != nullptr);
    CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK(fake.db.calls.size() == 6);

    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, oldGeneration }, routes).Succeeded());
    profile("Saved Character");
    const auto resumed = registry.ResumeWaitingAdmission(identity, routes);
    REQUIRE(resumed.Succeeded());
    CHECK(resumed.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    CHECK(resumed.clientSends.size() == 2);
    REQUIRE(resumed.backendSend.has_value());
    const auto begin = std::get<bahamut::ipc::SessionBegin>(resumed.backendSend->message);
    CHECK(begin.isLogin);
    CHECK(begin.worldRegistrationGeneration != oldGeneration);
    CHECK(registry.GetSessionName(kCharacterId) == "Saved Character");
    CHECK(fake.db.calls.size() == 8);

    // An older registration's success must not release a later replacement.
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto                             later = registry.ApplySessionId(*MakeSessionFrame(779), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.90");
    const bahamut::world::WorldPeerChannel laterIdentity{ later.channel, later.sessionId, later.admissionCredential, later.connectionGeneration };
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, oldGeneration }, routes).Succeeded());
    CHECK(registry.GetRetiringMapOwner(kCharacterId)->registrationGeneration == begin.worldRegistrationGeneration);
    CHECK(registry.ResumeWaitingAdmission(laterIdentity, routes).action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
}

TEST_CASE("duplicate login timeout refuses without releasing map ownership", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry = MakeRegistry();
    const auto         routes   = MakeRouteTable();
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto first = registry.ApplySessionId(*MakeSessionFrame(777), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.91");
    REQUIRE(first.Succeeded());
    const auto start = std::chrono::steady_clock::now();
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto                             waiting = registry.ApplySessionId(*MakeSessionFrame(778), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.91");
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             timedOut = registry.ResumeWaitingAdmission(identity, routes, start + std::chrono::seconds(31));
    CHECK_FALSE(timedOut.Succeeded());
    CHECK_FALSE(timedOut.backendSend.has_value());
    CHECK_FALSE(registry.IsCurrentPeer(identity));
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
    REQUIRE(registry.GetRetiringMapOwner(kCharacterId) != nullptr);

    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto retry = registry.ApplySessionId(*MakeSessionFrame(779), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.91");
    CHECK(retry.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    CHECK_FALSE(retry.backendSend.has_value());
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
}

TEST_CASE("third login is refused while the replacement waits", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry = MakeRegistry();
    const auto         routes   = MakeRouteTable();
    const auto         admit    = [&](std::uint32_t credential)
    {
        EnqueueAdmissionLookup(fake);
        fake.db.enqueueUpdate(1);
        return registry.ApplySessionId(*MakeSessionFrame(credential), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.92");
    };
    REQUIRE(admit(777).Succeeded());
    const auto                             waiting = admit(778);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             calls = fake.db.calls.size();
    EnqueueAdmissionLookup(fake);
    const auto third = registry.ApplySessionId(*MakeSessionFrame(779), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.92");
    CHECK(third.error == bahamut::world::WorldClientSessionError::AlreadyActive);
    CHECK_FALSE(third.backendSend.has_value());
    CHECK(third.clientSends.empty());
    CHECK(fake.db.calls.size() == calls + 1);
    CHECK(registry.IsWaitingForSave(identity));
    REQUIRE(registry.GetRetiringMapOwner(kCharacterId) != nullptr);

    SECTION("map loss preserves the barrier")
    {
        std::unordered_map<std::string, bahamut::world::WorldPeerChannel>              peers;
        std::unordered_map<std::string, bahamut::world::DeferredBackendClientResponse> pending;
        const auto                                                                     lost = bahamut::world::HandleDeadMapSessionDisconnect(kCharacterId, { "127.0.0.1", 1989 }, registry, peers, pending);
        CHECK_FALSE(lost.backendSend.has_value());
        CHECK(registry.ResumeWaitingAdmission(identity, routes).action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    }
    SECTION("a closed waiting socket cannot resume after confirmation")
    {
        const auto generation = registry.GetRetiringMapOwner(kCharacterId)->registrationGeneration;
        registry.CancelWaitingAdmission(identity);
        REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, generation }, routes).Succeeded());
        CHECK_FALSE(registry.ResumeWaitingAdmission(identity, routes).Succeeded());
        CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
    }
}

TEST_CASE("replacement save probes are rate limited and keep their registration", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry = MakeRegistry();
    const auto         routes   = MakeRouteTable();
    const auto         admit    = [&](std::uint32_t credential)
    {
        EnqueueAdmissionLookup(fake);
        fake.db.enqueueUpdate(1);
        return registry.ApplySessionId(*MakeSessionFrame(credential), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.94");
    };
    REQUIRE(admit(777).Succeeded());
    const auto waiting = admit(778);
    REQUIRE(waiting.backendSend.has_value());
    const auto                             initial = std::get<bahamut::ipc::SessionEnd>(waiting.backendSend->message);
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    const auto                             now = std::chrono::steady_clock::now();
    CHECK_FALSE(registry.ResumeWaitingAdmission(identity, routes, std::chrono::steady_clock::time_point::min()).backendSend.has_value());
    const auto due   = now + std::chrono::seconds(2);
    const auto retry = registry.ResumeWaitingAdmission(identity, routes, due);
    REQUIRE(retry.backendSend.has_value());
    const auto retried = std::get<bahamut::ipc::SessionEnd>(retry.backendSend->message);
    CHECK(retry.backendSend->target == waiting.backendSend->target);
    CHECK(retried.sessionId == initial.sessionId);
    CHECK(retried.worldRegistrationGeneration == initial.worldRegistrationGeneration);
    CHECK(retried.destination.destinationZoneId == initial.destination.destinationZoneId);
    CHECK_FALSE(registry.ResumeWaitingAdmission(identity, routes, due + std::chrono::milliseconds(999)).backendSend.has_value());
    CHECK(registry.ResumeWaitingAdmission(identity, routes, due + std::chrono::seconds(1)).backendSend.has_value());
    CHECK(registry.GetZoneSession(kCharacterId) == nullptr);
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, initial.worldRegistrationGeneration }, routes).Succeeded());
    CHECK(registry.ResumeWaitingAdmission(identity, routes, due + std::chrono::seconds(2)).action == bahamut::world::WorldClientSessionAction::SessionStarted);
}

TEST_CASE("a released reservation resumes before checking the waiting deadline", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry = MakeRegistry();
    const auto         routes   = MakeRouteTable();
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    REQUIRE(registry.ApplySessionId(*MakeSessionFrame(777), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.95").Succeeded());
    EnqueueAdmissionLookup(fake);
    fake.db.enqueueUpdate(1);
    const auto                             waiting = registry.ApplySessionId(*MakeSessionFrame(778), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.95");
    const bahamut::world::WorldPeerChannel identity{ waiting.channel, waiting.sessionId, waiting.admissionCredential, waiting.connectionGeneration };
    REQUIRE(registry.GetRetiringMapOwner(kCharacterId) != nullptr);
    const auto generation = registry.GetRetiringMapOwner(kCharacterId)->registrationGeneration;
    REQUIRE(registry.ApplyBackendSessionEndConfirm({ kCharacterId, 0, 0, generation }, routes).Succeeded());
    const auto resumed = registry.ResumeWaitingAdmission(identity, routes, std::chrono::steady_clock::now() + std::chrono::seconds(31));
    CHECK(resumed.action == bahamut::world::WorldClientSessionAction::SessionStarted);
    CHECK(registry.IsCurrentPeer(identity));
}

TEST_CASE("AlreadyActive while replacement waits does not throttle its source", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry = MakeRegistry();
    const auto         routes   = MakeRouteTable();
    for (const auto credential : { 777U, 778U })
    {
        EnqueueAdmissionLookup(fake);
        fake.db.enqueueUpdate(1);
        REQUIRE(registry.ApplySessionId(*MakeSessionFrame(credential), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.96").Succeeded());
    }
    for (std::uint32_t attempt = 0; attempt < 6; ++attempt)
    {
        EnqueueAdmissionLookup(fake);
        const auto refused = registry.ApplySessionId(*MakeSessionFrame(779), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.96");
        CHECK(refused.error == bahamut::world::WorldClientSessionError::AlreadyActive);
        CHECK_FALSE(refused.backendSend.has_value());
    }
    EnqueueAdmissionLookup(fake, false);
    CHECK(registry.ApplySessionId(*MakeSessionFrame(780), bahamut::protocol::ConnectionType::Zone, 193, routes, "192.0.2.96").error == bahamut::world::WorldClientSessionError::AdmissionRejected);
}

TEST_CASE("replacement preserves its companion chat in either arrival order", "[world][session][admission][world-session-key]")
{
    ScopedFakeDatabase fake;
    auto               registry     = MakeRegistry();
    const auto         routes       = MakeRouteTable();
    const auto         sessionFrame = [&](std::uint32_t credential, bahamut::protocol::ConnectionType channel)
    {
        EnqueueAdmissionLookup(fake);
        fake.db.enqueueUpdate(1);
        return registry.ApplySessionId(*MakeSessionFrame(credential), channel, 193, routes, "192.0.2.93");
    };
    REQUIRE(sessionFrame(777, bahamut::protocol::ConnectionType::Zone).Succeeded());
    const auto                             originalChat = sessionFrame(777, bahamut::protocol::ConnectionType::Chat);
    const bahamut::world::WorldPeerChannel oldChatIdentity{ originalChat.channel, originalChat.sessionId, originalChat.admissionCredential, originalChat.connectionGeneration };
    bahamut::world::WorldClientSessionPlan chat;
    bahamut::world::WorldClientSessionPlan zone;
    SECTION("chat arrives before zone")
    {
        chat = sessionFrame(778, bahamut::protocol::ConnectionType::Chat);
        zone = sessionFrame(778, bahamut::protocol::ConnectionType::Zone);
    }
    SECTION("zone arrives before chat")
    {
        zone = sessionFrame(778, bahamut::protocol::ConnectionType::Zone);
        chat = sessionFrame(778, bahamut::protocol::ConnectionType::Chat);
    }
    REQUIRE(chat.Succeeded());
    REQUIRE(zone.action == bahamut::world::WorldClientSessionAction::WaitingForSave);
    REQUIRE(chat.clientSends.size() == 2);
    CHECK(chat.clientSends[1] == bahamut::world::WorldClientSendIntent::WorldHandshake);
    const bahamut::world::WorldPeerChannel chatIdentity{ chat.channel, chat.sessionId, chat.admissionCredential, chat.connectionGeneration };
    const bahamut::world::WorldPeerChannel zoneIdentity{ zone.channel, zone.sessionId, zone.admissionCredential, zone.connectionGeneration };
    CHECK_FALSE(registry.IsCurrentPeer(oldChatIdentity));
    CHECK(registry.IsCurrentPeer(chatIdentity));
    CHECK(registry.IsWaitingForSave(zoneIdentity));
    registry.CancelWaitingAdmission(zoneIdentity);
    CHECK_FALSE(registry.IsCurrentPeer(chatIdentity));
    CHECK_FALSE(registry.IsCurrentPeer(zoneIdentity));
    CHECK(registry.GetRetiringMapOwner(kCharacterId) != nullptr);
}
