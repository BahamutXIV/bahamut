-- The fixture root keeps no enum or shop copies; it runs the production ones.
for _, name in ipairs({ 'game_message', 'inv_error', 'inventory_location', 'item', 'message_type' }) do
    dofile('scripts/enum/' .. name .. '.lua')
end

package.loaded['globals/shop'] = dofile('scripts/globals/shop.lua')

function onLogin(player, target)
    bahamut.shop.sellItem(player, 8040001, 2, 1, 10, 0, 1000001)
end
