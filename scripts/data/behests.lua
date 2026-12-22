-----------------------------------
-- Behest Definitions
-- Reward and scaling rules, and each battlewarden camp's encounter tables.
-----------------------------------

bahamut = bahamut or {}
bahamut.behests = bahamut.behests or {}

-- Server balance for payouts and party scaling. Enemy levels follow the announced rule: the suggested
-- level, raised to the party's mean, with the final group one level higher. A party of four adds one
-- level and a full party four. xivl-captures:docs/skirmish-behest-content-evidence.md, Behest
-- announced timing and phase evidence.
bahamut.behests.rules =
{
    fullParty = 8,
    lightParty = 4,
    lightPartyLevels = 1,
    fullPartyLevels = 4,
    -- Enemies stay within nine levels of the suggested level, one more per pair beyond eight.
    levelSpan = 9,
    -- Percent per participant past the first, up to a full party.
    countPercent = 20,
    hpPercent = 5,
    -- Percent per complete pair beyond a full party.
    hpPairPercent = 5,
    expPairPercent = 2,
    -- Percent lost per participant missing from a full party.
    missingPercent = 4,
    -- Percent added per consecutive uncleared cycle.
    unclearedPercent = 5,
    earlySeconds = 600,
    -- Players this far above the suggested level earn half.
    highLevelOffset = 11,
    mobsPerStage = 6,
    gil = { [5] = 256, [10] = 1732, [15] = 3208, [25] = 5492, [35] = 7116, [45] = 9052 },
    -- Normal and within-ten-minutes payouts.
    exp =
    {
        [5] = { 2415, 2705 },
        [10] = { 3450, 3864 },
        [15] = { 4485, 5023 },
        [25] = { 6555, 7342 },
        [35] = { 8625, 9660 },
        [45] = { 10695, 11978 },
    },
    -- Under-level shares as observed early-clear payouts over the observed full payout.
    -- Other gaps lose five percent a level, down to half.
    underLevel =
    {
        [35] = { full = 3361, [28] = 1981, [29] = 2100, [30] = 2280, [31] = 2700, [32] = 2820, [33] = 3001, [34] = 3181 },
        [45] =
        {
            full = 4450,
            [35] = 2800,
            [36] = 2950,
            [37] = 3100,
            [38] = 3250,
            [39] = 3400,
            [40] = 3550,
            [41] = 3700,
            [42] = 3900,
            [43] = 4050,
            [44] = 4250,
        },
    },
}

-- The warp point's reward dialog needs a guildleve for its plate art. Each camp, keyed by
-- battlewarden class, shows one fixed battlecraft leve from sql/guildleve.sql.
bahamut.behests.rewardGuildleves =
{
    [1500013] = 10823,
    [1500018] = 1102,
    [1500014] = 10885,
    [1500015] = 10823,
    [1500016] = 1009,
    [1500021] = 10827,
    [1500017] = 1102,
    [1500034] = 1005,
    [1500043] = 1007,
    [1500039] = 1002,
    [1500035] = 10828,
    [1500036] = 1006,
    [1500040] = 10828,
    [1500042] = 1101,
    [1500038] = 10828,
    [1500023] = 10822,
    [1500031] = 1004,
    [1500024] = 1007,
    [1500028] = 10886,
    [1500025] = 1008,
    [1500029] = 10882,
    [1500027] = 10826,
}

-- per-camp tables keyed by battlewarden class. A run picks one pool, then objectives from
-- it. Cost converts an objective's count range into a challenge budget. Each circle lists
-- the exact spawn points of one stage area. The origin starts the route.
bahamut.behests.sites = {}
-- Bearded Rock
bahamut.behests.sites[1500013] =
{
    origin = { x = -2.814, y = 42.209, z = -99.345 },
    pools =
    {
        {
            min = 2,
            max = 2,
            objectives =
            {
                { classId = 2205702, min = 10, max = 14, cost = 1 }, -- Naked Mole
                { classId = 2203901, min = 3,  max = 5,  cost = 1 }, -- Bark Weevil
                { classId = 2205601, min = 4,  max = 8,  cost = 1 }, -- Chiglet
                { classId = 2206201, min = 2,  max = 4,  cost = 1 }, -- Spriggan
            },
        },
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2205701, min = 4, max = 7, cost = 1 }, -- Rat Mole
                { classId = 2206002, min = 3, max = 5, cost = 2 }, -- Raging Ram
                { classId = 2204001, min = 4, max = 7, cost = 1 }, -- Plague Rat
                { classId = 2203901, min = 3, max = 5, cost = 1 }, -- Bark Weevil
                { classId = 2205601, min = 4, max = 7, cost = 1 }, -- Chiglet
                { classId = 2204101, min = 2, max = 4, cost = 1 }, -- Wingrat
                { classId = 2206201, min = 2, max = 4, cost = 1 }, -- Spriggan
            },
        },
    },
    circles =
    {
        {
            x = -2.814,
            y = 42.209,
            z = -99.345,
            points =
            {
                { -11.708, 44.352, -118.204 },
                { 15.344,  45.419, -118.427 },
                { 11.953,  42.208, -99.693 },
                { -3.649,  43.259, -86.023 },
                { -10.431, 42.211, -104.05 },
                { -28.862, 42.822, -105.133 },
            },
        },
        {
            x = -124.875,
            y = 24.537,
            z = -122.715,
            points =
            {
                { -141.786, 27.095, -117.1 },
                { -153.346, 25.264, -132.506 },
                { -159.246, 25.32,  -126.829 },
                { -132.144, 24.833, -135.809 },
            },
        },
        {
            x = -235.785,
            y = 24.508,
            z = -128.391,
            points =
            {
                { -244.561, 25.603, -122.632 },
                { -254.977, 24.799, -120.58 },
                { -265.132, 24.157, -127.021 },
                { -257.942, 24.603, -135.439 },
                { -248.073, 25.116, -132.932 },
                { -257.675, 24.5,   -128.467 },
            },
        },
    },
}

