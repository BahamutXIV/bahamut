-- Nesting variant of the drain-order probe: an action applied BEFORE the
-- transition (incrementCounter) fires a nested same-session completion hook.
-- If the batch-depth guard were removed, that nested hook's settle would run
-- the deferred updateENpcs at the pre-transition phase.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
end

entity.onEventUpdate = function(player, npc)
    local quest = player:getQuest(110001)

    quest:incrementCounter(0, 1)
    local result = quest:transition(
        {
            milestone = 'enpc_drain_order:advance',
            cause = 'eventFinish',
            prog = { from = 0, to = 1 },
            journal = { phase = 35 },
        })
    assert(result == 'applied', 'nested transition should apply the phase-35 journal')
    quest:updateENpcs()
    player:endEvent()
end

return entity
