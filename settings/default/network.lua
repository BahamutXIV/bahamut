-----------------------------------
-- NETWORK SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Database access, service listeners, and world-to-map IPC.
-- Local overrides: settings/network.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.network =
{
    -- --------------------------------
    -- Database
    -- --------------------------------

    -- Local development credentials only. Override them on any reachable server.
    SQL_HOST = '127.0.0.1',
    SQL_PORT = 3306, -- TCP port from 1 through 65535.
    SQL_LOGIN = 'root',
    SQL_PASSWORD = 'root',
    SQL_DATABASE = 'bahamutdb', -- Schema name must use identifier characters only.

    SQL_QUERY_RETRY_COUNT = 1,  -- Reconnect-and-retry attempts after connection loss.

    -- --------------------------------
    -- Client listeners
    -- --------------------------------

    -- Auth HTTP API.
    AUTH_BIND_HOST = '127.0.0.1',
    AUTH_BIND_PORT = 8080,

    -- Lobby client listener.
    LOBBY_BIND_HOST = '127.0.0.1',
    LOBBY_BIND_PORT = 54994,

    -- World client listener.
    WORLD_BIND_HOST = '127.0.0.1',
    WORLD_BIND_PORT = 54992,

    WORLD_SERVER_ID = 1,                 -- Database identity of this world process.

    WORLD_ADMISSION_EXPIRY_SECONDS = 60, -- Lifetime shared by Zone and Chat admission rows, in seconds.

    -- World HTTP health and count-only status API.
    ENABLE_HTTP = false,
    HTTP_HOST = '127.0.0.1',
    HTTP_PORT = 54996,

    -- --------------------------------
    -- World-to-map IPC
    -- --------------------------------

    ZMQ_IP = '127.0.0.1', -- World binds this address and map processes connect to it.
    ZMQ_PORT = 54990,     -- Inter-service port, not a client listener.

    -- Silence from the IPC peer before the association closes, in milliseconds. Clamped to at least 6000.
    IPC_PEER_TIMEOUT_MS = 10000,
}