-- Cedarwood
bahamut.behests.sites[1500018] =
{
    origin = { x = 678.054, y = 60.729, z = 133.164 },
    pools =
    {
        {
            min = 4,
            max = 4,
            objectives =
            {
                { classId = 2202305, min = 8,  max = 15, cost = 2 }, -- Lowland Nannygoat
                { classId = 2204007, min = 4,  max = 7,  cost = 1 }, -- Nutcracker Squirrel
                { classId = 2200302, min = 7,  max = 14, cost = 1 }, -- Fevered Doe
                { classId = 2205101, min = 10, max = 21, cost = 2 }, -- Water Elemental
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2202304, min = 5, max = 10, cost = 2 }, -- Lowland Nannygoat
                { classId = 2202301, min = 3, max = 6,  cost = 2 }, -- Lowland Billygoat
                { classId = 2205507, min = 4, max = 8,  cost = 2 }, -- Bog Yarzon
                { classId = 2201601, min = 3, max = 6,  cost = 2 }, -- Fire Bomb
                { classId = 2204601, min = 2, max = 4,  cost = 2 }, -- Fire Elemental
                { classId = 2202604, min = 2, max = 4,  cost = 2 }, -- Darkwing Devilet
            },
        },
    },
    circles =
    {
        {
            x = 678.054,
            y = 60.729,
            z = 133.164,
            points =
            {
                { 678.054, 60.729, 133.164 },
                { 677.938, 60.788, 133.392 },
                { 688.24,  61.154, 113.194 },
                { 664.252, 57.536, 116.314 },
                { 655.609, 61.967, 133.255 },
                { 677.521, 62.885, 153.123 },
                { 691.159, 62.423, 131.989 },
            },
        },
        {
            x = 687.788,
            y = 47.436,
            z = 31.183,
            points =
            {
                { 687.788, 47.436, 31.183 },
                { 695.137, 45.087, 31.628 },
                { 707.185, 43.383, 32.358 },
                { 696.279, 44.509, 28.288 },
            },
        },
        {
            x = 801.068,
            y = 36.91,
            z = 27.862,
            points =
            {
                { 801.068, 36.91,  27.862 },
                { 805.369, 41.194, 12.115 },
                { 789.102, 40.621, 12.434 },
                { 780.332, 40.977, 21.374 },
                { 789.228, 36.306, 27.472 },
                { 801.978, 36.764, 26.135 },
                { 802.804, 31.249, 36.893 },
            },
        },
    },
}

-- Skull Valley
bahamut.behests.sites[1500014] =
{
    origin = { x = -1006.957, y = 61.608, z = -1137.576 },
    pools =
    {
        {
            min = 4,
            max = 4,
            objectives =
            {
                { classId = 2203903, min = 1, max = 2, cost = 1 }, -- Carrier Ladybug
                { classId = 2200501, min = 1, max = 2, cost = 1 }, -- Curious Galago
                { classId = 2202001, min = 1, max = 2, cost = 1 }, -- Stray Dodo
                { classId = 2205304, min = 1, max = 2, cost = 1 }, -- Syrphid Cloud
            },
        },
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2205602, min = 3, max = 6, cost = 1 }, -- Carrion Chiglet
                { classId = 2204102, min = 2, max = 4, cost = 1 }, -- Wingrat
                { classId = 2204305, min = 1, max = 2, cost = 2 }, -- Brine Bogy
                { classId = 2200101, min = 2, max = 4, cost = 1 }, -- Scalepuk
                { classId = 2202701, min = 2, max = 4, cost = 2 }, -- Ocean Roseling
                { classId = 2202601, min = 1, max = 3, cost = 2 }, -- Firestarter Imp
                { classId = 2201401, min = 2, max = 4, cost = 2 }, -- Nightwolf
                { classId = 2205304, min = 4, max = 8, cost = 1 }, -- Syrphid Cloud
                { classId = 2202001, min = 4, max = 7, cost = 1 }, -- Stray Dodo
                { classId = 2205401, min = 3, max = 6, cost = 1 }, -- Jellyfish
            },
        },
    },
    circles =
    {
        {
            x = -1083.747,
            y = 54.212,
            z = -1073.968,
            points =
            {
                { -1083.747, 54.212, -1073.968 },
                { -1091.463, 52.201, -1058.499 },
                { -1083.039, 52.874, -1045.901 },
                { -1104.439, 56.113, -1075.136 },
                { -1093.896, 52.77,  -1057.278 },
            },
        },
        {
            x = -1085.747,
            y = 54.501,
            z = -955.904,
            points =
            {
                { -1085.747, 54.501, -955.904 },
                { -1082.954, 51.683, -933.474 },
                { -1071.458, 51.823, -944.359 },
                { -1078.912, 54.315, -966.041 },
                { -1098.663, 53.626, -958.887 },
            },
        },
        {
            x = -1046.338,
            y = 40.408,
            z = -868.414,
            points =
            {
                { -1046.338, 40.408, -868.414 },
                { -1027.255, 35.362, -864.025 },
                { -1014.33,  35.094, -863.132 },
                { -1047.917, 40.452, -861.741 },
                { -1050.634, 40.369, -867.7 },
            },
        },
    },
}

-- Bald Knoll
bahamut.behests.sites[1500015] =
{
    origin = { x = -1847.031, y = 43.771, z = -1628.07 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2201301, min = 5, max = 9, cost = 2 }, -- Mottled Eft
                { classId = 2202705, min = 3, max = 6, cost = 2 }, -- Poison Flytrap
                { classId = 2202003, min = 4, max = 8, cost = 1 }, -- Feral Dodo
                { classId = 2206004, min = 3, max = 6, cost = 2 }, -- Raging Ram
                { classId = 2201413, min = 2, max = 5, cost = 2 }, -- Wolf
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2202302, min = 2, max = 5, cost = 2 }, -- Sure-footed Billygoat
                { classId = 2203101, min = 2, max = 4, cost = 2 }, -- Dreamtoad
            },
        },
    },
    circles =
    {
        {
            x = -1847.031,
            y = 43.771,
            z = -1628.07,
            points =
            {
                { -1847.031, 43.771, -1628.07 },
                { -1847.386, 43.919, -1633.874 },
                { -1864.33,  44.378, -1639.604 },
                { -1844.826, 44.593, -1651.677 },
                { -1829.857, 44.078, -1631.063 },
                { -1828.186, 44.31,  -1603.526 },
            },
        },
        {
            x = -1885.4,
            y = 31.443,
            z = -1799.776,
            points =
            {
                { -1885.4,   31.443, -1799.776 },
                { -1886.43,  28.62,  -1784.859 },
                { -1876.283, 35.994, -1812.636 },
                { -1869.865, 39.484, -1805.647 },
            },
        },
        {
            x = -1912.571,
            y = 5.189,
            z = -1752.535,
            points =
            {
                { -1912.571, 5.189,  -1752.535 },
                { -1905.322, 10.431, -1751.317 },
                { -1903.242, 8.203,  -1741.025 },
                { -1912.774, 5.524,  -1739.773 },
                { -1917.477, 3.859,  -1759.664 },
                { -1908.987, 5.27,   -1763.528 },
            },
        },
    },
}

