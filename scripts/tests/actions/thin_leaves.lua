-----------------------------------
-- Spec: Thin action leaves
-- Pins the rules these leaves delegate to class and job utilities.
-----------------------------------

dofile('scripts/enum/trait.lua')
dofile('scripts/enum/status_effect.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/hit.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/globals/class_utils/traits.lua')
dofile('scripts/globals/class_utils/archer.lua')
dofile('scripts/globals/class_utils/lancer.lua')
dofile('scripts/globals/class_utils/marauder.lua')
dofile('scripts/globals/class_utils/pugilist.lua')
dofile('scripts/globals/job_utils/white_mage.lua')

describe('Raging Strike leaf', function()
    local ability = dofile('scripts/actions/abilities/raging_strike.lua')

    local function holder(isPlayer, held)
        local removed = {}
        local caster =
        {
            isPlayer = isPlayer,
            hasTrait = function() return false end,
            statusEffects =
            {
                getStatusEffect = function(statusId)
                    assert(statusId == bahamut.statusEffect.RAGING_STRIKE2)
                    return held
                end,
                removeStatusEffect = function(effect, container, message)
                    removed[#removed + 1] = { effect, container, message }
                end,
            },
        }
        return caster, removed
    end

    local function recorder()
        local log = {}
        local action =
        {
            doAction = function() log[#log + 1] = 'doAction' end,
            tryStatus = function(_, recipient, _, _, enabled)
                log[#log + 1] = 'tryStatus'
                assert(enabled == true)
                log.statusRecipient = recipient
            end,
        }
        return action, log
    end

    it('seeds a magnitude of 100 and 150 with Enhanced Raging Strike', function()
        local plain, enhanced = {}, {}
        local caster = { hasTrait = function() return false end }
        assert(ability.onAbilityStart(caster, {}, plain) == 0)
        assert(plain.statusMagnitude == 100)

        caster.hasTrait = function(traitId)
            assert(traitId == bahamut.trait.ENHANCED_RAGING_STRIKE)
            return true
        end
        assert(ability.onAbilityStart(caster, {}, enhanced) == 0)
        assert(enhanced.statusMagnitude == 150)
    end)

    it('resolves and applies the status on itself when not held', function()
        local caster, removed = holder(true, nil)
        local action, log = recorder()
        ability.onUseAbility(caster, {}, {}, action, {})
        assert(log[1] == 'doAction' and log[2] == 'tryStatus' and #log == 2)
        assert(log.statusRecipient == caster)
        assert(#removed == 0)
    end)

    it('consumes a held buff with the consumed message for a player', function()
        local held = { getStatusEffectId = function() error('player removal passes the effect') end }
        local caster, removed = holder(true, held)
        local container = {}
        local action, log = recorder()
        ability.onUseAbility(caster, {}, {}, action, container)
        assert(#log == 0)
        assert(#removed == 1 and removed[1][1] == held and removed[1][2] == container)
        assert(removed[1][3] == bahamut.gameMessage.EFFECT_CONSUMED)
    end)

    it('removes a held buff by id with no message for a mob', function()
        local held = { getStatusEffectId = function() return 4242 end }
        local caster, removed = holder(false, held)
        local action, log = recorder()
        ability.onUseAbility(caster, {}, {}, action, {})
        assert(#log == 0)
        assert(#removed == 1 and removed[1][1] == 4242 and removed[1][2] == nil and removed[1][3] == nil)
    end)
end)

describe('Blissful Mind leaf', function()
    local ability = dofile('scripts/actions/abilities/blissful_mind.lua')

    it('raises the status tier with Enhanced Blissful Mind and ticks each second', function()
        local params = {}
        ability.onAbilityStart({ hasTrait = function() return false end }, {}, params)
        assert(params.statusTier == nil and params.statusTick == 1)

        ability.onAbilityStart(
            {
                hasTrait = function(traitId)
                    assert(traitId == bahamut.trait.ENHANCED_BLISSFUL_MIND)
                    return true
                end,
            }, {}, params)
        assert(params.statusTier == 2 and params.statusTick == 1)
    end)

    it('pays a full store out by its magnitude', function()
        local full = { getMagnitude = function() return 700 end }
        local mp, removed = {}, {}
        local caster =
        {
            actorId = 7,
            statusEffects =
            {
                getStatusEffect = function(statusId)
                    if statusId == bahamut.statusEffect.FULLY_BLISSFUL_MIND then return full end
                end,
                removeStatusEffect = function(effect, _, message) removed[#removed + 1] = { effect, message } end,
            },
        }
        local container = { addMPAction = function(actorId, message, amount) mp[#mp + 1] = { actorId, message, amount } end }
        ability.onUseAbility(caster, caster, {}, {}, container)
        assert(#mp == 1 and mp[1][1] == 7 and mp[1][2] == bahamut.gameMessage.MP_RECOVERED and mp[1][3] == 700)
        assert(#removed == 1 and removed[1][1] == full and removed[1][2] == bahamut.gameMessage.EFFECT_CONSUMED)
    end)
end)

describe('Quelling Strike leaf', function()
    local ability = dofile('scripts/actions/abilities/quelling_strike.lua')

    local function run(trait, held, actorId)
        local removed, log, tp = {}, {}, {}
        local caster =
        {
            actorId = actorId or 7,
            addTP = function(amount) tp[#tp + 1] = amount end,
            hasTrait = function(traitId)
                assert(traitId == bahamut.trait.ENHANCED_QUELLING_STRIKE)
                return trait
            end,
            statusEffects =
            {
                getStatusEffect = function(statusId)
                    assert(statusId == bahamut.statusEffect.RAGING_STRIKE2)
                    return held
                end,
                removeStatusEffect = function(effect) removed[#removed + 1] = effect end,
            },
        }
        local action =
        {
            doAction = function() log[#log + 1] = 'doAction' end,
            tryStatus = function(_, recipient, _, _, enabled)
                assert(recipient == caster and enabled == true)
                log[#log + 1] = 'tryStatus'
            end,
        }
        local params = {}
        ability.onUseAbility(caster, {}, params, action, {})
        return params, removed, log, tp
    end

    it('seeds 300, or 450 with the trait, and applies the status', function()
        local params, removed, log = run(false, nil)
        assert(params.statusMagnitude == 300 and params.tpCost == nil and #removed == 0)
        assert(log[1] == 'doAction' and log[2] == 'tryStatus' and #log == 2)
        assert(select(1, run(true, nil)).statusMagnitude == 450)
    end)

    it('spends the held Raging Strike stacks as 100 TP each', function()
        for stacks, expected in pairs({ [0] = 0, [2] = 200, [3] = 300 }) do
            local held = { getExtra = function() return stacks end }
            local params, removed, _, tp = run(false, held)
            assert(params.tpCost == nil and #removed == 1 and removed[1] == held)
            assert(#tp == (expected > 0 and 1 or 0) and (tp[1] or 0) == expected,
                stacks .. ' stacks should grant ' .. expected .. ' TP')
        end
    end)

    it('gives a mob no TP for its Raging Strike', function()
        local held = { getExtra = function() return 3 end }
        local _, removed, _, tp = run(false, held, 0x40000001)
        assert(#removed == 1 and #tp == 0)
    end)
end)

describe('Sucker Punch and Demolish leaves', function()
    local suckerPunch = dofile('scripts/actions/weaponskills/sucker_punch.lua')
    local demolish = dofile('scripts/actions/weaponskills/demolish.lua')

    local function cast(isCombo, landed, direction)
        local absorbed = {}
        local action =
        {
            param = direction,
            hasLanded = function() return landed end,
            doAction = function() end,
        }
        local container = { addMPAbsorbAction = function(actorId, message, amount) absorbed[#absorbed + 1] = { actorId, message, amount } end }
        suckerPunch.onUseWeaponSkill({ actorId = 9 }, {}, { basePotency = 200, isCombo = isCombo }, action, container)
        return absorbed, action
    end

    it('returns MP on a landed side hit from the damage dealt', function()
        local absorbed, action = cast(false, true, bahamut.hitDirection.RIGHT)
        assert(action.amount == 200)
        assert(#absorbed == 1 and absorbed[1][1] == 9 and absorbed[1][2] == bahamut.gameMessage.MP_RECOVERED_FOLLOWUP)
        assert(absorbed[1][3] == 0.30 * 200)
        assert(cast(true, true, bahamut.hitDirection.LEFT)[1][3] == (0.40 * 200) + 180)
    end)

    it('returns nothing on a miss or a front hit', function()
        assert(#cast(false, false, bahamut.hitDirection.RIGHT) == 0)
        assert(#cast(false, true, bahamut.hitDirection.FRONT) == 0)
    end)

    it('Demolish dispels only on a combo and only an effect that exists', function()
        for _, case in ipairs({ { false, true, 0 }, { true, false, 0 }, { true, true, 1 } }) do
            local removals, seenMessage = 0, nil
            local target =
            {
                statusEffects =
                {
                    getRandomEffectByFlag = function(flag)
                        assert(flag == bahamut.statusEffectFlags.LOSE_ON_DISPEL)
                        return case[2] and { name = 'held' } or nil
                    end,
                    removeStatusEffect = function(_, _, message)
                        removals = removals + 1
                        seenMessage = message
                    end,
                },
            }
            local action = { doAction = function() end }
            demolish.onUseWeaponSkill({}, target, { basePotency = 50, isCombo = case[1] }, action, {})
            assert(action.amount == 50 and removals == case[3])
            assert(removals == 0 or seenMessage == bahamut.gameMessage.EFFECT_DISPELLED)
        end
    end)
end)

describe('Invigorate and Provoke leaves', function()
    local invigorate = dofile('scripts/actions/abilities/invigorate.lua')
    local provoke = dofile('scripts/actions/abilities/provoke.lua')

    it('Invigorate seeds 100, 120 in Drachen Mail, and 15 s more with the trait', function()
        local function start(trait, mail)
            local params = { statusDuration = 60 }
            local caster =
            {
                hasTrait = function(traitId)
                    assert(traitId == bahamut.trait.ENHANCED_INVIGORATE)
                    return trait
                end,
                hasItemEquippedInSlot = function(itemId, slot)
                    assert(itemId == bahamut.item.DRACHEN_MAIL and slot == bahamut.equipmentSlot.BODY)
                    return mail
                end,
            }
            assert(invigorate.onAbilityStart(caster, {}, params) == 0)
            return params
        end
        local plain, enhanced = start(false, false), start(true, true)
        assert(plain.statusMagnitude == 100 and plain.statusDuration == 60)
        assert(enhanced.statusMagnitude == 120 and enhanced.statusDuration == 75)
    end)

    it('Provoke seeds Enhanced Provoke and sets flat enmity', function()
        local params = {}
        local caster =
        {
            hasTrait = function(traitId)
                assert(traitId == bahamut.trait.ENHANCED_PROVOKE)
                return true
            end,
            getLevel = function() return 40 end,
        }
        assert(provoke.onAbilityStart(caster, {}, params) == 0)
        assert(params.statusChance == 1.0 and params.statusMagnitude == 20)
        local action = { doAction = function() end }
        provoke.onUseAbility(caster, {}, params, action, {})
        assert(action.enmity == 550)
        caster.hasTrait = function() return false end
        local plain = {}
        provoke.onAbilityStart(caster, {}, plain)
        assert(plain.statusChance == nil and plain.statusMagnitude == nil)
    end)
end)
