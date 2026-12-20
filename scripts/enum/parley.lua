-----------------------------------
-- Parley
-- GENERATED from data/enums/parley.yaml; names pinned in data/enums/parley.yaml. Do not edit.
-----------------------------------

bahamut        = bahamut or {}
bahamut.parley = bahamut.parley or {}

---@enum bahamut.parley.ability
bahamut.parley.ability =
{
    REVERSAL    = 1,
    DOUBLE_DOWN = 2,
    SHUFFLE     = 3,
    WIPE        = 4,
    UNNAMED     = 5,
}

---@enum bahamut.parley.inputAnswer
bahamut.parley.inputAnswer =
{
    ABANDON       = -1,
    TIME_UP       = 13,
    FIRST_ABILITY = 15,
    LAST_ABILITY  = 19,
}

---@enum bahamut.parley.side
bahamut.parley.side =
{
    PLAYER   = 0,
    OPPONENT = 1,
}

---@enum bahamut.parley.update
bahamut.parley.update =
{
    HIDE              = 13,
    NEGOTIATION_GAUGE = 14,
    ACHIEVEMENT_GAUGE = 15,
    HISTORY           = 19,
    ABILITIES         = 20,
    DIRECTION         = 21,
    TIME_UP           = 25,
    MOVE              = 26,
    VALUES            = 27,
}

---@enum bahamut.parley.topic
bahamut.parley.topic =
{
    PUGILISTS                   = 1002,
    GLADIATORS                  = 1003,
    MARAUDERS                   = 1004,
    ARCHERS                     = 1007,
    LANCERS                     = 1008,
    THAUMATURGES                = 1022,
    CONJURERS                   = 1023,
    CARPENTERS                  = 1029,
    BLACKSMITHS                 = 1030,
    ARMORERS                    = 1031,
    GOLDSMITHS                  = 1032,
    LEATHERWORKERS              = 1033,
    WEAVERS                     = 1034,
    ALCHEMISTS                  = 1035,
    CULINARIANS                 = 1036,
    MINERS                      = 1039,
    BOTANISTS                   = 1040,
    FISHERS                     = 1041,
    AMALJAA_HORRORS             = 2001,
    IXALI_ATROCITIES            = 2002,
    ULDAHN_HISTORY              = 2006,
    FIRE_CRYSTAL                = 2007,
    WATER_CRYSTAL               = 2008,
    ICE_CRYSTAL                 = 2009,
    WIND_CRYSTAL                = 2010,
    LIGHTNING_CRYSTAL           = 2011,
    EARTH_CRYSTAL               = 2012,
    GIL                         = 2013,
    CURSED_GLADIUS              = 3007,
    SECRET_COTTON_FIELD         = 3014,
    HATCHET_FORGOTTEN_IN_FOREST = 3016,
    MYSTERIOUS_SQUARE_SHIELD    = 3018,
    BLOOD_STAINED_WEATHERED_SAW = 3021,
    RING_OF_A_DOMING_HAMMER     = 3034,
    CROSS_PEIN_HAMMER_ACCIDENT  = 3036,
}

---@enum bahamut.parley.icon
bahamut.parley.icon =
{
    NONE                     = 0,
    AMALJAA                  = 134,
    IXAL                     = 135,
    ULDAHN_HISTORY           = 151,
    FIRE_CRYSTAL             = 152,
    WATER_CRYSTAL            = 153,
    ICE_CRYSTAL              = 162,
    WIND_CRYSTAL             = 163,
    LIGHTNING_CRYSTAL        = 164,
    EARTH_CRYSTAL            = 165,
    GIL                      = 166,
    GLADIATOR                = 203,
    MARAUDER                 = 204,
    LANCER                   = 205,
    PUGILIST                 = 206,
    ARCHER                   = 207,
    BLACKSMITH               = 209,
    WEAVER                   = 210,
    LEATHERWORKER            = 211,
    CARPENTER                = 212,
    GOLDSMITH                = 213,
    CULINARIAN               = 214,
    ALCHEMIST                = 215,
    ARMORER                  = 216,
    MINER                    = 217,
    BOTANIST                 = 218,
    FISHER                   = 219,
    THAUMATURGE              = 233,
    CONJURER                 = 234,
    COTTON_BOLL              = 60246,
    BRONZE_CROSS_PEIN_HAMMER = 70073,
    BRONZE_GLADIUS           = 70096,
    VINTAGE_SQUARE_SHIELD    = 70148,
    WEATHERED_SAW            = 70190,
    BRONZE_DOMING_HAMMER     = 70198,
    BRONZE_HATCHET           = 70248,
}

---@enum bahamut.parley.message
bahamut.parley.message =
{
    BEGIN                       = 40401,
    END                         = 40402,
    RAISE_TOPIC                 = 40407,
    RAISE_TOPIC_TIMES           = 40408,
    OPPONENT_RAISES_TOPIC       = 40409,
    OPPONENT_RAISES_TOPIC_TIMES = 40410,
    GAIN_POINTS                 = 40411,
    LOSE_POINTS                 = 40412,
    UNABLE_TO_PARLEY            = 40428,
    YOUR_TURN                   = 40429,
    OPPONENT_TURN               = 40430,
}
