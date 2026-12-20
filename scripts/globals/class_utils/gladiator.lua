-----------------------------------
-- Gladiator Class Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.gladiator = bahamut.classUtils.gladiator or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/class_utils/gladiator')

-- Enhanced Flash adds Blind to Flash.
function bahamut.classUtils.gladiator.applyFlashBlind(caster, params)
    if caster.hasTrait(bahamut.trait.ENHANCED_FLASH) then
        params.statusChance = 1
    end
end

function bahamut.classUtils.gladiator.useFlash(caster, target, params, action, actionContainer)
    action.enmity = 380

    if caster.isPlayer ~= false and caster.hasTrait(bahamut.trait.ENHANCED_FLASH) then
        -- Blind (catalog row 27145: status 223007, 10 s) rolls hit and resist
        -- on each dispatched mob; a miss or resist leaves only the enmity.
        -- A selected gladiator mob applies its Blind inside doAction.
        action.doStatusAction(caster, target, params, actionContainer)
    else
        action.doAction(caster, target, params, actionContainer)
    end
end

function bahamut.classUtils.gladiator.useRampart(caster, target, params, action, actionContainer)
    action.enmity = 190

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

-- Sentinel raises Flash enmity x1.2, and Flash enmity is floored.
registration.add('enmity', 30, 'gladiator.flashSentinel', function(enmity, source, params)
    if params.id ~= bahamut.action.FLASH then
        return enmity
    end

    if rules.heldStatus(source, bahamut.statusEffect.SENTINEL) ~= nil then
        enmity = enmity * 1.2
    end

    return math.floor(enmity)
end)

-- A mob's Blind carries its own infliction bonus.
registration.add('statusChanceBonus', 10, 'gladiator.mobBlind', function(caster, statusId)
    if rules.isMobActor(caster) and statusId == bahamut.statusEffect.BLIND and caster.getMod ~= nil then
        return rules.num(caster.getMod(bahamut.modifier.CHANCE_TO_INFLICT_BLIND), 0) * 0.01
    end

    return 0
end)

registration.commit()

return bahamut.classUtils.gladiator
