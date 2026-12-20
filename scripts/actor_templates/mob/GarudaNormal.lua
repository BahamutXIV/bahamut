-----------------------------------
-- Template: Garuda Normal
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Garuda and her wind columns (2209501, 2209516). No capture of the fight:
-- the init tail is IfritNormal's [DESIGN].
entity.init = function(npc)
    return true, true, 10, 3, 1, false, false, false, false, false, true, true, false, 0
end

return entity
