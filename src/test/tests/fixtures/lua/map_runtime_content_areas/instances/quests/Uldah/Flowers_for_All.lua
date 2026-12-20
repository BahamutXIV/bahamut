local contentObject = {}

function contentObject.onCreate(starterPlayer, contentArea, director)
    local contentDirector = contentArea:getContentDirector()
    local contentActor = contentArea:spawnActor(
        2290003,
        'Niellefresne',
        -11.86,
        192,
        35.06,
        -0.8)

    _G.CONTENT_ON_CREATE_STARTER_ACTOR_ID = starterPlayer.actorId
    _G.CONTENT_ON_CREATE_AREA_ID = contentArea.contentAreaId
    _G.CONTENT_ON_CREATE_DIRECTOR_ACTOR_ID = director.actorId
    _G.CONTENT_ON_CREATE_AREA_DIRECTOR_ACTOR_ID = contentDirector.actorId
    _G.CONTENT_ON_CREATE_ACTOR_ID = contentActor.actorId

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(contentActor)
    director:startContentGroup()
end

return contentObject
