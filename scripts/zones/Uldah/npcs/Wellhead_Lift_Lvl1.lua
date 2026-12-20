-----------------------------------
-- NPC: Wellhead Lift Lvl1
-- Actor Class ID: 1090460
-----------------------------------

---@type BahamutActorScript
local entity = {}

local destinations =
{
    [1] = { -116.780, 222.000, 115.700, 2.850, 209 },
    [2] = { -121.600, 269.800, 135.280, -0.268, 209 },
}

function entity.onEventStarted(player, npc)
    -- A held quest's lift step asks first; a declined ask falls back to the floor menu.
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Wellhead_Lift_Lvl1') then
        player:endEvent()
        return
    end

    bahamut.lifts.askFloor(player, 'elevatorAskUldah001', destinations)
    player:endEvent()
end

return entity
