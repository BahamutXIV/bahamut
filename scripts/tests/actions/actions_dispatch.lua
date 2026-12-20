-----------------------------------
-- Spec: Action Dispatch
-- Production end-to-end coverage for scripted battle commands: the
-- registered script owns the resolution through onBattleCommand and
-- the startup action runtime.
-----------------------------------

describe('action production dispatch', function()
    local targetActorId = 0x100B0001
    local provokeCommandId = 27180
    local thunderCommandId = 27313
    local secondWindCommandId = 27100

    setup(function()
        dofile('scripts/enum/action.lua')
        dofile('scripts/enum/class_name.lua')
    end)

    local function registerTargetMob(app)
        app:registerMob(
            {
                actorId = targetActorId,
                classId = 2205403,
                hp = 1000,
                hpMax = 1000,
            })
    end

    local function bootPlayer(mainSkill)
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, mainSkill = mainSkill, level = 17 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')
        registerTargetMob(app)
        local engageResult = player:engage(targetActorId)
        assert(engageResult.succeeded,
            'pre-test engage should succeed (error=' .. engageResult.errorName .. ')')
        local flushResult = player:advanceActionTick(50)
        assert(flushResult.succeeded,
            'pre-test swing flush should succeed (error=' .. flushResult.errorName .. ')')
        return app, player
    end

    local function sawOpcode(sends, opcode)
        for i = 1, #sends do
            if sends[i].opcode == opcode then
                return true
            end
        end

        return false
    end

    it('Provoke resolves visually with no damage row', function()
        local app, player = bootPlayer(bahamut.classId.MRD)
        player:registerBattleCommand(
            provokeCommandId, bahamut.commandType.ABILITY, 'actions/abilities/provoke')

        local castResult = player:castBattleCommand(provokeCommandId, targetActorId)
        assert(castResult.succeeded,
            'Provoke cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(2100)
        assert(tickResult.succeeded,
            'Provoke resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        assert(sawOpcode(tickResult.clientSends, 0x013C),
            'Provoke resolve should ship the animation-only CommandResultX00')
    end)

    it('Thunder ships a damage row through its script', function()
        local app, player = bootPlayer(bahamut.classId.THM)
        player:registerBattleCommand(
            thunderCommandId, bahamut.commandType.SPELL, 'actions/spells/thunder', 100, 0)

        local castResult = player:castBattleCommand(thunderCommandId, targetActorId)
        assert(castResult.succeeded,
            'Thunder cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(2600)
        assert(tickResult.succeeded,
            'Thunder resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        assert(sawOpcode(tickResult.clientSends, 0x0139),
            'Thunder resolve should ship a CommandResultX01 hit row')
    end)

    it('Second Wind heals the caster instead of hitting the lock', function()
        local app, player = bootPlayer(bahamut.classId.PUG)
        player:registerBattleCommand(
            secondWindCommandId, bahamut.commandType.ABILITY,
            'actions/abilities/second_wind', 100, 31)

        player:setHP(100)
        assert(player.hp == 100, 'pre-test wound should stick')

        local castResult = player:castBattleCommand(secondWindCommandId, targetActorId)
        assert(castResult.succeeded,
            'Second Wind cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(2100)
        assert(tickResult.succeeded,
            'Second Wind resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        assert(player.hp > 100,
            'Second Wind should heal its caster, got hp ' .. tostring(player.hp))
        assert(sawOpcode(tickResult.clientSends, 0x0139),
            'Second Wind resolve should ship a CommandResultX01 heal row')
    end)
end)
