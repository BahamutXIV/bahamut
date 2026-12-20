-----------------------------------
-- Command: Item Materialize
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, ...)
    if not player:isMateriaConversionReady() then
        player:endEvent()
        return
    end

    if select('#', ...) == 1 then
        local result = player:convertItemToMateria(...)
        if type(result) == 'table' and result.applied and not result.replayed then
            callClientFunction(player, 'showResult', player, result.itemId)
        end
    end

    player:endEvent()
end

return commandObject
