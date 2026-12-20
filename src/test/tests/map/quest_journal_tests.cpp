#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string_view>

#include "actor/character_state.h"
#include "common/db/keyed_fake_database.h"
#include "crafting/synthesis_session.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "guildleve_schedule.h"
#include "harness/character_interface_database.h"
#include "harness/level_growth_harness.h"
#include "harness/packet_opcode.h"
#include "harness/payload_read.h"
#include "harness/require.h"
#include "hash/murmur2.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "lua/recipes.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/opcodes.h"
#include "quest_journal.h"
#include "quest_progression.h"
#include "session_lifecycle.h"
#include "tests/map/item_change_saves.h"

namespace
{

bool PayloadMatchesString(
    const bahamut::protocol::SubPacket& packet,
    std::size_t                         offset,
    std::string_view                    value)
{
    if (packet.payload.size() < offset + value.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (packet.payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Quest scenario property name names the player work slot", "[map][quest-journal]")
{
    BAHAMUT_REQUIRE(bahamut::map::BuildQuestScenarioPropertyName(3) == "playerWork.questScenario[3]", "quest journal property name should match playerWork path");
}

TEST_CASE("Quest journal update packet sets the scenario property for a slot", "[map][quest-journal]")
{
    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::map::BuildQuestJournalUpdatePacket(
            0x100,
            3,
            bahamut::map::kCharacterScenarioQuestPrefix | 110005U);

    BAHAMUT_REQUIRE(packet.has_value(), "quest journal update packet should build");

    const std::uint32_t expectedPropertyId =
        bahamut::hash::MurmurHash2("playerWork.questScenario[3]");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetActorProperty), "quest journal update should use SetActorProperty");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "quest journal update should use player actor source");
    BAHAMUT_REQUIRE(packet->payload.size() == bahamut::protocol::map::kSetActorPropertyPayloadSize, "quest journal update should use SetActorProperty payload size");
    BAHAMUT_REQUIRE(packet->payload[0] == 0x1C, "quest journal update should write running byte total");
    BAHAMUT_REQUIRE(packet->payload[1] == 0x04, "quest journal update should encode uint32 property value");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, 0x02) == expectedPropertyId, "quest journal update should write questScenario property hash");
    BAHAMUT_REQUIRE(ReadUInt32At(packet->payload, 0x06) == (bahamut::map::kCharacterScenarioQuestPrefix | 110005U), "quest journal update should write packed quest actor id");
    BAHAMUT_REQUIRE(packet->payload[0x0A] == 0x94, "quest journal update should write playerWork journal target marker");
    BAHAMUT_REQUIRE(PayloadMatchesString(*packet, 0x0B, bahamut::map::kQuestJournalTargetName), "quest journal update should write playerWork journal target");
}

TEST_CASE("Quest journal update packet rejects a missing actor and an invalid slot", "[map][quest-journal]")
{
    std::optional<bahamut::protocol::SubPacket> zeroActor =
        bahamut::map::BuildQuestJournalUpdatePacket(0, 0, 0);
    std::optional<bahamut::protocol::SubPacket> invalidSlot =
        bahamut::map::BuildQuestJournalUpdatePacket(
            0x100,
            bahamut::map::kQuestJournalScenarioSlotCount,
            0);

    BAHAMUT_REQUIRE(!zeroActor.has_value(), "quest journal update should reject missing actor");
    BAHAMUT_REQUIRE(!invalidSlot.has_value(), "quest journal update should reject slots outside range");
}

TEST_CASE("Quest transition names are namespaced and bounded", "[map][quest-journal]")
{
    const std::optional<std::string> marker =
        bahamut::map::BuildQuestTransitionMarkerName(110005, "food:rumor_1");
    const std::optional<std::string> malformed =
        bahamut::map::BuildQuestTransitionMarkerName(110005, "rumor_1");
    const std::optional<std::string> invalidCharacter =
        bahamut::map::BuildQuestTransitionMarkerName(110005, "food:rumor 1");

    BAHAMUT_REQUIRE(bahamut::map::BuildQuestProgVarName(110005) == "Quest[110005]Prog", "quest Prog var should use the quest namespace");
    BAHAMUT_REQUIRE((marker.has_value() && *marker == "Quest[110005]Milestone:food:rumor_1"), "quest milestone var should include a content namespace");
    BAHAMUT_REQUIRE((!malformed.has_value() && !invalidCharacter.has_value()), "quest milestone names should reject unnamespaced or unsafe values");
}

} // namespace

TEST_CASE("Guildleve UTC boundaries preserve cursors across phase changes", "[map][quest-journal]")
{
    using namespace bahamut::map;
    constexpr std::int64_t day   = 86400;
    const auto             first = AdvanceGuildleveBoundary(day + 3 * 3600 - 1, 0, 540 * 60);
    REQUIRE(first);
    CHECK(first->nextBoundaryUtc == day + 3 * 3600);
    const auto exact = AdvanceGuildleveBoundary(day + 3 * 3600, first->lastBoundaryUtc, 540 * 60);
    REQUIRE(exact);
    CHECK(exact->elapsedBoundaries == 1);
    const auto switched = AdvanceGuildleveBoundary(day + 5 * 3600, exact->lastBoundaryUtc, -300 * 60);
    REQUIRE(switched);
    CHECK(switched->elapsedBoundaries == 0);
    CHECK(switched->nextBoundaryUtc == day + 17 * 3600);
    const auto next = AdvanceGuildleveBoundary(day + 17 * 3600, switched->lastBoundaryUtc, -300 * 60);
    REQUIRE(next);
    CHECK(next->elapsedBoundaries == 1);
    CHECK(next->nextBoundaryUtc == 2 * day + 5 * 3600);
    const auto rollback = AdvanceGuildleveBoundary(day, next->lastBoundaryUtc, -300 * 60);
    REQUIRE(rollback);
    CHECK(rollback->elapsedBoundaries == 0);
    CHECK(rollback->lastBoundaryUtc == next->lastBoundaryUtc);
    const auto missed = AdvanceGuildleveBoundary(8 * day + 5 * 3600, next->lastBoundaryUtc, -300 * 60);
    REQUIRE(missed);
    CHECK(missed->elapsedBoundaries == 13);
    CHECK(AccrueGuildleveAllowance(0, 0) == 0);
    CHECK(AccrueGuildleveAllowance(8, 1) == 12);
    CHECK(AccrueGuildleveAllowance(98, 1) == 99);
    CHECK(AccrueGuildleveAllowance(99, 1000) == 99);
    const auto capped = AdvanceGuildleveBoundary(8 * day + 5 * 3600, missed->lastBoundaryUtc, -300 * 60);
    REQUIRE(capped);
    CHECK(capped->elapsedBoundaries == 0);
    CHECK(AccrueGuildleveAllowance(98, capped->elapsedBoundaries) == 98);
}

TEST_CASE("Guildleve publisher initializes once and does not publish failed saves", "[map][quest-journal]")
{
    using namespace bahamut::map;
    using bahamut::db::testing::Row;
    bahamut::db::testing::KeyedFakeDatabase     database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { Row{ 7 } });
    constexpr const char* read   = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
    constexpr const char* insert = "INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)";
    constexpr const char* update = "UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?";
    database.onSelect(read, { "allowance", "last_boundary_utc" });
    database.onUpdate(insert, 1);
    database.onSelect(std::string(kReadPublisherRegionalSql), { "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed" });
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
    database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" });
    database.onSelect(std::string(kReadPublisherHistorySql), { "guildleve_id" });
    database.onUpdate("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 0, ?, ?)", 1);
    const auto first = OpenGuildlevePublisher(7, 1000457, 30, {}, 100000, 540 * 60).visit;
    REQUIRE(first.saveResult.Succeeded());
    CHECK(first.allowance == 8);
    CHECK(first.nextBoundaryUtc == 140400);
    database.onSelect(read, { "allowance", "last_boundary_utc" }, { Row{ 8, 97200 } });
    database.onUpdate(update, 0);
    const auto repeat = OpenGuildlevePublisher(7, 1000457, 30, {}, 100001, 540 * 60).visit;
    REQUIRE(repeat.saveResult.Succeeded());
    CHECK(repeat.allowance == 8);
    CHECK(repeat.nextBoundaryUtc == first.nextBoundaryUtc);
    database.onFailure("COMMIT", 1);
    const auto failed = OpenGuildlevePublisher(7, 1000457, 30, {}, 100002, 540 * 60).visit;
    CHECK_FALSE(failed.saveResult.Succeeded());
    CHECK(failed.allowance == 0);
    CHECK(failed.nextBoundaryUtc == 0);
    CHECK(database.calls.back().query == "ROLLBACK");
}

namespace
{

using PublisherDatabase                                 = bahamut::db::testing::KeyedFakeDatabase;
using PublisherRow                                      = bahamut::db::testing::Row;
constexpr const char*          publisherAllowanceRead   = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ? FOR UPDATE";
constexpr const char*          publisherCycleInsert     = "INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 0, ?, ?)";
constexpr const char*          publisherCycleUpdate     = "UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 0";
const std::vector<std::string> publisherRegionalColumns = {
    "slot", "guildleve_id", "attempt_state", "attempt_count", "reward_gil", "reward_exp", "difficulty", "completion_time", "reward_claimed"
};

const std::vector<std::string> terminalColumns = { "commission_id", "slot", "quest_id", "abandoned", "completed", "variant", "first_attempt_generation", "attempt_generation", "attempt_state", "attempts_remaining", "terminal_outcome", "reward_item_id", "reward_quantity" };

void ConfigurePublisherDatabase(PublisherDatabase& database)
{
    using namespace bahamut::map;
    database.onSelect("SELECT id FROM chara WHERE id = ? FOR UPDATE", { "id" }, { PublisherRow{ 7 } });
    database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 8, 97200 } });
    database.onUpdate("UPDATE chara_guildleve_allowance SET allowance = ?, last_boundary_utc = ? WHERE character_id = ?", 1);
    database.onUpdate("UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?", 1);
    database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
    database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" });
    database.onSelect(std::string(kReadPublisherHistorySql), { "guildleve_id" });
    database.onSelect(std::string(kReadFactionCreditsSql), { "faction_id", "credits" });
    database.onUpdate(std::string(kDebitFactionCreditsSql), 1);
    database.onUpdate(std::string(kSavePublisherOfferSql), 1);
    database.onUpdate(std::string(kDeletePublisherOfferSql), 1);
    database.onUpdate(publisherCycleInsert, 1);
    database.onUpdate(publisherCycleUpdate, 1);
    database.onUpdate(std::string(kInsertPublisherRegionalSql), 1);
    database.onUpdate(std::string(kRetryPublisherRegionalSql), 1);
    database.onSelect(std::string(kReadPublisherTerminalSql), { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" });
    database.onSelect(std::string(kReadPublisherLastAttemptSql), { "last_attempt" });
    database.onUpdate(std::string(kSavePublisherTerminalSql), 1);
    database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" });
    database.onSelect(std::string(kReadLocalPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
    database.onSelect(std::string(kReadLocalPublisherCycleSql), { "last_boundary_utc", "last_generation" });
    database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), { "slot", "quest_id", "abandoned", "completed", "variant", "attempt_generation", "attempt_state", "attempts_remaining" });
    database.onSelect(std::string(kReadLocalGuildleveCraftGenerationsSql), { "attempt_generation" });
    database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), terminalColumns);
    database.onSelect(std::string(kReadLocalGuildleveCraftsSql), { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" });
    database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { PublisherRow{ 500 } });
    database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity", "extra_reward_selected" });
    database.onUpdate(std::string(kInsertLocalGuildleveAppraisalSql), 1);
    database.onUpdate(std::string(kInsertLocalGuildleveAttemptSql), 1);
    database.onUpdate(std::string(kRetryLocalGuildleveAttemptSql), 1);
    database.onUpdate(std::string(kSaveLocalPublisherOfferSql), 1);
    database.onUpdate(std::string(kDeleteLocalPublisherOfferSql), 1);
    database.onUpdate("INSERT INTO chara_guildleve_offer_cycle (character_id, publisher_id, category, last_boundary_utc, last_generation) VALUES (?, ?, 2, ?, ?)", 1);
    database.onUpdate("UPDATE chara_guildleve_offer_cycle SET last_boundary_utc = ?, last_generation = ? WHERE character_id = ? AND publisher_id = ? AND category = 2", 1);
}

std::size_t PublisherQueryCount(const PublisherDatabase& database, std::string_view query)
{
    return std::count_if(database.calls.begin(), database.calls.end(), [&](const auto& call)
                         {
                             return call.query == query;
                         });
}

} // namespace

TEST_CASE("Guildleve publisher preserves source holes and saved reconciliation", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ 0, 3, 1000000, 42 } });
    database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200, 42 } });
    GuildlevePublisherDefinition definition;
    definition.guildleveId  = 12487;
    definition.level        = 30;
    definition.freshQuote   = GuildlevePublisherQuote{ 500, 200 };
    std::vector definitions = { definition };
    const auto  first       = OpenGuildlevePublisher(7, 1000457, 30, definitions, 100000, 540 * 60);
    REQUIRE(first.visit.saveResult.Succeeded());
    const auto gridaniaPacks = std::count_if(kGuildlevePublisherPacks.begin(), kGuildlevePublisherPacks.end(), [](const auto& pack)
                                             {
                                                 return pack.publisherId == 1000457;
                                             });
    REQUIRE(first.packs.size() == static_cast<std::size_t>(gridaniaPacks));
    CHECK(first.packs[3].packId == 204);
    for (std::size_t slot = 0; slot < 8; ++slot)
    {
        CHECK(first.packs[3].offers[slot].guildleveId == (slot == 6 ? 12487 : 0));
    }
    CHECK(first.packs[3].offers[6].generation == 43);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ 0, 3, 1000000, 42 }, PublisherRow{ 204, 6, 12487, 43 } });
    database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200, 43 } });
    const auto stable = OpenGuildlevePublisher(7, 1000457, 30, definitions, 100001, 540 * 60);
    REQUIRE(stable.visit.saveResult.Succeeded());
    CHECK(stable.packs[3].offers[6].generation == 43);
    CHECK(PublisherQueryCount(database, kSavePublisherOfferSql) == 1);
    definition.guildleveId = 12481;
    definitions.push_back(definition);
    const auto backfilled = OpenGuildlevePublisher(7, 1000457, 30, definitions, 100002, 540 * 60);
    REQUIRE(backfilled.visit.saveResult.Succeeded());
    CHECK(backfilled.packs[3].offers[0].guildleveId == 12481);
    CHECK(backfilled.packs[3].offers[0].generation == 44);
    CHECK(backfilled.packs[3].offers[6].generation == 43);
    database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, 0, 1, 0, 0, 0, 0, 0 } });
    definitions.clear();
    const auto disabled = OpenGuildlevePublisher(7, 1000457, 30, definitions, 140400, 540 * 60);
    REQUIRE(disabled.visit.saveResult.Succeeded());
    CHECK(disabled.packs[3].offers[6].guildleveId == 0);
    CHECK(PublisherQueryCount(database, kDeletePublisherOfferSql) == 0);
    database.onFailure("COMMIT", 1);
    const auto failed = OpenGuildlevePublisher(7, 1000457, 30, definitions, 140401, 540 * 60);
    CHECK_FALSE(failed.visit.saveResult.Succeeded());
    CHECK(failed.packs.empty());
    CHECK(failed.visit.allowance == 0);
}

TEST_CASE("Guildleve publisher shows the gil its accept freezes for every packed leve", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    std::set<std::uint16_t> ids;
    for (const auto& pack : kGuildlevePublisherPacks)
    {
        for (std::size_t index = 0; index < pack.count; ++index)
        {
            ids.insert(pack.guildleveIds[index]);
        }
    }
    // A quote no pack row could carry, so a display read from anywhere else cannot match.
    std::vector<GuildlevePublisherDefinition> definitions;
    for (const auto id : ids)
    {
        GuildlevePublisherDefinition definition;
        definition.guildleveId = id;
        definition.level       = 1;
        definition.freshQuote  = GuildlevePublisherQuote{ 1000U + id, 5 };
        definitions.push_back(definition);
    }
    std::set<std::uint16_t> shown;
    for (const auto publisherId : { 1500001U, 1000457U, 1001371U })
    {
        database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" });
        const auto snapshot = OpenGuildlevePublisher(7, publisherId, 50, definitions, 100000, 540 * 60);
        REQUIRE(snapshot.visit.saveResult.Succeeded());
        for (const auto& pack : snapshot.packs)
        {
            for (std::size_t slot = 0; slot < pack.offers.size(); ++slot)
            {
                const auto& offer = pack.offers[slot];
                if (offer.guildleveId == 0)
                {
                    continue;
                }
                INFO(offer.guildleveId);
                shown.insert(offer.guildleveId);
                CHECK(offer.gil == 1000U + offer.guildleveId);
                database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ static_cast<std::int64_t>(pack.packId), static_cast<std::int64_t>(slot), static_cast<std::int64_t>(offer.guildleveId), offer.generation } });
                const auto accepted = AcceptGuildlevePublisherOffer(7, publisherId, pack.packId, static_cast<std::uint8_t>(slot + 1), offer.guildleveId, offer.generation, false, definitions);
                REQUIRE(accepted.saveResult.Succeeded());
                REQUIRE(accepted.applied);
                CHECK(accepted.journal.rewardGil == offer.gil);
            }
        }
    }
    // Each pack of nine omits one candidate per visit, so a leve may be absent from a single
    // visit only there.
    for (const auto id : ids)
    {
        const bool nineCandidate = (id >= 10901 && id <= 10909) || (id >= 10921 && id <= 10929) || (id >= 11701 && id <= 11709) || (id >= 11721 && id <= 11729) || (id >= 12501 && id <= 12509) || (id >= 12521 && id <= 12529) || (id >= 1111 && id <= 1119);
        CHECK((shown.contains(id) || nineCandidate));
    }
}

TEST_CASE("Guildleve publisher offer gil follows a held attempt and a fresh Retry quote", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    GuildlevePublisherDefinition definition;
    definition.guildleveId        = 12487;
    definition.level              = 30;
    definition.freshQuote         = GuildlevePublisherQuote{ 500, 200 };
    const std::vector definitions = { definition };
    for (const auto& [state, expected] : { std::pair{ 0, 77U }, std::pair{ 1, 77U }, std::pair{ 2, 500U }, std::pair{ 3, 500U } })
    {
        INFO(state);
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, state, 1, 77, 5, 0, 0, 0 } });
        const auto snapshot = OpenGuildlevePublisher(7, 1000457, 30, definitions, 100000, 540 * 60);
        REQUIRE(snapshot.visit.saveResult.Succeeded());
        CHECK(snapshot.packs[3].offers[6].guildleveId == 12487);
        CHECK(snapshot.packs[3].offers[6].gil == expected);
    }
}

