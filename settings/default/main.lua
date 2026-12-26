-----------------------------------
-- MAIN SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Server identity, login announcement and gameplay rules.
-- Local overrides: settings/main.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.main =
{
    -- World name for network.WORLD_SERVER_ID. Use at most 15 ASCII characters.
    SERVER_NAME = 'Bahamut',

    -- Entire login message. {SERVER_NAME} inserts the name above.
    -- Use \n between lines, or '' for no message. Empty lines are skipped.
    -- Each line is limited to 512 bytes.
    SERVER_MESSAGE = 'Welcome to {SERVER_NAME}!',

    -- --------------------------------
    -- Player movement
    -- --------------------------------

    BASE_SPEED = 50,  -- Player running speed on foot. The range is 0 through 255 and 50 is normal.
    MOUNT_SPEED = 90, -- Player running speed while mounted. The range is 0 through 255 and 90 is normal.

    -- --------------------------------
    -- Travel
    -- --------------------------------

    TELEPORT_ANIMA_REQUIRED = true,   -- Requires anima for Teleport and aetherial gates. Return stays free.
    AIRSHIP_REQUIRE_LEVEL_50 = false, -- Native new-admission quotes require active class level 50 when true.
    -- Camp Black Brush, Horizon, Emerald Moss, Crimson Bark and Dragonhead cost no anima while true.
    -- Special-event work 20 replaces 18, which enables the Fire Dance emote. !calamity toggles it at runtime.
    CALAMITY_MODE = false,

    -- --------------------------------
    -- Inn
    -- --------------------------------

    UNENDING_JOURNEY_UNLOCKED = true, -- Unlocks every Unending Journey replay. Enabled by default for local testing.

    -- --------------------------------
    -- Combat tuning multipliers
    -- --------------------------------

    MOB_HP_MULT = 1.0,             -- Scales mob maximum HP.
    MOB_MP_MULT = 1.0,             -- Scales mob maximum MP.
    MOB_STATS_MULT = 1.0,          -- Scales mob combat stats (STR/ACC/ATK and kin).
    MOB_TP_GAIN_MULT = 1.0,        -- Scales mob TP gain.
    MOB_AUTO_ATTACK_MULT = 1.0,    -- Scales normal mob auto-attack potency.
    MOB_MAGIC_DAMAGE_MULT = 1.0,   -- Scales mob offensive spell damage.
    MOB_HEALING_MULT = 1.0,        -- Scales mob healing spells.
    PLAYER_HP_MULT = 1.0,          -- Scales player maximum HP.
    PLAYER_MP_MULT = 1.0,          -- Scales player maximum MP.
    PLAYER_STATS_MULT = 1.0,       -- Scales player combat stats.
    PLAYER_TP_GAIN_MULT = 1.0,     -- Scales player TP gain.
    PLAYER_AUTO_ATTACK_MULT = 1.0, -- Scales player auto-attack potency.
    NM_HP_MULT = 1.0,              -- Scales notorious monster maximum HP.
    NM_MP_MULT = 1.0,              -- Scales notorious monster maximum MP.
    NM_STATS_MULT = 1.0,           -- Scales notorious monster combat stats.
    NM_TP_GAIN_MULT = 1.0,         -- Scales notorious monster TP gain.
    NM_AUTO_ATTACK_MULT = 1.0,     -- Scales notorious auto-attacks instead of MOB_AUTO_ATTACK_MULT.
    NM_MAGIC_DAMAGE_MULT = 1.0,    -- Scales notorious monster offensive spell damage.
    NM_HEALING_MULT = 1.0,         -- Scales notorious monster healing spells.
    -- Response window for newly admitted shared loot.
    PARTY_LOOT_RESPONSE_SECONDS = 300,
    EXP_RATE = 1.0,              -- Scales battle experience awards.
    FORCE_CAST_OVERRIDE_MS = 0,  -- Replaces each magic cast time; 0 disables it.
    FORCE_CAST_MULT = 1.0,       -- Scales catalog cast times when no override is set.
    WHM_MAGIC_DAMAGE_MULT = 1.0, -- Scales White Mage offensive magic damage.
    BLM_MAGIC_DAMAGE_MULT = 1.0, -- Scales Black Mage offensive magic damage.
    WHM_HEALING_MULT = 1.0,      -- Scales White Mage healing.

    -- --------------------------------
    -- Guildleves
    -- --------------------------------

    LOCAL_GUILDLEVE_APPRAISAL_MULT = 1.0,   -- Scales appraisal from each successful local craft. Later crafts only.

    GUILDLEVE_RESET_UTC_OFFSET_MINUTES = 0, -- Shifts the 12-hour renewal boundary from UTC; -720 to 840 minutes.
    WEEKLY_RESET_UTC_OFFSET_MINUTES = -360, -- Weekly resets fall Tuesdays 02:00 at this offset; -360 is 08:00 UTC.
    -- Auto uses the server-local date, October 18 through November 15 inclusive.
    ALL_SAINTS_WAKE = 'auto',               -- auto, on, off

    -- --------------------------------
    -- Gear
    -- --------------------------------

    GEAR_WEAR_ENABLED = false,             -- True lets equipped gear lose durability on kills and saved activities.
    GEAR_WEAR_MOB_KILL_LOSS_PERCENT = 1.0, -- Percent of an item's catalog durability lost per kill step, at least 1 point.
    SPIRITBOND_ENABLED = true,             -- False stops equipped gear from gaining spiritbond.
}
