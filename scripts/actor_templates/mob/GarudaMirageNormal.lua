-----------------------------------
-- Template: Garuda Mirage Normal
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Suparna and Chirada (2209514, 2209515). No capture of the fight: the init
-- tail is IfritNormal's [DESIGN].
entity.init = function(npc)
    return true, true, 10, 3, 1, false, false, false, false, false, true, true, false, 0
end

return entity