TEST_CASE("Guildleve local offers share the owner and retain source variant slots", "[map][guildleve][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    // Exact published passive_guildleve_craft rows; all six fields per variant remain source values.
    MapLuaLocalGuildleveEntry blacksmith;
    blacksmith.guildleveId         = 120005;
    blacksmith.recommendedClass    = 30;
    blacksmith.issuingLocation     = 1051;
    blacksmith.guildleveLocation   = 1014;
    blacksmith.deliveryDisplayName = 1400065;
    blacksmith.unknown             = { 361, 362, 363, 364 };
    blacksmith.variants            = { MapLuaLocalGuildleveVariant{ 1, 4030001, 2, 4, 1, 6020004, 1 },
                                       { 2, 4030001, 3, 5, 1, 8032501, 1 },
                                       { 3, 4030001, 4, 6, 1, 8070320, 1 },
                                       { 4, 4030001, 5, 7, 1, 8080615, 1 } };
    MapLuaLocalGuildleveEntry leatherworker;
    leatherworker.guildleveId         = 120006;
    leatherworker.recommendedClass    = 34;
    leatherworker.issuingLocation     = 1051;
    leatherworker.guildleveLocation   = 1014;
    leatherworker.deliveryDisplayName = 1400065;
    leatherworker.unknown             = { 361, 362, 363, 364 };
    leatherworker.variants            = { MapLuaLocalGuildleveVariant{ 1, 8031315, 2, 4, 1, 6060008, 1 },
                                          { 2, 8031315, 3, 5, 1, 8032501, 1 },
                                          { 3, 8031315, 4, 6, 1, 8070320, 1 },
                                          { 4, 8031315, 5, 7, 1, 8080615, 1 } };
    const std::array definitions      = { blacksmith, leatherworker };
    SECTION("disabled registry does not initialize or advance any owner")
    {
        const auto disabled = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, {}, 100000, 540 * 60);
        CHECK_FALSE(disabled.enabled);
        CHECK(disabled.packs.empty());
        CHECK(database.calls.empty());
    }
    SECTION("a pending first visit initializes the one shared allowance owner")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" });
        const std::string initialize = "INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)";
        database.onUpdate(initialize, 1);
        const auto first = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, definitions, 100000, 540 * 60);
        REQUIRE(first.visit.saveResult.Succeeded());
        CHECK(first.visit.allowance == 8);
        CHECK(PublisherQueryCount(database, initialize) == 1);
        CHECK(PublisherQueryCount(database, kReadPublisherCycleSql) == 0);
    }
    SECTION("one category cycle covers exact class and fixed variant packs")
    {
        const auto first = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, definitions, 100000, 540 * 60);
        REQUIRE(first.enabled);
        REQUIRE(first.visit.saveResult.Succeeded());
        CHECK(first.visit.allowance == 8);
        REQUIRE(first.packs.size() == 1);
        const auto& pack = first.packs.front();
        CHECK(pack.classId == bahamut::ClassId::Bsm);
        CHECK(pack.rank == 1);
        std::vector<PublisherRow> stored;
        std::uint64_t             generation = 0;
        for (const auto& call : database.calls)
        {
            if (call.query != kSaveLocalPublisherOfferSql)
            {
                continue;
            }
            REQUIRE(call.params.size() == 8);
            using bahamut::db::testing::ParamAs;
            const auto packId          = ParamAs<std::uint16_t>(call.params[2]);
            const auto slot            = ParamAs<std::uint8_t>(call.params[3]);
            const auto id              = ParamAs<std::uint32_t>(call.params[4]);
            const auto savedGeneration = ParamAs<std::uint64_t>(call.params[5]);
            stored.push_back(PublisherRow{ static_cast<std::int64_t>(packId), static_cast<std::int64_t>(slot), static_cast<std::int64_t>(id), savedGeneration });
            generation = std::max(generation, savedGeneration);
        }
        REQUIRE(stored.size() == 8);
        for (std::size_t slot = 0; slot < pack.offers.size(); ++slot)
        {
            CHECK(pack.offers[slot].guildleveId == 120005);
            CHECK(pack.offers[slot].variant == slot + 1);
            CHECK(pack.offers[slot].generation > 0);
        }
        database.onSelect(std::string(kReadLocalPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, stored);
        database.onSelect(std::string(kReadLocalPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200, generation } });
        const auto saves      = PublisherQueryCount(database, kSaveLocalPublisherOfferSql);
        const auto otherClass = OpenLocalGuildlevePublisher(7, 1000455, 34, 50, definitions, 100001, 540 * 60);
        REQUIRE(otherClass.enabled);
        REQUIRE(otherClass.packs.size() == 1);
        CHECK(otherClass.packs.front().classId == bahamut::ClassId::Wvr);
        CHECK(PublisherQueryCount(database, kSaveLocalPublisherOfferSql) == saves);
        const auto missed = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, definitions, 226800, 540 * 60);
        REQUIRE(missed.visit.saveResult.Succeeded());
        CHECK(missed.visit.allowance == 20);
        CHECK(PublisherQueryCount(database, kSaveLocalPublisherOfferSql) == saves + 8);
        CHECK(PublisherQueryCount(database, kReadPublisherCycleSql) == 0);
        CHECK(PublisherQueryCount(database, kReadPublisherOffersSql) == 0);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
    }
    SECTION("legacy opaque identity and its exact saved slot survive refresh")
    {
        const auto packId = static_cast<std::uint16_t>((30U << 8U) | 1U);
        database.onSelect(std::string(kReadLocalPublisherJournalSql), { "slot", "quest_id", "abandoned", "completed" }, { PublisherRow{ 12, 120005, 1, 1 } });
        database.onSelect(std::string(kReadLocalPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ static_cast<std::int64_t>(packId), 0, 120005, 42 } });
        database.onSelect(std::string(kReadLocalPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200, 42 } });
        const auto refreshed = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, definitions, 140400, 540 * 60);
        REQUIRE(refreshed.visit.saveResult.Succeeded());
        REQUIRE(refreshed.packs.size() == 1);
        CHECK(refreshed.packs.front().offers[0].accepted);
        CHECK(refreshed.packs.front().offers[0].generation == 42);
        CHECK(PublisherQueryCount(database, kDeleteLocalPublisherOfferSql) == 0);
        for (const auto& call : database.calls)
        {
            CHECK_FALSE(call.query.starts_with("UPDATE chara_quest_guildleve_local"));
        }
    }
    SECTION("unsaved reconciliation publishes no replacement")
    {
        database.onFailure("COMMIT", 1);
        const auto failed = OpenLocalGuildlevePublisher(7, 1000455, 30, 50, definitions, 100000, 540 * 60);
        CHECK_FALSE(failed.visit.saveResult.Succeeded());
        CHECK_FALSE(failed.enabled);
        CHECK(failed.packs.empty());
        CHECK(failed.visit.allowance == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
}

TEST_CASE("Guildleve nine-candidate calibration persists and covers cycles", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    std::vector<GuildlevePublisherDefinition> definitions;
    for (std::uint16_t id = 10901; id <= 10909; ++id)
    {
        GuildlevePublisherDefinition definition;
        definition.guildleveId = id;
        definition.level       = 40;
        definition.freshQuote  = GuildlevePublisherQuote{ 500, 200 };
        definitions.push_back(definition);
    }
    std::set<std::uint16_t> coverage;
    std::uint64_t           floor = 0;
    for (std::int64_t cycle = 0; cycle < 9; ++cycle)
    {
        const auto now      = 100000 + cycle * kGuildleveBoundarySeconds;
        const auto snapshot = OpenGuildlevePublisher(7, 1500001, 40, definitions, now, 540 * 60);
        REQUIRE(snapshot.visit.saveResult.Succeeded());
        const auto&               offers = snapshot.packs[5].offers;
        std::vector<PublisherRow> rows;
        for (std::size_t slot = 0; slot < 8; ++slot)
        {
            REQUIRE(offers[slot].guildleveId != 0);
            coverage.insert(offers[slot].guildleveId);
            floor = std::max(floor, offers[slot].generation);
            rows.push_back(PublisherRow{ 6, static_cast<std::int64_t>(slot), static_cast<std::int64_t>(offers[slot].guildleveId), offers[slot].generation });
        }
        database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, rows);
        database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200 + cycle * kGuildleveBoundarySeconds, floor } });
        const auto reopened = OpenGuildlevePublisher(7, 1500001, 40, definitions, now + 1, 540 * 60);
        REQUIRE(reopened.visit.saveResult.Succeeded());
        for (std::size_t slot = 0; slot < 8; ++slot)
        {
            CHECK(reopened.packs[5].offers[slot].guildleveId == offers[slot].guildleveId);
            CHECK(reopened.packs[5].offers[slot].generation == offers[slot].generation);
        }
    }
    CHECK(coverage.size() == 9);
    database.onSelect(std::string(kReadPublisherCycleSql), { "last_boundary_utc", "last_generation" }, { PublisherRow{ 97200 + 8 * kGuildleveBoundarySeconds, std::numeric_limits<std::uint64_t>::max() } });
    const auto overflow = OpenGuildlevePublisher(7, 1500001, 40, definitions, 100000 + 9 * kGuildleveBoundarySeconds, 540 * 60);
    CHECK_FALSE(overflow.visit.saveResult.Succeeded());
    CHECK(overflow.packs.empty());
}

TEST_CASE("Guildleve journal Retry charges one allowance for the expected Failed attempt", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    GuildlevePublisherDefinition definition;
    definition.guildleveId            = 12487;
    definition.freshQuote             = GuildlevePublisherQuote{ 500, 200 };
    std::vector           definitions = { definition };
    constexpr const char* debit       = "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";

    SECTION("a Failed row retries once and keeps its receipt")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 777, 888, 1, 0, 0 } });
        const auto retry = RetryRegionalGuildleve(7, 12487, 2, definitions, 100000, 540 * 60);
        REQUIRE(retry.saveResult.Succeeded());
        CHECK(retry.applied);
        CHECK(retry.charged);
        CHECK(retry.allowance == 7);
        CHECK(retry.journal.attemptCount == 3);
        CHECK(retry.journal.slot == 3);
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 1);
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 1);
        CHECK(PublisherQueryCount(database, debit) == 1);
        CHECK(PublisherQueryCount(database, kDebitFactionCreditsSql) == 0);
    }
    SECTION("a stale attempt count or another state cannot charge")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 0, 0, 0, 0, 0 } });
        CHECK_FALSE(RetryRegionalGuildleve(7, 12487, 1, definitions, 100000, 540 * 60).applied);
        for (const auto& row : { PublisherRow{ 3, 12487, 1, 2, 0, 0, 0, 0, 0 }, PublisherRow{ 3, 12487, 2, 2, 0, 0, 0, 0, 1 }, PublisherRow{ 3, 12487, 0, 2, 0, 0, 0, 0, 0 } })
        {
            database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { row });
            CHECK_FALSE(RetryRegionalGuildleve(7, 12487, 2, definitions, 100000, 540 * 60).applied);
        }
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 0);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
    SECTION("an Accepted row one attempt on heals a lost reply without a charge")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 0, 3, 777, 888, 0, 0, 0 } });
        const auto healed = RetryRegionalGuildleve(7, 12487, 2, definitions, 100000, 540 * 60);
        REQUIRE(healed.saveResult.Succeeded());
        CHECK(healed.applied);
        CHECK_FALSE(healed.charged);
        CHECK(healed.journal.attemptCount == 3);
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 0);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
    SECTION("an empty balance refuses with nothing spent")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 0, 97200 } });
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 777, 888, 1, 0, 0 } });
        const auto empty = RetryRegionalGuildleve(7, 12487, 2, definitions, 100000, 540 * 60);
        CHECK_FALSE(empty.applied);
        CHECK(empty.refusal == GuildlevePublisherRefusal::NoAllowance);
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 0);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
    SECTION("a missing definition cannot retry")
    {
        CHECK_FALSE(RetryRegionalGuildleve(7, 12487, 2, {}, 100000, 540 * 60).applied);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
}

TEST_CASE("Guildleve allowance read accrues without saving", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    constexpr const char*                       read = "SELECT allowance, last_boundary_utc FROM chara_guildleve_allowance WHERE character_id = ?";
    SECTION("a missing row reads the initial allowance")
    {
        database.onSelect(read, { "allowance", "last_boundary_utc" });
        CHECK(ReadGuildleveAllowance(7, 100000, 540 * 60) == kGuildleveInitialAllowance);
    }
    SECTION("a stored row reads its balance")
    {
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { PublisherRow{ 4, 97200 } });
        CHECK(ReadGuildleveAllowance(7, 100000, 540 * 60) == 4);
    }
    SECTION("an over-cap row is invalid")
    {
        database.onSelect(read, { "allowance", "last_boundary_utc" }, { PublisherRow{ 200, 97200 } });
        CHECK_FALSE(ReadGuildleveAllowance(7, 100000, 540 * 60).has_value());
    }
    CHECK(database.calls.size() == 1);
}

TEST_CASE("Guildleve paid admission locks exact offers and preserves Retry receipts", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ 204, 6, 12487, 53 } });
    GuildlevePublisherDefinition definition;
    definition.guildleveId  = 12487;
    definition.freshQuote   = GuildlevePublisherQuote{ 500, 200 };
    std::vector definitions = { definition };
    SECTION("fresh accepted confirmation charges once")
    {
        const auto fresh = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        REQUIRE(fresh.saveResult.Succeeded());
        CHECK(fresh.applied);
        CHECK(fresh.charged);
        CHECK(fresh.allowance == 7);
        CHECK(fresh.journal.slot == 0);
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, 0, 1, 500, 200, 0, 0, 0 } });
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 7, 97200 } });
        const auto repeated = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK(repeated.applied);
        CHECK_FALSE(repeated.charged);
        CHECK(repeated.allowance == 7);
        CHECK(repeated.journal.attemptCount == 1);
        CHECK(repeated.journal.rewardGil == 500);
        CHECK(repeated.journal.rewardExp == 200);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 1);
    }
    SECTION("fresh acceptance after an evaluated claim continues past the retained receipt")
    {
        database.onSelect(std::string(kReadPublisherLastAttemptSql), { "last_attempt" }, { PublisherRow{ 2 } });
        const auto fresh = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        REQUIRE(fresh.saveResult.Succeeded());
        CHECK(fresh.applied);
        CHECK(fresh.journal.attemptCount == 3);
        const auto inserted = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                           {
                                               return call.query == kInsertPublisherRegionalSql;
                                           });
        REQUIRE(inserted != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(inserted->params[9]) == 3);
    }
    SECTION("stale and disabled offers cannot debit")
    {
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 52, false, definitions).applied);
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 6, 12487, 53, false, definitions).applied);
        definitions.clear();
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions).applied);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
    }
    SECTION("Active compatibility completion cannot be paid Retry")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 1, 2, 777, 888, 1, 0, 0 } });
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, true, definitions).applied);
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions).applied);
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 0);
    }
    SECTION("regional cap refuses a ninth journal entry")
    {
        std::vector<PublisherRow> rows;
        for (std::int64_t slot = 0; slot < 8; ++slot)
        {
            rows.push_back(PublisherRow{ slot, 12421 + slot, 0, 1, 0, 0, 0, 0, 0 });
        }
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, rows);
        CHECK_FALSE(AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions).applied);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
    }
    SECTION("inherited Failed Retry preserves quote and history before charging")
    {
        definitions[0].freshQuote.reset();
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 777, 888, 1, 0, 0 } });
        const auto retry = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, true, definitions);
        REQUIRE(retry.saveResult.Succeeded());
        CHECK(retry.applied);
        CHECK(retry.charged);
        CHECK(retry.journal.slot == 3);
        CHECK(retry.journal.state == CharacterRegionalGuildleve::AttemptState::Accepted);
        CHECK(retry.journal.attemptCount == 3);
        CHECK(retry.journal.rewardGil == 777);
        CHECK(retry.journal.rewardExp == 888);
        const auto receipt = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kSavePublisherTerminalSql;
                                          });
        const auto reset   = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                            return call.query == kRetryPublisherRegionalSql;
                                          });
        REQUIRE(receipt != database.calls.end());
        REQUIRE(reset != database.calls.end());
        CHECK(receipt < reset);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(receipt->params[8]) == 777);
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(reset->params[0]) == 3);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(reset->params[5]) == 777);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(reset->params[6]) == 888);
    }
    SECTION("failed save publishes neither debit nor journal result")
    {
        database.onFailure("COMMIT", 1);
        const auto failed = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(failed.saveResult.Succeeded());
        CHECK_FALSE(failed.applied);
        CHECK_FALSE(failed.charged);
        CHECK(failed.journal.guildleveId == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
}

TEST_CASE("Guildleve acceptance names the player-facing refusal", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ 204, 6, 12487, 53 } });
    GuildlevePublisherDefinition definition;
    definition.guildleveId  = 12487;
    definition.freshQuote   = GuildlevePublisherQuote{ 500, 200 };
    std::vector definitions = { definition };
    SECTION("a full journal is reported as full")
    {
        std::vector<PublisherRow> rows;
        for (std::int64_t slot = 0; slot < 8; ++slot)
        {
            rows.push_back(PublisherRow{ slot, 12421 + slot, 3, 1, 0, 0, 0, 0, 0 });
        }
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, rows);
        const auto refused = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(refused.applied);
        CHECK(refused.refusal == GuildlevePublisherRefusal::JournalFull);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
    }
    SECTION("an empty allowance is reported as exhausted")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 0, 97200 } });
        const auto refused = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(refused.applied);
        CHECK(refused.refusal == GuildlevePublisherRefusal::NoAllowance);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
    }
    SECTION("a stale offer is refused without a player-facing reason")
    {
        const auto refused = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 52, false, definitions);
        CHECK_FALSE(refused.applied);
        CHECK(refused.refusal == GuildlevePublisherRefusal::None);
    }
}

