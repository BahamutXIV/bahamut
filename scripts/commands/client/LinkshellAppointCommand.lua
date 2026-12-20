-----------------------------------
-- Command: Linkshell Appoint
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, linkshellName, memberName, rank)
    getWorldManager():requestWorldLinkshellRankChange(player, linkshellName, memberName, rank)
    player:endEvent()
end

return commandObject
