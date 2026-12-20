function onEventStarted(player, actor, triggerName, sheetRow)
    player:grantNpcLinkshell(sheetRow)
    player:endEvent()
end