TEST_CASE("Guildleve faction accept debits credits once and refuses a short balance", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onSelect(std::string(kReadPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ 204, 6, 12487, 53 } });
    // A local fixture: a faction leve costing 30 credits of faction 2.
    GuildlevePublisherDefinition definition;
    definition.guildleveId  = 12487;
    definition.freshQuote   = GuildlevePublisherQuote{ 500, 200 };
    definition.faction      = 2;
    definition.factionLeve  = true;
    definition.creditCost   = 30;
    definition.creditReward = 10;
    std::vector definitions = { definition };
    const auto  balance     = [&](const std::int64_t credits)
    {
        database.onSelect(std::string(kReadFactionCreditsSql), { "faction_id", "credits" }, { PublisherRow{ 1, 500 }, PublisherRow{ 2, credits } });
    };
    SECTION("the snapshot shows the balances")
    {
        balance(100);
        const auto snapshot = OpenGuildlevePublisher(7, 1000457, 30, definitions, 100000, 540 * 60);
        REQUIRE(snapshot.visit.saveResult.Succeeded());
        CHECK(snapshot.credits[0] == 500);
        CHECK(snapshot.credits[1] == 100);
        CHECK(snapshot.credits[2] == 0);
    }
    SECTION("a fresh accept debits the cost with the allowance")
    {
        balance(30);
        const auto fresh = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        REQUIRE(fresh.saveResult.Succeeded());
        CHECK(fresh.applied);
        CHECK(fresh.creditsSpent == 30);
        REQUIRE(PublisherQueryCount(database, kDebitFactionCreditsSql) == 1);
        const auto debit = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                        {
                                            return call.query == kDebitFactionCreditsSql;
                                        });
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(debit->params[0]) == 30);
        CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(debit->params[2]) == 2);
    }
    SECTION("a short balance refuses without spending the allowance")
    {
        balance(29);
        const auto refused = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(refused.applied);
        CHECK(refused.refusal == GuildlevePublisherRefusal::NoCredits);
        CHECK(PublisherQueryCount(database, kDebitFactionCreditsSql) == 0);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
    }
    SECTION("a failed debit rolls the accept back")
    {
        balance(100);
        database.onUpdate(std::string(kDebitFactionCreditsSql), 0);
        const auto failed = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(failed.applied);
        CHECK_FALSE(failed.charged);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("a failed save after the debit publishes no spend")
    {
        balance(100);
        database.onFailure("COMMIT", 1);
        const auto failed = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK_FALSE(failed.saveResult.Succeeded());
        CHECK_FALSE(failed.applied);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("a held attempt and a Retry never charge credits")
    {
        balance(0);
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, 0, 1, 500, 200, 0, 0, 0 } });
        const auto held = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK(held.applied);
        CHECK(held.creditsSpent == 0);
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 777, 888, 1, 0, 0 } });
        const auto retry = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, true, definitions);
        CHECK(retry.applied);
        CHECK(retry.creditsSpent == 0);
        CHECK(PublisherQueryCount(database, kDebitFactionCreditsSql) == 0);
    }
    SECTION("a free faction leve and an ordinary leve take no credits")
    {
        definitions[0].creditCost = 0;
        const auto costless       = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK(costless.applied);
        CHECK(costless.creditsSpent == 0);
        definitions[0].factionLeve = false;
        definitions[0].creditCost  = 30;
        const auto ordinary        = AcceptGuildlevePublisherOffer(7, 1000457, 204, 7, 12487, 53, false, definitions);
        CHECK(ordinary.applied);
        CHECK(PublisherQueryCount(database, kDebitFactionCreditsSql) == 0);
    }
}

TEST_CASE("Guildleve faction credits award once and stop at the cap", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    database.onUpdate(std::string(kAwardFactionCreditsSql), 1);
    database.onSelect(std::string(kCountEarlierClaimedCompletionsSql), { "earlier" }, { PublisherRow{ 0 } });
    CHECK(IsFirstClaimedCompletion(7, 12487, 1) == std::optional<bool>(true));
    database.onSelect(std::string(kCountEarlierClaimedCompletionsSql), { "earlier" }, { PublisherRow{ 1 } });
    CHECK(IsFirstClaimedCompletion(7, 12487, 2) == std::optional<bool>(false));
    CHECK(AwardFactionCredits(7, 1, 10));
    const auto award = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                    {
                                        return call.query == kAwardFactionCreditsSql;
                                    });
    REQUIRE(award != database.calls.end());
    // The statement itself clamps: LEAST(cap, credits + amount).
    CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(award->params[3]) == kFactionCreditCap);
    CHECK(kFactionCreditCap == 9999);
    CHECK_FALSE(AwardFactionCredits(7, 0, 10));
    CHECK_FALSE(AwardFactionCredits(7, 4, 10));
    CHECK_FALSE(AwardFactionCredits(7, 1, 0));
    CHECK_FALSE(AwardFactionCredits(7, 1, kFactionCreditCap + 1));
    CHECK_FALSE(DebitFactionCredits(7, 1, 0));
}

TEST_CASE("GM Guildleve acceptance charges like the publisher without an offer", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    GuildlevePublisherDefinition definition;
    definition.guildleveId  = 12487;
    definition.freshQuote   = GuildlevePublisherQuote{ 500, 200 };
    std::vector definitions = { definition };
    const auto  debit       = "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
    SECTION("a fresh accept charges one and reads no offer")
    {
        const auto fresh = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        REQUIRE(fresh.saveResult.Succeeded());
        CHECK(fresh.applied);
        CHECK(fresh.charged);
        CHECK(fresh.allowance == 7);
        CHECK(fresh.journal.attemptCount == 1);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 1);
        CHECK(PublisherQueryCount(database, debit) == 1);
        CHECK(PublisherQueryCount(database, kReadPublisherOffersSql) == 0);
    }
    SECTION("a missing allowance row is created with the initial balance")
    {
        // The first read finds no row; the insert makes it, and the accept then finds it.
        database.onSelectOnce(publisherAllowanceRead, { "allowance", "last_boundary_utc" });
        const std::string initialize = "INSERT INTO chara_guildleve_allowance (character_id, allowance, last_boundary_utc) VALUES (?, ?, ?)";
        database.onUpdate(initialize, 1);
        const auto fresh = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        CHECK(PublisherQueryCount(database, initialize) == 1);
        CHECK(fresh.applied);
        CHECK(fresh.allowance == 7);
    }
    SECTION("a Failed row is a Retry that charges one")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 3, 12487, 3, 2, 777, 888, 1, 0, 0 } });
        const auto retry = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        REQUIRE(retry.saveResult.Succeeded());
        CHECK(retry.charged);
        CHECK(retry.journal.slot == 3);
        CHECK(retry.journal.attemptCount == 3);
        CHECK(PublisherQueryCount(database, kRetryPublisherRegionalSql) == 1);
        CHECK(PublisherQueryCount(database, debit) == 1);
    }
    SECTION("an Accepted row is idempotent and charges nothing")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, 0, 1, 500, 200, 0, 0, 0 } });
        const auto repeated = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        CHECK(repeated.applied);
        CHECK_FALSE(repeated.charged);
        CHECK(repeated.allowance == 8);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
    SECTION("an Active row is refused")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12487, 1, 1, 500, 200, 1, 0, 0 } });
        CHECK_FALSE(AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60).applied);
        CHECK(PublisherQueryCount(database, debit) == 0);
    }
    SECTION("no allowance and a full journal refuse as the player path does")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 0, 97200 } });
        const auto exhausted = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        CHECK_FALSE(exhausted.applied);
        CHECK(exhausted.refusal == GuildlevePublisherRefusal::NoAllowance);
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 8, 97200 } });
        std::vector<PublisherRow> rows;
        for (std::int64_t slot = 0; slot < 8; ++slot)
        {
            rows.push_back(PublisherRow{ slot, 12421 + slot, 3, 1, 0, 0, 0, 0, 0 });
        }
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, rows);
        const auto full = AcceptGuildleveWithoutOffer(7, 12487, definitions, 100000, 540 * 60);
        CHECK_FALSE(full.applied);
        CHECK(full.refusal == GuildlevePublisherRefusal::JournalFull);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 0);
    }
}

TEST_CASE("Guildleve allowance restore adds one and stops at the cap", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    const auto restoredTo = [&]()
    {
        const auto written = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                              return call.query == "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
                                          });
        REQUIRE(written != database.calls.end());
        return bahamut::db::testing::ParamAs<std::uint16_t>(written->params[0]);
    };
    SECTION("one allowance comes back")
    {
        CHECK(RestoreGuildleveAllowance(7) == std::optional<std::uint16_t>(9));
        CHECK(restoredTo() == 9);
    }
    SECTION("the cap holds")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ static_cast<std::int64_t>(kGuildleveAllowanceCap), 97200 } });
        CHECK(RestoreGuildleveAllowance(7) == std::optional<std::uint16_t>(kGuildleveAllowanceCap));
        CHECK(restoredTo() == kGuildleveAllowanceCap);
    }
    SECTION("a failed save reports no balance")
    {
        database.onFailure("COMMIT", 1);
        CHECK_FALSE(RestoreGuildleveAllowance(7).has_value());
    }
}

TEST_CASE("Guildleve history evaluation clears only finished entries", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onUpdate(std::string(kDeletePublisherRegionalSql), 1);
    SECTION("Failed and claimed Completed entries leave with their receipts")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12421, 0, 1, 10, 20, 0, 0, 0 }, PublisherRow{ 1, 12422, 1, 1, 10, 20, 1, 0, 0 }, PublisherRow{ 2, 12423, 2, 2, 10, 20, 1, 500, 0 }, PublisherRow{ 3, 12424, 2, 1, 30, 40, 2, 600, 1 }, PublisherRow{ 4, 12425, 3, 3, 50, 60, 1, 700, 0 } });
        const auto evaluated = EvaluateGuildlevePublisherHistory(7);
        REQUIRE(evaluated.saveResult.Succeeded());
        CHECK(evaluated.clearedSlots == std::vector<std::uint16_t>{ 3, 4 });
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 2);
        const auto removed = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kDeletePublisherRegionalSql;
                                          });
        REQUIRE(removed != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(removed->params[1]) == 3);
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(removed->params[2]) == 12424);
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 2);
    }
    SECTION("a receipt already on file is not saved twice")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 4, 12425, 3, 3, 50, 60, 1, 700, 0 } });
        database.onSelect(std::string(kReadPublisherTerminalSql), { "difficulty", "outcome", "reward_gil", "reward_exp", "claimed" }, { PublisherRow{ 1, 3, 50, 60, 0 } });
        const auto evaluated = EvaluateGuildlevePublisherHistory(7);
        REQUIRE(evaluated.saveResult.Succeeded());
        CHECK(evaluated.clearedSlots.size() == 1);
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 0);
    }
    SECTION("live entries alone leave the journal untouched")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12421, 0, 1, 10, 20, 0, 0, 0 }, PublisherRow{ 2, 12423, 2, 2, 10, 20, 1, 500, 0 } });
        const auto evaluated = EvaluateGuildlevePublisherHistory(7);
        REQUIRE(evaluated.saveResult.Succeeded());
        CHECK(evaluated.clearedSlots.empty());
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 0);
    }
    SECTION("a failed save reports no cleared slot")
    {
        database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 4, 12425, 3, 3, 50, 60, 1, 700, 0 } });
        database.onFailure("COMMIT", 1);
        const auto evaluated = EvaluateGuildlevePublisherHistory(7);
        CHECK_FALSE(evaluated.saveResult.Succeeded());
        CHECK(evaluated.clearedSlots.empty());
    }
}

namespace
{

bahamut::map::GuildlevePublisherDefinition HistoryDefinition(std::uint16_t id, std::uint16_t level, std::uint32_t border, std::uint32_t objective, std::uint32_t location)
{
    bahamut::map::GuildlevePublisherDefinition definition;
    definition.guildleveId = id;
    definition.level       = level;
    definition.borderId    = border;
    definition.objective   = objective;
    definition.location    = location;
    definition.aims        = { 1, 0, 0, 0 };
    definition.freshQuote  = bahamut::map::GuildlevePublisherQuote{ 500, 200 };
    return definition;
}

// Six history leves on one border with three objectives and three locations, and the candidates
// the bonus may offer.
std::vector<bahamut::map::GuildlevePublisherDefinition> HistoryDefinitions()
{
    std::vector definitions = {
        HistoryDefinition(101, 20, 7, 1, 10), HistoryDefinition(102, 20, 7, 2, 11), HistoryDefinition(103, 20, 7, 3, 12), HistoryDefinition(104, 20, 7, 1, 10), HistoryDefinition(105, 20, 7, 2, 10), HistoryDefinition(106, 20, 7, 3, 10), HistoryDefinition(107, 20, 7, 1, 10), HistoryDefinition(108, 20, 7, 1, 10), HistoryDefinition(201, 20, 7, 1, 10), HistoryDefinition(202, 20, 8, 9, 99), HistoryDefinition(203, 30, 7, 1, 10), HistoryDefinition(204, 20, 7, 1, 10), HistoryDefinition(205, 20, 7, 1, 10), HistoryDefinition(206, 20, 7, 1, 10)
    };
    definitions[11].factionLeve = true;
    definitions[13].freshQuote.reset();
    return definitions;
}

const std::vector<std::uint16_t> kHistoryCandidates = { 202, 201, 203, 204, 205, 206 };

} // namespace

TEST_CASE("Guildleve history bonus offers the best candidate and prices its bonus", "[map][quest-journal]")
{
    using namespace bahamut::map;
    const auto                       definitions = HistoryDefinitions();
    const std::vector<std::uint16_t> six         = { 101, 102, 103, 104, 105, 106 };
    const std::vector<std::uint16_t> held        = { 205 };
    // 201 shares the border, objective and location. 203 is above the offer level, 204 a faction
    // leve, 205 held and 206 without a quote.
    const auto offered = SelectGuildleveHistoryBonus(six, held, kHistoryCandidates, definitions, 25, 20);
    REQUIRE(offered);
    CHECK(offered->guildleveId == 201);
    // 10 base, then 5 each for three objectives, three locations and one shared border.
    CHECK(offered->bonusPercent == 25);

    // A full history reaches ten levels higher and adds 5 per entry above six. A highest
    // level of 30 adds 5 and pulls the offer to the level-30 leve.
    const std::vector<std::uint16_t> eight = { 101, 102, 103, 104, 105, 106, 107, 108 };
    const auto                       full  = SelectGuildleveHistoryBonus(eight, held, kHistoryCandidates, definitions, 25, 30);
    REQUIRE(full);
    CHECK(full->guildleveId == 203);
    CHECK(full->bonusPercent == 40);
    const auto lower = SelectGuildleveHistoryBonus(eight, held, kHistoryCandidates, definitions, 15, 30);
    REQUIRE(lower);
    CHECK(lower->guildleveId == 201);

    // Outside six to eight entries, or with no eligible candidate, nothing is offered.
    CHECK_FALSE(SelectGuildleveHistoryBonus(std::vector<std::uint16_t>{ 101, 102, 103, 104, 105 }, held, kHistoryCandidates, definitions, 25, 20));
    const std::vector<std::uint16_t> nine = { 101, 102, 103, 104, 105, 106, 107, 108, 202 };
    CHECK_FALSE(SelectGuildleveHistoryBonus(nine, held, kHistoryCandidates, definitions, 25, 20));
    CHECK_FALSE(SelectGuildleveHistoryBonus(six, held, std::vector<std::uint16_t>{ 204, 205, 206 }, definitions, 25, 20));
}

TEST_CASE("Guildleve history bonus accept clears the history and saves the bonus leve", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onUpdate(std::string(kDeletePublisherRegionalSql), 1);
    database.onUpdate(std::string(kSavePublisherHistoryBonusSql), 1);
    // Slot 0 holds 205. Slots 1 to 6 are the history, Failed or claimed Completed.
    database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 205, 0, 1, 10, 20, 0, 0, 0 }, PublisherRow{ 1, 101, 3, 1, 10, 20, 0, 500, 0 }, PublisherRow{ 2, 102, 2, 1, 10, 20, 0, 500, 1 }, PublisherRow{ 3, 103, 3, 1, 10, 20, 0, 500, 0 }, PublisherRow{ 4, 104, 3, 1, 10, 20, 0, 500, 0 }, PublisherRow{ 5, 105, 3, 1, 10, 20, 0, 500, 0 }, PublisherRow{ 6, 106, 2, 1, 10, 20, 0, 500, 1 } });
    const auto definitions = HistoryDefinitions();
    SECTION("the offered leve takes a cleared slot, one allowance and its bonus")
    {
        const auto accepted = AcceptGuildleveHistoryBonus(7, 201, kHistoryCandidates, definitions, 25, 20, 100000, 540 * 60);
        REQUIRE(accepted.accepted.saveResult.Succeeded());
        CHECK(accepted.clearedSlots == std::vector<std::uint16_t>{ 1, 2, 3, 4, 5, 6 });
        CHECK(accepted.accepted.charged);
        CHECK(accepted.accepted.allowance == 7);
        CHECK(accepted.accepted.journal.slot == 1);
        CHECK(accepted.accepted.journal.guildleveId == 201);
        CHECK(accepted.accepted.journal.historyBonus == 25);
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 6);
        CHECK(PublisherQueryCount(database, kInsertPublisherRegionalSql) == 1);
        const auto saved = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                        {
                                            return call.query == kSavePublisherHistoryBonusSql;
                                        });
        REQUIRE(saved != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(saved->params[0]) == 25);
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(saved->params[2]) == 1);
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(saved->params[3]) == 201);
    }
    SECTION("a leve the history does not offer is refused")
    {
        const auto refused = AcceptGuildleveHistoryBonus(7, 202, kHistoryCandidates, definitions, 25, 20, 100000, 540 * 60);
        CHECK_FALSE(refused.accepted.saveResult.Succeeded());
        CHECK(refused.clearedSlots.empty());
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("an exhausted allowance keeps the history")
    {
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 0, 97200 } });
        const auto refused = AcceptGuildleveHistoryBonus(7, 201, kHistoryCandidates, definitions, 25, 20, 100000, 540 * 60);
        CHECK_FALSE(refused.accepted.saveResult.Succeeded());
        CHECK(refused.accepted.refusal == GuildlevePublisherRefusal::NoAllowance);
        CHECK(refused.clearedSlots.empty());
        CHECK(database.calls.back().query == "ROLLBACK");
    }
}

