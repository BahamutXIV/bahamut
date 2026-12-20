function onEventStarted(player, actor, triggerName, commandId)
    player:learnCommand(commandId)
    player:endEvent()
end
