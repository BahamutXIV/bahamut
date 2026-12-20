-----------------------------------
-- Template: Populace Company Warp
-----------------------------------

local warpNpc =
{ -- [actorId] = {warpIndex, cityId}   -- ()s around name indicate missing NPC + Aethernet
    [bahamut.enpcClass.STORM_PRIVATE_GARDNER] = { 1, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_RICH] = { 2, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_POTTER] = { 3, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_HUNT] = { 4, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_ABEL] = { 5, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_STONE] = { 6, 1 },
    [bahamut.enpcClass.STORM_PRIVATE_HOLT] = { 7, 1 },
    [bahamut.enpcClass.SERPENT_PRIVATE_WHITE] = { 1, 2 },
    [bahamut.enpcClass.SERPENT_PRIVATE_HILL] = { 2, 2 },
    [bahamut.enpcClass.SERPENT_PRIVATE_CARVER] = { 3, 2 },
    [bahamut.enpcClass.SERPENT_PRIVATE_STONE] = { 4, 2 },
    [bahamut.enpcClass.SERPENT_PRIVATE_HOLMES] = { 5, 2 },
    [bahamut.enpcClass.SERPENT_PRIVATE_KIRK] = { 6, 2 },
    [bahamut.enpcClass.FLAME_PRIVATE_NEWTON] = { 1, 3 },
    [bahamut.enpcClass.FLAME_PRIVATE_TANNER] = { 2, 3 },
    [bahamut.enpcClass.FLAME_PRIVATE_MORNING] = { 3, 3 },
    [bahamut.enpcClass.FLAME_PRIVATE_COVEY] = { 4, 3 },
    [bahamut.enpcClass.FLAME_PRIVATE_ALLEN] = { 5, 3 },
    [bahamut.enpcClass.FLAME_PRIVATE_YAR] = { 6, 3 },
}

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local npcId = npc:getActorClassId()
    local city = warpNpc[npcId][2]
    local choice = callClientFunction(player, 'eventAskMainMenu', player, warpNpc[npcId][1])

    -- Empty callbacks can precede the menu's numeric destination reply.
    while choice == nil do
        choice = coroutine.yield('_WAIT_EVENT', player)
    end

    player:endEvent()
    -- xivl-client-scripts: PopulaceCompanyWarp.eventAskMainMenu returns 0 or 1-8.
    if type(choice) == 'number' and choice >= 1 and choice <= 8 and choice % 1 == 0 then
        bahamut.teleport.toAethernet(player, city, choice)
    end
end

return entity
