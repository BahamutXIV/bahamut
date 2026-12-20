-----------------------------------
-- Walkthrough DSL Implementation
-----------------------------------

if bahamut and bahamut.test and bahamut.test.walkthrough and bahamut.test.walkthrough.start then
    return bahamut.test.walkthrough
end

-- These are client-visible event packet identities used by the assertion DSL.
local OP_EVENT_FUNCTION = 0x0130    -- StartServerOrderEventFunction (delegateEvent)
local OP_END_EVENT = 0x0131         -- EndClientOrderEvent (player:endEvent)
local OP_SET_EVENT_STATUS = 0x0136  -- SetEventStatus (ENpc condition arming)
local OP_SET_QUEST_GRAPHIC = 0x00E3 -- SetActorQuestGraphic (overhead quest marker)
-- 0x0130 stores the delegated function name at payload offset 0x29.
local EVENT_FUNCTION_NAME_OFFSET = 0x29
local LUA_PARAM_INT32 = 0x00
local LUA_PARAM_STRING = 0x02
local LUA_PARAM_NUL = 0x00
local LUA_PARAM_END = 0x0F

local EVENT_KIND = { command = 0, talk = 1, push = 2, emote = 3 }

bahamut = bahamut or {}
bahamut.test = bahamut.test or {}
bahamut.test.walkthrough = bahamut.test.walkthrough or {}

local Walkthrough = {}
Walkthrough.__index = Walkthrough

