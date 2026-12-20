-----------------------------------
-- Thaumaturge Class Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.thaumaturge = bahamut.classUtils.thaumaturge or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/class_utils/thaumaturge')

function bahamut.classUtils.thaumaturge.applyThunderCombo(spell)
    if spell.id == 27314 then -- Thundara.
        spell.statusChance = 0
        spell.basePotency = spell.basePotency * 3.5
        spell.recastTimeMs = spell.recastTimeMs / 2
    elseif spell.id == 27315 then -- Thundaga.
        spell.critDamageModifier = 1.5
    end
end

-- Dark Seal adds this much magic accuracy to the holder's next spell.
local DARK_SEAL_MAGIC_ACCURACY = 50

-- The seal falls off as the spell starts, before any target is rolled.
local function useDarkSeal(source, command, _params, _state, container, commandType)
    if commandType ~= bahamut.commandType.SPELL then
        return
    end

    local seal = rules.heldStatus(source, bahamut.statusEffect.DARK_SEAL2)
    if seal ~= nil then
        command.sourceMagicAccuracy = rules.num(command.sourceMagicAccuracy, 0) + DARK_SEAL_MAGIC_ACCURACY
        rules.expire(source, seal, container)
    end
end

registration.add('commandStart', 10, 'thaumaturge.darkSeal', useDarkSeal)

-- Brink of Death halves the level base of the holder's spell attack power.
registration.add('magicBaseScale', 10, 'thaumaturge.brinkOfDeath', function(caster)
    return rules.heldStatus(caster, bahamut.statusEffect.BRINK_OF_DEATH) ~= nil and 0.5 or 1
end)

-- Excruciate adds 25 critical rating to the holder's spells per three-second
-- tick, 50 at tier 2, until a spell crits.
registration.add('critRamp', 10, 'thaumaturge.excruciate',
    {
        read = function(caster)
            local effect = rules.heldStatus(caster, bahamut.statusEffect.EXCRUCIATE)
            if effect == nil then
                return nil, 0
            end

            local perTick = rules.num(effect.getTier(), 1) == 2 and 50 or 25
            return effect, perTick * rules.num(effect.tickCount, 0)
        end,
        spend = function(caster, effect, container)
            rules.expire(caster, effect, container)
        end,
    })

-- Sleep, Sleepga and Repose land on magic accuracy, not enfeebling potency.
registration.add('statusAccuracy', 10, 'thaumaturge.sleepLine', function(_caster, command, params, expected)
    local id = params.id
    if id ~= bahamut.action.SLEEP and id ~= bahamut.action.SLEEPGA and id ~= bahamut.action.REPOSE then
        return nil
    end

    return rules.num(command.sourceMagicAccuracy, expected.magic + expected.mind / 4) -
        (expected.magic + expected.mind / 4)
end)

-- Siphon Mark confirms a cast without creating a lasting status.
registration.add('statusMarker', 10, 'thaumaturge.siphonMark', function(statusId)
    return statusId == bahamut.statusEffect.SIPHON_MARK
end)

registration.commit()

return bahamut.classUtils.thaumaturge