TEST_CASE("Guildleve return removes only the named Failed entry", "[map][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onUpdate(std::string(kDeletePublisherRegionalSql), 1);
    database.onSelect(std::string(kReadPublisherRegionalSql), publisherRegionalColumns, { PublisherRow{ 0, 12421, 0, 1, 10, 20, 0, 0, 0 }, PublisherRow{ 1, 12422, 1, 1, 10, 20, 0, 0, 0 }, PublisherRow{ 2, 12423, 2, 1, 30, 40, 2, 650, 0 }, PublisherRow{ 3, 12424, 2, 1, 30, 40, 2, 600, 1 }, PublisherRow{ 4, 12425, 3, 3, 50, 60, 1, 700, 0 }, PublisherRow{ 5, 12426, 3, 1, 50, 60, 1, 800, 0 } });
    SECTION("the Failed entry leaves with its receipt and frees its slot")
    {
        const auto returned = ReturnRegionalGuildleve(7, 12425);
        REQUIRE(returned.saveResult.Succeeded());
        CHECK(returned.clearedSlots == std::vector<std::uint16_t>{ 4 });
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 1);
        const auto removed = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kDeletePublisherRegionalSql;
                                          });
        REQUIRE(removed != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(removed->params[1]) == 4);
        CHECK(bahamut::db::testing::ParamAs<std::uint16_t>(removed->params[2]) == 12425);
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 1);
    }
    SECTION("Accepted and Completed entries stay")
    {
        for (const auto id : { std::uint16_t{ 12421 }, std::uint16_t{ 12424 }, std::uint16_t{ 12499 } })
        {
            const auto returned = ReturnRegionalGuildleve(7, id);
            REQUIRE(returned.saveResult.Succeeded());
            CHECK(returned.clearedSlots.empty());
        }
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 0);
    }
    SECTION("a journal Break also removes an unstarted entry and a claimed Completed one")
    {
        const auto unstarted = ReturnRegionalGuildleve(7, 12421, true);
        REQUIRE(unstarted.saveResult.Succeeded());
        CHECK(unstarted.clearedSlots == std::vector<std::uint16_t>{ 0 });
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 0);
        const auto claimed = ReturnRegionalGuildleve(7, 12424, true);
        REQUIRE(claimed.saveResult.Succeeded());
        CHECK(claimed.clearedSlots == std::vector<std::uint16_t>{ 3 });
        CHECK(PublisherQueryCount(database, kSavePublisherTerminalSql) == 1);
        const auto failed = ReturnRegionalGuildleve(7, 12425, true);
        REQUIRE(failed.saveResult.Succeeded());
        CHECK(failed.clearedSlots == std::vector<std::uint16_t>{ 4 });
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 3);
    }
    SECTION("a journal Break keeps an Active entry and an unclaimed Completed one")
    {
        for (const auto id : { std::uint16_t{ 12422 }, std::uint16_t{ 12423 } })
        {
            const auto returned = ReturnRegionalGuildleve(7, id, true);
            REQUIRE(returned.saveResult.Succeeded());
            CHECK(returned.clearedSlots.empty());
        }
        CHECK(PublisherQueryCount(database, kDeletePublisherRegionalSql) == 0);
    }
    SECTION("a failed save reports no cleared slot")
    {
        database.onFailure("COMMIT", 1);
        const auto returned = ReturnRegionalGuildleve(7, 12425);
        CHECK_FALSE(returned.saveResult.Succeeded());
        CHECK(returned.clearedSlots.empty());
    }
}

TEST_CASE("Guildleve clear packet blanks one journal slot", "[map][quest-journal]")
{
    using namespace bahamut::map;
    const auto packet = BuildRegionalGuildleveClearPacket(0x100, 3);
    REQUIRE(packet.has_value());
    CHECK(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetActorProperty));
    CHECK(packet->header.sourceId == 0x100);
    CHECK_FALSE(BuildRegionalGuildleveClearPacket(0, 3).has_value());
    CHECK_FALSE(BuildRegionalGuildleveClearPacket(0x100, 8).has_value());
}

