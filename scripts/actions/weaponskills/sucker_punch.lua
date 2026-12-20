-----------------------------------
-- Weaponskill: Sucker Punch
-- Command ID: 27117
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.classUtils.pugilist.useSuckerPunch(caster, target, params, action, actionContainer)
end

return weaponskillObject
