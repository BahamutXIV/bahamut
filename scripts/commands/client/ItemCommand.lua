-----------------------------------
-- Command: Item
-- The client's Use command on an item. The item reference leads and the fifth
-- value names the item target.
-- xivl-client-scripts:docs/item-use-command-flow.md
-----------------------------------

-- The client's no-actor id.
local NO_ACTOR_ID = 0xC0000000

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, ...)
    local itemReference, _, _, _, requested = ...
    local itemId = 0
    if type(itemReference) == 'table'
        and itemReference.itemPackage ~= nil and itemReference.slot ~= nil then
        local stack = player:getItemPackage(itemReference.itemPackage):getItemAtSlot(itemReference.slot)
        if stack ~= nil then
            itemId = stack.itemId or 0
        end
    end

    -- Native item use applies this same rule. A request naming no target keeps
    -- the selected one, with the numeric descriptor field as a last resort.
    local target = nil
    if type(requested) == 'table' and type(requested.actorId) == 'number'
        and requested.actorId ~= 0 and requested.actorId ~= NO_ACTOR_ID then
        target = requested
    end

    target = target or player:getCursorTarget()
    if target == nil and type(player.target) == 'number' and player.target ~= 0 then
        target = { actorId = player.target }
    end

    -- The client sits on an open Use event until endEvent answers it, so a
    -- handler that throws must not take the answer with it.
    local ok, handled =
        pcall(bahamut.itemUse.dispatch, player, itemId, itemReference, target)
    if not ok then
        bahamut.log.error('ItemCommand: item ' .. tostring(itemId)
            .. ' handler failed: ' .. tostring(handled))
    elseif not handled then
        -- No retail Use request is retained, so an unclaimed item reports the
        -- shape the client actually sent.
        local types = {}
        for index = 1, 5 do
            types[index] = type((select(index, ...)))
        end

        bahamut.log.warn('ItemCommand: no handler for item ' .. tostring(itemId)
            .. ' arguments ' .. tostring(select('#', ...))
            .. ' types ' .. table.concat(types, ','))
    end

    player:endEvent()
end

return commandObject
