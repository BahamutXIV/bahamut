-----------------------------------
-- Template: Populace Caravan Manager
-----------------------------------

---@type BahamutActorScript
local entity = {}

require('globals/caravan')

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local route = bahamut.caravan.routes[npc.actorClassId]
    if not route then
        player:endEvent()
        return
    end

    local private = player:getPrivateArea()
    if private and private.name == bahamut.caravan.areaName then
        local director = player:getDirector(bahamut.caravan.directorPath)
        local state = director and bahamut.caravan.getDirectorRun(director)
        if state and not state.outcome and state.ownerId == player.actorId then
            local choice = callClientFunction(player, 'caravanGuardCancel', nil, player.gcCurrent)
            if choice == 1 then
                player:endEvent()
                player:getZone():contentFailed()
                return
            end
        end

        player:endEvent()
        return
    end

    -- Greens a full bag refused; any company may collect them here.
    if player.pendingCaravanGreens > 0 then
        player:claimCaravanReward(true)
    end

    if player.gcCurrent ~= route.company then
        callClientFunction(player, 'caravanGuardOther', route.company)
        player:endEvent()
        return
    end

    -- Signup choices, level and party cap.
    local choice = callClientFunction(player, 'caravanGuardEntry', route.company, true,
        route.offset, route.difficulty, player.gcCurrent, 8, 25)
    if choice == 1 or choice == 3 then
        if player:getClassLevel() >= 25 and bahamut.caravan.start(player, npc) then
            return
        end

        callClientFunction(player, 'caravanGuardJoinNG', nil, 8, player.gcCurrent)
    else
        callClientFunction(player, 'caravanGuardCancel', nil, player.gcCurrent)
    end

    player:endEvent()
end

return entity
