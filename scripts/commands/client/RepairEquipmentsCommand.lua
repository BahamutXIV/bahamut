-----------------------------------
-- Command: Repair Equipments
-- xivl-client-structs:docs/direct-gear-repair-fulfillment.md, command 24244.
-- The executing player repairs another player's requested equipped gear. The
-- slot and requester are read and validated in C++ from the event arguments.
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName)
    local result = player:repairRequestedEquipment()
    -- An unconfirmed save may have committed. The native side reloads both
    -- inventories and tells both players the result is pending.
    if type(result) == 'table' and result.applied ~= true and result.error ~= 'repair_unknown' then
        -- A vanished requester and every other refusal have separate texts.
        if result.error == 'requester_unavailable' then
            player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '[Repair] ',
                'The requester is no longer available.')
        else
            player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '[Repair] ',
                'No requested item could be repaired.')
        end
    end

    player:endEvent()
end

return commandObject
