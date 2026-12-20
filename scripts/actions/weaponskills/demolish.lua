-----------------------------------
-- Weaponskill: Demolish
-- Command ID: 27115
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.classUtils.pugilist.useDemolish(caster, target, params, action, actionContainer)
end

return weaponskillObject
