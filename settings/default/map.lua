-----------------------------------
-- MAP SERVER SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Arrival presentation and GM command auditing.
-- Local overrides: settings/map.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.map =
{
    -- --------------------------------
    -- Dalamud state
    -- --------------------------------

    ARRIVAL_WEATHER_DALAMUD = false, -- True sends Dalamud weather 8030 with transition 5. False sends clear weather.
    ARRIVAL_DALAMUD_MOON = false,    -- True sends Dalamud event level 0. False clears the event.

    -- --------------------------------
    -- GM commands
    -- --------------------------------

    AUDIT_GM_CMD = 0, -- Audits commands at or above this permission tier. Zero disables auditing.
}
