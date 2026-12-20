-----------------------------------
-- Spec: Magic Hit / Resist Tiers
-- 10 percent resist at equal levels, 2 per level the target
-- stands above the caster, 0.1 per point of magic accuracy above and magic
-- evasion below the expected values; clamped 5..95 hit; quarter-step
-- partial resists.
-----------------------------------

dofile('scripts/tests/helpers/expected_stats.lua')

describe('magic hit rate', function()
    local chunk, err = loadfile('scripts/combat/magic_hit_rate.lua')
    assert(chunk, 'failed to load combat/magic_hit_rate.lua: ' .. tostring(err))
    local magicHitRate = chunk()

    local priorStats
    before_each(function()
        priorStats = bahamut.stats
        bahamut.stats = { expectedForLevel = bahamut.test.expectedStats }
    end)

    after_each(function()
        bahamut.stats = priorStats
    end)

    local function close(actual, expected, label)
        assert(math.abs(actual - expected) < 1e-9,
            label .. ' should be ' .. expected .. ', got ' .. actual)
    end

    -- A naked player caster carries 4.8 per level plus a quarter of the
    -- expected MND for the class; a naked player target carries the PIE version. A
    -- mob carries 18 + 4.2 per level accuracy and 14 + 4 per level evasion.
    local function playerAccuracy(level, classId)
        local expected = bahamut.stats.expectedForLevel(classId or 0, level)
        return 4.8 * level + expected.mind / 4
    end

    local function playerEvasion(level, classId)
        local expected = bahamut.stats.expectedForLevel(classId or 0, level)
        return 4.8 * level + expected.piety / 4
    end

    local function playerVsMob(attackerLevel, defenderLevel, accuracyGear, classId)
        return magicHitRate.resistRate(playerAccuracy(attackerLevel, classId) + (accuracyGear or 0),
            14 + 4 * defenderLevel, attackerLevel, defenderLevel,
            { attackerIsPlayer = true, defenderIsMob = true, attackerClassId = classId })
    end

    local function mobVsPlayer(attackerLevel, defenderLevel, evasionGear, classId)
        return magicHitRate.resistRate(18 + 4.2 * attackerLevel,
            playerEvasion(defenderLevel, classId) + (evasionGear or 0), attackerLevel, defenderLevel,
            { attackerIsPlayer = false, defenderClassId = classId })
    end

    it('centers an expected caster on an expected target of its level at 10 percent resist', function()
        close(playerVsMob(50, 50, 0, 23), 10.0, 'an expected Lv50 CNJ on a Lv50 mob')
        close(playerVsMob(50, 50, 0, 22), 10.0, 'an expected Lv50 THM on a Lv50 mob')
        close(mobVsPlayer(50, 50, 0, 23), 10.0, 'an expected Lv50 mob on a Lv50 CNJ')
        close(magicHitRate.hitRate(playerAccuracy(50), 14 + 4 * 50, 50, 50, { defenderIsMob = true }), 90.0,
            'the hit rate is the complement')
    end)

    it('resists 26 percent against an expected target 8 levels above', function()
        close(playerVsMob(50, 58, 0, 23), 26.0, 'an expected Lv50 CNJ on a Lv58 mob')
        close(mobVsPlayer(50, 58, 0, 23), 26.0, 'an expected Lv50 mob on a Lv58 CNJ')
    end)

    it('moves 0.1 point of hit rate per point of accuracy and evasion from expected', function()
        close(playerVsMob(50, 50, 20, 23), 8.0, 'twenty gear accuracy')
        close(mobVsPlayer(50, 50, 20, 23), 12.0, 'twenty player evasion gear')
        close(magicHitRate.hitRate(playerAccuracy(50, 23), 14 + 4 * 50 + 20, 50, 50,
                { defenderIsMob = true, attackerClassId = 23 }), 88.0,
            'twenty mob evasion above expected')
    end)

    it('rewards a level advantage at 2 hit points per level', function()
        close(playerVsMob(50, 49, 0, 23), 8.0, 'a target one level below the caster')
        close(playerVsMob(50, 48, 0, 23), 6.0, 'a target two levels below the caster')
    end)

    it('clamps the hit window to 5..95', function()
        assert(magicHitRate.hitRate(0, 1000, 1, 50) == 5.0,
            'hopeless odds should floor at 5')
        assert(magicHitRate.hitRate(1000, 0, 50, 1) == 95.0,
            'overwhelming odds should cap at 95')
    end)

    it('adds the raw resist rate after the hit complement', function()
        close(magicHitRate.resistRate(playerAccuracy(50, 23), 14 + 4 * 50, 50, 50,
            { defenderIsMob = true, attackerClassId = 23, rawResistRate = 5 }), 15.0, 'a 5 point raw resist')
    end)
end)
