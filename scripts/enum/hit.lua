-----------------------------------
-- Hits
-- GENERATED from data/enums/hit.yaml; names pinned in data/enums/hit.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.hitEffect
bahamut.hitEffect =
{
    -- Lua-only: no C++ name; wire meaning unresolved.
    HIT_EFFECT_TYPE                 = 0x8000000,
    ADDITIONAL_EFFECT_TYPE          = 0x18000000,
    STATUS_EFFECT_TYPE              = 0x20000000,
    STATUS_LOSS_TYPE                = 0x28000000,
    MAGIC_EFFECT_TYPE               = 0x30000000,
    SELF_HEAL_TYPE                  = 0x48000000,
    ANIMATION_EFFECT_TYPE           = 0x60000000,
    RECOIL_LV1                      = 0x0,
    RECOIL_LV2                      = 0x1,
    RECOIL_LV3                      = 0x2,
    CRITICAL_HIT                    = 0x3, -- RECOIL_LV2 | RECOIL_LV3
    HIT_VISUAL1                     = 0x4,
    HIT_VISUAL2                     = 0x8,
    HIT_VISUAL3                     = 0x10,
    HIT_VISUAL4                     = 0x20,
    PROTECT                         = 0x40,
    SHELL                           = 0x80,
    PROTECT_SHELL_SPECIAL           = 0xC0, -- PROTECT | SHELL
    HIT_EFFECT1                     = 0x200,
    HIT_EFFECT2                     = 0x400, -- Plays the standard hit visual effect, but with no sound if used alone.
    HIT_EFFECT3                     = 0x800,
    HIT_EFFECT4                     = 0x1000, -- Plays the blocking animation
    HIT_EFFECT5                     = 0x2000,
    GUSTY_HIT_EFFECT                = 0xC00, -- HIT_EFFECT3 | HIT_EFFECT2
    GREEN_TINTED_HIT_EFFECT         = 0x1200, -- HIT_EFFECT4 | HIT_EFFECT1
    MISS                            = 0x0,
    EVADE                           = 0x200,
    HIT                             = 0x600, -- HIT_EFFECT1 | HIT_EFFECT2
    CRIT                            = 0x800,
    PARRY                           = 0xE00, -- HIT | HIT_EFFECT3
    BLOCK                           = 0x1000,
    KNOCKBACK_LV1                   = 0x1600, -- HIT_EFFECT4 | HIT_EFFECT2 | HIT_EFFECT1
    KNOCKBACK_LV2                   = 0x1800, -- HIT_EFFECT4 | HIT_EFFECT3
    KNOCKBACK_LV3                   = 0x1A00, -- HIT_EFFECT4 | HIT_EFFECT3 | HIT_EFFECT1
    KNOCKBACK_LV4                   = 0x1C00, -- HIT_EFFECT4 | HIT_EFFECT3 | HIT_EFFECT2
    KNOCKBACK_LV5                   = 0x1E00, -- HIT_EFFECT4 | HIT_EFFECT3 | HIT_EFFECT2 | HIT_EFFECT1
    KNOCKBACK_COUNTER_CLOCKWISE_LV1 = 0x2000,
    KNOCKBACK_COUNTER_CLOCKWISE_LV2 = 0x2200, -- HIT_EFFECT5 | HIT_EFFECT1
    KNOCKBACK_CLOCKWISE_LV1         = 0x2400, -- HIT_EFFECT5 | HIT_EFFECT2
    KNOCKBACK_CLOCKWISE_LV2         = 0x2600, -- HIT_EFFECT5 | HIT_EFFECT2 | HIT_EFFECT1
    DRAW_IN                         = 0x2800, -- HIT_EFFECT5 | HIT_EFFECT3
    UNKNOWN_SHIELD_EFFECT           = 0x3000, -- HIT_EFFECT5 | HIT_EFFECT4
    STONESKIN                       = 0x3200, -- HIT_EFFECT5 | HIT_EFFECT4 | HIT_EFFECT1
    SKILL_COMBO1                    = 0x8000,
    SKILL_COMBO2                    = 0x10000,
    SKILL_COMBO3                    = 0x18000, -- SKILL_COMBO1 | SKILL_COMBO2
    SKILL_COMBO4                    = 0x20000,
    UNKNOWN                         = 0x80000,
    UNKNOWN_ADDITIONAL_FLAG         = 0x1,
    FIRE_EFFECT                     = 0x400,
    ICE_EFFECT                      = 0x800,
    WIND_EFFECT                     = 0xC00,
    EARTH_EFFECT                    = 0x1000,
    LIGHTNING_EFFECT                = 0x1400,
    WATER_EFFECT                    = 0x1800,
    ASTRAL_EFFECT                   = 0x1C00,
    UMBRAL_EFFECT                   = 0x2000,
    STATUS_EFFECT1                  = 0x3000,
    STATUS_EFFECT2                  = 0x3400,
    HP_ABSORB_EFFECT                = 0x3800,
    MP_ABSORB_EFFECT                = 0x3C00,
    TP_ABSORB_EFFECT                = 0x4000,
    TRIPLE_ABSORB_EFFECT            = 0x4400,
    MOOGLE_EFFECT                   = 0x4800,
    FULL_RESIST                     = 0x0,
    WEAK_RESIST                     = 0x1,
    NO_RESIST                       = 0x2,
    MAGIC_SHELL                     = 0x10, -- Used with shell effects; MAGIC_EFFECT_TYPE has no protect or stoneskin flag.
    MAGIC_SHIELD                    = 0x20, -- When used with an command that has an animation, this plays a purple shield effect. DoTs also have this flag set (at least on ifrit) but they have no animations so it doesnt show
    HEAL                            = 0x100,
    MP                              = 0x200, -- Shows MP with MAGIC_EFFECT_TYPE; combine with HEAL for blue text.
    TP                              = 0x400, -- Shows TP with MAGIC_EFFECT_TYPE; combine with HEAL for blue text.
    SELF_HEAL_HP                    = 0x0,
    SELF_HEAL_MP                    = 0x1, -- Shows MP on self; combine with SELF_HEAL for blue text.
    SELF_HEAL_TP                    = 0x2, -- Shows TP on self; combine with SELF_HEAL for blue text.
    SELF_HEAL                       = 0x400,
}

---@enum bahamut.hitDirection
bahamut.hitDirection =
{
    FRONT = 0x1,
    RIGHT = 0x2,
    REAR  = 0x4,
    LEFT  = 0x8,
    -- Lua-only: no C++ name; wire meaning unresolved.
    NONE  = 0x0,
}
