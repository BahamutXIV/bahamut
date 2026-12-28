-----------------------------------
-- Dispatch fixture: Gridania
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/journal_marker.lua')

local loadDispatchQuest = bahamut.test.dispatch.loadQuest

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

local callsContain = bahamut.test.msq.entity.callsContain
local callIndex = bahamut.test.msq.handoff.callIndex

local dispatchRows =
{
    {
        name = 'Sundered Skies',
        questPath = 'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Sundered Skies
            -----------------------------------

            dofile('scripts/enum/modifier.lua')
            dofile('scripts/enum/quest_icon.lua')

            local npcRoute = bahamut.test.dispatch.npcRoute

            local function completionFor(quest, zoneId, name, eventName)
                for _, section in ipairs(quest.sections or {}) do
                    local npcs = section[zoneId]
                    if npcs and npcs[name] then
                        local onFinish = npcs[name].onFinish or npcs.onFinish
                        if onFinish and onFinish[eventName] then
                            return onFinish[eventName]
                        end
                    end
                end
            end

            describe('Quest dispatch', function()
                it('holds the talk tutorial until the target tutorial has run once', function()
                    local quest = bahamut.test.dispatch.loadQuest(row)
                    local function sectionFor(started, talked)
                        for _, section in ipairs(quest.sections or {}) do
                            local npcs = section[bahamut.zone.CENTRAL_SHROUD_166]
                            local yda = npcs and npcs['Yda']
                            if yda then
                                local player =
                                {
                                    getQuest = function()
                                        return
                                        {
                                            getCharVar = function(_self, name)
                                                if name:match('TargetTutorialStarted$') then
                                                    return started and 1 or 0
                                                elseif name:match('OpeningTalkDone$') then
                                                    return talked and 1 or 0
                                                end

                                                return 0
                                            end,
                                        }
                                    end,
                                    getCharVar = function() return 0 end,
                                }
                                if section.check(player, 0) then
                                    return yda
                                end
                            end
                        end
                    end

                    local prePush = sectionFor(false, false)
                    assert(prePush and prePush.onPush ~= nil and prePush.onTrigger == nil,
                        'before the target tutorial only the push answers')
                    local preTalk = sectionFor(true, false)
                    assert(preTalk and preTalk.onTrigger ~= nil and preTalk.onPush == nil,
                        'after the target tutorial only the talk answers, so a second push replays nothing')
                    assert(sectionFor(false, true) == nil or sectionFor(false, true).onPush == nil,
                        'a finished talk tutorial must never rearm the opening push')
                end)

                it('owns Yda and Papalymo tutorial completion callbacks', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local yda = npcRoute(quest, bahamut.zone.CENTRAL_SHROUD_166, 'Yda')
                    local papalymo = npcRoute(quest, bahamut.zone.CENTRAL_SHROUD_166, 'Papalymo')
                    assert(yda and yda.onPush and completionFor(
                            quest, bahamut.zone.CENTRAL_SHROUD_166, 'Yda', 'processTtrNomal003'),
                        'Yda push and completion must be quest-owned')
                    assert(papalymo and papalymo.onTrigger and completionFor(
                            quest, bahamut.zone.CENTRAL_SHROUD_166, 'Papalymo', 'processEvent000_2'),
                        'Papalymo completion must be quest-owned')
                end)

                it('owns Tkebbe and the Gridania opener exit', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local tkebbe = npcRoute(quest, bahamut.zone.GRIDANIA, 'Tkebbe')
                    local exit, exitZone = npcRoute(
                        quest, bahamut.zone.GRIDANIA, 'Gridania_Opening_Exit')
                    assert(tkebbe and completionFor(
                            quest, bahamut.zone.GRIDANIA, 'Tkebbe', 'processEvent020_5'),
                        'Tkebbe flag completion must be quest-owned')
                    assert(exit and type(exit.onTrigger) == 'function' and
                        exit.onFinish == nil and exitZone.onFinish == nil,
                        'the exit handoff owns its own single delegated event')
                end)

                it('re-fetches the tutorial quest before the post-yield delegate', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local stale = {}
                    local transition
                    -- The completion the tutorial arms carries the refreshed handle, and the
                    -- engine transition runs on that handle rather than on the definition.
                    local fresh =
                    {
                        transition = function(_self, spec)
                            transition = spec
                            return 'applied'
                        end,
                    }
                    local lookups = 0
                    local calls = {}
                    local callTails = {}
                    local player =
                    {
                        getID = function() return 0x5b2 end,
                        getQuest = function(_self, id)
                            assert(id == bahamut.quest.mainScenario.SUNDERED_SKIES)
                            lookups = lookups + 1
                            return lookups == 1 and stale or fresh
                        end,
                        isDiscipleOfMagic = function() return false end,
                        isDiscipleOfWar = function() return false end,
                        isDiscipleOfHand = function() return false end,
                        isDiscipleOfLand = function() return false end,
                        setMod = function() end,
                        endEvent = function() end,
                        sendUserData = function() end,
                        changeMusic = function() end,
                        changeState = function() end,
                        getZone = function()
                            return { contentFinished = function() end }
                        end,
                    }
                    local oldWaitForSignalOr = _G.waitForSignalOr
                    local oldWait = _G.wait
                    local oldKickEventContinue = _G.kickEventContinue
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldGetWorldMaster = _G.getWorldMaster
                    local oldStartTutorialMode = bahamut.widgets.startTutorial
                    local oldCloseTutorialWidget = bahamut.widgets.closeTutorial
                    local oldTutorialQuestVar = bahamut.instance.gmTutorialQuestVar
                    _G.waitForSignalOr = function() return 'battleComplete' end
                    _G.wait = function(seconds)
                        return coroutine.yield('wait:' .. tostring(seconds))
                    end
                    _G.kickEventContinue = function()
                        return coroutine.yield('kick')
                    end
                    _G.callClientFunction = function(_player, _name, _target, targetQuest, eventName, ...)
                        calls[#calls + 1] = eventName
                        callTails[#callTails + 1] =
                        {
                            quest = targetQuest,
                            count = select('#', ...),
                        }
                        if eventName == 'processEvent020_1' then
                            assert(targetQuest == fresh,
                                'tutorial handoff must use the post-yield quest handle')
                        end
                    end
                    _G.getWorldManager = function()
                        return { changeZone = function() end }
                    end
                    _G.getWorldMaster = function() return {} end
                    bahamut.widgets.startTutorial = function() end
                    bahamut.widgets.closeTutorial = function() end
                    bahamut.instance.gmTutorialQuestVar = nil
                    quest.getProg = function() return 0 end
                    bahamut.quest.clearCompletions(0x5b2)

                    local co = coroutine.create(function()
                        quest.onEventStarted(player, {}, 'noticeEvent')
                    end)
                    local ok, err = coroutine.resume(co)
                    assert(ok, err)
                    while coroutine.status(co) ~= 'dead' do
                        ok, err = coroutine.resume(co)
                        assert(ok, err)
                    end

                    _G.waitForSignalOr = oldWaitForSignalOr
                    _G.wait = oldWait
                    _G.kickEventContinue = oldKickEventContinue
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    _G.getWorldMaster = oldGetWorldMaster
                    bahamut.widgets.startTutorial = oldStartTutorialMode
                    bahamut.widgets.closeTutorial = oldCloseTutorialWidget
                    bahamut.instance.gmTutorialQuestVar = oldTutorialQuestVar
                    assert(transition and transition.prog.from == 0
                        and transition.prog.to == 10
                        and transition.cause == 'coroutineComplete',
                        'tutorial waiter must complete through coroutineComplete transition')
                    assert(lookups >= 5, 'tutorial waiter should refresh after each yield')
                    assert(calls[1] == 'processTtrBtl001'
                        and calls[2] == 'processEvent020_1',
                        'tutorial waiter must retain opening and handoff delegates')
                    assert(callTails[1].quest == stale and callTails[1].count == 3,
                        'Gridania opening battle delegate must keep its nil tail')
                    assert(callTails[2].quest == fresh and callTails[2].count == 3,
                        'Gridania handoff delegate must use the refreshed quest and nil tail')
                end)
            end)
        end,
    },
    {
        name = 'Souls Gone Wild',
        questPath = 'scripts/quests/main_scenario/Gridania/02_Souls_Gone_Wild.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Souls Gone Wild
            -----------------------------------

            describe('Quest dispatch', function()
                it('owns the White Wolf Gate push under the city and Shroud zones', function()
                    local quest = loadDispatchQuest(row)
                    -- One shared route table is registered under both zone keys.
                    for _, zoneId in ipairs({ bahamut.zone.GRIDANIA, bahamut.zone.CENTRAL_SHROUD }) do
                        local sections = bahamut.questDispatch._sections[zoneId]
                        assert(sections and sections.man0g1_gate_trig and
                            #sections.man0g1_gate_trig == 1,
                            'White Wolf Gate must be quest-owned in zone ' .. zoneId)
                        assert(sections.man0g1_gate_trig[1].npc.onPush,
                            'gate route must preserve push handling in zone ' .. zoneId)
                    end

                    assert(bahamut.questDispatch._sections[bahamut.zone.GRIDANIA].man0g1_gate_trig_n155 == nil,
                        'the removed second gate placement must not own a route')
                    local escort = quest.contentAreas and quest.contentAreas.escort
                    assert(escort and escort.path ==
                        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and escort.actor == 'Man0g101'
                        and escort.content == 'SimpleContentMan0g101'
                        and escort.contentZoneId == 150
                        and escort.from == 'currentArea',
                        'escort content area must preserve its named declaration')
                end)

                it('resolves the White Wolf Gate push from the Shroud side of the seam', function()
                    bahamut.questDispatch.reset()
                    loadDispatchQuest(row, { reset = false })

                    -- The gate sits beyond the 206 <-> 150 seam, so the session zone is
                    -- 150 on arrival and after the escort eject.
                    local function playerAt(zoneId, prog)
                        return
                        {
                            hasQuest = function(_self, id) return id == 110006 end,
                            getQuest = function() return {} end,
                            getCharVar = function(_self, name)
                                return name == 'Quest[110006]Prog' and prog or 0
                            end,
                            getZoneId = function() return zoneId end,
                        }
                    end

                    for _, prog in ipairs({ 60, 65 }) do
                        for _, zoneId in ipairs(
                            {
                                bahamut.zone.CENTRAL_SHROUD,
                                bahamut.zone.GRIDANIA,
                                bahamut.zone.GRIDANIA_206,
                            }) do
                            local route = bahamut.questDispatch.findActiveRoute(
                                playerAt(zoneId, prog), 'Man0g1_Gate_Trig')
                            assert(route ~= nil and route.entry.npc.onPush,
                                'the gate push should resolve in zone ' .. zoneId .. ' at prog ' .. prog)
                        end
                    end

                    assert(bahamut.questDispatch.findActiveRoute(
                            playerAt(bahamut.zone.CENTRAL_SHROUD, 50), 'Man0g1_Gate_Trig') == nil,
                        'the gate push must stay closed before phase 60')
                end)

                it('projects objective completion from namespaced Prog', function()
                    local quest = loadDispatchQuest(row)
                    local player =
                    {
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 105 or 0
                        end,
                    }
                    assert(quest.canCompleteQuest(player),
                        'Souls Gone Wild completion must poll Prog only')
                end)

                it('re-fetches the gate quest before starting escort content', function()
                    local quest = loadDispatchQuest(row)
                    local gate = nil
                    for _, section in ipairs(quest.sections or {}) do
                        if section[bahamut.zone.GRIDANIA]
                            and section[bahamut.zone.GRIDANIA]['Man0g1_Gate_Trig'] then
                            gate = section[bahamut.zone.GRIDANIA]['Man0g1_Gate_Trig']
                            break
                        end
                    end

                    assert(gate and gate.onPush, 'gate route must expose onPush')

                    local transition
                    local events = {}
                    local stale =
                    {
                        getPhase = function() return 60 end,
                        setQuestFlag = function()
                            error('gate must not retain the pre-yield quest handle')
                        end,
                    }
                    local owned =
                    {
                        getPhase = function() return 60 end,
                        getQuestFlag = function() return false end,
                        setQuestFlag = function() end,
                        updateENpcs = function() end,
                    }
                    local director = { startDirector = function() end }
                    local area =
                    {
                        getContentDirector = function() return director end,
                    }
                    local player =
                    {
                        currentArea =
                        {
                            createContentArea = function(
                                _self, _player, path, actor, content, directorPath, contentZoneId)
                                assert(path ==
                                    '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent')
                                assert(actor == 'Man0g101')
                                assert(content == 'SimpleContentMan0g101')
                                assert(directorPath == 'Quest/QuestDirectorMan0g101')
                                assert(contentZoneId == 150)
                                return area
                            end,
                        },
                        getQuest = function(_self, id)
                            assert(id == bahamut.quest.mainScenario.SOULS_GONE_WILD)
                            return owned
                        end,
                        addDirector = function() end,
                        setLoginDirector = function() end,
                        endEvent = function() end,
                        kickEvent = function() end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _name, _target, _quest, eventName)
                        events[#events + 1] = eventName
                        return 1
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZoneContent = function() end,
                        }
                    end
                    quest.transition = function(_self, _player, spec)
                        transition = spec
                        return 'applied'
                    end

                    gate.onPush(player, {}, stale)

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager

                    assert(transition and transition.prog.from == 60
                        and transition.prog.to == 65,
                        'accepted gate must transition Prog 60 -> 65')
                    assert(transition.cause == 'coroutineComplete',
                        'accepted gate transition must retain coroutineComplete provenance')
                    assert(events[1] == 'contentsJoinAskInBasaClass'
                        and events[2] == 'processEvent170',
                        'accepted gate must ask, then start escort content')
                end)
            end)

            -- The gate answer and transition share one ordered trace; no delegate
            -- may follow the transition.
            local function driveGateConfirm(quest, answer, run)
                local events = {}
                local calls = {}
                local transitions = {}
                local trace = {}
                local owned =
                {
                    getPhase = function() return 60 end,
                    getCounter = function() return 0 end,
                    getQuestFlag = function() return false end,
                    setQuestFlag = function() end,
                    saveData = function() end,
                    updateENpcs = function() end,
                }
                local player =
                {
                    getID = function() return 0x5a4 end,
                    getQuest = function() return owned end,
                    currentArea =
                    {
                        createContentArea = function()
                            calls[#calls + 1] = 'createContentArea'
                            return
                            {
                                getContentDirector = function()
                                    return { startDirector = function() end }
                                end,
                            }
                        end,
                    },
                    addDirector = function() end,
                    setLoginDirector = function() end,
                    kickEvent = function() calls[#calls + 1] = 'kickEvent' end,
                    endEvent = function() calls[#calls + 1] = 'endEvent' end,
                }
                local npc =
                {
                    getActorClassId = function()
                        return bahamut.enpcClass.GATE_TRIGGER
                    end,
                }

                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                local oldTransition = quest.transition
                _G.callClientFunction = function(_player, _name, _target, _quest, eventName)
                    events[#events + 1] = eventName
                    trace[#trace + 1] = 'delegate:' .. tostring(eventName)
                    return answer
                end
                _G.getWorldManager = function()
                    return
                    {
                        changeZoneContent = function()
                            calls[#calls + 1] = 'changeZoneContent'
                        end,
                    }
                end
                quest.transition = function(_self, _player, spec)
                    transitions[#transitions + 1] = spec
                    trace[#trace + 1] = 'transition'
                    return 'applied'
                end

                run(player, npc, owned)

                quest.transition = oldTransition
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                return events, calls, transitions, trace
            end

            local function containsCall(calls, needle)
                for _, call in ipairs(calls) do
                    if call == needle then
                        return true
                    end
                end

                return false
            end

            describe('Duty confirm gates', function()
                it('starts the escort from the gate route only on an accepted confirm', function()
                    local quest = loadDispatchQuest(row)
                    local gate
                    for _, section in ipairs(quest.sections or {}) do
                        local npcs = section[bahamut.zone.GRIDANIA]
                        if npcs and npcs['Man0g1_Gate_Trig'] then
                            gate = npcs['Man0g1_Gate_Trig']
                            break
                        end
                    end

                    assert(gate and gate.onPush, 'the gate route must expose onPush')

                    local events, calls, transitions, trace = driveGateConfirm(quest, 1,
                        function(player, npc, owned) gate.onPush(player, npc, owned) end)
                    assert(#events == 2 and events[1] == 'contentsJoinAskInBasaClass' and
                        events[2] == 'processEvent170',
                        'an accepted route confirm asks, then plays the duty greeting; got ' ..
                        table.concat(events, ','))
                    assert(#transitions == 1 and transitions[1].prog.to == 65 and
                        containsCall(calls, 'createContentArea'),
                        'an accepted route confirm advances the journal and creates the area')

                    -- The parked-slice rule: startEscortDuty must park on
                    -- processEvent170 before the transition records, and nothing
                    -- may delegate again after the transition.
                    local delegateAt, transitionAt
                    for index, entry in ipairs(trace) do
                        if entry == 'delegate:processEvent170' and delegateAt == nil then
                            delegateAt = index
                        end

                        if entry == 'transition' and transitionAt == nil then
                            transitionAt = index
                        end
                    end

                    assert(delegateAt ~= nil and transitionAt ~= nil and delegateAt < transitionAt,
                        'delegate:processEvent170 must precede the transition, trace: ' ..
                        table.concat(trace, ','))
                    for index = transitionAt + 1, #trace do
                        assert(trace[index]:sub(1, 9) ~= 'delegate:',
                            'no delegate may follow the transition, trace: ' ..
                            table.concat(trace, ','))
                    end

                    local declinedEvents, declinedCalls, declinedTransitions =
                        driveGateConfirm(quest, 0,
                            function(player, npc, owned) gate.onPush(player, npc, owned) end)
                    assert(#declinedEvents == 1 and
                        declinedEvents[1] == 'contentsJoinAskInBasaClass',
                        'a declined route confirm still opens the window and plays nothing else')
                    assert(#declinedTransitions == 0,
                        'a declined route confirm must not advance the journal')
                    assert(not containsCall(declinedCalls, 'createContentArea') and
                        not containsCall(declinedCalls, 'changeZoneContent'),
                        'a declined route confirm must not create the duty area or warp; calls: ' ..
                        table.concat(declinedCalls, ','))
                    assert(containsCall(declinedCalls, 'endEvent'),
                        'a declined route confirm still closes the window')
                end)
            end)

            local function findRoute(quest, zoneId, npcName)
                for _, section in ipairs(quest.sections or {}) do
                    local npcs = section[zoneId]
                    if npcs and npcs[npcName] then
                        return npcs[npcName], npcs, section.check
                    end
                end

                return nil
            end

            describe('City zone declarations', function()
                it('declares every city route on the base zone only', function()
                    local quest = loadDispatchQuest(row)
                    for _, section in ipairs(quest.sections or {}) do
                        assert(section[bahamut.zone.GRIDANIA_206] == nil,
                            'the dispatch city fallback serves zone 206; declare zone 155 only')
                    end
                end)
            end)

            -- Some actors (Opyltyl, Willelda, Burchard, Nuala) hold different routes at
            -- different Seqs across separate sections, so a lookup keyed on prog is
            -- needed to reach the section that owns a given Seq's line.
            local function findRouteAtProg(quest, zoneId, npcName, prog)
                for _, section in ipairs(quest.sections or {}) do
                    if section.check(nil, prog) then
                        local npcs = section[zoneId]
                        if npcs and npcs[npcName] then
                            -- A marked route wraps its action beside onSpawnGraphic.
                            local route = npcs[npcName]
                            return route.onSpawnGraphic and type(route.onTrigger) == 'table' and route.onTrigger or route, npcs
                        end
                    end
                end

                return nil
            end

            -- An alias-group member name (Miounne_MasterPast_2, Man0g1_Soileine_Echo, ...)
            -- is not a literal section key, so its route is read back through the
            -- dispatch registry the alias expansion actually wrote, at the Seq that
            -- registration's own check answers.
            local function findDispatchRouteAtProg(zoneId, npcName, prog)
                local byNpc = bahamut.questDispatch._sections[zoneId]
                local bucket = byNpc and byNpc[bahamut.npc.foldActorName(npcName)]
                if not bucket then
                    return nil
                end

                for _, entry in ipairs(bucket) do
                    if entry.section.check(nil, prog) then
                        return entry.npc
                    end
                end

                return nil
            end

            describe('Seq 15 guild-hall crowd', function()
                it('registers the errand crowd on the base city zone', function()
                    local quest = loadDispatchQuest(row)
                    local yda155, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Yda_Echo')
                    assert(yda155 ~= nil, 'Man0g1_Yda_Echo must be quest-owned')
                    assert(yda155.id == 'processEvent130_4',
                        'Man0g1_Yda_Echo must delegate processEvent130_4')
                    -- Man0g1_Hetzkin is a declared alias group (quest.npcAliases) covering
                    -- the Fane and Echo placements, so this is the literal section key.
                    assert(findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Hetzkin') ~= nil,
                        'Man0g1_Hetzkin must share the same crowd section')

                    assert(check(nil, 15) == true and check(nil, 14) == false
                        and check(nil, 40) == false,
                        'the errand-crowd section must only match Seq 15')
                end)

                it('Soileine and her echo step the conjurer errand through its three counter states', function()
                    local quest = loadDispatchQuest(row)
                    local soileine = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Soileine')
                    assert(soileine and soileine.onTrigger, 'Man0g1_Soileine must expose onTrigger')
                    -- Man0g1_Soileine_Echo is an alias-group member rather than a literal
                    -- key; its route is read back through dispatch and must be the same
                    -- handler table Man0g1_Soileine registered.
                    local soileineEcho = findDispatchRouteAtProg(
                        bahamut.zone.GRIDANIA, 'Man0g1_Soileine_Echo', 15)
                    assert(soileineEcho and soileineEcho.onTrigger, 'Man0g1_Soileine_Echo must expose onTrigger')

                    local function ownedAt(step)
                        return { getCounter = function() return step end }
                    end

                    assert(soileine.onTrigger(nil, nil, ownedAt(0)).id == 'processEvent125',
                        'a fresh conjurer errand opens processEvent125')
                    assert(soileine.onTrigger(nil, nil, ownedAt(1)).id == 'processEvent125_2',
                        'a stepped conjurer errand plays processEvent125_2')
                    assert(soileine.onTrigger(nil, nil, ownedAt(2)).id == 'processEvent125_2',
                        'the second conjurer step also plays processEvent125_2')
                    assert(soileineEcho.onTrigger(nil, nil, ownedAt(0)).id == 'processEvent125',
                        'the echo placement mirrors the same errand talk')
                end)

                it('conjurer door pushes only once armed, then advances the errand and warps into zone 206', function()
                    local quest = loadDispatchQuest(row)
                    local door = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Cnj_Trig')
                    assert(door and door.onPush, 'Man0g1_Cnj_Trig must expose onPush')
                    local secondDoor = findDispatchRouteAtProg(bahamut.zone.GRIDANIA, 'Man0g1_Cnj_Trig_2', 15)
                    assert(secondDoor and secondDoor.onPush == door.onPush,
                        'Man0g1_Cnj_Trig_2 must share the conjurer door onPush route')

                    local counter = 0
                    local owned =
                    {
                        getCounter = function() return counter end,
                        incrementCounter = function(_self, _idx, amount) counter = counter + amount end,
                    }
                    local events = {}
                    local endCalls = 0
                    local player = { endEvent = function() endCalls = endCalls + 1 end }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local warp
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warp = { zoneId = zoneId, areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end

                    door.onPush(player, nil, owned)
                    assert(#events == 0 and warp == nil and counter == 0,
                        'an unarmed push must not open the door or move the errand')

                    counter = 1
                    door.onPush(player, nil, owned)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager

                    assert(events[1] == 'processEvent130',
                        'the armed push must delegate processEvent130')
                    assert(counter == 2, 'the armed push must advance the conjurer counter')
                    assert(endCalls == 1, 'the armed push must close its own event window')
                    assert(warp and warp.zoneId == bahamut.zone.GRIDANIA_206
                        and warp.areaType == 'PrivateAreaMasterPast' and warp.idx == 0
                        and warp.x == -353.050 and warp.y == 6.250
                        and warp.z == -1697.390 and warp.rot == 0.774,
                        'the armed push must warp to -353.05,6.25,-1697.39,0.774 in zone 206')
                end)
            end)

            describe('Seq 15 Swethyna echo', function()
                local function swethynaRoute()
                    local quest = loadDispatchQuest(row)
                    local route, npcs = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Swethyna_Echo')
                    assert(route and route.onTrigger, 'Man0g1_Swethyna_Echo must expose onTrigger')
                    assert(npcs.onFinish, 'the Seq 15 crowd section must carry onFinish handlers')
                    return route, npcs.onFinish
                end

                local function ownedWith(conjurer, leatherwork)
                    local counters = { [0] = leatherwork, [1] = conjurer }
                    local lsCalls = 0
                    return
                    {
                        getCounter = function(_self, idx) return counters[idx] end,
                        incrementCounter = function(_self, idx, amount) counters[idx] = counters[idx] + amount end,
                        setCounter = function(_self, idx, value) counters[idx] = value end,
                        newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                        getLsCalls = function() return lsCalls end,
                    }
                end

                it('plays 135 or 136 once the conjurer counter reaches 2', function()
                    local route = swethynaRoute()
                    assert(route.onTrigger(nil, nil, ownedWith(1, 0)) == nil,
                        'the echo report waits for the conjurer counter to reach 2')
                    assert(route.onTrigger(nil, nil, ownedWith(2, 0)).id == 'processEvent135',
                        'conjurer-first plays processEvent135')
                    assert(route.onTrigger(nil, nil, ownedWith(2, 1)).id == 'processEvent136',
                        'leatherwork-first plays processEvent136')
                    assert(route.onTrigger(nil, nil, ownedWith(3, 0)).id == 'processEvent135',
                        'a finished conjurer-first echo replays processEvent135 so its finish leaves the echo')
                    assert(route.onTrigger(nil, nil, ownedWith(3, 1)).id == 'processEvent136',
                        'a finished leatherwork-first echo replays processEvent136 so its finish leaves the echo')
                end)

                local function finishWith(eventName, conjurer)
                    local _, onFinish = swethynaRoute()
                    local owned = ownedWith(conjurer, eventName == 'processEvent135' and 0 or 1)
                    local warp
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warp = { zoneId = zoneId, areaType = areaType, idx = idx, floor = floor, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end

                    onFinish[eventName](nil, nil, owned)
                    _G.getWorldManager = oldGetWorldManager

                    assert(warp and warp.zoneId == bahamut.zone.GRIDANIA_206 and warp.areaType == nil
                        and warp.idx == 0 and warp.floor == 15
                        and warp.x == -350.000 and warp.y == 6.250
                        and warp.z == -1690.000 and warp.rot == -2.400,
                        eventName .. ' must warp to -350,6.25,-1690,-2.4 in public zone 206')
                    return owned
                end

                for _, eventName in ipairs({ 'processEvent135', 'processEvent136' }) do
                    it(eventName .. ' steps the counter and warps to public zone 206', function()
                        local owned = finishWith(eventName, 2)
                        assert(owned:getCounter(1) == 3, 'the conjurer counter must step to 3')
                        local expectedLs = eventName == 'processEvent136' and 1 or 0
                        assert(owned:getLsCalls() == expectedLs,
                            eventName .. ' must arm the pearl message exactly when the leatherwork errand is already done')
                    end)

                    it(eventName .. ' replayed at counter 3 only warps', function()
                        local owned = finishWith(eventName, 3)
                        assert(owned:getCounter(1) == 3, eventName .. ' replay must not step the conjurer counter')
                        assert(owned:getLsCalls() == 0, eventName .. ' replay must not re-arm the pearl message')
                    end)
                end
            end)

            describe('Seq 70-72 stump duty', function()
                local function captureWarp(warpMethodName)
                    local calls = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local events = {}
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            [warpMethodName] = function(_self, ...)
                                calls[#calls + 1] = { ... }
                            end,
                        }
                    end
                    return events, calls, function()
                        _G.callClientFunction = oldCallClientFunction
                        _G.getWorldManager = oldGetWorldManager
                    end
                end

                it('the stump trigger enters its private area only on an applied transition', function()
                    local quest = loadDispatchQuest(row)
                    local trigger, _, check = findRoute(quest, bahamut.zone.CENTRAL_SHROUD, 'Man0g1_Stump_Trig')
                    assert(trigger and trigger.onPush, 'Man0g1_Stump_Trig must expose onPush')
                    assert(check(nil, 70) == true and check(nil, 71) == false,
                        'the stump-entry section must only match Seq 70')

                    local events, calls, restore = captureWarp('warpToPrivateArea')
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        -- The beat's prog.from reads Prog directly before the mocked
                        -- transition below ever runs.
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 70 or 0
                        end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }
                    local oldTransition = quest.transition
                    local transition
                    quest.transition = function(_self, _player, spec)
                        transition = spec
                        return 'applied'
                    end

                    trigger.onPush(player, nil, nil)
                    restore()
                    quest.transition = oldTransition

                    assert(events[1] == 'processEvent181',
                        'the stump trigger must delegate processEvent181')
                    assert(endCalls == 1, 'the stump trigger must close its event before warping')
                    assert(transition and transition.prog.to == 71
                        and transition.cause == 'coroutineComplete',
                        'the stump entry must advance prog to 71 with coroutineComplete provenance')
                    local warp = calls[1]
                    assert(warp and warp[2] == 'PrivateAreaMasterPast' and warp[3] == 1
                        and warp[4] == -756.77 and warp[5] == 22.77
                        and warp[6] == -1092.33 and warp[7] == 2.4,
                        'the stump trigger must warp to -756.77,22.77,-1092.33,2.4 in area 1')
                end)

                it('the stump exit trigger leaves for the Gridania field only on an applied transition', function()
                    local quest = loadDispatchQuest(row)
                    local trigger, _, check = findRoute(quest, bahamut.zone.CENTRAL_SHROUD, 'Man0g1_Stump_Exit_Trig')
                    assert(trigger and trigger.onPush, 'Man0g1_Stump_Exit_Trig must expose onPush')
                    assert(check(nil, 71) == true and check(nil, 70) == false,
                        'the stump-exit section must only match Seq 71')

                    local events, calls, restore = captureWarp('changeZone')
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 71 or 0
                        end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }
                    local oldTransition = quest.transition
                    local transition
                    quest.transition = function(_self, _player, spec)
                        transition = spec
                        return 'applied'
                    end

                    trigger.onPush(player, nil, nil)
                    restore()
                    quest.transition = oldTransition

                    assert(events[1] == 'processEvent182',
                        'the stump exit trigger must delegate processEvent182')
                    assert(endCalls == 1, 'the stump exit trigger must close its event before warping')
                    assert(transition and transition.prog.to == 72
                        and transition.cause == 'coroutineComplete',
                        'the stump exit must advance prog to 72 with coroutineComplete provenance')
                    local warp = calls[1]
                    assert(warp and warp[2] == nil and warp[3] == 0 and warp[4] == 15
                        and warp[5] == -185 and warp[6] == 6 and warp[7] == -962
                        and warp[8] == -3 and warp[9] == bahamut.zone.GRIDANIA,
                        'the stump exit trigger must warp to -185,6,-962,-3 in zone 155')
                end)

                it('the Botanists\' guild push grants gil inside the window, then reports the return', function()
                    local quest = loadDispatchQuest(row)
                    local trigger, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Btn_Trig')
                    assert(trigger and trigger.onPush, 'Man0g1_Btn_Trig must expose onPush')
                    assert(check(nil, 72) == true and check(nil, 71) == false,
                        'the Botanists-return section must only match Seq 72')

                    local events = {}
                    local endCalls, lsCalls = 0, 0
                    local granted, transition
                    local owned =
                    {
                        getPhase = function() return 72 end,
                        newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 72 or 0
                        end,
                        getQuest = function() return owned end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldQuestReward = bahamut.questReward.grant
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    bahamut.questReward.grant = function(_player, reward) granted = reward end
                    quest.transition = function(_self, _player, spec)
                        transition = spec
                        return 'applied'
                    end

                    trigger.onPush(player, nil, owned)

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldQuestReward
                    quest.transition = oldTransition

                    assert(events[1] == 'processEvent185',
                        'the Botanists push must delegate processEvent185')
                    assert(granted and granted.gil == 3000,
                        'the Botanists push must grant 3000 gil')
                    assert(endCalls == 1, 'the Botanists push must close its own event window')
                    assert(lsCalls == 1, 'the Botanists push must arm the next linkshell pack')
                    assert(transition and transition.prog.to == 75
                        and transition.cause == 'coroutineComplete',
                        'the Botanists push must advance the journal to 75 with coroutineComplete provenance')
                end)
            end)

            describe('Seq 0 Miounne arrival', function()
                it('registers Miounne and advances Prog 0 -> 5 on an applied transition', function()
                    local quest = loadDispatchQuest(row)
                    local route, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Miounne')
                    assert(route and route.onTrigger, 'Miounne must expose onTrigger')
                    assert(check(nil, 0) == true and check(nil, 5) == false,
                        'the arrival section must only match Seq 0')

                    local events = {}
                    local endCalls, lsCalls, updateCalls = 0, 0, 0
                    local owned =
                    {
                        newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                        updateENpcs = function() updateCalls = updateCalls + 1 end,
                    }
                    local director = { startDirector = function() end }
                    local kicked
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getZone = function() return { createDirector = function() return director end } end,
                        addDirector = function() end,
                        setLoginDirector = function() end,
                        setCharVar = function() end,
                        kickEvent = function(_self, _director, name) kicked = name end,
                        getPos = function() return { [0] = 1, [1] = 2, [2] = 3, [3] = 4 } end,
                        getQuest = function() return owned end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    local warp
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warp = { zoneId = zoneId, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    quest.transition = function(_self, _player, spec)
                        assert(spec.prog.to == 5, 'the arrival beat must advance Prog to 5')
                        return 'applied'
                    end

                    route.onTrigger(player, nil, owned)

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager

                    assert(events[1] == 'processEvent110',
                        'the arrival beat must delegate processEvent110')
                    assert(lsCalls == 1, 'the arrival beat must arm the first linkshell pack')
                    assert(endCalls == 1, 'the arrival beat must close its own event window')
                    assert(kicked == 'noticeEvent', 'the arrival beat must kick the warp director')
                    assert(updateCalls == 1, 'the arrival beat must refresh enpcs before the warp')
                    assert(warp and warp.zoneId == bahamut.zone.GRIDANIA
                        and warp.x == 1.000 and warp.y == 2.000 and warp.z == 3.000 and warp.rot == 4.000,
                        'the arrival beat must warp back to public Gridania at the player\'s own position')
                end)

                it('closes the event without warping when the transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Miounne')

                    local endCalls = 0
                    local owned = { newNpcLsMsg = function() end }
                    local player = { endEvent = function() endCalls = endCalls + 1 end }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    quest.transition = function() return 'replayed' end

                    route.onTrigger(player, nil, owned)

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction

                    assert(endCalls == 1,
                        'a replayed arrival transition must still close the event window')
                end)
            end)

            describe('Seq 50 dance drill', function()
                local function ownedWithFlags(flags)
                    return
                    {
                        getQuestFlag = function(_self, bit) return flags[bit] == true end,
                        setQuestFlag = function(_self, bit, value) flags[bit] = value end,
                    }
                end

                it('answers each kid\'s talk with the pre- or post-dance line', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Aunillie_Drill')
                    assert(route and route.onTrigger and route.onEmote,
                        'Man0g1_Aunillie_Drill must expose onTrigger and onEmote')

                    local player = { getQuest = function() return ownedWithFlags({}) end }
                    assert(route.onTrigger(player).id == 'processEvent140_1',
                        'an undanced Aunillie must offer processEvent140_1')

                    local dancedPlayer = { getQuest = function() return ownedWithFlags({ [1] = true }) end }
                    assert(route.onTrigger(dancedPlayer).id == 'processEvent141_1',
                        'a danced Aunillie must answer processEvent141_1')

                    local fufucha = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Fufucha_Drill')
                    assert(fufucha and fufucha.id == 'processEvent140_10',
                        'Fufucha always offers processEvent140_10, danced or not')
                end)

                it('the emote plays, sets the flag, and only warps out once all six are danced', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Ryd_Drill')

                    local flags = { [1] = true, [2] = true, [3] = true, [4] = true, [6] = true } -- Ryd (5) still owed
                    local owned = ownedWithFlags(flags)
                    local emoted
                    local endCalls, updateCalls = 0, 0
                    local player =
                    {
                        getQuest = function() return owned end,
                        doEmote = function(_self, actorId, animId, descId)
                            emoted = { actorId = actorId, animId = animId, descId = descId }
                        end,
                        endEvent = function() endCalls = endCalls + 1 end,
                    }
                    owned.updateENpcs = function() updateCalls = updateCalls + 1 end
                    local npc = { actorId = 42 }

                    local events = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldWait = _G.wait
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.wait = function() end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function(_self, _player, areaType, idx, x, y, z, rot)
                                warped = { areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onEmote(player, npc, owned)

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.wait = oldWait
                    _G.callClientFunction = oldCallClientFunction

                    assert(emoted and emoted.actorId == 42 and emoted.animId == 1 and emoted.descId == 21001,
                        'Ryd\'s emote must play anim 1 / desc 21001 on the acting player')
                    assert(events[1] == 'processEvent142_5',
                        'the first-time emote must confirm processEvent142_5')
                    assert(flags[5] == true, 'Ryd\'s own DancedWithKid flag must be set')
                    assert(events[2] == 'processEvent150',
                        'completing the last kid must play the drill-finished scene')
                    assert(transitioned and transitioned.prog.from == 50 and transitioned.prog.to == 55,
                        'completing the drill must advance Prog 50 -> 55')
                    assert(endCalls == 1, 'the completing emote must close its own event window')
                    assert(warped and warped.idx == 2 and warped.x == -231.474 and warped.y == 12.000
                        and warped.z == -1500.860 and warped.rot == 0.730,
                        'the completing emote must warp into private area 2')
                    assert(updateCalls == 1,
                        'the completing emote must refresh enpcs once via the range-form advance itself')
                end)

                it('a mid-drill emote re-confirms the flag and refreshes enpcs without warping', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Powle_Drill')

                    local flags = {}
                    local owned = ownedWithFlags(flags)
                    local updateCalls, endCalls = 0, 0
                    owned.updateENpcs = function() updateCalls = updateCalls + 1 end
                    local player =
                    {
                        getQuest = function() return owned end,
                        doEmote = function() end,
                        endEvent = function() endCalls = endCalls + 1 end,
                    }

                    local events = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldWait = _G.wait
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    _G.wait = function() end

                    route.onEmote(player, { actorId = 1 }, owned)

                    _G.wait = oldWait
                    _G.callClientFunction = oldCallClientFunction

                    assert(#events == 1 and events[1] == 'processEvent142_4',
                        'an unfinished mask must not play the drill-complete scene')
                    assert(flags[4] == true, 'Powle\'s own flag must still be set')
                    assert(endCalls == 1 and updateCalls == 1,
                        'an unfinished mask must close its window and refresh enpcs directly')
                end)
            end)

            describe('Seq 55 post-drill chat', function()
                it('the six kids answer with one of the two small-talk lines, and Fufucha keeps her own', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Elyn_Chat')
                    assert(route and route.onTrigger, 'Man0g1_Elyn_Chat must expose onTrigger')

                    local seen = {}
                    for _ = 1, 20 do
                        seen[route.onTrigger(nil).id] = true
                    end

                    assert(seen.processEvent150_3 and seen.processEvent150_4,
                        'the shared small talk must answer with both processEvent150_3 and processEvent150_4')

                    local fufucha = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Fufucha_Chat')
                    assert(fufucha and fufucha.id == 'processEvent150_2',
                        'Fufucha keeps her own line rather than the shared small talk')
                end)

                it('the kids trigger delegates, advances Prog 55 -> 60, and warps to zone 206 only when applied', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Kids_Trig')
                    assert(route and route.onPush, 'Man0g1_Kids_Trig must expose onPush')

                    local events = {}
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warped = { zoneId = zoneId, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onPush(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent160',
                        'the kids trigger must delegate processEvent160')
                    assert(endCalls == 1, 'the kids trigger must close its own event window')
                    assert(transitioned and transitioned.prog.from == 55 and transitioned.prog.to == 60,
                        'the kids trigger must advance Prog 55 -> 60')
                    assert(warped and warped.zoneId == bahamut.zone.GRIDANIA_206
                        and warped.x == -209.817 and warped.y == 18.000
                        and warped.z == -1477.372 and warped.rot == 1.400,
                        'the kids trigger must warp to -209.817,18,-1477.372,1.4 in zone 206')
                end)

                it('does not warp when the Prog 55 -> 60 transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Kids_Trig')

                    local warpCalled = false
                    local player = { endEvent = function() end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return { changeZone = function() warpCalled = true end }
                    end
                    quest.transition = function() return 'replayed' end

                    route.onPush(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(not warpCalled,
                        'a replayed kids-trigger transition must not warp the player')
                end)
            end)

            describe('Seq 90 Pa3 crowd', function()
                it('registers the Pa3 crowd on the base city zone and only matches Seq 90', function()
                    local quest = loadDispatchQuest(row)
                    local route, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa3_Tkebbe')
                    assert(route ~= nil, 'Man0g1_Pa3_Tkebbe must be quest-owned')
                    assert(route.id == 'processEvent200_3',
                        'Man0g1_Pa3_Tkebbe must delegate processEvent200_3')
                    assert(check(nil, 90) == true and check(nil, 85) == false
                        and check(nil, 95) == false,
                        'the Pa3 crowd section must only match Seq 90')

                    local expected =
                    {
                        Man0g1_Pa3_Cecilia = 'processEvent200_8',
                        Man0g1_Pa3_Farrimond = 'processEvent200_4',
                        Man0g1_Pa3_Helbhanth = 'processEvent200_10',
                        Man0g1_Pa3_Jijimaya = 'processEvent200_6',
                        Man0g1_Pa3_Langloisiert = 'processEvent200_7',
                        Man0g1_Pa3_Mansel = 'processEvent200_5',
                        Man0g1_Pa3_Nuala = 'processEvent200_2',
                        Man0g1_Pa3_Pasdevillet = 'processEvent200_11',
                        Man0g1_Pa3_Turstin = 'processEvent200_9',
                    }
                    for name, eventName in pairs(expected) do
                        local scene = findRoute(quest, bahamut.zone.GRIDANIA, name)
                        assert(scene and scene.id == eventName,
                            name .. ' must delegate ' .. eventName)
                    end
                end)

                it('Burchard resumes his own coroutine before advancing Prog 90 -> 95 and warping to Pa4', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa3_Burchard')
                    assert(route and route.onTrigger, 'Man0g1_Pa3_Burchard must expose onTrigger')

                    local events = {}
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function(_self, _player, areaType, idx, x, y, z, rot)
                                warped = { areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent210',
                        'Burchard\'s Pa3 talk must delegate processEvent210')
                    assert(transitioned and transitioned.prog.from == 90 and transitioned.prog.to == 95
                        and transitioned.cause == 'coroutineComplete',
                        'Burchard\'s Pa3 talk must advance Prog 90 -> 95 with coroutineComplete provenance')
                    assert(endCalls == 1, 'Burchard\'s Pa3 talk must close its own event window')
                    assert(warped and warped.idx == 4 and warped.x == 177.000 and warped.y == 27.500
                        and warped.z == -1581.000 and warped.rot == 1.600,
                        'Burchard\'s Pa3 talk must warp into Pa4 at 177.0,27.5,-1581.0,1.6')
                end)

                it('the marked public Burchard re-enters the Pa3 scene after a relog', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Burchard', 90)
                    assert(route and route.onTrigger, 'public Burchard must answer at Seq 90')
                    assert(route ~= findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Burchard', 85),
                        'the Seq 90 resume must not reuse the Seq 85 offer')

                    local endCalls = 0
                    local moved
                    local player = { endEvent = function() endCalls = endCalls + 1 end }
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, area, level, _spawnType, x, y, z, _rot, zoneId)
                                moved = { area = area, level = level, x = x, y = y, z = z, zoneId = zoneId }
                            end,
                        }
                    end

                    route.onTrigger(player, nil, {})
                    _G.getWorldManager = oldGetWorldManager

                    assert(endCalls == 1, 'the resume must close the event window')
                    assert(moved and moved.area == 'PrivateAreaMasterPast' and moved.level == 3
                        and moved.zoneId == bahamut.zone.GRIDANIA_206,
                        'the resume must warp into the Pa3 private area')

                    local nuala = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Nuala', 95)
                    assert(nuala and nuala.onTrigger, 'public Nuala must answer at Seq 95')
                end)

                it('does not warp when the Prog 90 -> 95 transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa3_Burchard')

                    local warpCalled = false
                    local endCalls = 0
                    local player = { endEvent = function() endCalls = endCalls + 1 end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return { warpToPrivateArea = function() warpCalled = true end }
                    end
                    quest.transition = function() return 'replayed' end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(not warpCalled,
                        'a replayed Pa3 Burchard transition must not warp the player')
                    assert(endCalls == 1,
                        'a replayed Pa3 Burchard transition must still close the event window')
                end)
            end)

            describe('Seq 95 Pa4 crowd', function()
                it('registers the Pa4 crowd on the base city zone and only matches Seq 95', function()
                    local quest = loadDispatchQuest(row)
                    local route, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa4_Tkebbe')
                    assert(route ~= nil, 'Man0g1_Pa4_Tkebbe must be quest-owned')
                    assert(route.id == 'processEvent200_3',
                        'Man0g1_Pa4_Tkebbe must delegate processEvent200_3')
                    assert(check(nil, 95) == true and check(nil, 90) == false
                        and check(nil, 100) == false,
                        'the Pa4 crowd section must only match Seq 95')

                    local expected =
                    {
                        Man0g1_Pa4_Burchard = 'processEvent210_2',
                        Man0g1_Pa4_Cecilia = 'processEvent200_8',
                        Man0g1_Pa4_Farrimond = 'processEvent200_4',
                        Man0g1_Pa4_Jijimaya = 'processEvent200_6',
                        Man0g1_Pa4_Mansel = 'processEvent200_5',
                    }
                    for name, eventName in pairs(expected) do
                        local scene = findRoute(quest, bahamut.zone.GRIDANIA, name)
                        assert(scene and scene.id == eventName,
                            name .. ' must delegate ' .. eventName)
                    end
                end)

                it('Nuala closes the passage, arms the linkshell, and warps only once her transition applies', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa4_Nuala')
                    assert(route and route.onTrigger, 'Man0g1_Pa4_Nuala must expose onTrigger')

                    local events = {}
                    local endCalls, lsCalls = 0, 0
                    local owned =
                    {
                        newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                        updateENpcs = function() end,
                    }
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getQuest = function() return owned end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warped = { zoneId = zoneId, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, owned)

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent220',
                        'Nuala\'s Pa4 talk must delegate processEvent220')
                    assert(endCalls == 1, 'Nuala\'s Pa4 talk must close its own event window before the ls arm')
                    assert(lsCalls == 1, 'Nuala\'s Pa4 talk must arm the next linkshell pack')
                    assert(transitioned and transitioned.prog.from == 95 and transitioned.prog.to == 100
                        and transitioned.cause == 'coroutineComplete',
                        'Nuala\'s Pa4 talk must advance Prog 95 -> 100 with coroutineComplete provenance')
                    assert(warped and warped.zoneId == bahamut.zone.GRIDANIA_206
                        and warped.x == 176.130 and warped.y == 27.500
                        and warped.z == -1581.840 and warped.rot == -1.000,
                        'Nuala\'s Pa4 talk must warp to 176.13,27.5,-1581.84,-1.0 in zone 206')
                end)

                it('does not warp when the Prog 95 -> 100 transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Man0g1_Pa4_Nuala')

                    local warpCalled = false
                    local owned = { newNpcLsMsg = function() end }
                    local player = { endEvent = function() end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return { changeZone = function() warpCalled = true end }
                    end
                    quest.transition = function() return 'replayed' end

                    route.onTrigger(player, nil, owned)

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(not warpCalled,
                        'a replayed Pa4 Nuala transition must not warp the player')
                end)
            end)

            describe('Seq 0 arrival crowd', function()
                it('routes each arrival flavour NPC to its own delegate, and only at Seq 0', function()
                    local quest = loadDispatchQuest(row)
                    local expected =
                    {
                        Amiable_Adventurer = 'processEvent100_3',
                        Beaming_Adventurer = 'processEvent100_6',
                        Morose_Merchant = 'processEvent100_2',
                        Narrow_Eyed_Adventurer = 'processEvent100_7',
                        Unconcerned_Passerby = 'processEvent100_9',
                        Well_Bundled_Adventurer = 'processEvent100_4',
                        Wispily_Whiskered_Woodworker = 'processEvent100_8',
                    }
                    for name, eventName in pairs(expected) do
                        local route, _, check = findRoute(quest, bahamut.zone.GRIDANIA, name)
                        assert(route and route.id == eventName, name .. ' must delegate ' .. eventName)
                        assert(check(nil, 0) == true and check(nil, 5) == false,
                            name .. ' must only route at Seq 0')
                    end
                end)
            end)

            describe('Seq 15 Hereward errand', function()
                it('routes only at Seq 15', function()
                    local quest = loadDispatchQuest(row)
                    local route, _, check = findRoute(quest, bahamut.zone.GRIDANIA, 'Hereward')
                    assert(route and route.onTrigger, 'Hereward must expose onTrigger')
                    assert(check(nil, 15) == true and check(nil, 14) == false,
                        'Hereward must only route at Seq 15')
                end)

                it('steps the leatherwork counter and arms the guild-errand close once both counters clear', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRoute(quest, bahamut.zone.GRIDANIA, 'Hereward')

                    local events = {}
                    local function ownedWith(counters, lsFrom)
                        local updateCalls = 0
                        local lsCalls = 0
                        local owned
                        owned =
                        {
                            getCounter = function(_self, idx) return counters[idx] or 0 end,
                            incrementCounter = function(_self, idx, amount) counters[idx] = (counters[idx] or 0) + amount end,
                            getNpcLsFrom = function() return lsFrom or 0 end,
                            newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                            updateENpcs = function()
                                updateCalls = updateCalls + 1
                                events[#events + 1] = 'updateENpcs'
                            end,
                            getUpdateCalls = function() return updateCalls end,
                            getLsCalls = function() return lsCalls end,
                        }
                        return owned
                    end
                    local granted
                    local oldCallClientFunction = _G.callClientFunction
                    local oldQuestReward = bahamut.questReward.grant
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    bahamut.questReward.grant = function(_player, reward) granted = reward end

                    local fresh = ownedWith({ [0] = 0, [1] = 0 })
                    route.onTrigger(nil, nil, fresh)
                    assert(events[1] == 'processEvent120' and granted and granted.gil == 2000,
                        'a fresh leatherwork errand opens processEvent120 and grants 2000 gil')
                    assert(fresh:getCounter(0) == 1, 'the leatherwork counter must advance')
                    assert(fresh:getUpdateCalls() == 1,
                        'the leatherworkStep==0 branch must refresh enpcs after its delegate')

                    events = {}
                    granted = nil
                    local conjurerFirst = ownedWith({ [0] = 0, [1] = 3 })
                    route.onTrigger(nil, nil, conjurerFirst)
                    assert(#events == 3 and events[1] == 'processEvent120' and events[2] == 'processEvent123'
                        and events[3] == 'updateENpcs',
                        'the first Hereward talk after the conjurer errand closes the guild errands and refreshes last')
                    assert(granted and granted.gil == 2000 and conjurerFirst:getCounter(0) == 1,
                        'the conjurer-first close still grants 2000 gil and steps the leatherwork counter')
                    assert(conjurerFirst:getLsCalls() == 1 and conjurerFirst:getUpdateCalls() == 1,
                        'the conjurer-first close arms the pearl message once and refreshes once')

                    events = {}
                    local midConjurer = ownedWith({ [0] = 1, [1] = 1 })
                    route.onTrigger(nil, nil, midConjurer)
                    assert(#events == 2 and events[1] == 'processEvent120_2'
                        and events[2] == 'updateENpcs',
                        'a stepped leatherwork errand plays processEvent120_2 without closing early, then refreshes')
                    assert(midConjurer:getCounter(0) == 2, 'the leatherwork counter must advance again')
                    assert(midConjurer:getUpdateCalls() == 1,
                        'the leatherworkStep==1 branch must refresh enpcs after its delegate')

                    events = {}
                    local closing = ownedWith({ [0] = 1, [1] = 3 }, 0)
                    route.onTrigger(nil, nil, closing)
                    assert(events[1] == 'processEvent120_2' and events[2] == 'processEvent123'
                        and events[3] == 'updateENpcs',
                        'a step-1 talk with no pearl sender yet plays the guild-errand close and refreshes only after the last delegate')
                    assert(closing:getUpdateCalls() == 1 and closing:getLsCalls() == 1,
                        'the leatherworkStep==1 branch must refresh enpcs once even with the second delegate')

                    events = {}
                    local closed = ownedWith({ [0] = 1, [1] = 3 }, 9)
                    route.onTrigger(nil, nil, closed)
                    assert(#events == 2 and events[1] == 'processEvent120_2' and events[2] == 'updateENpcs'
                        and closed:getLsCalls() == 0,
                        'a step-1 talk after the close already played must not replay processEvent123')

                    events = {}
                    local finished = ownedWith({ [0] = 2, [1] = 3 })
                    route.onTrigger(nil, nil, finished)
                    assert(#events == 1 and events[1] == 'processEvent120_2' and finished:getCounter(0) == 2,
                        'a finished leatherwork errand keeps repeating processEvent120_2 without advancing further')
                    assert(finished:getUpdateCalls() == 0,
                        'the finished-errand else branch must not refresh enpcs')

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldQuestReward
                end)
            end)

            describe('Seq 40 Opyltyl opens the drill', function()
                it('delegates, advances Prog 40 -> 50, and warps into the drill area only when applied', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Opyltyl', 40)
                    assert(route and route.onTrigger, 'Opyltyl must expose onTrigger at Seq 40')

                    local events = {}
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warped = { zoneId = zoneId, areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent140', 'Opyltyl must delegate processEvent140')
                    assert(transitioned and transitioned.prog.from == 40 and transitioned.prog.to == 50
                        and transitioned.cause == 'coroutineComplete',
                        'Opyltyl must advance Prog 40 -> 50 with coroutineComplete provenance')
                    assert(endCalls == 1, 'Opyltyl must close her own event window')
                    assert(warped and warped.zoneId == bahamut.zone.GRIDANIA_206 and warped.idx == 1
                        and warped.x == -223.792 and warped.y == 12.000
                        and warped.z == -1498.369 and warped.rot == -1.740,
                        'Opyltyl must warp to -223.792,12,-1498.369,-1.74 in area 1')
                end)

                it('does not warp when the Prog 40 -> 50 transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Opyltyl', 40)

                    local warpCalled = false
                    local endCalls = 0
                    local player = { endEvent = function() endCalls = endCalls + 1 end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return { changeZone = function() warpCalled = true end }
                    end
                    quest.transition = function() return 'replayed' end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(not warpCalled, 'a replayed Opyltyl transition must not warp the player')
                    assert(endCalls == 1, 'a replayed Opyltyl transition must still close the event window')
                end)
            end)

            describe('Seq 50/55 Opyltyl drill reminders', function()
                it('repeats the drill reminder with no phase change at Seq 50 and Seq 55', function()
                    local quest = loadDispatchQuest(row)
                    local route50 = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Opyltyl', 50)
                    local route55 = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Opyltyl', 55)
                    assert(route50 and route50.onTrigger, 'Opyltyl must expose onTrigger at Seq 50')
                    assert(route55 and route55.onTrigger, 'Opyltyl must expose onTrigger at Seq 55')

                    local events = {}
                    local endCalls = 0
                    local player = { endEvent = function() endCalls = endCalls + 1 end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warped = { zoneId = zoneId, areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end

                    route50.onTrigger(player, nil, {})
                    assert(events[1] == 'processEvent1000_3' and endCalls == 1,
                        'the Seq 50 reminder must delegate processEvent1000_3')
                    assert(warped and warped.idx == 1 and warped.x == -223.792,
                        'the Seq 50 reminder must warp back into area 1')

                    events, endCalls, warped = {}, 0, nil
                    route55.onTrigger(player, nil, {})
                    assert(events[1] == 'processEvent1000_3' and endCalls == 1,
                        'the Seq 55 reminder must delegate processEvent1000_3')
                    assert(warped and warped.idx == 2 and warped.x == -231.474,
                        'the Seq 55 reminder must warp into area 2')

                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction
                end)
            end)

            describe('Seq 80 Willelda opens the Lancers leg', function()
                it('delegates processEvent190, advances Prog 80 -> 85, and refreshes enpcs', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Willelda', 80)
                    assert(route and route.onTrigger, 'Willelda must expose onTrigger at Seq 80')

                    local events = {}
                    local updateCalls = 0
                    local owned = { updateENpcs = function() updateCalls = updateCalls + 1 end }
                    local player = { getQuest = function() return owned end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent190', 'Willelda must delegate processEvent190')
                    assert(transitioned and transitioned.prog.from == 80 and transitioned.prog.to == 85
                        and transitioned.cause == 'coroutineComplete',
                        'Willelda must advance Prog 80 -> 85 with coroutineComplete provenance')
                    assert(updateCalls == 1,
                        'the Seq 80 Willelda handler must refresh enpcs via the range-form advance')
                end)
            end)

            describe('Seq 85 Burchard and Willelda', function()
                it('Burchard advances Prog 85 -> 90 and warps into Pa3 only when applied', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Burchard', 85)
                    assert(route and route.onTrigger, 'Burchard must expose onTrigger at Seq 85')

                    local events = {}
                    local endCalls = 0
                    local player =
                    {
                        endEvent = function() endCalls = endCalls + 1 end,
                        getQuest = function() return { updateENpcs = function() end } end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local warped
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _player, areaType, idx, floor, x, y, z, rot, zoneId)
                                warped = { zoneId = zoneId, areaType = areaType, idx = idx, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent200', 'Burchard must delegate processEvent200')
                    assert(transitioned and transitioned.prog.from == 85 and transitioned.prog.to == 90
                        and transitioned.cause == 'coroutineComplete',
                        'Burchard must advance Prog 85 -> 90 with coroutineComplete provenance')
                    assert(endCalls == 1, 'Burchard must close his own event window before the warp')
                    assert(warped and warped.zoneId == bahamut.zone.GRIDANIA_206 and warped.idx == 3
                        and warped.x == 176.130 and warped.y == 27.500
                        and warped.z == -1581.840 and warped.rot == -1.000,
                        'Burchard must warp to 176.13,27.5,-1581.84,-1.0 in area 3')
                end)

                it('does not warp when the Prog 85 -> 90 transition does not apply', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Burchard', 85)

                    local warpCalled = false
                    local endCalls = 0
                    local player = { endEvent = function() endCalls = endCalls + 1 end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    local oldTransition = quest.transition
                    _G.callClientFunction = function() end
                    _G.getWorldManager = function()
                        return { changeZone = function() warpCalled = true end }
                    end
                    quest.transition = function() return 'replayed' end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.getWorldManager = oldGetWorldManager
                    _G.callClientFunction = oldCallClientFunction

                    assert(not warpCalled, 'a replayed Burchard transition must not warp the player')
                    assert(endCalls == 1, 'a replayed Burchard transition must still close the event window')
                end)

                it('Willelda keeps a small-talk line with no phase change', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Willelda', 85)
                    assert(route and route.onTrigger and route.onTrigger.id == 'processEvent190_2',
                        'Willelda\'s Seq 85 small talk must delegate processEvent190_2 only')
                    assert(route.onTrigger.eventActorQuestId == quest.questId,
                        'Willelda\'s Seq 85 small talk must delegate to the owned quest')
                end)
            end)

            describe('Seq 100/105 late crowd', function()
                it('Nuala, Burchard, and Willelda keep the same line across Seq 100 and Seq 105', function()
                    local quest = loadDispatchQuest(row)
                    local expected =
                    {
                        Nuala = 'processEvent1000_5',
                        Burchard = 'processEvent220_3',
                        Willelda = 'processEvent220_2',
                    }
                    for _, prog in ipairs({ 100, 105 }) do
                        for name, eventName in pairs(expected) do
                            local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, name, prog)
                            assert(route and route.onTrigger and route.onTrigger.id == eventName,
                                name .. ' must delegate ' .. eventName .. ' at Seq ' .. prog)
                            assert(route.onTrigger.eventActorQuestId == quest.questId,
                                name .. ' must delegate ' .. eventName .. ' to the owned quest at Seq ' .. prog)
                        end
                    end
                end)

                it('does not route the late crowd outside Seq 100/105', function()
                    local quest = loadDispatchQuest(row)
                    local early = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Nuala', 95)
                    assert(early == nil or early ~= findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Nuala', 100),
                        'the late crowd line must not route at Seq 95')
                    assert(findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Nuala', 106) == nil,
                        'the late crowd must not route past Seq 105')
                end)
            end)

            describe('Miounne beats (former zone-script phases)', function()
                it('Seq 5 answers a plain talk under both her route keys', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 5)
                    assert(route and route.id == 'processEvent110_2',
                        'Miounne must delegate processEvent110_2 at Seq 5')

                    -- Miounne_MasterPast_2 is an alias-group member rather than a
                    -- literal key; its Seq 5 route is read back through dispatch and
                    -- must resolve to the same handler as the canonical name.
                    local aliasRoute = findDispatchRouteAtProg(
                        bahamut.zone.GRIDANIA, 'Miounne_MasterPast_2', 5)
                    assert(aliasRoute and aliasRoute.onTrigger and
                        aliasRoute.onTrigger.id == 'processEvent110_2',
                        'Miounne_MasterPast_2 must delegate processEvent110_2 at Seq 5')
                end)

                it('Seq 10 delegates processEvent114 and advances Prog 10 -> 12', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 10)
                    assert(route and route.onTrigger, 'Miounne must expose onTrigger at Seq 10')
                    -- The alias expansion registers both names against the exact same
                    -- npcSpec table, so the alias name's route is that same object.
                    local aliasRoute = findDispatchRouteAtProg(
                        bahamut.zone.GRIDANIA, 'Miounne_MasterPast_2', 10)
                    assert(aliasRoute == route,
                        'Miounne_MasterPast_2 must share the same Seq 10 route as Miounne')

                    local events = {}
                    local player = { getQuest = function() return { updateENpcs = function() end } end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, {})

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent114', 'Miounne Seq 10 must delegate processEvent114')
                    assert(transitioned and transitioned.prog.from == 10 and transitioned.prog.to == 12
                        and transitioned.cause == 'coroutineComplete',
                        'Miounne Seq 10 must advance Prog 10 -> 12 with coroutineComplete provenance')
                end)

                it('Seq 12 delegates processEvent115, arms the linkshell, advances Prog 12 -> 15, and refreshes enpcs', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 12)
                    assert(route and route.onTrigger, 'Miounne must expose onTrigger at Seq 12')

                    local events = {}
                    local lsCalls, updateCalls = 0, 0
                    local owned =
                    {
                        newNpcLsMsg = function() lsCalls = lsCalls + 1 end,
                        updateENpcs = function() updateCalls = updateCalls + 1 end,
                    }
                    local player = { getQuest = function() return owned end }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    local transitioned
                    quest.transition = function(_self, _player, spec)
                        transitioned = spec
                        return 'applied'
                    end

                    route.onTrigger(player, nil, owned)

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction

                    assert(events[1] == 'processEvent115', 'Miounne Seq 12 must delegate processEvent115')
                    assert(lsCalls == 1, 'Miounne Seq 12 must arm linkshell pack 1')
                    assert(transitioned and transitioned.prog.from == 12 and transitioned.prog.to == 15
                        and transitioned.cause == 'coroutineComplete',
                        'Miounne Seq 12 must advance Prog 12 -> 15 with coroutineComplete provenance')
                    assert(updateCalls == 1,
                        'the Seq 12 Miounne handler must refresh enpcs via the range-form advance')
                end)

                it('Seq 15 answers the conjurer errand counter alongside the guild-hall crowd section', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 15)
                    assert(route and route.onTrigger, 'Miounne must expose onTrigger at Seq 15')

                    local function ownedAt(step)
                        return { getCounter = function() return step end }
                    end
                    assert(route.onTrigger(nil, nil, ownedAt(0)).id == 'processEvent115_2',
                        'a pending conjurer errand plays processEvent115_2')
                    assert(route.onTrigger(nil, nil, ownedAt(2)).id == 'processEvent115_2',
                        'a still-pending conjurer errand keeps processEvent115_2')
                    assert(route.onTrigger(nil, nil, ownedAt(3)).id == 'processEvent135_2',
                        'a finished conjurer errand plays processEvent135_2')
                    assert(route.onTrigger(nil, nil, ownedAt(5)).id == 'processEvent135_2',
                        'a counter inflated by earlier echo replays still plays processEvent135_2')
                end)

                it('Seq 40 and Seq 80 keep a plain Miounne line inside their existing crowd sections', function()
                    local quest = loadDispatchQuest(row)
                    local route40 = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 40)
                    local route80 = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 80)
                    assert(route40 and route40.id == 'processEvent137_2',
                        'Miounne must delegate processEvent137_2 at Seq 40')
                    assert(route80 and route80.id == 'processEvent185_2',
                        'Miounne must delegate processEvent185_2 at Seq 80')
                end)

                it('Seq 105 turn-in plays processEventComplete on the owned quest', function()
                    local quest = loadDispatchQuest(row)
                    local route = findRouteAtProg(quest, bahamut.zone.GRIDANIA, 'Miounne', 105)
                    assert(route and route.id == 'processEventComplete',
                        'Miounne must delegate processEventComplete at Seq 105')
                    assert(route.eventActorQuestId == quest.questId,
                        'Miounne\'s turn-in must delegate to the owned quest')
                end)

                it('Seq 105 turn-in advances on completion:event, grants the declared exp, and completes by quest id', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.rewards['completion:event'].exp == 200 and
                        quest.rewards['completion:event'].gil == 6000,
                        'the completion reward stays declared at its client values')

                    local turnIn
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.GRIDANIA]
                        if npcs and npcs.onFinish and npcs.onFinish['processEventComplete'] and
                            section.check and section.check(nil, 105) then
                            turnIn = npcs.onFinish['processEventComplete']
                        end
                    end

                    assert(turnIn ~= nil, 'Miounne must register a Seq 105 turn-in')

                    local events, sequence = {}, {}
                    local granted, completed, graphic, transitioned
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    local owned =
                    {
                        transition = function(_self, spec)
                            transitioned = spec
                            sequence[#sequence + 1] = 'transition:' .. spec.milestone
                            return 'applied'
                        end,
                    }
                    local player =
                    {
                        characterId = 1,
                        completeQuest = function(_self, questId) completed = questId end,
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 105 or 0
                        end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldQuestReward = bahamut.questReward.grant
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName, ...)
                        events[#events + 1] = { name = eventName, args = { ... } }
                        sequence[#sequence + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    bahamut.questReward.grant = function(_player, reward) granted = reward end

                    -- The live route is a resumed-coroutine completion, so the armed
                    -- record carries coroutineComplete; the transition must inherit it.
                    bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
                    turnIn(player, npc, owned)
                    bahamut.quest.resetCompletions()

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldQuestReward

                    assert(transitioned and transitioned.milestone == 'completion:event'
                        and transitioned.prog.to == 106 and transitioned.journal.phase == 106,
                        'the turn-in must advance Prog 105 -> 106 on the completion:event milestone')
                    assert(events[1] and events[1].name == 'sqrwa' and events[1].args[1] == 200
                        and events[1].args[2] == 1 and events[1].args[3] == 1 and events[1].args[4] == 2,
                        'the turn-in must delegate sqrwa with the declared exp and args 1, 1, 2')
                    assert(granted and granted.exp == events[1].args[1] and granted.gil == 6000,
                        'the turn-in must grant the declared completion reward at its milestone')
                    assert(completed == bahamut.quest.mainScenario.SOULS_GONE_WILD,
                        'the turn-in must complete Souls Gone Wild by its quest id enum')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                    assert(transitioned.cause == 'coroutineComplete',
                        'completion:event must inherit the completion cause, got ' ..
                        tostring(transitioned.cause))

                    local sqrwaAt, transitionAt
                    for index, call in ipairs(sequence) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call == 'transition:completion:event' then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'completion:event must record after sqrwa, sequence: ' .. table.concat(sequence, ','))
                end)

                it('Seq 105 turn-in pays and completes nothing when the transition does not apply', function()
                    local quest = loadDispatchQuest(row)

                    local turnIn
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.GRIDANIA]
                        if npcs and npcs.onFinish and npcs.onFinish['processEventComplete'] and
                            section.check and section.check(nil, 105) then
                            turnIn = npcs.onFinish['processEventComplete']
                        end
                    end

                    assert(turnIn ~= nil, 'Miounne must register a Seq 105 turn-in')

                    local events = {}
                    local granted, completed, graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    local owned =
                    {
                        transition = function() return 'unchanged' end,
                    }
                    local player =
                    {
                        characterId = 1,
                        completeQuest = function(_self, questId) completed = questId end,
                        getCharVar = function(_self, name)
                            return name == 'Quest[110006]Prog' and 105 or 0
                        end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    local oldQuestReward = bahamut.questReward.grant
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName, ...)
                        events[#events + 1] = { name = eventName, args = { ... } }
                    end
                    bahamut.questReward.grant = function(_player, reward) granted = reward end

                    bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
                    turnIn(player, npc, owned)
                    bahamut.quest.resetCompletions()

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldQuestReward

                    assert(granted == nil, 'an unapplied turn-in must grant nothing')
                    -- The reward dialog rides ahead of the transition (parked-slice
                    -- rule), so it plays regardless; everything gated stays off.
                    assert(#events == 1 and events[1].name == 'sqrwa',
                        'an unapplied turn-in still plays only the reward dialog')
                    assert(completed == nil, 'an unapplied turn-in must not complete the quest')
                    assert(graphic == nil, 'an unapplied turn-in must leave the quest graphic alone')
                end)
            end)

            describe('Miounne ACTIVE-tier precedence', function()
                -- A_Slippery_Stone.lua registers its own 'Miounne' route at zone 155
                -- through the same quest.sections literal, which also defaults to the
                -- ACTIVE tier; registration accepts two distinct quests sharing a
                -- tier on one NPC unconditionally, and only a simultaneous match at
                -- match time would hard-error. This spec proves the precedence
                -- mechanism itself: a lower-tier same-NPC competitor, standing in for a
                -- side quest's route, loses to Souls Gone Wild's ACTIVE-tier route when
                -- both are active.
                it('the ACTIVE-tier Souls Gone Wild route outranks a lower-tier same-NPC competitor', function()
                    local quest = loadDispatchQuest(row)

                    local sideQuest = { questId = 900001 }
                    local sideCalls = 0
                    bahamut.questDispatch.registerSection(
                        sideQuest, { priority = bahamut.questPriority.OFFER }, bahamut.zone.GRIDANIA,
                        'Miounne', { onTrigger = function() sideCalls = sideCalls + 1 end })

                    local events = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldTransition = quest.transition
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName)
                        events[#events + 1] = eventName
                    end
                    quest.transition = function(_self, _player, spec) return 'applied' end

                    local player =
                    {
                        hasQuest = function(_self, questId)
                            return questId == quest.questId or questId == sideQuest.questId
                        end,
                        getQuest = function(_self, questId)
                            if questId == quest.questId then
                                return { newNpcLsMsg = function() end, updateENpcs = function() end }
                            end

                            return {}
                        end,
                        getCharVar = function(_self, name)
                            return name == 'Quest[' .. quest.questId .. ']Prog' and 10 or 0
                        end,
                        getZoneId = function() return bahamut.zone.GRIDANIA end,
                        endEvent = function() end,
                    }

                    local routed = bahamut.questDispatch.tryRouteEvent(player, {}, 'Miounne')

                    quest.transition = oldTransition
                    _G.callClientFunction = oldCallClientFunction

                    assert(routed, 'the ACTIVE-tier route must handle the trigger')
                    assert(events[1] == 'processEvent114',
                        'the Souls Gone Wild Seq 10 scene must delegate, not the lower-tier competitor')
                    assert(sideCalls == 0,
                        'the lower-tier competitor must not fire while the ACTIVE-tier route matches')
                end)
            end)
        end,
    },
    {
        name = 'Whispers in the Wood',
        questPath = 'scripts/quests/main_scenario/Gridania/03_Whispers_in_the_Wood.lua',
        spec = function(row)
            local WHISPERS = bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD

            local function makeFixture(phase, privateArea)
                local rec =
                {
                    calls = {},
                    phase = phase,
                    icons = {},
                    talked = {},
                    pushed = {},
                    privateArea = privateArea,
                }
                local owned
                owned =
                {
                    questId = WHISPERS,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function() return false end,
                    transition = function(_self, spec)
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.phase = spec.prog.to
                        return 'applied'
                    end,
                    newNpcLsMsg = function(_self, sheetRow)
                        rec.calls[#rec.calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow)
                    end,
                    readNpcLsMsg = function() rec.calls[#rec.calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function() rec.calls[#rec.calls + 1] = 'endOfNpcLsMsgs' end,
                    updateENpcs = function() rec.calls[#rec.calls + 1] = 'updateENpcs' end,
                    setENpc = function(_self, classId, state, talk, emote, push)
                        rec.icons[classId] = state
                        rec.talked[classId] = talk
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        return name:match('Prog$') and rec.phase or 0
                    end,
                    getPrivateArea = function() return rec.privateArea end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                }
                return rec, player, owned
            end

            local function npcAt(classId)
                return { getActorClassId = function() return classId end }
            end

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one.
            local function driveHook(quest, hook, phase, classId, privateArea)
                local rec, player, owned = makeFixture(phase, privateArea)
                rec.delegated = {}
                rec.warps = {}
                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                end
                _G.getWorldManager = function()
                    return
                    {
                        warpToPublicArea = function()
                            rec.warps[#rec.warps + 1] = { public = true }
                            rec.calls[#rec.calls + 1] = 'warp'
                        end,
                        warpToPosition = function() end,
                        warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                            rec.warps[#rec.warps + 1] =
                            { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warp'
                        end,
                    }
                end
                local ok, err = pcall(function()
                    quest[hook](player, owned, npcAt(classId))
                end)
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                assert(ok, err)
                return rec
            end

            local storyBeats =
            {
                {
                    label = 'the prog-zero Anaidjaa talk',
                    hook = 'onTalk',
                    phase = 0,
                    enpc = bahamut.enpcClass.ANAIDJAA,
                    event = 'processEvent010',
                    milestone = 'oak-atrium:echo',
                    to = 5,
                    area = 'PrivateAreaMasterPast',
                    level = 6,
                },
                {
                    label = 'the Atrium echo push',
                    hook = 'onPush',
                    phase = 5,
                    enpc = bahamut.enpcClass.CRP_ECHO_TRIGGER,
                    event = 'processEvent020',
                    milestone = 'acorn-orchard:echo',
                    to = 10,
                    area = 'PrivateAreaMasterPast',
                    level = 7,
                },
                {
                    label = 'the Fye talk',
                    hook = 'onTalk',
                    phase = 10,
                    enpc = bahamut.enpcClass.FYE,
                    event = 'processEvent030',
                    milestone = 'orchard:farewell',
                    to = 15,
                    area = 'PrivateAreaMasterPast',
                    level = 8,
                },
                {
                    label = 'the orchard exit push',
                    hook = 'onPush',
                    phase = 15,
                    enpc = bahamut.enpcClass.ORCHARD_EXIT_TRIGGER,
                    event = 'processEvent040',
                    milestone = 'mask:report',
                    to = 20,
                    public = true,
                    pearl = true,
                },
                {
                    label = 'the Growery door push',
                    hook = 'onPush',
                    phase = 25,
                    enpc = bahamut.enpcClass.BTN_DOOR_TRIGGER,
                    event = 'processEvent050',
                    milestone = 'growery:errand',
                    to = 30,
                },
                {
                    label = 'the stump approach push',
                    hook = 'onPush',
                    phase = 30,
                    enpc = bahamut.enpcClass.STUMP_APPROACH_TRIGGER,
                    event = 'processEvent060',
                    milestone = 'moogle:parley',
                    to = 35,
                    area = 'PrivateAreaMasterPast',
                    level = 13,
                    x = -650.565,
                    y = 21.530,
                    z = -1109.064,
                    rot = 0.398,
                },
                {
                    label = 'the stump echo push',
                    hook = 'onPush',
                    phase = 35,
                    enpc = bahamut.enpcClass.STUMP_ECHO_TRIGGER,
                    event = 'processEvent070',
                    milestone = 'moogle:farewell',
                    to = 40,
                    public = true,
                },
                {
                    label = 'the Opyltyl talk',
                    hook = 'onTalk',
                    phase = 40,
                    enpc = bahamut.enpcClass.OPYLTYL,
                    event = 'processEvent080',
                    milestone = 'growery:report',
                    to = 45,
                    pearl = true,
                },
                {
                    label = 'the Nonolato talk',
                    hook = 'onTalk',
                    phase = 50,
                    enpc = bahamut.enpcClass.NONOLATO,
                    event = 'processEvent090',
                    milestone = 'quiver:briefing',
                    to = 55,
                },
                {
                    label = 'the arc door push',
                    hook = 'onPush',
                    phase = 55,
                    enpc = bahamut.enpcClass.ARC_DOOR_TRIGGER,
                    event = 'processEvent100',
                    milestone = 'quiver:hall',
                    to = 60,
                    pearl = true,
                },
            }

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.whispersInTheWood

                    local function drive(phase, privateArea)
                        local rec, player, owned = makeFixture(phase, privateArea)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local rec = drive(65535)
                    assert(rec.icons[enpc.MIOUNNE] == icon.MAP,
                        'the unaccepted offer marks Miounne')
                    assert(#rec.journal == 0, 'an unaccepted quest emits no journal marker')

                    rec = drive(0)
                    assert(rec.icons[enpc.ANAIDJAA] == icon.MAP,
                        'phase zero sends the adventurer to Anaidjaa')
                    assert(rec.journal[1] == marker.ANAIDJAA,
                        'phase zero marks the Oak Atrium counter')

                    rec = drive(5, { name = 'PrivateAreaMasterPast' })
                    assert(rec.talked[enpc.CRP_ECHO_TRIGGER] == false
                        and rec.pushed[enpc.CRP_ECHO_TRIGGER] == true,
                        'the Atrium echo trigger is push-only')
                    assert(rec.icons[enpc.ZEZEKUTA] == icon.NONE,
                        'the echo crowd carries no icon')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.CRP_DOOR,
                        'inside the echo the journal marks the Atrium doorway')

                    rec = drive(5)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.ANAIDJAA,
                        'outside the echo the journal points back at Anaidjaa')

                    rec = drive(35, { name = 'PrivateAreaMasterPast' })
                    assert(rec.pushed[enpc.STUMP_ECHO_TRIGGER] == true,
                        'the stump echo keeps its exit trigger pushable')
                    assert(rec.journal[1] == marker.STUMP_ECHO,
                        'inside the stump echo the journal marks the far trigger')

                    rec = drive(65)
                    assert(rec.icons[enpc.MIOUNNE] == icon.PLATE,
                        'the reward turn-in shows Miounne the plate icon')
                    assert(rec.journal[1] == marker.MIOUNNE,
                        'the reward phase marks the Carline Canopy')
                end)

                it('advances the Atrium echo push beat into the Acorn Orchard', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(5, { name = 'PrivateAreaMasterPast' })
                    local delegated = {}
                    local warped
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPublicArea = function() end,
                            warpToPosition = function() end,
                            warpToPrivateArea = function(_self, _pl, area, level)
                                warped = { area = area, level = level }
                            end,
                        }
                    end

                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.CRP_ECHO_TRIGGER))

                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(delegated[1] == 'processEvent020',
                        'the Atrium echo trigger delegates processEvent020')
                    assert(rec.transition and rec.transition.prog.from == 5
                        and rec.transition.prog.to == 10
                        and rec.transition.cause == 'coroutineComplete'
                        and rec.transition.milestone == 'acorn-orchard:echo',
                        'the Atrium echo trigger advances Prog 5 -> 10 on its completing slice')
                    assert(warped and warped.area == 'PrivateAreaMasterPast' and warped.level == 7,
                        'the push carries the player into the Acorn Orchard echo')
                end)

                it('replays the echo entry that leads into the level each phase owns', function()
                    local quest = loadDispatchQuest(row)

                    -- An adventurer who left an echo re-enters through Anaidjaa
                    -- with the journal where it stands, so the scene played is
                    -- the one that leads into the level the phase owns.
                    local replays =
                    {
                        { phase = 5,  event = 'processEvent010', level = 6 },
                        { phase = 10, event = 'processEvent020', level = 7 },
                        { phase = 15, event = 'processEvent030', level = 8 },
                    }
                    for _, replay in ipairs(replays) do
                        local rec = driveHook(quest, 'onTalk', replay.phase,
                            bahamut.enpcClass.ANAIDJAA)
                        assert(rec.delegated[1] == replay.event,
                            'the public Anaidjaa talk at prog ' .. replay.phase
                            .. ' must replay ' .. replay.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.warps[1] and rec.warps[1].area == 'PrivateAreaMasterPast'
                            and rec.warps[1].level == replay.level,
                            'the prog ' .. replay.phase .. ' replay re-enters level '
                            .. replay.level)
                        assert(rec.transition == nil,
                            'the prog ' .. replay.phase .. ' replay must not move the journal')
                    end

                    local rec = driveHook(quest, 'onTalk', 5, bahamut.enpcClass.ANAIDJAA,
                        { name = 'PrivateAreaMasterPast' })
                    assert(rec.delegated[1] == 'processEvent010_3' and #rec.warps == 0,
                        'inside the echo Anaidjaa answers her own line instead of replaying')
                end)

                it('reads each linkpearl pack and advances only where the pack ends a phase', function()
                    local quest = loadDispatchQuest(row)

                    local function readPack(phase, step)
                        local rec, player, owned = makeFixture(phase)
                        quest.onNpcLS(player, owned, 1, step)
                        return rec
                    end

                    local rec = readPack(20, 1)
                    assert(callsContain(rec, 'npcLs:96') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == bahamut.displayName.MIOUNNE,
                        'pearl lines come from Miounne on the NPC linkshell')
                    assert(rec.transition and rec.transition.prog.to == 25
                        and rec.transition.milestone == 'linkshell:025',
                        'the SEQ_020 pearl read opens the Growery errand')

                    rec = readPack(20, 3)
                    assert(callsContain(rec, 'npcLs:98') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the last line of a pack ends the pack')

                    rec = readPack(25, 1)
                    assert(callsContain(rec, 'npcLs:96') and rec.transition == nil,
                        'the same pack re-reads at the phase it advanced to, without advancing')

                    rec = readPack(45, 1)
                    assert(callsContain(rec, 'npcLs:170') and callsContain(rec, 'readNpcLsMsg'),
                        'phase forty-five opens the Gods\' Quiver pack')
                    assert(rec.transition and rec.transition.prog.to == 50
                        and rec.transition.milestone == 'linkshell:050',
                        'the SEQ_045 pearl read sends the adventurer to Nonolato')
                    assert(callsContain(rec, 'updateENpcs'),
                        'an advancing pearl read refreshes the ENpc list')

                    rec = readPack(45, 2)
                    assert(callsContain(rec, 'npcLs:171'),
                        'the second line of the Gods\' Quiver pack is 171')

                    rec = readPack(45, 3)
                    assert(callsContain(rec, 'npcLs:172') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the third line closes the Gods\' Quiver pack')

                    rec = readPack(50, 1)
                    assert(callsContain(rec, 'npcLs:170') and rec.transition == nil,
                        'the Gods\' Quiver pack re-reads at phase fifty without advancing')

                    rec = readPack(60, 2)
                    assert(callsContain(rec, 'npcLs:232') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the closing pack is two lines long')
                    assert(rec.transition and rec.transition.prog.to == 65
                        and rec.transition.milestone == 'linkshell:065',
                        'the SEQ_060 pearl read opens the reward turn-in')

                    rec = readPack(30, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('turns the tale in at the public Miounne section route', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.GRIDANIA]
                        local onFinish = zoneTable and zoneTable.onFinish
                        completion = completion or (onFinish and onFinish['processEventComplete'])
                        if zoneTable then
                            assert(zoneTable['Miounne'] ~= nil,
                                'the reward section routes the public Miounne actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')

                    local rec, player, owned = makeFixture(65)
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName, ...)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    completion(player, npc, owned, 'processEventComplete', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call:match('^transition:completion') then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(rec.transition and rec.transition.prog.from == 65
                        and rec.transition.prog.to == 70
                        and rec.transition.journal.phase == 70
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 65 -> 70 at its recorded provenance')
                    assert(rec.completed == bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD,
                        'the turn-in completes the quest by its id')
                    assert(#paid == 1 and paid[1].exp == 300 and paid[1].gil == 15000,
                        'the turn-in pays the declared reward once')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                end)

                it('accepts from the public Miounne offer on the resumed scene', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Whispers in the Wood should declare exactly one offer group')
                    local zoneTable = offers[1][bahamut.zone.GRIDANIA]
                    local npcSpec = zoneTable and zoneTable['Miounne']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Miounne actor with an onTrigger')
                    assert(npcSpec.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                        'the offer marker comes from onSpawnGraphic, not a phase declaration')

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    _G.getStaticActor = function(name) return { name = name } end
                    local calls = {}
                    local delegated = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                        calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end

                    local addedQuest
                    local startTransition
                    local owned =
                    {
                        getCharVar = function() return 0 end,
                        transition = function(_self, value)
                            startTransition = value
                            calls[#calls + 1] = 'transition:' .. tostring(value.milestone)
                            return 'applied'
                        end,
                        updateENpcs = function() calls[#calls + 1] = 'updateENpcs' end,
                    }
                    local player =
                    {
                        runEventFunction = function() end,
                        addQuest = function(_self, id) addedQuest = id end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 0 end,
                        endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    }
                    -- The swapped globals are restored before the asserts run,
                    -- so a failure inside the accept cannot leak them into the
                    -- specs that follow.
                    local ok, err = pcall(function()
                        local action = npcSpec.onTrigger(player, {})
                        action:perform(player)
                    end)

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    assert(ok, err)
                    assert(delegated[1] == 'processEventMiounneStart',
                        'accepting delegates processEventMiounneStart')
                    assert(addedQuest == quest.questId, 'accepting grants the quest by its own id')
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local endEventAt, transitionAt, refreshAt
                    for index, call in ipairs(calls) do
                        if call == 'endEvent' then endEventAt = endEventAt or index end

                        if call == 'transition:quest:start' then transitionAt = transitionAt or index end

                        if call == 'updateENpcs' then refreshAt = refreshAt or index end
                    end

                    assert(endEventAt and transitionAt and endEventAt < transitionAt,
                        'the accept ends the routed event before it records the start; calls: '
                        .. table.concat(calls, ','))
                    assert(refreshAt and refreshAt > transitionAt,
                        'an applied start refreshes the ENpc list after it records; calls: '
                        .. table.concat(calls, ','))
                end)

                it('walks every advancing step to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc)
                        assert(rec.delegated[1] == step.event,
                            step.label .. ' must delegate ' .. step.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.transition and rec.transition.milestone == step.milestone
                            and rec.transition.prog.from == step.phase
                            and rec.transition.prog.to == step.to
                            and rec.transition.journal.phase == step.to
                            and rec.transition.cause == 'coroutineComplete',
                            step.label .. ' must record ' .. step.milestone .. ' as a Prog '
                            .. step.phase .. ' -> ' .. step.to .. ' completing slice')
                        assert(callsContain(rec, 'newNpcLsMsg:1') == (step.pearl == true),
                            step.label .. ' arms a pearl call only where the story sends one')
                        if step.area ~= nil then
                            local warp = rec.warps[1]
                            assert(warp and warp.area == step.area and warp.level == step.level,
                                step.label .. ' must warp into ' .. step.area .. ' level '
                                .. step.level)
                            if step.x ~= nil then
                                assert(warp.x == step.x and warp.y == step.y
                                    and warp.z == step.z and warp.rot == step.rot,
                                    step.label .. ' must land on its declared coordinates')
                            end
                        elseif step.public then
                            assert(rec.warps[1] and rec.warps[1].public == true,
                                step.label .. ' must return the adventurer to the public zone')
                        else
                            assert(#rec.warps == 0,
                                step.label .. ' must leave the adventurer where he stands')
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does.
                    local warping = 0
                    for _, step in ipairs(storyBeats) do
                        if step.area ~= nil or step.public then
                            warping = warping + 1
                            local rec = driveHook(quest, step.hook, step.phase, step.enpc)
                            local order = table.concat(rec.calls, ',')
                            local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                            local endEventAt = callIndex(rec, 'endEvent')
                            local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                            local refreshAt = callIndex(rec, 'updateENpcs')
                            local warpAt = callIndex(rec, 'warp')
                            assert(delegateAt and endEventAt and transitionAt
                                and refreshAt and warpAt,
                                step.label .. ' must delegate, end its event, transition, '
                                .. 'refresh and warp; calls: ' .. order)
                            assert(delegateAt < endEventAt and endEventAt < transitionAt
                                and transitionAt < refreshAt and refreshAt < warpAt,
                                step.label .. ' must order delegate, endEvent, transition, '
                                .. 'refresh, warp; calls: ' .. order)
                            if step.pearl then
                                local pearlAt = callIndex(rec, 'newNpcLsMsg:1')
                                assert(pearlAt and pearlAt > delegateAt and pearlAt < endEventAt,
                                    step.label .. ' must arm its pearl before it ends the event; '
                                    .. 'calls: ' .. order)
                            end
                        end
                    end

                    assert(warping == 6,
                        'the quest declares six warping hooks, found ' .. warping)
                end)

                it('re-enters the stump echo from a second approach without advancing', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 35,
                        bahamut.enpcClass.STUMP_APPROACH_TRIGGER)
                    assert(rec.delegated[1] == 'processEvent060',
                        'the re-armed stump approach replays processEvent060')
                    assert(rec.transition == nil,
                        'the stump approach replay must not move the journal')
                    local warp = rec.warps[1]
                    assert(warp and warp.area == 'PrivateAreaMasterPast' and warp.level == 13
                        and warp.x == -650.565 and warp.y == 21.530
                        and warp.z == -1109.064 and warp.rot == 0.398,
                        'the replay drops the adventurer back at the parley')
                end)

                it('answers a reminder in person at every phase the pearl covers', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    -- Each reminder is the spoken twin of the pearl call that
                    -- covers the same stretch of the story.
                    local reminders =
                    {
                        { phase = 0,  enpc = enpc.MIOUNNE,  event = 'processEvent000_2' },
                        { phase = 5,  enpc = enpc.MIOUNNE,  event = 'processEvent000_2' },
                        { phase = 10, enpc = enpc.MIOUNNE,  event = 'processEvent000_2' },
                        { phase = 15, enpc = enpc.MIOUNNE,  event = 'processEvent000_2' },
                        { phase = 20, enpc = enpc.MIOUNNE,  event = 'processEvent040_2' },
                        { phase = 25, enpc = enpc.MIOUNNE,  event = 'processEvent040_2' },
                        { phase = 30, enpc = enpc.MIOUNNE,  event = 'processEvent050_2' },
                        { phase = 35, enpc = enpc.MIOUNNE,  event = 'processEvent050_2' },
                        { phase = 45, enpc = enpc.MIOUNNE,  event = 'processEvent080_3' },
                        { phase = 50, enpc = enpc.MIOUNNE,  event = 'processEvent080_3' },
                        { phase = 55, enpc = enpc.NONOLATO, event = 'processEvent090_2' },
                    }
                    for _, line in ipairs(reminders) do
                        local rec = driveHook(quest, 'onTalk', line.phase, line.enpc)
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' reminder must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil,
                            'the prog ' .. line.phase .. ' reminder must not move the journal')
                        assert(#rec.warps == 0,
                            'the prog ' .. line.phase .. ' reminder must not warp')
                    end

                    -- Opyltyl owns prog 40 and Nonolato prog 55, so Miounne has
                    -- no line of her own at either.
                    for _, phase in ipairs({ 40, 55 }) do
                        local rec = driveHook(quest, 'onTalk', phase, enpc.MIOUNNE)
                        assert(#rec.delegated == 0,
                            'Miounne must answer nothing at prog ' .. phase)
                    end
                end)

                it('answers each echo bystander with the line the crowd map gives them', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local chatter =
                    {
                        { phase = 5,  enpc = enpc.ZEZEKUTA,           event = 'processEvent010_2' },
                        { phase = 5,  enpc = enpc.FRANCES,            event = 'processEvent010_4' },
                        { phase = 5,  enpc = enpc.CAPLAN,             event = 'processEvent010_5' },
                        { phase = 5,  enpc = enpc.ULMHYLT,            event = 'processEvent010_6' },
                        { phase = 5,  enpc = enpc.DECIMA,             event = 'processEvent010_7' },
                        { phase = 5,  enpc = enpc.CHALYO_TAMLYO,      event = 'processEvent010_8' },
                        { phase = 10, enpc = enpc.DESERTED_DAUGHTER,  event = 'processEvent020_3' },
                        { phase = 10, enpc = enpc.TROUBLESOME_TOMBOY, event = 'processEvent020_4' },
                        { phase = 15, enpc = enpc.DESERTED_DAUGHTER,  event = 'processEvent020_3' },
                        { phase = 15, enpc = enpc.TROUBLESOME_TOMBOY, event = 'processEvent020_4' },
                    }
                    for _, line in ipairs(chatter) do
                        local rec = driveHook(quest, 'onTalk', line.phase, line.enpc,
                            { name = 'PrivateAreaMasterPast' })
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' bystander must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil and #rec.warps == 0,
                            'a bystander line moves neither the journal nor the adventurer')
                    end
                end)

                it('states HIDE on every push trigger it declares', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local phases = rawget(quest, 'phases')
                    assert(type(phases) == 'table', 'the quest must declare its phase table')

                    local pushRows = 0
                    for phase, declaration in pairs(phases) do
                        for _, entry in ipairs(declaration.enpcs or {}) do
                            if type(entry) == 'table' and entry.push == true then
                                pushRows = pushRows + 1
                                assert(entry.icon == icon.HIDE,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' must state HIDE, got '
                                    .. tostring(entry.icon))
                                assert(entry.talk == false,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' must refuse talks')
                            end
                        end
                    end

                    assert(pushRows == 7,
                        'the phase table should carry 7 push rows, got ' .. pushRows)

                    local rec, player, owned = makeFixture(35, { name = 'PrivateAreaMasterPast' })
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.STUMP_APPROACH_TRIGGER] == icon.HIDE
                        and rec.icons[enpc.STUMP_ECHO_TRIGGER] == icon.HIDE,
                        'the derived phase-thirty-five icons follow the declared push rows')
                end)

                it('carries the two pearl phases on Miounne alone', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    -- The pearl call carries these phases, so the only thing
                    -- armed is Miounne restating the objective in person.
                    for _, phase in ipairs({ 20, 45 }) do
                        local rec, player, owned = makeFixture(phase)
                        quest.onStateChange(player, owned)
                        local journal = { quest.getJournalMarkers(player, owned) }
                        assert(rec.icons[enpc.MIOUNNE] == icon.NONE
                            and rec.talked[enpc.MIOUNNE] == true,
                            'phase ' .. phase .. ' keeps Miounne talkable without a marker')
                        assert(#journal == 0,
                            'phase ' .. phase .. ' carries no journal marker')
                    end
                end)

                it('drops the Atrium bystanders that answer no chatter line', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local rec, player, owned = makeFixture(5, { name = 'PrivateAreaMasterPast' })
                    quest.onStateChange(player, owned)
                    -- Their base actor_class rows carry talkDefault, so a phase
                    -- row here would only route a talk this quest cannot answer.
                    assert(rec.icons[enpc.SQUEALING_SPRAT] == nil
                        and rec.icons[enpc.SUGAR_STRUNG_SCHOOLGIRL] == nil,
                        'the phase-five crowd lists only the ENpcs with a chatter event')
                    assert(rec.icons[enpc.ZEZEKUTA] ~= nil,
                        'the bystanders that do answer a line stay declared')
                end)

                it('leaves the turn-in to its declared section', function()
                    local quest = loadDispatchQuest(row)

                    -- The offer owns Miounne before the quest is held and the
                    -- prog-65 section owns her at the reward, so neither phase
                    -- reaches the engine hook.
                    for _, phase in ipairs({ 65535, 65 }) do
                        local rec = driveHook(quest, 'onTalk', phase, bahamut.enpcClass.MIOUNNE)
                        assert(#rec.delegated == 0,
                            'the onTalk hook must delegate nothing at prog ' .. phase)
                        assert(rec.transition == nil and rec.completed == nil,
                            'the onTalk hook must not complete the quest at prog ' .. phase)
                    end

                    local sections = quest.sections
                    assert(#sections == 1, 'Whispers in the Wood declares one section')
                    assert(sections[1].priority == bahamut.questPriority.ACTIVE,
                        'the turn-in section states ACTIVE over the DEFAULT Miounne bucket')
                end)
            end)
        end,
    },
    {
        name = 'Beckon of the Elementals',
        questPath = 'scripts/quests/main_scenario/Gridania/04_Beckon_of_the_Elementals.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Beckon of the Elementals
            -----------------------------------

            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/class_name.lua')
            dofile('scripts/enum/command.lua')

            local BECKON = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS

            -- The quest declares FyeMet as its only flag, so the legacy bit
            -- handle this fixture exposes keys it at bit 0
            -- (scripts/globals/interaction/quest.lua legacyBitHandle).
            local function makeFixture(phase, privateArea, fyeMet, zoneId)
                local rec =
                {
                    calls = {},
                    phase = phase,
                    icons = {},
                    talked = {},
                    pushed = {},
                    privateArea = privateArea,
                    zoneId = zoneId,
                    flags = { [0] = fyeMet == true },
                    appliedMilestones = {},
                }
                local owned
                owned =
                {
                    questId = BECKON,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value) rec.flags[bit] = value end,
                    transition = function(_self, spec)
                        if rec.appliedMilestones[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.appliedMilestones[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.phase = spec.prog.to
                        return 'applied'
                    end,
                    newNpcLsMsg = function(_self, sheetRow)
                        rec.calls[#rec.calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow)
                    end,
                    readNpcLsMsg = function() rec.calls[#rec.calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function() rec.calls[#rec.calls + 1] = 'endOfNpcLsMsgs' end,
                    updateENpcs = function() rec.calls[#rec.calls + 1] = 'updateENpcs' end,
                    setENpc = function(_self, classId, state, talk, emote, push)
                        rec.icons[classId] = state
                        rec.talked[classId] = talk
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        return name:match('Prog$') and rec.phase or 0
                    end,
                    getPrivateArea = function() return rec.privateArea end,
                    getZoneId = function() return rec.zoneId end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                }
                return rec, player, owned
            end

            local function npcAt(classId)
                return { getActorClassId = function() return classId end }
            end

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one.
            local function driveHook(quest, hook, phase, classId, privateArea, fyeMet, zoneId)
                local rec, player, owned = makeFixture(phase, privateArea, fyeMet, zoneId)
                rec.delegated = {}
                rec.warps = {}
                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                end
                _G.getWorldManager = function()
                    return
                    {
                        warpToPublicArea = function()
                            rec.warps[#rec.warps + 1] = { public = true }
                            rec.calls[#rec.calls + 1] = 'warp'
                        end,
                        warpToPosition = function() end,
                        warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                            rec.warps[#rec.warps + 1] =
                            { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warp'
                        end,
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.warps[#rec.warps + 1] =
                            {
                                zoneId = zoneId,
                                area = area,
                                level = level,
                                spawnType = spawnType,
                                x = x,
                                y = y,
                                z = z,
                                rot = rot,
                            }
                            rec.calls[#rec.calls + 1] = 'warp'
                        end,
                    }
                end
                local ok, err = pcall(function()
                    quest[hook](player, owned, npcAt(classId))
                end)
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                assert(ok, err)
                return rec
            end

            local storyBeats =
            {
                {
                    label = 'the Nonolato briefing talk',
                    hook = 'onTalk',
                    phase = 0,
                    enpc = bahamut.enpcClass.NONOLATO,
                    event = 'processEvent007',
                    milestone = 'quiver:briefing',
                    to = 3,
                    area = 'PrivateAreaMasterPast',
                    level = 9,
                    x = 228.307,
                    y = 12.010,
                    z = -1257.005,
                    rot = 0.000,
                },
                {
                    label = 'the Soileine fane talk',
                    hook = 'onTalk',
                    phase = 15,
                    enpc = bahamut.enpcClass.SOILEINE,
                    event = 'processEvent030',
                    milestone = 'fane:arrival',
                    to = 20,
                    area = 'PrivateAreaMasterPast',
                    level = 10,
                    x = -239.329,
                    y = 19.495,
                    z = -1646.319,
                    rot = 3.316,
                },
                {
                    label = 'the fane door push',
                    hook = 'onPush',
                    phase = 20,
                    enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                    atZone = bahamut.zone.GRIDANIA_206,
                    event = 'processEvent040',
                    milestone = 'fane:interior',
                    to = 25,
                    area = 'PrivateAreaMasterPast',
                    level = 11,
                    x = -322.202,
                    y = 8,
                    z = -1666.206,
                    rot = 0.775,
                },
                {
                    label = 'the O-App-Pesi farewell talk',
                    hook = 'onTalk',
                    phase = 25,
                    enpc = bahamut.enpcClass.O_APP_PESI,
                    fyeMet = true,
                    event = 'processEvent050',
                    milestone = 'fane:farewell',
                    to = 30,
                    public = true,
                    pearl = true,
                },
                {
                    label = 'the amphitheatre push',
                    hook = 'onPush',
                    phase = 35,
                    enpc = bahamut.enpcClass.AMPHITHEATRE_TRIGGER,
                    event = 'processEvent060',
                    milestone = 'festival:arrival',
                    to = 40,
                    area = 'PrivateAreaMasterPast',
                    level = 12,
                    x = -96.219,
                    y = 10.356,
                    z = -1632.551,
                    rot = 3.118,
                },
                {
                    label = 'the festival Fye talk',
                    hook = 'onTalk',
                    phase = 40,
                    enpc = bahamut.enpcClass.FYE,
                    event = 'processEvent070',
                    milestone = 'festival:echo',
                    to = 45,
                    zoneId = bahamut.zone.WEST_SHROUD,
                    area = 'PrivateAreaMasterPast',
                    level = 2,
                    x = -1939.459,
                    y = 0.147,
                    z = -891.202,
                    rot = -1.867,
                },
                {
                    label = 'the wood echo push',
                    hook = 'onPush',
                    phase = 45,
                    enpc = bahamut.enpcClass.ECHO_CUTSCENE_TRIGGER,
                    event = 'processEvent080',
                    milestone = 'echo:awakening',
                    to = 60,
                    zoneId = bahamut.zone.GRIDANIA,
                    level = 0,
                    x = 59.413,
                    y = 4.000,
                    z = -1219.275,
                    rot = 0.880,
                },
            }

            local loadDispatchQuest = bahamut.test.dispatch.loadQuest

            -- The duty launch is an onTalk branch: O-App-Pesi's confirm answer
            -- is the delegate's own result, the content area comes from the
            -- player's current area, and ranging:departure records once.
            local function driveDutyConfirm(quest, phase, answer)
                local rec, player, owned = makeFixture(phase)
                local delegates = {}
                local areas = {}
                local kicks = {}
                local zoneCalls = {}
                local director =
                {
                    startDirector = function(_self, flag)
                        rec.calls[#rec.calls + 1] = 'startDirector:' .. tostring(flag)
                    end,
                }
                rec.director = director
                player.currentArea =
                {
                    createContentArea = function(_self, _player, path, actor, content, directorPath, zoneId)
                        areas[#areas + 1] =
                        {
                            path = path,
                            actor = actor,
                            content = content,
                            director = directorPath,
                            zoneId = zoneId,
                        }
                        rec.calls[#rec.calls + 1] = 'createContentArea'
                        return { getContentDirector = function() return director end }
                    end,
                }
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = added == director and 'addDirector' or 'addDirector:other'
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = added == director and 'setLoginDirector' or 'setLoginDirector:other'
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    kicks[#kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end

                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                _G.callClientFunction = function(_player, _name, _target, _quest, eventName, ...)
                    delegates[#delegates + 1] = { name = eventName, args = { ... } }
                    rec.calls[#rec.calls + 1] = 'delegate:' .. tostring(eventName)
                    if eventName == 'processEvent007_2' then return answer end

                    return nil
                end
                rec.warps = {}
                _G.getWorldManager = function()
                    return
                    {
                        changeZoneContent = function(_self, _player, area, x, y, z, rot, spawnType)
                            zoneCalls[#zoneCalls + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        changeZone = function(_self, _player, _privateArea, _privateAreaType, _spawnType, _x, _y, _z, _rotation, zoneId)
                            rec.calls[#rec.calls + 1] = 'changeZone:' .. tostring(zoneId)
                        end,
                        warpToPrivateArea = function(_self, _player, area, level, x, y, z, rot)
                            rec.warps[#rec.warps + 1] =
                            { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                    }
                end

                local ok, err = pcall(function()
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.O_APP_PESI))
                end)
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                assert(ok, err)
                return rec, delegates, areas, kicks, zoneCalls
            end

            -- One pass of the duty waiter's ward branch. The CharVar surface is
            -- the duty's channel, so the fixture backs it with a real table:
            -- WardNpc is what the duty recorded in onCreate, WardRequest the
            -- serial its aspect change raised.
            local function driveWardWaiter(quest, wardNpc, choice)
                local rec, player, owned = makeFixture(4)
                local vars = { Prog = 4, WardNpc = wardNpc, WardRequest = 3, WardAnswer = 0 }
                local kicks = {}
                local delegates = {}
                local parks = 0
                local function varName(name)
                    return name:match('%]([%w_]+)$') or name
                end
                player.getCharVar = function(_self, name)
                    return vars[varName(name)] or 0
                end
                player.setCharVar = function(_self, name, value)
                    vars[varName(name)] = value
                    rec.calls[#rec.calls + 1] = 'setCharVar:' .. varName(name)
                end
                player.getZone = function()
                    return { contentFinished = function() end }
                end
                player.sendGameMessage = function() end

                local oldWaitForSignalOr = _G.waitForSignalOr
                local oldWait = _G.wait
                local oldKickEventContinue = _G.kickEventContinue
                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                local oldGetWorldMaster = _G.getWorldMaster
                _G.waitForSignalOr = function()
                    parks = parks + 1
                    if parks == 1 then
                        return 'wardRequest'
                    end

                    -- A duty that is no longer the live phase stops the waiter
                    -- at its next refresh, so one ward pass is the whole drive.
                    vars.Prog = 5
                    return 'spiritOfTheWoodDefeated'
                end
                _G.wait = function(seconds)
                    return coroutine.yield('wait:' .. tostring(seconds))
                end
                _G.kickEventContinue = function(_player, target, trigger, resumeName)
                    kicks[#kicks + 1] =
                    { target = target, trigger = trigger, resumeName = resumeName }
                    rec.calls[#rec.calls + 1] = 'kickEventContinue'
                    return coroutine.yield('kick')
                end
                _G.callClientFunction = function(_player, _name, _target, _quest, eventName)
                    delegates[#delegates + 1] = eventName
                    rec.calls[#rec.calls + 1] = 'delegate:' .. tostring(eventName)
                    if eventName == 'processEventTrial001' then
                        return choice
                    end

                    return nil
                end
                _G.getWorldManager = function()
                    return { changeZone = function() end }
                end
                _G.getWorldMaster = function() return {} end

                local co = coroutine.create(function()
                    quest.onEventStarted(player, {}, 'noticeEvent')
                end)
                local ok, err = coroutine.resume(co)
                while ok and coroutine.status(co) ~= 'dead' do
                    ok, err = coroutine.resume(co)
                end

                _G.waitForSignalOr = oldWaitForSignalOr
                _G.wait = oldWait
                _G.kickEventContinue = oldKickEventContinue
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                _G.getWorldMaster = oldGetWorldMaster
                assert(ok, err)
                return rec, vars, kicks, delegates
            end

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.beckonOfTheElementals

                    local function drive(phase, privateArea, fyeMet)
                        local rec, player, owned = makeFixture(phase, privateArea, fyeMet)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local rec = drive(65535)
                    assert(rec.icons[enpc.MIOUNNE] == icon.MAP,
                        'the unaccepted offer marks Miounne')
                    assert(#rec.journal == 0, 'an unaccepted quest emits no journal marker')

                    rec = drive(0)
                    assert(rec.icons[enpc.NONOLATO] == icon.MAP,
                        'SEQ_000 sends the adventurer to Nonolato')
                    assert(rec.journal[1] == marker.NONOLATO, 'SEQ_000 marks the ARC guild')

                    rec = drive(3, { name = 'PrivateAreaMasterPast' })
                    assert(rec.icons[enpc.O_APP_PESI] == icon.MAP,
                        'SEQ_003 marks O-App-Pesi inside the hold echo')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.OAPPPESI_HOLD,
                        'inside the ranging echo the journal marks O-App-Pesi')

                    rec = drive(3)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.NONOLATO,
                        'outside the echo the journal points back at Nonolato')

                    rec = drive(4, { name = 'PrivateAreaMasterPast' })
                    assert(#rec.journal == 0,
                        'retail shows no marker while the duty is the live phase')

                    rec = drive(4)
                    assert(rec.journal[1] == marker.NONOLATO,
                        'a duty retry points back at Nonolato once public')
                    assert(rec.icons[enpc.O_APP_PESI] == icon.MAP,
                        'SEQ_004 keeps O-App-Pesi armed so the ranging can be retried')

                    rec = drive(25, { name = 'PrivateAreaMasterPast' }, false)
                    assert(rec.icons[enpc.FYE] == icon.MAP and rec.icons[enpc.O_APP_PESI] == icon.NONE,
                        'before the Fye talk only Fye carries the icon')
                    assert(rec.journal[1] == marker.FYE, 'the fane marks Fye before the flag is set')

                    rec = drive(25, { name = 'PrivateAreaMasterPast' }, true)
                    assert(rec.icons[enpc.O_APP_PESI] == icon.MAP and rec.icons[enpc.FYE] == icon.NONE,
                        'after the Fye talk only O-App-Pesi carries the icon')
                    assert(rec.journal[1] == marker.CNJ_OAPPPESI,
                        'the fane marks O-App-Pesi once the flag is set')

                    rec = drive(25)
                    assert(rec.journal[1] == marker.SOILEINE,
                        'outside the fane the journal points back at Soileine')

                    rec = drive(45, { name = 'PrivateAreaMasterPast' })
                    assert(#rec.journal == 0,
                        'the client bakes marker 11000810 off the walk, so the echo sends no marker')

                    rec = drive(45)
                    assert(rec.journal[1] == marker.AMPHITHEATRE,
                        'outside the echo the journal points back at the amphitheatre')

                    rec = drive(60)
                    assert(rec.icons[enpc.MIOUNNE] == icon.PLATE,
                        'the reward turn-in shows Miounne the plate icon')
                    assert(#rec.journal == 0, 'the reward turn-in emits no map marker')
                end)

                it('states HIDE on every push trigger it declares', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local phases = rawget(quest, 'phases')
                    assert(type(phases) == 'table', 'the quest must declare its phase table')

                    local pushRows = 0
                    for phase, declaration in pairs(phases) do
                        for _, entry in ipairs(declaration.enpcs or {}) do
                            if type(entry) == 'table' and entry.push == true then
                                pushRows = pushRows + 1
                                assert(entry.icon == icon.HIDE,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' must state HIDE, got '
                                    .. tostring(entry.icon))
                                assert(entry.talk == false,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase) .. ' must refuse talks')
                            end
                        end
                    end

                    assert(pushRows == 5,
                        'the phase table should carry 5 push rows, got ' .. pushRows)

                    local rec, player, owned = makeFixture(45, { name = 'PrivateAreaMasterPast' })
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.ECHO_CUTSCENE_TRIGGER] == icon.HIDE
                        and rec.icons[enpc.AMPHITHEATRE_TRIGGER] == icon.HIDE,
                        'the derived phase-forty-five icons follow the declared push rows')
                end)

                it('arms no NPC it cannot answer in the level the phase plays in', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    -- A bare enum row derives talk = true and shadows the
                    -- zone's registered defaultTalk, so an armed NPC with no
                    -- branch of its own goes silent for the whole phase.
                    local muted =
                    {
                        { phase = 3,  enpc = enpc.ELDID,    label = 'Eldid has no PAMP-9 row' },
                        { phase = 4,  enpc = enpc.ELDID,    label = 'Eldid has no PAMP-9 row' },
                        { phase = 20, enpc = enpc.CICELY,   label = 'Cicely has no PAMP-10 row' },
                        { phase = 25, enpc = enpc.CICELY,   label = 'Cicely has no PAMP-11 row' },
                        { phase = 45, enpc = enpc.VKOROLON, label = 'Vkorolon has no zone 153 row' },
                    }
                    for _, row2 in ipairs(muted) do
                        local rec, player, owned = makeFixture(row2.phase,
                            { name = 'PrivateAreaMasterPast' })
                        quest.onStateChange(player, owned)
                        assert(rec.icons[row2.enpc] == nil,
                            'phase ' .. row2.phase .. ' must not arm ' .. row2.label)
                    end
                end)

                it('offers itself at OFFER over the DEFAULT side routes on Miounne', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Beckon of the Elementals should declare exactly one offer group')
                    -- Whispers in the Wood offers at OFFER in this same bucket,
                    -- but the two are mutually exclusive by prerequisite, and
                    -- the side quests here sit at DEFAULT.
                    assert(offers[1].priority == bahamut.questPriority.OFFER,
                        'the offer must sit at OFFER priority in the Miounne bucket')
                    local zoneTable = offers[1][bahamut.zone.GRIDANIA]
                    local npcSpec = zoneTable and zoneTable['Miounne']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Miounne actor with an onTrigger')
                    assert(npcSpec.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                        'the offer marker comes from onSpawnGraphic, not a phase declaration')

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    _G.getStaticActor = function(name) return { name = name } end
                    local calls = {}
                    local delegated = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                        calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end

                    local addedQuest
                    local startTransition
                    local owned =
                    {
                        getCharVar = function() return 0 end,
                        transition = function(_self, value)
                            startTransition = value
                            calls[#calls + 1] = 'transition:' .. tostring(value.milestone)
                            return 'applied'
                        end,
                        updateENpcs = function() calls[#calls + 1] = 'updateENpcs' end,
                    }
                    local player =
                    {
                        runEventFunction = function() end,
                        addQuest = function(_self, id) addedQuest = id end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 0 end,
                        endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    }
                    local ok, err = pcall(function()
                        local action = npcSpec.onTrigger(player, {})
                        action:perform(player)
                    end)

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    assert(ok, err)
                    assert(delegated[1] == 'processEventMiounneStart',
                        'accepting delegates processEventMiounneStart')
                    assert(addedQuest == quest.questId, 'accepting grants the quest by its own id')
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local endEventAt, transitionAt, refreshAt
                    for index, call in ipairs(calls) do
                        if call == 'endEvent' then endEventAt = endEventAt or index end

                        if call == 'transition:quest:start' then transitionAt = transitionAt or index end

                        if call == 'updateENpcs' then refreshAt = refreshAt or index end
                    end

                    assert(endEventAt and transitionAt and endEventAt < transitionAt,
                        'the accept ends the routed event before it records the start; calls: '
                        .. table.concat(calls, ','))
                    assert(refreshAt and refreshAt > transitionAt,
                        'an applied start refreshes the ENpc list after it records; calls: '
                        .. table.concat(calls, ','))
                end)

                it('walks every warping step to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc, nil, step.fyeMet,
                            step.atZone)
                        assert(rec.delegated[1] == step.event,
                            step.label .. ' must delegate ' .. step.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.transition and rec.transition.milestone == step.milestone
                            and rec.transition.prog.from == step.phase
                            and rec.transition.prog.to == step.to
                            and rec.transition.journal.phase == step.to
                            and rec.transition.cause == 'coroutineComplete',
                            step.label .. ' must record ' .. step.milestone .. ' as a Prog '
                            .. step.phase .. ' -> ' .. step.to .. ' completing slice')
                        assert(callsContain(rec, 'newNpcLsMsg:1') == (step.pearl == true),
                            step.label .. ' arms a pearl call only where the story sends one')
                        local warp = rec.warps[1]
                        assert(warp ~= nil, step.label .. ' must warp the adventurer')
                        if step.public then
                            assert(warp.public == true,
                                step.label .. ' must return the adventurer to the public zone')
                        else
                            assert(warp.zoneId == step.zoneId,
                                step.label .. ' must warp into zone ' .. tostring(step.zoneId)
                                .. ', got ' .. tostring(warp.zoneId))
                            assert(warp.area == step.area and warp.level == step.level,
                                step.label .. ' must enter ' .. tostring(step.area) .. ' level '
                                .. tostring(step.level))
                            assert(warp.x == step.x and warp.y == step.y
                                and warp.z == step.z and warp.rot == step.rot,
                                step.label .. ' must land on its declared coordinates')
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does.
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc, nil, step.fyeMet,
                            step.atZone)
                        local order = table.concat(rec.calls, ',')
                        local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                        local refreshAt = callIndex(rec, 'updateENpcs')
                        local warpAt = callIndex(rec, 'warp')
                        assert(delegateAt and endEventAt and transitionAt
                            and refreshAt and warpAt,
                            step.label .. ' must delegate, end its event, transition, '
                            .. 'refresh and warp; calls: ' .. order)
                        assert(delegateAt < endEventAt and endEventAt < transitionAt
                            and transitionAt < refreshAt and refreshAt < warpAt,
                            step.label .. ' must order delegate, endEvent, transition, '
                            .. 'refresh, warp; calls: ' .. order)
                        if step.pearl then
                            local pearlAt = callIndex(rec, 'newNpcLsMsg:1')
                            assert(pearlAt and pearlAt > delegateAt and pearlAt < endEventAt,
                                step.label .. ' must arm its pearl before it ends the event; '
                                .. 'calls: ' .. order)
                        end
                    end
                end)

                it('replays a phase-owned scene without moving the journal', function()
                    local quest = loadDispatchQuest(row)

                    local replays =
                    {
                        {
                            label = 'the SEQ_020 Soileine re-entry',
                            hook = 'onTalk',
                            phase = 20,
                            enpc = bahamut.enpcClass.SOILEINE,
                            event = 'processEvent030',
                            level = 10,
                        },
                        {
                            label = 'the SEQ_025 Soileine re-entry',
                            hook = 'onTalk',
                            phase = 25,
                            enpc = bahamut.enpcClass.SOILEINE,
                            event = 'processEvent030',
                            level = 11,
                        },
                        {
                            label = 'the SEQ_040 amphitheatre replay',
                            hook = 'onPush',
                            phase = 40,
                            enpc = bahamut.enpcClass.AMPHITHEATRE_TRIGGER,
                            event = 'processEvent060',
                            level = 12,
                        },
                    }
                    for _, replay in ipairs(replays) do
                        local rec = driveHook(quest, replay.hook, replay.phase, replay.enpc)
                        assert(rec.delegated[1] == replay.event,
                            replay.label .. ' must replay ' .. replay.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil,
                            replay.label .. ' must not move the journal')
                        assert(rec.warps[1] and rec.warps[1].area == 'PrivateAreaMasterPast'
                            and rec.warps[1].level == replay.level,
                            replay.label .. ' re-enters level ' .. replay.level)
                    end

                    local rec = driveHook(quest, 'onPush', 45,
                        bahamut.enpcClass.AMPHITHEATRE_TRIGGER)
                    assert(rec.delegated[1] == 'processEvent070',
                        'the SEQ_045 amphitheatre replay delegates processEvent070')
                    assert(rec.transition == nil,
                        'the SEQ_045 amphitheatre replay must not move Prog')
                    local warp = rec.warps[1]
                    assert(warp and warp.zoneId == bahamut.zone.WEST_SHROUD
                        and warp.area == 'PrivateAreaMasterPast' and warp.level == 2
                        and warp.x == -1939.459 and warp.y == 0.147
                        and warp.z == -891.202 and warp.rot == -1.867,
                        'the SEQ_045 amphitheatre replay warps back into the wood echo')
                end)

                -- Class 1090178 also spawns at Camp Nine Ivies and on the mesa, and
                -- the route matches on class alone, so the zone keeps those pushes out of the fane.
                it('ignores the shared trigger class outside the Gridania guild', function()
                    local quest = loadDispatchQuest(row)
                    for _, zoneId in ipairs({ bahamut.zone.EASTERN_THANALAN, bahamut.zone.EAST_SHROUD }) do
                        local rec = driveHook(quest, 'onPush', 20,
                            bahamut.enpcClass.CNJ_GUILD_TRIGGER, nil, nil, zoneId)
                        local order = table.concat(rec.calls, ',')
                        assert(#rec.delegated == 0 and rec.transition == nil and #rec.warps == 0,
                            'the zone ' .. zoneId .. ' trigger must open no fane; calls: ' .. order)
                        assert(order == 'endEvent,updateENpcs',
                            'the zone ' .. zoneId .. ' trigger only closes its window and refreshes; calls: '
                            .. order)
                    end
                end)

                it('declares the spirit-of-the-wood duty area under its own director', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.directorClassPath == 'Quest/QuestDirectorMan2g001',
                        'the quest must carry the duty director class path, got '
                        .. tostring(quest.directorClassPath))
                    local areas = rawget(quest, 'contentAreas')
                    assert(type(areas) == 'table' and type(areas.spiritOfTheWood) == 'table',
                        'the quest must declare the spiritOfTheWood content area')
                    local spec = areas.spiritOfTheWood
                    assert(spec.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and spec.actor == 'Man2g001'
                        and spec.content == 'SimpleContentMan2g001'
                        and spec.contentZoneId == bahamut.zone.WEST_SHROUD
                        and spec.from == 'currentArea',
                        'the duty area is Man2g001 / SimpleContentMan2g001 in zone 153, sourced from the current area')
                end)

                it('starts the spirit-of-the-wood duty on an accepted ranging prompt', function()
                    local quest = loadDispatchQuest(row)
                    local rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(quest, 3, 1)
                    assert(#delegates == 1 and delegates[1].name == 'processEvent007_2',
                        'the ranging prompt is the confirm and the escort cutscene in one scene; got '
                        .. tostring(#delegates) .. ' delegates')
                    assert(#areas == 1
                        and areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and areas[1].actor == 'Man2g001'
                        and areas[1].content == 'SimpleContentMan2g001'
                        and areas[1].director == 'Quest/QuestDirectorMan2g001'
                        and areas[1].zoneId == bahamut.zone.WEST_SHROUD,
                        'the duty area is SimpleContentMan2g001 under QuestDirectorMan2g001 in zone 153')
                    assert(rec.transition and rec.transition.milestone == 'ranging:departure'
                        and rec.transition.prog.from == 3 and rec.transition.prog.to == 4
                        and rec.transition.journal.phase == 4
                        and rec.transition.cause == 'coroutineComplete',
                        'the first duty start moves Prog and journal 3 -> 4 at ranging:departure')

                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:ranging:departure')
                    local kickAt = callIndex(rec, 'kickEvent')
                    local warpAt = callIndex(rec, 'changeZoneContent')
                    assert(endEventAt and transitionAt and kickAt and warpAt,
                        'the launch must record the endEvent, transition, kick and warp; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(endEventAt < transitionAt and transitionAt < kickAt and kickAt < warpAt,
                        'the launch order is endEvent, transition, kickEvent, changeZoneContent; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(callsContain(rec, 'addDirector') and callsContain(rec, 'startDirector:false')
                        and callsContain(rec, 'setLoginDirector'),
                        'the launch adds, starts, and pins the content director; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#kicks == 1 and kicks[1].target == rec.director
                        and kicks[1].trigger == 'noticeEvent' and kicks[1].flag == true,
                        'the noticeEvent kick rides the warp flush')
                    assert(#zoneCalls == 1 and zoneCalls[1].x == -2011.420 and zoneCalls[1].y == -11.679
                        and zoneCalls[1].z == -916.309 and zoneCalls[1].rot == -2.815
                        and zoneCalls[1].spawnType == 16,
                        'the launch warps into the content area at the ranging entry point')

                    -- A retry after a fail already holds journal 4: the launch
                    -- repeats without recording ranging:departure again.
                    rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(quest, 4, 1)
                    assert(rec.transition == nil,
                        'a retry at journal 4 must not record ranging:departure again')
                    assert(#areas == 1 and #kicks == 1 and #zoneCalls == 1,
                        'a retry still creates the area, kicks, and warps')
                    endEventAt = callIndex(rec, 'endEvent')
                    kickAt = callIndex(rec, 'kickEvent')
                    warpAt = callIndex(rec, 'changeZoneContent')
                    assert(endEventAt and kickAt and warpAt and endEventAt < kickAt and kickAt < warpAt,
                        'a retry keeps the endEvent, kickEvent, changeZoneContent order; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('declines the ranging prompt cleanly', function()
                    local quest = loadDispatchQuest(row)
                    local rec, delegates, areas, kicks, zoneCalls = driveDutyConfirm(quest, 3, 0)
                    assert(#delegates == 1 and delegates[1].name == 'processEvent007_2',
                        'a declined prompt plays nothing after the ask; got '
                        .. tostring(#delegates) .. ' delegates')
                    assert(#areas == 0 and #kicks == 0 and #zoneCalls == 0,
                        'a declined prompt must not create the duty area, kick, or warp; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.transition == nil, 'a declined prompt must not advance the journal')
                    assert(callsContain(rec, 'endEvent'), 'a declined prompt still closes the window')
                end)

                it('kicks the ward notice on the O-App-Pesi actor the duty recorded', function()
                    local quest = loadDispatchQuest(row)
                    local wardNpc = 20059
                    local rec, vars, kicks, delegates = driveWardWaiter(quest, wardNpc, 2)

                    assert(#kicks == 1 and kicks[1].target == wardNpc
                        and kicks[1].trigger == 'noticeEvent'
                        and kicks[1].resumeName == 'noticeEvent',
                        'the ward notice must be kicked on the WardNpc actor, got '
                        .. tostring(kicks[1] and kicks[1].target))
                    assert(delegates[2] == 'processEventTrial001'
                        and delegates[3] == 'processEventTrial002',
                        'the menu and its attunement ack ride the kicked notice; delegates: '
                        .. table.concat(delegates, ','))
                    assert(vars.WardElement == 2,
                        'the menu answer should be written to WardElement, got '
                        .. tostring(vars.WardElement))
                    assert(vars.WardAnswer == vars.WardRequest,
                        'answering the ward releases the serial the duty raised, got '
                        .. tostring(vars.WardAnswer))
                end)

                it('answers the ward serial without a menu when the duty recorded no ward NPC', function()
                    local quest = loadDispatchQuest(row)
                    local rec, vars, kicks, delegates = driveWardWaiter(quest, 0, 2)

                    assert(#kicks == 0,
                        'a run with no ward NPC has nothing to kick the notice on')
                    assert(not callsContain(rec, 'delegate:processEventTrial001'),
                        'the ward menu must not be opened on the director; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#delegates == 1 and delegates[1] == 'questBaseRewardSeting',
                        'only the veil dismissal should have played; delegates: '
                        .. table.concat(delegates, ','))
                    assert(vars.WardAnswer == vars.WardRequest,
                        'the serial is still answered so the duty can ask again, got '
                        .. tostring(vars.WardAnswer))
                    assert(not callsContain(rec, 'setCharVar:WardElement'),
                        'an unasked ward leaves the element where it stood')
                end)

                it('walks a stranded adventurer back into the hold echo at both duty phases', function()
                    local quest = loadDispatchQuest(row)
                    for _, phase in ipairs({ 3, 4 }) do
                        local rec = driveHook(quest, 'onTalk', phase, bahamut.enpcClass.NONOLATO)
                        assert(rec.delegated[1] == 'processEvent007_3',
                            'the prog ' .. phase .. ' Nonolato re-entry must play processEvent007_3, got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil,
                            'the prog ' .. phase .. ' re-entry must not move the journal')
                        local warp = rec.warps[1]
                        assert(warp and warp.area == 'PrivateAreaMasterPast' and warp.level == 9
                            and warp.x == 228.307 and warp.y == 12.010
                            and warp.z == -1257.005 and warp.rot == 0.000,
                            'the prog ' .. phase .. ' re-entry returns the adventurer to the hold echo')
                        local endEventAt = callIndex(rec, 'endEvent')
                        local warpAt = callIndex(rec, 'warp')
                        assert(endEventAt and warpAt and endEventAt < warpAt,
                            'the prog ' .. phase .. ' re-entry ends the event before it warps; calls: '
                            .. table.concat(rec.calls, ','))
                    end
                end)

                it('gates the Fye flag beat and refuses the farewell before it', function()
                    local quest = loadDispatchQuest(row)

                    local rec = driveHook(quest, 'onTalk', 25, bahamut.enpcClass.FYE, nil, false)
                    assert(rec.delegated[1] == 'processEvent045',
                        'the first Fye talk plays processEvent045')
                    assert(rec.flags[0] == true, 'the first Fye talk sets FyeMet')

                    rec = driveHook(quest, 'onTalk', 25, bahamut.enpcClass.FYE, nil, true)
                    assert(rec.delegated[1] == 'processEvent045_2',
                        'a repeat Fye talk plays processEvent045_2')

                    rec = driveHook(quest, 'onTalk', 25, bahamut.enpcClass.O_APP_PESI, nil, false)
                    assert(rec.delegated[1] == 'processEvent040_4',
                        'O-App-Pesi refuses before Fye is met')
                    assert(rec.transition == nil and #rec.warps == 0,
                        'the refusal moves neither the journal nor the adventurer')
                end)

                it('clears the Fye flag on the walk into the fane', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onTalk', 15, bahamut.enpcClass.SOILEINE, nil, true)
                    assert(rec.delegated[1] == 'processEvent030', 'Soileine plays processEvent030')
                    assert(rec.flags[0] == false,
                        'entering the fane resets FyeMet for a fresh Fye chapter')
                end)

                it('reads each linkpearl pack and advances only where the pack ends a phase', function()
                    local quest = loadDispatchQuest(row)

                    local function readPack(phase, step)
                        local rec, player, owned = makeFixture(phase)
                        quest.onNpcLS(player, owned, 1, step)
                        return rec
                    end

                    local rec = readPack(10, 1)
                    assert(callsContain(rec, 'npcLs:65') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == bahamut.displayName.MIOUNNE,
                        'pearl lines come from Miounne on the NPC linkshell')
                    assert(rec.transition and rec.transition.prog.to == 15
                        and rec.transition.milestone == 'linkshell:015',
                        'the SEQ_010 pearl read opens the trip to the fane')
                    assert(callsContain(rec, 'updateENpcs'),
                        'an advancing pearl read refreshes the ENpc list')

                    rec = readPack(10, 3)
                    assert(callsContain(rec, 'npcLs:67') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the last line of the first pack ends it')

                    rec = readPack(15, 1)
                    assert(callsContain(rec, 'npcLs:65') and rec.transition == nil,
                        'the same pack re-reads at the phase it advanced to, without advancing')

                    rec = readPack(30, 1)
                    assert(callsContain(rec, 'npcLs:112') and callsContain(rec, 'readNpcLsMsg'),
                        'the second pack opens with its first line')
                    assert(rec.transition and rec.transition.prog.to == 35
                        and rec.transition.milestone == 'linkshell:035',
                        'the SEQ_030 pearl read opens the amphitheatre trip')

                    rec = readPack(35, 4)
                    assert(callsContain(rec, 'npcLs:115') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the last line of the second pack ends it')

                    rec = readPack(20, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('arms the first pearl before the Anaidjaa transition records', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onTalk', 5, bahamut.enpcClass.ANAIDJAA)

                    assert(rec.delegated[1] == 'processEvent020', 'Anaidjaa plays processEvent020')
                    assert(rec.transition and rec.transition.prog.to == 10
                        and rec.transition.milestone == 'atrium:fye',
                        'the Anaidjaa talk advances Prog 5 -> 10')
                    assert(#rec.warps == 0, 'the Anaidjaa talk leaves the adventurer where he stands')
                    local pearlAt = callIndex(rec, 'newNpcLsMsg:1')
                    local transitionAt = callIndex(rec, 'transition:atrium:fye')
                    assert(pearlAt ~= nil and transitionAt ~= nil and pearlAt < transitionAt,
                        'the pearl call must be armed before the transition records; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('answers each armed bystander with the line its crowd map gives them', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local chatter =
                    {
                        { phase = 20, enpc = enpc.WISE_LOOKING_CONJURER, event = 'processEvent030_5' },
                        { phase = 20, enpc = enpc.SOILEINE_ECHO,         event = 'processEvent030_2' },
                        { phase = 25, enpc = enpc.SILKY_HAIRED_CONJURER, event = 'processEvent040_2' },
                        { phase = 25, enpc = enpc.DISCONCERTED_CONJURER, event = 'processEvent040_3' },
                        { phase = 40, enpc = enpc.NIALL,                 event = 'processEvent060_2' },
                        { phase = 45, enpc = enpc.YDA_SCENE,             event = 'processEvent070_2' },
                        { phase = 45, enpc = enpc.PAPALYMO_SCENE,        event = 'processEvent070_3' },
                    }
                    for _, line in ipairs(chatter) do
                        local rec = driveHook(quest, 'onTalk', line.phase, line.enpc,
                            { name = 'PrivateAreaMasterPast' })
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' bystander must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil and #rec.warps == 0,
                            'a bystander line moves neither the journal nor the adventurer')
                    end
                end)

                it('answers a Miounne reminder at every phase the table covers', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    -- Each reminder is the spoken twin of the pearl call or the
                    -- objective that covers the same stretch of the story.
                    local reminders =
                    {
                        { phase = 0,  event = 'processEvent005_2' },
                        { phase = 3,  event = 'processEvent1000_1' },
                        { phase = 4,  event = 'processEvent1000_1' },
                        { phase = 5,  event = 'processEvent010_2' },
                        { phase = 10, event = 'processEvent020_2' },
                        { phase = 15, event = 'processEvent020_2' },
                        { phase = 20, event = 'processEvent020_2' },
                        { phase = 25, event = 'processEvent020_2' },
                        { phase = 30, event = 'processEvent050_2' },
                        { phase = 35, event = 'processEvent050_2' },
                        { phase = 40, event = 'processEvent050_2' },
                        { phase = 45, event = 'processEvent050_2' },
                    }
                    for _, line in ipairs(reminders) do
                        local rec = driveHook(quest, 'onTalk', line.phase, enpc.MIOUNNE)
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' reminder must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil,
                            'the prog ' .. line.phase .. ' reminder must not move the journal')
                        assert(#rec.warps == 0,
                            'the prog ' .. line.phase .. ' reminder must not warp')
                    end
                end)

                it('hands Miounne the highest class level for the reward scene', function()
                    local quest = loadDispatchQuest(row)
                    local entry = bahamut.test.dispatch.npcRoute(quest, bahamut.zone.GRIDANIA, 'Miounne')
                    assert(entry and type(entry.onTrigger) == 'function',
                        'the turn-in must build its progressEvent per player')

                    -- Texts 279 and 280 branch on level 18, so the scene needs
                    -- the highest class level rather than the active class.
                    local levels = { [bahamut.classId.CNJ] = 20, [bahamut.classId.ARC] = 6 }
                    local asked = {}
                    local player =
                    {
                        getClassLevel = function(_self, classId)
                            asked[#asked + 1] = classId
                            return levels[classId] or 1
                        end,
                    }
                    local _, _, owned = makeFixture(60)
                    local action = entry.onTrigger(player, npcAt(bahamut.enpcClass.MIOUNNE), owned, nil, nil, nil)
                    assert(type(action) == 'table' and action.id == 'processEvent080_01',
                        'the turn-in route returns the processEvent080_01 event; got '
                        .. tostring(type(action) == 'table' and action.id or action))
                    assert(action.options[1] == 20,
                        'the reward scene argument must be the highest class level, got '
                        .. tostring(action.options[1]))
                    assert(#asked > 1,
                        'the level must be read per class id, not from the active class alone')
                end)

                it('turns the tale in at the public Miounne section route, idempotently', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    local sectionPriority
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.GRIDANIA]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEvent080_01'] then
                            completion = onFinish['processEvent080_01']
                            sectionPriority = section.priority
                        end

                        if zoneTable then
                            assert(zoneTable['Miounne'] ~= nil,
                                'the reward section routes the public Miounne actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')
                    assert(sectionPriority == bahamut.questPriority.ACTIVE,
                        'the turn-in must outrank the DEFAULT-tier side routes on Miounne')

                    local rec, player, owned = makeFixture(60)
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName, ...)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    completion(player, npc, owned, 'processEvent080_01', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward

                    local sqrwaAt = callIndex(rec, 'delegateEvent:sqrwa')
                    local transitionAt = callIndex(rec, 'transition:completion:event')
                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records; calls: '
                        .. table.concat(rec.calls, ','))
                    -- Prog 60 is the last declared phase, so the completion has
                    -- to step past it or a second attempt finds the milestone
                    -- already applied and never reaches completeQuest.
                    assert(rec.transition and rec.transition.prog.from == 60
                        and rec.transition.prog.to == 61
                        and rec.transition.journal.phase == 61
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 60 -> 61 at its recorded provenance')
                    assert(rec.completed == BECKON, 'the turn-in completes the quest by its id')
                    assert(#paid == 1 and paid[1].exp == 500 and paid[1].gil == 30000,
                        'the turn-in pays the declared reward once')
                    -- Parley rides the same reward: the client sheet grants it
                    -- from quest_new_reward.csv slot 4 of row 110008.
                    assert(type(paid[1].commands) == 'table' and #paid[1].commands == 1
                        and paid[1].commands[1] == bahamut.command.PARLEY,
                        'the turn-in teaches Parley with the reward')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')

                    paid = {}
                    graphic = nil
                    savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function() end
                    completion(player, npc, owned, 'processEvent080_01', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    assert(#paid == 0, 'a repeat turn-in must not pay the reward again')
                end)

                it('leaves the offer and the turn-in to their own registries', function()
                    local quest = loadDispatchQuest(row)

                    -- The offer owns Miounne before the quest is held and the
                    -- prog-60 section owns her at the reward, so neither phase
                    -- reaches the engine hook.
                    for _, phase in ipairs({ 65535, 60 }) do
                        local rec = driveHook(quest, 'onTalk', phase, bahamut.enpcClass.MIOUNNE)
                        assert(#rec.delegated == 0,
                            'the onTalk hook must delegate nothing at prog ' .. phase)
                        assert(rec.transition == nil and rec.completed == nil,
                            'the onTalk hook must not complete the quest at prog ' .. phase)
                    end

                    local sections = quest.sections
                    assert(#sections == 1, 'Beckon of the Elementals declares one section')
                end)
            end)
        end,
    },
}

for _, row in ipairs(dispatchRows) do
    describe(row.name, function()
        row.spec(row)
    end)
end
