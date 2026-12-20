function onLogin(player)
    local missingDirector = player:getDirector('MissingDirector')
    _G.DIRECTOR_LOOKUP_MISSING_WAS_NIL = missingDirector == nil and 1 or 0

    local director = player:getDirector('OpeningDirector')
    _G.DIRECTOR_LOOKUP_ACTOR_ID = director ~= nil and director.actorId or 0
    _G.DIRECTOR_LOOKUP_GUILDLEVE_METHODS_MISSING =
        director ~= nil and director.startGuildleve == nil and director.endDirector == nil and 1 or 0

    if director ~= nil then
        director:startDirector(false, 'lookup')
    end
end
