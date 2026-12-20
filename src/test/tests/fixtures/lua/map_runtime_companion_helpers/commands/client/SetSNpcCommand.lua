function onEventStarted(player, actor, triggerName, actorClassId, nickname)
    player:setSNpc(actorClassId)
    player:setSNpcNickname(nickname)
    player:endEvent()
end
