-----------------------------------
-- Spec: Critical Hit Rate and Damage
-----------------------------------

describe('critical hit rate', function()
    local chunk, err = loadfile('scripts/combat/critical_hit_rate.lua')
    assert(chunk, 'failed to load combat/critical_hit_rate.lua: ' .. tostring(err))
    local criticalHitRate = chunk()

    local function close(actual, expected, label)
        assert(math.abs(actual - expected) < 1e-9,
            label .. ' should be ' .. expected .. ', got ' .. actual)
    end

    it('uses the 7.5 percent base rate for equal ratings', function()
        close(criticalHitRate.calculate(100, 100), 7.5,
            'equal crit rating and evasion should use the base rate')
    end)

    it('scales the rating gap by 0.16', function()
        close(criticalHitRate.calculate(150, 100), 15.5,
            'a fifty point gap should add eight percent')
        close(criticalHitRate.calculate(100, 120), 4.3,
            'a negative gap should subtract 3.2 percent')
    end)

    it('clamps at 1 and 30 percent', function()
        close(criticalHitRate.calculate(0, 1000), 1.0,
            'crit rate should clamp at one percent')
        close(criticalHitRate.calculate(1000, 0), 30.0,
            'crit rate should clamp at thirty percent')
    end)

    it('removes 0.3 per level above and adds 0.74 per level below', function()
        local function atLevels(attackerLevel, defenderLevel)
            return criticalHitRate.calculate(0, 0,
                { attackerLevel = attackerLevel, defenderLevel = defenderLevel })
        end
        close(atLevels(30, 30), 7.5, 'an even-level crit rate')
        close(atLevels(25, 30), 6.0, 'a +5 defender')
        close(atLevels(30, 25), 11.2, 'a -5 defender')
        for dlvl = 3, 8 do
            local rate = atLevels(30, 30 + dlvl)
            assert(rate >= 1.9 and rate <= 7.6,
                'a +' .. dlvl .. ' defender should sit in [1.9, 7.6], got ' .. rate)
        end

        assert(criticalHitRate.calculate(102, 0, { attackerLevel = 30, defenderLevel = 30 }) > 20,
            'a +102 rating gap should exceed 20 percent')
    end)

    it('adds skill bonus crit and raw crit rate', function()
        close(criticalHitRate.calculate(100, 100, { skillBonusCritRate = 25 }), 11.5,
            'skill bonus crit should scale by 0.16')
        close(criticalHitRate.calculate(100, 100, { rawCritRate = 5 }), 12.5,
            'raw crit rate should add flat')
    end)
    it('never crits on status actions', function()
        close(criticalHitRate.calculate(1000, 0, { isStatusAction = true }), 0.0,
            'status actions should never crit')
    end)

    it('never crits a lower-level player from a notorious monster', function()
        local function rate(options)
            return criticalHitRate.calculate(1000, 0, options)
        end

        close(rate({ attackerIsNotorious = true, defenderIsPlayer = true, attackerLevel = 58, defenderLevel = 50 }),
            0.0, 'a notorious monster against a lower-level player')
        close(rate({ attackerIsNotorious = false, defenderIsPlayer = true, attackerLevel = 58, defenderLevel = 50 }),
            30.0, 'a normal monster against a lower-level player')
        close(rate({ attackerIsNotorious = true, defenderIsPlayer = true, attackerLevel = 58, defenderLevel = 58 }),
            30.0, 'a notorious monster against an equal-level player')
        close(rate({ attackerIsNotorious = true, defenderIsPlayer = true, attackerLevel = 58, defenderLevel = 60 }),
            30.0, 'a notorious monster against a higher-level player')
        close(rate({ attackerIsNotorious = true, defenderIsPlayer = false, attackerLevel = 58, defenderLevel = 50 }),
            30.0, 'a notorious monster against a non-player')
        close(rate({ attackerIsNotorious = true, defenderIsPlayer = true }),
            30.0, 'a notorious monster without levels')
    end)

    it('uses 1.21 at equal levels without power or resilience', function()
        close(criticalHitRate.damageMultiplier(10, 10), 1.21,
            'equal levels should use the base crit bonus')
    end)

    it('lowers the bonus 0.015 per level above and raises it 0.03 per level below', function()
        close(criticalHitRate.damageMultiplier(10, 12), 1.18,
            'a higher level defender should reduce the bonus')
        close(criticalHitRate.damageMultiplier(12, 10), 1.27,
            'a lower level defender should raise the bonus')
    end)

    it('clamps damage at 1.15 and 1.75', function()
        close(criticalHitRate.damageMultiplier(10, 30), 1.15,
            'crit damage should clamp at the floor')
        close(criticalHitRate.damageMultiplier(30, 5), 1.75,
            'crit damage should clamp at the cap')
    end)

    it('folds crit power and resilience through the potency modifier', function()
        close(criticalHitRate.damageMultiplier(10, 10,
            {
                attackerCritPower = 100,
            }), 1.41, 'crit power should add 0.002 per point')
        close(criticalHitRate.damageMultiplier(10, 10,
            {
                defenderCritResilience = 100,
            }), 1.15, 'resilience should floor the bonus at 1.15')
    end)

    it('applies the skill crit damage modifier after the clamp', function()
        close(criticalHitRate.damageMultiplier(10, 10,
            {
                skillCritDamageModifier = 2.0,
            }), 2.42, 'skill modifiers should multiply the clamped bonus')
    end)

    it('adds the skill crit damage bonus after the clamp and the modifier', function()
        close(criticalHitRate.damageMultiplier(10, 10,
            {
                skillCritDamageBonus = 0.2,
            }), 1.41, 'a skill bonus should add to the clamped bonus')
        close(criticalHitRate.damageMultiplier(10, 10,
            {
                skillCritDamageModifier = 2.0,
                skillCritDamageBonus = 0.2,
            }), 2.62, 'the bonus should add after the modifier')
    end)
end)
