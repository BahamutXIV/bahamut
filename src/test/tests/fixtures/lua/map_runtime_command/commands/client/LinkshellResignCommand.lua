function onEventStarted(player, actor, triggerName, linkshellName)
    getWorldManager():requestWorldLinkshellLeave(player, linkshellName)
    player:endEvent()
end
