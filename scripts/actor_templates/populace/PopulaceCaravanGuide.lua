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
    local pending = cargo > 0 or player.pendingCaravanSeals > 0
    local company, offset = player.pendingCaravanCompany, player.pendingCaravanOffset
    local kills = player.pendingCaravanKills
    -- Greens alone start no reward lines: cargo 0 reads as nothing delivered.
    if not pending and player.pendingCaravanGreens > 0 then
        player:claimCaravanReward(true)
    end

    -- The line follows the latest run, not the unpaid total.
    if pending then
        cargo = player.pendingCaravanRunCargo
    elseif route then
        -- A claimed player hears the reward lines again: their prompt is the way back. Inferred.
        cargo, company, offset, kills = route.cargo, route.company, route.offset, 4
    else
        callClientFunction(player, 'caravanGuardOffer', 1, 3, player.gcCurrent)
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'caravanGuardReward', cargo, nil, company, player.gcCurrent,
        kills, offset)
    if pending then
        player:claimCaravanReward()
    end

    player:endEvent()
    if route and choice == 1 then
        getWorldManager():warpToPublicArea(player, route.x, route.y, route.z, route.rot)
    end
end

return entity
