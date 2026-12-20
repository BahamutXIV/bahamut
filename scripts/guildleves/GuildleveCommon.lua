-----------------------------------
-- Guildleve Common Director
-----------------------------------

local director = Director:new('Guildleve/GuildleveCommon')


function director.init(thisDirector)
    local guildleve = bahamut.guildleve.getById(thisDirector.guildleveId)
    assert(guildleve ~= nil, 'missing Guildleve definition for id ' .. thisDirector.guildleveId)
    assert(type(guildleve.directorClassPath) == 'string' and
        guildleve.directorClassPath:match('^/Director/Guildleve/[%w_]+$') ~= nil,
        'invalid Guildleve Director class path')
    return guildleve.directorClassPath
end

function director.main(thisDirector)
    wait(3)

    thisDirector:startGuildleve()
    thisDirector:syncAllInfo()
end

return director
