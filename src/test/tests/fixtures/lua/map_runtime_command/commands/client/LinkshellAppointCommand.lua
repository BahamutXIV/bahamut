function onEventStarted(player, actor, triggerName, linkshellName, memberName, rank)
    getWorldManager():requestWorldLinkshellRankChange(player, linkshellName, memberName, rank)
    player:endEvent()
end
