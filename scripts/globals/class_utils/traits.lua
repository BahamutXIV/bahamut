-----------------------------------
-- Class Trait Utilities
-- The trait checks class abilities share. The trait id and any amount stay with
-- the caller that owns them.
-----------------------------------

bahamut = bahamut or {}
bahamut.classUtils = bahamut.classUtils or {}
bahamut.classUtils.traits = bahamut.classUtils.traits or {}

function bahamut.classUtils.traits.reduceRecast(caster, ability, traitId, reductionMs)
    if caster.hasTrait(traitId) then
        ability.recastTimeMs = ability.recastTimeMs - reductionMs
    end
end

function bahamut.classUtils.traits.enhanceStatusTier(caster, ability, traitId)
    if caster.hasTrait(traitId) then
        ability.statusTier = 2
    end
end

return bahamut.classUtils.traits
