-----------------------------------
-- No Action
-- The explicit do-nothing action outcome.
-----------------------------------

NoAction = NoAction or Action:make(Action.Type.NoAction)

function NoAction:new()
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.type = Action.Type.NoAction
    obj._isAction = true
    return obj
end

function NoAction:perform(_player, _targetEntity)
    return Action.makeOutcome(Action.Outcome.NoAction)
end
