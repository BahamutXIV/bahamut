-----------------------------------
-- Director
-- Framework top-level class: a director is a headless actor
-- registered by class path for director-driven content and MSQ scenes.
-----------------------------------

require('globals/interaction/actor_base')

bahamut = bahamut or {}
bahamut.director = bahamut.director or {}
bahamut.director._byClassPath = bahamut.director._byClassPath or {}

Director = Director or setmetatable({}, { __index = Actor })
Director.__index = Director
function Director.__eq(d1, d2)
    return d1.classPath == d2.classPath
end

function Director:new(classPath)
    local obj = Actor:new(Director.getVarPrefix(classPath))
    setmetatable(obj, self)
    obj.classPath = classPath
    obj._source = bahamut._currentLoadingFile
    if classPath then
        bahamut.director._byClassPath[classPath] = obj
    end

    return obj
end

function Director.getVarPrefix(classPath)
    return string.format('Director[%s]', classPath or '')
end


return Director
