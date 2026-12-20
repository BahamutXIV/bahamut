-----------------------------------
-- Spec: Weaponskill Potency
-- Pins the TP-keyed base potency table of the player weaponskills and the
-- potency, crit and enmity extras their hooks add. The rule is:
-- round(105 * tpMult * aoe * hotfix / hits)
-- 105 is the Fast Blade reference opener at 1000 TP. The seven fitted rows
-- and ten weighted rows sit outside the rule.
-- This spec documents the rule and the
-- hook extras against its own table; the SQL column itself is pinned by
-- src/test/python/weaponskill_potency_tests.py.
-----------------------------------

describe('weaponskill potency table', function()
    local OPENER = 105

    -- name, id, tp cost, hits several enemies, hits, 1.22a hotfix, base_potency
    local rows =
    {
        { 'pummel',            27110, 1000, false, 1, false, 105 },
        { 'concussive_blow',   27111, 1500, false, 1, false, 105, weighted = true },
        { 'simian_thrash',     27112, 2000, false, 9, false, 20,  weighted = true },
        { 'aura_pulse',        27113, 1500, true,  1, true,  102 },
        { 'pounce',            27114, 1500, false, 1, false, 105, weighted = true },
        { 'demolish',          27115, 1500, false, 1, false, 116 },
        { 'howling_fist',      27116, 3000, false, 1, false, 189 },
        { 'sucker_punch',      27117, 1000, false, 1, false, 105 },
        { 'dragon_kick',       27118, 2000, false, 2, true,  78,  weighted = true },
        { 'haymaker',          27119, 250,  false, 1, false, 102, weighted = true },
        { 'fast_blade',        27150, 1000, false, 1, false, 105, fitted = true },
        { 'flat_blade',        27151, 1500, false, 1, false, 116 },
        { 'savage_blade',      27152, 1000, false, 1, false, 105 },
        { 'goring_blade',      27153, 3000, false, 1, true,  208 },
        { 'riot_blade',        27154, 2000, false, 1, true,  156 },
        { 'rage_of_halone',    27155, 1500, false, 5, false, 28,  weighted = true },
        { 'shield_bash',       27156, 250,  false, 1, false, 91,  fitted = true },
        { 'war_drum',          27157, 500,  true,  1, false, 76 },
        { 'phalanx',           27158, 250,  false, 1, false, 92,  fitted = true },
        { 'spirits_within',    27159, 3000, false, 1, false, 189 },
        { 'heavy_swing',       27190, 1000, false, 1, false, 105 },
        { 'skull_sunder',      27191, 1500, false, 1, false, 104, fitted = true },
        { 'steel_cyclone',     27192, 1000, true,  1, false, 84,  weighted = true },
        { 'brutal_swing',      27193, 1500, false, 1, false, 91,  fitted = true },
        { 'maim',              27194, 1500, false, 1, false, 116 },
        { 'godsbane',          27195, 3000, false, 3, false, 63 },
        { 'path_of_the_storm', 27196, 1500, false, 1, false, 116 },
        { 'whirlwind',         27197, 3000, true,  1, false, 151 },
        { 'fracture',          27198, 500,  false, 1, false, 85,  fitted = true },
        { 'overpower',         27199, 250,  true,  1, false, 71 },
        { 'heavy_shot',        27228, 1000, false, 1, false, 105 },
        { 'leaden_arrow',      27229, 1500, false, 1, false, 116 },
        { 'wide_volley',       27230, 2000, true,  1, false, 113 },
        { 'quick_nock',        27231, 1000, true,  1, false, 84 },
        { 'rain_of_death',     27232, 3000, true,  1, false, 151 },
        { 'piercing_arrow',    27233, 1000, false, 1, false, 105 },
        { 'gloom_arrow',       27234, 1000, false, 1, false, 105 },
        { 'bloodletter',       27235, 1500, false, 1, false, 137, weighted = true },
        { 'shadowbind',        27236, 250,  false, 1, false, 89 },
        { 'true_thrust',       27269, 1000, false, 1, false, 105 },
        { 'leg_sweep',         27270, 1000, true,  1, false, 84 },
        { 'doom_spike',        27271, 3000, true,  1, false, 151 },
        { 'disembowel',        27272, 750,  false, 1, false, 100 },
        { 'heavy_thrust',      27273, 1500, false, 1, false, 116 },
        { 'vorpal_thrust',     27274, 1500, false, 1, false, 130, fitted = true },
        { 'impulse_drive',     27275, 1500, false, 1, false, 116 },
        { 'chaos_thrust',      27276, 3000, false, 6, false, 38,  weighted = true },
        { 'ring_of_talons',    27277, 2000, true,  1, false, 113 },
        { 'feint',             27278, 250,  false, 1, false, 89 },
        { 'full_thrust',       27279, 250,  false, 1, false, 95,  weighted = true },
    }

    local function tpMultiplier(tp)
        if tp < 1000 then
            return 0.8 + tp / 5000
        end

        return ({ [1000] = 1.0, [1500] = 1.1, [2000] = 1.35, [3000] = 1.8 })[tp]
    end

    local function derived(row)
        local value = OPENER * tpMultiplier(row[3]) * (row[4] and 0.8 or 1) * (row[6] and 1.1 or 1) / row[5]
        return math.floor(value + 0.5 + 1e-9)
    end

    it('covers the fifty player weaponskills once', function()
        local seenNames, seenIds, count = {}, {}, 0
        for _, row in ipairs(rows) do
            assert(not seenNames[row[1]] and not seenIds[row[2]], row[1] .. ' should appear once')
            seenNames[row[1]], seenIds[row[2]] = true, true
            count = count + 1
        end

        assert(count == 50, 'expected 50 player weaponskills, got ' .. count)
    end)

    it('keeps the seven fitted values', function()
        local fitted =
        {
            fast_blade = 105,
            shield_bash = 91,
            phalanx = 92,
            skull_sunder = 104,
            brutal_swing = 91,
            fracture = 85,
            vorpal_thrust = 130,
        }
        local seen = 0
        for _, row in ipairs(rows) do
            if row.fitted then
                assert(row[7] == fitted[row[1]], row[1] .. ' should keep its fitted potency')
                seen = seen + 1
            else
                assert(fitted[row[1]] == nil, row[1] .. ' should be marked fitted')
            end
        end

        assert(seen == 7, 'expected seven fitted rows, got ' .. seen)
    end)

    it('keeps the ten weighted values off the scale', function()
        -- Recast, proc and combo weights. The doc lists each one.
        local weighted =
        {
            concussive_blow = 105,
            pounce = 105,
            simian_thrash = 20,
            haymaker = 102,
            rage_of_halone = 28,
            dragon_kick = 78,
            steel_cyclone = 84,
            bloodletter = 137,
            chaos_thrust = 38,
            full_thrust = 95,
        }
        local seen = 0
        for _, row in ipairs(rows) do
            if row.weighted then
                assert(row[7] == weighted[row[1]], row[1] .. ' should keep its weighted potency')
                seen = seen + 1
            else
                assert(weighted[row[1]] == nil, row[1] .. ' should be marked weighted')
            end
        end

        assert(seen == 10, 'expected ten weighted rows, got ' .. seen)
    end)

    it('derives every other base potency from the TP scale', function()
        for _, row in ipairs(rows) do
            if not row.fitted and not row.weighted then
                assert(derived(row) == row[7], row[1] .. ' should derive to ' .. row[7] .. ', got ' .. derived(row))
            end
        end
    end)

    it('pins the multi-hit, area and hotfix rows the scale touches', function()
        local byName = {}
        for _, row in ipairs(rows) do
            byName[row[1]] = row[7]
        end

        -- Per-hit potency: the whole-action multiplier is split across the hits.
        assert(byName.godsbane == 63 and byName.simian_thrash == 20 and byName.rage_of_halone == 28
            and byName.chaos_thrust == 38 and byName.dragon_kick == 78)
        -- Area skills carry 0.8 of the single-target value.
        assert(byName.quick_nock == 84 and byName.leg_sweep == 84 and byName.whirlwind == 151)
        -- The 1.22a hotfix adds 0.1 to the four skills it raised.
        assert(byName.aura_pulse == 102 and byName.goring_blade == 208 and byName.riot_blade == 156)
    end)
end)

