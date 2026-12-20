-----------------------------------
-- Spec: Mob Roam
-----------------------------------

describe('Mob roam AI', function()
    dofile('scripts/utils/utils.lua')

    local roamStepMs = 5000
    local actorId = 7001
    local classId = 1003
    local homeX = 100.000
    local homeY = 0.000
    local homeZ = -50.000
    local radius = 10.0
    -- Market Wards disables navmesh loading, keeping synthetic coordinates independent of local assets.
    local zoneId = 134

    it('idle mob with zero roam radius stays at home position', function()
        local app = bahamut.test.newApplication()
        app:registerMob(
            {
                actorId = actorId,
                classId = classId,
                zoneId = zoneId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
            })

        app:advanceMobTick(0)
        app:advanceMobTick(roamStepMs)
        app:advanceMobTick(roamStepMs * 2)

        local pos = app:mobPosition(actorId)
        assert(pos ~= nil, 'mob should be registered')
        assert(pos.x == homeX, 'idle mob x should not drift (got ' .. tostring(pos.x) .. ')')
        assert(pos.z == homeZ, 'idle mob z should not drift (got ' .. tostring(pos.z) .. ')')
    end)

    it('roam selection retains a path destination before movement', function()
        local app = bahamut.test.newApplication()
        app:registerMob(
            {
                actorId = actorId,
                classId = classId,
                zoneId = zoneId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = radius,
            })

        app:advanceMobTick(0)
        local posStep0 = app:mobPosition(actorId)
        assert(posStep0 ~= nil, 'mob should be registered')
        assert(posStep0.x == homeX and posStep0.z == homeZ,
            'selecting a roam destination should not teleport the mob')
        assert(app:mobAIState(actorId) == 'Roam',
            'the selected destination should remain active')

        app:advanceMobTick(roamStepMs)
        local posStep1 = app:mobPosition(actorId)
        assert(posStep1.x == homeX and posStep1.z == homeZ,
            'the first elapsed tick should establish the movement clock')

        app:advanceMobTick(roamStepMs * 2)
        local posStep2 = app:mobPosition(actorId)
        assert(posStep2.x ~= homeX or posStep2.z ~= homeZ,
            'the next elapsed tick should move toward the retained destination')
        assert(bahamut.utils.horizontalDistance(posStep2.x, posStep2.z, homeX, homeZ) <= radius + 0.001,
            'the reached destination should remain within the home radius')
    end)
end)
