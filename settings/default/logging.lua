-----------------------------------
-- LOGGING SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Service logging. See docs/logging.md.
-- Local overrides: settings/logging.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.logging =
{
    -- --------------------------------
    -- General logging
    -- --------------------------------

    -- Formatter pattern. JSON_ENABLED replaces this format.
    PATTERN = '[%m/%d/%C %H:%M:%S:%e][%n][%l] %v (%!:%#)',
    JSON_ENABLED = false,

    -- Severity gates. Error and critical messages always log.
    LOG_DEBUG = true,
    LOG_INFO = true,
    LOG_WARNING = true,

    -- --------------------------------
    -- Debug categories
    -- --------------------------------

    DEBUG_PACKETS = false, -- Full packet hex previews can produce large logs.
    DEBUG_LUA = false,
    DEBUG_EVENTS = false,  -- Map event, coroutine, and signal flow.
    DEBUG_IPC = false,     -- World-to-map exchanges.
    DEBUG_SESSIONS = false,
    DEBUG_SOCKETS = false, -- Per-connection accept, disconnect, and error lifecycle.
    DEBUG_SQL = false,     -- Query preparation and result diagnostics.

    -- --------------------------------
    -- SQL timing
    -- --------------------------------

    -- Enables warning and error output at the thresholds below.
    SQL_SLOW_QUERY_LOG_ENABLE = true,

    SQL_SLOW_QUERY_WARNING_TIME = 100, -- Warning threshold in milliseconds.
    SQL_SLOW_QUERY_ERROR_TIME = 250,   -- Error threshold in milliseconds.
}
