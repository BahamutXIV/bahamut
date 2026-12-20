-----------------------------------
-- Raging Strike II
-----------------------------------

---@type BahamutStatusScript
local effectObject = {}

function effectObject.onHit(effect, attacker, defender, skill, action, actionContainer)
    if skill.id == bahamut.action.LIGHT_SHOT then
        if effect.getTier() < 3 then
            effect.setTier(effect.getTier() + 1)
        end
    end
end

return effectObject
