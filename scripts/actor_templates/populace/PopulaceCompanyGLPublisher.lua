-----------------------------------
-- Template: Populace Company GL Publisher
-----------------------------------

-- Client event contracts: docs/scripting/client-event-functions.md

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

local gcOfficer =
{
    [bahamut.enpcClass.STORM_SERGEANT_HAMMIL] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.STORM_SERGEANT_STERNN] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_SERGEANT_CORDWYK] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.SERPENT_SERGEANT_LODALL] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_SERGEANT_BYRNE] = bahamut.grandCompany.IMMORTAL_FLAMES,
    [bahamut.enpcClass.FLAME_SERGEANT_DALVAG] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

-- Recruit is rank 127, so the range also stops below the unused ranks from 112.
local MIN_RANK = 11
local MAX_RANK = 111

entity.onEventStarted = function(player, npc, triggerName)
    local company = gcOfficer[npc:getActorClassId()]
    local ranks = { player.gcRankLimsa, player.gcRankGridania, player.gcRankUldah }

    if company ~= nil and player.gcCurrent == company and
        ranks[company] >= MIN_RANK and ranks[company] <= MAX_RANK then
        -- The greeting reports the allowances. No company leves are offered.
        local allowance = player:getGuildleveAllowance()
        if allowance ~= nil then
            callClientFunction(player, 'talkOfferWelcome', allowance)
        end
    else
        callClientFunction(player, 'talkOutsider')
    end

    callClientFunction(player, 'finishTalkTurn')
    player:endEvent()
end

return entity
