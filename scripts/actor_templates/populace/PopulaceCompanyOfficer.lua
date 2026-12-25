-----------------------------------
-- Template: Populace Company Officer
-----------------------------------

-- Client event contracts: docs/scripting/client-event-functions.md

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onSpawn = function(player, npc)
    if bahamut and bahamut.questDispatch then
        bahamut.questDispatch.applySpawnGraphic(
            player, npc, npc.actorName, false)
    end
end

local gcOfficer =
{
    [bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local playerGC = player.gcCurrent
    local npcCompany = gcOfficer[npc:getActorClassId()]

    if playerGC == npcCompany then
        callClientFunction(player, 'eventTalkWelcome')
        local quote = player:quoteGrandCompanyPromotion(npcCompany)
        if quote then
            local choice = callClientFunction(player, 'eventTalkJoined',
                quote.rank, quote.nextRank, quote.affordable, quote.admissible)
            -- The client returns 1 only after its rank-up choice succeeds.
            if choice == 1 and quote.admissible then
                local outcome = player:promoteGrandCompany(npcCompany, quote.rank)
                if outcome.applied and outcome.rank == quote.rank then
                    -- The seals bought a medal and the duty grants the rank.
                    callClientFunction(player, 'eventRankCategoryUpBefore', quote.nextRank)
                    callClientFunction(player, 'eventRankCategoryUpAfter')
                elseif outcome.applied then
                    callClientFunction(player, 'eventDoRankUp', outcome.rank, outcome.rank)
                    callClientFunction(player, 'eventRankUpDone', outcome.rank, outcome.balance)
                elseif outcome.refusal == 'insufficient_seals' then
                    -- Local officer text-sheet rows in bank 6797, owned by the NPC.
                    local refusalRows = { 39, 40, 41 }
                    player:sendGameMessage(npc, refusalRows[npcCompany], bahamut.messageType.SYSTEM)
                end
            end

            -- The client text names the quest required for rank 31 only.
            -- When retail played it within the talk is INFERRED.
            if quote.rank == 27 and quote.prerequisiteMissing then
                callClientFunction(player, 'eventTalkQuestUncomplete')
            end
        end

        callClientFunction(player, 'eventTalkJoinedOnly')
    else
        callClientFunction(player, 'eventTalkExclusive')
    end

    callClientFunction(player, 'eventTalkStepBreak')
    player:endEvent()
end

entity.onEventUpdate = function(player, npc)
    if bahamut.questDispatch then
        bahamut.questDispatch.tryRouteEventFinish(
            player, npc, npc.actorName, player:getEventName())
    end

    player:endEvent()
end

return entity
