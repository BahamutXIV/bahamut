-----------------------------------
-- Command: Repair Order
-- xivl-client-scripts:docs/repair-request-client-contract.md, command 24243.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, mode)
    if type(mode) == 'number' and (mode == 0 or mode == 1 or mode == 2 or mode == 3) then
        player:setRepairRequest(mode)
    end

    player:endEvent()
end

return commandObject
