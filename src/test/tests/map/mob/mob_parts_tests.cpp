#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "data/loader.h"
#include "fixtures/mob_part_rules.h"
#include "mob/mob_parts.h"
#include "mobskill.h"

namespace
{

using bahamut::map::DecodeRacePartMasks;
using bahamut::map::MaskHasPart;
using bahamut::map::MobPart;
using bahamut::map::NeededParts;
using bahamut::map::PartBreakageBit;
using bahamut::map::PartMaskBit;
using bahamut::map::PartNameRow;
using bahamut::map::PartsForRace;
using bahamut::map::SetRacePartMasks;

// Restores the empty table so other cases see only the default part set.
struct RacePartMasksReset
{
    ~RacePartMasksReset()
    {
        SetRacePartMasks({});
    }
};

void LoadShippedTable()
{
    SetRacePartMasks(DecodeRacePartMasks(bahamut::map::data::ReadFile("data/mob_race_parts.yaml")));
}

} // namespace

TEST_CASE("Mob parts weapon skill table pins every weapon skill to its part", "[map][mob-parts]")
{
    bahamut::test::LoadShippedMobPartRules();
    REQUIRE(bahamut::map::DecodeMobPartRules(bahamut::map::data::ReadFile("data/mob_part_rules.yaml")).weaponskills.size() == 15U);

    const struct
    {
        std::uint32_t id;
        MobPart       part;
    } expected[] = {
        { 27111U, MobPart::Head },
        { 27115U, MobPart::Legs },
        { 27152U, MobPart::RightArm },
        { 27151U, MobPart::SpecialRight },
        { 27191U, MobPart::Head },
        { 27196U, MobPart::RightArm },
        { 27195U, MobPart::SpecialRight },
        { 27194U, MobPart::SpecialRear },
        { 27235U, MobPart::Head },
        { 27229U, MobPart::Legs },
        { 27234U, MobPart::SpecialLeft },
        { 27273U, MobPart::LeftArm },
        { 27275U, MobPart::SpecialLeft },
        { 27159U, MobPart::Head },
        { 27118U, MobPart::SpecialRear },
    };

    for (const auto& entry : expected)
    {
        const auto part = bahamut::map::PartForWeaponSkill(entry.id);
        REQUIRE(part.has_value());
        CHECK(*part == entry.part);
    }
    CHECK_FALSE(bahamut::map::PartForWeaponSkill(27112U).has_value());
}

TEST_CASE("Mob parts rule loader decodes the shipped rules and skill requirements", "[map][mob-parts]")
{
    using namespace bahamut::map;
    const auto rules = DecodeMobPartRules(data::ReadFile("data/mob_part_rules.yaml"));
    SetMobPartRules(rules);
    CHECK(rules.breakShare == 0.25);
    CHECK(rules.incapacitationDurationMs == 30000U);
    CHECK(rules.weaponskills.size() == 15U);
    CHECK(rules.keywordGroups.size() == 5U);
    REQUIRE(rules.skillRequirements.size() == GetMobSkills().size());
    for (const auto& skill : GetMobSkills())
    {
        CAPTURE(skill.id, skill.name);
        CHECK(rules.skillRequirements.at(skill.id) == NeededParts(skill.name));
        CHECK(NeededPartsForSkill(skill.id) == rules.skillRequirements.at(skill.id));
    }
    CHECK(NeededPartsForSkill(0U) == 0U);
}

