-----------------------------------
-- Item
-- Registry for items whose client Use command runs script behavior.
-- scripts/commands/client/ItemCommand.lua resolves the item at the request's
-- package and slot and dispatches into it.
-----------------------------------

bahamut = bahamut or {}
bahamut.itemUse = bahamut.itemUse or {}
bahamut.itemUse.handlers = bahamut.itemUse.handlers or {}

-- The owning quest or global registers its own item behavior at load, so a
-- reloaded tree replaces the handler in place rather than stacking one.
function bahamut.itemUse.register(itemId, handler)
    if type(itemId) ~= 'number' or type(handler) ~= 'function' then
        return false
    end

    bahamut.itemUse.handlers[itemId] = handler
    return true
end

-- The command script owns endEvent, so a handler only records its own state.
function bahamut.itemUse.dispatch(player, itemId, itemReference, target)
    local handler = bahamut.itemUse.handlers[itemId]
    if handler == nil then
        -- A family without per-item registrations claims its items here.
        local fallback = bahamut.itemUse.fallback
        return type(fallback) == 'function'
            and fallback(player, itemId, itemReference, target) == true
    end

    handler(player, itemReference, target)
    return true
end

return bahamut.itemUse
