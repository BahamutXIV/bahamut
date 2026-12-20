-- The area-name route for ExplicitProbeArea. Any call here means the
-- area-name fallback ran.

local contentObject = {}

local function recordFallback()
    _G.FALLBACK_CALLED = (_G.FALLBACK_CALLED or 0) + 1
end

function contentObject.onCreate(starterPlayer, contentArea, director)
    recordFallback()
end

function contentObject.onUpdate(player, contentArea, director)
    recordFallback()
end

function contentObject.onFinish(player, contentArea, director)
    recordFallback()
end

return contentObject
