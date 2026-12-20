function onEventStarted(player, actor, eventName)
    player:runEventFunction('freshCommand', eventName)
end
