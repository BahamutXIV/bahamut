-----------------------------------
-- NPC: Wellhead Lift Lvl2
-- Actor Class IDs: 1090461, 1290023
-----------------------------------

---@type BahamutActorScript
local entity = {}

local destinations =
{
    [1] = { -116.780, 198.000, 115.700, -2.891, 175 },
    [2] = { -121.600, 269.800, 135.280, -0.268, 209 },
}

function entity.onEventStarted(player, npc)
    -- A held quest's lift step asks first; a declined ask falls back to the floor menu.
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Wellhead_Lift_Lvl2') then
        player:endEvent()
        return
    end

    bahamut.lifts.askFloor(player, 'elevatorAskUldah002', destinations)
    player:endEvent()
end

return entity
