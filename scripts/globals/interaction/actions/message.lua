-----------------------------------
-- Message
-- Game-log message action: sends sendGameMessage to a target, optionally
-- facing it first.
-----------------------------------

Message = Message or Action:make(Action.Type.Message)

local function callMethod(player, name, ...)
    local method = player and player[name]
    if type(method) ~= 'function' then
        return nil, false
    end

    return method(player, ...), true
end

function Message:new(messageId, ...)
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.id = messageId
    obj.options = { ... }
    obj.type = Action.Type.Message
    obj._isAction = true
    return obj
end

function Message:perform(player, targetEntity)
    local unpackFn = (table and table.unpack) or unpack
    local target = targetEntity or player
    if self.faceDirection ~= nil and
        not Action.faceTarget(target, self.faceDirection) then
        return Action.makeOutcome(Action.Outcome.Error)
    end

    local result, invoked = callMethod(
        player, 'sendGameMessage', target, self.id, bahamut.messageType.SYSTEM,
        unpackFn(self.options))
    if not invoked then
        return Action.makeOutcome(Action.Outcome.Error)
    end

    return Action.makeOutcome(Action.Outcome.Handled, result)
end

function Message:face(direction)
    self.faceDirection = direction
    return self
end
