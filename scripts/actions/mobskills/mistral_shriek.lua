-----------------------------------
-- Mob Skill: Mistral Shriek
-- Command ID: 23541
-- Garuda or a mirage shrieks, striking everyone within 22 yalms.
-----------------------------------

require('instances/quests/The_Howling_Eye/garuda')

---@type BahamutMobskillScript
local mobskillObject = {}

-- Wind magic [CL]; the catalog potency is the sheet's own magnitude [CL], times the
-- version's scale. The knockback is not sent.
function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = bahamut.garuda.magnitude(caster, params, 'shriek')
    action.doAction(caster, target, params, actionContainer)
end

return mobskillObject
