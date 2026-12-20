function onLogin(player)
    local missingDirector = player:getDirector('OpeningDirector')
    _G.DIRECTOR_MISSING_WAS_NIL = missingDirector == nil and 1 or 0

    local director = player:getZone():createDirector('OpeningDirector', false, 17, 'seed')
    _G.DIRECTOR_CREATED_ACTOR_ID = director.actorId

    player:addDirector(director)
    director:startDirector(true, 'start')
    player:setLoginDirector(director)
    player:kickEvent(director, 'noticeEvent', true)
end
