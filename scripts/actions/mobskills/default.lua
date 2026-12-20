-----------------------------------
-- Mob Skill Default
-- Resolves catalog potency through the shared battle action path.
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    if params.actionType == bahamut.actionType.STATUS then
        action.doActionNoDamage(caster, target, params, actionContainer)
        action.tryStatus(caster, target, params, actionContainer, true)
        return
    end

    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return mobskillObject
