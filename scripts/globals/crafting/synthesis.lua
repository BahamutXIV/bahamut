-----------------------------------
-- Synthesis calculations and state transitions.
-- Callers supply data and random outcomes; no actor or packet operations.
-- Candidate probabilities and EXP coefficients are provisional emulator
-- presets, not recovered retail constants.
-----------------------------------

bahamut = bahamut or {}
bahamut.crafting = bahamut.crafting or {}

local legacyCraftBalance =
{
    standardDurabilityMin = 8,
    standardDurabilityMax = 12,
    carefulDurabilityMin = 7,
    carefulDurabilityMax = 10,
    rapidFailureDurability = 20,
    standardMaxProgress = 25,
    rapidMaxProgress = 40,
    standardFailureProgressMultiplier = 0.5,
    carefulFailureQualityMultiplier = 0.5,
    carefulBaseQuality = 20,
    carefulQualityLevelScale = 0.2,
    carefulQualityControlDivisor = 40,
    carefulGreatQualityMultiplier = 2,
    standardBaseQuality = 8,
    standardQualityControlDivisor = 60,
    standardGreatBaseQuality = 20,
    standardGreatControlDivisor = 60,
    qualityAttributeScale = 0.001,
    brandBaseQuality = 20,
    brandMatchingBonusQuality = 80,
    qualityDiminishingFloor = 0.25,
    instabilityChanceOnFailure = 12,
    instabilitySteps = 3,
    instabilityControlScale = 0.005,
    chaoticChanceOnUnstableFailure = 25,
    orbs =
    {
        {
            name = 'white',
            weight = 55,
            successPenalty = 0,
            quality = 1.0,
        },
        {
            name = 'yellow',
            weight = 25,
            successPenalty = 8,
            quality = 1.1,
        },
        {
            name = 'red',
            weight = 12,
            successPenalty = 18,
            quality = 1.3,
        },
        {
            name = 'prismatic',
            weight = 8,
            successPenalty = 28,
            quality = 1.5,
        },
    },
}

local function clamp(value, minValue, maxValue)
    if value < minValue then
        return minValue
    end

    if value > maxValue then
        return maxValue
    end

    return value
end

local function getOrb(state)
    for _, orb in ipairs(legacyCraftBalance.orbs) do
        if orb.name == state.glow then
            return orb
        end
    end

    return legacyCraftBalance.orbs[1]
end

local function hqChanceFromQuality(quality)
    local points =
    {
        { 0,    0 },
        { 300,  1 },
        { 343,  1 },
        { 455,  4 },
        { 467,  4 },
        { 500,  7 },
        { 526,  8 },
        { 579,  14 },
        { 584,  15 },
        { 616,  20 },
        { 702,  39 },
        { 758,  55 },
        { 779,  62 },
        { 788,  65 },
        { 834,  74 },
        { 851,  78 },
        { 1000, 100 },
    }
    quality = clamp(quality, 0, 1000)
    for i = 2, #points do
        local previous = points[i - 1]
        local current = points[i]
        if quality <= current[1] then
            local range = current[1] - previous[1]
            local percent = range > 0 and ((quality - previous[1]) / range) or 0
            return math.floor(previous[2] + ((current[2] - previous[2]) * percent))
        end
    end

    return 100
end

local function updateHqChance(state)
    state.hqChance = clamp(
        hqChanceFromQuality(state.quality) + (state.hqGearChanceBonus or 0), 0, 100)
end

local crystalByElement =
{
    fire = 1000009,
    ice = 1000010,
    wind = 1000011,
    earth = 1000012,
    lightning = 1000013,
    water = 1000014,
}

local elementByBrand =
{
    [29521] = 'fire',
    [29522] = 'ice',
    [29523] = 'wind',
    [29524] = 'earth',
    [29525] = 'lightning',
    [29526] = 'water',
}

local function hasBuff(buff)
    return buff ~= nil and buff.steps ~= nil and buff.steps > 0
end

