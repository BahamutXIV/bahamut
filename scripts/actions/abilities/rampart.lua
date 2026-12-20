-----------------------------------
-- Ability: Rampart
-- Command ID: 27142
-- 190 flat enmity, per affected
-- member already on the enemy's enmity list. A 1.22b guide reports
-- 180 per member.
-- xivl-captures:studies/se-forum-paladin-enmity/derived/paladin-enmity.csv
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

-- The enmity each affected member receives spreads to the mobs listing them.
abilityObject.partyEnmity = true

-- Enhanced Rampart shares the caster-centered circle with current party members.
abilityObject.aoeOverride =
{
    trait = bahamut.trait.ENHANCED_RAMPART,
    shape = bahamut.aoeType.CIRCLE,
    origin = bahamut.aoeOrigin.SELF,
    party = true,
    snapshot = false,
}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.classUtils.gladiator.useRampart(caster, target, params, action, actionContainer)
end

return abilityObject
