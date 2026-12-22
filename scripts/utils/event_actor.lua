-----------------------------------
-- Event actor references for client commands
-----------------------------------

bahamut            = bahamut or {}
bahamut.eventActor = bahamut.eventActor or {}

-- The client sends a target as an actor reference table; the world requests
-- take its numeric actor ID. Any other value passes through unchanged.
function bahamut.eventActor.idOf(target)
    if type(target) == 'table' then
        return tonumber(target.actorId)
    end

    return target
end

-- For a target that can also be an entity handle, which carries actorId as well.
function bahamut.eventActor.handleIdOf(target)
    local kind = type(target)
    if kind == 'table' or kind == 'userdata' then
        return target.actorId
    end

    return target
end

-- A number, actor reference or entity handle as a number, 0 when it names no actor.
function bahamut.eventActor.idOrZero(reference)
    if type(reference) == 'table' or type(reference) == 'userdata' then
        if type(reference.getID) == 'function' then
            return tonumber(reference:getID()) or 0
        end

        return tonumber(reference.actorId) or 0
    end

    return tonumber(reference) or 0
end
