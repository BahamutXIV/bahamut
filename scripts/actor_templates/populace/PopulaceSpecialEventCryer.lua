-----------------------------------
-- Template: Populace Special Event Cryer
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end


local gcRep =
{
    [bahamut.enpcClass.STORM_SERGEANT_SOLKLINSYN_2011] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.STORM_SERGEANT_SOLKLINSYN_2012] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_SERGEANT_NELHAH_2011] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.SERPENT_SERGEANT_NELHAH_2012] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_SERGEANT_GAGALEO_PUPULEO_2011] = bahamut.grandCompany.IMMORTAL_FLAMES,
    [bahamut.enpcClass.FLAME_SERGEANT_GAGALEO_PUPULEO_2012] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

-- Items and seals match the offer text of eventTalkCrystalExchange.
-- xivl-client-scripts:docs/special-event-cryer-exchange-contract.md
local exchanges =
{
    [1] = { item = bahamut.item.OVER_ASPECTED_CRYSTAL, count = 4, seals = 1000 },
    [2] = { item = bahamut.item.OVER_ASPECTED_CLUSTER, count = 1, seals = 3000 },
}

local function exchangeForSeals(player, company, offer)
    local items = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if not items:hasItem(offer.item, offer.count) then
        return
    end

    local status = bahamut.grandCompany.checkSeals(player, company, offer.seals)
    if status == bahamut.invError.FULL then
        callClientFunction(player, 'eventTalkCsOverflow', player, company)
    end

    if status ~= bahamut.invError.SUCCESS then
        return
    end

    local seal = bahamut.grandCompany.sealItem[company]
    status = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(seal, offer.seals, 1)
    if status ~= bahamut.invError.SUCCESS then
        return
    end

    items:removeItem(offer.item, offer.count)
    player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM, offer.item, 1, seal, 1, offer.count, offer.seals)
    callClientFunction(player, 'eventTalkCrystalExchange2', player, company)
end

entity.onEventStarted = function(player, npc, triggerName)
    local playerGC = player.gcCurrent
    local npcId = npc:getActorClassId()
    local npcGC = gcRep[npcId]
    local offerMenu = 1
    local eventMode = 2012


    if eventMode == 2011 then
        if playerGC == 0 then
            callClientFunction(player, 'eventTalkStep0', 0)
        elseif playerGC == npcGC then
            callClientFunction(player, 'eventTalkStep0', 1)
        else
            callClientFunction(player, 'eventTalkNotGCmenber', npcGC)
        end
    elseif eventMode == 2012 then
        local choice = callClientFunction(player, 'eventTalkCrystalExchange', player, npcGC, offerMenu)

        if exchanges[choice] then
            exchangeForSeals(player, npcGC, exchanges[choice])
        end
    end

    player:endEvent()
end

return entity
