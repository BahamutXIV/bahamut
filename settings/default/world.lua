-----------------------------------
-- WORLD SERVER SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- World session timing.
-- Local overrides: settings/world.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.world =
{
    -- --------------------------------
    -- Session lifecycle
    -- --------------------------------

    -- Idle before linkdead grace, in milliseconds. Clamped to at least 10000.
    SESSION_IDLE_TIMEOUT_MS = 60000,

    -- Grace after idle timeout, in milliseconds. Clamped to at most 60000.
    -- Other players see the Disconnecting icon until the connection closes.
    SESSION_LINKDEAD_GRACE_MS = 5000,
}
