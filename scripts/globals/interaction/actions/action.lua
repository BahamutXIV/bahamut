-----------------------------------
-- Action
-- Base action class: outcome kinds, the fallback perform() every concrete
-- action kind overrides, and the faceTarget helper the facing actions share.
-----------------------------------

Action = Action or {}

Action.Type = Action.Type or
    {
        LambdaAction = 0,
        Event = 1,
        Message = 2,
        Sequence = 3,
        Face = 4,
        Wait = 5,
        NoAction = 8,
    }

-- Action results are deliberately values rather than booleans.  Dispatchers
-- still translate these values to their historical true/false contract.
Action.Outcome = Action.Outcome or
    {
        Handled = 'handled',
        Started = 'started',
        Progress = 'progress',
        NoAction = 'noAction',
        Fallback = 'fallback',
        Error = 'error',
    }

function Action.makeOutcome(kind, value)
    return
    {
        kind = kind,
        value = value,
    }
end

function Action.isOutcome(value)
    return type(value) == 'table' and type(value.kind) == 'string'
end

function Action:make(typeValue)
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.type = typeValue
    obj._isAction = true
    return obj
end

Action.new = Action.make

function Action:perform(_player, _targetEntity)
    return Action.makeOutcome(Action.Outcome.Fallback)
end

-- Faces target toward direction. Resolver-backed entities are immutable proxies,
-- so facing reaches the runtime actor through their projected position and
-- movement sink; a table double used by pure Lua specs takes the field. Returns
-- whether the target took the facing.
function Action.faceTarget(target, direction)
    if target == nil then
        return false
    end

    if type(target) ~= 'table' then
        local getPos = target.getPos
        local moveTo = target.moveTo
        if type(getPos) ~= 'function' or type(moveTo) ~= 'function' then
            return false
        end

        local position = getPos(target)
        if type(position) ~= 'table' or position[0] == nil or
            position[1] == nil or position[2] == nil then
            return false
        end

        moveTo(target, position[0], position[1], position[2], direction)
        return true
    end

    target.rotation = direction
    return true
end
