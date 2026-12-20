-----------------------------------
-- Lambda Action
-- Wraps a bare content function as an action so it can sit anywhere an
-- action is accepted.
-----------------------------------

LambdaAction = LambdaAction or Action:make(Action.Type.LambdaAction)

function LambdaAction:new(actionFunc)
    assert(type(actionFunc) == 'function', 'LambdaAction requires a function')
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.id = tostring(actionFunc)
    obj.actionFunc = actionFunc
    obj.type = Action.Type.LambdaAction
    obj._isAction = true
    return obj
end

function LambdaAction:perform(player, targetEntity)
    local result = self.actionFunc(player, targetEntity)
    if Action.isOutcome(result) then
        return result
    end

    if result == false or result == nil then
        return Action.makeOutcome(Action.Outcome.Fallback, result)
    end

    return Action.makeOutcome(Action.Outcome.Handled, result)
end
