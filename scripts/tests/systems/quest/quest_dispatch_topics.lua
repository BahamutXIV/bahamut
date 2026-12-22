-----------------------------------
-- Spec: Quest Dispatch Talk Topics and Push Gates
-----------------------------------

dofile('scripts/enum/quest_icon.lua')

describe('engine-hook push gates and the talk topic list', function()
    local EVENT_TALK = 1
    local EVENT_PUSH = 2
    local CLASS_DOOR = 1990001
    local CLASS_CLERK = 1990002
    local CLASS_ARCHWAY = 1990003
    local CLASS_BOX = 1990004
    local HOOK_QUEST = 999301

    local saved

    before_each(function()
        bahamut.questDispatch.reset()
        bahamut._currentLoadingFile = nil
        saved =
        {
            callClientFunction = _G.callClientFunction,
            getStaticActor = _G.getStaticActor,
        }
        _G.getStaticActor = function(name) return { staticActor = name } end
    end)

    after_each(function()
        _G.callClientFunction = saved.callClientFunction
        _G.getStaticActor = saved.getStaticActor
        bahamut._currentLoadingFile = nil
    end)

    local function makeOwned(questId)
        return { questId = questId, getPhase = function() return 0 end }
    end

    local function makePlayer(spec)
        spec = spec or {}
        return
        {
            ended = 0,
            level = spec.level or 1,
            _quests = spec.quests or {},
            hasQuest = function(self, questId) return self._quests[questId] ~= nil end,
            getQuest = function(self, questId) return self._quests[questId] end,
            getZoneId = function() return 133 end,
            getEventType = function() return spec.eventType or EVENT_TALK end,
            getCharVar = function() return 0 end,
            endEvent = function(self) self.ended = self.ended + 1 end,
        }
    end

    local function makeNpc(classId)
        return { getActorClassId = function() return classId end }
    end

    -- One held engine-hook quest whose phase 0 declares an armed door, a talk
    -- row with no push gate, and an archway armed only at level 30.
    local function declareHookQuest(fired)
        local quest = Quest:new(HOOK_QUEST)
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    { enpc = CLASS_DOOR,    talk = false, push = true },
                    { enpc = CLASS_CLERK,   talk = true },
                    { enpc = CLASS_ARCHWAY, talk = false, push = function(player) return player.level >= 30 end },
                },
            },
        }
        rawset(quest, 'onPush', function(_player, _owned, npc)
            fired[#fired + 1] = 'push:' .. npc:getActorClassId()
        end)
        rawset(quest, 'onTalk', function(_player, _owned, npc)
            fired[#fired + 1] = 'talk:' .. npc:getActorClassId()
        end)
        return quest
    end

    local function holder(spec)
        spec = spec or {}
        spec.quests = { [HOOK_QUEST] = makeOwned(HOOK_QUEST) }
        return makePlayer(spec)
    end

    local function recordClient(answers)
        local calls = {}
        _G.callClientFunction = function(_player, verb, ...)
            calls[#calls + 1] = { verb = verb, args = { n = select('#', ...), ... } }
            local answer = table.remove(answers, 1)
            if type(answer) == 'table' then
                return unpack(answer)
            end

            return answer
        end
        return calls
    end

    local function registerRecordingTopic(fired, classId, staticActor, passes)
        bahamut.questDispatch.registerTopic(
            {
                actorClassId = classId,
                staticActor = staticActor,
                check = function() return passes ~= false end,
                onTrigger = function(_player, npc)
                    fired[#fired + 1] = 'topic:' .. staticActor .. ':' .. npc:getActorClassId()
                end,
            })
    end

    it('routes a push through the hook only while the row push gate is open', function()
        local fired = {}
        declareHookQuest(fired)

        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH }), makeNpc(CLASS_DOOR), 'Door') == true,
            'an armed push row routes to the quest hook')
        assert(fired[1] == 'push:' .. CLASS_DOOR)

        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH, level = 29 }), makeNpc(CLASS_ARCHWAY), 'Archway') == false,
            'a closed push gate falls through to the actor template')
        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH }), makeNpc(CLASS_CLERK), 'Clerk') == false,
            'a row with no push gate defaults closed, as applyPhaseEnpcs sends it')
        assert(#fired == 1, 'no hook ran for either closed gate')

        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH, level = 30 }), makeNpc(CLASS_ARCHWAY), 'Archway') == true,
            'an open predicate gate routes the push')
        assert(fired[2] == 'push:' .. CLASS_ARCHWAY)

        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_TALK }), makeNpc(CLASS_CLERK), 'Clerk') == true,
            'talk routing ignores the push gate')
        assert(fired[3] == 'talk:' .. CLASS_CLERK)
    end)

    it('gates an alias push on its own row ahead of the class-wide row', function()
        local fired = {}
        local quest = Quest:new(HOOK_QUEST)
        quest.phases =
        {
            [0] =
            {
                enpcs =
                {
                    { enpc = CLASS_BOX, talk = false, push = true },
                    { enpc = CLASS_BOX, talk = false, push = false, uniqueId = 'Box_Sealed' },
                },
            },
        }
        rawset(quest, 'onPush', function(_player, _owned, npc)
            fired[#fired + 1] = 'push:' .. npc:getName()
        end)
        local function box(name)
            return { getActorClassId = function() return CLASS_BOX end, getName = function() return name end }
        end

        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH }), box('Box_Sealed'), 'Box_Sealed') == false,
            'the alias row closes its push even though the class-wide row is armed')
        assert(bahamut.questDispatch.tryRouteEvent(
                holder({ eventType = EVENT_PUSH }), box('Box_Open'), 'Box_Open') == true,
            'an alias without its own row follows the class-wide row')
        assert(#fired == 1 and fired[1] == 'push:Box_Open')
    end)

    it('keeps the single hook route unchanged for a class with no topic', function()
        local fired = {}
        declareHookQuest(fired)
        local calls = recordClient({})

        assert(bahamut.questDispatch.tryRouteEvent(holder(), makeNpc(CLASS_CLERK), 'Clerk') == true)
        assert(#fired == 1 and fired[1] == 'talk:' .. CLASS_CLERK)
        assert(#calls == 0, 'no topic list for a class with no registered topic')
    end)

    it('lists a lone topic so the player can decline it', function()
        local fired = {}
        registerRecordingTopic(fired, CLASS_BOX, 'Trl0l3')
        local calls = recordClient({ { 0, 1 } })

        assert(bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(CLASS_BOX), 'Box') == true)
        assert(#calls == 1 and calls[1].verb == 'switchEvent', 'a lone topic still opens the list')
        local args = calls[1].args
        assert(args[1].staticActor == 'Trl0l3' and args[2] == nil and args[3] == nil and args[4] == nil,
            'the one row is the topic actor')
        assert(args[5] == 1 and args[6] == 1 and args[7] == bahamut.uiText.SELECT_TOPIC_CONVERSATION,
            'one page under ui text 1009')
        assert(#fired == 1 and fired[1] == 'topic:Trl0l3:' .. CLASS_BOX)
    end)

    it('ends the talk when a lone topic is declined', function()
        local fired = {}
        registerRecordingTopic(fired, CLASS_BOX, 'Trl0l3')
        local calls = recordClient({ { -1, 0 } })
        local player = makePlayer()

        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(CLASS_BOX), 'Box') == true)
        assert(#calls == 1 and #fired == 0 and player.ended == 1, 'a quit runs nothing and ends the event')
    end)

    it('falls through when no topic check passes and no quest holds the class', function()
        local fired = {}
        registerRecordingTopic(fired, CLASS_BOX, 'Trl0l3', false)
        local calls = recordClient({})

        assert(bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(CLASS_BOX), 'Box') == false)
        assert(#fired == 0 and #calls == 0)
    end)

    it('lists the held quest then the topic and runs the chosen row', function()
        local fired = {}
        declareHookQuest(fired)
        registerRecordingTopic(fired, CLASS_CLERK, 'Trl0l3')

        local player = holder()
        local calls = recordClient({ { 0, 1 } })
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(CLASS_CLERK), 'Clerk') == true)
        assert(#calls == 1 and calls[1].verb == 'switchEvent', 'two candidates open the topic list')
        local args = calls[1].args
        assert(args.n == 7, 'switchEvent takes four actors, the page, the page count and the text base')
        assert(rawequal(args[1], player:getQuest(HOOK_QUEST)), 'row 1 is the held quest handle')
        assert(args[2].staticActor == 'Trl0l3', 'row 2 is the topic static actor')
        assert(args[3] == nil and args[4] == nil)
        assert(args[5] == 1 and args[6] == 1 and args[7] == 1009,
            'page 1 of 1 under ui text 1009 "Select a topic of conversation."')
        assert(#fired == 1 and fired[1] == 'talk:' .. CLASS_CLERK, 'row 1 runs the quest hook')

        fired = {}
        declareHookQuest(fired)
        registerRecordingTopic(fired, CLASS_CLERK, 'Trl0l3')
        recordClient({ { 0, 2 } })
        assert(bahamut.questDispatch.tryRouteEvent(holder(), makeNpc(CLASS_CLERK), 'Clerk') == true)
        assert(#fired == 1 and fired[1] == 'topic:Trl0l3:' .. CLASS_CLERK, 'row 2 runs the topic')

        fired = {}
        declareHookQuest(fired)
        registerRecordingTopic(fired, CLASS_CLERK, 'Trl0l3')
        player = holder()
        recordClient({ { -1, -3 } })
        assert(bahamut.questDispatch.tryRouteEvent(player, makeNpc(CLASS_CLERK), 'Clerk') == true,
            'a quit is still a handled talk')
        assert(#fired == 0 and player.ended == 1, 'quit ends the event and runs nothing')
    end)

    it('pages five candidates four to a page', function()
        local fired = {}
        for _, name in ipairs({ 'TopicA', 'TopicB', 'TopicC', 'TopicD', 'TopicE' }) do
            registerRecordingTopic(fired, CLASS_BOX, name)
        end

        local calls = recordClient({ { 2, 0 }, { 0, 1 } })
        assert(bahamut.questDispatch.tryRouteEvent(makePlayer(), makeNpc(CLASS_BOX), 'Box') == true)
        assert(#calls == 2)
        local first, second = calls[1].args, calls[2].args
        assert(first[1].staticActor == 'TopicA' and first[4].staticActor == 'TopicD'
            and first[5] == 1 and first[6] == 2,
            'page 1 of 2 carries the first four topics')
        assert(second[1].staticActor == 'TopicE' and second[2] == nil
            and second[5] == 2 and second[6] == 2,
            'page 2 of 2 carries the fifth topic alone')
        assert(#fired == 1 and fired[1] == 'topic:TopicE:' .. CLASS_BOX,
            'row 1 of page 2 is the fifth candidate')
    end)

    it('keeps a quest that declines the list off it but lets it answer alone', function()
        local fired = {}
        local quest = declareHookQuest(fired)
        rawset(quest, 'isTalkTopicOffered', function() return false end)
        registerRecordingTopic(fired, CLASS_CLERK, 'Trl0l3')
        local calls = recordClient({ { 0, 1 } })

        assert(bahamut.questDispatch.tryRouteEvent(holder(), makeNpc(CLASS_CLERK), 'Clerk') == true)
        assert(#calls == 1 and calls[1].args[1].staticActor == 'Trl0l3' and calls[1].args[2] == nil,
            'the declining quest leaves the topic as the lone listed row')
        assert(#fired == 1 and fired[1] == 'topic:Trl0l3:' .. CLASS_CLERK,
            'row 1 runs the topic')

        bahamut.questDispatch.reset()
        fired = {}
        quest = declareHookQuest(fired)
        rawset(quest, 'isTalkTopicOffered', function() return false end)
        registerRecordingTopic(fired, CLASS_CLERK, 'Trl0l3', false)
        assert(bahamut.questDispatch.tryRouteEvent(holder(), makeNpc(CLASS_CLERK), 'Clerk') == true)
        assert(fired[1] == 'talk:' .. CLASS_CLERK, 'with no topic the quest still answers the talk')
    end)

    it('replaces a reloaded topic, rejects a second declarer, and clears by source', function()
        local fired = {}
        bahamut._currentLoadingFile = 'scripts/quests/a.lua'
        registerRecordingTopic(fired, CLASS_BOX, 'Trl0l3')
        registerRecordingTopic(fired, CLASS_BOX, 'Trl0l3')
        assert(#bahamut.questDispatch._topics[CLASS_BOX] == 1, 'a reload of the same file replaces its entry')

        bahamut._currentLoadingFile = 'scripts/quests/b.lua'
        local ok = pcall(registerRecordingTopic, fired, CLASS_BOX, 'Trl0l3')
        assert(not ok, 'a second file may not declare the same class topic')

        bahamut._currentLoadingFile = nil
        assert(bahamut.questDispatch.clearFromSource('scripts/quests/a.lua') == 1)
        assert(bahamut.questDispatch._topics[CLASS_BOX] == nil, 'the reload clear drops the entry')
    end)
end)

describe('Vkorolon inn desk topic list', function()
    local saved

    before_each(function()
        saved =
        {
            callClientFunction = _G.callClientFunction,
            getStaticActor = _G.getStaticActor,
            tryRouteEvent = bahamut.questDispatch.tryRouteEvent,
        }
        _G.getStaticActor = function(name) return { staticActor = name } end
        bahamut.questDispatch.tryRouteEvent = function() return false end
    end)

    after_each(function()
        _G.callClientFunction = saved.callClientFunction
        _G.getStaticActor = saved.getStaticActor
        bahamut.questDispatch.tryRouteEvent = saved.tryRouteEvent
    end)

    local function talk(nav, index)
        local delegated = {}
        _G.callClientFunction = function(_player, verb, _target, _actor, eventName)
            if verb == 'switchEvent' then
                return nav, index
            end

            delegated[#delegated + 1] = eventName
            return 0
        end
        local player = { ended = 0, endEvent = function(self) self.ended = self.ended + 1 end }
        local entity = dofile('scripts/zones/Gridania/npcs/Vkorolon.lua')
        entity.onEventStarted(player, { actorName = 'Vkorolon' })
        return delegated, player
    end

    it('reads the switchEvent row as 1-based and quits on nav -1', function()
        local delegated = talk(0, 1)
        assert(delegated[1] == 'defaultTalkWithInn_Desk', 'row 1 opens the inn desk')

        delegated = talk(0, 2)
        assert(delegated[1] == 'defaultTalkWithVkorolon_001', 'row 2 is small talk')

        local player
        delegated, player = talk(-1, -3)
        assert(#delegated == 0 and player.ended >= 1, 'quit plays nothing and ends the event')
    end)
end)
