-----------------------------------
-- Weaponskill: Quick Nock
-- Command ID: 27231
-- The combo hits five times at 0.5 of the opener each, 0.625 of the cone hit.
-- The native fan-out narrows the combo to the primary target.
-----------------------------------

---@type BahamutWeaponskillScript
local weaponskillObject = {}

-- A combo replaces the caster-centered cone with the primary target alone.
weaponskillObject.aoeOverride =
{
    onCombo = true,
    shape = bahamut.aoeType.NONE,
    origin = bahamut.aoeOrigin.SELF,
}

function weaponskillObject.onCombo(caster, target, params)
    params.numHits = 5
    params.basePotency = params.basePotency * 0.625
end

function weaponskillObject.onUseWeaponSkill(caster, target, params, action, actionContainer)
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return weaponskillObject
