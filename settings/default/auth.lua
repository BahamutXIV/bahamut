-----------------------------------
-- AUTH SERVER SETTINGS
-----------------------------------
-- Settings are attached to bahamut.settings and available to C++ and Lua.
--
-- Account creation, login limits, and auditing. See docs/server/auth.md.
-- Local overrides: settings/auth.lua (ignored).
-----------------------------------

bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.auth =
{
    -- --------------------------------
    -- Account policy
    -- --------------------------------

    ACCOUNT_CREATION = true, -- False rejects POST /api/v1/accounts with 500 server_error.

    -- --------------------------------
    -- Login limits
    -- --------------------------------

    PER_IP_REGISTER_HOUR = 5, -- Registration attempts per IP per hour.
    PER_IP_LOGIN_MINUTE = 10, -- Login attempts per IP per minute.

    -- Failed attempts per username within PER_USERNAME_FAIL_WINDOW_MIN.
    PER_USERNAME_FAIL_THRESHOLD = 5,
    PER_USERNAME_FAIL_WINDOW_MIN = 15,
    LOCKOUT_WINDOW_MIN = 15,

    -- --------------------------------
    -- Audit
    -- --------------------------------

    LOG_USER_IP = false, -- True writes account_ip_record rows.
}
