-----------------------------------
-- LOBBY SERVER SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Lobby character creation.
-- Local overrides: settings/lobby.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.lobby =
{
    -- --------------------------------
    -- New characters
    -- --------------------------------

    NEW_CHARACTER_GM_LEVEL_5 = true, -- Grants GM level 5 to new characters. Enabled by default for local testing.

    -- Server policy: enroll successful new characters once in the shared shell.
    SHARED_LINKSHELL_ENABLED = true,
    SHARED_LINKSHELL_KEY = 'bahamut-community',
    SHARED_LINKSHELL_NAME = 'Bahamut',
}
