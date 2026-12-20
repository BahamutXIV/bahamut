-----------------------------------
-- Spec: Parry and Block
-----------------------------------

dofile('scripts/tests/helpers/expected_stats.lua')

describe('parry block', function()
    local function load(randomValue)
        local chunk, err = loadfile('scripts/combat/parry_block.lua')
        assert(chunk, 'failed to load combat/parry_block.lua: ' .. tostring(err))
        local env =
        {
            tonumber = tonumber,
            math = {},
            bahamut = { stats = { expectedForLevel = bahamut.test.expectedStats } },
        }
        for name, value in pairs(math) do
            env.math[name] = value
        end

        env.math.random = function()
            return randomValue or 0.5
        end
        setfenv(chunk, env)
        return chunk()
    end

    local parryBlock = load()

    local function close(actual, expected, label)
        assert(math.abs(actual - expected) < 1e-9,
            label .. ' should be ' .. expected .. ', got ' .. actual)
    end

    local function within(actual, low, high, label)
        assert(actual >= low and actual <= high,
            label .. ' should sit in [' .. low .. ', ' .. high .. '], got ' .. actual)
    end

    -- Wilson 95 percent bands from
    -- xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv rows A04-A06.
    -- Item 4100502, a Lv23 buckler, carries an item-sheet effect rate of 31.
    it('blocks a Lv30 mob from a shielded Lv27 player inside the joined band', function()
        local outcome, rate = parryBlock.rate({ targetCanBlock = 1, targetBlockRate = 31 }, 30, 27)
        assert(outcome == parryBlock.BLOCK, 'a CAN_BLOCK defender should attempt a block')
        close(rate, 23.2, 'the shielded Lv27 block rate')
        within(rate, 18.2, 44.2, 'the shielded block rate')
    end)

    it('parries a Lv30 mob from an unshielded Lv27 player inside the joined band', function()
        local outcome, rate = parryBlock.rate({}, 30, 27)
        assert(outcome == parryBlock.PARRY, 'a defender without CAN_BLOCK should attempt a parry')
        close(rate, 11.5, 'the unshielded Lv27 parry rate')
        within(rate, 4, 42, 'the unshielded parry rate')
    end)

    it('parries a +8 boss inside the pooled band', function()
        local _, rate = parryBlock.rate({}, 58, 50)
        close(rate, 9, 'the Lv50 parry rate against a Lv58 boss')
        within(rate, 0.8, 9.8, 'the pooled +8 boss parry rate')
    end)

    it('adds rating and raw rate modifiers and clamps', function()
        close(parryBlock.blockRate(0, 50, 3), 33, 'BLOCK_RATE 50 and a raw 3')
        close(parryBlock.parryRate(0, 40, 2), 19, 'PARRY 40 and a raw 2')
        close(parryBlock.blockRate(0, 50, 3, 10), 34, 'ten DEX above expected adds one block point')
        close(parryBlock.parryRate(0, 40, 2, 10), 19.7, 'ten DEX above expected adds 0.7 parry points')
        close(parryBlock.parryRate(0, 40, 2, -10), 18.3, 'ten DEX below expected removes 0.7 parry points')
        close(parryBlock.blockRate(0, 1000, 0), 75, 'block should cap at 75')
        close(parryBlock.parryRate(0, 1000, 0), 30, 'parry should cap at 30')
        close(parryBlock.parryRate(40, 0, 0), 0, 'parry should floor at 0')
    end)

    it('measures DEX against the expected DEX for the class at the defender level', function()
        local gla = bahamut.test.expectedStats(3, 27)
        local shield = { targetCanBlock = 1, targetBlockRate = 31, targetClassId = 3 }
        local plain = { targetClassId = 3 }
        for _, level in ipairs({ 1, 27, 50 }) do
            local expected = bahamut.test.expectedStats(3, level)
            plain.targetDexterity = expected.dexterity
            shield.targetDexterity = expected.dexterity
            local _, parry = parryBlock.rate(plain, level + 3, level)
            local _, block = parryBlock.rate(shield, level + 3, level)
            close(parry, 11.5, 'an expected GLA parry at level ' .. level)
            close(block, 23.2, 'an expected shielded GLA block at level ' .. level)
        end

        plain.targetDexterity = gla.dexterity + 20
        shield.targetDexterity = gla.dexterity + 20
        local _, parry = parryBlock.rate(plain, 30, 27)
        local _, block = parryBlock.rate(shield, 30, 27)
        close(parry, 11.5 + 1.4, 'twenty DEX above expected parries 1.4 points more')
        close(block, 23.2 + 2, 'twenty DEX above expected blocks 2 points more')
    end)

    it('reads a command without defender DEX or VIT as expected', function()
        close(parryBlock.dexterityOffset({}, 27), 0, 'a missing DEX')
        close(parryBlock.vitalityOffset({}, 27), 0, 'a missing VIT')
        close(parryBlock.dexterityOffset({ targetDexterity = 100, targetClassId = 4 }, 26), 100 - 82,
            'an MRD with DEX 100')
        close(parryBlock.vitalityOffset({ targetVitality = 130, targetClassId = 4 }, 26), 30,
            'an MRD with VIT 130')
    end)

    it('draws once and lands the outcome below its rate', function()
        assert(load(0.10).roll({}, 30, 27) == parryBlock.PARRY, 'a 10 roll should parry at 11.5')
        assert(load(0.12).roll({}, 30, 27) == parryBlock.NONE, 'a 12 roll should miss an 11.5 parry')
        assert(load(0.23).roll({ targetCanBlock = 1, targetBlockRate = 31 }, 30, 27) == parryBlock.BLOCK,
            'a 23 roll should block at 23.2')
        assert(load(0.24).roll({ targetCanBlock = 1, targetBlockRate = 31 }, 30, 27) == parryBlock.NONE,
            'a 24 roll should miss a 23.2 block')
    end)

    it('never defends a rear hit and draws nothing for it', function()
        local drawn = false
        local chunk = assert(loadfile('scripts/combat/parry_block.lua'))
        local env = { tonumber = tonumber, math = { max = math.max, min = math.min } }
        env.math.random = function()
            drawn = true
            return 0
        end
        setfenv(chunk, env)
        local rear = chunk()
        assert(rear.roll({ hitDirection = 4 }, 30, 27) == rear.NONE, 'a rear hit should never be defended')
        assert(not drawn, 'a rear hit should not draw')
    end)

    it('keeps half of a parried hit and cuts a block by level and BLOCK', function()
        close(parryBlock.defendedDamage(60, parryBlock.NONE, 3, 0), 60, 'an undefended hit')
        close(parryBlock.defendedDamage(60, parryBlock.PARRY, 3, 0), 30, 'a parried hit')
        close(parryBlock.blockCut(3, 10), 41, 'the block cut from a +3 attacker with BLOCK 10')
        close(parryBlock.defendedDamage(60, parryBlock.BLOCK, 3, 10), 35.4, 'a block with BLOCK 10')
        close(parryBlock.blockCut(0, 1000), 75, 'the block cut should cap at 75')
        close(parryBlock.blockCut(20, 0), 20, 'the block cut should floor at 20')
        close(parryBlock.blockCut(3, 10, 30), 44, 'thirty VIT above expected adds three cut points')
        close(parryBlock.blockCut(3, 10, -30), 38, 'thirty VIT below expected removes three cut points')
        close(parryBlock.defendedDamage(60, parryBlock.BLOCK, 3, 10, 30), 33.6, 'a block with extra VIT')
        close(parryBlock.defendedDamage(60, parryBlock.PARRY, 3, 10, 30), 30, 'VIT does not change a parry')
    end)
end)
