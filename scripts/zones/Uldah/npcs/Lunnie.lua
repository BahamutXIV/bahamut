-----------------------------------
-- NPC: Lunnie
-- Actor Class ID: 1500209
-- Ul'dah airship landing attendant.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.airship.handleExit(player, bahamut.zone.ULDAH_209)
end

return entity
