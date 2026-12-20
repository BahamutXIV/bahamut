local commandObject = {}

-- A GM command opens the field without a camp aetheryte.
commandObject.cmdprops =
{
    permission = 2,
    parameters = '',
}

function commandObject.onTrigger(player)
    local director = player:getZone():createGuildleveDirector(12487, 3, player, 'Guildleve/GuildleveCommon')
    _G.GUILDLEVE_INTEGRATION_CREATED_ID = director.actorId
    player:addDirector(director)
    director:startDirector(true, 12487)
end

return commandObject
