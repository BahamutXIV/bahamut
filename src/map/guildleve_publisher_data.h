#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace bahamut::map
{

// Published city/issuer identity: sql/actor_class.sql and actor_spawn_locations.sql.
// issuingLocation holds the promoted place IDs.
struct LocalGuildlevePublisher
{
    std::uint32_t actorClassId;
    std::uint32_t zoneId;
    std::uint32_t issuingLocation;
};

inline constexpr std::array<LocalGuildlevePublisher, 3> kLocalGuildlevePublishers = { { { 1000455, 133, 1051 },
                                                                                        { 1000456, 155, 2001 },
                                                                                        { 1001372, 175, 3051 } } };

inline const LocalGuildlevePublisher* FindLocalGuildlevePublisher(std::uint32_t actorClassId)
{
    const auto found = std::find_if(kLocalGuildlevePublishers.begin(), kLocalGuildlevePublishers.end(), [=](const auto& publisher)
                                    {
                                        return publisher.actorClassId == actorClassId;
                                    });
    return found == kLocalGuildlevePublishers.end() ? nullptr : &*found;
}

// The counter entry that offers a pack. Tutorial packs skip the pack choice and show their cards directly.
enum class GuildlevePublisherMenu : std::uint8_t
{
    Battlecraft,
    Miner,
    Botanist,
    Fisher,
    Tutorial,
    FactionBrokenBlade,
    FactionAzeyma,
    FactionHornAndHand
};

// Publisher pack composition and menu routing, not retail selector weights.
struct GuildlevePublisherPack
{
    std::uint32_t                publisherId;
    std::uint16_t                packId;
    std::uint16_t                rank;
    std::uint8_t                 count;
    std::array<std::uint16_t, 9> guildleveIds;
    GuildlevePublisherMenu       menu = GuildlevePublisherMenu::Battlecraft;
};

inline constexpr std::array<GuildlevePublisherPack, 96> kGuildlevePublisherPacks = { {
    GuildlevePublisherPack{ 1500001, 1, 1, 8, { 10821, 10822, 10823, 10824, 10825, 10826, 10827, 10828, 0 } },
    GuildlevePublisherPack{ 1500001, 2, 10, 8, { 10881, 10882, 10883, 10884, 10885, 10886, 10887, 10888, 0 } },
    GuildlevePublisherPack{ 1500001, 3, 20, 8, { 10861, 10862, 10863, 10864, 10865, 10866, 10867, 10868, 0 } },
    GuildlevePublisherPack{ 1500001, 4, 30, 8, { 10841, 10842, 10843, 10844, 10845, 10846, 10847, 10848, 0 } },
    GuildlevePublisherPack{ 1500001, 5, 30, 8, { 11421, 11422, 11423, 11424, 11425, 11426, 11427, 11428, 0 } },
    GuildlevePublisherPack{ 1500001, 6, 40, 9, { 10901, 10902, 10903, 10904, 10905, 10906, 10907, 10908, 10909 } },
    GuildlevePublisherPack{ 1500001, 7, 40, 9, { 10921, 10922, 10923, 10924, 10925, 10926, 10927, 10928, 10929 } },
    GuildlevePublisherPack{ 1000457, 201, 1, 8, { 12421, 12422, 12423, 12424, 12425, 12426, 12427, 12428, 0 } },
    GuildlevePublisherPack{ 1000457, 202, 10, 8, { 12441, 12442, 12443, 12444, 12445, 12446, 12447, 12448, 0 } },
    GuildlevePublisherPack{ 1000457, 203, 20, 8, { 12461, 12462, 12463, 12464, 12465, 12466, 12467, 12468, 0 } },
    GuildlevePublisherPack{ 1000457, 204, 30, 8, { 12481, 12482, 12483, 12484, 12485, 12486, 12487, 12488, 0 } },
    GuildlevePublisherPack{ 1000457, 205, 30, 8, { 13021, 13022, 13023, 13024, 13025, 13026, 13027, 13028, 0 } },
    GuildlevePublisherPack{ 1000457, 206, 40, 9, { 12501, 12502, 12503, 12504, 12505, 12506, 12507, 12508, 12509 } },
    GuildlevePublisherPack{ 1000457, 207, 40, 9, { 12521, 12522, 12523, 12524, 12525, 12526, 12527, 12528, 12529 } },
    GuildlevePublisherPack{ 1001371, 101, 1, 8, { 11621, 11622, 11623, 11624, 11625, 11626, 11627, 11628, 0 } },
    GuildlevePublisherPack{ 1001371, 102, 10, 8, { 11641, 11642, 11644, 11645, 11646, 11647, 11648, 11643, 0 } },
    GuildlevePublisherPack{ 1001371, 103, 20, 8, { 11661, 11662, 11663, 11664, 11665, 11666, 11667, 11668, 0 } },
    GuildlevePublisherPack{ 1001371, 104, 30, 8, { 11681, 11682, 11683, 11684, 11685, 11686, 11687, 11688, 0 } },
    GuildlevePublisherPack{ 1001371, 105, 30, 8, { 12221, 12222, 12223, 12224, 12225, 12226, 12227, 12228, 0 } },
    GuildlevePublisherPack{ 1001371, 106, 40, 9, { 11721, 11722, 11723, 11724, 11725, 11726, 11727, 11728, 11729 } },
    GuildlevePublisherPack{ 1001371, 107, 40, 9, { 11701, 11702, 11703, 11704, 11705, 11706, 11707, 11708, 11709 } },
    GuildlevePublisherPack{ 1500001, 8, 1, 1, { 10801, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Tutorial },
    GuildlevePublisherPack{ 1500001, 31, 1, 3, { 3200, 3201, 3203, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1500001, 32, 10, 2, { 3216, 3219, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1500001, 33, 20, 2, { 3232, 3235, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1500001, 41, 1, 3, { 3400, 3401, 3403, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1500001, 42, 10, 2, { 3416, 3419, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1500001, 43, 20, 2, { 3432, 3435, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1500001, 51, 1, 3, { 3600, 3601, 3603, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1500001, 52, 10, 2, { 3616, 3619, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1500001, 53, 20, 2, { 3632, 3635, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1500001, 34, 30, 2, { 3248, 3251, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1500001, 35, 40, 2, { 3264, 3266, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1500001, 44, 30, 2, { 3448, 3451, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1500001, 45, 40, 2, { 3464, 3466, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1500001, 54, 30, 2, { 3648, 3651, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1500001, 55, 40, 2, { 3664, 3666, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1001371, 108, 1, 1, { 11601, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Tutorial },
    GuildlevePublisherPack{ 1001371, 131, 1, 3, { 4000, 4001, 4003, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1001371, 132, 10, 2, { 4016, 4019, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1001371, 133, 20, 2, { 4032, 4035, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1001371, 141, 1, 3, { 4200, 4201, 4203, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1001371, 142, 10, 2, { 4216, 4219, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1001371, 143, 20, 2, { 4232, 4235, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1001371, 151, 1, 3, { 4400, 4401, 4403, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1001371, 152, 10, 2, { 4416, 4419, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1001371, 153, 20, 2, { 4464, 4467, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1001371, 134, 30, 2, { 4048, 4051, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1001371, 135, 40, 2, { 4064, 4066, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1001371, 144, 30, 2, { 4248, 4251, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1001371, 145, 40, 2, { 4264, 4266, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1001371, 154, 30, 2, { 4448, 4451, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1001371, 155, 40, 2, { 4432, 4435, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1000457, 208, 1, 1, { 12401, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Tutorial },
    GuildlevePublisherPack{ 1000457, 231, 1, 3, { 4800, 4801, 4803, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1000457, 232, 10, 2, { 4816, 4819, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1000457, 233, 20, 2, { 4832, 4835, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1000457, 241, 1, 3, { 5000, 5001, 5003, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1000457, 242, 10, 2, { 5016, 5019, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1000457, 243, 20, 2, { 5032, 5035, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1000457, 251, 1, 3, { 5200, 5201, 5203, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1000457, 252, 10, 2, { 5216, 5219, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1000457, 253, 20, 2, { 5264, 5266, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1000457, 234, 30, 2, { 4848, 4851, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1000457, 235, 40, 2, { 4864, 4866, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Miner },
    GuildlevePublisherPack{ 1000457, 244, 30, 2, { 5048, 5051, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1000457, 245, 40, 2, { 5064, 5066, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Botanist },
    GuildlevePublisherPack{ 1000457, 254, 30, 2, { 5248, 5251, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1000457, 255, 40, 2, { 5232, 5234, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::Fisher },
    GuildlevePublisherPack{ 1500001, 61, 20, 3, { 1001, 1002, 1003, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1500001, 62, 30, 3, { 1004, 1005, 1006, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1500001, 63, 40, 4, { 1007, 1008, 1009, 1010, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1500001, 64, 50, 9, { 1017, 1012, 1013, 1014, 1015, 1016, 1020, 1011, 1018 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1500001, 65, 50, 1, { 1019, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1500001, 71, 20, 3, { 1101, 1102, 1103, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1500001, 72, 30, 3, { 1104, 1105, 1106, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1500001, 73, 40, 4, { 1107, 1108, 1109, 1110, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1500001, 74, 50, 9, { 1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1119 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1001371, 161, 20, 3, { 1001, 1002, 1003, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1001371, 162, 30, 3, { 1004, 1005, 1006, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1001371, 163, 40, 4, { 1007, 1008, 1009, 1010, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1001371, 164, 50, 9, { 1017, 1012, 1013, 1014, 1015, 1016, 1020, 1011, 1018 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1001371, 165, 50, 1, { 1019, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1001371, 171, 20, 3, { 1101, 1102, 1103, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1001371, 172, 30, 3, { 1104, 1105, 1106, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1001371, 173, 40, 4, { 1107, 1108, 1109, 1110, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1001371, 174, 50, 9, { 1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1119 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1000457, 261, 20, 3, { 1001, 1002, 1003, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1000457, 262, 30, 3, { 1004, 1005, 1006, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1000457, 263, 40, 4, { 1007, 1008, 1009, 1010, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1000457, 264, 50, 9, { 1017, 1012, 1013, 1014, 1015, 1016, 1020, 1011, 1018 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1000457, 265, 50, 1, { 1019, 0, 0, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionBrokenBlade },
    GuildlevePublisherPack{ 1000457, 271, 20, 3, { 1101, 1102, 1103, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1000457, 272, 30, 3, { 1104, 1105, 1106, 0, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1000457, 273, 40, 4, { 1107, 1108, 1109, 1110, 0, 0, 0, 0, 0 }, GuildlevePublisherMenu::FactionAzeyma },
    GuildlevePublisherPack{ 1000457, 274, 50, 9, { 1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1119 }, GuildlevePublisherMenu::FactionAzeyma },
} };

// Offer faction and item display. The gil shown is the leve's quote.
struct GuildlevePublisherReward
{
    std::uint16_t guildleveId;
    std::uint8_t  faction;
    std::uint32_t item1;
    std::uint32_t quantity1;
    std::uint32_t item2;
    std::uint32_t quantity2;
};

inline constexpr std::array<GuildlevePublisherReward, 315> kGuildlevePublisherRewards = { {
    GuildlevePublisherReward{ 10821, 1, 3020001, 5, 0, 0 },
    GuildlevePublisherReward{ 10822, 1, 8070301, 1, 8030201, 1 },
    GuildlevePublisherReward{ 10823, 2, 3020001, 5, 0, 0 },
    GuildlevePublisherReward{ 10824, 3, 8090401, 1, 0, 0 },
    GuildlevePublisherReward{ 10825, 1, 8090401, 1, 0, 0 },
    GuildlevePublisherReward{ 10826, 1, 8031102, 1, 0, 0 },
    GuildlevePublisherReward{ 10827, 1, 8030001, 1, 0, 0 },
    GuildlevePublisherReward{ 10828, 1, 8030001, 1, 0, 0 },
    GuildlevePublisherReward{ 10841, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10842, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10843, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10844, 1, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 10845, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10846, 1, 8030501, 1, 0, 0 },
    GuildlevePublisherReward{ 10847, 1, 8050110, 1, 0, 0 },
    GuildlevePublisherReward{ 10848, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10861, 1, 3910101, 1, 3010610, 1 },
    GuildlevePublisherReward{ 10862, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10863, 2, 8011404, 1, 8011603, 1 },
    GuildlevePublisherReward{ 10864, 3, 8011404, 1, 0, 0 },
    GuildlevePublisherReward{ 10865, 1, 3010403, 1, 3010301, 1 },
    GuildlevePublisherReward{ 10866, 1, 3010113, 2, 0, 0 },
    GuildlevePublisherReward{ 10867, 2, 3010501, 2, 0, 0 },
    GuildlevePublisherReward{ 10868, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10881, 1, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 10882, 1, 8050005, 1, 0, 0 },
    GuildlevePublisherReward{ 10883, 2, 8080205, 1, 0, 0 },
    GuildlevePublisherReward{ 10884, 3, 8070803, 1, 0, 0 },
    GuildlevePublisherReward{ 10885, 1, 1000011, 10, 0, 0 },
    GuildlevePublisherReward{ 10886, 1, 1000009, 10, 0, 0 },
    GuildlevePublisherReward{ 10887, 1, 10004222, 1, 0, 0 },
    GuildlevePublisherReward{ 10888, 1, 8010505, 1, 8050005, 1 },
    GuildlevePublisherReward{ 10901, 1, 8070609, 1, 0, 0 },
    GuildlevePublisherReward{ 10902, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10903, 2, 3910104, 10, 0, 0 },
    GuildlevePublisherReward{ 10904, 2, 8081210, 1, 0, 0 },
    GuildlevePublisherReward{ 10905, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10906, 1, 3010407, 1, 0, 0 },
    GuildlevePublisherReward{ 10907, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10908, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10909, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10921, 1, 3010407, 1, 0, 0 },
    GuildlevePublisherReward{ 10922, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10923, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10924, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10925, 1, 3010110, 1, 0, 0 },
    GuildlevePublisherReward{ 10926, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10927, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10928, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 10929, 0, 10013005, 1, 0, 0 },
    GuildlevePublisherReward{ 11421, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11422, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11423, 2, 1000016, 1, 0, 0 },
    GuildlevePublisherReward{ 11424, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11425, 1, 8030501, 1, 0, 0 },
    GuildlevePublisherReward{ 11426, 1, 8030310, 1, 0, 0 },
    GuildlevePublisherReward{ 11427, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11428, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11621, 1, 8050301, 1, 8030401, 1 },
    GuildlevePublisherReward{ 11622, 1, 8030001, 1, 8030501, 1 },
    GuildlevePublisherReward{ 11623, 2, 4100601, 1, 10004102, 1 },
    GuildlevePublisherReward{ 11624, 3, 3020101, 1, 10004101, 1 },
    GuildlevePublisherReward{ 11625, 1, 1000005, 5, 0, 0 },
    GuildlevePublisherReward{ 11626, 1, 3020001, 5, 0, 0 },
    GuildlevePublisherReward{ 11627, 1, 3020406, 5, 10004102, 1 },
    GuildlevePublisherReward{ 11628, 1, 10004104, 1, 0, 0 },
    GuildlevePublisherReward{ 11641, 1, 1000010, 1, 0, 0 },
    GuildlevePublisherReward{ 11642, 1, 10007003, 1, 0, 0 },
    GuildlevePublisherReward{ 11643, 3, 3020101, 1, 0, 0 },
    GuildlevePublisherReward{ 11644, 1, 8050206, 1, 0, 0 },
    GuildlevePublisherReward{ 11645, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11646, 1, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 11647, 2, 5020102, 1, 3020101, 1 },
    GuildlevePublisherReward{ 11648, 3, 8032002, 1, 3020401, 2 },
    GuildlevePublisherReward{ 11661, 1, 8032206, 1, 0, 0 },
    GuildlevePublisherReward{ 11662, 1, 3020002, 2, 0, 0 },
    GuildlevePublisherReward{ 11663, 3, 3020401, 1, 0, 0 },
    GuildlevePublisherReward{ 11664, 1, 8030405, 1, 8070406, 1 },
    GuildlevePublisherReward{ 11665, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11666, 3, 3020401, 2, 8032206, 1 },
    GuildlevePublisherReward{ 11667, 2, 3020401, 2, 0, 0 },
    GuildlevePublisherReward{ 11668, 2, 3020002, 2, 0, 0 },
    GuildlevePublisherReward{ 11681, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11682, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11683, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11684, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11685, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11686, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11687, 2, 3020006, 1, 3020102, 1 },
    GuildlevePublisherReward{ 11688, 2, 8010547, 1, 3020102, 1 },
    GuildlevePublisherReward{ 11701, 1, 3020101, 1, 0, 0 },
    GuildlevePublisherReward{ 11702, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11703, 1, 10001117, 1, 0, 0 },
    GuildlevePublisherReward{ 11704, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11705, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11706, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11707, 3, 10001229, 1, 0, 0 },
    GuildlevePublisherReward{ 11708, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11709, 0, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11721, 1, 8050122, 1, 0, 0 },
    GuildlevePublisherReward{ 11722, 1, 8012308, 1, 0, 0 },
    GuildlevePublisherReward{ 11723, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11724, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11725, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 11726, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11727, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11728, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 11729, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12221, 2, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12222, 3, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12223, 3, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12224, 2, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12225, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12226, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12227, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12228, 2, 3020102, 1, 0, 0 },
    GuildlevePublisherReward{ 12421, 1, 8070301, 1, 8030201, 1 },
    GuildlevePublisherReward{ 12422, 1, 5030001, 1, 0, 0 },
    GuildlevePublisherReward{ 12423, 2, 8070301, 1, 8030201, 1 },
    GuildlevePublisherReward{ 12424, 2, 8011002, 1, 0, 0 },
    GuildlevePublisherReward{ 12425, 3, 3020101, 1, 0, 0 },
    GuildlevePublisherReward{ 12426, 1, 8080801, 1, 1000004, 5 },
    GuildlevePublisherReward{ 12427, 1, 1000012, 10, 0, 0 },
    GuildlevePublisherReward{ 12428, 1, 8030201, 1, 0, 0 },
    GuildlevePublisherReward{ 12441, 1, 10004226, 1, 0, 0 },
    GuildlevePublisherReward{ 12442, 1, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 12443, 2, 1000003, 10, 0, 0 },
    GuildlevePublisherReward{ 12444, 3, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 12445, 3, 1000012, 10, 0, 0 },
    GuildlevePublisherReward{ 12446, 3, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 12447, 3, 3020001, 5, 0, 0 },
    GuildlevePublisherReward{ 12448, 3, 8070305, 1, 0, 0 },
    GuildlevePublisherReward{ 12461, 1, 8030033, 1, 8080348, 1 },
    GuildlevePublisherReward{ 12462, 1, 8071202, 1, 1000010, 5 },
    GuildlevePublisherReward{ 12463, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12464, 2, 1000009, 10, 0, 0 },
    GuildlevePublisherReward{ 12465, 3, 8030033, 1, 8080348, 1 },
    GuildlevePublisherReward{ 12466, 3, 8071202, 1, 8080205, 1 },
    GuildlevePublisherReward{ 12467, 3, 8030920, 1, 0, 0 },
    GuildlevePublisherReward{ 12468, 0, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12481, 1, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12482, 1, 1000009, 10, 1000013, 10 },
    GuildlevePublisherReward{ 12483, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12484, 3, 1000012, 10, 0, 0 },
    GuildlevePublisherReward{ 12485, 3, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12486, 2, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 12487, 3, 10013004, 1, 0, 0 },
    GuildlevePublisherReward{ 12488, 2, 1000016, 1, 0, 0 },
    GuildlevePublisherReward{ 12501, 1, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12502, 1, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12503, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12504, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12505, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12506, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12507, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12508, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12509, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12521, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12522, 2, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12523, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12524, 3, 4100201, 1, 0, 0 },
    GuildlevePublisherReward{ 12525, 0, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12526, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12527, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12528, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 12529, 3, 8011902, 1, 0, 0 },
    GuildlevePublisherReward{ 13021, 1, 8071204, 1, 0, 0 },
    GuildlevePublisherReward{ 13022, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 13023, 2, 1000009, 10, 1000013, 10 },
    GuildlevePublisherReward{ 13024, 3, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 13025, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 13026, 1, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 13027, 3, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 13028, 2, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 10801, 1, 10007001, 1, 0, 0 },
    GuildlevePublisherReward{ 3200, 1, 1000013, 10, 0, 0 },
    GuildlevePublisherReward{ 3201, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3203, 2, 8030501, 1, 0, 0 },
    GuildlevePublisherReward{ 3216, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3219, 2, 8050005, 1, 0, 0 },
    GuildlevePublisherReward{ 3232, 1, 1000019, 1, 0, 0 },
    GuildlevePublisherReward{ 3235, 2, 1000015, 1, 0, 0 },
    GuildlevePublisherReward{ 3400, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3401, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3403, 3, 6050003, 1, 0, 0 },
    GuildlevePublisherReward{ 3416, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3419, 3, 8032217, 1, 0, 0 },
    GuildlevePublisherReward{ 3432, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3435, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3600, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3601, 2, 8070301, 1, 0, 0 },
    GuildlevePublisherReward{ 3603, 3, 8050301, 1, 0, 0 },
    GuildlevePublisherReward{ 3616, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3619, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3632, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3635, 3, 8012006, 1, 0, 0 },
    GuildlevePublisherReward{ 3248, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3251, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3264, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3266, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3448, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3451, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3464, 2, 3010019, 1, 0, 0 },
    GuildlevePublisherReward{ 3466, 3, 3010507, 1, 3010019, 1 },
    GuildlevePublisherReward{ 3648, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3651, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 3664, 2, 3940009, 1, 3010019, 1 },
    GuildlevePublisherReward{ 3666, 3, 3010507, 1, 0, 0 },
    GuildlevePublisherReward{ 11601, 1, 8030202, 1, 0, 0 },
    GuildlevePublisherReward{ 4000, 0, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4001, 1, 7010001, 1, 8080801, 1 },
    GuildlevePublisherReward{ 4003, 2, 8080801, 1, 0, 0 },
    GuildlevePublisherReward{ 4016, 1, 8080606, 1, 8032002, 1 },
    GuildlevePublisherReward{ 4019, 2, 1000005, 6, 0, 0 },
    GuildlevePublisherReward{ 4032, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4035, 2, 8051206, 1, 0, 0 },
    GuildlevePublisherReward{ 4200, 0, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4201, 3, 8070301, 1, 8070001, 1 },
    GuildlevePublisherReward{ 4203, 1, 8070001, 1, 0, 0 },
    GuildlevePublisherReward{ 4216, 3, 8090001, 1, 0, 0 },
    GuildlevePublisherReward{ 4219, 1, 8032217, 1, 7020005, 1 },
    GuildlevePublisherReward{ 4232, 3, 8090302, 1, 0, 0 },
    GuildlevePublisherReward{ 4235, 1, 10004102, 1, 0, 0 },
    GuildlevePublisherReward{ 4400, 0, 7030001, 1, 0, 0 },
    GuildlevePublisherReward{ 4401, 2, 8050002, 1, 8051001, 1 },
    GuildlevePublisherReward{ 4403, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4416, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4419, 3, 8050502, 1, 0, 0 },
    GuildlevePublisherReward{ 4464, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4467, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4048, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4051, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4064, 1, 8010620, 1, 0, 0 },
    GuildlevePublisherReward{ 4066, 2, 8010620, 1, 0, 0 },
    GuildlevePublisherReward{ 4248, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4251, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4264, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4266, 1, 8030520, 1, 0, 0 },
    GuildlevePublisherReward{ 4432, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4435, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4448, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4451, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 12401, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4800, 0, 3020006, 1, 0, 0 },
    GuildlevePublisherReward{ 4801, 1, 8031201, 1, 0, 0 },
    GuildlevePublisherReward{ 4803, 2, 10004222, 1, 0, 0 },
    GuildlevePublisherReward{ 4816, 1, 1000005, 10, 0, 0 },
    GuildlevePublisherReward{ 4819, 2, 8091104, 1, 0, 0 },
    GuildlevePublisherReward{ 4832, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4835, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5000, 0, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5001, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5003, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5016, 3, 8050404, 1, 0, 0 },
    GuildlevePublisherReward{ 5019, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5032, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5035, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5200, 0, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5201, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5203, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5216, 2, 8032002, 1, 0, 0 },
    GuildlevePublisherReward{ 5219, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5264, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5266, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4848, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4851, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4864, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 4866, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5048, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5051, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5064, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5066, 1, 8031022, 1, 0, 0 },
    GuildlevePublisherReward{ 5232, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5234, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5248, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 5251, 3, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1001, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1002, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1003, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1004, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1005, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1006, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1007, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1008, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1009, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1010, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1011, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1012, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1013, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1014, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1015, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1016, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1017, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1018, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1019, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1020, 1, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1101, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1102, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1103, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1104, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1105, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1106, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1107, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1108, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1109, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1110, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1111, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1112, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1113, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1114, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1115, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1116, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1117, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1118, 2, 0, 0, 0, 0 },
    GuildlevePublisherReward{ 1119, 2, 0, 0, 0, 0 },
} };

inline const GuildlevePublisherPack* FindGuildlevePublisherPack(std::uint32_t publisherId, std::uint16_t packId)
{
    const auto found = std::find_if(kGuildlevePublisherPacks.begin(), kGuildlevePublisherPacks.end(), [=](const auto& pack)
                                    {
                                        return pack.publisherId == publisherId && pack.packId == packId;
                                    });
    return found == kGuildlevePublisherPacks.end() ? nullptr : &*found;
}

inline const GuildlevePublisherReward* FindGuildlevePublisherReward(std::uint16_t guildleveId)
{
    const auto found = std::find_if(kGuildlevePublisherRewards.begin(), kGuildlevePublisherRewards.end(), [=](const auto& reward)
                                    {
                                        return reward.guildleveId == guildleveId;
                                    });
    return found == kGuildlevePublisherRewards.end() ? nullptr : &*found;
}

// Authority/objective fallback follows the pinned offer presentation owner.
inline std::uint8_t GuildlevePublisherFaction(std::uint32_t authority, std::uint32_t objective)
{
    if (objective >= 13001 && objective <= 13003)
    {
        return static_cast<std::uint8_t>(objective - 13000);
    }
    constexpr std::array brokenBlade = { 40001U, 40005U, 40009U, 40013U, 40019U, 40022U, 40026U, 40029U, 40032U, 40035U, 40039U, 40045U, 40048U, 40051U, 40055U, 40065U };
    constexpr std::array shields     = { 40003U, 40007U, 40011U, 40014U, 40020U, 40023U, 40027U, 40030U, 40033U, 40036U, 40040U, 40042U, 40046U, 40049U, 40052U, 40056U, 40058U, 40066U };
    constexpr std::array horn        = { 40004U, 40015U, 40021U, 40024U, 40028U, 40031U, 40034U, 40037U, 40041U, 40043U, 40044U, 40047U, 40050U, 40053U, 40057U, 40060U, 40062U, 40064U, 40067U };
    if (std::find(brokenBlade.begin(), brokenBlade.end(), authority) != brokenBlade.end())
    {
        return 1;
    }
    if (std::find(shields.begin(), shields.end(), authority) != shields.end())
    {
        return 2;
    }
    if (std::find(horn.begin(), horn.end(), authority) != horn.end())
    {
        return 3;
    }
    if (objective == 10011 || objective == 10012 || objective == 10061)
    {
        return 1;
    }
    if (objective == 10021 || objective == 10081)
    {
        return 2;
    }
    return objective == 10031 ? 3 : 0;
}

} // namespace bahamut::map
