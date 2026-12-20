-----------------------------------
-- Template: Garuda Feather
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- The Razor and Satin Plumes (2209510, 2209512). No capture of the fight: the
-- init tail is IfritDummy's [DESIGN].
entity.init = function(npc)
    return true, true, 10, 0, 1, true, false, false, false, false, true, true, false, 0
end

return entity
