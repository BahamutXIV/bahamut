-----------------------------------
-- Disciple of the Land ability framework
-- Table-driven status application shared by the land/fishing ability
-- scripts. Toggle stances (stealth/search) remove on re-press; surveys
-- and tracking resolve through the gathering/fishing hint queries.
-----------------------------------

bahamut = bahamut or {}
bahamut.gathering = bahamut.gathering or {}

local configs = bahamut.gathering.configs or {}
bahamut.gathering.configs = configs

configs[bahamut.action.EARTHEN_FAVOR] = { magnitude = 25 }
configs[bahamut.action.STROKE_OF_LUCK] = { magnitude = 25 }
configs[bahamut.action.NATURES_BOUNTY] = { magnitude = 25 }

configs[bahamut.action.SHARP_VISION] = { magnitude = 15 }
configs[bahamut.action.FIELD_MASTERY] = { magnitude = 15 }
configs[bahamut.action.VETERAN_TRADE] = { magnitude = 15 }

configs[bahamut.action.WAY_OF_PLENTY] = { magnitude = 20 }
configs[bahamut.action.KINGS_YIELD] = { magnitude = 1 }
configs[bahamut.action.SWEAT_OF_BROW] = { magnitude = 100 }

configs[bahamut.action.STONE_RESOLVE] = { magnitude = 20 }
configs[bahamut.action.GREEN_MIND] = { magnitude = 20 }
configs[bahamut.action.CLEVER_ARC] = { magnitude = 20 }

configs[bahamut.action.MASTER_OF_ROCK] = { magnitude = 15 }
configs[bahamut.action.MASTER_OF_TIMBER] = { magnitude = 15 }
configs[bahamut.action.MASTER_OF_FISH] = { magnitude = 15 }

configs[bahamut.action.TRUTH_OF_MOUNTAINS] =
{
    magnitude = 15,
    tier = 1,
    searchType = 'mining',
    searchGrade = 10,
    includeHidden = true,
    includeTruth = true,
    truthOnly = true,
    markerMode = 'truth',
}
configs[bahamut.action.TRUTH_OF_FORESTS] =
{
    magnitude = 15,
    tier = 2,
    searchType = 'logging',
    searchGrade = 10,
    includeHidden = true,
    includeTruth = true,
    truthOnly = true,
    markerMode = 'truth',
}
configs[bahamut.action.TRUTH_OF_SEAS] =
{
    magnitude = 100,
    tier = 3,
    searchType = 'fishing',
    searchGrade = 10,
    includeHidden = true,
    includeTruth = true,
    truthOnly = true,
    markerMode = 'truth',
}

configs[bahamut.action.NALDTHALS_WARD] = { magnitude = 10, tier = 1 }
configs[bahamut.action.MENPHINAS_WARD] = { magnitude = 10, tier = 2 }
configs[bahamut.action.NOPHICAS_WARD] = { magnitude = 10, tier = 3 }
configs[bahamut.action.LLYMLAENS_WARD] = { magnitude = 10, tier = 4 }
configs[bahamut.action.THALIAKS_WARD] = { magnitude = 10, tier = 5 }
configs[bahamut.action.BYREGOTS_WARD] = { magnitude = 10, tier = 6 }

configs[bahamut.action.DEEP_VIGOR] = { magnitude = 20, tier = 1 }
configs[bahamut.action.BRUNT_FORCE] = { magnitude = 20, tier = 2 }
configs[bahamut.action.DEFT_GRASP] = { magnitude = 20, tier = 3 }

configs[bahamut.action.SOLID_REASON] = { magnitude = 20, tier = 1 }
configs[bahamut.action.AGELESS_WORDS] = { magnitude = 20, tier = 2 }
configs[bahamut.action.TIDAL_FAITH] = { magnitude = 20, tier = 3 }

configs[bahamut.action.FINGERPRINTS_OF_THE_GODS] = { magnitude = 1 }

configs[bahamut.action.WRIST_FLICK] = { magnitude = 10 }

local stealthStatuses =
{
    bahamut.statusEffect.STEALTH,
    bahamut.statusEffect.STEALTH_II,
    bahamut.statusEffect.STEALTH_III,
    bahamut.statusEffect.STEALTH_IV,
}

configs[bahamut.action.STEALTH] =
{
    magnitude = 0.70,
    toggle = true,
    exclusiveStatuses = stealthStatuses,
}
configs[bahamut.action.STEALTH_II] =
{
    magnitude = 0.75,
    toggle = true,
    exclusiveStatuses = stealthStatuses,
}
configs[bahamut.action.STEALTH_III] =
{
    magnitude = 0.80,
    toggle = true,
    exclusiveStatuses = stealthStatuses,
}
configs[bahamut.action.STEALTH_IV] =
{
    magnitude = 0.85,
    toggle = true,
    exclusiveStatuses = stealthStatuses,
}

