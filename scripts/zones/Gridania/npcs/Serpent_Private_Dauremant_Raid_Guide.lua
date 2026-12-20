-----------------------------------
-- NPC: Serpent Private Dauremant Raid Guide
-- Actor Class ID: 1002091
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.init(npc)
    return false, false, 0, 0, 0x1eb, 0x2
end

function entity.onEventStarted(player, npc)
    callClientFunction(player, 'askEnterInstanceRaid', 16)
    player:endEvent()
end

return entity
