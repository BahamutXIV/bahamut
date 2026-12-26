-----------------------------------
-- Spec: Attack Delay and Recast
-----------------------------------

dofile('scripts/enum/action.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/status_effect.lua')
dofile('scripts/enum/trait.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/tests/helpers/action_owners.lua').load(dofile)

describe('attack delay and recast', function()
    it('seeds the equipped weapon delay in action params', function()
        local seen
        local module =
        {
            onAbilityStart = function(caster, target, params)
                seen = params.sourceWeaponDelayMs
            end,
        }
        local source = { statusEffects = { getStatusEffect = function() end } }
        bahamut.actions.run(module, source, source,
            { commandType = bahamut.commandType.ABILITY, sourceWeaponDelayMs = 2900 })
        assert(seen == 2900)
    end)

    it('Hundred Fists subtracts and restores 33 percent of weapon delay', function()
        local delay = 2900
        local caster =
        {
            getMod = function(id)
                assert(id == bahamut.modifier.DELAY)
                return delay
            end,
            subtractMod = function(id, amount) delay = delay - amount end,
            addMod = function(id, amount) delay = delay + amount end,
            statusEffects = { removeStatusEffect = function() end },
        }
        local params = { sourceWeaponDelayMs = 2900 }
        local action = { doAction = function() end, tryStatus = function() end }
        local monk = dofile('scripts/globals/job_utils/monk.lua')
        monk.useHundredFists(caster, caster, params, action, {})
        assert(params.statusMagnitude == 957)
        local effect = { getMagnitude = function() return params.statusMagnitude end }
        local hundredFists = dofile('scripts/effects/hundred_fists.lua')
        hundredFists.onGain(caster, effect, {})
        assert(delay == 1943)
        monk.useHundredFists(caster, caster, params, action, {})
        assert(params.statusMagnitude == 957)
        hundredFists.onLose(caster, effect, {})
        hundredFists.onGain(caster, effect, {})
        assert(delay == 1943)
        hundredFists.onLose(caster, effect, {})
        assert(delay == 2900)
    end)

    it('all Swift recast scripts reduce their catalog milliseconds', function()
        local cases =
        {
            { 'taunt',            bahamut.trait.SWIFT_TAUNT,            60000,  45000 },
            { 'aegis_boon',       bahamut.trait.SWIFT_AEGIS_BOON,       60000,  45000 },
            { 'blood_for_blood',  bahamut.trait.SWIFT_BLOOD_FOR_BLOOD,  60000,  45000 },
            { 'chameleon',        bahamut.trait.SWIFT_CHAMELEON,        180000, 120000 },
            { 'bloodbath',        bahamut.trait.SWIFT_BLOODBATH,        60000,  45000 },
            { 'foresight',        bahamut.trait.SWIFT_FORESIGHT,        60000,  45000 },
            { 'necrogenesis',     bahamut.trait.SWIFT_NECROGENESIS,     90000,  60000 },
            { 'dark_seal',        bahamut.trait.SWIFT_DARK_SEAL,        90000,  60000 },
            { 'shroud_of_saints', bahamut.trait.SWIFT_SHROUD_OF_SAINTS, 180000, 120000 },
            { 'sacred_prism',     bahamut.trait.SWIFT_SACRED_PRISM,     90000,  60000 },
        }
        for _, row in ipairs(cases) do
            local module = dofile('scripts/actions/abilities/' .. row[1] .. '.lua')
            for _, learned in ipairs({ false, true }) do
                local seen
                local caster =
                {
                    hasTrait = function(id) return learned and id == row[2] end,
                    statusEffects = { getStatusEffect = function() end },
                }
                local override = bahamut.actions.run(
                    {
                        onAbilityStart = module.onAbilityStart,
                        onUseAbility = function(source, target, params) seen = params.recastTimeMs end,
                    }, caster, caster,
                    { commandType = bahamut.commandType.ABILITY, recastTimeMs = row[3] })
                assert(seen == (learned and row[4] or row[3]), row[1])
                assert(override == (learned and row[4] or nil), row[1])
            end
        end
    end)

    it('leaves a zero catalog recast to native fallback publication', function()
        local taunt = dofile('scripts/actions/abilities/taunt.lua')
        local seen
        local caster =
        {
            hasTrait = function(id) return id == bahamut.trait.SWIFT_TAUNT end,
            statusEffects = { getStatusEffect = function() end },
        }
        local override = bahamut.actions.run(
            {
                onAbilityStart = taunt.onAbilityStart,
                onUseAbility = function(source, target, params) seen = params.recastTimeMs end,
            }, caster, caster,
            { commandType = bahamut.commandType.ABILITY, recastTimeMs = 0 })
        assert(seen == -15000)
        assert(override == nil)
    end)

    it('Collusion gear and the Thundara combo retain their recast values', function()
        -- Fighter's Gauntlets shorten the recast and the Gallant Surcoat does not.
        for _, row in ipairs({ { 8071403, 13, 80000 }, { 8032701, 10, 90000 } }) do
            local params = { recastTimeMs = 90000 }
            local caster =
            {
                hasItemEquippedInSlot = function(item, slot)
                    return item == row[1] and slot == row[2]
                end,
            }
            bahamut.jobUtils.warrior.applyCollusionGearBonus(caster, params)
            assert(params.recastTimeMs == row[3])
        end

        local spell = { id = 27314, recastTimeMs = 30000, basePotency = 500 }
        bahamut.classUtils.thaumaturge.applyThunderCombo(spell)
        assert(spell.recastTimeMs == 15000)
    end)

    it('Fists of Wind floors weaponskill recast at eighty percent', function()
        local wind = dofile('scripts/effects/fists_of_wind.lua')
        for _, kind in ipairs(
            { bahamut.commandType.WEAPONSKILL, bahamut.commandType.ABILITY, bahamut.commandType.SPELL,
                bahamut.commandType.AUTO_ATTACK, bahamut.commandType.RANGE,
            }) do
            local command = { recastTimeMs = 10001, getCommandType = function() return kind end }
            wind.onCommandStart({}, {}, command, {})
            assert(command.recastTimeMs == (kind == bahamut.commandType.WEAPONSKILL and 8000 or 10001))
        end
    end)
end)
