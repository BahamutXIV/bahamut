-----------------------------------
-- Equipment Parameters
-----------------------------------

bahamut = bahamut or {}
bahamut.equipmentParameters = bahamut.equipmentParameters or {}


local higherItemLevelFactors =
{
    0.7,
    0.6,
    0.5,
    0.4,
    0.3,
    0.2,
    0.1,
}

local middleItemLevelFactors =
{
    0.9,
    0.8,
    0.7,
    0.6,
    0.5,
    0.4,
    0.3,
}

local lowerItemLevelFactors =
{
    0.9,
    0.85,
    0.8,
    0.75,
    0.7,
    0.6,
    0.5,
}

function bahamut.equipmentParameters.calculateLevelAdjust(skillLevel, itemLevel)
    if itemLevel == nil or itemLevel <= skillLevel then
        return 1
    end

    local gap = math.min(itemLevel - skillLevel, 7)
    if itemLevel >= 31 then
        return higherItemLevelFactors[gap]
    elseif itemLevel >= 11 then
        return middleItemLevelFactors[gap]
    end

    return lowerItemLevelFactors[gap]
end

function bahamut.equipmentParameters.normalizeMainQuality(isNormalItem, mainQuality)
    if not isNormalItem then
        return -1
    elseif mainQuality == 0 then
        return 1
    end

    return mainQuality
end

function bahamut.equipmentParameters.normalizeSubQuality(isNormalItem, first, second, third)
    if not isNormalItem then
        return -1, -1, -1
    elseif first == 0 then
        return 1, 1, 1
    end

    return first, second, third
end

