-----------------------------------
-- EXAMPLE CONTENT MODULE
-----------------------------------
-- Optional template module. Enable it by listing "example" in modules/init.txt.
-- The entry script runs once at map startup. See modules/README.md.
-----------------------------------

bahamut = bahamut or {}

local example = bahamut.module.new('example')

-----------------------------------
-- Example override
-----------------------------------

-- Uncomment to wrap LogoutCommand's onEventStarted. super(...) calls the base
-- implementation; it stays disabled so this module remains a no-op.
--
-- example:override('commands/client/LogoutCommand.lua', 'onEventStarted', function(player, command, triggerName)
--     print('[example] onEventStarted fired for LogoutCommand')
--     super(player, command, triggerName)
-- end)

return example