describe('weaponskill hook extras', function()
    local env

    local function load(path)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    setup(function()
        env = setmetatable({ bahamut = {} }, { __index = _G })
        env._G = env
        env.dofile = function(path)
            local chunk, err = loadfile(path)
            assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            return chunk()
        end
        -- The sandbox requires its own copy of a shared file, never the host's.
        env.require = function(name)
            return env.dofile('scripts/' .. name .. '.lua')
        end
        for _, path in ipairs(
            {
                'scripts/utils/utils.lua',
                'scripts/enum/action.lua',
                'scripts/enum/trait.lua',
                'scripts/enum/modifier.lua',
                'scripts/enum/status_effect.lua',
                'scripts/enum/game_message.lua',
                'scripts/enum/item.lua',
                'scripts/enum/aoe.lua',
                'scripts/enum/hit.lua',
            }) do
            env.dofile(path)
        end

        dofile('scripts/tests/helpers/action_owners.lua').load(env.dofile)
    end)

    local function hook(skill, name, params)
        local leaf = load('scripts/actions/weaponskills/' .. skill .. '.lua')
        assert(leaf[name] ~= nil, skill .. ' should define ' .. name)
        leaf[name]({}, {}, params)
        return params
    end

    it('scales the positional potency', function()
        for _, row in ipairs(
            { { 'fast_blade', 120 }, { 'pummel', 125 }, { 'impulse_drive', 125 },
                { 'brutal_swing', 120 },
            }) do
            local params = hook(row[1], 'onPositional', { basePotency = 100 })
            assert(params.basePotency == row[2], row[1] .. ' positional should scale to ' .. row[2])
        end
    end)

    it('scales the combo potency', function()
        for _, row in ipairs({ { 'concussive_blow', 150 }, { 'howling_fist', 150 }, { 'simian_thrash', 150 } }) do
            local params = hook(row[1], 'onCombo', { basePotency = 100 })
            assert(params.basePotency == row[2], row[1] .. ' combo should scale to ' .. row[2])
        end

        -- 105 * 1.076 is the 113 that fit the retail combo hits.
        local savage = hook('savage_blade', 'onCombo', { basePotency = 105 }).basePotency
        assert(math.abs(savage - 112.98) < 1e-9, 'Savage Blade combo should scale 105 to 112.98, got ' .. savage)
    end)

    it('adds crit rating on the combo and from the rear', function()
        for _, row in ipairs(
            { { 'impulse_drive', 'bonusCritRate', 200 }, { 'chaos_thrust', 'bonusCritRate', 100 },
                { 'ring_of_talons', 'bonusCritRate', 100 }, { 'steel_cyclone', 'bonusCritRate', 200 },
                { 'godsbane', 'critRateBonus', 200 },
            }) do
            local params = hook(row[1], 'onCombo', {})
            assert(params[row[2]] == row[3], row[1] .. ' combo should set ' .. row[2] .. ' to ' .. row[3])
        end

        assert(hook('vorpal_thrust', 'onPositional', {}).bonusCritRate == 200,
            'Vorpal Thrust from the rear should add crit rating')
    end)

    it('adds the combo enmity multipliers', function()
        for _, row in ipairs({ { 'skull_sunder', 2.75 }, { 'flat_blade', 5.5 }, { 'spirits_within', 2.5 } }) do
            local params = hook(row[1], 'onCombo', {})
            assert(params.enmityModifier == row[2], row[1] .. ' combo should set enmityModifier to ' .. row[2])
        end
    end)

    it('adds 0.2 crit damage to Chaos Thrust on every use', function()
        local params = hook('chaos_thrust', 'onWeaponSkillStart', {})
        assert(params.critDamageBonus == 0.2, 'Chaos Thrust should add 0.2 to its crit multiplier')
    end)

    it('turns the Quick Nock combo into five hits at half the opener each', function()
        local params = hook('quick_nock', 'onCombo', { basePotency = 84, numHits = 1, aoeType = 2, aoeTarget = 1 })
        assert(params.basePotency == 52.5 and params.numHits == 5, 'each combo hit should carry 0.5 of the opener')
        assert(params.aoeType == 2 and params.aoeTarget == 1, 'the combo should leave area params to native fan-out')
        local override = load('scripts/actions/weaponskills/quick_nock.lua').aoeOverride
        assert(override.onCombo and override.shape == env.bahamut.aoeType.NONE and
            override.origin == env.bahamut.aoeOrigin.SELF, 'the combo override should select the primary target alone')
    end)

    it('narrows the Aerora and Stonera combos to the primary target', function()
        for _, name in ipairs({ 'aerora', 'stonera' }) do
            local override = load('scripts/actions/spells/' .. name .. '.lua').aoeOverride
            assert(override ~= nil and override.onCombo and override.shape == env.bahamut.aoeType.NONE and
                override.origin == env.bahamut.aoeOrigin.TARGET, name .. ' combo should select the primary target alone')
        end
    end)

    it('scales Spirits Within by the caster HP and keeps full HP at the base', function()
        local leaf = load('scripts/actions/weaponskills/spirits_within.lua')
        for _, row in ipairs({ { 100, 189 }, { 50, 113.4 }, { 0, 37.8 } }) do
            local params = { basePotency = 189 }
            leaf.onUseWeaponSkill({ getHPP = function() return row[1] end }, {}, params,
                { doAction = function() end }, {})
            assert(math.abs(params.basePotency - row[2]) < 1e-9,
                'Spirits Within at ' .. row[1] .. ' percent HP should scale to ' .. row[2])
        end
    end)

    it('adds War Drum enmity of 380 at every caster level', function()
        local leaf = load('scripts/actions/weaponskills/war_drum.lua')
        for _, row in ipairs({ { 50, 380 }, { 25, 380 }, { 1, 380 } }) do
            local action = { enmity = 0, doAction = function() end }
            leaf.onUseWeaponSkill({ getLevel = function() return row[1] end }, {}, { basePotency = 76 }, action, {})
            assert(action.enmity == row[2], 'War Drum at Lv' .. row[1] .. ' should add ' .. row[2] .. ' enmity')
        end
    end)

    it('keeps the SQL potency for Maim', function()
        local leaf = load('scripts/actions/weaponskills/maim.lua')
        local params = { basePotency = 116 }
        local action = { doAction = function() end }
        leaf.onUseWeaponSkill({}, {}, params, action, {})
        assert(params.basePotency == 116 and action.amount == 116, 'Maim should not overwrite its potency')
    end)
end)
