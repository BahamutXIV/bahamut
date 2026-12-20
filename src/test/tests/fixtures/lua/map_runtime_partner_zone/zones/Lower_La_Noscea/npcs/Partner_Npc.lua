-- Child script for a partner-zone script actor. Resolving it proves the
-- dispatch derived the layout path from the zone that MINTED the actor id,
-- not from the session's current zone.
function onEventStarted(player, actor)
    _G.HOOK_SOURCE = 'partner_zone_child'
end
