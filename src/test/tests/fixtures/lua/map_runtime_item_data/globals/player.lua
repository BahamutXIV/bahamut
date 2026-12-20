function onBeginLogin(player, target)
end

function onLogin(player)
    local gil = getItemData(1000001)
    _G.ITEM_DATA_GIL_ITEM_ID = gil ~= nil and gil.itemId or 0
    _G.ITEM_DATA_CATALOG_ID_GONE = gil ~= nil and gil.catalogID == nil and 1 or 0
    _G.ITEM_DATA_GIL_NAME = gil ~= nil and gil.name or ''
    _G.ITEM_DATA_GIL_CATEGORY = gil ~= nil and gil.category or ''
    _G.ITEM_DATA_GIL_MAX_STACK = gil ~= nil and gil.maxStack or 0
    _G.ITEM_DATA_GIL_SELL_PRICE = gil ~= nil and gil.sellPrice or -1
    _G.ITEM_DATA_GIL_RARE = gil ~= nil and gil.isRare and 1 or 0
    _G.ITEM_DATA_GIL_EXCLUSIVE = gil ~= nil and gil.isExclusive and 1 or 0
    _G.ITEM_DATA_GIL_DURABILITY = gil ~= nil and gil.durability or 0
    _G.ITEM_DATA_GIL_EQUIPMENT_LEVEL = gil ~= nil and gil.equipmentLevel or -1
    _G.ITEM_DATA_GIL_REPAIRABLE = gil ~= nil and gil.isRepairable and 1 or 0

    local missing = getItemData(9999999)
    _G.ITEM_DATA_MISSING_WAS_NIL = missing == nil and 1 or 0

    -- The global is a callable function and the old name is nil, not a
    -- function returning nil for a bad id.
    _G.ITEM_DATA_GET_ITEM_DATA_TYPE = type(getItemData)
    _G.ITEM_DATA_OLD_NAME_GONE = (getItemGamedata == nil) and 1 or 0
end