TEST_CASE("Local Guildleve acceptance and Failed Retry keep exact variant and paid generation", "[map][guildleve][quest-journal]")
{
    using namespace bahamut::map;
    PublisherDatabase                           database;
    bahamut::db::testing::ScopedDatabaseInstall install(&database);
    ConfigurePublisherDatabase(database);
    database.onUpdate(std::string(kCloseOldLocalGuildleveCraftsSql), 0);
    const std::vector<std::string> columns = { "slot", "quest_id", "abandoned", "completed", "variant", "attempt_generation", "attempt_state", "attempts_remaining" };
    MapLuaLocalGuildleveEntry      source;
    source.guildleveId           = 120005;
    source.recommendedClass      = 30;
    source.issuingLocation       = 1051;
    source.guildleveLocation     = 1014;
    source.deliveryDisplayName   = 1400065;
    source.unknown               = { 361, 362, 363, 364 };
    source.variants              = { MapLuaLocalGuildleveVariant{ 1, 4030001, 2, 4, 1, 6020004, 1 },
                                     { 2, 4030001, 3, 5, 1, 8032501, 1 },
                                     { 3, 4030001, 4, 6, 1, 8070320, 1 },
                                     { 4, 4030001, 5, 7, 1, 8080615, 1 } };
    const std::array definitions = { source };
    const auto       pack        = static_cast<std::uint16_t>((30U << 8U) | 1U);
    database.onSelect(std::string(kReadLocalPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ static_cast<std::int64_t>(pack), 3, 120005, 42 } });
    SECTION("terminal archive clears the exact commission with one NQ reward transaction")
    {
        MapLuaLocalGuildleveEntry carpenter;
        carpenter.guildleveId                   = 120007;
        carpenter.recommendedClass              = 29;
        carpenter.variants[0]                   = { 1, 10008203, 2, 4, 1, 6010009, 1 };
        const std::array               local    = { carpenter };
        const std::vector<std::string> receipts = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" };
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 1, 1, 2, 2 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receipts, { PublisherRow{ 120007, 1, 1, 1, 17, std::string("123"), 1, 1, 40.5 }, PublisherRow{ 120007, 1, 1, 2, 17, std::string("124"), 1, 1, 50.75 } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity", "extra_reward_selected" }, { PublisherRow{ 120007, 1, 1, 1, 8, 6010009, 1, {} }, PublisherRow{ 120007, 1, 1, 2, 10, 6010009, 1, {} } });
        database.onUpdate(std::string(kArchiveLocalGuildleveTerminalSql), 1);
        database.onUpdate(std::string(kDeleteLocalGuildleveTerminalSql), 1);
        const std::string history = "INSERT INTO chara_quest_guildleve_history (character_id,guildleve_id,time_completed) SELECT ?,?,CURRENT_TIMESTAMP WHERE NOT EXISTS (SELECT 1 FROM chara_quest_guildleve_history WHERE character_id=? AND guildleve_id=?)";
        database.onUpdate(history, 1);
        database.onUpdate(std::string(kInsertServerItemSql), 1);
        database.onUpdate(std::string(kInsertCharacterInventoryItemSql), 1);
        const auto ready = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
        REQUIRE(ready.applied);
        REQUIRE(ready.journal.attempt);
        REQUIRE(ready.appraisalReady);
        LocalGuildleveTerminalReceipt expected{ ready.commissionId, ready.journal, ready.firstGeneration, LocalGuildleveTerminalReceipt::Outcome::Delivered, ready.rewardItemId, ready.plannedRewardQuantity };
        ItemChange                    grant;
        grant.item                     = {};
        grant.item.serverItemId        = 9001;
        grant.item.itemId              = 6010009;
        grant.item.quantity            = 1;
        grant.item.quality             = 1;
        grant.packageId                = kCharacterItemPackageNormal;
        const std::array    operations = { grant };
        InventorySaveResult resultCode;
        bool                replayed = false;
        database.calls.clear();
        REQUIRE(SaveLocalGuildleveTerminal(7, expected, local, operations, resultCode, replayed).Succeeded());
        CHECK(resultCode == InventorySaveResult::Saved);
        CHECK_FALSE(replayed);
        CHECK(PublisherQueryCount(database, kArchiveLocalGuildleveTerminalSql) == 1);
        CHECK(PublisherQueryCount(database, kDeleteLocalGuildleveTerminalSql) == 1);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 1);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
        auto stale = expected;
        ++stale.commissionId;
        database.calls.clear();
        CHECK_FALSE(SaveLocalGuildleveTerminal(7, stale, local, operations, resultCode, replayed).Succeeded());
        CHECK(PublisherQueryCount(database, kArchiveLocalGuildleveTerminalSql) == 0);
        auto wrong         = grant;
        wrong.item.quality = 2;
        CHECK_FALSE(SaveLocalGuildleveTerminal(7, expected, local, std::span(&wrong, 1), resultCode, replayed).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
        database.onUpdate(std::string(kDeleteLocalGuildleveTerminalSql), 0);
        CHECK_FALSE(SaveLocalGuildleveTerminal(7, expected, local, operations, resultCode, replayed).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
        database.onUpdate(std::string(kDeleteLocalGuildleveTerminalSql), 1);
        database.onFailure("COMMIT", 2006);
        CHECK_FALSE(SaveLocalGuildleveTerminal(7, expected, local, operations, resultCode, replayed).Succeeded());
        CHECK(resultCode == InventorySaveResult::Unknown);
        database.onUpdate("COMMIT", 0);
        database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), terminalColumns, { PublisherRow{ 500, 0, 120007, 0, 0, 1, 1, 1, 2, 2, 0, 6010009, 1 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns);
        database.calls.clear();
        REQUIRE(SaveLocalGuildleveTerminal(7, expected, local, operations, resultCode, replayed).Succeeded());
        CHECK(replayed);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
        CHECK(PublisherQueryCount(database, kArchiveLocalGuildleveTerminalSql) == 0);
        CHECK(PublisherQueryCount(database, history) == 0);
        CHECK(PublisherQueryCount(database, kDeleteLocalGuildleveTerminalSql) == 0);
    }
    SECTION("pre-craft abandon reserves its archive generation without a refund")
    {
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120005, 0, 0, 4, 1, 0, 7 } });
        database.onUpdate(std::string(kArchiveLocalGuildleveTerminalSql), 1);
        database.onUpdate(std::string(kDeleteLocalGuildleveTerminalSql), 1);
        const auto ready = ReadLocalGuildleveCraftSnapshot(7, 120005, definitions);
        REQUIRE(ready.applied);
        LocalGuildleveTerminalReceipt expected{ ready.commissionId, ready.journal, ready.firstGeneration, LocalGuildleveTerminalReceipt::Outcome::Abandoned, 0, 0 };
        InventorySaveResult           resultCode;
        bool                          replayed = false;
        database.calls.clear();
        REQUIRE(SaveLocalGuildleveTerminal(7, expected, definitions, {}, resultCode, replayed).Succeeded());
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
        database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), terminalColumns, { PublisherRow{ 500, 0, 120005, 0, 0, 4, 1, 1, 0, 7, 1, 0, 0 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns);
        const auto accepted = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        REQUIRE(accepted.applied);
        REQUIRE(accepted.journal.attempt);
        CHECK(accepted.journal.attempt->generation == 2);
        CHECK(accepted.charged);
    }

    SECTION("owned local synthesis persists spend and exact result through the inventory owner")
    {
        MapLuaLocalGuildleveEntry carpenter;
        carpenter.guildleveId      = 120007;
        carpenter.recommendedClass = 29;
        carpenter.variants         = { MapLuaLocalGuildleveVariant{ 1, 10008203, 2, 4, 1, 6010009, 1 },
                                       MapLuaLocalGuildleveVariant{ 2, 10008203, 3, 5, 1, 8032501, 1 },
                                       MapLuaLocalGuildleveVariant{ 3, 10008203, 4, 6, 1, 8070320, 1 },
                                       MapLuaLocalGuildleveVariant{ 4, 10008203, 5, 7, 1, 8080615, 1 } };
        const std::array local     = { carpenter };
        database.onSelect(std::string(kGetRecipesSql), { "id", "crafted_item", "crafted_quantity", "crystal0_id", "crystal0_quantity", "crystal1_id", "crystal1_quantity", "material0", "material1", "material2", "material3", "material4", "material5", "material6", "material7", "job", "level" }, { PublisherRow{ 17, 10008203, 1, 1000005, 1, 0, 0, 10008003, 0, 0, 0, 0, 0, 0, 0, "A", 1 } });
        const auto recipes = QueryRecipes().GetRecipes();
        const auto recipe  = std::find_if(recipes.entries.begin(), recipes.entries.end(), [](const auto& row)
                                          {
                                             return row.id == 17;
                                          });
        REQUIRE(recipes.Succeeded());
        REQUIRE(recipe != recipes.entries.end());
        CHECK(recipe->resultItemId == 10008203);
        CHECK(recipe->resultQuantity == 1);
        const auto                     maximum        = carpenter.variants[3].numberOfAttempts;
        const std::vector<std::string> receiptColumns = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" };
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, 4294967297LL, 0, static_cast<std::int64_t>(maximum) } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns);
        database.onUpdate(std::string(kSpendLocalGuildleveCraftSql), 1);
        database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 1);
        auto reserved = ReserveLocalGuildleveCraft(7, 120007, 4, 0x100000001ULL, *recipe, "123", local);
        REQUIRE(reserved.applied);
        REQUIRE(reserved.journal.attempt);
        CHECK(reserved.journal.attempt->state == CharacterLocalGuildleveAttempt::State::Active);
        CHECK(reserved.journal.attempt->attemptsRemaining == maximum - 1);
        REQUIRE(reserved.receipts.size() == 1);
        CHECK(reserved.receipts.front().sequence == 1);
        CHECK_FALSE(reserved.receipts.front().finalQuality);

        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, 4294967297LL, 1, static_cast<std::int64_t>(maximum - 1) } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 17, std::string("123"), 0, {}, {} } });
        database.calls.clear();
        CHECK_FALSE(ReserveLocalGuildleveCraft(7, 120007, 4, 0x100000001ULL, *recipe, "124", local).applied);
        CHECK(std::none_of(database.calls.begin(), database.calls.end(), [](const auto& call)
                           {
                               return call.query == kSpendLocalGuildleveCraftSql;
                           }));
        const std::vector<std::string>  appraisalColumns = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "appraisal_increment", "reward_item_id", "reward_quantity", "extra_reward_selected" };
        LocalGuildleveCraftResultUpdate update{ reserved.journal, reserved.receipts.front(), recipe->resultQuantity, 36.75, carpenter.variants[3].objectiveQuantity, carpenter.variants[3].rewardItemId, carpenter.variants[3].rewardQuantity };
        database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 1);
        CharacterTransactionResult saveResult;
        ItemChange                 output;
        output.kind              = ItemChangeKind::AddItem;
        output.packageId         = kCharacterItemPackageNormal;
        output.item.serverItemId = 0xB001;
        output.item.itemId       = recipe->resultItemId;
        output.item.quantity     = recipe->resultQuantity;
        output.item.quality      = 1;
        const std::array outputs = { output };
        database.onUpdate(std::string(kInsertServerItemSql), 1);
        database.onUpdate(std::string(kInsertCharacterInventoryItemSql), 1);
        database.calls.clear();
        const auto savedResult = bahamut::test::SaveLocalCraftResult(7, update, outputs);
        REQUIRE(savedResult.save.Succeeded());
        CHECK(savedResult.outcome == InventorySaveResult::Saved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 1);
        CHECK(PublisherQueryCount(database, kInsertCharacterInventoryItemSql) == 1);
        const auto resultCall = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                             {
                                                 return call.query == kFinishLocalGuildleveCraftSql;
                                             });
        REQUIRE(resultCall != database.calls.end());
        CHECK(std::get<double>(resultCall->params[1]) == 36.75);
        const auto appraisalCall = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                {
                                                    return call.query == kInsertLocalGuildleveAppraisalSql;
                                                });
        REQUIRE(appraisalCall != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(appraisalCall->params[1]) == 500);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(appraisalCall->params[6]) == 7);
        CHECK(resultCall < appraisalCall);
        const auto inventoryCall = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                {
                                                    return call.query == kInsertServerItemSql;
                                                });
        REQUIRE(inventoryCall != database.calls.end());
        CHECK(appraisalCall < inventoryCall);
        database.onUpdate(std::string(kInsertLocalGuildleveAppraisalSql), 0);
        database.calls.clear();
        saveResult = bahamut::test::SaveLocalCraftResult(7, update, outputs);
        CHECK_FALSE(saveResult.save.Succeeded());
        CHECK(saveResult.outcome == InventorySaveResult::NotSaved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
        database.onUpdate(std::string(kInsertLocalGuildleveAppraisalSql), 1);
        database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 0);
        database.calls.clear();
        saveResult = bahamut::test::SaveLocalCraftResult(7, update, outputs);
        CHECK_FALSE(saveResult.save.Succeeded());
        CHECK(saveResult.outcome == InventorySaveResult::NotSaved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
        CHECK(PublisherQueryCount(database, kInsertCharacterInventoryItemSql) == 0);
        database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 1);
        database.onFailure("COMMIT", 2006);
        saveResult = bahamut::test::SaveLocalCraftResult(7, update, outputs);
        CHECK_FALSE(saveResult.save.Succeeded());
        CHECK(saveResult.outcome == InventorySaveResult::Unknown);
        database.onUpdate("COMMIT", 0);
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 17, std::string("123"), 1, 1, 36.75 } });
        // The lost ACK recovers stored appraisal, independent of current tuning.
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 7, 8080615, 1, {} } });
        const auto savedRow = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
        REQUIRE(savedRow.applied);
        REQUIRE(savedRow.receipts.size() == 1);
        CHECK(savedRow.receipts.front().outputQuantity == 1);
        CHECK(savedRow.receipts.front().finalQuality == 36.75);
        CHECK(savedRow.appraisalReady);
        CHECK(savedRow.appraisalRating == 7);
        CHECK(savedRow.plannedRewardQuantity == 1);
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns);
        const auto held = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
        REQUIRE(held.applied);
        CHECK_FALSE(held.appraisalReady);
        database.calls.clear();
        CHECK_FALSE(ReserveLocalGuildleveCraft(7, 120007, 4, 0x100000001ULL, *recipe, "128", local).applied);
        CHECK(PublisherQueryCount(database, kSpendLocalGuildleveCraftSql) == 0);
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 7, 8080615, 1, {} } });
        // Closing a successful receipt never reclassifies it or refunds the spend.
        CHECK(CloseLocalGuildleveCraft(7, reserved.receipts.front()).applied);

        // Literal divisor and scaled-integer vectors use the real result owner.
        struct AppraisalCase
        {
            double        quality;
            double        multiplier;
            std::uint32_t increment;
        };

        const std::array cases = { AppraisalCase{ 4.999, 1.0, 0 }, AppraisalCase{ 5.0, 1.0, 1 }, AppraisalCase{ 5.001, 1.0, 1 }, AppraisalCase{ 9.0, 0.5, 0 }, AppraisalCase{ 10.0, 0.5, 1 }, AppraisalCase{ 9.0, 2.0, 2 }, AppraisalCase{ 184.99, 1.0, 36 }, AppraisalCase{ 1000.0, 1.0, 200 } };
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 17, std::string("123"), 0, {}, {} } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns);
        for (const auto& value : cases)
        {
            auto result                = update;
            result.finalQuality        = value.quality;
            result.appraisalMultiplier = value.multiplier;
            database.calls.clear();
            REQUIRE(bahamut::test::SaveLocalCraftResult(7, result, outputs).save.Succeeded());
            const auto saved = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                            {
                                                return call.query == kInsertLocalGuildleveAppraisalSql;
                                            });
            REQUIRE(saved != database.calls.end());
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(saved->params[6]) == value.increment);
        }
        // 995 / 5 floors to 199; scaling by 1.5 stores 298. A subsequent
        // 5-quality or 10-quality success reaches 299 or 300 respectively.
        for (const auto draw : { 49U, 50U })
        {
            for (const auto quality : { 5.0, 10.0 })
            {
                auto result                               = update;
                result.journal.attempt->attemptsRemaining = maximum - 2;
                result.receipt.sequence                   = 2;
                result.receipt.token                      = "129";
                result.finalQuality                       = quality;
                unsigned int draws                        = 0;
                result.extraRewardDraw                    = [&]()
                {
                    ++draws;
                    return draw;
                };
                database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, 4294967297LL, 1, static_cast<std::int64_t>(maximum - 2) } });
                database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 17, std::string("123"), 1, 1, 995.0 }, PublisherRow{ 120007, 4, 4294967297LL, 2, 17, std::string("129"), 0, {}, {} } });
                database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 4, 4294967297LL, 1, 298, 8080615, 1, {} } });
                database.calls.clear();
                REQUIRE(bahamut::test::SaveLocalCraftResult(7, result, outputs).save.Succeeded());
                CHECK(draws == (quality == 10.0 ? 1U : 0U));
                const auto saved = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                {
                                                    return call.query == kInsertLocalGuildleveAppraisalSql;
                                                });
                REQUIRE(saved != database.calls.end());
                CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(saved->params[9]) == (quality == 5.0 ? 2 : draw == 49 ? 1
                                                                                                                        : 0));
            }
        }
        // Paid Retry retains the stable commission and first persisted choice.
        auto retried                = update;
        retried.finalQuality        = 1000.0;
        retried.appraisalMultiplier = 1.5;
        unsigned int draws          = 0;
        retried.extraRewardDraw     = [&]()
        {
            ++draws;
            return 50U;
        };
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, 4294967297LL, 1, static_cast<std::int64_t>(maximum - 1) } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 4, 4294967296LL, 1, 17, std::string("123"), 1, 1, 995.0 }, PublisherRow{ 120007, 4, 4294967296LL, 2, 17, std::string("129"), 1, 1, 10.0 }, PublisherRow{ 120007, 4, 4294967297LL, 1, 17, std::string("130"), 0, {}, {} } });
        retried.receipt.token = "130";
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 4, 4294967296LL, 1, 298, 8080615, 1, {} }, PublisherRow{ 120007, 4, 4294967296LL, 2, 2, 8080615, 1, 1 } });
        database.calls.clear();
        REQUIRE(bahamut::test::SaveLocalCraftResult(7, retried, outputs).save.Succeeded());
        CHECK(draws == 0);
        // A later independent commission reads another stable ID, not that choice.
        database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { PublisherRow{ 501 } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns);
        REQUIRE(bahamut::test::SaveLocalCraftResult(7, retried, outputs).save.Succeeded());
        CHECK(draws == 1);
        database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { PublisherRow{ 500 } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns);

        // Both real source recipes produce the same objective item, but one
        // produces one unit and the other three. Success count is not credit.
        for (const auto quantity : { 1U, 3U })
        {
            for (const auto remaining : { 3U, 0U })
            {
                const auto                       sequence = carpenter.variants[0].numberOfAttempts - remaining;
                CharacterLocalGuildleve          journal{ 0, 120007, false, false, CharacterLocalGuildleveAttempt{ 1, 0x100000001ULL, CharacterLocalGuildleveAttempt::State::Active, remaining } };
                const LocalGuildleveCraftReceipt receipt{ 120007, 1, 0x100000001ULL, sequence, quantity == 1 ? 17U : 18U, "125" };
                LocalGuildleveCraftResultUpdate  result{ journal, receipt, quantity, 36.75, carpenter.variants[0].objectiveQuantity, carpenter.variants[0].rewardItemId, carpenter.variants[0].rewardQuantity };
                std::vector<PublisherRow>        prefix;
                // Old-generation output must never complete this attempt.
                prefix.push_back({ 120007, 1, 1, 1, 18, std::string("124"), 1, 3, 36.75 });
                for (std::uint32_t index = 1; index < sequence; ++index)
                {
                    prefix.push_back({ 120007, 1, 4294967297LL, static_cast<std::int64_t>(index), 17, std::string("124"), 2, {}, {} });
                }
                prefix.push_back({ 120007, 1, 4294967297LL, static_cast<std::int64_t>(sequence), static_cast<std::int64_t>(receipt.recipeId), std::string("125"), 0, {}, {} });
                database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 1, 4294967297LL, 1, static_cast<std::int64_t>(remaining) } });
                database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, prefix);
                database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 1);
                database.onUpdate(std::string(kSetLocalGuildleveCraftStateSql), 1);
                auto producedOutput              = output;
                producedOutput.item.quantity     = quantity;
                const std::array producedOutputs = { producedOutput };
                database.calls.clear();
                REQUIRE(bahamut::test::SaveLocalCraftResult(7, result, producedOutputs).save.Succeeded());
                const auto terminal = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                   {
                                                       return call.query == kSetLocalGuildleveCraftStateSql;
                                                   });
                if (quantity == 1 && remaining != 0)
                {
                    CHECK(terminal == database.calls.end());
                }
                else
                {
                    REQUIRE(terminal != database.calls.end());
                    REQUIRE(terminal->params.size() == 9);
                    CHECK_FALSE(bahamut::db::testing::ParamAs<bool>(terminal->params[7]));
                    CHECK_FALSE(bahamut::db::testing::ParamAs<bool>(terminal->params[8]));
                    CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(terminal->params[0]) == (quantity == 3 ? 2 : 3));
                    CHECK(bahamut::db::testing::ParamAs<std::uint64_t>(terminal->params[5]) == 0x100000001ULL);
                    CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(terminal->params[6]) == remaining);
                    const auto inventory = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                        {
                                                            return call.query == kInsertServerItemSql;
                                                        });
                    REQUIRE(inventory != database.calls.end());
                    CHECK(terminal < inventory);
                    // A stale terminal write rolls the result and inventory back.
                    database.onUpdate(std::string(kSetLocalGuildleveCraftStateSql), 0);
                    database.calls.clear();
                    saveResult = bahamut::test::SaveLocalCraftResult(7, result, producedOutputs);
                    CHECK_FALSE(saveResult.save.Succeeded());
                    CHECK(saveResult.outcome == InventorySaveResult::NotSaved);
                    CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 0);
                    CHECK(database.calls.back().query == "ROLLBACK");
                }
                result.journal.attempt->generation++;
                result.receipt.generation++;
                database.calls.clear();
                CHECK_FALSE(bahamut::test::SaveLocalCraftResult(7, result, producedOutputs).save.Succeeded());
                CHECK(PublisherQueryCount(database, kFinishLocalGuildleveCraftSql) == 0);
            }
        }
        // Two one-unit successes also complete the two-unit variant, while the
        // exact successful receipt and raw quality remain visible after a lost ACK.
        auto completed              = update;
        completed.journal.attempt   = CharacterLocalGuildleveAttempt{ 1, 0x100000001ULL, CharacterLocalGuildleveAttempt::State::Active, 2 };
        completed.receipt.variant   = 1;
        completed.receipt.sequence  = 2;
        completed.receipt.token     = "126";
        completed.objectiveQuantity = carpenter.variants[0].objectiveQuantity;
        completed.rewardItemId      = carpenter.variants[0].rewardItemId;
        completed.rewardQuantity    = carpenter.variants[0].rewardQuantity;
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 7, 6010009, 1, {} } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 1, 4294967297LL, 1, 2 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 17, std::string("123"), 1, 1, 36.75 }, PublisherRow{ 120007, 1, 4294967297LL, 2, 17, std::string("126"), 0, {}, {} } });
        database.onUpdate(std::string(kSetLocalGuildleveCraftStateSql), 1);
        database.onFailure("COMMIT", 2006);
        saveResult = bahamut::test::SaveLocalCraftResult(7, completed, outputs);
        CHECK_FALSE(saveResult.save.Succeeded());
        CHECK(saveResult.outcome == InventorySaveResult::Unknown);
        database.onUpdate("COMMIT", 0);
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 1, 4294967297LL, 2, 2 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 17, std::string("123"), 1, 1, 36.75 }, PublisherRow{ 120007, 1, 4294967297LL, 2, 17, std::string("126"), 1, 1, 36.75 } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 7, 6010009, 1, {} }, PublisherRow{ 120007, 1, 4294967297LL, 2, 7, 6010009, 1, {} } });
        const auto recovered = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
        REQUIRE(recovered.applied);
        REQUIRE(recovered.journal.attempt);
        CHECK(recovered.journal.attempt->state == CharacterLocalGuildleveAttempt::State::Completed);
        CHECK(recovered.appraisalReady);
        CHECK(recovered.appraisalRating == 14);
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 17, std::string("123"), 1, 1, 9.0 }, PublisherRow{ 120007, 1, 4294967297LL, 2, 17, std::string("126"), 1, 1, 9.0 } });
        database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, { PublisherRow{ 120007, 1, 4294967297LL, 1, 1, 6010009, 1, {} }, PublisherRow{ 120007, 1, 4294967297LL, 2, 1, 6010009, 1, {} } });
        const auto perSuccess = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
        REQUIRE(perSuccess.applied);
        CHECK(perSuccess.appraisalRating == 2); // floor(9/5) + floor(9/5), not floor(18/5).
        CHECK_FALSE(recovered.journal.abandoned);
        CHECK_FALSE(recovered.journal.completed);
        CHECK_FALSE(ReserveLocalGuildleveCraft(7, 120007, 1, 0x100000001ULL, *recipe, "127", local).applied);
        CHECK(CloseLocalGuildleveCraft(7, completed.receipt).applied);

        // Successive saves chain through the rows each save wrote. The fake database keeps no state,
        // so every row below is rebuilt from the previous save's recorded parameters.
        {
            constexpr std::uint64_t chainGeneration    = 0x100000001ULL;
            const auto              chainGenerationSql = static_cast<std::int64_t>(chainGeneration);
            const auto              rewardItem         = static_cast<std::int64_t>(carpenter.variants[3].rewardItemId);
            const auto              savedSettings      = ActiveMapSettings();

            struct RestoreSettings
            {
                MapSettings value;

                ~RestoreSettings()
                {
                    SetActiveMapSettings(value);
                }
            } restoreSettings{ savedSettings };

            auto active = savedSettings;

            std::vector<PublisherRow> chainReceipts;
            std::vector<PublisherRow> chainAppraisals;
            unsigned int              chainDraws = 0;
            const auto                makeUpdate = [&](std::uint32_t sequence, double quality)
            {
                auto result                               = update;
                result.journal.attempt->attemptsRemaining = maximum - sequence;
                result.receipt.sequence                   = sequence;
                result.receipt.token                      = std::to_string(140U + sequence);
                result.finalQuality                       = quality;
                // The production handler reads the active setting at each save.
                result.appraisalMultiplier = ActiveMapSettings().localGuildleveAppraisalMult;
                result.extraRewardDraw     = [&]()
                {
                    ++chainDraws;
                    return 49U;
                };
                return result;
            };
            const auto stageRows = [&](const LocalGuildleveCraftResultUpdate& result, const std::vector<PublisherRow>& receipts, const std::vector<PublisherRow>& appraisals, std::uint32_t remaining)
            {
                auto withReserved = receipts;
                withReserved.push_back({ 120007, 4, chainGenerationSql, static_cast<std::int64_t>(result.receipt.sequence), 17, std::string(result.receipt.token), 0, {}, {} });
                database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, chainGenerationSql, 1, static_cast<std::int64_t>(remaining) } });
                database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, withReserved);
                database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, appraisals);
                database.onSelect(std::string(kReadLocalGuildleveCommissionSql), { "id" }, { PublisherRow{ 500 } });
                database.calls.clear();
            };
            // Feeds the next read from exactly what the save wrote.
            const auto recordWrittenRows = [&](const LocalGuildleveCraftResultUpdate& result)
            {
                const auto finish    = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                    {
                                                     return call.query == kFinishLocalGuildleveCraftSql;
                                                    });
                const auto appraisal = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                    {
                                                        return call.query == kInsertLocalGuildleveAppraisalSql;
                                                    });
                REQUIRE(finish != database.calls.end());
                REQUIRE(appraisal != database.calls.end());
                chainReceipts.push_back({ 120007, 4, chainGenerationSql, static_cast<std::int64_t>(result.receipt.sequence), 17, std::string(result.receipt.token), 1, static_cast<std::int64_t>(bahamut::db::testing::ParamAs<std::uint32_t>(finish->params[0])), std::get<double>(finish->params[1]) });
                const auto selection = bahamut::db::testing::ParamAs<std::uint8_t>(appraisal->params[9]);
                chainAppraisals.push_back({ 120007, 4, chainGenerationSql, static_cast<std::int64_t>(result.receipt.sequence), static_cast<std::int64_t>(bahamut::db::testing::ParamAs<std::uint32_t>(appraisal->params[6])), rewardItem, 1, selection == 2 ? bahamut::db::testing::Cell{} : bahamut::db::testing::Cell{ static_cast<std::int64_t>(selection) } });
            };
            const auto writtenIncrement = [&]()
            {
                const auto appraisal = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                    {
                                                        return call.query == kInsertLocalGuildleveAppraisalSql;
                                                    });
                REQUIRE(appraisal != database.calls.end());
                return bahamut::db::testing::ParamAs<std::uint32_t>(appraisal->params[6]);
            };
            const auto writtenSelection = [&]()
            {
                const auto appraisal = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                    {
                                                        return call.query == kInsertLocalGuildleveAppraisalSql;
                                                    });
                REQUIRE(appraisal != database.calls.end());
                return bahamut::db::testing::ParamAs<std::uint8_t>(appraisal->params[9]);
            };

            // Save 1 under multiplier 1.5: floor(floor(995 / 5) * 1.5) = 298, below the 300 threshold.
            active.localGuildleveAppraisalMult = 1.5;
            SetActiveMapSettings(active);
            const auto first = makeUpdate(1, 995.0);
            stageRows(first, chainReceipts, chainAppraisals, maximum - 1);
            REQUIRE(bahamut::test::SaveLocalCraftResult(7, first, outputs).save.Succeeded());
            CHECK(writtenIncrement() == 298);
            CHECK(writtenSelection() == 2);
            CHECK(chainDraws == 0);
            recordWrittenRows(first);

            // The fixture supplies multiplier 0.5 to save 2: save 1's stored 298 survives and
            // save 2 stores floor(2 * 0.5) = 1, persisting 299. Runtime capture is not exercised here.
            active.localGuildleveAppraisalMult = 0.5;
            SetActiveMapSettings(active);
            const auto second = makeUpdate(2, 10.0);
            stageRows(second, chainReceipts, chainAppraisals, maximum - 2);
            REQUIRE(bahamut::test::SaveLocalCraftResult(7, second, outputs).save.Succeeded());
            CHECK(writtenIncrement() == 1); // a retained 1.5 would store 3
            CHECK(writtenSelection() == 2);
            CHECK(chainDraws == 0);
            recordWrittenRows(second);

            // 299 -> 300: the next increment of 1 crosses, with exactly one draw (49 selects the extra reward).
            const auto third = makeUpdate(3, 10.0);
            stageRows(third, chainReceipts, chainAppraisals, maximum - 3);
            REQUIRE(bahamut::test::SaveLocalCraftResult(7, third, outputs).save.Succeeded());
            CHECK(writtenIncrement() == 1);
            CHECK(writtenSelection() == 1);
            CHECK(chainDraws == 1);
            recordWrittenRows(third);
            const auto afterCrossing           = chainReceipts;
            const auto appraisalsAfterCrossing = chainAppraisals;

            // The next success sees the persisted decision and never rerolls.
            const auto fourth = makeUpdate(4, 10.0);
            stageRows(fourth, chainReceipts, chainAppraisals, maximum - 4);
            REQUIRE(bahamut::test::SaveLocalCraftResult(7, fourth, outputs).save.Succeeded());
            CHECK(writtenIncrement() == 1);
            CHECK(writtenSelection() == 2); // SQL NULL: the commission keeps its first decision
            CHECK(chainDraws == 1);
            recordWrittenRows(fourth);

            // A replay of the crossing save finds its receipt already Succeeded: refused, no second draw, no second row.
            stageRows(third, afterCrossing, appraisalsAfterCrossing, maximum - 3);
            database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, afterCrossing);
            saveResult = bahamut::test::SaveLocalCraftResult(7, third, outputs);
            CHECK_FALSE(saveResult.save.Succeeded());
            CHECK(saveResult.outcome == InventorySaveResult::NotSaved);
            CHECK(chainDraws == 1);
            CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAppraisalSql) == 0);
            CHECK(PublisherQueryCount(database, kFinishLocalGuildleveCraftSql) == 0);

            // The four chained saves read back as one commission: 298 + 1 + 1 + 1, one selected extra reward.
            database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120007, 0, 0, 4, chainGenerationSql, 1, static_cast<std::int64_t>(maximum - 4) } });
            database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, chainReceipts);
            database.onSelect(std::string(kReadLocalGuildleveAppraisalsSql), appraisalColumns, chainAppraisals);
            const auto chained = ReadLocalGuildleveCraftSnapshot(7, 120007, local);
            REQUIRE(chained.applied);
            CHECK(chained.appraisalReady);
            CHECK(chained.appraisalRating == 301);
            CHECK(chained.extraRewardSelected.value_or(false));
            CHECK(chained.plannedRewardQuantity == 3);
        }
    }
    SECTION("faults before issue leave the journal unspent until the receipt saves")
    {
        constexpr std::uint64_t generation = 0x100000001ULL;
        MapLuaRecipeEntry       recipe{ 427, 4030001, 1, 1000003, 2, 1000006, 1, { 10002011, 10007101, 10006001 }, "B", 1 };
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 2, 120005, 0, 0, 4, generation, 0, 7 } });
        const auto reserve = [&]()
        {
            database.calls.clear();
            return ReserveLocalGuildleveCraft(7, 120005, 4, generation, recipe, "123", definitions);
        };
        // A write refused before issue is rolled back: no receipt exists and the attempts read back unspent.
        const auto expectUnspent = [&](const LocalGuildleveCraftSnapshot& outcome, std::size_t spendCalls, std::size_t insertCalls)
        {
            CHECK_FALSE(outcome.applied);
            CHECK_FALSE(outcome.unknown);
            CHECK(outcome.receipts.empty());
            REQUIRE(outcome.journal.attempt.has_value());
            CHECK(outcome.journal.attempt->attemptsRemaining == 7);
            CHECK(outcome.journal.attempt->state == CharacterLocalGuildleveAttempt::State::Accepted);
            CHECK(PublisherQueryCount(database, kSpendLocalGuildleveCraftSql) == spendCalls);
            CHECK(PublisherQueryCount(database, kInsertLocalGuildleveCraftSql) == insertCalls);
            CHECK(PublisherQueryCount(database, "COMMIT") == 0);
            CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
            CHECK(database.calls.back().query == "ROLLBACK");
        };

        database.onUpdate(std::string(kSpendLocalGuildleveCraftSql), 0);
        database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 1);
        expectUnspent(reserve(), 1, 0);

        database.onFailure(std::string(kSpendLocalGuildleveCraftSql), 2013);
        expectUnspent(reserve(), 1, 0);

        database.onUpdate(std::string(kSpendLocalGuildleveCraftSql), 1);
        database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 0);
        expectUnspent(reserve(), 1, 1);

        database.onFailure(std::string(kInsertLocalGuildleveCraftSql), 2013);
        expectUnspent(reserve(), 1, 1);

        // A lost save reply is the only unknown outcome; it never reports an applied reservation.
        database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 1);
        database.onFailure("COMMIT", 2006);
        const auto lost = reserve();
        CHECK_FALSE(lost.applied);
        CHECK(lost.unknown);
        CHECK(PublisherQueryCount(database, kSpendLocalGuildleveCraftSql) == 1);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveCraftSql) == 1);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
        database.onUpdate("COMMIT", 0);

        // With every write accepted the same inputs issue exactly one receipt and spend one attempt.
        const auto issued = reserve();
        REQUIRE(issued.applied);
        CHECK_FALSE(issued.unknown);
        REQUIRE(issued.receipts.size() == 1);
        REQUIRE(issued.journal.attempt.has_value());
        CHECK(issued.journal.attempt->attemptsRemaining == 6);
        CHECK(issued.journal.attempt->state == CharacterLocalGuildleveAttempt::State::Active);
        CHECK(PublisherQueryCount(database, kSpendLocalGuildleveCraftSql) == 1);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveCraftSql) == 1);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
    }
    SECTION("admission closes only seeded Reserved receipts and fences on any failure")
    {
        const std::vector<std::string> receiptColumns = { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" };
        const std::string              failedState    = "UPDATE chara_quest_guildleve_local SET attempt_state=3 WHERE character_id=? AND quest_id=? AND variant=? AND attempt_generation=? AND attempt_state=1 AND attempts_remaining=0";
        database.onUpdate(std::string(kCloseLocalGuildleveCraftSql), 1);
        database.onUpdate(failedState, 0);
        // One Succeeded, one Closed and one Reserved receipt: only the Reserved row is closed.
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120005, 4, 4294967297LL, 1, 427, std::string("121"), 1, 1, 10.0 }, PublisherRow{ 120005, 4, 4294967297LL, 2, 427, std::string("122"), 2, {}, {} }, PublisherRow{ 120005, 4, 4294967297LL, 3, 427, std::string("123"), 0, {}, {} } });
        database.calls.clear();
        CHECK(CloseLocalGuildleveCraftsForAdmission(7));
        const auto closes = std::count_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                          {
                                              return call.query == kCloseLocalGuildleveCraftSql;
                                          });
        REQUIRE(closes == 1);
        const auto close = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                        {
                                            return call.query == kCloseLocalGuildleveCraftSql;
                                        });
        REQUIRE(close->params.size() == 7);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(close->params[0]) == 7);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(close->params[1]) == 120005);
        CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(close->params[2]) == 4);
        CHECK(bahamut::db::testing::ParamAs<std::uint64_t>(close->params[3]) == 4294967297ULL);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(close->params[4]) == 3);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(close->params[5]) == 427);
        CHECK(bahamut::db::testing::ParamAs<std::string>(close->params[6]) == "123");
        // The final-attempt fence runs in the same transaction, and no result or allowance row is written.
        CHECK(PublisherQueryCount(database, failedState) == 1);
        CHECK(PublisherQueryCount(database, "COMMIT") == 1);
        CHECK(PublisherQueryCount(database, kFinishLocalGuildleveCraftSql) == 0);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAppraisalSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);

        // Nothing Reserved means nothing to close, and replay is idempotent.
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120005, 4, 4294967297LL, 1, 427, std::string("121"), 1, 1, 10.0 }, PublisherRow{ 120005, 4, 4294967297LL, 2, 427, std::string("122"), 2, {}, {} } });
        database.calls.clear();
        CHECK(CloseLocalGuildleveCraftsForAdmission(7));
        CHECK(PublisherQueryCount(database, kCloseLocalGuildleveCraftSql) == 0);

        // A close that matches no Reserved row fences admission and rolls back.
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120005, 4, 4294967297LL, 1, 427, std::string("123"), 0, {}, {} } });
        database.onUpdate(std::string(kCloseLocalGuildleveCraftSql), 0);
        database.calls.clear();
        CHECK_FALSE(CloseLocalGuildleveCraftsForAdmission(7));
        CHECK(PublisherQueryCount(database, "COMMIT") == 0);
        CHECK(database.calls.back().query == "ROLLBACK");

        // An unreadable receipt set and a lost save reply fence as well.
        database.onFailure(std::string(kReadLocalGuildleveCraftsSql), 2013);
        database.calls.clear();
        CHECK_FALSE(CloseLocalGuildleveCraftsForAdmission(7));
        CHECK(PublisherQueryCount(database, kCloseLocalGuildleveCraftSql) == 0);
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql), receiptColumns, { PublisherRow{ 120005, 4, 4294967297LL, 1, 427, std::string("123"), 0, {}, {} } });
        database.onUpdate(std::string(kCloseLocalGuildleveCraftSql), 1);
        database.onFailure("COMMIT", 2006);
        CHECK_FALSE(CloseLocalGuildleveCraftsForAdmission(7));
        database.onUpdate("COMMIT", 0);

        database.calls.clear();
        CHECK_FALSE(CloseLocalGuildleveCraftsForAdmission(0));
        CHECK(database.calls.empty());
    }
    SECTION("first admission and its lost reply replay charge once")
    {
        const auto first = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        REQUIRE(first.saveResult.Succeeded());
        REQUIRE(first.applied);
        CHECK(first.charged);
        CHECK(first.allowance == 7);
        REQUIRE(first.journal.attempt);
        CHECK(first.journal.questId == 120005);
        CHECK(first.journal.attempt->variant == 4);
        CHECK(first.journal.attempt->generation == 1);
        CHECK(first.journal.attempt->attemptsRemaining == 7);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 1);
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 7, 97200 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120005, 0, 0, 4, 1, 0, 7 } });
        const auto replay = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        REQUIRE(replay.applied);
        CHECK_FALSE(replay.charged);
        CHECK(replay.allowance == 7);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 1);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 1);
    }
    SECTION("new commission allocates above retained receipts and its reply replay is free")
    {
        // Prior commissions and variants retain disjoint archive intervals.
        database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), terminalColumns, { PublisherRow{ 498, 0, 120005, 0, 0, 2, 1, 4294967297LL, 1, 4, 1, 0, 0 }, PublisherRow{ 499, 0, 120005, 0, 0, 4, 4294967298LL, 4294967299LL, 1, 6, 1, 0, 0 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftGenerationsSql), { "attempt_generation" }, { PublisherRow{ 1 }, PublisherRow{ 4294967297LL }, PublisherRow{ 4294967299LL } });
        const auto first = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        REQUIRE(first.applied);
        REQUIRE(first.journal.attempt);
        CHECK(first.journal.attempt->generation == 0x100000004ULL);
        const auto inserted = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                           {
                                               return call.query == kInsertLocalGuildleveAttemptSql;
                                           });
        REQUIRE(inserted != database.calls.end());
        CHECK(bahamut::db::testing::ParamAs<std::uint64_t>(inserted->params[4]) == 0x100000004ULL);
        const auto read = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                       {
                                           return call.query == kReadLocalGuildleveCraftGenerationsSql;
                                       });
        REQUIRE(read != database.calls.end());
        CHECK(read < inserted);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(read->params[0]) == 7);
        CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(read->params[1]) == 120005);
        database.onSelect(publisherAllowanceRead, { "allowance", "last_boundary_utc" }, { PublisherRow{ 7, 97200 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 0, 120005, 0, 0, 4, 4294967300LL, 0, 7 } });
        const auto replay = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        REQUIRE(replay.applied);
        CHECK_FALSE(replay.charged);
        CHECK(PublisherQueryCount(database, kReadLocalGuildleveCraftGenerationsSql) == 1);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 1);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 1);
    }
    SECTION("exhausted or unreadable retained generations refuse before operation")
    {
        database.onSelect(std::string(kReadLocalGuildleveCraftGenerationsSql), { "attempt_generation" }, { PublisherRow{ std::string("18446744073709551615") } });
        CHECK_FALSE(AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions).applied);
        database.onFailure(std::string(kReadLocalGuildleveCraftGenerationsSql), 2006);
        CHECK_FALSE(AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions).applied);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 0);
        CHECK(PublisherQueryCount(database, kRetryLocalGuildleveAttemptSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("retained-generation allocation rolls back an unsuccessful insert")
    {
        database.onSelect(std::string(kReadLocalGuildleveTerminalsSql), terminalColumns, { PublisherRow{ 499, 0, 120005, 0, 0, 4, 1, 5, 1, 6, 1, 0, 0 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftGenerationsSql), { "attempt_generation" }, { PublisherRow{ 5 } });
        database.onUpdate(std::string(kInsertLocalGuildleveAttemptSql), 0);
        const auto failed = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        CHECK_FALSE(failed.applied);
        CHECK_FALSE(failed.charged);
        CHECK_FALSE(failed.journal.attempt);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("Failed Retry invalidates its old generation and reply replay is free")
    {
        constexpr std::uint64_t oldGeneration = 0x100000000ULL;
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 2, 120005, 1, 0, 4, oldGeneration, 3, 2 } });
        const auto retry = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, oldGeneration, true, definitions);
        REQUIRE(retry.applied);
        CHECK(retry.charged);
        REQUIRE(retry.journal.attempt);
        CHECK(retry.journal.slot == 2);
        CHECK(retry.journal.attempt->variant == 4);
        CHECK(retry.journal.attempt->generation == oldGeneration + 1);
        CHECK(retry.journal.attempt->attemptsRemaining == 7);
        CHECK_FALSE(retry.journal.abandoned);
        CHECK_FALSE(retry.journal.completed);
        // The old generation's open receipts close exactly once, before the Retry update and the allowance debit.
        {
            CHECK(PublisherQueryCount(database, kCloseOldLocalGuildleveCraftsSql) == 1);
            const auto closeOld    = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                  {
                                                   return call.query == kCloseOldLocalGuildleveCraftsSql;
                                                  });
            const auto retryUpdate = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                  {
                                                      return call.query == kRetryLocalGuildleveAttemptSql;
                                                  });
            const auto debit       = std::find_if(database.calls.begin(), database.calls.end(), [](const auto& call)
                                                  {
                                                return call.query == "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?";
                                                  });
            REQUIRE(closeOld != database.calls.end());
            REQUIRE(retryUpdate != database.calls.end());
            REQUIRE(debit != database.calls.end());
            CHECK(closeOld < retryUpdate);
            CHECK(closeOld < debit);
            REQUIRE(closeOld->params.size() == 4);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(closeOld->params[0]) == 7);
            CHECK(bahamut::db::testing::ParamAs<std::uint32_t>(closeOld->params[1]) == 120005);
            CHECK(bahamut::db::testing::ParamAs<std::uint8_t>(closeOld->params[2]) == 4);
            CHECK(bahamut::db::testing::ParamAs<std::uint64_t>(closeOld->params[3]) == oldGeneration);
        }
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 2, 120005, 0, 0, 4, oldGeneration + 1, 0, 7 } });
        const auto replay = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, oldGeneration, true, definitions);
        REQUIRE(replay.applied);
        CHECK_FALSE(replay.charged);
        CHECK(PublisherQueryCount(database, kRetryLocalGuildleveAttemptSql) == 1);
        const auto stale = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, oldGeneration - 1, true, definitions);
        CHECK_FALSE(stale.applied);

        MapLuaRecipeEntry recipe{ 427, 4030001, 1, 1000003, 2, 1000006, 1, { 10002011, 10007101, 10006001 }, "B", 1 };
        CharacterCore     character;
        character.id                      = 7;
        character.parameters.mainSkill    = bahamut::ClassId::Bsm;
        character.activeEquipment.classId = bahamut::ClassId::Bsm;
        character.activeEquipment.entries = { { 0, 9001, 6020004, 0 } };
        CharacterInventoryItem tool;
        tool.serverItemId      = 9001;
        tool.itemId            = 6020004;
        tool.quantity          = 1;
        tool.quality           = 1;
        character.itemPackages = { { kCharacterItemPackageNormal, { tool } }, { kCharacterItemPackageCurrencyCrystals, {} } };
        CHECK_FALSE(crafting::SynthesisTransaction::Begin(character, recipe, {}, 0));
        auto supplied = crafting::SynthesisTransaction::Begin(character, recipe, {}, 0, true);
        REQUIRE(supplied);
        CHECK(recipe.resultItemId == source.variants[retry.journal.attempt->variant - 1].objectiveItemId);
        database.onUpdate(std::string(kSpendLocalGuildleveCraftSql), 1);
        database.onUpdate(std::string(kInsertLocalGuildleveCraftSql), 1);
        CHECK_FALSE(ReserveLocalGuildleveCraft(7, 120005, 4, oldGeneration, recipe, supplied->Token(), definitions).applied);
        const auto reserved = ReserveLocalGuildleveCraft(7, 120005, 4, oldGeneration + 1, recipe, supplied->Token(), definitions);
        REQUIRE(reserved.applied);
        REQUIRE(reserved.receipts.size() == 1);
        REQUIRE(reserved.journal.attempt);
        CHECK(reserved.receipts[0].recipeId == 427);
        CHECK(reserved.journal.attempt->attemptsRemaining == 6);
        CHECK(supplied->Consume(supplied->Token(), character, {}, recipe.resultItemId, 1, 1, 0));
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 2, 120005, 0, 0, 4, oldGeneration + 1, 1, 6 } });
        database.onSelect(std::string(kReadLocalGuildleveCraftsSql),
                          { "guildleve_id", "variant", "attempt_generation", "craft_sequence", "recipe_id", "token", "outcome", "output_quantity", "final_quality" },
                          { PublisherRow{ 120005, 4, oldGeneration + 1, 1, 427, supplied->Token(), 0, {}, {} } });
        database.onUpdate(std::string(kFinishLocalGuildleveCraftSql), 1);
        database.onUpdate(std::string(kSetLocalGuildleveCraftStateSql), 1);
        LocalGuildleveCraftResultUpdate result{ reserved.journal, reserved.receipts[0], 1, 10.0, source.variants[3].objectiveQuantity, source.variants[3].rewardItemId, source.variants[3].rewardQuantity };
        ItemChange                      output;
        output.packageId            = kCharacterItemPackageNormal;
        output.item.serverItemId    = 9002;
        output.item.itemId          = recipe.resultItemId;
        output.item.quantity        = recipe.resultQuantity;
        output.item.quality         = 1;
        const std::array operations = { output };
        database.onUpdate(std::string(kInsertServerItemSql), 1);
        database.onUpdate(std::string(kInsertCharacterInventoryItemSql), 1);
        CharacterTransactionResult saveResult;
        saveResult = bahamut::test::SaveLocalCraftResult(7, result, operations);
        REQUIRE(saveResult.save.Succeeded());
        CHECK(saveResult.outcome == InventorySaveResult::Saved);
        CHECK(PublisherQueryCount(database, kInsertServerItemSql) == 1);
        CHECK(PublisherQueryCount(database, kDeleteCharacterInventoryItemSql) == 0);
        CHECK(PublisherQueryCount(database, kDeleteGuardedCharacterInventoryItemSql) == 0);
        CHECK(PublisherQueryCount(database, kUpdateServerItemQuantitySql) == 0);
        CHECK(PublisherQueryCount(database, kUpdateGuardedServerItemQuantitySql) == 0);
        CHECK(character.itemPackages[0].items.size() == 1);
        CHECK(character.itemPackages[1].items.empty());
        CHECK_FALSE(supplied->Consume(supplied->Token(), character, {}, recipe.resultItemId, 1, 1, 0));
    }
    SECTION("failed old-receipt close aborts Retry before any write")
    {
        constexpr std::uint64_t oldGeneration = 0x100000000ULL;
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 2, 120005, 1, 0, 4, oldGeneration, 3, 2 } });
        database.onFailure(std::string(kCloseOldLocalGuildleveCraftsSql), 2013);
        const auto aborted = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, oldGeneration, true, definitions);
        CHECK_FALSE(aborted.applied);
        CHECK_FALSE(aborted.charged);
        CHECK_FALSE(aborted.saveResult.Succeeded());
        CHECK(PublisherQueryCount(database, kCloseOldLocalGuildleveCraftsSql) == 1);
        CHECK(PublisherQueryCount(database, kRetryLocalGuildleveAttemptSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
        CHECK(PublisherQueryCount(database, "COMMIT") == 0);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    SECTION("legacy cap ambiguity is held and never charged")
    {
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, { PublisherRow{ 23, 91001, 1, 1, {}, {}, {}, {} } });
        const auto held = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        CHECK_FALSE(held.applied);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
    }
    SECTION("eight owned local slots refuse a ninth exact source commission")
    {
        std::vector<MapLuaLocalGuildleveEntry> all;
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120005;
            entry.recommendedClass = 30;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 4030001, 2, 4, 1, 6020004, 1 }, { 2, 4030001, 3, 5, 1, 8032501, 1 }, { 3, 4030001, 4, 6, 1, 8070320, 1 }, { 4, 4030001, 5, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120006;
            entry.recommendedClass = 34;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 8031315, 2, 4, 1, 6060008, 1 }, { 2, 8031315, 3, 5, 1, 8032501, 1 }, { 3, 8031315, 4, 6, 1, 8070320, 1 }, { 4, 8031315, 5, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120007;
            entry.recommendedClass = 29;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 10008203, 2, 4, 1, 6010009, 1 }, { 2, 10008203, 3, 5, 1, 8032501, 1 }, { 3, 10008203, 4, 6, 1, 8070320, 1 }, { 4, 10008203, 5, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120008;
            entry.recommendedClass = 33;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 8080615, 2, 4, 1, 6050009, 1 }, { 2, 8080615, 3, 5, 1, 8032501, 1 }, { 3, 8080615, 4, 6, 1, 8070320, 1 }, { 4, 8080615, 5, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120009;
            entry.recommendedClass = 31;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 10002071, 6, 4, 1, 6030009, 1 }, { 2, 10002071, 9, 5, 1, 8032501, 1 }, { 3, 10002071, 12, 6, 1, 8070320, 1 }, { 4, 10002071, 15, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120010;
            entry.recommendedClass = 32;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 9050052, 2, 4, 1, 6040009, 1 }, { 2, 9050052, 3, 5, 1, 8032501, 1 }, { 3, 9050052, 4, 6, 1, 8070320, 1 }, { 4, 9050052, 5, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120011;
            entry.recommendedClass = 35;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 10009308, 6, 4, 1, 6070009, 1 }, { 2, 10009308, 9, 5, 1, 8032501, 1 }, { 3, 10009308, 12, 6, 1, 8070320, 1 }, { 4, 10009308, 15, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120012;
            entry.recommendedClass = 36;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 3010202, 12, 4, 1, 6080009, 1 }, { 2, 3010202, 18, 5, 1, 8032501, 1 }, { 3, 3010202, 24, 6, 1, 8070320, 1 }, { 4, 3010202, 30, 7, 1, 8080615, 1 } };
            all.push_back(entry);
        }
        {
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId      = 120013;
            entry.recommendedClass = 30;
            entry.issuingLocation  = 1051;
            entry.variants         = { MapLuaLocalGuildleveVariant{ 1, 10002012, 2, 4, 10, 10001004, 9 }, { 2, 10002013, 3, 5, 20, 10001004, 9 }, { 3, 10003015, 4, 6, 30, 10001010, 9 }, { 4, 10002015, 5, 7, 35, 10001013, 9 } };
            all.push_back(entry);
        }
        std::vector<PublisherRow> rows;
        for (std::uint16_t slot = 0; slot < 8; ++slot)
        {
            const auto& owned = all[slot];
            rows.push_back(PublisherRow{ static_cast<std::int64_t>(slot), static_cast<std::int64_t>(owned.guildleveId), 0, 0, 4, 1, 0, static_cast<std::int64_t>(owned.variants[3].numberOfAttempts) });
        }
        const auto& candidate     = all.back();
        const auto  candidatePack = static_cast<std::uint16_t>((candidate.recommendedClass << 8U) | candidate.variants[3].recommendedLevel);
        database.onSelect(std::string(kReadLocalPublisherOffersSql), { "pack_id", "slot", "guildleve_id", "generation" }, { PublisherRow{ static_cast<std::int64_t>(candidatePack), 3, static_cast<std::int64_t>(candidate.guildleveId), 42 } });
        database.onSelect(std::string(kReadLocalGuildleveAttemptsSql), columns, rows);
        const auto refused = AcceptLocalGuildlevePublisherOffer(7, 1000455, candidatePack, 4, candidate.guildleveId, 42, 0, false, all);
        CHECK_FALSE(refused.applied);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 0);
        CHECK(PublisherQueryCount(database, "UPDATE chara_guildleve_allowance SET allowance = ? WHERE character_id = ?") == 0);
    }
    SECTION("stale offers and an uncertain save publish no new owned record")
    {
        const auto stale = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 41, 0, false, definitions);
        CHECK_FALSE(stale.applied);
        CHECK(PublisherQueryCount(database, kInsertLocalGuildleveAttemptSql) == 0);
        database.onFailure("COMMIT", 1);
        const auto failed = AcceptLocalGuildlevePublisherOffer(7, 1000455, pack, 4, 120005, 42, 0, false, definitions);
        CHECK_FALSE(failed.applied);
        CHECK_FALSE(failed.charged);
        CHECK_FALSE(failed.journal.attempt);
        CHECK(database.calls.back().query == "ROLLBACK");
    }
    for (const auto& call : database.calls)
    {
        CHECK(call.query.find("quest_data=") == std::string::npos);
        CHECK(call.query != kSaveLocalPublisherOfferSql);
        CHECK(call.query != kDeleteLocalPublisherOfferSql);
        CHECK(call.query != kInsertPublisherRegionalSql);
    }
}

