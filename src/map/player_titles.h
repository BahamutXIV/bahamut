#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "data/enums/title.h"

namespace bahamut::map
{

// xivl-decomp:docs/script/player-achievement-titles.md, sheet joins and clearing.
// xivl-client-data:manifests/tables.json achievement.csv, labeled column 3 (row ID precedes column 0).
// xivl-client-data:manifests/tables.json xtx_title.csv, English columns 3-5.
// This catalog covers nonzero achievement sheet links; admission and ordinals follow below.
struct PlayerTitleEntry
{
    PlayerTitle id;
    // All sheet rows linking this title. A zero second element means no second row.
    std::array<std::uint32_t, 2> achievementIds;
    std::string_view             englishText;
    std::string_view             englishAlternateText;
    // The locale Boolean is retained without assigning an unestablished formatting meaning.
    bool englishFlag;
};

inline constexpr std::array<PlayerTitleEntry, 105> kPlayerTitles = { {
    { PlayerTitle::TheInsatiable, { 511, 599 }, "the Insatiable", "the Insatiable", false },
    { PlayerTitle::TheTrue, { 504, 592 }, "the True", "the True", false },
    { PlayerTitle::Coeurlfist, { 505, 593 }, "Coeurlfist", "Coeurlfist", true },
    { PlayerTitle::Ironeater, { 506, 594 }, "Ironeater", "Ironeater", true },
    { PlayerTitle::OfTheVengefulLance, { 507, 595 }, "of the Vengeful Lance", "of the Vengeful Lance", false },
    { PlayerTitle::TheGodsbow, { 508, 596 }, "the Godsbow", "the Godsbow", false },
    { PlayerTitle::TheWhite, { 509, 597 }, "the White", "the White", false },
    { PlayerTitle::Starcaller, { 510, 598 }, "Starcaller", "Starcaller", true },
    { PlayerTitle::TheExterminator, { 106, 197 }, "the Exterminator", "the Exterminator", false },
    { PlayerTitle::NotoriousMonsterHunter, { 115, 198 }, "Notorious Monster Hunter", "Notorious Monster Hunter", true },
    { PlayerTitle::HonestGillionaire, { 406, 498 }, "Honest Gillionaire", "Honest Gillionaire", true },
    { PlayerTitle::RuthlessGillionaire, { 412, 499 }, "Ruthless Gillionaire", "Ruthless Gillionaire", true },
    { PlayerTitle::Warmonger, { 226, 390 }, "Warmonger", "Warmonger", true },
    { PlayerTitle::Archmage, { 237, 391 }, "Archmage", "Archmage", true },
    { PlayerTitle::BuilderOfTheRealm, { 279, 392 }, "Builder of the Realm", "Builder of the Realm", false },
    { PlayerTitle::ProviderOfTheRealm, { 295, 393 }, "Provider of the Realm", "Provider of the Realm", false },
    { PlayerTitle::OfTheGoldenSaw, { 605, 683 }, "of the Golden Saw", "of the Golden Saw", false },
    { PlayerTitle::OfTheGoldenAnvil, { 611, 684 }, "of the Golden Anvil", "of the Golden Anvil", false },
    { PlayerTitle::OfTheGoldenHammer, { 617, 685 }, "of the Golden Hammer", "of the Golden Hammer", false },
    { PlayerTitle::OfTheGoldenLeaf, { 623, 686 }, "of the Golden Leaf", "of the Golden Leaf", false },
    { PlayerTitle::OfTheGoldenHide, { 629, 687 }, "of the Golden Hide", "of the Golden Hide", false },
    { PlayerTitle::OfTheGoldenNeedle, { 635, 688 }, "of the Golden Needle", "of the Golden Needle", false },
    { PlayerTitle::OfTheGoldenLead, { 641, 689 }, "of the Golden Lead", "of the Golden Lead", false },
    { PlayerTitle::OfTheGoldenLadle, { 647, 690 }, "of the Golden Ladle", "of the Golden Ladle", false },
    { PlayerTitle::Meadowbreaker, { 706, 879 }, "Meadowbreaker", "Meadowbreaker", true },
    { PlayerTitle::Forestbreaker, { 712, 880 }, "Forestbreaker", "Forestbreaker", true },
    { PlayerTitle::Desertbreaker, { 718, 881 }, "Desertbreaker", "Desertbreaker", true },
    { PlayerTitle::OfTheMeadowMines, { 725, 882 }, "of the Meadow Mines", "of the Meadow Mines", false },
    { PlayerTitle::OfTheForestMines, { 731, 883 }, "of the Forest Mines", "of the Forest Mines", false },
    { PlayerTitle::OfTheDesertMines, { 737, 884 }, "of the Desert Mines", "of the Desert Mines", false },
    { PlayerTitle::Meadowreaper, { 743, 885 }, "Meadowreaper", "Meadowreaper", true },
    { PlayerTitle::Forestreaper, { 749, 886 }, "Forestreaper", "Forestreaper", true },
    { PlayerTitle::Desertreaper, { 755, 887 }, "Desertreaper", "Desertreaper", true },
    { PlayerTitle::OfTheMeadowGrasses, { 762, 888 }, "of the Meadow Grasses", "of the Meadow Grasses", false },
    { PlayerTitle::OfTheForestGrasses, { 768, 889 }, "of the Forest Grasses", "of the Forest Grasses", false },
    { PlayerTitle::OfTheDesertGrasses, { 774, 890 }, "of the Desert Grasses", "of the Desert Grasses", false },
    { PlayerTitle::Meadowcaster, { 780, 891 }, "Meadowcaster", "Meadowcaster", true },
    { PlayerTitle::Forestcaster, { 786, 892 }, "Forestcaster", "Forestcaster", true },
    { PlayerTitle::Desertcaster, { 792, 893 }, "Desertcaster", "Desertcaster", true },
    { PlayerTitle::OfTheMeadowPools, { 799, 894 }, "of the Meadow Pools", "of the Meadow Pools", false },
    { PlayerTitle::OfTheForestPools, { 805, 895 }, "of the Forest Pools", "of the Forest Pools", false },
    { PlayerTitle::OfTheDesertPools, { 811, 896 }, "of the Desert Pools", "of the Desert Pools", false },
    { PlayerTitle::CarrierOfTheCauldron, { 997, 0 }, "Carrier of the Cauldron", "Carrier of the Cauldron", false },
    { PlayerTitle::TheAssimilator, { 998, 0 }, "the Assimilator", "the Assimilator", false },
    { PlayerTitle::SeekerOfBlood, { 1005, 1191 }, "Seeker of Blood", "Seeker of Blood", false },
    { PlayerTitle::SeekerOfTruth, { 1006, 1192 }, "Seeker of Truth", "Seeker of Truth", false },
    { PlayerTitle::SeekerOfSkill, { 1007, 1193 }, "Seeker of Skill", "Seeker of Skill", false },
    { PlayerTitle::SeekerOfBounty, { 1008, 1194 }, "Seeker of Bounty", "Seeker of Bounty", false },
    { PlayerTitle::Sidestepper, { 1013, 1188 }, "Sidestepper", "Sidestepper", true },
    { PlayerTitle::LordProtector, { 1019, 1189 }, "Lord Protector", "Lady Protector", true },
    { PlayerTitle::LordCreator, { 1026, 1190 }, "Lord Creator", "Lady Creator", true },
    { PlayerTitle::Peacemaker, { 1030, 1173 }, "Peacemaker", "Peacemaker", true },
    { PlayerTitle::TheLastResort, { 1037, 1174 }, "the Last Resort", "the Last Resort", false },
    { PlayerTitle::TheSwordOfLaNoscea, { 1047, 1175 }, "the Sword of La Noscea", "the Sword of La Noscea", false },
    { PlayerTitle::TheSwordOfTheShroud, { 1055, 1176 }, "the Sword of the Shroud", "the Sword of the Shroud", false },
    { PlayerTitle::TheSwordOfThanalan, { 1063, 1177 }, "the Sword of Thanalan", "the Sword of Thanalan", false },
    { PlayerTitle::TheSwordOfEorzea, { 1064, 1178 }, "the Sword of Eorzea", "the Sword of Eorzea", false },
    { PlayerTitle::TheShieldOfLaNoscea, { 1073, 1179 }, "the Shield of La Noscea", "the Shield of La Noscea", false },
    { PlayerTitle::TheShieldOfTheShroud, { 1081, 1180 }, "the Shield of the Shroud", "the Shield of the Shroud", false },
    { PlayerTitle::TheShieldOfThanalan, { 1089, 1181 }, "the Shield of Thanalan", "the Shield of Thanalan", false },
    { PlayerTitle::TheShieldOfEorzea, { 1090, 1182 }, "the Shield of Eorzea", "the Shield of Eorzea", false },
    { PlayerTitle::BrotherOfTheBrokenBlade, { 1092, 1183 }, "Brother of the Broken Blade", "Sister of the Broken Blade", true },
    { PlayerTitle::TheWardensWall, { 1094, 1184 }, "the Warden's Wall", "the Warden's Wall", false },
    { PlayerTitle::BearerOfTheHorn, { 1096, 1185 }, "Bearer of the Horn", "Bearer of the Horn", true },
    { PlayerTitle::TheUncommitted, { 1097, 1186 }, "the Uncommitted", "the Uncommitted", false },
    { PlayerTitle::TheProfessional, { 1105, 1187 }, "the Professional", "the Professional", false },
    { PlayerTitle::Inquisitor, { 1157, 2001 }, "Inquisitor", "Inquisitor", true },
    { PlayerTitle::DivineCrusher, { 1158, 2006 }, "Divine Crusher", "Divine Crusher", true },
    { PlayerTitle::Stonesplitter, { 1159, 2011 }, "Stonesplitter", "Stonesplitter", true },
    { PlayerTitle::AKoboldsWorstNightmare, { 1160, 2020 }, "A Kobold's Worst Nightmare", "A Kobold's Worst Nightmare", false },
    { PlayerTitle::AnIxalsWorstNightmare, { 1161, 2025 }, "An Ixal's Worst Nightmare", "An Ixal's Worst Nightmare", false },
    { PlayerTitle::AnAmaljaasWorstNightmare, { 1162, 2030 }, "An Amalj'aa's Worst Nightmare", "An Amalj'aa's Worst Nightmare", false },
    { PlayerTitle::TheGuardianOfAleport, { 1163, 2035 }, "the Guardian of Aleport", "the Guardian of Aleport", false },
    { PlayerTitle::TheGuardianOfHyrstmill, { 1164, 2040 }, "the Guardian of Hyrstmill", "the Guardian of Hyrstmill", false },
    { PlayerTitle::TheGuardianOfTheGoldenBazaar, { 1165, 2045 }, "the Guardian of the Golden Bazaar", "the Guardian of the Golden Bazaar", false },
    { PlayerTitle::TheWindOfAleport, { 1166, 2050 }, "the Wind of Aleport", "the Wind of Aleport", false },
    { PlayerTitle::TheWindOfHyrstmill, { 1167, 2055 }, "the Wind of Hyrstmill", "the Wind of Hyrstmill", false },
    { PlayerTitle::TheWindOfTheGoldenBazaar, { 1168, 2060 }, "the Wind of the Golden Bazaar", "the Wind of the Golden Bazaar", false },
    { PlayerTitle::TheHandOfAleport, { 1169, 2065 }, "the Hand of Aleport", "the Hand of Aleport", false },
    { PlayerTitle::TheHandOfHyrstmill, { 1171, 2070 }, "the Hand of Hyrstmill", "the Hand of Hyrstmill", false },
    { PlayerTitle::TheHandOfTheGoldenBazaar, { 1172, 2075 }, "the Hand of the Golden Bazaar", "the Hand of the Golden Bazaar", false },
    { PlayerTitle::WildThing, { 1201, 1281 }, "Wild Thing", "Wild Thing", true },
    { PlayerTitle::TheWinterWyrm, { 1206, 1282 }, "the Winter Wyrm", "the Winter Wyrm", false },
    { PlayerTitle::MessengerOfLove, { 1210, 1283 }, "Messenger of Love", "Messenger of Love", true },
    { PlayerTitle::RoyalSeneschal, { 1211, 1284 }, "Royal Seneschal", "Princess for a Day", true },
    { PlayerTitle::Dreamseeker, { 1217, 1285 }, "Dreamseeker", "Dreamseeker", true },
    { PlayerTitle::Cascadier, { 1225, 1286 }, "Cascadier", "Cascadier", true },
    { PlayerTitle::CrystalBearer, { 1226, 1287 }, "Crystal Bearer", "Crystal Bearer", true },
    { PlayerTitle::Stormlord, { 1506, 1671 }, "Stormlord", "Stormlady", true },
    { PlayerTitle::Serpentlord, { 1510, 1673 }, "Serpentlord", "Serpentlady", true },
    { PlayerTitle::Flamelord, { 1514, 1675 }, "Flamelord", "Flamelady", true },
    { PlayerTitle::TheStormsworn, { 1518, 1677 }, "the Stormsworn", "the Stormsworn", false },
    { PlayerTitle::TheSerpentsworn, { 1522, 1679 }, "the Serpentsworn", "the Serpentsworn", false },
    { PlayerTitle::TheFlamesworn, { 1526, 1681 }, "the Flamesworn", "the Flamesworn", false },
    { PlayerTitle::Stormcarrier, { 1530, 1683 }, "Stormcarrier", "Stormcarrier", true },
    { PlayerTitle::Serpentcarrier, { 1534, 1685 }, "Serpentcarrier", "Serpentcarrier", true },
    { PlayerTitle::Flamecarrier, { 1538, 1687 }, "Flamecarrier", "Flamecarrier", true },
    { PlayerTitle::Stormbringer, { 1542, 1689 }, "Stormbringer", "Stormbringer", true },
    { PlayerTitle::Serpentbringer, { 1546, 1691 }, "Serpentbringer", "Serpentbringer", true },
    { PlayerTitle::Flamebringer, { 1550, 1693 }, "Flamebringer", "Flamebringer", true },
    { PlayerTitle::Featherfoot, { 1554, 1695 }, "Featherfoot", "Featherfoot", true },
    { PlayerTitle::ABosBestFriend, { 1561, 1697 }, "A Bo's Best Friend", "A Bo's Best Friend", true },
    { PlayerTitle::Lightning, { 1557, 1696 }, "Lightning", "Lightning", true },
    { PlayerTitle::Cavalier, { 1565, 1699 }, "Cavalier", "Cavalier", true },
    { PlayerTitle::TheWanderersShadow, { 1406, 1499 }, "the Wanderer's Shadow", "the Wanderer's Shadow", false },
} };

[[nodiscard]] constexpr const PlayerTitleEntry* FindPlayerTitle(std::uint32_t titleId)
{
    for (const auto& entry : kPlayerTitles)
    {
        if (static_cast<std::uint32_t>(entry.id) == titleId)
        {
            return &entry;
        }
    }
    return nullptr;
}

// A sheet link does not establish that completing this row enables the title.
[[nodiscard]] constexpr PlayerTitle PlayerTitleForAchievement(std::uint32_t achievementId)
{
    if (achievementId != 0)
    {
        for (const auto& entry : kPlayerTitles)
        {
            for (const auto linkedId : entry.achievementIds)
            {
                if (linkedId == achievementId)
                {
                    return entry.id;
                }
            }
        }
    }
    return PlayerTitle::None;
}

// xivl-decomp:config/achievement_title_map.json, complete title-linked rows; derivation in
// xivl-decomp:docs/script/player-achievement-titles.md, complete title-linked achievement map.
// Ordinals are 0-based bit positions in the 1024-bit completion state.
// Direct completion and predicate-parent completion are independent native joins.
struct PlayerTitleAchievement
{
    std::uint32_t achievementId;
    std::uint16_t completionOrdinal;
    bool          eligibleForAvailableTitle;
    std::uint32_t predicateParentId;
    // Meaningful only when predicateParentId is nonzero.
    std::uint16_t predicateParentOrdinal;
};

inline constexpr std::array<PlayerTitleAchievement, 208> kPlayerTitleAchievements = { {
    { 106, 6, false, 197, 18 },
    { 115, 15, false, 198, 19 },
    { 197, 18, true, 0, 0 },
    { 198, 19, true, 0, 0 },
    { 226, 76, false, 390, 146 },
    { 237, 87, false, 391, 147 },
    { 279, 129, false, 392, 148 },
    { 295, 145, false, 393, 149 },
    { 390, 146, true, 0, 0 },
    { 391, 147, true, 0, 0 },
    { 392, 148, true, 0, 0 },
    { 393, 149, true, 0, 0 },
    { 406, 206, false, 498, 213 },
    { 412, 212, false, 499, 214 },
    { 498, 213, true, 0, 0 },
    { 499, 214, true, 0, 0 },
    { 504, 254, false, 592, 263 },
    { 505, 255, false, 593, 264 },
    { 506, 256, false, 594, 265 },
    { 507, 257, false, 595, 266 },
    { 508, 258, false, 596, 267 },
    { 509, 259, false, 597, 268 },
    { 510, 260, false, 598, 269 },
    { 511, 261, false, 599, 262 },
    { 592, 263, true, 0, 0 },
    { 593, 264, true, 0, 0 },
    { 594, 265, true, 0, 0 },
    { 595, 266, true, 0, 0 },
    { 596, 267, true, 0, 0 },
    { 597, 268, true, 0, 0 },
    { 598, 269, true, 0, 0 },
    { 599, 262, true, 0, 0 },
    { 605, 305, false, 683, 349 },
    { 611, 311, false, 684, 350 },
    { 617, 317, false, 685, 351 },
    { 623, 323, false, 686, 352 },
    { 629, 329, false, 687, 353 },
    { 635, 335, false, 688, 354 },
    { 641, 341, false, 689, 355 },
    { 647, 347, false, 690, 356 },
    { 683, 349, true, 0, 0 },
    { 684, 350, true, 0, 0 },
    { 685, 351, true, 0, 0 },
    { 686, 352, true, 0, 0 },
    { 687, 353, true, 0, 0 },
    { 688, 354, true, 0, 0 },
    { 689, 355, true, 0, 0 },
    { 690, 356, true, 0, 0 },
    { 706, 406, false, 879, 512 },
    { 712, 412, false, 880, 513 },
    { 718, 418, false, 881, 514 },
    { 725, 425, false, 882, 515 },
    { 731, 431, false, 883, 516 },
    { 737, 437, false, 884, 517 },
    { 743, 443, false, 885, 518 },
    { 749, 449, false, 886, 519 },
    { 755, 455, false, 887, 520 },
    { 762, 462, false, 888, 521 },
    { 768, 468, false, 889, 522 },
    { 774, 474, false, 890, 523 },
    { 780, 480, false, 891, 524 },
    { 786, 486, false, 892, 525 },
    { 792, 492, false, 893, 526 },
    { 799, 499, false, 894, 527 },
    { 805, 505, false, 895, 528 },
    { 811, 511, false, 896, 529 },
    { 879, 512, true, 0, 0 },
    { 880, 513, true, 0, 0 },
    { 881, 514, true, 0, 0 },
    { 882, 515, true, 0, 0 },
    { 883, 516, true, 0, 0 },
    { 884, 517, true, 0, 0 },
    { 885, 518, true, 0, 0 },
    { 886, 519, true, 0, 0 },
    { 887, 520, true, 0, 0 },
    { 888, 521, true, 0, 0 },
    { 889, 522, true, 0, 0 },
    { 890, 523, true, 0, 0 },
    { 891, 524, true, 0, 0 },
    { 892, 525, true, 0, 0 },
    { 893, 526, true, 0, 0 },
    { 894, 527, true, 0, 0 },
    { 895, 528, true, 0, 0 },
    { 896, 529, true, 0, 0 },
    { 997, 565, true, 0, 0 },
    { 998, 566, true, 0, 0 },
    { 1005, 605, false, 1191, 639 },
    { 1006, 606, false, 1192, 640 },
    { 1007, 607, false, 1193, 641 },
    { 1008, 608, false, 1194, 642 },
    { 1013, 613, false, 1188, 648 },
    { 1019, 619, false, 1189, 649 },
    { 1026, 626, false, 1190, 650 },
    { 1030, 630, false, 1173, 568 },
    { 1037, 637, false, 1174, 225 },
    { 1047, 659, false, 1175, 580 },
    { 1055, 667, false, 1176, 579 },
    { 1063, 675, false, 1177, 578 },
    { 1064, 676, false, 1178, 577 },
    { 1073, 685, false, 1179, 576 },
    { 1081, 693, false, 1180, 575 },
    { 1089, 598, false, 1181, 574 },
    { 1090, 597, false, 1182, 573 },
    { 1092, 595, false, 1183, 572 },
    { 1094, 593, false, 1184, 571 },
    { 1096, 591, false, 1185, 570 },
    { 1097, 590, false, 1186, 569 },
    { 1105, 582, false, 1187, 581 },
    { 1157, 939, true, 0, 0 },
    { 1158, 940, true, 0, 0 },
    { 1159, 941, true, 0, 0 },
    { 1160, 942, true, 0, 0 },
    { 1161, 943, true, 0, 0 },
    { 1162, 944, true, 0, 0 },
    { 1163, 945, true, 0, 0 },
    { 1164, 946, true, 0, 0 },
    { 1165, 947, true, 0, 0 },
    { 1166, 948, true, 0, 0 },
    { 1167, 949, true, 0, 0 },
    { 1168, 950, true, 0, 0 },
    { 1169, 951, true, 0, 0 },
    { 1171, 952, true, 0, 0 },
    { 1172, 953, true, 0, 0 },
    { 1173, 568, true, 0, 0 },
    { 1174, 225, true, 0, 0 },
    { 1175, 580, true, 0, 0 },
    { 1176, 579, true, 0, 0 },
    { 1177, 578, true, 0, 0 },
    { 1178, 577, true, 0, 0 },
    { 1179, 576, true, 0, 0 },
    { 1180, 575, true, 0, 0 },
    { 1181, 574, true, 0, 0 },
    { 1182, 573, true, 0, 0 },
    { 1183, 572, true, 0, 0 },
    { 1184, 571, true, 0, 0 },
    { 1185, 570, true, 0, 0 },
    { 1186, 569, true, 0, 0 },
    { 1187, 581, true, 0, 0 },
    { 1188, 648, true, 0, 0 },
    { 1189, 649, true, 0, 0 },
    { 1190, 650, true, 0, 0 },
    { 1191, 639, true, 0, 0 },
    { 1192, 640, true, 0, 0 },
    { 1193, 641, true, 0, 0 },
    { 1194, 642, true, 0, 0 },
    { 1201, 701, false, 1281, 707 },
    { 1206, 706, false, 1282, 708 },
    { 1210, 712, false, 1283, 713 },
    { 1211, 714, false, 1284, 715 },
    { 1217, 721, false, 1285, 722 },
    { 1225, 729, false, 1286, 730 },
    { 1226, 731, false, 1287, 732 },
    { 1281, 707, true, 0, 0 },
    { 1282, 708, true, 0, 0 },
    { 1283, 713, true, 0, 0 },
    { 1284, 715, true, 0, 0 },
    { 1285, 722, true, 0, 0 },
    { 1286, 730, true, 0, 0 },
    { 1287, 732, true, 0, 0 },
    { 1406, 806, false, 1499, 807 },
    { 1499, 807, true, 0, 0 },
    { 1506, 826, false, 1671, 886 },
    { 1510, 830, false, 1673, 888 },
    { 1514, 834, false, 1675, 890 },
    { 1518, 838, false, 1677, 892 },
    { 1522, 842, false, 1679, 894 },
    { 1526, 846, false, 1681, 896 },
    { 1530, 850, false, 1683, 898 },
    { 1534, 854, false, 1685, 900 },
    { 1538, 858, false, 1687, 902 },
    { 1542, 862, false, 1689, 904 },
    { 1546, 866, false, 1691, 906 },
    { 1550, 870, false, 1693, 908 },
    { 1554, 874, false, 1695, 910 },
    { 1557, 877, false, 1696, 911 },
    { 1561, 881, false, 1697, 912 },
    { 1565, 885, false, 1699, 914 },
    { 1671, 886, true, 0, 0 },
    { 1673, 888, true, 0, 0 },
    { 1675, 890, true, 0, 0 },
    { 1677, 892, true, 0, 0 },
    { 1679, 894, true, 0, 0 },
    { 1681, 896, true, 0, 0 },
    { 1683, 898, true, 0, 0 },
    { 1685, 900, true, 0, 0 },
    { 1687, 902, true, 0, 0 },
    { 1689, 904, true, 0, 0 },
    { 1691, 906, true, 0, 0 },
    { 1693, 908, true, 0, 0 },
    { 1695, 910, true, 0, 0 },
    { 1696, 911, true, 0, 0 },
    { 1697, 912, true, 0, 0 },
    { 1699, 914, true, 0, 0 },
    { 2001, 954, false, 1157, 939 },
    { 2006, 955, false, 1158, 940 },
    { 2011, 956, false, 1159, 941 },
    { 2020, 961, false, 1160, 942 },
    { 2025, 966, false, 1161, 943 },
    { 2030, 971, false, 1162, 944 },
    { 2035, 976, false, 1163, 945 },
    { 2040, 981, false, 1164, 946 },
    { 2045, 986, false, 1165, 947 },
    { 2050, 991, false, 1166, 948 },
    { 2055, 996, false, 1167, 949 },
    { 2060, 1001, false, 1168, 950 },
    { 2065, 1006, false, 1169, 951 },
    { 2070, 1011, false, 1171, 952 },
    { 2075, 1016, false, 1172, 953 },
} };

[[nodiscard]] constexpr const PlayerTitleAchievement* FindPlayerTitleAchievement(std::uint32_t achievementId)
{
    for (const auto& entry : kPlayerTitleAchievements)
    {
        if (entry.achievementId == achievementId)
        {
            return &entry;
        }
    }
    return nullptr;
}

// Listed rows that link no title themselves and hold it on their parent row.
// xivl-decomp:docs/script/achievement-reward-parents-and-list-steps.md, reward parents.
// Ordinals: xivl-decomp:config/achievement_completion_ordinals.json.
inline constexpr std::array<PlayerTitleAchievement, 2> kUnlinkedTitleRewards = { {
    { 905, 555, false, 997, 565 },
    { 914, 564, false, 998, 566 },
} };

// The row of a listed achievement whose title a parent row holds, or null.
[[nodiscard]] constexpr const PlayerTitleAchievement* TitleParentForListed(std::uint32_t achievementId)
{
    const auto* entry = FindPlayerTitleAchievement(achievementId);
    if (entry != nullptr && entry->predicateParentId != 0)
    {
        return entry;
    }
    for (const auto& reward : kUnlinkedTitleRewards)
    {
        if (reward.achievementId == achievementId)
        {
            return &reward;
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr bool IsTitleParentOffset(std::uint32_t completionOrdinal)
{
    for (const auto& entry : kPlayerTitleAchievements)
    {
        if (entry.completionOrdinal == completionOrdinal)
        {
            return entry.predicateParentId == 0;
        }
    }
    return false;
}

// The client admits titles from parent rows only, so a collected listed completion also
// sets its parent's bit in the completed list. No parent achievement is awarded.
inline void AppendTitleParentOffsets(std::vector<std::uint32_t>& completedOffsets)
{
    const std::size_t saved = completedOffsets.size();
    for (std::size_t index = 0; index < saved; ++index)
    {
        const auto offset = completedOffsets[index];
        const auto append = [&](const auto& rows)
        {
            for (const auto& row : rows)
            {
                if (row.completionOrdinal == offset && row.predicateParentId != 0)
                {
                    completedOffsets.push_back(row.predicateParentOrdinal);
                }
            }
        };
        append(kPlayerTitleAchievements);
        append(kUnlinkedTitleRewards);
    }
}

// Input IDs must represent collected completions. A listed row offers its parent's title.
[[nodiscard]] inline std::vector<PlayerTitle> AvailablePlayerTitles(std::span<const std::uint32_t> completedAchievementIds)
{
    std::vector<PlayerTitle> titles;
    for (const auto achievementId : completedAchievementIds)
    {
        if (FindPlayerTitleAchievement(achievementId) != nullptr)
        {
            titles.push_back(PlayerTitleForAchievement(achievementId));
        }
        for (const auto& reward : kUnlinkedTitleRewards)
        {
            if (reward.achievementId == achievementId)
            {
                titles.push_back(PlayerTitleForAchievement(reward.predicateParentId));
            }
        }
    }
    std::sort(titles.begin(), titles.end());
    titles.erase(std::unique(titles.begin(), titles.end()), titles.end());
    return titles;
}

} // namespace bahamut::map
