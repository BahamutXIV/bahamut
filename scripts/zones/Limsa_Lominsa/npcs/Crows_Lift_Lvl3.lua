-----------------------------------
-- NPC: Crows Lift Lvl3
-- Actor Class ID: 1290009
-----------------------------------

---@type BahamutActorScript
local entity = {}

local destinations =
{
    [1] = { -447.000, 19.000, 220.000, -1.574, 133 },
    [2] = { -447.000, 40.000, 220.000, -1.574, 133 },
}

function entity.onEventStarted(player, npc)
    bahamut.lifts.askFloor(player, 'elevatorAskLimsa003', destinations)
    player:endEvent()
end

return entity
