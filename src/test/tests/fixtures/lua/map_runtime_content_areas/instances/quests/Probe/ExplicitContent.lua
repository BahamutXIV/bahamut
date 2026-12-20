-- Selected through an area's explicit content script. It has no onFinish, so
-- that optional hook stays absent without reaching the area-name script.

local contentObject = {}

function contentObject.onCreate(starterPlayer, contentArea, director)
    _G.EXPLICIT_ON_CREATE_COUNT = (_G.EXPLICIT_ON_CREATE_COUNT or 0) + 1
    _G['EXPLICIT_ON_CREATE_AREA_' .. contentArea.contentAreaId] = director.actorId
end

function contentObject.onUpdate(player, contentArea, director)
    error('explicit content onUpdate failed')
end

return contentObject
