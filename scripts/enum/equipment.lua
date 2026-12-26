-----------------------------------
-- Equipment
-- GENERATED from data/enums/equipment.yaml; names pinned in data/enums/equipment.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.equipmentSlot
bahamut.equipmentSlot =
{
    MAIN_HAND       = 0,
    OFF_HAND        = 1,
    THROWING_WEAPON = 4,
    PACK            = 5,
    POUCH           = 6,
    HEAD            = 8,
    UNDERSHIRT      = 9,
    BODY            = 10,
    UNDERGARMENT    = 11,
    LEGS            = 12,
    HANDS           = 13,
    FEET            = 14,
    WAIST           = 15,
    NECK            = 16,
    EARS            = 17,
    WRIST           = 19,
    RIGHT_FINGER    = 21,
    LEFT_FINGER     = 22,
}

---@enum bahamut.equipmentParameter
bahamut.equipmentParameter =
{
    HP                         = 15001,
    MP                         = 15002,
    STRENGTH                   = 15004,
    VITALITY                   = 15005,
    DEXTERITY                  = 15006,
    INTELLIGENCE               = 15007,
    MIND                       = 15008,
    PIETY                      = 15009,
    FIRE_RESISTANCE            = 15010,
    ICE_RESISTANCE             = 15011,
    WIND_RESISTANCE            = 15012,
    EARTH_RESISTANCE           = 15013,
    LIGHTNING_RESISTANCE       = 15014,
    WATER_RESISTANCE           = 15015,
    ACCURACY                   = 15016,
    EVASION                    = 15017,
    ATTACK_POWER               = 15018,
    DEFENSE                    = 15019,
    CRITICAL_HIT_RATING        = 15020,
    CRITICAL_HIT_EVASION       = 15021,
    CRITICAL_HIT_ATTACK_POWER  = 15022,
    CRITICAL_HIT_RESILIENCE    = 15023,
    ATTACK_MAGIC_POTENCY       = 15024,
    HEALING_MAGIC_POTENCY      = 15025,
    ENHANCEMENT_MAGIC_POTENCY  = 15026,
    ENFEEBLING_MAGIC_POTENCY   = 15027,
    MAGIC_ACCURACY             = 15028,
    MAGIC_EVASION              = 15029,
    CRAFTSMANSHIP              = 15030,
    MAGIC_CRAFTSMANSHIP        = 15031,
    CONTROL                    = 15032,
    GATHERING                  = 15033,
    OUTPUT                     = 15034,
    PERCEPTION                 = 15035,
    MAGIC_CRITICAL_HIT_POTENCY = 15038,
    PARRY                      = 15040,
    BLOCK_RATE                 = 15041,
    STORE_TP                   = 15051,
}

---@enum bahamut.appearanceSlot
bahamut.appearanceSlot =
{
    SIZE               = 0,
    COLOR_INFO         = 1,
    FACE_INFO          = 2,
    HIGHLIGHT_HAIR     = 3,
    VOICE              = 4,
    MAIN_HAND          = 5,
    OFF_HAND           = 6,
    SP_MAIN_HAND       = 7,
    SP_OFF_HAND        = 8,
    THROWING           = 9,
    PACK               = 10,
    POUCH              = 11,
    HEAD_GEAR          = 12,
    BODY_GEAR          = 13,
    LEGS_GEAR          = 14,
    HANDS_GEAR         = 15,
    FEET_GEAR          = 16,
    WAIST_GEAR         = 17,
    NECK_GEAR          = 18,
    LEFT_EAR           = 19,
    RIGHT_EAR          = 20,
    RIGHT_WRIST        = 21,
    LEFT_WRIST         = 22,
    RIGHT_RING_FINGER  = 23,
    LEFT_RING_FINGER   = 24,
    RIGHT_INDEX_FINGER = 25,
    LEFT_INDEX_FINGER  = 26,
    UNKNOWN            = 27,
}
