-----------------------------------
-- Grand Company
-- Company seal balance, wallet-cap admission, and seal grants.
-----------------------------------

bahamut = bahamut or {}
bahamut.grandCompany = bahamut.grandCompany or {}

function bahamut.grandCompany.getSeals(player, company)
    company = tonumber(company)

    if company ~= nil and company > 0 and company < 4 then
        return player:getItemPackage(bahamut.inventoryLocation.CURRENCY):getItemCount(bahamut.grandCompany.sealItem[tonumber(company)])
    else
        return -1
    end
end

function bahamut.grandCompany.checkSeals(player, company, amount)
    if company == nil or bahamut.grandCompany.sealItem[company] == nil or
        amount == nil or amount < 0 or amount ~= math.floor(amount) then
        return bahamut.invError.SYSTEM_ERROR
    end

    local gcRank = { player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah }
    local cap = bahamut.grandCompany.rankSealCap[gcRank[company]]
    if cap == nil or cap == 0 or
        amount > cap - bahamut.grandCompany.getSeals(player, company) then
        return bahamut.invError.FULL
    end

    return bahamut.invError.SUCCESS
end

function bahamut.grandCompany.addSeals(player, company, amount)
    company = tonumber(company)
    amount = tonumber(amount)
    local status = bahamut.grandCompany.checkSeals(player, company, amount)
    if status ~= bahamut.invError.SUCCESS then
        return status
    end

    local itemId = bahamut.grandCompany.sealItem[company]
    status = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(itemId, amount, 1)
    if status == bahamut.invError.SUCCESS then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, itemId, amount)
    end

    return status or bahamut.invError.SYSTEM_ERROR
end

-- Whether the player and every entrant of their party, up to maxPartySize,
-- serve company.
function bahamut.grandCompany.partyMatches(player, company, maxPartySize)
    if player.gcCurrent ~= company then
        return false
    end

    local entrants = player:getPartyEntrants(maxPartySize) or {}
    for _, entrant in ipairs(entrants) do
        if entrant.gcCurrent ~= company then
            return false
        end
    end

    return true
end
