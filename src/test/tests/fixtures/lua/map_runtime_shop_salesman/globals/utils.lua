-- The fixture root keeps no enum or shop copies; it runs the production ones.
for _, name in ipairs({ 'game_message', 'inv_error', 'inventory_location', 'item', 'message_type' }) do
    dofile('scripts/enum/' .. name .. '.lua')
end

package.loaded['globals/shop'] = dofile('scripts/globals/shop.lua')

function callClientFunction(player, functionName, ...)
    player:runEventFunction(functionName, ...)
    return coroutine.yield('_WAIT_EVENT', player)
end
