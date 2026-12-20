-----------------------------------
-- White Mage Job Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}
bahamut.jobUtils.whiteMage = bahamut.jobUtils.whiteMage or {}

-- xivl-captures:studies/se-forum-white-mage-41900/derived/enhancing-magic.csv
-- http://forum.square-enix.com/ffxiv/threads/41900-White-Mage-A-Guide
local BASE_REGEN_POTENCY = 176
-- Non-AF Regen repeats its 30-interval cycle; Healer's Boots use a shorter cycle.
local NORMAL_REGEN_INTERVALS =
{
    1,
    2,
    2,
    1,
    2,
    1,
    2,
    2,
    1,
    2,
    1,
    2,
    2,
    1,
    2,
    1,
    2,
    1,
    2,
    2,
    1,
    2,
    1,
    2,
    2,
    1,
    2,
    1,
    2,
    2,
}
local AF_BOOTS_REGEN_INTERVALS = { 1, 1, 2, 1, 1, 1, 2, 1, 1, 2, 1, 1, 1, 2, 1, 1, 1, 2 }
local AF_BOOTS_REGEN_CAP = 203

local function countRegenBreakpoints(potencyAboveBase, intervals)
    -- Only whole potency points advance a tick breakpoint.
    local gains = 0
    local spent = 0
    local intervalIndex = 1

    while (spent + intervals[intervalIndex]) <= potencyAboveBase do
        spent = spent + intervals[intervalIndex]
        gains = gains + 1
        intervalIndex = (intervalIndex % #intervals) + 1
    end

    return gains
end

local function receivedScale(target)
    if type(target) == 'table' and type(target.getMod) == 'function' then
        return 1 + target.getMod(bahamut.modifier.HEALING_RECEIVED) / 100
    end

    return 1
end

function bahamut.jobUtils.whiteMage.checkEsuna(caster, target, spell)
    if not target.statusEffects.hasStatusEffectByFlag(bahamut.statusEffectFlags.LOSE_ON_ESUNA) then
        return -1
    end

    return 0
end

function bahamut.jobUtils.whiteMage.castEsuna(caster, target, params, action, actionContainer)
    local removeEffect = target.statusEffects.getRandomEffectByFlag(bahamut.statusEffectFlags.LOSE_ON_ESUNA)
    -- The last cleansable status can expire during the cast.
    if removeEffect == nil then
        return
    end

    target.statusEffects.removeStatusEffect(removeEffect, actionContainer, bahamut.gameMessage.EFFECT_WORN_OFF)
end

function bahamut.jobUtils.whiteMage.applyRegen(caster, params)
    params.statusTick = 3
    local potency = math.max(0, math.floor(caster.getMod(bahamut.modifier.ENHANCEMENT_MAGIC_POTENCY)))
    local potencyAboveBase = math.max(0, potency - BASE_REGEN_POTENCY)
    local regenTick = 1 + countRegenBreakpoints(potencyAboveBase, NORMAL_REGEN_INTERVALS)

    if caster.hasItemEquippedInSlot(bahamut.item.HEALERS_BOOTS, bahamut.equipmentSlot.FEET) then
        regenTick = 1 + countRegenBreakpoints(potencyAboveBase, AF_BOOTS_REGEN_INTERVALS)
        regenTick = math.min(regenTick, AF_BOOTS_REGEN_CAP)
    end

    params.statusMagnitude = regenTick
end

function bahamut.jobUtils.whiteMage.useBenediction(caster, target, params, action, actionContainer)
    local missing = nil
    if type(target) == 'table' and type(target.getMaxHP) == 'function'
        and type(target.getHP) == 'function' then
        local maxHp = tonumber(target.getMaxHP()) or 0
        local hp = tonumber(target.getHP()) or 0
        if maxHp > 0 then
            missing = math.max(0, maxHp - hp)
        end
    end

    -- The fallback lets C++ heal routing clamp to full when HP reads are unavailable.
    action.amount = missing or 9999
    action.doAction(caster, target, params, actionContainer)
end

function bahamut.jobUtils.whiteMage.applyBlissfulMind(caster, params)
    bahamut.classUtils.traits.enhanceStatusTier(caster, params, bahamut.trait.ENHANCED_BLISSFUL_MIND)

    -- The store grows once a second.
    params.statusTick = 1
end

function bahamut.jobUtils.whiteMage.useBlissfulMind(caster, target, params, action, actionContainer)
    local storing = caster.statusEffects.getStatusEffect(bahamut.statusEffect.BLISSFUL_MIND)
    local full = caster.statusEffects.getStatusEffect(bahamut.statusEffect.FULLY_BLISSFUL_MIND)
    local buff = storing or full

    if buff ~= nil then
        -- A full store is replaced without running its gain hook, so its magnitude is the payout.
        local amount = storing and storing.getExtra() or full.getMagnitude()

        -- The container restores the MP with its result row.
        actionContainer.addMPAction(caster.actorId, bahamut.gameMessage.MP_RECOVERED, amount)
        caster.statusEffects.removeStatusEffect(buff, actionContainer, bahamut.gameMessage.EFFECT_CONSUMED)
    else
        -- The sacrifice never takes the last HP, so the caster is never knocked out by it.
        local amount = math.min(math.floor(caster.hpMax * 0.25), math.max(0, caster.hp - 1))

        if amount < 1 then
            return
        end

        caster.delHP(amount, actionContainer)
        params.statusMagnitude = amount

        action.doAction(caster, target, params, actionContainer)
        action.tryStatus(caster, caster, params, actionContainer, true)
    end
end

-- The cast context carries the dispatch's pre-cast HP of every member the cast
-- reaches and the cast's shared rolls.
function bahamut.jobUtils.whiteMage.useCuraga(caster, target, params, action, actionContainer, cast)
    local members = cast.members
    local magicDamage = bahamut.combat.magicDamage
    -- Every dispatch of a cast derives the same pool and level from the same
    -- snapshot, so the members' shares add up to one pool.
    local crit = magicDamage.healCrit(caster, cast.roll, cast.excruciate)
    local pool = math.max(1, math.floor(magicDamage.healAmount(caster, nil, params.basePotency) *
        magicDamage.healVariance(cast.varianceRoll))) * crit
    if caster.statusEffects ~= nil and caster.statusEffects.getStatusEffect ~= nil and
        caster.statusEffects.getStatusEffect(bahamut.statusEffect.CLERIC_STANCE) ~= nil then
        pool = pool * 0.8 -- Cleric Stance reduces the pool by 20 percent.
    end

    pool = math.max(1, math.floor(pool))
    local cap = pool / 2
    local share = cap
    if members.hp[members.index] ~= nil and members.maxHp[members.index] ~= nil then
        local hp, maxHp = members.hp[members.index], members.maxHp[members.index]
        local level = magicDamage.partyHealLevel(pool, members.hp, members.maxHp)
        share = magicDamage.partyHealShare(pool, level, hp, maxHp)
        cap = math.min(cap, math.max(0, maxHp - hp))
    end

    -- Healing received scales the share but never past the member cap.
    action.amount = math.floor(math.min(share * receivedScale(target), cap))
    params.exactHeal = true
    params.healCrit = crit > 1

    action.doAction(caster, target, params, actionContainer)
end

-- The valid cast's source, command and queue time seed the cast rolls.
-- Targets never enter the seed, so separate dispatches agree without shared RNG state.
function bahamut.jobUtils.whiteMage.buildCuragaCast(source, command)
    local modulus = 2147483647
    local seed = ((tonumber(command.queuedAt) or 0) % modulus +
        (tonumber(command.sourceActorId) or source.actorId) % modulus +
        (tonumber(command.commandId) or bahamut.action.CURAGA) * 65537) % modulus
    seed = (seed * 48271) % modulus

    return
    {
        roll = seed / modulus,
        varianceRoll = ((seed * 48271) % modulus) / modulus,
        -- Every member's dispatch is staged before any effect applies, so
        -- each reads the rating before the first heal spends Excruciate.
        excruciate = bahamut.actions.critRampRating(source),
        members =
        {
            hp = type(command.aoeTargetHp) == 'table' and command.aoeTargetHp or {},
            maxHp = type(command.aoeTargetMaxHp) == 'table' and command.aoeTargetMaxHp or {},
            index = tonumber(command.aoeTargetIndex) or 0,
        },
    }
end

function bahamut.jobUtils.whiteMage.useStoneskin(caster, target, params, action, actionContainer)
    local hpPerPoint = 1.57

    if caster.hasTrait(bahamut.trait.ENHANCED_STONESKIN) then
        hpPerPoint = hpPerPoint * 1.25
    end

    local potency = caster.getMod(bahamut.modifier.ENHANCEMENT_MAGIC_POTENCY)
    if caster.isPlayer == false then
        potency = potency + bahamut.combat.magicDamage.mobEnhancementPotency(caster)
    end

    params.statusMagnitude = math.floor(hpPerPoint * potency)

    action.doAction(caster, target, params, actionContainer)
    action.tryStatus(caster, target, params, actionContainer, true)
end

return bahamut.jobUtils.whiteMage