-- Bloodshore
bahamut.behests.sites[1500016] =
{
    gil = 1373,
    origin = { x = 1229.374, y = 45.37, z = -1027.63 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2202002, min = 5, max = 10, cost = 1 }, -- Game Dodo
                { classId = 2203902, min = 2, max = 5,  cost = 1 }, -- Wood Weevil
                { classId = 2205602, min = 2, max = 5,  cost = 1 }, -- Carrion Chiglet
                { classId = 2205304, min = 2, max = 5,  cost = 1 }, -- Syrphid Cloud
                { classId = 2203903, min = 2, max = 5,  cost = 1 }, -- Carrier Ladybug
                { classId = 2200502, min = 3, max = 7,  cost = 1 }, -- Curious Galago
                { classId = 2202603, min = 2, max = 4,  cost = 2 }, -- Firestarter Imp
                { classId = 2206004, min = 2, max = 5,  cost = 2 }, -- Raging Ram
                { classId = 2205803, min = 2, max = 4,  cost = 1 }, -- Evenfall Firefly
            },
        },
    },
    circles =
    {
        {
            x = 1229.374,
            y = 45.37,
            z = -1027.63,
            points =
            {
                { 1229.374, 45.37,  -1027.63 },
                { 1225.399, 45.973, -1022.013 },
                { 1217.641, 46.269, -1011.188 },
                { 1212.366, 46.5,   -1024.587 },
                { 1222.863, 45.597, -1039.494 },
                { 1218.627, 46.504, -1019.519 },
                { 1207.454, 44.286, -1046.334 },
                { 1219.512, 45.578, -1042.656 },
                { 1233.72,  44.654, -1030.438 },
            },
        },
        {
            x = 1294.836,
            y = 45.222,
            z = -1157.974,
            points =
            {
                { 1294.836, 45.222, -1157.974 },
                { 1282.375, 46.535, -1143.646 },
                { 1280.239, 46.5,   -1155.449 },
                { 1298.136, 44.533, -1142.739 },
                { 1306.915, 46.48,  -1169.709 },
            },
        },
        {
            x = 1529.921,
            y = 62.338,
            z = -1224.333,
            points =
            {
                { 1529.921, 62.338, -1224.333 },
                { 1533.929, 62.501, -1211.938 },
                { 1522.403, 60.559, -1236.713 },
                { 1535.908, 61.394, -1235.574 },
                { 1517.408, 61.686, -1216.259 },
                { 1538.546, 62.501, -1219.54 },
            },
        },
    },
}

-- Cassiopeia Hollow
bahamut.behests.sites[1500021] =
{
    origin = { x = 1472.923, y = -70.36, z = -862.104 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200601, min = 4, max = 8, cost = 1 }, -- Vile Gnat
                { classId = 2205306, min = 3, max = 6, cost = 1 }, -- Syrphid Cloud
                { classId = 2205507, min = 4, max = 8, cost = 2 }, -- Bog Yarzon
                { classId = 2204901, min = 2, max = 4, cost = 2 }, -- Earth Elemental
                { classId = 2202305, min = 4, max = 8, cost = 2 }, -- Lowland Nannygoat
                { classId = 2202301, min = 2, max = 5, cost = 2 }, -- Lowland Billygoat
                { classId = 2207603, min = 2, max = 4, cost = 2 }, -- Megalocrab
                { classId = 2205101, min = 2, max = 4, cost = 2 }, -- Water Elemental
                { classId = 2202604, min = 2, max = 4, cost = 2 }, -- Darkwing Devilet
                { classId = 2201601, min = 2, max = 4, cost = 2 }, -- Fire Bomb
            },
        },
    },
    circles =
    {
        {
            x = 1472.923,
            y = -70.36,
            z = -862.104,
            points =
            {
                { 1472.923, -70.36,  -862.104 },
                { 1479.019, -70.657, -868.326 },
                { 1489.968, -70.261, -869.269 },
                { 1490.1,   -69.73,  -880.144 },
                { 1482.728, -70.375, -892.225 },
                { 1469.829, -70.397, -874.883 },
                { 1464.201, -70.296, -860.272 },
            },
        },
        {
            x = 1535.613,
            y = -78.25,
            z = -703.547,
            points =
            {
                { 1535.613, -78.25,  -703.547 },
                { 1519.977, -76.023, -716.303 },
                { 1543.01,  -76.256, -717.424 },
                { 1563.213, -76.13,  -717.011 },
                { 1544.259, -76.238, -692.82 },
            },
        },
        {
            x = 1419.424,
            y = -78.06,
            z = -686.797,
            points =
            {
                { 1419.424, -78.06,  -686.797 },
                { 1437.841, -78.393, -672.762 },
                { 1410.332, -78.495, -669.73 },
                { 1409.3,   -78.434, -683.29 },
                { 1398.799, -78.236, -700.158 },
                { 1438.012, -78.471, -691.536 },
            },
        },
    },
}

-- Iron Lake
bahamut.behests.sites[1500017] =
{
    origin = { x = -284.793, y = 77.866, z = -2277.5 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2201701, min = 3, max = 8,  cost = 3 }, -- Fachan
                { classId = 2202302, min = 2, max = 4,  cost = 2 }, -- Sure-footed Billygoat
                { classId = 2201602, min = 2, max = 4,  cost = 2 }, -- Brimstone Bomb
                { classId = 2200702, min = 1, max = 2,  cost = 2 }, -- Rockbite Peiste
                { classId = 2200602, min = 4, max = 10, cost = 1 }, -- Bile Gnat
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2205404, min = 2, max = 5, cost = 1 }, -- Drifting Anemone
                { classId = 2205402, min = 4, max = 8, cost = 1 }, -- Drifting Aurelia
                { classId = 2200602, min = 4, max = 8, cost = 1 }, -- Bile Gnat
                { classId = 2201301, min = 2, max = 5, cost = 2 }, -- Mottled Eft
                { classId = 2201413, min = 2, max = 5, cost = 2 }, -- Wolf
                { classId = 2202302, min = 2, max = 5, cost = 2 }, -- Sure-footed Billygoat
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2205705, min = 2, max = 4, cost = 1 }, -- O'Ghomoro Hedgemole
            },
        },
    },
    circles =
    {
        {
            x = -163.436,
            y = 73.624,
            z = -2345.481,
            points =
            {
                { -163.436, 73.624, -2345.481 },
                { -156.964, 76.248, -2366.384 },
                { -151.418, 74.787, -2350.22 },
                { -159.981, 74.211, -2349.1 },
                { -170.229, 75.134, -2351.943 },
                { -180.62,  77.281, -2345.177 },
                { -175.123, 71.023, -2331.405 },
                { -152.382, 70.568, -2331.95 },
            },
        },
        {
            x = -94.006,
            y = 60.125,
            z = -2243.522,
            points =
            {
                { -94.006,  60.125, -2243.522 },
                { -93.571,  60.192, -2243.442 },
                { -77.48,   62.29,  -2240.596 },
                { -74.926,  60.787, -2254.987 },
                { -104.449, 62.317, -2257.079 },
                { -125.999, 61.375, -2253.469 },
                { -114.04,  62.802, -2234.833 },
                { -94.063,  64.439, -2225.596 },
            },
        },
        {
            x = 159.19,
            y = 57.539,
            z = -2278.235,
            points =
            {
                { 159.19,  57.539, -2278.235 },
                { 158.574, 51.452, -2302.924 },
                { 152.973, 55.458, -2286.237 },
                { 155.439, 57.732, -2276.059 },
                { 162.518, 59.135, -2270.017 },
                { 159.661, 55.925, -2284.835 },
                { 158.1,   64.757, -2252.894 },
            },
        },
    },
}

