-----------------------------------
-- Command: Linkshell Kick
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, linkshellName, kickedName)
    getWorldManager():requestWorldLinkshellKick(player, linkshellName, kickedName)
    player:endEvent()
end

return commandObject
