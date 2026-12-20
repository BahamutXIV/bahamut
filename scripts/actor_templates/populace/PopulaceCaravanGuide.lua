-----------------------------------
-- Template: Populace Caravan Guide
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if player.pendingCaravanCargo > 0 then
        callClientFunction(player, 'caravanGuardReward', player.pendingCaravanCargo, nil,
            player.pendingCaravanCompany, player.gcCurrent, player.pendingCaravanKills, player.pendingCaravanOffset)
        player:claimCaravanReward()
    else
        callClientFunction(player, 'caravanGuardOffer', 1, 3, player.gcCurrent)
    end

    player:endEvent()
end

return entity
