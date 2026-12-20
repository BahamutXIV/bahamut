-----------------------------------
-- NPC: Serpent Lieutenant Marette
-- Actor Class ID: 1002106
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    local Spl = getStaticActor('Spl000')
    local magickedPrism = 3020615

    if not player:getItemPackage(bahamut.inventoryLocation.NORMAL):hasItem(magickedPrism) then
        callClientFunction(player, 'delegateEvent', player, Spl, 'processEventELNAURE', 2)
        local invCheck = player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(magickedPrism, 10, 1)
        if invCheck == bahamut.invError.SUCCESS then
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, magickedPrism, 10)
        end
    else
        callClientFunction(player, 'delegateEvent', player, Spl, 'processEventELNAURE', 1)
    end

    player:endEvent()
end

return entity