local function decrementBuff(buff)
    if hasBuff(buff) then
        buff.steps = buff.steps - 1
    end
end

local function actionMatches(scope, actionType)
    return scope == 'all' or scope == actionType
end

local function recipeElementCandidates(recipe)
    local candidates = {}
    if recipe ~= nil then
        for element, crystalId in pairs(crystalByElement) do
            for _, itemId in ipairs({ recipe.crystalId1, recipe.crystalId2 }) do
                if itemId == crystalId - 6 or itemId == crystalId or itemId == crystalId + 6 then
                    candidates[#candidates + 1] = element
                    break
                end
            end
        end
    end

    if #candidates > 0 then
        return candidates
    end

    local elements = { 'fire', 'ice', 'wind', 'earth', 'lightning', 'water' }
    return elements
end

local function rollCraftGlow(state, ignoreAbilityEffects, roll)
    if not ignoreAbilityEffects and hasBuff(state.buffs.whiteGlow) then
        state.glow = 'white'
        return
    end

    for _, orb in ipairs(legacyCraftBalance.orbs) do
        roll = roll - orb.weight
        if roll <= 0 then
            state.glow = orb.name
            return
        end
    end
end

local function getInstabilityChance(state, baseChance)
    return (baseChance or legacyCraftBalance.instabilityChanceOnFailure) /
        (1 + math.max(0, state.control) * legacyCraftBalance.instabilityControlScale)
end

local function decayCraftInstability(state)
    if state.instabilitySteps > 0 then
        state.instabilitySteps = state.instabilitySteps - 1
        if state.instabilitySteps == 0 then
            state.instabilityElement = nil
        end
    end
end

local function gainCraftInstability(state, element)
    state.instabilityElement = element
    state.instabilitySteps = legacyCraftBalance.instabilitySteps
end

local getLevelDelta

local function baseDirectProgress(state)
    return clamp(18 + math.floor(getLevelDelta(state) * 1.2) +
        math.floor((state.craftsmanship + state.magicCraftsmanship) / 35), 6, 55)
end

local function baseDirectQuality(state)
    local base = clamp(32 + math.floor(getLevelDelta(state) * 1.2) +
        math.floor(state.control / 8), 8, 140)
    return math.floor(base * (1 + state.qualityAttribute * legacyCraftBalance.qualityAttributeScale))
end

local function addProgress(state, amount)
    local gain = clamp(amount, 0, 100 - state.progress)
    state.progress = clamp(state.progress + gain, 0, 100)
    return gain
end

local function addQuality(state, amount)
    local gain = clamp(amount, 0, 1000 - state.quality)
    state.quality = clamp(state.quality + gain, 0, 1000)
    updateHqChance(state)
    return gain
end

local function restoreDurability(state, amount)
    -- 100 is the starting value, not the restoration ceiling: period
    -- footage shows Manipulation taking a fresh synthesis to 120.
    local restored = math.max(0, amount)
    state.durability = state.durability + restored
    return restored
end

local function spendDurability(state, amount)
    local spent = clamp(amount, 0, state.durability)
    state.durability = math.max(0, state.durability - spent)
    return spent
end

local function actionBuffApplies(buff, actionType)
    return hasBuff(buff) and actionMatches(buff.scope, actionType)
end

local function getActionMultiplier(buff, actionType)
    if not hasBuff(buff) or not actionMatches(buff.scope, actionType) then
        return 1.0
    end

    return buff.value or 1.0
end

local function activeCraftBuffCommands(state)
    local commands = {}
    for _, buff in pairs(state.buffs) do
        if hasBuff(buff) and buff.commandId ~= nil then
            commands[buff.commandId] = true
        end
    end

    return commands
end

local function expiredCraftBuffCommands(before, state)
    local after = activeCraftBuffCommands(state)
    local expired = {}
    for commandId in pairs(before) do
        if not after[commandId] then
            expired[#expired + 1] = commandId
        end
    end

    table.sort(expired)
    return expired
end

local function tickActionBuffs(state)
    local before = activeCraftBuffCommands(state)
    for _, buff in pairs(state.buffs) do
        decrementBuff(buff)
    end

    return expiredCraftBuffCommands(before, state)
end

local function applyCraftWait(state)
    state.waitStreak = state.waitStreak + 1
    return spendDurability(state, state.waitStreak)
end

local function getCraftState(inputs)
    local startingQuality = clamp(inputs.startQly or 0, 0, 500)
    local hqGearChanceBonus = inputs.hqGearChanceBonus

    local initialHQChance = clamp(
        math.max(inputs.startHQ or 0, hqChanceFromQuality(startingQuality)) + hqGearChanceBonus, 0, 100)
    return
    {
        progress = 0,
        durability = 100,
        quality = startingQuality,
        hqChance = initialHQChance,
        initialDurability = 100,
        initialQuality = startingQuality,
        initialHQChance = initialHQChance,
        hqGearChanceBonus = hqGearChanceBonus,
        recipe = inputs.recipe,
        recipeLevel = inputs.recipeLevel,
        playerLevel = inputs.playerLevel,
        craftsmanship = inputs.craftsmanship,
        magicCraftsmanship = inputs.magicCraftsmanship,
        control = inputs.control,
        qualityAttribute = inputs.qualityAttribute,
        glow = 'white',
        reportedInstabilityElement = nil,
        instabilityElement = nil,
        instabilitySteps = 0,
        waitStreak = 0,
        abilityCommands = inputs.abilityCommands,
        buffs = {},
        classId = inputs.classId,
    }
end

getLevelDelta = function(state)
    if hasBuff(state.buffs.ingenuity) then
        return 0
    end

    return state.playerLevel - state.recipeLevel
end

local function getSuccessChance(state, actionType)
    local levelDelta = getLevelDelta(state)
    local statBonus = math.floor((state.craftsmanship + state.magicCraftsmanship) / 35)
    local chance
    if actionType == 'standard' then
        chance = 86 + (levelDelta * 2) + statBonus
    elseif actionType == 'rapid' then
        chance = 68 + (levelDelta * 2) + statBonus
    else
        chance = 78 + (levelDelta * 2) + statBonus + math.floor(state.control / 45)
    end

    return clamp(clamp(chance, 35, 98) - getOrb(state).successPenalty, 1, 98)
end

local function getGreatSuccessChance(state)
    if hasBuff(state.buffs.preventGreatSuccess) then
        return 0
    end

    return clamp(10 + getLevelDelta(state) + math.floor(state.control / 35), 3, 35)
end

local function reduceDurabilityCost(state, cost)
    local reduction = hasBuff(state.buffs.durabilityReduction) and
        state.buffs.durabilityReduction.value or 0
    return math.max(0, math.ceil(cost * (1 - reduction)))
end

local function applySynthesisAction(state, actionType, success, greatSuccess, chaotic, durabilityRoll, progressRoll)
    local levelDelta = getLevelDelta(state)
    local progressGain = 0
    local durabilityLoss = 0
    local qualityGain = 0

    if actionType == 'standard' then
        durabilityLoss = durabilityRoll
        progressGain = 22 + math.floor(levelDelta * 1.2) +
            math.floor((state.craftsmanship + (state.magicCraftsmanship * 0.5)) / 30)
        progressGain = clamp(progressGain + progressRoll, 1,
            legacyCraftBalance.standardMaxProgress)
        if success then
            if greatSuccess then
                qualityGain = legacyCraftBalance.standardGreatBaseQuality +
                    math.floor(state.control / legacyCraftBalance.standardGreatControlDivisor)
            else
                qualityGain = legacyCraftBalance.standardBaseQuality +
                    math.floor(state.control / legacyCraftBalance.standardQualityControlDivisor)
            end
        else
            progressGain = math.max(1,
                math.floor(progressGain * legacyCraftBalance.standardFailureProgressMultiplier))
        end
    elseif actionType == 'rapid' then
        durabilityLoss = success and 0 or legacyCraftBalance.rapidFailureDurability
        if success then
            progressGain = 35 + math.floor(levelDelta * 1.6) +
                math.floor((state.craftsmanship + state.magicCraftsmanship) / 28)
            progressGain = clamp(progressGain, 1, legacyCraftBalance.rapidMaxProgress)
        end
    else
        durabilityLoss = durabilityRoll
        progressGain = progressRoll
        qualityGain = math.max(1, legacyCraftBalance.carefulBaseQuality +
            math.floor(levelDelta * legacyCraftBalance.carefulQualityLevelScale) +
            math.floor(state.control / legacyCraftBalance.carefulQualityControlDivisor))
        if not success then
            qualityGain = math.max(1,
                math.floor(qualityGain * legacyCraftBalance.carefulFailureQualityMultiplier))
        end
    end

    if progressGain > 0 then
        progressGain = math.floor(
            progressGain * getActionMultiplier(state.buffs.progressMultiplier, actionType))
        if state.instabilityElement ~= nil then
            progressGain = math.floor(progressGain / 2)
        end
    end

    if qualityGain > 0 then
        local qualityGained = math.max(0, state.quality - state.initialQuality)
        local diminishing = math.max(legacyCraftBalance.qualityDiminishingFloor,
            1 - qualityGained / 1000)
        local attributeMultiplier = 1 + state.qualityAttribute *
            legacyCraftBalance.qualityAttributeScale
        qualityGain = math.max(1, math.floor(
            qualityGain * attributeMultiplier * getOrb(state).quality * diminishing))
        qualityGain = math.floor(
            qualityGain * getActionMultiplier(state.buffs.qualityMultiplier, actionType))
        if greatSuccess and actionType == 'careful' then
            qualityGain = math.floor(qualityGain * legacyCraftBalance.carefulGreatQualityMultiplier)
        end
    end

    if chaotic then
        progressGain = 0
        qualityGain = 0
        state.instabilityElement = nil
        state.instabilitySteps = 0
    end

    progressGain = clamp(progressGain, 0, 100 - state.progress)
    qualityGain = clamp(qualityGain, 0, 1000 - state.quality)
    durabilityLoss = reduceDurabilityCost(state, durabilityLoss)

    state.progress = clamp(state.progress + progressGain, 0, 100)
    state.quality = clamp(state.quality + qualityGain, 0, 1000)
    durabilityLoss = math.min(state.durability, durabilityLoss)
    state.durability = math.max(0, state.durability - durabilityLoss)
    updateHqChance(state)

    state.lastOutcome = chaotic and 4 or (success and (greatSuccess and 2 or 1) or 3)
    return progressGain, durabilityLoss, qualityGain
end

local function applyCraftAbility(state, commandId, usedAbilities, hastyRoll)
    if usedAbilities[commandId] then
        return nil
    end

    local beforeCommands = activeCraftBuffCommands(state)
    local previousBuffs = {}
    for key, buff in pairs(state.buffs) do previousBuffs[key] = buff end

    state.waitStreak = 0
    local hasEffect = true
    local outcome = 1
    local progressGain = 0
    local qualityGain = 0
    local durabilityRestored = 0

    if commandId == 29502 then -- Hasty Hand
        local successChance = state.playerLevel >= state.recipeLevel and 100 or
            clamp(45 + (getLevelDelta(state) * 3), 15, 85)
        if hastyRoll <= successChance then
            state.progress = 100
        else
            state.durability = 0
            outcome = 3
        end
    elseif commandId == 29503 or commandId == 29506 then -- Piece by Piece / By the Book
        progressGain = addProgress(state, 30)
    elseif commandId == 29504 then                       -- Clean Slate
        state.progress = 0
        state.durability = state.initialDurability
        state.quality = state.initialQuality
        state.hqChance = state.initialHQChance
        state.glow = 'white'
        state.instabilityElement = nil
        state.instabilitySteps = 0
        state.buffs = {}
    elseif commandId == 29505 then                       -- Grand Design
        progressGain = addProgress(state, 20)
    elseif commandId == 29507 or commandId == 29508 then -- Unerring Hand / Tricks
        progressGain = addProgress(state, baseDirectProgress(state))
    elseif commandId == 29509 then                       -- Maker's Muse
        state.buffs.forceSuccess = { scope = 'standard', steps = 3 }
    elseif commandId == 29510 then                       -- Greater Calling
        state.buffs.forceSuccess = { scope = 'all', steps = 3 }
    elseif commandId == 29511 then                       -- High Return
        if state.instabilityElement ~= nil then
            state.buffs.forceGreat = { scope = 'all', steps = 1 }
        else
            hasEffect = false
        end
    elseif commandId == 29512 or commandId == 29514 then -- Sure and Steady / Fulfillment
        state.buffs.forceGreat = { scope = 'standard', steps = 1 }
    elseif commandId == 29513 then                       -- Bold Endeavor
        state.buffs.forceSuccess = { scope = 'all', steps = 1 }
    elseif commandId == 29517 or commandId == 29518 or commandId == 29520 then
        state.buffs.forceSuccess = { scope = 'all', steps = 1 }
    elseif commandId == 29515 then -- Masterpiece
        state.buffs.forceSuccess = { scope = 'careful', steps = 1 }
    elseif commandId == 29516 then -- Culmination
        state.buffs.forceGreat = { scope = 'all', steps = 1 }
    elseif commandId == 29519 then -- Perfection
        state.buffs.forceGreat = { scope = 'careful', steps = 1 }
    elseif elementByBrand[commandId] ~= nil then
        local element = elementByBrand[commandId]
        local amount = legacyCraftBalance.brandBaseQuality
        if state.instabilityElement == element then
            amount = amount + legacyCraftBalance.brandMatchingBonusQuality
        end

        qualityGain = addQuality(state, amount)
        state.instabilityElement = nil
        state.instabilitySteps = 0
    elseif commandId == 29527 or commandId == 29553 then -- Elemental Appeal / Aspect Balance
        state.buffs.whiteGlow = { steps = 3 }
        state.glow = 'white'
        if commandId == 29527 then
            state.buffs.preventInstability = { steps = 3 }
        end
    elseif commandId == 29528 then -- Improvise
        if state.instabilityElement ~= nil then
            state.buffs.qualityMultiplier = { scope = 'all', steps = 3, value = 3.0 }
        else
            hasEffect = false
        end
    elseif commandId == 29529 then -- Master's Mend
        durabilityRestored = restoreDurability(state, 30)
    elseif commandId == 29530 then -- Waste Not
        state.buffs.durabilityReduction = { steps = 1, value = 1.0 }
    elseif commandId == 29531 then -- Tender Touch
        state.buffs.durabilityReduction = { steps = 3, value = 0.25 }
    elseif commandId == 29532 then -- Comfort Zone
        state.buffs.durabilityReduction = { steps = 3, value = 1.0 }
        state.buffs.preventGreatSuccess = { steps = 3 }
    elseif commandId == 29533 then -- Ingenuity
        state.buffs.ingenuity = { steps = 3 }
    elseif commandId == 29534 then -- Determination
        state.buffs.progressMultiplier = { scope = 'all', steps = 1, value = 2.5 }
    elseif commandId == 29535 then -- Magnum Opus
        if state.glow == 'prismatic' then
            state.buffs.qualityMultiplier = { scope = 'all', steps = 1, value = 2.5 }
        else
            hasEffect = false
        end
    elseif commandId == 29536 then -- Great Strides
        state.buffs.progressMultiplier = { scope = 'all', steps = 3, value = 1.5 }
    elseif commandId == 29537 then -- Eye for Detail
        qualityGain = addQuality(state, math.floor(baseDirectQuality(state) * 1.5))
        state.progress = clamp(state.progress - 5, 0, 100)
    elseif commandId == 29538 then                       -- Flawlessness
        state.buffs.durabilityReduction = { steps = 1, value = 1.0 }
    elseif commandId == 29539 then                       -- Meticulous Mind
        state.buffs.durabilityReduction = { steps = 3, value = 0.5 }
    elseif commandId == 29540 then                       -- Make the Most
        durabilityRestored = restoreDurability(state, 15)
    elseif commandId == 29541 then                       -- Byregot's Blessing
        state.buffs.qualityMultiplier = { scope = 'all', steps = 3, value = 2.0 }
    elseif commandId == 29542 or commandId == 29543 then -- Inner Quiet / Good Measure
        state.buffs.qualityMultiplier = { scope = 'all', steps = 1, value = 2.0 }
    elseif commandId == 29544 or commandId == 29546 or commandId == 29547 or
        commandId == 29548 or commandId == 29549 then
        state.buffs.qualityMultiplier = { scope = 'all', steps = 3, value = 1.5 }
    elseif commandId == 29545 then                       -- Pride of Labor
        state.buffs.qualityMultiplier = { scope = 'all', steps = 1, value = 1.5 }
    elseif commandId == 29550 then                       -- Manipulation
        durabilityRestored = restoreDurability(state, 20)
    elseif commandId == 29551 or commandId == 29552 then -- Heart and Soul / Purification
        state.buffs.qualityMultiplier = { scope = 'all', steps = 1, value = 2.25 }
    else
        return { invalid = true }
    end

    for key, buff in pairs(state.buffs) do
        if buff ~= previousBuffs[key] then
            buff.commandId = commandId
        end
    end

    updateHqChance(state)
    usedAbilities[commandId] = true

    return
    {
        hasEffect = hasEffect,
        outcome = outcome,
        progressGain = progressGain,
        qualityGain = qualityGain,
        durabilityRestored = durabilityRestored,
        beforeCommands = beforeCommands,
    }
end

local function startingQualityForSelection(materials, qualities, levels)
    local totalLevel = 0
    local hqLevel = 0
    for i = 1, #materials do
        local itemId = materials[i]
        if itemId ~= nil and itemId ~= 0 then
            local level = 10
            if (levels[i] or 0) > 0 then
                level = math.max(10, levels[i])
            end

            totalLevel = totalLevel + level
            if (qualities[i] or 1) > 1 then
                hqLevel = hqLevel + level
            end
        end
    end

    if totalLevel <= 0 or hqLevel <= 0 then
        return 0
    end

    return math.min(500, math.floor(500 * hqLevel / totalLevel))
end

local function getDoubleDownChances(state, doubleDownBonus)
    local baseDoubleDownChance = math.floor(state.hqChance / 2)
    return baseDoubleDownChance, clamp(baseDoubleDownChance + doubleDownBonus, 0, 100)
end

bahamut.crafting.synthesis =
{
    balance = legacyCraftBalance,
    clamp = clamp,
    getOrb = getOrb,
    hasBuff = hasBuff,
    actionBuffApplies = actionBuffApplies,
    getSuccessChance = getSuccessChance,
    getGreatSuccessChance = getGreatSuccessChance,
    getInstabilityChance = getInstabilityChance,
    recipeElementCandidates = recipeElementCandidates,
    rollCraftGlow = rollCraftGlow,
    decayCraftInstability = decayCraftInstability,
    gainCraftInstability = gainCraftInstability,
    tickActionBuffs = tickActionBuffs,
    expiredCraftBuffCommands = expiredCraftBuffCommands,
    applyCraftWait = applyCraftWait,
    getCraftState = getCraftState,
    applySynthesisAction = applySynthesisAction,
    applyCraftAbility = applyCraftAbility,
    startingQualityForSelection = startingQualityForSelection,
    getDoubleDownChances = getDoubleDownChances,
}

return bahamut.crafting.synthesis
