-- The zone-layout route for an area with no lookup row.

local contentObject = {}

function contentObject.onCreate(starterPlayer, contentArea, director)
    _G.ZONE_FALLBACK_CALLED = (_G.ZONE_FALLBACK_CALLED or 0) + 1
end

return contentObject
