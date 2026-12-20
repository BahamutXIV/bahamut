-----------------------------------
-- NPC: Ixali Beastman Aetheryte
-- Actor Class ID: 1200104
-- The Howling Eye entry north-east of Feathergorge. In for Garuda Wakening
-- takes the talk at its raid step (Normal); everyone else is asked for Hard.
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    if bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    bahamut.instanceRaid.offer(player, { 'garuda_hard' })
end

return entity
