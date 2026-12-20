-----------------------------------
-- Teleport Catalog
-- Teleport ids, single destinations, aethernet stops and market ward doors.
-----------------------------------

bahamut = bahamut or {}
bahamut.teleport = bahamut.teleport or {}

-----------------------------------
-- TELEPORT IDS
-----------------------------------
local ids =
{
    CHOCO_LIMSA = 1,
    CHOCO_GRIDANIA = 2,
    CHOCO_ULDAH = 3,
    MERCHANTS_WARD = 4,
    ULDAH_MERCHANTS_WARD_EXIT = 5,
    GRIDANIA_MARKET_WARD_EXIT = 6,
}
bahamut.teleport.id = ids

-----------------------------------
-- SINGLE DESTINATIONS
-----------------------------------
bahamut.teleport.destination =
{
    [ids.CHOCO_LIMSA] = { -6.032, 46.356, 132.572, 3.034, bahamut.zone.LOWER_LA_NOSCEA },
    [ids.CHOCO_GRIDANIA] = { 333.271, 5.889, -943.275, 0.794, bahamut.zone.CENTRAL_SHROUD },
    [ids.CHOCO_ULDAH] = { -26.088, 181.846, -79.438, 2.579, bahamut.zone.CENTRAL_THANALAN },
    [ids.MERCHANTS_WARD] = { -205.250, 0.000, -160.000, 1.550, bahamut.zone.MERCHANTS_WARD },
    [ids.ULDAH_MERCHANTS_WARD_EXIT] = { -216.520, 190.000, 30.500, 2.320, bahamut.zone.ULDAH },
    [ids.GRIDANIA_MARKET_WARD_EXIT] = { -180.000, 22.000, -1408.000, 1.500, bahamut.zone.GRIDANIA_206 },
}

-----------------------------------
-- AETHERNET
-----------------------------------
bahamut.teleport.aethernetDestinations =
{
    {                                                                          -- 1: Limsa
        { -424.140, 42.000, 371.988, -2.472, bahamut.zone.LIMSA_LOMINSA_230 }, -- 1 - Aetheryte Plaza
        { -439.744, 40.000, 234.376, 0.287,  bahamut.zone.LIMSA_LOMINSA },     -- 2 - Drowning Wench
        { -498.131, 43.622, 60.818,  0.254,  bahamut.zone.LIMSA_LOMINSA_230 }, -- 3 - The Bismarck
        { -759.331, 12.000, 239.413, -0.869, bahamut.zone.LIMSA_LOMINSA_230 }, -- 4 - Ferry Docks
        { -623.582, 4.000,  369.318, 1.736,  bahamut.zone.LIMSA_LOMINSA_230 }, -- 5 - Fisherman's Bottom
        { -525.536, 18.000, 173.735, 3.082,  bahamut.zone.LIMSA_LOMINSA_230 }, -- 6 - The Octant
        { -231.711, 12.000, 193.573, -0.786, bahamut.zone.LIMSA_LOMINSA },     -- 7 - Procession of Terns
        { -20.783,  42.214, 146.946, 2.046,  bahamut.zone.LOWER_LA_NOSCEA },   -- 8 - Zephyr Gate
    },
    {                                                                          -- 2: Gridania
        { -107.878, 17.524, -1343.871, 0.657,  bahamut.zone.GRIDANIA_206 },    -- 1 - Aetheryte Plaza
        { 96.868,   3.480,  -1211.040, 2.582,  bahamut.zone.GRIDANIA },        -- 2 - Carline Canopy
        { 86.942,   19.789, -1420.891, 2.965,  bahamut.zone.GRIDANIA_206 },    -- 3 - Atelier Fen-Yil
        { -84.621,  19.061, -1502.665, 0.756,  bahamut.zone.GRIDANIA_206 },    -- 4 - Whistling Miller
        { 205.101,  9.526,  -1245.405, -1.749, bahamut.zone.GRIDANIA_206 },    -- 5 - Quiver's Hold
        { 160.578,  25.061, -1556.662, 1.896,  bahamut.zone.GRIDANIA_206 },    -- 6 - Wailing Barracks
        { 318.838,  4.036,  -992.071,  -0.307, bahamut.zone.CENTRAL_SHROUD },  -- 7 - Mistalle Bridges
        { -192.167, 4.466,  -1061.777, -0.026, bahamut.zone.GRIDANIA_206 },    -- 8 - Berlends Bridges
    },
    {                                                                          -- 3: Ul'dah
        { -190.574, 190.000, 18.086,  2.190,  bahamut.zone.ULDAH },            -- 1 - Aetheryte Plaza
        { -36.513,  192.000, 37.130,  -0.490, bahamut.zone.ULDAH },            -- 2 - Quicksand
        { -192.971, 230.000, 209.348, 2.860,  bahamut.zone.ULDAH_209 },        -- 3 - Frondale's Phrontistery
        { -60.243,  200.000, 257.718, -1.276, bahamut.zone.ULDAH_209 },        -- 4 - Onyx Lane
        { -147.633, 198.000, 160.064, -1.600, bahamut.zone.ULDAH_209 },        -- 5 - Gold Court
        { -263.776, 202.000, 206.699, -3.135, bahamut.zone.ULDAH_209 },        -- 6 - Arrzaneth Ossuary
        { -29.721,  182.635, -76.313, 2.625,  bahamut.zone.CENTRAL_THANALAN }, -- 7 - Gate of Nald
        { 129.957,  183.862, 220.719, 1.515,  bahamut.zone.CENTRAL_THANALAN }, -- 8 - Gate of Thal
    },
}

-----------------------------------
-- MARKET WARDS
-----------------------------------
bahamut.teleport.marketWardEntrances =
{
    { 160.000, 0.000, 135.000, bahamut.zone.MARKET_WARDS },
    { 160.000, 0.000, 138.000, bahamut.zone.MARKET_WARDS_160 },
    { 160.000, 0.000, 185.000, bahamut.zone.MARKET_WARDS_180 },
}

bahamut.teleport.marketWardExits =
{
    -- The Limsa exit is server calibration.
    { -420.000, 41.000,  435.000, -3.140, bahamut.zone.LIMSA_LOMINSA_230 },
    bahamut.teleport.destination[ids.GRIDANIA_MARKET_WARD_EXIT],
    { -210.000, 190.000, 25.000,  0.650,  bahamut.zone.ULDAH },
}
