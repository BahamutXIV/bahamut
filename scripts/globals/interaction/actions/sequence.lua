-----------------------------------
-- Sequence
-- Ordered list of actions (events, messages, faces, waits) performed as
-- one unit; reports the combined completion provenance of its members.
-----------------------------------

Sequence = Sequence or Action:make(Action.Type.Sequence)

local function parseEntry(entry)
    if type(entry) ~= 'table' then
        return nil
    end

    if bahamut.actionParser.isAction(entry) then
        return entry
    end

    local eventId = entry.event or entry.cutscene
    if eventId ~= nil then
        local unpackFn = (table and table.unpack) or unpack
        local event = Event:new(eventId, unpackFn(entry.options or {}))
        if entry.actor ~= nil then event:actor(entry.actor) end

        return event
    end

    local messageId = entry.text or entry.message
    if messageId ~= nil then
        local unpackFn = (table and table.unpack) or unpack
        local message = Message:new(messageId, unpackFn(entry.options or {}))
        if entry.face ~= nil then
            message:face(entry.face)
        end

        return message
    end

    if entry.face ~= nil then
        return { type = Action.Type.Face, face = entry.face }
    end

    return nil
end

local function inCoroutine()
    if type(coroutine) ~= 'table' or type(coroutine.running) ~= 'function' then
        return false
    end

    local running, isMain = coroutine.running()
    return running ~= nil and isMain ~= true
end

local function performAction(action, player, targetEntity)
    if not action then
        return Action.makeOutcome(Action.Outcome.Handled)
    end

    if action.type == Action.Type.Face then
        local npc = targetEntity
        if npc and type(action.face) == 'number' and
            Action.faceTarget(npc, action.face) then
            return Action.makeOutcome(Action.Outcome.Handled)
        end

        return Action.makeOutcome(Action.Outcome.Fallback)
    elseif action.type == Action.Type.Wait then
        if not inCoroutine() then
            return Action.makeOutcome(Action.Outcome.Error)
        end

        local seconds = (tonumber(action.milliseconds) or 0) / 1000
        if type(wait) ~= 'function' then
            return Action.makeOutcome(Action.Outcome.Error)
        end

        wait(seconds)
        return Action.makeOutcome(Action.Outcome.Handled)
    elseif type(action.perform) == 'function' then
        return action:perform(player, targetEntity)
    end

    return Action.makeOutcome(Action.Outcome.Fallback)
end

function Sequence:new(entries)
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.actions = {}
    obj.type = Action.Type.Sequence
    obj._isAction = true
    if type(entries) ~= 'table' then
        return obj
    end

    for _, entry in ipairs(entries) do
        local action = parseEntry(entry)
        if action then
            obj.actions[#obj.actions + 1] = action
            if type(entry) == 'table' and entry.wait then
                obj.actions[#obj.actions + 1] =
                {
                    type = Action.Type.Wait,
                    milliseconds = entry.wait,
                }
            end
        elseif type(entry) == 'table' and entry.wait then
            obj.actions[#obj.actions + 1] =
            {
                type = Action.Type.Wait,
                milliseconds = entry.wait,
            }
        end
    end

    obj.id = obj.actions[1] and obj.actions[1].id or nil
    return obj
end

function Sequence:perform(player, targetEntity)
    local last
    local eventStarted = false
    local eventYielded = false
    local eventName
    for _, action in ipairs(self.actions) do
        last = performAction(action, player, targetEntity)
        if Action.isOutcome(last) then
            eventStarted = eventStarted or last.eventStarted == true
            eventYielded = eventYielded or last.eventYielded == true
            -- The last delegated event is the one whose resume ends the
            -- coroutine, so its name is the one completion routing owes.
            if last.eventStarted == true then
                eventName = last.eventName
            end
        end

        if Action.isOutcome(last) and
            (last.kind == Action.Outcome.Error or
                last.kind == Action.Outcome.Fallback) then
            return last
        end
    end

    local outcome = Action.makeOutcome(Action.Outcome.Progress, last)
    outcome.eventStarted = eventStarted
    outcome.eventYielded = eventYielded
    outcome.eventName = eventName
    return outcome
end

function Sequence:addNext(nextAction)
    assert(nextAction ~= nil, 'Sequence:addNext requires an action')
    if not self.id and nextAction.id then
        self.id = nextAction.id
    end

    self.actions[#self.actions + 1] = nextAction
    return self
end

function Sequence:message(messageId)
    return self:addNext(Message:new(messageId))
end

function Sequence:face(rotation)
    return self:addNext({ type = Action.Type.Face, face = rotation })
end

function Sequence:wait(milliseconds)
    return self:addNext({ type = Action.Type.Wait, milliseconds = milliseconds })
end
