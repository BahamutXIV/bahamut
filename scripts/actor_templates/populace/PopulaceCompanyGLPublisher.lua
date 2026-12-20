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

entity.onEventStarted = function(player, npc, triggerName)
    callClientFunction(player, 'talkOutsider')

    callClientFunction(player, 'finishTalkTurn')
    player:endEvent()
end

return entity
