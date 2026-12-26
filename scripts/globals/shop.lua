-----------------------------------
-- Shop
-- NPC vendor purchase and sell flows.
-----------------------------------

bahamut = bahamut or {}
bahamut.shop = bahamut.shop or {}

-- True only when the currency was paid and the item added.
function bahamut.shop.purchaseItem(player, location, itemId, quantity, quality, price, currency)
    local worldMaster = getWorldMaster()

    if not player:getItemPackage(bahamut.inventoryLocation.CURRENCY):hasItem(currency, price) then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.NOT_ENOUGH_GIL, bahamut.messageType.SYSTEM)
        return false
    end

    -- Native purchase debits the currency and adds the item as one outcome.
    local invCheck = player:getItemPackage(location):purchaseItem(itemId, quantity, quality, currency, price)
    if invCheck == bahamut.invError.FULL then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.INVENTORY_FULL, bahamut.messageType.SYSTEM)
    elseif invCheck == bahamut.invError.ALREADY_HAS_UNIQUE then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.UNIQUE_ITEM_LIMIT, bahamut.messageType.SYSTEM, itemId, quality)
    elseif invCheck == bahamut.invError.SYSTEM_ERROR then
        player:sendMessage(bahamut.messageType.SYSTEM, '', '[DEBUG] Server Error on adding item.')
    elseif invCheck == bahamut.invError.SUCCESS then
        if currency == bahamut.item.GIL then
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.PURCHASE_ITEM, bahamut.messageType.SYSTEM, itemId, quality, quantity, price)
        elseif currency == bahamut.item.STORM_SEAL or currency == bahamut.item.SERPENT_SEAL or currency == bahamut.item.FLAME_SEAL then
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.EXCHANGE_SEALS, bahamut.messageType.SYSTEM, itemId, quality, quantity, price, player.gcCurrent)
        elseif currency >= bahamut.item.PUGILISTS_GUILD_MARK and currency <= bahamut.item.FISHERMENS_GUILD_MARK then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM, currency, 1, itemId, 1, price, quantity)
        end
    end

    return invCheck == bahamut.invError.SUCCESS
end


-- The GC shop client keeps only work values 8 and 11 as an event context; any
-- other raw value, including the native 18, selects no event stock.
function bahamut.shop.normalizeEventContext(rawContext)
    if rawContext == 8 or rawContext == 11 then
        return rawContext
    end

    return 0
end

-- A catalog row is event-open when its threshold is within the context.
-- Threshold-zero normal stock is always open.
function bahamut.shop.eventStockOpen(threshold, rawContext)
    return threshold <= bahamut.shop.normalizeEventContext(rawContext)
end


-- location is the package sold from, NORMAL when omitted.
function bahamut.shop.sellItem(player, itemId, quantity, quality, itemPrice, slot, currency, location)
    local worldMaster = getWorldMaster()
    location = location or bahamut.inventoryLocation.NORMAL

    local itemAtSlot = player:getItemPackage(location):getItemAtSlot(slot)
    if itemAtSlot == nil or itemAtSlot.itemId ~= itemId or itemAtSlot.quality ~= quality then
        return
    end

    if quantity > itemAtSlot.quantity then
        quantity = itemAtSlot.quantity
    end

    if quantity <= 0 then
        return
    end

    local cost = quantity * itemPrice

    player:getItemPackage(location):removeItemAtSlot(slot, quantity)
    player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(currency, cost)
    player:sendGameMessage(player, worldMaster, bahamut.gameMessage.SELL_ITEM, bahamut.messageType.SYSTEM, itemId, quality, quantity, cost)
end


local stockFactory = {}
local acceptedGcSource = nil
local acceptedGcRows = nil
local acceptedShopSource = nil
local acceptedShopRows = nil
local shopFields =
{
    itemId = { 0, 4294967295 },
    itemQuality = { 0, 255 },
    price = { -2147483648, 2147483647 },
}
local gcFields =
{
    shopRowId = { 0, 4294967295 },
    itemId = { 0, 4294967295 },
    itemQuality = { 0, 255 },
    itemQuantity = { 0, 4294967295 },
    sealCost = { -2147483648, 2147483647 },
    rankRequirement = { 0, 255 },
    companyId = { 0, 4294967295 },
    eventFlagRequirement = { 0, 4294967295 },
    itemCategory = { 0, 4294967295 },
}

