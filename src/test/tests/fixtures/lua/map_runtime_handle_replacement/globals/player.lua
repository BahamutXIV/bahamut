function onLogin(player)
    player:addQuest(110005)
    local quest = player:getQuest(110005)
    _G.REPLACEMENT_INITIAL = quest ~= nil and 1 or 0

    coroutine.yield('_WAIT_SIGNAL', 'resolverReplacement')

    local ok = pcall(function()
        return quest:getPhase()
    end)
    _G.REPLACEMENT_STALE = ok and 0 or 1
end