-- Bentbranch
bahamut.behests.sites[1500034] =
{
    origin = { x = 399.861, y = 4.173, z = -473.077 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2205301, min = 2, max = 4, cost = 1 }, -- Bee Cloud
                { classId = 2205902, min = 2, max = 4, cost = 1 }, -- Fumbling Funguar
                { classId = 2205901, min = 2, max = 4, cost = 1 }, -- Stumbling Funguar
                { classId = 2206201, min = 3, max = 6, cost = 1 }, -- Spriggan
            },
        },
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2204008, min = 3, max = 6, cost = 1 }, -- Nutbiter Marmot
                { classId = 2205901, min = 3, max = 6, cost = 1 }, -- Stumbling Funguar
                { classId = 2205601, min = 4, max = 7, cost = 1 }, -- Chiglet
                { classId = 2205801, min = 2, max = 5, cost = 1 }, -- Evenfall Firefly
                { classId = 2206201, min = 2, max = 4, cost = 1 }, -- Spriggan
                { classId = 2205702, min = 2, max = 5, cost = 1 }, -- Naked Mole
                { classId = 2205301, min = 2, max = 4, cost = 1 }, -- Bee Cloud
            },
        },
    },
    circles =
    {
        {
            x = 399.861,
            y = 4.173,
            z = -473.077,
            points =
            {
                { 399.861, 4.173, -473.077 },
                { 399.409, 4.463, -476.962 },
                { 400.925, 2.419, -463.91 },
                { 403.183, 4.011, -472.109 },
                { 399.07,  4.829, -486.686 },
            },
        },
        {
            x = 423.157,
            y = 4.215,
            z = -408.27,
            points =
            {
                { 423.157, 4.215, -408.27 },
                { 430.558, 4.629, -399.382 },
                { 440.418, 6.769, -396.003 },
                { 419.648, 4.966, -393.6 },
            },
        },
        {
            x = 379.341,
            y = -0.357,
            z = -326.862,
            points =
            {
                { 379.341, -0.357, -326.862 },
                { 383.476, 0.443,  -310.112 },
                { 394.599, -0.768, -319.01 },
                { 377.701, 0.385,  -330.685 },
                { 366.496, -0.8,   -322.084 },
            },
        },
    },
}

-- Tam-Tara Deepcroft
bahamut.behests.sites[1500043] =
{
    origin = { x = 305.668, y = -36.011, z = -209.488 },
    pools =
    {
        {
            min = 1,
            max = 1,
            objectives =
            {
                { classId = 2106214, min = 4, max = 8, cost = 1, minLevel = 10, maxLevel = 10 }, -- Sabletooth Spriggan
            },
        },
    },
    circles =
    {
        {
            x = 305.668,
            y = -36.011,
            z = -209.488,
            points =
            {
                { 305.668, -36.011, -209.488 },
                { 309.106, -35.998, -214.29 },
                { 303.573, -36.015, -213.103 },
                { 307.139, -35.991, -207.555 },
                { 317.136, -36.055, -208.276 },
            },
        },
        {
            x = 208.923,
            y = -32.022,
            z = -219.16,
            points =
            {
                { 208.923, -32.022, -219.16 },
                { 196.154, -31.952, -235.396 },
                { 208.011, -31.978, -226.208 },
                { 202.818, -31.412, -211.681 },
                { 210.974, -31.549, -203.867 },
                { 210.091, -31.933, -218.438 },
            },
        },
        {
            x = 133.82,
            y = -35.163,
            z = -176.495,
            points =
            {
                { 133.82,  -35.163, -176.495 },
                { 143.993, -35.021, -179.373 },
                { 141.457, -34.993, -174.661 },
                { 131.792, -35.52,  -176.895 },
                { 117.005, -35.082, -170.073 },
            },
        },
    },
}

-- Humblehearth
bahamut.behests.sites[1500039] =
{
    origin = { x = -138.381, y = 6.264, z = -580.389 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2204013, min = 3, max = 6, cost = 1 }, -- Dire Dormouse
                { classId = 2204007, min = 3, max = 6, cost = 1 }, -- Nutcracker Squirrel
                { classId = 2204502, min = 3, max = 6, cost = 2 }, -- Greedy Angler
                { classId = 2204501, min = 2, max = 4, cost = 2 }, -- Inland Angler
                { classId = 2204202, min = 2, max = 4, cost = 2 }, -- Giant Slug
                { classId = 2200302, min = 4, max = 8, cost = 1 }, -- Fevered Doe
                { classId = 2202604, min = 2, max = 4, cost = 2 }, -- Darkwing Devilet
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2207604, min = 2, max = 4, cost = 2 }, -- Delta Crab
                { classId = 2205101, min = 2, max = 4, cost = 2 }, -- Water Elemental
            },
        },
    },
    circles =
    {
        {
            x = -138.381,
            y = 6.264,
            z = -580.389,
            points =
            {
                { -138.381, 6.264, -580.389 },
                { -147.481, 4.793, -574.213 },
                { -125.066, 4.83,  -598.318 },
                { -130.823, 7.246, -569.415 },
            },
        },
        {
            x = -241.058,
            y = 3.495,
            z = -636.83,
            points =
            {
                { -241.058, 3.495, -636.83 },
                { -243.019, 3.722, -627.362 },
                { -259.011, 2.79,  -643.022 },
                { -282.351, 4.097, -642.481 },
                { -231.624, 3.745, -639.867 },
            },
        },
        {
            x = -420.062,
            y = 4.034,
            z = -602.97,
            points =
            {
                { -420.062, 4.034, -602.97 },
                { -427.238, 4.768, -583.539 },
                { -425.64,  4.472, -614.969 },
                { -403.431, 5.934, -590.796 },
                { -396.598, 4.802, -611.396 },
            },
        },
    },
}

-- Nine Ivies
bahamut.behests.sites[1500035] =
{
    origin = { x = 1777.428, y = 19.714, z = -898.673 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2201501, min = 3, max = 6, cost = 2 }, -- Tusked Hog
                { classId = 2201701, min = 2, max = 4, cost = 3 }, -- Fachan
                { classId = 2204902, min = 2, max = 4, cost = 2 }, -- Earth Elemental
                { classId = 2204504, min = 3, max = 6, cost = 2 }, -- Plump Orobon
                { classId = 2201302, min = 4, max = 8, cost = 2 }, -- Northern Eft
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2204015, min = 2, max = 5, cost = 1 }, -- Dire Dormouse
                { classId = 2202706, min = 2, max = 4, cost = 2 }, -- Toxic Flytrap
                { classId = 2205706, min = 2, max = 5, cost = 1 }, -- Hellsfire Hedgemole
            },
        },
    },
    circles =
    {
        {
            x = 1777.428,
            y = 19.714,
            z = -898.673,
            points =
            {
                { 1777.428, 19.714, -898.673 },
                { 1767.614, 19.796, -896.859 },
                { 1756.269, 20.106, -899.29 },
                { 1782.764, 21.847, -888.016 },
                { 1799.489, 19.439, -904.711 },
            },
        },
        {
            x = 1918.8,
            y = 22.896,
            z = -766.397,
            points =
            {
                { 1918.8,   22.896, -766.397 },
                { 1924.568, 21.804, -758.083 },
                { 1917.689, 19.875, -761.602 },
                { 1913.439, 19.585, -789.364 },
                { 1922.365, 19.942, -748.785 },
                { 1918.703, 20.041, -734.301 },
                { 1927.791, 21.979, -759.291 },
            },
        },
        {
            x = 1922.274,
            y = 18.944,
            z = -638.583,
            points =
            {
                { 1922.274, 18.944, -638.583 },
                { 1926.1,   19.792, -655.849 },
                { 1923.393, 18.775, -644.733 },
                { 1916.703, 19.412, -625.417 },
                { 1906.155, 19.759, -629.143 },
                { 1919.715, 19.929, -677.463 },
            },
        },
    },
}

