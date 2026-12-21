-----------------------------------
-- Template: Populace Item Repairer
-----------------------------------

local entity = {}

-- The menu's repair-all answer.
-- Sources: xivl-client-scripts:docs/repair-request-client-contract.md and
-- xivl-client-data:docs/repair-menu-text-contract.md, row 14.
local REPAIR_ALL_ROW = -1

-- Repair-all asks prompt row 9 and offers rows 13 and 14, which answer 4 and 5.
-- The server composes this from the client's own repairer text.
-- Source: xivl-client-data:docs/repair-menu-text-contract.md, rows 13 and 14.
local REPAIR_ALL_PROMPT_ROW = 9
local REPAIR_ALL_ACCEPTED = 5

-- The retail repair menu rows are equipment categories, not NORMAL-package
-- ordinals. Source: xivl-client-structs:manifests/repair_contract.json
local REPAIR_EQUIPMENT_SLOT_BY_ROW =
{
    [1] = bahamut.equipmentSlot.MAIN_HAND,
    [2] = bahamut.equipmentSlot.OFF_HAND,
    [3] = bahamut.equipmentSlot.HEAD,
    [4] = bahamut.equipmentSlot.BODY,
    [5] = bahamut.equipmentSlot.HANDS,
    [6] = bahamut.equipmentSlot.WAIST,
    [7] = bahamut.equipmentSlot.LEGS,
    [8] = bahamut.equipmentSlot.FEET,
    [9] = bahamut.equipmentSlot.NECK,
    [10] = bahamut.equipmentSlot.EARS,
    [11] = bahamut.equipmentSlot.WRIST,
    [12] = bahamut.equipmentSlot.RIGHT_FINGER,
    [13] = bahamut.equipmentSlot.LEFT_FINGER,
}

-- A negative condition selects the menu's Empty label and 0 reads as 0 percent.
-- Sources: xivl-client-data:docs/repair-menu-text-contract.md and
-- xivl-decomp:docs/resource/rich-text-sheet-and-case-handlers.md, RT-02.
local EMPTY_SLOT_CONDITION = -1

-- CALIBRATION: round down. Gear with no durability never wears and reads 100.
local function conditionPercent(equipment, equipSlot)
    local item = equipment ~= nil and equipment:getItemAtSlot(equipSlot) or nil
    if item == nil then
        return EMPTY_SLOT_CONDITION
    end

    local itemData = getItemData(item.itemId)
    if type(item.durability) ~= 'number' or itemData == nil or itemData.durability <= 0 then
        return 100
    end

    return math.min(100, math.floor(item.durability * 100 / itemData.durability))
end

-- selectItem's A4 to A8 are the conditions of the page's five answers, and
-- answer n of a page is menu row 5 * page + n - 7.
-- Sources: xivl-client-scripts:docs/repair-request-client-contract.md and
-- xivl-client-scripts:docs/duty-confirmation-client-contract.md, "Text and
-- native property input".
local function pageConditions(player, page)
    local equipment = player:getEquipment()
    local conditions = {}
    for answer = 1, 5 do
        -- Page one opens with two answers that show no condition.
        local equipSlot = REPAIR_EQUIPMENT_SLOT_BY_ROW[5 * page + answer - 7]
        conditions[answer] = equipSlot ~= nil and conditionPercent(equipment, equipSlot) or
            EMPTY_SLOT_CONDITION
    end

    return unpack(conditions)
end

local function isNpcRepairEligible(item, itemData)
    return itemData ~= nil and type(item.durability) == 'number' and itemData.isRepairable == true and
        item.durability < itemData.durability
end

-- True for equipped gear the item data does not mark repairable, followed by
-- whether that gear has lost durability.
local function unrepairableAt(equipment, equipSlot)
    local item = equipment ~= nil and equipment:getItemAtSlot(equipSlot) or nil
    if item == nil then
        return false, false
    end

    local itemData = getItemData(item.itemId)
    if itemData ~= nil and itemData.isRepairable == true then
        return false, false
    end

    return true, itemData ~= nil and type(item.durability) == 'number' and
        item.durability < itemData.durability
end

-- The client's say(textOwner, row, motion) speaks the row in the repairer's
-- talk window and returns once the window resumes.
local function sayRepairRow(player, row)
    callClientFunction(player, 'say', getWorldMaster(), row, 0)
end

local function sayCannotRepair(player)
    sayRepairRow(player, bahamut.gameMessage.M40_ITEM_CANNOT_REPAIRED)
end

-- True for equipped repairable gear that has lost no durability.
local function undamagedRepairableAt(equipment, equipSlot)
    local item = equipment ~= nil and equipment:getItemAtSlot(equipSlot) or nil
    local itemData = item ~= nil and getItemData(item.itemId) or nil
    return itemData ~= nil and itemData.isRepairable == true and type(item.durability) == 'number' and
        item.durability >= itemData.durability
end

local function hasRepairGil(player, gil)
    local currency = player:getItemPackage(bahamut.inventoryLocation.CURRENCY)
    if currency ~= nil and currency:hasItem(bahamut.item.GIL, gil) then
        return true
    end

    player:sendGameMessage(player, getWorldMaster(),
        bahamut.gameMessage.NOT_ENOUGH_GIL, bahamut.messageType.SYSTEM)
    return false
