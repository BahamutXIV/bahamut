function onEventStarted(player, actor, triggerName, linkshellName, arg1, arg2)
    if linkshellName == nil then
        linkshellName = ''
    end

    getWorldManager():requestWorldLinkshellChangeActive(player, linkshellName)
    player:endEvent()
end