local function stockInteger(value, bounds, location, family)
    if type(value) ~= 'number' or value ~= value or value % 1 ~= 0 or value < bounds[1] or value > bounds[2] then
        error((family or 'GC') .. ' stock ' .. location .. ' must be an integer in the schema range')
    end
end

local function stockView(records)
    local view = {}
    return function(key)
        local row = view[key]
        if row == nil and records[key] ~= nil then
            row = {}
            for field, value in pairs(records[key]) do
                row[field] = value
            end

            view[key] = row
        end

        return row
    end
end

function stockFactory.shopView(required)
    local source = package.loaded['data/shops']
    if source == nil then
        if required then
            error('required normal stock data/shops is unavailable')
        end

        return nil
    end

    if source ~= acceptedShopSource then
        if type(source) ~= 'table' then
            error('normal stock data/shops must return a table')
        end

        local candidate = {}
        local shopIds = {}
        for shopId, rows in pairs(source) do
            stockInteger(shopId, { 0, 4294967295 }, 'shop key', 'normal')
            if type(rows) ~= 'table' then
                error('normal stock shop ' .. shopId .. ' must be a table')
            end

            shopIds[#shopIds + 1] = shopId
        end

        -- The legacy flat lookup assigns later rows over earlier aliases.
        table.sort(shopIds)
        for _, shopId in ipairs(shopIds) do
            for key, row in pairs(source[shopId]) do
                stockInteger(key, { 0, 4294967295 }, 'row key', 'normal')
                if type(row) ~= 'table' then
                    error('normal stock row ' .. key .. ' must be a table')
                end

                local record = { shopItemRowId = key, shopId = shopId }
                for field, bounds in pairs(shopFields) do
                    stockInteger(rawget(row, field), bounds, 'row ' .. key .. ' field ' .. field, 'normal')
                    record[field] = rawget(row, field)
                end

                for field in pairs(row) do
                    if shopFields[field] == nil then
                        error('normal stock row ' .. key .. ' has an unknown field')
                    end
                end

                local nativeKey = key >= 2147483648 and key - 4294967296 or key
                candidate[nativeKey] = record
            end
        end

        acceptedShopSource = source
        acceptedShopRows = candidate
    end

    return stockView(acceptedShopRows)
end

function stockFactory.gcSealShopView(required)
    local source = package.loaded['data/gc_seal_shop_items']
    if source == nil then
        if required then
            error('required GC stock data/gc_seal_shop_items is unavailable')
        end

        return nil
    end

    if source ~= acceptedGcSource then
        if type(source) ~= 'table' then
            error('GC stock data/gc_seal_shop_items must return a table')
        end

        local candidate = {}
        for key, row in pairs(source) do
            stockInteger(key, gcFields.shopRowId, 'row key')
            if type(row) ~= 'table' then
                error('GC stock row ' .. key .. ' must be a table')
            end

            local record = {}
            for field, bounds in pairs(gcFields) do
                stockInteger(rawget(row, field), bounds, 'row ' .. key .. ' field ' .. field)
                record[field] = rawget(row, field)
            end

            for field in pairs(row) do
                if gcFields[field] == nil then
                    error('GC stock row ' .. key .. ' has an unknown field')
                end
            end

            if record.shopRowId ~= key then
                error('GC stock row ' .. key .. ' has a mismatched shopRowId')
            end

            -- The existing native getter indexes through a signed int.
            local nativeKey = key >= 2147483648 and key - 4294967296 or key
            candidate[nativeKey] = record
        end

        acceptedGcSource = source
        acceptedGcRows = candidate
    end

    return stockView(acceptedGcRows)
end

return stockFactory
