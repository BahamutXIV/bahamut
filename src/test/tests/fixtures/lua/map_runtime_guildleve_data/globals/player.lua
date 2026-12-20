function onBeginLogin(player, target)
end

function onLogin(player)
    local guildleve = getGuildleveData(12487)
    _G.GUILDLEVE_DATA_ID = guildleve ~= nil and guildleve.guildleveId or 0
    _G.GUILDLEVE_DATA_CLASS_TYPE = guildleve ~= nil and guildleve.classType or 0
    _G.GUILDLEVE_DATA_LOCATION = guildleve ~= nil and guildleve.location or 0
    _G.GUILDLEVE_DATA_LEVEL = guildleve ~= nil and guildleve.level or 0
    _G.GUILDLEVE_DATA_AETHERYTE = guildleve ~= nil and guildleve.aetheryte or 0
    _G.GUILDLEVE_DATA_PLATE_ID = guildleve ~= nil and guildleve.plateId or 0
    _G.GUILDLEVE_DATA_BORDER_ID = guildleve ~= nil and guildleve.borderId or 0
    _G.GUILDLEVE_DATA_OBJECTIVE = guildleve ~= nil and guildleve.objective or 0
    _G.GUILDLEVE_DATA_PARTY_RECOMMENDED = guildleve ~= nil and guildleve.partyRecommended or 0
    _G.GUILDLEVE_DATA_TARGET_LOCATION = guildleve ~= nil and guildleve.targetLocation or 0
    _G.GUILDLEVE_DATA_AUTHORITY = guildleve ~= nil and guildleve.authority or 0
    _G.GUILDLEVE_DATA_TIME_LIMIT = guildleve ~= nil and guildleve.timeLimit or 0
    _G.GUILDLEVE_DATA_SKILL = guildleve ~= nil and guildleve.skill or 0
    _G.GUILDLEVE_DATA_FAVOR_COUNT = guildleve ~= nil and guildleve.favorCount or 0
    _G.GUILDLEVE_DATA_AIM1 = guildleve ~= nil and guildleve.aim1 or 0
    _G.GUILDLEVE_DATA_AIM2 = guildleve ~= nil and guildleve.aim2 or 0
    _G.GUILDLEVE_DATA_AIM3 = guildleve ~= nil and guildleve.aim3 or 0
    _G.GUILDLEVE_DATA_AIM4 = guildleve ~= nil and guildleve.aim4 or 0
    _G.GUILDLEVE_DATA_ITEM1 = guildleve ~= nil and guildleve.item1 or 0
    _G.GUILDLEVE_DATA_ITEM2 = guildleve ~= nil and guildleve.item2 or 0
    _G.GUILDLEVE_DATA_ITEM3 = guildleve ~= nil and guildleve.item3 or 0
    _G.GUILDLEVE_DATA_ITEM4 = guildleve ~= nil and guildleve.item4 or 0
    _G.GUILDLEVE_DATA_MOB1 = guildleve ~= nil and guildleve.mob1 or 0
    _G.GUILDLEVE_DATA_MOB2 = guildleve ~= nil and guildleve.mob2 or 0
    _G.GUILDLEVE_DATA_MOB3 = guildleve ~= nil and guildleve.mob3 or 0
    _G.GUILDLEVE_DATA_MOB4 = guildleve ~= nil and guildleve.mob4 or 0
    _G.GUILDLEVE_DATA_MISSING_NIL = getGuildleveData(99999) == nil and 1 or 0
    local acceptedString = pcall(getGuildleveData, '12487')
    _G.GUILDLEVE_DATA_NONNUMBER_NIL = acceptedString and 0 or 1
end
