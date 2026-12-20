-----------------------------------
-- Command: Confirm Group
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, groupType, result)
    if (groupType == 1 or groupType == 2) and (result == 10001 or result == 10002) then
        local actualResult = groupType
        groupType = result
        result = actualResult
    end

    if result == 1 or result == 2 then
        getWorldManager():requestWorldGroupInviteResult(player, groupType, result)
    end

    player:endEvent()
end

return commandObject
