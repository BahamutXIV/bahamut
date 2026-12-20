-----------------------------------
-- Spec: Physical Hit Rate
-----------------------------------

dofile('scripts/tests/helpers/expected_stats.lua')

describe('physical hit rate', function()
    local chunk, err = loadfile('scripts/combat/physical_hit_rate.lua')
    assert(chunk, 'failed to load combat/physical_hit_rate.lua: ' .. tostring(err))
    local physicalHitRate = chunk()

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

    local function within(actual, low, high, label)
        assert(actual >= low and actual <= high,
            label .. ' should sit in [' .. low .. ', ' .. high .. '], got ' .. actual)
    end

    -- Player accuracy and evasion use the attack-base curve. Mobs carry 18 + 4.2 per level
    -- accuracy and 14 + 4 per level evasion, times the low-level multiplier
    -- of mobutils.cpp LevelScaledStatMultiplier (0.65 to Lv5, full from Lv12)
    -- and truncated below Lv12.
    local function mobStat(base, level)
        if level >= 12 then
            return base
        end

        local multiplier = 0.65
        if level > 5 then
            multiplier = 0.65 + 0.35 * ((level - 5) / 7) ^ 1.35
        end

        return math.floor(base * multiplier)
    end

    local function mobAccuracy(level)
        return mobStat(18 + 4.2 * level, level)
    end

    local function mobEvasion(level)
        return mobStat(14 + 4 * level, level)
    end

    local function playerAccuracy(level, dexterity, classId)
        local expected = bahamut.stats.expectedForLevel(classId or 0, level)
        return expected.attack - expected.strength * 2 / 3
    end

    local function playerVsMob(attackerLevel, defenderLevel, extra)
        local options =
        {
            attackerIsPlayer = true,
            defenderIsMob = true,
            attackerLevel = attackerLevel,
            defenderLevel = defenderLevel,
        }
        for key, value in pairs(extra or {}) do
            options[key] = value
        end

        local accuracy = playerAccuracy(attackerLevel, options.attackerDexterity, options.attackerClassId)
        return physicalHitRate.calculate(accuracy, mobEvasion(defenderLevel), options)
    end

    local function mobVsPlayer(attackerLevel, defenderLevel, evasion, extra)
        local options =
        {
            attackerIsPlayer = false,
            attackerLevel = attackerLevel,
            defenderLevel = defenderLevel,
        }
        for key, value in pairs(extra or {}) do
            options[key] = value
        end

        return physicalHitRate.calculate(mobAccuracy(attackerLevel), evasion or playerAccuracy(defenderLevel), options)
    end

    it('starts a player swing at 95 percent and a mob swing at 87', function()
        close(playerVsMob(10, 10), 0.95, 'an even-level player swing')
        close(mobVsPlayer(10, 10), 0.87, 'an even-level mob swing')
    end)

    it('measures an expected mob below Lv12 against its own scaled stats', function()
        -- Mob EVA and ACC carry the 0.65 low-level multiplier, so an expected
        -- Lv1 mob has 11 evasion and 14 accuracy, not 18 and 22.
        close(physicalHitRate.calculate(playerAccuracy(1), 11, { defenderIsMob = true, attackerLevel = 1 }), 0.95,
            'an expected Lv1 player on an expected Lv1 mob')
        close(physicalHitRate.calculate(14, 53, { attackerIsPlayer = false, attackerLevel = 1, defenderLevel = 1 }),
            0.87, 'an expected Lv1 mob on an expected Lv1 player')
        for _, level in ipairs({ 1, 5, 8, 11, 12 }) do
            close(playerVsMob(level, level), 0.95, 'an expected Lv' .. level .. ' player on an expected mob')
            close(mobVsPlayer(level, level, playerAccuracy(level)), 0.87, 'an expected Lv' .. level .. ' mob on an expected player')
        end
    end)

    it('removes 1.5 points per level up to +4 and 4.5 past the knee', function()
        close(physicalHitRate.levelTerm(27, 30), -4.5, 'a +3 defender')
        close(physicalHitRate.levelTerm(26, 30), -6.0, 'a +4 defender')
        close(physicalHitRate.levelTerm(50, 58), -24.0, 'a +8 defender')
        close(physicalHitRate.levelTerm(30, 27), 3.0, 'a -3 defender')
    end)

    it('measures player ratings against the attack-base curve', function()
        close(playerAccuracy(1), 53, 'the Lv1 accuracy base')
        close(playerAccuracy(50), 340, 'the Lv50 accuracy base')
        close(physicalHitRate.calculate(playerAccuracy(10) + 20, 62,
            {
                attackerIsPlayer = true,
                defenderIsMob = true,
                attackerLevel = 10,
                defenderLevel = 12,
            }) - playerVsMob(10, 12), 0.05, 'twenty accuracy above expected')
    end)

    it('scales evasion above expected by 0.25 points for mob and player defenders', function()
        close(physicalHitRate.calculate(playerAccuracy(10), 82,
            {
                attackerIsPlayer = true,
                defenderIsMob = true,
                attackerLevel = 10,
                defenderLevel = 12,
            }) - playerVsMob(10, 12), -0.05, 'twenty mob evasion above expected')
        close(mobVsPlayer(10, 12, playerAccuracy(12) + 20) - mobVsPlayer(10, 12), -0.05,
            'twenty player evasion above expected')
        close(mobVsPlayer(10, 12, playerAccuracy(12) - 20) - mobVsPlayer(10, 12), 0.05,
            'twenty player evasion below expected')
    end)

    it('counts a player DEX once, through the 0.14 term', function()
        -- The native rating is independent of DEX, so a naked player
        -- gains only the 0.14 per point however much DEX rises.
        local expected = bahamut.stats.expectedForLevel(3, 27)
        local function naked(dexterity)
            return physicalHitRate.calculate(playerAccuracy(27, dexterity), 14 + 4 * 30,
                {
                    attackerIsPlayer = true,
                    defenderIsMob = true,
                    attackerLevel = 27,
                    defenderLevel = 30,
                    attackerDexterity = dexterity,
                    attackerClassId = 3,
                })
        end
        close(naked(expected.dexterity + 40) - naked(expected.dexterity), 0.056, 'forty DEX on a naked player')
        close(physicalHitRate.calculate(playerAccuracy(27, expected.dexterity) + 20, 14 + 4 * 30,
            {
                attackerIsPlayer = true,
                defenderIsMob = true,
                attackerLevel = 27,
                defenderLevel = 30,
                attackerDexterity = expected.dexterity,
                attackerClassId = 3,
            }) - naked(expected.dexterity), 0.05, 'twenty gear accuracy')
    end)

    it('adds 0.14 points per DEX above the expected DEX of the class for a player attacker', function()
        local expected = bahamut.stats.expectedForLevel(3, 27)
        local function swing(dexterity, classId)
            return playerVsMob(27, 30, { attackerDexterity = dexterity, attackerClassId = classId })
        end
        close(swing(expected.dexterity, 3), playerVsMob(27, 30), 'an expected DEX')
        close(swing(expected.dexterity + 10, 3) - playerVsMob(27, 30), 0.014, 'ten DEX above expected')
        close(swing(expected.dexterity - 10, 3) - playerVsMob(27, 30), -0.014, 'ten DEX below expected')
        local archer = bahamut.stats.expectedForLevel(7, 27)
        close(swing(archer.dexterity, 7), playerVsMob(27, 30), 'the expected DEX of an archer')
        close(swing(archer.dexterity + 10), playerVsMob(27, 30) +
            0.014 + 0.0014 * (archer.dexterity - bahamut.stats.expectedForLevel(0, 27).dexterity),
            'an unnamed class reads the default profile')
    end)

    it('leaves a mob attacker without a DEX term', function()
        close(mobVsPlayer(30, 27, nil, { attackerDexterity = 400 }), mobVsPlayer(30, 27), 'a mob with DEX 400')
    end)

    it('folds ranged accuracy, buffs and skill modifiers into the rate', function()
        close(playerVsMob(10, 12, { isRanged = true, rangedAccuracy = 8 }), 0.94,
            'eight ranged accuracy at +2')
        close(playerVsMob(10, 12, { hitBuff = 2, skillModifier = 1, evadeBuff = 4 }), 0.91,
            'buffs and skill modifiers at +2')
    end)

    it('clamps to 5 and 99.9 percent', function()
        close(physicalHitRate.calculate(0, 1000, { attackerLevel = 10 }), 0.05,
            'hit rate should clamp at 5 percent')
        close(physicalHitRate.calculate(1000, 0, { attackerLevel = 10 }), 0.999,
            'hit rate should clamp at 99.9 percent')
    end)

    -- Wilson 95 percent bands from
    -- xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv rows A01-A03.
    it('meets the joined hit bands at expected ratings', function()
        within(playerVsMob(27, 30), 0.812, 0.968, 'a Lv27 player on a Lv30 mob')
        within(playerVsMob(26, 30), 0.753, 0.957, 'a Lv26 player on a Lv30 mob')
        within(mobVsPlayer(30, 27), 0.818, 0.976, 'a Lv30 mob on a Lv27 player')
    end)

    it('meets the joined hit bands at the runtime ratings of an expected player', function()
        -- Runtime ratings round the level base half up.
        local function runtimePlayerVsMob(classId, level)
            local expected = bahamut.stats.expectedForLevel(classId, level)
            return physicalHitRate.calculate(math.floor(playerAccuracy(level) + 0.5), 14 + 4 * 30,
                {
                    attackerIsPlayer = true,
                    defenderIsMob = true,
                    attackerLevel = level,
                    defenderLevel = 30,
                    attackerDexterity = expected.dexterity,
                    attackerClassId = classId,
                })
        end
        within(runtimePlayerVsMob(3, 27), 0.812, 0.968, 'an expected Lv27 GLA on a Lv30 mob')
        within(runtimePlayerVsMob(4, 26), 0.753, 0.957, 'an expected Lv26 MRD on a Lv30 mob')
        within(mobVsPlayer(30, 27, playerAccuracy(27)), 0.818, 0.976, 'a Lv30 mob on an expected Lv27 player')
    end)

    it('a geared Lv50 player with a ten point buff hits a +8 boss in band', function()
        local rate = physicalHitRate.calculate(playerAccuracy(50) + 20, 246,
            {
                attackerIsPlayer = true,
                defenderIsMob = true,
                attackerLevel = 50,
                defenderLevel = 58,
                hitBuff = 10,
            })
        close(rate, 0.86, 'twenty gear accuracy and a ten point buff at +8')
        within(rate, 0.796, 0.928, 'the pooled +8 boss rate')
    end)
end)
