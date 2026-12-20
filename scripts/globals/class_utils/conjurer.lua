-----------------------------------
-- Conjurer Class Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.conjurer = bahamut.classUtils.conjurer or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/class_utils/conjurer')

function bahamut.classUtils.conjurer.applyAreaCombo(spell)
    spell.aoeType = 0
    spell.basePotency = spell.basePotency * 1.5
end

function bahamut.classUtils.conjurer.applyTraitStatusId(caster, action, trait, statusId)
    if caster.hasTrait(trait) then
        action.statusId = statusId
    end
end

local function holdsClericStance(actor)
    return rules.heldStatus(actor, bahamut.statusEffect.CLERIC_STANCE) ~= nil
end

-- Shroud of Saints halves the holder's enmity generation.
registration.add('enmity', 20, 'conjurer.shroudOfSaints', function(enmity, source)
    if rules.heldStatus(source, bahamut.statusEffect.SHROUD_OF_SAINTS) ~= nil then
        return enmity * 0.5
    end

    return enmity
end)

-- Dispatch carries total HMP with projected gear. A read-only view keeps the
-- rating stage local to this cast, including Curaga's shared pool.
registration.add('sourceView', 10, 'conjurer.clericStance', function(source, command)
    if not holdsClericStance(source) then
        return source
    end

    local caster = source
    return setmetatable(
        {
            getMod = function(id)
                if id == bahamut.modifier.HEALING_MAGIC_POTENCY then
                    return rules.num(command.sourceHealingMagicPotency, caster.getMod(id)) * 0.8
                end

                return caster.getMod(id)
            end,
        },
        {
            __index = function(view, key)
                local value = caster[key]
                if type(value) ~= 'function' then
                    return value
                end

                -- Native methods recognize their original handle as colon-call self.
                return function(...)
                    if select(1, ...) == view then
                        return value(caster, select(2, ...))
                    end

                    return value(...)
                end
            end,
        })
end)

-- Cleric Stance raises attack spell power by 20 percent.
registration.add('magicAttackPower', 10, 'conjurer.clericStance', function(attackPower, caster)
    if holdsClericStance(caster) then
        return attackPower * 1.2
    end

    return attackPower
end)

-- Cleric Stance reduces the final heal by 20 percent.
registration.add('healAmount', 10, 'conjurer.clericStance', function(amount, caster)
    if holdsClericStance(caster) then
        return math.floor(amount * 0.8)
    end

    return amount
end)

-- Cleric Stance raises attack-spell damage by 20 percent.
registration.add('spellDamage', 10, 'conjurer.clericStance', function(amount, caster, command)
    if rules.num(command.commandType, 0) == bahamut.commandType.SPELL and holdsClericStance(caster) then
        return math.floor(amount * 1.2)
    end

    return amount
end)

registration.commit()

return bahamut.classUtils.conjurer
