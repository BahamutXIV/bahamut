-----------------------------------
-- Spec: Quest Citystate Surface (Quest:advance/advanceHandler/
-- crowdEvent/beginNextQuest/kickNoticeDirector, quest.npcLsFlow, quest.afterWarpDirector)
-----------------------------------

-- Stub the plumbing under test so these method specs do not depend on real
-- journal or CharVar state.
local function mkQuest(questId)
    local quest = Quest:new(questId)
    local calls = {}
    quest._calls = calls
    quest.progressEvent = function(_self, eventId, ...)
        return { id = eventId, options = { ... }, _isAction = true }
    end
    -- Mirrors the real two-shape surface: a lone spec builds a callable
    -- action (invoked later as action(player, ...)); an explicit player
    -- applies the transition immediately.
    quest.transition = function(_self, first, second)
        if second == nil and type(first) == 'table' then
            local spec = first
            return function(...)
                calls[#calls + 1] = { kind = 'transition', spec = spec }
                return 'applied'
            end
        end

        calls[#calls + 1] = { kind = 'transition', spec = second }
        return 'applied'
    end
    quest.updateENpcs = function(_self, player)
        calls[#calls + 1] = { kind = 'updateENpcs', player = player }
    end
    return quest
end

local function mkActiveQuest(phase, counters)
    local calls = {}
    return
    {
        _calls = calls,
        getPhase = function() return phase end,
        getCounter = function(_self, slot) return (counters or {})[slot] or 0 end,
        nextPhase = function(_self, to) calls[#calls + 1] = { kind = 'nextPhase', to = to } end,
        updateENpcs = function() calls[#calls + 1] = { kind = 'updateENpcs' } end,
        endOfNpcLsMsgs = function() calls[#calls + 1] = { kind = 'endOfNpcLsMsgs' } end,
        readNpcLsMsg = function() calls[#calls + 1] = { kind = 'readNpcLsMsg' } end,
    }
end

local function findCall(calls, kind)
    for _, call in ipairs(calls) do
        if type(call) == 'table' and call.kind == kind then
            return call
        end

        if call == kind then
            return call
        end
    end

    return nil
end

local function mkPlayer()
    local calls = {}
    return
    {
        _calls = calls,
        endEvent = function() calls[#calls + 1] = 'endEvent' end,
        setCharVar = function(_self, name, value)
            calls[#calls + 1] = { kind = 'setCharVar', name = name, value = value }
        end,
        sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, messageType, sender)
            calls[#calls + 1] =
            {
                kind = 'pearlMessage',
                textId = textId,
                messageType = messageType,
                sender = sender,
            }
        end,
    }
end

-- The after-warp director reads and clears the kicker CharVar on every notice.
local function withCharVars(player)
    local vars = {}
    player._vars = vars
    player.getCharVar = function(_self, name) return vars[name] or 0 end
    player.setCharVar = function(_self, name, value) vars[name] = value end
    return player
end

local nextQuestId = 999100
local function claimQuestId()
    nextQuestId = nextQuestId + 1
    return nextQuestId
end

describe('Quest citystate surface (scripts/globals/interaction/quest_dispatch.lua)', function()
    setup(function()
        dofile('scripts/enum/message_type.lua')
    end)

    it('exposes the expected method surface', function()
        assert(type(Quest.advance) == 'function')
        assert(type(Quest.advanceHandler) == 'function')
        assert(type(Quest.crowdEvent) == 'function')
        assert(type(Quest.beginNextQuest) == 'function')
        assert(type(Quest.kickNoticeDirector) == 'function')
    end)

    it('crowdEvent builds one progressEvent action per name at the shared id', function()
        local quest = mkQuest(claimQuestId())
        local built = quest:crowdEvent({ 'Alpha', 'Beta', 'Gamma' }, 'processEvent999')
        assert(built.Alpha.id == 'processEvent999')
        assert(built.Beta.id == 'processEvent999')
        assert(built.Gamma.id == 'processEvent999')
        assert(built.Alpha ~= built.Beta,
            'each row gets its own action instance, not a shared reference')
    end)

    it('crowdEvent overlays an extras table onto the crowd, extras winning on collision', function()
        local quest = mkQuest(claimQuestId())
        local crowd = quest:crowdEvent({ 'A', 'B' }, 'shared',
            {
                B = quest:progressEvent('override'),
                C = quest:progressEvent('onlyC'),
            })
        assert(crowd.A.id == 'shared')
        assert(crowd.B.id == 'override', 'an extras entry wins over the crowd id on collision')
        assert(crowd.C.id == 'onlyC')
    end)

    it('crowdEvent tolerates a nil extras table', function()
        local quest = mkQuest(claimQuestId())
        local crowd = quest:crowdEvent({ 'A' }, 'shared', nil)
        assert(crowd.A.id == 'shared')
    end)

    it('advance builds a callable phase-keyed transition action', function()
        local quest = mkQuest(claimQuestId())
        local action = quest:advance('guild:test', 40, { [0] = 1 })
        assert(#quest._calls == 0, 'building the action must not run the transition yet')
        assert(action(mkPlayer()) == 'applied')
        assert(#quest._calls == 1 and quest._calls[1].kind == 'transition')
        assert(quest._calls[1].spec.milestone == 'guild:test'
            and quest._calls[1].spec.prog.to == 40
            and quest._calls[1].spec.journal.counters[0] == 1)
    end)

    it('advance accepts a { from, to } range and returns a player-callable action naming its own provenance (Gridania style)', function()
        local quest = mkQuest(claimQuestId())
        local action = quest:advance('escort:start', { from = 60, to = 65 })
        assert(type(action) == 'function',
            'the range form returns a player-callable action, not a dispatch-shaped one')
        assert(#quest._calls == 0, 'building the action must not run the transition yet')

        assert(action(mkPlayer(), 'coroutineComplete') == 'applied')
        assert(#quest._calls == 2 and quest._calls[1].kind == 'transition'
            and quest._calls[2].kind == 'updateENpcs',
            'an applied range-form advance also refreshes the enpc cast')
        assert(quest._calls[1].spec.milestone == 'escort:start'
            and quest._calls[1].spec.prog.from == 60
            and quest._calls[1].spec.prog.to == 65
            and quest._calls[1].spec.journal.phase == 65
            and quest._calls[1].spec.cause == 'coroutineComplete',
            'the range form carries an explicit from, to, journal.phase, and cause')

        local quest2 = mkQuest(claimQuestId())
        quest2.getProg = function(_self, player) return 71 end
        local bareAction = quest2:advance('stump:entered', { to = 72 })
        bareAction(mkPlayer(), 'coroutineComplete')
        assert(quest2._calls[1].spec.prog.from == 71,
            'an omitted from reads the current prog')

        local quest3 = mkQuest(claimQuestId())
        quest3.getProg = function(_self, _player) return 71 end
        local noCauseAction = quest3:advance('stump:exited', { to = 72 })
        local ok, err = pcall(function() noCauseAction(mkPlayer()) end)
        assert(not ok and tostring(err):find('requires an explicit cause', 1, true),
            'no cause default is safe across three legal provenances, so an omitted cause raises')
    end)

    it('advanceHandler wraps a transition action with a dispatch-shaped refresh', function()
        local quest = mkQuest(claimQuestId())
        local handler = quest:advanceHandler(function() return 'applied' end)
        local player = mkPlayer()
        local result = handler(player, {}, mkActiveQuest(0))
        assert(result == 'applied')
        assert(#quest._calls == 1 and quest._calls[1].kind == 'updateENpcs'
            and quest._calls[1].player == player,
            'the wrapped handler refreshes by re-resolving the owned quest from the player')

        local quest2 = mkQuest(claimQuestId())
        local skipHandler = quest2:advanceHandler(function() return nil end)
        local skipped = skipHandler(mkPlayer(), {}, mkActiveQuest(0))
        assert(skipped == nil)
        assert(#quest2._calls == 0, 'a non-applied action must not refresh')
    end)

    it('advanceHandler tolerates a nil activeQuest argument, refreshing from the player', function()
        -- Mirrors a manual invocation with only a player in hand: a completion
        -- record already supplies the owned quest to the transition itself,
        -- and the refresh must not index the nil activeQuest parameter.
        local quest = mkQuest(claimQuestId())
        local handler = quest:advanceHandler(function() return 'applied' end)
        local player = mkPlayer()
        local result = handler(player, nil, nil)
        assert(result == 'applied')
        assert(#quest._calls == 1 and quest._calls[1].kind == 'updateENpcs'
            and quest._calls[1].player == player)
    end)

    it('advanceHandler wraps a Quest:advance action, built once and assigned bare', function()
        local quest = mkQuest(claimQuestId())
        local handler = quest:advanceHandler(quest:advance('x', 5))
        local player = mkPlayer()
        local result = handler(player, {}, mkActiveQuest(0))
        assert(result == 'applied')
        assert(#quest._calls == 2, 'the transition and the refresh both ran')
        assert(quest._calls[1].kind == 'transition'
            and quest._calls[1].spec.milestone == 'x' and quest._calls[1].spec.prog.to == 5,
            'the wrapped handler runs the transition it was built from')
        assert(quest._calls[2].kind == 'updateENpcs' and quest._calls[2].player == player)
    end)

    it('advanceHandler routes a real Quest:advance action through the real transition machinery', function()
        -- The specs above stub quest.transition, so they never touch
        -- transitionAction's __call metamethod. This spec leaves
        -- Quest:advance/Quest:transition real: advanceHandler calls the
        -- built action as action(player, npc, activeQuest), which dispatches
        -- through __call(action, player, npc, activeQuest) into
        -- action._run(player, activeQuest, cause); a broken argument mapping
        -- there (e.g. npc landing where activeQuest belongs) fails this spec.
        local quest = mkQuest(claimQuestId())
        quest.transition = nil -- use the real Quest:transition/advance, not the stub
        quest.updateENpcs = function(_self, player)
            quest._calls[#quest._calls + 1] = { kind = 'updateENpcs', player = player }
        end

        local transitionCalls = {}
        local activeQuest =
        {
            transition = function(_self, spec)
                transitionCalls[#transitionCalls + 1] = spec
                return 'applied'
            end,
        }
        local player =
        {
            characterId = claimQuestId(),
            getCharVar = function() return 0 end,
        }

        -- completionArgs reads its cause from the framework's own completion
        -- record (content never passes a cause), the same as a real
        -- eventFinish dispatch would arm it.
        bahamut.quest.beginCompletion(player, { activeQuest = activeQuest, cause = 'eventFinish' })

        local action = quest:advance('citystate:test', 5)
        local handler = quest:advanceHandler(action)
        local result = handler(player, {}, activeQuest)

        bahamut.quest.endCompletion(player, nil)

        assert(result == 'applied')
        assert(#transitionCalls == 1, 'the real transitionAction ran the owned quest transition')
        assert(transitionCalls[1].milestone == 'citystate:test'
            and transitionCalls[1].prog.to == 5
            and transitionCalls[1].journal.phase == 5
            and transitionCalls[1].cause == 'eventFinish',
            'the __call-dispatched action expands the same spec the explicit form would')
        assert(#quest._calls == 1 and quest._calls[1].kind == 'updateENpcs'
            and quest._calls[1].player == player,
            'advanceHandler refreshed after a real applied transition')
    end)

    it('beginNextQuest completes, grants, delegates, announces, and warps', function()
        -- setfenv on the returned closure keeps this scoped to the closure
        -- under test: the real callClientFunction is a native binding that
        -- parks a coroutine, which a bare _G swap would still reach from
        -- other in-flight fixtures sharing the same globals.
        local calls = {}
        local env = setmetatable(
            {
                getStaticActor = function(name)
                    calls[#calls + 1] = { kind = 'getStaticActor', name = name }
                    return { _actor = name }
                end,
                callClientFunction = function(_player, verb, _target, actor, eventName)
                    calls[#calls + 1] = { kind = 'delegate', verb = verb, actor = actor, eventName = eventName }
                end,
                getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _player, area, level, spawnType, x, y, z, rot, zoneId)
                            calls[#calls + 1] =
                            {
                                kind = 'changeZone',
                                zoneId = zoneId,
                                area = area,
                                level = level,
                                spawnType = spawnType,
                                x = x,
                                y = y,
                                z = z,
                                rot = rot,
                            }
                        end,
                    }
                end,
            }, { __index = _G })

        local player =
        {
            _calls = {},
            completeQuest = function(_self, id) calls[#calls + 1] = { kind = 'completeQuest', id = id } end,
            addQuest = function(_self, id) calls[#calls + 1] = { kind = 'addQuest', id = id } end,
            sendGameMessage = function(_self, actor, textId)
                calls[#calls + 1] = { kind = 'sendGameMessage', actor = actor, textId = textId }
            end,
            endEvent = function() calls[#calls + 1] = { kind = 'endEvent' } end,
        }

        local quest = mkQuest(claimQuestId())
        local beginNextQuest = quest:beginNextQuest(
            {
                currentQuestId = 111,
                nextQuestId = 222,
                nextActor = 'Man0x1',
                nextStartEvent = 'processEventStart',
                nextQuestText = { INSTANCE_INTRO = 'intro', INSTANCE_EXIT_RULE = 'exit' },
                zone = 155,
                warpIndex = 2,
                x = 1.000,
                y = 2.000,
                z = 3.000,
                rot = 4.000,
            })
        setfenv(beginNextQuest, env)
        beginNextQuest(player)

        assert(calls[1].kind == 'completeQuest' and calls[1].id == 111)
        assert(calls[2].kind == 'addQuest' and calls[2].id == 222)
        assert(calls[3].kind == 'getStaticActor' and calls[3].name == 'Man0x1')
        assert(calls[4].kind == 'delegate' and calls[4].eventName == 'processEventStart')
        assert(calls[5].kind == 'sendGameMessage' and calls[5].textId == 'intro')
        assert(calls[6].kind == 'sendGameMessage' and calls[6].textId == 'exit')
        assert(calls[7].kind == 'endEvent')
        assert(calls[8].kind == 'changeZone' and calls[8].zoneId == 155
            and calls[8].area == 'PrivateAreaMasterPast' and calls[8].level == 2
            and calls[8].x == 1.000 and calls[8].y == 2.000 and calls[8].z == 3.000 and calls[8].rot == 4.000,
            'the warp keeps the declared zone, area, index, and position')
    end)

    it('quest.afterWarpDirector forwards to quest.onNotice only when the player owns the quest',
        function()
            local quest = Quest:new(claimQuestId())
            local notified
            quest.onNotice = function(player, activeQuest, actor)
                notified = { player = player, activeQuest = activeQuest, actor = actor }
            end

            local classPath = 'SpecAfterWarpDirectorTest'
            quest.afterWarpDirector = classPath
            local director = bahamut.director._byClassPath[classPath]
            assert(director ~= nil, 'the declaration must register a director under its classPath')

            local owned = mkActiveQuest(0)
            local player = withCharVars(
                {
                    hasQuest = function(_self, id) return id == quest.questId end,
                    getQuest = function(_self, id) return id == quest.questId and owned or nil end,
                    endEvent = function() end,
                })
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(notified and notified.player == player and notified.activeQuest == owned,
                'a player who owns the quest is forwarded to quest.onNotice')

            local strangerCalls = {}
            local stranger = withCharVars(
                {
                    hasQuest = function() return false end,
                    endEvent = function() strangerCalls[#strangerCalls + 1] = 'endEvent' end,
                })
            director.onEventStarted(stranger, { _actor = 'x' }, 'noticeEvent')
            assert(#strangerCalls == 1, 'a player without the quest just closes the event')
        end)

    it('a quest that never declares quest.afterWarpDirector never registers one', function()
        assert(bahamut.director._byClassPath['SpecNeverRegisteredAfterWarp'] == nil)
    end)

    it('kickNoticeDirector preserves startBeforeAdd order and always kicks last', function()
        local classPath = 'SpecKickOrderDirectorTest'
        local quest = Quest:new(claimQuestId())
        quest.onNotice = function() end
        quest.afterWarpDirector = classPath

        local kickFlags = {}
        local function mkDirectorPlayer(calls)
            local director =
            {
                startDirector = function() calls[#calls + 1] = 'startDirector' end,
            }
            return withCharVars(
                {
                    getZone = function()
                        return
                        {
                            createDirector = function()
                                calls[#calls + 1] = 'createDirector'
                                return director
                            end,
                        }
                    end,
                    addDirector = function() calls[#calls + 1] = 'addDirector' end,
                    setLoginDirector = function() calls[#calls + 1] = 'setLoginDirector' end,
                    kickEvent = function(_self, _director, name, flag)
                        assert(name == 'noticeEvent')
                        kickFlags[#kickFlags + 1] = flag
                        calls[#calls + 1] = 'kickEvent'
                    end,
                })
        end

        local beforeCalls = {}
        quest:kickNoticeDirector(mkDirectorPlayer(beforeCalls), { startBeforeAdd = true })
        assert(table.concat(beforeCalls, ',') ==
            'createDirector,startDirector,addDirector,setLoginDirector,kickEvent',
            'startBeforeAdd = true starts the director before addDirector, calls: '
            .. table.concat(beforeCalls, ','))

        local afterCalls = {}
        quest:kickNoticeDirector(mkDirectorPlayer(afterCalls))
        assert(table.concat(afterCalls, ',') ==
            'createDirector,addDirector,startDirector,setLoginDirector,kickEvent',
            'the default order adds the director before starting it, calls: '
            .. table.concat(afterCalls, ','))

        assert(#kickFlags == 2 and kickFlags[1] == true and kickFlags[2] == true,
            'Notice kicks must stage their owner until it is ready')
    end)

    it('kickNoticeDirector creates the director in the named zone when options.zoneId is set',
        function()
            local classPath = 'SpecKickZoneDirectorTest'
            local quest = Quest:new(claimQuestId())
            quest.onNotice = function() end
            quest.afterWarpDirector = classPath

            local calls = {}
            local director =
            {
                startDirector = function() calls[#calls + 1] = 'startDirector' end,
            }
            local player = withCharVars(
                {
                    getZone = function()
                        error('kickNoticeDirector must not call player:getZone when options.zoneId is set')
                    end,
                    addDirector = function() calls[#calls + 1] = 'addDirector' end,
                    setLoginDirector = function() calls[#calls + 1] = 'setLoginDirector' end,
                    kickEvent = function() calls[#calls + 1] = 'kickEvent' end,
                })

            local requestedZoneId
            local oldGetWorldManager = _G.getWorldManager
            _G.getWorldManager = function()
                return
                {
                    getArea = function(_self, zoneId)
                        requestedZoneId = zoneId
                        return
                        {
                            createDirector = function()
                                calls[#calls + 1] = 'createDirector'
                                return director
                            end,
                        }
                    end,
                }
            end

            local ok, err = pcall(quest.kickNoticeDirector, quest, player,
                { startBeforeAdd = true, zoneId = 175 })
            _G.getWorldManager = oldGetWorldManager
            assert(ok, err)

            assert(requestedZoneId == 175,
                'kickNoticeDirector must request the named zone from getWorldManager():getArea')
            assert(table.concat(calls, ',') ==
                'createDirector,startDirector,addDirector,setLoginDirector,kickEvent',
                'the zoneId form preserves the startBeforeAdd order, calls: '
                .. table.concat(calls, ','))
        end)

    describe('shared after-warp director kicker routing', function()
        -- Two holders of one class path; ids ascend in declaration order.
        local function mkHolders(classPath, onLowNotice, onHighNotice)
            local low = Quest:new(claimQuestId())
            local high = Quest:new(claimQuestId())
            local ran = {}
            low.onNotice = function(player, activeQuest, actor)
                ran[#ran + 1] = 'low'
                if onLowNotice then onLowNotice(player) end
            end
            high.onNotice = function(player, activeQuest, actor)
                ran[#ran + 1] = 'high'
                if onHighNotice then onHighNotice(player) end
            end
            low.afterWarpDirector = classPath
            high.afterWarpDirector = classPath
            return low, high, ran, bahamut.director._byClassPath[classPath]
        end

        local function mkHolder(held)
            local director = { startDirector = function() end }
            return withCharVars(
                {
                    hasQuest = function(_self, id) return held[id] == true end,
                    getQuest = function(_self, id) return held[id] and mkActiveQuest(0) or nil end,
                    endEvent = function() end,
                    getZone = function()
                        return { createDirector = function() return director end }
                    end,
                    addDirector = function() end,
                    setLoginDirector = function() end,
                    kickEvent = function() end,
                })
        end

        it('routes the notice to the higher-id quest that kicked it', function()
            local low, high, ran, director = mkHolders('SpecAfterWarpKickerHigh')
            local player = mkHolder({ [low.questId] = true, [high.questId] = true })
            high:kickNoticeDirector(player)
            assert(player._vars[bahamut.quest.noticeKickerVar] == high.questId,
                'the kick records its own quest id')
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(#ran == 1 and ran[1] == 'high',
                'the kicker gets the notice, not the lower-id holder: ' .. table.concat(ran, ','))
            assert(player._vars[bahamut.quest.noticeKickerVar] == 0, 'the routed notice clears the kicker')
        end)

        it('names the re-kicking quest after its notice kicks again', function()
            local high
            local low, kicker, ran, director = mkHolders('SpecAfterWarpKickerRekick', nil,
                function(player) high:kickNoticeDirector(player) end)
            high = kicker
            local player = mkHolder({ [low.questId] = true, [high.questId] = true })
            high:kickNoticeDirector(player)
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(player._vars[bahamut.quest.noticeKickerVar] == high.questId,
                'the second kick must survive the clear')
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(table.concat(ran, ',') == 'high,high', 'both notices reach the kicker: ' .. table.concat(ran, ','))
        end)

        it('falls back to the lowest held id when no kicker is recorded', function()
            local low, high, ran, director = mkHolders('SpecAfterWarpKickerUnset')
            local player = mkHolder({ [low.questId] = true, [high.questId] = true })
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(#ran == 1 and ran[1] == 'low', 'an unrecorded notice keeps ascending-id routing')
            assert(player._vars[bahamut.quest.noticeKickerVar] == nil, 'no kicker means no clear')
        end)

        it('clears a kicker the player no longer holds and falls back', function()
            local low, high, ran, director = mkHolders('SpecAfterWarpKickerStale')
            local player = mkHolder({ [low.questId] = true })
            player:setCharVar(bahamut.quest.noticeKickerVar, high.questId)
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(#ran == 1 and ran[1] == 'low', 'a stale kicker falls back to the held quest')
            assert(player._vars[bahamut.quest.noticeKickerVar] == 0, 'the stale kicker is cleared')
        end)

        -- Lord Errant's notice ends the event outside its own step, so without the
        -- kicker it would take every Know Your Enemy notice.
        it('routes a real GC notice past a held lower-id MSQ quest', function()
            local lordErrant = bahamut.quest.mainScenario.LORD_ERRANT
            local knowYourEnemy = bahamut.quest.grandCompany.immortalFlames.KNOW_YOUR_ENEMY
            assert(lordErrant < knowYourEnemy)
            local p = bahamut.test.walkthrough.start(
                {
                    zoneId = bahamut.zone.HALL_OF_FLAMES,
                    quests = { { id = lordErrant, phase = 0 }, { id = knowYourEnemy, phase = 2 } },
                })
            p.player:seedCharVar('Quest[' .. knowYourEnemy .. ']Prog', 30)
            p.player:seedCharVar('Quest[' .. knowYourEnemy .. ']ScenePending', 1)
            p.player:seedCharVar(bahamut.quest.noticeKickerVar, knowYourEnemy)
            p:trigger(p:seedDirector('AfterQuestWarpDirector'), 'noticeEvent', 5)
                :expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
            p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent_005_03')
            p:advanceEvent():expectSucceeded():expectEnd()
            assert(p.player:getCharVar('Quest[' .. knowYourEnemy .. ']ScenePending') == 0,
                'the kicker played its scene')
            assert(p.player:getCharVar(bahamut.quest.noticeKickerVar) == knowYourEnemy,
                'the scene re-kicks the director under its own quest id')
            p:assertHasQuest(lordErrant):assertHasQuest(knowYourEnemy)
        end)

        it('ignores a kicker declared on another class path', function()
            local low, _, ran, director = mkHolders('SpecAfterWarpKickerOwn')
            local other = Quest:new(claimQuestId())
            other.onNotice = function() ran[#ran + 1] = 'other' end
            other.afterWarpDirector = 'SpecAfterWarpKickerOther'
            local player = mkHolder({ [low.questId] = true, [other.questId] = true })
            player:setCharVar(bahamut.quest.noticeKickerVar, other.questId)
            director.onEventStarted(player, { _actor = 'x' }, 'noticeEvent')
            assert(#ran == 1 and ran[1] == 'low', 'a kicker outside this class path never routes here')
        end)
    end)

    describe('quest.npcLsFlow', function()
        it('resolves a literal pack and a function pack, and reads through msgStep', function()
            local quest = mkQuest(claimQuestId())
            quest.npcLsFlow =
            {
                sender = 42,
                packs =
                {
                    [5] = { 100, 200 },
                    [15] = function(player, activeQuest)
                        return activeQuest:getCounter(0) >= 1 and { 301 } or { 302 }
                    end,
                },
            }

            local player = mkPlayer()
            local owned = mkActiveQuest(5)
            quest.onNpcLS(player, owned, 1, 1)
            assert(owned._calls[1].kind == 'readNpcLsMsg', 'msgStep 1 of 2 leaves the pack open')
            assert(player._calls[1].textId == 100)

            local player2 = mkPlayer()
            local owned2 = mkActiveQuest(15, { [0] = 1 })
            quest.onNpcLS(player2, owned2, 1, 1)
            assert(player2._calls[1].textId == 301,
                'the function pack reads the counter and picks the done-branch pack')

            local player3 = mkPlayer()
            local owned3 = mkActiveQuest(15, { [0] = 0 })
            quest.onNpcLS(player3, owned3, 1, 1)
            assert(player3._calls[1].textId == 302,
                'the function pack falls back to the pending-branch pack')
        end)

        it('an undeclared phase just closes the event', function()
            local quest = mkQuest(claimQuestId())
            quest.npcLsFlow = { sender = 1, packs = { [5] = { 9 } } }
            local player = mkPlayer()
            quest.onNpcLS(player, mkActiveQuest(999), 1, 1)
            assert(#player._calls == 1 and player._calls[1] == 'endEvent')
        end)

        it('a milestone advance runs through quest:transition at the read phase', function()
            local quest = mkQuest(claimQuestId())
            quest.npcLsFlow =
            {
                sender = 1,
                packs = { [7] = { 9 } },
                advances = { [7] = { to = 8, milestone = 'test:milestone' } },
            }
            local owned = mkActiveQuest(7)
            quest.onNpcLS(mkPlayer(), owned, 1, 1)
            assert(#quest._calls == 1 and quest._calls[1].kind == 'transition')
            assert(quest._calls[1].spec.milestone == 'test:milestone'
                and quest._calls[1].spec.prog.from == 7
                and quest._calls[1].spec.prog.to == 8,
                'the milestone advance carries the read phase as prog.from')
        end)

        it('rejects an advance without a milestone', function()
            local quest = mkQuest(claimQuestId())
            local ok = pcall(function()
                quest.npcLsFlow =
                {
                    sender = 1,
                    packs = { [7] = { 9 } },
                    advances = { [7] = { to = 8 } },
                }
            end)
            assert(not ok,
                'every advance moves prog with the journal, so a milestone is required')
        end)

        it('when gates whether an advance fires at all', function()
            local quest = mkQuest(claimQuestId())
            quest.npcLsFlow =
            {
                sender = 1,
                packs = { [7] = { 9 } },
                advances =
                {
                    [7] =
                    {
                        to = 8,
                        milestone = 'gated:advance',
                        when = function(player, activeQuest) return activeQuest:getCounter(0) >= 1 end,
                    },
                },
            }
            local pending = mkActiveQuest(7, { [0] = 0 })
            quest.onNpcLS(mkPlayer(), pending, 1, 1)
            assert(#quest._calls == 0,
                'the advance must not fire while its condition is false')

            local ready = mkActiveQuest(7, { [0] = 1 })
            quest.onNpcLS(mkPlayer(), ready, 1, 1)
            assert(#quest._calls == 1 and quest._calls[1].kind == 'transition',
                'the advance fires once its condition is true')
        end)

        -- The live client answers a pearl read only with fresh event starts,
        -- never an event update, so the read must both advance and close in
        -- one call and a deferred-finish declaration must be rejected.
        it('a milestone advance runs and closes in the same read', function()
            local quest = mkQuest(claimQuestId())
            quest.npcLsFlow =
            {
                sender = 1,
                packs = { [7] = { 9 } },
                advances = { [7] = { to = 8, milestone = 'inline:advance' } },
            }
            local player = mkPlayer()
            local owned = mkActiveQuest(7)
            local kept = quest.onNpcLS(player, owned, 1, 1)
            assert(kept == nil, 'onNpcLS must not ask the command to await a finish')
            assert(quest._calls[1].kind == 'transition'
                and quest._calls[1].spec.milestone == 'inline:advance'
                and quest._calls[1].spec.cause == 'coroutineComplete',
                'the advance runs inside the read on its completing slice')
            assert(findCall(player._calls, 'endEvent') ~= nil,
                'the read closes its own event')
            assert(quest.onNpcLSEventFinish == nil,
                'no deferred-finish hook is ever synthesized')
        end)

        it('rejects a finishGated advance declaration', function()
            local quest = mkQuest(claimQuestId())
            local ok = pcall(function()
                quest.npcLsFlow =
                {
                    sender = 1,
                    packs = { [7] = { 9 } },
                    advances = { [7] = { to = 8, milestone = 'gated:advance', finishGated = true } },
                }
            end)
            assert(not ok, 'finishGated is not a declarable advance field')
        end)

        it('onFirstRead returning false aborts the rest of the read', function()
            local quest = mkQuest(claimQuestId())
            local firstReadRan = false
            quest.npcLsFlow =
            {
                sender = 1,
                packs = { [5] = { 9 } },
                advances = { [5] = { to = 6, milestone = 'never:reached' } },
                onFirstRead = function(player, activeQuest, phase)
                    firstReadRan = true
                    return false
                end,
            }
            local player = mkPlayer()
            local owned = mkActiveQuest(5)
            local result = quest.onNpcLS(player, owned, 1, 1)
            assert(firstReadRan, 'onFirstRead must still run')
            assert(result == nil, 'a false onFirstRead aborts before the keep-open return')
            assert(#quest._calls == 0, 'the advance must not run after an aborted read')
            assert(findCall(player._calls, 'endEvent') == nil,
                'endEvent must not run after an aborted read')
        end)
    end)
end)
