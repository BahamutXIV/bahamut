function onEventStarted(player, actor, triggerName, arg1, arg2, arg3, arg4, actorId)
    getWorldManager():requestWorldLinkshellCancelInvite(player)
    player:endEvent()
end