-- Emerald Moss
bahamut.behests.sites[1500036] =
{
    origin = { x = -1152.378, y = 15.261, z = -1726.15 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200501, min = 2, max = 8,  cost = 1 }, -- Curious Galago
                { classId = 2200501, min = 2, max = 2,  cost = 1 }, -- Curious Galago
                { classId = 2205301, min = 2, max = 10, cost = 1 }, -- Bee Cloud
                { classId = 2205801, min = 5, max = 10, cost = 1 }, -- Evenfall Firefly
                { classId = 2203903, min = 3, max = 6,  cost = 1 }, -- Carrier Ladybug
            },
        },
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2200501, min = 3, max = 6, cost = 1 }, -- Curious Galago
                { classId = 2205602, min = 3, max = 6, cost = 1 }, -- Carrion Chiglet
                { classId = 2205501, min = 4, max = 8, cost = 2 }, -- Sand Yarzon
                { classId = 2206202, min = 2, max = 4, cost = 1 }, -- Spriggan
                { classId = 2205902, min = 3, max = 6, cost = 1 }, -- Fumbling Funguar
                { classId = 2202601, min = 1, max = 3, cost = 2 }, -- Firestarter Imp
                { classId = 2205801, min = 3, max = 6, cost = 1 }, -- Evenfall Firefly
                { classId = 2205704, min = 3, max = 6, cost = 1 }, -- Naked Mole
                { classId = 2205302, min = 3, max = 6, cost = 1 }, -- Bee Cloud
                { classId = 2202702, min = 2, max = 4, cost = 2 }, -- Forest Roseling
            },
        },
    },
    circles =
    {
        {
            x = -1152.378,
            y = 15.261,
            z = -1726.15,
            points =
            {
                { -1152.378, 15.261, -1726.15 },
                { -1171.067, 18.298, -1723.093 },
                { -1156.48,  15.288, -1716.395 },
                { -1150.31,  15.251, -1737.549 },
            },
        },
        {
            x = -1365.226,
            y = 19.719,
            z = -1727.083,
            points =
            {
                { -1365.226, 19.719, -1727.083 },
                { -1385.261, 20.32,  -1724.877 },
                { -1345.408, 19.875, -1735.62 },
                { -1347.873, 22.778, -1722.036 },
            },
        },
        {
            x = -1286.677,
            y = 31.498,
            z = -1667.875,
            points =
            {
                { -1286.677, 31.498, -1667.875 },
                { -1266.89,  32.209, -1667.791 },
                { -1276.867, 31.781, -1649.69 },
                { -1281.928, 32.066, -1693.205 },
                { -1294.729, 31.604, -1678.385 },
            },
        },
    },
}

-- Treespeak
bahamut.behests.sites[1500040] =
{
    origin = { x = -948.548, y = 31.036, z = -2186.297 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2203101, min = 3, max = 6, cost = 2 }, -- Dreamtoad
                { classId = 2200504, min = 2, max = 5, cost = 1 }, -- Leaping Lemur
                { classId = 2200107, min = 2, max = 4, cost = 2 }, -- Ill-tempered Pteroc
                { classId = 2207606, min = 2, max = 4, cost = 2 }, -- Lake Crab
                { classId = 2205002, min = 2, max = 4, cost = 2 }, -- Lightning Elemental
                { classId = 2204203, min = 2, max = 4, cost = 2 }, -- Slithering Slug
                { classId = 2201303, min = 2, max = 4, cost = 2 }, -- Cavern Eft
            },
        },
    },
    circles =
    {
        {
            x = -948.548,
            y = 31.036,
            z = -2186.297,
            points =
            {
                { -948.548, 31.036, -2186.297 },
                { -952.482, 31.21,  -2186.624 },
                { -938.553, 32.057, -2184.052 },
                { -930.821, 32.112, -2179.396 },
                { -972.937, 32.106, -2185.308 },
            },
        },
        {
            x = -1011.063,
            y = 30.364,
            z = -2188.397,
            points =
            {
                { -1011.063, 30.364, -2188.397 },
                { -1012.83,  30.506, -2190.35 },
                { -1019.998, 31.64,  -2202.308 },
                { -1022.133, 32.159, -2215.049 },
                { -1008.003, 30.495, -2186.316 },
            },
        },
        {
            x = -1081.023,
            y = 31.089,
            z = -2246.083,
            points =
            {
                { -1081.023, 31.089, -2246.083 },
                { -1083.829, 31.112, -2248.022 },
                { -1089.435, 31.604, -2256.331 },
                { -1088.747, 31.906, -2263.91 },
                { -1075.019, 31.345, -2238.912 },
            },
        },
    },
}

-- Mun-Tuy Cellars
bahamut.behests.sites[1500042] =
{
    origin = { x = -686.752, y = -16.036, z = -2212.474 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200104, min = 4, max = 8, cost = 1 }, -- Deepground Puk
                { classId = 2200601, min = 3, max = 6, cost = 1 }, -- Vile Gnat
                { classId = 2204901, min = 2, max = 4, cost = 2 }, -- Earth Elemental
                { classId = 2201403, min = 3, max = 6, cost = 2 }, -- Skulking Wolf
                { classId = 2207604, min = 2, max = 4, cost = 2 }, -- Delta Crab
                { classId = 2202604, min = 2, max = 4, cost = 2 }, -- Darkwing Devilet
                { classId = 2203903, min = 2, max = 5, cost = 1 }, -- Carrier Ladybug
            },
        },
    },
    circles =
    {
        {
            x = -686.752,
            y = -16.036,
            z = -2212.474,
            points =
            {
                { -686.752, -16.036, -2212.474 },
                { -683.782, -17.104, -2198.226 },
                { -694.451, -16.864, -2193.43 },
                { -683.228, -17.101, -2191.38 },
                { -681.062, -16.706, -2182.661 },
            },
        },
        {
            x = -752.001,
            y = -23.337,
            z = -2192.587,
            points =
            {
                { -752.001, -23.337, -2192.587 },
                { -750.339, -24.125, -2175.575 },
                { -762.765, -23.931, -2195.903 },
                { -756.422, -23.385, -2191.104 },
                { -745.11,  -23.582, -2193.903 },
                { -738.759, -24.022, -2189.099 },
            },
        },
        {
            x = -783.811,
            y = -24.132,
            z = -2287.188,
            points =
            {
                { -783.811, -24.132, -2287.188 },
                { -784.856, -23.314, -2266.939 },
                { -784.131, -24.171, -2280.566 },
                { -775.78,  -24.171, -2283.598 },
                { -779.091, -24.063, -2292.203 },
                { -785.251, -24.132, -2287.696 },
                { -784.218, -22.688, -2308.245 },
            },
        },
    },
}

