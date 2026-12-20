-----------------------------------
-- NPC: Man0l1_Joellaut
-- Quest behavior is owned by Quest interaction sections.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, 'Man0l1_Joellaut') then
        player:endEvent()
        return
    end

    player:endEvent()
end

return entity
