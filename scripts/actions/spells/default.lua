-----------------------------------
-- Magic Default Handler
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHitAndStatus(caster, target, params, action, actionContainer)
end
return spellObject