namespace
{
namespace settlement
{

using namespace bahamut::map;

inline constexpr std::uint32_t kQuestId   = 110001;
inline constexpr std::uint32_t kGilId     = 1000001;
inline constexpr std::uint32_t kUldahSeal = 1000203;
inline constexpr std::uint32_t kNowUtc    = 1000;

CharacterCore SettlementCharacter(bool active = true)
{
    CharacterCore character;
    character.name                      = "Settler";
    character.currentZoneId             = 23001;
    character.tribe                     = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 17;
    character.classLevels.thm           = 17;
    character.gcCurrent                 = 3;
    character.gcRankUldah               = 127;
    for (const std::uint16_t packageId : kCharacterLoadedItemPackages)
    {
        CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        if (packageId == kCharacterItemPackageCurrencyCrystals)
        {
            itemPackage.items.push_back({ 0, kGilId, 99, 1, std::nullopt, std::nullopt });
        }
        character.itemPackages.push_back(std::move(itemPackage));
    }
    if (active)
    {
        character.scenarioQuests.push_back({ 2, kQuestId, "{}", 0, 0 });
    }
    character.vars.push_back({ BuildQuestProgVarName(kQuestId), 3, 0 });
    character.vars.push_back({ BuildQuestCounterVarName(kQuestId, 0), 2, 0 });
    return character;
}

QuestOutcomeRequest SettlementRequest()
{
    QuestOutcomeRequest request;
    request.questId             = kQuestId;
    request.milestone           = "settlement_test:complete";
    request.progFrom            = 3;
    request.rewards.exp         = 1100;
    request.rewards.gil         = 50;
    request.rewards.sealCompany = 3;
    request.rewards.sealAmount  = 250;
    return request;
}

std::uint64_t CurrencyHeld(const CharacterCore& character, std::uint32_t itemId)
{
    std::uint64_t total = 0;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId != kCharacterItemPackageCurrencyCrystals)
        {
            continue;
        }
        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            total += item.itemId == itemId ? item.quantity : 0;
        }
    }
    return total;
}

