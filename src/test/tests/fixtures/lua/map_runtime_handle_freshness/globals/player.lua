function onLogin(player)
    local quest = player:getQuest(110001)
    local zone = player:getZone()
    local status = player.statusEffects.getStatusEffect(223129)

    _G.FRESHNESS_INITIAL = (quest ~= nil and zone ~= nil and status ~= nil) and 1 or 0

    coroutine.yield('_WAIT_SIGNAL', 'handleFreshness')

    _G.FRESHNESS_PLAYTIME = player:getPlaytime()
    _G.FRESHNESS_PHASE = quest:getPhase()
    _G.FRESHNESS_ZONE = zone:getZoneId()
    _G.FRESHNESS_STATUS_DURATION = status:getDuration()

    coroutine.yield('_WAIT_SIGNAL', 'handleFreshnessRemove')

    local questOk = pcall(function()
        return quest:getPhase()
    end)
    local statusOk = pcall(function()
        return status:getDuration()
    end)
    _G.FRESHNESS_QUEST_STALE = questOk and 0 or 1
    _G.FRESHNESS_STATUS_STALE = statusOk and 0 or 1
    _G.FRESHNESS_PLAYTIME_AFTER_REMOVE = player:getPlaytime()
    _G.FRESHNESS_ZONE_AFTER_REMOVE = zone:getZoneId()
end
