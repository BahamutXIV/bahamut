function onEventStarted(player, actor, triggerName, linkshellName, kickedName)
    getWorldManager():requestWorldLinkshellKick(player, linkshellName, kickedName)
    player:endEvent()
end