std::optional<std::int32_t> VarValue(const CharacterCore& character, const std::string& name)
{
    for (const CharacterVar& var : character.vars)
    {
        if (var.name == name)
        {
            return var.value;
        }
    }
    return std::nullopt;
}

bool QuestActive(const CharacterCore& character)
{
    return std::any_of(character.scenarioQuests.begin(), character.scenarioQuests.end(), [](const CharacterScenarioQuest& quest)
                       {
                           return quest.questId == kQuestId;
                       });
}

bool QuestCompleted(const CharacterCore& character)
{
    return std::find(character.completedQuests.begin(), character.completedQuests.end(), kQuestId) !=
           character.completedQuests.end();
}

std::size_t FirstCall(const bahamut::tests::harness::CharacterInterfaceDatabase& database, std::string_view query)
{
    const auto& calls = database.calls();
    for (std::size_t index = 0; index < calls.size(); ++index)
    {
        if (calls[index].query == query)
        {
            return index;
        }
    }
    return calls.size();
}

struct SettlementFixture
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface;
    LevelGrowth                                               growth = bahamut::tests::harness::MakeTestLevelGrowth();

    explicit SettlementFixture(CharacterCore character)
    : dbInterface(std::move(character))
    {
    }

    [[nodiscard]] const CharacterCore& Seed() const
    {
        return dbInterface.db.character();
    }

    QuestOutcomeRefusal Prepare(const QuestOutcomeRequest& request, PendingQuestOutcome& pending) const
    {
        return PrepareQuestOutcome(Seed(), request, &growth, {}, kNowUtc, pending);
    }

    // Loads the saved character and registers generated items for cleanup.
    CharacterCore Load()
    {
        CharacterLoadResult loaded = LoadCharacterCore(Seed().id);
        REQUIRE(loaded.Succeeded());
        REQUIRE(loaded.character.has_value());
        std::set<std::uint64_t> seeded;
        for (const CharacterItemPackage& itemPackage : Seed().itemPackages)
        {
            for (const CharacterInventoryItem& item : itemPackage.items)
            {
                seeded.insert(item.serverItemId);
            }
        }
        for (const CharacterItemPackage& itemPackage : loaded.character->itemPackages)
        {
            for (const CharacterInventoryItem& item : itemPackage.items)
            {
                if (item.serverItemId != 0 && !seeded.contains(item.serverItemId))
                {
                    dbInterface.db.TrackServerItemIdForCleanup(Seed().id, item.serverItemId);
                }
            }
        }
        return *loaded.character;
    }
};

void CheckUnpaidAndActive(const CharacterCore& loaded)
{
    CHECK(QuestActive(loaded));
    CHECK_FALSE(QuestCompleted(loaded));
    CHECK(CurrencyHeld(loaded, kGilId) == 99);
    CHECK(CurrencyHeld(loaded, kUldahSeal) == 0);
    CHECK(loaded.classExperience.thm == 0);
    CHECK(VarValue(loaded, BuildQuestProgVarName(kQuestId)) == std::optional<std::int32_t>{ 3 });
}

void CheckPaidAndCompleted(const CharacterCore& loaded)
{
    CHECK_FALSE(QuestActive(loaded));
    CHECK(QuestCompleted(loaded));
    CHECK(CurrencyHeld(loaded, kGilId) == 149);
    CHECK(CurrencyHeld(loaded, kUldahSeal) == 250);
    CHECK(loaded.classExperience.thm == 1100);
    CHECK_FALSE(VarValue(loaded, BuildQuestProgVarName(kQuestId)).has_value());
    CHECK_FALSE(VarValue(loaded, BuildQuestCounterVarName(kQuestId, 0)).has_value());
}

// The handoff cases pay EXP only, so gil and seals stay at the seed.
inline constexpr std::uint32_t kOathId = 11000251;

CharacterCore HandoffCharacter(
    std::uint32_t quantity  = 1,
    std::uint8_t  quality   = 1,
    std::uint16_t packageId = kCharacterItemPackageKeyItems)
{
    CharacterCore character = SettlementCharacter();
    for (CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == packageId)
        {
            itemPackage.items.push_back({ 0, kOathId, quantity, quality, std::nullopt, std::nullopt });
        }
    }
    return character;
}

QuestOutcomeRequest HandoffRequest()
{
    QuestOutcomeRequest request;
    request.questId         = kQuestId;
    request.milestone       = "settlement_test:complete";
    request.progFrom        = 3;
    request.rewards.exp     = 1100;
    request.rewards.consume = { { kOathId, 1, kCharacterItemPackageKeyItems } };
    return request;
}

std::uint64_t KeyItemsHeld(const CharacterCore& character)
{
    std::uint64_t total = 0;
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            total += itemPackage.packageId == kCharacterItemPackageKeyItems && item.itemId == kOathId ? item.quantity : 0;
        }
    }
    return total;
}

std::uint64_t OathServerItemId(const CharacterCore& character)
{
    for (const CharacterItemPackage& itemPackage : character.itemPackages)
    {
        for (const CharacterInventoryItem& item : itemPackage.items)
        {
            if (itemPackage.packageId == kCharacterItemPackageKeyItems && item.itemId == kOathId)
            {
                return item.serverItemId;
            }
        }
    }
    return 0;
}

void CheckHandoffUnsettled(const CharacterCore& loaded, std::uint64_t oaths)
{
    CHECK(QuestActive(loaded));
    CHECK_FALSE(QuestCompleted(loaded));
    CHECK(KeyItemsHeld(loaded) == oaths);
    CHECK(loaded.classExperience.thm == 0);
    CHECK(VarValue(loaded, BuildQuestProgVarName(kQuestId)) == std::optional<std::int32_t>{ 3 });
}

void CheckHandoffSettled(const CharacterCore& loaded, std::uint64_t oaths)
{
    CHECK_FALSE(QuestActive(loaded));
    CHECK(QuestCompleted(loaded));
    CHECK(KeyItemsHeld(loaded) == oaths);
    CHECK(loaded.classExperience.thm == 1100);
    CHECK(CurrencyHeld(loaded, kGilId) == 99);
    CHECK_FALSE(VarValue(loaded, BuildQuestProgVarName(kQuestId)).has_value());
}

} // namespace settlement
} // namespace

TEST_CASE("Native quest outcomes pay and complete in one transaction", "[map][quest][quest-journal]")
{
    using namespace settlement;
    SettlementFixture   fixture(SettlementCharacter());
    PendingQuestOutcome pending;
    REQUIRE(fixture.Prepare(SettlementRequest(), pending) == QuestOutcomeRefusal::None);
    CHECK_FALSE(pending.milestoneAlreadySaved);
    REQUIRE(pending.currencyGrants.size() == 2);
    CHECK(pending.currencyGrants[0].itemId == kGilId);
    CHECK(pending.currencyGrants[1].itemId == kUldahSeal);
    REQUIRE(pending.experience.has_value());

    const CharacterTransactionResult result = SaveQuestOutcome(pending, kNowUtc);
    REQUIRE(result.outcome == InventorySaveResult::Saved);

    const auto& database = fixture.dbInterface.db;
    const auto  lock     = FirstCall(database, kLockCharacterRowSql);
    const auto  active   = FirstCall(database, kLockCharacterScenarioQuestSql);
    const auto  vars     = FirstCall(database, kLockQuestVarSql);
    const auto  item     = FirstCall(database, kInsertServerItemSql);
    const auto  exp      = FirstCall(database, kSaveCharacterClassExperienceSql);
    const auto  complete = FirstCall(database, kInsertCompletedQuestStrictSql);
    const auto  clear    = FirstCall(database, kDeleteCharacterVarsByPrefixSql);
    const auto  commit   = FirstCall(database, "COMMIT");
    CHECK(lock < active);
    CHECK(active < vars);
    CHECK(vars < item);
    CHECK(item < exp);
    CHECK(exp < complete);
    CHECK(complete < clear);
    CHECK(clear < commit);
    CHECK(commit < database.calls().size());

    CheckPaidAndCompleted(fixture.Load());
}

TEST_CASE("Native quest item rewards settle atomically and retry once", "[map][quest][quest-journal]")
{
    using namespace settlement;
    constexpr std::uint32_t rewardItemId = 8080617;
    QuestOutcomeRequest     request      = HandoffRequest();
    request.rewards.items.push_back({ rewardItemId, 1, kCharacterItemPackageNormal, 1, false });
    const auto held = [](const CharacterCore& character)
    {
        std::uint32_t quantity = 0;
        for (const auto& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                for (const auto& item : package.items)
                {
                    if (item.itemId == rewardItemId)
                    {
                        quantity += item.quantity;
                    }
                }
            }
        }
        return quantity;
    };

    SECTION("a normal item already held receives another copy with EXP and completion")
    {
        CharacterCore character = HandoffCharacter();
        for (auto& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                package.items.push_back({ 0, rewardItemId, 1, 1, std::nullopt, std::nullopt });
            }
        }
        SettlementFixture   fixture(std::move(character));
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(request, pending) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);
        const CharacterCore loaded = fixture.Load();
        CheckHandoffSettled(loaded, 0);
        CHECK(held(loaded) == 2);
        CHECK(FirstCall(fixture.dbInterface.db, kInsertServerItemSql) < FirstCall(fixture.dbInterface.db, kInsertCompletedQuestStrictSql));
    }
    SECTION("an item in an unloaded package does not block settlement")
    {
        CharacterCore character = HandoffCharacter();
        for (auto& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                package.items.push_back({ 0, rewardItemId, 1, 1, std::nullopt, std::nullopt });
            }
        }
        SettlementFixture fixture(std::move(character));
        std::uint64_t     unloadedItemId = 0;
        for (const auto& package : fixture.Seed().itemPackages)
        {
            for (const auto& item : package.items)
            {
                if (item.itemId == rewardItemId)
                {
                    unloadedItemId = item.serverItemId;
                }
            }
        }
        REQUIRE(unloadedItemId != 0);
        REQUIRE(std::find(kCharacterLoadedItemPackages.begin(), kCharacterLoadedItemPackages.end(), kCharacterItemPackageEquipment) == kCharacterLoadedItemPackages.end());
        REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_inventory SET item_package = ? WHERE item_instance_id = ?",
                                          kCharacterItemPackageEquipment,
                                          unloadedItemId) != nullptr);
        const CharacterCore loaded = fixture.Load();
        REQUIRE(held(loaded) == 0);
        PendingQuestOutcome pending;
        REQUIRE(PrepareQuestOutcome(loaded, request, &fixture.growth, {}, kNowUtc, pending) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);
        const CharacterCore paid = fixture.Load();
        CheckHandoffSettled(paid, 0);
        CHECK(held(paid) == 1);
    }
    SECTION("a full bag refuses and freeing one slot allows one settlement")
    {
        CharacterCore character = HandoffCharacter();
        const auto    capacity  = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
        REQUIRE(capacity.has_value());
        for (auto& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                for (std::uint16_t slot = 0; slot < *capacity; ++slot)
                {
                    package.items.push_back({ 0, rewardItemId, 1, 1, std::nullopt, std::nullopt });
                }
            }
        }
        SettlementFixture   fixture(std::move(character));
        const auto          calls = fixture.dbInterface.db.calls().size();
        PendingQuestOutcome pending;
        CHECK(fixture.Prepare(request, pending) == QuestOutcomeRefusal::InventoryFull);
        CHECK(fixture.dbInterface.db.calls().size() == calls);
        CheckHandoffUnsettled(fixture.Load(), 1);

        ItemChange removal;
        removal.kind      = ItemChangeKind::RemoveItem;
        removal.packageId = kCharacterItemPackageNormal;
        for (const auto& package : fixture.Seed().itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                REQUIRE_FALSE(package.items.empty());
                removal.item             = package.items.back();
                removal.expectedQuantity = removal.item.quantity;
            }
        }
        REQUIRE(bahamut::test::SaveItemChange(fixture.Seed().id, removal).Succeeded());
        const CharacterCore room = fixture.Load();
        REQUIRE(PrepareQuestOutcome(room, request, &fixture.growth, {}, kNowUtc, pending) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);
        const CharacterCore paid = fixture.Load();
        CheckHandoffSettled(paid, 0);
        CHECK(held(paid) == *capacity);
        CHECK(PrepareQuestOutcome(paid, request, &fixture.growth, {}, kNowUtc, pending) == QuestOutcomeRefusal::QuestNotActive);
    }
    SECTION("a failed completion rolls back item and EXP then one retry pays once")
    {
        SettlementFixture   fixture(HandoffCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(request, pending) == QuestOutcomeRefusal::None);
        fixture.dbInterface.db.onFailureOnce(std::string(kInsertCompletedQuestStrictSql), 1);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
        const CharacterCore unpaid = fixture.Load();
        CheckHandoffUnsettled(unpaid, 1);
        CHECK(held(unpaid) == 0);

        PendingQuestOutcome retry;
        REQUIRE(PrepareQuestOutcome(unpaid, request, &fixture.growth, {}, kNowUtc, retry) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(retry, kNowUtc).outcome == InventorySaveResult::Saved);
        const CharacterCore paid = fixture.Load();
        CheckHandoffSettled(paid, 0);
        CHECK(held(paid) == 1);
        CHECK(PrepareQuestOutcome(paid, request, &fixture.growth, {}, kNowUtc, retry) == QuestOutcomeRefusal::QuestNotActive);
    }
}

