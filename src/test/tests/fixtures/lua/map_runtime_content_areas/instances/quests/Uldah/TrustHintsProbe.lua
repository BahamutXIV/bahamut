local contentObject = {}

-- One call of each trust hint method, in a fixed order the test reads back.
function contentObject.onUpdate(player, area, director)
    if not area then return end

    local mobs = area:getMobs()
    area:setTrustArena(10.0, 20.0, 22.0)
    area:setTrustBossRing(10.0)
    area:addTrustHazard('erupt1', 1.0, 2.0, 7.5, 4.0)
    area:addTrustHazardLine('cyclone', 1.0, 2.0, 3.0, 4.0, 5.0, 6.0)
    area:clearTrustHazard('erupt1')
    area:setTrustPriorityTarget(mobs[1], true)
    area:setTrustRetreat(17.0, 10.0)
    area:clearTrustRetreat()
    area:setTrustGather(10.0)
    area:setTrustRecover(7.0)
    area:clearTrustGather()
    area:avoidTrustCommand(27310)
end

return contentObject
