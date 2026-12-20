-----------------------------------
-- NPC: Crows Lift Lvl2
-- Actor Class ID: 1290008
-----------------------------------

---@type BahamutActorScript
local entity = {}

local destinations =
{
    [1] = { -447.000, 19.000, 220.000, -1.574, 133 },
    [2] = { -458.000, 92.000, 175.000, -0.383, 133 },
}

function entity.onEventStarted(player, npc)
    bahamut.lifts.askFloor(player, 'elevatorAskLimsa002', destinations)
    player:endEvent()
end

return entity