-- Tranquil
bahamut.behests.sites[1500038] =
{
    origin = { x = 686.541, y = -0.261, z = 1151.261 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2206007, min = 2, max = 3, cost = 1 }, -- Karakul Ewe
                { classId = 2200302, min = 2, max = 4, cost = 1 }, -- Fevered Doe
                { classId = 2205101, min = 4, max = 8, cost = 2 }, -- Water Elemental
                { classId = 2200601, min = 4, max = 8, cost = 1 }, -- Vile Gnat
                { classId = 2204012, min = 3, max = 5, cost = 1 }, -- Dire Dormouse
                { classId = 2204007, min = 3, max = 5, cost = 1 }, -- Nutcracker Squirrel
                { classId = 2202305, min = 3, max = 6, cost = 2 }, -- Lowland Nannygoat
                { classId = 2202301, min = 2, max = 4, cost = 2 }, -- Lowland Billygoat
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2204006, min = 2, max = 5,  cost = 1 }, -- Nutbreaker Squirrel
                { classId = 2204009, min = 2, max = 5,  cost = 1 }, -- Nutbiter Marmot
                { classId = 2200301, min = 5, max = 10, cost = 1 }, -- Foraging Doe
                { classId = 2200105, min = 2, max = 4,  cost = 2 }, -- Ringtail Pteroc
                { classId = 2205303, min = 4, max = 8,  cost = 1 }, -- Bee Cloud
                { classId = 2207601, min = 2, max = 4,  cost = 2 }, -- Molting Megalocrab
                { classId = 2202603, min = 2, max = 4,  cost = 2 }, -- Firestarter Imp
                { classId = 2200502, min = 2, max = 5,  cost = 1 }, -- Curious Galago
                { classId = 2205801, min = 2, max = 4,  cost = 1 }, -- Evenfall Firefly
                { classId = 2205803, min = 2, max = 4,  cost = 1 }, -- Evenfall Firefly
            },
        },
    },
    circles =
    {
        {
            x = 686.541,
            y = -0.261,
            z = 1151.261,
            points =
            {
                { 686.541, -0.261, 1151.261 },
                { 689.425, -0.493, 1151.719 },
                { 680.278, -0.075, 1150.268 },
                { 666.205, 0.281,  1148.037 },
                { 700.2,   -0.877, 1159.665 },
            },
        },
        {
            x = 721.722,
            y = -0.321,
            z = 1251.354,
            points =
            {
                { 721.722, -0.321, 1251.354 },
                { 708.855, -0.341, 1257.932 },
                { 714.224, -0.397, 1268.273 },
                { 730.531, -0.38,  1265.88 },
                { 728.608, -0.189, 1250.296 },
            },
        },
        {
            x = 766.369,
            y = -0.334,
            z = 1168.65,
            points =
            {
                { 766.369, -0.334, 1168.65 },
                { 771.723, -0.97,  1159.763 },
                { 780.724, -0.737, 1150.969 },
                { 767.27,  -0.226, 1170.547 },
            },
        },
    },
}

-- Black Brush
bahamut.behests.sites[1500023] =
{
    origin = { x = 139.197, y = 190.981, z = -510.663 },
    pools =
    {
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2204008, min = 3, max = 6, cost = 1 }, -- Nutbiter Marmot
                { classId = 2203901, min = 3, max = 5, cost = 1 }, -- Bark Weevil
                { classId = 2205501, min = 4, max = 8, cost = 2 }, -- Sand Yarzon
                { classId = 2205601, min = 3, max = 6, cost = 1 }, -- Chiglet
                { classId = 2205307, min = 2, max = 4, cost = 1 }, -- Midge Cloud
                { classId = 2205702, min = 3, max = 6, cost = 1 }, -- Naked Mole
                { classId = 2206201, min = 2, max = 4, cost = 1 }, -- Spriggan
                { classId = 2202101, min = 2, max = 4, cost = 2 }, -- Corroded Coblyn
                { classId = 2204301, min = 1, max = 2, cost = 2 }, -- Dune Bogy
            },
        },
    },
    circles =
    {
        {
            x = 139.197,
            y = 190.981,
            z = -510.663,
            points =
            {
                { 139.197, 190.981, -510.663 },
                { 156.6,   189.406, -506.263 },
                { 126.174, 192,     -514.09 },
                { 132.758, 194.04,  -533.522 },
            },
        },
        {
            x = 171.615,
            y = 188.34,
            z = -416.69,
            points =
            {
                { 171.615, 188.34,  -416.69 },
                { 179.943, 184.893, -403.338 },
                { 180.305, 189.391, -416.138 },
                { 169.775, 192.504, -437.161 },
                { 161.636, 190.218, -421.469 },
            },
        },
        {
            x = 265.213,
            y = 177.707,
            z = -340.612,
            points =
            {
                { 265.213, 177.707, -340.612 },
                { 273.396, 178.379, -345.577 },
                { 267.925, 179.923, -352.578 },
                { 248.487, 180.5,   -345.966 },
                { 250.508, 176.584, -327.348 },
                { 266.295, 176.686, -319.937 },
                { 264.526, 177.387, -334.27 },
            },
        },
    },
}

