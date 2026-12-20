function onLogin(player)
    local director = player:getZone():createDirector('OpeningDirector', true, 30002)
    _G.CONTENT_DIRECTOR_ACTOR_ID = director.actorId

    player:addDirector(director)
    director:addMember(player)
    director:addMember(director)
    director:startContentGroup()
end
