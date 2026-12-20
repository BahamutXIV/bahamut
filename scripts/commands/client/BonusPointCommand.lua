-----------------------------------
-- Command: Bonus Point
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

local function pack(...)
    return { count = select('#', ...), ... }
end

function commandObject.onEventStarted(player, actor, triggerName)
    local allocation = player:getBonusPointAllocation()

    -- The window opens at any level; a zero budget and cap draw an empty sheet.
    local result = pack(callClientFunction(
        player,
        'delegateCommand',
        actor,
        'operateUI',
        allocation.budget,
        allocation.cap,
        allocation.strength,
        allocation.vitality,
        allocation.dexterity,
        allocation.intelligence,
        allocation.mind,
        allocation.piety))

    -- The runtime rejects a write with no policy, and a rejected action would
    -- abort the batch before endEvent, so a zero policy never writes.
    if result.count == 7 and result[1] == true and allocation.budget > 0 and allocation.cap > 0 then
        player:setBonusPointAllocation(
            player:getClass(),
            result[2],
            result[3],
            result[4],
            result[5],
            result[6],
            result[7])
    end

    player:endEvent()
end

return commandObject
