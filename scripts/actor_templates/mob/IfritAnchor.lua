-----------------------------------
-- Template: Ifrit Anchor (infernal nail)
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Retail sends the nails' init without the trailing pair Ifrit's actors set (enter_ifrit.xiv).
entity.init = function(npc)
    return true, true, 10, 0, 1, true, false, false, false, false, false, false, false, 0
end

return entity
