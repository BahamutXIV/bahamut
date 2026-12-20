-----------------------------------
-- NPC: Wellhead Lift Lvl3
-- Actor Class ID: 1090462
-----------------------------------

---@type BahamutActorScript
local entity = {}

local destinations =
{
    [1] = { -116.780, 198.000, 115.700, -2.891, 175 },
    [2] = { -116.780, 222.000, 115.700, 2.850, 209 },
}

function entity.onEventStarted(player, npc)
    -- A held quest's lift step asks first; a declined ask falls back to the floor menu.
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Wellhead_Lift_Lvl3') then
        player:endEvent()
        return
    end

    bahamut.lifts.askFloor(player, 'elevatorAskUldah003', destinations)
    player:endEvent()
end

return entity