-- Nanawa Mines
bahamut.behests.sites[1500031] =
{
    origin = { x = 125.964, y = 167.582, z = -1328.04 },
    pools =
    {
        {
            min = 4,
            max = 4,
            objectives =
            {
                { classId = 2205507, min = 4, max = 8, cost = 2 }, -- Bog Yarzon
                { classId = 2200103, min = 2, max = 4, cost = 1 }, -- Deepground Puk
                { classId = 2200107, min = 2, max = 3, cost = 2 }, -- Ill-tempered Pteroc
                { classId = 2203001, min = 4, max = 8, cost = 2 }, -- Antling Worker
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200104, min = 4, max = 8, cost = 1 }, -- Deepground Puk
                { classId = 2200601, min = 3, max = 6, cost = 1 }, -- Vile Gnat
                { classId = 2209902, min = 2, max = 4, cost = 2 }, -- Wandering Wisp
                { classId = 2203001, min = 4, max = 7, cost = 2 }, -- Antling Worker
                { classId = 2202604, min = 2, max = 4, cost = 2 }, -- Darkwing Devilet
                { classId = 2203904, min = 2, max = 5, cost = 1 }, -- Loverly Ladybird
            },
        },
    },
    circles =
    {
        {
            x = 125.964,
            y = 167.582,
            z = -1328.04,
            points =
            {
                { 125.964, 167.582, -1328.04 },
                { 108.479, 167.24,  -1331.729 },
                { 101.447, 167.382, -1327.493 },
                { 108.317, 168.013, -1322.916 },
                { 115.505, 167.88,  -1330.114 },
                { 112.476, 167.916, -1318.044 },
                { 123.968, 167.864, -1325.063 },
                { 136.701, 168.027, -1331.513 },
            },
        },
        {
            x = 292.019,
            y = 166.753,
            z = -1278.346,
            points =
            {
                { 292.019, 166.753, -1278.346 },
                { 303.927, 168.171, -1304.831 },
                { 306.969, 167.206, -1286.286 },
                { 297.081, 167.339, -1289.066 },
                { 278.788, 167.438, -1293.895 },
                { 270.973, 167.195, -1272.659 },
                { 276.742, 169.055, -1262.155 },
                { 295.326, 167.129, -1270.997 },
                { 305.2,   167.463, -1276.146 },
            },
        },
        {
            x = 273.278,
            y = 167.479,
            z = -1405.859,
            points =
            {
                { 273.278, 167.479, -1405.859 },
                { 272.178, 167.786, -1372.228 },
                { 274.101, 167.961, -1387.157 },
                { 269.462, 167.931, -1388.091 },
                { 265.881, 166.896, -1395.871 },
                { 281.891, 167.787, -1392.51 },
                { 273.135, 167.406, -1400.745 },
                { 268.991, 167.698, -1413.017 },
                { 275.792, 167.616, -1425.114 },
            },
        },
    },
}

-- Drybone
bahamut.behests.sites[1500024] =
{
    origin = { x = 1401.885, y = 264.004, z = -484.593 },
    pools =
    {
        {
            min = 1,
            max = 2,
            objectives =
            {
                { classId = 2200901, min = 2, max = 3, cost = 2 }, -- Common Cactuar
                { classId = 2202001, min = 4, max = 8, cost = 1 }, -- Stray Dodo
                { classId = 2202601, min = 1, max = 2, cost = 2 }, -- Firestarter Imp
            },
        },
        {
            min = 2,
            max = 4,
            objectives =
            {
                { classId = 2205501, min = 4, max = 8, cost = 2 }, -- Sand Yarzon
                { classId = 2205308, min = 2, max = 5, cost = 1 }, -- Midge Cloud
                { classId = 2205304, min = 2, max = 5, cost = 1 }, -- Syrphid Cloud
                { classId = 2206202, min = 2, max = 4, cost = 1 }, -- Spriggan
                { classId = 2204009, min = 2, max = 5, cost = 1 }, -- Nutbiter Marmot
                { classId = 2205704, min = 2, max = 5, cost = 1 }, -- Naked Mole
                { classId = 2202102, min = 2, max = 4, cost = 2 }, -- Cavernulous Coblyn
                { classId = 2202001, min = 4, max = 8, cost = 1 }, -- Stray Dodo
            },
        },
    },
    circles =
    {
        {
            x = 1401.885,
            y = 264.004,
            z = -484.593,
            points =
            {
                { 1401.885, 264.004, -484.593 },
                { 1400.919, 264.551, -492.766 },
                { 1391.607, 263.904, -499.315 },
                { 1397.026, 263.993, -482.23 },
                { 1405.856, 264.657, -469.63 },
                { 1408.324, 263.974, -484.489 },
            },
        },
        {
            x = 1467.102,
            y = 264.233,
            z = -574.383,
            points =
            {
                { 1467.102, 264.233, -574.383 },
                { 1469.768, 264.067, -591.04 },
                { 1462.434, 265.372, -580.885 },
                { 1481.377, 263.839, -571.365 },
                { 1465.291, 266.064, -561.813 },
            },
        },
        {
            x = 1588.133,
            y = 263.684,
            z = -574.493,
            points =
            {
                { 1588.133, 263.684, -574.493 },
                { 1563.144, 264.046, -574.907 },
                { 1577.655, 264.657, -574.666 },
                { 1598.946, 264,     -574.312 },
                { 1587.635, 263.255, -565.049 },
                { 1563.267, 264.022, -572.434 },
            },
        },
    },
}

-- Halatali
bahamut.behests.sites[1500028] =
{
    origin = { x = 1679.076, y = 255.969, z = -103.878 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200701, min = 2, max = 5, cost = 2 }, -- Fellbite Peiste
                { classId = 2201414, min = 3, max = 6, cost = 2 }, -- Blotched Mongrel
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2205706, min = 2, max = 5, cost = 1 }, -- Hellsfire Hedgemole
                { classId = 2204802, min = 2, max = 4, cost = 2 }, -- Wind Elemental
                { classId = 2201803, min = 1, max = 3, cost = 3 }, -- Zombie Mage
            },
        },
    },
    circles =
    {
        {
            x = 1679.076,
            y = 255.969,
            z = -103.878,
            points =
            {
                { 1679.076, 255.969, -103.878 },
                { 1710.74,  253.091, -95.663 },
                { 1701.646, 256.278, -125.416 },
                { 1665.938, 255.791, -120.993 },
                { 1672.37,  256.633, -86.997 },
            },
        },
        {
            x = 1696.847,
            y = 250.91,
            z = 26.252,
            points =
            {
                { 1696.847, 250.91,  26.252 },
                { 1706.575, 252.779, 42.08 },
                { 1686.319, 253.059, 29.999 },
                { 1673.784, 250.179, 45.92 },
                { 1670.394, 248.242, 25.53 },
                { 1690.635, 248.623, 10.815 },
                { 1698.172, 251.246, 29.589 },
            },
        },
        {
            x = 1783.616,
            y = 250.271,
            z = 140.435,
            points =
            {
                { 1783.616, 250.271, 140.435 },
                { 1767.696, 252.049, 149.126 },
                { 1764.401, 251.555, 141.225 },
                { 1777.373, 250.705, 127.585 },
                { 1800.324, 251.201, 109.73 },
                { 1820.066, 248.964, 111.604 },
                { 1806.567, 250.686, 128.451 },
                { 1776.645, 252.201, 143.734 },
            },
        },
    },
}

