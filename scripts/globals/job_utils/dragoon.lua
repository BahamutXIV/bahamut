-----------------------------------
-- Dragoon Job Utilities
-----------------------------------

bahamut = bahamut or {}
bahamut.jobUtils = bahamut.jobUtils or {}
bahamut.jobUtils.dragoon = bahamut.jobUtils.dragoon or {}

function bahamut.jobUtils.dragoon.extendDisembowelComboEffect(params)
    params.statusDuration = params.statusDuration * 2
end

function bahamut.jobUtils.dragoon.applyRingOfTalonsCombo(params)
    params.bonusCritRate = 100
end

return bahamut.jobUtils.dragoon
