-----------------------------------
-- Command: Item Transfer
-- Gifting a loot-list item to a party member runs natively before this
-- script; any other request just ends the event.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, itemReference, targetPackage, sourcePackage, arg1, targetPlayer, arg2, arg3, arg4, arg5, type9ItemIds)
    player:endEvent()
end

return commandObject
