-- Actor half of the ENpc drain-order probe: one onEventUpdate dispatch records
-- a phase transition (a runtime action) and an ENpc re-derivation (a Lua
-- command) so the two orderings give different derived markers.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
end

entity.onEventUpdate = function(player, npc)
    local quest = player:getQuest(110001)

    local result = quest:transition(
        {
            milestone = 'enpc_drain_order:advance',
            cause = 'eventFinish',
            prog = { from = 0, to = 1 },
            journal = { phase = 35 },
        })
    assert(result == 'applied', 'transition should apply the phase-35 journal')
    quest:updateENpcs()
    player:endEvent()
end

return entity
