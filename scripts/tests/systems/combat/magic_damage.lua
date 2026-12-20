-----------------------------------
-- Spec: Magic Damage
-- Client magnitude per 1000 times a level spell unit,
-- caster stat ratio, inverted target level factor and percentage resistance,
-- with 0.95-1.05 variance. The stat ratio is attack magic (level base, a
-- quarter of INT and gear) over the caster's own class line, blended with
-- the spell's weighted stats. Level anchors are linearly interpolated.
-----------------------------------

dofile('scripts/enum/modifier.lua')

dofile('scripts/tests/helpers/expected_stats.lua')

describe('magic damage', function()
    local chunk, err = loadfile('scripts/combat/magic_damage.lua')
    assert(chunk, 'failed to load combat/magic_damage.lua: ' .. tostring(err))
    local magicDamage = chunk()
    local fixedRandom = 0.5
    local function load(randomValue)
        fixedRandom = randomValue or 0.5
        return magicDamage
    end

    local priorRandom
    local priorModifier
    local priorStats
    before_each(function()
        priorRandom = math.random
        priorStats = bahamut.stats
        bahamut.stats = { expectedForLevel = bahamut.test.expectedStats }
        priorModifier = bahamut.modifier
        bahamut.modifier = priorModifier or
            {
                HEALING_MAGIC_POTENCY = 24,
                MIND = 7,
                VITALITY = 4,
                CURE_POTENCY = 169,
                HEALING_RECEIVED = 170,
                MAGIC_CRITICAL_HIT_RATING = 35,
                MAGIC_CRITICAL_HIT_POTENCY = 37,
                RAW_CRIT_RATE = 125,
            }
        math.random = function()
            return fixedRandom
        end
    end)

    after_each(function()
        math.random = priorRandom
        bahamut.stats = priorStats
        bahamut.modifier = priorModifier
    end)

    local function near(actual, expected, tolerance)
        return math.abs(actual - expected) <= (tolerance or 1e-9)
    end

    it('builds attack power from the level base, INT, and gear potency', function()
        local magicDamage = load()
        assert(near(magicDamage.attackPower(0, 0, 0, 1), 4.8),
            'zero stats should leave only the Lv1 level base of 4.8')
        assert(near(magicDamage.attackPower(100, 50, 0, 10), 123),
            'Lv10 base 48, INT 100 (+25) and potency 50 should total 123')
    end)

    it('halves the added attack magic base once alongside projected Brink gear', function()
        local magicDamage = load()
        local normal = magicDamage.attackPower(249, 102, 0, 50)
        local brink = magicDamage.attackPower(249, 51, 0, 50, 0.5)
        assert(near(normal, 404.25))
        assert(near(brink, 202.125))
        local options = { statWeights = { intelligence = 0.5 }, attributes = { intelligence = 249 } }
        assert(magicDamage.calculate(950, normal, 0, 50, 50, false, 22, options) == 264)
        assert(magicDamage.calculate(950, brink, 0, 50, 50, false, 22, options) == 188)
        assert(near(magicDamage.attackPower(249, 51, 20, 50, 0.5), 222.125),
            'elemental skill is separate from the four penalized magic potencies')
    end)

    it('passes Magic Resistance through as a percentage', function()
        local magicDamage = load()
        assert(magicDamage.defensePower(0, 0) == 0, 'neutral resistance adds no defense')
        assert(magicDamage.defensePower(0, 45) == 45, 'Shell resistance remains 45 percent')
        local attack = magicDamage.attackPower(249, 0, 0, 50)
        assert(magicDamage.calculate(1000, attack, 0, 50, 50, false) == 237, 'neutral spell unit rounds to 237')
        assert(magicDamage.calculate(1000, attack, 20, 50, 50, false) == 190, '237.4736 * 0.8 rounds to 190')
        assert(magicDamage.calculate(1000, attack, 45, 50, 50, false) == 131, '237.4736 * 0.55 rounds to 131')
    end)

    it('rises against lower targets and falls against higher ones', function()
        local magicDamage = load()
        local even = magicDamage.levelMultiplier(50, 50)
        assert(even == 1, 'even level should use 1.0, got ' .. tostring(even))
        local fifteen = magicDamage.levelMultiplier(50, 35) / even
        assert(fifteen >= 3.9 and fifteen <= 4.3,
            'a target 15 levels below should take 3.9-4.3x, got ' .. tostring(fifteen))
        assert(near(magicDamage.levelMultiplier(50, 1) / even, 6.7),
            'a Lv1 target should take about 6.7x')
        assert(near(magicDamage.levelMultiplier(50, 45), 1.25), 'five below should take 1.25x')
        assert(near(magicDamage.levelMultiplier(50, 40), 2.2), 'ten below should take 2.2x')
        assert(near(magicDamage.levelMultiplier(50, 58), 0.8), 'eight above should take 0.8x')
        assert(near(magicDamage.levelMultiplier(10, 60), 0.3), 'far above should floor at 0.3x')
        local previous = math.huge
        for defender = 1, 70 do
            local value = magicDamage.levelMultiplier(50, defender)
            assert(value <= previous, 'the factor should not rise with defender level')
            previous = value
        end
    end)

    -- The bands come from geared Lv50 casters (relic/AF BLM at a stat ratio
    -- near 1.4). Their exact gear is unknown, so INT and gear attack magic
    -- potency are chosen above the naked INT 249 to put the blended ratio
    -- near each band.
    local function blended(magicDamage, magnitude, intelligence, potency, weight, defenderLevel)
        local attack = magicDamage.attackPower(intelligence, potency, 0, 50)
        return magicDamage.calculate(magnitude, attack, magicDamage.defensePower(0, 0), 50, defenderLevel, false, 22,
            { statWeights = { intelligence = weight }, attributes = { intelligence = intelligence } })
    end

    it('Lv50 Fire yields 287-317 and misses the retail band 284-314', function()
        -- Lv50 THM with INT 300 and 130 gear potency: attack term 1.472,
        -- INT x0.5 term 1.205, blended ratio 1.339.
        for _, randomValue in ipairs({ 0, 0.5, 1 }) do
            local dealt = blended(load(randomValue), 950, 300, 130, 0.5, 50)
            assert(dealt >= 287 and dealt <= 317,
                'Lv50 Fire should deal 287-317, got ' .. tostring(dealt))
        end
    end)

    it('Lv50 Thunder yields 226-250 and misses the retail band 221-248', function()
        -- Lv50 BLM with INT 270 and 85 gear potency: attack term 1.298,
        -- INT x0.5 term 1.084, blended ratio 1.191.
        for _, randomValue in ipairs({ 0, 1 }) do
            local dealt = blended(load(randomValue), 1050, 270, 85, 0.5, 58)
            assert(dealt >= 226 and dealt <= 250,
                'Thunder on a Lv58 target should deal 226-250, got ' .. tostring(dealt))
        end
    end)

    it('scales Thundara magnitude by 1.6 for each target but misses the retail band 188-197', function()
        local spell = dofile('scripts/actions/spells/thundara.lua')
        local params = { basePotency = 500 }
        local dealt = {}
        local action = { tryStatus = function() end }
        action.doAction = function()
            table.insert(dealt, blended(magicDamage, action.amount, 270, 85, params.statWeights.intelligence, 58))
        end
        for _, randomValue in ipairs({ 0, 1 }) do
            load(randomValue)
            for target = 1, 2 do
                spell.onSpellCast({}, {}, params, action, {})
            end
        end

        assert(dealt[1] == 172 and dealt[2] == 172 and dealt[3] == 190 and dealt[4] == 190,
            'Thundara should deal 172-190 per target, got ' .. table.concat(dealt, ', '))
    end)

    it('Thundaga keeps magnitude 2150 and misses the retail band 539-553 at Lv58', function()
        local spell = dofile('scripts/actions/spells/thundaga.lua')
        local params = { basePotency = 2150 }
        local dealt = {}
        local action = { tryStatus = function() end }
        action.doAction = function()
            table.insert(dealt, blended(magicDamage, action.amount, 270, 85, params.statWeights.intelligence, 58))
        end
        for _, randomValue in ipairs({ 0, 1 }) do
            load(randomValue)
            spell.onSpellCast({}, {}, params, action, {})
        end

        assert(dealt[1] == 462 and dealt[2] == 511,
            'Thundaga should deal 462-511, got ' .. dealt[1] .. '-' .. dealt[2])
    end)

    it('scales linearly with client magnitude at equal inputs', function()
        local magicDamage = load(0.5)
        local attack = magicDamage.attackPower(249, 102, 0, 50)
        local thunder = magicDamage.calculate(1050, attack, 1, 50, 50, false)
        local thundaga = magicDamage.calculate(2150, attack, 1, 50, 50, false)
        assert(near(thundaga / thunder, 2150 / 1050, 0.01),
            'Thundaga/Thunder should follow the magnitude ratio, got ' .. tostring(thundaga / thunder))
    end)

    it('clamps the caster stat ratio and holds mobs at 1', function()
        local magicDamage = load()
        assert(magicDamage.statRatio(1, 50, false) == 0.25, 'weak casters floor at 0.25')
        assert(magicDamage.statRatio(10000, 50, false) == 2.5, 'strong casters cap at 2.5')
        assert(near(magicDamage.statRatio(302.25, 50, false), 1),
            'an expected Lv50 caster (240 + 249 / 4) sits at 1')
        assert(magicDamage.statRatio(1, 50, true) == 1 and magicDamage.statRatio(10000, 50, true) == 1,
            'mob casters always sit at 1')
    end)

    it('measures each player caster against its own class line', function()
        local magicDamage = load()
        for _, classId in ipairs({ 22, 23 }) do
            for _, level in ipairs({ 15, 30, 50 }) do
                local expected = bahamut.stats.expectedForLevel(classId, level)
                local attack = magicDamage.attackPower(expected.intelligence, 0, 0, level)
                assert(near(magicDamage.statRatio(attack, level, false, classId), 1),
                    'the expected line of class ' .. classId .. ' at Lv' .. level .. ' should sit at 1')
            end
        end

        local expected = bahamut.stats.expectedForLevel(23, 50)
        local attack = magicDamage.attackPower(expected.intelligence, 0, 0, 50)
        assert(magicDamage.statRatio(attack, 50, false) < 1,
            'a Conjurer line measured against the default Thaumaturge line reads below 1')
    end)

    it('blends the spell stat pairs half and half with attack magic', function()
        local magicDamage = load()
        local stone = { intelligence = 0.25, mind = 0.25 }
        local expected = bahamut.stats.expectedForLevel(23, 50)
        local attack = magicDamage.attackPower(expected.intelligence, 0, 0, 50)
        assert(near(magicDamage.statRatio(attack, 50, false, 23,
                { statWeights = stone, attributes = { intelligence = expected.intelligence, mind = expected.mind } }), 1),
            'an expected Lv50 CNJ casting Stone sits at 1')
        -- Lv50 CNJ with expected INT 205 and MND 303 and no gear potency:
        -- attack term 1, stat term (205 + 303) / (205 + 249).
        local options = { statWeights = stone, attributes = { intelligence = 205, mind = 303 } }
        assert(near(magicDamage.statRatio(attack, 50, false, 23, options), 0.5 + 0.5 * 508 / 454),
            'MND lifts the Stone ratio above the attack term alone')
        assert(magicDamage.calculate(950, attack, magicDamage.defensePower(0, 0), 50, 50, false, 23) == 226,
            'magnitude 950 without stat pairs deals 226')
        assert(magicDamage.calculate(950, attack, magicDamage.defensePower(0, 0), 50, 50, false, 23, options) == 239,
            'the MND-heavy CNJ magnitude 950 deals 239')
    end)

    it('halves the gear potency lift of a Lv50 THM Fire at expected INT', function()
        -- Lv50 THM with expected INT 249 and 102 gear potency: attack term
        -- 1.337, INT x0.5 stat term 1, ratio 1.169. Fire then deals 250-277;
        -- the 284-314 band needs the geared INT above.
        local dealt = {}
        for _, randomValue in ipairs({ 0, 1 }) do
            local magicDamage = load(randomValue)
            local attack = magicDamage.attackPower(249, 102, 0, 50)
            local options = { statWeights = { intelligence = 0.5 }, attributes = { intelligence = 249 } }
            assert(near(magicDamage.statRatio(attack, 50, false, 22, options), 0.5 * 404.25 / 302.25 + 0.5),
                'the THM Fire ratio should be 1.169')
            table.insert(dealt, magicDamage.calculate(950, attack, magicDamage.defensePower(0, 0), 50, 50, false, 22,
                options))
        end

        assert(dealt[1] == 250 and dealt[2] == 277, 'Fire should deal 250-277, got ' .. dealt[1] .. '-' .. dealt[2])
    end)

    it('uses the stat pairs alone for statsOnly and keeps mobs at 1', function()
        local magicDamage = load()
        local expected = bahamut.stats.expectedForLevel(8, 50)
        local options =
        {
            statWeights = { piety = 1.5 },
            statsOnly = true,
            attributes = { piety = expected.piety * 1.2 },
        }
        assert(near(magicDamage.statRatio(1, 50, false, 8, options), 1.2),
            'a LNC Dragonfire Dive with 1.2x expected PIE sits at 1.2 whatever its attack magic')
        assert(magicDamage.statRatio(1, 50, true, 8, options) == 1, 'mob casters always sit at 1')
        assert(near(magicDamage.statRatio(1, 50, false, 8,
            { statWeights = { piety = 1.5 }, statsOnly = true }), 1), 'a missing stat reads as expected')
    end)

    local function healer(classId, mods)
        return
        {
            getClass = function()
                return classId
            end,
            getMod = function(modId)
                return mods[modId] or 0
            end,
        }
    end

    it('scales Cure-family heals by magnitude', function()
        local magicDamage = load()
        local caster = healer(23, { [bahamut.modifier.HEALING_MAGIC_POTENCY] = 100, [bahamut.modifier.MIND] = 40 })
        assert(near(magicDamage.healAmount(caster, nil, 1000), 125),
            'CNJ Cure: 1.15 * 100 + 0.25 * 40 = 125')
        assert(near(magicDamage.healAmount(caster, nil, 2000), 250),
            'magnitude 2000 doubles the Cure amount')
    end)

    it('uses Brink healing potency without halving MND or VIT again', function()
        local magicDamage = load()
        local caster = healer(23,
            {
                [bahamut.modifier.HEALING_MAGIC_POTENCY] = 149,
                [bahamut.modifier.MIND] = 226,
                [bahamut.modifier.VITALITY] = 195,
            })
        local amount = magicDamage.healAmount(caster, nil, 1000)
        assert(near(amount, 247.35), '149 * 1.15 + 226 / 4 + 195 / 10 = 247.35')
        assert(math.floor(amount * magicDamage.healVariance(0.5) + 0.5) == 247)
    end)

    it('uses a level-neutral heal critical rate and potency with bounded curves', function()
        local caster = healer(23, { [35] = 50, [37] = 50, [125] = 2 })
        assert(near(magicDamage.healCrit(caster, 0.174), 1.31), '7.5 + 0.16 * 50 + 2 = 17.5 percent; 1.21 + 0.002 * 50 = 1.31')
        assert(magicDamage.healCrit(caster, 0.175) == 1, 'the rate boundary is not a critical')
        assert(near(magicDamage.healCrit(healer(23, { [35] = -1000, [37] = -1000 }), 0), 1.15), 'rate floors at 1 percent and size at 1.15')
        assert(magicDamage.healCrit(healer(23, { [35] = -1000 }), 0.01) == 1, 'the 1 percent floor excludes its boundary')
        assert(near(magicDamage.healCrit(healer(23, { [35] = 1000, [37] = 1000 }), 0.299), 1.75), 'rate caps at 30 percent and size at 1.75')
        assert(magicDamage.healCrit(healer(23, { [35] = 1000 }), 0.30) == 1, 'the 30 percent cap excludes its boundary')
    end)

    it('heals non-Conjurers at 1.10 per potency with no MND term', function()
        local magicDamage = load()
        local caster = healer(2, { [bahamut.modifier.HEALING_MAGIC_POTENCY] = 100, [bahamut.modifier.MIND] = 40 })
        assert(near(magicDamage.healAmount(caster, nil, 1000), 110),
            'non-CNJ Cure: 1.10 * 100 and no MND term')
    end)

    it('adds a tenth of caster VIT to the heal before magnitude', function()
        local magicDamage = load()
        local caster = healer(23, { [bahamut.modifier.HEALING_MAGIC_POTENCY] = 100, [bahamut.modifier.VITALITY] = 50 })
        assert(near(magicDamage.healAmount(caster, nil, 1000), 120), 'CNJ: 1.15 * 100 + 0.1 * 50 = 120')
        assert(near(magicDamage.healAmount(caster, nil, 2000), 240), 'VIT scales with magnitude')
    end)

    it('varies heals uniformly by three percent', function()
        assert(near(magicDamage.healVariance(0), 0.97), 'the low heal variance is 0.97')
        assert(near(magicDamage.healVariance(0.5), 1), 'the middle heal variance is 1')
        assert(near(magicDamage.healVariance(1), 1.03), 'the high heal variance is 1.03')
    end)

    it('lands the Lv50 healer at potency 484 and MND 303 in 613-651', function()
        -- A heal row averages its pre-variance amount: 1.15 * 484 + 0.25 * 303 =
        -- 632.35 at VIT 0.
        local magicDamage = load()
        local caster = healer(23, { [bahamut.modifier.HEALING_MAGIC_POTENCY] = 484, [bahamut.modifier.MIND] = 303 })
        local cure = magicDamage.healAmount(caster, nil, 1000)
        assert(near(cure, 632.35), 'Cure should average 632.35, got ' .. tostring(cure))
        assert(math.floor(cure * magicDamage.healVariance(0) + 0.5) == 613)
        assert(math.floor(cure * magicDamage.healVariance(1) + 0.5) == 651)
        assert(near(magicDamage.healAmount(caster, nil, 2000), 2 * cure), 'Cura heals twice Cure')
    end)

    it('Curaga at potency 484 and MND 303 lands each of two hurt members in the observed band', function()
        -- The observed Curaga heals 1046-1110 per party member; magnitude 3400
        -- with the three percent variance spans exactly that band.
        local magicDamage = load()
        local caster = healer(23,
            {
                [bahamut.modifier.HEALING_MAGIC_POTENCY] = 484,
                [bahamut.modifier.MIND] = 303,
                [bahamut.modifier.VITALITY] = 20,
            })
        local pool = magicDamage.healAmount(caster, nil, 3400)
        assert(near(pool, 2156.79, 1e-6), 'the Curaga pool should be 2156.79 before variance, got ' .. tostring(pool))
        local level = magicDamage.partyHealLevel(pool, { 1000, 1000 }, { 5000, 5000 })
        local share = magicDamage.partyHealShare(pool, level, 1000, 5000)
        assert(near(share, pool / 2, 1e-6), 'two hurt members take half the pool each')
        assert(near(share, 1078.395, 1e-6), 'the unrounded middle share should be 1078.395')
        assert(math.floor(math.floor(pool * magicDamage.healVariance(0)) / 2) == 1046)
        assert(math.floor(math.floor(pool * magicDamage.healVariance(1)) / 2) == 1110)
    end)

    local function mobHealer(level, mods)
        return
        {
            isPlayer = false,
            actorId = 0x46000001,
            level = level,
            getLevel = function()
                return level
            end,
            -- Papalymo's pool job is Thaumaturge; mob casters heal on the Conjurer line regardless.
            getClass = function()
                return 22
            end,
            getMod = function(modId)
                return (mods or {})[modId] or 0
            end,
        }
    end

    it('heals from a mob caster as a geared Conjurer of its level', function()
        -- Lv1 expected CNJ MND 23, VIT 20: potency 1.55 * (4.8 + 23 / 4) = 16.3525;
        -- 1.15 * 16.3525 + 0.25 * 23 + 0.1 * 20 = 26.555375.
        local magicDamage = load()
        local cure = magicDamage.healAmount(mobHealer(1), nil, 1000)
        assert(near(cure, 26.555375, 1e-6), 'Lv1 mob Cure should be 26.56, got ' .. tostring(cure))
        assert(cure / 122 > 0.2, 'a Lv1 ally Cure restores over a fifth of a Lv1 player\'s 122 HP')
        assert(near(magicDamage.healAmount(mobHealer(1), nil, 2000), 2 * cure), 'magnitude scales the mob heal')
    end)

    it('centres a Lv50 mob Cure in the observed geared healer band', function()
        local magicDamage = load()
        local cure = magicDamage.healAmount(mobHealer(50), nil, 1000)
        assert(near(cure, 620.510625, 1e-6), 'Lv50 mob Cure should be 620.51, got ' .. tostring(cure))
        assert(cure >= 601 and cure <= 635, 'Lv50 mob Cure sits inside 601-635')
        local lv15 = magicDamage.healAmount(mobHealer(15), nil, 1000)
        local lv30 = magicDamage.healAmount(mobHealer(30), nil, 1000)
        assert(cure > lv30 and lv30 > lv15 and lv15 > 26.6, 'mob heals rise with level')
    end)

    it('adds authored pool potency and keeps authored stats above the expected line', function()
        local magicDamage = load()
        -- MND 40 replaces the expected 23: potency 1.55 * (4.8 + 10) + 10 = 32.94;
        -- 1.15 * 32.94 + 0.25 * 40 + 0.1 * 20 = 49.881.
        local caster = mobHealer(1, { [bahamut.modifier.HEALING_MAGIC_POTENCY] = 10, [bahamut.modifier.MIND] = 40 })
        assert(near(magicDamage.healAmount(caster, nil, 1000), 49.881, 1e-6))
        local weak = mobHealer(1, { [bahamut.modifier.MIND] = 3, [bahamut.modifier.VITALITY] = 2 })
        assert(near(magicDamage.healAmount(weak, nil, 1000), 26.555375, 1e-6),
            'mob stats below the expected line read as expected')
    end)

    it('keeps player casters on their own mods', function()
        local magicDamage = load()
        local player = healer(22, {})
        player.actorId = 0x10000001
        assert(magicDamage.healAmount(player, nil, 1000) == 0, 'a naked player with no potency heals 0 before the floor')
    end)

    it('shares one Curaga pool among the members it reaches', function()
        local magicDamage = load()
        local function shares(pool, hps, maxHps)
            local level = magicDamage.partyHealLevel(pool, hps, maxHps)
            local result = {}
            for index, hp in ipairs(hps) do
                result[index] = magicDamage.partyHealShare(pool, level, hp, maxHps[index])
            end

            return result
        end

        local lone = shares(2000, { 1000 }, { 5000 })
        assert(near(lone[1], 1000), 'a lone member takes at most half the pool')
        local two = shares(2000, { 1000, 1000 }, { 5000, 5000 })
        assert(near(two[1], 1000) and near(two[2], 1000), 'two equally hurt members take half each')
        local four = shares(2000, { 1000, 1000, 1000, 1000 }, { 5000, 5000, 5000, 5000 })
        for index = 1, 4 do
            assert(near(four[index], 500, 1e-6), 'four equally hurt members take a quarter each')
        end

        -- The pool covers every missing HP (120 + 700 + 700 + 600 = 2120).
        local nearlyFull = shares(2200, { 4880, 4300, 4300, 4400 }, { 5000, 5000, 5000, 5000 })
        assert(near(nearlyFull[1], 120), 'a nearly full member takes only its missing HP')
        assert(near(nearlyFull[2], 700) and near(nearlyFull[3], 700) and near(nearlyFull[4], 600),
            'the remainder flows to the hurt members')
        -- A pool that cannot cover them raises the hurt members first.
        local short = shares(2000, { 4880, 1000, 1000, 1000 }, { 5000, 5000, 5000, 5000 })
        assert(near(short[1], 0), 'a nearly full member waits while hurt members are raised')
        for index = 2, 4 do
            assert(near(short[index], 2000 / 3, 1e-3), 'the hurt members share the pool')
        end

        local full = shares(2000, { 5000, 1000 }, { 5000, 5000 })
        assert(near(full[1], 0) and near(full[2], 1000), 'a full member takes nothing')
        assert(near(magicDamage.partyHealLevel(2000, { 4000, 4500 }, { 5000, 5000 }), 1),
            'the level is 1 when the pool covers every missing HP')
    end)

    it('raises the lowest HP fraction first when the pool cannot cover everyone', function()
        local magicDamage = load()
        local hps = { 1000, 3000, 4000 }
        local maxHps = { 5000, 5000, 5000 }
        local pool = 2400
        local level = magicDamage.partyHealLevel(pool, hps, maxHps)
        local total = 0
        for index, hp in ipairs(hps) do
            total = total + magicDamage.partyHealShare(pool, level, hp, maxHps[index])
        end

        assert(total <= pool and total > pool - 1e-3, 'the level spends the pool, got ' .. tostring(total))
        assert(near(level, 0.82, 1e-3), 'the common HP level should be 0.82, got ' .. tostring(level))
        assert(near(magicDamage.partyHealShare(pool, level, 1000, 5000), 1200, 1e-2),
            'the lowest member is capped at half the pool')
        assert(near(magicDamage.partyHealShare(pool, level, 3000, 5000), 1100, 1e-2),
            'the middle member is raised to the common level')
        assert(near(magicDamage.partyHealShare(pool, level, 4000, 5000), 100, 1e-2),
            'the healthiest member gets what is left')
    end)
end)