local function readCString(payload, offset0based)
    local length = #payload
    local chars = {}
    local index = offset0based + 1
    while index <= length do
        local byte = payload[index]
        if byte == nil or byte == 0 then
            break
        end

        chars[#chars + 1] = string.char(byte)
        index = index + 1
    end

    return table.concat(chars)
end

-- sol vectors are one-based userdata, not Lua tables.
local function eventFunctionNames(result)
    local names = {}
    if result == nil or result.clientSends == nil then
        return names
    end

    for index = 1, #result.clientSends do
        local packet = result.clientSends[index]
        if packet.opcode == OP_EVENT_FUNCTION then
            names[#names + 1] = readCString(packet.payload, EVENT_FUNCTION_NAME_OFFSET)
        end
    end

    return names
end

local function hasOpcode(result, opcode)
    if result == nil or result.clientSends == nil then
        return false
    end

    for index = 1, #result.clientSends do
        if result.clientSends[index].opcode == opcode then
            return true
        end
    end

    return false
end

-- String parameters are framed as tag 0x02, bytes, then NUL.
local function payloadHasStringParam(payload, name)
    local payloadLength = #payload
    local nameLength = #name
    for start = 1, payloadLength - (nameLength + 1) do
        if payload[start] == LUA_PARAM_STRING then
            local matched = true
            for offset = 1, nameLength do
                if payload[start + offset] ~= string.byte(name, offset) then
                    matched = false
                    break
                end
            end

            if matched and payload[start + nameLength + 1] == LUA_PARAM_NUL then
                return true
            end
        end
    end

    return false
end

local function delegatedEventTargets(result, name)
    if result == nil or result.clientSends == nil then
        return false
    end

    for index = 1, #result.clientSends do
        local packet = result.clientSends[index]
        if packet.opcode == OP_EVENT_FUNCTION
            and payloadHasStringParam(packet.payload, name) then
            return true
        end
    end

    return false
end

function bahamut.test.walkthrough.start(opts)
    opts = opts or {}
    local app = bahamut.test.newApplication()
    assert(app:actorSpawnCount() > 0,
        'walkthrough start: the map composed no script actor spawn')
    local player = app:newPlayer(
        {
            sessionId = opts.sessionId or 0x100,
            zoneId = opts.zoneId,
            x = opts.x,
            y = opts.y,
            z = opts.z,
            rotation = opts.rotation,
            mainSkill = opts.mainSkill,
            level = opts.level,
            quests = opts.quests or {},
            completed = opts.completed,
            privateArea = opts.privateArea,
            privateAreaType = opts.privateAreaType,
            gmLevel = opts.gmLevel,
        })
    local login = player:login()
    assert(login.succeeded,
        'walkthrough login failed: ' .. tostring(login.errorName))
    return setmetatable(
        {
            app = app,
            player = player,
            last = nil,
        }, Walkthrough)
end

function Walkthrough:trigger(actorId, eventName, kind, param, ownerActorId)
    local eventType
    if kind == nil then
        eventType = EVENT_KIND.talk
    elseif type(kind) == 'number' then
        eventType = kind
    else
        eventType = EVENT_KIND[kind]
        assert(eventType ~= nil, 'unknown event kind: ' .. tostring(kind))
    end

    local luaParams = nil
    if param ~= nil then
        luaParams =
        {
            LUA_PARAM_INT32,
            math.floor(param / 0x1000000) % 0x100,
            math.floor(param / 0x10000) % 0x100,
            math.floor(param / 0x100) % 0x100,
            param % 0x100,
            LUA_PARAM_END,
        }
    end

    -- A synthetic click presumes the normal PUSH actor was visible.
    if eventType == EVENT_KIND.push then
        self.player:seedStreamedActor(ownerActorId or actorId)
    end

    self.last = self.player:startEvent(actorId, eventName, eventType, ownerActorId, luaParams)
    return self
end

-- A string answer is framed tag, bytes, NUL, the way a naming or search widget
-- reports back; the packet builder appends the parameter terminator itself.
local function encodeEventReturn(returnValue)
    if returnValue == nil then
        return nil
    end

    if type(returnValue) == 'string' then
        local params = { LUA_PARAM_STRING }
        for index = 1, #returnValue do
            params[#params + 1] = string.byte(returnValue, index)
        end

        params[#params + 1] = LUA_PARAM_NUL
        return params
    end

    return
    {
        LUA_PARAM_INT32,
        math.floor(returnValue / 0x1000000) % 0x100,
        math.floor(returnValue / 0x10000) % 0x100,
        math.floor(returnValue / 0x100) % 0x100,
        returnValue % 0x100,
    }
end

function Walkthrough:advanceEvent(returnValue)
    self.last = self.player:updateEvent(nil, nil, encodeEventReturn(returnValue))
    return self
end

-- The GM add command fails once the normal package has no room, so the walk
-- stops at the first refusal. Each quality is its own stack, and quality 1 is
-- the one the delete command frees.
function Walkthrough:fillBag(itemId)
    for quality = 1, 250 do
        self.last = self.player:sendChat('!additem ' .. itemId .. ' 1 ' .. quality)
        self:expectSucceeded()
        for index = 1, #self.last.clientSends do
            local payload = self.last.clientSends[index].payload
            local chars = {}
            for byte = 1, #payload do
                chars[#chars + 1] = string.char(payload[byte] >= 32 and payload[byte] < 127 and payload[byte] or 46)
            end

            if table.concat(chars):find('could not accept', 1, true) then
                return self
            end
        end
    end

    error('fillBag: the normal package never filled')
end

function Walkthrough:seedDirector(scriptPath)
    self.directorActorId = self.player:seedDirector(scriptPath)
    return self.directorActorId
end

-- The director the scripts themselves created, so a case drives the real one
-- rather than a stand-in seeded beside it.
function Walkthrough:findDirector(scriptPath)
    self.directorActorId = self.player:findDirector(scriptPath)
    return self.directorActorId
end

function Walkthrough:seedContentArea(directorActorId, areaName)
    return self.player:seedContentArea(
        directorActorId or self.directorActorId or 0, areaName)
end

function Walkthrough:driveSignal(name)
    self.last = self.player:driveSignal(name)
    return self
end

function Walkthrough:advanceTime(seconds)
    self.last = self.player:advanceTime(seconds)
    return self
end

function Walkthrough:tick(deltaMs)
    self.player:tickEventCoroutines(deltaMs)
    return self
end

function Walkthrough:tickContentUpdate()
    self.player:tickContentUpdate()
    return self
end

function Walkthrough:drain()
    self.last = self.player:drainPendingSessionSends()
    return self
end

function Walkthrough:addTp(delta)
    self.last = self.player:addTp(delta)
    return self
end

function Walkthrough:engage(targetActorId)
    self.last = self.player:engage(targetActorId)
    return self
end

function Walkthrough:advanceActionTick(deltaMs)
    self.last = self.player:advanceActionTick(deltaMs)
    return self
end

function Walkthrough:registerMob(spec)
    self.app:registerMob(spec)
    return self
end

function Walkthrough:damageMob(actorId, amount)
    self.app:damageMob(actorId, self.player.sessionId, amount)
    return self
end

function Walkthrough:assertWaitSignal(name)
    local got = self.player:coroutineWaitSignal()
    assert(got == name,
        'expected the director coroutine parked on waitForSignal("' .. tostring(name)
        .. '"), got "' .. tostring(got) .. '"')
    return self
end

function Walkthrough:assertWaitTime(seconds)
    local got = self.player:coroutineWaitTime()
    assert(got == seconds,
        'expected the coroutine parked on wait(' .. tostring(seconds)
        .. '), got ' .. tostring(got))
    return self
end

function Walkthrough:assertHasPendingSends()
    assert(self.player:hasPendingSessionSends(),
        'expected the session to hold pending tick-produced sends')
    return self
end

function Walkthrough:expectEventFn(name)
    local names = eventFunctionNames(self.last)
    for _, got in ipairs(names) do
        if got == name then
            return self
        end
    end

    error('expected delegated event function "' .. tostring(name)
        .. '", got [' .. table.concat(names, ', ') .. ']', 2)
end

function Walkthrough:expectNoEventFn(name)
    for _, got in ipairs(eventFunctionNames(self.last)) do
        if got == name then
            error('did not expect delegated event function "'
                .. tostring(name) .. '"', 2)
        end
    end

    return self
end

function Walkthrough:expectDelegatedEvent(name)
    if delegatedEventTargets(self.last, name) then
        return self
    end

    error('expected the last trigger to delegate client event "'
        .. tostring(name) .. '" (string param on a 0x0130 packet)', 2)
end

function Walkthrough:expectNoDelegatedEvent(name)
    if delegatedEventTargets(self.last, name) then
        error('expected the last step NOT to delegate client event "'
            .. tostring(name) .. '", but it did', 2)
    end

    return self
end

function Walkthrough:expectEnd()
    assert(hasOpcode(self.last, OP_END_EVENT),
        'expected the event to end (0x0131 EndClientOrderEvent)')
    return self
end

function Walkthrough:expectOpcode(opcode)
    assert(hasOpcode(self.last, opcode),
        string.format('expected an outbound packet with opcode 0x%04X', opcode))
    return self
end

function Walkthrough:expectQuestGraphic(actorId, icon)
    local got = nil
    local sends = self.last and self.last.clientSends
    if sends ~= nil then
        for index = 1, #sends do
            local packet = sends[index]
            if packet.opcode == OP_SET_QUEST_GRAPHIC and packet.sourceId == actorId then
                got = packet.payload[1]
                    + packet.payload[2] * 0x100
                    + packet.payload[3] * 0x10000
                    + packet.payload[4] * 0x1000000
            end
        end
    end

    assert(got ~= nil, string.format(
        'expected a SetActorQuestGraphic packet for actor 0x%08X', actorId))
    assert(got == icon, string.format(
        'expected SetActorQuestGraphic icon 0x%X for actor 0x%08X, got 0x%X',
        icon, actorId, got))
    return self
end

function Walkthrough:expectSucceeded()
    assert(self.last ~= nil and self.last.succeeded,
        'expected the trigger to succeed, error='
        .. tostring(self.last and self.last.errorName))
    return self
end

function Walkthrough:assertHasQuest(questId)
    assert(self.player:hasQuest(questId),
        'expected the player to have quest ' .. tostring(questId))
    return self
end

function Walkthrough:assertNoQuest(questId)
    assert(not self.player:hasQuest(questId),
        'expected the player NOT to have quest ' .. tostring(questId))
    return self
end

function Walkthrough:assertPhase(questId, phase)
    local got = self.player:questPhase(questId)
    assert(got == phase,
        'expected quest ' .. tostring(questId) .. ' at phase '
        .. tostring(phase) .. ', got ' .. tostring(got))
    return self
end

function Walkthrough:assertFlag(questId, bit, expected)
    if expected == nil then
        expected = true
    end

    local got = self.player:questFlag(questId, bit)
    assert(got == expected,
        'expected quest ' .. tostring(questId) .. ' flag bit '
        .. tostring(bit) .. ' to be ' .. tostring(expected)
        .. ', got ' .. tostring(got))
    return self
end

-- Content flags live in a named CharVar; the walkthrough
-- harness runs the real quest content in its own Lua host, so this checks the
-- CharVar by the name the quest file itself declares, not a row bit.
function Walkthrough:assertNamedFlag(questId, name, expected)
    if expected == nil then
        expected = true
    end

    local got = self.player:getCharVar('Quest[' .. questId .. ']' .. name) == 1
    assert(got == expected,
        'expected quest ' .. tostring(questId) .. ' flag ' .. name
        .. ' to be ' .. tostring(expected)
        .. ', got ' .. tostring(got))
    return self
end

function Walkthrough:assertCounter(questId, index, value)
    local got = self.player:questCounter(questId, index)
    assert(got == value,
        'expected quest ' .. tostring(questId) .. ' counter ' .. tostring(index)
        .. ' to be ' .. tostring(value) .. ', got ' .. tostring(got))
    return self
end

-- uniqueId names one alias row of a shared trigger class.
function Walkthrough:assertQuestEnpc(questId, actorClassId, flag, uniqueId)
    local got = self.player:questEnpcFlag(questId, actorClassId, uniqueId)
    assert(got == flag,
        'expected quest ' .. tostring(questId) .. ' enpc ' .. tostring(actorClassId)
        .. (uniqueId ~= nil and (' ' .. uniqueId) or '')
        .. ' flag ' .. tostring(flag) .. ', got ' .. tostring(got))
    return self
end

function Walkthrough:assertZone(zoneId)
    local got = self.player:currentZoneId()
    assert(got == zoneId,
        'expected the player in zone ' .. tostring(zoneId) .. ', got ' .. tostring(got))
    return self
end

function Walkthrough:assertPrivateAreaType(privateAreaType)
    local got = self.player:currentPrivateAreaType()
    assert(got == privateAreaType,
        'expected private-area type ' .. tostring(privateAreaType)
        .. ', got ' .. tostring(got))
    return self
end

-- A private area is its name and level together: level 0 alone reads the
-- same as the public zone, so an echo entry is only proven with both.
function Walkthrough:assertPrivateArea(privateAreaName, privateAreaType)
    local gotName = self.player:currentPrivateAreaName()
    assert(gotName == privateAreaName,
        'expected private area ' .. tostring(privateAreaName)
        .. ', got ' .. tostring(gotName))
    return self:assertPrivateAreaType(privateAreaType)
end

function Walkthrough:assertPublicArea()
    return self:assertPrivateArea('', 0)
end

function Walkthrough:eventFunctions()
    return eventFunctionNames(self.last)
end


local STEP_ACTIONS =
{
    {
        key = 'trigger',
        run = function(self, a)
            self:trigger(a.actor, a.event, a.kind, a.param, a.owner)
        end,
    },
    {
        key = 'advanceEvent',
        run = function(self, a)
            self:advanceEvent(a.returnValue)
        end,
    },
    {
        key = 'driveSignal',
        run = function(self, a)
            self:driveSignal(a.signal)
        end,
    },
    {
        key = 'advanceTime',
        run = function(self, a)
            self:advanceTime(a.seconds)
        end,
    },
    {
        key = 'tick',
        run = function(self, a)
            self:tick(a.ms)
        end,
    },
    {
        key = 'tickContentUpdate',
        run = function(self)
            self:tickContentUpdate()
        end,
    },
    {
        key = 'drain',
        run = function(self)
            self:drain()
        end,
    },
}

function Walkthrough:steps(rows)
    for index = 1, #rows do
        local row = rows[index]
        local label = 'step ' .. index
            .. (row.step and (' (' .. tostring(row.step) .. ')') or '')

        local actionKey, actionRun
        for _, verb in ipairs(STEP_ACTIONS) do
            if row[verb.key] ~= nil then
                if actionKey ~= nil then
                    error(label .. ': a row carries at most one action, found both '
                        .. actionKey .. ' and ' .. verb.key, 2)
                end

                actionKey = verb.key
                actionRun = verb.run
            end
        end

        assert(actionKey ~= nil or row.expect ~= nil,
            label .. ': a row needs an action or an expect list')

        if actionKey ~= nil then
            local ok, err = pcall(actionRun, self, row[actionKey])
            assert(ok, label .. ': action ' .. actionKey .. ' raised: '
                .. tostring(err))
        end

        if row.expect ~= nil then
            for e = 1, #row.expect do
                local exp = row.expect[e]
                local method = self[exp[1]]
                assert(type(method) == 'function',
                    label .. ': unknown expectation "' .. tostring(exp[1]) .. '"')
                local ok, err = pcall(method, self, exp[2], exp[3], exp[4])
                assert(ok, label .. ', expectation ' .. e .. ' ('
                    .. tostring(exp[1]) .. '): ' .. tostring(err))
            end
        end
    end

    return self
end

bahamut.test.walkthrough.EVENT_KIND = EVENT_KIND

describe('walkthrough DSL self-smoke', function()
    it('starts a seeded player and reads quest state through assertions', function()
        local p = bahamut.test.walkthrough.start(
            {
                quests = { { id = 110005, phase = 0, flags = 0x2 } },
            })
        p:assertHasQuest(110005)
            :assertNoQuest(999999)
            :assertPhase(110005, 0)
            :assertFlag(110005, 1)
            :assertFlag(110005, 0, false)
    end)
end)
