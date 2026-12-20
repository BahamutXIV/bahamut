#include "mob/party_loot.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace bahamut::map;

TEST_CASE("party loot accepts one bounded lot or Pass per original participant", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
    CHECK_FALSE(pool.Respond(9U, false, 500U, 1U));
    CHECK_FALSE(pool.Respond(7U, false, 0U, 1U));
    CHECK_FALSE(pool.Respond(7U, false, 1000U, 1U));
    REQUIRE(pool.Respond(7U, false, 1U, 1U));
    CHECK_FALSE(pool.Respond(7U, true, 0U, 1U));
    CHECK_FALSE(pool.Respond(7U, false, 999U, 1U));
    CHECK_FALSE(pool.BeginSettlement(2U, [](auto)
                                     {
                                         return true;
                                     }));
    REQUIRE(pool.Respond(3U, true, 0U, 2U));
    REQUIRE(pool.BeginSettlement(2U, [](auto)
                                 {
                                     return true;
                                 }));
    REQUIRE(pool.Ranking().size() == 1U);
    CHECK(pool.Ranking().front() == 7U);
    CHECK_FALSE(pool.Respond(3U, false, 999U, 3U));
    CHECK_FALSE(pool.BeginSettlement(300000U, [](auto)
                                     {
                                         return true;
                                     }));
}

TEST_CASE("party loot closes at its exact deadline and excludes nonresponse and Pass", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U }, { 9U } }, 300000U);
    REQUIRE(pool.Respond(7U, false, 999U, 299999U));
    REQUIRE(pool.Respond(3U, true, 0U, 299999U));
    CHECK_FALSE(pool.BeginSettlement(299999U, [](auto)
                                     {
                                         return true;
                                     }));
    CHECK_FALSE(pool.Respond(9U, false, 999U, 300000U));
    REQUIRE(pool.BeginSettlement(300000U, [](auto)
                                 {
                                     return true;
                                 }));
    REQUIRE(pool.Ranking().size() == 1U);
    CHECK(pool.Ranking()[0] == 7U);
}

TEST_CASE("party loot loses all Pass and all nonresponse pools", "[map][party-loot]")
{
    SECTION("all Pass settles early")
    {
        PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
        REQUIRE(pool.Respond(7U, true, 0U, 1U));
        REQUIRE(pool.Respond(3U, true, 0U, 1U));
        REQUIRE(pool.BeginSettlement(1U, [](auto)
                                     {
                                         return true;
                                     }));
        CHECK(pool.Ranking().empty());
    }
    SECTION("no eligible lotter at deadline")
    {
        PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
        REQUIRE(pool.BeginSettlement(300000U, [](auto)
                                     {
                                         return true;
                                     }));
        CHECK(pool.Ranking().empty());
    }
}

TEST_CASE("party loot withdrawal forfeits a lot permanently before settlement", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
    REQUIRE(pool.Respond(7U, false, 999U, 1U));
    REQUIRE(pool.Forfeit(7U));
    CHECK_FALSE(pool.Forfeit(7U));
    CHECK_FALSE(pool.Respond(7U, false, 999U, 2U));
    CHECK_FALSE(pool.Respond(9U, false, 999U, 2U));
    REQUIRE(pool.Respond(3U, false, 1U, 2U));
    REQUIRE(pool.BeginSettlement(2U, [](auto)
                                 {
                                     return true;
                                 }));
    REQUIRE(pool.Ranking().size() == 1U);
    CHECK(pool.Ranking().front() == 3U);
    CHECK_FALSE(pool.Forfeit(3U));
}

TEST_CASE("party loot retains a single tie ordering across fallback and retry", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U }, { 9U } }, 300000U);
    REQUIRE(pool.Respond(3U, false, 500U, 1U));
    REQUIRE(pool.Respond(9U, false, 1U, 1U));
    REQUIRE(pool.Respond(7U, false, 500U, 1U));
    REQUIRE(pool.BeginSettlement(1U, [](auto)
                                 {
                                     return true;
                                 }));
    const std::vector<std::uint32_t> ranking(pool.Ranking().begin(), pool.Ranking().end());
    CHECK((ranking == std::vector<std::uint32_t>{ 7U, 3U, 9U }));
    CHECK_FALSE(pool.BeginSettlement(300000U, [](auto)
                                     {
                                         return false;
                                     }));
    CHECK(std::vector<std::uint32_t>(pool.Ranking().begin(), pool.Ranking().end()) == ranking);
    CHECK(pool.Participants()[0].lot == 500U);
    CHECK(pool.Participants()[1].lot == 500U);
}

TEST_CASE("party loot disconnect preserves replies but offline lotters cannot win", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
    REQUIRE(pool.Respond(7U, false, 999U, 1U));
    REQUIRE(pool.Respond(3U, false, 1U, 1U));
    REQUIRE(pool.BeginSettlement(1U, [](auto id)
                                 {
                                     return id != 7U;
                                 }));
    REQUIRE(pool.Ranking().size() == 1U);
    CHECK(pool.Ranking()[0] == 3U);
    CHECK(pool.Participants()[0].lot == 999U);
    CHECK_FALSE(pool.BeginSettlement(2U, [](auto)
                                     {
                                         return true;
                                     }));
}

TEST_CASE("party loot reconnect before settlement preserves its lot and deadline", "[map][party-loot]")
{
    PartyLootResponses pool({ { 7U }, { 3U } }, 300000U);
    REQUIRE(pool.Respond(7U, false, 999U, 1U));
    CHECK_FALSE(pool.BeginSettlement(2U, [](auto)
                                     {
                                         return false;
                                     }));
    CHECK(pool.Deadline() == 300000U);
    REQUIRE(pool.Respond(3U, true, 0U, 299999U));
    REQUIRE(pool.BeginSettlement(299999U, [](auto)
                                 {
                                     return true;
                                 }));
    REQUIRE(pool.Ranking().size() == 1U);
    CHECK(pool.Ranking()[0] == 7U);
}
