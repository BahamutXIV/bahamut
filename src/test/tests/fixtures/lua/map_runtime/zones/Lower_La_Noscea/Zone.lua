_G.ZONE_SCRIPT_LOADS = (ZONE_SCRIPT_LOADS or 0) + 1

function onZoneIn(player, zone)
    _G.ZONE_IN_CALLED = (ZONE_IN_CALLED or 0) + 1
    _G.ZONE_IN_PLAYER_WAS_NIL = player == nil and 1 or 0
    _G.ZONE_IN_TARGET_WAS_NIL = zone == nil and 1 or 0
    _G.ZONE_IN_PLAYER_ZONE_ID = player:getZoneId()
    _G.ZONE_IN_ZONE_ID = zone:getZoneId()
end
