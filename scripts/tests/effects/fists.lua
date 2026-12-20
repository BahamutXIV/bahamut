-----------------------------------
-- Spec: Fists Stance MP Upkeep
-----------------------------------

dofile('scripts/enum/action.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/globals/job_utils/monk.lua')

describe('Fists stance MP upkeep', function()
    for _, name in ipairs({ 'fire', 'earth', 'wind' }) do
        local stance = name
        it('charges ' .. stance .. ' every tick and drops it when MP is short', function()
            local chunk = assert(loadfile('scripts/effects/fists_of_' .. stance .. '.lua'))
            local effectScript = chunk()
            local effect = {}
            local mp = 56
            local removed = false
            local bodySlot = nil
            local owner =
            {
                getMP = function()
                    return mp
                end,
                setMP = function(value)
                    mp = value
                end,
                hasItemEquippedInSlot = function(item, slot)
                    assert(item == 8032702 and slot == 10, 'upkeep must check Temple Cyclas in body slot 10')
                    return bodySlot == slot
                end,
                statusEffects =
                {
                    removeStatusEffect = function(value)
                        assert(value == effect, 'upkeep must remove its own stance')
                        removed = true
                    end,
                },
            }
            effectScript.onEffectTick(owner, effect)
            assert(mp == 28 and not removed)
            effectScript.onEffectTick(owner, effect)
            assert(mp == 0 and not removed, 'exact upkeep must keep the stance until the next tick')
            effectScript.onEffectTick(owner, effect)
            assert(mp == 0 and removed)

            removed = false
            bodySlot = 10
            mp = 25
            effectScript.onEffectTick(owner, effect)
            assert(mp == 0 and not removed, 'Temple Cyclas reduces upkeep to 25')
            mp = 24
            effectScript.onEffectTick(owner, effect)
            assert(mp == 24 and removed, 'short MP must drop without spending a partial cost')

            removed = false
            bodySlot = 9
            mp = 27
            effectScript.onEffectTick(owner, effect)
            assert(mp == 27 and removed, 'a different equipment slot must not reduce upkeep')
        end)
    end
end)
