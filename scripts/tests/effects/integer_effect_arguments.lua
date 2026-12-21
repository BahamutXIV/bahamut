-----------------------------------
-- Spec: Effects Pass Whole Numbers
-----------------------------------

describe('Effects pass whole numbers to integer bindings', function()
    it('Cover requests a whole number of MP', function()
        local effectScript = assert(loadfile('scripts/effects/cover.lua'))()
        local restored = nil
        local requests =
        {
            restoreMp = function(amount, showRecovery)
                assert(showRecovery == false, 'Cover ships no recovery row')
                restored = amount
            end,
        }
        effectScript.onDamageTaken({ tier = 2 }, { amount = 90 }, requests)
        assert(restored == 22, 'a quarter of 90 damage must floor to 22 MP')
    end)

    it('Hawks Eye floors its accuracy bonus', function()
        local savedModifier = bahamut.modifier
        bahamut.modifier = bahamut.modifier or { ACCURACY = 1 }
        local effectScript = assert(loadfile('scripts/effects/hawks_eye.lua'))()
        local magnitude = nil
        local added = nil
        local owner =
        {
            getMod = function()
                return 101
            end,
            addMod = function(_, value)
                added = value
            end,
        }
        local effect =
        {
            getTier = function()
                return 1
            end,
            setMagnitude = function(value)
                assert(value == math.floor(value), 'magnitude must be whole')
                magnitude = value
            end,
            getMagnitude = function()
                return magnitude
            end,
        }
        effectScript.onGain(owner, effect, nil)
        bahamut.modifier = savedModifier
        assert(magnitude == 18 and added == 18, '0.1875 of 101 must floor to 18')
    end)

    it('Damage reactions request whole amounts', function()
        local seen = {}
        local requests = {}
        for _, name in ipairs({ 'setAmount', 'healHp', 'restoreMp', 'setShieldPool', 'requestCounter' }) do
            requests[name] = function(amount)
                assert(amount == math.floor(amount), name .. ' amount must be whole')
                seen[name] = amount
            end
        end

        requests.removeHolder = function() end

        for _, name in ipairs({ 'sanguine_rite2', 'sanguine_rite3' }) do
            seen = {}
            local script = assert(loadfile('scripts/effects/' .. name .. '.lua'))()
            script.onDamageTaken({}, { amount = 101 }, requests)
            assert(seen.restoreMp == 30, name .. ' must restore 30 for 101 damage')
        end

        local spike = assert(loadfile('scripts/effects/dread_spike.lua'))()
        seen = {}
        spike.onDamageTaken({ tier = 1 }, { amount = 101, physical = true }, requests)
        assert(seen.healHp == 50, 'tier 1 heals half, floored')
        assert(seen.setAmount == 0, 'the hit is nullified')

        seen = {}
        spike.onDamageTaken({ tier = 2 }, { amount = 101, physical = true }, requests)
        assert(seen.healHp == 101, 'tier 2 heals the whole hit')

        local vengeance = assert(loadfile('scripts/effects/vengeance.lua'))()
        seen = {}
        vengeance.onDamageTaken({ tier = 1 }, { amount = 101, physical = true, retaliates = true }, requests)
        assert(seen.setAmount == 50 and seen.requestCounter == 51, 'odd hits halve down and counter one more')
    end)
end)
