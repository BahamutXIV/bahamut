-----------------------------------
-- Spec: Combat Command Dispatch
-----------------------------------

describe('combat-command-packet-dispatch integration', function()
    local targetActorId = 0x100B0001
    local whirlwindCommandId = 11001
    local secondWindCommandId = 21001
    local raiseCommandId

    setup(function()
        dofile('scripts/enum/action.lua')
        dofile('scripts/enum/class_name.lua')
        raiseCommandId = bahamut.action.RAISE
    end)

    -- The target must be a live mob: the tick disengages a target that
    -- resolves to nothing instead of swinging at it forever.
    local function registerTargetMob(app)
        app:registerMob(
            {
                actorId = targetActorId,
                classId = 2205403,
                hp = 1000,
                hpMax = 1000,
            })
    end

    -- Production registers a script name only for explicitly supported
    -- onBattleCommand handlers; every other command resolves through the
    -- generic action row, so these registrations carry no script.
    it('weaponskill cast cycle drives the runtime end-to-end', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:registerBattleCommand(whirlwindCommandId, bahamut.commandType.WEAPONSKILL, '')

        registerTargetMob(app)
        local engageResult = player:engage(targetActorId)
        assert(engageResult.succeeded,
            'pre-test engage should succeed (error=' .. engageResult.errorName .. ')')

        local flushResult = player:advanceActionTick(50)
        assert(flushResult.succeeded,
            'pre-test swing flush should succeed (error=' .. flushResult.errorName .. ')')
        player:setTp(1500)

        local castResult = player:castBattleCommand(whirlwindCommandId, targetActorId)
        assert(castResult.succeeded,
            'WS cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(1600)
        assert(tickResult.succeeded,
            'WS resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        local sawCommandResult = false
        for i = 1, #tickResult.clientSends do
            if tickResult.clientSends[i].opcode == 0x0139 then
                sawCommandResult = true
                break
            end
        end

        assert(sawCommandResult,
            'WS resolve should ship a CommandResultX01 hit row (saw '
            .. tostring(#tickResult.clientSends) .. ' packets total)')

        assert(player.tp == 500,
            'WS resolve should consume 1000 TP (1500 -> 500), got ' .. tostring(player.tp))
    end)

    it('ability cast cycle resolves without a TP gate', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:registerBattleCommand(secondWindCommandId, bahamut.commandType.ABILITY, '')

        registerTargetMob(app)
        local engageResult = player:engage(targetActorId)
        assert(engageResult.succeeded,
            'pre-test engage should succeed (error=' .. engageResult.errorName .. ')')

        -- Flush the first auto-attack row before the packet assertion.
        local flushResult = player:advanceActionTick(50)
        assert(flushResult.succeeded,
            'pre-test swing flush should succeed (error=' .. flushResult.errorName .. ')')

        local castResult = player:castBattleCommand(secondWindCommandId, targetActorId)
        assert(castResult.succeeded,
            'ability cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(2100)
        assert(tickResult.succeeded,
            'ability resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        local sawCommandResult = false
        for i = 1, #tickResult.clientSends do
            if tickResult.clientSends[i].opcode == 0x0139 then
                sawCommandResult = true
                break
            end
        end

        assert(sawCommandResult,
            'ability resolve should ship a CommandResultX01 hit row (saw '
            .. tostring(#tickResult.clientSends) .. ' packets total)')
    end)

    it('Raise offers revival to a KO ally before confirmation', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, mainSkill = bahamut.classId.CNJ, level = 18 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:registerBattleCommand(raiseCommandId, bahamut.commandType.SPELL, 'actions/spells/raise')

        registerTargetMob(app)
        local ally = app:newPlayer({ sessionId = 0x101, name = 'Raise Target' })
        assert(ally:login().succeeded, 'Raise target should log in')
        ally:setHP(1)
        app:damageMob(targetActorId, ally.sessionId, 1)
        -- A Lv1 mob lands about one swing in five on the Lv17 ally.
        for attempt = 1, 40 do
            app:advanceMobTickAt(targetActorId, 4200 * attempt)
            if ally.lifeState == 'KO' then
                break
            end
        end

        assert(ally.lifeState == 'KO', 'Raise needs a KO ally')
        local engageResult = player:engage(targetActorId)
        assert(engageResult.succeeded,
            'pre-test engage should succeed (error=' .. engageResult.errorName .. ')')

        local flushResult = player:advanceActionTick(50)
        assert(flushResult.succeeded,
            'pre-test swing flush should succeed (error=' .. flushResult.errorName .. ')')

        local castResult = player:castBattleCommand(raiseCommandId, ally.sessionId)
        assert(castResult.succeeded,
            'magic cast should succeed (error=' .. castResult.errorName .. ')')

        local tickResult = player:advanceActionTick(2600)
        assert(tickResult.succeeded,
            'magic resolve tick should succeed (error=' .. tickResult.errorName .. ')')

        local sawCommandResult = false
        for i = 1, #tickResult.clientSends do
            if tickResult.clientSends[i].opcode == 0x013C then
                sawCommandResult = true
                break
            end
        end

        assert(sawCommandResult,
            'Raise resolve should ship the animation-only CommandResultX00 packet (saw '
            .. tostring(#tickResult.clientSends) .. ' packets total)')
        assert(ally.lifeState == 'KO', 'Raise must wait for the target to accept')
        -- A fresh target's first Raise offer uses variation 40001; answer 1 accepts it.
        local accepted = ally:startEvent(ally.sessionId, 'commandRequest', 0, 0xA0F05EF2,
            { 0x00, 0x00, 0x00, 0x9C, 0x41, 0x00, 0x00, 0x00, 0x00, 0x01, 0x0F })
        assert(accepted.succeeded, 'the current Raise confirmation should succeed')
        assert(ally.lifeState == 'Normal' and ally.hp > 0,
            'accepting Raise should revive its KO ally')
    end)
end)
