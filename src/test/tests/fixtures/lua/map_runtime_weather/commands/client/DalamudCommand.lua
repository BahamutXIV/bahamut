function onEventStarted(player, actor, triggerName, level)
    player:getZone():setDalamud(level)
    player:endEvent()
end
