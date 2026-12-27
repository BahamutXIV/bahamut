-----------------------------------
-- Quest Items
-- Key items a quest hands to the player and reissues when lost.
-----------------------------------

bahamut = bahamut or {}
bahamut.questItems = bahamut.questItems or {}

function bahamut.questItems.has(player, itemId)
    return player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(itemId)
end

-- Gives one key item unless it is held, announcing only a new one.
-- Returns whether the player holds the item afterward, so a full package
-- leaves the quest step to retry.
function bahamut.questItems.giveKeyItem(player, itemId)
    if bahamut.questItems.has(player, itemId) then
        return true
    end

    -- Key items are inventory items; the arguments are quantity 1, quality 1.
    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if keyItems:addItem(itemId, 1, 1) ~= bahamut.invError.SUCCESS then
        return false
    end

    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, itemId)
    return true
end

-- giveKeyItem with the line that job and class rewards send.
function bahamut.questItems.giveRewardKeyItem(player, itemId)
    if bahamut.questItems.has(player, itemId) then
        return true
    end

    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if keyItems:addItem(itemId, 1, 1) ~= bahamut.invError.SUCCESS then
        return false
    end

    player:sendKeyItemObtained(itemId)
    return true
end

-- Adds a key item unless it is held, without a line. Returns whether the player
-- holds it afterward.
function bahamut.questItems.holdKeyItem(player, itemId)
    if bahamut.questItems.has(player, itemId) then
        return true
    end

    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    return keyItems:addItem(itemId, 1, 1) == bahamut.invError.SUCCESS
end

-- Every quality of an item in the player's normal package.
function bahamut.questItems.countOwned(player, itemId)
    return player:getItemPackage(bahamut.inventoryLocation.NORMAL):getItemCount(itemId)
end

-- A synthesis result is quality 1 or 2.
function bahamut.questItems.countNqAndHq(player, itemId)
    local bag = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    return bag:getItemCount(itemId, 1) + bag:getItemCount(itemId, 2)
end

-- Removes one, spending quality 1 before quality 2.
function bahamut.questItems.removeNqOrHq(player, itemId)
    local bag = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    bag:removeItem(itemId, 1, bag:getItemCount(itemId, 1) > 0 and 1 or 2)
end

-- Removes whichever of these key items the player holds.
function bahamut.questItems.removeKeyItems(player, itemIds)
    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    for _, itemId in ipairs(itemIds) do
        if keyItems:hasItem(itemId) then
            keyItems:removeItem(itemId, 1)
        end
    end
end

-- Gives a wanted notice unless it is held. Unlike giveKeyItem it announces the
-- notice as an obtained item and does not read the add's result.
function bahamut.questItems.giveNotice(player, itemId)
    if bahamut.questItems.has(player, itemId) then
        return
    end

    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):addItem(itemId, 1, 1)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, itemId, 1)
end