end

-- Freeze the equipped value snapshot before any confirmation yields.
local function quoteNpcRepair(player, equipment, equipSlot)
    local item = equipment:getItemAtSlot(equipSlot)
    local itemData = item ~= nil and getItemData(item.itemId) or nil
    if not isNpcRepairEligible(item, itemData) then
        return nil
    end

    return
    {
        slot = item.slot,
        serverItemId = item.serverItemId,
        itemId = item.itemId,
        quantity = item.quantity,
        quality = item.quality,
        classId = player:getClass(),
        equipSlot = equipSlot,
        durability = item.durability,
        targetDurability = itemData.durability,
        -- The native settlement rechecks the price against the same catalog rule.
        gil = itemData.npcRepairPrice,
    }
end

-- The prompt quotes the item's price; the selected gear id is presentation.
local function confirmNpcRepair(player, quote)
    return callClientFunction(player, 'confirmRepairItem', player, quote.gil, quote.itemId, 1) == true
end

-- One prompt for the summed price of every eligible item.
local function repairAll(player, npc)
    local equipment = player:getEquipment()
    local quotes = {}
    local quoted = {}
    local total = 0
    local refused = false
    for row = 1, #REPAIR_EQUIPMENT_SLOT_BY_ROW do
        local equipSlot = REPAIR_EQUIPMENT_SLOT_BY_ROW[row]
        local quote = equipment ~= nil and quoteNpcRepair(player, equipment, equipSlot) or nil
        if quote ~= nil and not quoted[quote.serverItemId] then
            quoted[quote.serverItemId] = true
            quotes[#quotes + 1] = quote
            total = total + quote.gil
        end

        local _, damaged = unrepairableAt(equipment, equipSlot)
        refused = refused or damaged
    end

    if #quotes == 0 then
        if refused then
            sayCannotRepair(player)
        end

        return
    end

    -- Refusing an unaffordable total up front is a server choice, not retail evidence.
    if not hasRepairGil(player, total) then
        return
    end

    local money = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):getItemCount(bahamut.item.GIL)
    local answer = callClientFunction(player, 'askRestrictChoices', npc, REPAIR_ALL_PROMPT_ROW,
        false, false, false, true, true, total, money)
    if answer == REPAIR_ALL_ACCEPTED then
        entity.completeNpcRepairs(player, quotes, total)
    end
end

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local result = callClientFunction(player, 'talkWelcome', player, true, 20, false)

    if result == 1 then
        local currentPage = 1
        local selectedRow

        while true do
            local row, page = callClientFunction(player, 'selectItem', nil, currentPage, 4,
                pageConditions(player, currentPage))

            if row == nil and page ~= nil then
                currentPage = page
            else
                selectedRow = row
                break
            end
        end

        if selectedRow == REPAIR_ALL_ROW then
            repairAll(player, npc)
        else
            local equipSlot = REPAIR_EQUIPMENT_SLOT_BY_ROW[selectedRow]
            local equipment = equipSlot ~= nil and player:getEquipment() or nil
            local quote = equipment ~= nil and quoteNpcRepair(player, equipment, equipSlot) or nil
            if quote ~= nil then
                if confirmNpcRepair(player, quote) then
                    entity.completeNpcRepair(player, quote)
                end
            elseif unrepairableAt(equipment, equipSlot) then
                sayCannotRepair(player)
            elseif undamagedRepairableAt(equipment, equipSlot) then
                sayRepairRow(player, bahamut.gameMessage.M40_ITEM_NEED_REPAIRS)
            end
        end
    elseif result == 2 then
        if bahamut.crafting ~= nil and type(bahamut.crafting.purchase) == 'function' then
            bahamut.crafting.purchase(player, npc, 1)
        end
    end

    callClientFunction(player, 'finishTalkTurn')

    player:endEvent()
end

-- Native purchase rechecks this quote and saves repair plus the full gil
-- resource together; the script retains confirmation and talk ownership.
entity.completeNpcRepair = function(player, item)
    if type(item.slot) ~= 'number' then
        return false
    end

    if not hasRepairGil(player, item.gil) then
        return false
    end

    local normal = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if normal == nil then
        return false
    end

    normal:repairItemAtSlotForGil(item.slot, item.serverItemId, item.itemId,
        item.quantity, item.quality, item.classId, item.equipSlot,
        item.durability, item.targetDurability, item.gil)
    return true
end

-- One native purchase settles every quote and the summed price, or none.
entity.completeNpcRepairs = function(player, quotes, total)
    if not hasRepairGil(player, total) then
        return
    end

    local normal = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if normal == nil then
        return
    end

    local arguments = {}
    for _, item in ipairs(quotes) do
        for _, value in ipairs(
            {
                item.slot, item.serverItemId, item.itemId, item.quantity, item.quality,
                item.classId, item.equipSlot, item.durability, item.targetDurability, item.gil,
            }) do
            arguments[#arguments + 1] = value
        end
    end

    normal:repairItemsForGil(unpack(arguments))
end

return entity
