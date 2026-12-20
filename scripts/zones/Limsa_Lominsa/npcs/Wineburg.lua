-----------------------------------
-- NPC: Wineburg
-- Actor Class ID: 1500207
-- Limsa Lominsa airship landing attendant.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.airship.handleExit(player, bahamut.zone.LIMSA_LOMINSA)
end

return entity
