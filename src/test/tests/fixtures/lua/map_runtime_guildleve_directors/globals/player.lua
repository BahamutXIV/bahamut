function onLogin(player)
    local director = player:getZone():createGuildleveDirector(120, 3, player, 'Guildleve/GuildleveCommon')
    _G.GUILDLEVE_DIRECTOR_ACTOR_ID = director.actorId
    _G.GUILDLEVE_DIRECTOR_ID = director.guildleveId
    _G.GUILDLEVE_DIRECTOR_DIFFICULTY = director.selectedDifficulty

    director:startGuildleve()
    director:syncAllInfo()
    director:updateAimNumNow(2, 7)
    director:updateMarkers(2, 1.5, 2.25, -3.5)
    director:updateWork(2, 300, 1)
    director:updateWork(1)
    director:endGuildleve(true)
    director:endGuildleve()
    director:abandonGuildleve()
    director:endDirector()
end
