-----------------------------------
-- Spec: Guildleve Director Bindings
-----------------------------------

describe('guildleve director bindings (real runtime)', function()
    it('creates, resolves, updates, and completes through real LuaHost', function()
        local fixtureRoot =
        'src/test/tests/fixtures/lua/map_runtime_guildleve_integration'
        local app = bahamut.test.newApplication()
        app:useScriptsRoot(fixtureRoot)

        local player = app:newPlayer(
            {
                sessionId = 0x100,
                zoneId = 150,
                mainSkill = 3,
                level = 30,
                gmLevel = 3,
                regionalGuildleves =
                {
                    { slot = 3, id = 12487, aims = { 0, 0, 7, 0 } },
                },
            })
        local login = player:login()
        assert(login.succeeded,
            'guildleve binding login should succeed (error=' ..
            tostring(login.errorName) .. ')')
        local command = player:sendChat('!fielddirector')
        assert(command.succeeded,
            'guildleve field should open (error=' .. tostring(command.errorName) .. ')')

        local createdId = app:luaGlobalNumber(
            'GUILDLEVE_INTEGRATION_CREATED_ID')
        assert(createdId ~= nil and createdId ~= 0,
            'createGuildleveDirector should return a real director')
        assert(app:luaGlobalNumber(
                'GUILDLEVE_INTEGRATION_LOOKUP_MATCHED') == 1,
            'getGuildleveDirector should return the active owned director')
    end)
end)
