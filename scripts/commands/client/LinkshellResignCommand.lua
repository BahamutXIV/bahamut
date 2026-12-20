-----------------------------------
-- Command: Linkshell Resign
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, linkshellName)
    getWorldManager():requestWorldLinkshellLeave(player, linkshellName)
    player:endEvent()
end

return commandObject
