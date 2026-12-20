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


entity.onEventStarted = function(player, npc, triggerName)
    local playerGC = player.gcCurrent
    local npcId = npc:getActorClassId()
    local npcGC = gcRep[npcId]
    local npcGCSeal = bahamut.grandCompany.sealItem[npcGC]
    local hasCrystal = 1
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
        local choice = callClientFunction(player, 'eventTalkCrystalExchange', player, npcGC, hasCrystal)

        if choice == 1 then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'You pretend to hand over four over-aspected crystals.')
            callClientFunction(player, 'eventTalkCrystalExchange2', player, npcGC)

            local invCheck = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(npcGCSeal, 1000, 1)
            if invCheck == bahamut.invError.SUCCESS then
                player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM, bahamut.item.OVER_ASPECTED_CRYSTAL, 1, npcGCSeal, 1, 4, 1000)
            end
        elseif choice == 2 then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'You pretend to hand over an over-aspected cluster.')
            callClientFunction(player, 'eventTalkCrystalExchange2', player, npcGC)

            local invCheck = player:getItemPackage(bahamut.inventoryLocation.CURRENCY):addItem(npcGCSeal, 3000, 1)
            if invCheck == bahamut.invError.SUCCESS then
                player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM, bahamut.item.OVER_ASPECTED_CLUSTER, 1, npcGCSeal, 1, 1, 3000)
            end
        end
    end

    player:endEvent()
end

return entity
