-- Event-result probe: onEventUpdate reads the client's choice through
-- player:getEventResult() and gates its marker on it, so the ctest can assert
-- the decoded param reaches content and that content can branch on it.

local entity = {}

entity.onEventStarted = function(player, npc, triggerName)
end

entity.onEventUpdate = function(player, npc)
    local result = player:getEventResult()
    EVENT_RESULT_PROBE_SEEN = result
    if result == 1 then
        EVENT_RESULT_PROBE_MARKER = 1
    end

    player:endEvent()
end

return entity
