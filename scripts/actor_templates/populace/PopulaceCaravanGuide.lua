-----------------------------------
-- Template: Populace Caravan Guide
-----------------------------------

---@type BahamutActorScript
local entity = {}

require('globals/caravan')

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local private = player:getPrivateArea()
    local route = private and private.name == bahamut.caravan.areaName and
        bahamut.caravan.routeForZone(player:getZoneId())
    local cargo = player.pendingCaravanCargo
    local company, offset = player.pendingCaravanCompany, player.pendingCaravanOffset
    local kills = player.pendingCaravanKills
    -- A claimed player hears the reward lines again: their prompt is the way back. Inferred.
    if route and cargo == 0 then
        cargo, company, offset, kills = route.cargo, route.company, route.offset, 4
    end

    if cargo == 0 then
        callClientFunction(player, 'caravanGuardOffer', 1, 3, player.gcCurrent)
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'caravanGuardReward', cargo, nil, company, player.gcCurrent,
        kills, offset)
    if player.pendingCaravanCargo > 0 then
        player:claimCaravanReward()
    end

    player:endEvent()
    if route and choice == 1 then
        getWorldManager():warpToPublicArea(player, route.x, route.y, route.z, route.rot)
    end
end

return entity
