#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "utils/party_bonus.h"

namespace
{

using bahamut::map::PartyBonus;
using bahamut::map::WantedPartyBonus;

[[nodiscard]] PartyBonus Wanted(const std::uint16_t self, const std::vector<std::uint16_t>& levels)
{
    return WantedPartyBonus(self, levels);
}

[[nodiscard]] std::vector<std::uint16_t> Members(const std::size_t count, const std::uint16_t level)
{
    return std::vector<std::uint16_t>(count, level);
}

} // namespace

TEST_CASE("Party bonus thresholds follow the counted member total", "[map][status][party][party-bonus]")
{
    CHECK(Wanted(20, Members(3, 20)) == PartyBonus::None);
    CHECK(Wanted(20, Members(4, 20)) == PartyBonus::Comradery);
    CHECK(Wanted(20, Members(7, 20)) == PartyBonus::Comradery);
    CHECK(Wanted(20, Members(8, 20)) == PartyBonus::StrengthInNumbers);
    CHECK(Wanted(20, Members(12, 20)) == PartyBonus::StrengthInNumbers);
}

TEST_CASE("Party bonus counts members from ten levels below to five above", "[map][status][party][party-bonus]")
{
    // Self plus three members, so the fourth counted member decides Comradery.
    const auto withFourth = [](const std::uint16_t level)
    {
        return Wanted(20, { 20, 20, 20, level });
    };
    CHECK(withFourth(10) == PartyBonus::Comradery);
    CHECK(withFourth(9) == PartyBonus::None);
    CHECK(withFourth(25) == PartyBonus::Comradery);
    CHECK(withFourth(26) == PartyBonus::None);
}

TEST_CASE("Party bonus window is evaluated from each player's own level", "[map][status][party][party-bonus]")
{
    // The level 10 member is inside the level 20 window but not the reverse.
    const std::vector<std::uint16_t> levels{ 20, 20, 20, 10 };
    CHECK(Wanted(20, levels) == PartyBonus::Comradery);
    CHECK(Wanted(10, levels) == PartyBonus::None);
}

TEST_CASE("Party bonus counts the owner at least once", "[map][status][party][party-bonus]")
{
    CHECK(Wanted(20, {}) == PartyBonus::None);
    CHECK(Wanted(20, { 50 }) == PartyBonus::None);
}
