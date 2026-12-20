-----------------------------------
-- Container
-- Root interaction class: action-builder sugar (event/cutscene/message/
-- sequence/lambda) every actor and quest class inherits.
-----------------------------------

bahamut = bahamut or {}

if not bahamut.actionParser then
    require('globals/interaction/action_parser')
end

Container = Container or {}
Container.__index = Container
function Container.__eq(c1, c2)
    return c1.id == c2.id
end

function Container:new(varPrefix)
    local obj = {}
    setmetatable(obj, self)
    obj.varPrefix = varPrefix
    obj.id = varPrefix
    return obj
end

function Container:cleanup(player)
    return bahamut.vars.clearVarsWithPrefix(player, self.varPrefix)
end

function Container:event(eventId, ...)
    return Event:new(eventId, ...)
end

function Container:lambda(actionFunc)
    return LambdaAction:new(actionFunc)
end

function Container:message(messageId, ...)
    return Message:new(messageId, ...)
end

function Container:sequence(...)
    local count = select('#', ...)
    if count == 1 and type(...) == 'table' then
        local entries = ...
        if #entries > 0 then
            return Sequence:new(entries)
        end
    end

    return Sequence:new({ ... })
end

function Container:noAction()
    return NoAction:new()
end