for grade, id in ipairs(
    {
        bahamut.action.LAY_OF_THE_LAND,
        bahamut.action.LAY_OF_THE_LAND_II,
        bahamut.action.LAY_OF_THE_LAND_III,
        bahamut.action.LAY_OF_THE_LAND_IV,
        bahamut.action.LAY_OF_THE_LAND_V,
        bahamut.action.LAY_OF_THE_LAND_VI,
        bahamut.action.LAY_OF_THE_LAND_VII,
        bahamut.action.LAY_OF_THE_LAND_VIII,
        bahamut.action.LAY_OF_THE_LAND_IX,
        bahamut.action.LAY_OF_THE_LAND_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        searchType = 'mining',
        markerMode = 'survey',
        exactGrade = true,
    }
end

for grade, id in ipairs(
    {
        bahamut.action.ARBOR_CALL,
        bahamut.action.ARBOR_CALL_II,
        bahamut.action.ARBOR_CALL_III,
        bahamut.action.ARBOR_CALL_IV,
        bahamut.action.ARBOR_CALL_V,
        bahamut.action.ARBOR_CALL_VI,
        bahamut.action.ARBOR_CALL_VII,
        bahamut.action.ARBOR_CALL_VIII,
        bahamut.action.ARBOR_CALL_IX,
        bahamut.action.ARBOR_CALL_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        searchType = 'logging',
        markerMode = 'survey',
        exactGrade = true,
    }
end

for grade, id in ipairs(
    {
        bahamut.action.GULLEYE,
        bahamut.action.GULLEYE_II,
        bahamut.action.GULLEYE_III,
        bahamut.action.GULLEYE_IV,
        bahamut.action.GULLEYE_V,
        bahamut.action.GULLEYE_VI,
        bahamut.action.GULLEYE_VII,
        bahamut.action.GULLEYE_VIII,
        bahamut.action.GULLEYE_IX,
        bahamut.action.GULLEYE_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        searchType = 'fishing',
        markerMode = 'survey',
        exactGrade = true,
    }
end

for grade, id in ipairs(
    {
        bahamut.action.PROSPECT,
        bahamut.action.PROSPECT_II,
        bahamut.action.PROSPECT_III,
        bahamut.action.PROSPECT_IV,
        bahamut.action.PROSPECT_V,
        bahamut.action.PROSPECT_VI,
        bahamut.action.PROSPECT_VII,
        bahamut.action.PROSPECT_VIII,
        bahamut.action.PROSPECT_IX,
        bahamut.action.PROSPECT_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        tier = 1,
        toggle = true,
        exclusiveStatuses = { bahamut.statusEffect.GATHERING_SEARCH },
        searchType = 'mining',
        markerMode = 'tracking',
    }
end

for grade, id in ipairs(
    {
        bahamut.action.TRIANGULATE,
        bahamut.action.TRIANGULATE_II,
        bahamut.action.TRIANGULATE_III,
        bahamut.action.TRIANGULATE_IV,
        bahamut.action.TRIANGULATE_V,
        bahamut.action.TRIANGULATE_VI,
        bahamut.action.TRIANGULATE_VII,
        bahamut.action.TRIANGULATE_VIII,
        bahamut.action.TRIANGULATE_IX,
        bahamut.action.TRIANGULATE_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        tier = 2,
        toggle = true,
        exclusiveStatuses = { bahamut.statusEffect.GATHERING_SEARCH },
        searchType = 'logging',
        markerMode = 'tracking',
    }
end

for grade, id in ipairs(
    {
        bahamut.action.DOWSE,
        bahamut.action.DOWSE_II,
        bahamut.action.DOWSE_III,
        bahamut.action.DOWSE_IV,
        bahamut.action.DOWSE_V,
        bahamut.action.DOWSE_VI,
        bahamut.action.DOWSE_VII,
        bahamut.action.DOWSE_VIII,
        bahamut.action.DOWSE_IX,
        bahamut.action.DOWSE_X,
    }) do
    configs[id] =
    {
        magnitude = grade,
        tier = 3,
        toggle = true,
        exclusiveStatuses = { bahamut.statusEffect.GATHERING_SEARCH },
        searchType = 'fishing',
        markerMode = 'tracking',
    }
end

for familyIndex, id in ipairs(
    {
        bahamut.action.BEASTKIN_ELUDER,
        bahamut.action.SEEDKIN_ELUDER,
        bahamut.action.WAVEKIN_ELUDER,
        bahamut.action.SPOKEN_ELUDER,
        bahamut.action.ASHKIN_ELUDER,
        bahamut.action.SCALEKIN_ELUDER,
        bahamut.action.VILEKIN_ELUDER,
        bahamut.action.CLOUDKIN_ELUDER,
        bahamut.action.SOULKIN_ELUDER,
        bahamut.action.VOIDSENT_ELUDER,
        bahamut.action.FORGEKIN_ELUDER,
    }) do
    configs[id] = { magnitude = familyIndex }
end

local compassNames =
{
    [0] = 'south',
    [1] = 'southwest',
    [2] = 'west',
    [3] = 'northwest',
    [4] = 'north',
    [5] = 'northeast',
    [6] = 'east',
    [7] = 'southeast',
}

local function statusField(status, field)
    if status == nil then return nil end

    if status[field] ~= nil then return status[field] end

    local getter = status['get' .. string.upper(string.sub(field, 1, 1)) ..
    string.sub(field, 2)]
    if type(getter) == 'function' then
        local ok, value = pcall(getter, status)
        if ok then return value end
    end

    return nil
end

local function storedMagnitude(config, statusId)
    if statusId == bahamut.statusEffect.STEALTH or statusId == bahamut.statusEffect.STEALTH_II or
        statusId == bahamut.statusEffect.STEALTH_III or statusId == bahamut.statusEffect.STEALTH_IV then
        -- Status magnitudes are integral; retain the movement multiplier as a percent.
        return math.floor(config.magnitude * 100 + 0.5)
    end

    return config.magnitude
end

local function removeExclusiveStatuses(actor, statusIds, keepStatusId)
    if statusIds == nil or actor == nil or actor.statusEffects == nil then
        return
    end

    for _, statusId in ipairs(statusIds) do
        if statusId ~= keepStatusId and
            actor.statusEffects.hasStatusEffect ~= nil and
            actor.statusEffects.hasStatusEffect(statusId) then
            actor.statusEffects.removeStatusEffect(statusId)
        end
    end
end

local function showGatheringPointHint(caster, config)
    if config == nil or config.searchType == nil or caster == nil then
        return
    end

    local maxGrade = config.searchGrade or config.magnitude or 1

    if config.searchType == 'fishing' and config.truthOnly ~= true and caster.showFishingAreaHint ~= nil then
        local hint = caster:showFishingAreaHint(config.markerMode or 'search', maxGrade,
            config.exactGrade == true)
        if hint ~= nil and (hint.found == true or hint.found == 1) then
            caster:sendMessage(bahamut.messageType.SYSTEM, '',
                string.format('Survey: grade %d waters %s, %d yalms away.',
                    hint.nearestGrade or maxGrade,
                    compassNames[hint.direction or 0] or 'nearby',
                    math.floor((hint.distance or 0) + 0.5)))
        elseif hint ~= nil then
            caster:sendMessage(bahamut.messageType.SYSTEM, '',
                'Survey: no matching waters in range.')
        end

        return
    end

    if caster.findNearestGatheringPoint == nil or caster.showGatheringPointHint == nil then
        return
    end

    local hint = caster:showGatheringPointHint(config.searchType, maxGrade,
        config.includeHidden == true, config.includeTruth == true,
        config.truthOnly == true, config.exactGrade == true)
    if hint ~= nil and (hint.found == true or hint.found == 1) then
        caster:sendMessage(bahamut.messageType.SYSTEM, '',
            string.format('Survey: grade %d %s node %s, %d yalms away.',
                hint.grade or maxGrade, config.searchType,
                compassNames[hint.direction or 0] or 'nearby',
                math.floor((hint.distance or 0) + 0.5)))
    elseif hint ~= nil then
        caster:sendMessage(bahamut.messageType.SYSTEM, '',
            'Survey: no matching node in range.')
    end
end

-- Lua owns gathering effects; the typed definition supplies status metadata.
function bahamut.gathering.useAbility(caster, target, skill, action, actionContainer)
    local config = configs[tonumber(skill ~= nil and skill.id or 0) or 0]
    if config == nil then
        return
    end

    local statusId = skill.statusId
    target = caster

    if config.toggle and target.statusEffects ~= nil and
        target.statusEffects.hasStatusEffect ~= nil and
        target.statusEffects.hasStatusEffect(statusId) then
        local current = target.statusEffects.getStatusEffect ~= nil and
            target.statusEffects.getStatusEffect(statusId) or nil
        local sameTier = current == nil or
            (statusField(current, 'tier') or 1) == (config.tier or 1)
        local sameMagnitude = current == nil or
            (statusField(current, 'magnitude') or 0) == storedMagnitude(config, statusId)
        if target.statusEffects.removeStatusEffect ~= nil then
            target.statusEffects.removeStatusEffect(statusId)
        end

        if sameTier and sameMagnitude then
            skill.statusId = 0
            return
        end
    end

    removeExclusiveStatuses(target, config.exclusiveStatuses, statusId)

    skill.statusMagnitude = storedMagnitude(config, statusId)
    skill.statusTier = config.tier or 1

    action.tryStatus(caster, target, skill, actionContainer, true)
    showGatheringPointHint(caster, config)
end
