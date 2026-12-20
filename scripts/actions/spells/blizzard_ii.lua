-----------------------------------
-- Spell: Blizzard II
-- Command ID: 28938
-----------------------------------

---@type BahamutSpellScript
local spellObject = {}

-- Only a hostile mob takes this leaf, at its foe. A player keeps the generic path.
spellObject.hostileMobOnly = true

function spellObject.onSpellCast(caster, target, params, action, actionContainer)
    -- The client magnitude is 600. The shared row keeps the player's 100.
    params.basePotency = params.basePotency * 6
    bahamut.actions.potencyHit(caster, target, params, action, actionContainer)
end

return spellObject
