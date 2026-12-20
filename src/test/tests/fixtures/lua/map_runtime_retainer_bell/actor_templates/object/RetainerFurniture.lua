local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
    local retainerNumber = callClientFunction(player, 'eventPushStepOpenRetainerMenu')
    if retainerNumber == nil or retainerNumber == 0 then
        player:endEvent()
        return
    end

    callClientFunction(player, 'eventRingBell')
    local retainer = player:spawnRetainer(npc, retainerNumber)

    while true do
        local choice = callClientFunction(player, 'eventTalkRetainerMenu')
        if choice == 1 then
            bahamut.retainer.doItemTrade(player, retainer)
        elseif choice == 2 then
            bahamut.retainer.doBazaar(player, retainer)
        elseif choice == 7 then
            player:runEventFunction('blockedRetainerMannequin')
        elseif choice == 8 then
            player:runEventFunction('blockedRetainerBazaarStreet')
        else
            break
        end
    end

    player:despawnRetainer()
    player:endEvent()
end

return entity
