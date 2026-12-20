function onLogin(player)
    local contentArea = player:getZone():createContentArea(
        player,
        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        'man0u01',
        'SimpleContent30079',
        'Quest/QuestDirectorMan0u001',
        23001,
        99)
    local director = contentArea:getContentDirector()
    _G.CONTENT_AREA_DIRECTOR_ACTOR_ID = director.actorId
    local contentActor = contentArea:spawnActor(2290003, 'Niellefresne', -11.86, 192, 35.06, -0.8)
    _G.CONTENT_AREA_ACTOR_ID = contentActor.actorId

    player:addDirector(director)
    director:addMember(contentActor)
    director:startDirector(false, 'content-start')
    getWorldManager():changeZoneContent(player, contentArea, -24.34, 192, 34.22, 0.78, 16)
    contentArea:contentFinished()
end
