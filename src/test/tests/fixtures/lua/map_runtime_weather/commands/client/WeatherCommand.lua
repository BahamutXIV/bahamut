function onEventStarted(player, actor, triggerName, weatherId, transitionTime, zoneWide)
    player:getZone():setWeather(weatherId, transitionTime, player, zoneWide)
    player:endEvent()
end