TEST_CASE("Mob parts rule loader rejects bad input", "[map][mob-parts]")
{
    using bahamut::map::DecodeMobPartRules;
    const std::string prefix = "break_share: 0.25\nincapacitation_duration_ms: 30000\n";
    const std::string group  = "keyword_groups: [{parts: [5], words: [horn]}]\n";
    CHECK_THROWS_AS(DecodeMobPartRules(prefix + "weaponskills: {99999: 5}\n" + group), std::runtime_error);
    CHECK_THROWS_AS(DecodeMobPartRules(prefix + "weaponskills: {27111: 1}\n" + group), std::runtime_error);
    CHECK_THROWS_AS(DecodeMobPartRules(prefix + "weaponskills: {27111: 5}\n"
                                                "keyword_groups: [{parts: [5], words: [bad-word]}]\n"),
                    std::runtime_error);
    CHECK_THROWS_AS(DecodeMobPartRules(prefix + "weaponskills: {27111: 5}\n"
                                                "keyword_groups: [{parts: [5], words: [horn], plurals: [wing]}]\n"),
                    std::runtime_error);
}

TEST_CASE("Mob parts mask and breakage bits use their pinned bit orders", "[map][mob-parts]")
{
    CHECK(PartMaskBit(MobPart::Body) == 0x01U);
    CHECK(PartMaskBit(MobPart::SpecialRear) == 0x80U);
    CHECK(PartBreakageBit(MobPart::Body) == 0x80U);
    CHECK(PartBreakageBit(MobPart::SpecialRear) == 0x01U);
    CHECK(PartMaskBit(MobPart::Head) == 0x10U);
    CHECK(PartBreakageBit(MobPart::Head) == 0x08U);
    CHECK(MaskHasPart(0x13U, MobPart::RightArm));
    CHECK_FALSE(MaskHasPart(0x13U, MobPart::LeftArm));
    CHECK(bahamut::map::kDefaultMobPartsMask == 0x01U);
    CHECK(bahamut::map::PartIncapacitationStatusId(MobPart::Body) == 223021U);
    CHECK(bahamut::map::PartIncapacitationStatusId(MobPart::SpecialRear) == 223028U);
    CHECK(bahamut::map::IsPartIncapacitationStatusId(223022U));
    CHECK(bahamut::map::IsPartIncapacitationStatusId(223028U));
    CHECK(bahamut::map::IsPartIncapacitationStatusId(223021U));
    CHECK_FALSE(bahamut::map::IsPartIncapacitationStatusId(223020U));
    CHECK_FALSE(bahamut::map::IsPartIncapacitationStatusId(223029U));
}

TEST_CASE("Mob parts races map to pinned part masks and name rows", "[map][mob-parts]")
{
    const RacePartMasksReset reset;

    SetRacePartMasks({});
    CHECK(PartsForRace(1014U) == bahamut::map::kDefaultMobPartsMask);

    LoadShippedTable();

    // Race id, server mask and the (part, name row) pairs the Lodestone lists.
    struct Pinned
    {
        std::uint32_t                                  raceId;
        std::uint8_t                                   mask;
        std::initializer_list<std::pair<MobPart, int>> names;
    };

    constexpr std::uint8_t body     = 0x01U;
    constexpr std::uint8_t head     = PartMaskBit(MobPart::Head);
    constexpr std::uint8_t legs     = PartMaskBit(MobPart::Legs);
    constexpr std::uint8_t rear     = PartMaskBit(MobPart::SpecialRear);
    const Pinned           pinned[] = {
        { 1004U, body | head, { { MobPart::Head, 41 } } },
        { 1005U, body | head | legs, { { MobPart::Head, 41 }, { MobPart::Legs, 32 } } },
        { 1006U, body | head, { { MobPart::Head, 41 } } },
        { 1009U, body | legs, { { MobPart::Legs, 32 } } },
        { 1011U, body | rear, { { MobPart::SpecialRear, 82 } } },
        { 1013U, body | PartMaskBit(MobPart::SpecialRight) | PartMaskBit(MobPart::SpecialLeft), { { MobPart::SpecialRight, 58 }, { MobPart::SpecialLeft, 71 } } },
        { 1014U, body | head, { { MobPart::Head, 41 } } },
        { 1015U, body | head, { { MobPart::Head, 41 } } },
        { 1017U, body | head | rear, { { MobPart::Head, 43 }, { MobPart::SpecialRear, 84 } } },
        { 1019U, body | head, { { MobPart::Head, 44 } } },
        { 1021U, body | rear, { { MobPart::SpecialRear, 85 } } },
        { 1023U, body | head, { { MobPart::Head, 42 } } },
        { 1026U, body | head, { { MobPart::Head, 41 } } },
        { 1027U, body | head, { { MobPart::Head, 45 } } },
        { 1030U, body | head, { { MobPart::Head, 46 } } },
        { 1036U, body | head | legs, { { MobPart::Head, 41 }, { MobPart::Legs, 32 } } },
        { 1076U, body | rear, { { MobPart::SpecialRear, 82 } } },
    };
    CHECK(DecodeRacePartMasks(bahamut::map::data::ReadFile("data/mob_race_parts.yaml")).size() == std::size(pinned));
    for (const auto& entry : pinned)
    {
        CAPTURE(entry.raceId);
        CHECK(PartsForRace(entry.raceId) == entry.mask);
        CHECK(PartNameRow(entry.raceId, MobPart::Body) == 0U);
        for (const auto& [part, row] : entry.names)
        {
            CHECK(PartNameRow(entry.raceId, part) == row);
        }
    }
    // Every other race, and no race at all, has the body only.
    for (const std::uint32_t raceId : { 1002U, 1003U, 1008U, 1010U, 1025U, 1032U, 1033U, 1037U, 1038U, 1040U, 1068U, 1095U, 0U })
    {
        CAPTURE(raceId);
        CHECK(PartsForRace(raceId) == bahamut::map::kDefaultMobPartsMask);
        CHECK(PartNameRow(raceId, MobPart::Head) == 0U);
    }
}

