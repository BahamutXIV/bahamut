-----------------------------------
-- Spec: Mob Aggro
-----------------------------------

describe('Mob aggro on damage', function()
    local roamStepMs = 5000
    local mobId = 7001
    local attackerId = 0x100
    local classId = 1003
    local homeX = 100.000
    local homeY = 0.000
    local homeZ = -50.000
    local radius = 10.0
    -- Market Wards disables navmesh loading for these synthetic positions.
    local zoneId = 134

    it('damage transitions a roaming mob to Aggro and sets target to attacker', function()
        local app = bahamut.test.newApplication()
        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                zoneId = zoneId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = radius,
                hp = 500,
                hpMax = 500,
            })

        app:advanceMobTick(0)
        assert(app:mobAIState(mobId) == 'Roam',
            'mob with roamRadius should land in Roam on first tick (got '
            .. tostring(app:mobAIState(mobId)) .. ')')

        app:damageMob(mobId, attackerId, 50)

        assert(app:mobAIState(mobId) == 'Aggro',
            'damage should transition the mob to Aggro (got '
            .. tostring(app:mobAIState(mobId)) .. ')')
        assert(app:mobTarget(mobId) == attackerId,
            'top enmity target should be the attacker (got '
            .. tostring(app:mobTarget(mobId)) .. ')')
    end)

    it('an aggroed mob does not drift; ticks promote Aggro -> Engaged', function()
        local app = bahamut.test.newApplication()
        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = radius,
                hp = 500,
                hpMax = 500,
            })

        app:advanceMobTick(0)
        app:damageMob(mobId, attackerId, 50)
        local posAfterDamage = app:mobPosition(mobId)

        app:advanceMobTick(roamStepMs)
        app:advanceMobTick(roamStepMs * 2)
        local posLater = app:mobPosition(mobId)

        assert(posAfterDamage.x == posLater.x,
            'aggroed mob x should not change across roam-step boundaries')
        assert(posAfterDamage.z == posLater.z,
            'aggroed mob z should not change across roam-step boundaries')
        assert(app:mobAIState(mobId) == 'Engaged',
            'tick after Aggro should promote to Engaged (got '
            .. tostring(app:mobAIState(mobId)) .. ')')
    end)

    it('damage that drops HP to zero transitions to Dead and clears enmity', function()
        local app = bahamut.test.newApplication()
        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
                hp = 50,
                hpMax = 50,
            })

        app:damageMob(mobId, attackerId, 200)

        assert(app:mobAIState(mobId) == 'Dead',
            'overkill damage should put the mob in Dead (got '
            .. tostring(app:mobAIState(mobId)) .. ')')
        assert(app:mobTarget(mobId) == 0,
            'death should clear the enmity list (top target should be 0)')
    end)
end)
