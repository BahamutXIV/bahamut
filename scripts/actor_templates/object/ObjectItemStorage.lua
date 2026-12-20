-----------------------------------
-- Template: Object Item Storage
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if not player:openArmoire().success then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'The Armoire is unavailable.')
        player:endEvent()
        return
    end

    local storageChoice, categoryChoice, itemId, result
    ::TOP_MENU::
    storageChoice = callClientFunction(player, 'storageMenu')

    -- Menu choices 1/2 store/retrieve; choice 3 handles its help text on the client.
    if storageChoice == 1 or storageChoice == 2 then
        categoryChoice = callClientFunction(player, 'selectCategory')

        -- Category 5 returns to the top menu.
        if categoryChoice == 5 then
            goto TOP_MENU
        end

        if categoryChoice == nil or categoryChoice < 1 or categoryChoice > 4 then
            player:endEvent()
            return
        end

        if storageChoice == 1 then
            itemId = callClientFunction(player, 'selectStoreItem', nil, categoryChoice)
        else
            itemId = callClientFunction(player, 'selectReceiveItem', nil, categoryChoice)
        end

        if itemId ~= nil and itemId > 0 then
            if storageChoice == 1 then
                result = player:storeArmoireItem(itemId)
            else
                result = player:retrieveArmoireItem(itemId)
            end

            if not result.success then
                if result.inventoryError == bahamut.invError.FULL then
                    player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.INVENTORY_FULL, bahamut.messageType.SYSTEM)
                elseif result.inventoryError == bahamut.invError.ALREADY_HAS_UNIQUE then
                    player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.UNIQUE_ITEM_LIMIT, bahamut.messageType.SYSTEM, itemId, 1)
                else
                    player:sendMessage(bahamut.messageType.SYSTEM, '', 'The Armoire could not complete the request.')
                end
            end
        end
    end

    player:endEvent()
end

return entity
