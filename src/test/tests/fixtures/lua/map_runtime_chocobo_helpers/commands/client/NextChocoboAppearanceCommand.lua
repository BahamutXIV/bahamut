function onEventStarted(player, actor, triggerName)
    player:setChocoboAppearance(player:getChocoboAppearance() + 1)
    player:endEvent()
end
