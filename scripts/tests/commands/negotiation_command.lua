-----------------------------------
-- Spec: Negotiation command
-----------------------------------

dofile('scripts/tests/helpers/log_sandbox.lua')

describe('NegotiationCommand', function()
    dofile('scripts/utils/event_actor.lua')

    local COMMAND_PATH = 'scripts/commands/client/NegotiationCommand.lua'
    local SHAMAN_ID = 'spec_negotiation_shaman'
    local BYSTANDER_ID = 'spec_negotiation_bystander'
    local TARGET_ACTOR_ID = 0x4AB40001
    local OTHER_ACTOR_ID = 0x4AB40002
    local NEGOTIATION_ROW = 5101
    local SEED = 424242
    -- One topic fills the whole board with one key, so every player pick
    -- claims its row and column: six tiles worth at least 81, past the objective.
    local SINGLE_TOPIC
    local DISTINCT_KEYS
    local SINGLE_TOPIC_ICON = 206
    -- One name per outcome: the duty waiter parks on one alternate, and the settle flag names the tribe.
    local SIGNAL_PREFIX = 'parley:'
    -- data/staticactor_class_paths.json: /Judge/Negotiation/NegotiationJudge is static actor 320005.
    local JUDGE_ACTOR_ID = 320005

    local ROW_CLAIM_SLOTS = { 1, 2, 3, 4, 5, 9 }
    local ROW_CLAIM_MOVES = { { 5, 6 }, { 6, 7 }, { 7, 8 }, { 9, 10 }, { 10, 11 }, { 11, 12 } }
    local ROW_CLAIM_REFILLS = { 1, 2, 3, 4, 8, 12 }

    local MSG_BEGIN
    local MSG_END
    local MSG_RAISE
    local MSG_RAISE_TIMES
    local MSG_OPPONENT_RAISES
    local MSG_OPPONENT_RAISES_TIMES
    local MSG_GAIN
    local MSG_LOSE
    local MSG_UNABLE
    local MSG_YOUR_TURN
    local MSG_OPPONENT_TURN

    local gm
    local parley

    setup(function()
        dofile('scripts/enum/message_type.lua')
        dofile('scripts/utils/utils.lua')
        dofile('scripts/enum/parley.lua')
        dofile('scripts/globals/parley.lua')
        gm = bahamut.gameMessage
        parley = bahamut.parley
        MSG_BEGIN = parley.message.BEGIN
        MSG_END = parley.message.END
        MSG_RAISE = parley.message.RAISE_TOPIC
        MSG_RAISE_TIMES = parley.message.RAISE_TOPIC_TIMES
        MSG_OPPONENT_RAISES = parley.message.OPPONENT_RAISES_TOPIC
        MSG_OPPONENT_RAISES_TIMES = parley.message.OPPONENT_RAISES_TOPIC_TIMES
        MSG_GAIN = parley.message.GAIN_POINTS
        MSG_LOSE = parley.message.LOSE_POINTS
        MSG_UNABLE = parley.message.UNABLE_TO_PARLEY
        MSG_YOUR_TURN = parley.message.YOUR_TURN
        MSG_OPPONENT_TURN = parley.message.OPPONENT_TURN
        SINGLE_TOPIC = parley.topic.PUGILISTS
        DISTINCT_KEYS =
        {
            parley.topic.GLADIATORS,
            parley.topic.ARCHERS,
            parley.topic.LANCERS,
            parley.topic.THAUMATURGES,
            parley.topic.CONJURERS,
            parley.topic.AMALJAA_HORRORS,
            parley.topic.IXALI_ATROCITIES,
            parley.topic.FIRE_CRYSTAL,
            parley.topic.WIND_CRYSTAL,
            parley.topic.CURSED_GLADIUS,
            parley.topic.SECRET_COTTON_FIELD,
            parley.topic.HATCHET_FORGOTTEN_IN_FOREST,
        }
    end)

    after_each(function()
        bahamut.parley.handlers[SHAMAN_ID] = nil
    end)

    local function tileValueAllowed(value)
        for _, allowed in ipairs(parley.TILE_VALUES) do
            if allowed == value then
                return true
            end
        end

        return false
    end

    -- The registered opponent. Its tutorial answers mirror the quest's
    -- flag-backed ones: true the first time only.
    local function newHandler(w, opts)
        opts = opts or {}
        local tutorialShown = false
        local winTutorialShown = false
        local function record(name, value)
            w.log[#w.log + 1] = { kind = 'handler', name = name, value = value }
        end
        return
        {
            tribe = 'spec',
            negotiationRow = NEGOTIATION_ROW,
            displayNameId = 4000508,
            topics = opts.topics or { SINGLE_TOPIC },
            topicsFor = opts.topicsFor,
            canParley = function(_player)
                record('canParley')
                if opts.canParleyRaises then
                    error('spec: canParley raised')
                end

                return opts.canParley ~= false
            end,
            shouldShowTutorial = function(_player)
                record('shouldShowTutorial')
                local show = not tutorialShown
                tutorialShown = true
                return show
            end,
            shouldShowWinTutorial = function(_player)
                record('shouldShowWinTutorial')
                local show = not winTutorialShown
                winTutorialShown = true
                return show
            end,
            onGameStarted = function(_player)
                record('onGameStarted')
                if opts.startRaises then
                    error('spec: onGameStarted raised')
                end
            end,
            onGameEnded = function(_player, outcome)
                record('onGameEnded', outcome)
            end,
        }
    end

    -- The player descriptor exposes its target as an entity handle, a userdata
    -- that reads actorId through its metatable.
    local function entityHandle(actorId)
        local handle = newproxy(true)
        getmetatable(handle).__index = { actorId = actorId }
        return handle
    end

    -- A world: the player, the target, the judge and a log of every call the
    -- command makes, in order. Input answers come from opts.input(turn, hold,
    -- resume, w), which defaults to picking slot 1.
    local function newWorld(opts)
        opts = opts or {}
        local w = { log = {}, inputs = {}, mirror = {}, opts = opts }
        local worldMaster = { actorId = 0x5FF80001 }
        local judge = { actorName = 'NegotiationJudge', actorId = JUDGE_ACTOR_ID }
        -- Like the engine handles, positions come from getPos (an array indexed
        -- from 0), and the player handle has no position fields.
        local target =
        {
            actorId = TARGET_ACTOR_ID,
            actorName = opts.actorName or SHAMAN_ID,
            getPos = function(_self)
                return { [0] = opts.targetX or 10.0, [1] = 0.0, [2] = opts.targetZ or 0.0, [3] = 0.0 }
            end,
        }
        local player =
        {
            actorId = 0x0100,
            getPos = function(_self)
                return { [0] = 0.0, [1] = 0.0, [2] = 0.0, [3] = 0.0 }
            end,
            target = opts.playerTarget ~= nil and entityHandle(opts.playerTarget) or nil,
        }
        w.worldMaster, w.judge, w.target, w.player = worldMaster, judge, target, player

        player.getActorInInstance = function(_self, actorId)
            w.log[#w.log + 1] = { kind = 'resolve', actorId = actorId }
            if actorId == TARGET_ACTOR_ID then
                return target
            end

            return nil
        end
        -- The with-actor overload leads with two actor handles, the plain one with the text owner.
        player.sendGameMessage = function(_self, a, b, ...)
            local entry
            if type(a) == 'table' and type(b) == 'table' then
                local id, channel = ...
                entry =
                {
                    kind = 'msg',
                    withActor = true,
                    source = a,
                    owner = b,
                    id = id,
                    channel = channel,
                    params = { n = select('#', ...) - 2, select(3, ...) },
                }
            else
                entry =
                {
                    kind = 'msg',
                    withActor = false,
                    owner = a,
                    id = b,
                    channel = (...),
                    params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                }
            end

            w.log[#w.log + 1] = entry
        end
        player.endEvent = function()
            w.log[#w.log + 1] = { kind = 'endEvent' }
        end
        player.getQuest = function()
            w.log[#w.log + 1] = { kind = 'getQuest' }
            return nil
        end

        -- Updates keep a mirror of the board the client would draw, so a case
        -- can read the tiles a pick took and the points they were worth.
        local function mirrorUpdate(args)
            local code = args[1]
            if type(code) == 'number' and code >= 1 and code <= 12 then
                w.mirror[code] = { key = args[2], icon = args[3], value = args[4] }
            elseif code == parley.update.MOVE then
                w.mirror[args[2]] = w.mirror[args[3]]
            end
        end

        local env = {}
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'print', 'assert', 'pcall',
                'setmetatable', 'getmetatable', 'unpack', 'error',
            }) do
            env[name] = _G[name]
        end

        local fixedMath = {}
        for key, value in pairs(math) do
            fixedMath[key] = value
        end

        fixedMath.random = function()
            return SEED
        end
        env.math = fixedMath
        -- The board override swaps the dealt tiles for a hand-built board; the
        -- rules and the refills stay the real module's.
        local parleyView = setmetatable(
            {
                newGame = function(options)
                    w.newGameOptions = options
                    local game = parley.newGame(options)
                    if opts.board ~= nil then
                        game.board = opts.board()
                    end

                    return game
                end,
            }, { __index = parley })
        env.bahamut =
        {
            log = bahamut.test.log.new(),
            messageType = bahamut.messageType,
            eventActor = bahamut.eventActor,
            gameMessage = bahamut.gameMessage,
            parley = parleyView,
            utils = { horizontalDistance = bahamut.utils.horizontalDistance },
        }
        -- Only the judge's own class name resolves, as the engine's last-segment match does.
        env.getStaticActor = function(name)
            w.staticActorName = name
            if name == 'NegotiationJudge' then
                return judge
            end

            return nil
        end
        env.getWorldMaster = function()
            return worldMaster
        end
        local function clientAnswer(method, args)
            if method == 'updateNegotiationWidget' then
                mirrorUpdate(args)
                return nil
            elseif method == 'openListWidget' then
                return opts.listAnswer or 1
            elseif method == 'openAskWidget' then
                return opts.askAnswer or 1
            elseif method == 'inputNegotiationWidget' then
                w.inputs[#w.inputs + 1] = { turn = args[1], hold = args[2], resume = args[3] }
                local input = opts.input or function()
                    return 1
                end
                return input(args[1], args[2], args[3], w)
            end

            return nil
        end
        -- As in utils.lua, every call parks the command on the client's answer in the
        -- foreground slot; w.start marks the park on the entry and resumes with the answer.
        env.callClientFunction = function(_player, verb, judgeArg, method, anchor, ...)
            local args = { n = select('#', ...), ... }
            local entry =
            {
                kind = 'judge', verb = verb, judge = judgeArg, method = method, anchor = anchor, args = args,
            }
            w.log[#w.log + 1] = entry
            return coroutine.yield('_WAIT_EVENT', entry, clientAnswer(method, args))
        end
        env.sendSignal = function(name)
            w.log[#w.log + 1] = { kind = 'signal', name = name }
        end
        env.attentionMessage = function(_player, id, ...)
            w.log[#w.log + 1] = { kind = 'attention', id = id, params = { n = select('#', ...), ... } }
        end
        -- The command parks on no signal and no timer: the duty waiter owns the background slot.
        for _, name in ipairs({ 'wait', 'waitForSignal', 'waitForSignalOr' }) do
            env[name] = function()
                w.log[#w.log + 1] = { kind = 'park', name = name }
            end
        end

        env._G = env

        local chunk, err = loadfile(COMMAND_PATH)
        assert(chunk, 'failed to load ' .. COMMAND_PATH .. ': ' .. tostring(err))
        setfenv(chunk, env)
        w.command = chunk()
        assert(type(w.command) == 'table' and type(w.command.onEventStarted) == 'function',
            'the command returns a table with onEventStarted')

        w.handler = newHandler(w, opts.handler)
        if opts.register ~= false then
            parley.register(SHAMAN_ID, w.handler)
        end

        -- The engine runs the hook as a coroutine; only a client round trip may park it.
        w.start = function(...)
            local co = coroutine.create(w.command.onEventStarted)
            local ok, kind, entry, answer = coroutine.resume(co, ...)
            while true do
                assert(ok, 'the command raised: ' .. tostring(kind))
                if coroutine.status(co) == 'dead' then
                    return
                end

                assert(kind == '_WAIT_EVENT', 'the command parks only on a client round trip, got ' .. tostring(kind))
                entry.park = 'event'
                ok, kind, entry, answer = coroutine.resume(co, answer)
            end
        end
        -- The decoded EventStart tail: four parameters, then the target.
        w.run = function(targetActorId)
            if targetActorId == nil and opts.useParamTarget ~= false then
                targetActorId = TARGET_ACTOR_ID
            end

            w.start(player, { actorId = 29497 }, 'commandContent', nil, nil, nil, nil, targetActorId)
        end
        return w
    end

    -- Log queries.
    local function isMsg(id)
        return function(entry) return entry.kind == 'msg' and entry.id == id end
    end
    local function isJudge(method)
        return function(entry) return entry.kind == 'judge' and entry.method == method end
    end
    local function isUpdate(code)
        return function(entry)
            return entry.kind == 'judge' and entry.method == 'updateNegotiationWidget' and entry.args[1] == code
        end
    end
    local function isTileUpdate(entry)
        return entry.kind == 'judge' and entry.method == 'updateNegotiationWidget'
            and type(entry.args[1]) == 'number' and entry.args[1] >= 1 and entry.args[1] <= 12
    end
    local function isAttention(id)
        return function(entry) return entry.kind == 'attention' and entry.id == id end
    end
    local function isSignal(name)
        return function(entry) return entry.kind == 'signal' and entry.name == name end
    end
    local function isHandler(name, value)
        return function(entry)
            return entry.kind == 'handler' and entry.name == name and (value == nil or entry.value == value)
        end
    end
    local function isInput(entry)
        return entry.kind == 'judge' and entry.method == 'inputNegotiationWidget'
    end

    local function indexOf(w, pred, from)
        for index = (from or 0) + 1, #w.log do
            if pred(w.log[index]) then
                return index
            end
        end

        return nil
    end

    local function indexesOf(w, pred, from, to)
        local found = {}
        for index = (from or 0) + 1, to or #w.log do
            if pred(w.log[index]) then
                found[#found + 1] = index
            end
        end

        return found
    end

    local function count(w, pred, from, to)
        return #indexesOf(w, pred, from, to)
    end

    local function describeLog(w)
        local parts = {}
        for index, entry in ipairs(w.log) do
            local label = entry.kind
            if entry.kind == 'judge' then
                label = entry.method
                if entry.method == 'updateNegotiationWidget' then
                    label = 'update' .. tostring(entry.args[1])
                end
            elseif entry.kind == 'msg' or entry.kind == 'attention' then
                label = entry.kind .. tostring(entry.id)
            elseif entry.kind == 'signal' or entry.kind == 'handler' then
                label = entry.kind .. ':' .. tostring(entry.name or entry.value)
            end

            parts[index] = label
        end

        return table.concat(parts, ',')
    end

    -- An expected list with nil holes names its size in n.
    local function assertArgs(entry, expected, label)
        assert(entry ~= nil, label .. ' must be called')
        if expected.n ~= nil then
            assert(entry.args.n == expected.n,
                label .. ' takes ' .. tostring(expected.n) .. ' arguments, got ' .. tostring(entry.args.n))
        end

        for index = 1, expected.n or #expected do
            assert(entry.args[index] == expected[index],
                label .. ' argument ' .. index .. ' should be ' .. tostring(expected[index])
                .. ', got ' .. tostring(entry.args[index]))
        end
    end

    local function assertTargetParams(w, entry, key, countValue, label)
        assert(entry ~= nil, label .. ' must be sent')
        assert(entry.withActor and entry.source == w.player and entry.owner == w.worldMaster,
            label .. ' is sent with the player as the packet actor')
        assert(entry.params[1] == key and entry.params[2] == countValue and entry.params[3] == w.target,
            label .. ' carries (' .. tostring(key) .. ', ' .. tostring(countValue) .. ', target), got ('
            .. tostring(entry.params[1]) .. ', ' .. tostring(entry.params[2]) .. ', '
            .. tostring(entry.params[3]) .. ')')
    end

    local function lastIs(w, kind, label)
        assert(w.log[#w.log] ~= nil and w.log[#w.log].kind == kind,
            label .. ' ends with ' .. kind .. '; log: ' .. describeLog(w))
    end

    -- Scripted input: answers keyed by the input's position in the game, else slot 1.
    local function scripted(answers)
        return function(_turn, _hold, _resume, w)
            local answer = answers[#w.inputs]
            if answer == nil then
                return 1
            end

            return answer
        end
    end

    -- A hand-built board of twelve different topics, so a pick claims one tile.
    local DISTINCT_VALUES = { 8, 10, 12, 14, 6, 8, 10, 12, 14, 16, 6, 8 }
    local function distinctBoard()
        local board = {}
        for slot = 1, 12 do
            local key = DISTINCT_KEYS[slot]
            board[slot] = { key = key, icon = parley.topicIcon[key], value = DISTINCT_VALUES[slot] }
        end

        return board
    end

    -- Guards the CheckCommand layout: the fifth decoded parameter names the target.
    it('resolves the target from the fifth decoded parameter', function()
        local w = newWorld({ playerTarget = OTHER_ACTOR_ID, listAnswer = -1 })
        w.run(TARGET_ACTOR_ID)
        local first = w.log[indexOf(w, function(e) return e.kind == 'resolve' end)]
        assert(first ~= nil and first.actorId == TARGET_ACTOR_ID,
            'getActorInInstance receives the fifth parameter, got ' .. tostring(first and first.actorId))
    end)

    it('falls back to the player\'s current target', function()
        for _, missing in ipairs({ false, 0 }) do
            local w = newWorld({ playerTarget = TARGET_ACTOR_ID, listAnswer = -1 })
            if missing == false then
                w.start(w.player, { actorId = 29497 }, 'commandContent', nil, nil, nil, nil, nil)
            else
                w.run(0)
            end

            local first = w.log[indexOf(w, function(e) return e.kind == 'resolve' end)]
            assert(first ~= nil and first.actorId == TARGET_ACTOR_ID,
                'a missing fifth parameter falls back to player.target, got ' .. tostring(first and first.actorId))
            assert(count(w, isJudge('openListWidget')) == 1, 'the fallback target still opens the parley')
        end
    end)

    it('refuses an unregistered actor and a refused opponent with 40428', function()
        local cases =
        {
            { label = 'an unregistered actor', opts = { actorName = BYSTANDER_ID } },
            { label = 'a refused opponent',    opts = { handler = { canParley = false } } },
        }
        for _, case in ipairs(cases) do
            local w = newWorld(case.opts)
            w.run()
            local unable = w.log[indexOf(w, isMsg(MSG_UNABLE))]
            assertTargetParams(w, unable, 0, 0, case.label .. ': 40428')
            assert(count(w, function(e) return e.kind == 'judge' end) == 0,
                case.label .. ' makes no judge call; log: ' .. describeLog(w))
            assert(count(w, function(e) return e.kind == 'signal' end) == 0, case.label .. ' raises no signal')
            lastIs(w, 'endEvent', case.label)
        end
    end)

    -- Guards the range gate (a bahamut value of 15): outside it the client's
    -- own "too far" line answers and the quest is never asked.
    it('refuses a shaman beyond fifteen yalms with the too-far line', function()
        local far = newWorld({ targetX = 15.1 })
        far.run()
        local tooFar = far.log[indexOf(far, isMsg(gm.M25_TOO_FAR_AWAY))]
        assert(tooFar ~= nil and tooFar.id == 25081, '25081 answers a target 15.1 yalms off')
        assert(not tooFar.withActor and tooFar.owner == far.worldMaster and tooFar.params.n == 0,
            'the too-far line names no target')
        assert(count(far, isHandler('canParley')) == 0, 'the quest gate is never asked out of range')
        assert(count(far, function(e) return e.kind == 'judge' end) == 0, 'out of range makes no judge call')
        assert(count(far, function(e) return e.kind == 'signal' end) == 0, 'out of range raises no signal')
        lastIs(far, 'endEvent', 'out of range')

        local edge = newWorld({ targetX = 15.0, listAnswer = -1 })
        edge.run()
        assert(count(edge, isJudge('openListWidget')) == 1, 'fifteen yalms is within range')
    end)

    -- Guards the ItemCommand rule: a handler that throws must not take the
    -- event's answer, or the widget, with it.
    it('ends the event when the handler raises before or during the game', function()
        local gate = newWorld({ handler = { canParleyRaises = true } })
        gate.run()
        assertTargetParams(gate, gate.log[indexOf(gate, isMsg(MSG_UNABLE))], 0, 0, 'a raising gate: 40428')
        assert(count(gate, function(e) return e.kind == 'judge' end) == 0, 'a raising gate makes no judge call')
        lastIs(gate, 'endEvent', 'a raising gate')

        local started = newWorld({ handler = { startRaises = true } })
        started.run()
        local closeAt = indexOf(started, isJudge('closeNegotiationWidget'))
        local endedAt = indexOf(started, isHandler('onGameEnded', 'abandoned'))
        local signalAt = indexOf(started, isSignal(SIGNAL_PREFIX .. 'abandoned'))
        assert(closeAt and endedAt and signalAt and closeAt < endedAt and endedAt < signalAt,
            'a raising game closes the widget, ends as abandoned, then signals; log: ' .. describeLog(started))
        lastIs(started, 'endEvent', 'a raising game')
    end)

    -- Guards the judge handshake the client contract fixes: argument
    -- positions, the exact true that shows the list answer, boolean ability flags.
    it('opens the list, the ask, the emote and the board in the client\'s order', function()
        local w = newWorld()
        w.run()
        assert(w.staticActorName == 'NegotiationJudge', 'the calls go to the NegotiationJudge static actor')
        for _, entry in ipairs(indexesOf(w, function(e) return e.kind == 'judge' end)) do
            local call = w.log[entry]
            assert(call.verb == 'delegateCommand' and call.judge == w.judge and call.anchor == w.player,
                call.method .. ' goes through delegateCommand on the judge with the player as anchor')
            assert(call.park == 'event', call.method .. ' parks the command in the foreground slot')
        end

        local listAt = indexOf(w, isJudge('openListWidget'))
        local askAt = indexOf(w, isJudge('openAskWidget'))
        local beginAt = indexOf(w, isMsg(MSG_BEGIN))
        local emoteAt = indexOf(w, isJudge('negotiationEmote'))
        local boardAt = indexOf(w, isJudge('openNegotiationWidget'))
        local arrowAt = indexOf(w, isUpdate(21))
        assert(listAt and askAt and beginAt and emoteAt and boardAt and arrowAt and listAt < askAt
            and askAt < beginAt and beginAt < emoteAt and emoteAt < boardAt and boardAt < arrowAt,
            'list, ask, 40401, emote, board, arrow in order; log: ' .. describeLog(w))

        assertArgs(w.log[listAt],
            { n = 11, NEGOTIATION_ROW, true, false, false, false, false, false, false, false, false, false },
            'openListWidget')
        assertArgs(w.log[askAt], { n = 4, NEGOTIATION_ROW, 3, 0, 0 }, 'openAskWidget')
        assertArgs(w.log[emoteAt], { n = 1, 403087360 }, 'negotiationEmote')
        assertArgs(w.log[boardAt], { n = 9, NEGOTIATION_ROW, 0, 13, 20, false, false, false, false, false },
            'openNegotiationWidget')
        assertTargetParams(w, w.log[beginAt], 0, 0, '40401')
        assert(w.log[arrowAt].args[5] == true, 'code 21 carries p5 = true, the left arrow')

        for slot = 1, 12 do
            local tile = w.log[arrowAt + slot]
            assert(tile ~= nil and isTileUpdate(tile) and tile.args[1] == slot,
                'code ' .. slot .. ' follows the arrow in slot order; log: ' .. describeLog(w))
            assert(tile.args[2] == SINGLE_TOPIC and tile.args[3] == SINGLE_TOPIC_ICON
                and tileValueAllowed(tile.args[4]),
                'slot ' .. slot .. ' deals (key, icon, value) from the opponent\'s pool')
        end

        assertArgs(w.log[arrowAt + 13], { 14, 100, 0 }, 'the negotiation gauge')
        assertArgs(w.log[arrowAt + 14], { 15, 49, 0 }, 'the achievement gauge')
        assert(w.newGameOptions ~= nil and w.newGameOptions.seed == SEED,
            'the game is seeded from math.random')
    end)

    it('abandons without a board when the list or the ask is declined', function()
        for _, opts in ipairs({ { listAnswer = -1 }, { askAnswer = -1 } }) do
            local label = opts.listAnswer and 'a declined list' or 'a declined ask'
            local w = newWorld(opts)
            w.run()
            assert(count(w, isJudge('openNegotiationWidget')) == 0
                and count(w, isJudge('updateNegotiationWidget')) == 0,
                label .. ' opens no board')
            assert(count(w, isHandler('onGameStarted')) == 0, label .. ' never starts the game')
            assert(count(w, isSignal(SIGNAL_PREFIX .. 'abandoned')) == 1, label .. ' signals abandoned')
            lastIs(w, 'endEvent', label)
        end
    end)

    -- Guards the input flags: (turn, false, false) enables the tiles and
    -- starts the timer; only the input after an ability resumes the paused timer.
    it('opens every player turn with a fresh input and resumes only after an ability', function()
        local w = newWorld({ input = scripted({ [3] = 16 }) })
        w.run()
        local expected =
        {
            { 1,  false },
            { 3,  false },
            { 5,  false },
            { 5,  true },
            { 7,  false },
            { 9,  false },
            { 11, false },
            { 13, false },
        }
        assert(#w.inputs == #expected, 'eight inputs for seven turns and one ability, got ' .. #w.inputs)
        for index, pair in ipairs(expected) do
            local input = w.inputs[index]
            assert(input.turn == pair[1] and input.hold == false and input.resume == pair[2],
                'input ' .. index .. ' is (' .. pair[1] .. ', false, ' .. tostring(pair[2]) .. '), got ('
                .. tostring(input.turn) .. ', ' .. tostring(input.hold) .. ', '
                .. tostring(input.resume) .. ')')
        end
    end)

    it('draws a player pick and logs it', function()
        local w = newWorld()
        local before
        w.opts.input = function(_turn, _hold, _resume, world)
            if before == nil then
                before = {}
                for slot = 1, 12 do
                    before[slot] = world.mirror[slot]
                end
            end

            return 1
        end
        w.run()

        local inputAt = indexOf(w, isInput)
        local raiseAt = indexOf(w, isMsg(MSG_RAISE_TIMES), inputAt)
        assert(raiseAt ~= nil, 'a six-tile claim raises 40408; log: ' .. describeLog(w))
        local hides = indexesOf(w, isUpdate(13), inputAt, raiseAt)
        assert(#hides == #ROW_CLAIM_SLOTS, 'code 13 hides each of the six taken slots')
        for index, at in ipairs(hides) do
            assertArgs(w.log[at], { n = 6, 13, ROW_CLAIM_SLOTS[index], 0, nil, true, nil },
                'the hide of taken slot ' .. ROW_CLAIM_SLOTS[index])
        end

        local history = indexesOf(w, isUpdate(19), inputAt, raiseAt)
        assert(#history == 1, 'one history row per pick')
        assertArgs(w.log[history[1]], { 19, 1, SINGLE_TOPIC_ICON }, 'the history row')

        local sum = 0
        for _, slot in ipairs(ROW_CLAIM_SLOTS) do
            sum = sum + before[slot].value
        end

        local points = math.floor(sum * (1 + parley.COMBO_STEP * (#ROW_CLAIM_SLOTS - 1)) + 0.5)
        local gauges = indexesOf(w, isUpdate(14), inputAt, raiseAt)
        local achievement = indexesOf(w, isUpdate(15), inputAt, raiseAt)
        assert(#gauges == 1 and #achievement == 1, 'both gauges once per pick')
        assertArgs(w.log[gauges[1]], { 14, 100, math.min(points, 100) }, 'the negotiation gauge')
        assertArgs(w.log[achievement[1]], { 15, 49, 49 }, 'the achievement gauge')

        local moves = indexesOf(w, isUpdate(26), inputAt, raiseAt)
        assert(#moves == #ROW_CLAIM_MOVES, 'one code 26 per slide, got ' .. #moves)
        for index, at in ipairs(moves) do
            assertArgs(w.log[at], { 26, ROW_CLAIM_MOVES[index][1], ROW_CLAIM_MOVES[index][2] },
                'slide ' .. index)
        end

        local refills = indexesOf(w, isTileUpdate, inputAt, raiseAt)
        assert(#refills == #ROW_CLAIM_REFILLS, 'one tile code per refill, got ' .. #refills)
        for index, at in ipairs(refills) do
            assert(w.log[at].args[1] == ROW_CLAIM_REFILLS[index],
                'refill ' .. index .. ' fills slot ' .. ROW_CLAIM_REFILLS[index])
        end

        local raise = w.log[raiseAt]
        assert(raise.withActor and raise.source == w.player and raise.params[1] == SINGLE_TOPIC
            and raise.params[2] == 6 and raise.params.n == 2,
            '40408 carries (key, count) with the player as the packet actor')
        local gainAt = indexOf(w, isMsg(MSG_GAIN), raiseAt)
        assert(gainAt == raiseAt + 1 and w.log[gainAt].params[1] == points,
            '40411 follows with the ' .. points .. ' points the claim scored')
        assert(w.log[gainAt + 1].kind == 'msg' and w.log[gainAt + 1].id == gm.M40_WAY_VICTORY,
            'the pick that reaches the objective prints 40413')

        local single = newWorld({ board = distinctBoard })
        single.run()
        local singleInput = indexOf(single, isInput)
        local singleRaise = single.log[indexOf(single, isMsg(MSG_RAISE), singleInput)]
        assert(singleRaise ~= nil and singleRaise.params.n == 1 and singleRaise.params[1] == DISTINCT_KEYS[1],
            'a one-tile claim raises 40407 with the key alone')
    end)

    -- Guards the opponent's display and log: its hides carry side 1, and the
    -- rows naming it take the target at param 3.
    it('plays the opponent\'s pick at once and logs it against the target', function()
        local w = newWorld()
        w.run()
        local firstGain = indexOf(w, isMsg(MSG_GAIN))
        local turnAt = indexOf(w, isMsg(MSG_OPPONENT_TURN), firstGain)
        assertTargetParams(w, w.log[turnAt], 0, 0, '40430')
        local raiseAt = indexOf(w, isMsg(MSG_OPPONENT_RAISES_TIMES), turnAt)
        local hides = indexesOf(w, isUpdate(13), turnAt, raiseAt)
        assert(#hides == 6, 'the opponent\'s six-tile claim hides six slots')
        for _, at in ipairs(hides) do
            assert(w.log[at].args[3] == 1 and w.log[at].args[5] == true,
                'an opponent hide carries side 1 and the blink')
        end

        assertTargetParams(w, w.log[raiseAt], SINGLE_TOPIC, 6, '40410')
        local loseAt = indexOf(w, isMsg(MSG_LOSE), raiseAt)
        assert(loseAt == raiseAt + 1 and not w.log[loseAt].withActor and w.log[loseAt].params.n == 1,
            '40412 follows with the points alone')

        -- A board of twelve topics makes the opponent's claim a single tile.
        local single = newWorld({ board = distinctBoard })
        single.run()
        local oneTurn = indexOf(single, isMsg(MSG_OPPONENT_TURN))
        local oneRaise = indexOf(single, isMsg(MSG_OPPONENT_RAISES), oneTurn)
        assert(oneRaise ~= nil, 'a one-tile opponent claim raises 40409; log: ' .. describeLog(single))
        local oneHides = indexesOf(single, isUpdate(13), oneTurn, oneRaise)
        assert(#oneHides == 1 and single.log[oneHides[1]].args[3] == 1, 'a one-tile claim hides one slot')
        local raise = single.log[oneRaise]
        assertTargetParams(single, raise, raise.params[1], 0, '40409')
        assert(type(raise.params[1]) == 'number', '40409 names the raised topic key')
    end)

    -- Guards the ability window and effects: code 20 carries booleans the
    -- client compares with == false, Double Down doubles on screen and is
    -- never halved, Wipe redraws the board.
    it('offers and applies Double Down and Wipe from the third player turn', function()
        local w = newWorld({ input = scripted({ [3] = 16, [4] = 18 }) })
        w.run()
        local turnFive = indexesOf(w, isInput)[3]
        local turnThree = indexesOf(w, isInput)[2]
        assert(count(w, isUpdate(20), 0, turnThree) == 0, 'no ability update on the first two turns')
        assert(count(w, isMsg(gm.M40_ABLE_USE_ABILITY), 0, turnThree) == 0
            and count(w, isMsg(gm.M40_UNABLE_USE_ABILITY_TURN), 0, turnThree) == 0,
            'no ability line on the first two turns')

        local openAt = indexesOf(w, isUpdate(20), turnThree, turnFive)
        assert(#openAt == 1, 'the third player turn sends code 20 once before its input')
        assertArgs(w.log[openAt[1]], { n = 6, 20, false, true, false, true, false }, 'the opened abilities')
        assert(count(w, isMsg(gm.M40_ABLE_USE_ABILITY), turnThree, turnFive) == 1, '40431 prints on that turn')

        local afterDouble = indexesOf(w, isInput)[4]
        local valuesAt = indexOf(w, isUpdate(27), turnFive)
        assert(valuesAt and valuesAt < afterDouble, 'Double Down doubles the values on screen')
        assertArgs(w.log[valuesAt], { n = 6, 27, nil, nil, nil, true, nil }, 'code 27')
        assert(count(w, isMsg(gm.M40_USE_DOUBLE_DOWN), turnFive, afterDouble) == 1, '40418 prints')
        local spentDouble = indexesOf(w, isUpdate(20), turnFive, afterDouble)
        assert(#spentDouble == 1, 'code 20 clears the spent Double Down')
        assertArgs(w.log[spentDouble[1]], { n = 6, 20, false, false, false, true, false }, 'after Double Down')

        local afterWipe = indexesOf(w, isInput)[5]
        local wipeAt = indexOf(w, isMsg(gm.M40_USE_WIPE), afterDouble)
        assert(wipeAt and wipeAt < afterWipe, '40420 prints before the resumed input')
        assert(count(w, isTileUpdate, afterDouble, wipeAt) == 12, 'Wipe sends all twelve tiles')
        local spentWipe = indexesOf(w, isUpdate(20), afterDouble, afterWipe)
        assertArgs(w.log[spentWipe[#spentWipe]], { n = 6, 20, false, false, false, false, false },
            'after Wipe')

        local raiseAt = indexOf(w, function(e)
            return e.kind == 'msg' and (e.id == MSG_RAISE or e.id == MSG_RAISE_TIMES)
        end, afterWipe)
        assert(count(w, isTileUpdate, afterWipe, raiseAt) >= 12,
            'the doubled pick resends the whole board rather than halving it')
        for _, at in ipairs(indexesOf(w, isUpdate(27))) do
            assert(w.log[at].args[5] == true, 'code 27 is never sent to halve the values')
        end

        local laterInputs = indexesOf(w, isInput)
        for index = 6, #laterInputs do
            local previous = laterInputs[index - 1]
            assert(count(w, isMsg(gm.M40_UNABLE_USE_ABILITY_TURN), previous, laterInputs[index]) == 1,
                'input ' .. index .. ' is preceded by 40432 once both abilities are spent')
        end

        assert(count(w, isMsg(gm.M40_UNABLE_USE_ABILITY_TURN)) == 4, '40432 opens player turns 4 to 7')
    end)

    it('ignores Reversal and a spent Double Down and resumes the same turn', function()
        local w = newWorld({ input = scripted({ [3] = 15, [4] = 16, [5] = 16 }) })
        w.run()
        local inputs = indexesOf(w, isInput)
        local function assertIgnored(from, to, open, label)
            assert(count(w, function(e) return e.kind == 'msg' or e.kind == 'attention' end, from, to) == 0,
                label .. ' prints nothing')
            assert(count(w, isTileUpdate, from, to) == 0 and count(w, isUpdate(13), from, to) == 0
                and count(w, isUpdate(26), from, to) == 0 and count(w, isUpdate(27), from, to) == 0,
                label .. ' changes no tile')
            local resent = indexesOf(w, isUpdate(20), from, to)
            assert(#resent == 1, label .. ' resends code 20 once')
            assertArgs(w.log[resent[1]], open, label .. ': code 20')
            assert(w.inputs[#indexesOf(w, isInput, 0, to)].turn == 5
                and w.inputs[#indexesOf(w, isInput, 0, to)].resume == true,
                label .. ' resumes turn 5')
        end
        assertIgnored(inputs[3], inputs[4], { n = 6, 20, false, true, false, true, false }, 'Reversal')
        assertIgnored(inputs[5], inputs[6], { n = 6, 20, false, false, false, true, false }, 'a spent Double Down')
    end)

    it('passes a timed-out turn to the opponent', function()
        local w = newWorld({ input = scripted({ [1] = 13 }) })
        w.run()
        local inputs = indexesOf(w, isInput)
        local timeUp = indexesOf(w, isUpdate(25), inputs[1], inputs[2])
        assert(#timeUp == 1, 'code 25 answers the timeout')
        local turnAt = indexOf(w, isMsg(MSG_OPPONENT_TURN), inputs[1])
        assert(turnAt and timeUp[1] < turnAt and turnAt < inputs[2], 'the opponent moves next')
        assert(count(w, isMsg(MSG_RAISE), inputs[1], turnAt) == 0
            and count(w, isMsg(MSG_RAISE_TIMES), inputs[1], turnAt) == 0
            and count(w, isMsg(MSG_GAIN), inputs[1], turnAt) == 0,
            'a timed-out turn raises nothing')
        assert(w.inputs[2].turn == 3, 'the next player input is turn 3')

        local armed = newWorld({ input = scripted({ [3] = 16, [4] = 13 }) })
        armed.run()
        local armedInputs = indexesOf(armed, isInput)
        local armedTimeUp = indexOf(armed, isUpdate(25), armedInputs[4])
        local opponentAt = indexOf(armed, isMsg(MSG_OPPONENT_TURN), armedInputs[4])
        assert(armedTimeUp and opponentAt and count(armed, isTileUpdate, armedTimeUp, opponentAt) == 12,
            'a timeout with Double Down armed resends the true board')
    end)

    it('ends the parley on an abandon', function()
        local w = newWorld({ input = scripted({ [1] = -1 }) })
        w.run()
        local endAt = indexOf(w, isMsg(MSG_END))
        assertTargetParams(w, w.log[endAt], 0, 0, '40402')
        local closeAt = indexOf(w, isJudge('closeNegotiationWidget'), endAt)
        local endedAt = indexOf(w, isHandler('onGameEnded', 'abandoned'), closeAt)
        local signalAt = indexOf(w, isSignal(SIGNAL_PREFIX .. 'abandoned'), endedAt)
        assert(closeAt and endedAt and signalAt, 'the abandon closes, ends as abandoned and signals; log: '
            .. describeLog(w))
        assert(count(w, isMsg(gm.M40_PARLEY_HAS_SUCCEEDED)) == 0 and count(w, isMsg(gm.M40_PARLEY_HAS_FAILED)) == 0,
            'an abandoned parley neither succeeds nor fails')
        lastIs(w, 'endEvent', 'the abandon')
    end)

    -- Guards the win path: the result travels only as a signal after the widget
    -- closes, and the command parks on no signal or timer and never touches the quest.
    it('wins a scripted game and signals it without a signal or timer park', function()
        local w = newWorld()
        w.run()
        local successAt = indexOf(w, isMsg(gm.M40_PARLEY_HAS_SUCCEEDED))
        local closeAt = indexOf(w, isJudge('closeNegotiationWidget'), successAt)
        local endedAt = indexOf(w, isHandler('onGameEnded', 'won'), closeAt)
        local tutorialAt = indexOf(w, isAttention(gm.M40_RESULTS_COMPLETION_PROPOSED_TRADE_ACQUIRING), endedAt)
        local signalAt = indexOf(w, isSignal(SIGNAL_PREFIX .. 'won'), tutorialAt)
        assert(successAt and closeAt and endedAt and tutorialAt and signalAt,
            '40405, close, onGameEnded(won), 40427, signal in order; log: ' .. describeLog(w))
        lastIs(w, 'endEvent', 'the win')
        assert(count(w, function(e) return e.kind == 'park' end) == 0, 'the command parks on no signal or timer')
        assert(count(w, function(e) return e.kind == 'getQuest' end) == 0, 'the command never reads the quest')
        assert(count(w, isMsg(gm.M40_PARLEY_HAS_FAILED)) == 0, 'a won game prints no failure')

        w.log = {}
        w.inputs = {}
        w.run()
        assert(count(w, isSignal(SIGNAL_PREFIX .. 'won')) == 1, 'the second win signals too')
        assert(count(w, isAttention(gm.M40_RESULTS_COMPLETION_PROPOSED_TRADE_ACQUIRING)) == 0,
            'the closing tutorial row plays on the first win only')
    end)

    -- Guards the tutorial's retail placement, panel by panel, and that it
    -- plays on the first game only.
    it('places the tutorial panels on the first game only', function()
        local w = newWorld()
        w.run()
        local inputs = indexesOf(w, isInput)
        local gaugeAt = indexOf(w, isUpdate(15))
        local panel1a = indexOf(w, isAttention(gm.M40_PARLEYING_AGES_OLD_TRADITION_EORZEA))
        local panel1b = indexOf(w, isAttention(gm.M40_THROUGH_CONVERSATION_POWER_PERSUASION_MAY))
        assert(panel1a and panel1b and gaugeAt < panel1a and panel1a < panel1b and panel1b < inputs[1],
            'panel 1 follows the board and precedes the first input; log: ' .. describeLog(w))
        local panel2 = indexOf(w, isAttention(gm.M40_VARIETY_TOPICS_WILL_AVAILABLE_SELECT))
        local firstPrompt = indexOf(w, isMsg(MSG_YOUR_TURN))
        assert(panel2 and panel1b < panel2 and panel2 < firstPrompt,
            'panel 2 precedes the first turn prompt')
        local prompt = w.log[firstPrompt]
        assert(prompt.withActor and prompt.source == w.player and prompt.params.n == 0,
            '40429 names the player as the packet actor and carries nothing')
        local firstLoss = indexOf(w, isMsg(MSG_LOSE))
        local panel3a = indexOf(w, isAttention(gm.M40_DURING_OPPONENTS_TURN_VALUE_TOPIC))
        local panel3b = indexOf(w, isAttention(gm.M40_IF_SIMILAR_TOPICS_SHARE_ROW))
        assert(panel3a and panel3b and firstLoss < panel3a and panel3a < panel3b and panel3b < inputs[2],
            'panel 3 follows the opponent\'s first pick')
        local gains = indexesOf(w, isMsg(MSG_GAIN))
        local panel4 = indexOf(w, isAttention(gm.M40_TURNS_ALTERNATE_FIXED_NUMBER_ROUNDS))
        local successAt = indexOf(w, isMsg(gm.M40_PARLEY_HAS_SUCCEEDED))
        assert(#gains == 7 and panel4 and gains[7] < panel4 and panel4 < successAt,
            'panel 4 follows the player\'s last pick')

        w.log = {}
        w.inputs = {}
        w.run()
        for id = gm.M40_PARLEYING_AGES_OLD_TRADITION_EORZEA, gm.M40_TURNS_ALTERNATE_FIXED_NUMBER_ROUNDS do
            assert(count(w, isAttention(id)) == 0, 'the second game plays no tutorial row ' .. id)
        end
    end)

    -- Guards the handler contract: topicsFor(player) deals the board when the
    -- handler carries one, and the fixed topics list deals it otherwise.
    it('deals the board from topicsFor when present and from topics otherwise', function()
        local perPlayer = { parley.topic.MARAUDERS }
        local asked
        local w = newWorld(
            {
                handler =
                {
                    topics = { SINGLE_TOPIC },
                    topicsFor = function(player)
                        asked = player
                        return perPlayer
                    end,
                },
            })
        w.run()
        assert(asked == w.player, 'topicsFor receives the player')
        assert(w.newGameOptions.topics == perPlayer, 'the game deals from the per-player list')
        for slot = 1, 12 do
            local tile = w.mirror[slot]
            assert(tile ~= nil and tile.key == parley.topic.MARAUDERS and tile.icon == parley.icon.MARAUDER,
                'slot ' .. slot .. ' carries the per-player topic, got ' .. tostring(tile and tile.key))
        end

        local fixed = newWorld()
        fixed.run()
        assert(fixed.newGameOptions.topics == fixed.handler.topics,
            'a handler without topicsFor deals from its fixed topics')
        for slot = 1, 12 do
            local tile = fixed.mirror[slot]
            assert(tile ~= nil and tile.key == SINGLE_TOPIC and tile.icon == SINGLE_TOPIC_ICON,
                'slot ' .. slot .. ' carries the fixed topic, got ' .. tostring(tile and tile.key))
        end
    end)

    it('loses a game that never reaches the objective', function()
        local w = newWorld({ input = function() return 13 end })
        w.run()
        local failedAt = indexOf(w, isMsg(gm.M40_PARLEY_HAS_FAILED))
        assert(failedAt ~= nil, '40406 ends a game short of the objective')
        assert(count(w, isMsg(gm.M40_PARLEY_HAS_SUCCEEDED)) == 0, 'a lost game prints no success')
        assert(count(w, isHandler('onGameEnded', 'lost')) == 1, 'the handler hears the loss')
        assert(count(w, isSignal(SIGNAL_PREFIX .. 'lost')) == 1, 'the waiter hears the loss')
        assert(count(w, isAttention(gm.M40_RESULTS_COMPLETION_PROPOSED_TRADE_ACQUIRING)) == 0,
            'a loss plays no closing tutorial row')
        lastIs(w, 'endEvent', 'the loss')
    end)
end)