local function appendParameter(parameterIds, parameterValues, parameterId, parameterValue)
    parameterIds[#parameterIds + 1] = parameterId
    parameterValues[#parameterValues + 1] = parameterValue
end

local function itemMainSkillMatches(item, mainSkill)
    -- main_skill is an equip-category group.  Group 10 is the shield group,
    -- which names no class; equip admission already checked its wearer.
    return item.mainSkill == 0 or item.mainSkill == mainSkill or item.mainSkill == 10
end

-- Condition ids, not stats: the client's set and Sanction gear labels.
local stormGear = 16007
local serpentGear = 16008
local flameGear = 16009
local sanctionGear = 16010

function bahamut.equipmentParameters.combine(itemId, mainQuality, sourceIds, sourceValues)
    local parameterIds = {}
    local parameterValues = {}

    if itemId < 3900000 or itemId > 9999999 then
        return parameterIds, parameterValues
    end

    if type(sourceIds) ~= 'table' or type(sourceValues) ~= 'table' then
        return nil, nil
    end

    for index = 1, 8 do
        if sourceIds[index] == nil or sourceValues[index] == nil then
            return nil, nil
        end
    end

    -- Source pair 1 is columns 75/76, pair 2 is 77/78, and pairs 3-8
    -- are columns 79-90 in sheet order.
    if sourceIds[1] ~= -1 then
        appendParameter(parameterIds, parameterValues, sourceIds[1], sourceValues[1])
    end

    if mainQuality > 1 then
        appendParameter(parameterIds, parameterValues, sourceIds[2], sourceValues[2])
    end

    for sourceIndex = 3, 8 do
        local parameterId = sourceIds[sourceIndex]
        if parameterId ~= -1 then
            local combined = false
            for resultIndex = 1, #parameterIds do
                if parameterIds[resultIndex] == parameterId then
                    parameterValues[resultIndex] = parameterValues[resultIndex] + sourceValues[sourceIndex]
                    combined = true
                    break
                end
            end

            if not combined then
                appendParameter(
                    parameterIds,
                    parameterValues,
                    parameterId,
                    sourceValues[sourceIndex])
            end
        end
    end

    return parameterIds, parameterValues
end

function bahamut.equipmentParameters.getParameterValue(parameterIds, parameterValues, parameterId)
    for index = 1, #parameterIds do
        if parameterIds[index] == parameterId then
            return parameterValues[index]
        end
    end

    return 0
end

function bahamut.equipmentParameters.calculateWornBonuses(items, level, mainSkill, sanctionActive)
    local totals = {}
    for index = 1, 38 do
        totals[index] = 0
    end

    local slots =
    {
        [bahamut.equipmentParameter.HP] = 1,
        [bahamut.equipmentParameter.MP] = 2,
        [bahamut.equipmentParameter.STRENGTH] = 3,
        [bahamut.equipmentParameter.VITALITY] = 4,
        [bahamut.equipmentParameter.DEXTERITY] = 5,
        [bahamut.equipmentParameter.INTELLIGENCE] = 6,
        [bahamut.equipmentParameter.MIND] = 7,
        [bahamut.equipmentParameter.PIETY] = 8,
        [bahamut.equipmentParameter.ACCURACY] = 9,
        [bahamut.equipmentParameter.EVASION] = 10,
        [bahamut.equipmentParameter.DEFENSE] = 11,
        [bahamut.equipmentParameter.ATTACK_POWER] = 12,
        [bahamut.equipmentParameter.MAGIC_ACCURACY] = 13,
        [bahamut.equipmentParameter.MAGIC_EVASION] = 14,
        [bahamut.equipmentParameter.CRITICAL_HIT_RATING] = 15,
        [bahamut.equipmentParameter.ATTACK_MAGIC_POTENCY] = 16,
        [bahamut.equipmentParameter.HEALING_MAGIC_POTENCY] = 17,
        [bahamut.equipmentParameter.FIRE_RESISTANCE] = 18,
        [bahamut.equipmentParameter.ICE_RESISTANCE] = 19,
        [bahamut.equipmentParameter.WIND_RESISTANCE] = 20,
        [bahamut.equipmentParameter.EARTH_RESISTANCE] = 21,
        [bahamut.equipmentParameter.LIGHTNING_RESISTANCE] = 22,
        [bahamut.equipmentParameter.WATER_RESISTANCE] = 23,
        [bahamut.equipmentParameter.CRAFTSMANSHIP] = 24,
        [bahamut.equipmentParameter.MAGIC_CRAFTSMANSHIP] = 25,
        [bahamut.equipmentParameter.CONTROL] = 26,
        [bahamut.equipmentParameter.GATHERING] = 27,
        [bahamut.equipmentParameter.OUTPUT] = 28,
        [bahamut.equipmentParameter.PERCEPTION] = 29,
        [bahamut.equipmentParameter.CRITICAL_HIT_EVASION] = 30,
        [bahamut.equipmentParameter.CRITICAL_HIT_ATTACK_POWER] = 31,
        [bahamut.equipmentParameter.CRITICAL_HIT_RESILIENCE] = 32,
        [bahamut.equipmentParameter.ENHANCEMENT_MAGIC_POTENCY] = 33,
        [bahamut.equipmentParameter.ENFEEBLING_MAGIC_POTENCY] = 34,
        [bahamut.equipmentParameter.MAGIC_CRITICAL_HIT_POTENCY] = 35,
        [bahamut.equipmentParameter.PARRY] = 36,
        [bahamut.equipmentParameter.BLOCK_RATE] = 37,
        [bahamut.equipmentParameter.STORE_TP] = 38,
    }
    local function isWearable(item)
        return item.fullEffect and item.level >= 0 and itemMainSkillMatches(item, mainSkill)
    end

    local function grantsBonuses(item)
        return isWearable(item) and item.level <= level
    end

    local pieces = { [stormGear] = 0, [serpentGear] = 0, [flameGear] = 0 }
    for _, item in ipairs(items) do
        if pieces[item.conditionId] and grantsBonuses(item) then
            pieces[item.conditionId] = pieces[item.conditionId] + 1
        end
    end

    local function conditionMet(item)
        local count = pieces[item.conditionId]
        if count then
            return item.conditionValue > 0 and count >= item.conditionValue
        end

        return item.conditionId == sanctionGear and sanctionActive == true
    end

    for _, item in ipairs(items) do
        if isWearable(item) then
            -- Defense arrives already degraded for level and compatibility.
            totals[11] = totals[11] + item.defense
        end

        if grantsBonuses(item) then
            for index = 1, #item.ids do
                local slot = slots[item.ids[index]]
                if slot then
                    totals[slot] = totals[slot] + item.values[index]
                end
            end

            local slot = slots[item.conditionalParameterId]
            if slot and conditionMet(item) then
                totals[slot] = totals[slot] + item.conditionalParameterValue
            end
        end
    end

    return unpack(totals)
end

return bahamut.equipmentParameters
