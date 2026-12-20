-----------------------------------
-- Class Utilities: Pugilist
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}

bahamut.classUtils.pugilist = bahamut.classUtils.pugilist or {}

-- Heal by caster level, linear between anchors.
-- Capture anchors: Lv26 200 (observed 199-201), Lv27 209 (observed
-- 204-215), Lv30 241, Lv50 580 (Warrior base). The amount holds 580 above
-- Lv50.
-- Lv6 is the learn level and anchors at 60 so a fresh Pugilist still heals.
-- The amount is linear up to the Lv26 capture and held at 60 below Lv6.
local SECOND_WIND_CURVE = { { 6, 60 }, { 26, 200 }, { 27, 209 }, { 30, 241 }, { 50, 580 } }

local function secondWindCurve(level)
    local first = SECOND_WIND_CURVE[1]
    if level <= first[1] then
        return first[2]
    end

    for i = 2, #SECOND_WIND_CURVE do
        local low = SECOND_WIND_CURVE[i - 1]
        local high = SECOND_WIND_CURVE[i]
        if level <= high[1] then
            return low[2] + (high[2] - low[2]) * (level - low[1]) / (high[1] - low[1])
        end
    end

    return SECOND_WIND_CURVE[#SECOND_WIND_CURVE][2]
end

function bahamut.classUtils.pugilist.applyComboPotencyBonus(params)
    params.basePotency = params.basePotency * 1.5
end

function bahamut.classUtils.pugilist.applyPositionalStatusChance(params, chance)
    params.statusChance = chance
end

function bahamut.classUtils.pugilist.useFistsStance(caster, target, params, action, actionContainer, statusId, otherStatusIds)
    local current = caster.statusEffects.getStatusEffect(statusId)
    if current ~= nil then
        caster.statusEffects.removeStatusEffect(
            current, actionContainer, bahamut.gameMessage.EFFECT_WORN_OFF)
        return
    end

    for _, otherStatusId in ipairs(otherStatusIds) do
        local other = caster.statusEffects.getStatusEffect(otherStatusId)
        if other ~= nil then
            caster.statusEffects.removeStatusEffect(
                other, actionContainer, bahamut.gameMessage.EFFECT_WORN_OFF)
        else
            -- A stance past its end is hidden from the lookup but still held until the sweep.
            caster.statusEffects.removeStatusEffect(otherStatusId)
        end
    end

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, caster, params, actionContainer, true)
end

function bahamut.classUtils.pugilist.useSecondWind(caster, target, params, action, actionContainer)
    local amount = secondWindCurve(caster.getLevel())

    -- Self-healing bypasses runtime variance, so this action rolls it:
    -- uniform 0.974-1.026 (+-2.6%).
    amount = bahamut.utils.clamp(amount * (0.974 + (math.random() * 0.052)), 0, 9999)

    if caster.getClass() == bahamut.classId.PUG then
        amount = amount + caster.getMod(bahamut.modifier.INTELLIGENCE) / 2
    end

    if caster.hasTrait(bahamut.trait.ENHANCED_SECOND_WIND) then
        amount = amount * 1.25
    end

    action.amount = amount
    action.doAction(caster, target, params, actionContainer)
end

function bahamut.classUtils.pugilist.useSuckerPunch(caster, target, params, action, actionContainer)
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    if action.hasLanded() and (action.param == bahamut.hitDirection.RIGHT or action.param == bahamut.hitDirection.LEFT) then
        local mpToReturn = 0

        if params.isCombo then
            mpToReturn = (0.40 * action.amount) + 180
        else
            mpToReturn = (0.30 * action.amount)
        end

        -- The absorb container applies MP; adding it here would restore twice.
        actionContainer.addMPAbsorbAction(caster.actorId, bahamut.gameMessage.MP_RECOVERED_FOLLOWUP, mpToReturn)
    end
end

function bahamut.classUtils.pugilist.useDemolish(caster, target, params, action, actionContainer)
    action.amount = params.basePotency

    action.doAction(caster, target, params, actionContainer)

    if params.isCombo then
        local dispelled = target.statusEffects.getRandomEffectByFlag(bahamut.statusEffectFlags.LOSE_ON_DISPEL)
        if dispelled ~= nil then
            target.statusEffects.removeStatusEffect(dispelled, actionContainer, bahamut.gameMessage.EFFECT_DISPELLED)
        end
    end
end

return bahamut.classUtils.pugilist
