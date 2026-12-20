-----------------------------------
-- Mob Skill: Bad Breath
-- Command ID: 23285
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

local statusEffects =
{
    { id = bahamut.statusEffect.PARALYSIS, chance = 0.55, duration = 20, magnitude = 0 },
    { id = bahamut.statusEffect.AMNESIA,   chance = 0.75, duration = 30, magnitude = 0 },
    { id = bahamut.statusEffect.POISON,    chance = 0.85, duration = 30, magnitude = 10 },
    { id = bahamut.statusEffect.BLIND,     chance = 0.70, duration = 30, magnitude = 20 },
    { id = bahamut.statusEffect.HEAVY,     chance = 0.75, duration = 30, magnitude = 0 },
    { id = bahamut.statusEffect.SLOW,      chance = 0.65, duration = 30, magnitude = 0 },
}

function mobskillObject.onMobWeaponSkill(caster, target, params, action, actionContainer)
    action.amount = params.basePotency
    action.doAction(caster, target, params, actionContainer)
    if not action.hasLanded() or target.statusEffects == nil then
        return
    end

    local levelDelta = params.sourceLevel - params.targetLevel
    for _, effect in ipairs(statusEffects) do
        local chance = bahamut.utils.clamp(effect.chance + 0.04 * levelDelta, 0.10, 0.95)
        if params.sourceIsNotorious == true then
            chance = bahamut.utils.clamp(1.0 - ((1.0 - chance) * 0.5), 0.10, 0.98)
        end

        if math.random() <= chance then
            target.statusEffects.addStatusEffect(
                effect.id, 0, effect.magnitude, effect.duration, 0)
        end
    end
end

return mobskillObject
