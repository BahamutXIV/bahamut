-----------------------------------
-- Template: Object Event Door
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Where a door no quest holds moves the player once the move question is
-- answered yes. A door with no route keeps the bare ask.
local solar = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
local officeHall = { x = -142.750, y = 1.000, z = -160.000, rot = -1.600 }

-- Keyed on the spawn unique id: the Sands and ward copies share one layout.
local doorRoutes =
{
    Merchward_Exit_Door = { zone = bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT },
    Man206_Ws_Exit_Door = { zone = bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT },
    Man300_Pw_Exit_Door = { zone = bahamut.teleport.id.GRIDANIA_MARKET_WARD_EXIT },
    Man300_Pw2_Exit_Door = { zone = bahamut.teleport.id.GRIDANIA_MARKET_WARD_EXIT },
    Man300_Ws_Exit_Door = { zone = bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT },
    Merchward_Office_W_Door = { walk = solar },
    Man206_Ws_Office_W_Door = { walk = solar },
    Man300_Pw_Office_W_Door = { walk = solar },
    Man300_Pw2_Office_W_Door = { walk = solar },
    Man300_Ws_Office_W_Door = { walk = solar },
    Merchward_Office_E_Door = { walk = officeHall },
    Man206_Ws_Office_E_Door = { walk = officeHall },
    Man300_Pw_Office_E_Door = { walk = officeHall },
    Man300_Pw2_Office_E_Door = { walk = officeHall },
    Man300_Ws_Office_E_Door = { walk = officeHall },
}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local choice = callClientFunction(player, 'eventDoorMoveAsk')
    local route = doorRoutes[npc.actorName]
    player:endEvent()
    if choice ~= 1 or route == nil then
        return
    end

    if route.zone ~= nil then
        bahamut.teleport.to(player, route.zone, bahamut.spawn.NO_ANIM)
    else
        local destination = route.walk
        getWorldManager():warpToPosition(player, destination.x, destination.y, destination.z, destination.rot)
    end
end

return entity
