-----------------------------------
-- Spec: GM Dispatch Integration
-----------------------------------

describe('GM dispatcher chat integration (chat -> dispatch -> audit_gm)', function()
    local fixtureRoot = 'src/test/tests/fixtures/lua/gm_dispatch'
    local sessionId = 0x100
    local auditThreshold = 2

    it('runs onTrigger and records exactly one audit_gm insert for an allowed gm', function()
        local app = bahamut.test.newApplication()
        app:useScriptsRoot(fixtureRoot)

        local priorThreshold = app:auditGmCmdThreshold()
        app:setAuditGmCmdThreshold(auditThreshold)

        -- Restore the process-global threshold even after an assertion failure.
        local ok, err = pcall(function()
            local player = app:newPlayer({ sessionId = sessionId, gmLevel = 2 })
            local loginResult = player:login()
            assert(loginResult.succeeded,
                'gm dispatch integration login should succeed (error=' .. loginResult.errorName .. ')')

            local chatResult = player:sendChat('!good_cmd 7 target')

            assert(chatResult.succeeded,
                'gm dispatch integration chat should process (error=' .. chatResult.errorName .. ')')

            local argc = app:luaGlobalNumber('gmDispatchArgc')
            local size = app:luaGlobalString('gmDispatchSize')
            assert(argc == 7,
                'dispatched onTrigger should receive the parsed integer arg, got ' .. tostring(argc))
            assert(size == 'target',
                'dispatched onTrigger should receive the parsed string arg, got ' .. tostring(size))

            assert(app:auditGmInsertCount() == 1,
                'audited allowed command should insert exactly one audit_gm row, got '
                .. tostring(app:auditGmInsertCount()))
            assert(app:auditGmInsertGmName(0) == 'Aldric',
                'audit insert should bind the gm character name, got '
                .. tostring(app:auditGmInsertGmName(0)))
            assert(app:auditGmInsertCommand(0) == 'good_cmd',
                'audit insert should bind the command name, got '
                .. tostring(app:auditGmInsertCommand(0)))
            assert(app:auditGmInsertFullString(0) == '!good_cmd 7 target',
                'audit insert should bind the raw command line, got '
                .. tostring(app:auditGmInsertFullString(0)))
        end)

        app:setAuditGmCmdThreshold(priorThreshold)

        if not ok then
            error(err, 0)
        end
    end)

    it('denies a below-threshold gm without dispatching or auditing', function()
        local app = bahamut.test.newApplication()
        app:useScriptsRoot(fixtureRoot)

        local priorThreshold = app:auditGmCmdThreshold()
        app:setAuditGmCmdThreshold(auditThreshold)

        -- Restore the process-global threshold even after an assertion failure.
        local ok, err = pcall(function()
            local player = app:newPlayer({ sessionId = sessionId, gmLevel = 1 })
            local loginResult = player:login()
            assert(loginResult.succeeded,
                'gm dispatch integration denial login should succeed (error=' .. loginResult.errorName .. ')')

            local chatResult = player:sendChat('!good_cmd 7 target')

            assert(chatResult.succeeded,
                'gm dispatch integration denial chat should process (error=' .. chatResult.errorName .. ')')
            assert(app:luaGlobalNumber('gmDispatchArgc') == nil,
                'below-threshold gm should never call onTrigger')
            assert(app:auditGmInsertCount() == 0,
                'below-threshold gm command should not audit, got '
                .. tostring(app:auditGmInsertCount()))
        end)

        app:setAuditGmCmdThreshold(priorThreshold)

        if not ok then
            error(err, 0)
        end
    end)
end)
