-----------------------------------
-- Spec: Interaction Framework
-----------------------------------

describe('interaction action framework', function()
    -- The C++ handle bridge reads handle arguments as opaque references and
    -- walks plain tables, failing on a cycle or past depth 64. Mirror both so
    -- an unserializable delegateEvent actor fails here, not only in the live
    -- runtime (src/common/lua/lua_handles.cpp, ReadValue).
    local function assertSerializable(value, handles, active, depth)
        if type(value) ~= 'table' or handles[value] then
            return
        end

        assert(depth < 64 and not active[value],
            'Lua handle argument table is cyclic or too deep')
        active[value] = true
        for _, nested in pairs(value) do
            assertSerializable(nested, handles, active, depth + 1)
        end

        active[value] = nil
    end

    local function makePlayer(spec)
        spec = spec or {}
        -- Owned quests are handle userdata in production, so the mirror must
        -- treat the mock stand-ins as opaque rather than walk them.
        local handles = {}
        for _, activeQuest in pairs(spec.quests or {}) do
            handles[activeQuest] = true
        end

        local player =
        {
            started = {},
            eventActors = {},
            eventOptions = {},
            getID = function() return spec.characterId or 0x100 end,
            hasQuest = function(self, questId)
                return spec.quests and spec.quests[questId] ~= nil
            end,
            getQuest = function(self, questId)
                local owned = spec.quests and spec.quests[questId]
                if owned == nil then
                    return nil
                end

                -- Production builds a fresh handle per lookup; mirror that so
                -- nothing here can pass by remembering one handle's identity.
                return setmetatable(
                    {
                        _owned = owned,
                        characterId = spec.characterId or 0x100,
                        questId = questId,
                    }, { __index = owned })
            end,
            getZoneId = function() return spec.zoneId or 133 end,
            getEventType = function() return spec.eventType or 1 end,
            getEventName = function() return spec.eventName end,
            getEventResult = function() return spec.eventResult end,
            runEventFunction = function(self, functionName, _, actor, eventId, ...)
                assert(functionName == 'delegateEvent',
                    'event actions should use delegateEvent')
                assertSerializable(actor, handles, {}, 0)
                self.started[#self.started + 1] = eventId
                self.eventActors[#self.eventActors + 1] = actor
                self.eventOptions[#self.eventOptions + 1] = { ... }
            end,
            sendGameMessage = function(self, owner, messageId, log, ...)
                self.messageOwner = owner
                self.messageLog = log
                self.lastMessage = messageId
                return true
            end,
        }
        return player
    end

    before_each(function()
        bahamut.questDispatch.reset()
    end)

    it('exposes the container without the removed action priority surfaces', function()
        local actor = Actor:new('Actor[framework]')
        assert(getmetatable(Actor).__index == Container,
            'Actor should inherit Container')
        assert(Action.Priority == nil,
            'per-action priority values should not be exposed')
        assert(Action.Type.Release == nil and Action.Type.KeyItem == nil,
            'unused action types should not be exposed')
        assert(Action.Outcome.NotHandled == nil and
            Action.Outcome.Unhandled == nil and Action.Outcome.Success == nil and
            Action.Outcome.EventStarted == nil and Action.Outcome.Event == nil and
            Action.Outcome.MessageSent == nil and Action.Outcome.Message == nil and
            Action.Outcome.SequenceStarted == nil and Action.Outcome.Sequence == nil and
            Action.Outcome.Lambda == nil and Action.Outcome.Completed == nil and
            Action.Outcome.Interrupted == nil and Action.Outcome.Failed == nil and
            Action.Result == nil,
            'outcome aliases should not be exposed')
        local outcome = Action.makeOutcome(Action.Outcome.Handled)
        assert(outcome.detail == nil and outcome.handled == nil,
            'outcomes should only expose the canonical kind and value')
        assert(bahamut.actionParser.getActionVarName == nil,
            'unused action variable naming helper should not be exposed')
        assert(actor:event(10).priority == nil,
            'events should not carry action priority')
        assert(actor:sequence({ text = 30 }).priority == nil,
            'sequences should not carry action priority')
        assert(actor:lambda(function() end).priority == nil,
            'lambdas should not carry action priority')
        assert(actor:noAction().priority == nil,
            'noAction should not carry action priority')
        assert(actor.priorityEvent == nil and actor.progressEvent == nil and
            actor.replaceEvent == nil and actor.replaceMessage == nil,
            'container should not expose priority wrappers')
        assert(Container.getVar == nil and
            Container.setVar == nil and
            Container.incrementVar == nil and
            Container.setLocalVar == nil,
            'container should not duplicate actor variable methods')
        assert(rawget(Message, 'Type') == nil and actor.messageText == nil and
            actor.messageSpecial == nil and actor.messageName == nil,
            'message special/name type surfaces should be removed')
        assert(actor:sequence(30).type == Action.Type.Sequence,
            'numeric sequence arguments should not fall back to Message')
    end)

    it('returns explicit outcomes and preserves failed event errors', function()
        local player = makePlayer({ quests = { [701] = {} } })
        local result
        local co = coroutine.create(function()
            result = Event:new(101):perform(player)
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT',
            'event should park on the production event wait')
        local resumed = coroutine.resume(co, true)
        assert(resumed, 'event coroutine should resume successfully')
        assert(type(result) == 'table' and result.kind == 'started',
            'event perform should return started outcome')
        assert(player.started[1] == 101,
            'event action should execute the delegateEvent bridge')

        local failedStart = Event:new(102):perform({})
        assert(failedStart.kind == 'error',
            'failed event start should return explicit error outcome')
        assert(NoAction:new():perform(player).kind == 'noAction',
            'NoAction should return explicit noAction outcome')
        assert(Message:new(103):perform(player).kind == 'handled',
            'Message should return explicit handled outcome')
        assert(player.messageLog == 0x20,
            'Message should use the established 0x20 game-message log')
    end)

    it('uses one non-shadowed message face path', function()
        local player = makePlayer({ quests = { [708] = {} } })
        local target = {}
        local message = Message:new(108):face(1.25):face(2.5)
        local result = message:perform(player, target)
        assert(result.kind == 'handled' and target.rotation == 2.500 and
            type(message.face) == 'function',
            'Message:face should retain a callable method and rotate the actor')

        local combined = bahamut.actionParser.parseActionDef({ text = 109, face = 3.75 })
        combined:perform(player, target)
        assert(target.rotation == 3.750,
            'combined text/face shorthand should use Message:face')
    end)

    it('executes returned actions while retaining boolean route compatibility', function()
        local player = makePlayer({ quests = { [701] = {} } })
        local quest = { questId = 701 }
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'ActionNpc',
            { onTrigger = { event = 104 } })
        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(player, {}, 'ActionNpc')
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT',
            'action route should park on the production event wait')
        local resumed = coroutine.resume(co, true)
        assert(resumed and routed == true and player.started[1] == 104,
            'dispatcher should execute returned event action')
    end)

    it('delegates a registered quest progress event to the owned quest', function()
        local activeQuest = { updateENpcs = function() end }
        local quest = Quest:new(718)
        local player = makePlayer({ quests = { [718] = activeQuest } })
        local finished = false
        -- addSection is what closes the cycle a simplified quest object hides:
        -- quest -> sections -> npc spec -> the Event -> back to the quest.
        quest:addSection(
            {
                priority = bahamut.questPriority.DEFAULT,
                [133] =
                {
                    ProgressNpc =
                    {
                        onTrigger = quest:progressEvent('processEventProgress', 7),
                        onFinish = function() finished = true end,
                    },
                },
            })

        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(
                player, {}, 'ProgressNpc')
        end)
        local started, waitKind = coroutine.resume(co)
        assert(started, 'quest progressEvent route raised: ' .. tostring(waitKind))
        assert(waitKind == '_WAIT_EVENT',
            'quest progressEvent should park on the production event wait')
        assert(coroutine.resume(co, true) and routed == true and
            player.started[1] == 'processEventProgress' and
            player.eventActors[1]._owned == activeQuest and
            player.eventOptions[1][1] == 7,
            'quest progressEvent must delegate to the owned-quest handle')
        assert(finished, 'a delegated progress event must route its completion')
        assert(Actor:new('Actor[plain]').progressEvent == nil,
            'progressEvent must remain Quest-only')
    end)

    it('rejects a registered quest definition as a wire actor', function()
        local quest = Quest:new(720)
        local ok, err = pcall(function()
            return quest:event('processEventBadActor'):actor(quest)
        end)
        assert(not ok and tostring(err):find('wire actor handle', 1, true),
            'Event:actor must reject a Quest, got ' .. tostring(err))
    end)

    it('writes a flag immediately and refreshes ENpcs once the parked completion resumes', function()
        local calls = {}
        local vars = {}
        local activeQuest =
        {
            -- resolveOwnedQuest duck-types an owned quest by this field's
            -- presence; getCharVar/setCharVar is what getFlag/setFlag
            -- actually calls once resolved.
            getQuestFlag = function() return false end,
            getCharVar = function(_, name) return vars[name] or 0 end,
            setCharVar = function(_, name, value)
                vars[name] = value
                calls[#calls + 1] = 'set'
            end,
            updateENpcs = function() calls[#calls + 1] = 'enpcs' end,
        }
        local quest = Quest:new(719)
        quest.flags = { DONE = 0 }
        local player = makePlayer({ quests = { [719] = activeQuest } })
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'DirtyCoroutine',
            {
                onTrigger = function(_, _, owned)
                    quest:setFlag(owned, 'DONE', true)
                    return quest:progressEvent('processEventDirty')
                end,
                onFinish = function()
                    calls[#calls + 1] = 'finish'
                end,
            })

        local co = coroutine.create(function()
            bahamut.questDispatch.tryRouteEvent(
                player, {}, 'DirtyCoroutine')
        end)
        assert(select(2, coroutine.resume(co)) == '_WAIT_EVENT' and
            table.concat(calls, ',') == 'set' and
            vars['Quest[719]DONE'] == 1,
            'the flag write must be saved while the event is still parked')
        assert(coroutine.resume(co, true) and
            table.concat(calls, ',') == 'set,finish,enpcs',
            'resumed completion must refresh ENpcs after its handler, with no separate flush')
    end)

    it('routes coroutine completion only after a yielded event resumes', function()
        local calls = 0
        local causeSeen
        local player = makePlayer(
            {
                quests = { [705] = {} },
                eventName = 'yielded',
                yieldStart = true,
            })
        local quest = { questId = 705 }
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'YieldNpc',
            {
                onTrigger = { event = 'processEventYield' },
                onFinish = function(_, _, _, _, cause)
                    calls = calls + 1
                    causeSeen = cause
                    return NoAction:new()
                end,
            })

        local routeResult
        local co = coroutine.create(function()
            routeResult = bahamut.questDispatch.tryRouteEvent(
                player, {}, 'YieldNpc')
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT' and calls == 0,
            'completion must not route while the event coroutine is parked')

        local resumed, legacyResult = coroutine.resume(co, true)
        assert(resumed and routeResult == true and
            calls == 1 and causeSeen == 'coroutineComplete',
            'resumed event should route one coroutineComplete handler: ' ..
            tostring(resumed) .. ':' .. tostring(legacyResult) .. ':' ..
            tostring(routeResult) .. ':' .. tostring(calls) .. ':' ..
            tostring(causeSeen))
    end)

    it('keys resumed completion on the delegated event, not the trigger', function()
        local player = makePlayer(
            {
                quests = { [711] = {} },
                eventName = 'talkDefault',
                eventResult = 2,
            })
        local delegatedCalls = 0
        local triggerCalls = 0
        local seenName
        local seenResult
        bahamut.questDispatch.registerSection(
            { questId = 711 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'DelegateNpc',
            {
                onTrigger = { event = 'processEvent100' },
                onFinish =
                {
                    processEvent100 = function(_, _, _, eventName, _, eventResult)
                        delegatedCalls = delegatedCalls + 1
                        seenName = eventName
                        seenResult = eventResult
                        return NoAction:new()
                    end,
                    talkDefault = function()
                        triggerCalls = triggerCalls + 1
                        return NoAction:new()
                    end,
                },
            })

        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(player, {}, 'DelegateNpc')
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT' and delegatedCalls == 0,
            'a delegating trigger should park on the production event wait')

        local resumed = coroutine.resume(co, true)
        assert(resumed and routed == true and player.started[1] == 'processEvent100',
            'the delegating trigger should reach the delegateEvent bridge')
        assert(delegatedCalls == 1 and triggerCalls == 0,
            'completion must key on the delegated event name, not the trigger: ' ..
            tostring(delegatedCalls) .. ':' .. tostring(triggerCalls))
        assert(seenName == 'processEvent100' and seenResult == 2,
            'the rerouted handler should receive the delegated name and client result: ' ..
            tostring(seenName) .. ':' .. tostring(seenResult))
    end)

    it('routes shared completion on the delegated event name', function()
        local player = makePlayer(
            {
                quests = { [717] = {} },
                eventName = 'talkDefault',
                eventResult = 1,
            })
        local seenName
        local seenCause
        local seenResult
        bahamut.questDispatch.registerSection(
            { questId = 717 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'SharedDelegateNpc',
            {
                onTrigger = { event = 'processEventShared' },
                onFinish =
                {
                    processEventShared = function(_, _, _, eventName, cause, result)
                        seenName = eventName
                        seenCause = cause
                        seenResult = result
                        return NoAction:new()
                    end,
                },
            })

        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(
                player, {}, 'SharedDelegateNpc')
        end)
        assert(select(2, coroutine.resume(co)) == '_WAIT_EVENT',
            'shared completion route should park on the delegated event')
        assert(coroutine.resume(co, true) and routed == true and
            seenName == 'processEventShared' and
            seenCause == 'coroutineComplete' and seenResult == 1,
            'onFinish must use the delegated completion key and preserve result')
    end)

    it('still routes completion keyed by the trigger event name', function()
        local sameNameCalls = 0
        local fallbackCalls = 0
        local player = makePlayer(
            {
                quests = { [712] = {}, [713] = {} },
                eventName = 'pushDefault',
            })
        bahamut.questDispatch.registerSection(
            { questId = 712 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'SameNameNpc',
            {
                onTrigger = { event = 'pushDefault' },
                onFinish =
                {
                    pushDefault = function()
                        sameNameCalls = sameNameCalls + 1
                        return NoAction:new()
                    end,
                },
            })
        -- A numeric event id carries no client event name, so the trigger name
        -- stays the completion key.
        bahamut.questDispatch.registerSection(
            { questId = 713 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NumericNpc',
            {
                onTrigger = { event = 120 },
                onFinish =
                {
                    pushDefault = function()
                        fallbackCalls = fallbackCalls + 1
                        return NoAction:new()
                    end,
                },
            })

        local function runRoute(npcName)
            local co = coroutine.create(function()
                bahamut.questDispatch.tryRouteEvent(player, {}, npcName)
            end)
            assert(select(2, coroutine.resume(co)) == '_WAIT_EVENT',
                'trigger-named route should park on the production event wait')
            assert(coroutine.resume(co, true),
                'trigger-named route should resume successfully')
        end

        runRoute('SameNameNpc')
        runRoute('NumericNpc')
        assert(sameNameCalls == 1 and fallbackCalls == 1,
            'trigger-keyed completion must survive the delegated-name reroute: ' ..
            tostring(sameNameCalls) .. ':' .. tostring(fallbackCalls))
    end)

    it('keys sequence completion on the last event the sequence started', function()
        local quest = Quest:new(714)
        local player = makePlayer(
            {
                quests = { [714] = {}, [715] = {}, [716] = {} },
                eventName = 'talkDefault',
            })
        local calls = {}
        local function countingHandler(name)
            return function()
                calls[name] = (calls[name] or 0) + 1
                return NoAction:new()
            end
        end

        local function runRoute(npcName, resumeCount)
            local co = coroutine.create(function()
                bahamut.questDispatch.tryRouteEvent(player, {}, npcName)
            end)
            assert(select(2, coroutine.resume(co)) == '_WAIT_EVENT',
                'sequence route should park on its first event')
            for _ = 1, resumeCount do
                assert(coroutine.resume(co, true),
                    'sequence route should resume without error')
            end
        end

        -- Two named events: the second is the one whose resume ends the
        -- coroutine, so completion belongs to it alone.
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'TwoEventNpc',
            {
                onTrigger = quest:sequence(
                    quest:event('evA'), quest:event('evB')),
                onFinish =
                {
                    evA = countingHandler('evA'),
                    evB = countingHandler('evB'),
                    talkDefault = countingHandler('twoEventTrigger'),
                },
            })
        runRoute('TwoEventNpc', 2)
        assert(calls.evB == 1 and calls.evA == nil and
            calls.twoEventTrigger == nil,
            'only the last started event should own sequence completion: ' ..
            tostring(calls.evA) .. ':' .. tostring(calls.evB))

        -- The shipped content shape: a named event followed by a lambda tail.
        bahamut.questDispatch.registerSection(
            { questId = 715 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'LambdaTailNpc',
            {
                onTrigger = quest:sequence(
                    quest:event('evLambda'),
                    quest:lambda(function() return true end)),
                onFinish =
                {
                    evLambda = countingHandler('evLambda'),
                    talkDefault = countingHandler('lambdaTrigger'),
                },
            })
        runRoute('LambdaTailNpc', 1)
        assert(calls.evLambda == 1 and calls.lambdaTrigger == nil,
            'a non-event tail must not displace the delegated event name: ' ..
            tostring(calls.evLambda) .. ':' .. tostring(calls.lambdaTrigger))

        -- A numeric tail starts an event with no client name, so completion
        -- falls back to the trigger rather than the earlier named event.
        bahamut.questDispatch.registerSection(
            { questId = 716 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'NumericTailNpc',
            {
                onTrigger = quest:sequence(
                    quest:event('evNamed'), quest:event(121)),
                onFinish =
                {
                    evNamed = countingHandler('evNamed'),
                    talkDefault = countingHandler('numericTrigger'),
                },
            })
        runRoute('NumericTailNpc', 2)
        assert(calls.numericTrigger == 1 and calls.evNamed == nil,
            'an unnamed trailing event must fall back to the trigger name: ' ..
            tostring(calls.numericTrigger) .. ':' .. tostring(calls.evNamed))
    end)

    it('preserves event provenance through trailing sequence actions', function()
        local calls = 0
        local player = makePlayer(
            {
                quests = { [706] = {} },
                eventName = 'sequence',
            })
        local quest = { questId = 706 }
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'SequenceNpc',
            {
                onTrigger = Sequence:new(
                    {
                        { event = 'sequenceEvent' },
                        { text = 707 },
                        { wait = 25 },
                    }),
                onFinish = function()
                    calls = calls + 1
                    return NoAction:new()
                end,
            })

        local outcome
        local co = coroutine.create(function()
            outcome = bahamut.questDispatch.tryRouteEvent(
                player, {}, 'SequenceNpc')
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT' and calls == 0,
            'sequence event should park before trailing actions')
        local waiting, timeKind = coroutine.resume(co, true)
        assert(waiting and timeKind == '_WAIT_TIME' and calls == 0 and
            player.lastMessage == 707,
            'trailing message and wait should execute before completion routing')
        local resumed = coroutine.resume(co)
        assert(resumed and outcome == true and calls == 1,
            'sequence should auto-route one completion after its event resume')
    end)

    it('does not complete a custom started outcome that never yielded', function()
        local calls = 0
        local player = makePlayer({ quests = { [707] = {} } })
        local quest = { questId = 707 }
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'StartedNpc',
            {
                onTrigger = function()
                    return Sequence:new(
                        {
                            {
                                _isAction = true,
                                perform = function()
                                    local outcome = Action.makeOutcome(Action.Outcome.Started)
                                    outcome.eventYielded = true
                                    return outcome
                                end,
                            },
                        })
                end,
                onFinish = function()
                    calls = calls + 1
                    return NoAction:new()
                end,
            })

        local routed
        local co = coroutine.create(function()
            routed = bahamut.questDispatch.tryRouteEvent(
                player, {}, 'StartedNpc')
        end)
        local resumed = coroutine.resume(co)
        assert(resumed and routed == true and calls == 0,
            'non-yielding started outcomes must not route completion')
    end)

    it('delegates events through the production callClientFunction bridge', function()
        local calls = {}
        local player =
        {
            runEventFunction = function(self, functionName, ...)
                calls[#calls + 1] = { functionName, ... }
            end,
        }
        local outcome
        local actor = { id = 11 }
        assert(type(callClientFunction) == 'function',
            'bahamut_test should load the production callClientFunction helper')
        local co = coroutine.create(function()
            local action = bahamut.actionParser.parseActionDef(
                {
                    event = 'processEventBridge',
                    options = { 7, 8 },
                    actor = actor,
                })
            outcome = action:perform(player, { id = 9 })
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_EVENT' and calls[1][1] == 'delegateEvent' and
            calls[1][3] == actor and calls[1][4] == 'processEventBridge' and
            calls[1][5] == 7 and calls[1][6] == 8,
            'Event should use delegateEvent with explicit actor and options')
        local resumed = coroutine.resume(co, true)
        assert(resumed and outcome.kind == 'started',
            'delegateEvent bridge should resume to a started outcome')
    end)

    it('uses production actor rotation and wait helpers in sequences', function()
        local target = {}
        local outcome
        local co = coroutine.create(function()
            outcome = Sequence:new(
                {
                    { face = 1.5 },
                    { wait = 1000 },
                }):perform({}, target)
        end)
        local parked, waitKind = coroutine.resume(co)
        assert(parked and waitKind == '_WAIT_TIME' and target.rotation == 1.500,
            'sequence should set actor rotation and park on _WAIT_TIME')
        local resumed = coroutine.resume(co)
        assert(resumed and outcome.kind == 'progress',
            'sequence should finish with an explicit progress outcome')
    end)

    it('routes direct event-finish handlers with the fixed cause', function()
        local player = makePlayer({ quests = { [702] = {} }, eventName = 'finish' })
        local quest = { questId = 702 }
        local calls = 0
        local causeSeen
        bahamut.questDispatch.registerSection(
            quest,
            {
                priority = bahamut.questPriority.DEFAULT,
                check = function() return true end,
                onFinish = function(_, _, _, _, cause)
                    calls = calls + 1
                    causeSeen = cause
                    return { text = 105 }
                end,
            },
            133,
            'FinishNpc',
            {})

        local finishResult = bahamut.questDispatch.tryRouteEventFinish(
            player, {}, 'FinishNpc')
        assert(finishResult.kind == 'handled' and player.lastMessage == 105 and
            causeSeen == 'eventFinish' and calls == 1,
            'event finish should execute its direct handler with eventFinish cause: ' ..
            tostring(finishResult.kind) .. ':' .. tostring(player.lastMessage))

        player.hasQuest = function() return false end
        local missing = bahamut.questDispatch.tryRouteEventFinish(player, {}, 'FinishNpc')
        assert(missing.kind == 'fallback' and calls == 1,
            'an ineligible finish route must not execute progression')

        player.hasQuest = function() return true end
        bahamut.questDispatch.registerSection(
            { questId = 709 },
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'EmptyFinishNpc',
            {})
        local noHandler = bahamut.questDispatch.tryRouteEventFinish(
            player, {}, 'EmptyFinishNpc')
        assert(noHandler.kind == 'noAction',
            'an eligible finish route without a handler should return NoAction')
    end)

    it('routes direct coroutine completion handlers with the fixed cause', function()
        local player = makePlayer({ quests = { [703] = {} } })
        local quest = { questId = 703 }
        local causeSeen
        bahamut.questDispatch.registerSection(
            quest,
            { priority = bahamut.questPriority.DEFAULT },
            133,
            'CoroutineNpc',
            {
                onFinish = function(_, _, _, _, cause)
                    causeSeen = cause
                    return NoAction:new()
                end,
            })
        local result = bahamut.questDispatch.tryRouteCoroutineComplete(
            player, {}, 'CoroutineNpc')
        assert(result.kind == 'noAction' and causeSeen == 'coroutineComplete',
            'coroutine completion should pass its fixed cause')
        player.hasQuest = function() return false end
        assert(bahamut.questDispatch.tryRouteCoroutineComplete(
                player, {}, 'CoroutineNpc').kind == 'fallback',
            'an ineligible coroutine completion must not execute progression')
    end)

    it('threads the client event result into keyed completion handlers', function()
        local seenResult
        local marker = false
        local function registerResultSection()
            bahamut.questDispatch.registerSection(
                { questId = 710 },
                {
                    priority = bahamut.questPriority.DEFAULT,
                    onFinish = function(_, _, _, _, _, eventResult)
                        seenResult = eventResult
                        if eventResult == 1 then
                            marker = true
                        end

                        return NoAction:new()
                    end,
                },
                133,
                'ResultNpc',
                {})
        end

        registerResultSection()
        local chose1 = makePlayer(
            { quests = { [710] = {} }, eventName = 'finish', eventResult = 1 })
        local finishResult = bahamut.questDispatch.tryRouteEventFinish(
            chose1, {}, 'ResultNpc')
        assert(finishResult.kind == 'noAction' and seenResult == 1 and marker,
            'event finish handler should receive the client result and branch: ' ..
            tostring(seenResult) .. ':' .. tostring(marker))

        marker = false
        local chose2 = makePlayer(
            { quests = { [710] = {} }, eventName = 'finish', eventResult = 2 })
        bahamut.questDispatch.tryRouteEventFinish(chose2, {}, 'ResultNpc')
        assert(seenResult == 2 and not marker,
            'a different client result must not trip the result == 1 branch')

        seenResult = 'unset'
        local noChoice = makePlayer({ quests = { [710] = {} }, eventName = 'finish' })
        bahamut.questDispatch.tryRouteEventFinish(noChoice, {}, 'ResultNpc')
        assert(seenResult == nil,
            'an event carrying no client result should thread nil')
    end)

    it('uses a namespaced Prog quest variable', function()
        local quest = Quest:new(704)
        local values = {}
        local player =
        {
            getCharVar = function(_, name) return values[name] or 0 end,
            setCharVar = function(_, name, value) values[name] = value end,
        }
        quest:setProg(player, 9)
        assert(quest:getProg(player) == 9, 'getProg/setProg should use the Prog namespace')
        assert(values['Quest[704]Prog'] == 9,
            'Prog should be stored below the quest variable prefix')
    end)
end)
