function onEventStarted(player, actor, triggerName, rentalMinutes)
    player:startChocoboRental(rentalMinutes)
    player:setMountState(1)
    player:endEvent()
end
