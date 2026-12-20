-----------------------------------
-- Template: Populace Company Guide
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

local gcRep =
{
    [bahamut.enpcClass.STORM_LIEUTENANT_BHARBENNSYN] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_LIEUTENANT_SONDRAIX] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_LIEUTENANT_LANNIS] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

entity.onEventStarted = function(player, npc, triggerName)
    local playerGC = player.gcCurrent
    local playerGCRanks = { player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah }
    local npcGC = gcRep[npc:getActorClassId()]

    -- A recruit is unaffiliated (gcCurrent 0) with rank 127 in the company it was inducted into.
    if playerGC == 0 then
        if playerGCRanks[npcGC] == 127 then
            callClientFunction(player, 'eventTalkProvisional')
        else
            callClientFunction(player, 'eventTalkExclusive')
        end
    elseif playerGC ~= npcGC and playerGCRanks[playerGC] == 127 then
        callClientFunction(player, 'eventTalkWelcome')
    elseif playerGC == npcGC and playerGCRanks[playerGC] == 127 then
        callClientFunction(player, 'eventTalkProvisional')
    elseif playerGC ~= npcGC and playerGCRanks[playerGC] ~= 127 then
        callClientFunction(player, 'eventTalkExclusive')
    elseif playerGC == npcGC and playerGCRanks[playerGC] > 10 and playerGCRanks[playerGC] < 112 then
        callClientFunction(player, 'eventTalkComMember', nil, npc, true)
    end

    callClientFunction(player, 'eventTalkStepBreak')
    player:endEvent()
end

return entity
