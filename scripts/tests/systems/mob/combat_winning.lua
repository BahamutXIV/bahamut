-----------------------------------
-- Spec: Mob Combat Winning
-----------------------------------

describe('Mob combat e2e (winning path)', function()
    local combatDelayMs = 4200
    local mobId = 7001
    local attackerSessionId = 0x100
    local classId = 1003
    local homeX = 0.000
    local homeY = 0.000
    local homeZ = 0.000

    it('player kills mob: mob transitions Engaged -> Dead and stops swinging', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(attackerSessionId)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
                combatDelayMs = combatDelayMs,
                hp = 100,
                hpMax = 100,
            })

        app:damageMob(mobId, attackerSessionId, 30)
        app:advanceMobTick(0)
        assert(app:mobAIState(mobId) == 'Engaged',
            'mob should be Engaged after damage + tick')

        local firstSwing = app:advanceMobTickAt(mobId, combatDelayMs)
        assert(firstSwing >= 1, 'mob should swing after cooldown elapses')

        app:damageMob(mobId, attackerSessionId, 80)
        assert(app:mobAIState(mobId) == 'Dead',
            'overkill damage should put the mob in Dead (got '
            .. tostring(app:mobAIState(mobId)) .. ')')

        local postDeathSwing = app:advanceMobTickAt(
            mobId, combatDelayMs * 3)
        assert(postDeathSwing == 0,
            'dead mob should not emit further swings (got '
            .. tostring(postDeathSwing) .. ' sends)')
    end)

    it('full combat lifecycle: spawn -> Roam -> damaged -> Aggro -> Engaged -> swing -> killed', function()
        local app = bahamut.test.newApplication()
        -- Market Wards disables navmesh loading for the synthetic combat position.
        local zoneId = 134
        local player = app:newPlayer({ sessionId = attackerSessionId, zoneId = zoneId })
        local loginResult = player:login()
        assert(loginResult.succeeded, 'login should succeed')

        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 1.0,
                zoneId = zoneId,
                combatDelayMs = combatDelayMs,
                hp = 150,
                hpMax = 150,
            })

        app:advanceMobTick(0)
        assert(app:mobAIState(mobId) == 'Roam',
            'idle mob with roam radius should land in Roam (got '
            .. tostring(app:mobAIState(mobId)) .. ')')

        app:damageMob(mobId, attackerSessionId, 40)
        assert(app:mobAIState(mobId) == 'Aggro',
            'damage should transition to Aggro')

        app:advanceMobTick(1000)
        assert(app:mobAIState(mobId) == 'Engaged',
            'tick after Aggro should promote to Engaged')

        app:reseedRandomForTesting(1)
        local hpBeforeSwing = player.hp
        local sends = app:advanceMobTickAt(mobId, combatDelayMs + 1000)
        assert(sends >= 1, 'Engaged mob should swing after cooldown')
        local landed = player.hp < hpBeforeSwing
        for attempt = 2, 10 do
            if landed then
                break
            end

            app:advanceMobTickAt(
                mobId, combatDelayMs * attempt + 1000)
            landed = player.hp < hpBeforeSwing
        end

        assert(landed,
            'the in-range mob should land a swing on the player within '
            .. '10 cooldown windows (got ' .. tostring(player.hp)
            .. ' from ' .. tostring(hpBeforeSwing) .. ')')

        app:damageMob(mobId, attackerSessionId, 120)
        assert(app:mobAIState(mobId) == 'Dead',
            'killing blow should land Dead state')
        assert(app:mobTarget(mobId) == 0,
            'death should clear the enmity list')
    end)
end)
