-- OnZoneIn does no work itself; the runtime's zone-in arm queues one
-- updateENpcs per active quest, which is what the cross-session settle test
-- observes.

function onZoneIn(player, zone)
end

function onBeginLogin(player)
end
