-- Captures the setBattleMode binding without resuming a signal coroutine.
function onEventStarted(player, command, triggerName)
    player:setBattleMode(command.actorId)
end