TEST_CASE("Native quest outcome faults leave the quest active and unpaid", "[map][quest][quest-journal]")
{
    using namespace settlement;
    for (const std::string_view sql : { kSaveCharacterClassExperienceSql, kInsertServerItemSql, kInsertCompletedQuestStrictSql, kDeleteCharacterVarsByPrefixSql })
    {
        CAPTURE(sql);
        SettlementFixture   fixture(SettlementCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(SettlementRequest(), pending) == QuestOutcomeRefusal::None);
        fixture.dbInterface.db.onFailureOnce(std::string(sql), 1);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
        CheckUnpaidAndActive(fixture.Load());
    }
}

TEST_CASE("Native quest outcomes recheck progress and acknowledgement", "[map][quest][quest-journal]")
{
    using namespace settlement;
    SECTION("progress moved after preparation refuses the save")
    {
        SettlementFixture   fixture(SettlementCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(SettlementRequest(), pending) == QuestOutcomeRefusal::None);
        REQUIRE(SetCharacterVar(fixture.Seed().id, BuildQuestProgVarName(kQuestId), 4, 0).Succeeded());
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
        const CharacterCore loaded = fixture.Load();
        CHECK(QuestActive(loaded));
        CHECK(CurrencyHeld(loaded, kUldahSeal) == 0);
        CHECK(loaded.classExperience.thm == 0);
    }
    SECTION("a lost save reply is unknown but saved")
    {
        SettlementFixture   fixture(SettlementCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(SettlementRequest(), pending) == QuestOutcomeRefusal::None);
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Unknown);
        CheckPaidAndCompleted(fixture.Load());
    }
    SECTION("a legacy milestone marker completes without paying")
    {
        CharacterCore character = SettlementCharacter();
        character.vars.push_back({ *BuildQuestTransitionMarkerName(kQuestId, "settlement_test:complete"), 1, 0 });
        SettlementFixture   fixture(std::move(character));
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(SettlementRequest(), pending) == QuestOutcomeRefusal::None);
        CHECK(pending.milestoneAlreadySaved);
        CHECK(pending.itemChanges.empty());
        CHECK(pending.currencyGrants.empty());
        CHECK_FALSE(pending.experience.has_value());
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);
        const CharacterCore loaded = fixture.Load();
        CHECK_FALSE(QuestActive(loaded));
        CHECK(QuestCompleted(loaded));
        CHECK(CurrencyHeld(loaded, kGilId) == 99);
        CHECK(CurrencyHeld(loaded, kUldahSeal) == 0);
        CHECK(loaded.classExperience.thm == 0);
    }
}

TEST_CASE("Native quest outcome preparation refuses before any write", "[map][quest][quest-journal]")
{
    using namespace settlement;
    CharacterCore character    = SettlementCharacter();
    character.id               = 0x100;
    const LevelGrowth   growth = bahamut::tests::harness::MakeTestLevelGrowth();
    PendingQuestOutcome pending;
    const auto          prepare = [&](const CharacterCore& copy, const QuestOutcomeRequest& request)
    {
        return PrepareQuestOutcome(copy, request, &growth, {}, kNowUtc, pending);
    };

    SECTION("seal cap")
    {
        CharacterCore full = character;
        for (CharacterItemPackage& itemPackage : full.itemPackages)
        {
            if (itemPackage.packageId == kCharacterItemPackageCurrencyCrystals)
            {
                itemPackage.items.push_back({ 0, kUldahSeal, 9900, 1, std::nullopt, std::nullopt });
            }
        }
        CHECK(prepare(full, SettlementRequest()) == QuestOutcomeRefusal::SealCap);
    }
    SECTION("rank zero has no seal allowance")
    {
        CharacterCore unranked = character;
        unranked.gcRankUldah   = 0;
        CHECK(prepare(unranked, SettlementRequest()) == QuestOutcomeRefusal::SealCap);
    }
    SECTION("unsupported reward shapes")
    {
        QuestOutcomeRequest request = SettlementRequest();
        request.rewards.sealCompany = 4;
        CHECK(prepare(character, request) == QuestOutcomeRefusal::UnsupportedReward);
        request.rewards.sealCompany = 0;
        CHECK(prepare(character, request) == QuestOutcomeRefusal::UnsupportedReward);
    }
    SECTION("progress, milestone and activity")
    {
        QuestOutcomeRequest request = SettlementRequest();
        request.progFrom            = 2;
        CHECK(prepare(character, request) == QuestOutcomeRefusal::ProgressChanged);
        request           = SettlementRequest();
        request.milestone = "complete";
        CHECK(prepare(character, request) == QuestOutcomeRefusal::InvalidMilestone);
        CHECK(prepare(SettlementCharacter(false), SettlementRequest()) == QuestOutcomeRefusal::QuestNotActive);
    }
}

TEST_CASE("Native quest outcomes take handoff items in the same transaction", "[map][quest][quest-journal]")
{
    using namespace settlement;
    SECTION("a whole stack is removed before EXP and completion")
    {
        SettlementFixture   fixture(HandoffCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
        CHECK(pending.currencyGrants.empty());
        CHECK(KeyItemsHeld(pending.character) == 0);
        REQUIRE(pending.itemChanges.size() == 1);
        CHECK(pending.itemChanges[0].guardItemIdentity);
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);

        const auto& database = fixture.dbInterface.db;
        const auto  vars     = FirstCall(database, kLockQuestVarSql);
        const auto  removed  = FirstCall(database, kDeleteGuardedCharacterInventoryItemSql);
        const auto  exp      = FirstCall(database, kSaveCharacterClassExperienceSql);
        const auto  complete = FirstCall(database, kInsertCompletedQuestStrictSql);
        CHECK(vars < removed);
        CHECK(removed < exp);
        CHECK(exp < complete);
        CHECK(complete < database.calls().size());
        CheckHandoffSettled(fixture.Load(), 0);
    }
    SECTION("part of a larger stack is decremented")
    {
        SettlementFixture   fixture(HandoffCharacter(3));
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Saved);
        CHECK(FirstCall(fixture.dbInterface.db, kUpdateGuardedServerItemQuantitySql) < fixture.dbInterface.db.calls().size());
        CheckHandoffSettled(fixture.Load(), 2);
    }
    SECTION("a lost save reply leaves the removal saved with the payment")
    {
        SettlementFixture   fixture(HandoffCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::Unknown);
        CheckHandoffSettled(fixture.Load(), 0);
    }
}

TEST_CASE("Native quest outcomes refuse a missing handoff item before any write", "[map][quest][quest-journal]")
{
    using namespace settlement;
    const LevelGrowth   growth = bahamut::tests::harness::MakeTestLevelGrowth();
    PendingQuestOutcome pending;
    const auto          prepare = [&](const CharacterCore& copy, const QuestOutcomeRequest& request)
    {
        return PrepareQuestOutcome(copy, request, &growth, {}, kNowUtc, pending);
    };

    SECTION("the item is not held")
    {
        CHECK(prepare(SettlementCharacter(), HandoffRequest()) == QuestOutcomeRefusal::MissingConsumedItem);
    }
    SECTION("only a high-quality stack is held")
    {
        CHECK(prepare(HandoffCharacter(1, 2), HandoffRequest()) == QuestOutcomeRefusal::MissingConsumedItem);
    }
    SECTION("the item is held in another package")
    {
        CHECK(prepare(HandoffCharacter(1, 1, kCharacterItemPackageNormal), HandoffRequest()) ==
              QuestOutcomeRefusal::MissingConsumedItem);
    }
    SECTION("rows naming the same item ask for more than is held")
    {
        QuestOutcomeRequest request = HandoffRequest();
        request.rewards.consume.push_back({ kOathId, 1, kCharacterItemPackageKeyItems });
        CHECK(prepare(HandoffCharacter(), request) == QuestOutcomeRefusal::MissingConsumedItem);
        CHECK(prepare(HandoffCharacter(2), request) == QuestOutcomeRefusal::None);
        CHECK(KeyItemsHeld(pending.character) == 0);
    }
    SECTION("a matching stack is listed for trade or bazaar")
    {
        CharacterCore listed = HandoffCharacter(2);
        for (CharacterItemPackage& itemPackage : listed.itemPackages)
        {
            for (CharacterInventoryItem& item : itemPackage.items)
            {
                if (item.itemId == kOathId)
                {
                    item.dealing = CharacterItemDealing{ .bazaarMode = 1 };
                }
            }
        }
        CHECK(prepare(listed, HandoffRequest()) == QuestOutcomeRefusal::MissingConsumedItem);
    }
    SECTION("unsupported handoff shapes")
    {
        QuestOutcomeRequest request               = HandoffRequest();
        request.rewards.consume.front().packageId = kCharacterItemPackageCurrencyCrystals;
        CHECK(prepare(HandoffCharacter(), request) == QuestOutcomeRefusal::UnsupportedReward);
        request                                  = HandoffRequest();
        request.rewards.consume.front().quantity = 0;
        CHECK(prepare(HandoffCharacter(), request) == QuestOutcomeRefusal::UnsupportedReward);
        request = HandoffRequest();
        request.rewards.consume.assign(kQuestConsumedItemLimit + 1, { kOathId, 1, kCharacterItemPackageKeyItems });
        CHECK(prepare(HandoffCharacter(5), request) == QuestOutcomeRefusal::UnsupportedReward);
    }
}

TEST_CASE("Native quest outcomes refuse a handoff item changed after preparation", "[map][quest][quest-journal]")
{
    using namespace settlement;
    SECTION("a changed stack quantity rolls back and a saved retry settles")
    {
        SettlementFixture   fixture(HandoffCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
        const std::uint64_t oath = OathServerItemId(fixture.Seed());
        REQUIRE(oath != 0);
        REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET quantity = ? WHERE id = ?", 2U, oath) != nullptr);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
        const CharacterCore loaded = fixture.Load();
        CheckHandoffUnsettled(loaded, 2);

        PendingQuestOutcome retry;
        REQUIRE(PrepareQuestOutcome(loaded, HandoffRequest(), &fixture.growth, {}, kNowUtc, retry) == QuestOutcomeRefusal::None);
        REQUIRE(SaveQuestOutcome(retry, kNowUtc).outcome == InventorySaveResult::Saved);
        CheckHandoffSettled(fixture.Load(), 1);
    }
    SECTION("a stack changed in place at the same quantity rolls back")
    {
        struct Change
        {
            const char*   name;
            std::uint32_t quantity;
            const char*   sql;
            std::uint32_t value;
        };

        // Whole-stack deletes and partial debits both pin the item id, quality and package.
        for (const Change& change : { Change{ "quality", 1, "UPDATE item_instances SET quality = ? WHERE id = ?", 2 },
                                      Change{ "item id", 1, "UPDATE item_instances SET item_id = ? WHERE id = ?", 11000252 },
                                      Change{ "package", 1, "UPDATE chara_inventory SET item_package = ? WHERE item_instance_id = ?", kCharacterItemPackageNormal },
                                      Change{ "partial quality", 3, "UPDATE item_instances SET quality = ? WHERE id = ?", 2 },
                                      Change{ "partial item id", 3, "UPDATE item_instances SET item_id = ? WHERE id = ?", 11000252 },
                                      Change{ "partial package", 3, "UPDATE chara_inventory SET item_package = ? WHERE item_instance_id = ?", kCharacterItemPackageNormal } })
        {
            CAPTURE(change.name);
            SettlementFixture   fixture(HandoffCharacter(change.quantity));
            PendingQuestOutcome pending;
            REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
            const std::uint64_t oath = OathServerItemId(fixture.Seed());
            REQUIRE(oath != 0);
            REQUIRE(bahamut::db::PreparedStmt(change.sql, change.value, oath) != nullptr);
            CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
            const CharacterCore loaded = fixture.Load();
            CHECK(QuestActive(loaded));
            CHECK_FALSE(QuestCompleted(loaded));
            CHECK(loaded.classExperience.thm == 0);
            CHECK(VarValue(loaded, BuildQuestProgVarName(kQuestId)) == std::optional<std::int32_t>{ 3 });
            std::uint64_t stored = 0;
            for (const CharacterItemPackage& itemPackage : loaded.itemPackages)
            {
                for (const CharacterInventoryItem& item : itemPackage.items)
                {
                    stored += item.serverItemId == oath ? item.quantity : 0;
                }
            }
            CHECK(stored == change.quantity);
        }
    }
    SECTION("a stack listed for dealing after preparation rolls back")
    {
        for (const std::uint32_t quantity : { 1U, 3U })
        {
            CAPTURE(quantity);
            SettlementFixture   fixture(HandoffCharacter(quantity));
            PendingQuestOutcome pending;
            REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
            const std::uint64_t oath = OathServerItemId(fixture.Seed());
            REQUIRE(oath != 0);
            REQUIRE(bahamut::db::PreparedStmt("INSERT INTO item_instance_dealing (item_instance_id, bazaar_mode) VALUES (?, ?)", oath, 1U) != nullptr);
            CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
            CheckHandoffUnsettled(fixture.Load(), quantity);
        }
    }
    SECTION("a stack removed elsewhere rolls back and the saved retry is refused")
    {
        SettlementFixture   fixture(HandoffCharacter());
        PendingQuestOutcome pending;
        REQUIRE(fixture.Prepare(HandoffRequest(), pending) == QuestOutcomeRefusal::None);
        const std::uint64_t oath = OathServerItemId(fixture.Seed());
        REQUIRE(oath != 0);
        REQUIRE(bahamut::db::PreparedStmt("DELETE FROM chara_inventory WHERE item_instance_id = ?", oath) != nullptr);
        CHECK(SaveQuestOutcome(pending, kNowUtc).outcome == InventorySaveResult::NotSaved);
        const CharacterCore loaded = fixture.Load();
        CheckHandoffUnsettled(loaded, 0);

        PendingQuestOutcome retry;
        CHECK(PrepareQuestOutcome(loaded, HandoffRequest(), &fixture.growth, {}, kNowUtc, retry) ==
              QuestOutcomeRefusal::MissingConsumedItem);
    }
}

TEST_CASE("Coupled quest acceptance inducts the recruit atomically", "[map][quest][quest-journal]")
{
    using namespace settlement;
    const CharacterScenarioQuest quest{ 2, kQuestId, "{}", 0, 0 };

    SECTION("success adds the quest, clears stale vars and sets the recruit rank")
    {
        CharacterCore character = SettlementCharacter(false);
        character.gcCurrent     = 0;
        character.gcRankUldah   = 0;
        SettlementFixture fixture(std::move(character));
        CharacterCore     copy = fixture.Seed();
        REQUIRE(SaveQuestAcceptance(copy, quest, 3U).outcome == InventorySaveResult::Saved);
        CHECK(copy.gcRankUldah == 127);
        const CharacterCore loaded = fixture.Load();
        CHECK(QuestActive(loaded));
        CHECK(loaded.gcRankUldah == 127);
        CHECK_FALSE(VarValue(loaded, BuildQuestProgVarName(kQuestId)).has_value());
    }
    SECTION("a refused induction leaves no quest row")
    {
        CharacterCore character = SettlementCharacter(false);
        character.gcCurrent     = 1;
        character.gcRankUldah   = 0;
        SettlementFixture fixture(std::move(character));
        CharacterCore     copy = fixture.Seed();
        CHECK(SaveQuestAcceptance(copy, quest, 3U).outcome == InventorySaveResult::NotSaved);
        CHECK(copy.gcRankUldah == 0);
        const CharacterCore loaded = fixture.Load();
        CHECK_FALSE(QuestActive(loaded));
        CHECK(loaded.gcRankUldah == 0);
        CHECK(VarValue(loaded, BuildQuestProgVarName(kQuestId)) == std::optional<std::int32_t>{ 3 });
    }
    SECTION("an already active quest is refused")
    {
        SettlementFixture fixture(SettlementCharacter());
        CharacterCore     copy = fixture.Seed();
        CHECK(SaveQuestAcceptance(copy, quest, 3U).outcome == InventorySaveResult::NotSaved);
        const CharacterCore loaded = fixture.Load();
        CHECK(QuestActive(loaded));
        CHECK(VarValue(loaded, BuildQuestProgVarName(kQuestId)) == std::optional<std::int32_t>{ 3 });
    }
}