TEST_CASE("Mob parts table rejects bad input", "[map][mob-parts]")
{
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {9: 41}}\n"), std::runtime_error);
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {1: 41}}\n"), std::runtime_error);
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {5: 0}}\n"), std::runtime_error);
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {5: 256}}\n"), std::runtime_error);
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {}}\n"), std::runtime_error);
    CHECK_THROWS_AS(DecodeRacePartMasks("races: {1000: {5: 41}, 1000: {4: 32}}\n"), std::exception);
    CHECK_THROWS_AS(DecodeRacePartMasks("presets: {}\nraces: {}\n"), std::runtime_error);
    const auto table = DecodeRacePartMasks("races: {1000: {8: 85, 5: 41}}\n");
    CHECK(table.at(1000U).mask == 0x91U);
    CHECK(table.at(1000U).nameRows[7] == 85U);
    CHECK(table.at(1000U).nameRows[4] == 41U);
}

TEST_CASE("Mob parts keyword groups match their pinned words and counts", "[map][mob-parts]")
{
    bahamut::test::LoadShippedMobPartRules();
    constexpr std::uint8_t specials = PartMaskBit(MobPart::SpecialRight) | PartMaskBit(MobPart::SpecialLeft);
    constexpr std::uint8_t rear     = PartMaskBit(MobPart::SpecialRear);
    constexpr std::uint8_t head     = PartMaskBit(MobPart::Head);
    constexpr std::uint8_t arms     = PartMaskBit(MobPart::RightArm) | PartMaskBit(MobPart::LeftArm);
    constexpr std::uint8_t legs     = PartMaskBit(MobPart::Legs);

    const struct
    {
        std::uint8_t                       mask;
        std::initializer_list<const char*> words;
    } groups[] = {
        { specials, { "horn", "wing", "whisker", "feather", "tusk", "vine", "tendril", "branch", "bough" } },
        { rear, { "tail", "sting", "stinger" } },
        { head, { "head", "bite", "fang", "maw", "jaw", "beak", "breath", "gaze", "glare", "stare", "eye", "howl", "growl", "roar", "caw", "shriek", "bellow", "spit", "belch", "lap", "skull", "mandible", "sneeze" } },
        { arms, { "claw", "swipe", "slash", "scythe", "punch", "cuff", "smash", "clap", "backhand", "pound", "blow", "fist" } },
        { legs, { "kick", "stomp", "heel", "hoof", "charge", "stampede", "trample", "romp", "tumble", "somersault", "drop" } },
    };

    std::size_t count = 0U;
    for (const auto& group : groups)
    {
        for (const char* word : group.words)
        {
            CAPTURE(word);
            CHECK(NeededParts(std::string("x_") + word + "_y") == group.mask);
            ++count;
        }
    }
    CHECK(count == 9U + 3U + 23U + 12U + 11U);
}

