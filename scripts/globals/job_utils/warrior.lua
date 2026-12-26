-----------------------------------
-- Warrior Job Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}
bahamut.jobUtils.warrior = bahamut.jobUtils.warrior or {}

local rules = require('globals/action_rules')
local registration = rules.begin('globals/job_utils/warrior')

function bahamut.jobUtils.warrior.applyVengeanceGearBonus(caster, ability)
    if caster.hasItemEquippedInSlot(bahamut.item.FIGHTERS_CUIRASS, 10) then
        ability.statusTier = 2
    end
end

function bahamut.jobUtils.warrior.applyAntagonizeGearBonus(caster, params)
    if caster.hasItemEquippedInSlot(bahamut.item.FIGHTERS_BURGEONET, 8) then
        params.statusTier = 2
    end
end

function bahamut.jobUtils.warrior.applyCollusionGearBonus(caster, params)
    if caster.hasItemEquippedInSlot(bahamut.item.FIGHTERS_GAUNTLETS, bahamut.equipmentSlot.HANDS) then
        params.recastTimeMs = params.recastTimeMs - 10000
    end
end

function bahamut.jobUtils.warrior.applySteelCycloneRampage(caster, params)
    local rampage = caster.statusEffects.getStatusEffect(bahamut.statusEffect.RAMPAGE2)
    if rampage == nil then
        return
    end

    rampage.setExtra(0)
    params.rampageHeld = true
    params.basePotency = params.basePotency * 1.5
end

function bahamut.jobUtils.warrior.applySteelCycloneCombo(params)
    params.bonusCritRate = 200
end

-- CALIBRATION: the chance. The client text names no number.
function bahamut.jobUtils.warrior.applySteelCycloneStun(params)
    if params.rampageHeld and params.targetIsAttackingSource then
        params.statusChance = 0.75
    end
end

-- Mighty Strikes makes a Marauder-line holder's physical hits crit. The
-- Marauder class (bahamut.classId.MRD) stands for its axes; the class is
-- checked first so other classes never read the status.
local MARAUDER_CLASS_ID = 4

registration.add('forcedCrit', 10, 'warrior.mightyStrikes', function(caster, command)
    return rules.num(command.sourceClassId, 0) == MARAUDER_CLASS_ID and
        rules.heldStatus(caster, bahamut.statusEffect.MIGHTY_STRIKES) ~= nil
end)

-- Antagonize scales the holder's enmity x1.5, x1.65 at tier 2.
registration.add('enmity', 10, 'warrior.antagonize', function(enmity, source)
    local antagonize = rules.heldStatus(source, bahamut.statusEffect.ANTAGONIZE)
    if antagonize == nil then
        return enmity
    end

    return enmity * (rules.num(antagonize.getTier(), 1) == 2 and 1.65 or 1.5)
end)

registration.commit()

return bahamut.jobUtils.warrior
