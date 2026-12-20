local probe = {}

function probe.selected(player)
    local actions = player:getCraftingSynthesisAbilityTable()
    return actions[1] or 0, #actions
end

-- One plain white-orb Standard Synthesis success through the production module.
function probe.quality(player, hand, synthesisPath)
    local synthesis = dofile(synthesisPath)
    local state = synthesis.getCraftState(
        {
            hqGearChanceBonus = 0,
            recipeLevel = 1,
            playerLevel = 1,
            craftsmanship = 0,
            magicCraftsmanship = 0,
            control = player:getCraftControl(),
            qualityAttribute = player:getCraftingQualityAttribute(hand),
        })
    local _, _, qualityGain = synthesis.applySynthesisAction(state, 'standard', true, false, false, 10, 0)
    return state.qualityAttribute, qualityGain
end

return probe