TEST_CASE("Mob parts needed parts matching honors word boundaries and exceptions", "[map][mob-parts]")
{
    bahamut::test::LoadShippedMobPartRules();
    constexpr std::uint8_t specials = PartMaskBit(MobPart::SpecialRight) | PartMaskBit(MobPart::SpecialLeft);
    constexpr std::uint8_t armBits  = PartMaskBit(MobPart::RightArm) | PartMaskBit(MobPart::LeftArm);
    CHECK(NeededParts("attack") == 0U);
    CHECK(NeededParts("") == 0U);
    // Matching is case-insensitive and by whole word; words split on non-letters.
    CHECK(NeededParts("Horn_Gore") == specials);
    CHECK(NeededParts("HORN GORE") == specials);
    CHECK(NeededParts("discharge") == 0U);
    CHECK(NeededParts("thorns") == 0U);
    CHECK(NeededParts("clap") == armBits);
    // A plural is accepted where the action names need it; a compound is not.
    CHECK(NeededParts("Claws") == armBits);
    CHECK(NeededParts("Clawhammer") == 0U);
    CHECK(NeededParts("Claw_Hammer") == armBits);
    CHECK(NeededParts("fists_of_fury") == armBits);
    CHECK(NeededParts("Fistful") == 0U);
    CHECK(NeededParts("jaws") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("jawbreaker") == 0U);
    CHECK(NeededParts("tendrils") == specials);
    CHECK(NeededParts("tendrilsnare") == 0U);
    // The other keywords take no plural.
    CHECK(NeededParts("horns") == 0U);
    // Closed compounds are explicit keywords, mapped to the part they named before.
    CHECK(NeededParts("nutkick") == PartMaskBit(MobPart::Legs));
    CHECK(NeededParts("hoofkick") == PartMaskBit(MobPart::Legs));
    CHECK(NeededParts("swarmsting") == PartMaskBit(MobPart::SpecialRear));
    CHECK(NeededParts("firespit") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("howling") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("bellowing_grunt") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("ravensbeak") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("shockbreath") == PartMaskBit(MobPart::Head));
    CHECK(NeededParts("featherlance") == specials);
    // The false matches stay out.
    for (const char* name : { "thorns", "wheel", "respite", "swing", "twisting" })
    {
        CAPTURE(name);
        CHECK(NeededParts(name) == 0U);
    }
    // A move named for several groups needs every group's parts.
    CHECK(NeededParts("somersault_slash") ==
          (PartMaskBit(MobPart::Legs) | PartMaskBit(MobPart::RightArm) | PartMaskBit(MobPart::LeftArm)));
    CHECK(NeededParts("scythe_tail") ==
          (PartMaskBit(MobPart::RightArm) | PartMaskBit(MobPart::LeftArm) | PartMaskBit(MobPart::SpecialRear)));
    // A two-part move is blocked when either part is incapacitated.
    const auto arms = NeededParts("frenzied_claw");
    CHECK(bahamut::map::SkillBlockedByParts(arms, PartMaskBit(MobPart::RightArm)));
    CHECK(bahamut::map::SkillBlockedByParts(arms, PartMaskBit(MobPart::LeftArm)));
    CHECK_FALSE(bahamut::map::SkillBlockedByParts(arms, PartMaskBit(MobPart::Head)));
    CHECK_FALSE(bahamut::map::SkillBlockedByParts(arms, 0U));
    CHECK_FALSE(bahamut::map::SkillBlockedByParts(0U, 0xFFU));
}
