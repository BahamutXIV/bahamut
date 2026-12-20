-----------------------------------
-- Spec: Mob Combat Losing
-----------------------------------

describe('Mob combat e2e (losing path)', function()
    local combatDelayMs = 4200
    local mobId = 7002
    local playerSessionId = 0x100
    local classId = 1003
    local homeX = 0.000
    local homeY = 0.000
    local homeZ = 0.000

    local maxSwingAttempts = 10
    local attackSeed = 1

    local function swingUntil(app, mobActorId, predicate)
        -- Fixed host-local rolls keep KO coverage independent of production entropy.
        app:reseedRandomForTesting(attackSeed)
        for attempt = 1, maxSwingAttempts do
            app:advanceMobTickAt(mobActorId, combatDelayMs * attempt)
            if predicate() then
                return true
            end
        end

        return false
    end

    it('mob damage subtracts player HP server-side', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = playerSessionId, level = 1 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        player:setHP(50)
        assert(player.hp == 50, 'baseline HP should be 50')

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
        app:advanceMobTick(0)
        assert(app:mobAIState(mobId) == 'Engaged',
            'mob should engage after player damage')
        assert(player.hp == 50, 'engagement alone should not damage player')

        local landed = swingUntil(app, mobId, function() return player.hp < 50 end)
        assert(landed, 'mob should land a swing within '
            .. maxSwingAttempts .. ' cooldown windows')

        local delta = 50 - player.hp
        -- THM1 has 19 VIT (curve times profile, tribe 2 delta zero); starter
        -- armor supplies 28 Defense. The Lv1 mob base, mitigation and crit
        -- rolls give 2-8 after rounding; a parried swing keeps half.
        assert(delta >= 2 and delta <= 8,
            'one armored landed swing should deal 2-8, got ' .. tostring(delta))
    end)

    it('repeated mob swings drive player HP to 0 and trigger KO', function()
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
        local koed = swingUntil(app, mobId, function() return player.lifeState == 'KO' end)
        assert(koed, 'a landed mitigated swing should KO an 8 HP player within '
            .. maxSwingAttempts .. ' cooldown windows')

        assert(player.hp == 0,
            'killing swing should clamp HP to 0 (got '
            .. tostring(player.hp) .. ')')
        assert(player.lifeState == 'KO',
            'player should be KO after HP=0 (got '
            .. tostring(player.lifeState) .. ')')
        assert(player.deathTimerMs == 60000,
            'KO transition should arm 60s death timer (got '
            .. tostring(player.deathTimerMs) .. ')')
    end)

    it('death timer counts down as TickPlayerKO advances', function()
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
        local koed = swingUntil(app, mobId, function() return player.lifeState == 'KO' end)
        assert(koed, 'precondition: player KO after a landed fatal swing')

        local seedResult = player:advancePlayerKOTick(0)
        assert(seedResult.succeeded, 'first KO tick should succeed')
        assert(player.deathTimerMs == 60000,
            'first KO tick should leave timer at 60000 (seeds clock only)')

        player:advancePlayerKOTick(5000)
        assert(player.deathTimerMs == 55000,
            'after 5s the death timer should read 55000 (got '
            .. tostring(player.deathTimerMs) .. ')')

        player:advancePlayerKOTick(100000)
        assert(player.deathTimerMs == 0,
            'after well over 60s elapsed the death timer should saturate at 0')
        assert(player.lifeState == 'KO',
            'timer reaching 0 should not auto-clear KO because revive is explicit')
    end)

    it("KO'd player cannot swing back via TickBattleCommandsAt", function()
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
        local koed = swingUntil(app, mobId, function() return player.lifeState == 'KO' end)
        assert(koed, 'precondition: player KO')

        local engageResult = player:engage(mobId)
        assert(engageResult.succeeded,
            "engage should succeed on a KO'd player; the block lives in TickBattleCommandsAt")
        local tickResult = player:advanceActionTick(combatDelayMs + 1000)
        assert(tickResult.succeeded,
            'TickBattleCommandsAt should not error for KO state')
        assert(#tickResult.clientSends == 0,
            "KO'd player should not emit any swing packets (got "
            .. tostring(#tickResult.clientSends) .. ')')
    end)
end)
