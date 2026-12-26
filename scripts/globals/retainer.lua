-----------------------------------
-- Retainer
-- Retainer item-trade, bazaar and mannequin interaction flows.
-----------------------------------

bahamut = bahamut or {}
bahamut.retainer = bahamut.retainer or {}

function bahamut.retainer.doItemTrade(player, retainer)
    -- The open call returns 0 when the client could not open the widget.
    -- xivl-client-scripts:docs/bazaar-retainer-client-contracts.md, "Retainer widget open result".
    local opened = callClientFunction(player, 'eventTalkRetainerItemTrade', 1)

    -- What the widget displays, by owner, package and slot. A selection names
    -- only a slot, so the native transfer refuses one whose slot now holds a
    -- different item. Taken before each selection while no fresh view is held.
    local view = player:retainerTradeSnapshot()

    while opened ~= 0 do
        view = view or player:retainerTradeSnapshot()

        -- The caller returns the code, the selected item reference (resolved on
        -- the retainer for 31 and on the player for 32), the widget package and
        -- the count. The reference carries the storage package and slot (0, 99);
        -- the widget package is the client's Lua number (1, 100) and is unused.
        -- Gil is the gil row of the crystals-and-gil package, so it needs no case.
        -- xivl-decomp:docs/net/retainer-item-storage.md, "Package request".
        local resultCode, item, _, count = callClientFunction(player, 'eventTalkRetainerItemTrade', 2)

        -- 31 retrieves to the player and 32 entrusts to the retainer. Native
        -- code moves both halves in one transaction and the client is told true
        -- only when it saved.
        local transferred = false
        if (resultCode == 31 or resultCode == 32) and type(item) == 'table' and view ~= nil then
            local entrust = resultCode == 32
            local key = (entrust and 'p:' or 'r:') .. tostring(item.itemPackage) .. ':' .. tostring(item.slot)
            local result = player:transferRetainerItem(entrust, item, count, view[key])
            transferred = result.transferred == true
            if result.refresh then
                view = nil
            end
        end

        callClientFunction(player, 'eventReturnResult', resultCode, transferred)

        if resultCode == 100 then
            break
        end
    end

    callClientFunction(player, 'eventTalkRetainerItemTrade', 3)
end

function bahamut.retainer.doBazaar(player, retainer)
    callClientFunction(player, 'eventTalkRetainerItemList', 1)
    local view = player:retainerTradeSnapshot()

    while true do
        -- xivl-client-scripts:docs/bazaar-retainer-client-contracts.md, list caller returns.
        local code, item, mode, _, _, _, quantity, price = callClientFunction(player, 'eventTalkRetainerItemList', 2)
        if code ~= 13 and code ~= 21 and code ~= 22 then
            break
        end

        local applied = false
        if code == 22 then
            -- Native dispatch replaces the withdrawal tuple with its saved outcome.
            applied = item == true
        elseif code == 13 then
            -- Discard. quantity is the stack count of the selected item.
            if type(item) == 'table' and view ~= nil then
                local key = 'r:' .. tostring(item.itemPackage) .. ':' .. tostring(item.slot)
                applied = player:discardRetainerItem(item, quantity, view[key]).transferred == true
            end
        elseif (mode == 11 or mode == 12 or mode == 13) and type(item) == 'table' and view ~= nil then
            local key = 'r:' .. tostring(item.itemPackage) .. ':' .. tostring(item.slot)
            local result = player:dealBazaarItem(item, mode, quantity, price, view[key])
            applied = type(result) == 'table' and result.applied == true
            -- INFERRED: the server answers a damaged listing with this row.
            if type(result) == 'table' and result.error == 'damaged' then
                player:sendGameMessage(player, getWorldMaster(),
                    bahamut.gameMessage.M25_ITEMS_LESS_THAN_MINT_CONDITION_25115, bahamut.messageType.SYSTEM)
            end
        end

        callClientFunction(player, 'eventReturnResult', code, applied)
        -- After a discard the widget ignores input until its package updates,
        -- which a refusal never sends, so close the list instead.
        -- xivl-client-scripts:docs/bazaar-retainer-client-contracts.md, "Retainer item discard".
        if code == 13 and not applied then
            break
        end

        view = player:retainerTradeSnapshot()
    end

    callClientFunction(player, 'eventTalkRetainerItemList', 3)
end

function bahamut.retainer.showMannequin(player)
    local mode = player:getRetainerBazaarModeling()
    if mode == nil then
        return
    end

    -- Mode 1 asks to disable and returns 2 on Yes, mode 0 asks to enable and returns 1.
    -- Any other answer returns the mode unchanged.
    -- xivl-decomp:docs/script/retainer-menus-hire-and-transfer-gates.md, "Modeling toggle".
    local result = callClientFunction(player, 'eventTalkRetainerMannequin', mode)
    if mode == 0 and result == 1 then
        player:setRetainerBazaarModeling(1)
    elseif result == 2 then
        player:setRetainerBazaarModeling(0)
    end
end
