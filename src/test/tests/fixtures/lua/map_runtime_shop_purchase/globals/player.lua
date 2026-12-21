-- The fixture root keeps no enum or shop copies; it runs the production ones.
for _, name in ipairs({ 'game_message', 'inv_error', 'inventory_location', 'item', 'message_type' }) do
    dofile('scripts/enum/' .. name .. '.lua')
end

package.loaded['globals/shop'] = dofile('scripts/globals/shop.lua')

function onLogin(player, target)
    _G.SHOP_PURCHASE_INITIAL_GIL = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):getItemCount(1000001)
    _G.SHOP_PURCHASE_HAS_GIL = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):hasItem(1000001, 25) and 1 or 0
    local itemData = getItemData(8040001)
    _G.SHOP_PURCHASE_ITEM_RARE = itemData ~= nil and itemData.isRare and 1 or 0
    _G.SHOP_PURCHASE_EXISTING_ITEM = player:getItemPackage(bahamut.inventoryLocation.NORMAL):getItemCount(8040001, 2)
    bahamut.shop.purchaseItem(player, bahamut.inventoryLocation.NORMAL, 8040001, 2, 1, 25, 1000001)
end
