-----------------------------------
-- Spec: Mob Combat Revive
-----------------------------------

describe('Revive flow after a mob KO', function()
    local combatDelayMs = 4200
    local mobId = 7003
    local playerSessionId = 0x100
    local classId = 1003
    local homeX = 0.000
    local homeY = 0.000
    local homeZ = 0.000

    local maxSwingAttempts = 10
    local attackSeed = 1

    local function swingUntilKO(app, mobActorId, player)
        -- Fixed host-local rolls make the KO precondition independent of production entropy.
        app:reseedRandomForTesting(attackSeed)
        for attempt = 1, maxSwingAttempts do
            app:advanceMobTickAt(mobActorId, combatDelayMs * attempt)
            if player.lifeState == 'KO' then
                return true
            end
        end

        return false
    end

    it('revive clears KO and restores HP after a fatal mob swing', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = playerSessionId, level = 1 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:setHP(8)

        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
                combatDelayMs = combatDelayMs,
                hp = 1000,
                hpMax = 1000,
            })

        app:damageMob(mobId, playerSessionId, 30)
        assert(swingUntilKO(app, mobId, player),
            'precondition: mob swing should KO the player')

        local reviveResult = player:revive()
        assert(reviveResult.succeeded,
            'revive should succeed on a KO player (error='
            .. reviveResult.errorName .. ')')
        assert(player.lifeState == 'Normal',
            'revive should restore Normal life state (got '
            .. tostring(player.lifeState) .. ')')
        assert(player.hp == player.hpMax,
            'revive should restore HP to hpMax (got '
            .. tostring(player.hp) .. '/' .. tostring(player.hpMax) .. ')')
        assert(player.deathTimerMs == 0,
            'revive should clear the death timer')
        assert(#reviveResult.clientSends >= 1,
            'revive should emit at least one wire packet (got '
            .. tostring(#reviveResult.clientSends) .. ')')
    end)

    it('revive on a Normal player is a silent no-op', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(playerSessionId)
        assert(player:login().succeeded)

        player:setHP(75)
        local hpBefore = player.hp

        local reviveResult = player:revive()
        assert(reviveResult.succeeded,
            'revive on a Normal player should succeed')
        assert(#reviveResult.clientSends == 0,
            'revive on a Normal player should not emit wire packets')
        assert(player.hp == hpBefore,
            'revive on a Normal player should not change HP')
        assert(player.lifeState == 'Normal',
            'life state should stay Normal')
    end)

    it('Return refuses a swing at the old mob while transfer is pending', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = playerSessionId, level = 1 })
        assert(player:login().succeeded)

        player:setHP(8)

        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
                combatDelayMs = combatDelayMs,
                hp = 1000,
                hpMax = 1000,
            })
        app:damageMob(mobId, playerSessionId, 30)
        assert(swingUntilKO(app, mobId, player), 'precondition: player KO')

        local reviveResult = player:revive()
        assert(reviveResult.succeeded)
        assert(player.lifeState == 'Normal',
            'Return should restore Normal life state before re-engaging')
        assert(player.hp == player.hpMax,
            'Return should restore full HP before re-engaging')

        local engageResult = player:engage(mobId)
        assert(engageResult.succeeded,
            'revived player should be able to engage again')

        -- Return has applied the homepoint coordinates and queued the transfer.
        -- The old mob remains beyond reach and the allowed height difference.
        local tpBefore = player.tp
        local positionBefore = app:mobPosition(mobId)
        local tickResult = player:advanceActionTick(combatDelayMs + 1000)
        assert(tickResult.succeeded,
            'TickBattleCommandsAt should succeed for a revived player')
        assert(#tickResult.clientSends == 0,
            'Return should refuse a swing at the old mob (got '
            .. tostring(#tickResult.clientSends) .. ' sends)')
        assert(player.tp == tpBefore,
            'the refused swing should not grant TP')
        local positionAfter = app:mobPosition(mobId)
        assert(positionAfter.x == positionBefore.x
            and positionAfter.y == positionBefore.y
            and positionAfter.z == positionBefore.z
            and positionAfter.rotation == positionBefore.rotation,
            'the refused swing should leave the old mob in place')
    end)
end)
