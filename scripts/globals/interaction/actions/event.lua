-----------------------------------
-- Event
-- Client-delegated cutscene/dialogue action: resolves the wire actor,
-- calls delegateEvent, and reports whether the production event yielded.
-----------------------------------

Event = Event or Action:make(Action.Type.Event)

local function callSucceeded(result)
    if result == false then
        return false
    end

    if type(result) == 'table' and result.succeeded == false then
        return false
    end

    return true
end

function Event:new(eventId, ...)
    local obj = {}
    setmetatable(obj, self)
    self.__index = self
    obj.id = eventId
    obj.options = { ... }
    obj.type = Action.Type.Event
    obj._isAction = true
    return obj
end

-- Retail delegated an owning quest's own events to the owned-quest handle, so
-- resolve it per player: one Event is shared by every player, and the quest
-- definition itself is not a wire actor.
local function resolveActor(event, player, targetEntity)
    local questId = event.eventActorQuestId
    if questId == nil then
        return event.eventActor or targetEntity or player
    end

    assert(type(player.getQuest) == 'function',
        'Event:questActor requires a player with getQuest')
    local activeQuest = player:getQuest(questId)
    -- An offer runs before the quest is owned; retail named the static quest
    -- actor there, so those routes must stay on event():actor(getStaticActor).
    assert(activeQuest ~= nil, string.format(
        'event %s requires quest %s to be owned',
        tostring(event.id), tostring(questId)))
    return activeQuest
end

function Event:perform(player, targetEntity)
    local unpackFn = (table and table.unpack) or unpack
    if type(callClientFunction) ~= 'function' or not player or
        type(player.runEventFunction) ~= 'function' then
        return Action.makeOutcome(Action.Outcome.Error)
    end

    local actor = resolveActor(self, player, targetEntity)
    local result = callClientFunction(
        player, 'delegateEvent', player, actor, self.id, unpackFn(self.options))
    if not callSucceeded(result) then
        return Action.makeOutcome(Action.Outcome.Error, result)
    end

    -- The client's answer to a confirm arrives as the delegate's own result,
    -- so a declared expectation stops the chain here: a declined offer must
    -- never reach the actions after it.
    if self.expectedResult ~= nil and result ~= self.expectedResult then
        local declined = Action.makeOutcome(Action.Outcome.Fallback, result)
        -- The scene still ran to the client's refusal, so the caller must
        -- end it rather than fall through to a second default talk.
        declined.eventDeclined = true
        return declined
    end

    local outcome = Action.makeOutcome(Action.Outcome.Started, result)
    -- Event completion routing is only valid after this action actually
    -- yielded on the production event wait, so preserve that provenance.
    outcome.eventStarted = true
    outcome.eventYielded = true
    -- The delegated event never reaches session state, so completion routing
    -- can only learn its name here. Numeric ids are not client event names.
    if type(self.id) == 'string' then
        outcome.eventName = self.id
    end

    return outcome
end

function Event:expect(value)
    assert(value ~= nil, 'Event:expect requires a client result value')
    self.expectedResult = value
    return self
end

function Event:actor(actor)
    -- A registered Quest reaches its own sections, and a section reaches
    -- this Event, so handing one to the handle bridge fails deep in C++
    -- argument conversion. Reject it where the authoring mistake is, keyed on
    -- the class marker rather than a field a definition might not carry.
    assert(type(actor) ~= 'table' or actor._isQuestDefinition ~= true,
        'Event:actor requires a wire actor handle, not a quest definition; use Quest:progressEvent')
    self.eventActor = actor
    self.eventActorQuestId = nil
    return self
end

-- Marks the owning quest as the delegate actor by identity, resolved at
-- perform time so the shared action never stores a per-player handle.
function Event:questActor(questId)
    assert(type(questId) == 'number',
        'Event:questActor requires a numeric quest id')
    self.eventActor = nil
    self.eventActorQuestId = questId
    return self
end
