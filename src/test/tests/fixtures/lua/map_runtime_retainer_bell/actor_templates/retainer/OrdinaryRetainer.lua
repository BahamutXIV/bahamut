local entity = {}

entity.onEventStarted = function(player, retainer, triggerName)
    while true do
        local choice = callClientFunction(player, 'eventTalkRetainerMenu')
        if choice == 1 then
            bahamut.retainer.doItemTrade(player, retainer)
        elseif choice == 2 then
            bahamut.retainer.doBazaar(player, retainer)
        elseif choice == 7 then
            player:runEventFunction('blockedRetainerMannequin')
        elseif choice == 5 then
            player:despawnRetainer()
            break
        else
            break
        end
    end

    player:endEvent()
end

return entity