-- Horizon's Edge
bahamut.behests.sites[1500025] =
{
    origin = { x = -1291.199, y = 40.794, z = -60.941 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200503, min = 4,  max = 10, cost = 1 }, -- Longclaw Galago
                { classId = 2200401, min = 12, max = 24, cost = 2 }, -- Downcast Hippocerf
                { classId = 2202305, min = 8,  max = 12, cost = 2 }, -- Lowland Nannygoat
                { classId = 2204601, min = 4,  max = 8,  cost = 2 }, -- Fire Elemental
                { classId = 2201601, min = 2,  max = 4,  cost = 2 }, -- Fire Bomb
                { classId = 2205606, min = 3,  max = 9,  cost = 1 }, -- Gorged Djigga
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200901, min = 4, max = 8, cost = 2 }, -- Common Cactuar
                { classId = 2201901, min = 2, max = 4, cost = 3 }, -- Wight
                { classId = 2202603, min = 2, max = 4, cost = 2 }, -- Firestarter Imp
                { classId = 2202002, min = 3, max = 6, cost = 1 }, -- Game Dodo
                { classId = 2209901, min = 2, max = 4, cost = 2 }, -- Wisp Familiar
                { classId = 2203903, min = 2, max = 5, cost = 1 }, -- Carrier Ladybug
            },
        },
    },
    circles =
    {
        {
            x = -1291.199,
            y = 40.794,
            z = -60.941,
            points =
            {
                { -1291.199, 40.794, -60.941 },
                { -1285.477, 41.524, -46.768 },
                { -1276.143, 40.593, -55.606 },
                { -1297.837, 41.762, -62.626 },
                { -1298.45,  42.642, -75.445 },
            },
        },
        {
            x = -1239.211,
            y = 53.235,
            z = 36.53,
            points =
            {
                { -1239.211, 53.235, 36.53 },
                { -1232.224, 55.705, 52.337 },
                { -1220.52,  56.412, 38.712 },
                { -1234.543, 55.206, 29.172 },
                { -1251.524, 51.522, 23.494 },
            },
        },
        {
            x = -1320.448,
            y = 56.658,
            z = 61.411,
            points =
            {
                { -1320.448, 56.658, 61.411 },
                { -1321.659, 56.657, 61.534 },
                { -1344.813, 56,     63.884 },
                { -1305.3,   56.408, 66.982 },
                { -1322.109, 56.496, 54.881 },
                { -1347.577, 56,     65.131 },
            },
        },
    },
}

-- Nophica's Wells
bahamut.behests.sites[1500029] =
{
    origin = { x = -893.375, y = 88.657, z = 405.239 },
    pools =
    {
        {
            min = 4,
            max = 4,
            objectives =
            {
                { classId = 2209902, min = 2, max = 4, cost = 2 }, -- Wandering Wisp
                { classId = 2205507, min = 2, max = 4, cost = 2 }, -- Bog Yarzon
                { classId = 2200103, min = 2, max = 4, cost = 1 }, -- Deepground Puk
                { classId = 2200106, min = 2, max = 3, cost = 2 }, -- Rubyscale Pteroc
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2200601, min = 4, max = 8, cost = 1 }, -- Vile Gnat
                { classId = 2202003, min = 4, max = 8, cost = 1 }, -- Feral Dodo
                { classId = 2204801, min = 2, max = 4, cost = 2 }, -- Wind Elemental
                { classId = 2205606, min = 2, max = 5, cost = 1 }, -- Gorged Djigga
                { classId = 2202305, min = 3, max = 6, cost = 2 }, -- Lowland Nannygoat
                { classId = 2202604, min = 2, max = 4, cost = 2 }, -- Darkwing Devilet
                { classId = 2200503, min = 2, max = 5, cost = 1 }, -- Longclaw Galago
                { classId = 2204601, min = 2, max = 4, cost = 2 }, -- Fire Elemental
            },
        },
    },
    circles =
    {
        {
            x = -893.375,
            y = 88.657,
            z = 405.239,
            points =
            {
                { -893.375, 88.657, 405.239 },
                { -894,     87.811, 417.527 },
                { -886.893, 88.785, 414.504 },
                { -887.582, 88.967, 403.587 },
                { -896.867, 87.885, 397.726 },
            },
        },
        {
            x = -893.593,
            y = 88.657,
            z = 490.646,
            points =
            {
                { -893.593, 88.657, 490.646 },
                { -894.461, 87.716, 504.455 },
                { -900.878, 87.944, 483.396 },
                { -890.162, 88.294, 480.87 },
                { -878.742, 89.577, 499.353 },
            },
        },
        {
            x = -836.936,
            y = 88.57,
            z = 552.309,
            points =
            {
                { -836.936, 88.57,  552.309 },
                { -823.525, 88.768, 551.845 },
                { -849.372, 87.725, 549.243 },
                { -849.367, 86.31,  534.614 },
                { -826.218, 88.356, 541.892 },
                { -835.912, 87.982, 571.779 },
            },
        },
    },
}

-- Broken Water
bahamut.behests.sites[1500027] =
{
    origin = { x = 1765.685, y = 288.172, z = 1062.665 },
    pools =
    {
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2201414, min = 9, max = 18, cost = 2 }, -- Blotched Mongrel
                { classId = 2202605, min = 3, max = 6,  cost = 2 }, -- Darkeye Devilet
                { classId = 2201701, min = 3, max = 6,  cost = 3 }, -- Fachan
                { classId = 2200602, min = 5, max = 10, cost = 1 }, -- Bile Gnat
            },
        },
        {
            min = 3,
            max = 4,
            objectives =
            {
                { classId = 2202302, min = 2, max = 5, cost = 2 }, -- Sure-footed Billygoat
                { classId = 2202004, min = 3, max = 6, cost = 2 }, -- Cadaverous Cockatrice
                { classId = 2205706, min = 3, max = 6, cost = 1 }, -- Hellsfire Hedgemole
                { classId = 2200602, min = 4, max = 8, cost = 1 }, -- Bile Gnat
                { classId = 2202605, min = 2, max = 4, cost = 2 }, -- Darkeye Devilet
                { classId = 2202105, min = 2, max = 4, cost = 2 }, -- Chitinous Coblyn
                { classId = 2201701, min = 2, max = 4, cost = 3 }, -- Fachan
                { classId = 2200107, min = 2, max = 4, cost = 2 }, -- Ill-tempered Pteroc
                { classId = 2200701, min = 2, max = 4, cost = 2 }, -- Fellbite Peiste
                { classId = 2201414, min = 3, max = 6, cost = 2 }, -- Blotched Mongrel
            },
        },
    },
    circles =
    {
        {
            x = 1765.685,
            y = 288.172,
            z = 1062.665,
            points =
            {
                { 1765.685, 288.172, 1062.665 },
                { 1777.856, 284.188, 1071.349 },
                { 1753.196, 290.959, 1053.753 },
                { 1788.636, 285.854, 1065.331 },
                { 1773.71,  285.057, 1081.53 },
            },
        },
        {
            x = 1854.952,
            y = 263.646,
            z = 1164.136,
            points =
            {
                { 1854.952, 263.646, 1164.136 },
                { 1873.72,  265.939, 1184.239 },
                { 1855.637, 263.806, 1184.967 },
                { 1864.002, 264.75,  1165.784 },
                { 1838.943, 264.343, 1156.303 },
            },
        },
        {
            x = 1802.078,
            y = 264.402,
            z = 1202.472,
            points =
            {
                { 1802.078, 264.402, 1202.472 },
                { 1787.96,  264.687, 1192.607 },
                { 1803.965, 263.914, 1187.803 },
                { 1815.085, 264.129, 1204.683 },
                { 1797.522, 263.905, 1213.879 },
                { 1793.377, 263.902, 1202.099 },
            },
        },
    },
}
