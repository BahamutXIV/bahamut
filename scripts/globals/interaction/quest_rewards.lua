-----------------------------------
-- Quest Rewards
-- Shared quest completion payout (exp, gil, Grand Company seals, item, crystal
-- and key item grants) read off one declarative rewards table, with early admission.
-----------------------------------

bahamut = bahamut or {}
bahamut.questReward = bahamut.questReward or {}

local function refuseReward(player, status, message, ...)
    if message ~= nil then
        player:sendGameMessage(getWorldMaster(), message, bahamut.messageType.SYSTEM, ...)
    end

    return status
end

-- Package reads include pending adds. Copy the stacks so admission writes nothing.
local function readRewardPackage(package)
    local stacks = {}
    for slot = 0, package.capacity - 1 do
        local item = package:getItemAtSlot(slot)
        if item ~= nil then
            stacks[#stacks + 1] =
            {
                itemId = item.itemId,
                quality = item.quality,
                quantity = item.quantity,
            }
        end
    end

    return stacks
end

local function checkRewardItems(player, packageId, items)
    local package = player:getItemPackage(packageId)
    local stacks = readRewardPackage(package)
    local currency = packageId == bahamut.inventoryLocation.CURRENCY
    for _, reward in ipairs(items) do
        local data = getItemData(reward.itemId)
        local remaining = reward.quantity or 1
        local quality = reward.quality or 1
        if data == nil or remaining < 1 or remaining ~= math.floor(remaining) or
            quality < 1 or quality > 255 or quality ~= math.floor(quality) then
            return bahamut.invError.SYSTEM_ERROR
        end

        -- Zero stack limits use the native uint32 quantity ceiling.
        local maxStack = data.maxStack > 0 and data.maxStack or 4294967295
        for _, stack in ipairs(stacks) do
            if stack.itemId == reward.itemId then
                if not currency and data.isRare then
                    return refuseReward(player, bahamut.invError.ALREADY_HAS_UNIQUE,
                        bahamut.gameMessage.UNIQUE_ITEM_LIMIT, reward.itemId)
                end

                if stack.quality == quality then
                    local added = math.min(math.max(0, maxStack - stack.quantity), remaining)
                    stack.quantity = stack.quantity + added
                    remaining = remaining - added
                end
            end
        end

        if currency and (remaining > maxStack or
                remaining > 0 and package:getItemCount(reward.itemId, quality) > 0) then
            local message = reward.itemId == bahamut.item.GIL and
                bahamut.gameMessage.M25_UNABLE_CARRY_MUCH_GIL or nil
            return refuseReward(player, bahamut.invError.FULL, message)
        end

        local needed = math.ceil(remaining / maxStack)
        if #stacks + needed > package.capacity then
            return refuseReward(player, bahamut.invError.FULL,
                bahamut.gameMessage.INVENTORY_FULL)
        end

        while remaining > 0 do
            local added = math.min(maxStack, remaining)
            stacks[#stacks + 1] =
            {
                itemId = reward.itemId,
                quality = quality,
                quantity = added,
            }
            remaining = remaining - added
        end
    end

    return bahamut.invError.SUCCESS
end

-- A held key item needs no room, as in giveKeyItem. A full package refuses
-- without a message, as giveKeyItem's caller sees it.
local function checkKeyItems(player, itemIds)
    local package = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    local held = {}
    local used = 0
    for slot = 0, package.capacity - 1 do
        local item = package:getItemAtSlot(slot)
        if item ~= nil then
            held[item.itemId] = true
            used = used + 1
        end
    end

    for _, itemId in ipairs(itemIds) do
        if not held[itemId] then
            held[itemId] = true
            used = used + 1
        end
    end

    if used > package.capacity then
        return bahamut.invError.FULL
    end

    return bahamut.invError.SUCCESS
end

function bahamut.questReward.check(player, rewards)
    if rewards == nil then
        return bahamut.invError.SUCCESS
    end

    local currency = {}
    if rewards.gil ~= nil and rewards.gil > 0 then
        currency[#currency + 1] = { itemId = bahamut.item.GIL, quantity = rewards.gil }
    end

    if rewards.seal_company ~= nil and rewards.seal_amount ~= nil and rewards.seal_amount > 0 then
        local company = tonumber(rewards.seal_company)
        local amount = tonumber(rewards.seal_amount)
        local status = bahamut.grandCompany.checkSeals(player, company, amount)
        if status ~= bahamut.invError.SUCCESS then
            return status
        end

        currency[#currency + 1] = { itemId = bahamut.grandCompany.sealItem[company], quantity = amount }
    end

    for _, crystal in ipairs(rewards.crystals or {}) do
        currency[#currency + 1] = crystal
    end

    if #currency > 0 then
        local status = checkRewardItems(player, bahamut.inventoryLocation.CURRENCY, currency)
        if status ~= bahamut.invError.SUCCESS then
            return status
        end
    end

    if rewards.items ~= nil then
        local status = checkRewardItems(player, bahamut.inventoryLocation.NORMAL, rewards.items)
        if status ~= bahamut.invError.SUCCESS then
            return status
        end
    end

    if rewards.keyItems ~= nil then
        return checkKeyItems(player, rewards.keyItems)
    end

    return bahamut.invError.SUCCESS
end

function bahamut.questReward.grant(player, rewards)
    if rewards == nil then
        return bahamut.invError.SUCCESS
    end

    local status = bahamut.invError.SUCCESS
    local function recordFailure(result)
        if status == bahamut.invError.SUCCESS and result ~= bahamut.invError.SUCCESS then
            status = result or bahamut.invError.SYSTEM_ERROR
        end
    end

    if rewards.exp ~= nil and rewards.exp > 0 then
        player:addExp(rewards.exp, true)
    end

    if rewards.gil ~= nil and rewards.gil > 0 then
        local invCheck =
            player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(bahamut.item.GIL, rewards.gil, 1)
        recordFailure(invCheck)
        if invCheck == bahamut.invError.SUCCESS then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, bahamut.item.GIL, rewards.gil)
        end
    end

    if rewards.seal_company ~= nil
        and rewards.seal_amount ~= nil
        and rewards.seal_amount > 0 then
        recordFailure(bahamut.grandCompany.addSeals(player, rewards.seal_company, rewards.seal_amount))
    end

    if rewards.items ~= nil then
        for _, item in ipairs(rewards.items) do
            local invCheck = player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(
                item.itemId,
                item.quantity or 1,
                item.quality or 1)
            recordFailure(invCheck)
            if invCheck == bahamut.invError.SUCCESS then
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, item.itemId, item.quantity or 1)
            end
        end
    end

    -- Crystals live in the currency package, not the bag.
    if rewards.crystals ~= nil then
        for _, crystal in ipairs(rewards.crystals) do
            local invCheck = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(
                crystal.itemId, crystal.quantity, 1)
            recordFailure(invCheck)
            if invCheck == bahamut.invError.SUCCESS then
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, crystal.itemId, crystal.quantity)
            end
        end
    end

    -- giveKeyItem prints the obtain line for a new key item and skips a held one.
    if rewards.keyItems ~= nil then
        for _, itemId in ipairs(rewards.keyItems) do
            if not bahamut.questItems.giveKeyItem(player, itemId) then
                recordFailure(bahamut.invError.FULL)
            end
        end
    end

    -- grantNpcLinkshell prints the client's own "linkpearl obtained" line.
    if rewards.npcLinkshells ~= nil then
        for _, linkshellId in ipairs(rewards.npcLinkshells) do
            player:grantNpcLinkshell(linkshellId)
        end
    end

    -- learnCommand prints the client's own learn row, so no toast is sent here.
    if rewards.commands ~= nil then
        for _, commandId in ipairs(rewards.commands) do
            player:learnCommand(commandId)
        end
    end

    return status
end
