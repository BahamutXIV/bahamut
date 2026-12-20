-----------------------------------
-- Auto-translate places for GM commands
-----------------------------------

bahamut                      = bahamut or {}
bahamut.autoTranslate        = bahamut.autoTranslate or {}

local autoTranslate          = bahamut.autoTranslate

-- Initial-registry category 20 selects xtx/placeName, and the second number is
-- its row key: xivl-client-structs:docs/autotranslate-selection-contract.md,
-- Conditional initial registry.
autoTranslate.PLACE_CATEGORY = 20

-- Zone ID to placeName row key from _zoneParam field 0, for every zone but 0:
-- xivl-client-data:derived/autotranslate_name_crosswalk.json, zones.
autoTranslate.zonePlaceKeys  =
{
    [128] = 1001,
    [129] = 1002,
    [130] = 1003,
    [131] = 1101,
    [132] = 1113,
    [133] = 1051,
    [134] = 1092,
    [135] = 1004,
    [137] = 1125,
    [138] = 102,
    [139] = 115,
    [140] = 1091,
    [141] = 1001,
    [143] = 4004,
    [144] = 4005,
    [145] = 4006,
    [146] = 105,
    [147] = 4007,
    [148] = 4008,
    [150] = 2007,
    [151] = 2008,
    [152] = 2009,
    [153] = 2010,
    [154] = 2011,
    [155] = 2001,
    [156] = 104,
    [157] = 2101,
    [158] = 2113,
    [159] = 2123,
    [160] = 2096,
    [161] = 2095,
    [162] = 2007,
    [164] = 2007,
    [165] = 2007,
    [166] = 2007,
    [167] = 2007,
    [168] = 2007,
    [170] = 3001,
    [171] = 3002,
    [172] = 3003,
    [173] = 3004,
    [174] = 3005,
    [175] = 3051,
    [176] = 3101,
    [177] = 1501,
    [178] = 3112,
    [179] = 103,
    [180] = 3096,
    [181] = 3095,
    [182] = 3001,
    [184] = 3051,
    [185] = 3051,
    [186] = 3051,
    [187] = 3051,
    [188] = 3051,
    [190] = 106,
    [192] = 137,
    [193] = 137,
    [194] = 137,
    [195] = 137,
    [196] = 137,
    [198] = 137,
    [200] = 113,
    [201] = 1501,
    [204] = 1002,
    [205] = 1003,
    [206] = 2001,
    [207] = 2009,
    [208] = 2011,
    [209] = 3051,
    [210] = 3002,
    [211] = 3003,
    [230] = 1051,
    [231] = 4102,
    [232] = 1512,
    [233] = 3514,
    [234] = 2526,
    [235] = 1122,
    [236] = 1041,
    [237] = 1011,
    [238] = 2532,
    [239] = 4519,
    [240] = 3038,
    [244] = 142,
    [245] = 4104,
    [246] = 3123,
    [247] = 2009,
    [248] = 1002,
    [249] = 3002,
    [250] = 4519,
    [251] = 5014,
    [252] = 4104,
    [253] = 4104,
    [254] = 3123,
    [255] = 3123,
    [256] = 4519,
    [257] = 4073,
    [258] = 2009,
    [259] = 2009,
    [260] = 1002,
    [261] = 1002,
    [262] = 3002,
    [263] = 3002,
    [264] = 5014,
    [265] = 3038,
    [266] = 106,
    [267] = 4073,
    [268] = 4073,
    [269] = 1041,
    [270] = 1011,
}

-- Place 1051 also names zone 230. Its selection goes to the normal Limsa
-- Lominsa zone 133, as the typed name does.
autoTranslate.placeAliases   =
{
    [1051] = 133,
}

local placeZones             = {}
for zoneId, placeKey in pairs(autoTranslate.zonePlaceKeys) do
    placeZones[placeKey] = placeZones[placeKey] or {}
    table.insert(placeZones[placeKey], zoneId)
end

for _, zones in pairs(placeZones) do
    table.sort(zones)
end

-- Returns the zone for a {category, key} selection, or nil and a reason:
-- 'not-place', 'unknown-place', or 'ambiguous' with the sorted candidate zones.
function autoTranslate.placeZone(control)
    if type(control) ~= 'table' or control.category ~= autoTranslate.PLACE_CATEGORY then
        return nil, 'not-place'
    end

    local alias = autoTranslate.placeAliases[control.key]
    if alias ~= nil then
        return alias
    end

    local zones = placeZones[control.key]
    if zones == nil then
        return nil, 'unknown-place'
    end

    if #zones > 1 then
        local candidates = {}
        for index, zoneId in ipairs(zones) do
            candidates[index] = zoneId
        end

        return nil, 'ambiguous', candidates
    end

    return zones[1]
end
