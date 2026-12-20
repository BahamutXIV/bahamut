-- Selected through an explicit content script. Its failing onCreate must
-- unwind the area instead of reaching QuestTransitionProbe.

local contentObject = {}

function contentObject.onCreate(starterPlayer, contentArea, director)
    error('explicit content onCreate failed')
end

return contentObject
