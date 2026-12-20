-----------------------------------
-- Spell: Shadowsear
-- Command ID: 28622
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    -- The client magnitude is 2000. The shared row keeps the player's 100.
    params.basePotency = params.basePotency * 20
    -- Potency rises to double as the target's HP exceeds the caster's by up to
    -- the caster's maximum HP.
    local ratio = math.min(1, math.max(0, target.hp - caster.hp) / math.max(1, caster.hpMax))
    action.amount = math.floor(params.basePotency * (1 + ratio))

    action.doAction(caster, target, params, actionContainer)
end

return spellObject
