-----------------------------------
-- NPC: Hida
-- Actor Class ID: 1500056
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.airship.handleExit(player, bahamut.zone.GRIDANIA)
end

return entity
