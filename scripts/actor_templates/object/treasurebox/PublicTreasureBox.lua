-----------------------------------
-- Template: Public Treasure Box
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    -- Superclass gates and common counts
    -- (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- talkDefault, key precheck, A1=key ID, A2=1 and Yes-only opening
    -- (xivl-client-scripts:docs/keyed-treasure-box-registration.md).
    if triggerName == 'talkDefault' then
        local keyItemId = npc.openWorldCofferKeyItemId
        if keyItemId and keyItemId > 0 and player:getItemPackage(bahamut.inventoryLocation.NORMAL):hasItem(keyItemId, 1) then
            -- The evidence leaves the owner pairing unbound; the coffer is the event owner.
            if callClientFunction(player, 'askUseKey', keyItemId, 1) == 1 then
                player:openWorldCoffer()
            end
        else
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M25_UNABLE_COMPLETE_TRANSACTION_25084, bahamut.messageType.SYSTEM)
        end
    end

    player:endEvent()
end

return entity
