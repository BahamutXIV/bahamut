-----------------------------------
-- NPC: Faezbroes
-- Actor Class ID: 1500003
-- Limsa Lominsa airship boarding attendant.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.airship.handleEntry(player, npc)
end

return entity
