-----------------------------------
-- Spec: Gathering and Fishing Command Paths
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/animation.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/utils/event_actor.lua')
dofile('scripts/utils/gathering_command.lua')

describe('gathering and fishing command paths', function()
    local function makeEnv()
        local env = { _G = nil }
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'assert', 'unpack',
            }) do
            env[name] = _G[name]
        end

        env.math = {}
        for name, value in pairs(math) do
            env.math[name] = value
        end

        env.math.random = function(first)
            return first or 1
        end
        env.bahamut =
        {
            messageType = bahamut.messageType or { SYSTEM = 0, SYSTEM_ERROR = 1 },
            gameMessage = bahamut.gameMessage or {},
            actorState = bahamut.actorState,
            animation = bahamut.animation,
            eventActor = bahamut.eventActor,
            gatheringCommand = bahamut.gatheringCommand,
        }
        env.wait = function() end
        return env
    end

    local function loadScript(path, env)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    it('hands each supported gathering actor to its matching ready command', function()
        local env = makeEnv()
        local records = {}
        local actorClasses =
        {
            { 1200052, 0xA0F055F2, 22002, 20001 },
            { 1200053, 0xA0F055F6, 22006, 20005 },
            { 1200054, 0xA0F055F3, 22003, 20002 },
            { 1200055, 0xA0F055F7, 22007, 20006 },
        }
        env.getStaticActorById = function(actorId)
            records.readyActorId = actorId
            return { actorId = actorId }
        end

        local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)
        for _, row in ipairs(actorClasses) do
            local target =
            {
                getActorClassId = function() return row[1] end,
                getID = function() return 8000 + row[1] end,
            }
            local player =
            {
                getActorInInstance = function(_self, actorId)
                    assert(actorId == target:getID(), 'expected the selected actor id')
                    return target
                end,
                setPendingLandGatheringSource = function(_self, actorId, commandId)
                    records.pending = { actorId, commandId }
                    return true
                end,
                kickCommandEvent = function(_self, ready, eventName, ...)
                    records.kick = { ready, eventName, ... }
                end,
                endEvent = function()
                    records.ended = true
                end,
            }

            local owner = row[3] == 22002 and target:getID() or { actorId = target:getID() }
            -- Log/Harvest: xivl-captures:derived/payload_samples.json, c2s 0x012d samples 25 and 33.
            command.onEventStarted(player, nil, 'commandRequest', row[4], 0, nil, nil,
                owner, nil, nil, nil, nil)

            assert(records.readyActorId == row[2], 'expected the mapped ready actor')
            assert(records.pending[1] == target:getID() and records.pending[2] == row[3],
                'expected a one-use source handoff for the clean command id')
            assert(records.kick[2] == 'commandJudgeMode' and records.kick[11] == target,
                'expected a command event targeted at the validated source actor')
            assert(records.ended ~= true, 'a valid handoff must not end the source event')
            records.pending = nil
            records.kick = nil
        end
    end)

    it('resolves contextual references in the current instance', function()
        local env = makeEnv()
        local ended, lookedUp = false, false
        local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)
        local player =
        {
            getActorInInstance = function(_self, actorId)
                assert(actorId == 0x44B00039)
                lookedUp = true
                return nil
            end,
            endEvent = function() ended = true end,
            kickCommandEvent = function() error('an absent source must not be used') end,
        }

        command.onEventStarted(player, nil, 'commandRequest', 20006, 0, nil, nil,
            { actorId = 0x44B00039 }, nil, nil, nil, nil)

        assert(lookedUp and ended, 'a reference must still pass instance lookup')
    end)

    it('routes actual node clicks for all six classes and ignores proximity events', function()
        local env = makeEnv()
        local readyIds = { 0xA0F055F2, 0xA0F055F6, 0xA0F055F3, 0xA0F055F7, 0xA0F055F4, 0xA0F055F8 }
        env.getStaticActorById = function(id) return { actorId = id } end
        local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)
        env.require = function(name)
            assert(name == 'commands/client/PlaceDrivenCommand')
            return command
        end
        local node = loadScript('scripts/actor_templates/object/MiningPoint.lua', env)
        for index, readyId in ipairs(readyIds) do
            local pending, kicked, ended = 0, 0, 0
            local target =
            {
                getActorClassId = function() return 1200051 + index end,
                getID = function() return 8000 + index end,
            }
            local function store(_self, actorId, commandId)
                assert(actorId == target:getID() and commandId == readyId % 0x10000)
                pending = pending + 1
                return true
            end
            local player =
            {
                setPendingLandGatheringSource = store,
                setPendingFishingSource = store,
                isFishingEnabled = function() return true end,
                kickCommandEvent = function(_self, ready, eventName)
                    assert(ready.actorId == readyId and eventName == 'commandJudgeMode')
                    kicked = kicked + 1
                end,
                sendMessage = function() end,
                cancelActiveFishingSession = function() end,
                endEvent = function() ended = ended + 1 end,
            }
            node.onEventStarted(player, target, 'talkDefault')
            assert(pending == 1 and kicked == 1 and ended == 0)
            node.onEventStarted(player, target, 'pushCommandIn')
            node.onEventStarted(player, target, 'pushCommandOut')
            assert(pending == 1 and kicked == 1 and ended == 2)
            player.setPendingLandGatheringSource = function() return false end
            player.setPendingFishingSource = function() return false end
            node.onEventStarted(player, target, 'talkDefault')
            assert(kicked == 1 and ended == 3, 'stale or refused nodes do not kick a command')
        end
    end)

    it('routes a validated free cast through the rod ready command', function()
        local env = makeEnv()
        local records = { ended = false }
        env.getStaticActorById = function(actorId)
            records.readyActorId = actorId
            return { actorId = actorId }
        end
        local player =
        {
            getID = function() return 501 end,
            isFishingEnabled = function() return true end,
            setPendingFishingSource = function(_self, actorId, commandId)
                records.pending = { actorId, commandId }
                return true
            end,
            kickCommandEvent = function(_self, readyCommand, eventName, ...)
                records.kick = { readyCommand, eventName, ... }
            end,
            endEvent = function() records.ended = true end,
        }
        local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)

        command.onEventStarted(player, nil, 'commandRequest', 30003, 0, nil, nil,
            { actorId = 501 }, nil, nil, nil, nil)

        assert(records.readyActorId == 0xA0F055F4,
            'a free rod cast should select the rod ready actor')
        assert(records.pending[1] == 501 and records.pending[2] == 22004,
            'the free cast should be bound to this player and rod command')
        assert(records.kick[2] == 'commandJudgeMode' and records.kick[11] == player,
            'the ready event should retain the player as its cast source')
        assert(not records.ended, 'a valid cast handoff should remain open')
    end)

    it('hands a spearfishing point to its spear ready command', function()
        local env = makeEnv()
        local records = {}
        local target =
        {
            getActorClassId = function() return 1200057 end,
            getID = function() return 408 end,
        }
        env.getStaticActorById = function(actorId)
            records.readyActorId = actorId
            return { actorId = actorId }
        end
        local player =
        {
            getActorInInstance = function(_self, actorId)
                assert(actorId == 408)
                return target
            end,
            isFishingEnabled = function() return true end,
            setPendingFishingSource = function(_self, actorId, commandId)
                records.pending = { actorId, commandId }
                return true
            end,
            kickCommandEvent = function(_self, ready, eventName, ...)
                records.kick = { ready, eventName, ... }
            end,
            endEvent = function() records.ended = true end,
        }
        local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)

        command.onEventStarted(player, nil, 'commandRequest', 20007, 0, nil, nil, target)

        assert(records.readyActorId == 0xA0F055F8 and
            records.pending[1] == 408 and records.pending[2] == 22008,
            'a spear point should preserve its mapped actor and command')
        assert(records.kick[2] == 'commandJudgeMode' and records.kick[11] == target and
            not records.ended, 'the spear handoff should target the validated point')
    end)

    it('fails closed when the gathering session has no expected-step token', function()
        local env = makeEnv()
        env.getStaticActor = function() return {} end
        env.callClientFunction = function() return true end
        local records = { cancelled = 0, advanced = 0, ended = false }
        local player =
        {
            beginLandGatheringSession = function(_self, commandId, sourceActorId)
                assert(commandId == 22002 and sourceActorId == 400,
                    'expected Mine to check the minigame target against the pending source')
                return { sessionId = 91, terminal = false, grade = 1 }
            end,
            advanceLandGatheringSession = function()
                records.advanced = records.advanced + 1
            end,
            cancelLandGatheringSession = function(_self, sessionId, reason)
                assert(sessionId == 91 and reason == 'missing-step-token',
                    'expected cleanup of the invalid session')
                records.cancelled = records.cancelled + 1
                return { terminal = true }
            end,
            completeLandGatheringNode = function()
                error('an invalid session must not deplete its source')
            end,
            changeState = function() end,
            endEvent = function() records.ended = true end,
            playAnimation = function() end,
            sendGameMessage = function() end,
            sendMessage = function(_self, _kind, _sender, text) records.text = text end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 400 })

        assert(records.cancelled == 1 and records.advanced == 0 and records.ended and
            records.text == 'You cannot gather right now.',
            'missing native replay identity must not advance or reward the session')
    end)

    it('explains a missing judge or invalid begin result and passes a cleanup reason', function()
        for _, failure in ipairs({ 'missing-judge', 'nil-result', 'scalar-result', 'missing-session' }) do
            local env = makeEnv()
            local records = {}
            env.getStaticActor = function()
                if failure ~= 'missing-judge' then
                    return {}
                end
            end
            env.callClientFunction = function() end
            local player =
            {
                beginLandGatheringSession = function()
                    assert(failure ~= 'missing-judge', 'an absent judge must not begin')
                    if failure == 'scalar-result' then
                        return false
                    elseif failure == 'missing-session' then
                        return { terminal = false, stepToken = 1 }
                    end
                end,
                advanceLandGatheringSession = function() error('a refused begin must not swing') end,
                cancelActiveLandGatheringSession = function(_self, reason) records.reason = reason end,
                cancelLandGatheringSession = function() error('no valid session was returned') end,
                completeLandGatheringNode = function() error('a refused begin must not deplete') end,
                changeState = function() end,
                playAnimation = function() end,
                sendGameMessage = function() end,
                sendMessage = function(_self, _kind, _sender, text) records.text = text end,
                endEvent = function()
                    assert(records.text ~= nil, 'feedback must precede event closure')
                    records.ended = true
                end,
            }
            local command = loadScript('scripts/commands/client/DummyCommand.lua', env)
            command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode')
            assert(records.text == 'You cannot gather right now.' and records.ended)
            assert(records.reason == (failure == 'missing-judge' and
                'HarvestJudge is missing' or 'invalid-begin-result'))
        end
    end)

    it('resumes the HarvestJudge delegates from loadTextData through the first swing result', function()
        for _, row in ipairs({ { 22002, 22701, 22703 }, { 22003, 22704, 22705 } }) do
            local env = makeEnv()
            env.coroutine = coroutine
            loadScript('scripts/globals/events.lua', env)
            local commandActor = { actorId = 0xA0F00000 + row[1] }
            local judge = { actorId = 0xA0F4E204 }
            env.getStaticActor = function(name)
                assert(name == 'HarvestJudge')
                return judge
            end
            local calls = {}
            local player =
            {
                runEventFunction = function(_self, ...)
                    calls[#calls + 1] = { ... }
                end,
                beginLandGatheringSession = function(_self, commandId, sourceActorId)
                    assert(commandId == row[1] and sourceActorId == 501,
                        'expected operand nine rather than the operand-five constant')
                    return { sessionId = 81, stepToken = 1, grade = 1, nodeHp = 100 }
                end,
                advanceLandGatheringSession = function(_self, sessionId, actionId, aim, token)
                    assert(sessionId == 81 and actionId == row[3] and aim == 20 and token == 1)
                    return { sessionId = 81, stepToken = 2, terminal = true, messageId = 20 }
                end,
                cancelLandGatheringSession = function() return { terminal = true } end,
                completeLandGatheringNode = function() error('a miss must not deplete the node') end,
                changeState = function() end,
                endEvent = function() end,
                playAnimation = function() end,
                sendGameMessage = function() end,
            }
            local command = loadScript('scripts/commands/client/DummyCommand.lua', env)
            local thread = coroutine.create(function()
                command.onEventStarted(player, commandActor, 'commandJudgeMode',
                    0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 501 })
            end)
            local function resumeTo(name, ...)
                local ok, waitKind, waiter = coroutine.resume(thread, ...)
                assert(ok, waitKind)
                assert(waitKind == '_WAIT_EVENT' and waiter == player)
                local call = calls[#calls]
                assert(call[1] == 'delegateCommand' and call[2] == judge and call[3] == name,
                    'expected HarvestJudge.' .. name)
                return call
            end

            resumeTo('loadTextData')
            local opened = resumeTo('openInputWidget', nil)
            assert(opened[5] == row[1] and opened[6] == 1)
            resumeTo('orderInputWidget', true)
            resumeTo('textInputWidget', true)
            resumeTo('askInputWidget', nil)
            resumeTo('orderInputWidget', row[2], 20, true)
            resumeTo('askInputWidget', true)
            local result = resumeTo('textInputWidget', row[3], 50, true)
            assert(result[5] == row[1] and result[6] == judge and result[7] == 20,
                'the first swing must display HarvestJudge row 20')
        end
    end)

    it('shows each begin explanation before ending instead of unrelated result text', function()
        for _, reason in ipairs(
            {
                'sourceMismatch', 'invalidPoint', 'wrongClass', 'missingTool', 'missingOffhand',
                'invalidState', 'invalidPool', 'rankTooLow', 'persistenceFailed', 'invalidArguments',
                'sessionLimit', 'invalidSession', 'alreadyActive', 'pointReserved',
            }) do
            local env = makeEnv()
            env.getStaticActor = function() return { actorId = 0xA0F4E204 } end
            env.callClientFunction = function() end
            local messages = {}
            local player =
            {
                beginLandGatheringSession = function()
                    return { terminal = true, error = reason, messageId = 0, failureText = 'You cannot gather here: ' .. reason }
                end,
                advanceLandGatheringSession = function() error('refused begin must not swing') end,
                cancelLandGatheringSession = function() end,
                completeLandGatheringNode = function() end,
                changeState = function() end,
                playAnimation = function() end,
                sendGameMessage = function(_self, judge, textId)
                    assert(judge.actorId == 0xA0F4E204)
                    messages[#messages + 1] = textId
                end,
                sendMessage = function(_self, _kind, _sender, text)
                    messages[#messages + 1] = text
                end,
                endEvent = function() messages[#messages + 1] = 'ended' end,
            }
            local command = loadScript('scripts/commands/client/DummyCommand.lua', env)
            command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode')
            assert(messages[1] == 'You cannot gather here: ' .. reason and messages[2] == 'ended',
                'every begin refusal must explain itself before closing')
            messages = {}
            player.beginLandGatheringSession = function()
                return { terminal = true, messageId = 30, failureText = '' }
            end
            command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode')
            assert(messages[1] == 'You cannot gather right now.' and messages[2] == 'ended',
                'a refusal without an explanation must not display unrelated HarvestJudge text')
        end
    end)

    it('explains a rejected input widget before cleaning up the session', function()
        local env = makeEnv()
        env.getStaticActor = function() return {} end
        env.callClientFunction = function(_player, _delegate, _judge, name)
            if name == 'openInputWidget' then
                return false
            end
        end
        local records = {}
        local player =
        {
            beginLandGatheringSession = function()
                return { sessionId = 91, stepToken = 1, grade = 1 }
            end,
            advanceLandGatheringSession = function() error('a rejected widget must not swing') end,
            cancelLandGatheringSession = function(_self, sessionId, reason, token)
                assert(sessionId == 91 and reason == 'widget-open-failed' and token == 1)
                records.cancelled = true
            end,
            completeLandGatheringNode = function() error('a rejected widget must not deplete') end,
            changeState = function() end,
            playAnimation = function() end,
            sendGameMessage = function() end,
            sendMessage = function(_self, _kind, _sender, text) records.text = text end,
            endEvent = function() records.ended = true end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)
        command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode')
        assert(records.text == 'You cannot begin gathering right now. Please try again.' and
            records.cancelled and records.ended)
    end)

    for _, case in ipairs(
        {
            { name = 'keeps the logging aim after a miss on a standing node',           itemId = 0,    aims = 1 },
            { name = 'asks for the logging aim again after a yield on a standing node', itemId = 9001, aims = 2 },
        }) do
        it(case.name .. ' with the current step token', function()
            local env = makeEnv()
            local records = { tokens = {}, ended = false, depleted = 0, cancelled = 0 }
            env.getStaticActor = function() return {} end
            env.getWorldMaster = function() return {} end
            env.callClientFunction = function(_player, _delegate, _judge, name, ...)
                if name == 'openInputWidget' then
                    return true
                end

                if name == 'askInputWidget' then
                    local args = { ... }
                    if args[3] == 1 then
                        records.aims = (records.aims or 0) + 1
                        return 22704, 64, true
                    end

                    return 22705, 33, true
                end

                return true
            end
            local player =
            {
                beginLandGatheringSession = function(_self, commandId, sourceActorId)
                    assert(commandId == 22003 and sourceActorId == 0x44B00031,
                        'expected Log to check its own minigame target')
                    return
                    {
                        sessionId = 92,
                        stepToken = 7,
                        terminal = false,
                        grade = 2,
                        nodeHp = 100,
                    }
                end,
                advanceLandGatheringSession = function(_self, sessionId, actionId, gauge, token, strikeValue)
                    assert(sessionId == 92 and actionId == 22705 and gauge == 64,
                        'expected Log Strike with the selected aim')
                    assert(strikeValue == 33, 'expected the second gauge value with the strike')
                    records.tokens[#records.tokens + 1] = token
                    if #records.tokens == 1 then
                        return
                        {
                            sessionId = 92,
                            stepToken = 8,
                            terminal = false,
                            nodeHp = 55,
                            completedAttempt = true,
                            attemptsRemaining = 1,
                            itemId = case.itemId,
                            quantity = 1,
                        }
                    end

                    return
                    {
                        sessionId = 92,
                        terminal = true,
                        depleted = true,
                        messageId = 25,
                        itemId = 9001,
                        quantity = 1,
                    }
                end,
                cancelLandGatheringSession = function(_self, sessionId)
                    assert(sessionId == 92, 'expected the active gathering session')
                    records.cancelled = records.cancelled + 1
                    return { terminal = true }
                end,
                completeLandGatheringNode = function(_self, sessionId)
                    assert(sessionId == 92, 'expected depleted node session')
                    records.depleted = records.depleted + 1
                end,
                changeState = function() end,
                endEvent = function() records.ended = true end,
                playAnimation = function() end,
                sendGameMessage = function() end,
                sendGatheredItemLines = function(_self, textId)
                    assert(textId == 40302, 'a Logging yield should use the logging row')
                    records.lines = (records.lines or 0) + 1
                end,
            }
            local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

            command.onEventStarted(player, { actorId = 0xA0F055F3 }, 'commandJudgeMode',
                0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 0x44B00031 })

            assert(#records.tokens == 2 and records.tokens[1] == 7 and records.tokens[2] == 8,
                'every accepted strike should consume the latest token exactly once')
            assert(records.lines == (case.itemId ~= 0 and 2 or 1),
                'each Logging yield should send its obtain lines')
            assert(records.aims == case.aims,
                'only a logging strike that yields an item should ask for the aim again')
            assert(records.depleted == 1 and records.cancelled == 1 and records.ended,
                'only the depleted result should remove the node before session cleanup')
        end)
    end

    it('cancels a gathering input once without depleting the source', function()
        local env = makeEnv()
        local records = { cancelled = 0, depleted = 0, ended = false, closed = 0 }
        env.getStaticActor = function() return {} end
        env.callClientFunction = function(_player, _delegate, _judge, name)
            if name == 'openInputWidget' then
                return true
            end

            if name == 'askInputWidget' then
                return 22702, 0, true
            end

            if name == 'closeInputWidget' then
                records.closed = records.closed + 1
            end

            return true
        end
        local player =
        {
            beginLandGatheringSession = function(_self, commandId, sourceActorId)
                assert(commandId == 22002 and sourceActorId == 400,
                    'expected Mine to check its own minigame target')
                return { sessionId = 94, stepToken = 19, terminal = false, grade = 1 }
            end,
            advanceLandGatheringSession = function()
                error('cancelled input must not advance')
            end,
            cancelLandGatheringSession = function(_self, sessionId, reason, stepToken)
                assert(sessionId == 94 and reason == 'cancelled' and stepToken == 19,
                    'expected one tokened cancellation of the active session')
                records.cancelled = records.cancelled + 1
                return { terminal = true }
            end,
            completeLandGatheringNode = function()
                records.depleted = records.depleted + 1
            end,
            changeState = function() end,
            endEvent = function() records.ended = true end,
            playAnimation = function() end,
            sendGameMessage = function() end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, 400)

        assert(records.cancelled == 1 and records.depleted == 0 and
            records.closed == 1 and records.ended,
            'cancel should close the widget once and leave the source available')
    end)

    for _, case in ipairs(
        {
            { name = 'Harvest', command = 0xA0F055F7, remaining = 5 },
            { name = 'Quarry',  command = 0xA0F055F6, remaining = 5 },
            { name = 'spent',   command = 0xA0F055F7, remaining = 0 },
        }) do
        it('sends the obtain lines and remaining count for ' .. case.name, function()
            local env = makeEnv()
            local order, lines = {}, {}
            env.wait = function(seconds) return coroutine.yield(seconds) end
            env.getStaticActor = function() return {} end
            env.getWorldMaster = function() return {} end
            env.callClientFunction = function() return true end
            local player =
            {
                beginLandGatheringSession = function()
                    return { sessionId = 96, stepToken = 3, terminal = false, grade = 1 }
                end,
                advanceLandGatheringSession = function()
                    order[#order + 1] = 'strike'
                    return
                    {
                        sessionId = 96,
                        terminal = true,
                        depleted = case.remaining == 0,
                        completedAttempt = true,
                        attemptsRemaining = case.remaining,
                        itemId = 9002,
                        quantity = 2,
                        quality = 3,
                    }
                end,
                cancelLandGatheringSession = function() return { terminal = true } end,
                completeLandGatheringNode = function()
                    assert(case.remaining == 0, 'only a spent point should complete')
                    order[#order + 1] = 'deplete'
                end,
                changeState = function()
                    error('secondary gathering must not draw or stow the primary tool')
                end,
                endEvent = function() order[#order + 1] = 'end' end,
                playAnimation = function() end,
                sendGameMessage = function(_self, _source, textId, kind, value)
                    local entry = tostring(textId)
                    if textId == 40345 then
                        entry = entry .. ':' .. kind .. ':' .. value
                    end

                    order[#order + 1] = entry
                end,
                sendGatheredItemLines = function(_self, ...) lines[#lines + 1] = { ... } end,
            }
            local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

            local thread = coroutine.create(command.onEventStarted)
            local ok, seconds = coroutine.resume(thread, player, { actorId = case.command }, 'commandJudgeMode',
                0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 0x44B00039 })
            assert(ok and seconds == 22 / 3, 'hold the event until the authored offhand stow')
            assert(table.concat(order, ',') == '27,strike', 'keep the spent target through the hit')
            assert(coroutine.resume(thread))
            assert(coroutine.status(thread) == 'dead')

            local expected = case.remaining > 0 and '27,strike,40345:32:5,end' or '27,strike,deplete,end'
            assert(table.concat(order, ',') == expected, 'unexpected chat lines: ' .. table.concat(order, ','))
            assert(#lines == 1 and lines[1][1] == 40303 and lines[1][2] == 9002 and
                lines[1][3] == 2 and lines[1][4] == 3,
                'a secondary yield should send the harvesting lines once')
        end)
    end

    it('borrows the logging lines for a Mine yield', function()
        local env = makeEnv()
        local lines, strikes = {}, 0
        env.getStaticActor = function() return {} end
        env.callClientFunction = function(_player, _delegate, _judge, name, ...)
            if name == 'askInputWidget' then
                return select(3, ...) == 1 and 22701 or 22703, 50, true
            end

            return true
        end
        local player =
        {
            beginLandGatheringSession = function()
                return { sessionId = 97, stepToken = 3, terminal = false, grade = 1 }
            end,
            advanceLandGatheringSession = function()
                strikes = strikes + 1
                return { sessionId = 97, terminal = true, itemId = 9001, quantity = 1, quality = 2 }
            end,
            cancelLandGatheringSession = function() return { terminal = true } end,
            completeLandGatheringNode = function() end,
            changeState = function() end,
            endEvent = function() end,
            playAnimation = function() end,
            sendGameMessage = function() end,
            sendGatheredItemLines = function(_self, ...) lines[#lines + 1] = { ... } end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F2 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, 400)

        assert(strikes == 1 and #lines == 1 and lines[1][1] == 40302 and lines[1][4] == 2,
            'Mine should send the logging lines once')
    end)

    it('delegates a single Harvest strike to the validated native action', function()
        local env = makeEnv()
        local strikes = 0
        env.getStaticActor = function() return {} end
        env.callClientFunction = function() return true end
        local player =
        {
            beginLandGatheringSession = function(_self, commandId, sourceActorId)
                assert(commandId == 22007 and sourceActorId == 0x44B00039,
                    'expected Harvest to check its own minigame target')
                return { sessionId = 95, stepToken = 3, terminal = false, grade = 1 }
            end,
            advanceLandGatheringSession = function(_self, sessionId, commandId, value, token)
                assert(sessionId == 95 and commandId == 22007 and value == 50 and token == 3)
                strikes = strikes + 1
                return { sessionId = 95, terminal = true, itemId = 9002, quantity = 1 }
            end,
            sendGatheredItemLines = function() end,
            cancelLandGatheringSession = function() return { terminal = true } end,
            completeLandGatheringNode = function() end,
            changeState = function() end,
            endEvent = function() end,
            playAnimation = function() error('generic motion duplicates the native strike') end,
            sendGameMessage = function() end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F7 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 0x44B00039 })

        assert(strikes == 1, 'Harvest must resolve exactly one strike')
    end)

    it('closes a refused secondary strike without waiting for an unplayed motion', function()
        local env = makeEnv()
        env.wait = function() error('a refused strike has no motion to wait for') end
        env.getStaticActor = function() return {} end
        env.callClientFunction = function() return true end
        local ended, refused = 0, 0
        local player =
        {
            beginLandGatheringSession = function() return { sessionId = 97, stepToken = 4 } end,
            advanceLandGatheringSession = function()
                return { terminal = true, completedAttempt = true, error = 'persistenceFailed' }
            end,
            cancelLandGatheringSession = function() end,
            endEvent = function() ended = ended + 1 end,
            sendGameMessage = function() end,
            sendMessage = function(_self, _kind, _source, reason)
                assert(reason == 'persistenceFailed')
                refused = refused + 1
            end,
        }
        local command = loadScript('scripts/commands/client/DummyCommand.lua', env)
        command.onEventStarted(player, { actorId = 0xA0F055F6 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 0x44B00039 })
        assert(ended == 1 and refused == 1)
    end)

    it('carries expected-step tokens through depth and jig input', function()
        local env = makeEnv()
        local records = { steps = {}, completedNode = 0, cancelled = 0, ended = false }
        env.getStaticActor = function() return {} end
        env.callClientFunction = function(_player, _delegate, _judge, name, ...)
            if name == 'openInputWidget' then
                return true
            end

            if name == 'askInputWidget' then
                local args = { ... }
                if args[3] == 1 then
                    return 22711, 40, true
                end

                return 22708, 71, true
            end

            return true
        end
        local player =
        {
            isFishingEnabled = function() return true end,
            beginFishingSession = function(_self, commandId, sourceActorId)
                assert(commandId == 22004 and sourceActorId == 400,
                    'expected the rod command and validated source id')
                return
                {
                    sessionId = 93,
                    stepToken = 11,
                    terminal = false,
                    grade = 2,
                    hp = 100,
                }
            end,
            advanceFishingSession = function(_self, sessionId, actionId, value, token)
                assert(sessionId == 93, 'expected the active fishing session')
                records.steps[#records.steps + 1] = { actionId, value, token }
                if #records.steps == 1 then
                    return
                    {
                        sessionId = 93,
                        stepToken = 12,
                        terminal = false,
                        hp = 70,
                        canWait = true,
                        canJig = true,
                    }
                end

                return
                {
                    sessionId = 93,
                    terminal = true,
                    messageId = 25,
                    itemId = 9002,
                    quantity = 1,
                }
            end,
            cancelFishingSession = function(_self, sessionId)
                assert(sessionId == 93, 'expected the active fishing session')
                records.cancelled = records.cancelled + 1
            end,
            completeFishingGatheringNode = function()
                records.completedNode = records.completedNode + 1
            end,
            getID = function() return 501 end,
            changeState = function() end,
            endEvent = function() records.ended = true end,
            playAnimation = function() end,
            sendGameMessage = function() end,
        }
        local command = loadScript('scripts/commands/client/FishingCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F4 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 400 }, nil, nil, nil, nil)

        assert(#records.steps == 2 and records.steps[1][1] == 22711 and
            records.steps[1][2] == 40 and records.steps[1][3] == 11,
            'depth choice should consume the initial token')
        assert(records.steps[2][1] == 22708 and records.steps[2][2] == 71 and
            records.steps[2][3] == 12,
            'jig choice should consume the next token')
        assert(records.completedNode == 0 and records.cancelled == 1 and records.ended,
            'a rod catch should finish once without depleting a node')
    end)

    it('echoes the real fishing kick through depth wait and catch widgets', function()
        local env = makeEnv()
        local caught, steps, ended = false, 0, false
        local target =
        {
            getID = function() return 400 end,
            getActorClassId = function() return 1200056 end,
        }
        env.getStaticActor = function() return {} end
        env.getStaticActorById = function(id) return { actorId = id } end
        local askedHp = {}
        env.callClientFunction = function(_player, _delegate, _judge, name, ...)
            local args = { ... }
            if name == 'askInputWidget' then
                if args[3] == 2 then
                    askedHp[#askedHp + 1] = args[7]
                end

                return steps < 2 and 22711 or 22708, 50, true
            end

            if name == 'textInputWidget' and args[4] == 25 then
                caught = args[5] == 9002
            end

            return true
        end
        local fishing = loadScript('scripts/commands/client/FishingCommand.lua', env)
        local player =
        {
            getID = function() return 501 end,
            isFishingEnabled = function() return true end,
            setPendingFishingSource = function(_self, source, commandId)
                assert(source == 400 and commandId == 22004)
                return true
            end,
            kickCommandEvent = function(self, ready, name, ...)
                fishing.onEventStarted(self, ready, name, ...)
            end,
            beginFishingSession = function(_self, commandId, source)
                assert(commandId == 22004 and source == 400,
                    'the echoed ninth operand must reach native begin')
                return { sessionId = 93, stepToken = 0, terminal = false }
            end,
            advanceFishingSession = function(_self, sessionId, action, value, token)
                assert(sessionId == 93 and token == steps and value == 50)
                steps = steps + 1
                assert(action == (steps < 3 and 22711 or 22708))
                return
                {
                    sessionId = 93,
                    stepToken = steps,
                    terminal = steps == 3,
                    canWait = steps == 1,
                    canJig = steps == 2,
                    hp = steps == 1 and 80 or nil,
                    messageId = steps == 3 and 25 or 0,
                    itemId = steps == 3 and 9002 or 0,
                    quantity = 1,
                }
            end,
            cancelFishingSession = function() end,
            completeFishingGatheringNode = function() end,
            changeState = function() end,
            endEvent = function() ended = true end,
            playAnimation = function() end,
            sendGameMessage = function() end,
        }
        local place = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)
        assert(place.startAtPoint(player, target))
        assert(steps == 3 and caught and ended,
            'the real point handoff must display a catch after depth, wait, and jig')
        assert(#askedHp == 2 and askedHp[1] == 80 and askedHp[2] == 100,
            'the action ask must pass the current HP, or 100 before any')
    end)

    it('explains native and script fishing refusals', function()
        for _, failure in ipairs(
            {
                'native-begin', 'native-advance', 'disabled', 'source', 'judge',
                'begin-result', 'step-token', 'open-widget', 'depth-widget',
                'depth-input', 'action-widget', 'action-input', 'advance-result',
            }) do
            local env = makeEnv()
            local messages, logged, ended, steps = {}, {}, false, 0
            env.getStaticActor = function()
                if failure ~= 'judge' then return {} end
            end
            env.callClientFunction = function(_player, _delegate, _judge, name, ...)
                if name == 'openInputWidget' then return failure ~= 'open-widget' end

                if name == 'askInputWidget' then
                    local depth = ({ ... })[3] == 1
                    if failure == (depth and 'depth-widget' or 'action-widget') then
                        return 0, 0, false
                    end

                    if failure == (depth and 'depth-input' or 'action-input') then
                        return 1, 50, true
                    end

                    return 22711, 50, true
                end

                return true
            end
            local player =
            {
                isFishingEnabled = function() return failure ~= 'disabled' end,
                beginFishingSession = function()
                    if failure == 'begin-result' then return nil end

                    if failure == 'native-begin' then
                        return { terminal = true, messageId = 0, failureText = 'No fishing bait or lure is equipped.' }
                    end

                    return { sessionId = 93, stepToken = failure ~= 'step-token' and 0 or nil, terminal = false }
                end,
                advanceFishingSession = function()
                    steps = steps + 1
                    if failure == 'advance-result' then return nil end

                    if failure == 'native-advance' then
                        return { terminal = true, messageId = 0, failureText = 'The equipped bait changed or ran out.' }
                    end

                    assert(steps <= 1, 'a refused action must end the loop')
                    return { sessionId = 93, stepToken = 1, terminal = false, canWait = true }
                end,
                cancelActiveFishingSession = function(_self, reason) logged[#logged + 1] = reason end,
                cancelFishingSession = function() end,
                completeFishingGatheringNode = function() end,
                changeState = function() end,
                endEvent = function() ended = true end,
                playAnimation = function() end,
                sendGameMessage = function() end,
                sendMessage = function(_self, _kind, _sender, text) messages[#messages + 1] = text end,
            }
            local command = loadScript('scripts/commands/client/FishingCommand.lua', env)
            command.onEventStarted(player, { actorId = 0xA0F055F4 }, 'commandJudgeMode',
                0, 0, 0, 0, 0x4E26, 0, nil, 15, failure ~= 'source' and 400 or nil)
            assert(ended and #messages > 0 and #messages[1] > 0,
                'refusal must send player text: ' .. failure)
            assert(failure == 'native-begin' or failure == 'native-advance' or #logged > 0,
                'script refusals must reach native cancellation logging: ' .. failure)
        end
    end)

    it('explains fishing handoff refusals before the minigame opens', function()
        for _, failure in ipairs({ 'disabled', 'owner', 'ready', 'pending', 'source' }) do
            local env = makeEnv()
            local messages, logged, ended = 0, 0, false
            env.getStaticActorById = function(id)
                if failure ~= 'ready' then return { actorId = id } end
            end
            local player =
            {
                getID = function() return 501 end,
                getActorInInstance = function() return nil end,
                isFishingEnabled = function() return failure ~= 'disabled' end,
                setPendingFishingSource = function() return failure ~= 'pending' end,
                kickCommandEvent = function() error('a refused handoff must not kick') end,
                sendMessage = function(_self, _kind, _sender, text)
                    assert(type(text) == 'string' and #text > 0)
                    messages = messages + 1
                end,
                cancelActiveFishingSession = function() logged = logged + 1 end,
                endEvent = function() ended = true end,
            }
            local command = loadScript('scripts/commands/client/PlaceDrivenCommand.lua', env)
            command.onEventStarted(player, nil, 'commandRequest',
                failure == 'source' and 20003 or 30003, 0, nil, nil,
                failure == 'owner' and 400 or 501)
            assert(ended and messages == 1 and logged == 1,
                'a handoff refusal must explain and log its cause: ' .. failure)
        end
    end)

    it('cancels fishing input once with the current step token', function()
        local env = makeEnv()
        local records = { cancelled = 0, completed = 0, ended = false, closed = 0 }
        env.getStaticActor = function() return {} end
        env.callClientFunction = function(_player, _delegate, _judge, name)
            if name == 'openInputWidget' then
                return true
            end

            if name == 'askInputWidget' then
                return 22709, 0, true
            end

            if name == 'closeInputWidget' then
                records.closed = records.closed + 1
            end

            return true
        end
        local player =
        {
            isFishingEnabled = function() return true end,
            beginFishingSession = function()
                return { sessionId = 95, stepToken = 23, terminal = false, grade = 1 }
            end,
            advanceFishingSession = function()
                error('cancelled input must not advance')
            end,
            cancelFishingSession = function(_self, sessionId, reason, stepToken)
                assert(sessionId == 95 and reason == 'cancelled' and stepToken == 23,
                    'expected one tokened cancellation of the active session')
                records.cancelled = records.cancelled + 1
            end,
            completeFishingGatheringNode = function()
                records.completed = records.completed + 1
            end,
            changeState = function() end,
            endEvent = function() records.ended = true end,
            playAnimation = function() end,
            sendGameMessage = function() end,
        }
        local command = loadScript('scripts/commands/client/FishingCommand.lua', env)

        command.onEventStarted(player, { actorId = 0xA0F055F4 }, 'commandJudgeMode',
            0, 0, 0, 0, 0x4E26, 0, nil, 15, { actorId = 400 }, nil, nil, nil, nil)

        assert(records.cancelled == 1 and records.completed == 0 and
            records.closed == 1 and records.ended,
            'cancel should release once without depletion: cancelled=' ..
            tostring(records.cancelled) .. ' completed=' .. tostring(records.completed) ..
            ' closed=' .. tostring(records.closed) .. ' ended=' .. tostring(records.ended))
    end)
end)
