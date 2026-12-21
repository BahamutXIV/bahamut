-----------------------------------
-- Dispatch fixture: Uldah
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/globals/companion.lua')

local loadDispatchQuest = bahamut.test.dispatch.loadQuest

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

local callsContain = bahamut.test.msq.entity.callsContain
local callIndex = bahamut.test.msq.handoff.callIndex

-- These two read a bare recorded list; callsContain reads a recorder.
local function list_contains(calls, needle)
    for _, call in ipairs(calls) do
        if call == needle then return true end
    end

    return false
end

local function list_match(calls, pattern)
    for _, call in ipairs(calls) do
        if call:find(pattern, 1, true) then return true end
    end

    return false
end

local function callsBetween(rec, from, to)
    local between = {}
    for index = from + 1, (to or (#rec.calls + 1)) - 1 do
        between[#between + 1] = rec.calls[index]
    end

    return between
end

local function callsMatching(rec, pattern)
    local found = {}
    for _, call in ipairs(rec.calls) do
        if call:match(pattern) then
            found[#found + 1] = call
        end
    end

    return found
end

local function callsSince(rec, mark)
    local since = {}
    for index = mark + 1, #rec.calls do
        since[#since + 1] = rec.calls[index]
    end

    return since
end

local dispatchRows =
{
    {
        name = 'Flowers for All',
        questPath = 'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Flowers for All
            -----------------------------------

            dofile('scripts/enum/modifier.lua')

            local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
            local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS

            local npcRoute = bahamut.test.dispatch.npcRoute

            -- A quest that declares its phases reads flags by name through the handle
            -- surface, so a double that stands in for one carries the same methods.
            local function mkOwnedQuest(phase, flags)
                local store = flags or {}
                local recorded = {}
                local owned =
                {
                    questId = FLOWERS_FOR_ALL,
                    _flags = store,
                    _recorded = recorded,
                    getPhase = function() return phase end,
                    getQuestFlag = function(_self, bit) return store[bit] == true end,
                    setQuestFlag = function(_self, bit, value) store[bit] = value end,
                    getFlag = bahamut.handleMethods.quest.getFlag,
                    setFlag = bahamut.handleMethods.quest.setFlag,
                    setENpc = function(_self, classId, icon, talk, emote, push)
                        recorded[classId] = { icon = icon, talk = talk, emote = emote, push = push }
                    end,
                    saveData = function() end,
                    updateENpcs = function() end,
                    clearQuestData = function() end,
                }
                return owned, store, recorded
            end

            -- A phase predicate written in the player form resolves its own owned quest, so
            -- the derivation hooks and the routes need an acting player rather than nil.
            local function mkPlayer(owned, calls, zoneId)
                calls = calls or {}
                return
                {
                    _calls = calls,
                    getID = function() return 0x5b2 end,
                    getZoneId = function() return zoneId or bahamut.zone.ULDAH_184 end,
                    getCharVar = function(_self, name)
                        return name:match('Prog$') and owned:getPhase() or 0
                    end,
                    hasQuest = function(_self, id) return id == FLOWERS_FOR_ALL end,
                    getQuest = function(_self, id) return id == FLOWERS_FOR_ALL and owned or nil end,
                    getEventResult = function() return nil end,
                    getEventName = function() return nil end,
                    -- The real tutorial-mode helpers ride sendUserData, so the widget
                    -- frames show up in the call log the way the client would see them.
                    sendUserData = function(_self, packet) calls[#calls + 1] = 'tutorialPacket:' .. tostring(packet) end,
                    runEventFunction = function() return true end,
                    endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    completeQuest = function(_self, id) calls[#calls + 1] = 'completeQuest:' .. tostring(id) end,
                    addQuest = function(_self, id) calls[#calls + 1] = 'addQuest:' .. tostring(id) end,
                    sendGameMessage = function(_self, _actor, id) calls[#calls + 1] = 'gameMessage:' .. tostring(id) end,
                    kickEvent = function() calls[#calls + 1] = 'kickEvent' end,
                    setLoginDirector = function() calls[#calls + 1] = 'setLoginDirector' end,
                    getPos = function() return { [0] = 1.0, [1] = 196.0, [2] = 87.0, [3] = 80.0 } end,
                    getZone = function()
                        return
                        {
                            contentFinished = function() calls[#calls + 1] = 'contentFinished' end,
                            createContentArea = function(_self, _player, path, actor, content, director)
                                calls[#calls + 1] = 'createContentArea:' .. tostring(actor)
                                    .. ':' .. tostring(content) .. ':' .. tostring(director)
                                return
                                {
                                    getContentDirector = function()
                                        return { startDirector = function() end }
                                    end,
                                }
                            end,
                        }
                    end,
                }
            end

            local function mkNpc(name)
                return { actorName = name, getActorClassId = function() return 0 end }
            end

            -- A dispatch pass starts the route event, then routes client finish
            -- to the section completion.
            local function driveRoute(quest, player, npc, eventType)
                local calls = player._calls
                local delegated = {}
                local oldCallClientFunction = _G.callClientFunction
                local oldWorldManager = _G.getWorldManager
                local oldStaticActor = _G.getStaticActor
                _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                    delegated[#delegated + 1] = eventName
                    calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    return true
                end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _player, area, level, _spawnType, _x, _y, _z, _rotation, zoneId)
                            calls[#calls + 1] = 'changeZone:' .. tostring(zoneId)
                                .. ':' .. tostring(area) .. ':' .. tostring(level)
                        end,
                        changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                            calls[#calls + 1] = 'changeZoneContent:' .. tostring(x) .. ':' .. tostring(y)
                                .. ':' .. tostring(z) .. ':' .. tostring(rot) .. ':' .. tostring(spawnType)
                        end,
                        movePlayerInZone = function(_self, _player, x, y, z, _rot, spawnType)
                            calls[#calls + 1] = 'movePlayerInZone:' .. tostring(x)
                                .. ':' .. tostring(y) .. ':' .. tostring(z)
                                .. ':' .. tostring(spawnType)
                        end,
                    }
                end
                _G.getStaticActor = function(name) return { actorName = name } end

                player.getEventType = function() return eventType or 1 end
                local routed = bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName)
                if routed and delegated[1] ~= nil then
                    player.getEventName = function() return delegated[#delegated] end
                    bahamut.questDispatch.tryRouteEventFinish(
                        player, npc, npc.actorName, delegated[#delegated])
                end

                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldWorldManager
                _G.getStaticActor = oldStaticActor
                return routed, delegated, calls
            end

            local talkedToAscilia = 2
            local talkedToYayatoki = 3
            local asciliaLesson = 4
            local farmhandLesson = 8
            local mistressLesson = 16

            describe('Quest dispatch', function()
                it('owns the lesson cast, the strip door, the blockers, and the handoff', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    for _, name in ipairs(
                        {
                            'Ascilia', 'Fretful_Farmhand', 'Gil_Digging_Mistress',
                            'Exit_Trigger', 'Mumpish_Miqote',
                            'Warburton', 'Rururaji', 'Big_Bellied_Barker',
                        }) do
                        assert(npcRoute(quest, bahamut.zone.ULDAH_184, name) ~= nil,
                            name .. ' should be a Flowers opener-instance route')
                    end

                    -- No spawn named blocker1/blocker2 exists at zone 184 (they only
                    -- spawn at zone 175 PrivateAreaMasterPast 3); the seq-0 section
                    -- must not declare those dead keys.
                    for _, name in ipairs({ 'Blocker1', 'Blocker2' }) do
                        assert(npcRoute(quest, bahamut.zone.ULDAH_184, name) == nil,
                            name .. ' has no zone-184 spawn and must not be a seq-0 route')
                    end

                    for _, name in ipairs(
                        {
                            'Yayatoki_MasterPast_3', 'Uldah_Opening_Exit',
                            'Keen_Eyed_Merchant', 'Large_Lunged_Laborer',
                        }) do
                        assert(npcRoute(quest, bahamut.zone.ULDAH, name) ~= nil,
                            name .. ' should be a Flowers town-area route')
                    end

                    local ascilia, lessonZone = npcRoute(quest, bahamut.zone.ULDAH_184, 'Ascilia')
                    assert(ascilia.onPush and ascilia.onTrigger,
                        'Ascilia answers both a push and a talk')
                    assert(lessonZone.onFinish['processTtrNomal003'] and
                        lessonZone.onFinish['processTtrMini001'] and
                        lessonZone.onFinish['processTtrBlkNml001'],
                        'the lesson zone table owns the talk-tutorial and door completions')
                end)

                it('derives the seq-0 icons and journal markers from one phase declaration', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local marker = bahamut.journalMarker.flowersForAll
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local function derive(flags)
                        local owned, _store, recorded = mkOwnedQuest(0, flags)
                        local player = mkPlayer(owned)
                        quest.onStateChange(player, owned)
                        local markers = {}
                        for _, id in ipairs({ quest.getJournalMarkers(player, owned) }) do
                            markers[id] = true
                        end

                        return recorded, markers
                    end

                    local recorded, markers = derive({})
                    assert(recorded[enpc.ASCILIA].icon == icon.MAP and recorded[enpc.ASCILIA].push == true,
                        'a fresh seq 0 marks Ascilia and arms her push')
                    assert(recorded[enpc.FRETFUL_FARMHAND].icon == icon.NONE and
                        recorded[enpc.GIL_DIGGING_MISTRESS].icon == icon.NONE,
                        'the farmhand and the mistress stay dark before Ascilia has spoken')
                    assert(recorded[enpc.ULDAH_EXIT_TRIGGER].icon == icon.NONE and
                        recorded[enpc.ULDAH_EXIT_TRIGGER].push == true,
                        'the strip door is armed but icon-less while a lesson is open')
                    assert(next(markers) == nil, 'no marker before Ascilia has spoken')

                    recorded, markers = derive({ [talkedToAscilia] = true })
                    assert(recorded[enpc.ASCILIA].icon == icon.MAP and recorded[enpc.ASCILIA].push == false,
                        'Ascilia keeps the objective for her follow-up, without the push')
                    assert(markers[marker.ASCILIA] and not markers[marker.FRETFUL_FARMHAND],
                        'only Ascilia is marked after her opening talk')

                    recorded, markers = derive({ [talkedToAscilia] = true, [asciliaLesson] = true })
                    assert(recorded[enpc.ASCILIA].icon == icon.NONE and
                        recorded[enpc.FRETFUL_FARMHAND].icon == icon.MAP,
                        'the farmhand lights on his own step')
                    assert(markers[marker.FRETFUL_FARMHAND] and not markers[marker.ASCILIA],
                        'the marker follows the icon to the farmhand')

                    recorded, markers = derive(
                        {
                            [talkedToAscilia] = true, [asciliaLesson] = true, [farmhandLesson] = true,
                        })
                    assert(recorded[enpc.GIL_DIGGING_MISTRESS].icon == icon.MAP and
                        recorded[enpc.FRETFUL_FARMHAND].icon == icon.NONE,
                        'the mistress follows the farmhand')
                    assert(markers[marker.GIL_DIGGING_MISTRESS] and not markers[marker.FRETFUL_FARMHAND],
                        'the marker follows the icon to the mistress')

                    recorded, markers = derive(
                        {
                            [asciliaLesson] = true, [farmhandLesson] = true, [mistressLesson] = true,
                        })
                    assert(recorded[enpc.ULDAH_EXIT_TRIGGER].icon == icon.HIDE,
                        'the door hides its icon once the three lessons are done')
                    -- Ascilia's opening talk gates the whole strip: a lesson word without it
                    -- (a GM-seeded or migrated character) must leave the crowd dark.
                    recorded, markers = derive({ [asciliaLesson] = true })
                    assert(recorded[enpc.FRETFUL_FARMHAND].icon == icon.NONE,
                        'the farmhand stays dark until Ascilia has been talked to')
                    assert(next(markers) == nil,
                        'no marker survives without Ascilia\'s opening talk')

                    recorded = derive({ [farmhandLesson] = true })
                    assert(recorded[enpc.GIL_DIGGING_MISTRESS].icon == icon.NONE,
                        'the mistress stays dark until Ascilia has been talked to')
                end)

                it('derives the seq-10 icons and markers, Yayatoki first then the guild', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local marker = bahamut.journalMarker.flowersForAll
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local owned, _store, recorded = mkOwnedQuest(10, {})
                    local player = mkPlayer(owned)
                    quest.onStateChange(player, owned)
                    local markers = { quest.getJournalMarkers(player, owned) }
                    assert(recorded[enpc.YAYATOKI].icon == icon.MAP, 'Yayatoki is marked before his talk')
                    assert(recorded[enpc.OPENING_EXIT].icon == icon.HIDE and
                        recorded[enpc.OPENING_EXIT].push == true and
                        recorded[enpc.OPENING_EXIT].talk == false,
                        'the guild exit is a hidden-icon push')
                    assert(markers[1] == marker.YAYATOKI and markers[2] == marker.ADV_GUILD,
                        'seq 10 marks Yayatoki, then the Adventurers Guild')

                    owned, _store, recorded = mkOwnedQuest(10, { [talkedToYayatoki] = true })
                    player = mkPlayer(owned)
                    quest.onStateChange(player, owned)
                    markers = { quest.getJournalMarkers(player, owned) }
                    assert(recorded[enpc.YAYATOKI].icon == icon.NONE, 'Yayatoki clears after his talk')
                    assert(markers[1] == marker.ADV_GUILD and markers[2] == nil,
                        'only the guild marker survives his talk')
                end)

                it('routes Ascilia to her follow-up lesson and latches the lesson flag', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local owned, store = mkOwnedQuest(0, { [talkedToAscilia] = true })
                    local player = mkPlayer(owned)

                    local routed, delegated = driveRoute(quest, player, mkNpc('Ascilia'))

                    assert(routed, 'Ascilia should route at seq 0')
                    assert(delegated[1] == 'processTtrMini001',
                        'a second talk plays the mini tutorial, got ' .. tostring(delegated[1]))
                    assert(store[asciliaLesson] == true, 'the mini tutorial latches AsciliaLessonDone')
                end)

                it('bounces the strip door while a lesson is open, inside the tutorial widget', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local owned = mkOwnedQuest(0, {})
                    local player = mkPlayer(owned)

                    local _routed, delegated, calls = driveRoute(quest, player, mkNpc('Exit_Trigger'), 2)

                    assert(delegated[1] == 'processTtrBlkNml001',
                        'the blocked push plays the door dialogue, got ' .. tostring(delegated[1]))
                    -- The widget frames the route that builds the dialogue action; dispatch
                    -- performs that action afterwards, which is the order retail shipped.
                    assert(calls[1] == 'tutorialPacket:9' and calls[2] == 'tutorialPacket:7' and
                        calls[3] == 'delegateEvent:processTtrBlkNml001',
                        'the tutorial widget wraps the blocked route, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'movePlayerInZone:-22:196:87:nil'),
                        'the answer bounces the player back onto the strip, calls: ' .. table.concat(calls, ','))
                    assert(not list_contains(calls, 'createContentArea:man0u01:SimpleContent30079:Quest/QuestDirectorMan0u001'),
                        'an unfinished tutorial must not enter the instance')
                end)

                it('takes the finished tutorial into the instance with a silent handoff', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local owned = mkOwnedQuest(0,
                        {
                            [talkedToAscilia] = true,
                            [asciliaLesson] = true,
                            [farmhandLesson] = true,
                            [mistressLesson] = true,
                        })
                    local player = mkPlayer(owned)

                    local _routed, delegated, calls = driveRoute(quest, player, mkNpc('Exit_Trigger'), 2)

                    -- A push slice has no transition slot, so the handoff is silent.
                    assert(#delegated == 0,
                        'the finished door must not delegate any dialogue, delegated: ' .. table.concat(delegated, ','))
                    assert(list_contains(calls, 'createContentArea:man0u01:SimpleContent30079:Quest/QuestDirectorMan0u001'),
                        'the finished tutorial creates the goobbue instance, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'changeZoneContent:-24.34:192:34.22:0.78:16'),
                        'the instance warp keeps its pinned entry, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'endEvent'),
                        'the handoff still closes the event before the zone change, calls: ' .. table.concat(calls, ','))
                    assert(not list_contains(calls, 'movePlayerInZone:-22:196:87:nil'),
                        'a finished tutorial must not also bounce')
                end)

                -- The seq-10 door is shut for good, so its Exit_Trigger route reads
                -- getPos directly rather than going through a completion. getPos is
                -- zero-indexed, so [2] is z and [3] is rotation; this pins that read and
                -- must fail if it reverts to [3].
                it('exitDoorOnTrigger reads getPos[2] for z, splitting the strip and plaza bounce', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local route
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.ULDAH]
                        if npcs and npcs['Exit_Trigger'] and section.check and section.check(nil, 10) then
                            route = npcs['Exit_Trigger']
                        end
                    end

                    assert(route and route.onTrigger,
                        'the seq-10 door must register its own Exit_Trigger route')

                    local function driveStripDoor(posZ)
                        local calls = {}
                        -- [3] holds rotation (80 here); a revert to reading [3] for z
                        -- would land in the strip branch for every case below.
                        local player = { getPos = function() return { [0] = 1.0, [1] = 196.0, [2] = posZ, [3] = 80.0 } end }
                        local oldCallClientFunction = _G.callClientFunction
                        local oldWorldManager = _G.getWorldManager
                        local oldStaticActor = _G.getStaticActor
                        _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                            calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        end
                        _G.getWorldManager = function()
                            return
                            {
                                movePlayerInZone = function(_self, _player, x, y, z, _rot, spawnType)
                                    calls[#calls + 1] = 'movePlayerInZone:' .. tostring(x)
                                        .. ':' .. tostring(y) .. ':' .. tostring(z)
                                        .. ':' .. tostring(spawnType)
                                end,
                            }
                        end
                        _G.getStaticActor = function(name) return { actorName = name } end

                        route.onTrigger(player)

                        _G.callClientFunction = oldCallClientFunction
                        _G.getWorldManager = oldWorldManager
                        _G.getStaticActor = oldStaticActor
                        return calls
                    end

                    local stripCalls = driveStripDoor(87)
                    assert(list_contains(stripCalls, 'delegateEvent:processTtrBlkNml002'),
                        'z=87 must delegate the strip dialogue, calls: ' .. table.concat(stripCalls, ','))
                    assert(list_contains(stripCalls, 'movePlayerInZone:-22.81:196:87.82:nil'),
                        'z=87 must bounce back into the strip, calls: ' .. table.concat(stripCalls, ','))

                    local plazaCalls = driveStripDoor(116)
                    assert(list_contains(plazaCalls, 'delegateEvent:processTtrBlkNml003'),
                        'z=116 must delegate the plaza dialogue, calls: ' .. table.concat(plazaCalls, ','))
                    assert(list_contains(plazaCalls, 'movePlayerInZone:-0.3:196:116:nil'),
                        'z=116 must bounce back to the plaza, calls: ' .. table.concat(plazaCalls, ','))
                end)

                it('hands off to Court in the Sands from the guild exit', function()
                    local quest = loadDispatchQuest(row, { tutorial = true })
                    local owned = mkOwnedQuest(10, {})
                    -- The handoff door lives in the town private area, not the opener.
                    local player = mkPlayer(owned, nil, bahamut.zone.ULDAH)

                    local _routed, delegated, calls = driveRoute(
                        quest, player, mkNpc('Uldah_Opening_Exit'))

                    assert(delegated[1] == 'processEventMomodiStart',
                        'the handoff plays the Momodi opener on the granted actor, got ' .. tostring(delegated[1]))
                    assert(list_contains(calls, 'completeQuest:' .. FLOWERS_FOR_ALL) and
                        list_contains(calls, 'addQuest:' .. COURT_IN_THE_SANDS),
                        'the exit completes 110009 and adds 110010, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'gameMessage:329') and list_contains(calls, 'gameMessage:330'),
                        'the handoff keeps both journal messages')
                    assert(list_contains(calls, 'changeZone:175:PrivateAreaMasterPast:4'),
                        'the handoff warps into the guild private area, calls: ' .. table.concat(calls, ','))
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
                    local player =
                    {
                        getID = function() return 0x5b2 end,
                        getQuest = function(_self, id)
                            assert(id == FLOWERS_FOR_ALL)
                            lookups = lookups + 1
                            return lookups == 1 and stale or fresh
                        end,
                        isDiscipleOfMagic = function() return false end,
                        isDiscipleOfWar = function() return false end,
                        isDiscipleOfHand = function() return true end,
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
                        if eventName == 'processEvent020' then
                            assert(targetQuest == fresh,
                                'tutorial handoff must use the post-yield quest handle')
                            assert(select('#', ...) == 3,
                                'the final stage keeps the client three-nil tail')
                        end

                        if eventName == 'processTtrBtl001' then
                            assert(select('#', ...) == 0,
                                'the Uldah fight stage delegates with no argument tail')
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
                        'tutorial waiter must complete through a coroutineComplete transition')
                    assert(lookups >= 4, 'tutorial waiter should refresh after each yield')
                    assert(calls[1] == 'processTtrBtl001' and calls[2] == 'processEvent020',
                        'the Uldah flow delegates the fight then the final event, got ' .. table.concat(calls, ','))
                end)
            end)
        end,
    },
    {
        name = 'Court in the Sands',
        questPath = 'scripts/quests/main_scenario/Uldah/02_Court_in_the_Sands.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Court in the Sands
            -----------------------------------

            dofile('scripts/enum/message_type.lua')

            local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
            local npcRoute = bahamut.test.dispatch.npcRoute

            -- A quest that declares its phases reads flags and counters through the handle
            -- surface, so a double that stands in for one carries the same methods.
            local function mkOwnedQuest(phase, counters, flags)
                local store = flags or {}
                local slots = counters or {}
                local recorded = {}
                local calls = {}
                return
                {
                    questId = COURT_IN_THE_SANDS,
                    _recorded = recorded,
                    _calls = calls,
                    _flags = store,
                    _counters = slots,
                    getPhase = function() return phase end,
                    getQuestFlag = function(_self, bit) return store[bit] == true end,
                    setQuestFlag = function(_self, bit, value) store[bit] = value end,
                    getFlag = bahamut.handleMethods.quest.getFlag,
                    setFlag = bahamut.handleMethods.quest.setFlag,
                    getCounter = function(_self, slot) return slots[slot] or 0 end,
                    setCounter = function(_self, slot, value)
                        slots[slot] = value
                        calls[#calls + 1] = 'setCounter:' .. slot .. ':' .. tostring(value)
                    end,
                    incrementCounter = function(_self, slot, delta)
                        slots[slot] = (slots[slot] or 0) + (delta or 1)
                        calls[#calls + 1] = 'incrementCounter:' .. slot
                    end,
                    setENpc = function(_self, classId, icon, talk, emote, push)
                        recorded[classId] = { icon = icon, talk = talk, emote = emote, push = push }
                        calls[#calls + 1] = 'setENpc:' .. classId .. ':' .. tostring(icon)
                    end,
                    updateENpcs = function() calls[#calls + 1] = 'updateENpcs' end,
                    saveData = function() end,
                    getNpcLsFrom = function() return 0 end,
                    newNpcLsMsg = function(_self, sheetRow) calls[#calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow) end,
                    readNpcLsMsg = function() calls[#calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function() calls[#calls + 1] = 'endOfNpcLsMsgs' end,
                    nextPhase = function(_self, value) calls[#calls + 1] = 'nextPhase:' .. tostring(value) end,
                    transition = function(_self, spec)
                        calls[#calls + 1] = 'transition:' .. tostring(spec.milestone)
                        return 'applied'
                    end,
                }
            end

            local function mkPlayer(owned, zoneId)
                local calls = owned._calls
                local charVars = {}
                return
                {
                    _calls = calls,
                    getID = function() return 0x5c3 end,
                    getZoneId = function() return zoneId or bahamut.zone.ULDAH end,
                    getCharVar = function(_self, name)
                        if charVars[name] ~= nil then
                            return charVars[name]
                        end

                        return name:match('Prog$') and owned:getPhase() or 0
                    end,
                    setCharVar = function(_self, name, value)
                        charVars[name] = value
                        calls[#calls + 1] = 'setCharVar:' .. tostring(name) .. ':' .. tostring(value)
                    end,
                    hasQuest = function(_self, id) return id == COURT_IN_THE_SANDS end,
                    getQuest = function(_self, id) return id == COURT_IN_THE_SANDS and owned or nil end,
                    getEventResult = function() return nil end,
                    getEventName = function() return nil end,
                    getEventType = function() return 1 end,
                    runEventFunction = function() return true end,
                    endEvent = function() calls[#calls + 1] = 'endEvent' end,
                    completeQuest = function() calls[#calls + 1] = 'completeQuest' end,
                    addDirector = function() calls[#calls + 1] = 'addDirector' end,
                    kickEvent = function() calls[#calls + 1] = 'kickEvent' end,
                    setLoginDirector = function() calls[#calls + 1] = 'setLoginDirector' end,
                    sendGameMessage = function(_self, _owner, id, _logType, param)
                        calls[#calls + 1] = 'gameMessage:' .. tostring(id)
                            .. (param ~= nil and (':' .. tostring(param)) or '')
                    end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, id, _messageType, displayId)
                        calls[#calls + 1] = 'pearlMessage:' .. tostring(id) .. ':' .. tostring(displayId)
                    end,
                    getPos = function() return { [0] = 1.0, [1] = 2.0, [2] = 3.0, [3] = 0.5 } end,
                    getZone = function()
                        return
                        {
                            contentFinished = function() calls[#calls + 1] = 'contentFinished' end,
                            createDirector = function(_self, classPath, eventless)
                                assert(classPath == 'AfterQuestWarpDirector' and eventless == false)
                                calls[#calls + 1] = 'createNoticeDirector'
                                return { startDirector = function() calls[#calls + 1] = 'startNoticeDirector' end }
                            end,
                            createContentArea = function(_self, _player, _path, actor, content, director, zoneId)
                                calls[#calls + 1] = 'createContentArea:' .. tostring(actor)
                                    .. ':' .. tostring(content) .. ':' .. tostring(director)
                                    .. ':' .. tostring(zoneId)
                                return
                                {
                                    getContentDirector = function()
                                        return { startDirector = function() end }
                                    end,
                                }
                            end,
                        }
                    end,
                }
            end

            local function mkNpc(name, classId)
                return { actorName = name, getActorClassId = function() return classId or 0 end }
            end

            -- One dispatch pass: the route starts its event the way a zone script does, then
            -- the completion routes the way the live path actually delivers it. A
            -- progressEvent push always parks, so the live completion is the coroutine
            -- resume (finishKey 'coroutineComplete'); 'eventFinish' drives the same
            -- section through the client-finish key instead, for coverage of both.
            local function driveRoute(player, npc, eventType, grants, eventResult, finishKey)
                local calls = player._calls
                player.getEventResult = function() return eventResult end
                local delegated = {}
                local oldCallClientFunction = _G.callClientFunction
                local oldWorldManager = _G.getWorldManager
                local oldWorldMaster = _G.getWorldMaster
                local oldGrant = bahamut.questReward and bahamut.questReward.grant
                _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                    delegated[#delegated + 1] = eventName
                    calls[#calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    return true
                end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _player, area, level, spawnType, x, y, z, rot, zoneId)
                            calls[#calls + 1] = 'changeZone:' .. tostring(zoneId) .. ':' .. tostring(area)
                                .. ':' .. tostring(level) .. ':' .. tostring(spawnType)
                                .. ':' .. tostring(x) .. ':' .. tostring(y) .. ':' .. tostring(z)
                                .. ':' .. tostring(rot)
                        end,
                        changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                            calls[#calls + 1] = 'changeZoneContent:' .. tostring(x) .. ':' .. tostring(y)
                                .. ':' .. tostring(z) .. ':' .. tostring(rot) .. ':' .. tostring(spawnType)
                        end,
                    }
                end
                _G.getWorldMaster = function() return {} end
                bahamut.questReward = bahamut.questReward or {}
                bahamut.questReward.grant = function(_player, reward)
                    grants = grants or {}
                    grants[#grants + 1] = reward
                    calls[#calls + 1] = 'grant:' .. tostring(reward.gil) .. ':' .. tostring(reward.exp)
                end

                player.getEventType = function() return eventType or 1 end
                local routed = bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName)
                if routed and delegated[1] ~= nil then
                    player.getEventName = function() return delegated[#delegated] end
                    if finishKey == 'coroutineComplete' then
                        bahamut.questDispatch.tryRouteCoroutineComplete(
                            player, npc, npc.actorName, delegated[#delegated])
                    else
                        bahamut.questDispatch.tryRouteEventFinish(
                            player, npc, npc.actorName, delegated[#delegated])
                    end
                end

                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldWorldManager
                _G.getWorldMaster = oldWorldMaster
                if oldGrant ~= nil then
                    bahamut.questReward.grant = oldGrant
                end

                return routed, delegated, calls
            end

            local maddenedCalmed = 1
            local stagePaid = 2

            describe('Quest dispatch', function()
                it('owns every beat group, and keeps Otopa Pottopa at the sanctioned tier', function()
                    local quest = loadDispatchQuest(row)
                    assert(#quest.sections >= 20, 'Court should declare every route group')

                    local momodi, _zone, opening = npcRoute(quest, bahamut.zone.ULDAH, 'Momodi')
                    assert(momodi and momodi.onTrigger, 'the opening Momodi route must be section-owned')
                    assert(opening.priority == nil,
                        'a Court beat takes the literal ACTIVE default rather than naming a tier')
                    assert(npcRoute(quest, bahamut.zone.CENTRAL_THANALAN, 'Gate_Trig') ~= nil,
                        'the escort gate must be section-owned')

                    local otopa, _otopaZone, otopaSection = npcRoute(quest, bahamut.zone.ULDAH, 'Otopa_Pottopa')
                    assert(otopa ~= nil and otopaSection.priority == bahamut.questPriority.DEFAULT,
                        'the Otopa starter keeps the sanctioned DEFAULT route it shares with Ring of Deceit')
                end)

                it('declares named coliseum and escort content areas with their wire routing', function()
                    local quest = loadDispatchQuest(row)
                    local areas = quest.contentAreas
                    assert(areas and areas.coliseum and areas.escort,
                        'Court must declare both named content areas')
                    assert(areas.coliseum.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and areas.coliseum.actor == 'Man0u101'
                        and areas.coliseum.content == 'SimpleContentMan0u101'
                        and areas.coliseum.contentZoneId == 209,
                        'coliseum declaration must preserve its wire values and zone')
                    assert(areas.escort.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and areas.escort.actor == 'Man0u102'
                        and areas.escort.content == 'SimpleContentMan0u102'
                        and areas.escort.contentZoneId == 170
                        and areas.escort.from == 'currentArea'
                        and areas.escort.director == 'Quest/QuestDirectorMan0u102',
                        'escort declaration must preserve currentArea and director override')
                    assert(bahamut.director._byClassPath['Quest/QuestDirectorMan0u102'] == quest,
                        'the escort director class must alias onto the same definition')
                end)

                it('delegates every routed event to the owned quest, not the populace NPC', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(0)
                    local player = mkPlayer(owned)
                    local npc = mkNpc('Man0u1_Qs_Thancred')
                    local checked = 0
                    for _, section in ipairs(quest.sections) do
                        for zoneId, npcs in pairs(section) do
                            if type(zoneId) == 'number' then
                                for name, handlers in pairs(npcs) do
                                    if name ~= 'onFinish' then
                                        local trigger = bahamut.actionParser.isAction(handlers)
                                            and handlers or handlers.onTrigger
                                        if type(trigger) == 'function' then
                                            trigger = trigger(player, npc, owned)
                                        end

                                        if type(trigger) == 'table' and trigger.id ~= nil then
                                            checked = checked + 1
                                            assert(trigger.eventActorQuestId == quest.questId,
                                                'route ' .. tostring(trigger.id)
                                                .. ' must delegate to the owned quest')
                                        end
                                    end
                                end
                            end
                        end
                    end

                    assert(checked >= 40,
                        'every declared dialogue route must be covered, got ' .. checked)
                end)

                it('starts the opening event before its completion-owned transition', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(0)
                    local transitions = {}
                    owned.transition = function(_self, spec)
                        transitions[#transitions + 1] = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned)

                    local routed, delegated, calls = driveRoute(player, mkNpc('Momodi'))

                    assert(routed and delegated[1] == 'processEvent010',
                        'the opening talk plays processEvent010, got ' .. tostring(delegated[1]))
                    assert(#transitions == 1 and transitions[1].milestone == 'opening:momodi'
                        and transitions[1].prog.from == 0 and transitions[1].prog.to == 5
                        and transitions[1].journal.phase == 5,
                        'the completion moves Prog and the journal together')
                    assert(transitions[1].cause == 'eventFinish',
                        'the framework supplies the provenance, got ' .. tostring(transitions[1].cause))
                    assert(list_contains(calls, 'updateENpcs'),
                        'an applied transition must re-derive the ENpc cast')
                    assert(list_contains(calls, 'newNpcLsMsg:1'),
                        'the opening beat grants the pending pearl call once')
                    assert(list_match(calls, 'changeZone:175:nil:0:15:1:2:3:0.5'),
                        'the beat reloads the public guild at the player position, calls: '
                        .. table.concat(calls, ','))
                end)

                it('routes Momodi from Prog when the journal phase diverges', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(5)
                    local player = mkPlayer(owned)
                    -- Prog is the routing source: a journal still reading 0 must not replay
                    -- the opening beat.
                    player.getCharVar = function(_self, name)
                        return name:match('Prog$') and 5 or 0
                    end

                    local _routed, delegated = driveRoute(player, mkNpc('Man0u1_Momodi'))
                    assert(delegated[1] == 'processEvent010_2',
                        'Prog 5 selects the pending-call dialogue, got ' .. tostring(delegated[1]))
                end)

                it('routes the private-area Momodi double through the same opening beat', function()
                    local quest = loadDispatchQuest(row)

                    local route = npcRoute(quest, bahamut.zone.ULDAH, 'Momodi_MasterPast_4')
                    assert(route and route.onSpawnGraphic == 0x2,
                        'the private-area double keeps its fixed quest-graphic bubble')

                    local owned = mkOwnedQuest(0)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned, bahamut.zone.ULDAH_209)
                    local routed, delegated = driveRoute(player, mkNpc('Momodi_MasterPast_4'))
                    assert(routed and delegated[1] == 'processEvent010',
                        'the private-area double should delegate processEvent010, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec and owned._lastSpec.milestone == 'opening:momodi',
                        'the private-area double should apply the shared opening milestone')

                    -- SEQ_005 has already moved on; the double must not replay the opener.
                    local movedOwned = mkOwnedQuest(5)
                    local movedPlayer = mkPlayer(movedOwned, bahamut.zone.ULDAH_209)
                    movedPlayer.getCharVar = function(_self, name)
                        return name:match('Prog$') and 5 or 0
                    end
                    assert(not bahamut.questDispatch.findActiveRoute(movedPlayer, 'Momodi_MasterPast_4'),
                        'the private-area double should not route once SEQ_005 has started')
                end)

                it('pays the flower sale once on the counter it moves', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(15)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned)

                    local _routed, delegated, calls = driveRoute(player, mkNpc('Elecotte'))
                    assert(delegated[1] == 'processEvent020',
                        'the first sale plays processEvent020, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec.milestone == 'gladiator:flower' and
                        owned._lastSpec.journal.counters == nil,
                        'the sale milestone carries no counter payload')
                    assert(owned._counters[quest.counters.goldsmith] == 1,
                        'the sale writes the goldsmith counter outside the transition')
                    assert(list_contains(calls, 'grant:2000:nil'),
                        'the sale pays 2000 gil, calls: ' .. table.concat(calls, ','))

                    -- A repeat talk answers the follow-up dialogue and pays nothing.
                    local repeatOwned = mkOwnedQuest(15, { [quest.counters.goldsmith] = 1 })
                    local repeatPlayer = mkPlayer(repeatOwned)
                    local _routed2, repeated, repeatCalls = driveRoute(repeatPlayer, mkNpc('Elecotte'))
                    assert(repeated[1] == 'processEvent020_2',
                        'a sold flower answers the follow-up dialogue, got ' .. tostring(repeated[1]))
                    assert(not list_match(repeatCalls, 'grant:'), 'a repeat talk must not pay again')
                end)

                it('re-arms the arena gate for an abandoned coliseum match', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    -- Step 3 is the mid-duty state: the rebuild keeps the counter and
                    -- re-arms the arena push so an abandoned match can restart.
                    local owned = mkOwnedQuest(15, { [quest.counters.gladiator] = 3 })
                    local player = mkPlayer(owned)
                    quest.onStateChange(player, owned)
                    assert(owned._counters[quest.counters.gladiator] == 3,
                        'the mid-duty rebuild keeps the gladiator step')
                    assert(owned._recorded[enpc.ARENA_TRIGGER].icon == icon.HIDE and
                        owned._recorded[enpc.ARENA_TRIGGER].push == true,
                        'the mid-duty state re-arms the arena gate push')
                end)

                it('derives the gladiator and miner markers from the phase declarations', function()
                    local quest = loadDispatchQuest(row)
                    local marker = bahamut.journalMarker.courtInTheSands

                    local function markers(phase, counters, flags)
                        local owned = mkOwnedQuest(phase, counters, flags)
                        local player = mkPlayer(owned)
                        local out = {}
                        for _, id in ipairs({ quest.getJournalMarkers(player, owned) }) do
                            out[id] = true
                        end

                        return out
                    end

                    local set = markers(0)
                    assert(set[marker.MOMODI], 'the opening marks Momodi')
                    set = markers(15, { [quest.counters.goldsmith] = 0, [quest.counters.gladiator] = 0 })
                    assert(set[marker.ESHTAIME] and set[marker.COLISEUM],
                        'phase 15 marks both errands while each is open')
                    set = markers(15, { [quest.counters.goldsmith] = 1, [quest.counters.gladiator] = 5 })
                    assert(not set[marker.ESHTAIME] and not set[marker.COLISEUM],
                        'both errands clear once done')
                    set = markers(57, { [quest.counters.manicStep] = 0 })
                    assert(set[marker.MANIC_MINER] and not set[marker.MADDENED_MINER],
                        'the Manic Miner is marked first')
                    set = markers(57, { [quest.counters.manicStep] = 3 })
                    assert(set[marker.MADDENED_MINER] and not set[marker.MANIC_MINER],
                        'the Maddened Miner closes the beat')
                    set = markers(57, { [quest.counters.manicStep] = 3 }, { [maddenedCalmed] = true })
                    assert(not set[marker.MADDENED_MINER], 'a calmed pair marks nothing')
                end)

                it('arms the miners by their beat and keeps the early beckon answerable', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local owned = mkOwnedQuest(57, { [quest.counters.manicStep] = 0 })
                    local player = mkPlayer(owned)
                    quest.onStateChange(player, owned)
                    assert(owned._recorded[enpc.MANIC_MINER].icon == icon.MAP and
                        owned._recorded[enpc.MANIC_MINER].emote == true,
                        'the Manic Miner holds the objective and his emote channel')
                    assert(owned._recorded[enpc.MADDENED_MINER].icon == icon.NONE and
                        owned._recorded[enpc.MADDENED_MINER].emote == true,
                        'the Maddened Miner has no icon yet but still answers an early beckon')
                    assert(owned._recorded[enpc.FLHAMINN_SCENE].emote == false,
                        'F\'lhaminn\'s emote channel is disarmed once the miner beat starts')
                end)

                it('answers each stage bystander with its own scene line at the miner beat', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local cases =
                    {
                        { name = 'Man0u1_Maudlin_Miner',     class = enpc.MAUDLIN_MINER,     event = 'processEvent050_3' },
                        { name = 'Man0u1_Mocking_Miner',     class = enpc.MOCKING_MINER,     event = 'processEvent050_4' },
                        { name = 'Man0u1_Muscular_Miner',    class = enpc.MUSCULAR_MINER,    event = 'processEvent050_7' },
                        { name = 'Man0u1_Displeased_Dancer', class = enpc.DISPLEASED_DANCER, event = 'processEvent050_6' },
                    }
                    for _, case in ipairs(cases) do
                        local owned = mkOwnedQuest(57, { [quest.counters.manicStep] = 0 })
                        local player = mkPlayer(owned)
                        local npc = mkNpc(case.name, case.class)
                        local _routed, delegated = driveRoute(player, npc, 1)
                        assert(delegated[1] == case.event,
                            case.name .. ' answers ' .. case.event .. ', got ' .. tostring(delegated[1]))
                    end
                end)

                it('records the exact manic-miner emote step milestone', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(57, { [quest.counters.manicStep] = 0 })
                    local transitions = {}
                    owned.transition = function(_self, spec)
                        transitions[#transitions + 1] = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned)
                    local npc = mkNpc('Man0u1_Manic_Miner',
                        bahamut.enpcClass.MANIC_MINER)

                    -- The client names the emote it performed; step 6 is the first of the
                    -- three the Manic Miner answers to.
                    player.getEventName = function() return 'emoteDefault6' end
                    local _routed, delegated = driveRoute(player, npc, 3)

                    assert(delegated[1] == 'processEvent055_3',
                        'the sixth emote answers processEvent055_3, got ' .. tostring(delegated[1]))
                    assert(#transitions == 1 and transitions[1].milestone == 'calm:step6',
                        'the first manic completion records calm:step6, got '
                        .. tostring(transitions[1] and transitions[1].milestone))
                    assert(transitions[1].journal.counters[quest.counters.manicStep] == 1,
                        'the step moves the manic counter to 1')
                end)

                it('closes the calming beat on the maddened beckon and reloads the scene', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(57, { [quest.counters.manicStep] = 3 })
                    local player = mkPlayer(owned)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        player._calls[#player._calls + 1] = 'transition:' .. spec.milestone
                        return 'applied'
                    end
                    local npc = mkNpc('Man0u1_Maddened_Miner',
                        bahamut.enpcClass.MADDENED_MINER)
                    player.getEventName = function() return 'emoteDefault2' end

                    local _routed, delegated, calls = driveRoute(player, npc, 3)

                    assert(delegated[1] == 'processEvent056_2',
                        'the beckon answers processEvent056_2, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec.milestone == 'calm:complete' and owned._lastSpec.prog.to == 58,
                        'the closing beckon advances to the recovered scene')
                    assert(owned._flags[maddenedCalmed] == true,
                        'the closing beckon latches the named flag')
                    assert(list_contains(calls, 'delegateEvent:processEvent060'),
                        'the completion plays the recovered scene, calls: ' .. table.concat(calls, ','))
                    -- Prog only advances from a completed slice, so the scene's
                    -- park must resume before calm:complete records.
                    local sceneAt, transitionAt
                    for index, call in ipairs(calls) do
                        if call == 'delegateEvent:processEvent060' then sceneAt = sceneAt or index end

                        if call == 'transition:calm:complete' then transitionAt = transitionAt or index end
                    end

                    assert(sceneAt ~= nil and transitionAt ~= nil and sceneAt < transitionAt,
                        'calm:complete must record after processEvent060, calls: ' .. table.concat(calls, ','))
                    assert(list_match(calls, 'changeZone:209:PrivateAreaMasterPast:8:15:-106.69:194.2:322.54:-0.275'),
                        'the completion reloads into 209/PA8, calls: ' .. table.concat(calls, ','))
                end)

                it('starts the escort on the coroutine-resume completion the parked push delivers', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(60)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned, bahamut.zone.CENTRAL_THANALAN)
                    player.currentArea = player:getZone()

                    -- A quest:progressEvent push always parks, so the live completion is
                    -- the coroutine resume (routeEventCompletionAfterResume's
                    -- 'onCoroutineComplete' key), never the client's own event finish.
                    local _routed, delegated, calls =
                        driveRoute(player, mkNpc('Gate_Trig'), 2, nil, 1, 'coroutineComplete')

                    assert(delegated[1] == 'contentsJoinAskInBasaClass',
                        'the gate push opens the duty confirm, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec ~= nil and owned._lastSpec.milestone == 'escort:start' and
                        owned._lastSpec.prog.to == 65,
                        'the duty entry owns the advance to 65')
                    assert(list_contains(calls, 'createContentArea:Man0u102:SimpleContentMan0u102:Quest/QuestDirectorMan0u102:170'),
                        'the escort creates its own content area, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'delegateEvent:processEvent075'),
                        'man0u175 processEvent075 is the single gate greeting')
                    assert(list_match(calls, 'changeZoneContent:-34.5:183:-68.9:-3:16'),
                        'the duty warp keeps its pinned entry, calls: ' .. table.concat(calls, ','))

                    -- onFinish answers both completion causes (the coroutine resume
                    -- above and, were it ever reached, a client event finish); no
                    -- separate onEventFinish/onCoroutineComplete key should exist.
                    local gate = npcRoute(quest, bahamut.zone.CENTRAL_THANALAN, 'Gate_Trig')
                    assert(gate.onFinish ~= nil and gate.onEventFinish == nil and
                        gate.onCoroutineComplete == nil,
                        'the escort completion is declared on the shared onFinish hook')
                end)

                it('records the escort transition after the duty greeting parks, not before', function()
                    local owned = mkOwnedQuest(60)
                    local player = mkPlayer(owned, bahamut.zone.CENTRAL_THANALAN)
                    player.currentArea = player:getZone()

                    -- Delegate before transitioning; a reparked slice cannot transition.
                    local _routed, _delegated, calls =
                        driveRoute(player, mkNpc('Gate_Trig'), 2, nil, 1, 'coroutineComplete')

                    local delegateAt, transitionAt
                    for index, call in ipairs(calls) do
                        if call == 'delegateEvent:processEvent075' then delegateAt = delegateAt or index end

                        if call == 'transition:escort:start' then transitionAt = transitionAt or index end
                    end

                    assert(delegateAt ~= nil and transitionAt ~= nil and delegateAt < transitionAt,
                        'delegateEvent:processEvent075 must precede transition:escort:start, calls: '
                        .. table.concat(calls, ','))
                end)

                it('does not start the escort on a declined duty confirm', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(60)
                    local transitions = {}
                    owned.transition = function(_self, spec)
                        transitions[#transitions + 1] = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned, bahamut.zone.CENTRAL_THANALAN)
                    player.currentArea = player:getZone()

                    local _routed, delegated, calls = driveRoute(player, mkNpc('Gate_Trig'), 2, nil, 0)

                    assert(delegated[1] == 'contentsJoinAskInBasaClass',
                        'a declined confirm still opens the window')
                    assert(#transitions == 0, 'a declined confirm must not advance the journal')
                    assert(not list_match(calls, 'createContentArea'),
                        'a declined confirm must not create the escort content area, calls: '
                        .. table.concat(calls, ','))
                    assert(not list_match(calls, 'changeZoneContent'),
                        'a declined confirm must not warp into the duty')
                    assert(list_contains(calls, 'endEvent'), 'a declined confirm still closes the window')
                end)

                it('enters the coliseum only on an accepted duty confirm', function()
                    local quest = loadDispatchQuest(row)

                    local accepted = mkOwnedQuest(15, { [quest.counters.gladiator] = 2 })
                    local acceptedPlayer = mkPlayer(accepted)
                    local _routedYes, delegatedYes, acceptedCalls = driveRoute(
                        acceptedPlayer, mkNpc('Man0u1_Coliseum_Entry_Trig'), 2, nil, 1)
                    assert(delegatedYes[1] == 'contentsJoinAskInBasaClass',
                        'the armed gate opens the duty confirm, got ' .. tostring(delegatedYes[1]))
                    assert(accepted._counters[quest.counters.gladiator] == 3,
                        'an accepted confirm hands the fight off')
                    assert(list_contains(acceptedCalls,
                            'createContentArea:Man0u101:SimpleContentMan0u101:Quest/QuestDirectorMan0u101:209'),
                        'an accepted confirm creates the coliseum area, calls: '
                        .. table.concat(acceptedCalls, ','))

                    local declined = mkOwnedQuest(15, { [quest.counters.gladiator] = 2 })
                    local declinedPlayer = mkPlayer(declined)
                    local _routedNo, _delegatedNo, declinedCalls = driveRoute(
                        declinedPlayer, mkNpc('Man0u1_Coliseum_Entry_Trig'), 2, nil, 0)
                    assert(declined._counters[quest.counters.gladiator] == 2,
                        'a declined confirm leaves the gladiator step at the pass check')
                    assert(not list_match(declinedCalls, 'createContentArea'),
                        'a declined confirm must not create the coliseum area, calls: '
                        .. table.concat(declinedCalls, ','))
                    assert(not list_match(declinedCalls, 'changeZoneContent'),
                        'a declined confirm must not warp into the coliseum')
                end)

                it('pays the Concern stage once and keeps the position reload', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(80)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned)

                    local _routed, delegated, calls = driveRoute(player, mkNpc('Man0u1_Stage_Trig'), 2)
                    assert(delegated[1] == 'processEvent205',
                        'the stage push plays the guild payment scene, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec.milestone == 'concern:payment' and owned._lastSpec.prog.to == 85,
                        'the payment advances to the pearl-pending phase')
                    assert(owned._flags[stagePaid] == true, 'the push latches StagePaid')
                    assert(list_contains(calls, 'grant:3000:nil'), 'the first push pays 3000 gil')
                    assert(list_match(calls, 'changeZone:209:nil:0:15:1:2:3:0.5'),
                        'the payment reloads in place, calls: ' .. table.concat(calls, ','))

                    -- A disconnect mid-cutscene re-pushes with the flag already set.
                    local paidOwned = mkOwnedQuest(80, nil, { [stagePaid] = true })
                    paidOwned.transition = function() return 'applied' end
                    local paidPlayer = mkPlayer(paidOwned)
                    local _routed2, _delegated2, paidCalls = driveRoute(
                        paidPlayer, mkNpc('Man0u1_Stage_Trig'), 2)
                    assert(not list_match(paidCalls, 'grant:'),
                        'a replayed stage cutscene must not pay again')
                end)

                it('ends the finished event before a completion warp changes zone', function()
                    local quest = loadDispatchQuest(row)
                    local warps =
                    {
                        { phase = 80, zone = bahamut.zone.ULDAH,            npc = 'Man0u1_Stage_Trig',     type = 2 },
                        { phase = 70, zone = bahamut.zone.CENTRAL_THANALAN, npc = 'Man0u1_Ascilia_Echo',   type = 1 },
                        { phase = 70, zone = bahamut.zone.CENTRAL_THANALAN, npc = 'Man0u1_Camp_Echo_Trig', type = 2 },
                    }
                    for _, warp in ipairs(warps) do
                        local owned = mkOwnedQuest(warp.phase)
                        owned.transition = function() return 'applied' end
                        local player = mkPlayer(owned, warp.zone)
                        local _routed, _delegated, calls = driveRoute(player, mkNpc(warp.npc), warp.type)
                        local endAt, zoneAt
                        for index, call in ipairs(calls) do
                            if call == 'endEvent' then endAt = endAt or index end

                            if call:match('^changeZone:') then zoneAt = zoneAt or index end
                        end

                        assert(zoneAt, warp.npc .. ' must warp, calls: ' .. table.concat(calls, ','))
                        assert(endAt and endAt < zoneAt,
                            warp.npc .. ' must end its event before it warps, calls: ' .. table.concat(calls, ','))
                    end
                end)

                it('turns in at Momodi with the declared completion reward', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.rewards['completion:event'].gil == 6000 and
                        quest.rewards['completion:event'].exp == 200,
                        'the completion reward stays declared at its client values')

                    local owned = mkOwnedQuest(110)
                    owned.transition = function(_self, spec)
                        owned._lastSpec = spec
                        return 'applied'
                    end
                    local player = mkPlayer(owned)

                    local _routed, delegated, calls = driveRoute(player, mkNpc('Momodi'))
                    assert(delegated[1] == 'processEventComplete',
                        'the turn-in plays processEventComplete, got ' .. tostring(delegated[1]))
                    assert(owned._lastSpec.milestone == 'completion:event' and owned._lastSpec.prog.to == 111,
                        'the turn-in moves Prog past the last journal phase')
                    assert(list_contains(calls, 'grant:6000:200'),
                        'the declared reward pays at the milestone, calls: ' .. table.concat(calls, ','))
                    assert(list_contains(calls, 'completeQuest'), 'the turn-in completes the quest')
                end)

                it('Momodi turn-in delegates the reward window before completing', function()
                    local quest = loadDispatchQuest(row)
                    local turnIn
                    for _, section in ipairs(quest.sections) do
                        local npcs = section[bahamut.zone.ULDAH]
                        if npcs and npcs.onFinish and npcs.onFinish['processEventComplete'] and
                            section.check and section.check(nil, 110) then
                            turnIn = npcs.onFinish['processEventComplete']
                        end
                    end

                    assert(turnIn ~= nil, 'Momodi must register a Seq 110 turn-in')

                    local owned = mkOwnedQuest(110)
                    local sequence = {}
                    local transitioned
                    owned.transition = function(_self, spec)
                        assert(spec.milestone == 'completion:event')
                        transitioned = spec
                        sequence[#sequence + 1] = 'transition:' .. spec.milestone
                        return 'applied'
                    end
                    local player = mkPlayer(owned)

                    local events = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGrant = bahamut.questReward and bahamut.questReward.grant
                    _G.callClientFunction = function(_player, _verb, _target, _quest, eventName, ...)
                        events[#events + 1] = { name = eventName, args = { ... } }
                        sequence[#sequence + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    bahamut.questReward = bahamut.questReward or {}
                    bahamut.questReward.grant = function() end

                    -- The live route is a resumed-coroutine completion, so the armed
                    -- record carries coroutineComplete; the transition must inherit it.
                    bahamut.quest.armCompletion(player, owned, 'coroutineComplete')
                    turnIn(player)
                    bahamut.quest.resetCompletions()

                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward.grant = oldGrant

                    assert(events[1] and events[1].name == 'sqrwa' and events[1].args[1] == 200 and
                        events[1].args[2] == 1 and events[1].args[3] == 1 and events[1].args[4] == 2,
                        'the turn-in must delegate sqrwa with args 200, 1, 1, 2 before completing')
                    assert(list_contains(player._calls, 'completeQuest'), 'the turn-in completes the quest')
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

                it('reads the linkpearl packs and advances only on their opening phase', function()
                    local quest = loadDispatchQuest(row)

                    local owned = mkOwnedQuest(15)
                    local player = mkPlayer(owned)
                    quest.onNpcLS(player, owned, 1, 1)
                    assert(list_contains(owned._calls, 'pearlMessage:301:1500014'),
                        'the pack delivers its first line from Momodi\'s display id, calls: '
                        .. table.concat(owned._calls, ','))
                    assert(list_contains(owned._calls, 'transition:linkshell:045'),
                        'the first pack-1 message advances 15 -> 45, calls: '
                        .. table.concat(owned._calls, ','))

                    local pending = mkOwnedQuest(45)
                    local pendingPlayer = mkPlayer(pending)
                    quest.onNpcLS(pendingPlayer, pending, 1, 3)
                    assert(list_contains(pending._calls, 'endOfNpcLsMsgs'),
                        'the last message of the pack closes it')
                    for _, call in ipairs(pending._calls) do
                        assert(not call:find('nextPhase:', 1, true),
                            'the trailing phase must not advance again')
                    end
                end)

                it('reports the journal items its errands are still carrying', function()
                    local quest = loadDispatchQuest(row)
                    local owned = mkOwnedQuest(15)
                    local _phase, velodyna, pass = quest.getJournalInformation(mkPlayer(owned), owned)
                    assert(velodyna == 11000089 and pass == 11000126,
                        'phase 15 carries the flower and the pass')

                    local done = mkOwnedQuest(15,
                        { [quest.counters.goldsmith] = 1, [quest.counters.gladiator] = 4 })
                    local _phase2, velodyna2, pass2 = quest.getJournalInformation(mkPlayer(done), done)
                    assert(velodyna2 == 0 and pass2 == 0,
                        'a sold flower and a spent pass clear the journal items')
                end)

                it('re-fetches the coliseum quest across waiter yields', function()
                    local quest = loadDispatchQuest(row)
                    local transitions = {}
                    local stale =
                    {
                        getPhase = function() return 15 end,
                        getCounter = function() return 0 end,
                        updateENpcs = function() error('stale quest handle was updated') end,
                    }
                    local fresh =
                    {
                        getPhase = function() return 15 end,
                        getCounter = function(_self, slot)
                            return slot == quest.counters.gladiator and 4 or 0
                        end,
                        updateENpcs = function() end,
                        transition = function(_self, spec)
                            transitions[#transitions + 1] = spec
                            return 'applied'
                        end,
                    }
                    local lookups = 0
                    local calls = {}
                    local player =
                    {
                        getID = function() return 0x5c4 end,
                        getQuest = function(_self, id)
                            assert(id == COURT_IN_THE_SANDS)
                            lookups = lookups + 1
                            return lookups == 1 and stale or fresh
                        end,
                        endEvent = function() end,
                        sendGameMessage = function() end,
                        getZone = function()
                            return { contentFinished = function() end }
                        end,
                    }
                    local oldWaitForSignal = _G.waitForSignal
                    local oldWait = _G.wait
                    local oldKickEventContinue = _G.kickEventContinue
                    local oldCallClientFunction = _G.callClientFunction
                    local oldWorldManager = _G.getWorldManager
                    local oldWorldMaster = _G.getWorldMaster
                    _G.waitForSignal = function(signal)
                        return coroutine.yield('signal:' .. signal)
                    end
                    _G.wait = function(seconds)
                        return coroutine.yield('wait:' .. tostring(seconds))
                    end
                    _G.kickEventContinue = function()
                        return coroutine.yield('kick')
                    end
                    _G.callClientFunction = function(_player, _name, _target, targetQuest, eventName)
                        calls[#calls + 1] = eventName
                        if eventName == 'processEvent035' then
                            assert(targetQuest == fresh,
                                'coliseum completion must use the post-yield quest handle')
                        end
                    end
                    _G.getWorldManager = function()
                        return { changeZone = function() end }
                    end
                    _G.getWorldMaster = function() return {} end

                    local co = coroutine.create(function()
                        quest.onEventStarted(player, {}, 'noticeEvent')
                    end)
                    local ok, err = coroutine.resume(co)
                    assert(ok, err)
                    while coroutine.status(co) ~= 'dead' do
                        ok, err = coroutine.resume(co)
                        assert(ok, err)
                    end

                    _G.waitForSignal = oldWaitForSignal
                    _G.wait = oldWait
                    _G.kickEventContinue = oldKickEventContinue
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldWorldManager
                    _G.getWorldMaster = oldWorldMaster
                    assert(#transitions == 1 and transitions[1].prog.from == 15
                        and transitions[1].prog.to == 15
                        and transitions[1].journal.counters[quest.counters.gladiator] == 4,
                        'the coliseum waiter keeps its phase while completing counters')
                    assert(transitions[1].cause == 'coroutineComplete',
                        'the waiter names the provenance no dispatch recorded for it')
                    assert(lookups >= 5, 'coliseum waiter should refresh after each yield')
                    assert(calls[1] == 'questBaseRewardSeting' and calls[2] == 'processEvent035',
                        'coliseum waiter must retain both delegated events')
                end)

                it('keeps the emote-teach stub gated on talk and emote triggers', function()
                    local routed = {}
                    local env =
                    {
                        _G = false,
                        string = string,
                        bahamut =
                        {
                            questDispatch =
                            {
                                tryRouteEvent = function(_player, _npc, name)
                                    routed[#routed + 1] = name
                                    return true
                                end,
                            },
                        },
                    }
                    env._G = env
                    local chunk, err = loadfile(
                        'scripts/zones/Uldah/npcs/Man0u1_Flhaminn_Teach.lua')
                    assert(chunk, err)
                    setfenv(chunk, env)
                    local entity = chunk()
                    local ended = 0
                    local player = { endEvent = function() ended = ended + 1 end }
                    local npc = { actorName = 'Man0u1_Flhaminn_Teach' }

                    entity.onEventStarted(player, npc, 'pushDefault')
                    assert(#routed == 0 and ended == 1,
                        'a push must close without reaching a quest route')
                    entity.onEventStarted(player, npc, 'talkDefault')
                    entity.onEventStarted(player, npc, 'emoteDefault2')
                    assert(#routed == 2 and routed[1] == 'Man0u1_Flhaminn_Teach',
                        'talk and emote must still reach the quest routes')
                end)
            end)
        end,
    },
    {
        name = 'Golden Sacrifices',
        questPath = 'scripts/quests/main_scenario/Uldah/03_Golden_Sacrifices.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Golden Sacrifices
            -----------------------------------

            dofile('scripts/enum/message_type.lua')

            local GOLDEN_SACRIFICES = bahamut.quest.mainScenario.GOLDEN_SACRIFICES

            local function makeFixture(phase, privateArea)
                local rec =
                {
                    calls = {},
                    phase = phase,
                    markers = {},
                    icons = {},
                    talked = {},
                    pushed = {},
                    privateArea = privateArea,
                }
                local owned
                owned =
                {
                    questId = GOLDEN_SACRIFICES,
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

            local ECHO = { name = 'PrivateAreaMasterPast' }

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one. doorAnswer stands in for the
            -- client's own move question, which the door route asks itself.
            local function driveHook(quest, hook, phase, classId, privateArea, doorAnswer)
                local rec, player, owned = makeFixture(phase, privateArea)
                rec.delegated = {}
                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName)
                    if verb == 'eventDoorMoveAsk' then
                        rec.calls[#rec.calls + 1] = 'eventDoorMoveAsk'
                        return doorAnswer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    return true
                end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, _spawnType, _x, _y, _z, _rotation, zoneId)
                            rec.zoneChange =
                            { zoneId = zoneId, area = area, level = level }
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                            rec.warp =
                            { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        warpToPosition = function()
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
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
                    label = 'the Mirage room push',
                    hook = 'onPush',
                    phase = 10,
                    enpc = bahamut.enpcClass.GAMBLING_ROOM_TRIGGER,
                    event = 'processEvent020',
                    milestone = 'mirage:room',
                    to = 15,
                    exit = 'changeZone',
                },
                {
                    label = 'the F\'lhaminn rehearsal push',
                    hook = 'onPush',
                    phase = 28,
                    enpc = bahamut.enpcClass.FLHAMINN_TRIGGER,
                    event = 'processEvent030',
                    milestone = 'flhaminn:rehearsal',
                    to = 30,
                },
                {
                    label = 'the natural bridge push',
                    hook = 'onPush',
                    phase = 30,
                    enpc = bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER,
                    event = 'processEvent040',
                    milestone = 'bridge:crossing',
                    to = 35,
                    exit = 'warpToPrivateArea',
                    warp = { area = 'PrivateAreaMasterPast', level = 0 },
                },
                {
                    label = 'the thaumaturge commune push',
                    hook = 'onPush',
                    phase = 50,
                    enpc = bahamut.enpcClass.THAUMATURGE_TRIGGER,
                    event = 'processEvent070',
                    milestone = 'ossuary:commune',
                    to = 55,
                    exit = 'warpToPosition',
                },
                {
                    label = 'the funeral hall farewell push',
                    hook = 'onPush',
                    phase = 60,
                    enpc = bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER,
                    event = 'processEvent090',
                    milestone = 'ossuary:farewell',
                    to = 65,
                    exit = 'warpToPublicArea',
                    pearl = true,
                },
                {
                    label = 'the Quicksand echo Momodi talk',
                    hook = 'onTalk',
                    phase = 0,
                    enpc = bahamut.enpcClass.MOMODI,
                    event = 'processEvent010',
                    milestone = 'momodi:crowd',
                    to = 5,
                    exit = 'warpToPublicArea',
                    echo = true,
                },
                {
                    label = 'the Gagaruna briefing talk',
                    hook = 'onTalk',
                    phase = 5,
                    enpc = bahamut.enpcClass.GAGARUNA,
                    event = 'processEvent015',
                    milestone = 'gagaruna:briefing',
                    to = 10,
                },
                {
                    label = 'the Thancred accusation talk',
                    hook = 'onTalk',
                    phase = 15,
                    enpc = bahamut.enpcClass.THANCRED,
                    event = 'processEvent021',
                    milestone = 'thancred:accusation',
                    to = 20,
                    exit = 'changeZone',
                    pearl = true,
                    echo = true,
                },
                {
                    label = 'the Deaustie lead talk',
                    hook = 'onTalk',
                    phase = 25,
                    enpc = bahamut.enpcClass.DEAUSTIE,
                    event = 'processEvent028',
                    milestone = 'deaustie:lead',
                    to = 28,
                },
                {
                    label = 'the Ascilia roadside talk',
                    hook = 'onTalk',
                    phase = 35,
                    enpc = bahamut.enpcClass.ASCILIA,
                    event = 'processEvent050',
                    milestone = 'ascilia:roadside',
                    to = 40,
                    exit = 'warpToPublicArea',
                    pearl = true,
                    echo = true,
                },
                {
                    label = 'the Yayake hand-off talk',
                    hook = 'onTalk',
                    phase = 45,
                    enpc = bahamut.enpcClass.YAYAKE,
                    event = 'processEvent060',
                    milestone = 'yayake:ossuary',
                    to = 50,
                    exit = 'warpToPrivateArea',
                    warp = { area = 'PrivateAreaMasterPast', level = 4 },
                },
                {
                    label = 'the Niellefresne testimony talk',
                    hook = 'onTalk',
                    phase = 55,
                    enpc = bahamut.enpcClass.NIELLE_FRESNE,
                    event = 'processEvent080',
                    milestone = 'niellefresne:testimony',
                    to = 60,
                    echo = true,
                },
            }

            local exitCalls =
            { 'changeZone', 'warpToPrivateArea', 'warpToPublicArea', 'warpToPosition' }

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.goldenSacrifices

                    local function drive(phase, privateArea)
                        local rec, player, owned = makeFixture(phase, privateArea)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local rec = drive(15, ECHO)
                    assert(rec.icons[enpc.THANCRED] == icon.MAP,
                        'the gambling room scene sends the adventurer to Thancred')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.THANCRED,
                        'inside the gambling room the journal marks Thancred')

                    rec = drive(15)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.GAMBLING_HALL,
                        'outside the instance the journal points back at the hall doors')

                    rec = drive(35, ECHO)
                    assert(rec.icons[enpc.ASCILIA] == icon.MAP,
                        'the roadside scene sends the adventurer to Ascilia')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.ASCILIA,
                        'inside the roadside scene the journal marks Ascilia')

                    rec = drive(35)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.NATURAL_BRIDGE,
                        'outside the roadside scene the journal marks the bridge')

                    rec = drive(50, ECHO)
                    assert(rec.pushed[enpc.THAUMATURGE_TRIGGER] == true
                        and rec.pushed[enpc.THAUMATURGE_HALL_TRIGGER] == true,
                        'both guild-hall triggers stay pushable during the scene hunt')
                    assert(rec.icons[enpc.YAYAKE] == icon.MAP,
                        'Yayake keeps her marker as the way back into the hall')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.FUNERAL_HALL,
                        'inside the guild the journal marks the hall')

                    rec = drive(50)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.YAYAKE,
                        'outside the guild the journal points back at Yayake')

                    rec = drive(55, ECHO)
                    assert(rec.icons[enpc.NIELLE_FRESNE] == icon.MAP,
                        'the testimony sends the adventurer to Niellefresne')
                    assert(rec.pushed[enpc.THAUMATURGE_TRIGGER] == true
                        and rec.pushed[enpc.THAUMATURGE_HALL_TRIGGER] == true,
                        'both guild-hall triggers stay armed through the testimony')
                    assert(rec.icons[enpc.THAUMATURGE_TRIGGER] == icon.HIDE
                        and rec.icons[enpc.THAUMATURGE_HALL_TRIGGER] == icon.HIDE,
                        'the armed triggers keep the push marker through the testimony')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.NIELLE_FRESNE,
                        'inside the hall the journal marks Niellefresne')

                    rec = drive(55)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.YAYAKE,
                        'outside the hall the journal points back at Yayake')

                    rec = drive(60, ECHO)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.FUNERAL_HALL,
                        'the farewell marks the hall from inside the echo')

                    rec = drive(60)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.YAYAKE,
                        'the farewell points back at Yayake from outside')

                    -- The pearl call carries these phases, so the journal has
                    -- nothing on the map to point at.
                    for _, phase in ipairs({ 20, 65 }) do
                        rec = drive(phase)
                        assert(#rec.journal == 0,
                            'phase ' .. phase .. ' carries no journal marker')
                    end

                    rec = drive(70)
                    assert(rec.icons[enpc.MOMODI] == icon.PLATE,
                        'the reward turn-in shows Momodi the plate icon')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MOMODI,
                        'the reward phase marks the Quicksand')
                end)

                it('states HIDE on every push trigger it declares', function()
                    local quest = loadDispatchQuest(row)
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
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must state HIDE, got ' .. tostring(entry.icon))
                                assert(entry.talk == false,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must refuse talks')
                            end
                        end
                    end

                    assert(pushRows == 13,
                        'the phase table should carry 13 push rows, got ' .. pushRows)
                end)

                it('starts from the quest.offers Momodi route on the resumed coroutine', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Golden Sacrifices should declare exactly one offer group')
                    local zoneTable = offers[1][bahamut.zone.ULDAH]
                    local npcSpec = zoneTable and zoneTable['Momodi']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Momodi actor with an onTrigger')
                    assert(npcSpec.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                        'the offer marker comes from onSpawnGraphic, not a phase declaration')

                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    _G.getStaticActor = function(name) return { name = name } end
                    local calls = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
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
                    local savedWorldManager = _G.getWorldManager
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function() calls[#calls + 1] = 'warpToPrivateArea' end,
                        }
                    end
                    local ok, err = pcall(function()
                        local action = npcSpec.onTrigger(player, {})
                        action:perform(player)
                    end)
                    _G.getWorldManager = savedWorldManager

                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    assert(ok, err)
                    assert(calls[1] == 'delegateEvent:processEventMomodiStart',
                        'accepting delegates processEventMomodiStart')
                    assert(addedQuest == quest.questId, 'accepting grants the quest by its own id')
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local transitionAt, endEventAt, warpAt
                    for index, call in ipairs(calls) do
                        if call == 'transition:quest:start' then transitionAt = transitionAt or index end

                        if call == 'endEvent' then endEventAt = endEventAt or index end

                        if call == 'warpToPrivateArea' then warpAt = warpAt or index end
                    end

                    assert(transitionAt and endEventAt and warpAt
                        and endEventAt < transitionAt and transitionAt < warpAt,
                        'onStart ends the event, transitions, then warps in that order')
                end)

                it('walks every advancing step to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            step.echo and ECHO or nil)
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
                        for _, exit in ipairs(exitCalls) do
                            assert(callsContain(rec, exit) == (step.exit == exit),
                                step.label .. ' must leave the adventurer through '
                                .. tostring(step.exit) .. ', not ' .. exit)
                        end

                        if step.warp ~= nil then
                            assert(rec.warp and rec.warp.area == step.warp.area
                                and rec.warp.level == step.warp.level,
                                step.label .. ' must warp into ' .. step.warp.area
                                .. ' level ' .. step.warp.level)
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does. A hook that leaves the
                    -- adventurer standing ends its event after the record.
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            step.echo and ECHO or nil)
                        local order = table.concat(rec.calls, ',')
                        local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                        local refreshAt = callIndex(rec, 'updateENpcs')
                        assert(delegateAt and endEventAt and transitionAt and refreshAt,
                            step.label .. ' must delegate, end its event, transition and '
                            .. 'refresh; calls: ' .. order)
                        assert(delegateAt < transitionAt and transitionAt < refreshAt,
                            step.label .. ' must delegate before it records and refresh after; '
                            .. 'calls: ' .. order)
                        if step.exit ~= nil then
                            local exitAt = callIndex(rec, step.exit)
                            assert(exitAt and endEventAt < transitionAt and refreshAt < exitAt,
                                step.label .. ' must order endEvent, transition, refresh, '
                                .. step.exit .. '; calls: ' .. order)
                        else
                            assert(transitionAt < endEventAt,
                                step.label .. ' must record before it ends its event; calls: '
                                .. order)
                        end

                        if step.pearl then
                            local pearlAt = callIndex(rec, 'newNpcLsMsg:1')
                            assert(pearlAt and pearlAt > delegateAt and pearlAt < transitionAt,
                                step.label .. ' must arm its pearl before it records; calls: '
                                .. order)
                        end
                    end
                end)

                it('asks the client before it moves anyone through the Mirage hall door', function()
                    local quest = loadDispatchQuest(row)
                    local HALL = bahamut.enpcClass.GAMBLING_HALL_TRIGGER

                    -- The door class owns the move question, and this route
                    -- answers ahead of the door template, so the ask is the
                    -- quest's own and only a Yes moves the adventurer.
                    local landings =
                    {
                        { phase = 10, level = 6 },
                        { phase = 15, level = 7 },
                    }
                    for _, landing in ipairs(landings) do
                        local rec = driveHook(quest, 'onPush', landing.phase, HALL, nil, 1)
                        assert(callsContain(rec, 'eventDoorMoveAsk'),
                            'the prog ' .. landing.phase .. ' door must ask before it moves')
                        assert(#rec.delegated == 0 and rec.transition == nil,
                            'the prog ' .. landing.phase
                            .. ' door plays no scene and moves no journal')
                        local endEventAt = callIndex(rec, 'endEvent')
                        local changeZoneAt = callIndex(rec, 'changeZone')
                        assert(endEventAt and changeZoneAt and endEventAt < changeZoneAt,
                            'a Yes ends the event before it changes zone; calls: '
                            .. table.concat(rec.calls, ','))
                        assert(rec.zoneChange
                            and rec.zoneChange.zoneId == bahamut.zone.MERCHANTS_WARD
                            and rec.zoneChange.area == 'PrivateAreaMasterPast'
                            and rec.zoneChange.level == landing.level,
                            'the prog ' .. landing.phase .. ' Yes lands in Merchants Ward level '
                            .. landing.level)

                        rec = driveHook(quest, 'onPush', landing.phase, HALL, nil, 2)
                        assert(callsContain(rec, 'eventDoorMoveAsk')
                            and callsContain(rec, 'endEvent'),
                            'a No still ends the event it asked in')
                        assert(not callsContain(rec, 'changeZone') and rec.transition == nil,
                            'a No leaves the adventurer where he stands')
                    end
                end)

                it('replays the scene that leads back into the leg each phase owns', function()
                    local quest = loadDispatchQuest(row)

                    local rec = driveHook(quest, 'onPush', 35,
                        bahamut.enpcClass.FLHAMINN_TRIGGER)
                    assert(rec.delegated[1] == 'processEvent030' and rec.transition == nil,
                        'the F\'lhaminn trigger at prog 35 replays its scene without advancing')
                    assert(not callsContain(rec, 'warpToPrivateArea'),
                        'the rehearsal replay leaves the adventurer where he stands')

                    rec = driveHook(quest, 'onPush', 35, bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER)
                    assert(rec.delegated[1] == 'processEvent040' and rec.transition == nil,
                        'the bridge trigger at prog 35 replays its scene without advancing')
                    assert(rec.warp and rec.warp.area == 'PrivateAreaMasterPast' and rec.warp.level == 0,
                        'the bridge replay re-enters the Thanalan echo')

                    -- An adventurer who walks out of the Quicksand echo re-enters
                    -- through Momodi's opening scene.
                    rec = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.MOMODI)
                    assert(rec.delegated[1] == 'processEventMomodiStart' and rec.transition == nil,
                        'the public Momodi talk at prog 0 replays the opening without advancing')
                    assert(rec.warp and rec.warp.area == 'PrivateAreaMasterPast' and rec.warp.level == 0,
                        'the opening replay re-enters the Quicksand echo')

                    -- Yayake keeps her post outside the Ossuary, so her talk is
                    -- the escaped adventurer's way back into the funeral hall.
                    for _, phase in ipairs({ 50, 55, 60 }) do
                        rec = driveHook(quest, 'onTalk', phase, bahamut.enpcClass.YAYAKE)
                        assert(rec.delegated[1] == 'processEvent060',
                            'the prog ' .. phase .. ' Yayake talk must replay processEvent060, got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.transition == nil,
                            'the prog ' .. phase .. ' Yayake replay must not move the journal')
                        assert(rec.warp and rec.warp.area == 'PrivateAreaMasterPast'
                            and rec.warp.level == 4,
                            'the prog ' .. phase .. ' Yayake replay re-enters the funeral hall')
                    end
                end)

                it('answers a reminder in person at every phase the pearl covers', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    -- Each line is the spoken twin of the pearl call or the
                    -- pointer that covers the same stretch of the story.
                    local chatter =
                    {
                        { phase = 0,  enpc = enpc.RUMINATING_ELEZEN, event = 'processEvent000_2', echo = true },
                        { phase = 5,  enpc = enpc.MOMODI,            event = 'processEvent010_2' },
                        { phase = 10, enpc = enpc.MOMODI,            event = 'processEvent010_2' },
                        { phase = 20, enpc = enpc.MOMODI,            event = 'processEvent025_2' },
                        { phase = 25, enpc = enpc.MOMODI,            event = 'processEvent025_2' },
                        { phase = 20, enpc = enpc.GAGARUNA,          event = 'processEvent021_2' },
                        { phase = 25, enpc = enpc.GAGARUNA,          event = 'processEvent021_2' },
                        { phase = 28, enpc = enpc.DEAUSTIE,          event = 'processEvent028_2' },
                        { phase = 28, enpc = enpc.MOMODI,            event = 'processEvent1000_2' },
                        { phase = 40, enpc = enpc.GEGEISSA,          event = 'processEvent055_2' },
                        { phase = 45, enpc = enpc.GEGEISSA,          event = 'processEvent055_2' },
                        { phase = 65, enpc = enpc.YAYAKE,            event = 'processEvent090_2' },
                        { phase = 70, enpc = enpc.YAYAKE,            event = 'processEvent090_2' },
                        { phase = 65, enpc = enpc.GOGOFU,            event = 'processEvent1000_4' },
                    }
                    for _, line in ipairs(chatter) do
                        local rec = driveHook(quest, 'onTalk', line.phase, line.enpc,
                            line.echo and ECHO or nil)
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' line must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(#rec.delegated == 1,
                            'the prog ' .. line.phase .. ' line answers once and stops')
                        assert(rec.transition == nil,
                            'the prog ' .. line.phase .. ' line must not move the journal')
                        for _, exit in ipairs(exitCalls) do
                            assert(not callsContain(rec, exit),
                                'the prog ' .. line.phase .. ' line must not move the adventurer')
                        end
                    end
                end)

                it('reads each linkpearl pack and advances only where the pack ends a phase', function()
                    local quest = loadDispatchQuest(row)

                    local function readPack(phase, step)
                        local rec, player, owned = makeFixture(phase)
                        quest.onNpcLS(player, owned, 1, step)
                        return rec
                    end

                    local rec = readPack(20, 1)
                    assert(callsContain(rec, 'npcLs:73') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == bahamut.displayName.MOMODI,
                        'pearl lines come from Momodi on the NPC linkshell')
                    assert(rec.transition and rec.transition.prog.from == 20
                        and rec.transition.prog.to == 25
                        and rec.transition.milestone == 'linkshell:025',
                        'the SEQ_020 pearl read sends the adventurer to Deaustie')

                    rec = readPack(25, 3)
                    assert(callsContain(rec, 'npcLs:200') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the Mirage pack re-reads at the phase it advanced to and ends on 200')
                    assert(rec.transition == nil,
                        'the re-read at SEQ_025 does not advance again')

                    -- The client sheet has the thaumaturge line at 115, not 155.
                    rec = readPack(40, 2)
                    assert(callsContain(rec, 'npcLs:115') and not callsContain(rec, 'npcLs:155'),
                        'the second line of the Ossuary pack is 115')
                    assert(rec.transition and rec.transition.prog.from == 40
                        and rec.transition.prog.to == 45
                        and rec.transition.milestone == 'linkshell:045',
                        'the SEQ_040 pearl read sends the adventurer to Yayake')

                    rec = readPack(45, 4)
                    assert(callsContain(rec, 'npcLs:117') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the Ossuary pack ends on its fourth line')
                    assert(rec.transition == nil,
                        'the re-read at SEQ_045 does not advance again')

                    rec = readPack(65, 1)
                    assert(callsContain(rec, 'npcLs:160') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the closing pack is one line long')
                    assert(rec.transition and rec.transition.prog.from == 65
                        and rec.transition.prog.to == 70
                        and rec.transition.milestone == 'linkshell:070',
                        'the SEQ_065 pearl read opens the reward turn-in')

                    rec = readPack(70, 1)
                    assert(callsContain(rec, 'npcLs:160') and rec.transition == nil,
                        'the closing pack re-reads at phase seventy without advancing')

                    rec = readPack(30, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('pays the declared reward once at the Quicksand turn-in', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    local turnInSection
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEvent100'] then
                            completion = completion or onFinish['processEvent100']
                            turnInSection = turnInSection or section
                        end

                        if zoneTable then
                            assert(zoneTable['Momodi'] ~= nil,
                                'the reward section routes the Momodi turn-in actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')
                    -- Cutthroat Prices holds DEFAULT on this same Momodi
                    -- bucket, so the turn-in has to outrank it.
                    assert(turnInSection.priority == bahamut.questPriority.ACTIVE,
                        'the turn-in section declares the ACTIVE priority')

                    local rec, player, owned = makeFixture(70)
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
                    completion(player, npc, owned, 'processEvent100', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call:match('^transition:completion') then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(#paid == 1 and paid[1].exp == 300 and paid[1].gil == 15000,
                        'the turn-in pays the declared reward once')
                    assert(rec.transition and rec.transition.prog.from == 70
                        and rec.transition.prog.to == 75
                        and rec.transition.journal.phase == 75
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 70 -> 75 at its recorded provenance')
                    assert(rec.completed == GOLDEN_SACRIFICES,
                        'the turn-in completes the quest by its id')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                end)
            end)
        end,
    },
    {
        name = 'Calamity Cometh',
        questPath = 'scripts/quests/main_scenario/Uldah/04_Calamity_Cometh.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Calamity Cometh
            -----------------------------------

            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/enum/inv_error.lua')
            dofile('scripts/enum/inventory_location.lua')
            dofile('scripts/enum/item.lua')
            dofile('scripts/enum/bnpc_class.lua')
            dofile('scripts/enum/class_name.lua')
            dofile('scripts/enum/command.lua')
            dofile('scripts/globals/interaction/quest_items.lua')
            -- The quest registers its gold dust use at load, so the registry
            -- has to exist before the quest file is read.
            dofile('scripts/globals/item.lua')

            local CALAMITY_COMETH = bahamut.quest.mainScenario.CALAMITY_COMETH
            local FIGHT_AREA = 'SimpleContentMan2u001'

            local DUTY_LANDING =
            { x = -117.242, y = 215.653, z = -769.757, rot = 1.442, spawnType = 16 }
            local QUICKSAND_LANDING = { x = -63.546, y = 195.000, z = 76.404, rot = -2.847 }
            -- Client contract: texts 179/180 branch on 18, so the fixture's
            -- highest class stands on that edge.
            local HIGHEST_CLASS_LEVEL = 18

            -- The fixture wraps a private area name the way the engine does,
            -- so a handler that compares the handle itself reads a table.
            local ECHO = 'PrivateAreaMasterPast'

            local function varName(name)
                return name:match('%]([%w_]+)$') or name
            end

            local function makeFixture(phase, privateArea, keyCapacity)
                local rec =
                {
                    calls = {},
                    phase = phase,
                    markers = {},
                    icons = {},
                    talked = {},
                    pushed = {},
                    privateArea = privateArea,
                    transitions = {},
                    delegated = {},
                    delegateArgs = {},
                    vars = {},
                    keyItems = {},
                    areas = {},
                    kicks = {},
                    directors = {},
                    warps = {},
                    contentWarps = {},
                }
                local owned
                owned =
                {
                    questId = CALAMITY_COMETH,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function() return false end,
                    transition = function(_self, spec)
                        rec.transition = spec
                        rec.transitions[#rec.transitions + 1] = spec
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
                -- The key-item package the gold dust is handed over and spent in.
                local keyItems =
                {
                    capacity = keyCapacity or 100,
                    getItemAtSlot = function(_self, slot)
                        local itemIds = {}
                        for itemId in pairs(rec.keyItems) do
                            itemIds[#itemIds + 1] = itemId
                        end

                        table.sort(itemIds)
                        local itemId = itemIds[slot + 1]
                        return itemId and { itemId = itemId, quantity = 1, quality = 1 } or nil
                    end,
                    hasItem = function(_self, itemId) return rec.keyItems[itemId] == true end,
                    addItem = function(_self, itemId)
                        rec.keyItems[itemId] = true
                        rec.calls[#rec.calls + 1] = 'addKeyItem:' .. tostring(itemId)
                        return bahamut.invError.SUCCESS
                    end,
                    removeItem = function(_self, itemId)
                        rec.keyItems[itemId] = nil
                        rec.calls[#rec.calls + 1] = 'removeKeyItem:' .. tostring(itemId)
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then return rec.phase end

                        return rec.vars[varName(name)] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[varName(name)] = value
                        rec.calls[#rec.calls + 1] =
                            'setCharVar:' .. varName(name) .. ':' .. tostring(value)
                    end,
                    -- The engine answers a { name, type } table or nil, never
                    -- the bare area name.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = 1 }
                    end,
                    getClassLevel = function(_self, classId)
                        return classId == bahamut.classId.GLA and HIGHEST_CLASS_LEVEL or 1
                    end,
                    getItemPackage = function() return keyItems end,
                    addExp = function(_self, amount)
                        rec.calls[#rec.calls + 1] = 'addExp:' .. tostring(amount)
                    end,
                    runEventFunction = function() return true end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessage = function(_self, _owner, messageId, _channel, param)
                        rec.calls[#rec.calls + 1] =
                            'gameMessage:' .. tostring(messageId) .. ':' .. tostring(param)
                    end,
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

            -- The duty surface: the content-area factory, the director the area
            -- hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                player.getZone = function()
                    return
                    {
                        createDirector = function(_self, classPath)
                            rec.directors[#rec.directors + 1] = classPath
                            rec.calls[#rec.calls + 1] = 'createDirector'
                            return director
                        end,
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                    }
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] =
                        added == director and 'addDirector' or 'addDirector:other'
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] =
                        added == director and 'setLoginDirector' or 'setLoginDirector:other'
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] =
                    { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one. doorAnswer stands in for the
            -- client's own move question, which both Phrontistery doors ask.
            local function driveHook(quest, hook, phase, classId, privateArea, doorAnswer)
                local rec, player, owned = makeFixture(phase, privateArea)
                installDutyMocks(rec, player)
                local oldCallClientFunction = _G.callClientFunction
                local oldGetWorldManager = _G.getWorldManager
                local oldGetStaticActor = _G.getStaticActor
                local oldGetWorldMaster = _G.getWorldMaster
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb == 'eventDoorMoveAsk' then
                        rec.calls[#rec.calls + 1] = 'eventDoorMoveAsk'
                        return doorAnswer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    return true
                end
                _G.getStaticActor = function(name) return { actorName = name } end
                _G.getWorldMaster = function() return {} end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                            rec.warp =
                            { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.warps[#rec.warps + 1] = rec.warp
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        warpToPosition = function()
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                    }
                end
                local ok, err = pcall(function()
                    if hook == 'onCoachDeparture' then
                        rec.handled = quest.onCoachDeparture(player, owned)
                    elseif hook == 'onKillBNpc' then
                        if quest.onKillBNpc then
                            quest.onKillBNpc(player, owned, classId)
                        end
                    else
                        quest[hook](player, owned, npcAt(classId))
                    end
                end)
                _G.callClientFunction = oldCallClientFunction
                _G.getWorldManager = oldGetWorldManager
                _G.getStaticActor = oldGetStaticActor
                _G.getWorldMaster = oldGetWorldMaster
                assert(ok, err)
                return rec, player, owned
            end

            local storyBeats =
            {
                {
                    label = 'the Phrontistery ward door',
                    hook = 'onPush',
                    phase = 15,
                    enpc = bahamut.enpcClass.WARD_DOOR,
                    door = true,
                    event = 'processEvent040',
                    milestone = 'phrontistery:entry',
                    to = 20,
                    exit = 'changeZone',
                    zone =
                    {
                        zoneId = bahamut.zone.MERCHANTS_WARD,
                        area = 'PrivateAreaMasterPast',
                        level = 8,
                        spawnType = 15,
                        x = -193.517,
                        y = 0.000,
                        z = -160.175,
                        rot = 1.591,
                    },
                },
                {
                    label = 'the sickroom door',
                    hook = 'onPush',
                    phase = 20,
                    enpc = bahamut.enpcClass.SICKROOM_TRIGGER,
                    door = true,
                    event = 'processEvent050',
                    milestone = 'sickroom:entry',
                    to = 25,
                    exit = 'warpToPrivateArea',
                    warp =
                    {
                        area = 'PrivateAreaMasterPast',
                        level = 9,
                        x = -160.687,
                        y = 0.000,
                        z = -131.861,
                        rot = -0.578,
                    },
                },
                {
                    label = 'the corridor collapse push',
                    hook = 'onPush',
                    phase = 25,
                    enpc = bahamut.enpcClass.PHRONTISTERY_EXIT_TRIGGER,
                    event = 'processEvent060',
                    milestone = 'phrontistery:farewell',
                    to = 30,
                    pearl = true,
                },
                {
                    label = 'the Camp Black Brush sighting push',
                    hook = 'onPush',
                    phase = 35,
                    enpc = bahamut.enpcClass.BLACKBRUSH_TRIGGER,
                    event = 'processEvent070',
                    milestone = 'blackbrush:sighting',
                    to = 40,
                },
                {
                    label = 'the Arrzaneth Ossuary approach push',
                    hook = 'onPush',
                    phase = 40,
                    enpc = bahamut.enpcClass.ARRZANETH_TRIGGER,
                    event = 'processEvent080',
                    milestone = 'arrzaneth:approach',
                    to = 45,
                    exit = 'warpToPrivateArea',
                    warp =
                    {
                        area = 'PrivateAreaMasterPast',
                        level = 7,
                        x = -250.265,
                        y = 202.000,
                        z = 209.839,
                        rot = -0.181,
                    },
                },
            }

            local exitCalls =
            {
                'changeZone',
                'changeZoneContent',
                'warpToPrivateArea',
                'warpToPublicArea',
                'warpToPosition',
            }

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.calamityCometh

                    local function drive(phase, privateArea)
                        local rec, player, owned = makeFixture(phase, privateArea)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    -- The coach hook steps 0 -> 5 -> 10 inside one handler, so a
                    -- logout mid-scene has to find the stables route still armed.
                    for _, phase in ipairs({ 0, 5 }) do
                        local rec = drive(phase)
                        assert(rec.icons[enpc.RURURAJI] == icon.MAP,
                            'SEQ_' .. phase .. ' marks Rururaji at the chocobo stables')
                        assert(#rec.journal == 1 and rec.journal[1] == marker.RURURAJI,
                            'SEQ_' .. phase .. ' points the journal at the stables')
                    end

                    local rec = drive(10)
                    assert(rec.icons[enpc.RURURAJI] == icon.MAP,
                        'the fight phase keeps Rururaji as the way back into the duty')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.RURURAJI,
                        'outside the fight the journal still marks the stables')

                    rec = drive(10, ECHO)
                    assert(#rec.journal == 0,
                        'inside the fight area the stables marker is suppressed')

                    rec = drive(15)
                    assert(rec.pushed[enpc.WARD_DOOR] == true,
                        'SEQ_015 arms the Phrontistery ward door')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.PHRONTISTERY,
                        'SEQ_015 points the journal at the Phrontistery')

                    rec = drive(20, ECHO)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.SICKROOM_DOOR,
                        'inside the Phrontistery the journal marks the sickroom door')
                    -- The way out is armed but carries no marker: it only moves
                    -- the adventurer, and wire value 3 would render "!" on it.
                    assert(rec.pushed[enpc.PHRONTISTERY_RETURN_TRIGGER] == true
                        and rec.icons[enpc.PHRONTISTERY_RETURN_TRIGGER] == icon.NONE,
                        'SEQ_020 arms the antechamber way out without an icon, got '
                        .. tostring(rec.icons[enpc.PHRONTISTERY_RETURN_TRIGGER]))

                    rec = drive(20)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.PHRONTISTERY,
                        'outside the Phrontistery the journal points back at its door')

                    rec = drive(25, ECHO)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.SICKROOM,
                        'inside the Phrontistery the journal marks the sickroom itself')
                    assert(rec.pushed[enpc.SICKROOM_EXIT_TRIGGER] == true
                        and rec.icons[enpc.SICKROOM_EXIT_TRIGGER] == icon.NONE,
                        'SEQ_025 arms the sickroom way out without an icon, got '
                        .. tostring(rec.icons[enpc.SICKROOM_EXIT_TRIGGER]))

                    rec = drive(25)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.PHRONTISTERY,
                        'outside the sickroom the journal points back at the Phrontistery')

                    -- The pearl carries SEQ_030, and the crypt handler steps
                    -- through SEQ_050 on its way to the Quicksand landing.
                    for _, phase in ipairs({ 30, 50, 55 }) do
                        rec = drive(phase)
                        assert(#rec.journal == 0,
                            'phase ' .. phase .. ' carries no journal marker')
                    end

                    rec = drive(35)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.BLACKBRUSH,
                        'SEQ_035 marks Camp Black Brush')

                    rec = drive(40)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.ARRZANETH,
                        'SEQ_040 marks the Arrzaneth Ossuary')

                    rec = drive(45, ECHO)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.CRYPT,
                        'inside the crypt scene the journal marks the crypt')

                    rec = drive(45)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.ARRZANETH,
                        'outside the crypt scene the journal points at the Ossuary')

                    rec = drive(55)
                    assert(rec.icons[enpc.MOMODI] == icon.PLATE,
                        'the reward turn-in shows Momodi the plate icon')
                end)

                it('states HIDE on every advancing push row and NONE on the four ways out', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local phases = rawget(quest, 'phases')
                    assert(type(phases) == 'table', 'the quest must declare its phase table')

                    -- Every push row that only moves the adventurer, and nothing
                    -- else: wire value 3 renders "!", and a row that advances the
                    -- story keeps it while a way out carries no marker.
                    local iconLessExits =
                    {
                        [20] = { [enpc.PHRONTISTERY_RETURN_TRIGGER] = true },
                        [25] = { [enpc.SICKROOM_EXIT_TRIGGER] = true },
                        [30] = { [enpc.PHRONTISTERY_RETURN_TRIGGER] = true },
                        [35] = { [enpc.PHRONTISTERY_RETURN_TRIGGER] = true },
                    }

                    local pushRows = 0
                    local exitRows = 0
                    for phase, declaration in pairs(phases) do
                        for _, entry in ipairs(declaration.enpcs or {}) do
                            if type(entry) == 'table' and entry.push == true then
                                pushRows = pushRows + 1
                                local exitsHere = iconLessExits[phase]
                                local expected = icon.HIDE
                                if exitsHere ~= nil and exitsHere[entry.enpc] == true then
                                    expected = icon.NONE
                                    exitRows = exitRows + 1
                                end

                                assert(entry.icon == expected,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must state ' .. tostring(expected)
                                    .. ', got ' .. tostring(entry.icon))
                                assert(entry.talk == false,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must refuse talks')
                            end
                        end
                    end

                    assert(exitRows == 4,
                        'the phase table should carry 4 icon-less exit rows, got ' .. exitRows)
                    assert(pushRows == 13,
                        'the phase table should carry 13 push rows, got ' .. pushRows)
                end)

                it('declares the minemite duty area under its own director', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.directorClassPath == 'Quest/QuestDirectorMan2u001',
                        'the quest must carry the duty director class path, got '
                        .. tostring(quest.directorClassPath))
                    local areas = rawget(quest, 'contentAreas')
                    assert(type(areas) == 'table' and type(areas.minemites) == 'table',
                        'the quest must declare the minemites content area')
                    local spec = areas.minemites
                    assert(spec.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and spec.actor == 'Man2u001'
                        and spec.content == 'SimpleContentMan2u001'
                        and spec.contentZoneId == bahamut.zone.CENTRAL_THANALAN
                        and spec.from == 'currentArea',
                        'the duty area is Man2u001 / SimpleContentMan2u001 in zone 170, sourced from the current area')
                end)

                it('starts from the quest.offers Momodi route on the resumed coroutine', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'Calamity Cometh should declare exactly one offer group')
                    -- Cutthroat Prices holds DEFAULT on this same Momodi bucket
                    -- from level 15, and Golden Sacrifices' OFFER stops matching
                    -- once it is complete, so this offer takes OFFER too.
                    assert(offers[1].priority == bahamut.questPriority.OFFER,
                        'the offer group declares the OFFER priority')
                    local zoneTable = offers[1][bahamut.zone.ULDAH]
                    local npcSpec = zoneTable and zoneTable['Momodi']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Momodi actor with an onTrigger')
                    assert(npcSpec.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                        'the offer marker comes from onSpawnGraphic, not a phase declaration')

                    local rec, player, owned = makeFixture(0)
                    installDutyMocks(rec, player)
                    local oldGetStaticActor = _G.getStaticActor
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.getStaticActor = function(name) return { actorName = name } end
                    _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function() rec.calls[#rec.calls + 1] = 'changeZone' end,
                            warpToPrivateArea = function()
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                        }
                    end
                    local ok, err = pcall(function()
                        local action = npcSpec.onTrigger(player, {})
                        action:perform(player)
                    end)
                    _G.getStaticActor = oldGetStaticActor
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(ok, err)

                    assert(rec.delegated[1] == 'processEventMomodiStart',
                        'accepting delegates processEventMomodiStart')
                    assert(rec.addedQuest == quest.questId,
                        'accepting grants the quest by its own id')
                    local startTransition = rec.transitions[1]
                    assert(startTransition and startTransition.milestone == 'quest:start'
                        and startTransition.prog.to == 0
                        and startTransition.journal.phase == 0
                        and startTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone at Prog 0 on the resumed coroutine')

                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:quest:start')
                    assert(endEventAt and transitionAt and endEventAt < transitionAt,
                        'onStart ends the offer scene before it records; calls: '
                        .. table.concat(rec.calls, ','))
                    -- The Quicksand accept leaves the adventurer where he stands,
                    -- and Rururaji's coach is the next beat, not a warp.
                    for _, exit in ipairs(exitCalls) do
                        assert(not callsContain(rec, exit),
                            'accepting must not move the adventurer, got ' .. exit)
                    end
                end)

                it('boards the coach into the minemite duty at every phase it owns', function()
                    local quest = loadDispatchQuest(row)

                    local rec = driveHook(quest, 'onCoachDeparture', 0)
                    assert(rec.handled == true, 'the prog-0 coach departure is handled')
                    assert(rec.delegated[1] == 'processEvent005' and #rec.delegated == 1,
                        'the boarding plays processEvent005 once, got '
                        .. tostring(rec.delegated[1]))
                    assert(#rec.areas == 1
                        and rec.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                        and rec.areas[1].actor == 'Man2u001'
                        and rec.areas[1].content == 'SimpleContentMan2u001'
                        and rec.areas[1].director == 'Quest/QuestDirectorMan2u001'
                        and rec.areas[1].zoneId == bahamut.zone.CENTRAL_THANALAN,
                        'the duty area is SimpleContentMan2u001 under QuestDirectorMan2u001 in zone 170')
                    assert(callsContain(rec, 'addDirector')
                        and callsContain(rec, 'startDirector:false')
                        and callsContain(rec, 'setLoginDirector'),
                        'the launch adds, starts and pins the content director; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(#rec.transitions == 2
                        and rec.transitions[1].milestone == 'coach:boarding'
                        and rec.transitions[1].prog.from == 0 and rec.transitions[1].prog.to == 5
                        and rec.transitions[2].milestone == 'minemites:engaged'
                        and rec.transitions[2].prog.from == 5 and rec.transitions[2].prog.to == 10
                        and rec.transitions[2].journal.phase == 10,
                        'the boarding records coach:boarding 0 -> 5 then minemites:engaged 5 -> 10')
                    assert(#rec.kicks == 1 and rec.kicks[1].target == rec.director
                        and rec.kicks[1].trigger == 'noticeEvent' and rec.kicks[1].flag == true,
                        'the noticeEvent kick rides the warp flush')
                    assert(#rec.contentWarps == 1
                        and rec.contentWarps[1].x == DUTY_LANDING.x
                        and rec.contentWarps[1].y == DUTY_LANDING.y
                        and rec.contentWarps[1].z == DUTY_LANDING.z
                        and rec.contentWarps[1].rot == DUTY_LANDING.rot
                        and rec.contentWarps[1].spawnType == DUTY_LANDING.spawnType,
                        'the launch warps into the content area at the coach landing')

                    local endEventAt = callIndex(rec, 'endEvent')
                    local boardingAt = callIndex(rec, 'transition:coach:boarding')
                    local engagedAt = callIndex(rec, 'transition:minemites:engaged')
                    local kickAt = callIndex(rec, 'kickEvent')
                    local warpAt = callIndex(rec, 'changeZoneContent')
                    assert(endEventAt and boardingAt and engagedAt and kickAt and warpAt,
                        'the launch must record the endEvent, both transitions, the kick and the warp; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(endEventAt < boardingAt and boardingAt < engagedAt
                        and engagedAt < kickAt and kickAt < warpAt,
                        'the launch order is endEvent, transitions, kickEvent, changeZoneContent; calls: '
                        .. table.concat(rec.calls, ','))

                    -- A logout mid-scene parks the adventurer at 5; the same
                    -- route runs without recording the coach ride again.
                    rec = driveHook(quest, 'onCoachDeparture', 5)
                    assert(rec.handled == true, 'the prog-5 coach departure is handled')
                    assert(rec.delegated[1] == 'processEvent005',
                        'the resumed boarding still plays processEvent005')
                    assert(#rec.transitions == 1
                        and rec.transitions[1].milestone == 'minemites:engaged'
                        and rec.transitions[1].prog.from == 5
                        and rec.transitions[1].prog.to == 10,
                        'a resume at 5 records minemites:engaged alone')
                    assert(#rec.areas == 1 and #rec.kicks == 1 and #rec.contentWarps == 1,
                        'a resume still creates the area, kicks and warps')

                    -- A retry after a failed fight already holds journal 10.
                    rec = driveHook(quest, 'onCoachDeparture', 10)
                    assert(rec.handled == true, 'the prog-10 coach departure is handled')
                    assert(rec.delegated[1] == 'processEvent005_2' and #rec.delegated == 1,
                        'the retry stands the coachman in for the scenes, got '
                        .. tostring(rec.delegated[1]))
                    assert(#rec.transitions == 0,
                        'a retry at journal 10 must not record a transition again')
                    assert(#rec.areas == 1 and #rec.kicks == 1 and #rec.contentWarps == 1,
                        'a retry still creates the area, kicks and warps')

                    rec = driveHook(quest, 'onCoachDeparture', 15)
                    assert(rec.handled == false,
                        'a later phase leaves the chocobo-lender template its own menu')
                    assert(#rec.areas == 0 and #rec.kicks == 0 and #rec.contentWarps == 0,
                        'an unhandled departure creates no duty')
                end)

                it('walks every advancing push to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            step.echo and ECHO or nil, step.door and 1 or nil)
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
                        for _, exit in ipairs(exitCalls) do
                            assert(callsContain(rec, exit) == (step.exit == exit),
                                step.label .. ' must leave the adventurer through '
                                .. tostring(step.exit) .. ', not ' .. exit)
                        end

                        if step.zone ~= nil then
                            local moved = rec.zoneChange
                            assert(moved and moved.zoneId == step.zone.zoneId
                                and moved.area == step.zone.area
                                and moved.level == step.zone.level
                                and moved.spawnType == step.zone.spawnType
                                and moved.x == step.zone.x and moved.y == step.zone.y
                                and moved.z == step.zone.z and moved.rot == step.zone.rot,
                                step.label .. ' must change zone to its declared landing')
                        end

                        if step.warp ~= nil then
                            assert(rec.warp and rec.warp.area == step.warp.area
                                and rec.warp.level == step.warp.level
                                and rec.warp.x == step.warp.x and rec.warp.y == step.warp.y
                                and rec.warp.z == step.warp.z and rec.warp.rot == step.warp.rot,
                                step.label .. ' must warp into ' .. step.warp.area
                                .. ' level ' .. step.warp.level)
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does. A hook that leaves the
                    -- adventurer standing ends its event after the record.
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            step.echo and ECHO or nil, step.door and 1 or nil)
                        local order = table.concat(rec.calls, ',')
                        local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                        local refreshAt = callIndex(rec, 'updateENpcs')
                        assert(delegateAt and endEventAt and transitionAt and refreshAt,
                            step.label .. ' must delegate, end its event, transition and '
                            .. 'refresh; calls: ' .. order)
                        assert(delegateAt < transitionAt and transitionAt < refreshAt,
                            step.label .. ' must delegate before it records and refresh after; '
                            .. 'calls: ' .. order)
                        if step.exit ~= nil then
                            local exitAt = callIndex(rec, step.exit)
                            assert(exitAt and endEventAt < transitionAt and refreshAt < exitAt,
                                step.label .. ' must order endEvent, transition, refresh, '
                                .. step.exit .. '; calls: ' .. order)
                        else
                            assert(transitionAt < endEventAt,
                                step.label .. ' must record before it ends its event; calls: '
                                .. order)
                        end

                        if step.pearl then
                            local pearlAt = callIndex(rec, 'newNpcLsMsg:1')
                            assert(pearlAt and pearlAt > delegateAt and pearlAt < transitionAt,
                                step.label .. ' must arm its pearl before it records; calls: '
                                .. order)
                        end

                        if step.door then
                            local askAt = callIndex(rec, 'eventDoorMoveAsk')
                            assert(askAt and askAt < delegateAt,
                                step.label .. ' must ask before it plays its scene; calls: '
                                .. order)
                        end
                    end
                end)

                it('asks the client before it moves anyone through either Phrontistery door', function()
                    local quest = loadDispatchQuest(row)

                    -- The door class owns the move question, and this route
                    -- answers ahead of the door template, so the ask is the
                    -- quest's own and only a Yes moves the adventurer.
                    local doors =
                    {
                        {
                            label = 'the ward door',
                            phase = 15,
                            enpc = bahamut.enpcClass.WARD_DOOR,
                            exit = 'changeZone',
                        },
                        {
                            label = 'the ward door re-entry to the antechamber',
                            phase = 20,
                            enpc = bahamut.enpcClass.WARD_DOOR,
                            exit = 'changeZone',
                        },
                        {
                            label = 'the ward door re-entry to the sickroom',
                            phase = 25,
                            enpc = bahamut.enpcClass.WARD_DOOR,
                            exit = 'changeZone',
                        },
                        {
                            label = 'the sickroom door',
                            phase = 20,
                            enpc = bahamut.enpcClass.SICKROOM_TRIGGER,
                            exit = 'warpToPrivateArea',
                        },
                    }
                    for _, door in ipairs(doors) do
                        local rec = driveHook(quest, 'onPush', door.phase, door.enpc, nil, 1)
                        assert(callsContain(rec, 'eventDoorMoveAsk'),
                            door.label .. ' must ask before it moves')
                        assert(callsContain(rec, door.exit),
                            door.label .. ' must move the adventurer on a Yes; calls: '
                            .. table.concat(rec.calls, ','))

                        rec = driveHook(quest, 'onPush', door.phase, door.enpc, nil, 0)
                        assert(callsContain(rec, 'eventDoorMoveAsk')
                            and callsContain(rec, 'endEvent'),
                            door.label .. ' still ends the event it asked in on a No')
                        assert(#rec.delegated == 0 and rec.transition == nil,
                            door.label .. ' plays no scene and moves no journal on a No')
                        for _, exit in ipairs(exitCalls) do
                            assert(not callsContain(rec, exit),
                                door.label .. ' leaves the adventurer where he stands on a No')
                        end
                    end
                end)

                it('leads the adventurer back into the leg each phase owns', function()
                    local quest = loadDispatchQuest(row)

                    -- The ward door is the way back in at both interior phases.
                    -- Each level's scene played when the adventurer first
                    -- reached it, so a later entry only moves him.
                    local rec = driveHook(quest, 'onPush', 20, bahamut.enpcClass.WARD_DOOR, nil, 1)
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'the ward door at prog 20 re-enters without replaying the Damielliot scene, got '
                        .. tostring(rec.delegated[1]))
                    assert(rec.zoneChange and rec.zoneChange.zoneId == bahamut.zone.MERCHANTS_WARD
                        and rec.zoneChange.area == 'PrivateAreaMasterPast'
                        and rec.zoneChange.level == 8
                        and rec.zoneChange.x == -193.517 and rec.zoneChange.y == 0.000
                        and rec.zoneChange.z == -160.175 and rec.zoneChange.rot == 1.591,
                        'the prog-20 re-entry lands on the Phrontistery antechamber mark')

                    rec = driveHook(quest, 'onPush', 25, bahamut.enpcClass.WARD_DOOR, nil, 1)
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'the ward door at prog 25 re-enters the sickroom without replaying its scene, got '
                        .. tostring(rec.delegated[1]))
                    assert(rec.zoneChange and rec.zoneChange.zoneId == bahamut.zone.MERCHANTS_WARD
                        and rec.zoneChange.area == 'PrivateAreaMasterPast'
                        and rec.zoneChange.level == 9
                        and rec.zoneChange.x == -160.687 and rec.zoneChange.y == 0.000
                        and rec.zoneChange.z == -131.861 and rec.zoneChange.rot == -0.578,
                        'the prog-25 re-entry crosses the zone boundary onto the sickroom mark')

                    rec = driveHook(quest, 'onPush', 45, bahamut.enpcClass.ARRZANETH_TRIGGER)
                    assert(rec.delegated[1] == 'processEvent080' and rec.transition == nil,
                        'the Ossuary trigger at prog 45 replays its scene without advancing')
                    assert(rec.warp and rec.warp.area == 'PrivateAreaMasterPast'
                        and rec.warp.level == 7,
                        'the Ossuary replay re-enters the crypt approach')

                    -- The interior levels each need a way out that plays nothing.
                    local exitsOnly =
                    {
                        {
                            label = 'the antechamber return trigger',
                            phase = 20,
                            enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER,
                        },
                        {
                            label = 'the corridor way out',
                            phase = 30,
                            enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER,
                        },
                        {
                            label = 'the corridor way out after the sighting arms',
                            phase = 35,
                            enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER,
                        },
                    }
                    for _, leg in ipairs(exitsOnly) do
                        rec = driveHook(quest, 'onPush', leg.phase, leg.enpc)
                        assert(#rec.delegated == 0 and rec.transition == nil,
                            leg.label .. ' neither delegates nor transitions')
                        assert(rec.zoneChange
                            and rec.zoneChange.zoneId == bahamut.zone.ULDAH_209
                            and rec.zoneChange.area == nil
                            and rec.zoneChange.spawnType == 15
                            and rec.zoneChange.x == -215.248 and rec.zoneChange.y == 229.500
                            and rec.zoneChange.z == 297.833 and rec.zoneChange.rot == 2.895,
                            leg.label .. ' lands outside the Phrontistery door')
                    end

                    rec = driveHook(quest, 'onPush', 25, bahamut.enpcClass.SICKROOM_EXIT_TRIGGER)
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'the sickroom exit plays no scene')
                    assert(rec.warp and rec.warp.area == 'PrivateAreaMasterPast'
                        and rec.warp.level == 10
                        and rec.warp.x == -148.108 and rec.warp.y == 2.000
                        and rec.warp.z == -178.924 and rec.warp.rot == -1.620,
                        'the sickroom exit walks the adventurer into the corridor')
                end)

                it('chains the crypt gate through SEQ_050 to the Quicksand awakening', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 45, bahamut.enpcClass.CRYPT_TRIGGER)

                    assert(rec.delegated[1] == 'processEvent085' and #rec.delegated == 1,
                        'the crypt gate plays processEvent085 once, got '
                        .. tostring(rec.delegated[1]))
                    assert(#rec.transitions == 2
                        and rec.transitions[1].milestone == 'crypt:echo'
                        and rec.transitions[1].prog.from == 45
                        and rec.transitions[1].prog.to == 50
                        and rec.transitions[2].milestone == 'crypt:awakening'
                        and rec.transitions[2].prog.from == 50
                        and rec.transitions[2].prog.to == 55
                        and rec.transitions[2].journal.phase == 55,
                        'the crypt chain records crypt:echo 45 -> 50 then crypt:awakening 50 -> 55')
                    assert(#rec.directors == 0,
                        'the crypt chain must not create any director')
                    assert(#rec.kicks == 0, 'the crypt chain must not kick a notice')
                    assert(rec.zoneChange and rec.zoneChange.zoneId == bahamut.zone.ULDAH
                        and rec.zoneChange.area == nil and rec.zoneChange.level == 0
                        and rec.zoneChange.spawnType == 15
                        and rec.zoneChange.x == QUICKSAND_LANDING.x
                        and rec.zoneChange.y == QUICKSAND_LANDING.y
                        and rec.zoneChange.z == QUICKSAND_LANDING.z
                        and rec.zoneChange.rot == QUICKSAND_LANDING.rot,
                        'the crypt chain lands the adventurer in the Quicksand')

                    local order = table.concat(rec.calls, ',')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local echoAt = callIndex(rec, 'transition:crypt:echo')
                    local awakeningAt = callIndex(rec, 'transition:crypt:awakening')
                    local zoneAt = callIndex(rec, 'changeZone')
                    assert(endEventAt and echoAt and awakeningAt and zoneAt,
                        'the crypt chain must end its event, record twice and warp; calls: '
                        .. order)
                    assert(endEventAt < echoAt and echoAt < awakeningAt and awakeningAt < zoneAt,
                        'the crypt order is endEvent, both records, changeZone; calls: '
                        .. order)
                end)

                it('answers a reminder in person at every phase the chatter covers', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    -- Each line is the spoken twin of the pearl call or the
                    -- pointer that covers the same stretch of the story.
                    local chatter =
                    {
                        { phase = 0,  enpc = enpc.MOMODI,              event = 'processEvent000_2' },
                        { phase = 5,  enpc = enpc.MOMODI,              event = 'processEvent000_2' },
                        { phase = 10, enpc = enpc.MOMODI,              event = 'processEvent000_2' },
                        { phase = 15, enpc = enpc.NOGELOIX,            event = 'processEvent030_2' },
                        { phase = 20, enpc = enpc.NOGELOIX,            event = 'processEvent030_2' },
                        { phase = 20, enpc = enpc.WORRISOME_ASSISTANT, event = 'processEvent040_2' },
                        { phase = 20, enpc = enpc.WELL_WASHED_LEECH,   event = 'processEvent040_4' },
                        { phase = 20, enpc = enpc.CHAPEAUED_CHAP,      event = 'processEvent040_5' },
                        { phase = 25, enpc = enpc.NOGELOIX,            event = 'processEvent030_2' },
                        { phase = 25, enpc = enpc.FLHAMINN,            event = 'processEvent050_2' },
                        { phase = 25, enpc = enpc.WORRISOME_ASSISTANT, event = 'processEvent040_2' },
                        { phase = 30, enpc = enpc.WELL_WASHED_LEECH,   event = 'processEvent040_4' },
                        { phase = 30, enpc = enpc.CHAPEAUED_CHAP,      event = 'processEvent040_5' },
                        { phase = 35, enpc = enpc.MOMODI,              event = 'processEvent065_2' },
                        { phase = 35, enpc = enpc.WORRISOME_ASSISTANT, event = 'processEvent040_2' },
                        { phase = 40, enpc = enpc.MOMODI,              event = 'processEvent070_2' },
                        { phase = 45, enpc = enpc.MOMODI,              event = 'processEvent070_2' },
                        { phase = 50, enpc = enpc.MOMODI,              event = 'processEvent070_2' },
                    }
                    for _, line in ipairs(chatter) do
                        local rec = driveHook(quest, 'onTalk', line.phase, line.enpc)
                        assert(rec.delegated[1] == line.event,
                            'the prog ' .. line.phase .. ' line must delegate ' .. line.event
                            .. ', got ' .. tostring(rec.delegated[1]))
                        assert(#rec.delegated == 1,
                            'the prog ' .. line.phase .. ' line answers once and stops')
                        assert(rec.transition == nil,
                            'the prog ' .. line.phase .. ' line must not move the journal')
                        for _, exit in ipairs(exitCalls) do
                            assert(not callsContain(rec, exit),
                                'the prog ' .. line.phase .. ' line must not move the adventurer')
                        end
                    end

                    -- The stables crowd has no line at the Ossuary phases.
                    local rec = driveHook(quest, 'onTalk', 40, enpc.WORRISOME_ASSISTANT)
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'an unowned talk at prog 40 answers nothing')
                end)

                it('reads the pearl pack that closes SEQ_030 and advances to SEQ_035', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(30)

                    quest.onNpcLS(player, owned, 1, 1)
                    assert(callsContain(rec, 'npcLs:72') and callsContain(rec, 'readNpcLsMsg'),
                        'the first pearl line keeps the pack open')
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == bahamut.displayName.MOMODI,
                        'pearl lines are sent on the NPC linkshell with Momodi as the sender')
                    assert(rec.transition and rec.transition.prog.from == 30
                        and rec.transition.prog.to == 35
                        and rec.transition.milestone == 'linkshell:035',
                        'the SEQ_030 pearl read advances to SEQ_035')

                    rec, player, owned = makeFixture(35)
                    quest.onNpcLS(player, owned, 1, 3)
                    assert(callsContain(rec, 'npcLs:154') and callsContain(rec, 'endOfNpcLsMsgs'),
                        'the pack re-reads at the phase it advanced to, ending on its last line')
                    assert(rec.transition == nil, 'the re-read at SEQ_035 does not advance again')

                    rec, player, owned = makeFixture(25)
                    quest.onNpcLS(player, owned, 1, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'readNpcLsMsg'),
                        'a phase with no pack armed reads nothing')
                end)

                it('leaves minemite kill EXP to the native reward owner', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onKillBNpc', 10, bahamut.bnpcClass.MINEMITE)
                    for _, call in ipairs(rec.calls) do
                        assert(not call:match('^addExp:'),
                            'a minemite kill has no additional fixed quest award')
                    end
                end)

                it('hands the gold dust over once and alternates the ally reminders', function()
                    local quest = loadDispatchQuest(row)
                    local dutySection
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.CENTRAL_THANALAN]
                        if zoneTable and zoneTable['Niellefresne'] then
                            dutySection = dutySection or section
                        end
                    end

                    assert(dutySection, 'the duty section owns the two ally talks')
                    assert(dutySection.check(nil, 10) == true
                        and dutySection.check(nil, 15) == false,
                        'the duty section answers only while the fight owns the journal')
                    local zoneTable = dutySection[bahamut.zone.CENTRAL_THANALAN]
                    local niellefresne = zoneTable['Niellefresne']
                    local greinfarr = zoneTable['Greinfarr']
                    assert(type(niellefresne.onTrigger) == 'function'
                        and type(greinfarr.onTrigger) == 'function',
                        'both allies answer through their own onTrigger')

                    local rec, player, owned = makeFixture(10)
                    local delegated = {}
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldMaster = _G.getWorldMaster
                    _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end
                    _G.getWorldMaster = function() return {} end
                    local ok, err = pcall(function()
                        niellefresne.onTrigger(player, npcAt(0), owned)
                        niellefresne.onTrigger(player, npcAt(0), owned)
                        niellefresne.onTrigger(player, npcAt(0), owned)
                        greinfarr.onTrigger(player, npcAt(0), owned)
                        greinfarr.onTrigger(player, npcAt(0), owned)
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldMaster = oldGetWorldMaster
                    assert(ok, err)

                    assert(delegated[1] == 'processEvent005_3',
                        'the first Niellefresne talk hands the pinch over, got '
                        .. tostring(delegated[1]))
                    assert(delegated[2] == 'processEvent005_4'
                        and delegated[3] == 'processEvent005_5',
                        'the later talks alternate the two reminder lines; delegates: '
                        .. table.concat(delegated, ','))
                    assert(delegated[4] == 'processEvent005_6'
                        and delegated[5] == 'processEvent005_7',
                        'Greinfarr answers his call once and then his reminder; delegates: '
                        .. table.concat(delegated, ','))

                    local dust = bahamut.item.NIELLEFRESNES_GOLD_DUST
                    local grants = 0
                    for _, call in ipairs(rec.calls) do
                        if call == 'addKeyItem:' .. tostring(dust) then grants = grants + 1 end
                    end

                    assert(grants == 1,
                        'the pinch is handed over exactly once per run, got ' .. grants)
                    assert(callsContain(rec, 'gameMessage:'
                            .. tostring(bahamut.gameMessage.OBTAIN_KEY_ITEM) .. ':' .. tostring(dust)),
                        'the handover states the key item the adventurer obtained')
                    assert(rec.vars.GoldDust == 1,
                        'the handover writes the channel the fight reads to redirect the beasts')
                    assert(rec.vars.NiellefresneReminders == 2,
                        'each later talk steps the reminder counter, got '
                        .. tostring(rec.vars.NiellefresneReminders))
                    assert(rec.vars.GreinfarrSpoke == 1,
                        'Greinfarr records that his call has been answered')
                end)

                it('keeps the pinch for the next talk while the key item package is full', function()
                    local quest = loadDispatchQuest(row)
                    local niellefresne
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.CENTRAL_THANALAN]
                        if zoneTable and zoneTable['Niellefresne'] and section.check(nil, 10) then
                            niellefresne = zoneTable['Niellefresne']
                            break
                        end
                    end

                    assert(niellefresne, 'the duty section owns the Niellefresne talk')
                    local dust = bahamut.item.NIELLEFRESNES_GOLD_DUST
                    local rec, player, owned = makeFixture(10, nil, 1)
                    rec.keyItems[bahamut.item.IMPERIAL_LETTER] = true
                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldMaster = _G.getWorldMaster
                    _G.callClientFunction = function(_player, _verb, _target, _actor, eventName)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return true
                    end
                    _G.getWorldMaster = function() return {} end
                    local ok, err = pcall(function()
                        niellefresne.onTrigger(player, npcAt(0), owned)
                        assert(rec.keyItems[dust] == nil and rec.vars.GoldDust == nil and
                            not callsContain(rec, 'delegateEvent:processEvent005_3') and
                            callsContain(rec, 'endEvent'),
                            'a full package must keep the scene, the pinch and the GoldDust channel')

                        rec.keyItems[bahamut.item.IMPERIAL_LETTER] = nil
                        niellefresne.onTrigger(player, npcAt(0), owned)
                        assert(rec.keyItems[dust] == true and rec.vars.GoldDust == 1 and
                            callsContain(rec, 'delegateEvent:processEvent005_3'),
                            'the next talk with room must hand the pinch over')
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldMaster = oldGetWorldMaster
                    assert(ok, err)
                end)

                it('exposes no after-warp notice payout', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.onNotice == nil,
                        'the crypt warp no longer pays the tale out through a notice handler')
                    assert(quest.afterWarpDirector == nil,
                        'the crypt warp no longer arms an after-warp director')
                end)

                it('hands Momodi the highest class level for the reward scene', function()
                    local quest = loadDispatchQuest(row)
                    local entry = bahamut.test.dispatch.npcRoute(quest, bahamut.zone.ULDAH, 'Momodi')
                    assert(entry and type(entry.onTrigger) == 'function',
                        'the turn-in must build its progressEvent per player')

                    local levels = { [bahamut.classId.GLA] = HIGHEST_CLASS_LEVEL, [bahamut.classId.PUG] = 7 }
                    local asked = {}
                    local player =
                    {
                        getClassLevel = function(_self, classId)
                            asked[#asked + 1] = classId
                            return levels[classId] or 1
                        end,
                    }
                    local _, _, owned = makeFixture(55)
                    local action = entry.onTrigger(player, npcAt(bahamut.enpcClass.MOMODI), owned, nil)
                    assert(type(action) == 'table' and action.id == 'processEventSystemMessage',
                        'the turn-in route returns the processEventSystemMessage event; got '
                        .. tostring(type(action) == 'table' and action.id or action))
                    assert(action.options[1] == HIGHEST_CLASS_LEVEL,
                        'the reward scene argument must be the highest class level, got '
                        .. tostring(action.options[1]))
                    assert(#asked > 1,
                        'the level must be read per class id, not from the active class alone')
                end)

                it('spends the pinch the adventurer carried out of the fight', function()
                    local quest = loadDispatchQuest(row)
                    local dust = bahamut.item.NIELLEFRESNES_GOLD_DUST
                    local completion
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEventSystemMessage'] then
                            completion = onFinish['processEventSystemMessage']
                        end
                    end

                    assert(completion, 'the reward section owns its completion')

                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward = { grant = function() end }
                    local rec, player, owned = makeFixture(55)
                    rec.keyItems[dust] = true
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local npc = { setQuestGraphic = function() end }
                    local oldCallClientFunction = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    local ok, err = pcall(function()
                        completion(player, npc, owned, 'processEventSystemMessage', 'eventFinish', nil)
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    assert(ok, err)

                    assert(callsContain(rec, 'removeKeyItem:' .. tostring(dust)),
                        'the closing tale spends the pinch of gold dust')
                    assert(rec.keyItems[dust] == nil,
                        'the pinch is gone from the key items once the tale closes')
                end)

                it('turns the tale in at the Momodi section route', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    local turnInSection
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEventSystemMessage'] then
                            completion = completion or onFinish['processEventSystemMessage']
                            turnInSection = turnInSection or section
                        end

                        if zoneTable then
                            assert(zoneTable['Momodi'] ~= nil,
                                'the reward section routes the Momodi turn-in actor')
                        end
                    end

                    assert(completion, 'the reward section owns its completion')
                    -- Cutthroat Prices holds DEFAULT on this same Momodi bucket,
                    -- and Golden Sacrifices' ACTIVE turn-in only matches while that
                    -- leg is held, so the turn-in takes ACTIVE too.
                    assert(turnInSection.priority == bahamut.questPriority.ACTIVE,
                        'the turn-in section declares the ACTIVE priority')
                    assert(turnInSection.check(nil, 55) == true
                        and turnInSection.check(nil, 50) == false,
                        'the turn-in answers only at the awakening phase')

                    local rec, player, owned = makeFixture(55)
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
                    completion(player, npc, owned, 'processEventSystemMessage', 'eventFinish', nil)
                    _G.callClientFunction = oldCallClientFunction
                    bahamut.questReward = savedQuestReward
                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call:match('^transition:completion') then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(#paid == 1 and paid[1].exp == 500 and paid[1].gil == 30000,
                        'the turn-in pays the declared reward once')
                    -- Parley rides the same reward: the client sheet grants it
                    -- from quest_new_reward.csv slot 4 of row 110012.
                    assert(type(paid[1].commands) == 'table' and #paid[1].commands == 1
                        and paid[1].commands[1] == bahamut.command.PARLEY,
                        'the turn-in teaches Parley with the reward')
                    assert(rec.transition and rec.transition.prog.from == 55
                        and rec.transition.prog.to == 60
                        and rec.transition.journal.phase == 60
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 55 -> 60 at its recorded provenance')
                    assert(rec.completed == CALAMITY_COMETH,
                        'the turn-in completes the quest by its id')
                    assert(graphic == nil,
                        'the turn-in handler makes no quest graphic write of its own')
                end)

                it('the two wounded bystanders answer a silent talk inside the fight', function()
                    local quest = loadDispatchQuest(row)
                    for _, name in ipairs({ 'Flhaminn', 'Ascilia' }) do
                        local entry, _npcs, section = bahamut.test.dispatch.npcRoute(
                            quest, bahamut.zone.CENTRAL_THANALAN, name)
                        assert(entry ~= nil and type(entry.onTrigger) == 'function',
                            name .. ' carries the talk condition the client colours green')
                        assert(section.check(nil, 10) == true and section.check(nil, 15) == false,
                            name .. ' answers only inside the fight leg')
                        local rec, player, owned = makeFixture(10, FIGHT_AREA)
                        entry.onTrigger(player, npcAt(0), owned)
                        assert(#rec.calls == 1 and rec.calls[1] == 'endEvent',
                            name .. ' ends the event and says nothing, got '
                            .. table.concat(rec.calls, ','))
                    end
                end)

                it('registers the gold dust use and records a lure only inside the fight', function()
                    local quest = loadDispatchQuest(row)
                    local handler = bahamut.itemUse.handlers[bahamut.item.NIELLEFRESNES_GOLD_DUST]
                    assert(type(handler) == 'function',
                        'loading the quest registers the gold dust item-use handler')
                    local reference =
                    { itemPackage = bahamut.inventoryLocation.KEYITEMS, slot = 0 }

                    local outside, outsidePlayer = makeFixture(10, nil)
                    handler(outsidePlayer, reference, { actorId = 4242 })
                    assert(#outside.calls == 0,
                        'outside the fight area the dust records nothing, got '
                        .. table.concat(outside.calls, ','))

                    local inside, insidePlayer = makeFixture(10, FIGHT_AREA)
                    handler(insidePlayer, reference, { actorId = 4242 })
                    assert(callsContain(inside, 'setCharVar:DustLureTarget:4242'),
                        'inside the fight the dust records the cursor target')
                    assert(callsContain(inside, 'setCharVar:DustLureRequest:1'),
                        'inside the fight the dust bumps the request counter the tick watches')

                    local bare, barePlayer = makeFixture(10, FIGHT_AREA)
                    handler(barePlayer, reference, nil)
                    assert(callsContain(bare, 'setCharVar:DustLureTarget:0'),
                        'no cursor target records the zero the tick reads as a refusal')

                    local late, latePlayer = makeFixture(15, FIGHT_AREA)
                    handler(latePlayer, reference, { actorId = 4242 })
                    assert(#late.calls == 0,
                        'after the fight leg the dust records nothing, got '
                        .. table.concat(late.calls, ','))
                end)
            end)

            -- A client push reaches the quest through the actor template, so
            -- these drive the real template's onEventStarted and the real
            -- dispatcher rather than calling quest.onPush directly.
            describe('Template-path pushes', function()
                local DOOR_TEMPLATE = 'scripts/actor_templates/object/ObjectEventDoor.lua'
                local POPULACE_TEMPLATE = 'scripts/actor_templates/populace/PopulaceStandard.lua'
                local PUSH_EVENT_TYPE = 2

                local function loadTemplate(path)
                    for _, enumPath in ipairs(
                        {
                            'scripts/enum/actor_state.lua',
                            'scripts/enum/spawn.lua',
                            'scripts/data/teleports.lua',
                            'scripts/globals/teleports.lua',
                        }) do
                        dofile(enumPath)
                    end

                    return dofile(path)
                end

                -- The refresh mirrors the engine: it re-derives the ENpc rows
                -- from the journal phase the transition just wrote.
                local function pushThroughTemplate(templatePath, phase, classId, actorName, privateArea)
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(phase, privateArea)
                    owned.updateENpcs = function()
                        rec.calls[#rec.calls + 1] = 'updateENpcs'
                        quest.onStateChange(player, owned)
                    end
                    player.hasQuest = function(_self, questId) return questId == CALAMITY_COMETH end
                    player.getZoneId = function() return bahamut.zone.ULDAH_209 end
                    player.getEventType = function() return PUSH_EVENT_TYPE end
                    player.getEventName = function() return 'pushDefault' end
                    rec.endEvents = 0
                    local endEvent = player.endEvent
                    player.endEvent = function(...)
                        rec.endEvents = rec.endEvents + 1
                        return endEvent(...)
                    end
                    local npc =
                    {
                        actorName = actorName,
                        getName = function() return actorName end,
                        getActorClassId = function() return classId end,
                    }

                    local oldCallClientFunction = _G.callClientFunction
                    local oldGetWorldManager = _G.getWorldManager
                    _G.callClientFunction = function(_player, verb, _target, _owner, eventName)
                        if verb == 'eventDoorMoveAsk' then
                            rec.calls[#rec.calls + 1] = 'eventDoorMoveAsk'
                            return 0
                        end

                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                        return nil
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function(_self, _player, area, level, x, y, z, rot)
                                rec.warps[#rec.warps + 1] =
                                { area = area, level = level, x = x, y = y, z = z, rot = rot }
                                rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                            end,
                            changeZone = function(_self, _player, area, level, _spawnType, _x, _y, _z, _rot, zoneId)
                                rec.zoneChange = { zoneId = zoneId, area = area, level = level }
                                rec.calls[#rec.calls + 1] = 'changeZone'
                            end,
                            changeZoneContent = function() rec.calls[#rec.calls + 1] = 'changeZoneContent' end,
                            warpToPosition = function() rec.calls[#rec.calls + 1] = 'warpToPosition' end,
                        }
                    end

                    local ok, err = pcall(function()
                        local entity = loadTemplate(templatePath)
                        entity.onEventStarted(player, npc, 'pushDefault')
                    end)
                    _G.callClientFunction = oldCallClientFunction
                    _G.getWorldManager = oldGetWorldManager
                    assert(ok, err)
                    return rec, quest
                end

                it('delegates the roadside scene, advances 40 -> 45 and warps on the first ARRZANETH_TRIGGER push', function()
                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 40,
                        bahamut.enpcClass.ARRZANETH_TRIGGER, 'Arrzaneth_Trig')
                    assert(not callsContain(rec, 'eventDoorMoveAsk'),
                        'the Ossuary trigger asks no move question')
                    assert(rec.delegated[1] == 'processEvent080' and #rec.delegated == 1,
                        'the first push delegates processEvent080 once, got ' .. tostring(rec.delegated[1]))
                    assert(#rec.transitions == 1 and rec.transition.milestone == 'arrzaneth:approach'
                        and rec.transition.prog.from == 40 and rec.transition.prog.to == 45
                        and rec.transition.journal.phase == 45,
                        'the first push advances Prog and journal 40 -> 45')
                    assert(#rec.warps == 1 and rec.warps[1].area == 'PrivateAreaMasterPast'
                        and rec.warps[1].level == 7
                        and rec.warps[1].x == -250.265 and rec.warps[1].y == 202.000
                        and rec.warps[1].z == 209.839,
                        'the first push warps to private area level 7')

                    local order = table.concat(rec.calls, ',')
                    local sceneAt = callIndex(rec, 'delegateEvent:processEvent080')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:arrzaneth:approach')
                    local refreshAt = callIndex(rec, 'updateENpcs')
                    local warpAt = callIndex(rec, 'warpToPrivateArea')
                    assert(sceneAt and endEventAt and transitionAt and refreshAt and warpAt
                        and sceneAt < endEventAt and endEventAt < transitionAt
                        and transitionAt < refreshAt and refreshAt < warpAt,
                        'the order is scene, endEvent, transition, ENpc refresh, warp; calls: ' .. order)
                end)

                it('ends the event before the warp on the first ARRZANETH_TRIGGER push', function()
                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 40,
                        bahamut.enpcClass.ARRZANETH_TRIGGER, 'Arrzaneth_Trig')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local warpAt = callIndex(rec, 'warpToPrivateArea')
                    assert(rec.endEvents >= 1 and endEventAt and warpAt and endEventAt < warpAt,
                        'the first endEvent must precede the warp; calls: ' .. table.concat(rec.calls, ','))
                end)

                it('replays the roadside scene and warps without advancing on a repeat push at 45', function()
                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 45,
                        bahamut.enpcClass.ARRZANETH_TRIGGER, 'Arrzaneth_Trig')
                    assert(rec.delegated[1] == 'processEvent080' and #rec.delegated == 1,
                        'the repeat push replays processEvent080, got ' .. tostring(rec.delegated[1]))
                    assert(#rec.transitions == 0,
                        'the repeat push does not move Prog or the journal')
                    assert(#rec.warps == 1 and rec.warps[1].area == 'PrivateAreaMasterPast'
                        and rec.warps[1].level == 7,
                        'the repeat push re-enters private area level 7')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local warpAt = callIndex(rec, 'warpToPrivateArea')
                    assert(endEventAt and warpAt and endEventAt < warpAt,
                        'the first endEvent must precede the warp; calls: ' .. table.concat(rec.calls, ','))
                end)

                it('arms CRYPT_TRIGGER with push enabled once the 40 -> 45 transition is applied', function()
                    local phase45 = loadDispatchQuest(row).phases[45]
                    local declared
                    for _, entry in ipairs(phase45.enpcs) do
                        if type(entry) == 'table' and entry.enpc == bahamut.enpcClass.CRYPT_TRIGGER then
                            declared = entry
                        end
                    end

                    assert(declared and declared.push == true,
                        'the phase-45 declaration lists CRYPT_TRIGGER with push enabled')

                    local rec = pushThroughTemplate(POPULACE_TEMPLATE, 40,
                        bahamut.enpcClass.ARRZANETH_TRIGGER, 'Arrzaneth_Trig')
                    assert(rec.pushed[bahamut.enpcClass.CRYPT_TRIGGER] == true
                        and rec.icons[bahamut.enpcClass.CRYPT_TRIGGER] == bahamut.questIcon.HIDE
                        and rec.talked[bahamut.enpcClass.CRYPT_TRIGGER] == false,
                        'the refresh after the transition arms CRYPT_TRIGGER as a push-only row')
                    assert(rec.pushed[bahamut.enpcClass.ARRZANETH_TRIGGER] == true,
                        'the refresh after the transition keeps ARRZANETH_TRIGGER armed')
                end)

                it('routes CRYPT_TRIGGER at prog 45 inside the private area through ObjectEventDoor', function()
                    local rec = pushThroughTemplate(DOOR_TEMPLATE, 45,
                        bahamut.enpcClass.CRYPT_TRIGGER, 'Man2u0_Crypt_Trig', ECHO)
                    assert(not callsContain(rec, 'eventDoorMoveAsk'),
                        'a quest-held door must not fall through to the move question; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.delegated[1] == 'processEvent085' and #rec.delegated == 1,
                        'the crypt gate plays processEvent085 once, got ' .. tostring(rec.delegated[1]))
                    assert(#rec.transitions == 2
                        and rec.transitions[1].milestone == 'crypt:echo'
                        and rec.transitions[2].milestone == 'crypt:awakening',
                        'the crypt gate records crypt:echo then crypt:awakening')
                    assert(rec.zoneChange and rec.zoneChange.zoneId == bahamut.zone.ULDAH,
                        'the crypt gate lands the adventurer in the Quicksand')
                end)
            end)
        end,
    },
    {
        name = 'Fade to White',
        questPath = 'scripts/quests/main_scenario/05_Fade_to_White.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Fade to White
            -----------------------------------

            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/command.lua')
            dofile('scripts/enum/game_message.lua')

            local FADE_TO_WHITE = bahamut.quest.mainScenario.FADE_TO_WHITE
            local TOGETHER_WE_STAND = bahamut.quest.mainScenario.TOGETHER_WE_STAND
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD

            -- The client picks one of the shipped companion presets and hands
            -- its actor class id back; skin is that id's offset from the band
            -- base, which is the only value the server stores.
            local COMPANION_CLASS_BASE = 1070000
            -- actor_class_graphic.base for the preset ids these cases feed: the
            -- column the stored personality is derived from.
            local companionBase =
            {
                [1070001] = 1,
                [1070003] = 3,
                [1070005] = 4,
                [1070013] = 7,
                [1070015] = 9,
            }

            -- The naming duty is a content area of the ward, so a session
            -- inside it reads this private area where the public Sands reads
            -- none (sql/zone_private_areas.sql row 59).
            local NAMING_AREA = 'SimpleContent30080'

            local NAMING_LANDING =
            { x = -200.262, y = 0.000, z = -159.890, rot = -1.568, spawnType = 16 }
            local NAMING_EXIT_LANDING = { x = -200.262, y = 0.000, z = -159.890, rot = 0.000 }
            local WARD_LANDING = { x = -205.250, y = 0.000, z = -160.000, rot = 1.550 }
            local WEST_OFFICE_LANDING = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
            local EAST_OFFICE_LANDING = { x = -142.750, y = 1.000, z = -160.000, rot = -1.600 }
            local ULDAH_LANDING = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

            local PHASES = { 0, 5, 10, 20, 25, 27 }

            local function makeFixture(phase, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    phase = phase,
                    icons = {},
                    talked = {},
                    pushed = {},
                    flags = opts.flags or {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    npcLinkshells = {},
                    commands = {},
                    warps = {},
                    contentWarps = {},
                    applied = {},
                    zoneId = opts.zoneId or MERCHANTS_WARD,
                    privateArea = opts.privateArea,
                    holder = opts.holder == true,
                    finisher = opts.finisher == true,
                    -- What a companionless character carries: skin 1,
                    -- personality 1, coordinate 1, nickname '???'.
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_BASE + 1,
                            skin = 1,
                            personality = 1,
                            coordinate = 1,
                            nickname = '???',
                        },
                }
                local owned
                owned =
                {
                    questId = FADE_TO_WHITE,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setQuestFlag:' .. tostring(bit)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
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
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil, never
                    -- the bare area name.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = 1 }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    hasQuest = function(_self, id)
                        return rec.holder and id == FADE_TO_WHITE
                    end,
                    hasCompletedQuest = function(_self, id)
                        return rec.finisher and id == FADE_TO_WHITE
                    end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    -- The one-argument write: the engine derives the skin and
                    -- looks the personality up, so the script supplies neither.
                    setSNpc = function(_self, actorClassId)
                        rec.companion.actorClassId = actorClassId
                        rec.companion.skin = actorClassId - COMPANION_CLASS_BASE
                        rec.companion.personality = companionBase[actorClassId] or 1
                        rec.calls[#rec.calls + 1] = 'setSNpc:' .. tostring(actorClassId)
                    end,
                    setSNpcNickname = function(_self, nickname)
                        rec.companion.nickname = nickname
                        rec.calls[#rec.calls + 1] = 'setSNpcNickname:' .. tostring(nickname)
                    end,
                    -- The helper takes the xtx_npclslist row, not the wire index.
                    grantNpcLinkshell = function(_self, sheetRow)
                        rec.npcLinkshells[#rec.npcLinkshells + 1] = sheetRow
                        rec.calls[#rec.calls + 1] = 'grantNpcLinkshell:' .. tostring(sheetRow)
                    end,
                    learnCommand = function(_self, commandId)
                        rec.commands[commandId] = true
                        rec.calls[#rec.calls + 1] = 'learnCommand:' .. tostring(commandId)
                    end,
                    hasCommand = function(_self, commandId)
                        return rec.commands[commandId] == true
                    end,
                    runEventFunction = function() return true end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    changeMusic = function(_self, track)
                        rec.calls[#rec.calls + 1] = 'changeMusic:' .. tostring(track)
                    end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                }
                return rec, player, owned
            end

            -- The duty surface: the content-area factory, the director the area
            -- hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                player.getZone = function()
                    return
                    {
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                    }
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] =
                        added == director and 'addDirector' or 'addDirector:other'
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] =
                        added == director and 'setLoginDirector' or 'setLoginDirector:other'
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] =
                    { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing,
            -- which an absent key cannot express: absent means "not asked here".
            local NO_ANSWER = {}

            -- Scripted client answers, keyed by the event that asks: a list
            -- stands for a multi-value return, anything else for a single one.
            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getStaticActor = _G.getStaticActor,
                    getWorldMaster = _G.getWorldMaster,
                }
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getStaticActor = function(name) return { actorName = name } end
                _G.getWorldMaster = function() return {} end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getStaticActor = saved.getStaticActor
                _G.getWorldMaster = saved.getWorldMaster
            end

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one.
            local function driveHook(quest, hook, phase, classId, opts)
                local rec, player, owned = makeFixture(phase, opts)
                installDutyMocks(rec, player)
                local saved = installClientMocks(rec)
                local ok, err = pcall(function()
                    quest[hook](player, owned, { getActorClassId = function() return classId end })
                end)
                restoreClientMocks(saved)
                assert(ok, err)
                return rec
            end

            -- The route drivers: sections hand their handler the npc, so the
            -- content actor and Momodi are driven through onTrigger instead.
            local function driveRoute(quest, handler, phase, opts, npc)
                local rec, player, owned = makeFixture(phase, opts)
                installDutyMocks(rec, player)
                local saved = installClientMocks(rec)
                local outcome
                local ok, err = pcall(function()
                    outcome = handler(player, npc or {}, owned)
                end)
                restoreClientMocks(saved)
                assert(ok, err)
                return rec, outcome, player, owned
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local storyBeats =
            {
                {
                    label = 'the west office door push',
                    hook = 'onPush',
                    phase = 0,
                    enpc = bahamut.enpcClass.OFFICE_WEST_DOOR,
                    event = 'pE10',
                    answers = { eventDoorMoveAsk = 1 },
                    asksToMove = true,
                    milestone = 'solar:audience',
                    to = 5,
                    exit = 'warpToPosition',
                    landing = WEST_OFFICE_LANDING,
                },
                {
                    label = 'the Minfilia audience talk',
                    hook = 'onTalk',
                    phase = 5,
                    enpc = bahamut.enpcClass.MINFILIA,
                    event = 'pE20',
                    answers = { pE20 = 1 },
                    milestone = 'solar:echo',
                    to = 10,
                },
                {
                    label = 'the Minfilia decision talk',
                    hook = 'onTalk',
                    phase = 10,
                    enpc = bahamut.enpcClass.MINFILIA,
                    event = 'pE25',
                    answers = { pE25 = 1 },
                    milestone = 'path:joined',
                    to = 20,
                    exit = 'warpToPosition',
                    landing = EAST_OFFICE_LANDING,
                },
                {
                    label = 'the Tataru register talk',
                    hook = 'onTalk',
                    phase = 20,
                    enpc = bahamut.enpcClass.TATARU,
                    event = 'processSnpcSelect',
                    answers = { processSnpcSelect = { 1070005, 1 } },
                    milestone = 'path:companion',
                    to = 25,
                },
            }

            local exitCalls =
            {
                'changeZone',
                'changeZoneContent',
                'warpToPosition',
                'warpToPrivateArea',
                'warpToPublicArea',
            }

            describe('Phases and engine beats', function()
                it('derives its per-phase icons and markers from one declaration', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon
                    local marker = bahamut.journalMarker.fadeToWhite

                    local function drive(phase, opts)
                        local rec, player, owned = makeFixture(phase, opts)
                        quest.onStateChange(player, owned)
                        rec.journal = { quest.getJournalMarkers(player, owned) }
                        return rec
                    end

                    local inSands = { zoneId = MERCHANTS_WARD }
                    local outside = { zoneId = bahamut.zone.ULDAH }

                    local rec = drive(0, inSands)
                    assert(rec.talked[enpc.TATARU] == true,
                        'prog 0 leaves Tataru talkable for her briefing')
                    assert(rec.icons[enpc.OFFICE_WEST_DOOR] == icon.HIDE,
                        'prog 0 cues the west office door as the way to Minfilia')
                    assert(rec.icons[enpc.SANDS_EXIT_DOOR] == icon.NONE,
                        'the exit door is a move-only row')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MINFILIA,
                        'inside the Waking Sands prog 0 marks Minfilia')

                    rec = drive(0, outside)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MARKET_ENTRANCE,
                        'outside the Sands prog 0 points back at the market entrance')

                    rec = drive(5, inSands)
                    assert(rec.icons[enpc.MINFILIA] == icon.MAP,
                        'prog 5 sends the adventurer to Minfilia')
                    assert(rec.icons[enpc.OFFICE_WEST_DOOR] == icon.NONE
                        and rec.icons[enpc.OFFICE_EAST_DOOR] == icon.NONE,
                        'both office doors are move-only once the audience is open')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MINFILIA,
                        'prog 5 keeps the Minfilia marker')

                    rec = drive(10, inSands)
                    assert(rec.icons[enpc.MINFILIA] == icon.MAP,
                        'prog 10 keeps Minfilia marked for the decision')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MINFILIA_DECISION,
                        'prog 10 marks the decision to walk the Path')

                    rec = drive(20, inSands)
                    assert(rec.icons[enpc.TATARU] == icon.MAP,
                        'prog 20 sends the adventurer to Tataru\'s register')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.TATARU,
                        'prog 20 marks Tataru in-zone')

                    rec = drive(25, inSands)
                    assert(rec.icons[enpc.PATH_PEARL_GUILD_TRIGGER] == icon.HIDE
                        and rec.pushed[enpc.PATH_PEARL_GUILD_TRIGGER] == true,
                        'prog 25 arms the guild pearl trigger as a silent push row')
                    assert(#rec.journal == 0,
                        'prog 25 waits on the pearl, so it marks nothing on the map')

                    rec = drive(27, inSands)
                    assert(rec.icons[enpc.TATARU] == icon.MAP
                        and rec.icons[enpc.MOMODI] ~= icon.PLATE,
                        'prog 27 before the naming shows Tataru, not Momodi')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.TATARU,
                        'prog 27 before the naming marks Tataru in-zone')

                    rec = drive(27, outside)
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MARKET_ENTRANCE,
                        'prog 27 outside the Sands points back at the market entrance')

                    rec = drive(27, { zoneId = MERCHANTS_WARD, privateArea = NAMING_AREA })
                    assert(#rec.journal == 0,
                        'inside the naming area the journal has nothing to point at')

                    rec = drive(27,
                        {
                            zoneId = bahamut.zone.ULDAH,
                            flags = { [quest.flags.CompanionNamed] = true },
                        })
                    assert(rec.icons[enpc.MOMODI] == icon.PLATE,
                        'prog 27 after the naming shows Momodi the plate icon')
                    assert(#rec.journal == 1 and rec.journal[1] == marker.MOMODI,
                        'prog 27 after the naming marks the Quicksand')
                end)

                it('states an explicit icon on every push row it declares', function()
                    local quest = loadDispatchQuest(row)
                    local icon = bahamut.questIcon
                    local phases = rawget(quest, 'phases')
                    assert(type(phases) == 'table', 'the quest must declare its phase table')

                    local storyRows = 0
                    local moveRows = 0
                    for phase, declaration in pairs(phases) do
                        for _, entry in ipairs(declaration.enpcs or {}) do
                            if type(entry) == 'table' and entry.push == true then
                                assert(entry.icon == icon.HIDE or entry.icon == icon.NONE,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must state its icon, got ' .. tostring(entry.icon))
                                assert(entry.talk == false,
                                    'the push row for ENpc ' .. tostring(entry.enpc)
                                    .. ' at phase ' .. tostring(phase)
                                    .. ' must refuse talks')
                                if entry.icon == icon.HIDE then
                                    storyRows = storyRows + 1
                                else
                                    moveRows = moveRows + 1
                                end
                            end
                        end
                    end

                    assert(storyRows == 2,
                        'only the first west-door push and the guild pearl trigger carry a cue, got '
                        .. storyRows)
                    assert(moveRows > 0, 'the doors are move-only rows')

                    for _, phase in ipairs(PHASES) do
                        for _, entry in ipairs(phases[phase].enpcs or {}) do
                            local classId = type(entry) == 'table' and entry.enpc or entry
                            assert(classId ~= bahamut.enpcClass.MARKET_ENTRANCE,
                                'phase ' .. phase .. ' must not arm the market entrance: a holder '
                                .. 'keeps the ward menu, whose Merchant Wards option walks them in')
                        end
                    end
                end)

                it('seeds the start milestone on the resumed accept scene', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(65535)

                    quest.onStart(player, owned)

                    assert(rec.transition and rec.transition.milestone == 'quest:start'
                        and rec.transition.prog.to == 0
                        and rec.transition.journal.phase == 0
                        and rec.transition.cause == 'coroutineComplete',
                        'onStart seeds the start milestone at Prog 0 on the resumed coroutine')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:quest:start')
                    assert(endEventAt and transitionAt and endEventAt < transitionAt,
                        'onStart ends the accept scene before it records; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('walks every advancing step to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            { answers = step.answers })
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
                        for _, exit in ipairs(exitCalls) do
                            assert(callsContain(rec, exit) == (step.exit == exit),
                                step.label .. ' must leave the adventurer through '
                                .. tostring(step.exit) .. ', not ' .. exit)
                        end

                        if step.landing ~= nil then
                            assertLanding(rec.warps[1], step.landing, step.label)
                        end

                        -- A door step replays the door class's move question
                        -- ahead of its scene; a talk step never asks it.
                        if step.asksToMove then
                            assert(rec.calls[1] == 'eventDoorMoveAsk',
                                step.label .. ' must ask the client to move first; calls: '
                                .. table.concat(rec.calls, ','))
                        else
                            assert(not callsContain(rec, 'eventDoorMoveAsk'),
                                step.label .. ' must not ask the client to move')
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does.
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            { answers = step.answers })
                        local order = table.concat(rec.calls, ',')
                        local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                        local refreshAt = callIndex(rec, 'updateENpcs')
                        assert(delegateAt and endEventAt and transitionAt and refreshAt,
                            step.label .. ' must delegate, end its event, transition and '
                            .. 'refresh; calls: ' .. order)
                        assert(delegateAt < transitionAt and transitionAt < refreshAt,
                            step.label .. ' must delegate before it records and refresh after; '
                            .. 'calls: ' .. order)
                        if step.exit ~= nil then
                            local exitAt = callIndex(rec, step.exit)
                            assert(exitAt and endEventAt < transitionAt and refreshAt < exitAt,
                                step.label .. ' must order endEvent, transition, refresh, '
                                .. step.exit .. '; calls: ' .. order)
                        end
                    end
                end)

                it('holds the journal where the client declines the Solar', function()
                    local quest = loadDispatchQuest(row)

                    -- pE20 answers 0 when the adventurer has not used the Echo.
                    local rec = driveHook(quest, 'onTalk', 5, bahamut.enpcClass.MINFILIA,
                        { answers = { pE20 = 0 } })
                    assert(rec.delegated[1] == 'pE20' and rec.transition == nil,
                        'an unused Echo plays the audience without moving the journal')
                    assert(callsContain(rec, 'endEvent'),
                        'an unused Echo still closes the window')

                    -- pE25 answers 2 when the Path is declined; the wiki says a
                    -- refusal only gets the adventurer asked again.
                    rec = driveHook(quest, 'onTalk', 10, bahamut.enpcClass.MINFILIA,
                        { answers = { pE25 = 2 } })
                    assert(rec.delegated[1] == 'pE25' and rec.transition == nil,
                        'a declined Path leaves the adventurer at prog 10')
                    assert(callsContain(rec, 'endEvent'),
                        'a declined Path still closes the window')
                    for _, exit in ipairs(exitCalls) do
                        assert(not callsContain(rec, exit),
                            'a declined Path must not move the adventurer')
                    end
                end)

                it('opens the register once, then reopens it past the introduction', function()
                    local quest = loadDispatchQuest(row)
                    local TATARU = bahamut.enpcClass.TATARU

                    -- Quit answers -1 in both slots, so nothing is stored.
                    local rec = driveHook(quest, 'onTalk', 20, TATARU,
                        { answers = { processSnpcSelect = { -1, -1 } } })
                    assert(rec.delegated[1] == 'processSnpcSelect',
                        'the first register talk plays the full introduction')
                    assert(rec.transition == nil and #rec.npcLinkshells == 0,
                        'a cancelled register stores nothing and grants no pearl')
                    assert(not callsContain(rec, 'setSNpc:-1'),
                        'a cancelled register must not write a companion')
                    assert(rec.flags[quest.flags.RegisterOpened] == true,
                        'a cancelled register records that the introduction has played')
                    assert(callsContain(rec, 'endEvent'),
                        'a cancelled register still closes the window')

                    -- The reselect skips the introduction the client already played.
                    rec = driveHook(quest, 'onTalk', 20, TATARU,
                        {
                            flags = { [quest.flags.RegisterOpened] = true },
                            answers = { processSnpcReselect = { 1070013, 1 } },
                        })
                    assert(rec.delegated[1] == 'processSnpcReselect',
                        'a second register talk reopens past the introduction, got '
                        .. tostring(rec.delegated[1]))
                    assert(callsContain(rec, 'setSNpc:1070013'),
                        'the reselect stores the companion the client chose')
                    assert(rec.companion.skin == 13
                        and rec.companion.personality == companionBase[1070013],
                        'the stored skin is the class id offset and the personality its graphic base')
                    assert(rec.transition and rec.transition.milestone == 'path:companion',
                        'the reselect advances the journal the way the first pass would')
                end)

                it('grants the Path pearl at the register before the transition records', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onTalk', 20, bahamut.enpcClass.TATARU,
                        { answers = { processSnpcSelect = { 1070005, 1 } } })

                    assert(#rec.npcLinkshells == 1
                        and rec.npcLinkshells[1] == bahamut.npcLinkshell.PATH_OF_THE_TWELVE,
                        'the register grants the Path of the Twelve pearl by its sheet row')
                    assert(rec.companion.actorClassId == 1070005 and rec.companion.skin == 5
                        and rec.companion.personality == companionBase[1070005],
                        'the register stores the chosen preset and its derived personality')
                    assert(rec.companion.nickname == '???',
                        'the register leaves the placeholder nickname for the naming duty')
                    local grantAt = callIndex(rec,
                        'grantNpcLinkshell:' .. bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
                    local transitionAt = callIndex(rec, 'transition:path:companion')
                    assert(grantAt and transitionAt and grantAt < transitionAt,
                        'the pearl must be owned before the transition records; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(not callsContain(rec,
                            'newNpcLsMsg:' .. bahamut.npcLinkshell.PATH_OF_THE_TWELVE),
                        'the register grants the pearl silently; the guild trigger rings it')
                end)

                it('rings the Path pearl at a guild entrance only while prog 25 waits', function()
                    local quest = loadDispatchQuest(row)
                    local TRIGGER = bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER
                    local ring = 'newNpcLsMsg:' .. bahamut.npcLinkshell.PATH_OF_THE_TWELVE

                    -- The trigger is one class shared by all three guild
                    -- entrances, so the push must ring in every home city.
                    for _, zoneId in ipairs(
                        { bahamut.zone.ULDAH, bahamut.zone.LIMSA_LOMINSA, bahamut.zone.GRIDANIA }) do
                        local rec = driveHook(quest, 'onPush', 25, TRIGGER, { zoneId = zoneId })
                        assert(callsContain(rec, ring),
                            'the guild trigger rings the Path pearl at prog 25, calls: '
                            .. table.concat(rec.calls, ','))
                        assert(rec.transition == nil and #rec.delegated == 0,
                            'the ring plays no scene and moves no journal')
                        assert(callsContain(rec, 'endEvent'), 'the ring closes its own window')
                        for _, exit in ipairs(exitCalls) do
                            assert(not callsContain(rec, exit),
                                'the ring leaves the adventurer at the entrance')
                        end
                    end

                    for _, phase in ipairs({ 20, 27 }) do
                        local rec = driveHook(quest, 'onPush', phase, TRIGGER,
                            { zoneId = bahamut.zone.ULDAH })
                        assert(not callsContain(rec, ring),
                            'prog ' .. phase .. ' must not ring a pearl the story is past')
                    end
                end)

                it('reads the pearl from Tataru and advances only on its opening phase', function()
                    local quest = loadDispatchQuest(row)
                    local SHEET_ROW = bahamut.npcLinkshell.PATH_OF_THE_TWELVE

                    local rec, player, owned = makeFixture(25)
                    quest.onNpcLS(player, owned, SHEET_ROW, 1)
                    assert(callsContain(rec, 'npcLs:'
                            .. bahamut.questText.fadeToWhite.GREETINGS_BEAR_GOOD_TIDINGS_LADY),
                        'the pearl read carries Tataru\'s summons, calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.channel == bahamut.messageType.NPC_LINKSHELL
                        and rec.displayId == bahamut.displayName.TATARU,
                        'the pearl line comes from Tataru on the NPC linkshell')
                    assert(callsContain(rec, 'endOfNpcLsMsgs'),
                        'the single-line pack closes as it is read')
                    assert(rec.transition and rec.transition.prog.from == 25
                        and rec.transition.prog.to == 27
                        and rec.transition.milestone == 'linkshell:027',
                        'the pearl read opens the naming leg')

                    rec, player, owned = makeFixture(27)
                    quest.onNpcLS(player, owned, SHEET_ROW, 1)
                    assert(callsContain(rec, 'npcLs:'
                            .. bahamut.questText.fadeToWhite.GREETINGS_BEAR_GOOD_TIDINGS_LADY),
                        'the pack re-reads at the phase it advanced to')
                    assert(rec.transition == nil,
                        'a prog 27 re-read must not advance the journal again')

                    -- Only the Path's own linkshell carries this pack.
                    rec, player, owned = makeFixture(25)
                    quest.onNpcLS(player, owned, bahamut.npcLinkshell.ADVENTURERS_GUILD, 1)
                    assert(rec.transition == nil and not callsContain(rec, 'endOfNpcLsMsgs'),
                        'another linkshell reads nothing from this quest')
                end)

                it('moves the adventurer through the Sands doors at every phase', function()
                    local quest = loadDispatchQuest(row)
                    local askYes = { answers = { eventDoorMoveAsk = 1 } }

                    for _, phase in ipairs(PHASES) do
                        local rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.SANDS_EXIT_DOOR, askYes)
                        assert(rec.calls[1] == 'eventDoorMoveAsk',
                            'the prog ' .. phase .. ' exit door asks the client to move first')
                        local endEventAt = callIndex(rec, 'endEvent')
                        local changeZoneAt = callIndex(rec, 'changeZone')
                        assert(endEventAt and changeZoneAt and endEventAt < changeZoneAt,
                            'the prog ' .. phase
                            .. ' exit door ends its event before it changes zone')
                        assert(rec.zoneChange and rec.zoneChange.zoneId == bahamut.zone.ULDAH,
                            'the prog ' .. phase .. ' exit door leaves for Ul\'dah')
                        assertLanding(rec.zoneChange, ULDAH_LANDING,
                            'the prog ' .. phase .. ' exit door')
                        assert(rec.transition == nil,
                            'the prog ' .. phase .. ' exit door moves no journal')
                    end

                    -- The west door plays its scene once; past prog 0 it is a
                    -- plain way into the Solar.
                    for _, phase in ipairs({ 5, 10 }) do
                        local rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.OFFICE_WEST_DOOR, askYes)
                        assert(rec.calls[1] == 'eventDoorMoveAsk',
                            'the prog ' .. phase .. ' west door asks the client to move first')
                        assert(#rec.delegated == 0 and rec.transition == nil,
                            'the prog ' .. phase .. ' west door replays no scene')
                        assertLanding(rec.warps[1], WEST_OFFICE_LANDING,
                            'the prog ' .. phase .. ' west door')

                        rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.OFFICE_EAST_DOOR, askYes)
                        assert(rec.calls[1] == 'eventDoorMoveAsk',
                            'the prog ' .. phase .. ' east door asks the client to move first')
                        assert(#rec.delegated == 0 and rec.transition == nil,
                            'the prog ' .. phase .. ' east door replays no scene')
                        assertLanding(rec.warps[1], EAST_OFFICE_LANDING,
                            'the prog ' .. phase .. ' east door')
                    end
                end)

                it('leaves the adventurer in place when a Sands door move is declined', function()
                    local quest = loadDispatchQuest(row)
                    local askNo = { answers = { eventDoorMoveAsk = 0 } }

                    for _, door in ipairs(
                        { bahamut.enpcClass.SANDS_EXIT_DOOR,
                            bahamut.enpcClass.OFFICE_WEST_DOOR, bahamut.enpcClass.OFFICE_EAST_DOOR,
                        }) do
                        for _, phase in ipairs({ 0, 5 }) do
                            local rec = driveHook(quest, 'onPush', phase, door, askNo)
                            assert(#rec.calls == 2 and rec.calls[1] == 'eventDoorMoveAsk'
                                and rec.calls[2] == 'endEvent',
                                'a declined ask at door ' .. door .. ' prog ' .. phase
                                .. ' only closes the window; calls: ' .. table.concat(rec.calls, ','))
                            assert(#rec.delegated == 0 and rec.transition == nil,
                                'a declined ask plays no scene and moves no journal')
                        end
                    end
                end)

                -- Trl0l3 is Tataru's "Selecting a Different Path Companion"
                -- topic once the quest is completed; the level-12 briefing
                -- copy leaves it out.
                local function reselectTopic()
                    local bucket = bahamut.questDispatch._topics[bahamut.enpcClass.TATARU]
                    assert(bucket ~= nil and #bucket == 1 and bucket[1].staticActor == 'Trl0l3',
                        'Fade to White registers the Trl0l3 topic on Tataru at load')
                    return bucket[1]
                end

                local function driveReselect(opts)
                    local rec, player = makeFixture(30, opts)
                    local saved = installClientMocks(rec)
                    local installed = _G.callClientFunction
                    local owners = {}
                    _G.callClientFunction = function(pl, verb, target, actor, eventName, ...)
                        if verb == 'delegateEvent' then
                            owners[eventName] = actor and actor.actorName
                        end

                        return installed(pl, verb, target, actor, eventName, ...)
                    end
                    local ok, err = pcall(function()
                        reselectTopic().onTrigger(player,
                            { getActorClassId = function() return bahamut.enpcClass.TATARU end })
                    end)
                    restoreClientMocks(saved)
                    assert(ok, err)
                    return rec, owners
                end

                it('offers the Trl0l3 topic only to a finisher outside the briefing copy', function()
                    loadDispatchQuest(row)
                    local topic = reselectTopic()
                    local function offered(opts, areaType)
                        local _rec, player = makeFixture(30, opts)
                        if areaType ~= nil then
                            player.getPrivateArea = function()
                                return { name = 'PrivateAreaMasterPast', type = areaType }
                            end
                        end

                        return topic.check(player, {})
                    end

                    assert(offered({ finisher = true }) == true,
                        'a finisher in the public Sands gets the reselect topic')
                    assert(offered({ holder = true }) == false,
                        'a holder still owns the register through the quest itself')
                    assert(offered({ finisher = true }, 12) == false,
                        'the pre-briefing level-12 copy shows no topic list')
                    assert(offered({ finisher = true }, 11) == true,
                        'the level-11 copy keeps the topic')
                end)

                it('reselects the companion through Trl0l3 and the Man200 static actor', function()
                    loadDispatchQuest(row)
                    local rec, owners = driveReselect(
                        {
                            finisher = true,
                            answers = { processSnpcReselect = { 1070013, 3 }, processSnpcReName = 'Codger' },
                        })
                    local expected =
                    {
                        'delegateEvent:processSnpcReselectEvent001',
                        'delegateEvent:processSnpcReselect',
                        'setSNpc:1070013',
                        'delegateEvent:processSnpcReName',
                        'setSNpcNickname:Codger',
                        'delegateEvent:processSnpcReselectEvent002',
                        'endEvent',
                    }
                    assert(table.concat(rec.calls, ',') == table.concat(expected, ','),
                        'the reselect runs in client order; calls: ' .. table.concat(rec.calls, ','))
                    assert(owners.processSnpcReselectEvent001 == 'Trl0l3'
                        and owners.processSnpcReName == 'Trl0l3'
                        and owners.processSnpcReselectEvent002 == 'Trl0l3',
                        'Tataru\'s lines play on the Trl0l3 static actor')
                    assert(owners.processSnpcReselect == 'Man200',
                        'the class ask plays on the Man200 static actor once the quest is done')
                    assert(rec.transition == nil and #rec.npcLinkshells == 0,
                        'a reselect moves no journal and grants no pearl')
                end)

                it('ends the reselect on a cancelled class ask and keeps the name on a cancelled rename', function()
                    loadDispatchQuest(row)
                    local rec = driveReselect(
                        {
                            finisher = true,
                            answers = { processSnpcReselect = { -1, -1 } },
                        })
                    assert(table.concat(rec.calls, ',') == table.concat(
                            {
                                'delegateEvent:processSnpcReselectEvent001',
                                'delegateEvent:processSnpcReselect',
                                'endEvent',
                            }, ','),
                        'a cancelled class ask writes nothing; calls: ' .. table.concat(rec.calls, ','))

                    rec = driveReselect(
                        {
                            finisher = true,
                            answers = { processSnpcReselect = { 1070005, 1 }, processSnpcReName = NO_ANSWER },
                        })
                    assert(callsContain(rec, 'setSNpc:1070005')
                        and not callsContain(rec, 'setSNpcNickname:nil')
                        and callsContain(rec, 'delegateEvent:processSnpcReselectEvent002'),
                        'a cancelled rename keeps the old name and still closes; calls: '
                        .. table.concat(rec.calls, ','))
                    for _, call in ipairs(rec.calls) do
                        assert(not call:match('^setSNpcNickname:'),
                            'a cancelled rename writes no nickname')
                    end
                end)

                it('lists a finisher\'s lone reselect topic before running it through dispatch', function()
                    loadDispatchQuest(row)
                    local rec, player = makeFixture(30,
                        {
                            finisher = true,
                            answers = { switchEvent = { 0, 1 }, processSnpcReselect = { -1, -1 } },
                        })
                    local saved = installClientMocks(rec)
                    local routed
                    local ok, err = pcall(function()
                        routed = bahamut.questDispatch.tryRouteEvent(player,
                            { getActorClassId = function() return bahamut.enpcClass.TATARU end },
                            'Merchward_Tataru')
                    end)
                    restoreClientMocks(saved)
                    assert(ok, err)
                    assert(routed == true, 'the lone topic answers the talk')
                    assert(rec.calls[1] == 'switchEvent',
                        'a lone topic still opens the list so it can be declined; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.calls[2] == 'delegateEvent:processSnpcReselectEvent001',
                        'row 1 opens Tataru\'s reselect lead-in; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('answers the ward menu only for an adventurer who has not taken the quest', function()
                    local quest = loadDispatchQuest(row)
                    assert(type(quest.onMerchantWardsEntry) == 'function',
                        'the ward menu calls this hook by name, the way the coach template does')

                    local rec, player = makeFixture(65535)
                    local saved = installClientMocks(rec)
                    local handled = quest.onMerchantWardsEntry(player)
                    restoreClientMocks(saved)

                    assert(handled == true,
                        'a fresh adventurer is handled by the quest, not by the template warp')
                    assert(rec.delegated[1] == 'pE00',
                        'the offer plays pE00 on the Man200 static actor, got '
                        .. tostring(rec.delegated[1]))
                    assert(rec.addedQuest == FADE_TO_WHITE,
                        'accepting grants the quest by its own id')
                    assert(rec.transition and rec.transition.milestone == 'quest:start',
                        'accepting seeds the start milestone')
                    assert(rec.zoneChange and rec.zoneChange.zoneId == MERCHANTS_WARD,
                        'accepting walks the adventurer into the Waking Sands')
                    assertLanding(rec.zoneChange, WARD_LANDING, 'the accept warp')

                    for _, standing in ipairs({ { holder = true }, { finisher = true } }) do
                        local heldRec, heldPlayer = makeFixture(0, standing)
                        local heldSaved = installClientMocks(heldRec)
                        local heldHandled = quest.onMerchantWardsEntry(heldPlayer)
                        restoreClientMocks(heldSaved)
                        assert(heldHandled ~= true,
                            'a holder or finisher falls through to the template\'s plain warp')
                        assert(heldRec.addedQuest == nil and #heldRec.delegated == 0,
                            'a holder or finisher gets no second accept scene')
                    end
                end)

                it('reports the naming flag, the home city and the companion name to the journal', function()
                    local quest = loadDispatchQuest(row)

                    local _rec, player, owned = makeFixture(27,
                        {
                            companion =
                            {
                                actorClassId = 1070003,
                                skin = 3,
                                personality = 3,
                                coordinate = 1,
                                nickname = '???',
                            },
                        })
                    local named, town, third, fourth, fifth, nickname =
                        quest.getJournalInformation(player, owned)
                    assert(named == 0,
                        'an unnamed companion reports 0 so the client keeps journal row 199')
                    assert(town == bahamut.initialTown.ULDAH,
                        'the second slot carries the home city the row 196 variant reads')
                    assert(third == 0 and fourth == 0 and fifth == 0,
                        'the middle slots are unused by this quest\'s journal macro')
                    assert(nickname == '???',
                        'the last slot carries the companion nickname the macro substitutes')

                    _rec, player, owned = makeFixture(27,
                        {
                            flags = { [quest.flags.CompanionNamed] = true },
                            companion =
                            {
                                actorClassId = 1070003,
                                skin = 3,
                                personality = 3,
                                coordinate = 1,
                                nickname = 'Codger',
                            },
                        })
                    local namedAfter, _town, _third, _fourth, _fifth, namedNickname =
                        quest.getJournalInformation(player, owned)
                    assert(namedAfter == 1,
                        'a named companion reports the integer 1, which flips the row to 200')
                    assert(namedNickname == 'Codger',
                        'the named journal row carries the chosen name')
                end)
            end)

            describe('The naming duty', function()
                local function namingRoute(quest)
                    local entry = bahamut.test.dispatch.npcRoute(
                        quest, MERCHANTS_WARD, 'Path_Companion')
                    assert(entry and type(entry.onTrigger) == 'function',
                        'the naming section routes the content actor by its bare spawn id')
                    return entry.onTrigger
                end

                it('hands the adventurer into the naming area on the Tataru ask', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onTalk', 27, bahamut.enpcClass.TATARU,
                        { answers = { contentsJoinAskInBasaClass = 1 } })

                    assert(rec.delegated[1] == 'contentsJoinAskInBasaClass',
                        'the naming leg asks before it plays anything')
                    assert(rec.delegated[2] == 'pE050',
                        'a Yes plays the pE050 hand-off, got ' .. tostring(rec.delegated[2]))
                    local sceneArgs = rec.delegateArgs['pE050']
                    assert(sceneArgs and sceneArgs[1] == rec.companion.nickname
                        and sceneArgs[2] == rec.companion.skin
                        and sceneArgs[3] == rec.companion.personality
                        and sceneArgs[4] == rec.companion.coordinate
                        and sceneArgs[5] == bahamut.initialTown.ULDAH,
                        'the hand-off carries the live companion tuple')

                    assert(#rec.areas == 1 and rec.areas[1].actor == 'Man20001'
                        and rec.areas[1].content == 'SimpleContent30080'
                        and rec.areas[1].zoneId == MERCHANTS_WARD,
                        'the naming duty is the ward\'s own simple content area')
                    assert(callsContain(rec, 'startDirector:false')
                        and callsContain(rec, 'addDirector')
                        and callsContain(rec, 'setLoginDirector'),
                        'the duty director is added, started and made the login director')
                    assert(#rec.kicks == 1 and rec.kicks[1].trigger == 'noticeEvent'
                        and rec.kicks[1].flag == true,
                        'the notice kick is the one event the duty kicks')

                    local endEventAt = callIndex(rec, 'endEvent')
                    local kickAt = callIndex(rec, 'kickEvent')
                    local warpAt = callIndex(rec, 'changeZoneContent')
                    assert(endEventAt and kickAt and warpAt
                        and endEventAt < kickAt and kickAt < warpAt,
                        'the kick rides the warp flush, after the event ends; calls: '
                        .. table.concat(rec.calls, ','))

                    local landing = rec.contentWarps[1]
                    assertLanding(landing, NAMING_LANDING, 'the naming duty entry')
                    assert(landing.spawnType == NAMING_LANDING.spawnType,
                        'the naming duty entry keeps the content spawn type')
                    -- The private area row carries the ward track, so the
                    -- script changes no music of its own.
                    for _, call in ipairs(rec.calls) do
                        assert(not call:find('changeMusic', 1, true),
                            'the naming duty must not set a track the area row already carries')
                    end

                    local declined = driveHook(quest, 'onTalk', 27, bahamut.enpcClass.TATARU,
                        { answers = { contentsJoinAskInBasaClass = 0 } })
                    assert(#declined.areas == 0 and callsContain(declined, 'endEvent'),
                        'a No leaves the adventurer in the Sands')
                end)

                it('names the companion, arms the flag and leaves the return to the director waiter', function()
                    local quest = loadDispatchQuest(row)
                    local onTrigger = namingRoute(quest)

                    local rec, _outcome = driveRoute(quest, onTrigger, 27,
                        {
                            privateArea = NAMING_AREA,
                            companion =
                            {
                                actorClassId = 1070005,
                                skin = 5,
                                personality = 4,
                                coordinate = 1,
                                nickname = '???',
                            },
                            answers = { pEN = 'Codger' },
                        })

                    assert(rec.delegated[1] == 'pEN',
                        'the naming talk opens the client\'s own naming widget')
                    assert(rec.delegateArgs['pEN'][1] == 4,
                        'the widget is opened on the companion\'s personality')
                    assert(rec.companion.nickname == 'Codger',
                        'a chosen name is the only companion field the naming talk writes')
                    assert(rec.companion.actorClassId == 1070005,
                        'the naming talk must not re-pick the companion preset')
                    assert(rec.delegated[2] == 'pE055',
                        'a chosen name plays the pE055 confirmation, got '
                        .. tostring(rec.delegated[2]))
                    assert(rec.delegateArgs['pE055'][1] == 'Codger',
                        'the confirmation carries the name the adventurer just gave')
                    assert(rec.flags[quest.flags.CompanionNamed] == true,
                        'a chosen name arms the naming flag')
                    assert(not callsContain(rec, 'contentFinished')
                        and not callsContain(rec, 'changeZone'),
                        'the naming talk leaves closing the area and the ride back to the director waiter')

                    local nameAt = callIndex(rec, 'setSNpcNickname:Codger')
                    local delegateAt = callIndex(rec, 'delegateEvent:pE055')
                    local flagAt = callIndex(rec, 'setQuestFlag:' .. tostring(quest.flags.CompanionNamed))
                    assert(nameAt and delegateAt and flagAt
                        and nameAt < delegateAt and delegateAt < flagAt,
                        'the name is stored, then confirmed, then the flag arms; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('leaves the adventurer in the area to try again on a cancelled widget', function()
                    local quest = loadDispatchQuest(row)
                    local onTrigger = namingRoute(quest)

                    -- The widget answers an empty string on cancel, not nil.
                    for _, answer in ipairs({ { pEN = '' }, { pEN = NO_ANSWER } }) do
                        local rec = driveRoute(quest, onTrigger, 27,
                            { privateArea = NAMING_AREA, answers = answer })
                        assert(rec.companion.nickname == '???',
                            'a cancelled widget stores no nickname')
                        assert(rec.flags[quest.flags.CompanionNamed] ~= true,
                            'a cancelled widget must not arm the naming flag')
                        assert(not callsContain(rec, 'contentFinished')
                            and not callsContain(rec, 'changeZone'),
                            'a cancelled widget leaves the adventurer in the naming area')
                        assert(callsContain(rec, 'endEvent'),
                            'a cancelled widget still closes the window')
                    end
                end)

                -- The director's kicked notice arms the client's loading veil.
                -- The delegate dismisses it, and the heartbeat-driven waiter
                -- owns the unbinding and the ride back once the name is armed.
                local function driveEventStartedNotice(quest, flagAtResume)
                    local rec, player, _owned = makeFixture(27,
                        { zoneId = MERCHANTS_WARD, privateArea = NAMING_AREA })
                    installDutyMocks(rec, player)
                    player.sendGameMessage = function(_self, _target, textId)
                        rec.calls[#rec.calls + 1] = 'sendGameMessage:' .. tostring(textId)
                    end

                    local saved = installClientMocks(rec)
                    local oldWaitForSignal = _G.waitForSignal
                    local oldWait = _G.wait
                    local oldKickEventContinue = _G.kickEventContinue
                    _G.waitForSignal = function(signal)
                        rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(signal)
                        return coroutine.yield('signal:' .. signal)
                    end
                    _G.wait = function(seconds)
                        rec.calls[#rec.calls + 1] = 'wait:' .. tostring(seconds)
                        return coroutine.yield('wait')
                    end
                    _G.kickEventContinue = function(_player, _actor, trigger)
                        rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                        return coroutine.yield('kick')
                    end

                    local ok, err = pcall(function()
                        local co = coroutine.create(function()
                            quest.onEventStarted(player, {}, 'noticeEvent')
                        end)
                        local resumeOk, resumeErr = coroutine.resume(co)
                        assert(resumeOk, resumeErr)

                        -- The heartbeat only ever reports the name once the
                        -- naming talk has armed the flag, so the signal
                        -- resumes with whichever state this case is proving.
                        rec.flags[quest.flags.CompanionNamed] = flagAtResume
                        while coroutine.status(co) ~= 'dead' do
                            resumeOk, resumeErr = coroutine.resume(co)
                            assert(resumeOk, resumeErr)
                        end
                    end)

                    _G.waitForSignal = oldWaitForSignal
                    _G.wait = oldWait
                    _G.kickEventContinue = oldKickEventContinue
                    restoreClientMocks(saved)
                    assert(ok, err)
                    return rec
                end

                local function assertCallOrder(rec, expected, label)
                    assert(#rec.calls == #expected,
                        label .. ' should record ' .. #expected .. ' calls, got '
                        .. #rec.calls .. ': ' .. table.concat(rec.calls, ','))
                    for index, call in ipairs(expected) do
                        assert(rec.calls[index] == call,
                            label .. ' call #' .. index .. ' should be ' .. call
                            .. ', got ' .. tostring(rec.calls[index]) .. '; calls: '
                            .. table.concat(rec.calls, ','))
                    end
                end

                it('answers the director notice and returns the named adventurer to the public Sands', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveEventStartedNotice(quest, true)

                    assertCallOrder(rec,
                        {
                            'delegateEvent:questBaseRewardSeting',
                            'endEvent',
                            'waitForSignal:companionNamed',
                            'wait:2',
                            'kickEventContinue:noticeEvent',
                            'updateENpcs',
                            'sendGameMessage:' .. tostring(bahamut.gameMessage.UNBOUND_FROM_DUTY),
                            'endEvent',
                            'contentFinished',
                            'changeZone',
                        },
                        'the notice waiter')

                    assert(rec.zoneChange and rec.zoneChange.zoneId == MERCHANTS_WARD
                        and rec.zoneChange.area == nil,
                        'the named waiter rides back to the public Sands')
                    assertLanding(rec.zoneChange, NAMING_EXIT_LANDING,
                        'the notice waiter\'s return warp')
                    assert(rec.transition == nil,
                        'the notice waiter unbinds through the director, not a journal transition')
                end)

                it('abandons the return when the naming flag is not armed at the signal\'s resume', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveEventStartedNotice(quest, false)

                    assertCallOrder(rec,
                        { 'delegateEvent:questBaseRewardSeting', 'endEvent', 'waitForSignal:companionNamed' },
                        'an unnamed resume')
                    assert(rec.zoneChange == nil and rec.transition == nil,
                        'an unnamed resume must not ride back or advance the journal')
                end)

                it('replays the hand-off line once the companion carries a name', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onTalk', 27, bahamut.enpcClass.TATARU,
                        {
                            flags = { [quest.flags.CompanionNamed] = true },
                            companion =
                            {
                                actorClassId = 1070005,
                                skin = 5,
                                personality = 4,
                                coordinate = 1,
                                nickname = 'Codger',
                            },
                        })

                    assert(rec.delegated[1] == 'pE050_2',
                        'a named companion turns the Tataru talk into her closing line, got '
                        .. tostring(rec.delegated[1]))
                    assert(#rec.areas == 0 and rec.transition == nil,
                        'the closing line opens no second duty and moves no journal')
                    assert(rec.delegateArgs['pE050_2'][1] == 'Codger',
                        'the closing line carries the companion name')
                end)
            end)

            describe('The Momodi turn-in', function()
                local function turnInSection(quest)
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        if zoneTable and zoneTable.onFinish and zoneTable.onFinish['pE060'] then
                            return section, zoneTable
                        end
                    end
                end

                it('plays the reward scene from the section that owns its completion', function()
                    local quest = loadDispatchQuest(row)
                    local section, zoneTable = turnInSection(quest)
                    assert(section and zoneTable, 'the reward section owns its pE060 completion')
                    -- The Quicksand Momodi bucket already carries other claims,
                    -- so the turn-in has to outrank them.
                    assert(section.priority == bahamut.questPriority.ACTIVE,
                        'the turn-in section declares the ACTIVE priority')
                    assert(type(zoneTable['Momodi']) == 'table'
                        and type(zoneTable['Momodi'].onTrigger) == 'function',
                        'the reward section routes the Momodi turn-in actor')

                    -- The route hands the dispatch an action; performing it is
                    -- what plays the scene and names the event onFinish routes.
                    local rec, outcome = driveRoute(quest,
                        function(player, npc, owned)
                            return zoneTable['Momodi'].onTrigger(player, npc, owned):perform(player)
                        end,
                        27,
                        {
                            zoneId = bahamut.zone.ULDAH,
                            flags = { [quest.flags.CompanionNamed] = true },
                            companion =
                            {
                                actorClassId = 1070005,
                                skin = 5,
                                personality = 4,
                                coordinate = 1,
                                nickname = 'Codger',
                            },
                        })
                    assert(type(outcome) == 'table' and outcome.eventStarted == true
                        and outcome.eventName == 'pE060',
                        'the performed turn-in outcome names pE060 so onFinish routes')
                    local sceneArgs = rec.delegateArgs['pE060']
                    assert(sceneArgs and sceneArgs[1] == 'Codger' and sceneArgs[2] == 5
                        and sceneArgs[3] == 4 and sceneArgs[4] == 1
                        and sceneArgs[5] == bahamut.initialTown.ULDAH,
                        'the reward scene carries the live companion tuple')
                end)

                it('pays the declared reward once and hands the story to the sequel', function()
                    local quest = loadDispatchQuest(row)
                    local _section, zoneTable = turnInSection(quest)
                    local completion = zoneTable.onFinish['pE060']

                    local rec, player, owned = makeFixture(27,
                        {
                            zoneId = bahamut.zone.ULDAH,
                            flags = { [quest.flags.CompanionNamed] = true },
                        })
                    local graphic
                    local npc = { setQuestGraphic = function(_self, _player, value) graphic = value end }
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local saved = installClientMocks(rec)
                    completion(player, npc, owned, 'pE060', 'eventFinish', nil)
                    restoreClientMocks(saved)

                    local sqrwaAt = callIndex(rec, 'delegateEvent:sqrwa')
                    local transitionAt = callIndex(rec, 'transition:completion:event')
                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.transition and rec.transition.prog.from == 27
                        and rec.transition.prog.to == 30
                        and rec.transition.journal.phase == 30
                        and rec.transition.cause == 'eventFinish',
                        'the turn-in advances Prog 27 -> 30 at its recorded provenance')
                    assert(rec.completed == FADE_TO_WHITE,
                        'the turn-in completes the quest by its id')
                    assert(#paid == 1 and paid[1].exp == 6500 and paid[1].gil == 45000,
                        'the turn-in pays the declared reward once')
                    -- Parley is granted by the three fourth-leg quests, not by
                    -- this one (client quest_new_reward.csv row 110013).
                    assert(paid[1].commands == nil,
                        'the Fade to White reward declares no command grant')
                    assert(rec.addedQuest == TOGETHER_WE_STAND,
                        'the turn-in hands the story to the sequel quest')

                    paid = {}
                    graphic = nil
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    saved = installClientMocks(rec)
                    completion(player, npc, owned, 'pE060', 'eventFinish', nil)
                    restoreClientMocks(saved)
                    bahamut.questReward = savedQuestReward

                    assert(#paid == 0, 'a repeat turn-in must not pay the reward again')
                    assert(graphic == nil, 'a repeat turn-in makes no quest graphic write')
                end)

                it('replays the guide menu only while the hook owns the Momodi talk', function()
                    local quest = loadDispatchQuest(row)
                    local _section, zoneTable = turnInSection(quest)

                    -- The guide menu is a global module, so the case records
                    -- the name the quest hands it and puts the real one back.
                    local guildTalks = {}
                    local savedCityGuides = bahamut.cityGuides
                    bahamut.cityGuides =
                    {
                        talk = function(_player, npcName)
                            guildTalks[#guildTalks + 1] = npcName
                            return true
                        end,
                    }

                    -- Prog 27 arms her row before the naming, so her talk
                    -- reaches the hook and the guide menu has to be replayed.
                    local unnamed = driveHook(quest, 'onTalk', 27, bahamut.enpcClass.MOMODI,
                        { zoneId = bahamut.zone.ULDAH })
                    local unnamedTalks = guildTalks

                    -- Once the companion is named the ACTIVE turn-in section
                    -- takes the talk, so the hook is no longer the route.
                    guildTalks = {}
                    local named = driveRoute(quest,
                        function(player, npc, owned)
                            return zoneTable['Momodi'].onTrigger(player, npc, owned):perform(player)
                        end,
                        27,
                        {
                            zoneId = bahamut.zone.ULDAH,
                            flags = { [quest.flags.CompanionNamed] = true },
                            companion =
                            {
                                actorClassId = 1070005,
                                skin = 5,
                                personality = 4,
                                coordinate = 1,
                                nickname = 'Codger',
                            },
                        })
                    local namedTalks = guildTalks
                    bahamut.cityGuides = savedCityGuides

                    assert(#unnamedTalks == 1 and unnamedTalks[1] == 'Momodi',
                        'the unnamed prog 27 Momodi talk replays her guide menu, got '
                        .. table.concat(unnamedTalks, ','))
                    assert(#unnamed.delegated == 0 and unnamed.transition == nil,
                        'the replayed menu plays no quest scene and moves no journal, got '
                        .. table.concat(unnamed.delegated, ','))
                    assert(#namedTalks == 0,
                        'a named companion sends the Momodi talk to the turn-in, got '
                        .. table.concat(namedTalks, ','))
                    assert(named.delegated[1] == 'pE060',
                        'the turn-in route plays the reward scene instead, got '
                        .. tostring(named.delegated[1]))
                end)
            end)
        end,
    },
    {
        name = 'Together We Stand',
        questPath = 'scripts/quests/main_scenario/06_Together_We_Stand.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Together We Stand
            -----------------------------------

            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/enum/inv_error.lua')
            dofile('scripts/enum/item.lua')
            dofile('scripts/enum/inventory_location.lua')
            dofile('scripts/enum/status_effect.lua')
            dofile('scripts/globals/interaction/quest_items.lua')
            dofile('scripts/data/instance_routes.lua')

            local TOGETHER_WE_STAND = bahamut.quest.mainScenario.TOGETHER_WE_STAND
            local TOLL_OF_THE_WARDEN = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local EAST_SHROUD = bahamut.zone.EAST_SHROUD
            local PATH_OF_THE_TWELVE = bahamut.npcLinkshell.PATH_OF_THE_TWELVE
            local PODLING = bahamut.item.PODLING
            local PODLING_STATUS = bahamut.statusEffect.INTACT_PODLING_TOTING

            -- The payout runs the sequel's onStart whenever the sequel is
            -- registered, and dispatch reset keeps the registry, so the row
            -- holds Toll of the Warden out of it while these cases run.
            local registeredSequel
            setup(function()
                registeredSequel = bahamut.quest._byQuestId[TOLL_OF_THE_WARDEN]
                bahamut.quest._byQuestId[TOLL_OF_THE_WARDEN] = nil
            end)
            teardown(function()
                bahamut.quest._byQuestId[TOLL_OF_THE_WARDEN] = registeredSequel
            end)

            -- data/quests.yaml row 110014: the quest gates on class level 22.
            local QUEST_LEVEL = 22

            -- One of the shipped companion presets, with actor_class_graphic.base
            -- 4: the personality that indexes the pearl pack these cases read.
            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4

            -- The zone 181 level-11 copy that holds the Man206 roster,
            -- sql/actor_spawn_locations.sql rows 1441-1459.
            local SANDS_AREA = 'PrivateAreaMasterPast'
            local SANDS_AREA_TYPE = 11

            local WARD_LANDING = { x = -205.250, y = 0.000, z = -160.000, rot = 1.550 }
            local WEST_OFFICE_LANDING = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
            local EAST_OFFICE_LANDING = { x = -142.750, y = 1.000, z = -160.000, rot = -1.600 }
            local ULDAH_LANDING = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }
            local DUTY_LANDING = { x = 1882.422, y = 34.153, z = -1018.115, rot = 1.392 }
            local GROVE_EXIT_LANDING = { x = 1700.337, y = 20.022, z = -866.217, rot = 1.483 }

            local PHASES = { 0, 5, 10, 15, 20, 25, 30 }
            -- The archway trades the ward menu for the level-11 copy on the
            -- four phases whose roster lives there.
            local SANDS_PHASES = { 0, 5, 10, 30 }
            local AWAY_PHASES = { 15, 20, 25 }

            -- The journal and the Prog part company inside the duty (journal 25
            -- while the Prog holds at 20), so the fixture answers them apart.
            local function makeFixture(phase, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    phase = phase,
                    prog = opts.prog or phase,
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = opts.flags or {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    npcLinkshells = {},
                    warps = {},
                    contentWarps = {},
                    applied = opts.applied or {},
                    messages = {},
                    statuses = {},
                    parks = {},
                    sent = {},
                    signals = opts.signals or {},
                    -- CharVars other than the Prog, keyed by their full name.
                    vars = opts.vars or {},
                    keyItems = opts.keyItems or {},
                    level = opts.level or QUEST_LEVEL,
                    zoneId = opts.zoneId or MERCHANTS_WARD,
                    privateArea = opts.privateArea,
                    -- A holder of this quest always carries a named companion:
                    -- Fade to White's naming duty is its prerequisite.
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_ID,
                            skin = 5,
                            personality = COMPANION_PERSONALITY,
                            coordinate = 1,
                            nickname = 'Corwin',
                        },
                }
                local owned
                owned =
                {
                    questId = TOGETHER_WE_STAND,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setQuestFlag:' .. tostring(bit)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    -- The journal-only write, apart from the milestone the
                    -- transition spends.
                    nextPhase = function(_self, value)
                        rec.phase = value
                        rec.calls[#rec.calls + 1] = 'nextPhase:' .. tostring(value)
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
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name)
                    end,
                    -- The level gate reads the active class level, so the whole
                    -- Prog 0 declaration turns on this one getter.
                    getClassLevel = function() return rec.level end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil, never
                    -- the bare area name.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = SANDS_AREA_TYPE }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    hasQuest = function(_self, id) return id == TOGETHER_WE_STAND end,
                    hasCompletedQuest = function() return false end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    -- The reward panel is a parked call on the player rather
                    -- than the global delegate, recorded the same way so one
                    -- ordered list answers both.
                    runEventFunction = function(_self, verb, _owner, _actor, eventName, ...)
                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.delegateArgs[eventName] = { ... }
                        rec.calls[#rec.calls + 1] =
                            tostring(verb) .. ':' .. tostring(eventName)
                    end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessageLocalizedDisplayName = function(_self, _owner, textId, channel, displayId)
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                        rec.channel = channel
                        rec.displayId = displayId
                    end,
                    sendGameMessageCustomSender = function(_self, _owner, textId, channel, sender)
                        rec.calls[#rec.calls + 1] = 'npcLsCustom:' .. tostring(textId)
                        rec.channel = channel
                        rec.sender = sender
                    end,
                    sendGameMessage = function(_self, _owner, textId, channel, param)
                        rec.messages[#rec.messages + 1] =
                        { id = textId, channel = channel, param = param }
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(textId)
                    end,
                    -- The podling is a key item, so the waiter reaches it
                    -- through the key-item package rather than the inventory.
                    getItemPackage = function(_self, location)
                        rec.itemLocation = location
                        return
                        {
                            capacity = opts.keyCapacity or 100,
                            getItemAtSlot = function(_pkg, slot)
                                local itemIds = {}
                                for itemId in pairs(rec.keyItems) do
                                    itemIds[#itemIds + 1] = itemId
                                end

                                table.sort(itemIds)
                                local itemId = itemIds[slot + 1]
                                return itemId and { itemId = itemId, quantity = 1, quality = 1 } or nil
                            end,
                            hasItem = function(_pkg, itemId)
                                return rec.keyItems[itemId] ~= nil
                            end,
                            addItem = function(_pkg, itemId, count, quality)
                                rec.keyItems[itemId] = { count = count, quality = quality }
                                rec.calls[#rec.calls + 1] = 'addItem:' .. tostring(itemId)
                                return bahamut.invError.SUCCESS
                            end,
                            removeItem = function(_pkg, itemId, count)
                                rec.keyItems[itemId] = nil
                                rec.calls[#rec.calls + 1] =
                                    'removeItem:' .. tostring(itemId) .. ':' .. tostring(count)
                            end,
                        }
                    end,
                    addStatusEffect = function(_self, id, tier, _magnitude, duration, _tick)
                        rec.statuses[#rec.statuses + 1] =
                        { id = id, tier = tier, duration = duration }
                        rec.calls[#rec.calls + 1] = 'addStatusEffect:' .. tostring(id)
                    end,
                    removeStatusEffect = function(_self, id)
                        rec.calls[#rec.calls + 1] = 'removeStatusEffect:' .. tostring(id)
                    end,
                }
                return rec, player, owned
            end

            -- kickNoticeDirector mints its after-warp director in the zone it
            -- names, and in the player's own zone when it names none. Both
            -- routes land here so a case reads one record either way.
            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the content-area factory, the director the area
            -- hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                -- The notice director is its own object, so the duty's own
                -- add, start and kick records stay apart from it.
                player.getZone = function()
                    return
                    {
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] =
                    { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(phase, opts)
                local rec, player, owned = makeFixture(phase, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing,
            -- which an absent key cannot express: absent means "not asked here".
            local NO_ANSWER = {}

            -- Scripted client answers, keyed by the event that asks: a list
            -- stands for a multi-value return, anything else for a single one.
            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getStaticActor = _G.getStaticActor,
                    getWorldMaster = _G.getWorldMaster,
                    sendSignal = _G.sendSignal,
                }
                _G.sendSignal = function(signal)
                    rec.sent[#rec.sent + 1] = signal
                    rec.calls[#rec.calls + 1] = 'sendSignal:' .. tostring(signal)
                end
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getStaticActor = function(name) return { actorName = name } end
                _G.getWorldMaster = function() return {} end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getStaticActor = saved.getStaticActor
                _G.getWorldMaster = saved.getWorldMaster
                _G.sendSignal = saved.sendSignal
            end

            -- The waiter parks on a pair of signals. The queue answers each park
            -- in order, and an exhausted queue moves the Prog off 20 so the
            -- re-derived handle ends the loop the way a fail or an advance does.
            local function installSignalMocks(rec)
                local saved =
                {
                    waitForSignalOr = _G.waitForSignalOr,
                    kickEventContinue = _G.kickEventContinue,
                }
                _G.waitForSignalOr = function(first, second)
                    rec.parks[#rec.parks + 1] = { first, second, prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignalOr:' .. tostring(first)
                    local fired = table.remove(rec.signals, 1)
                    if fired == nil then
                        rec.prog = 0
                        return first
                    end

                    return fired
                end
                _G.kickEventContinue = function(_player, _actor, trigger)
                    rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                end
                return saved
            end

            local function restoreSignalMocks(saved)
                _G.waitForSignalOr = saved.waitForSignalOr
                _G.kickEventContinue = saved.kickEventContinue
            end

            -- One driver for every engine hook. The pcall is what keeps a
            -- failure inside a hook from leaking the swapped globals into the
            -- specs that run after this one.
            local function driveHookOn(rec, player, owned, quest, hook, classId)
                local saved = installClientMocks(rec)
                local ok, err = pcall(function()
                    quest[hook](player, owned, { getActorClassId = function() return classId end })
                end)
                restoreClientMocks(saved)
                assert(ok, err)
                return rec
            end

            local function driveHook(quest, hook, phase, classId, opts)
                local rec, player, owned = makeDutyFixture(phase, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            -- The director waiter is a coroutine in production; here the park
            -- mock answers it straight through, so the branch bodies are what
            -- the case reads.
            local function driveWaiter(quest, opts)
                local rec, player, owned = makeDutyFixture(20, opts)
                local savedClient = installClientMocks(rec)
                local savedSignals = installSignalMocks(rec)
                local ok, err = pcall(function()
                    quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent')
                end)
                restoreSignalMocks(savedSignals)
                restoreClientMocks(savedClient)
                assert(ok, err)
                return rec
            end

            -- The waiter and the launch both record endEvent more than once, so
            -- an ordered walk has to look past the index it already consumed.
            local function assertCallOrder(rec, order, label)
                local previous = 0
                for _, needle in ipairs(order) do
                    local at
                    for index = previous + 1, #rec.calls do
                        if rec.calls[index] == needle then
                            at = index
                            break
                        end
                    end

                    assert(at ~= nil,
                        label .. ' must record ' .. needle .. ' in order; calls: '
                        .. table.concat(rec.calls, ','))
                    previous = at
                end
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local storyBeats =
            {
                {
                    label = 'the Minfilia accept talk',
                    hook = 'onTalk',
                    phase = 0,
                    enpc = bahamut.enpcClass.MINFILIA,
                    event = 'processEvent001',
                    answers = { processEvent001 = 1 },
                    milestone = 'solar:accept',
                    to = 5,
                    exit = 'warpToPosition',
                    landing = EAST_OFFICE_LANDING,
                },
                {
                    label = 'the Gridania rendezvous push',
                    hook = 'onPush',
                    phase = 10,
                    enpc = bahamut.enpcClass.SNPC_RENDEZVOUS_TRIGGER,
                    event = 'pE12',
                    milestone = 'gridania:rendezvous',
                    to = 15,
                },
                {
                    label = 'the Camp Nine Ivies ask',
                    hook = 'onPush',
                    phase = 15,
                    enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                    zoneId = EAST_SHROUD,
                    event = 'contentsJoinAskInBasaClass',
                    answers = { contentsJoinAskInBasaClass = 1, pE13 = 1 },
                    milestone = 'nineivies:duty',
                    to = 20,
                    exit = 'changeZoneContent',
                },
            }

            local exitCalls =
            {
                'changeZone',
                'changeZoneContent',
                'warpToPosition',
                'warpToPrivateArea',
                'warpToPublicArea',
            }
            describe('Phases and engine beats', function()
                -- Guards the level gate: a below-22 holder who still gets the
                -- crowd's quest lines or the archway push has lost the Sands
                -- and the ward menu at once.
                it('leaves the ward and the Sands alone below the level gate', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local function drive(level, flags)
                        local rec, player, owned =
                            makeFixture(0, { level = level, flags = flags })
                        quest.onStateChange(player, owned)
                        return rec
                    end

                    -- A false when only forces the icon to NONE, so the gate
                    -- has to be read off the interaction fields as well.
                    local below = drive(QUEST_LEVEL - 1)
                    assert(below.icons[enpc.MARKET_ENTRANCE] == icon.NONE
                        and below.pushed[enpc.MARKET_ENTRANCE] == false,
                        'below the gate the archway keeps its ward menu')
                    assert(below.icons[enpc.TATARU] == icon.NONE
                        and below.talked[enpc.TATARU] == true,
                        'below the gate Tataru still answers a talk, so the topic reselect stays reachable')
                    for _, classId in ipairs(
                        { enpc.SERANELIEN, enpc.SAHJA_ZHWAN, enpc.NENEKANI,
                            enpc.GODFREY, enpc.FENANA, enpc.NONORU, enpc.ALMXIO, enpc.ZOXIO,
                            enpc.DILUXIO,
                        }) do
                        assert(below.talked[classId] == false,
                            'below the gate ENpc ' .. classId .. ' answers its own template')
                    end

                    for _, classId in ipairs(
                        { enpc.OFFICE_WEST_DOOR, enpc.OFFICE_EAST_DOOR,
                            enpc.SANDS_EXIT_DOOR,
                        }) do
                        assert(below.icons[classId] == icon.NONE and below.pushed[classId] == true,
                            'the three doors stay armed as move-only rows below the gate')
                    end

                    local met = drive(QUEST_LEVEL)
                    assert(met.icons[enpc.MARKET_ENTRANCE] == icon.HIDE
                        and met.pushed[enpc.MARKET_ENTRANCE] == true,
                        'at the gate the archway takes the holder into the level-11 copy')
                    assert(met.talked[enpc.TATARU] == true,
                        'at the gate Tataru carries her alarm')
                    assert(met.icons[enpc.OFFICE_WEST_DOOR] == icon.HIDE,
                        'at the gate the Solar door carries the cue')

                    -- Minfilia needs the level and the office scene, and one row
                    -- carries one when, so the scene predicate tests both.
                    assert(met.icons[enpc.MINFILIA] == icon.NONE
                        and met.talked[enpc.MINFILIA] == false,
                        'Minfilia stays unarmed until the office scene has played')
                    local seen = drive(QUEST_LEVEL, { [quest.flags.OfficeSceneSeen] = true })
                    assert(seen.icons[enpc.MINFILIA] == icon.MAP
                        and seen.talked[enpc.MINFILIA] == true,
                        'the office scene arms Minfilia for the accept')
                    local seenBelow =
                        drive(QUEST_LEVEL - 1, { [quest.flags.OfficeSceneSeen] = true })
                    assert(seenBelow.icons[enpc.MINFILIA] == icon.NONE,
                        'the office scene alone does not arm Minfilia below the gate')
                end)

                -- Guards the dispatcher push gate: below the gate the archway
                -- push must fall through to the ward menu template.
                it('hands a below-level archway push to the ward menu, not the quest', function()
                    local quest = loadDispatchQuest(row)
                    local pushes = {}
                    local original = rawget(quest, 'onPush')
                    rawset(quest, 'onPush', function(_player, _owned, npc)
                        pushes[#pushes + 1] = npc:getActorClassId()
                    end)
                    local archway = { getActorClassId = function() return bahamut.enpcClass.MARKET_ENTRANCE end }
                    local function push(level)
                        local _rec, player = makeFixture(0, { level = level, zoneId = bahamut.zone.ULDAH })
                        player.getEventType = function() return 2 end
                        return bahamut.questDispatch.tryRouteEvent(player, archway, 'Market_Entrance_Uldah')
                    end

                    local ok, err = pcall(function()
                        assert(push(QUEST_LEVEL - 1) == false and #pushes == 0,
                            'below level 22 the archway push reaches no quest route')
                        assert(push(QUEST_LEVEL) == true and #pushes == 1
                            and pushes[1] == bahamut.enpcClass.MARKET_ENTRANCE,
                            'at level 22 the archway push routes to the quest')
                    end)
                    rawset(quest, 'onPush', original)
                    assert(ok, err)
                end)

                -- Guards the archway split: arming it on an away phase would
                -- take the ward menu from a holder who needs it to reach the
                -- rest of the ward.
                it('arms the archway only on the phases whose roster is in the level-11 copy', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local function drive(phase)
                        local rec, player, owned = makeFixture(phase)
                        quest.onStateChange(player, owned)
                        return rec
                    end

                    for _, phase in ipairs(SANDS_PHASES) do
                        local rec = drive(phase)
                        assert(rec.icons[enpc.MARKET_ENTRANCE] == icon.HIDE
                            and rec.pushed[enpc.MARKET_ENTRANCE] == true,
                            'journal ' .. phase .. ' arms the archway as a silent push row')
                    end

                    for _, phase in ipairs(AWAY_PHASES) do
                        local rec = drive(phase)
                        assert(rec.icons[enpc.MARKET_ENTRANCE] == nil,
                            'journal ' .. phase .. ' declares no archway row, so the ward menu answers')
                    end
                end)

                -- Guards the push destination: a bare public warp would drop the
                -- holder into a Sands that carries none of this quest's roster.
                it('pushes the archway into the level-11 Waking Sands at every Sands phase', function()
                    local quest = loadDispatchQuest(row)

                    for _, phase in ipairs(SANDS_PHASES) do
                        local rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.MARKET_ENTRANCE)
                        local warp = rec.zoneChange
                        assert(warp ~= nil and warp.zoneId == MERCHANTS_WARD
                            and warp.area == SANDS_AREA and warp.level == SANDS_AREA_TYPE
                            and warp.spawnType == 15,
                            'journal ' .. phase .. ' pushes the archway into the level-11 copy')
                        assertLanding(warp, WARD_LANDING, 'the archway push at journal ' .. phase)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local warpAt = callIndex(rec, 'changeZone')
                        assert(endEventAt and warpAt and endEventAt < warpAt,
                            'the archway push closes its event before it warps')
                        assert(rec.transition == nil,
                            'the archway push never moves the journal')
                    end
                end)

                -- Guards the once-only office scene: replaying it on every push
                -- would trap a holder walking in and out of the Solar.
                it('plays the Solar audience on the first office push and walks the rest', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeDutyFixture(0, { answers = { eventDoorMoveAsk = 1 } })

                    driveHookOn(rec, player, owned, quest, 'onPush',
                        bahamut.enpcClass.OFFICE_WEST_DOOR)
                    assert(rec.calls[1] == 'eventDoorMoveAsk',
                        'the door asks the move question before the scene, got ' .. tostring(rec.calls[1]))
                    assert(rec.delegated[1] == 'processEventUdowntownrectStart',
                        'the first office push plays the audience scene, got '
                        .. tostring(rec.delegated[1]))
                    assert(rec.flags[quest.flags.OfficeSceneSeen] == true,
                        'the first office push records that the scene has played')
                    assertLanding(rec.warps[1], WEST_OFFICE_LANDING, 'the first office push')
                    -- The warp stays inside zone 181, so nothing else refreshes
                    -- Minfilia's freshly gated row.
                    assert(callsContain(rec, 'updateENpcs'),
                        'the first office push refreshes the ENpcs the scene arms')

                    local played = #rec.delegated
                    driveHookOn(rec, player, owned, quest, 'onPush',
                        bahamut.enpcClass.OFFICE_WEST_DOOR)
                    assert(#rec.delegated == played,
                        'a later office push delegates nothing')
                    assertLanding(rec.warps[2], WEST_OFFICE_LANDING, 'the second office push')
                end)

                -- A declined ask leaves the player where they stood: no scene,
                -- no flag, no warp.
                it('leaves the office door alone on a declined move ask', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 0, bahamut.enpcClass.OFFICE_WEST_DOOR,
                        { answers = { eventDoorMoveAsk = 0 } })
                    assert(rec.calls[1] == 'eventDoorMoveAsk' and rec.calls[2] == 'endEvent'
                        and #rec.calls == 2,
                        'a declined ask only asks and ends the event, got '
                        .. table.concat(rec.calls, ', '))
                    assert(#rec.delegated == 0, 'a declined ask never plays the audience scene')
                    assert(rec.flags[quest.flags.OfficeSceneSeen] == nil,
                        'a declined ask never records the scene as seen')
                    assert(#rec.warps == 0, 'a declined ask never moves the player')
                end)

                -- Guards the two warp-only doors, which carry no scene at all.
                it('walks the east office door and the Sands exit without a scene', function()
                    local quest = loadDispatchQuest(row)
                    local askAnswers = { answers = { eventDoorMoveAsk = 1 } }

                    local east = driveHook(quest, 'onPush', 5, bahamut.enpcClass.OFFICE_EAST_DOOR, askAnswers)
                    assert(#east.delegated == 0, 'the east office door plays no scene')
                    assertLanding(east.warps[1], EAST_OFFICE_LANDING, 'the east office door')

                    local exit = driveHook(quest, 'onPush', 5, bahamut.enpcClass.SANDS_EXIT_DOOR, askAnswers)
                    assert(#exit.delegated == 0, 'the Sands exit plays no scene')
                    local warp = exit.zoneChange
                    assert(warp ~= nil and warp.zoneId == bahamut.zone.ULDAH and warp.area == nil,
                        'the Sands exit puts the holder back on the public Ul\'dah street')
                    assertLanding(warp, ULDAH_LANDING, 'the Sands exit')
                end)

                it('walks every advancing step to its own scene, milestone and destination', function()
                    local quest = loadDispatchQuest(row)
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            { answers = step.answers, zoneId = step.zoneId })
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
                        for _, exit in ipairs(exitCalls) do
                            assert(callsContain(rec, exit) == (step.exit == exit),
                                step.label .. ' must leave the adventurer through '
                                .. tostring(step.exit) .. ', not ' .. exit)
                        end

                        if step.landing ~= nil then
                            assertLanding(rec.warps[1], step.landing, step.label)
                        end
                    end
                end)

                it('ends the routed event before it transitions and warps last', function()
                    local quest = loadDispatchQuest(row)

                    -- The refresh the transition queues has to land while the
                    -- client still holds the pre-warp cast, so the warp is the
                    -- last thing a warping hook does.
                    for _, step in ipairs(storyBeats) do
                        local rec = driveHook(quest, step.hook, step.phase, step.enpc,
                            { answers = step.answers, zoneId = step.zoneId })
                        local order = table.concat(rec.calls, ',')
                        local delegateAt = callIndex(rec, 'delegateEvent:' .. step.event)
                        local endEventAt = callIndex(rec, 'endEvent')
                        local transitionAt = callIndex(rec, 'transition:' .. step.milestone)
                        local refreshAt = callIndex(rec, 'updateENpcs')
                        assert(delegateAt and endEventAt and transitionAt and refreshAt,
                            step.label .. ' must delegate, end its event, transition and '
                            .. 'refresh; calls: ' .. order)
                        assert(delegateAt < endEventAt and endEventAt < transitionAt
                            and transitionAt < refreshAt,
                            step.label .. ' must delegate, close its window, record and '
                            .. 'refresh in that order; calls: ' .. order)
                        if step.exit ~= nil then
                            local exitAt = callIndex(rec, step.exit)
                            assert(exitAt and refreshAt < exitAt,
                                step.label .. ' must warp after the refresh; calls: ' .. order)
                        end
                    end
                end)

                it('seeds the start milestone on the resumed turn-in that grants it', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(65535)

                    quest.onStart(player, owned)

                    assert(rec.transition and rec.transition.milestone == 'quest:start'
                        and rec.transition.prog.to == 0
                        and rec.transition.journal.phase == 0
                        and rec.transition.cause == 'coroutineComplete',
                        'onStart seeds the start milestone at Prog 0 on the resumed coroutine')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local transitionAt = callIndex(rec, 'transition:quest:start')
                    local pearlAt = callIndex(rec, 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE)
                    assert(endEventAt and transitionAt and endEventAt < transitionAt,
                        'onStart ends the turn-in scene before it records; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(pearlAt ~= nil and transitionAt < pearlAt,
                        'the grant arms the Path pearl once the holder state exists; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                -- Guards the accept branch: a decline that advanced anyway would
                -- strand the holder at Prog 5 with no scene behind it.
                it('takes the Solar accept and holds where the client declines', function()
                    local quest = loadDispatchQuest(row)

                    local accepted = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.MINFILIA,
                        { answers = { processEvent001 = 1 } })
                    assert(callsContain(accepted, 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE),
                        'the accept arms the farewell pearl')
                    assertLanding(accepted.warps[1], EAST_OFFICE_LANDING, 'the Solar accept')

                    local declined = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.MINFILIA,
                        { answers = { processEvent001 = 2 } })
                    assert(declined.delegated[1] == 'processEvent001',
                        'the decline text plays inside the same scene')
                    assert(declined.transition == nil,
                        'a declined plea leaves the holder at Prog 0')
                    assert(callsContain(declined, 'endEvent'),
                        'a declined plea still closes the window')
                    for _, exit in ipairs(exitCalls) do
                        assert(not callsContain(declined, exit),
                            'a declined plea must not move the adventurer')
                    end
                end)

                -- Guards the pearl owner: the nag is Tataru's, not Minfilia's.
                it('rings Tataru\'s nag on the pearl before the Solar accept', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(0)

                    quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, 1)

                    assert(callsContain(rec, 'npcLs:'
                            .. bahamut.questText.togetherWeStand.GREETINGS_WALKER_WORD_HAS_HAVE),
                        'the Prog 0 read is the call-in nag')
                    assert(rec.displayId == bahamut.displayName.TATARU,
                        'the nag is tagged Tataru, not Minfilia')
                    assert(callsContain(rec, 'endOfNpcLsMsgs') and not callsContain(rec, 'readNpcLsMsg'),
                        'the nag is one message with nothing queued behind it')
                    assert(rec.transition == nil, 'the nag never advances the journal')
                end)

                -- Guards the pack walk: ending the pack early, or advancing on
                -- any line but the last, loses the companion's farewell.
                it('reads the personality pack under the companion\'s name and advances on its last line', function()
                    local quest = loadDispatchQuest(row)
                    local expected = { 333, 342, 351, 360 }

                    for step = 1, #expected do
                        local rec, player, owned = makeFixture(5)
                        quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, step)
                        assert(callsContain(rec, 'npcLsCustom:' .. expected[step]),
                            'personality ' .. COMPANION_PERSONALITY .. ' line ' .. step
                            .. ' reads ' .. expected[step] .. ', calls: '
                            .. table.concat(rec.calls, ','))
                        assert(rec.sender == 'Corwin',
                            'the pearl lines are sent under the companion\'s nickname')
                        if step < #expected then
                            assert(callsContain(rec, 'readNpcLsMsg')
                                and not callsContain(rec, 'endOfNpcLsMsgs'),
                                'line ' .. step .. ' keeps the pack open')
                            assert(rec.transition == nil, 'line ' .. step .. ' does not advance')
                        else
                            assert(callsContain(rec, 'endOfNpcLsMsgs'),
                                'the last line closes the pack')
                            assert(rec.transition and rec.transition.prog.to == 10
                                and rec.transition.milestone == 'linkshell:010',
                                'the last line advances Prog 5 -> 10')
                        end
                    end
                end)

                -- Guards the say parameters: the companion topic is the only
                -- place the nickname and the personality ride a talk together.
                it('answers the companion topic at Tataru and Minfilia while the pearl waits', function()
                    local quest = loadDispatchQuest(row)

                    local topics =
                    {
                        { phase = 5,  enpc = bahamut.enpcClass.TATARU,   event = 'processEvent001_2' },
                        { phase = 10, enpc = bahamut.enpcClass.TATARU,   event = 'processEvent010_2' },
                        { phase = 5,  enpc = bahamut.enpcClass.MINFILIA, event = 'processEvent001_2' },
                        { phase = 10, enpc = bahamut.enpcClass.MINFILIA, event = 'processEvent001_2' },
                    }
                    for _, topic in ipairs(topics) do
                        local rec = driveHook(quest, 'onTalk', topic.phase, topic.enpc)
                        assert(rec.delegated[1] == topic.event,
                            'journal ' .. topic.phase .. ' ENpc ' .. topic.enpc
                            .. ' must play ' .. topic.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        local args = rec.delegateArgs[topic.event]
                        assert(args and args[1] == 'Corwin' and args[2] == COMPANION_PERSONALITY,
                            topic.event .. ' carries the nickname then the personality')
                        assert(rec.transition == nil, 'a topic talk never moves the journal')
                    end
                end)

                -- Guards the rendezvous: it plays in place, with no warp to Ul'dah.
                it('plays the Gridania rendezvous in place, forwarding the five companion slots', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 10,
                        bahamut.enpcClass.SNPC_RENDEZVOUS_TRIGGER)

                    local args = rec.delegateArgs['pE12']
                    assert(args and args[1] == 'Corwin' and args[2] == 5
                        and args[3] == COMPANION_PERSONALITY and args[4] == 1
                        and args[5] == bahamut.initialTown.ULDAH,
                        'pE12 forwards nickname, skin, personality, coordinate and initial town in order')
                    assert(rec.transition and rec.transition.prog.from == 10
                        and rec.transition.prog.to == 15,
                        'the rendezvous advances Prog 10 -> 15')
                    assert(rec.zoneChange == nil and #rec.warps == 0,
                        'pE12 arms the client\'s own fade, so the rendezvous takes no warp')
                end)

                -- Guards the two declines on the camp trigger: either one that
                -- launched anyway would drop the holder into the grove unasked.
                it('leaves the holder at the camp on either declined ask', function()
                    local quest = loadDispatchQuest(row)

                    local askDeclined = driveHook(quest, 'onPush', 15,
                        bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            zoneId = EAST_SHROUD,
                            answers = { contentsJoinAskInBasaClass = 2 },
                        })
                    assert(#askDeclined.delegated == 1
                        and askDeclined.delegated[1] == 'contentsJoinAskInBasaClass',
                        'a declined duty ask plays nothing else')
                    assert(askDeclined.transition == nil and #askDeclined.areas == 0,
                        'a declined duty ask creates no content area')

                    local sceneDeclined = driveHook(quest, 'onPush', 15,
                        bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            zoneId = EAST_SHROUD,
                            answers = { contentsJoinAskInBasaClass = 1, pE13 = 2 },
                        })
                    assert(sceneDeclined.delegated[2] == 'pE13',
                        'the sylphs\' plea opens once the duty ask is taken')
                    assert(sceneDeclined.transition == nil and #sceneDeclined.areas == 0,
                        'a declined plea creates no content area')
                    assert(sceneDeclined.flags[quest.flags.NineIviesSceneSeen] ~= true,
                        'a declined plea leaves the scene unseen, so it plays again')
                end)

                -- Guards the launch recipe: the notice kick has to ride the warp
                -- flush, and an out-of-order director leaves the veil up.
                it('launches the grove duty in the order the notice kick needs', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 15,
                        bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            zoneId = EAST_SHROUD,
                            answers = { contentsJoinAskInBasaClass = 1, pE13 = 1 },
                        })

                    assert(rec.flags[quest.flags.NineIviesSceneSeen] == true,
                        'the plea records itself so a retry skips it')
                    assert(#rec.areas == 1 and rec.areas[1].content == 'SimpleContentMan20601'
                        and rec.areas[1].actor == 'Man20601'
                        and rec.areas[1].director == 'Quest/QuestDirectorMan20601'
                        and rec.areas[1].zoneId == EAST_SHROUD,
                        'the duty is the East Shroud simple content area')

                    assertCallOrder(rec,
                        {
                            'endEvent',
                            'transition:nineivies:duty',
                            'createContentArea',
                            'addDirector',
                            'startDirector:false',
                            'setLoginDirector',
                            'kickEvent',
                            'changeZoneContent',
                        },
                        'the grove duty launch')

                    local warp = rec.contentWarps[1]
                    assert(warp ~= nil and warp.spawnType == 16,
                        'the duty warp is the content warp, not a zone change')
                    assertLanding(warp, DUTY_LANDING, 'the grove duty entry')
                    assert(#rec.kicks == 1 and rec.kicks[1].trigger == 'noticeEvent'
                        and rec.kicks[1].flag == true,
                        'the notice kick arms the client\'s loading veil')
                end)

                -- Guards the retry: replaying the sylphs' plea on every re-entry
                -- would put the camp scene between a fail and the next attempt.
                it('re-enters the grove from the camp without replaying the plea', function()
                    local quest = loadDispatchQuest(row)

                    for _, phase in ipairs({ 20, 25 }) do
                        local rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                            {
                                prog = 20,
                                zoneId = EAST_SHROUD,
                                answers = { contentsJoinAskInBasaClass = 1 },
                            })
                        assert(#rec.delegated == 1
                            and rec.delegated[1] == 'contentsJoinAskInBasaClass',
                            'a retry at journal ' .. phase .. ' asks and plays nothing else')
                        assert(#rec.areas == 1 and #rec.contentWarps == 1,
                            'a retry at journal ' .. phase .. ' still builds the duty')
                    end

                    local atTwenty = driveHook(quest, 'onPush', 20,
                        bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            prog = 20,
                            zoneId = EAST_SHROUD,
                            answers = { contentsJoinAskInBasaClass = 1 },
                        })
                    assert(atTwenty.transition == nil,
                        'a retry from the duty phase records no second advance')
                end)

                -- Guards the retry journal: the duty milestone is spent on the
                -- first entry, so only the journal-only write puts the grove row
                -- back in front of a holder the fail rolled to 15.
                it('restores the grove journal row on a retry from the fail state', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveHook(quest, 'onPush', 15,
                        bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            prog = 20,
                            zoneId = EAST_SHROUD,
                            applied = { ['nineivies:duty'] = true },
                            flags = { [quest.flags.NineIviesSceneSeen] = true },
                            answers = { contentsJoinAskInBasaClass = 1 },
                        })
                    assert(rec.transition == nil,
                        'a spent milestone records no second advance')
                    assert(callsContain(rec, 'nextPhase:20'),
                        'a spent milestone still writes the journal to 20; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.phase == 20 and #rec.areas == 1 and #rec.contentWarps == 1,
                        'the retry still builds and enters the duty')
                end)

                -- Class 1090178 also spawns in the Gridania guild interior and
                -- the route matches on class alone, so the zone is what keeps a
                -- holder from launching the grove from the city.
                it('ignores the shared trigger class outside the East Shroud', function()
                    local quest = loadDispatchQuest(row)

                    for _, phase in ipairs({ 15, 20, 25 }) do
                        local rec = driveHook(quest, 'onPush', phase,
                            bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                            {
                                prog = 20,
                                zoneId = bahamut.zone.GRIDANIA,
                                answers = { contentsJoinAskInBasaClass = 1, pE13 = 1 },
                            })
                        assert(#rec.delegated == 0 and #rec.areas == 0
                            and #rec.contentWarps == 0,
                            'the Gridania spawn of the trigger opens no duty at journal '
                            .. phase)
                        assert(callsContain(rec, 'endEvent')
                            and callsContain(rec, 'updateENpcs'),
                            'an unhandled push still closes its window and refreshes')
                    end
                end)

                -- Guards the marker set: a marker left on an away phase points
                -- the holder back at a Sands they have no business in.
                it('marks one destination per phase, inside and outside the Sands', function()
                    local quest = loadDispatchQuest(row)
                    local marker = bahamut.journalMarker.togetherWeStand

                    local function markers(phase, opts)
                        local rec, player, owned = makeFixture(phase, opts)
                        return { quest.getJournalMarkers(player, owned) }
                    end

                    assert(#markers(0) == 0, 'Prog 0 marks nothing: the nag carries the errand')
                    assert(#markers(5) == 0, 'Prog 5 waits on the pearl, so it marks nothing')

                    local at10 = markers(10)
                    assert(#at10 == 1 and at10[1] == marker.GRIDANIA,
                        'Prog 10 marks the Gridania rendezvous')
                    local at15 = markers(15)
                    assert(#at15 == 1 and at15[1] == marker.NINE_IVIES,
                        'Prog 15 marks Camp Nine Ivies')

                    local approach = markers(20)
                    assert(#approach == 1 and approach[1] == marker.MOONSPORE_APPROACH,
                        'journal 20 before the grove scene marks the approach')
                    local deep = markers(20, { flags = { [quest.flags.GroveSceneSeen] = true } })
                    assert(#deep == 1 and deep[1] == marker.DOKIXIA,
                        'journal 20 after the grove scene marks Dokixia')
                    local carry = markers(25,
                        {
                            prog = 20,
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                        })
                    assert(#carry == 1 and carry[1] == marker.FLAXIO,
                        'journal 25 carrying the podling marks Flaxio')

                    local inSands = markers(30, { zoneId = MERCHANTS_WARD })
                    assert(#inSands == 1 and inSands[1] == bahamut.journalMarker.fadeToWhite.TATARU,
                        'inside the Sands Prog 30 marks Tataru with the pin the client ships')
                    local outside = markers(30, { zoneId = bahamut.zone.ULDAH })
                    assert(#outside == 1 and outside[1] == marker.MARKET_ENTRANCE,
                        'outside the Sands Prog 30 points back at the market entrance')
                end)

                -- Guards the veil: the waiter has to dismiss it before it parks,
                -- or the holder sits behind a Now Loading plate in the grove.
                it('dismisses the loading veil, then plays the grove scene on its signal', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest, { signals = { 'man206GroveScene' } })

                    local veilAt = callIndex(rec, 'delegateEvent:questBaseRewardSeting')
                    local endEventAt = callIndex(rec, 'endEvent')
                    local kickAt = callIndex(rec, 'kickEventContinue:noticeEvent')
                    local sceneAt = callIndex(rec, 'delegateEvent:processEvent016')
                    assert(veilAt == 1 and endEventAt and veilAt < endEventAt,
                        'the veil delegate is the waiter\'s first act; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(kickAt and sceneAt and endEventAt < kickAt and kickAt < sceneAt,
                        'the grove scene resumes the notice kick before it delegates; calls: '
                        .. table.concat(rec.calls, ','))
                    assert(rec.flags[quest.flags.GroveSceneSeen] == true,
                        'the grove scene records itself so it plays once')
                    assert(rec.transition == nil,
                        'the grove scene is an in-duty beat and moves no phase')
                    assert(rec.parks[1] ~= nil and rec.parks[1][1] == 'man206GroveScene'
                        and rec.parks[1][2] == 'man206PodlingPickup',
                        'an uncarried podling leaves the grove scene and the pickup live')

                    -- The content group skips the zone-in derive, so the waiter
                    -- derives the Prog 20 rows before it first parks.
                    local refreshAt = callIndex(rec, 'updateENpcs')
                    local parkAt = callIndex(rec, 'waitForSignalOr:man206GroveScene')
                    assert(refreshAt and parkAt and endEventAt < refreshAt and refreshAt < parkAt,
                        'the waiter refreshes the ENpcs between the veil and its first park; calls: '
                        .. table.concat(rec.calls, ','))
                    assertCallOrder(rec,
                        {
                            'delegateEvent:processEvent016',
                            'setQuestFlag:' .. quest.flags.GroveSceneSeen,
                            'updateENpcs',
                            'endEvent',
                        },
                        'the grove scene arms Dokixia\'s row')
                end)

                -- Guards the re-derived handle: a waiter entered off Prog 20 has
                -- no escort to derive rows for and must not park.
                it('lifts the veil and stops when the escort is not the live phase', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest, { prog = 30 })

                    assert(rec.delegated[1] == 'questBaseRewardSeting'
                        and callsContain(rec, 'endEvent'),
                        'the veil is lifted whatever the phase')
                    assert(not callsContain(rec, 'updateENpcs') and #rec.parks == 0,
                        'off Prog 20 the waiter neither refreshes nor parks; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                -- Guards the pickup: the item, the status and the flag are one
                -- handover, and a Prog advance here would end the duty early.
                it('grants the podling on the pickup signal with the Prog held at 20', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest,
                        {
                            flags = { [quest.flags.GroveSceneSeen] = true },
                            signals = { 'man206PodlingPickup' },
                        })

                    local kickAt = callIndex(rec, 'kickEventContinue:noticeEvent')
                    local sceneAt = callIndex(rec, 'delegateEvent:pE20')
                    assert(kickAt and sceneAt and kickAt < sceneAt,
                        'the pickup resumes the notice kick before it delegates')
                    assert(rec.itemLocation == bahamut.inventoryLocation.KEYITEMS,
                        'the podling is a key item')
                    assert(rec.keyItems[PODLING] ~= nil and rec.keyItems[PODLING].count == 1
                        and rec.keyItems[PODLING].quality == 1,
                        'the pickup adds one podling')
                    assert(callsContain(rec, 'gameMessage:' .. bahamut.gameMessage.OBTAIN_KEY_ITEM),
                        'the pickup prints the obtain line')
                    assert(rec.messages[1] ~= nil and rec.messages[1].param == PODLING,
                        'the obtain line names the podling')
                    assert(#rec.statuses == 1 and rec.statuses[1].id == PODLING_STATUS
                        and rec.statuses[1].tier == 1 and rec.statuses[1].duration == 3600,
                        'the pickup applies the carry status for an hour')
                    assert(rec.flags[quest.flags.CarryingPodling] == true,
                        'the pickup records the carry')
                    assert(rec.transition == nil,
                        'the pickup spends no milestone')
                    -- The last park's exhausted queue moves the Prog, so the
                    -- Prog is read off the park that followed the pickup.
                    assert(rec.phase == 25 and rec.parks[2] ~= nil and rec.parks[2].prog == 20,
                        'the pickup writes a journal-only 25 and the Prog holds at 20')
                    assertCallOrder(rec, { 'delegateEvent:pE20', 'nextPhase:25', 'updateENpcs', 'endEvent' },
                        'the pickup arms Flaxio\'s row')
                    assert(rec.parks[2][1] == 'man206PodlingDelivered',
                        'the carry re-parks on the delivery')
                end)

                it('leaves the pickup live and the podling ungiven while the key item package is full', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest,
                        {
                            flags = { [quest.flags.GroveSceneSeen] = true },
                            keyItems = { [bahamut.item.IMPERIAL_LETTER] = { count = 1, quality = 1 } },
                            keyCapacity = 1,
                            signals = { 'man206PodlingPickup' },
                        })

                    assert(rec.keyItems[PODLING] == nil and #rec.statuses == 0 and
                        rec.flags[quest.flags.CarryingPodling] ~= true and rec.phase == 20,
                        'a full package must keep the podling, the carry and the phase')
                    assert(not callsContain(rec, 'delegateEvent:pE20') and
                        #rec.messages == 0, 'a refused pickup must play no scene and print no line')
                end)

                -- Guards the re-derived park pair: a carried podling must not
                -- leave the pickup live, or the handover repeats at Dokixia.
                it('parks on the delivery alone once the podling is carried', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest,
                        {
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                            keyItems = { [PODLING] = { count = 1, quality = 1 } },
                            signals = {},
                        })

                    assert(rec.parks[1] ~= nil and rec.parks[1][1] == 'man206PodlingDelivered'
                        and rec.parks[1][2] == 'man206GroveScene',
                        'a carried podling parks on the delivery and the unseen scene only')
                end)

                -- Guards the delivery order: the unbind line, the content close
                -- and the ride out have to follow the advance, not precede it.
                it('hands the podling over, advances to 30 and rides out of the grove', function()
                    local quest = loadDispatchQuest(row)
                    local rec = driveWaiter(quest,
                        {
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                            keyItems = { [PODLING] = { count = 1, quality = 1 } },
                            signals = { 'man206PodlingDelivered' },
                        })

                    assert(callsContain(rec, 'removeStatusEffect:' .. PODLING_STATUS),
                        'the delivery takes the carry status back')
                    assert(rec.keyItems[PODLING] == nil,
                        'the delivery takes the podling back')
                    assert(rec.flags[quest.flags.CarryingPodling] == false,
                        'the delivery clears the carry flag')

                    local args = rec.delegateArgs['pE30']
                    assert(args and args[1] == 'Corwin' and args[5] == bahamut.initialTown.ULDAH,
                        'the handover scene carries the live companion tuple')
                    assert(rec.transition and rec.transition.milestone == 'podling:delivered'
                        and rec.transition.prog.from == 20 and rec.transition.prog.to == 30
                        and rec.transition.journal.phase == 30,
                        'the delivery advances Prog 20 -> 30')

                    assertCallOrder(rec,
                        {
                            'delegateEvent:pE30',
                            'transition:podling:delivered',
                            'updateENpcs',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                            'endEvent',
                            'contentFinished',
                            'changeZone',
                        },
                        'the podling delivery')

                    local warp = rec.zoneChange
                    assert(warp ~= nil and warp.zoneId == EAST_SHROUD and warp.area == nil
                        and warp.level == 0 and warp.spawnType == 15,
                        'the exit is the public East Shroud, beside the camp aetheryte')
                    assertLanding(warp, GROVE_EXIT_LANDING, 'the grove exit')
                end)

                -- The escort's section keys the six duty actors by their bare
                -- unique ids in the East Shroud.
                local function groveRoutes(quest)
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[EAST_SHROUD]
                        if zoneTable ~= nil and zoneTable['Path_Companion'] ~= nil then
                            return section, zoneTable
                        end
                    end

                    assert(false, 'a section routes the companion in the East Shroud')
                end

                local function driveGroveTalk(quest, key, classId, opts)
                    local _, zoneTable = groveRoutes(quest)
                    local rec, player, owned = makeDutyFixture(20, opts)
                    local saved = installClientMocks(rec)
                    local ok, err = pcall(function()
                        zoneTable[key].onTrigger(player,
                            { getActorClassId = function() return classId end }, owned)
                    end)
                    restoreClientMocks(saved)
                    assert(ok, err)
                    return rec
                end

                -- Guards the talk routes: a station with no route answers no
                -- Talk, so the duty's only concealment and hand-offs go dead.
                it('routes the companion and the five sylphs at Prog 20 in the East Shroud', function()
                    local quest = loadDispatchQuest(row)
                    local section, zoneTable = groveRoutes(quest)

                    for _, key in ipairs(
                        { 'Path_Companion', 'Zoxio', 'Almxio', 'Diluxio',
                            'Dokixia', 'Flaxio',
                        }) do
                        assert(zoneTable[key] ~= nil and type(zoneTable[key].onTrigger) == 'function',
                            'the escort section routes ' .. key .. ' to a talk handler')
                    end

                    local _, player = makeFixture(20)
                    assert(section.check(player, 20) == true,
                        'the escort section answers at Prog 20')
                    assert(section.check(player, 30) == false,
                        'the escort section is shut once the podling is delivered')
                end)

                -- Guards the station talks: each caster speaks its own client
                -- turn and asks the content tick for a fresh aura.
                it('answers each caster with its own talk turn and one concealment request', function()
                    local quest = loadDispatchQuest(row)
                    local conceal = quest.varPrefix .. 'ConcealRequest'
                    local casters =
                    {
                        { key = 'Zoxio',   enpc = bahamut.enpcClass.ZOXIO,   event = 'processEvent016_1' },
                        { key = 'Almxio',  enpc = bahamut.enpcClass.ALMXIO,  event = 'processEvent016_2' },
                        { key = 'Diluxio', enpc = bahamut.enpcClass.DILUXIO, event = 'processEvent016_3' },
                    }
                    for _, caster in ipairs(casters) do
                        local rec = driveGroveTalk(quest, caster.key, caster.enpc,
                            { vars = { [conceal] = 2 } })
                        assert(#rec.delegated == 1 and rec.delegated[1] == caster.event,
                            caster.key .. ' must answer ' .. caster.event .. ', got '
                            .. tostring(rec.delegated[1]))
                        assert(rec.vars[conceal] == 3,
                            caster.key .. ' bumps the concealment request by one, got '
                            .. tostring(rec.vars[conceal]))
                        assert(rec.calls[#rec.calls] == 'endEvent',
                            caster.key .. '\'s talk closes last; calls: '
                            .. table.concat(rec.calls, ','))
                        assert(#rec.sent == 0 and rec.transition == nil,
                            caster.key .. '\'s talk raises nothing and moves no phase')
                    end
                end)

                -- Guards the pickup hand-off: Dokixia raises it only after the
                -- grove scene, and on the carry she urges the pair on instead.
                it('raises the podling pickup at Dokixia only after the grove scene', function()
                    local quest = loadDispatchQuest(row)
                    local conceal = quest.varPrefix .. 'ConcealRequest'
                    local DOKIXIA = bahamut.enpcClass.DOKIXIA

                    local unseen = driveGroveTalk(quest, 'Dokixia', DOKIXIA)
                    assert(#unseen.sent == 0 and #unseen.delegated == 0
                        and unseen.vars[conceal] == nil,
                        'before the grove scene Dokixia raises and says nothing')
                    assert(unseen.calls[#unseen.calls] == 'endEvent',
                        'an early talk still closes its window')

                    local seen = driveGroveTalk(quest, 'Dokixia', DOKIXIA,
                        { flags = { [quest.flags.GroveSceneSeen] = true } })
                    assert(#seen.sent == 1 and seen.sent[1] == 'man206PodlingPickup',
                        'after the grove scene Dokixia raises the pickup, got '
                        .. table.concat(seen.sent, ','))
                    assert(#seen.delegated == 0 and seen.vars[conceal] == nil,
                        'the pickup talk leaves the scene and the cloak to the waiter')
                    assert(seen.calls[#seen.calls] == 'endEvent',
                        'the pickup talk closes so the held signal can land')

                    local carrying = driveGroveTalk(quest, 'Dokixia', DOKIXIA,
                        {
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                            vars = { [conceal] = 0 },
                        })
                    assert(#carrying.delegated == 1 and carrying.delegated[1] == 'processEvent020_2',
                        'on the carry Dokixia urges the pair on')
                    assert(carrying.vars[conceal] == 1,
                        'on the carry Dokixia asks for a fresh cloak')
                    assert(#carrying.sent == 0,
                        'a carried podling is not picked up again')
                end)

                -- Guards the delivery hand-off: only a carried podling raises
                -- the duty's win signal at Flaxio.
                it('raises the delivery at Flaxio only while carrying the podling', function()
                    local quest = loadDispatchQuest(row)
                    local FLAXIO = bahamut.enpcClass.FLAXIO
                    local winSignal = bahamut.instance.outcomes.SimpleContentMan20601.winSignal

                    local carrying = driveGroveTalk(quest, 'Flaxio', FLAXIO,
                        {
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                        })
                    assert(#carrying.sent == 1 and carrying.sent[1] == winSignal,
                        'a carried podling at Flaxio raises the duty\'s win signal')
                    assert(carrying.calls[#carrying.calls] == 'endEvent',
                        'the delivery talk closes so the held signal can land')

                    for _, flags in ipairs({ {}, { [quest.flags.GroveSceneSeen] = true } }) do
                        local empty = driveGroveTalk(quest, 'Flaxio', FLAXIO, { flags = flags })
                        assert(#empty.sent == 0 and #empty.delegated == 0,
                            'an empty-handed talk at Flaxio raises and says nothing')
                        assert(empty.calls[#empty.calls] == 'endEvent',
                            'an empty-handed talk still closes its window')
                    end
                end)

                -- Guards the in-world cue: retail floats the "!" over Dokixia
                -- after the grove scene and over Flaxio on the carry, and never
                -- over the three casters.
                it('floats the cue over Dokixia after the grove scene and over Flaxio on the carry', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass
                    local icon = bahamut.questIcon

                    local function derive(phase, opts)
                        local rec, player, owned = makeFixture(phase, opts)
                        quest.onStateChange(player, owned)
                        return rec
                    end

                    local unseen = derive(20)
                    assert(unseen.icons[enpc.DOKIXIA] == icon.NONE,
                        'before the grove scene Dokixia carries no cue')
                    local seen = derive(20, { flags = { [quest.flags.GroveSceneSeen] = true } })
                    assert(seen.icons[enpc.DOKIXIA] == icon.HIDE,
                        'after the grove scene Dokixia carries the cue')
                    assert(seen.icons[enpc.FLAXIO] == nil,
                        'Flaxio has no row before the carry')

                    local carry = derive(25,
                        {
                            prog = 20,
                            flags =
                            {
                                [quest.flags.GroveSceneSeen] = true,
                                [quest.flags.CarryingPodling] = true,
                            },
                        })
                    assert(carry.icons[enpc.FLAXIO] == icon.HIDE,
                        'on the carry Flaxio carries the cue')
                    assert(carry.icons[enpc.DOKIXIA] == nil,
                        'on the carry Dokixia has no row')

                    for _, rec in ipairs({ unseen, seen, carry }) do
                        for _, caster in ipairs({ enpc.ZOXIO, enpc.ALMXIO, enpc.DILUXIO }) do
                            assert(rec.icons[caster] == nil,
                                'the casters carry no cue in the grove')
                        end
                    end
                end)

                -- Guards the return leg: the plate belongs to the phase row, and
                -- the five level-11 speakers each own their own line.
                it('shows Tataru the plate and lets the Sands crowd answer the return', function()
                    local quest = loadDispatchQuest(row)
                    local enpc = bahamut.enpcClass

                    local rec, player, owned = makeFixture(30)
                    quest.onStateChange(player, owned)
                    assert(rec.icons[enpc.TATARU] == bahamut.questIcon.PLATE,
                        'Prog 30 shows Tataru the plate icon')

                    local returnCrowd =
                    {
                        { enpc = enpc.SERANELIEN,  event = 'processEvent030_2' },
                        { enpc = enpc.SAHJA_ZHWAN, event = 'processEvent030_3' },
                        { enpc = enpc.GODFREY,     event = 'processEvent030_4' },
                        { enpc = enpc.FENANA,      event = 'processEvent030_5' },
                        { enpc = enpc.NONORU,      event = 'processEvent030_6' },
                    }
                    for _, speaker in ipairs(returnCrowd) do
                        local talk = driveHook(quest, 'onTalk', 30, speaker.enpc)
                        assert(talk.delegated[1] == speaker.event,
                            'ENpc ' .. speaker.enpc .. ' must answer ' .. speaker.event
                            .. ', got ' .. tostring(talk.delegated[1]))
                    end

                    -- The two dropped routes have no level-11 speaker, so their
                    -- classes are not wired at all.
                    local nenekani = driveHook(quest, 'onTalk', 30, enpc.NENEKANI)
                    assert(#nenekani.delegated == 0,
                        'the return crowd is the five speakers the level-11 copy holds')
                end)

                it('reports the companion nickname as the sixth journal parameter', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(10)

                    local a, b, c, d, e, f = quest.getJournalInformation(player, owned)

                    assert(a == 0 and b == 0 and c == 0 and d == 0 and e == 0,
                        'the first five journal parameters are unused')
                    assert(f == 'Corwin',
                        'the sixth journal parameter is the companion nickname, got ' .. tostring(f))
                end)

                -- scripts/quests/main_scenario/06_Together_We_Stand.lua declares
                -- RewardSceneSeen as flag bit 4.
                local REWARD_SCENE_SEEN = 4

                -- The two ward sections split on that flag: the first owns the
                -- turn-in scene, the second the payout a lost notice leaves owed.
                local function tataruSections(quest)
                    local turnIn, fallback
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[MERCHANTS_WARD]
                        if zoneTable ~= nil then
                            assert(zoneTable['Man206_Ws_Tataru'] ~= nil,
                                'each ward section routes the level-11 Tataru actor')
                            if zoneTable.onFinish ~= nil then
                                turnIn = turnIn or
                                    { check = section.check, zone = zoneTable }
                            else
                                fallback = fallback or
                                    { check = section.check, zone = zoneTable }
                            end
                        end
                    end

                    assert(turnIn ~= nil and
                        turnIn.zone.onFinish['processEvent040'] ~= nil,
                        'the ward turn-in section owns the processEvent040 completion')
                    assert(fallback ~= nil and
                        fallback.zone['Man206_Ws_Tataru'].onTrigger ~= nil,
                        'the ward fallback section answers a plain Tataru talk')
                    return turnIn, fallback
                end

                -- Section handlers and the notice run under the same swapped
                -- globals the hook driver installs, and the declared reward is
                -- paid by the transition, so both are recorded here.
                local function withRecorders(rec, body)
                    local paid = {}
                    local savedReward = bahamut.questReward
                    bahamut.questReward =
                    {
                        grant = function(_player, reward) paid[#paid + 1] = reward end,
                    }
                    local savedClient = installClientMocks(rec)
                    local ok, err = pcall(body)
                    restoreClientMocks(savedClient)
                    bahamut.questReward = savedReward
                    assert(ok, err)
                    return paid
                end

                it('splits the two ward sections on the turn-in scene flag', function()
                    local quest = loadDispatchQuest(row)
                    local turnIn, fallback = tataruSections(quest)

                    local _, unseenPlayer, unseenOwned = makeFixture(30)
                    assert(turnIn.check(unseenPlayer, 30, unseenOwned) == true,
                        'the turn-in scene answers Prog 30 while the scene is unseen')
                    assert(fallback.check(unseenPlayer, 30, unseenOwned) == false,
                        'the fallback stays shut while the scene is unseen')

                    local _, seenPlayer, seenOwned =
                        makeFixture(30, { flags = { [REWARD_SCENE_SEEN] = true } })
                    assert(turnIn.check(seenPlayer, 30, seenOwned) == false,
                        'the turn-in scene never replays once it has been seen')
                    assert(fallback.check(seenPlayer, 30, seenOwned) == true,
                        'the fallback answers the next talk once the scene is seen')

                    local _, earlyPlayer, earlyOwned = makeFixture(25)
                    assert(turnIn.check(earlyPlayer, 25, earlyOwned) == false and
                        fallback.check(earlyPlayer, 25, earlyOwned) == false,
                        'neither ward section matches below Prog 30')
                end)

                it('rides the turn-in scene out to Ul\'dah, owing the reward', function()
                    local quest = loadDispatchQuest(row)
                    local turnIn = tataruSections(quest)
                    local completion = turnIn.zone.onFinish['processEvent040']

                    local rec, player, owned = makeDutyFixture(30)
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = withRecorders(rec, function()
                        completion(player, nil, owned, 'processEvent040', 'eventFinish', nil)
                    end)
                    bahamut.quest.clearCompletions(0)

                    assert(rec.flags[REWARD_SCENE_SEEN] == true,
                        'the turn-in scene records itself as seen')
                    assertCallOrder(rec,
                        {
                            'setQuestFlag:' .. REWARD_SCENE_SEEN,
                            'endEvent',
                            'createNoticeDirector',
                            'addDirector:notice',
                            'startNoticeDirector',
                            'setLoginDirector:notice',
                            'kickEvent',
                            'changeZone',
                        },
                        'the turn-in')
                    assert(rec.noticeDirector ~= nil and
                        rec.noticeDirector.classPath == 'AfterQuestWarpDirector',
                        'the turn-in kicks the declared after-warp director, got '
                        .. tostring(rec.noticeDirector and rec.noticeDirector.classPath))
                    assert(rec.noticeDirectorZoneId == bahamut.zone.ULDAH,
                        'the turn-in mints the notice director in the zone the warp '
                        .. 'lands in, got ' .. tostring(rec.noticeDirectorZoneId))
                    assert(#rec.kicks == 1 and rec.kicks[1].target == rec.noticeDirector
                        and rec.kicks[1].trigger == 'noticeEvent'
                        and rec.kicks[1].flag == true,
                        'the noticeEvent kick rides the warp flush')
                    assert(rec.zoneChange ~= nil
                        and rec.zoneChange.zoneId == bahamut.zone.ULDAH
                        and rec.zoneChange.area == nil
                        and rec.zoneChange.spawnType == 15,
                        'the turn-in warps out to the public Ul\'dah exit')
                    assertLanding(rec.zoneChange, ULDAH_LANDING, 'the turn-in warp')
                    assert(callIndex(rec, 'delegateEvent:sqrwa') == nil,
                        'the reward panel waits for the notice on the far side')
                    assert(rec.transition == nil and rec.completed == nil and #paid == 0,
                        'the turn-in scene neither completes the tale nor pays it')
                end)

                it('pays the reward and completes the tale on the after-warp notice', function()
                    local quest = loadDispatchQuest(row)
                    assert(quest.afterWarpDirector == 'AfterQuestWarpDirector',
                        'the reward rides the shared after-warp notice director')

                    local rec, player, owned =
                        makeDutyFixture(30, { flags = { [REWARD_SCENE_SEEN] = true } })
                    bahamut.quest.clearCompletions(0)
                    local paid = withRecorders(rec, function()
                        quest.onNotice(player, owned, nil)
                    end)

                    local sqrwaAt = callIndex(rec, 'delegateEvent:sqrwa')
                    local transitionAt = callIndex(rec, 'transition:completion:event')
                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward panel must park before completion:event records')
                    assert(rec.delegateArgs.sqrwa ~= nil and rec.delegateArgs.sqrwa[1] == 11000,
                        'the reward panel carries the declared exp')
                    assert(#paid == 1 and paid[1].exp == 11000 and paid[1].gil == 60000,
                        'the notice pays the declared reward once')
                    assert(rec.transition and rec.transition.prog.to == 30
                        and rec.transition.journal.phase == 30,
                        'the notice records completion:event at Prog 30')
                    assert(rec.completed == TOGETHER_WE_STAND,
                        'the notice completes the quest by its id')
                    assert(rec.addedQuest == TOLL_OF_THE_WARDEN,
                        'the payout hands the story to the sequel quest')
                    assert(callIndex(rec, 'endEvent') ~= nil,
                        'the notice closes its own event window')
                    -- The veil lift precedes the widget ask, and sqrwa precedes the
                    -- completion that clears its handle.
                    assertCallOrder(rec,
                        {
                            'delegateEvent:questBaseRewardSeting',
                            'delegateEvent:sqrwa',
                            'transition:completion:event',
                            'endEvent',
                        },
                        'the after-warp notice')

                    local repeated = withRecorders(rec, function()
                        quest.onNotice(player, owned, nil)
                    end)
                    bahamut.quest.clearCompletions(0)
                    assert(#repeated == 0, 'a repeated notice must not pay the reward again')
                end)

                it('leaves the notice silent before the scene and away from Prog 30', function()
                    local quest = loadDispatchQuest(row)

                    local function driveNotice(phase, opts)
                        local rec, player, owned = makeDutyFixture(phase, opts)
                        bahamut.quest.clearCompletions(0)
                        local paid = withRecorders(rec, function()
                            quest.onNotice(player, owned, nil)
                        end)
                        bahamut.quest.clearCompletions(0)
                        return rec, paid
                    end

                    local unseen, unseenPaid = driveNotice(30)
                    assert(callIndex(unseen, 'delegateEvent:sqrwa') == nil and
                        unseen.transition == nil and unseen.completed == nil and
                        #unseenPaid == 0,
                        'a notice before the turn-in scene pays nothing')
                    assert(callIndex(unseen, 'endEvent') ~= nil,
                        'a silent notice still lifts the loading veil')
                    assert(callIndex(unseen, 'delegateEvent:questBaseRewardSeting') == nil,
                        'a silent notice asks no widget, so it delegates no veil lift')

                    local early, earlyPaid =
                        driveNotice(25, { flags = { [REWARD_SCENE_SEEN] = true } })
                    assert(callIndex(early, 'delegateEvent:sqrwa') == nil and
                        early.transition == nil and early.completed == nil and
                        #earlyPaid == 0,
                        'a notice away from Prog 30 pays nothing')
                    assert(callIndex(early, 'delegateEvent:questBaseRewardSeting') == nil,
                        'a notice away from Prog 30 delegates no veil lift')
                end)

                -- Guards the re-resolve after the veil: the lift parks, and a
                -- handle gone on the resume must not reach the reward panel.
                it('closes the notice without a payout when the tale is gone after the veil', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned =
                        makeDutyFixture(30, { flags = { [REWARD_SCENE_SEEN] = true } })
                    player.getQuest = function()
                        if callIndex(rec, 'delegateEvent:questBaseRewardSeting') ~= nil then
                            return nil
                        end

                        return owned
                    end
                    bahamut.quest.clearCompletions(0)
                    local paid = withRecorders(rec, function()
                        quest.onNotice(player, owned, nil)
                    end)
                    bahamut.quest.clearCompletions(0)

                    assert(callIndex(rec, 'delegateEvent:questBaseRewardSeting') ~= nil,
                        'the notice lifts the veil first')
                    assert(callIndex(rec, 'delegateEvent:sqrwa') == nil
                        and rec.transition == nil and #paid == 0,
                        'a handle gone after the veil pays nothing')
                    assert(rec.calls[#rec.calls] == 'endEvent',
                        'the notice still closes its event window; calls: '
                        .. table.concat(rec.calls, ','))
                end)

                it('pays the same reward from the fallback Tataru talk, once', function()
                    local quest = loadDispatchQuest(row)
                    local _, fallback = tataruSections(quest)
                    local onTrigger = fallback.zone['Man206_Ws_Tataru'].onTrigger

                    local rec, player, owned =
                        makeDutyFixture(30, { flags = { [REWARD_SCENE_SEEN] = true } })
                    bahamut.quest.clearCompletions(0)
                    local paid = withRecorders(rec, function()
                        onTrigger(player, nil, owned)
                    end)

                    local sqrwaAt = callIndex(rec, 'delegateEvent:sqrwa')
                    local transitionAt = callIndex(rec, 'transition:completion:event')
                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the fallback plays the reward panel before it records completion')
                    assert(#paid == 1 and paid[1].exp == 11000 and paid[1].gil == 60000,
                        'the fallback pays the declared reward once')
                    assert(rec.completed == TOGETHER_WE_STAND,
                        'the fallback completes the quest by its id')
                    assert(rec.addedQuest == TOLL_OF_THE_WARDEN,
                        'the payout hands the story to the sequel quest')
                    assert(callIndex(rec, 'changeZone') == nil and #rec.kicks == 0,
                        'the fallback neither warps again nor kicks another notice')

                    local repeated = withRecorders(rec, function()
                        onTrigger(player, nil, owned)
                    end)
                    bahamut.quest.clearCompletions(0)
                    assert(#repeated == 0, 'a repeated fallback talk must not pay again')
                end)
            end)
        end,
    },
    {
        name = 'Toll of the Warden',
        questPath = 'scripts/quests/main_scenario/07_Toll_of_the_Warden.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Toll of the Warden
            -----------------------------------

            -- The quest registers its two Parley opponents at load, and its
            -- pearl pack clamps through bahamut.utils.clamp.
            dofile('scripts/utils/utils.lua')
            dofile('scripts/enum/parley.lua')
            dofile('scripts/globals/parley.lua')
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/data/instance_routes.lua')

            local TOLL_OF_THE_WARDEN = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
            local FOREVER_TAKEN = bahamut.quest.mainScenario.FOREVER_TAKEN
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local PEASANTS_WARD = bahamut.zone.PEASANTS_WARD
            local EASTERN_THANALAN = bahamut.zone.EASTERN_THANALAN
            local GRIDANIA_206 = bahamut.zone.GRIDANIA_206
            local PATH_OF_THE_TWELVE = bahamut.npcLinkshell.PATH_OF_THE_TWELVE

            -- data/quests.yaml row 110015: the quest gates on class level 30.
            local QUEST_LEVEL = 30

            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4
            local COMPANION_NICKNAME = 'Corwin'

            local SANDS_AREA = 'PrivateAreaMasterPast'
            local MESA_CONTENT = 'SimpleContentMan30001'
            local SETTLED_SIGNAL = 'man300TribesSettled'
            -- The reception pair no phase declares; both keep their template talk.
            local SHANGA_MESHANGA_CLASS_ID = 1001048
            local TROXIA_CLASS_ID = 1001049

            local SANDS_ENTRY = { x = -205.25, y = 0, z = -160, rot = 1.55 }
            -- The Peasants Ward entry is a walked point.
            local WARD_ENTRY = { x = -200.970, y = 0.015, z = -160.019, rot = 1.575 }
            local WEST_OFFICE_LANDING = { x = -126.2, y = 1.2, z = -160, rot = 1.6 }
            -- The ward hall's office floor is 1.5 where the Sands' is 1.2.
            local WARD_WEST_OFFICE_LANDING = { x = -126.2, y = 1.5, z = -160, rot = 1.6 }
            local EAST_OFFICE_LANDING = { x = -142.75, y = 1, z = -160, rot = -1.6 }
            local ULDAH_LANDING = { x = -216.52, y = 190, z = 30.5, rot = 2.32 }
            local RECEPTION_LANDING = { x = -143.258, y = 1.015, z = -160.029, rot = -1.599 }
            local MESA_LANDING = { x = 1001.755, y = 252.750, z = -280.197, rot = 1.010 }
            local MESA_EXIT = { x = 1034.830, y = 251.660, z = -269.040, rot = -2.860 }
            local ARCHWAY_EXIT = { x = -180, y = 22, z = -1408, rot = 1.5 }

            -- Prog 0 is journal 5 and Prog 5 journal 0; from the accept on they track.
            local function journalFor(prog)
                if prog == 0 then
                    return 5
                elseif prog == 5 then
                    return 0
                elseif prog == 36 then
                    return 35
                end

                return prog
            end

            -- The fixture keeps flags by bit, the way a legacy handle does, and
            -- names them through the loaded definition.
            local function flagBit(name)
                local definition = Quest.getByQuestId(TOLL_OF_THE_WARDEN)
                assert(definition ~= nil and definition.flags[name] ~= nil,
                    'Toll of the Warden declares flag ' .. tostring(name))
                return definition.flags[name]
            end

            local function flagName(bit)
                local definition = Quest.getByQuestId(TOLL_OF_THE_WARDEN)
                for name, declared in pairs(definition and definition.flags or {}) do
                    if declared == bit then
                        return name
                    end
                end

                return tostring(bit)
            end

            local function isFlagSet(rec, name)
                return rec.flags[flagBit(name)] == true
            end

            -- A step table is driven more than once, so the fixture consumes copies.
            local function copyOf(source)
                local copy = {}
                for key, value in pairs(source or {}) do
                    copy[key] = value
                end

                return copy
            end

            local function makeFixture(prog, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    prog = prog,
                    phase = opts.phase or journalFor(prog),
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    warps = {},
                    contentWarps = {},
                    applied = copyOf(opts.applied),
                    messages = {},
                    npcLs = {},
                    parks = {},
                    sent = {},
                    signals = copyOf(opts.signals),
                    -- CharVars other than the Prog and the flags, keyed by their full name.
                    vars = copyOf(opts.vars),
                    counters = copyOf(opts.counters),
                    level = opts.level or QUEST_LEVEL,
                    zoneId = opts.zoneId or MERCHANTS_WARD,
                    privateArea = opts.privateArea,
                    privateAreaType = opts.privateAreaType or 1,
                    holds = opts.holds ~= false,
                    completedQuests = opts.completedQuests or {},
                    worldMaster = { actorId = 0x5FF80001 },
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_ID,
                            skin = 5,
                            personality = COMPANION_PERSONALITY,
                            coordinate = 1,
                            nickname = COMPANION_NICKNAME,
                        },
                }
                for _, name in ipairs(opts.flagNames or {}) do
                    rec.flags[flagBit(name)] = true
                end

                local owned
                owned =
                {
                    questId = TOLL_OF_THE_WARDEN,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setFlag:' .. flagName(bit) .. '=' .. tostring(value)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    -- The journal-only write, apart from the milestone a transition spends.
                    nextPhase = function(_self, value)
                        rec.phase = value
                        rec.calls[#rec.calls + 1] = 'nextPhase:' .. tostring(value)
                    end,
                    getCounter = function(_self, index) return rec.counters[index] or 0 end,
                    setCounter = function(_self, index, value)
                        rec.counters[index] = value
                        rec.calls[#rec.calls + 1] = 'setCounter:' .. tostring(index) .. '=' .. tostring(value)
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
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function(_self, id)
                        if rec.holds and id == TOLL_OF_THE_WARDEN then
                            return owned
                        end

                        return nil
                    end,
                    hasQuest = function(_self, id) return rec.holds and id == TOLL_OF_THE_WARDEN end,
                    hasCompletedQuest = function(_self, id) return rec.completedQuests[id] == true end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name) .. '=' .. tostring(value)
                    end,
                    getClassLevel = function() return rec.level end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = rec.privateAreaType }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    getActorInInstance = function() return nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    runEventFunction = function(_self, verb, _owner, _actor, eventName, ...)
                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.delegateArgs[eventName] = { ... }
                        rec.calls[#rec.calls + 1] = tostring(verb) .. ':' .. tostring(eventName)
                    end,
                    addQuest = function(_self, id, silent)
                        rec.addedQuest = id
                        rec.addedQuestSilent = silent
                        rec.calls[#rec.calls + 1] = 'addQuest:' .. tostring(id)
                    end,
                    completeQuest = function(_self, id)
                        rec.completed = id
                        rec.calls[#rec.calls + 1] = 'completeQuest:' .. tostring(id)
                    end,
                    -- The trailing parameters are the macro's string arguments.
                    sendGameMessageLocalizedDisplayName = function(_self, owner, textId, channel, displayId, ...)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'displayId',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            displayId = displayId,
                            params = { n = select('#', ...), ... },
                        }
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                    end,
                    sendGameMessageCustomSender = function(_self, owner, textId, channel, sender)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'customSender',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            sender = sender,
                        }
                        rec.calls[#rec.calls + 1] = 'npcLsCustom:' .. tostring(textId)
                    end,
                    -- The with-actor overload leads with two actor handles, the
                    -- plain one with the text owner.
                    sendGameMessage = function(_self, a, b, ...)
                        local entry
                        if type(a) == 'table' and type(b) == 'table' then
                            local id, channel = ...
                            entry =
                            {
                                withActor = true,
                                source = a,
                                owner = b,
                                id = id,
                                channel = channel,
                                params = { n = math.max(select('#', ...) - 2, 0), select(3, ...) },
                            }
                        else
                            entry =
                            {
                                withActor = false,
                                owner = a,
                                id = b,
                                channel = (...),
                                params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                            }
                        end

                        rec.messages[#rec.messages + 1] = entry
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(entry.id)
                    end,
                }
                return rec, player, owned
            end

            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the content-area factory, the director the
            -- area hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                player.getZone = function()
                    return
                    {
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing.
            local NO_ANSWER = {}

            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getStaticActor = _G.getStaticActor,
                    getWorldMaster = _G.getWorldMaster,
                    sendSignal = _G.sendSignal,
                }
                _G.sendSignal = function(signal)
                    rec.sent[#rec.sent + 1] = signal
                    rec.calls[#rec.calls + 1] = 'sendSignal:' .. tostring(signal)
                end
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { n = select('#', ...), ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getStaticActor = function(name) return { actorName = name } end
                _G.getWorldMaster = function() return rec.worldMaster end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                            rec.privateAreaWarp = { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getStaticActor = saved.getStaticActor
                _G.getWorldMaster = saved.getWorldMaster
                _G.sendSignal = saved.sendSignal
            end

            -- The waiter parks on one signal (both tribes settled) or a pair. The
            -- queue answers each park in order; an entry may set flags first, as
            -- the Parley handler does before its signal. A name the park does not
            -- hold never wakes it, as the engine stashes it. An exhausted queue or
            -- a stashed name moves the Prog off the duty, which ends the loop the
            -- way a fail or an advance does.
            local function installSignalMocks(rec)
                local saved =
                {
                    waitForSignal = _G.waitForSignal,
                    waitForSignalOr = _G.waitForSignalOr,
                    kickEventContinue = _G.kickEventContinue,
                }
                rec.stashed = {}
                local function answer(first, second)
                    local fired = table.remove(rec.signals, 1)
                    if fired == nil then
                        rec.prog = 0
                        return first
                    end

                    local name = fired
                    if type(fired) == 'table' then
                        for _, flag in ipairs(fired.flagNames or {}) do
                            rec.flags[flagBit(flag)] = true
                        end

                        name = fired.name
                    end

                    if name ~= first and name ~= second then
                        rec.stashed[#rec.stashed + 1] = name
                        rec.prog = 0
                        return first
                    end

                    return name
                end
                _G.waitForSignal = function(name)
                    rec.parks[#rec.parks + 1] = { name, kind = 'single', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(name)
                    return answer(name)
                end
                _G.waitForSignalOr = function(first, second)
                    rec.parks[#rec.parks + 1] = { first, second, kind = 'pair', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignalOr:' .. tostring(first) .. '|' .. tostring(second)
                    return answer(first, second)
                end
                _G.kickEventContinue = function(_player, _actor, trigger)
                    rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                end
                return saved
            end

            local function restoreSignalMocks(saved)
                _G.waitForSignal = saved.waitForSignal
                _G.waitForSignalOr = saved.waitForSignalOr
                _G.kickEventContinue = saved.kickEventContinue
            end

            -- The pcall keeps a failure inside a hook from leaking the swapped
            -- globals into the specs that run after this one.
            local function withClient(rec, body)
                local saved = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(saved)
                assert(ok, err)
            end

            -- The declared reward is paid by the transition, so it is recorded
            -- beside the client calls. The payout runs the registered sequel's
            -- onStart, and dispatch reset keeps the registry, so a stand-in
            -- records that call in place of the real Forever Taken.
            local function withRecorders(rec, body)
                local paid = {}
                local savedReward = bahamut.questReward
                bahamut.questReward =
                {
                    grant = function(_player, reward)
                        paid[#paid + 1] = reward
                        rec.calls[#rec.calls + 1] = 'grant'
                    end,
                }
                local savedSequel = bahamut.quest._byQuestId[FOREVER_TAKEN]
                bahamut.quest._byQuestId[FOREVER_TAKEN] =
                {
                    onStart = function(_player, _owned) rec.calls[#rec.calls + 1] = 'sequelStart' end,
                }
                local savedClient = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(savedClient)
                bahamut.quest._byQuestId[FOREVER_TAKEN] = savedSequel
                bahamut.questReward = savedReward
                assert(ok, err)
                return paid
            end

            local function newNpc(classId)
                return { getActorClassId = function() return classId end }
            end

            local function driveHookOn(rec, player, owned, quest, hook, classId)
                withClient(rec, function()
                    quest[hook](player, owned, newNpc(classId))
                end)
                return rec
            end

            local function driveHook(quest, hook, prog, classId, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            -- The director waiter is a coroutine in production; the park mocks
            -- answer it straight through.
            local function runWaiter(quest, rec, player)
                local savedClient = installClientMocks(rec)
                local savedSignals = installSignalMocks(rec)
                local ok, err = pcall(function()
                    quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent')
                end)
                restoreSignalMocks(savedSignals)
                restoreClientMocks(savedClient)
                assert(ok, err)
                return rec
            end

            local function driveWaiter(quest, prog, opts)
                opts = opts or {}
                opts.zoneId = opts.zoneId or EASTERN_THANALAN
                opts.privateArea = opts.privateArea or MESA_CONTENT
                local rec, player = makeDutyFixture(prog, opts)
                return runWaiter(quest, rec, player)
            end

            -- A warping step records endEvent more than once, so an ordered walk
            -- looks past the index it already consumed.
            local function assertCallOrder(rec, order, label)
                local previous = 0
                for _, needle in ipairs(order) do
                    local at = callIndex(rec, needle, previous)
                    assert(at ~= nil,
                        label .. ' must record ' .. needle .. ' in order; calls: '
                        .. table.concat(rec.calls, ','))
                    previous = at
                end
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local function assertDelegated(rec, expected, label)
                assert(#rec.delegated == #expected,
                    label .. ' must delegate {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.delegated, ',') .. '}')
                for index, eventName in ipairs(expected) do
                    assert(rec.delegated[index] == eventName,
                        label .. ' must delegate ' .. eventName .. ' at ' .. index .. ', got '
                        .. tostring(rec.delegated[index]))
                end
            end

            local function messagesWithId(rec, id)
                local found = {}
                for _, message in ipairs(rec.messages) do
                    if message.id == id then
                        found[#found + 1] = message
                    end
                end

                return found
            end

            -- The report and the payout fallback split on the scene flag.
            local function hedynSections(quest)
                local report, fallback
                for _, section in ipairs(quest.sections or {}) do
                    local zoneTable = section[PEASANTS_WARD]
                    if zoneTable ~= nil and zoneTable['Man300_Pw2_Hedyn'] ~= nil then
                        if zoneTable.onFinish ~= nil then
                            report = report or { check = section.check, zone = zoneTable }
                        else
                            fallback = fallback or { check = section.check, zone = zoneTable }
                        end
                    end
                end

                assert(report ~= nil and report.zone.onFinish['pE60'] ~= nil,
                    'the report section owns the pE60 completion')
                assert(fallback ~= nil and fallback.zone['Man300_Pw2_Hedyn'].onTrigger ~= nil,
                    'the fallback section answers a plain Hedyn talk')
                return report, fallback
            end

            -- The report beat: Hedyn's scene, its completion, then the notice
            -- that lands with the adventurer in Gridania.
            local function driveReport(quest, rec, player, owned)
                local report = hedynSections(quest)
                bahamut.quest.clearCompletions(0)
                local paid = withRecorders(rec, function()
                    report.zone['Man300_Pw2_Hedyn'].onTrigger(player, newNpc(bahamut.enpcClass.HEDYN), owned)
                        :perform(player)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    report.zone.onFinish['pE60'](player, nil, owned, 'pE60', 'eventFinish', nil)
                    quest.onNotice(player, owned, nil)
                end)
                bahamut.quest.clearCompletions(0)
                return paid
            end

            local storyBeats =
            {
                {
                    label = 'the Tataru accept',
                    drive = 'onTalk',
                    prog = 0,
                    enpc = bahamut.enpcClass.TATARU,
                    flagNames = { 'OfficeSceneSeen' },
                    zoneId = MERCHANTS_WARD,
                    privateArea = SANDS_AREA,
                    answers = { pEStart = 1 },
                    events = { 'pEStart' },
                    milestone = 'solar:accept',
                    to = 5,
                    journal = 0,
                    order = { 'delegateEvent:pEStart', 'endEvent', 'transition:solar:accept', 'updateENpcs' },
                },
                {
                    label = 'the first Peasants Ward entry',
                    drive = 'wardEntry',
                    prog = 5,
                    zoneId = GRIDANIA_206,
                    events = { 'processEvent010' },
                    milestone = 'ward:enter',
                    to = 10,
                    journal = 10,
                    exit = 'changeZone',
                    landing = WARD_ENTRY,
                    zone = { zoneId = PEASANTS_WARD, area = SANDS_AREA, level = 1 },
                    order =
                    {
                        'delegateEvent:processEvent010',
                        'endEvent',
                        'transition:ward:enter',
                        'updateENpcs',
                        'changeZone',
                    },
                },
                {
                    label = 'the Hedyn briefing',
                    drive = 'onTalk',
                    prog = 10,
                    enpc = bahamut.enpcClass.HEDYN,
                    zoneId = PEASANTS_WARD,
                    privateArea = SANDS_AREA,
                    events = { 'pE20' },
                    milestone = 'consortium:briefed',
                    to = 15,
                    journal = 15,
                    exit = 'warpToPosition',
                    landing = RECEPTION_LANDING,
                    order =
                    {
                        'delegateEvent:pE20',
                        'endEvent',
                        'transition:consortium:briefed',
                        'updateENpcs',
                        'warpToPosition',
                    },
                },
                {
                    label = 'the Drybone pearl read',
                    drive = 'pearl',
                    prog = 15,
                    counters = { [0] = 5 },
                    zoneId = EASTERN_THANALAN,
                    events = {},
                    milestone = 'linkshell:mesa',
                    to = 20,
                    journal = 20,
                    -- Personality 4 reads pack position 4: 532 + 4.
                    order =
                    {
                        'npcLsCustom:536',
                        'endOfNpcLsMsgs',
                        'transition:linkshell:mesa',
                        'updateENpcs',
                        'endEvent',
                    },
                },
                {
                    label = 'the mesa push',
                    drive = 'onPush',
                    prog = 20,
                    enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                    zoneId = EASTERN_THANALAN,
                    answers = { contentsJoinAskInBasaClass = 1 },
                    events = { 'contentsJoinAskInBasaClass', 'pE30' },
                    milestone = 'mesa:duty',
                    to = 25,
                    journal = 25,
                    exit = 'changeZoneContent',
                    landing = MESA_LANDING,
                    spawnType = 16,
                    order =
                    {
                        'delegateEvent:contentsJoinAskInBasaClass',
                        'delegateEvent:pE30',
                        'endEvent',
                        'transition:mesa:duty',
                        'updateENpcs',
                        'createContentArea',
                        'addDirector',
                        'startDirector:false',
                        'setLoginDirector',
                        'kickEvent',
                        'changeZoneContent',
                    },
                },
                {
                    label = 'the Nananoby briefing',
                    drive = 'section',
                    prog = 25,
                    route = 'Man300_Nananoby',
                    enpc = bahamut.enpcClass.NANANOBY,
                    zoneId = EASTERN_THANALAN,
                    privateArea = MESA_CONTENT,
                    events = { 'pE40' },
                    milestone = 'nananoby:briefed',
                    to = 30,
                    journal = 30,
                    order = { 'delegateEvent:pE40', 'endEvent', 'transition:nananoby:briefed', 'updateENpcs' },
                },
                {
                    label = 'the settled tribes',
                    drive = 'waiter',
                    prog = 30,
                    flagNames = { 'AmaljaaSettled', 'IxalSettled' },
                    signals = { SETTLED_SIGNAL },
                    events = { 'questBaseRewardSeting', 'pE50' },
                    milestone = 'tribes:settled',
                    to = 35,
                    journal = 35,
                    exit = 'changeZone',
                    landing = MESA_EXIT,
                    zone = { zoneId = EASTERN_THANALAN, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignal:' .. SETTLED_SIGNAL,
                        'kickEventContinue:noticeEvent',
                        'delegateEvent:pE50',
                        'transition:tribes:settled',
                        'updateENpcs',
                        'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        'endEvent',
                        'contentFinished',
                        'changeZone',
                    },
                },
                {
                    label = 'the Hedyn report',
                    drive = 'report',
                    prog = 35,
                    zoneId = PEASANTS_WARD,
                    privateArea = SANDS_AREA,
                    privateAreaType = 2,
                    events = { 'pE60', 'questBaseRewardSeting', 'sqrwa' },
                    milestone = 'completion:event',
                    to = 36,
                    journal = 35,
                    exit = 'changeZone',
                    landing = ARCHWAY_EXIT,
                    zone = { zoneId = GRIDANIA_206, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:pE60',
                        'setFlag:RewardSceneSeen=true',
                        'endEvent',
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                        'delegateEvent:questBaseRewardSeting',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. TOLL_OF_THE_WARDEN,
                        'endEvent',
                    },
                },
            }

            local function driveStep(quest, step)
                local rec, player, owned = makeDutyFixture(step.prog,
                    {
                        flagNames = step.flagNames,
                        answers = step.answers,
                        zoneId = step.zoneId,
                        privateArea = step.privateArea,
                        privateAreaType = step.privateAreaType,
                        counters = step.counters,
                        signals = step.signals,
                    })
                if step.drive == 'onTalk' or step.drive == 'onPush' then
                    driveHookOn(rec, player, owned, quest, step.drive, step.enpc)
                elseif step.drive == 'wardEntry' then
                    withClient(rec, function() quest.onPeasantsWardEntry(player) end)
                elseif step.drive == 'pearl' then
                    withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, 1) end)
                elseif step.drive == 'section' then
                    local route = bahamut.test.dispatch.npcRoute(quest, step.zoneId, step.route)
                    assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. step.route)
                    withClient(rec, function() route.onTrigger(player, newNpc(step.enpc), owned) end)
                elseif step.drive == 'waiter' then
                    rec.zoneId = EASTERN_THANALAN
                    rec.privateArea = MESA_CONTENT
                    runWaiter(quest, rec, player)
                else
                    rec.paid = driveReport(quest, rec, player, owned)
                end

                return rec
            end

            local exitCalls =
            { 'changeZone', 'changeZoneContent', 'warpToPosition', 'warpToPrivateArea', 'warpToPublicArea' }

            -- Guards every advance at once: the scenes it plays, the milestone,
            -- the Prog and journal pair it writes, and the one exit it takes.
            it('walks every advancing step to its own scenes, milestone and destination', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    local rec = driveStep(quest, step)
                    assertDelegated(rec, step.events, step.label)
                    assert(rec.transition and rec.transition.milestone == step.milestone
                        and rec.transition.prog.from == step.prog
                        and rec.transition.prog.to == step.to
                        and rec.transition.journal.phase == step.journal
                        and rec.transition.cause == 'coroutineComplete',
                        step.label .. ' must record ' .. step.milestone .. ' as Prog ' .. step.prog
                        .. ' -> ' .. step.to .. ' at journal ' .. step.journal)
                    for _, exit in ipairs(exitCalls) do
                        assert(callsContain(rec, exit) == (step.exit == exit),
                            step.label .. ' must leave through ' .. tostring(step.exit) .. ', not ' .. exit)
                    end

                    if step.exit == 'warpToPosition' then
                        assertLanding(rec.warps[1], step.landing, step.label)
                    elseif step.exit == 'changeZoneContent' then
                        assertLanding(rec.contentWarps[1], step.landing, step.label)
                        assert(rec.contentWarps[1].spawnType == step.spawnType,
                            step.label .. ' warps with spawn type ' .. tostring(step.spawnType))
                    elseif step.exit == 'changeZone' then
                        local warp = rec.zoneChange
                        assertLanding(warp, step.landing, step.label)
                        assert(warp.zoneId == step.zone.zoneId and warp.area == step.zone.area
                            and warp.level == step.zone.level and warp.spawnType == 15,
                            step.label .. ' changes zone to ' .. step.zone.zoneId .. ' ' .. tostring(step.zone.area)
                            .. ' level ' .. step.zone.level .. ', got ' .. tostring(warp.zoneId) .. ' '
                            .. tostring(warp.area) .. ' level ' .. tostring(warp.level))
                    end
                end
            end)

            -- Guards the client-sensitive order of each step: the scene before
            -- its end, the record before the refresh, the warp last.
            it('keeps each step in the order its client needs', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    assertCallOrder(driveStep(quest, step), step.order, step.label)
                end
            end)

            -- Guards the mesa launch payload and the scene tuples: the wrong
            -- content name or director strands the duty, and a short tuple
            -- drops the companion from the scenes.
            it('builds the mesa content area and forwards the companion tuples', function()
                local quest = loadDispatchQuest(row)
                local mesa = driveStep(quest, storyBeats[5])
                assert(#mesa.areas == 1 and mesa.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and mesa.areas[1].actor == 'Man30001' and mesa.areas[1].content == MESA_CONTENT
                    and mesa.areas[1].director == 'Quest/QuestDirectorMan30001'
                    and mesa.areas[1].zoneId == EASTERN_THANALAN,
                    'the duty is the Eastern Thanalan simple content area')
                assert(#mesa.kicks == 1 and mesa.kicks[1].trigger == 'noticeEvent' and mesa.kicks[1].flag == true,
                    'the notice kick arms the loading veil')
                local tuple = { COMPANION_NICKNAME, 5, COMPANION_PERSONALITY, 1, bahamut.initialTown.ULDAH }
                local function assertTuple(args, trailing, label)
                    assert(args ~= nil, label .. ' must be delegated')
                    for index, value in ipairs(tuple) do
                        assert(args[index] == value, label .. ' slot ' .. index .. ' should be '
                            .. tostring(value) .. ', got ' .. tostring(args[index]))
                    end

                    assert(args.n == #tuple + (trailing == nil and 0 or 1),
                        label .. ' carries ' .. (#tuple + (trailing == nil and 0 or 1)) .. ' values, got '
                        .. tostring(args.n))
                    if trailing ~= nil then
                        assert(args[#tuple + 1] == trailing, label .. ' ends with ' .. tostring(trailing))
                    end
                end
                -- pE30's trailing false keeps the after-warp fade (man300 pE30).
                assertTuple(mesa.delegateArgs['pE30'], false, 'pE30')
                assertTuple(driveStep(quest, storyBeats[3]).delegateArgs['pE20'], nil, 'pE20')
                assertTuple(driveStep(quest, storyBeats[6]).delegateArgs['pE40'], nil, 'pE40')
                -- cutReplay row 11001506 carries 10 as pE50's sixth value.
                assertTuple(driveStep(quest, storyBeats[7]).delegateArgs['pE50'], 10, 'pE50')
                assertTuple(driveStep(quest, storyBeats[8]).delegateArgs['pE60'], nil, 'pE60')
            end)

            -- Guards the holder grant: Together We Stand runs this on the
            -- resumed notice, so the start milestone rides coroutineComplete.
            it('seeds the holder at Prog 0, journal 5, and arms Minfilia\'s pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onStart(player, owned) end)
                assert(rec.transition and rec.transition.milestone == 'quest:start'
                    and rec.transition.prog.to == 0 and rec.transition.journal.phase == 5
                    and rec.transition.cause == 'coroutineComplete',
                    'onStart records quest:start at Prog 0 with journal 5')
                assertCallOrder(rec,
                    { 'endEvent', 'transition:quest:start', 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE },
                    'onStart')
                assert(PATH_OF_THE_TWELVE == 6, 'the pearl rides the Path of the Twelve linkshell 6')
            end)

            -- Guards the holder nag: Minfilia's row 1 names the companion and
            -- never moves the quest.
            it('rings Minfilia\'s holder nag on the Path pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, 1) end)
                local read = rec.npcLs[1]
                assert(#rec.npcLs == 1 and read.kind == 'displayId' and read.textId == 1
                    and read.channel == bahamut.messageType.NPC_LINKSHELL
                    and read.displayId == bahamut.displayName.MINFILIA
                    and read.params[1] == COMPANION_NICKNAME,
                    'the Prog 0 read is man300 row 1 under Minfilia with the nickname')
                assert(callsContain(rec, 'endOfNpcLsMsgs') and not callsContain(rec, 'readNpcLsMsg'),
                    'the nag is one message with nothing queued behind it')
                assert(rec.transition == nil, 'the nag never advances the quest')
            end)

            local sandsCrowd =
            {
                { enpc = bahamut.enpcClass.SERANELIEN,  briefing = 'processEvent000_3', departure = 'processEvent005_6' },
                { enpc = bahamut.enpcClass.SAHJA_ZHWAN, briefing = 'processEvent000_4', departure = 'processEvent005_5' },
                { enpc = bahamut.enpcClass.NENEKANI,    briefing = 'processEvent000_5', departure = 'processEvent005_4' },
                { enpc = bahamut.enpcClass.GODFREY,     briefing = 'processEvent000_6', departure = 'processEvent005_2' },
                { enpc = bahamut.enpcClass.FENANA,      briefing = 'processEvent000_7', departure = 'processEvent005_3' },
                { enpc = bahamut.enpcClass.NONORU,      briefing = 'processEvent000_8', departure = 'processEvent005_7' },
            }

            local function derive(quest, prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                quest.onStateChange(player, owned)
                return rec
            end

            -- Guards the level gate: below 30 the Sands answers its own
            -- defaults and the archway keeps its ward menu.
            it('leaves the Sands and the archway alone below the level gate', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local icon = bahamut.questIcon

                -- The archway row reads the zone as well, so the derive stands in Ul'dah.
                local below = derive(quest, 0, { level = QUEST_LEVEL - 1, zoneId = bahamut.zone.ULDAH })
                assert(below.talked[enpc.TATARU] == true,
                    'below the gate Tataru still answers a talk, so the topic reselect stays reachable')
                for _, speaker in ipairs(sandsCrowd) do
                    assert(below.talked[speaker.enpc] == false,
                        'below the gate ENpc ' .. speaker.enpc .. ' answers its template')
                end

                assert(below.icons[enpc.OFFICE_WEST_DOOR] == icon.NONE and below.icons[enpc.MARKET_ENTRANCE] == icon.NONE,
                    'below the gate the west door and the archway carry no cue')
                assert(below.pushed[enpc.MARKET_ENTRANCE] == false, 'below the gate the archway keeps its menu')
                for _, door in ipairs({ enpc.OFFICE_WEST_DOOR, enpc.OFFICE_EAST_DOOR, enpc.SANDS_EXIT_DOOR }) do
                    assert(below.pushed[door] == true, 'the three doors stay move rows below the gate')
                end

                local met = derive(quest, 0, { zoneId = bahamut.zone.ULDAH })
                assert(met.icons[enpc.OFFICE_WEST_DOOR] == icon.HIDE and met.icons[enpc.MARKET_ENTRANCE] == icon.HIDE
                    and met.pushed[enpc.MARKET_ENTRANCE] == true,
                    'at the gate the west door and the archway carry the cue')
                local inMarket = derive(quest, 0, { zoneId = 180 })
                assert(inMarket.pushed[enpc.MARKET_ENTRANCE] == false,
                    'the archway class inside the Ul\'dah market keeps its ward menu')
                assert(met.talked[enpc.TATARU] == true, 'at the gate Tataru takes the talk')
                for _, speaker in ipairs(sandsCrowd) do
                    assert(met.talked[speaker.enpc] == true, 'at the gate ENpc ' .. speaker.enpc .. ' talks')
                end
            end)

            -- Guards the dispatcher push gate: the archway's live trigger is its
            -- "in" box, which fires whatever the row sends, so below the gate
            -- the push must fall through to the ward menu template.
            it('hands a below-level archway push to the ward menu, not the quest', function()
                local quest = loadDispatchQuest(row)
                local pushes = {}
                local original = rawget(quest, 'onPush')
                rawset(quest, 'onPush', function(_player, _owned, npc)
                    pushes[#pushes + 1] = npc:getActorClassId()
                end)
                local archway = { getActorClassId = function() return bahamut.enpcClass.MARKET_ENTRANCE end }
                local function push(level)
                    local _rec, player = makeFixture(0, { level = level, zoneId = bahamut.zone.ULDAH })
                    player.getEventType = function() return 2 end
                    return bahamut.questDispatch.tryRouteEvent(player, archway, 'Market_Entrance_Uldah')
                end

                local ok, err = pcall(function()
                    assert(push(QUEST_LEVEL - 1) == false and #pushes == 0,
                        'below level 30 the archway push reaches no quest route')
                    assert(push(QUEST_LEVEL) == true and #pushes == 1
                        and pushes[1] == bahamut.enpcClass.MARKET_ENTRANCE,
                        'at level 30 the archway push routes to the quest')
                end)
                rawset(quest, 'onPush', original)
                assert(ok, err)
            end)

            -- Guards the accept cue: Tataru shows the map only once the Solar
            -- scene has played, and the west door drops its cue at the same flag.
            it('shows Tataru the map cue only after the Solar scene', function()
                local quest = loadDispatchQuest(row)
                local unseen = derive(quest, 0)
                assert(unseen.icons[bahamut.enpcClass.TATARU] == bahamut.questIcon.NONE,
                    'before the Solar scene Tataru carries no cue')
                assert(unseen.icons[bahamut.enpcClass.OFFICE_WEST_DOOR] == bahamut.questIcon.HIDE,
                    'before the Solar scene the west door carries the cue')
                local seen = derive(quest, 0, { flagNames = { 'OfficeSceneSeen' } })
                assert(seen.icons[bahamut.enpcClass.TATARU] == bahamut.questIcon.MAP,
                    'after the Solar scene Tataru carries the map cue')
                assert(seen.icons[bahamut.enpcClass.OFFICE_WEST_DOOR] == bahamut.questIcon.NONE,
                    'after the Solar scene the west door drops its cue, pointing at Tataru instead')
            end)

            -- Guards the once-only Solar scene: replaying it on every push would
            -- trap a holder walking in and out of the office. The first push
            -- flips a pre-briefing level-12 holder into level 11.
            it('plays the Solar scene on the first west door push and walks the rest', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(0,
                    { privateArea = SANDS_AREA, privateAreaType = 12, answers = { eventDoorMoveAsk = 1 } })
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.OFFICE_WEST_DOOR)
                assert(rec.calls[1] == 'eventDoorMoveAsk',
                    'the door asks the move question before the scene, got ' .. tostring(rec.calls[1]))
                assertDelegated(rec, { 'processEvent000' }, 'the first west door push')
                assert(isFlagSet(rec, 'OfficeSceneSeen'), 'the first push records the scene')
                assertCallOrder(rec,
                    {
                        'eventDoorMoveAsk',
                        'delegateEvent:processEvent000',
                        'setFlag:OfficeSceneSeen=true',
                        'endEvent',
                        'updateENpcs',
                        'warpToPrivateArea',
                    },
                    'the first west door push')
                assert(rec.privateAreaWarp ~= nil and rec.privateAreaWarp.area == SANDS_AREA
                    and rec.privateAreaWarp.level == 11 and rec.privateAreaWarp.x == -141.0
                    and rec.privateAreaWarp.y == 1 and rec.privateAreaWarp.z == -160
                    and rec.privateAreaWarp.rot == 1.57,
                    'the first west door push flips the private area to level 11 at the vestibule')

                local mark = #rec.calls
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.OFFICE_WEST_DOOR)
                assert(#rec.delegated == 1, 'a later push delegates nothing')
                local later = callsBetween(rec, mark)
                assert(#later == 3 and later[1] == 'eventDoorMoveAsk' and later[2] == 'endEvent'
                    and later[3] == 'warpToPosition',
                    'a later push only asks, ends its event and walks in; calls: ' .. table.concat(later, ','))
                assertLanding(rec.warps[1], WEST_OFFICE_LANDING, 'the second west door push')
            end)

            -- A Prog 0 holder standing in level 11 with the flag unset walks in
            -- without flipping an area the holder already stands in.
            it('walks a relogged level-11 holder straight to the vestibule', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 0, bahamut.enpcClass.OFFICE_WEST_DOOR,
                    { privateArea = SANDS_AREA, privateAreaType = 11, answers = { eventDoorMoveAsk = 1 } })
                assertDelegated(rec, { 'processEvent000' }, 'the level-11 first push')
                assert(isFlagSet(rec, 'OfficeSceneSeen'), 'the level-11 first push records the scene')
                assertCallOrder(rec,
                    {
                        'eventDoorMoveAsk',
                        'delegateEvent:processEvent000',
                        'setFlag:OfficeSceneSeen=true',
                        'endEvent',
                        'updateENpcs',
                        'warpToPosition',
                    },
                    'the level-11 first push')
                assert(rec.privateAreaWarp == nil, 'a holder already in level 11 never flips area')
                assertLanding(rec.warps[1], { x = -141.0, y = 1, z = -160, rot = 1.57 },
                    'the level-11 first push')
            end)

            it('walks a below-level holder through the west door without the scene', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 0, bahamut.enpcClass.OFFICE_WEST_DOOR,
                    {
                        level = QUEST_LEVEL - 1,
                        privateArea = SANDS_AREA,
                        privateAreaType = 11,
                        answers = { eventDoorMoveAsk = 1 },
                    })
                assert(#rec.delegated == 0 and not isFlagSet(rec, 'OfficeSceneSeen'),
                    'below the gate the push plays no scene')
                assertCallOrder(rec, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'the below-level push')
                assertLanding(rec.warps[1], WEST_OFFICE_LANDING, 'the below-level push')
            end)

            -- A declined ask closes the window where the player stands: no
            -- scene, no flag, no warp, in either private-area copy.
            it('leaves the west door alone on a declined move ask', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 0, bahamut.enpcClass.OFFICE_WEST_DOOR,
                    { privateArea = SANDS_AREA, privateAreaType = 12, answers = { eventDoorMoveAsk = 0 } })
                assert(rec.calls[1] == 'eventDoorMoveAsk' and rec.calls[2] == 'endEvent' and #rec.calls == 2,
                    'a declined ask only asks and ends the event, got ' .. table.concat(rec.calls, ', '))
                assert(#rec.delegated == 0, 'a declined ask never plays the Solar scene')
                assert(not isFlagSet(rec, 'OfficeSceneSeen'), 'a declined ask never records the scene as seen')
                assert(#rec.warps == 0 and rec.privateAreaWarp == nil, 'a declined ask never moves the holder')
            end)

            -- Guards Tataru's Prog 0 routes: her alarm before the Solar scene,
            -- the accept after it, and a decline that stays put.
            it('answers Tataru before the Solar scene and holds on a declined accept', function()
                local quest = loadDispatchQuest(row)
                local early = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.TATARU)
                assertDelegated(early, { 'processEvent000_2' }, 'Tataru before the scene')
                assert(early.transition == nil, 'Tataru\'s alarm moves nothing')

                local declined = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.TATARU,
                    { flagNames = { 'OfficeSceneSeen' }, answers = { pEStart = 2 } })
                assertDelegated(declined, { 'pEStart' }, 'the declined accept')
                assert(declined.transition == nil, 'a decline leaves the holder at Prog 0')
                assert(callsContain(declined, 'endEvent'), 'a decline still closes the window')
                for _, exit in ipairs(exitCalls) do
                    assert(not callsContain(declined, exit), 'a decline moves no one')
                end
            end)

            -- Below the gate, talk stays true so the topic reselect stays
            -- reachable, but onTalk itself gives Man300 nothing there.
            it('gives a below-level Tataru talk nothing from Man300', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onTalk', 0, bahamut.enpcClass.TATARU, { level = QUEST_LEVEL - 1 })
                assert(#rec.delegated == 0, 'below the gate Man300 delegates nothing at Tataru')
                assert(rec.transition == nil, 'below the gate the talk moves nothing')
                assert(callsContain(rec, 'endEvent'), 'below the gate the talk still closes its window')
            end)

            -- Guards the speaker binding: each crowd line belongs to one speaker at one phase.
            it('answers the Sands crowd with its briefing and its departure lines', function()
                local quest = loadDispatchQuest(row)
                for _, speaker in ipairs(sandsCrowd) do
                    local briefing = driveHook(quest, 'onTalk', 0, speaker.enpc)
                    assertDelegated(briefing, { speaker.briefing }, 'ENpc ' .. speaker.enpc .. ' at Prog 0')
                    local departure = driveHook(quest, 'onTalk', 5, speaker.enpc)
                    assertDelegated(departure, { speaker.departure }, 'ENpc ' .. speaker.enpc .. ' at Prog 5')
                    assert(briefing.transition == nil and departure.transition == nil, 'crowd lines move nothing')
                end
            end)

            it('gives Tataru the companion topic at Prog 5', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onTalk', 5, bahamut.enpcClass.TATARU)
                assertDelegated(rec, { 'processEvent005_8' }, 'Tataru at Prog 5')
                local args = rec.delegateArgs['processEvent005_8']
                assert(args.n == 2 and args[1] == COMPANION_NICKNAME and args[2] == COMPANION_PERSONALITY,
                    '005_8 carries the nickname then the personality')
            end)

            -- Guards the archway split: before the briefing it drops the holder
            -- into the pre-briefing level-12 copy; after the flag, or once
            -- accepted, it goes straight to the level-11 copy.
            it('pushes the Ul\'dah archway into the level-12 or level-11 Waking Sands', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { prog = 0, opts = {}, level = 12, label = 'Prog 0 before the briefing' },
                    {
                        prog = 0,
                        opts = { flagNames = { 'OfficeSceneSeen' } },
                        level = 11,
                        label = 'Prog 0 after the briefing',
                    },
                    { prog = 5, opts = {}, level = 11, label = 'Prog 5' },
                }
                for _, case in ipairs(cases) do
                    case.opts.zoneId = bahamut.zone.ULDAH
                    local rec = driveHook(quest, 'onPush', case.prog, bahamut.enpcClass.MARKET_ENTRANCE, case.opts)
                    local warp = rec.zoneChange
                    assert(warp ~= nil and warp.zoneId == MERCHANTS_WARD and warp.area == SANDS_AREA
                        and warp.level == case.level and warp.spawnType == 15,
                        case.label .. ' pushes the archway into level ' .. case.level
                        .. ', got ' .. tostring(warp and warp.level))
                    assertLanding(warp, SANDS_ENTRY, 'the archway push at ' .. case.label)
                    assertCallOrder(rec, { 'endEvent', 'changeZone' }, 'the archway push')
                end
            end)

            -- Guards the ward menu option: offered from the accept on, and to a finisher.
            it('offers the Peasants Ward from the accept onward and to a finisher', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { opts = {}, prog = 0,  offered = false, label = 'a holder before the accept' },
                    { opts = {}, prog = 5,  offered = true,  label = 'Prog 5' },
                    { opts = {}, prog = 20, offered = true,  label = 'Prog 20' },
                    {
                        opts = { holds = false, completedQuests = { [TOLL_OF_THE_WARDEN] = true } },
                        prog = 0,
                        offered = true,
                        label = 'a finisher',
                    },
                    { opts = { holds = false }, prog = 0, offered = false, label = 'a stranger' },
                }
                for _, case in ipairs(cases) do
                    local _, player = makeFixture(case.prog, case.opts)
                    assert(quest.isPeasantsWardOffered(player) == case.offered,
                        case.label .. ' is ' .. (case.offered and '' or 'not ') .. 'offered the ward')
                end
            end)

            -- Guards the later entries: no second scene, and the report copy from Prog 35.
            it('re-enters the ward without a scene, into the report copy from Prog 35', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { prog = 20, opts = {}, level = 1, label = 'Prog 20' },
                    { prog = 35, opts = {}, level = 2, label = 'Prog 35' },
                    {
                        prog = 0,
                        opts = { holds = false, completedQuests = { [TOLL_OF_THE_WARDEN] = true } },
                        level = 2,
                        label = 'a finisher',
                    },
                }
                for _, case in ipairs(cases) do
                    case.opts.zoneId = GRIDANIA_206
                    local rec, player = makeDutyFixture(case.prog, case.opts)
                    local entered
                    withClient(rec, function() entered = quest.onPeasantsWardEntry(player) end)
                    assert(entered == true, case.label .. ' owns the entry')
                    assert(#rec.delegated == 0 and rec.transition == nil, case.label .. ' plays and records nothing')
                    local warp = rec.zoneChange
                    assert(warp ~= nil and warp.zoneId == PEASANTS_WARD and warp.area == SANDS_AREA
                        and warp.level == case.level and warp.spawnType == 15,
                        case.label .. ' enters level ' .. case.level .. ', got ' .. tostring(warp and warp.level))
                    assertLanding(warp, WARD_ENTRY, case.label)
                end

                local early, earlyPlayer = makeDutyFixture(0, { zoneId = GRIDANIA_206 })
                local entered
                withClient(early, function() entered = quest.onPeasantsWardEntry(earlyPlayer) end)
                assert(entered == false and early.zoneChange == nil, 'a holder before the accept is not taken in')
            end)

            local wardArrival =
            {
                [bahamut.enpcClass.MEMEZOFU] = 'processEvent010_2',
                [bahamut.enpcClass.YOYOKA] = 'processEvent010_3',
                [bahamut.enpcClass.CENMIN] = 'processEvent010_4',
                [bahamut.enpcClass.CLIAUX] = 'processEvent010_5',
                [bahamut.enpcClass.MAUCOLYN] = 'processEvent010_6',
            }
            local wardBriefed =
            {
                [bahamut.enpcClass.MEMEZOFU] = 'processEvent010_2',
                [bahamut.enpcClass.YOYOKA] = 'processEvent010_3',
                [bahamut.enpcClass.CENMIN] = 'processEvent010_4',
                [bahamut.enpcClass.CLIAUX] = 'processEvent010_5',
                [bahamut.enpcClass.MAUCOLYN] = 'processEvent010_6',
                [bahamut.enpcClass.DILUXIO] = 'processEvent020_3',
                [bahamut.enpcClass.LANXIO] = 'processEvent020_4',
                [bahamut.enpcClass.NYXIA] = 'processEvent020_5',
                [bahamut.enpcClass.GONAXIA] = 'processEvent020_6',
                [bahamut.enpcClass.ZEXIA] = 'processEvent020_7',
                [bahamut.enpcClass.PANNIXIA] = 'processEvent020_8',
                [bahamut.enpcClass.DAXIA] = 'processEvent020_9',
            }
            local wardReport =
            {
                [bahamut.enpcClass.NANANOBY] = 'processEvent050_2',
                [bahamut.enpcClass.MEMEZOFU] = 'processEvent050_3',
                [bahamut.enpcClass.YOYOKA] = 'processEvent050_4',
                [bahamut.enpcClass.CENMIN] = 'processEvent050_5',
                [bahamut.enpcClass.CLIAUX] = 'processEvent050_6',
                [bahamut.enpcClass.MAUCOLYN] = 'processEvent050_7',
                [bahamut.enpcClass.DILUXIO] = 'processEvent050_8',
                [bahamut.enpcClass.LANXIO] = 'processEvent050_9',
                [bahamut.enpcClass.NYXIA] = 'processEvent050_10',
                [bahamut.enpcClass.GONAXIA] = 'processEvent050_11',
                [bahamut.enpcClass.ZEXIA] = 'processEvent050_12',
                [bahamut.enpcClass.PANNIXIA] = 'processEvent050_13',
                [bahamut.enpcClass.DAXIA] = 'processEvent050_14',
            }

            -- Guards the ward crowd, keyed by journal phase: a failed duty keeps
            -- Prog 25 or 30 at journal 20, and the crowd keeps its journal 20 lines.
            it('answers the ward crowd by journal phase, after a fail too', function()
                local quest = loadDispatchQuest(row)
                local silentAlways = { SHANGA_MESHANGA_CLASS_ID, TROXIA_CLASS_ID }
                local cases =
                {
                    { prog = 10, phase = 10, lines = wardArrival },
                    { prog = 15, phase = 15, lines = wardBriefed },
                    { prog = 20, phase = 20, lines = wardBriefed },
                    { prog = 35, phase = 35, lines = wardReport },
                    { prog = 25, phase = 20, lines = wardBriefed },
                    { prog = 30, phase = 20, lines = wardBriefed },
                }
                local everyone = {}
                for classId in pairs(wardReport) do
                    everyone[#everyone + 1] = classId
                end

                for _, classId in ipairs(silentAlways) do
                    everyone[#everyone + 1] = classId
                end

                for _, case in ipairs(cases) do
                    for _, classId in ipairs(everyone) do
                        local label = 'ENpc ' .. classId .. ' at Prog ' .. case.prog .. ', journal ' .. case.phase
                        local rec = driveHook(quest, 'onTalk', case.prog, classId,
                            { phase = case.phase, zoneId = PEASANTS_WARD, privateArea = SANDS_AREA })
                        local expected = case.lines[classId]
                        assertDelegated(rec, expected and { expected } or {}, label)
                        assert(rec.transition == nil and callsContain(rec, 'endEvent'),
                            label .. ' moves nothing and closes its window')
                    end
                end
            end)

            -- Guards Hedyn's follow-up, the speaker retail tags (3h17MbkTAPA 00:06:35): 020_2 once
            -- at journal 15, 022_1 on repeats and from journal 20, pE20 never again.
            it('follows Hedyn\'s briefing up once and repeats the short form', function()
                local quest = loadDispatchQuest(row)
                local HEDYN = bahamut.enpcClass.HEDYN
                local rec, player, owned = makeDutyFixture(15, { zoneId = PEASANTS_WARD })
                driveHookOn(rec, player, owned, quest, 'onTalk', HEDYN)
                assert(rec.delegated[1] == 'processEvent020_2' and isFlagSet(rec, 'HedynFollowUpSeen'),
                    'the first talk at journal 15 plays 020_2 and records it')
                driveHookOn(rec, player, owned, quest, 'onTalk', HEDYN)
                assert(rec.delegated[2] == 'processEvent022_1', 'a repeat at journal 15 plays 022_1')
                rec.prog, rec.phase = 20, 20
                driveHookOn(rec, player, owned, quest, 'onTalk', HEDYN)
                assert(rec.delegated[3] == 'processEvent022_1' and #rec.delegated == 3, 'journal 20 plays 022_1')
                assert(rec.transition == nil, 'the follow-up never moves the quest')

                local fresh = driveHook(quest, 'onTalk', 20, HEDYN, { zoneId = PEASANTS_WARD })
                assertDelegated(fresh, { 'processEvent022_1' }, 'a first talk at journal 20')
                assert(not isFlagSet(fresh, 'HedynFollowUpSeen'), 'a first talk at journal 20 records nothing')

                local failed = driveHook(quest, 'onTalk', 25, HEDYN, { phase = 20, zoneId = PEASANTS_WARD })
                assertDelegated(failed, { 'processEvent022_1' }, 'a talk after a failed duty')
                assert(failed.transition == nil, 'a talk after a failed duty moves nothing')
            end)

            -- Guards the ward doors: the exit at every journal phase, the office
            -- doors wherever the ward is the stage.
            it('arms the ward exit at every phase and the office doors in the ward phases', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local icon = bahamut.questIcon
                for _, case in ipairs(
                    {
                        { prog = 10, phase = 10, offices = true },
                        { prog = 15, phase = 15, offices = true },
                        { prog = 20, phase = 20, offices = true },
                        { prog = 25, phase = 25, offices = false },
                        { prog = 30, phase = 30, offices = false },
                        { prog = 35, phase = 35, offices = true },
                    }) do
                    local rec = derive(quest, case.prog, { phase = case.phase })
                    local label = 'journal ' .. case.phase
                    assert(rec.icons[enpc.SANDS_EXIT_DOOR] == icon.NONE and rec.pushed[enpc.SANDS_EXIT_DOOR] == true
                        and rec.talked[enpc.SANDS_EXIT_DOOR] == false,
                        label .. ' arms the exit as a NONE push row')
                    for _, door in ipairs({ enpc.OFFICE_WEST_DOOR, enpc.OFFICE_EAST_DOOR }) do
                        if case.offices then
                            assert(rec.icons[door] == icon.NONE and rec.pushed[door] == true,
                                label .. ' arms office door ' .. door .. ' as a NONE push row')
                        else
                            assert(rec.icons[door] == nil, label .. ' declares no office door ' .. door)
                        end
                    end
                end

                local briefing = derive(quest, 25)
                assert(briefing.icons[enpc.NANANOBY] == icon.HIDE, 'journal 25 cues Nananoby')
                local settling = derive(quest, 30)
                assert(settling.icons[enpc.NANANOBY] == nil, 'journal 30 leaves Nananoby\'s cue for the refresh to clear')
            end)

            -- Guards the exit branch: the ward copy leaves by the Gridania
            -- archway, the Sands copy by the Ul'dah street.
            it('sends the ward exit to Gridania and the Sands exit to Ul\'dah', function()
                local quest = loadDispatchQuest(row)
                local askAnswers = { eventDoorMoveAsk = 1 }
                for _, prog in ipairs({ 10, 35 }) do
                    local rec = driveHook(quest, 'onPush', prog, bahamut.enpcClass.SANDS_EXIT_DOOR,
                        { zoneId = PEASANTS_WARD, privateArea = SANDS_AREA, answers = askAnswers })
                    local warp = rec.zoneChange
                    assert(warp ~= nil and warp.zoneId == GRIDANIA_206 and warp.area == nil and warp.level == 0
                        and warp.spawnType == 15,
                        'the ward exit at Prog ' .. prog .. ' leaves for public Gridania')
                    assertLanding(warp, ARCHWAY_EXIT, 'the ward exit at Prog ' .. prog)
                    assertCallOrder(rec, { 'eventDoorMoveAsk', 'endEvent', 'changeZone' }, 'the ward exit')
                end

                local sands = driveHook(quest, 'onPush', 5, bahamut.enpcClass.SANDS_EXIT_DOOR,
                    { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, answers = askAnswers })
                assert(sands.zoneChange ~= nil and sands.zoneChange.zoneId == bahamut.zone.ULDAH
                    and sands.zoneChange.area == nil,
                    'the Sands exit leaves for public Ul\'dah')
                assertLanding(sands.zoneChange, ULDAH_LANDING, 'the Sands exit')

                local declined = driveHook(quest, 'onPush', 5, bahamut.enpcClass.SANDS_EXIT_DOOR,
                    { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, answers = { eventDoorMoveAsk = 0 } })
                assert(declined.zoneChange == nil, 'a declined exit ask never moves the holder')
                assert(declined.calls[1] == 'eventDoorMoveAsk' and declined.calls[2] == 'endEvent'
                    and #declined.calls == 2,
                    'a declined exit ask only asks and ends the event')
            end)

            -- Guards the ward office doors: they only cross the wall, never the Solar scene.
            it('walks the ward office doors across the office wall', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(15,
                    { zoneId = PEASANTS_WARD, privateArea = SANDS_AREA, answers = { eventDoorMoveAsk = 1 } })
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.OFFICE_WEST_DOOR)
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.OFFICE_EAST_DOOR)
                assert(#rec.delegated == 0 and not isFlagSet(rec, 'OfficeSceneSeen'),
                    'the ward doors play no scene and record nothing')
                assert(#rec.calls == 6 and rec.calls[1] == 'eventDoorMoveAsk' and rec.calls[2] == 'endEvent'
                    and rec.calls[3] == 'warpToPosition' and rec.calls[4] == 'eventDoorMoveAsk'
                    and rec.calls[5] == 'endEvent' and rec.calls[6] == 'warpToPosition',
                    'each door asks, ends its event and warps; calls: ' .. table.concat(rec.calls, ','))
                assertLanding(rec.warps[1], WARD_WEST_OFFICE_LANDING, 'the ward west door')
                assertLanding(rec.warps[2], EAST_OFFICE_LANDING, 'the ward east door')
            end)

            -- Guards the Drybone push: counter 0 turns the journal to row 266 and
            -- rings the pearl without spending a milestone, and only once.
            it('rings the Drybone pearl once and holds the Prog at 15', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(15, { zoneId = EASTERN_THANALAN })
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.DRYBONE_PEARL_TRIGGER)
                assert(rec.counters[0] == 5, 'the push sets counter 0 to 5')
                assert(#rec.calls == 5 and rec.calls[1] == 'setCounter:0=5'
                    and rec.calls[2] == 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE and rec.calls[3] == 'nextPhase:15'
                    and rec.calls[4] == 'endEvent' and rec.calls[5] == 'updateENpcs',
                    'the push sets the counter, rings the pearl, rewrites journal 15; calls: '
                    .. table.concat(rec.calls, ','))
                assert(rec.transition == nil and #rec.delegated == 0, 'the push spends no milestone')

                local mark = #rec.calls
                driveHookOn(rec, player, owned, quest, 'onPush', bahamut.enpcClass.DRYBONE_PEARL_TRIGGER)
                local again = callsBetween(rec, mark)
                assert(#again == 2 and again[1] == 'endEvent' and again[2] == 'updateENpcs',
                    'a second push changes nothing; calls: ' .. table.concat(again, ','))
            end)

            -- Guards the pack arithmetic: 532 + position, with the retail swap of
            -- positions 7 and 8 (UH2BGX1SBds 00:07:57.080, pwZtrzwEMVY 00:03:44.767).
            it('reads the Drybone pack row for every personality', function()
                local quest = loadDispatchQuest(row)
                local expected = { 533, 534, 535, 536, 537, 538, 540, 539, 541 }
                for personality, textId in ipairs(expected) do
                    local rec, player, owned = makeFixture(15,
                        {
                            counters = { [0] = 5 },
                            companion =
                            {
                                actorClassId = COMPANION_CLASS_ID,
                                skin = 5,
                                personality = personality,
                                coordinate = 1,
                                nickname = COMPANION_NICKNAME,
                            },
                        })
                    withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, 1) end)
                    local read = rec.npcLs[1]
                    assert(#rec.npcLs == 1 and read.kind == 'customSender' and read.textId == textId
                        and read.sender == COMPANION_NICKNAME
                        and read.channel == bahamut.messageType.NPC_LINKSHELL,
                        'personality ' .. personality .. ' reads row ' .. textId .. ', got ' .. tostring(read and read.textId))
                    assert(rec.transition and rec.transition.milestone == 'linkshell:mesa'
                        and rec.transition.prog.to == 20,
                        'personality ' .. personality .. ' advances to 20')
                end

                local waiting, waitingPlayer, waitingOwned = makeFixture(15)
                withClient(waiting, function() quest.onNpcLS(waitingPlayer, waitingOwned, PATH_OF_THE_TWELVE, 1) end)
                assert(#waiting.npcLs == 0 and waiting.transition == nil,
                    'before the camp the pearl reads nothing and moves nothing')
            end)

            -- Guards the marker set against data/journal_markers.yaml.
            it('marks one destination per journal phase', function()
                local quest = loadDispatchQuest(row)
                local function markers(prog, opts)
                    local _, player, owned = makeFixture(prog, opts)
                    return { quest.getJournalMarkers(player, owned) }
                end
                local cases =
                {
                    -- The client ships no 110015 holder row, so these are the
                    -- sibling quests' full-map pins reused by zone and by flag.
                    {
                        prog = 0,
                        opts = { zoneId = bahamut.zone.ULDAH },
                        expected = { 11001407 },
                        label = 'journal 5 outside the Sands',
                    },
                    { prog = 0,  expected = { 11001301 },           label = 'journal 5 in the Sands before the scene' },
                    {
                        prog = 0,
                        opts = { flagNames = { 'OfficeSceneSeen' } },
                        expected = { 11001303 },
                        label = 'journal 5 in the Sands after the scene',
                    },
                    {
                        prog = 0,
                        opts = { level = QUEST_LEVEL - 1 },
                        expected = {},
                        label = 'journal 5 below the level gate',
                    },
                    { prog = 5,  expected = { 11001501 },           label = 'journal 0' },
                    { prog = 10, expected = { 11001502 },           label = 'journal 10' },
                    { prog = 15, expected = { 11001503 },           label = 'journal 15 before the pearl' },
                    { prog = 15, opts = { counters = { [0] = 5 } }, expected = {},                                    label = 'journal 15 after the pearl' },
                    { prog = 20, expected = { 11001505 },           label = 'journal 20' },
                    { prog = 25, expected = { 11001506 },           label = 'journal 25' },
                    { prog = 30, expected = {},                     label = 'journal 30' },
                    { prog = 35, expected = { 11001507 },           label = 'journal 35' },
                }
                for _, case in ipairs(cases) do
                    local got = markers(case.prog, case.opts)
                    assert(#got == #case.expected and got[1] == case.expected[1],
                        case.label .. ' marks ' .. tostring(case.expected[1]) .. ', got ' .. tostring(got[1])
                        .. ' of ' .. #got)
                end
            end)

            -- Guards the shared trigger class: 1090178 also spawns in the
            -- Gridania guild, so only the zone keeps a city push from the duty.
            it('ignores the shared trigger class outside Eastern Thanalan', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 20, bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                    { zoneId = bahamut.zone.GRIDANIA, answers = { contentsJoinAskInBasaClass = 1 } })
                assert(#rec.delegated == 0 and #rec.areas == 0, 'the Gridania trigger opens nothing')
                assertCallOrder(rec, { 'endEvent', 'updateENpcs' }, 'the Gridania trigger')
            end)

            it('leaves the holder at the mesa on a declined ask', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 20, bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                    { zoneId = EASTERN_THANALAN, answers = { contentsJoinAskInBasaClass = 2 } })
                assertDelegated(rec, { 'contentsJoinAskInBasaClass' }, 'the declined ask')
                assert(rec.transition == nil and #rec.areas == 0 and #rec.contentWarps == 0,
                    'a declined ask builds nothing')
            end)

            -- Guards the retry: the spent milestone never replays,
            -- the cave-mouth scene is skipped, and the journal write restores the row.
            it('re-enters the mesa after a fail with the journal restored and no scene', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 25, 30 }) do
                    local rec = driveHook(quest, 'onPush', prog, bahamut.enpcClass.CNJ_GUILD_TRIGGER,
                        {
                            phase = 20,
                            zoneId = EASTERN_THANALAN,
                            applied = { ['mesa:duty'] = true },
                            answers = { contentsJoinAskInBasaClass = 1 },
                        })
                    local label = 'the retry at Prog ' .. prog
                    assertDelegated(rec, { 'contentsJoinAskInBasaClass' }, label)
                    assert(rec.transition == nil, label .. ' records no transition')
                    assertCallOrder(rec,
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'endEvent',
                            'nextPhase:' .. prog,
                            'createContentArea',
                            'addDirector',
                            'startDirector:false',
                            'setLoginDirector',
                            'kickEvent',
                            'changeZoneContent',
                        }, label)
                    assertLanding(rec.contentWarps[1], MESA_LANDING, label)
                end
            end)

            -- Guards the briefing on landing: after the veil the waiter plays man30040 and marks it
            -- seen but moves no phase, since a wake that parks again cannot advance; the content tick
            -- owns the move. It then parks on the settle pair.
            it('lifts the veil, plays the briefing and parks on the settle pair at Prog 25', function()
                local quest = loadDispatchQuest(row)
                local rec = driveWaiter(quest, 25)
                assert(callIndex(rec, 'delegateEvent:questBaseRewardSeting') == 1, 'the veil lift comes first')
                assertCallOrder(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'delegateEvent:pE40',
                        'setFlag:BriefingSeen=true',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignalOr:' .. SETTLED_SIGNAL .. '|parley:won',
                    }, 'the Prog 25 waiter')
                assert(#rec.parks == 1 and rec.parks[1].kind == 'pair' and rec.parks[1][1] == SETTLED_SIGNAL
                    and rec.parks[1][2] == 'parley:won' and rec.parks[1].prog == 25,
                    'the Prog 25 park pairs the settle signal with the Parley win')
                assertDelegated(rec, { 'questBaseRewardSeting', 'pE40' }, 'the Prog 25 waiter')
                local args = rec.delegateArgs.pE40
                assert(args.n == 5 and args[1] == COMPANION_NICKNAME and args[3] == COMPANION_PERSONALITY,
                    'pE40 carries the companion tuple')
                assert(isFlagSet(rec, 'BriefingSeen'), 'the waiter marks the briefing seen')
                assert(rec.transition == nil and rec.phase == 25, 'the Prog 25 waiter moves no phase')
            end)

            -- Guards the companion's mesa talk: it answers with its man30040 pack line by
            -- personality position, with retail's 7/8 swap, and moves nothing.
            it('answers a talk to the companion with its pack line', function()
                local quest = loadDispatchQuest(row)
                local route = bahamut.test.dispatch.npcRoute(quest, EASTERN_THANALAN, 'Path_Companion')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes pathcompanion')
                local packBase = bahamut.questText.tollOfTheWarden.DOES_APPEAR_EITHER_SIDE_WILLING
                for _, case in ipairs(
                    {
                        { prog = 25, personality = 3, textId = packBase + 2 },
                        { prog = 30, personality = 7, textId = packBase + 7 },
                        { prog = 30, personality = 8, textId = packBase + 6 },
                    }) do
                    local rec, player, owned = makeDutyFixture(case.prog,
                        { zoneId = EASTERN_THANALAN, privateArea = MESA_CONTENT })
                    rec.companion.personality = case.personality
                    local npc = newNpc(bahamut.bnpcClass.PATH_COMPANION)
                    withClient(rec, function()
                        route.onTrigger(player, npc, owned)
                    end)
                    assert(#rec.messages == 1 and rec.messages[1].owner == npc and rec.messages[1].id == case.textId,
                        'personality ' .. case.personality .. ' at Prog ' .. case.prog .. ' reads row '
                        .. case.textId .. ', got ' .. tostring(rec.messages[1] and rec.messages[1].id))
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'the companion talk plays no scene and moves nothing')
                    assertCallOrder(rec, { 'endEvent' }, 'the companion talk')
                end
            end)

            -- Guards the talk's split: before the landing scene was seen the talk plays it and
            -- advances as a fallback; once seen, or at Prog 30, he repeats the instruction.
            it('falls back to the briefing in Nananoby\'s talk and otherwise repeats the instruction', function()
                local quest = loadDispatchQuest(row)
                local route = bahamut.test.dispatch.npcRoute(quest, EASTERN_THANALAN, 'Man300_Nananoby')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes Man300_Nananoby')
                local function talk(prog, flagNames)
                    local rec, player, owned = makeDutyFixture(prog,
                        { zoneId = EASTERN_THANALAN, privateArea = MESA_CONTENT, flagNames = flagNames })
                    withClient(rec, function()
                        route.onTrigger(player, newNpc(bahamut.enpcClass.NANANOBY), owned)
                    end)
                    return rec
                end

                local fallback = talk(25)
                assert(#fallback.sent == 0, 'the fallback raises no signal; calls: ' .. table.concat(fallback.calls, ','))
                assertDelegated(fallback, { 'pE40' }, 'the Prog 25 talk before the scene')
                assert(fallback.transition ~= nil and fallback.transition.milestone == 'nananoby:briefed'
                    and fallback.prog == 30 and fallback.phase == 30,
                    'the fallback talk moves the Prog and journal to 30')

                for _, case in ipairs(
                    {
                        { prog = 25, flagNames = { 'BriefingSeen' }, label = 'the Prog 25 talk after the scene' },
                        { prog = 30, flagNames = { 'BriefingSeen' }, label = 'the Prog 30 talk' },
                        { prog = 30, flagNames = {},                 label = 'the Prog 30 talk after a fallback' },
                    }) do
                    local repeated = talk(case.prog, case.flagNames)
                    assertDelegated(repeated, { 'processEvent040_2' }, case.label)
                    assert(repeated.transition == nil and repeated.prog == case.prog, case.label .. ' moves no phase')
                    assert(repeated.calls[#repeated.calls] == 'endEvent', case.label .. ' closes its window')
                end
            end)

            -- Guards a Parley win's wake: NegotiationCommand raises one name for a win over either
            -- shaman, so the first win wakes the waiter whichever tribe it settles, and the wake only
            -- refreshes the ENpcs before parking again.
            it('wakes on a Parley win over either tribe and re-parks', function()
                local quest = loadDispatchQuest(row)
                local pair = 'waitForSignalOr:' .. SETTLED_SIGNAL .. '|parley:won'
                for _, case in ipairs(
                    {
                        { flag = 'AmaljaaSettled', label = 'an Amalj\'aa-first win' },
                        { flag = 'IxalSettled',    label = 'an Ixal-first win' },
                    }) do
                    local rec = driveWaiter(quest, 30,
                        { signals = { { name = 'parley:won', flagNames = { case.flag } } } })
                    assert(#rec.stashed == 0, case.label .. ' finds its name in the park')
                    local first = callIndex(rec, pair)
                    local second = first and callIndex(rec, pair, first)
                    assert(first and second,
                        case.label .. ' wakes the waiter, which parks on the pair again; calls: '
                        .. table.concat(rec.calls, ','))
                    local wake = callsBetween(rec, first, second)
                    assert(#wake == 1 and wake[1] == 'updateENpcs',
                        case.label .. ' only refreshes the ENpcs; calls: ' .. table.concat(wake, ','))
                    assertDelegated(rec, { 'questBaseRewardSeting' }, case.label)
                    assert(rec.transition == nil, case.label .. ' moves no phase')
                end
            end)

            -- Guards the park: while either tribe is open it holds the settle signal and the one
            -- Parley win name, and with both settled the settle signal alone.
            it('pairs the settle signal with the Parley win while a tribe is open', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { flagNames = {},                                  second = 'parley:won' },
                        { flagNames = { 'AmaljaaSettled' },                second = 'parley:won' },
                        { flagNames = { 'IxalSettled' },                   second = 'parley:won' },
                        { flagNames = { 'AmaljaaSettled', 'IxalSettled' }, second = nil },
                    }) do
                    local rec = driveWaiter(quest, 30, { flagNames = case.flagNames })
                    local park = rec.parks[1]
                    local label = 'settled {' .. table.concat(case.flagNames, ',') .. '}'
                    assert(park ~= nil and park[1] == SETTLED_SIGNAL and park[2] == case.second
                        and park.kind == (case.second and 'pair' or 'single'),
                        label .. ' parks on the settle signal and ' .. tostring(case.second))
                end
            end)

            -- Guards the retail clock (6OEydPWGAUo 00:00:40 unbound, 00:03:50 won): an expired
            -- clock already sent the unbind line, so the completion does not send a second one.
            it('completes the duty with the unbind line unless the clock already sent it', function()
                local quest = loadDispatchQuest(row)
                local expiredVar = 'Quest[' .. TOLL_OF_THE_WARDEN .. ']DutyExpired'
                local unbound = 'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY
                local expired = driveWaiter(quest, 30,
                    {
                        flagNames = { 'AmaljaaSettled', 'IxalSettled' },
                        signals = { SETTLED_SIGNAL },
                        vars = { [expiredVar] = 1 },
                    })
                assert(not callsContain(expired, unbound), 'an expired clock sends no second unbind line')
                assertCallOrder(expired,
                    {
                        'delegateEvent:pE50',
                        'transition:tribes:settled',
                        'updateENpcs',
                        'endEvent',
                        'contentFinished',
                        'changeZone',
                    }, 'the completion after expiry')

                local live = driveWaiter(quest, 30,
                    {
                        flagNames = { 'AmaljaaSettled', 'IxalSettled' },
                        signals = { SETTLED_SIGNAL },
                        vars = { [expiredVar] = 0 },
                    })
                assertCallOrder(live,
                    {
                        'delegateEvent:pE50',
                        'transition:tribes:settled',
                        'updateENpcs',
                        unbound,
                        'endEvent',
                        'contentFinished',
                        'changeZone',
                    }, 'the completion in time')
                local line = messagesWithId(live, bahamut.gameMessage.UNBOUND_FROM_DUTY)[1]
                assert(line.owner == live.worldMaster and line.channel == bahamut.messageType.SYSTEM
                    and line.params.n == 0,
                    'the unbind line is a plain system line')
            end)

            local function shamanTalk(quest, rec, player, owned, key, classId)
                local route = bahamut.test.dispatch.npcRoute(quest, EASTERN_THANALAN, key)
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. key)
                local npc = newNpc(classId)
                withClient(rec, function() route.onTrigger(player, npc, owned) end)
                return npc
            end

            -- Guards the unlock (3l4jUBMLSxE 00:08:30, Y_rJ4M19Bds 00:12:40): 51034 per tribe on
            -- its first talk, 51050 after the first unlock of the run and as the reminder.
            it('unlocks Parley with each shaman on the first talk at Prog 30', function()
                local quest = loadDispatchQuest(row)
                local amaljaaClass = bahamut.enpcClass.ABLE_BODIED_AMALJAA
                local ixalClass = bahamut.enpcClass.LOYAL_IXAL
                local rec, player, owned =
                    makeDutyFixture(30, { zoneId = EASTERN_THANALAN, privateArea = MESA_CONTENT })

                local function assertPlain(message, id, first, second, label)
                    assert(message ~= nil and message.id == id and not message.withActor
                        and message.owner == rec.worldMaster and message.channel == bahamut.messageType.SYSTEM
                        and message.params[1] == first and message.params[2] == second,
                        label .. ' is ' .. id .. ' (' .. tostring(first) .. ', ' .. tostring(second) .. '), got '
                        .. tostring(message and message.id) .. ' (' .. tostring(message and message.params[1])
                        .. ', ' .. tostring(message and message.params[2]) .. ')')
                end

                shamanTalk(quest, rec, player, owned, 'Man300_Able_Bodied_Amaljaa', amaljaaClass)
                assert(#rec.messages == 2, 'the first unlock sends two lines')
                assertPlain(rec.messages[1], 51034, 110015, 4000508, 'the Amalj\'aa unlock')
                assertPlain(rec.messages[2], 51050, 0, 4000508, 'the first unlock of the run')
                assert(isFlagSet(rec, 'AmaljaaIntroduced') and isFlagSet(rec, 'ParleyUnlockShown'),
                    'the first unlock records the tribe and the run')
                assert(rec.calls[#rec.calls] == 'endEvent', 'the unlock talk closes its window')

                shamanTalk(quest, rec, player, owned, 'Man300_Able_Bodied_Amaljaa', amaljaaClass)
                assert(#rec.messages == 3, 'the second talk sends one line')
                assertPlain(rec.messages[3], 51050, 0, 4000508, 'the reminder')

                shamanTalk(quest, rec, player, owned, 'Man300_Loyal_Ixal', ixalClass)
                assert(#rec.messages == 4, 'the Ixal unlock sends one line')
                assertPlain(rec.messages[4], 51034, 110015, 4000505, 'the Ixal unlock')
                assert(isFlagSet(rec, 'IxalIntroduced'), 'the Ixal unlock records the tribe')
            end)

            -- Guards the stood-down shaman: 40428 names the talked actor at param 3.
            it('answers a settled shaman with 40428 and changes nothing', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(30,
                    {
                        zoneId = EASTERN_THANALAN,
                        privateArea = MESA_CONTENT,
                        flagNames = { 'AmaljaaIntroduced', 'AmaljaaSettled' },
                    })
                local npc = shamanTalk(quest, rec, player, owned, 'Man300_Able_Bodied_Amaljaa',
                    bahamut.enpcClass.ABLE_BODIED_AMALJAA)
                local line = rec.messages[1]
                assert(#rec.messages == 1 and line.id == bahamut.parley.message.UNABLE_TO_PARLEY and line.withActor and line.source == player
                    and line.owner == rec.worldMaster and line.params[1] == 0 and line.params[2] == 0
                    and line.params[3] == npc,
                    'a settled shaman answers 40428 with the talked actor at param 3')
                for _, call in ipairs(rec.calls) do
                    assert(not call:match('^setFlag:'), 'a settled shaman changes no flag')
                end
            end)

            it('keeps the shamans silent before the briefing', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(25, { zoneId = EASTERN_THANALAN, privateArea = MESA_CONTENT })
                shamanTalk(quest, rec, player, owned, 'Man300_Able_Bodied_Amaljaa',
                    bahamut.enpcClass.ABLE_BODIED_AMALJAA)
                assert(#rec.calls == 1 and rec.calls[1] == 'endEvent',
                    'a Prog 25 talk only ends the event; calls: ' .. table.concat(rec.calls, ','))
            end)

            -- Guards the Parley registration: the gate, the settle on a win, the
            -- game-open var the clock reads, and the once-only tutorials.
            it('registers each shaman as a Parley opponent with the quest\'s gate and settle', function()
                local quest = loadDispatchQuest(row)
                local opponents =
                {
                    {
                        uniqueId = 'Man300_Able_Bodied_Amaljaa',
                        tribe = 'amaljaa',
                        negotiationRow = 5101,
                        displayNameId = 4000508,
                        introduced = 'AmaljaaIntroduced',
                        settled = 'AmaljaaSettled',
                        topics = { 1002, 1008, 1022, 1007, 1023, 2007, 3036, 3034, 2001 },
                    },
                    {
                        uniqueId = 'Man300_Loyal_Ixal',
                        tribe = 'ixal',
                        negotiationRow = 5001,
                        displayNameId = 4000505,
                        introduced = 'IxalIntroduced',
                        settled = 'IxalSettled',
                        topics = { 1003, 1007, 1002, 1023, 2010, 3007, 3018, 3014, 3016, 3021, 2002 },
                    },
                }
                local progressVar = 'Quest[' .. TOLL_OF_THE_WARDEN .. ']ParleyInProgress'
                for _, opponent in ipairs(opponents) do
                    local label = opponent.uniqueId
                    local handler = bahamut.parley.handlerFor(opponent.uniqueId)
                    assert(handler ~= nil, label .. ' is registered at load')
                    assert(handler.tribe == opponent.tribe and handler.negotiationRow == opponent.negotiationRow
                        and handler.displayNameId == opponent.displayNameId,
                        label .. ' carries its tribe, table row and display id')
                    assert(#handler.topics == #opponent.topics, label .. ' carries its topic pool')
                    for index, key in ipairs(opponent.topics) do
                        assert(handler.topics[index] == key, label .. ' topic ' .. index .. ' is ' .. key)
                    end

                    local function gate(prog, opts)
                        local _, player = makeFixture(prog, opts)
                        local ok, allowed = pcall(handler.canParley, player)
                        assert(ok, label .. ' canParley must not raise: ' .. tostring(allowed))
                        return allowed
                    end
                    local introduced = { opponent.introduced }
                    assert(gate(30, { holds = false, privateArea = MESA_CONTENT }) == false,
                        label .. ' refuses a player without the quest')
                    assert(gate(25, { privateArea = MESA_CONTENT, flagNames = introduced }) == false,
                        label .. ' refuses Prog 25')
                    assert(gate(30, { flagNames = introduced }) == false, label .. ' refuses outside any area')
                    assert(gate(30, { privateArea = SANDS_AREA, flagNames = introduced }) == false,
                        label .. ' refuses another private area')
                    assert(gate(30, { privateArea = MESA_CONTENT }) == false, label .. ' refuses before the introduction')
                    assert(gate(30,
                            {
                                privateArea = MESA_CONTENT,
                                flagNames = { opponent.introduced, opponent.settled },
                            }) == false,
                        label .. ' refuses a settled tribe')
                    assert(gate(30, { privateArea = MESA_CONTENT, flagNames = introduced }) == true,
                        label .. ' opens for an introduced, unsettled tribe in the mesa at Prog 30')

                    local rec, player = makeFixture(30, { privateArea = MESA_CONTENT, flagNames = introduced })
                    withClient(rec, function() handler.onGameStarted(player) end)
                    assert(rec.vars[progressVar] == 1, label .. ' marks a game open')
                    withClient(rec, function() handler.onGameEnded(player, 'lost') end)
                    assert(rec.vars[progressVar] == 0 and not isFlagSet(rec, opponent.settled) and #rec.messages == 0,
                        label .. ' keeps the tribe open on a loss')
                    withClient(rec, function() handler.onGameEnded(player, 'won') end)
                    assert(rec.vars[progressVar] == 0 and isFlagSet(rec, opponent.settled),
                        label .. ' settles the tribe on a win')
                    local won = rec.messages[1]
                    assert(#rec.messages == 1 and won.id == 51002 and won.params[1] == opponent.displayNameId
                        and won.params[2] == 2 and won.owner == rec.worldMaster,
                        label .. ' prints 51002 with the tribe-wide count 2')

                    local tutorial, tutorialPlayer = makeFixture(30)
                    assert(handler.shouldShowTutorial(tutorialPlayer) == true
                        and handler.shouldShowTutorial(tutorialPlayer) == false,
                        label .. ' shows the tutorial once')
                    assert(handler.shouldShowWinTutorial(tutorialPlayer) == true
                        and handler.shouldShowWinTutorial(tutorialPlayer) == false,
                        label .. ' shows the closing row once')
                    tutorial.flags[flagBit('ParleyWinSeen')] = false
                    assert(handler.shouldShowWinTutorial(tutorialPlayer) == true,
                        label .. ' shows the closing row again once the run clears ParleyWinSeen')
                end
            end)

            -- Guards the report: the scene rides the after-warp director out to
            -- Gridania and pays nothing until the notice.
            it('rides the report scene out to Gridania, owing the reward', function()
                local quest = loadDispatchQuest(row)
                local report, fallback = hedynSections(quest)
                local rec, player, owned = makeDutyFixture(35,
                    { zoneId = PEASANTS_WARD, privateArea = SANDS_AREA, privateAreaType = 2 })
                assert(report.check(player, 35, owned) == true and fallback.check(player, 35, owned) == false,
                    'the report answers Prog 35 while the scene is unseen')
                bahamut.quest.clearCompletions(0)
                local paid = withRecorders(rec, function()
                    report.zone['Man300_Pw2_Hedyn'].onTrigger(player, newNpc(bahamut.enpcClass.HEDYN), owned)
                        :perform(player)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    report.zone.onFinish['pE60'](player, nil, owned, 'pE60', 'eventFinish', nil)
                end)
                bahamut.quest.clearCompletions(0)

                assertDelegated(rec, { 'pE60' }, 'the report')
                local args = rec.delegateArgs['pE60']
                assert(args.n == 5 and args[1] == COMPANION_NICKNAME and args[2] == 5
                    and args[3] == COMPANION_PERSONALITY and args[4] == 1
                    and args[5] == bahamut.initialTown.ULDAH,
                    'pE60 carries the five-slot companion tuple')
                assert(isFlagSet(rec, 'RewardSceneSeen'), 'the scene records itself')
                assertCallOrder(rec,
                    {
                        'setFlag:RewardSceneSeen=true',
                        'endEvent',
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                    }, 'the report')
                assert(rec.noticeDirector.classPath == 'AfterQuestWarpDirector'
                    and rec.noticeDirectorZoneId == GRIDANIA_206,
                    'the notice director is minted in zone 206, where the warp lands')
                assert(rec.zoneChange.zoneId == GRIDANIA_206 and rec.zoneChange.area == nil,
                    'the report warps to public Gridania')
                assertLanding(rec.zoneChange, ARCHWAY_EXIT, 'the report warp')
                assert(not callsContain(rec, 'delegateEvent:sqrwa') and rec.transition == nil and #paid == 0,
                    'the scene neither pays nor completes')
            end)

            -- Guards the payout (6OEydPWGAUo 00:09:42, wtkXBlE8Qxs 00:02:05): the veil, the
            -- panel, the completion and the Ashcrown pearl, once, then the silent Forever Taken grant.
            it('pays the reward and completes the quest on the after-warp notice', function()
                local quest = loadDispatchQuest(row)
                assert(quest.afterWarpDirector == 'AfterQuestWarpDirector', 'the reward rides the shared notice director')
                local rec, player, owned = makeDutyFixture(35,
                    { zoneId = GRIDANIA_206, flagNames = { 'RewardSceneSeen' } })
                bahamut.quest.clearCompletions(0)
                local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assertCallOrder(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. TOLL_OF_THE_WARDEN,
                        'endEvent',
                    },
                    'the after-warp notice')
                local panel = rec.delegateArgs['sqrwa']
                assert(panel.n == 4 and panel[1] == 19000 and panel[2] == 1 and panel[3] == 1 and panel[4] == 2,
                    'the reward panel carries the declared exp and (1, 1, 2)')
                assert(rec.transition.prog.from == 35 and rec.transition.prog.to == 36
                    and rec.transition.journal.phase == 35 and rec.transition.cause == 'coroutineComplete',
                    'the completion records Prog 35 -> 36 at journal 35')
                -- xtx/npclslist row 7 is the Ashcrown Consortium pearl.
                assert(#paid == 1 and paid[1].exp == 19000 and paid[1].gil == 90000
                    and type(paid[1].npcLinkshells) == 'table' and #paid[1].npcLinkshells == 1
                    and paid[1].npcLinkshells[1] == 7,
                    'the notice pays 19000 exp, 90000 gil and linkshell 7 once')
                assert(rec.completed == TOLL_OF_THE_WARDEN and rec.addedQuest == FOREVER_TAKEN
                    and rec.addedQuestSilent == true,
                    'the notice completes the quest and grants Forever Taken silently')
                assertCallOrder(rec,
                    {
                        'transition:completion:event',
                        'grant',
                        'completeQuest:' .. TOLL_OF_THE_WARDEN,
                        'addQuest:' .. FOREVER_TAKEN,
                        'sequelStart',
                    },
                    'the Ashcrown pearl is granted before the sequel raises it')

                local repeated = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                bahamut.quest.clearCompletions(0)
                assert(#repeated == 0, 'a repeated notice pays nothing')

                local early, earlyPlayer, earlyOwned = makeDutyFixture(35, { zoneId = GRIDANIA_206 })
                local earlyPaid = withRecorders(early, function() quest.onNotice(earlyPlayer, earlyOwned, nil) end)
                assert(#earlyPaid == 0 and #early.delegated == 0 and callsContain(early, 'endEvent'),
                    'a notice before the report scene only ends its event')
            end)

            it('pays the reward from the fallback Hedyn talk when the notice is lost', function()
                local quest = loadDispatchQuest(row)
                local report, fallback = hedynSections(quest)
                local rec, player, owned = makeDutyFixture(35,
                    {
                        zoneId = PEASANTS_WARD,
                        privateArea = SANDS_AREA,
                        privateAreaType = 2,
                        flagNames = { 'RewardSceneSeen' },
                    })
                assert(fallback.check(player, 35, owned) == true and report.check(player, 35, owned) == false,
                    'the fallback answers once the scene is seen')
                bahamut.quest.clearCompletions(0)
                local paid = withRecorders(rec, function()
                    fallback.zone['Man300_Pw2_Hedyn'].onTrigger(player, nil, owned)
                end)
                assertCallOrder(rec,
                    {
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. TOLL_OF_THE_WARDEN,
                        'endEvent',
                    }, 'the fallback')
                assert(#paid == 1 and paid[1].exp == 19000 and paid[1].gil == 90000,
                    'the fallback pays the declared reward once')
                assert(rec.addedQuest == FOREVER_TAKEN and rec.addedQuestSilent == true,
                    'the fallback grants Forever Taken silently')
                assert(not callsContain(rec, 'changeZone') and #rec.kicks == 0,
                    'the fallback neither warps nor kicks another notice')
                local repeated = withRecorders(rec, function()
                    fallback.zone['Man300_Pw2_Hedyn'].onTrigger(player, nil, owned)
                end)
                bahamut.quest.clearCompletions(0)
                assert(#repeated == 0, 'a repeated fallback talk pays nothing')
            end)

            -- Guards the journal parameters: p2 picks row 209 or 266 at phase 15,
            -- and rows 209 and 210 read the nickname.
            it('reports the Drybone counter and the nickname as journal parameters', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 5, 10, 15, 20, 25, 30, 35 }) do
                    for _, counter in ipairs({ 0, 5 }) do
                        local _, player, owned = makeFixture(prog, { counters = { [0] = counter } })
                        local a, b, c, d, e, f = quest.getJournalInformation(player, owned)
                        assert(a == counter and b == 0 and c == 0 and d == 0 and e == 0 and f == COMPANION_NICKNAME,
                            'Prog ' .. prog .. ' counter ' .. counter .. ' reports (' .. counter
                            .. ', 0, 0, 0, 0, nickname), got (' .. tostring(a) .. ', ' .. tostring(b) .. ', '
                            .. tostring(c) .. ', ' .. tostring(d) .. ', ' .. tostring(e) .. ', ' .. tostring(f) .. ')')
                    end
                end
            end)
        end,
    },
    {
        name = 'Forever Taken',
        questPath = 'scripts/quests/main_scenario/08_Forever_Taken.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Forever Taken
            -----------------------------------

            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/quest_graphic.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/enum/item.lua')
            dofile('scripts/enum/inventory_location.lua')
            dofile('scripts/enum/bnpc_class.lua')

            local FOREVER_TAKEN = bahamut.quest.mainScenario.FOREVER_TAKEN
            local TOLL_OF_THE_WARDEN = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
            local LORD_ERRANT = bahamut.quest.mainScenario.LORD_ERRANT
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local PEASANTS_WARD = bahamut.zone.PEASANTS_WARD
            local MOR_DHONA = bahamut.zone.MOR_DHONA
            local ULDAH = bahamut.zone.ULDAH
            local GRIDANIA_206 = bahamut.zone.GRIDANIA_206
            local ASHCROWN_CONSORTIUM = bahamut.npcLinkshell.ASHCROWN_CONSORTIUM

            -- data/quests.yaml row 110016: the quest gates on class level 34.
            local QUEST_LEVEL = 34

            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4
            local COMPANION_NICKNAME = 'Corwin'

            local SANDS_AREA = 'PrivateAreaMasterPast'
            local ASSEMBLY_CONTENT = 'SimpleContentMan30401'
            -- The reception pair no phase declares; both keep their template talk.
            local SHANGA_MESHANGA_CLASS_ID = 1001048
            local TROXIA_CLASS_ID = 1001049

            -- The mocked clock, and the drain the quest writes past it.
            local NOW = 1000000
            local DRAIN_SECONDS = 300

            -- Every landing the quest's own warps carry.
            local SANDS_ENTRY = { x = -205.25, y = 0, z = -160, rot = 1.55 }
            local ASSEMBLY_LANDING = { x = -191.581, y = -2.0, z = -184.934, rot = 1.571 }
            local ULDAH_LANDING = { x = -216.52, y = 190, z = 30.5, rot = 2.32 }
            local ARCHWAY_EXIT = { x = -180, y = 22, z = -1408, rot = 1.5 }
            local WEST_OFFICE_LANDING = { x = -126.2, y = 1.2, z = -160, rot = 1.6 }
            -- The ward hall's office floor is 1.5 where the Sands' is 1.2.
            local WARD_WEST_OFFICE_LANDING = { x = -126.2, y = 1.5, z = -160, rot = 1.6 }
            local EAST_OFFICE_LANDING = { x = -142.75, y = 1, z = -160, rot = -1.6 }

            local soilClasses =
            {
                bahamut.enpcClass.SILVERTEAR_SOIL_1,
                bahamut.enpcClass.SILVERTEAR_SOIL_2,
                bahamut.enpcClass.SILVERTEAR_SOIL_3,
                bahamut.enpcClass.SILVERTEAR_SOIL_4,
                bahamut.enpcClass.SILVERTEAR_SOIL_5,
            }

            local function drainVar(point)
                return 'Quest[' .. FOREVER_TAKEN .. ']DrainUntil' .. point
            end

            -- Element e is item 1000008 + e: fire, ice, wind, earth, lightning, water.
            local function crystalFor(element)
                return 1000008 + element
            end

            -- Prog 0 is journal 1 and Prog 1 journal 0; from 5 on they track.
            local function journalFor(prog)
                if prog == 0 then
                    return 1
                elseif prog == 1 then
                    return 0
                elseif prog == 26 then
                    return 25
                end

                return prog
            end

            -- The fixture keeps flags by bit, the way a legacy handle does, and
            -- names them through the loaded definition.
            local function flagBit(name)
                local definition = Quest.getByQuestId(FOREVER_TAKEN)
                assert(definition ~= nil and definition.flags[name] ~= nil,
                    'Forever Taken declares flag ' .. tostring(name))
                return definition.flags[name]
            end

            local function flagName(bit)
                local definition = Quest.getByQuestId(FOREVER_TAKEN)
                for name, declared in pairs(definition and definition.flags or {}) do
                    if declared == bit then
                        return name
                    end
                end

                return tostring(bit)
            end

            local function isFlagSet(rec, name)
                return rec.flags[flagBit(name)] == true
            end

            -- A step table is driven more than once, so the fixture consumes copies.
            local function copyOf(source)
                local copy = {}
                for key, value in pairs(source or {}) do
                    copy[key] = value
                end

                return copy
            end

            local function makeFixture(prog, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    prog = prog,
                    phase = opts.phase or journalFor(prog),
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    warps = {},
                    contentWarps = {},
                    applied = copyOf(opts.applied),
                    messages = {},
                    npcLs = {},
                    removed = {},
                    -- The pending Ashcrown linkshell; 0 is no message pending.
                    npcLsFrom = opts.npcLsFrom or 0,
                    -- CharVars other than the Prog and the flags, keyed by their full name.
                    vars = copyOf(opts.vars),
                    counters = copyOf(opts.counters),
                    -- CURRENCY package quantities keyed by item id.
                    crystals = copyOf(opts.crystals),
                    now = opts.now or NOW,
                    level = opts.level or QUEST_LEVEL,
                    zoneId = opts.zoneId or PEASANTS_WARD,
                    privateArea = opts.privateArea,
                    privateAreaType = opts.privateAreaType or 1,
                    holds = opts.holds ~= false,
                    completedQuests = opts.completedQuests or {},
                    worldMaster = { actorId = 0x5FF80001 },
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_ID,
                            skin = 5,
                            personality = COMPANION_PERSONALITY,
                            coordinate = 1,
                            nickname = COMPANION_NICKNAME,
                        },
                }
                for _, name in ipairs(opts.flagNames or {}) do
                    rec.flags[flagBit(name)] = true
                end

                local owned
                owned =
                {
                    questId = FOREVER_TAKEN,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setFlag:' .. flagName(bit) .. '=' .. tostring(value)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    getCounter = function(_self, index) return rec.counters[index] or 0 end,
                    setCounter = function(_self, index, value)
                        rec.counters[index] = value
                        rec.calls[#rec.calls + 1] = 'setCounter:' .. tostring(index) .. '=' .. tostring(value)
                    end,
                    newNpcLsMsg = function(_self, sheetRow)
                        rec.npcLsFrom = sheetRow
                        rec.calls[#rec.calls + 1] = 'newNpcLsMsg:' .. tostring(sheetRow)
                    end,
                    readNpcLsMsg = function() rec.calls[#rec.calls + 1] = 'readNpcLsMsg' end,
                    endOfNpcLsMsgs = function()
                        rec.npcLsFrom = 0
                        rec.calls[#rec.calls + 1] = 'endOfNpcLsMsgs'
                    end,
                    updateENpcs = function() rec.calls[#rec.calls + 1] = 'updateENpcs' end,
                    setENpc = function(_self, classId, state, talk, emote, push)
                        rec.icons[classId] = state
                        rec.talked[classId] = talk
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                -- Only the CURRENCY package holds the crystals the soil charges.
                local currency =
                {
                    hasItem = function(_self, itemId) return (rec.crystals[itemId] or 0) >= 1 end,
                    removeItem = function(_self, itemId, quantity)
                        rec.crystals[itemId] = (rec.crystals[itemId] or 0) - quantity
                        rec.removed[#rec.removed + 1] = 'removeItem:' .. tostring(itemId) .. 'x' .. tostring(quantity)
                        rec.calls[#rec.calls + 1] = rec.removed[#rec.removed]
                    end,
                }
                local player =
                {
                    getQuest = function(_self, id)
                        if rec.holds and id == FOREVER_TAKEN then
                            return owned
                        end

                        return nil
                    end,
                    hasQuest = function(_self, id) return rec.holds and id == FOREVER_TAKEN end,
                    hasCompletedQuest = function(_self, id) return rec.completedQuests[id] == true end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name) .. '=' .. tostring(value)
                    end,
                    getServerTime = function() return rec.now end,
                    getItemPackage = function(_self, packageId)
                        if packageId == bahamut.inventoryLocation.CURRENCY then
                            return currency
                        end

                        return nil
                    end,
                    getClassLevel = function() return rec.level end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = rec.privateAreaType }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    getActorInInstance = function() return nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id, silent)
                        rec.addedQuest = id
                        rec.addedQuestSilent = silent
                        rec.calls[#rec.calls + 1] = 'addQuest:' .. tostring(id)
                    end,
                    completeQuest = function(_self, id)
                        rec.completed = id
                        -- The engine removes the row but never the linkshell.
                        rec.indexAtCompletion = rec.npcLsFrom
                        rec.calls[#rec.calls + 1] = 'completeQuest:' .. tostring(id)
                    end,
                    -- The trailing parameters are the macro's string arguments.
                    sendGameMessageLocalizedDisplayName = function(_self, owner, textId, channel, displayId, ...)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'displayId',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            displayId = displayId,
                            params = { n = select('#', ...), ... },
                        }
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                    end,
                    -- The with-actor overload leads with two actor handles, the
                    -- plain one with the text owner.
                    sendGameMessage = function(_self, a, b, ...)
                        local entry
                        if type(a) == 'table' and type(b) == 'table' then
                            local id, channel = ...
                            entry =
                            {
                                withActor = true,
                                source = a,
                                owner = b,
                                id = id,
                                channel = channel,
                                params = { n = math.max(select('#', ...) - 2, 0), select(3, ...) },
                            }
                        else
                            entry =
                            {
                                withActor = false,
                                owner = a,
                                id = b,
                                channel = (...),
                                params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                            }
                        end

                        rec.messages[#rec.messages + 1] = entry
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(entry.id)
                    end,
                }
                return rec, player, owned
            end

            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the content-area factory, the director the
            -- area hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                player.getZone = function()
                    return
                    {
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing.
            local NO_ANSWER = {}

            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getWorldMaster = _G.getWorldMaster,
                }
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { n = select('#', ...), ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getWorldMaster = function() return rec.worldMaster end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getWorldMaster = saved.getWorldMaster
            end

            -- The pcall keeps a failure inside a hook from leaking the swapped
            -- globals into the specs that run after this one.
            local function withClient(rec, body)
                local saved = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(saved)
                assert(ok, err)
            end

            -- The declared reward is paid by the transition, so it is recorded
            -- beside the client calls. The payout runs the registered sequel's
            -- onStart, and dispatch reset keeps the registry, so a stand-in
            -- records that call in place of the real Lord Errant.
            local function withRecorders(rec, body)
                local paid = {}
                local savedReward = bahamut.questReward
                bahamut.questReward =
                {
                    grant = function(_player, reward) paid[#paid + 1] = reward end,
                }
                local savedSequel = bahamut.quest._byQuestId[LORD_ERRANT]
                bahamut.quest._byQuestId[LORD_ERRANT] =
                {
                    onStart = function(_player, _owned) rec.calls[#rec.calls + 1] = 'sequelStart' end,
                }
                local savedClient = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(savedClient)
                bahamut.quest._byQuestId[LORD_ERRANT] = savedSequel
                bahamut.questReward = savedReward
                assert(ok, err)
                return paid
            end

            -- The element roll is bahamut's choice, so each case pins it.
            local function withElementRoll(quest, element, body)
                local saved = rawget(quest, 'rollElement')
                quest.rollElement = function() return element end
                local ok, err = pcall(body)
                quest.rollElement = saved
                assert(ok, err)
            end

            local function newNpc(classId)
                return { getActorClassId = function() return classId end }
            end

            local function driveHookOn(rec, player, owned, quest, hook, classId)
                withClient(rec, function()
                    quest[hook](player, owned, newNpc(classId))
                end)
                return rec
            end

            local function driveHook(quest, hook, prog, classId, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            local function driveSection(quest, zoneId, uniqueId, classId, prog, opts)
                local route = bahamut.test.dispatch.npcRoute(quest, zoneId, uniqueId)
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. uniqueId)
                local rec, player, owned = makeDutyFixture(prog, opts)
                withClient(rec, function() route.onTrigger(player, newNpc(classId), owned) end)
                return rec
            end

            -- A soil talk at Prog 1 in Mor Dhona; opts.point defaults to 1.
            local function talkSoil(quest, point, opts)
                opts = opts or {}
                opts.zoneId = MOR_DHONA
                return driveSection(quest, MOR_DHONA, 'Man304_Soil_' .. point, soilClasses[point], 1, opts)
            end

            local function derive(quest, prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                quest.onStateChange(player, owned)
                return rec
            end

            local function markersAt(quest, prog, opts)
                local _, player, owned = makeFixture(prog, opts)
                return { quest.getJournalMarkers(player, owned) }
            end

            -- A warping step records endEvent more than once, so an ordered walk
            -- looks past the index it already consumed.
            local function assertCallOrder(rec, order, label)
                local previous = 0
                for _, needle in ipairs(order) do
                    local at = callIndex(rec, needle, previous)
                    assert(at ~= nil,
                        label .. ' must record ' .. needle .. ' in order; calls: '
                        .. table.concat(rec.calls, ','))
                    previous = at
                end
            end

            local function assertCalls(rec, expected, label)
                assert(#rec.calls == #expected and table.concat(rec.calls, ',') == table.concat(expected, ','),
                    label .. ' must record exactly {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.calls, ',') .. '}')
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local function assertDelegated(rec, expected, label)
                assert(#rec.delegated == #expected,
                    label .. ' must delegate {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.delegated, ',') .. '}')
                for index, eventName in ipairs(expected) do
                    assert(rec.delegated[index] == eventName,
                        label .. ' must delegate ' .. eventName .. ' at ' .. index .. ', got '
                        .. tostring(rec.delegated[index]))
                end
            end

            local function messagesWithId(rec, id)
                local found = {}
                for _, message in ipairs(rec.messages) do
                    if message.id == id then
                        found[#found + 1] = message
                    end
                end

                return found
            end

            local function assertMarkers(got, expected, label)
                table.sort(got)
                table.sort(expected)
                assert(#got == #expected and table.concat(got, ',') == table.concat(expected, ','),
                    label .. ' marks {' .. table.concat(expected, ',') .. '}, got {' .. table.concat(got, ',') .. '}')
            end

            local LAUNCH =
            {
                'createContentArea',
                'addDirector',
                'startDirector:false',
                'setLoginDirector',
                'kickEvent',
                'changeZoneContent',
            }

            local function withLaunch(prefix)
                local order = copyOf(prefix)
                for _, call in ipairs(LAUNCH) do
                    order[#order + 1] = call
                end

                return order
            end

            -- The five points collected before the fifth: the ripe-branch fixture.
            local FIFTH_FLAGS = { 'Collected1', 'Collected2', 'Collected3', 'Collected4', 'Buried5' }

            -- Every beat that moves the story: its hook, the scenes it plays,
            -- the milestone it records, the calls in the order the client
            -- needs, and where it leaves the adventurer.
            local storyBeats =
            {
                {
                    label = 'the Hedyn accept',
                    drive = 'onTalk',
                    prog = 0,
                    enpc = bahamut.enpcClass.HEDYN,
                    zoneId = PEASANTS_WARD,
                    privateArea = SANDS_AREA,
                    privateAreaType = 2,
                    roll = 3,
                    answers = { pES = 1 },
                    events = { 'pES' },
                    milestone = 'consortium:accept',
                    to = 1,
                    journal = 0,
                    order =
                    {
                        'delegateEvent:pES',
                        'endEvent',
                        'setCounter:1=3',
                        'transition:consortium:accept',
                        'updateENpcs',
                    },
                },
                {
                    label = 'the fifth collect',
                    drive = 'section',
                    prog = 1,
                    route = 'Man304_Soil_5',
                    enpc = bahamut.enpcClass.SILVERTEAR_SOIL_5,
                    zoneId = MOR_DHONA,
                    flagNames = FIFTH_FLAGS,
                    counters = { [0] = 4, [1] = 3 },
                    vars = { [drainVar(5)] = NOW },
                    answers = { processEvent000_21 = NO_ANSWER },
                    events = { 'processEvent000_21' },
                    milestone = 'crystals:gathered',
                    to = 5,
                    journal = 5,
                    order =
                    {
                        'gameMessage:' .. bahamut.gameMessage.OBTAIN_KEY_ITEM,
                        'setCounter:0=5',
                        'delegateEvent:processEvent000_21',
                        'endEvent',
                        'transition:crystals:gathered',
                        'updateENpcs',
                    },
                },
                {
                    label = 'the Hedyn delivery',
                    drive = 'onTalk',
                    prog = 5,
                    enpc = bahamut.enpcClass.HEDYN,
                    zoneId = PEASANTS_WARD,
                    privateArea = SANDS_AREA,
                    privateAreaType = 2,
                    events = { 'pE10' },
                    milestone = 'crystals:delivered',
                    to = 10,
                    journal = 10,
                    order =
                    {
                        'delegateEvent:pE10',
                        'endEvent',
                        'newNpcLsMsg:' .. ASHCROWN_CONSORTIUM,
                        'transition:crystals:delivered',
                        'updateENpcs',
                    },
                },
                {
                    label = 'the assembly',
                    drive = 'onPush',
                    prog = 10,
                    enpc = bahamut.enpcClass.SANDS_HALL_TRIGGER,
                    zoneId = MERCHANTS_WARD,
                    privateArea = SANDS_AREA,
                    privateAreaType = 12,
                    events = { 'pE20' },
                    milestone = 'sands:assembly',
                    to = 20,
                    journal = 20,
                    exit = 'changeZoneContent',
                    landing = ASSEMBLY_LANDING,
                    spawnType = 16,
                    order = withLaunch(
                        {
                            'delegateEvent:pE20',
                            'endEvent',
                            'transition:sands:assembly',
                            'updateENpcs',
                        }),
                },
                {
                    label = 'the companion talk',
                    drive = 'section',
                    prog = 20,
                    route = 'Path_Companion',
                    enpc = bahamut.bnpcClass.PATH_COMPANION,
                    zoneId = MERCHANTS_WARD,
                    privateArea = ASSEMBLY_CONTENT,
                    events = { 'pE30' },
                    milestone = 'minfilia:pressed',
                    to = 25,
                    journal = 25,
                    exit = 'changeZone',
                    landing = ULDAH_LANDING,
                    zone = { zoneId = ULDAH, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:pE30',
                        'endEvent',
                        'transition:minfilia:pressed',
                        'setFlag:RewardSceneSeen=true',
                        'contentFinished',
                        'createNoticeDirector',
                        'kickEvent',
                        'changeZone',
                    },
                },
                {
                    label = 'the payout',
                    drive = 'notice',
                    prog = 25,
                    zoneId = ULDAH,
                    flagNames = { 'RewardSceneSeen' },
                    events = { 'questBaseRewardSeting', 'sqrwa' },
                    milestone = 'completion:event',
                    to = 26,
                    journal = 25,
                    order =
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. FOREVER_TAKEN,
                        'endEvent',
                    },
                },
            }

            local function driveStep(quest, step)
                local rec, player, owned = makeDutyFixture(step.prog,
                    {
                        flagNames = step.flagNames,
                        answers = copyOf(step.answers),
                        zoneId = step.zoneId,
                        privateArea = step.privateArea,
                        privateAreaType = step.privateAreaType,
                        counters = step.counters,
                        vars = step.vars,
                    })
                if step.drive == 'onTalk' or step.drive == 'onPush' then
                    withElementRoll(quest, step.roll or 1, function()
                        driveHookOn(rec, player, owned, quest, step.drive, step.enpc)
                    end)
                elseif step.drive == 'section' then
                    local route = bahamut.test.dispatch.npcRoute(quest, step.zoneId, step.route)
                    assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. step.route)
                    withClient(rec, function() route.onTrigger(player, newNpc(step.enpc), owned) end)
                else
                    rec.paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                end

                return rec
            end

            local exitCalls =
            { 'changeZone', 'changeZoneContent', 'warpToPosition', 'warpToPrivateArea', 'warpToPublicArea' }

            -- Guards every advance at once: the scenes it plays, the milestone,
            -- the Prog and journal pair it writes, and the one exit it takes.
            it('walks every advancing step to its own scenes, milestone and destination', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    local rec = driveStep(quest, step)
                    assertDelegated(rec, step.events, step.label)
                    assert(rec.transition and rec.transition.milestone == step.milestone
                        and rec.transition.prog.from == step.prog
                        and rec.transition.prog.to == step.to
                        and rec.transition.journal.phase == step.journal
                        and rec.transition.cause == 'coroutineComplete',
                        step.label .. ' must record ' .. step.milestone .. ' as Prog ' .. step.prog
                        .. ' -> ' .. step.to .. ' at journal ' .. step.journal)
                    for _, exit in ipairs(exitCalls) do
                        assert(callsContain(rec, exit) == (step.exit == exit),
                            step.label .. ' must leave through ' .. tostring(step.exit) .. ', not ' .. exit)
                    end

                    if step.exit == 'changeZoneContent' then
                        assertLanding(rec.contentWarps[1], step.landing, step.label)
                        assert(rec.contentWarps[1].spawnType == step.spawnType,
                            step.label .. ' warps with spawn type ' .. tostring(step.spawnType))
                    elseif step.exit == 'changeZone' then
                        local warp = rec.zoneChange
                        assertLanding(warp, step.landing, step.label)
                        assert(warp.zoneId == step.zone.zoneId and warp.area == step.zone.area
                            and warp.level == step.zone.level and warp.spawnType == 15,
                            step.label .. ' changes zone to ' .. step.zone.zoneId .. ' ' .. tostring(step.zone.area)
                            .. ' level ' .. step.zone.level .. ', got ' .. tostring(warp.zoneId) .. ' '
                            .. tostring(warp.area) .. ' level ' .. tostring(warp.level))
                    end
                end
            end)

            -- Guards the client-sensitive order of each step: the scene before
            -- its end, the record before the refresh, the warp last.
            it('keeps each step in the order its client needs', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    assertCallOrder(driveStep(quest, step), step.order, step.label)
                end
            end)

            -- Guards the scene tuples: pES, pE10, pE20 and pE30 read the companion as A3..A7,
            -- and a short tuple drops the companion from the scene.
            it('forwards the five-slot companion tuple to every story scene', function()
                local quest = loadDispatchQuest(row)
                local tuple = { COMPANION_NICKNAME, 5, COMPANION_PERSONALITY, 1, bahamut.initialTown.ULDAH }
                for _, pair in ipairs({ { 1, 'pES' }, { 3, 'pE10' }, { 4, 'pE20' }, { 5, 'pE30' } }) do
                    local args = driveStep(quest, storyBeats[pair[1]]).delegateArgs[pair[2]]
                    assert(args ~= nil and args.n == #tuple, pair[2] .. ' carries ' .. #tuple .. ' values')
                    for index, value in ipairs(tuple) do
                        assert(args[index] == value, pair[2] .. ' slot ' .. index .. ' should be '
                            .. tostring(value) .. ', got ' .. tostring(args[index]))
                    end
                end
            end)

            -- Guards the assembly payload: the wrong content name or director strands the duty.
            it('builds the assembly content area in the Sands and arms its notice', function()
                local quest = loadDispatchQuest(row)
                local assembly = driveStep(quest, storyBeats[4])
                assert(#assembly.areas == 1
                    and assembly.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and assembly.areas[1].actor == 'Man30401' and assembly.areas[1].content == ASSEMBLY_CONTENT
                    and assembly.areas[1].director == 'Quest/QuestDirectorEventMan30401'
                    and assembly.areas[1].zoneId == MERCHANTS_WARD,
                    'the duty is the zone 181 simple content area under the Man304 director')
                assert(#assembly.kicks == 1 and assembly.kicks[1].trigger == 'noticeEvent'
                    and assembly.kicks[1].flag == true,
                    'the notice kick arms the loading veil')
            end)

            -- Guards the exit: the director is minted where the warp lands, and the
            -- reward waits for the notice there.
            it('mints the after-warp notice in Ul\'dah and pays nothing on the companion talk', function()
                local quest = loadDispatchQuest(row)
                local exit = driveStep(quest, storyBeats[5])
                assert(exit.noticeDirector ~= nil and exit.noticeDirector.classPath == 'AfterQuestWarpDirector'
                    and exit.noticeDirectorZoneId == ULDAH,
                    'the notice director is minted in zone 175, where the warp lands')
                assert(isFlagSet(exit, 'RewardSceneSeen'), 'the scene records itself')
                assert(not callsContain(exit, 'delegateEvent:sqrwa') and exit.completed == nil,
                    'the companion talk neither pays nor completes')
            end)

            -- Guards the assembly marker: the companion carries the quest bubble
            -- over its head until the Minfilia talk.
            it('marks the assembly companion with the available-quest bubble', function()
                local quest = loadDispatchQuest(row)
                local route, _npcs, section = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Path_Companion')
                assert(route ~= nil and type(route.onTrigger) == 'function',
                    'the assembly section routes the companion by its bare spawn id')
                assert(section ~= nil and section.check(nil, 20) and not section.check(nil, 25),
                    'the companion route belongs to the Prog 20 assembly section')
                assert(route.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                    'the companion carries the available-quest bubble until the talk')
            end)

            -- Guards the holder grant: Toll's payout runs this on its notice,
            -- so the start milestone rides coroutineComplete and the pearl rings after it.
            it('seeds the holder at Prog 0, journal 1, and rings the Ashcrown pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onStart(player, owned) end)
                assert(rec.transition and rec.transition.milestone == 'quest:start'
                    and rec.transition.prog.to == 0 and rec.transition.journal.phase == 1
                    and rec.transition.cause == 'coroutineComplete',
                    'onStart records quest:start at Prog 0 with journal 1')
                assertCallOrder(rec,
                    { 'endEvent', 'transition:quest:start', 'newNpcLsMsg:' .. ASHCROWN_CONSORTIUM }, 'onStart')
                assert(callIndex(rec, 'endEvent') < callIndex(rec, 'transition:quest:start'),
                    'onStart ends the routed event before the transition')
                assert(ASHCROWN_CONSORTIUM == 7, 'the pearl rides the Ashcrown Consortium linkshell 7')
            end)

            it('only ends the event when the grant found no scenario slot', function()
                local quest = loadDispatchQuest(row)
                local rec, player = makeFixture(0)
                withClient(rec, function() quest.onStart(player, nil) end)
                assertCalls(rec, { 'endEvent' }, 'a slotless onStart')
                assert(rec.transition == nil, 'a slotless onStart records nothing')
            end)

            -- Guards the pearl reads: the client fills $EB(1) itself, so rows 1 and 506 carry no
            -- parameter after the sender, and any pending read ends the glow, Zoxio's call before
            -- the turn-in and Hedyn's summons after it.
            it('rings Zoxio\'s offer and Hedyn\'s summons on the Ashcrown pearl', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { prog = 0,  textId = 1,   displayId = bahamut.displayName.ZOXIO, label = 'the Prog 0 offer' },
                    { prog = 1,  textId = 1,   displayId = bahamut.displayName.ZOXIO, label = 'an unread offer at Prog 1' },
                    { prog = 5,  textId = 1,   displayId = bahamut.displayName.ZOXIO, label = 'an unread offer at Prog 5' },
                    { prog = 10, textId = 506, displayId = bahamut.displayName.HEDYN, label = 'the Prog 10 summons' },
                    {
                        prog = 20,
                        textId = 506,
                        displayId = bahamut.displayName.HEDYN,
                        label = 'an unread summons at Prog 20',
                    },
                    {
                        prog = 25,
                        textId = 506,
                        displayId = bahamut.displayName.HEDYN,
                        label = 'an unread summons at Prog 25',
                    },
                }
                for _, case in ipairs(cases) do
                    local rec, player, owned = makeFixture(case.prog, { npcLsFrom = ASHCROWN_CONSORTIUM })
                    withClient(rec, function() quest.onNpcLS(player, owned, ASHCROWN_CONSORTIUM, 1) end)
                    local read = rec.npcLs[1]
                    assert(#rec.npcLs == 1 and read.kind == 'displayId' and read.owner == owned
                        and read.textId == case.textId
                        and read.channel == bahamut.messageType.NPC_LINKSHELL
                        and read.displayId == case.displayId and read.params.n == 0,
                        case.label .. ' is man304 row ' .. case.textId .. ' under display id ' .. case.displayId
                        .. ' with no name argument')
                    assert(not callsContain(rec, 'readNpcLsMsg') and rec.transition == nil,
                        case.label .. ' is one message that never advances the quest')
                    assertCallOrder(rec, { 'npcLs:' .. case.textId, 'endOfNpcLsMsgs', 'endEvent', 'updateENpcs' },
                        case.label)
                    assert(rec.npcLsFrom == 0, case.label .. ' ends the glow')
                end

                assert(bahamut.questText.foreverTaken.HELP_NEEDED_HELP_NEEDED_RIGHT == 1
                    and bahamut.questText.foreverTaken.HAVE_RECEIVED_WORD_LADY_TATARU == 506,
                    'the two reads are man304 rows 1 and 506')
            end)

            it('reads nothing on another pearl', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  sheetRow = bahamut.npcLinkshell.PATH_OF_THE_TWELVE, label = 'the Path pearl at Prog 0' },
                        { prog = 10, sheetRow = bahamut.npcLinkshell.PATH_OF_THE_TWELVE, label = 'the Path pearl at Prog 10' },
                    }) do
                    local rec, player, owned = makeFixture(case.prog)
                    withClient(rec, function() quest.onNpcLS(player, owned, case.sheetRow, 1) end)
                    assert(#rec.npcLs == 0 and not callsContain(rec, 'endOfNpcLsMsgs') and rec.transition == nil,
                        case.label .. ' reads nothing')
                    assert(callsContain(rec, 'endEvent'), case.label .. ' closes its window')
                end
            end)

            -- Guards the accept values: the widget inside pES answers 1 or true.
            it('accepts on a true answer from the offer widget', function()
                local quest = loadDispatchQuest(row)
                local step = copyOf(storyBeats[1])
                step.answers = { pES = true }
                local rec = driveStep(quest, step)
                assert(rec.transition and rec.transition.milestone == 'consortium:accept' and rec.prog == 1
                    and rec.phase == 0 and rec.counters[1] == 3,
                    'a true answer accepts at Prog 1, journal 0, with the rolled element')
                assertCallOrder(rec, step.order, 'the true accept')
            end)

            it('holds the offer on a declined or empty answer', function()
                local quest = loadDispatchQuest(row)
                for _, answer in ipairs({ 2, NO_ANSWER }) do
                    local label = answer == NO_ANSWER and 'an empty answer' or 'answer ' .. tostring(answer)
                    local rec, player, owned = makeDutyFixture(0, { answers = { pES = answer } })
                    driveHookOn(rec, player, owned, quest, 'onTalk', bahamut.enpcClass.HEDYN)
                    assertDelegated(rec, { 'pES' }, label)
                    assert(rec.transition == nil and #callsMatching(rec, '^setCounter:') == 0,
                        label .. ' records no transition and rolls no element')
                    assert(callsContain(rec, 'endEvent'), label .. ' still closes the window')
                    quest.onStateChange(player, owned)
                    assert(rec.icons[bahamut.enpcClass.HEDYN] == bahamut.questIcon.MAP
                        and rec.talked[bahamut.enpcClass.HEDYN] == true,
                        label .. ' leaves Hedyn armed at journal 1')
                end
            end)

            it('never rerolls an element already rolled', function()
                local quest = loadDispatchQuest(row)
                local step = copyOf(storyBeats[1])
                step.counters = { [1] = 4 }
                local rec = driveStep(quest, step)
                assert(#callsMatching(rec, '^setCounter:1=') == 0 and rec.counters[1] == 4,
                    'a rolled element stays')
                assert(rec.transition and rec.transition.milestone == 'consortium:accept', 'the accept still applies')
            end)

            -- Guards the level gate: below 34 Man304 claims no talk and marks nothing.
            it('leaves Hedyn and the ward alone below the level gate', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local below = derive(quest, 0, { level = QUEST_LEVEL - 1 })
                assert(below.icons[enpc.HEDYN] == bahamut.questIcon.NONE and below.talked[enpc.HEDYN] == false,
                    'below the gate Hedyn carries no cue and takes no talk')
                assert(below.talked[enpc.MEMEZOFU] == false and below.talked[enpc.DILUXIO] == false,
                    'below the gate the ward crowd answers its defaults')
                assertMarkers(markersAt(quest, 0, { level = QUEST_LEVEL - 1 }), {},
                    'journal 1 below the gate in the ward')
                assertMarkers(markersAt(quest, 0, { level = QUEST_LEVEL - 1, zoneId = GRIDANIA_206 }), {},
                    'journal 1 below the gate outside the ward')
                for _, classId in ipairs({ enpc.HEDYN, enpc.MEMEZOFU }) do
                    local rec = driveHook(quest, 'onTalk', 0, classId, { level = QUEST_LEVEL - 1 })
                    assert(#rec.delegated == 0 and rec.transition == nil,
                        'below the gate ENpc ' .. classId .. ' delegates nothing')
                    assert(callsContain(rec, 'endEvent'), 'below the gate the talk still closes its window')
                end

                local met = derive(quest, 0)
                assert(met.icons[enpc.HEDYN] == bahamut.questIcon.MAP and met.talked[enpc.HEDYN] == true,
                    'at the gate Hedyn carries the "!" and takes the talk')
                assert(met.talked[enpc.MEMEZOFU] == true, 'at the gate the ward crowd talks')
                assertMarkers(markersAt(quest, 0), { 11001603 }, 'journal 1 at the gate in the ward')
                assertMarkers(markersAt(quest, 0, { zoneId = GRIDANIA_206 }), { 11001601 },
                    'journal 1 at the gate outside the ward')
            end)

            -- Guards the icon rule: wire 3 (HIDE) hides a visible talk actor, so only rows that
            -- refuse talks may carry it.
            it('gives HIDE only to rows that refuse talks', function()
                local quest = loadDispatchQuest(row)
                local phases = rawget(quest, 'phases')
                assert(type(phases) == 'table', 'the quest must declare its phase table')
                local hidden = 0
                for phase, declaration in pairs(phases) do
                    for _, entry in ipairs(declaration.enpcs or {}) do
                        if type(entry) == 'table' and entry.icon == bahamut.questIcon.HIDE then
                            hidden = hidden + 1
                            assert(entry.talk == false,
                                'the HIDE row for ENpc ' .. tostring(entry.enpc) .. ' at phase '
                                .. tostring(phase) .. ' must refuse talks')
                        end
                    end
                end

                assert(hidden > 0, 'the push triggers keep HIDE')
            end)

            local sylphs =
            {
                bahamut.enpcClass.DILUXIO,
                bahamut.enpcClass.LANXIO,
                bahamut.enpcClass.NYXIA,
                bahamut.enpcClass.GONAXIA,
                bahamut.enpcClass.ZEXIA,
                bahamut.enpcClass.PANNIXIA,
                bahamut.enpcClass.DAXIA,
            }
            local offerLines =
            {
                [bahamut.enpcClass.DILUXIO] = 'processEvent000_2',
                [bahamut.enpcClass.LANXIO] = 'processEvent000_3',
                [bahamut.enpcClass.NYXIA] = 'processEvent000_4',
                [bahamut.enpcClass.GONAXIA] = 'processEvent000_5',
                [bahamut.enpcClass.ZEXIA] = 'processEvent000_6',
                [bahamut.enpcClass.PANNIXIA] = 'processEvent000_7',
                [bahamut.enpcClass.DAXIA] = 'processEvent000_8',
                [bahamut.enpcClass.MEMEZOFU] = 'processEvent000_9',
                [bahamut.enpcClass.YOYOKA] = 'processEvent000_10',
                [bahamut.enpcClass.CENMIN] = 'processEvent000_11',
                [bahamut.enpcClass.CLIAUX] = 'processEvent000_12',
                [bahamut.enpcClass.MAUCOLYN] = 'processEvent000_13',
            }
            local acceptedLines = copyOf(offerLines)
            acceptedLines[bahamut.enpcClass.HEDYN] = 'processEvent001_2'
            acceptedLines[bahamut.enpcClass.MEMEZOFU] = 'processEvent001_3'
            acceptedLines[bahamut.enpcClass.YOYOKA] = 'processEvent001_4'
            acceptedLines[bahamut.enpcClass.CENMIN] = 'processEvent001_5'
            acceptedLines[bahamut.enpcClass.CLIAUX] = 'processEvent001_6'
            local deliveredLines =
            {
                [bahamut.enpcClass.HEDYN] = 'processEvent001_2',
                [bahamut.enpcClass.MEMEZOFU] = 'processEvent001_3',
                [bahamut.enpcClass.CENMIN] = 'processEvent005_2',
                [bahamut.enpcClass.CLIAUX] = 'processEvent005_1',
                [bahamut.enpcClass.TATARU] = 'processEvent010_2',
                [bahamut.enpcClass.SERANELIEN] = 'processEvent010_3',
                [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent010_4',
                [bahamut.enpcClass.NENEKANI] = 'processEvent010_5',
                [bahamut.enpcClass.GODFREY] = 'processEvent010_6',
                [bahamut.enpcClass.FENANA] = 'processEvent010_7',
                [bahamut.enpcClass.NONORU] = 'processEvent010_8',
            }
            -- The two lines that name the element take it as their one argument (rows 482, 488).
            local elementLines = { processEvent001_3 = true, processEvent001_6 = true }

            -- Guards the speaker binding by journal phase: each line belongs to one
            -- speaker at one phase, and Yoyoka, Maucolyn and the sylphs fall silent after the glow.
            it('answers the ward crowd and the atrium by journal phase', function()
                local quest = loadDispatchQuest(row)
                local everyone =
                {
                    bahamut.enpcClass.HEDYN,
                    bahamut.enpcClass.NANANOBY,
                    SHANGA_MESHANGA_CLASS_ID,
                    TROXIA_CLASS_ID,
                    bahamut.enpcClass.MEMEZOFU,
                    bahamut.enpcClass.YOYOKA,
                    bahamut.enpcClass.CENMIN,
                    bahamut.enpcClass.CLIAUX,
                    bahamut.enpcClass.MAUCOLYN,
                    bahamut.enpcClass.TATARU,
                    bahamut.enpcClass.SERANELIEN,
                    bahamut.enpcClass.SAHJA_ZHWAN,
                    bahamut.enpcClass.NENEKANI,
                    bahamut.enpcClass.GODFREY,
                    bahamut.enpcClass.FENANA,
                    bahamut.enpcClass.NONORU,
                }
                for _, sylph in ipairs(sylphs) do
                    everyone[#everyone + 1] = sylph
                end

                local cases =
                {
                    { prog = 0,  lines = offerLines },
                    { prog = 1,  lines = acceptedLines },
                    { prog = 5,  lines = {} },
                    { prog = 10, lines = deliveredLines },
                }
                for _, case in ipairs(cases) do
                    for _, classId in ipairs(everyone) do
                        -- Hedyn's Prog 0 and Prog 5 talks are the offer and the delivery beats.
                        if not (classId == bahamut.enpcClass.HEDYN and (case.prog == 0 or case.prog == 5)) then
                            local label = 'ENpc ' .. classId .. ' at Prog ' .. case.prog
                            local rec = driveHook(quest, 'onTalk', case.prog, classId, { counters = { [1] = 2 } })
                            local expected = case.lines[classId]
                            assertDelegated(rec, expected and { expected } or {}, label)
                            if expected ~= nil then
                                local args = rec.delegateArgs[expected]
                                if elementLines[expected] then
                                    assert(args.n == 1 and args[1] == 2, label .. ' passes the element')
                                else
                                    assert(args.n == 0, label .. ' passes nothing')
                                end
                            end

                            assert(rec.transition == nil and callsContain(rec, 'endEvent'),
                                label .. ' moves nothing and closes its window')
                        end
                    end
                end
            end)

            -- Guards the element name: Memezofu and Cliaux name the element the soil charges.
            it('names the rolled element in Memezofu\'s and Cliaux\'s lines', function()
                local quest = loadDispatchQuest(row)
                for element = 1, 6 do
                    for _, pair in ipairs(
                        {
                            { bahamut.enpcClass.MEMEZOFU, 'processEvent001_3' },
                            { bahamut.enpcClass.CLIAUX,   'processEvent001_6' },
                        }) do
                        local rec = driveHook(quest, 'onTalk', 1, pair[1], { counters = { [1] = element } })
                        local args = rec.delegateArgs[pair[2]]
                        assert(args ~= nil and args.n == 1 and args[1] == element,
                            pair[2] .. ' names element ' .. element)
                    end
                end
            end)

            -- Guards the crystal the soil charges: item 1000008 + e for text case e.
            it('charges the crystal of the rolled element and names it when short', function()
                local quest = loadDispatchQuest(row)
                for element = 1, 6 do
                    local held = talkSoil(quest, 1,
                        {
                            counters = { [1] = element },
                            crystals = { [crystalFor(element)] = 1 },
                            answers = { processEvent000_20 = 1 },
                        })
                    assert(#held.removed == 1 and held.removed[1] == 'removeItem:' .. crystalFor(element) .. 'x1',
                        'element ' .. element .. ' removes one of item ' .. crystalFor(element) .. ', got '
                        .. table.concat(held.removed, ','))
                    assert(held.delegateArgs['processEvent000_22'] == nil and #messagesWithId(held, 494) == 0,
                        'element ' .. element .. ' is not short')

                    local other = crystalFor(element % 6 + 1)
                    local short = talkSoil(quest, 1,
                        {
                            counters = { [1] = element },
                            crystals = { [other] = 1 },
                            answers = { processEvent000_20 = 1 },
                        })
                    assert(#short.messages == 2 and short.messages[1].id == 489 and short.messages[2].id == 494,
                        'element ' .. element .. ' short talk sends rows 489 then 494, got '
                        .. table.concat(callsMatching(short, '^gameMessage:'), ','))
                    local line = short.messages[2]
                    assert(line.params.n == 1 and line.params[1] == element,
                        'element ' .. element .. ' names itself as the missing crystal')
                    assert(#callsMatching(short, '^delegateEvent:processEvent000_22$') == 0,
                        'the client never runs 000_22 for element ' .. element)
                    assert(#short.removed == 0 and short.crystals[other] == 1,
                        'another element\'s crystal is never taken for element ' .. element)
                end

                assert(bahamut.item.FIRE_CRYSTAL == crystalFor(1) and bahamut.item.WATER_CRYSTAL == crystalFor(6),
                    'the crystal rows run fire to water from 1000009')
            end)

            local function assertSoilLine(message, textId, owned, label)
                assert(message ~= nil and not message.withActor and message.owner == owned
                    and message.id == textId and message.channel == bahamut.messageType.SYSTEM
                    and message.params.n == 0,
                    label .. ' is row ' .. textId .. ' as a system line owned by the quest, got '
                    .. tostring(message and message.id))
            end

            -- Guards the bury state machine against the mocked clock.
            it('asks before a bury and changes nothing on a decline', function()
                local quest = loadDispatchQuest(row)
                local route = bahamut.test.dispatch.npcRoute(quest, MOR_DHONA, 'Man304_Soil_1')
                local rec, player, owned = makeDutyFixture(1,
                    {
                        zoneId = MOR_DHONA,
                        counters = { [1] = 1 },
                        crystals = { [crystalFor(1)] = 1 },
                        answers = { processEvent000_20 = 2 },
                    })
                withClient(rec, function() route.onTrigger(player, newNpc(soilClasses[1]), owned) end)
                assert(#rec.messages == 1, 'a declined ask sends only the warm-soil line')
                assertSoilLine(rec.messages[1], bahamut.questText.foreverTaken.SOIL_HERE_ESPECIALLY_WARM_OPTIMAL,
                    owned, 'the declined ask')
                assert(bahamut.questText.foreverTaken.SOIL_HERE_ESPECIALLY_WARM_OPTIMAL == 489,
                    'the warm-soil line is man304 row 489')
                assertDelegated(rec, { 'processEvent000_20' }, 'the declined ask')
                assert(#rec.removed == 0 and #callsMatching(rec, '^setFlag:') == 0
                    and #callsMatching(rec, '^setCharVar:') == 0,
                    'a declined ask removes, flags and writes nothing')
                assertCallOrder(rec, { 'gameMessage:489', 'delegateEvent:processEvent000_20', 'endEvent' },
                    'the declined ask')
            end)

            -- The client's 000_22 calls an undefined method, so the server prints row 494 itself.
            it('names the missing crystal when the player is short', function()
                local quest = loadDispatchQuest(row)
                local route = bahamut.test.dispatch.npcRoute(quest, MOR_DHONA, 'Man304_Soil_1')
                local rec, player, owned = makeDutyFixture(1,
                    {
                        zoneId = MOR_DHONA,
                        counters = { [1] = 5 },
                        answers = { processEvent000_20 = 1 },
                    })
                withClient(rec, function() route.onTrigger(player, newNpc(soilClasses[1]), owned) end)
                assert(#rec.messages == 2, 'a short bury sends the warm-soil line and the short line')
                assertSoilLine(rec.messages[1], 489, owned, 'the short bury opener')
                local line = rec.messages[2]
                assert(not line.withActor and line.owner == owned and line.id == 494
                    and line.channel == bahamut.messageType.SYSTEM and line.params.n == 1 and line.params[1] == 5,
                    'the short line is row 494 owned by the quest naming element 5, got '
                    .. tostring(line.id) .. ' with ' .. tostring(line.params.n) .. ' params')
                assert(bahamut.questText.foreverTaken.NO_ELEMENT_CRYSTALS_TO_BURY == 494,
                    'the short line is man304 row 494')
                assertDelegated(rec, { 'processEvent000_20' }, 'the short bury')
                assert(#callsMatching(rec, '^delegateEvent:processEvent000_22$') == 0,
                    'a short bury never delegates 000_22')
                assertCallOrder(rec, { 'gameMessage:489', 'delegateEvent:processEvent000_20', 'gameMessage:494', 'endEvent' },
                    'the short bury')
                assert(#callsMatching(rec, '^setFlag:') == 0 and #callsMatching(rec, '^setCharVar:') == 0,
                    'a short bury flags and writes nothing')
            end)

            it('buries a crystal silently and starts the drain clock', function()
                local quest = loadDispatchQuest(row)
                local rec = talkSoil(quest, 3,
                    {
                        counters = { [1] = 2 },
                        crystals = { [crystalFor(2)] = 1 },
                        answers = { processEvent000_20 = 1 },
                    })
                assert(#rec.messages == 1 and rec.messages[1].id == 489, 'a bury sends only the warm-soil line')
                assert(#messagesWithId(rec, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a bury obtains nothing')
                assert(#rec.removed == 1 and rec.crystals[crystalFor(2)] == 0, 'a bury takes one crystal')
                assert(isFlagSet(rec, 'Buried3'), 'the bury records point 3')
                assert(rec.vars[drainVar(3)] == NOW + DRAIN_SECONDS,
                    'the bury ripens point 3 at ' .. (NOW + DRAIN_SECONDS) .. ', got ' .. tostring(rec.vars[drainVar(3)]))
                assert(rec.transition == nil, 'a bury moves no phase')
                assertCallOrder(rec,
                    {
                        'gameMessage:489',
                        'delegateEvent:processEvent000_20',
                        'removeItem:' .. crystalFor(2) .. 'x1',
                        'setFlag:Buried3=true',
                        'setCharVar:' .. drainVar(3) .. '=' .. (NOW + DRAIN_SECONDS),
                        'endEvent',
                        'updateENpcs',
                    }, 'the bury')
            end)

            it('answers a draining point with row 493 and writes nothing', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(1,
                    {
                        zoneId = MOR_DHONA,
                        flagNames = { 'Buried2' },
                        counters = { [1] = 1 },
                        vars = { [drainVar(2)] = NOW + DRAIN_SECONDS },
                        now = NOW + DRAIN_SECONDS - 1,
                    })
                local route = bahamut.test.dispatch.npcRoute(quest, MOR_DHONA, 'Man304_Soil_2')
                withClient(rec, function() route.onTrigger(player, newNpc(soilClasses[2]), owned) end)
                assert(#rec.messages == 1, 'a draining point sends one line')
                assertSoilLine(rec.messages[1], bahamut.questText.foreverTaken.CRYSTAL_BURIED_HERE_HAS_YET, owned,
                    'the draining point')
                assert(bahamut.questText.foreverTaken.CRYSTAL_BURIED_HERE_HAS_YET == 493,
                    'the draining line is man304 row 493')
                assert(#rec.delegated == 0, 'a draining point plays nothing')
                assertCalls(rec, { 'gameMessage:493', 'endEvent' }, 'the draining point')
            end)

            it('collects a ripe point with the obtain line and no count', function()
                local quest = loadDispatchQuest(row)
                local rec = talkSoil(quest, 2,
                    {
                        flagNames = { 'Buried2' },
                        counters = { [0] = 1, [1] = 1 },
                        vars = { [drainVar(2)] = NOW + DRAIN_SECONDS },
                        now = NOW + DRAIN_SECONDS,
                    })
                local line = rec.messages[1]
                assert(#rec.messages == 1 and line.id == bahamut.gameMessage.OBTAIN_KEY_ITEM
                    and line.owner == rec.worldMaster and not line.withActor
                    and line.channel == bahamut.messageType.SYSTEM
                    and line.params.n == 1 and line.params[1] == bahamut.item.UNASPECTED_CRYSTAL,
                    'a ripe point obtains item 11000096 from the world master')
                assert(bahamut.gameMessage.OBTAIN_KEY_ITEM == 25117 and bahamut.item.UNASPECTED_CRYSTAL == 11000096,
                    'the obtain line is 25117 with the unaspected crystal')
                assert(rec.counters[0] == 2 and isFlagSet(rec, 'Collected2') and not isFlagSet(rec, 'Buried2')
                    and rec.vars[drainVar(2)] == 0,
                    'the collect counts it, marks point 2 collected, and clears the bury')
                assert(#rec.delegated == 0 and rec.transition == nil, 'collects one to four play and move nothing')
                assertCallOrder(rec,
                    {
                        'gameMessage:25117',
                        'setCounter:0=2',
                        'setFlag:Collected2=true',
                        'setFlag:Buried2=false',
                        'setCharVar:' .. drainVar(2) .. '=0',
                        'endEvent',
                        'updateENpcs',
                    },
                    'the ripe collect')
            end)

            -- Guards the fifth collect: its Lua messages are exactly the obtain
            -- line, and canCompleteQuest keeps the engine's "objectives complete!" out.
            it('sends only the obtain line on the fifth collect', function()
                local quest = loadDispatchQuest(row)
                local rec = driveStep(quest, storyBeats[2])
                assert(#rec.messages == 1 and rec.messages[1].id == bahamut.gameMessage.OBTAIN_KEY_ITEM,
                    'the fifth collect sends 25117 alone')
                assert(#messagesWithId(rec, 25225) == 0 and #messagesWithId(rec, 25226) == 0,
                    'the fifth collect sends no completion or tally line')
                assert(callIndex(rec, 'delegateEvent:processEvent000_21') < callIndex(rec, 'transition:crystals:gathered'),
                    'the empty stub completes a client round trip before the transition')
            end)

            it('never answers canCompleteQuest true', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 1, 5, 10, 20, 25, 26 }) do
                    for _, crystals in ipairs({ 0, 5 }) do
                        local _, player = makeFixture(prog, { counters = { [0] = crystals } })
                        assert(quest.canCompleteQuest(player) == false,
                            'Prog ' .. prog .. ' with ' .. crystals .. ' crystals answers false')
                    end
                end
            end)

            it('closes a collected point without a word', function()
                local quest = loadDispatchQuest(row)
                local rec = talkSoil(quest, 1, { flagNames = { 'Collected1' }, counters = { [0] = 1, [1] = 1 } })
                assertCalls(rec, { 'endEvent' }, 'a collected point')
            end)

            -- Guards the point rows: each answers with the "!" until collected, and drops its
            -- marker at the bury (imM0bp7VAmA 00:01:23).
            it('arms each soil point until it is collected and marks it until the bury', function()
                local quest = loadDispatchQuest(row)
                local icon = bahamut.questIcon
                for point, classId in ipairs(soilClasses) do
                    local marker = 11001607 + point - 1
                    local cases =
                    {
                        { state = 'fresh', flagNames = {}, icon = icon.MAP, talk = true, marked = true },
                        {
                            state = 'buried',
                            flagNames = { 'Buried' .. point },
                            icon = icon.MAP,
                            talk = true,
                            marked = false,
                        },
                        {
                            state = 'collected',
                            flagNames = { 'Collected' .. point },
                            icon = icon.NONE,
                            talk = false,
                            marked = false,
                        },
                    }
                    for _, case in ipairs(cases) do
                        local label = 'point ' .. point .. ' ' .. case.state
                        local rec = derive(quest, 1, { zoneId = MOR_DHONA, flagNames = case.flagNames })
                        assert(rec.icons[classId] == case.icon and rec.talked[classId] == case.talk,
                            label .. ' carries icon ' .. case.icon .. ' and talk ' .. tostring(case.talk))
                        local expected = {}
                        for other = 11001607, 11001611 do
                            if other ~= marker or case.marked then
                                expected[#expected + 1] = other
                            end
                        end

                        assertMarkers(markersAt(quest, 1, { zoneId = MOR_DHONA, flagNames = case.flagNames }),
                            expected, label)
                    end
                end
            end)

            -- Guards the marker set against data/journal_markers.yaml.
            it('marks one destination per journal phase', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { prog = 0, expected = { 11001603 },       label = 'journal 1 in the ward' },
                    {
                        prog = 0,
                        opts = { zoneId = GRIDANIA_206 },
                        expected = { 11001601 },
                        label = 'journal 1 outside the ward',
                    },
                    {
                        prog = 1,
                        opts = { zoneId = MOR_DHONA },
                        expected = { 11001607, 11001608, 11001609, 11001610, 11001611 },
                        label = 'journal 0',
                    },
                    { prog = 5, expected = { 11001603 },       label = 'journal 5 in the ward' },
                    { prog = 5, opts = { zoneId = MOR_DHONA }, expected = { 11001601 },        label = 'journal 5 outside' },
                    {
                        prog = 5,
                        opts = { level = QUEST_LEVEL - 1 },
                        expected = { 11001603 },
                        label = 'journal 5 below the level',
                    },
                    { prog = 10, opts = { zoneId = ULDAH },          expected = { 11001605 }, label = 'journal 10 outside' },
                    {
                        prog = 10,
                        opts = { zoneId = MERCHANTS_WARD },
                        expected = { 11001606 },
                        label = 'journal 10 in the Sands',
                    },
                    { prog = 20, opts = { zoneId = MERCHANTS_WARD }, expected = {},           label = 'journal 20' },
                    { prog = 25, opts = { zoneId = ULDAH },          expected = {},           label = 'journal 25' },
                }
                for _, case in ipairs(cases) do
                    assertMarkers(markersAt(quest, case.prog, case.opts), case.expected, case.label)
                end
            end)

            -- Guards the Ul'dah archway: into the level-12 Sands copy at 10, 20 and 25, and only
            -- from the city archway, not its zone-180 market copies.
            it('pushes the Ul\'dah archway into the level-12 Waking Sands', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 10, 20, 25 }) do
                    local label = 'the archway at Prog ' .. prog
                    local rec = driveHook(quest, 'onPush', prog, bahamut.enpcClass.MARKET_ENTRANCE, { zoneId = ULDAH })
                    local warp = rec.zoneChange
                    assert(warp ~= nil and warp.zoneId == MERCHANTS_WARD and warp.area == SANDS_AREA
                        and warp.level == 12 and warp.spawnType == 15,
                        label .. ' enters level 12, got ' .. tostring(warp and warp.level))
                    assertLanding(warp, SANDS_ENTRY, label)
                    assertCalls(rec, { 'endEvent', 'changeZone' }, label)

                    local city = derive(quest, prog, { zoneId = ULDAH })
                    local market = derive(quest, prog, { zoneId = 180 })
                    assert(city.pushed[bahamut.enpcClass.MARKET_ENTRANCE] == true
                        and market.pushed[bahamut.enpcClass.MARKET_ENTRANCE] == false,
                        label .. ' pushes only in zone 175')
                end
            end)

            -- Guards the relaunch: a relog at Prog 20 drops the content area, so the hall
            -- launches again without the scene or a second milestone.
            it('relaunches the assembly from the hall at Prog 20 without the scene', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 20, bahamut.enpcClass.SANDS_HALL_TRIGGER,
                    { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, privateAreaType = 12 })
                assert(#rec.delegated == 0 and rec.transition == nil, 'the relaunch plays and records nothing')
                assertCallOrder(rec, withLaunch({ 'endEvent' }), 'the relaunch')
                assertLanding(rec.contentWarps[1], ASSEMBLY_LANDING, 'the relaunch')
                assert(rec.contentWarps[1].spawnType == 16, 'the relaunch warps with spawn type 16')

                for _, prog in ipairs({ 5, 25 }) do
                    local idle = driveHook(quest, 'onPush', prog, bahamut.enpcClass.SANDS_HALL_TRIGGER,
                        { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, privateAreaType = 12 })
                    assertCalls(idle, { 'endEvent', 'updateENpcs' }, 'the hall trigger at Prog ' .. prog)
                end
            end)

            -- Guards the ward doors: a holder without Teleport leaves by the exit and
            -- reaches the reception room, in the ward copy and in the Sands.
            it('moves through the ward and Sands doors on the move ask', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                for _, prog in ipairs({ 0, 1, 5, 10 }) do
                    for _, zoneId in ipairs({ PEASANTS_WARD, MERCHANTS_WARD }) do
                        local where = 'Prog ' .. prog .. ' in zone ' .. zoneId
                        for _, door in ipairs({ enpc.SANDS_EXIT_DOOR, enpc.OFFICE_WEST_DOOR, enpc.OFFICE_EAST_DOOR }) do
                            local declined = driveHook(quest, 'onPush', prog, door,
                                { zoneId = zoneId, privateArea = SANDS_AREA, answers = { eventDoorMoveAsk = 2 } })
                            assertCalls(declined, { 'eventDoorMoveAsk', 'endEvent' },
                                'a declined ask at door ' .. door .. ', ' .. where)
                        end

                        local function push(door)
                            return driveHook(quest, 'onPush', prog, door,
                                { zoneId = zoneId, privateArea = SANDS_AREA, answers = { eventDoorMoveAsk = 1 } })
                        end
                        local exit = push(enpc.SANDS_EXIT_DOOR)
                        assertCalls(exit, { 'eventDoorMoveAsk', 'endEvent', 'changeZone' }, 'the exit, ' .. where)
                        local warp = exit.zoneChange
                        if zoneId == PEASANTS_WARD then
                            assert(warp.zoneId == GRIDANIA_206 and warp.area == nil and warp.level == 0
                                and warp.spawnType == 15,
                                'the ward exit leaves for public Gridania, ' .. where)
                            assertLanding(warp, ARCHWAY_EXIT, 'the ward exit, ' .. where)
                        else
                            assert(warp.zoneId == ULDAH and warp.area == nil and warp.level == 0
                                and warp.spawnType == 15,
                                'the Sands exit leaves for public Ul\'dah, ' .. where)
                            assertLanding(warp, ULDAH_LANDING, 'the Sands exit, ' .. where)
                        end

                        local west = push(enpc.OFFICE_WEST_DOOR)
                        assertCalls(west, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'the west door, ' .. where)
                        assertLanding(west.warps[1],
                            zoneId == PEASANTS_WARD and WARD_WEST_OFFICE_LANDING or WEST_OFFICE_LANDING,
                            'the west door, ' .. where)
                        local east = push(enpc.OFFICE_EAST_DOOR)
                        assertCalls(east, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'the east door, ' .. where)
                        assertLanding(east.warps[1], EAST_OFFICE_LANDING, 'the east door, ' .. where)
                    end
                end
            end)

            it('declares the three doors as NONE push rows while the holder can stand in the ward', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                for _, case in ipairs(
                    {
                        { prog = 0,  armed = true }, { prog = 1, armed = true }, { prog = 5, armed = true },
                        { prog = 10, armed = true }, { prog = 20, armed = false }, { prog = 25, armed = false },
                    }) do
                    local rec = derive(quest, case.prog)
                    local label = 'journal ' .. journalFor(case.prog)
                    for _, door in ipairs({ enpc.SANDS_EXIT_DOOR, enpc.OFFICE_WEST_DOOR, enpc.OFFICE_EAST_DOOR }) do
                        if case.armed then
                            assert(rec.icons[door] == bahamut.questIcon.NONE and rec.pushed[door] == true
                                and rec.talked[door] == false,
                                label .. ' arms door ' .. door .. ' as a NONE push row')
                        else
                            assert(rec.icons[door] == nil, label .. ' declares no door ' .. door)
                        end
                    end
                end
            end)

            -- Guards the atrium topic: the atrium lines run through the engine hook, so Tataru's reselect
            -- topic never lists this quest.
            it('keeps this quest off Tataru\'s topic list', function()
                local quest = loadDispatchQuest(row)
                local _, player, owned = makeFixture(10, { zoneId = MERCHANTS_WARD })
                assert(quest.isTalkTopicOffered(player, owned, newNpc(bahamut.enpcClass.TATARU)) == false,
                    'Tataru lists no Forever Taken topic')
                assert(quest.isTalkTopicOffered(player, owned, newNpc(bahamut.enpcClass.HEDYN)) == true,
                    'any other speaker keeps the quest\'s talk')
            end)

            -- Guards the veil lift in the content: the notice lifts the loading veil and parks nothing.
            it('lifts the veil on the content notice at Prog 20 and parks nothing', function()
                local quest = loadDispatchQuest(row)
                local rec, player = makeDutyFixture(20, { zoneId = MERCHANTS_WARD, privateArea = ASSEMBLY_CONTENT })
                withClient(rec, function() quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent') end)
                assertCalls(rec, { 'delegateEvent:questBaseRewardSeting', 'endEvent', 'updateENpcs' }, 'the Prog 20 veil')
                assert(rec.transition == nil, 'the veil lift moves nothing')
            end)

            it('pays nothing on a notice before the companion talk', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 25, flagNames = {},                    label = 'a Prog 25 notice without the scene' },
                        { prog = 20, flagNames = { 'RewardSceneSeen' }, label = 'a Prog 20 notice' },
                    }) do
                    local rec, player, owned = makeDutyFixture(case.prog, { zoneId = ULDAH, flagNames = case.flagNames })
                    local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                    assertCalls(rec, { 'endEvent' }, case.label)
                    assert(#paid == 0, case.label .. ' pays nothing')
                end
            end)

            -- Guards the payout (GF6LZnzhPRM 00:12:37.7, 00:12:42.7): the veil, the release,
            -- the panel and the completion, once, with no pearl and no item, then the silent
            -- Lord Errant grant.
            it('pays the reward and completes the quest on the after-warp notice', function()
                local quest = loadDispatchQuest(row)
                assert(quest.afterWarpDirector == 'AfterQuestWarpDirector', 'the reward rides the shared notice director')
                local rec, player, owned = makeDutyFixture(25, { zoneId = ULDAH, flagNames = { 'RewardSceneSeen' } })
                local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assertCallOrder(rec, storyBeats[6].order, 'the after-warp notice')
                local release = messagesWithId(rec, bahamut.gameMessage.UNBOUND_FROM_DUTY)
                assert(#release == 1 and release[1].owner == rec.worldMaster
                    and release[1].channel == bahamut.messageType.SYSTEM and release[1].params.n == 0,
                    'the release is one plain system line from the world master')
                local panel = rec.delegateArgs['sqrwa']
                assert(panel.n == 4 and panel[1] == 26500 and panel[2] == 1 and panel[3] == 1 and panel[4] == 2,
                    'the reward panel carries the declared exp and (1, 1, 2)')
                assert(#paid == 1 and paid[1].exp == 26500 and paid[1].gil == 102000
                    and paid[1].npcLinkshells == nil and paid[1].items == nil,
                    'the notice pays 26500 exp and 102000 gil once, with no pearl and no item')
                assert(rec.completed == FOREVER_TAKEN and rec.addedQuest == LORD_ERRANT
                    and rec.addedQuestSilent == true,
                    'the notice completes the quest and grants Lord Errant silently')
                assertCallOrder(rec,
                    {
                        'transition:completion:event',
                        'completeQuest:' .. FOREVER_TAKEN,
                        'addQuest:' .. LORD_ERRANT,
                        'sequelStart',
                    },
                    'the completion precedes the grant, which precedes the sequel\'s start')

                local repeated = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assert(#repeated == 0, 'a repeated notice pays nothing')
            end)

            -- Guards the lost-notice fallback: Minfilia pays in the level-12 copy.
            it('pays the reward from Minfilia when the notice is lost', function()
                local quest = loadDispatchQuest(row)
                local route, _, section = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Man300_Ws_Minfilia')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes Man300_Ws_Minfilia')
                assert(section.priority == bahamut.questPriority.ACTIVE, 'the fallback answers at ACTIVE priority')
                local rec, player, owned = makeDutyFixture(25,
                    {
                        zoneId = MERCHANTS_WARD,
                        privateArea = SANDS_AREA,
                        privateAreaType = 12,
                        flagNames = { 'RewardSceneSeen' },
                    })
                assert(section.check(player, 25, owned) == true and section.check(player, 20, owned) == false,
                    'the fallback answers Prog 25 alone')
                local minfilia = newNpc(bahamut.enpcClass.MINFILIA)
                local paid = withRecorders(rec, function() route.onTrigger(player, minfilia, owned) end)
                assertCallOrder(rec,
                    {
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. FOREVER_TAKEN,
                        'endEvent',
                    }, 'the fallback')
                assert(#paid == 1 and paid[1].exp == 26500 and paid[1].gil == 102000,
                    'the fallback pays the declared reward once')
                assert(rec.addedQuest == LORD_ERRANT and rec.addedQuestSilent == true,
                    'the fallback grants Lord Errant silently')
                assert(#messagesWithId(rec, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0,
                    'the fallback sends no release line')
                for _, exit in ipairs(exitCalls) do
                    assert(not callsContain(rec, exit), 'the fallback moves no one')
                end

                local repeated = withRecorders(rec, function() route.onTrigger(player, minfilia, owned) end)
                assert(#repeated == 0, 'a repeated fallback talk pays nothing')
            end)

            -- Guards the linkshell at the completion: the engine drops the quest row but not the linkshell,
            -- so an unread summons must end before completeQuest or the pearl glows for good.
            it('ends an unread Ashcrown summons before completing the quest', function()
                local quest = loadDispatchQuest(row)
                local notice, noticePlayer, noticeOwned = makeDutyFixture(25,
                    { zoneId = ULDAH, flagNames = { 'RewardSceneSeen' }, npcLsFrom = ASHCROWN_CONSORTIUM })
                withRecorders(notice, function() quest.onNotice(noticePlayer, noticeOwned, nil) end)

                local route = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Man300_Ws_Minfilia')
                local fallback, fallbackPlayer, fallbackOwned = makeDutyFixture(25,
                    {
                        zoneId = MERCHANTS_WARD,
                        privateArea = SANDS_AREA,
                        privateAreaType = 12,
                        flagNames = { 'RewardSceneSeen' },
                        npcLsFrom = ASHCROWN_CONSORTIUM,
                    })
                withRecorders(fallback, function()
                    route.onTrigger(fallbackPlayer, newNpc(bahamut.enpcClass.MINFILIA), fallbackOwned)
                end)

                for _, case in ipairs({ { rec = notice, label = 'the notice' }, { rec = fallback, label = 'the fallback' } }) do
                    assert(case.rec.completed == FOREVER_TAKEN and case.rec.indexAtCompletion == 0,
                        case.label .. ' completes with the Ashcrown linkshell ended')
                    assertCallOrder(case.rec, { 'endOfNpcLsMsgs', 'completeQuest:' .. FOREVER_TAKEN }, case.label)
                end
            end)

            it('cues Minfilia with the reward plate only in the level-12 Sands', function()
                local quest = loadDispatchQuest(row)
                local atrium = derive(quest, 25, { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, privateAreaType = 12 })
                assert(atrium.icons[bahamut.enpcClass.MINFILIA] == bahamut.questIcon.PLATE,
                    'Minfilia carries the plate in level 12')
                local public = derive(quest, 25, { zoneId = MERCHANTS_WARD })
                assert(public.icons[bahamut.enpcClass.MINFILIA] == bahamut.questIcon.NONE,
                    'Minfilia carries nothing in public zone 181')
                local lobby = derive(quest, 25, { zoneId = MERCHANTS_WARD, privateArea = SANDS_AREA, privateAreaType = 11 })
                assert(lobby.icons[bahamut.enpcClass.MINFILIA] == bahamut.questIcon.NONE,
                    'Minfilia carries nothing in the level-11 copy')
            end)

            -- Guards the journal parameters: parameter 1 is the crystals collected, which the
            -- item line reads below 10, and rows 214, 216 and 217 read the nickname.
            it('reports the crystal count and the nickname as journal parameters', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 1, 5, 10, 20, 25 }) do
                    for _, counter in ipairs({ 0, 3, 5 }) do
                        local _, player, owned = makeFixture(prog, { counters = { [0] = counter } })
                        local a, b, c, d, e, f = quest.getJournalInformation(player, owned)
                        assert(a == counter and b == 0 and c == 0 and d == 0 and e == 0 and f == COMPANION_NICKNAME,
                            'Prog ' .. prog .. ' counter ' .. counter .. ' reports (' .. counter
                            .. ', 0, 0, 0, 0, nickname), got (' .. tostring(a) .. ', ' .. tostring(b) .. ', '
                            .. tostring(c) .. ', ' .. tostring(d) .. ', ' .. tostring(e) .. ', ' .. tostring(f) .. ')')
                    end
                end
            end)

            -- The offer gate the chain never consults, since Toll's payout grants the quest.
            it('offers the quest only to a Toll finisher at the level gate', function()
                local quest = loadDispatchQuest(row)
                local finished = { [TOLL_OF_THE_WARDEN] = true }
                local cases =
                {
                    { opts = { holds = false, completedQuests = finished }, offered = true,  label = 'a finisher' },
                    {
                        opts = { holds = false, completedQuests = finished, level = QUEST_LEVEL - 1 },
                        offered = false,
                        label = 'a finisher below the gate',
                    },
                    { opts = { holds = false },                             offered = false, label = 'a stranger' },
                    { opts = { completedQuests = finished },                offered = false, label = 'a holder' },
                }
                for _, case in ipairs(cases) do
                    local _, player = makeFixture(0, case.opts)
                    assert(quest.canAcceptQuest(player) == case.offered,
                        case.label .. ' is ' .. (case.offered and '' or 'not ') .. 'offered the quest')
                end
            end)
        end,
    },
    {
        name = 'Lord Errant',
        questPath = 'scripts/quests/main_scenario/09_Lord_Errant.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Lord Errant
            -----------------------------------

            -- The quest registers its three Parley captives at load, and its
            -- pearl pack clamps through bahamut.utils.clamp.
            dofile('scripts/utils/utils.lua')
            dofile('scripts/enum/parley.lua')
            dofile('scripts/globals/parley.lua')
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/quest_graphic.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/data/instance_routes.lua')

            local LORD_ERRANT = bahamut.quest.mainScenario.LORD_ERRANT
            local OF_MEN_THEY_SING = bahamut.quest.mainScenario.OF_MEN_THEY_SING
            local FOREVER_TAKEN = bahamut.quest.mainScenario.FOREVER_TAKEN
            local ULDAH = bahamut.zone.ULDAH
            local ULDAH_209 = bahamut.zone.ULDAH_209
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local SOUTHERN_THANALAN = bahamut.zone.SOUTHERN_THANALAN
            local THE_BOWL_OF_EMBERS = bahamut.zone.THE_BOWL_OF_EMBERS
            local PATH_OF_THE_TWELVE = bahamut.npcLinkshell.PATH_OF_THE_TWELVE
            local ASHCROWN_CONSORTIUM = bahamut.npcLinkshell.ASHCROWN_CONSORTIUM

            -- data/quests.yaml row 110017: the quest gates on class level 38.
            local QUEST_LEVEL = 38

            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4
            local COMPANION_NICKNAME = 'Corwin'
            -- Conjurer is class 23 and owns negotiationItem row 1023; class 1 owns none.
            local CONJURER_CLASS_ID = 23
            local ROWLESS_CLASS_ID = 1

            local GOLD_COURT_CONTENT = 'SimpleContentMan30801'
            local CELL_CONTENT = 'SimpleContentMan30802'
            local BOWL_CONTENT = 'SimpleContentMan30803'
            local CAPTIVES_SIGNAL = 'man308CaptivesStopped'
            local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan30803.winSignal

            -- The Gold Court trigger spawn row 3072, with no facing; the content's companion post stands
            -- four yalms past it.
            local GOLD_COURT_ENTRY = { x = -147.633, y = 198.000, z = 160.064, rot = 0.000 }
            local CELL_ENTRY = { x = 1000.714, y = 308.565, z = 985.779, rot = 1.541 }
            local BOWL_ENTRY = { x = 2533.785, y = 249.349, z = 2213.483, rot = -1.758 }
            local GATES_LANDING = { x = 1217.650, y = 311.707, z = 776.001, rot = -0.931 }
            local ULDAH_STREET = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

            -- Row 110017 keys its text on journal 0, 5, 10 and 20, so the journal trails the Prog.
            local journalByProg = { [0] = 1, [5] = 0, [10] = 5, [15] = 10, [25] = 15, [35] = 20, [36] = 20 }

            local function journalFor(prog)
                return journalByProg[prog] or prog
            end

            -- The fixture keeps flags by bit, the way a legacy handle does, and
            -- names them through the loaded definition.
            local function flagBit(name)
                local definition = Quest.getByQuestId(LORD_ERRANT)
                assert(definition ~= nil and definition.flags[name] ~= nil,
                    'Lord Errant declares flag ' .. tostring(name))
                return definition.flags[name]
            end

            local function flagName(bit)
                local definition = Quest.getByQuestId(LORD_ERRANT)
                for name, declared in pairs(definition and definition.flags or {}) do
                    if declared == bit then
                        return name
                    end
                end

                return tostring(bit)
            end

            local function isFlagSet(rec, name)
                return rec.flags[flagBit(name)] == true
            end

            -- A step table is driven more than once, so the fixture consumes copies.
            local function copyOf(source)
                local copy = {}
                for key, value in pairs(source or {}) do
                    copy[key] = value
                end

                return copy
            end

            local function makeFixture(prog, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    prog = prog,
                    phase = opts.phase or journalFor(prog),
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    warps = {},
                    contentWarps = {},
                    applied = copyOf(opts.applied),
                    messages = {},
                    npcLs = {},
                    parks = {},
                    signals = copyOf(opts.signals),
                    -- CharVars other than the Prog and the flags, keyed by their full name.
                    vars = copyOf(opts.vars),
                    counters = copyOf(opts.counters),
                    level = opts.level or QUEST_LEVEL,
                    activeClassId = opts.activeClassId or CONJURER_CLASS_ID,
                    zoneId = opts.zoneId or SOUTHERN_THANALAN,
                    privateArea = opts.privateArea,
                    privateAreaType = opts.privateAreaType or 1,
                    holds = opts.holds ~= false,
                    completedQuests = opts.completedQuests or {},
                    worldMaster = { actorId = 0x5FF80001 },
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_ID,
                            skin = 5,
                            personality = COMPANION_PERSONALITY,
                            coordinate = 1,
                            nickname = COMPANION_NICKNAME,
                        },
                }
                for _, name in ipairs(opts.flagNames or {}) do
                    rec.flags[flagBit(name)] = true
                end

                local owned
                owned =
                {
                    questId = LORD_ERRANT,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setFlag:' .. flagName(bit) .. '=' .. tostring(value)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    -- The journal-only write, apart from the milestone a transition spends.
                    nextPhase = function(_self, value)
                        rec.phase = value
                        rec.calls[#rec.calls + 1] = 'nextPhase:' .. tostring(value)
                    end,
                    getCounter = function(_self, index) return rec.counters[index] or 0 end,
                    setCounter = function(_self, index, value)
                        rec.counters[index] = value
                        rec.calls[#rec.calls + 1] = 'setCounter:' .. tostring(index) .. '=' .. tostring(value)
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
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function(_self, id)
                        if rec.holds and id == LORD_ERRANT then
                            return owned
                        end

                        return nil
                    end,
                    hasQuest = function(_self, id) return rec.holds and id == LORD_ERRANT end,
                    hasCompletedQuest = function(_self, id) return rec.completedQuests[id] == true end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name) .. '=' .. tostring(value)
                    end,
                    getClassLevel = function() return rec.level end,
                    getClass = function() return rec.activeClassId end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = rec.privateAreaType }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    getActorInInstance = function() return nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    runEventFunction = function(_self, verb, _owner, _actor, eventName, ...)
                        rec.delegated[#rec.delegated + 1] = eventName
                        rec.delegateArgs[eventName] = { ... }
                        rec.calls[#rec.calls + 1] = tostring(verb) .. ':' .. tostring(eventName)
                    end,
                    addQuest = function(_self, id, silent)
                        rec.addedQuest = id
                        rec.addedQuestSilent = silent
                        rec.calls[#rec.calls + 1] = 'addQuest:' .. tostring(id)
                    end,
                    completeQuest = function(_self, id)
                        rec.completed = id
                        rec.calls[#rec.calls + 1] = 'completeQuest:' .. tostring(id)
                    end,
                    -- The trailing parameters are the macro's string arguments.
                    sendGameMessageLocalizedDisplayName = function(_self, owner, textId, channel, displayId, ...)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'displayId',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            displayId = displayId,
                            params = { n = select('#', ...), ... },
                        }
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                    end,
                    sendGameMessageCustomSender = function(_self, owner, textId, channel, sender)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'customSender',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            sender = sender,
                        }
                        rec.calls[#rec.calls + 1] = 'npcLsCustom:' .. tostring(textId)
                    end,
                    -- The with-actor overload leads with two actor handles, the
                    -- plain one with the text owner.
                    sendGameMessage = function(_self, a, b, ...)
                        local entry
                        if type(a) == 'table' and type(b) == 'table' then
                            local id, channel = ...
                            entry =
                            {
                                withActor = true,
                                source = a,
                                owner = b,
                                id = id,
                                channel = channel,
                                params = { n = math.max(select('#', ...) - 2, 0), select(3, ...) },
                            }
                        else
                            entry =
                            {
                                withActor = false,
                                owner = a,
                                id = b,
                                channel = (...),
                                params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                            }
                        end

                        rec.messages[#rec.messages + 1] = entry
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(entry.id)
                    end,
                }
                return rec, player, owned
            end

            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the content-area factory, the director the
            -- area hands back, and the notice kick that rides the warp flush.
            -- No area names a source, so the player's zone is the factory.
            local function installDutyMocks(rec, player)
                local director =
                {
                    startDirector = function(_self, flag)
                        rec.calls[#rec.calls + 1] = 'startDirector:' .. tostring(flag)
                    end,
                }
                rec.director = director
                player.getZone = function()
                    return
                    {
                        createContentArea = function(_self, _player, path, actor, content, directorPath, zoneId)
                            rec.areas[#rec.areas + 1] =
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
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing.
            local NO_ANSWER = {}

            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getWorldMaster = _G.getWorldMaster,
                }
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { n = select('#', ...), ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getWorldMaster = function() return rec.worldMaster end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getWorldMaster = saved.getWorldMaster
            end

            -- The waiter parks on the captive pair while CaptivesStopped is unset
            -- and on the win alone once it is set, both at Prog 25. The queue
            -- answers each park in order; an entry may set flags first, as the
            -- Parley handler and the Bowl tick do before their signals. A name
            -- the park does not hold never wakes it, as the engine stashes it. An
            -- exhausted queue or a stashed name moves the Prog off the duty,
            -- which ends the loop the way a fail or an advance does.
            local function installSignalMocks(rec)
                local saved =
                {
                    waitForSignal = _G.waitForSignal,
                    waitForSignalOr = _G.waitForSignalOr,
                    kickEventContinue = _G.kickEventContinue,
                }
                rec.stashed = {}
                local function answer(first, second)
                    local fired = table.remove(rec.signals, 1)
                    if fired == nil then
                        rec.prog = 0
                        return first
                    end

                    local name = fired
                    if type(fired) == 'table' then
                        for _, flag in ipairs(fired.flagNames or {}) do
                            rec.flags[flagBit(flag)] = true
                        end

                        name = fired.name
                    end

                    if name ~= first and name ~= second then
                        rec.stashed[#rec.stashed + 1] = name
                        rec.prog = 0
                        return first
                    end

                    return name
                end
                _G.waitForSignal = function(name)
                    rec.parks[#rec.parks + 1] = { name, kind = 'single', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(name)
                    return answer(name)
                end
                _G.waitForSignalOr = function(first, second)
                    rec.parks[#rec.parks + 1] = { first, second, kind = 'pair', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignalOr:' .. tostring(first) .. '|' .. tostring(second)
                    return answer(first, second)
                end
                _G.kickEventContinue = function(_player, _actor, trigger)
                    rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                end
                return saved
            end

            local function restoreSignalMocks(saved)
                _G.waitForSignal = saved.waitForSignal
                _G.waitForSignalOr = saved.waitForSignalOr
                _G.kickEventContinue = saved.kickEventContinue
            end

            -- The pcall keeps a failure inside a hook from leaking the swapped
            -- globals into the specs that run after this one.
            local function withClient(rec, body)
                local saved = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(saved)
                assert(ok, err)
            end

            -- The declared reward is paid by the transition, so it is recorded
            -- beside the client calls. The payout runs the registered sequel's
            -- onStart, and dispatch reset keeps the registry, so a stand-in
            -- records that call in place of the real Of Men They Sing.
            local function withRecorders(rec, body)
                local paid = {}
                local savedReward = bahamut.questReward
                bahamut.questReward =
                {
                    grant = function(_player, reward)
                        paid[#paid + 1] = reward
                        rec.calls[#rec.calls + 1] = 'grant'
                    end,
                }
                local savedSequel = bahamut.quest._byQuestId[OF_MEN_THEY_SING]
                bahamut.quest._byQuestId[OF_MEN_THEY_SING] =
                {
                    onStart = function(_player, _owned) rec.calls[#rec.calls + 1] = 'sequelStart' end,
                }
                local savedClient = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(savedClient)
                bahamut.quest._byQuestId[OF_MEN_THEY_SING] = savedSequel
                bahamut.questReward = savedReward
                assert(ok, err)
                return paid
            end

            local function newNpc(classId)
                return { getActorClassId = function() return classId end }
            end

            local function driveHookOn(rec, player, owned, quest, hook, classId)
                withClient(rec, function()
                    quest[hook](player, owned, newNpc(classId))
                end)
                return rec
            end

            local function driveHook(quest, hook, prog, classId, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            local function driveSectionOn(rec, player, owned, quest, zoneId, uniqueId, classId)
                local route = bahamut.test.dispatch.npcRoute(quest, zoneId, uniqueId)
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. uniqueId)
                local npc = newNpc(classId)
                withClient(rec, function() route.onTrigger(player, npc, owned) end)
                return npc
            end

            local function driveSection(quest, zoneId, uniqueId, classId, prog, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                driveSectionOn(rec, player, owned, quest, zoneId, uniqueId, classId)
                return rec
            end

            -- The director waiter is a coroutine in production; the park mocks
            -- answer it straight through.
            local function runWaiter(quest, rec, player)
                local savedClient = installClientMocks(rec)
                local savedSignals = installSignalMocks(rec)
                local ok, err = pcall(function()
                    quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent')
                end)
                restoreSignalMocks(savedSignals)
                restoreClientMocks(savedClient)
                assert(ok, err)
                return rec
            end

            local function driveWaiter(quest, prog, opts)
                opts = opts or {}
                opts.zoneId = opts.zoneId or THE_BOWL_OF_EMBERS
                opts.privateArea = opts.privateArea or BOWL_CONTENT
                local rec, player = makeDutyFixture(prog, opts)
                return runWaiter(quest, rec, player)
            end

            local function derive(quest, prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                quest.onStateChange(player, owned)
                return rec
            end

            local function markersAt(quest, prog, opts)
                local _, player, owned = makeFixture(prog, opts)
                return { quest.getJournalMarkers(player, owned) }
            end

            -- A warping step records endEvent more than once, so an ordered walk
            -- looks past the index it already consumed.
            local function assertCallOrder(rec, order, label)
                local previous = 0
                for _, needle in ipairs(order) do
                    local at = callIndex(rec, needle, previous)
                    assert(at ~= nil,
                        label .. ' must record ' .. needle .. ' in order; calls: '
                        .. table.concat(rec.calls, ','))
                    previous = at
                end
            end

            local function assertCalls(rec, expected, label)
                assert(#rec.calls == #expected and table.concat(rec.calls, ',') == table.concat(expected, ','),
                    label .. ' must record exactly {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.calls, ',') .. '}')
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local function assertDelegated(rec, expected, label)
                assert(#rec.delegated == #expected,
                    label .. ' must delegate {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.delegated, ',') .. '}')
                for index, eventName in ipairs(expected) do
                    assert(rec.delegated[index] == eventName,
                        label .. ' must delegate ' .. eventName .. ' at ' .. index .. ', got '
                        .. tostring(rec.delegated[index]))
                end
            end

            local function messagesWithId(rec, id)
                local found = {}
                for _, message in ipairs(rec.messages) do
                    if message.id == id then
                        found[#found + 1] = message
                    end
                end

                return found
            end

            local function assertMarkers(got, expected, label)
                table.sort(got)
                table.sort(expected)
                assert(#got == #expected and table.concat(got, ',') == table.concat(expected, ','),
                    label .. ' marks {' .. table.concat(expected, ',') .. '}, got {' .. table.concat(got, ',') .. '}')
            end

            -- The companion tuple rides every scene as A3..A7; a trailing value follows it.
            local function assertTuple(args, trailing, label)
                local tuple = { COMPANION_NICKNAME, 5, COMPANION_PERSONALITY, 1, bahamut.initialTown.ULDAH }
                assert(args ~= nil, label .. ' must be delegated')
                for index, value in ipairs(tuple) do
                    assert(args[index] == value, label .. ' slot ' .. index .. ' should be '
                        .. tostring(value) .. ', got ' .. tostring(args[index]))
                end

                assert(args.n == #tuple + (trailing == nil and 0 or 1),
                    label .. ' carries ' .. (#tuple + (trailing == nil and 0 or 1)) .. ' values, got '
                    .. tostring(args.n))
                if trailing ~= nil then
                    assert(args[#tuple + 1] == trailing, label .. ' ends with ' .. tostring(trailing))
                end
            end

            local LAUNCH =
            {
                'createContentArea',
                'addDirector',
                'startDirector:false',
                'setLoginDirector',
                'kickEvent',
                'changeZoneContent',
            }

            local function withLaunch(prefix)
                local order = copyOf(prefix)
                for _, call in ipairs(LAUNCH) do
                    order[#order + 1] = call
                end

                return order
            end

            local CELL_FLAGS = { 'CloudyTalked', 'EmotionlessTalked', 'CompanionBriefed' }

            -- The report beat: Tataru's scene, then the notice that lands with
            -- the adventurer on the Ul'dah street.
            local function driveReport(quest, rec, player, owned)
                return withRecorders(rec, function()
                    quest.onTalk(player, owned, newNpc(bahamut.enpcClass.TATARU))
                    quest.onNotice(player, owned, nil)
                end)
            end

            local storyBeats =
            {
                {
                    label = 'the Gold Court accept',
                    drive = 'section',
                    prog = 0,
                    route = 'Path_Companion',
                    enpc = COMPANION_CLASS_ID,
                    zoneId = ULDAH_209,
                    privateArea = GOLD_COURT_CONTENT,
                    answers = { pES = 1 },
                    events = { 'pES' },
                    milestone = 'goldcourt:accept',
                    to = 5,
                    journal = 0,
                    exit = 'changeZone',
                    landing = GOLD_COURT_ENTRY,
                    zone = { zoneId = ULDAH_209, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:pES',
                        'endEvent',
                        'transition:goldcourt:accept',
                        'updateENpcs',
                        'contentFinished',
                        'changeZone',
                    },
                },
                {
                    label = 'the Paglth\'an gate push',
                    drive = 'onPush',
                    prog = 5,
                    enpc = bahamut.enpcClass.PAGLTHAN_GATE_TRIGGER,
                    zoneId = SOUTHERN_THANALAN,
                    events = { 'pE01' },
                    milestone = 'paglthan:gate',
                    to = 10,
                    journal = 5,
                    order = { 'delegateEvent:pE01', 'endEvent', 'transition:paglthan:gate', 'updateENpcs' },
                },
                {
                    label = 'the approach push',
                    drive = 'onPush',
                    prog = 10,
                    enpc = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER,
                    zoneId = SOUTHERN_THANALAN,
                    answers = { contentsJoinAskInBasaClass = 1 },
                    events = { 'contentsJoinAskInBasaClass', 'pE10' },
                    milestone = 'paglthan:captured',
                    to = 15,
                    journal = 10,
                    exit = 'changeZoneContent',
                    landing = CELL_ENTRY,
                    spawnType = 16,
                    order = withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'gameMessage:' .. bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                            'gameMessage:' .. bahamut.gameMessage.BOUND_BY_DUTY,
                            'delegateEvent:pE10',
                            'endEvent',
                            'transition:paglthan:captured',
                            'updateENpcs',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        }),
                },
                {
                    label = 'the cave exit push',
                    drive = 'onPush',
                    prog = 15,
                    enpc = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER,
                    zoneId = SOUTHERN_THANALAN,
                    privateArea = CELL_CONTENT,
                    flagNames = CELL_FLAGS,
                    answers = { contentsJoinAskInBasaClass = 1 },
                    events = { 'contentsJoinAskInBasaClass', 'pE30' },
                    milestone = 'cell:ritual',
                    to = 25,
                    journal = 15,
                    exit = 'changeZoneContent',
                    landing = BOWL_ENTRY,
                    spawnType = 16,
                    order = withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'delegateEvent:pE30',
                            'endEvent',
                            'transition:cell:ritual',
                            'updateENpcs',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                            'contentFinished',
                        }),
                },
                {
                    label = 'the Amalj\'aa wave',
                    drive = 'waiter',
                    prog = 25,
                    flagNames = { 'RitualSeen', 'CaptivesStopped' },
                    signals = { WIN_SIGNAL },
                    events = { 'questBaseRewardSeting', 'pE80' },
                    milestone = 'bowl:won',
                    to = 35,
                    journal = 20,
                    exit = 'changeZone',
                    landing = GATES_LANDING,
                    zone = { zoneId = SOUTHERN_THANALAN, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignal:' .. WIN_SIGNAL,
                        'kickEventContinue:noticeEvent',
                        'delegateEvent:pE80',
                        'transition:bowl:won',
                        'setFlag:BowlWon=true',
                        'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        'endEvent',
                        'contentFinished',
                        'changeZone',
                    },
                },
                {
                    label = 'the Tataru report',
                    drive = 'report',
                    prog = 35,
                    zoneId = MERCHANTS_WARD,
                    events = { 'pE90', 'questBaseRewardSeting', 'sqrwa' },
                    milestone = 'completion:event',
                    to = 36,
                    journal = 20,
                    exit = 'changeZone',
                    landing = ULDAH_STREET,
                    zone = { zoneId = ULDAH, area = nil, level = 0 },
                    order =
                    {
                        'delegateEvent:pE90',
                        'endEvent',
                        'setFlag:RewardSceneSeen=true',
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                        'delegateEvent:questBaseRewardSeting',
                        'endOfNpcLsMsgs',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'completeQuest:' .. LORD_ERRANT,
                        'endEvent',
                    },
                },
            }

            local function driveStep(quest, step)
                local rec, player, owned = makeDutyFixture(step.prog,
                    {
                        flagNames = step.flagNames,
                        answers = copyOf(step.answers),
                        zoneId = step.zoneId,
                        privateArea = step.privateArea,
                        signals = step.signals,
                    })
                if step.drive == 'onTalk' or step.drive == 'onPush' then
                    driveHookOn(rec, player, owned, quest, step.drive, step.enpc)
                elseif step.drive == 'section' then
                    driveSectionOn(rec, player, owned, quest, step.zoneId, step.route, step.enpc)
                elseif step.drive == 'waiter' then
                    rec.zoneId = THE_BOWL_OF_EMBERS
                    rec.privateArea = BOWL_CONTENT
                    runWaiter(quest, rec, player)
                else
                    rec.paid = driveReport(quest, rec, player, owned)
                end

                return rec
            end

            local exitCalls =
            { 'changeZone', 'changeZoneContent', 'warpToPosition', 'warpToPrivateArea', 'warpToPublicArea' }

            -- Guards every advance at once: the scenes it plays, the milestone,
            -- the Prog and journal pair it writes, and the one exit it takes.
            it('walks every advancing step to its own scenes, milestone and destination', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    local rec = driveStep(quest, step)
                    assertDelegated(rec, step.events, step.label)
                    assert(rec.transition and rec.transition.milestone == step.milestone
                        and rec.transition.prog.from == step.prog
                        and rec.transition.prog.to == step.to
                        and rec.transition.journal.phase == step.journal
                        and rec.transition.cause == 'coroutineComplete',
                        step.label .. ' must record ' .. step.milestone .. ' as Prog ' .. step.prog
                        .. ' -> ' .. step.to .. ' at journal ' .. step.journal)
                    for _, exit in ipairs(exitCalls) do
                        assert(callsContain(rec, exit) == (step.exit == exit),
                            step.label .. ' must leave through ' .. tostring(step.exit) .. ', not ' .. exit)
                    end

                    if step.exit == 'changeZoneContent' then
                        assertLanding(rec.contentWarps[1], step.landing, step.label)
                        assert(rec.contentWarps[1].spawnType == step.spawnType,
                            step.label .. ' warps with spawn type ' .. tostring(step.spawnType))
                    elseif step.exit == 'changeZone' then
                        local warp = rec.zoneChange
                        assertLanding(warp, step.landing, step.label)
                        assert(warp.zoneId == step.zone.zoneId and warp.area == step.zone.area
                            and warp.level == step.zone.level and warp.spawnType == 15,
                            step.label .. ' changes zone to ' .. step.zone.zoneId .. ' ' .. tostring(step.zone.area)
                            .. ' level ' .. step.zone.level .. ', got ' .. tostring(warp.zoneId) .. ' '
                            .. tostring(warp.area) .. ' level ' .. tostring(warp.level))
                    end
                end
            end)

            -- Guards the client-sensitive order of each step: the scene before
            -- its end, the record before the refresh, the warp last.
            it('keeps each step in the order its client needs', function()
                local quest = loadDispatchQuest(row)
                for _, step in ipairs(storyBeats) do
                    assertCallOrder(driveStep(quest, step), step.order, step.label)
                end
            end)

            -- Guards the launch payloads and the scene tuples: the wrong content
            -- name or director strands the duty, and a short tuple drops the
            -- companion from the scenes.
            it('builds the cell and the Bowl in their own zones and forwards the companion tuples', function()
                local quest = loadDispatchQuest(row)
                local cell = driveStep(quest, storyBeats[3])
                assert(#cell.areas == 1 and cell.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and cell.areas[1].actor == 'Man30802' and cell.areas[1].content == CELL_CONTENT
                    and cell.areas[1].director == 'Quest/QuestDirectorEventMan30801'
                    and cell.areas[1].zoneId == SOUTHERN_THANALAN,
                    'the cell is the zone 174 simple content area under the event director Man30801')
                assert(#cell.kicks == 1 and cell.kicks[1].trigger == 'noticeEvent' and cell.kicks[1].flag == true,
                    'the cell notice kick arms the loading veil')
                local bowl = driveStep(quest, storyBeats[4])
                assert(#bowl.areas == 1 and bowl.areas[1].actor == 'Man30803' and bowl.areas[1].content == BOWL_CONTENT
                    and bowl.areas[1].director == 'Quest/QuestDirectorEventMan30802'
                    and bowl.areas[1].zoneId == THE_BOWL_OF_EMBERS,
                    'the Bowl is the zone 240 simple content area under the event director Man30802')
                assert(#bowl.kicks == 1 and bowl.kicks[1].trigger == 'noticeEvent' and bowl.kicks[1].flag == true,
                    'the Bowl notice kick arms the loading veil')

                assertTuple(driveStep(quest, storyBeats[1]).delegateArgs['pES'], nil, 'pES')
                assertTuple(driveStep(quest, storyBeats[2]).delegateArgs['pE01'], nil, 'pE01')
                -- pE10's trailing false keeps the after-warp fade (man308 pE10).
                assertTuple(cell.delegateArgs['pE10'], false, 'pE10')
                assertTuple(bowl.delegateArgs['pE30'], nil, 'pE30')
                assertTuple(driveStep(quest, storyBeats[5]).delegateArgs['pE80'], nil, 'pE80')
                assertTuple(driveStep(quest, storyBeats[6]).delegateArgs['pE90'], nil, 'pE90')
            end)

            -- Guards the holder grant: Forever Taken runs this on the resumed
            -- notice, so the start milestone rides coroutineComplete.
            it('seeds the holder at Prog 0, journal 1, and arms the companion\'s pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onStart(player, owned) end)
                assert(rec.transition and rec.transition.milestone == 'quest:start'
                    and rec.transition.prog.to == 0 and rec.transition.journal.phase == 1
                    and rec.transition.cause == 'coroutineComplete',
                    'onStart records quest:start at Prog 0 with journal 1')
                assertCalls(rec,
                    { 'endEvent', 'transition:quest:start', 'updateENpcs', 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE },
                    'onStart')
                assert(PATH_OF_THE_TWELVE == 6, 'the pearl rides the Path of the Twelve linkshell 6')
            end)

            it('only ends the event when the grant found no scenario slot', function()
                local quest = loadDispatchQuest(row)
                local rec, player = makeFixture(0)
                withClient(rec, function() quest.onStart(player, nil) end)
                assertCalls(rec, { 'endEvent' }, 'a slotless onStart')
                assert(rec.transition == nil, 'a slotless onStart records nothing')
            end)

            -- Guards the pack arithmetic: 635 + position, with the retail swap of
            -- positions 7 and 8 (UH2BGX1SBds 00:07:57.080, pwZtrzwEMVY 00:03:44.767).
            it('reads the companion\'s pearl row for every personality at Prog 0 only', function()
                local quest = loadDispatchQuest(row)
                local expected = { 635, 636, 637, 638, 639, 640, 642, 641, 643 }
                for personality, textId in ipairs(expected) do
                    local rec, player, owned = makeFixture(0,
                        {
                            companion =
                            {
                                actorClassId = COMPANION_CLASS_ID,
                                skin = 5,
                                personality = personality,
                                coordinate = 1,
                                nickname = COMPANION_NICKNAME,
                            },
                        })
                    withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, 1) end)
                    local read = rec.npcLs[1]
                    assert(#rec.npcLs == 1 and read.kind == 'customSender' and read.owner == owned
                        and read.textId == textId and read.sender == COMPANION_NICKNAME
                        and read.channel == bahamut.messageType.NPC_LINKSHELL,
                        'personality ' .. personality .. ' reads row ' .. textId .. ', got ' .. tostring(read and read.textId))
                    assertCalls(rec, { 'npcLsCustom:' .. textId, 'endOfNpcLsMsgs', 'endEvent', 'updateENpcs' },
                        'personality ' .. personality)
                    assert(rec.transition == nil, 'the pearl never advances the quest')
                end

                assert(bahamut.questText.lordErrant.THERE_SOMETHING_WISH_SPEAK_ABOUT == 635,
                    'the pack opens at man308 row 635')
                for _, case in ipairs(
                    {
                        { prog = 5,  sheetRow = PATH_OF_THE_TWELVE,  label = 'the Path pearl at Prog 5' },
                        { prog = 35, sheetRow = PATH_OF_THE_TWELVE,  label = 'the Path pearl at Prog 35' },
                        { prog = 0,  sheetRow = ASHCROWN_CONSORTIUM, label = 'the Ashcrown pearl at Prog 0' },
                    }) do
                    local rec, player, owned = makeFixture(case.prog)
                    withClient(rec, function() quest.onNpcLS(player, owned, case.sheetRow, 1) end)
                    assert(#rec.npcLs == 0, case.label .. ' reads nothing')
                    assertCalls(rec, { 'endEvent', 'updateENpcs' }, case.label)
                end
            end)

            -- The offer gate the chain never consults, since Forever Taken's payout grants the quest.
            it('offers the quest only to a Forever Taken finisher at the level gate', function()
                local quest = loadDispatchQuest(row)
                local finished = { [FOREVER_TAKEN] = true }
                local cases =
                {
                    { opts = { holds = false, completedQuests = finished }, offered = true,  label = 'a finisher' },
                    {
                        opts = { holds = false, completedQuests = finished, level = QUEST_LEVEL - 1 },
                        offered = false,
                        label = 'a finisher below the gate',
                    },
                    { opts = { holds = false },                             offered = false, label = 'a stranger' },
                    { opts = { completedQuests = finished },                offered = false, label = 'a holder' },
                    {
                        opts = { holds = false, completedQuests = { [FOREVER_TAKEN] = true, [LORD_ERRANT] = true } },
                        offered = false,
                        label = 'a Lord Errant finisher',
                    },
                }
                for _, case in ipairs(cases) do
                    local _, player = makeFixture(0, case.opts)
                    assert(quest.canAcceptQuest(player) == case.offered,
                        case.label .. ' is ' .. (case.offered and '' or 'not ') .. 'offered the quest')
                end
            end)

            it('answers canCompleteQuest only from the Bowl win onward', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  complete = false }, { prog = 25, complete = false },
                        { prog = 35, complete = true }, { prog = 36, complete = true },
                    }) do
                    local _, player = makeFixture(case.prog)
                    assert(quest.canCompleteQuest(player) == case.complete,
                        'Prog ' .. case.prog .. ' answers ' .. tostring(case.complete))
                end
            end)

            -- Guards the flag bits: the Bowl content and the Parley handlers
            -- address these by name, so a renumbered bit silently crosses wires.
            it('declares the Bowl flags on their fixed bits', function()
                loadDispatchQuest(row)
                local expected =
                {
                    CloudyTalked = 0,
                    EmotionlessTalked = 1,
                    CompanionBriefed = 2,
                    RitualSeen = 3,
                    BowlWon = 4,
                    RewardSceneSeen = 5,
                    ParleyTutorialSeen = 6,
                    ParleyWinSeen = 7,
                    ParleyUnlockShown = 8,
                    MaidIntroduced = 9,
                    ElezenIntroduced = 10,
                    MidlanderIntroduced = 11,
                    MaidSettled = 12,
                    ElezenSettled = 13,
                    MidlanderSettled = 14,
                    CaptivesStopped = 15,
                }
                local declared = Quest.getByQuestId(LORD_ERRANT).flags
                local count = 0
                for name, bit in pairs(expected) do
                    count = count + 1
                    assert(declared[name] == bit,
                        name .. ' is bit ' .. bit .. ', got ' .. tostring(declared[name]))
                end

                local declaredCount = 0
                for _ in pairs(declared) do
                    declaredCount = declaredCount + 1
                end

                assert(declaredCount == count, 'the quest declares ' .. count .. ' flags, got ' .. declaredCount)
            end)

            -- Guards the level gate: below 38 the Gold Court trigger carries no cue
            -- and takes no push, and journal 1 pins nothing on the map at any level.
            it('arms the Gold Court trigger only at the level gate', function()
                local quest = loadDispatchQuest(row)
                local trigger = bahamut.enpcClass.GOLD_COURT_TRIGGER
                local icon = bahamut.questIcon
                local below = derive(quest, 0, { level = QUEST_LEVEL - 1, zoneId = ULDAH_209 })
                assert(below.icons[trigger] == icon.NONE and below.pushed[trigger] == false
                    and below.talked[trigger] == false,
                    'below the gate the trigger carries no cue and takes no push')
                local met = derive(quest, 0, { zoneId = ULDAH_209 })
                assert(met.icons[trigger] == icon.HIDE and met.pushed[trigger] == true and met.talked[trigger] == false,
                    'at the gate the trigger carries the cue and takes the push')
                assert(met.icons[bahamut.enpcClass.MARKET_ENTRANCE] == nil,
                    'journal 1 leaves the market archway to its ward menu')
                assertMarkers(markersAt(quest, 0, { zoneId = ULDAH_209 }), {}, 'journal 1 in Ul\'dah')
                assertMarkers(markersAt(quest, 0, { zoneId = ULDAH_209, level = QUEST_LEVEL - 1 }), {},
                    'journal 1 below the level gate')
            end)

            -- Guards the dispatcher push gate: a live circle fires whatever the
            -- row sends, so below the gate the push must fall through to the template.
            it('hands a below-level trigger push to the template, not the quest', function()
                local quest = loadDispatchQuest(row)
                local pushes = {}
                local original = rawget(quest, 'onPush')
                rawset(quest, 'onPush', function(_player, _owned, npc)
                    pushes[#pushes + 1] = npc:getActorClassId()
                end)
                local trigger = { getActorClassId = function() return bahamut.enpcClass.GOLD_COURT_TRIGGER end }
                local function push(level)
                    local _rec, player = makeFixture(0, { level = level, zoneId = ULDAH_209 })
                    player.getEventType = function() return 2 end
                    return bahamut.questDispatch.tryRouteEvent(player, trigger, 'Man308_Gold_Court_Trigger')
                end

                local ok, err = pcall(function()
                    assert(push(QUEST_LEVEL - 1) == false and #pushes == 0,
                        'below level 38 the trigger push reaches no quest route')
                    assert(push(QUEST_LEVEL) == true and #pushes == 1
                        and pushes[1] == bahamut.enpcClass.GOLD_COURT_TRIGGER,
                        'at level 38 the trigger push routes to the quest')
                end)
                rawset(quest, 'onPush', original)
                assert(ok, err)
            end)

            -- Guards the Gold Court launch: the plaza trigger at Prog 0 opens the
            -- zone 209 content on its own spawn point, and nothing else does.
            it('launches the Gold Court from the plaza trigger at Prog 0', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 0, bahamut.enpcClass.GOLD_COURT_TRIGGER, { zoneId = ULDAH_209 })
                assert(#rec.delegated == 0 and rec.transition == nil, 'the trigger plays and records nothing')
                assertCalls(rec, withLaunch({ 'endEvent' }), 'the trigger push')
                assert(#rec.areas == 1 and rec.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and rec.areas[1].actor == 'Man30801' and rec.areas[1].content == GOLD_COURT_CONTENT
                    and rec.areas[1].director == 'Quest/QuestDirectorMan30801' and rec.areas[1].zoneId == ULDAH_209,
                    'the Gold Court is the zone 209 simple content area under the Man308 director')
                assert(#rec.kicks == 1 and rec.kicks[1].trigger == 'noticeEvent' and rec.kicks[1].flag == true,
                    'the notice kick arms the loading veil')
                assertLanding(rec.contentWarps[1], GOLD_COURT_ENTRY, 'the Gold Court launch')
                assert(rec.contentWarps[1].spawnType == 16, 'the Gold Court launch warps with spawn type 16')

                for _, case in ipairs(
                    {
                        { prog = 0, opts = { zoneId = ULDAH_209, level = QUEST_LEVEL - 1 }, label = 'a below-level push' },
                        { prog = 5, opts = { zoneId = ULDAH_209 },                          label = 'the trigger at Prog 5' },
                    }) do
                    local idle = driveHook(quest, 'onPush', case.prog, bahamut.enpcClass.GOLD_COURT_TRIGGER, case.opts)
                    assertCalls(idle, { 'endEvent', 'updateENpcs' }, case.label)
                    assert(#idle.areas == 0, case.label .. ' opens nothing')
                end
            end)

            -- Guards the accept values: pES answers 1 on the accept; anything
            -- else closes the window where the player stands.
            it('accepts in the Gold Court on a 1 from pES and holds on a decline', function()
                local quest = loadDispatchQuest(row)
                for _, answer in ipairs({ 2, NO_ANSWER }) do
                    local label = answer == NO_ANSWER and 'an empty answer' or 'answer ' .. tostring(answer)
                    local declined = driveSection(quest, ULDAH_209, 'Path_Companion', COMPANION_CLASS_ID, 0,
                        { zoneId = ULDAH_209, privateArea = GOLD_COURT_CONTENT, answers = { pES = answer } })
                    assertDelegated(declined, { 'pES' }, label)
                    assertCalls(declined, { 'delegateEvent:pES', 'endEvent' }, label)
                    assert(declined.transition == nil and declined.zoneChange == nil,
                        label .. ' records no transition and moves no one')
                end
            end)

            -- Guards the Gold Court marker: the companion carries the quest
            -- bubble over its head until the accept.
            it('marks the Gold Court companion with the available-quest bubble', function()
                local quest = loadDispatchQuest(row)
                local route, _npcs, section = bahamut.test.dispatch.npcRoute(quest, ULDAH_209, 'Path_Companion')
                assert(route ~= nil and type(route.onTrigger) == 'function',
                    'the Gold Court section routes the companion by its bare spawn id')
                assert(section ~= nil and section.check(nil, 0) and not section.check(nil, 5) and not section.check(nil, 10),
                    'the companion route belongs to the Prog 0 Gold Court section alone')
                assert(route.onSpawnGraphic == bahamut.questGraphic.AVAILABLE,
                    'the companion carries the available-quest bubble until the accept')
            end)

            -- Guards the icon rule: wire 3 (HIDE) hides a visible talk actor, so only rows that
            -- refuse talks may carry it.
            it('gives HIDE only to rows that refuse talks', function()
                local quest = loadDispatchQuest(row)
                local phases = rawget(quest, 'phases')
                assert(type(phases) == 'table', 'the quest must declare its phase table')
                local hidden = 0
                for phase, declaration in pairs(phases) do
                    for _, entry in ipairs(declaration.enpcs or {}) do
                        if type(entry) == 'table' and entry.icon == bahamut.questIcon.HIDE then
                            hidden = hidden + 1
                            assert(entry.talk == false,
                                'the HIDE row for ENpc ' .. tostring(entry.enpc) .. ' at phase '
                                .. tostring(phase) .. ' must refuse talks')
                        end
                    end
                end

                assert(hidden > 0, 'the push triggers keep HIDE')
            end)

            local sandsReturnLines =
            {
                [bahamut.enpcClass.SERANELIEN] = 'processEvent090_1',
                [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent090_2',
                [bahamut.enpcClass.GODFREY] = 'processEvent090_3',
                [bahamut.enpcClass.FENANA] = 'processEvent090_4',
                [bahamut.enpcClass.NONORU] = 'processEvent090_5',
                [bahamut.enpcClass.SATZFLOH] = 'processEvent090_6',
                [bahamut.enpcClass.PERCEVAINS] = 'processEvent090_7',
                [bahamut.enpcClass.UNA_TAYUUN] = 'processEvent090_8',
                [bahamut.enpcClass.TROUBLED_TRADER] = 'processEvent090_9',
                [bahamut.enpcClass.BURLY_VOICED_BRUTE] = 'processEvent090_10',
                [bahamut.enpcClass.NONCHALANT_GOLDSMITH] = 'processEvent090_11',
                [bahamut.enpcClass.SOIL_SCENTED_BOTANIST] = 'processEvent090_12',
                [bahamut.enpcClass.STERN_FACED_SEA_WOLF] = 'processEvent090_14',
            }

            local function assertRow(rec, classId, icon, talk, push, label)
                assert(rec.icons[classId] == icon and rec.talked[classId] == talk and rec.pushed[classId] == push,
                    label .. ' declares ENpc ' .. classId .. ' as icon ' .. tostring(icon) .. ', talk '
                    .. tostring(talk) .. ', push ' .. tostring(push) .. ', got icon ' .. tostring(rec.icons[classId])
                    .. ', talk ' .. tostring(rec.talked[classId]) .. ', push ' .. tostring(rec.pushed[classId]))
            end

            -- Guards the rows per journal phase: one hidden push trigger per
            -- field phase, the cell rows by flag, and the Sands crowd after the Bowl.
            it('arms one trigger per field phase, the cell rows by flag and the Sands crowd after the Bowl', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local icon = bahamut.questIcon
                local gate = enpc.PAGLTHAN_GATE_TRIGGER
                local approach = enpc.PAGLTHAN_APPROACH_TRIGGER

                local accepted = derive(quest, 5)
                assertRow(accepted, gate, icon.HIDE, false, true, 'journal 0')
                assert(accepted.icons[approach] == nil and accepted.icons[enpc.MARKET_ENTRANCE] == nil,
                    'journal 0 declares neither the approach nor the archway')

                local gateSeen = derive(quest, 10)
                assertRow(gateSeen, approach, icon.HIDE, false, true, 'journal 5')
                assert(gateSeen.icons[gate] == nil, 'journal 5 drops the gate row')

                local cell = derive(quest, 15, { privateArea = CELL_CONTENT })
                assertRow(cell, enpc.CLOUDY_EYED_PRISONER, icon.MAP, true, false, 'journal 10 before the prisoners')
                assertRow(cell, enpc.EMOTIONLESS_PRISONER, icon.MAP, true, false, 'journal 10 before the prisoners')
                assertRow(cell, approach, icon.HIDE, false, true, 'journal 10')
                local cloudy = derive(quest, 15, { privateArea = CELL_CONTENT, flagNames = { 'CloudyTalked' } })
                assertRow(cloudy, enpc.CLOUDY_EYED_PRISONER, icon.NONE, true, false, 'journal 10 after the Cloudy-eyed Prisoner')
                assertRow(cloudy, enpc.EMOTIONLESS_PRISONER, icon.MAP, true, false, 'journal 10 after the Cloudy-eyed Prisoner')
                local briefed = derive(quest, 15, { privateArea = CELL_CONTENT, flagNames = CELL_FLAGS })
                assertRow(briefed, enpc.CLOUDY_EYED_PRISONER, icon.NONE, true, false, 'journal 10 after the briefing')
                assertRow(briefed, enpc.EMOTIONLESS_PRISONER, icon.NONE, true, false, 'journal 10 after the briefing')
                assertRow(briefed, approach, icon.HIDE, false, true, 'journal 10 after the briefing')

                for _, phase in ipairs(
                    {
                        { flagNames = {},                    label = 'journal 15 in the captive phase' },
                        { flagNames = { 'CaptivesStopped' }, label = 'journal 15 in the Amalj\'aa phase' },
                    }) do
                    local bowl = derive(quest, 25, { flagNames = phase.flagNames })
                    assertRow(bowl, approach, icon.HIDE, false, true, phase.label)
                    assert(bowl.icons[enpc.CLOUDY_EYED_PRISONER] == nil and bowl.icons[enpc.TATARU] == nil,
                        phase.label .. ' declares only the approach')
                end

                local report = derive(quest, 35, { zoneId = MERCHANTS_WARD })
                assertRow(report, enpc.TATARU, icon.PLATE, true, false, 'journal 20')
                for classId in pairs(sandsReturnLines) do
                    assertRow(report, classId, icon.NONE, true, false, 'journal 20')
                end

                assert(report.icons[approach] == nil and report.icons[enpc.MARKET_ENTRANCE] == nil
                    and report.icons[enpc.LONG_LEGGED_LADY] == nil,
                    'journal 20 declares no trigger, no archway and no Long-legged Lady')
            end)

            -- Guards the marker set against data/journal_markers.yaml.
            it('marks one destination per journal phase', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    { prog = 5,  expected = { 11001701 },           label = 'journal 0' },
                    { prog = 10, expected = { 11001702 },           label = 'journal 5' },
                    { prog = 15, expected = { 11001706, 11001707 }, label = 'journal 10 before the prisoners' },
                    {
                        prog = 15,
                        opts = { flagNames = { 'CloudyTalked' } },
                        expected = { 11001707 },
                        label = 'journal 10 after the Cloudy-eyed Prisoner',
                    },
                    {
                        prog = 15,
                        opts = { flagNames = { 'CloudyTalked', 'EmotionlessTalked' } },
                        expected = { 11001708 },
                        label = 'journal 10 after both prisoners',
                    },
                    {
                        prog = 15,
                        opts = { flagNames = CELL_FLAGS },
                        expected = { 11001705 },
                        label = 'journal 10 after the briefing',
                    },
                    { prog = 25, expected = {},           label = 'journal 15 in the captive phase' },
                    {
                        prog = 25,
                        opts = { flagNames = { 'CaptivesStopped' } },
                        expected = {},
                        label = 'journal 15 in the Amalj\'aa phase',
                    },
                    { prog = 35, expected = { 11001704 }, label = 'journal 20 outside the Sands' },
                    {
                        prog = 35,
                        opts = { zoneId = MERCHANTS_WARD },
                        expected = { 11001303 },
                        label = 'journal 20 in the Sands',
                    },
                }
                for _, case in ipairs(cases) do
                    assertMarkers(markersAt(quest, case.prog, case.opts), case.expected, case.label)
                end

                assert(bahamut.journalMarker.fadeToWhite.TATARU == 11001303,
                    'the Sands reuses Fade to White\'s Tataru row')
            end)

            -- Guards the duty door: a declined ask closes the window where the
            -- player stands at every Prog the approach answers.
            it('leaves the holder at the approach on a declined ask', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 10, 15, 25 }) do
                    local rec = driveHook(quest, 'onPush', prog, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER,
                        { answers = { contentsJoinAskInBasaClass = 2 } })
                    assertCalls(rec, { 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' },
                        'the declined ask at Prog ' .. prog)
                    assert(rec.transition == nil and #rec.areas == 0 and #rec.contentWarps == 0,
                        'a declined ask at Prog ' .. prog .. ' builds nothing')
                end
            end)

            -- Guards the relaunch: a relog or a failure drops the content, so the
            -- public approach reopens whichever content the Prog names, without
            -- its scene. Both Bowl phases share Prog 25, so a retry spends no
            -- milestone and restarts the duty whole.
            it('relaunches the cell or the Bowl from the approach after a drop', function()
                local quest = loadDispatchQuest(row)
                local cases =
                {
                    {
                        prog = 15,
                        journal = 'nextPhase:10',
                        actor = 'Man30802',
                        content = CELL_CONTENT,
                        zoneId = SOUTHERN_THANALAN,
                        landing = CELL_ENTRY,
                        label = 'the cell relaunch at Prog 15',
                    },
                    {
                        prog = 25,
                        journal = 'nextPhase:15',
                        actor = 'Man30803',
                        content = BOWL_CONTENT,
                        zoneId = THE_BOWL_OF_EMBERS,
                        landing = BOWL_ENTRY,
                        label = 'the Bowl relaunch in the captive phase',
                    },
                    {
                        prog = 25,
                        flagNames = { 'RitualSeen', 'CaptivesStopped' },
                        journal = 'nextPhase:15',
                        actor = 'Man30803',
                        content = BOWL_CONTENT,
                        zoneId = THE_BOWL_OF_EMBERS,
                        landing = BOWL_ENTRY,
                        label = 'the Bowl relaunch in the Amalj\'aa phase',
                    },
                }
                for _, case in ipairs(cases) do
                    local rec = driveHook(quest, 'onPush', case.prog, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER,
                        { phase = 15, flagNames = case.flagNames, answers = { contentsJoinAskInBasaClass = 1 } })
                    assertDelegated(rec, { 'contentsJoinAskInBasaClass' }, case.label)
                    assertCalls(rec,
                        withLaunch({ 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent', case.journal }), case.label)
                    assert(#rec.areas == 1 and rec.areas[1].actor == case.actor and rec.areas[1].content == case.content
                        and rec.areas[1].zoneId == case.zoneId,
                        case.label .. ' reopens ' .. case.content)
                    assertLanding(rec.contentWarps[1], case.landing, case.label)
                    assert(rec.contentWarps[1].spawnType == 16, case.label .. ' warps with spawn type 16')
                    assert(rec.transition == nil and rec.prog == case.prog and rec.phase == journalFor(case.prog),
                        case.label .. ' spends no milestone, holds Prog ' .. case.prog .. ' and restores journal '
                        .. journalFor(case.prog))
                end

                -- Inside the cell, the Prog 15 class is the cave exit, never the relaunch.
                local inside = driveHook(quest, 'onPush', 15, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER,
                    { privateArea = CELL_CONTENT, answers = { contentsJoinAskInBasaClass = 1 } })
                assert(#inside.areas == 0, 'the cell never relaunches itself from the exit')
            end)

            -- Guards the capture bind (AhNcd5p6mUo 00:01:50, 5bcdxpR9cIs 00:05:14-00:05:24):
            -- the scene is its own instance, entered and bound before pE10 and released
            -- after the record, before the cell launch. A relaunch, a decline or a
            -- rejected record sends no release.
            it('binds the capture as its own instance and releases it before the cell', function()
                local quest = loadDispatchQuest(row)
                local approach = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER
                local message = bahamut.gameMessage
                assert(message.M34_HAVE_ENTERED_INSTANCE == 34108 and message.BOUND_BY_DUTY == 50011
                    and message.UNBOUND_FROM_DUTY == 50012,
                    'the capture lines are worldMaster rows 34108, 50011 and 50012')
                local rec = driveStep(quest, storyBeats[3])
                local ids = {}
                for index, line in ipairs(rec.messages) do
                    ids[index] = line.id
                    assert(not line.withActor and line.owner == rec.worldMaster
                        and line.channel == bahamut.messageType.SYSTEM and line.params.n == 0,
                        'capture line ' .. index .. ' is a plain world-master system line')
                end

                assert(table.concat(ids, ',') == table.concat(
                        { message.M34_HAVE_ENTERED_INSTANCE, message.BOUND_BY_DUTY, message.UNBOUND_FROM_DUTY }, ','),
                    'the capture sends 34108, 50011 then 50012, got {' .. table.concat(ids, ',') .. '}')
                assertCallOrder(rec,
                    {
                        'delegateEvent:contentsJoinAskInBasaClass',
                        'gameMessage:' .. message.M34_HAVE_ENTERED_INSTANCE,
                        'gameMessage:' .. message.BOUND_BY_DUTY,
                        'delegateEvent:pE10',
                        'transition:paglthan:captured',
                        'gameMessage:' .. message.UNBOUND_FROM_DUTY,
                        'createContentArea',
                    }, 'the capture')

                for _, case in ipairs(
                    {
                        { prog = 15, answers = { contentsJoinAskInBasaClass = 1 }, label = 'the cell relaunch' },
                        { prog = 25, answers = { contentsJoinAskInBasaClass = 1 }, label = 'the Bowl relaunch' },
                        { prog = 10, answers = { contentsJoinAskInBasaClass = 2 }, label = 'a declined capture' },
                    }) do
                    local silent = driveHook(quest, 'onPush', case.prog, approach, { answers = case.answers })
                    assert(#silent.messages == 0, case.label .. ' sends no line')
                end

                local stale = driveHook(quest, 'onPush', 10, approach,
                    { answers = { contentsJoinAskInBasaClass = 1 }, applied = { ['paglthan:captured'] = true } })
                assert(#stale.messages == 2 and stale.messages[2].id == message.BOUND_BY_DUTY
                    and #stale.areas == 0 and #stale.contentWarps == 0,
                    'a rejected record stops after the bind lines and opens no cell')
            end)

            -- Guards the cell routes: each prisoner records its talk, the companion
            -- repeats its line any time and opens the exit once both are heard.
            it('answers the prisoners and the companion in the cell, opening the exit after all three', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local rec, player, owned = makeDutyFixture(15, { privateArea = CELL_CONTENT })
                local _, _npcs, section = bahamut.test.dispatch.npcRoute(quest, SOUTHERN_THANALAN, 'Path_Companion')
                assert(section.check(nil, 15) and not section.check(nil, 10) and not section.check(nil, 25),
                    'the cell section answers Prog 15 alone')

                driveSectionOn(rec, player, owned, quest, SOUTHERN_THANALAN, 'Path_Companion', COMPANION_CLASS_ID)
                assertCalls(rec, { 'delegateEvent:pE20', 'endEvent', 'updateENpcs' }, 'the early companion talk')
                assert(not isFlagSet(rec, 'CompanionBriefed'), 'the early companion talk opens no exit')
                assertTuple(rec.delegateArgs['pE20'], nil, 'pE20')

                local mark = #rec.calls
                driveSectionOn(rec, player, owned, quest, SOUTHERN_THANALAN, 'Man308_Cloudy_Eyed_Prisoner',
                    enpc.CLOUDY_EYED_PRISONER)
                local cloudy = callsBetween(rec, mark)
                assert(table.concat(cloudy, ',') ==
                    'delegateEvent:processEvent020_1,endEvent,setFlag:CloudyTalked=true,updateENpcs',
                    'the Cloudy-eyed Prisoner plays 020_1 and records the talk; calls: ' .. table.concat(cloudy, ','))

                mark = #rec.calls
                driveSectionOn(rec, player, owned, quest, SOUTHERN_THANALAN, 'Man308_Emotionless_Prisoner',
                    enpc.EMOTIONLESS_PRISONER)
                local emotionless = callsBetween(rec, mark)
                assert(table.concat(emotionless, ',') ==
                    'delegateEvent:processEvent020_2,endEvent,setFlag:EmotionlessTalked=true,updateENpcs',
                    'the Emotionless Prisoner plays 020_2 and records the talk; calls: ' .. table.concat(emotionless, ','))
                assert(not isFlagSet(rec, 'CompanionBriefed'), 'the prisoners alone open no exit')

                mark = #rec.calls
                driveSectionOn(rec, player, owned, quest, SOUTHERN_THANALAN, 'Path_Companion', COMPANION_CLASS_ID)
                local briefing = callsBetween(rec, mark)
                assert(table.concat(briefing, ',') == 'delegateEvent:pE20,endEvent,setFlag:CompanionBriefed=true,updateENpcs',
                    'the companion talk after both prisoners opens the exit; calls: ' .. table.concat(briefing, ','))

                mark = #rec.calls
                driveSectionOn(rec, player, owned, quest, SOUTHERN_THANALAN, 'Path_Companion', COMPANION_CLASS_ID)
                local again = callsBetween(rec, mark)
                assert(table.concat(again, ',') == 'delegateEvent:pE20,endEvent,updateENpcs',
                    'a later companion talk repeats the line and records nothing; calls: ' .. table.concat(again, ','))
                assertDelegated(rec, { 'pE20', 'processEvent020_1', 'processEvent020_2', 'pE20', 'pE20' }, 'the cell')
                assert(rec.transition == nil, 'the cell talks move no phase')
            end)

            -- Guards the cave exit: shut before the briefing, and a declined
            -- ask leaves the cell standing.
            it('keeps the cave exit shut before the briefing and on a declined ask', function()
                local quest = loadDispatchQuest(row)
                local approach = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER
                local shut = driveHook(quest, 'onPush', 15, approach,
                    {
                        privateArea = CELL_CONTENT,
                        flagNames = { 'CloudyTalked', 'EmotionlessTalked' },
                        answers = { contentsJoinAskInBasaClass = 1 },
                    })
                assertCalls(shut, { 'endEvent' }, 'the cave exit before the briefing')
                assert(#shut.delegated == 0, 'the shut exit never asks')

                local declined = driveHook(quest, 'onPush', 15, approach,
                    { privateArea = CELL_CONTENT, flagNames = CELL_FLAGS, answers = { contentsJoinAskInBasaClass = 2 } })
                assertCalls(declined, { 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }, 'the declined cave exit')
                assert(declined.transition == nil and #declined.areas == 0
                    and #messagesWithId(declined, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0,
                    'a declined cave exit neither advances, unbinds nor opens the Bowl')
            end)

            -- Guards the summoning on landing: after the veil the waiter plays
            -- man40640, man30850 and man30860, marks them seen but moves no
            -- phase, since a wake that parks again cannot advance; the Bowl tick
            -- owns the move. It then parks on the captive pair.
            it('lifts the veil, plays the summoning and parks on the captive pair at Prog 25', function()
                local quest = loadDispatchQuest(row)
                local rec = driveWaiter(quest, 25)
                assert(callIndex(rec, 'delegateEvent:questBaseRewardSeting') == 1, 'the veil lift comes first')
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'delegateEvent:pE50',
                        'delegateEvent:pE60',
                        'setFlag:RitualSeen=true',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignalOr:' .. CAPTIVES_SIGNAL .. '|parley:won',
                    }, 'the Prog 25 waiter')
                assert(#rec.parks == 1 and rec.parks[1].kind == 'pair' and rec.parks[1][1] == CAPTIVES_SIGNAL
                    and rec.parks[1][2] == 'parley:won' and rec.parks[1].prog == 25,
                    'the Prog 25 park pairs the captives signal with the Parley win')
                -- pE50's trailing true keeps the default fade (man308 pE50).
                assertTuple(rec.delegateArgs['pE50'], true, 'pE50')
                assertTuple(rec.delegateArgs['pE60'], nil, 'pE60')
                assert(isFlagSet(rec, 'RitualSeen'), 'the waiter marks the summoning seen')
                assert(rec.transition == nil and rec.phase == 15, 'the Prog 25 waiter moves no phase')
            end)

            -- Guards the park shape: the summoning plays once, the captive
            -- phase pairs its signal whatever is settled, and CaptivesStopped
            -- alone moves the park to the win.
            it('skips the summoning once seen and parks on the win alone once the captives are stopped', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 25, flagNames = { 'RitualSeen' },                                                     second = 'parley:won' },
                        { prog = 25, flagNames = { 'RitualSeen', 'MaidSettled' },                                      second = 'parley:won' },
                        { prog = 25, flagNames = { 'RitualSeen', 'MaidSettled', 'ElezenSettled', 'MidlanderSettled' }, second = 'parley:won' },
                        { prog = 25, flagNames = { 'RitualSeen', 'CaptivesStopped' },                                  second = nil },
                        {
                            prog = 25,
                            flagNames = { 'RitualSeen', 'MaidSettled', 'ElezenSettled', 'MidlanderSettled', 'CaptivesStopped' },
                            second = nil,
                        },
                    }) do
                    local rec = driveWaiter(quest, case.prog, { flagNames = case.flagNames })
                    local label = 'Prog ' .. case.prog .. ' settled {' .. table.concat(case.flagNames, ',') .. '}'
                    assertDelegated(rec, { 'questBaseRewardSeting' }, label)
                    assert(#callsMatching(rec, '^setFlag:') == 0, label .. ' records no flag')
                    local park = rec.parks[1]
                    assert(park ~= nil and park.kind == (case.second and 'pair' or 'single')
                        and park[1] == (case.second and CAPTIVES_SIGNAL or WIN_SIGNAL) and park[2] == case.second,
                        label .. ' parks on ' .. (case.second and CAPTIVES_SIGNAL or WIN_SIGNAL) .. ' and '
                        .. tostring(case.second))
                end
            end)

            -- Guards a Parley win's wake: NegotiationCommand raises one name for
            -- a win over any captive, and the wake only refreshes the ENpcs
            -- before parking again.
            it('wakes on a Parley win over any captive and re-parks', function()
                local quest = loadDispatchQuest(row)
                local pair = 'waitForSignalOr:' .. CAPTIVES_SIGNAL .. '|parley:won'
                for _, case in ipairs(
                    {
                        { flag = 'MaidSettled',      label = 'a maid-first win' },
                        { flag = 'ElezenSettled',    label = 'an Elezen-first win' },
                        { flag = 'MidlanderSettled', label = 'a Midlander-first win' },
                    }) do
                    local rec = driveWaiter(quest, 25,
                        {
                            flagNames = { 'RitualSeen' },
                            signals = { { name = 'parley:won', flagNames = { case.flag } } },
                        })
                    assert(#rec.stashed == 0, case.label .. ' finds its name in the park')
                    local first = callIndex(rec, pair)
                    local second = first and callIndex(rec, pair, first)
                    assert(first and second,
                        case.label .. ' wakes the waiter, which parks on the pair again; calls: '
                        .. table.concat(rec.calls, ','))
                    local wake = callsBetween(rec, first, second)
                    assert(#wake == 1 and wake[1] == 'updateENpcs',
                        case.label .. ' only refreshes the ENpcs; calls: ' .. table.concat(wake, ','))
                    assertDelegated(rec, { 'questBaseRewardSeting' }, case.label)
                    assert(rec.transition == nil, case.label .. ' moves no phase')
                end
            end)

            -- Guards the captives signal's wake: the Bowl tick sets CaptivesStopped
            -- before it raises, so the wake only refreshes the ENpcs and parks on
            -- the win alone, with no milestone; a raise without the flag parks on
            -- the pair again.
            it('wakes on the captives signal, refreshes the rows and parks on the win alone', function()
                local quest = loadDispatchQuest(row)
                local pair = 'waitForSignalOr:' .. CAPTIVES_SIGNAL .. '|parley:won'
                local single = 'waitForSignal:' .. WIN_SIGNAL
                local stopped = driveWaiter(quest, 25,
                    {
                        flagNames = { 'RitualSeen', 'MaidSettled', 'ElezenSettled', 'MidlanderSettled' },
                        signals = { { name = CAPTIVES_SIGNAL, flagNames = { 'CaptivesStopped' } } },
                    })
                assert(#stopped.stashed == 0, 'the captives signal finds its name in the park')
                local first = callIndex(stopped, pair)
                local win = first and callIndex(stopped, single, first)
                assert(first and win,
                    'the wake parks on the win alone; calls: ' .. table.concat(stopped.calls, ','))
                local wake = callsBetween(stopped, first, win)
                assert(#wake == 1 and wake[1] == 'updateENpcs',
                    'the wake only refreshes the ENpcs; calls: ' .. table.concat(wake, ','))
                assert(#stopped.parks == 2 and stopped.parks[2].kind == 'single' and stopped.parks[2].prog == 25,
                    'the second park is the win alone at Prog 25')
                -- The drained queue moves the Prog off the duty, so the park's own record holds the 25.
                assert(stopped.transition == nil and #callsMatching(stopped, '^setFlag:') == 0 and stopped.phase == 15,
                    'the wake moves no phase and writes no flag')
                assertDelegated(stopped, { 'questBaseRewardSeting' }, 'the captives wake')

                local early = driveWaiter(quest, 25, { flagNames = { 'RitualSeen' }, signals = { CAPTIVES_SIGNAL } })
                local parked = callIndex(early, pair)
                local again = parked and callIndex(early, pair, parked)
                assert(again ~= nil and not callsContain(early, single),
                    'a raise without the flag parks on the pair again; calls: ' .. table.concat(early.calls, ','))
                assert(#callsBetween(early, parked, again) == 1 and early.transition == nil,
                    'a raise without the flag only refreshes the ENpcs and moves no phase')
            end)

            -- Guards the release (BaY6LiLrvWw 00:07:24-00:11:15): both scenes play
            -- inside the duty, the unbind line follows the record, and the warp
            -- lands in the open canyon. A rejected record sends no line and moves no one.
            it('completes the duty with the unbind line after the record', function()
                local quest = loadDispatchQuest(row)
                local unbound = bahamut.gameMessage.UNBOUND_FROM_DUTY
                local stopped = { 'RitualSeen', 'CaptivesStopped' }
                local stale = driveWaiter(quest, 25,
                    { flagNames = stopped, signals = { WIN_SIGNAL }, applied = { ['bowl:won'] = true } })
                assertCallOrder(stale, { 'kickEventContinue:noticeEvent', 'delegateEvent:pE80' }, 'the stale completion')
                assert(#messagesWithId(stale, unbound) == 0 and not isFlagSet(stale, 'BowlWon')
                    and stale.zoneChange == nil and not callsContain(stale, 'contentFinished'),
                    'a rejected record neither unbinds, marks the win nor releases the duty')

                local live = driveWaiter(quest, 25, { flagNames = stopped, signals = { WIN_SIGNAL } })
                assertCallOrder(live, storyBeats[5].order, 'the completion')
                assert(live.transition.milestone == 'bowl:won' and live.transition.prog.from == 25
                    and live.transition.prog.to == 35 and live.transition.journal.phase == 20
                    and live.transition.cause == 'coroutineComplete',
                    'the win records bowl:won as Prog 25 -> 35 at journal 20')
                assert(isFlagSet(live, 'BowlWon'), 'the win records BowlWon')
                local lines = messagesWithId(live, unbound)
                assert(#lines == 1 and #live.messages == 1, 'the win sends the unbind line once and nothing else')
                local line = lines[1]
                assert(not line.withActor and line.owner == live.worldMaster
                    and line.channel == bahamut.messageType.SYSTEM and line.params.n == 0,
                    'the unbind line is a plain system line')
                assert(live.noticeDirector == nil and #live.kicks == 0, 'the release rides no after-warp director')
                assert(live.zoneChange.zoneId == SOUTHERN_THANALAN and live.zoneChange.area == nil
                    and live.zoneChange.level == 0 and live.zoneChange.spawnType == 15,
                    'the release warps to public Southern Thanalan')
                assertLanding(live.zoneChange, GATES_LANDING, 'the release')
            end)

            -- Guards the veil lift outside the Bowl: the Gold Court and the cell
            -- only derive their rows and park nothing.
            it('lifts the veil and derives the rows in the Gold Court and the cell', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  zoneId = ULDAH_209,         privateArea = GOLD_COURT_CONTENT, label = 'the Gold Court notice' },
                        { prog = 15, zoneId = SOUTHERN_THANALAN, privateArea = CELL_CONTENT,       label = 'the cell notice' },
                    }) do
                    local rec, player = makeDutyFixture(case.prog, { zoneId = case.zoneId, privateArea = case.privateArea })
                    withClient(rec, function() quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent') end)
                    assertCalls(rec, { 'delegateEvent:questBaseRewardSeting', 'endEvent', 'updateENpcs' }, case.label)
                    assert(rec.transition == nil and #rec.parks == 0, case.label .. ' moves and parks nothing')
                end

                local stranger, strangerPlayer = makeDutyFixture(0, { holds = false, privateArea = GOLD_COURT_CONTENT })
                withClient(stranger, function() quest.onEventStarted(strangerPlayer, { actorId = 1 }, 'noticeEvent') end)
                assertCalls(stranger, {}, 'a notice without the quest')
            end)

            local function assertPlain(rec, message, id, first, second, label)
                assert(message ~= nil and message.id == id and not message.withActor
                    and message.owner == rec.worldMaster and message.channel == bahamut.messageType.SYSTEM
                    and message.params[1] == first and message.params[2] == second,
                    label .. ' is ' .. id .. ' (' .. tostring(first) .. ', ' .. tostring(second) .. '), got '
                    .. tostring(message and message.id) .. ' (' .. tostring(message and message.params[1])
                    .. ', ' .. tostring(message and message.params[2]) .. ')')
            end

            -- Guards the unlock (EaqSFHsk1gE 00:00:12, FKfZzY_V99o 00:00:50): 51034 per captive on
            -- its first talk, 51050 after the first unlock of the run and as the reminder.
            it('unlocks Parley with each captive on the first talk at Prog 25', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local rec, player, owned = makeDutyFixture(25, { zoneId = THE_BOWL_OF_EMBERS, privateArea = BOWL_CONTENT })
                local _, _npcs, section = bahamut.test.dispatch.npcRoute(quest, THE_BOWL_OF_EMBERS,
                    'Man308_Tempered_Lalafell_Maid')
                assert(section.check(nil, 25) and not section.check(nil, 15) and not section.check(nil, 35),
                    'the Bowl section answers Prog 25 alone')

                driveSectionOn(rec, player, owned, quest, THE_BOWL_OF_EMBERS, 'Man308_Tempered_Lalafell_Maid',
                    enpc.TEMPERED_LALAFELL_MAID)
                assert(#rec.messages == 2, 'the first unlock sends two lines')
                assertPlain(rec, rec.messages[1], 51034, 110017, 4000527, 'the maid unlock')
                assertPlain(rec, rec.messages[2], 51050, 0, 4000527, 'the first unlock of the run')
                assert(isFlagSet(rec, 'MaidIntroduced') and isFlagSet(rec, 'ParleyUnlockShown'),
                    'the first unlock records the captive and the run')
                assert(rec.calls[#rec.calls] == 'endEvent', 'the unlock talk closes its window')

                driveSectionOn(rec, player, owned, quest, THE_BOWL_OF_EMBERS, 'Man308_Tempered_Lalafell_Maid',
                    enpc.TEMPERED_LALAFELL_MAID)
                assert(#rec.messages == 3, 'the second talk sends one line')
                assertPlain(rec, rec.messages[3], 51050, 0, 4000527, 'the reminder')

                driveSectionOn(rec, player, owned, quest, THE_BOWL_OF_EMBERS, 'Man308_Tempered_Elezen',
                    enpc.TEMPERED_ELEZEN)
                assert(#rec.messages == 4, 'the Elezen unlock sends one line')
                assertPlain(rec, rec.messages[4], 51034, 110017, 4000526, 'the Elezen unlock')
                assert(isFlagSet(rec, 'ElezenIntroduced'), 'the Elezen unlock records the captive')

                driveSectionOn(rec, player, owned, quest, THE_BOWL_OF_EMBERS, 'Man308_Tempered_Midlander',
                    enpc.TEMPERED_MIDLANDER)
                assert(#rec.messages == 5, 'the Midlander unlock sends one line')
                assertPlain(rec, rec.messages[5], 51034, 110017, 4000525, 'the Midlander unlock')
                assert(isFlagSet(rec, 'MidlanderIntroduced'), 'the Midlander unlock records the captive')
                assert(#rec.delegated == 0 and rec.transition == nil, 'the unlock talks play and move nothing')
            end)

            -- Guards the stood-down captive: 40428 names the talked actor at param 3,
            -- for a settled captive and for any captive once CaptivesStopped ends the phase.
            it('answers a settled captive, or one after the captive phase, with 40428', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 25, flagNames = { 'MaidIntroduced', 'MaidSettled' },     label = 'a settled maid' },
                        { prog = 25, flagNames = { 'MaidIntroduced', 'CaptivesStopped' }, label = 'the maid in the Amalj\'aa phase' },
                        { prog = 25, flagNames = { 'CaptivesStopped' },                   label = 'an unmet maid in the Amalj\'aa phase' },
                        { prog = 35, flagNames = { 'MaidIntroduced' },                    label = 'the maid after the Bowl' },
                    }) do
                    local rec, player, owned = makeDutyFixture(case.prog,
                        { zoneId = THE_BOWL_OF_EMBERS, privateArea = BOWL_CONTENT, flagNames = case.flagNames })
                    local npc = driveSectionOn(rec, player, owned, quest, THE_BOWL_OF_EMBERS,
                        'Man308_Tempered_Lalafell_Maid', bahamut.enpcClass.TEMPERED_LALAFELL_MAID)
                    local line = rec.messages[1]
                    assert(#rec.messages == 1 and line.id == bahamut.parley.message.UNABLE_TO_PARLEY and line.withActor
                        and line.source == player and line.owner == rec.worldMaster and line.params[1] == 0
                        and line.params[2] == 0 and line.params[3] == npc,
                        case.label .. ' answers 40428 with the talked actor at param 3')
                    assert(#callsMatching(rec, '^setFlag:') == 0, case.label .. ' changes no flag')
                    assert(rec.calls[#rec.calls] == 'endEvent', case.label .. ' closes its window')
                end

                local companion = driveSection(quest, THE_BOWL_OF_EMBERS, 'Path_Companion', COMPANION_CLASS_ID, 25,
                    { zoneId = THE_BOWL_OF_EMBERS, privateArea = BOWL_CONTENT })
                assertCalls(companion, { 'endEvent' }, 'the companion in the Bowl')
            end)

            -- Guards the Parley registration: the gate, the silent settle on a
            -- win alone, and the once-only tutorials.
            it('registers each captive as a Parley opponent with the quest\'s gate and settle', function()
                local quest = loadDispatchQuest(row)
                local topics = { 2006, 2013, 2007, 2009, 2010, 2012, 2011, 2008 }
                local opponents =
                {
                    {
                        uniqueId = 'Man308_Tempered_Lalafell_Maid',
                        negotiationRow = 1601,
                        displayNameId = 4000527,
                        introduced = 'MaidIntroduced',
                        settled = 'MaidSettled',
                    },
                    {
                        uniqueId = 'Man308_Tempered_Elezen',
                        negotiationRow = 1501,
                        displayNameId = 4000526,
                        introduced = 'ElezenIntroduced',
                        settled = 'ElezenSettled',
                    },
                    {
                        uniqueId = 'Man308_Tempered_Midlander',
                        negotiationRow = 1401,
                        displayNameId = 4000525,
                        introduced = 'MidlanderIntroduced',
                        settled = 'MidlanderSettled',
                    },
                }
                for _, opponent in ipairs(opponents) do
                    local label = opponent.uniqueId
                    local handler = bahamut.parley.handlerFor(opponent.uniqueId)
                    assert(handler ~= nil, label .. ' is registered at load')
                    assert(handler.tribe == 'tempered' and handler.negotiationRow == opponent.negotiationRow
                        and handler.displayNameId == opponent.displayNameId,
                        label .. ' carries its tribe, table row and display id')
                    assert(#handler.topics == #topics, label .. ' carries the shared topic pool')
                    for index, key in ipairs(topics) do
                        assert(handler.topics[index] == key, label .. ' topic ' .. index .. ' is ' .. key)
                    end

                    local function gate(prog, opts)
                        local _, player = makeFixture(prog, opts)
                        local ok, allowed = pcall(handler.canParley, player)
                        assert(ok, label .. ' canParley must not raise: ' .. tostring(allowed))
                        return allowed
                    end
                    local introduced = { opponent.introduced }
                    assert(gate(25, { holds = false, privateArea = BOWL_CONTENT }) == false,
                        label .. ' refuses a player without the quest')
                    assert(gate(25, { privateArea = BOWL_CONTENT, flagNames = { opponent.introduced, 'CaptivesStopped' } }) == false,
                        label .. ' refuses the Amalj\'aa phase')
                    assert(gate(35, { privateArea = BOWL_CONTENT, flagNames = introduced }) == false,
                        label .. ' refuses after the Bowl')
                    assert(gate(25, { flagNames = introduced }) == false, label .. ' refuses outside any area')
                    assert(gate(25, { privateArea = CELL_CONTENT, flagNames = introduced }) == false,
                        label .. ' refuses another private area')
                    assert(gate(25, { privateArea = BOWL_CONTENT }) == false, label .. ' refuses before the introduction')
                    assert(gate(25,
                            {
                                privateArea = BOWL_CONTENT,
                                flagNames = { opponent.introduced, opponent.settled },
                            }) == false,
                        label .. ' refuses a settled captive')
                    assert(gate(25, { privateArea = BOWL_CONTENT, flagNames = introduced }) == true,
                        label .. ' opens for an introduced, unsettled captive in the Bowl at Prog 25')

                    local rec, player = makeFixture(25, { privateArea = BOWL_CONTENT, flagNames = introduced })
                    withClient(rec, function() handler.onGameStarted(player) end)
                    assertCalls(rec, {}, label .. ' on a game open')
                    withClient(rec, function() handler.onGameEnded(player, 'lost') end)
                    assertCalls(rec, {}, label .. ' on a loss')
                    assert(not isFlagSet(rec, opponent.settled) and #rec.messages == 0,
                        label .. ' keeps the captive open on a loss')
                    withClient(rec, function() handler.onGameEnded(player, 'won') end)
                    assertCalls(rec, { 'setFlag:' .. opponent.settled .. '=true' }, label .. ' on a win')
                    assert(isFlagSet(rec, opponent.settled) and #rec.messages == 0,
                        label .. ' settles the captive on a win with no line')

                    local tutorial, tutorialPlayer = makeFixture(25)
                    assert(handler.shouldShowTutorial(tutorialPlayer) == true
                        and handler.shouldShowTutorial(tutorialPlayer) == false,
                        label .. ' shows the tutorial once')
                    assert(handler.shouldShowWinTutorial(tutorialPlayer) == true
                        and handler.shouldShowWinTutorial(tutorialPlayer) == false,
                        label .. ' shows the closing row once')
                    tutorial.flags[flagBit('ParleyWinSeen')] = false
                    assert(handler.shouldShowWinTutorial(tutorialPlayer) == true,
                        label .. ' shows the closing row again once the run clears ParleyWinSeen')
                end
            end)

            -- Guards the board (FKfZzY_V99o, EaqSFHsk1gE, BaY6LiLrvWw): the eight
            -- shared topics plus the player's class topic when negotiationItem has its row.
            it('adds the player\'s class topic to the captive board when it has a row', function()
                local quest = loadDispatchQuest(row)
                assert(bahamut.parley.topicIcon[1000 + CONJURER_CLASS_ID] ~= nil
                    and bahamut.parley.topicIcon[1000 + ROWLESS_CLASS_ID] == nil,
                    'the conjurer topic has an icon row and class 1 has none')
                for _, uniqueId in ipairs(
                    { 'Man308_Tempered_Lalafell_Maid', 'Man308_Tempered_Elezen', 'Man308_Tempered_Midlander' }) do
                    local handler = bahamut.parley.handlerFor(uniqueId)
                    assert(type(handler.topicsFor) == 'function', uniqueId .. ' builds its board per player')

                    local _, conjurer = makeFixture(25, { activeClassId = CONJURER_CLASS_ID })
                    local board = handler.topicsFor(conjurer)
                    assert(#board == #handler.topics + 1 and board[#board] == 1000 + CONJURER_CLASS_ID,
                        uniqueId .. ' adds the conjurer topic last, got {' .. table.concat(board, ',') .. '}')
                    for index, key in ipairs(handler.topics) do
                        assert(board[index] == key, uniqueId .. ' keeps shared topic ' .. index .. ' as ' .. key)
                    end

                    assert(#handler.topics == 8, uniqueId .. ' leaves the shared pool untouched')

                    local _, rowless = makeFixture(25, { activeClassId = ROWLESS_CLASS_ID })
                    local plain = handler.topicsFor(rowless)
                    assert(#plain == #handler.topics and table.concat(plain, ',') == table.concat(handler.topics, ','),
                        uniqueId .. ' adds nothing for a class without a row, got {' .. table.concat(plain, ',') .. '}')
                end
            end)

            -- Guards the speaker binding: each Sands line belongs to one speaker
            -- at journal 20, and no row carries Long-legged Lady's 090_13.
            it('answers the Sands crowd by journal phase after the Bowl', function()
                local quest = loadDispatchQuest(row)
                for classId, line in pairs(sandsReturnLines) do
                    assert(line ~= 'processEvent090_13', 'no Sands speaker reads 090_13')
                    local after = driveHook(quest, 'onTalk', 35, classId, { zoneId = MERCHANTS_WARD })
                    assertDelegated(after, { line }, 'ENpc ' .. classId .. ' at Prog 35')
                    assert(after.delegateArgs[line].n == 0, 'ENpc ' .. classId .. ' passes nothing')
                    assertCalls(after, { 'delegateEvent:' .. line, 'endEvent', 'updateENpcs' }, 'ENpc ' .. classId .. ' at Prog 35')
                    for _, prog in ipairs({ 0, 15, 25 }) do
                        local before = driveHook(quest, 'onTalk', prog, classId, { zoneId = MERCHANTS_WARD })
                        assertCalls(before, { 'endEvent', 'updateENpcs' }, 'ENpc ' .. classId .. ' at Prog ' .. prog)
                    end
                end

                for _, case in ipairs(
                    {
                        { prog = 35, flagNames = { 'RewardSceneSeen' }, label = 'Tataru after the report scene' },
                        { prog = 25, flagNames = {},                    label = 'Tataru at Prog 25' },
                        { prog = 0,  flagNames = {},                    label = 'Tataru at Prog 0' },
                    }) do
                    local rec = driveHook(quest, 'onTalk', case.prog, bahamut.enpcClass.TATARU,
                        { zoneId = MERCHANTS_WARD, flagNames = case.flagNames })
                    assertCalls(rec, { 'endEvent', 'updateENpcs' }, case.label)
                    assert(#rec.delegated == 0, case.label .. ' plays nothing')
                end
            end)

            -- Guards the topic list: Tataru lists "Lord Errant" beside her
            -- reselect topic only at the report.
            it('lists Tataru\'s topic only at the report', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  classId = bahamut.enpcClass.TATARU,     offered = false },
                        { prog = 25, classId = bahamut.enpcClass.TATARU,     offered = false },
                        { prog = 35, classId = bahamut.enpcClass.TATARU,     offered = true },
                        { prog = 36, classId = bahamut.enpcClass.TATARU,     offered = false },
                        { prog = 25, classId = bahamut.enpcClass.SERANELIEN, offered = true },
                    }) do
                    local _, player, owned = makeFixture(case.prog, { zoneId = MERCHANTS_WARD })
                    assert(quest.isTalkTopicOffered(player, owned, newNpc(case.classId)) == case.offered,
                        'ENpc ' .. case.classId .. ' at Prog ' .. case.prog .. ' is '
                        .. (case.offered and '' or 'not ') .. 'offered the topic')
                end
            end)

            -- Guards the report: the scene rides the after-warp director out to
            -- the Ul'dah street and pays nothing until the notice.
            it('rides the report scene out to the Ul\'dah street, owing the reward', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(35, { zoneId = MERCHANTS_WARD })
                local paid = withRecorders(rec, function()
                    quest.onTalk(player, owned, newNpc(bahamut.enpcClass.TATARU))
                end)
                assertDelegated(rec, { 'pE90' }, 'the report')
                assertTuple(rec.delegateArgs['pE90'], nil, 'pE90')
                assert(isFlagSet(rec, 'RewardSceneSeen'), 'the scene records itself')
                assertCalls(rec,
                    {
                        'delegateEvent:pE90',
                        'endEvent',
                        'setFlag:RewardSceneSeen=true',
                        'setCharVar:' .. bahamut.quest.noticeKickerVar .. '=' .. quest.questId,
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                    }, 'the report')
                assert(rec.noticeDirector.classPath == 'AfterQuestWarpDirector' and rec.noticeDirectorZoneId == ULDAH,
                    'the notice director is minted in zone 175, where the warp lands')
                assert(rec.zoneChange.zoneId == ULDAH and rec.zoneChange.area == nil and rec.zoneChange.level == 0
                    and rec.zoneChange.spawnType == 15,
                    'the report warps to public Ul\'dah')
                assertLanding(rec.zoneChange, ULDAH_STREET, 'the report warp')
                assert(rec.transition == nil and #paid == 0 and rec.completed == nil,
                    'the scene neither pays nor completes')
            end)

            -- Guards the payout (5bcdxpR9cIs 00:25:52): the veil, the linkshell end,
            -- the panel, the completion and the silent Of Men They Sing grant, once,
            -- with no pearl and no item.
            it('pays the reward and completes the quest on the after-warp notice', function()
                local quest = loadDispatchQuest(row)
                assert(quest.afterWarpDirector == 'AfterQuestWarpDirector', 'the reward rides the shared notice director')
                local rec, player, owned = makeDutyFixture(35, { zoneId = ULDAH, flagNames = { 'RewardSceneSeen' } })
                local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endOfNpcLsMsgs',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'grant',
                        'completeQuest:' .. LORD_ERRANT,
                        'addQuest:' .. OF_MEN_THEY_SING,
                        'sequelStart',
                        'endEvent',
                    },
                    'the after-warp notice')
                local panel = rec.delegateArgs['sqrwa']
                assert(panel.n == 4 and panel[1] == 32500 and panel[2] == 1 and panel[3] == 1 and panel[4] == 2,
                    'the reward panel carries the declared exp and (1, 1, 2)')
                assert(rec.transition.prog.from == 35 and rec.transition.prog.to == 36
                    and rec.transition.journal.phase == 20 and rec.transition.cause == 'coroutineComplete',
                    'the completion records Prog 35 -> 36 at journal 20')
                assert(#paid == 1 and paid[1].exp == 32500 and paid[1].gil == 114000
                    and paid[1].npcLinkshells == nil and paid[1].items == nil,
                    'the notice pays 32500 exp and 114000 gil once, with no pearl and no item')
                assert(rec.completed == LORD_ERRANT and rec.addedQuest == OF_MEN_THEY_SING
                    and rec.addedQuestSilent == true,
                    'the notice completes the quest and grants Of Men They Sing silently')

                local repeated = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assert(#repeated == 0, 'a repeated notice pays nothing')

                for _, case in ipairs(
                    {
                        { prog = 35, flagNames = {},                    label = 'a notice before the report scene' },
                        { prog = 25, flagNames = { 'RewardSceneSeen' }, label = 'a Prog 25 notice' },
                    }) do
                    local early, earlyPlayer, earlyOwned = makeDutyFixture(case.prog, { zoneId = ULDAH, flagNames = case.flagNames })
                    local earlyPaid = withRecorders(early, function()
                        quest.onNotice(earlyPlayer, earlyOwned, nil)
                    end)
                    assertCalls(early, { 'endEvent' }, case.label)
                    assert(#earlyPaid == 0, case.label .. ' pays nothing')
                end
            end)

            -- Guards the lost-notice fallback: Tataru pays in the public ward
            -- and in both past copies of the Sands, through the alias group.
            it('pays the reward from the fallback Tataru talk when the notice is lost', function()
                local quest = loadDispatchQuest(row)
                local route, _, section = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Tataru')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes the Tataru alias group')
                assert(section.priority == bahamut.questPriority.ACTIVE, 'the fallback answers at ACTIVE priority')
                for _, uniqueId in ipairs({ 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' }) do
                    local rec, player, owned = makeDutyFixture(35,
                        { zoneId = MERCHANTS_WARD, flagNames = { 'RewardSceneSeen' } })
                    assert(section.check(player, 35, owned) == true, 'the fallback answers Prog 35 once the scene is seen')
                    local active = bahamut.questDispatch.findActiveRoute(player, uniqueId)
                    assert(active ~= nil and active.entry.npc.onTrigger == route.onTrigger
                        and active.entry.priority == bahamut.questPriority.ACTIVE,
                        uniqueId .. ' routes to the fallback through the alias group')
                    local paid = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(bahamut.enpcClass.TATARU), owned)
                    end)
                    assertCalls(rec,
                        {
                            'endOfNpcLsMsgs',
                            'delegateEvent:sqrwa',
                            'transition:completion:event',
                            'grant',
                            'completeQuest:' .. LORD_ERRANT,
                            'addQuest:' .. OF_MEN_THEY_SING,
                            'sequelStart',
                            'endEvent',
                        }, 'the fallback at ' .. uniqueId)
                    assert(#paid == 1 and paid[1].exp == 32500 and paid[1].gil == 114000,
                        'the fallback pays the declared reward once')
                    assert(rec.zoneChange == nil and #rec.kicks == 0 and rec.addedQuest == OF_MEN_THEY_SING
                        and rec.addedQuestSilent == true,
                        'the fallback neither warps nor kicks another notice, and grants Of Men They Sing silently')
                    local repeated = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(bahamut.enpcClass.TATARU), owned)
                    end)
                    assert(#repeated == 0, 'a repeated fallback talk pays nothing')
                end

                local _, unseenPlayer, unseenOwned = makeDutyFixture(35, { zoneId = MERCHANTS_WARD })
                assert(section.check(unseenPlayer, 35, unseenOwned) == false
                    and bahamut.questDispatch.findActiveRoute(unseenPlayer, 'Merchward_Tataru') == nil,
                    'before the report scene the engine-hook route owns Tataru')
            end)

            -- Guards the journal parameters: parameter 3 swaps row 220 for 221
            -- once the summoning is seen, and the rows read the nickname.
            it('reports the summoning flag and the nickname as journal parameters', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 5, 10, 15, 25, 35, 36 }) do
                    for _, seen in ipairs({ false, true }) do
                        local _, player, owned = makeFixture(prog, { flagNames = seen and { 'RitualSeen' } or {} })
                        local a, b, c, d, e, f = quest.getJournalInformation(player, owned)
                        local expected = seen and 1 or 0
                        assert(a == 0 and b == expected and c == 0 and d == 0 and e == 0 and f == COMPANION_NICKNAME,
                            'Prog ' .. prog .. ' with the summoning ' .. (seen and 'seen' or 'unseen') .. ' reports (0, '
                            .. expected .. ', 0, 0, 0, nickname), got (' .. tostring(a) .. ', ' .. tostring(b) .. ', '
                            .. tostring(c) .. ', ' .. tostring(d) .. ', ' .. tostring(e) .. ', ' .. tostring(f) .. ')')
                    end
                end
            end)
        end,
    },
    {
        name = 'Of Men They Sing',
        questPath = 'scripts/quests/main_scenario/10_Of_Men_They_Sing.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Of Men They Sing
            -----------------------------------

            dofile('scripts/utils/utils.lua')
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/quest_graphic.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/data/instance_routes.lua')

            local OF_MEN_THEY_SING = bahamut.quest.mainScenario.OF_MEN_THEY_SING
            local LORD_ERRANT = bahamut.quest.mainScenario.LORD_ERRANT
            local FUTURES_PERFECT = bahamut.quest.mainScenario.FUTURES_PERFECT
            local ULDAH = bahamut.zone.ULDAH
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local EAST_SHROUD = bahamut.zone.EAST_SHROUD
            local PATH_OF_THE_TWELVE = bahamut.npcLinkshell.PATH_OF_THE_TWELVE
            local ASHCROWN_CONSORTIUM = bahamut.npcLinkshell.ASHCROWN_CONSORTIUM

            -- data/quests.yaml row 110018: the quest gates on class level 42.
            local QUEST_LEVEL = 42

            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4
            local COMPANION_NICKNAME = 'Corwin'
            local CONJURER_CLASS_ID = 23

            local CONTENT = 'SimpleContentMan40201'
            local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan40201.winSignal
            -- xtx/displayName row 4000257 "???", the pearl's unnamed sender.
            local UNKNOWN_SENDER = 4000257
            local DEAD_RELATIVE = 3

            local LANDING = { x = 1970.677, y = 34.220, z = -1465.982, rot = 3.033 }
            local EXIT = { x = 1870.347, y = 20.411, z = -1731.395, rot = 1.457 }
            local ULDAH_STREET = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

            -- Row 110018 keys its text on journal 0-4, 5-14 and 15, so the journal trails the Prog.
            local journalByProg = { [0] = 0, [5] = 1, [10] = 5, [15] = 15, [16] = 15 }

            local function journalFor(prog)
                return journalByProg[prog] or prog
            end

            local function flagBit(name)
                local definition = Quest.getByQuestId(OF_MEN_THEY_SING)
                assert(definition ~= nil and definition.flags[name] ~= nil,
                    'Of Men They Sing declares flag ' .. tostring(name))
                return definition.flags[name]
            end

            local function flagName(bit)
                local definition = Quest.getByQuestId(OF_MEN_THEY_SING)
                for name, declared in pairs(definition and definition.flags or {}) do
                    if declared == bit then
                        return name
                    end
                end

                return tostring(bit)
            end

            local function isFlagSet(rec, name)
                return rec.flags[flagBit(name)] == true
            end

            local function copyOf(source)
                local copy = {}
                for key, value in pairs(source or {}) do
                    copy[key] = value
                end

                return copy
            end

            local function makeFixture(prog, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    prog = prog,
                    phase = opts.phase or journalFor(prog),
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    warps = {},
                    contentWarps = {},
                    applied = copyOf(opts.applied),
                    messages = {},
                    npcLs = {},
                    parks = {},
                    signals = copyOf(opts.signals),
                    sent = {},
                    vars = copyOf(opts.vars),
                    counters = copyOf(opts.counters),
                    level = opts.level or QUEST_LEVEL,
                    zoneId = opts.zoneId or MERCHANTS_WARD,
                    privateArea = opts.privateArea,
                    privateAreaType = opts.privateAreaType or 1,
                    holds = opts.holds ~= false,
                    completedQuests = opts.completedQuests or {},
                    worldMaster = { actorId = 0x5FF80001 },
                    companion =
                    {
                        actorClassId = COMPANION_CLASS_ID,
                        skin = 5,
                        personality = COMPANION_PERSONALITY,
                        coordinate = 1,
                        nickname = COMPANION_NICKNAME,
                    },
                }
                for _, name in ipairs(opts.flagNames or {}) do
                    rec.flags[flagBit(name)] = true
                end

                local owned
                owned =
                {
                    questId = OF_MEN_THEY_SING,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setFlag:' .. flagName(bit) .. '=' .. tostring(value)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    nextPhase = function(_self, value)
                        rec.phase = value
                        rec.calls[#rec.calls + 1] = 'nextPhase:' .. tostring(value)
                    end,
                    getCounter = function(_self, index) return rec.counters[index] or 0 end,
                    setCounter = function(_self, index, value)
                        rec.counters[index] = value
                        rec.calls[#rec.calls + 1] = 'setCounter:' .. tostring(index) .. '=' .. tostring(value)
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
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function(_self, id)
                        if rec.holds and id == OF_MEN_THEY_SING then
                            return owned
                        end

                        return nil
                    end,
                    hasQuest = function(_self, id) return rec.holds and id == OF_MEN_THEY_SING end,
                    hasCompletedQuest = function(_self, id) return rec.completedQuests[id] == true end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name) .. '=' .. tostring(value)
                    end,
                    getClassLevel = function() return rec.level end,
                    getClass = function() return CONJURER_CLASS_ID end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = rec.privateAreaType }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    getActorInInstance = function() return nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id, silent)
                        rec.addedQuest = id
                        rec.addedQuestSilent = silent
                        rec.calls[#rec.calls + 1] = 'addQuest:' .. tostring(id)
                    end,
                    completeQuest = function(_self, id)
                        rec.completed = id
                        rec.calls[#rec.calls + 1] = 'completeQuest:' .. tostring(id)
                    end,
                    -- The trailing parameters are the macro's string arguments.
                    sendGameMessageLocalizedDisplayName = function(_self, owner, textId, channel, displayId, ...)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'displayId',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            displayId = displayId,
                            params = { n = select('#', ...), ... },
                        }
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                    end,
                    sendGameMessageCustomSender = function(_self, owner, textId, channel, sender)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'customSender',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            sender = sender,
                        }
                        rec.calls[#rec.calls + 1] = 'npcLsCustom:' .. tostring(textId)
                    end,
                    -- The with-actor overload leads with two actor handles, the
                    -- plain one with the text owner.
                    sendGameMessage = function(_self, a, b, ...)
                        local entry
                        if type(a) == 'table' and type(b) == 'table' then
                            local id, channel = ...
                            entry =
                            {
                                withActor = true,
                                source = a,
                                owner = b,
                                id = id,
                                channel = channel,
                                params = { n = math.max(select('#', ...) - 2, 0), select(3, ...) },
                            }
                        else
                            entry =
                            {
                                withActor = false,
                                owner = a,
                                id = b,
                                channel = (...),
                                params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                            }
                        end

                        rec.messages[#rec.messages + 1] = entry
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(entry.id)
                    end,
                }
                return rec, player, owned
            end

            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the camp's area builds the content (from = 'currentArea'),
            -- the director it hands back, and the notice kick that rides the warp flush.
            local function installDutyMocks(rec, player)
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
                        rec.areas[#rec.areas + 1] =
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
                player.getZone = function()
                    return
                    {
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing.
            local NO_ANSWER = {}

            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getWorldMaster = _G.getWorldMaster,
                    sendSignal = _G.sendSignal,
                }
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { n = select('#', ...), ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getWorldMaster = function() return rec.worldMaster end
                _G.sendSignal = function(signal)
                    rec.sent[#rec.sent + 1] = signal
                    rec.calls[#rec.calls + 1] = 'sendSignal:' .. tostring(signal)
                end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getWorldMaster = saved.getWorldMaster
                _G.sendSignal = saved.sendSignal
            end

            -- The waiter parks on the win alone. The queue answers each park in
            -- order; an exhausted queue or a name the park does not hold moves the
            -- Prog off the duty, which ends the waiter the way a fail does.
            local function installSignalMocks(rec)
                local saved =
                {
                    waitForSignal = _G.waitForSignal,
                    kickEventContinue = _G.kickEventContinue,
                }
                rec.stashed = {}
                _G.waitForSignal = function(name)
                    rec.parks[#rec.parks + 1] = { name, kind = 'single', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(name)
                    local fired = table.remove(rec.signals, 1)
                    if fired ~= name then
                        if fired ~= nil then
                            rec.stashed[#rec.stashed + 1] = fired
                        end

                        rec.prog = 0
                    end

                    return name
                end
                _G.kickEventContinue = function(_player, _actor, trigger)
                    rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                end
                return saved
            end

            local function restoreSignalMocks(saved)
                _G.waitForSignal = saved.waitForSignal
                _G.kickEventContinue = saved.kickEventContinue
            end

            -- The pcall keeps a failure inside a hook from leaking the swapped
            -- globals into the specs that run after this one.
            local function withClient(rec, body)
                local saved = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(saved)
                assert(ok, err)
            end

            -- The declared reward is paid by the transition, so it is recorded
            -- beside the client calls. The payout runs the registered sequel's
            -- onStart, and dispatch reset keeps the registry, so a stand-in
            -- records that call in place of the real Futures Perfect.
            local function withRecorders(rec, body)
                local paid = {}
                local savedReward = bahamut.questReward
                bahamut.questReward =
                {
                    grant = function(_player, reward)
                        paid[#paid + 1] = reward
                        rec.calls[#rec.calls + 1] = 'grant'
                    end,
                }
                local savedSequel = bahamut.quest._byQuestId[FUTURES_PERFECT]
                bahamut.quest._byQuestId[FUTURES_PERFECT] =
                {
                    onStart = function(_player, _owned) rec.calls[#rec.calls + 1] = 'sequelStart' end,
                }
                local savedClient = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(savedClient)
                bahamut.quest._byQuestId[FUTURES_PERFECT] = savedSequel
                bahamut.questReward = savedReward
                assert(ok, err)
                return paid
            end

            -- The dead relative is bahamut's roll, so each case that accepts pins it.
            local function withRelativeRoll(quest, relative, body)
                local saved = rawget(quest, 'rollDeadRelative')
                local rolls = 0
                quest.rollDeadRelative = function()
                    rolls = rolls + 1
                    return relative
                end
                local ok, err = pcall(body)
                quest.rollDeadRelative = saved
                assert(ok, err)
                return rolls
            end

            local function newNpc(classId)
                return { getActorClassId = function() return classId end }
            end

            local function driveHookOn(rec, player, owned, quest, hook, classId)
                withClient(rec, function()
                    quest[hook](player, owned, newNpc(classId))
                end)
                return rec
            end

            local function driveHook(quest, hook, prog, classId, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            local function driveSectionOn(rec, player, owned, quest, zoneId, uniqueId, classId)
                local route = bahamut.test.dispatch.npcRoute(quest, zoneId, uniqueId)
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. uniqueId)
                local npc = newNpc(classId)
                withClient(rec, function() route.onTrigger(player, npc, owned) end)
                return npc
            end

            -- The director waiter is a coroutine in production; the park mocks
            -- answer it straight through.
            local function runWaiter(quest, rec, player)
                local savedClient = installClientMocks(rec)
                local savedSignals = installSignalMocks(rec)
                local ok, err = pcall(function()
                    quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent')
                end)
                restoreSignalMocks(savedSignals)
                restoreClientMocks(savedClient)
                assert(ok, err)
                return rec
            end

            local function derive(quest, prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                quest.onStateChange(player, owned)
                return rec
            end

            local function markersAt(quest, prog, opts)
                local _, player, owned = makeFixture(prog, opts)
                return { quest.getJournalMarkers(player, owned) }
            end

            local function assertCallOrder(rec, order, label)
                local previous = 0
                for _, needle in ipairs(order) do
                    local at = callIndex(rec, needle, previous)
                    assert(at ~= nil,
                        label .. ' must record ' .. needle .. ' in order; calls: '
                        .. table.concat(rec.calls, ','))
                    previous = at
                end
            end

            local function assertCalls(rec, expected, label)
                assert(#rec.calls == #expected and table.concat(rec.calls, ',') == table.concat(expected, ','),
                    label .. ' must record exactly {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.calls, ',') .. '}')
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local function assertDelegated(rec, expected, label)
                assert(#rec.delegated == #expected,
                    label .. ' must delegate {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.delegated, ',') .. '}')
                for index, eventName in ipairs(expected) do
                    assert(rec.delegated[index] == eventName,
                        label .. ' must delegate ' .. eventName .. ' at ' .. index .. ', got '
                        .. tostring(rec.delegated[index]))
                end
            end

            local function messagesWithId(rec, id)
                local found = {}
                for _, message in ipairs(rec.messages) do
                    if message.id == id then
                        found[#found + 1] = message
                    end
                end

                return found
            end

            local function assertMarkers(got, expected, label)
                table.sort(got)
                table.sort(expected)
                assert(#got == #expected and table.concat(got, ',') == table.concat(expected, ','),
                    label .. ' marks {' .. table.concat(expected, ',') .. '}, got {' .. table.concat(got, ',') .. '}')
            end

            -- The companion tuple rides every scene as A3..A7; a trailing value follows it.
            local function assertTuple(args, trailing, label)
                local tuple = { COMPANION_NICKNAME, 5, COMPANION_PERSONALITY, 1, bahamut.initialTown.ULDAH }
                assert(args ~= nil, label .. ' must be delegated')
                for index, value in ipairs(tuple) do
                    assert(args[index] == value, label .. ' slot ' .. index .. ' should be '
                        .. tostring(value) .. ', got ' .. tostring(args[index]))
                end

                assert(args.n == #tuple + (trailing == nil and 0 or 1),
                    label .. ' carries ' .. (#tuple + (trailing == nil and 0 or 1)) .. ' values, got '
                    .. tostring(args.n))
                if trailing ~= nil then
                    assert(args[#tuple + 1] == trailing, label .. ' ends with ' .. tostring(trailing))
                end
            end

            local function assertRow(rec, classId, icon, talk, push, label)
                assert(rec.icons[classId] == icon and rec.talked[classId] == talk and rec.pushed[classId] == push,
                    label .. ' declares ENpc ' .. classId .. ' as icon ' .. tostring(icon) .. ', talk '
                    .. tostring(talk) .. ', push ' .. tostring(push) .. ', got icon ' .. tostring(rec.icons[classId])
                    .. ', talk ' .. tostring(rec.talked[classId]) .. ', push ' .. tostring(rec.pushed[classId]))
            end

            local LAUNCH =
            {
                'createContentArea',
                'addDirector',
                'startDirector:false',
                'setLoginDirector',
                'kickEvent',
                'changeZoneContent',
            }

            local function withLaunch(prefix)
                local order = copyOf(prefix)
                for _, call in ipairs(LAUNCH) do
                    order[#order + 1] = call
                end

                return order
            end

            local function assertNineIviesLaunch(rec, label)
                assert(#rec.areas == 1 and rec.areas[1].path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and rec.areas[1].actor == 'Man40201' and rec.areas[1].content == CONTENT
                    and rec.areas[1].director == 'Quest/QuestDirectorMan40201' and rec.areas[1].zoneId == EAST_SHROUD,
                    label .. ' builds the zone 151 simple content area under the Man402 director')
                assert(#rec.kicks == 1 and rec.kicks[1].trigger == 'noticeEvent' and rec.kicks[1].flag == true,
                    label .. ' arms the loading veil with the notice kick')
                assertLanding(rec.contentWarps[1], LANDING, label)
                assert(rec.contentWarps[1].spawnType == 16, label .. ' warps with spawn type 16')
            end

            local SANDS_CROWD =
            {
                bahamut.enpcClass.SERANELIEN,
                bahamut.enpcClass.SAHJA_ZHWAN,
                bahamut.enpcClass.NENEKANI,
                bahamut.enpcClass.GODFREY,
                bahamut.enpcClass.FENANA,
                bahamut.enpcClass.NONORU,
            }

            -- Guards the holder grant: Lord Errant's payout runs this on the
            -- resumed notice, and addQuest seeds phase 0, so the start writes
            -- journal 0 and prints no journal line.
            it('seeds the holder at Prog 0, journal 0, and arms the Path pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onStart(player, owned) end)
                assert(rec.transition and rec.transition.milestone == 'quest:start'
                    and rec.transition.prog.to == 0 and rec.transition.journal.phase == 0
                    and rec.transition.cause == 'coroutineComplete',
                    'onStart records quest:start at Prog 0 with journal 0')
                assertCalls(rec,
                    { 'endEvent', 'transition:quest:start', 'updateENpcs', 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE },
                    'onStart')
                assert(PATH_OF_THE_TWELVE == 6, 'the pearl rides the Path of the Twelve linkshell 6')
            end)

            it('only ends the event when the grant found no scenario slot', function()
                local quest = loadDispatchQuest(row)
                local rec, player = makeFixture(0)
                withClient(rec, function() quest.onStart(player, nil) end)
                assertCalls(rec, { 'endEvent' }, 'a slotless onStart')
                assert(rec.transition == nil, 'a slotless onStart records nothing')
            end)

            -- Guards the pearl (1BlxrjN_vu8 00:10, 00:20): every Prog 0 read sends
            -- man402 row 1 from the "???" sender, the first read alone steps the
            -- linkshell, and no read ends it; the accept does.
            it('repeats the distress call on every read at Prog 0 only', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                assert(bahamut.questText.ofMenTheySing.SOMEONE_ANYONE_MUST_SEND_HELP == 1,
                    'the plea is man402 row 1')
                for step = 1, 3 do
                    local mark = #rec.calls
                    local read = #rec.npcLs
                    withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, step) end)
                    assert(#rec.npcLs == read + 1, 'read ' .. step .. ' sends exactly one pearl line')
                    local line = rec.npcLs[#rec.npcLs]
                    assert(line.kind == 'displayId' and line.owner == owned and line.textId == 1
                        and line.channel == bahamut.messageType.NPC_LINKSHELL and line.displayId == UNKNOWN_SENDER
                        and line.params.n == 0,
                        'read ' .. step .. ' sends row 1 on the pearl channel from display 4000257')
                    local calls = {}
                    for index = mark + 1, #rec.calls do calls[#calls + 1] = rec.calls[index] end

                    local expected = step == 1 and { 'npcLs:1', 'readNpcLsMsg', 'endEvent', 'updateENpcs' }
                        or { 'npcLs:1', 'endEvent', 'updateENpcs' }
                    assert(table.concat(calls, ',') == table.concat(expected, ','),
                        'read ' .. step .. ' records {' .. table.concat(expected, ',') .. '}, got {'
                        .. table.concat(calls, ',') .. '}')
                end

                assert(not callsContain(rec, 'endOfNpcLsMsgs'), 'no read ends the linkshell')
                assert(rec.transition == nil, 'the pearl never advances the quest')

                for _, case in ipairs(
                    {
                        { prog = 5, sheetRow = PATH_OF_THE_TWELVE,  label = 'the Path pearl at Prog 5' },
                        { prog = 0, sheetRow = ASHCROWN_CONSORTIUM, label = 'the Ashcrown pearl at Prog 0' },
                    }) do
                    local other, otherPlayer, otherOwned = makeFixture(case.prog)
                    withClient(other, function() quest.onNpcLS(otherPlayer, otherOwned, case.sheetRow, 1) end)
                    assert(#other.npcLs == 0, case.label .. ' reads nothing')
                    assertCalls(other, { 'endEvent', 'updateENpcs' }, case.label)
                end
            end)

            it('keeps canAcceptQuest truthful and canCompleteQuest false', function()
                local quest = loadDispatchQuest(row)
                local finished = { [LORD_ERRANT] = true }
                for _, case in ipairs(
                    {
                        { opts = { holds = false, completedQuests = finished },                          offered = true,  label = 'a Lord Errant finisher' },
                        { opts = { holds = false, completedQuests = finished, level = QUEST_LEVEL - 1 }, offered = false, label = 'a finisher below level 42' },
                        { opts = { holds = false },                                                      offered = false, label = 'a stranger' },
                        { opts = { completedQuests = finished },                                         offered = false, label = 'a holder' },
                        {
                            opts = { holds = false, completedQuests = { [LORD_ERRANT] = true, [OF_MEN_THEY_SING] = true } },
                            offered = false,
                            label = 'an Of Men They Sing finisher',
                        },
                    }) do
                    local _, player = makeFixture(0, case.opts)
                    assert(quest.canAcceptQuest(player) == case.offered,
                        case.label .. ' is ' .. (case.offered and '' or 'not ') .. 'offered the quest')
                end

                for _, prog in ipairs({ 0, 5, 10, 15, 16 }) do
                    local _, player = makeFixture(prog)
                    assert(quest.canCompleteQuest(player) == false, 'Prog ' .. prog .. ' answers false')
                end
            end)

            -- Guards the flag bits: the duty tick and the scout talk address these by name.
            it('declares the flags on their fixed bits and the relative counter', function()
                loadDispatchQuest(row)
                local definition = Quest.getByQuestId(OF_MEN_THEY_SING)
                local expected = { CampSceneSeen = 0, RewardSceneSeen = 1, HoundsDefeated = 2 }
                local count = 0
                for name, bit in pairs(expected) do
                    count = count + 1
                    assert(definition.flags[name] == bit,
                        name .. ' is bit ' .. bit .. ', got ' .. tostring(definition.flags[name]))
                end

                local declaredCount = 0
                for _ in pairs(definition.flags) do
                    declaredCount = declaredCount + 1
                end

                assert(declaredCount == count, 'the quest declares ' .. count .. ' flags, got ' .. declaredCount)
                assert(definition.counters.deadRelative == 0, 'the dead relative rides counter slot 0')
            end)

            -- Guards the level gate: below 42 Tataru keeps her talk (the reselect
            -- topic) but carries no offer icon, lists no topic and answers nothing.
            it('gates Tataru\'s offer on level 42', function()
                local quest = loadDispatchQuest(row)
                local tataru = bahamut.enpcClass.TATARU
                local below = derive(quest, 0, { level = QUEST_LEVEL - 1 })
                assertRow(below, tataru, bahamut.questIcon.NONE, true, false, 'journal 0 below level 42')
                local _, belowPlayer, belowOwned = makeFixture(0, { level = QUEST_LEVEL - 1 })
                assert(quest.isTalkTopicOffered(belowPlayer, belowOwned, newNpc(tataru)) == false,
                    'below level 42 Tataru lists no Of Men They Sing topic')
                local talk = driveHook(quest, 'onTalk', 0, tataru, { level = QUEST_LEVEL - 1 })
                assertCalls(talk, { 'endEvent', 'updateENpcs' }, 'an under-level talk')
                assert(#talk.delegated == 0, 'an under-level talk plays nothing')

                local met = derive(quest, 0)
                assertRow(met, tataru, bahamut.questIcon.MAP, true, false, 'journal 0 at level 42')
                local _, metPlayer, metOwned = makeFixture(0)
                assert(quest.isTalkTopicOffered(metPlayer, metOwned, newNpc(tataru)) == true,
                    'at level 42 Tataru lists the topic')
            end)

            -- Guards the accept values: pES answers 1 or true on the accept; any
            -- other value leaves the holder armed with the pearl still readable.
            it('accepts on a 1 or true from pES and holds on a decline', function()
                local quest = loadDispatchQuest(row)
                for _, answer in ipairs({ 1, true }) do
                    local label = 'answer ' .. tostring(answer)
                    local rec, player, owned = makeDutyFixture(0, { answers = { pES = answer } })
                    local rolls = withRelativeRoll(quest, DEAD_RELATIVE, function()
                        driveHookOn(rec, player, owned, quest, 'onTalk', bahamut.enpcClass.TATARU)
                    end)
                    assertCalls(rec,
                        {
                            'delegateEvent:pES',
                            'endEvent',
                            'setCounter:0=' .. DEAD_RELATIVE,
                            'transition:sands:accept',
                            'updateENpcs',
                            'endOfNpcLsMsgs',
                        }, label)
                    assertTuple(rec.delegateArgs['pES'], nil, 'pES on ' .. label)
                    assert(rolls == 1, label .. ' rolls the relative once')
                    assert(rec.transition.prog.from == 0 and rec.transition.prog.to == 5
                        and rec.transition.journal.phase == 1 and rec.transition.cause == 'coroutineComplete',
                        label .. ' records sands:accept as Prog 0 -> 5 at journal 1')
                end

                for _, answer in ipairs({ 2, NO_ANSWER }) do
                    local label = answer == NO_ANSWER and 'an empty answer' or 'answer ' .. tostring(answer)
                    local rec, player, owned = makeDutyFixture(0, { answers = { pES = answer } })
                    local rolls = withRelativeRoll(quest, DEAD_RELATIVE, function()
                        driveHookOn(rec, player, owned, quest, 'onTalk', bahamut.enpcClass.TATARU)
                    end)
                    assertCalls(rec, { 'delegateEvent:pES', 'endEvent', 'updateENpcs' }, label)
                    assert(rec.transition == nil and rolls == 0 and rec.counters[0] == nil,
                        label .. ' records no transition and rolls no relative')
                end
            end)

            it('keeps an existing relative on a repeat accept path', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(0, { answers = { pES = 1 }, counters = { [0] = 2 } })
                local rolls = withRelativeRoll(quest, DEAD_RELATIVE, function()
                    driveHookOn(rec, player, owned, quest, 'onTalk', bahamut.enpcClass.TATARU)
                end)
                assert(#callsMatching(rec, '^setCounter:') == 0 and rolls == 0 and rec.counters[0] == 2,
                    'an existing relative is kept')
                assert(rec.transition and rec.transition.milestone == 'sands:accept', 'the accept still records')
            end)

            -- Guards the speaker binding (man402 000_x before the duty, 020_x after it):
            -- the crowd answers by journal phase, and only Nenekani reads the tuple.
            it('answers Tataru\'s reminder and the crowd by journal phase', function()
                local quest = loadDispatchQuest(row)
                local enpc = bahamut.enpcClass
                local before =
                {
                    [enpc.TATARU] = 'processEvent000_7',
                    [enpc.SERANELIEN] = 'processEvent000_1',
                    [enpc.SAHJA_ZHWAN] = 'processEvent000_2',
                    [enpc.NENEKANI] = 'pE03',
                    [enpc.GODFREY] = 'processEvent000_4',
                    [enpc.FENANA] = 'processEvent000_5',
                    [enpc.NONORU] = 'processEvent000_6',
                }
                local after =
                {
                    [enpc.SERANELIEN] = 'processEvent020_1',
                    [enpc.SAHJA_ZHWAN] = 'processEvent020_2',
                    [enpc.NENEKANI] = 'pE23',
                    [enpc.GODFREY] = 'processEvent020_4',
                    [enpc.FENANA] = 'processEvent020_5',
                    [enpc.NONORU] = 'processEvent020_6',
                }
                local tupled = { pE03 = true, pE23 = true }
                for _, case in ipairs(
                    {
                        { prog = 5,  lines = before, label = 'journal 1' },
                        { prog = 10, lines = before, label = 'journal 5 after a failure' },
                        { prog = 15, lines = after,  label = 'journal 15',               flagNames = { 'RewardSceneSeen' } },
                    }) do
                    for classId, line in pairs(case.lines) do
                        local label = 'ENpc ' .. classId .. ' at ' .. case.label
                        local rec = driveHook(quest, 'onTalk', case.prog, classId, { flagNames = case.flagNames })
                        assertDelegated(rec, { line }, label)
                        assertCalls(rec, { 'delegateEvent:' .. line, 'endEvent', 'updateENpcs' }, label)
                        if tupled[line] then
                            assertTuple(rec.delegateArgs[line], nil, line)
                        else
                            assert(rec.delegateArgs[line].n == 0, label .. ' passes nothing')
                        end
                    end
                end

                local report = driveHook(quest, 'onTalk', 15, enpc.TATARU, { flagNames = { 'RewardSceneSeen' } })
                assertCalls(report, { 'endEvent', 'updateENpcs' }, 'Tataru after the report scene')
                for _, classId in ipairs(SANDS_CROWD) do
                    local holder = driveHook(quest, 'onTalk', 0, classId)
                    assertCalls(holder, { 'endEvent', 'updateENpcs' }, 'ENpc ' .. classId .. ' at the holder')
                end
            end)

            it('lists Tataru\'s topic except for an under-level holder', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  level = QUEST_LEVEL - 1, classId = bahamut.enpcClass.TATARU,     offered = false },
                        { prog = 0,  level = QUEST_LEVEL,     classId = bahamut.enpcClass.TATARU,     offered = true },
                        { prog = 5,  level = QUEST_LEVEL - 1, classId = bahamut.enpcClass.TATARU,     offered = true },
                        { prog = 10, level = QUEST_LEVEL - 1, classId = bahamut.enpcClass.TATARU,     offered = true },
                        { prog = 15, level = QUEST_LEVEL - 1, classId = bahamut.enpcClass.TATARU,     offered = true },
                        { prog = 0,  level = QUEST_LEVEL - 1, classId = bahamut.enpcClass.SERANELIEN, offered = true },
                    }) do
                    local _, player, owned = makeFixture(case.prog, { level = case.level })
                    assert(quest.isTalkTopicOffered(player, owned, newNpc(case.classId)) == case.offered,
                        'ENpc ' .. case.classId .. ' at Prog ' .. case.prog .. ' level ' .. case.level .. ' is '
                        .. (case.offered and '' or 'not ') .. 'offered the topic')
                end
            end)

            -- Guards the marker set against data/journal_markers.yaml; retail's duty
            -- map shows no quest marker at phase 5.
            it('marks one destination per journal phase', function()
                local quest = loadDispatchQuest(row)
                local marker = bahamut.journalMarker.ofMenTheySing
                assert(marker.TATARU == 11001801 and marker.NINE_IVIES == 11001802 and marker.MARKET_ENTRANCE == 11001803
                    and marker.TATARU_REPORT == 11001804 and marker.SEARCH_POINT == 11001805,
                    'the Man402 markers are client rows 11001801-11001805')
                for _, case in ipairs(
                    {
                        { prog = 0,  opts = {},                                              expected = { marker.TATARU },          label = 'journal 0' },
                        { prog = 0,  opts = { level = QUEST_LEVEL - 1 },                     expected = {},                         label = 'journal 0 below level 42' },
                        { prog = 5,  opts = { zoneId = EAST_SHROUD },                        expected = { marker.NINE_IVIES },      label = 'journal 1' },
                        { prog = 10, opts = { zoneId = EAST_SHROUD },                        expected = { marker.SEARCH_POINT },    label = 'journal 5 in the public Shroud' },
                        { prog = 10, opts = { zoneId = EAST_SHROUD, privateArea = CONTENT }, expected = {},                         label = 'journal 5 inside the duty' },
                        { prog = 15, opts = { zoneId = MERCHANTS_WARD },                     expected = { marker.TATARU_REPORT },   label = 'journal 15 in the Sands' },
                        { prog = 15, opts = { zoneId = ULDAH },                              expected = { marker.MARKET_ENTRANCE }, label = 'journal 15 outside the Sands' },
                    }) do
                    assertMarkers(markersAt(quest, case.prog, case.opts), case.expected, case.label)
                end
            end)

            -- Guards the camp trigger: a HIDE push row, the minimap "!", armed in public zone 151
            -- only, never inside the duty's private copy.
            it('arms the camp trigger with its minimap icon at journals 1 and 5 in public zone 151 only', function()
                local quest = loadDispatchQuest(row)
                local trigger = bahamut.enpcClass.NINE_IVIES_TRIGGER
                local HIDE = bahamut.questIcon.HIDE
                assert(trigger == 1090190, 'the camp trigger is class 1090190')
                for _, prog in ipairs({ 5, 10 }) do
                    local label = 'journal ' .. journalFor(prog)
                    assertRow(derive(quest, prog, { zoneId = EAST_SHROUD }), trigger, HIDE, false, true,
                        label .. ' in public zone 151')
                    assertRow(derive(quest, prog, { zoneId = EAST_SHROUD, privateArea = CONTENT }), trigger, HIDE, false, false,
                        label .. ' inside the duty')
                    assertRow(derive(quest, prog, { zoneId = MERCHANTS_WARD }), trigger, HIDE, false, false,
                        label .. ' in the Sands')
                end

                for _, prog in ipairs({ 0, 15 }) do
                    assert(derive(quest, prog, { zoneId = EAST_SHROUD }).icons[trigger] == nil,
                        'journal ' .. journalFor(prog) .. ' declares no camp trigger row')
                end
            end)

            it('leaves the player where they stand on a declined ask', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 5, bahamut.enpcClass.NINE_IVIES_TRIGGER,
                    { zoneId = EAST_SHROUD, answers = { contentsJoinAskInBasaClass = 2 } })
                assertCalls(rec, { 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }, 'the declined ask')
                assert(rec.transition == nil and #rec.areas == 0 and #rec.contentWarps == 0,
                    'a declined ask builds nothing')
            end)

            -- Guards the first entry (1BlxrjN_vu8 01:25): the ask, man40210 with the
            -- relative as A8 whatever it returns, the record, then the launch in the
            -- order the notice kick needs.
            it('plays the camp scene and launches the duty on the first entry', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 5, bahamut.enpcClass.NINE_IVIES_TRIGGER,
                    {
                        zoneId = EAST_SHROUD,
                        counters = { [0] = DEAD_RELATIVE },
                        answers = { contentsJoinAskInBasaClass = 1, pE10 = NO_ANSWER },
                    })
                assertCalls(rec,
                    withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'delegateEvent:pE10',
                            'setFlag:CampSceneSeen=true',
                            'endEvent',
                            'transition:nineivies:duty',
                            'updateENpcs',
                        }), 'the first entry')
                assertTuple(rec.delegateArgs['pE10'], DEAD_RELATIVE, 'pE10')
                assert(rec.transition.prog.from == 5 and rec.transition.prog.to == 10
                    and rec.transition.journal.phase == 5 and rec.transition.cause == 'coroutineComplete',
                    'the first entry records nineivies:duty as Prog 5 -> 10 at journal 5')
                assertNineIviesLaunch(rec, 'the first entry')
            end)

            -- Guards the retry: a failure or a relog leaves Prog 10 at
            -- journal 5, so the relaunch writes no journal and replays no scene.
            it('relaunches without the scene or a journal write after a failure or a relog', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 10, bahamut.enpcClass.NINE_IVIES_TRIGGER,
                    {
                        zoneId = EAST_SHROUD,
                        flagNames = { 'CampSceneSeen' },
                        applied = { ['nineivies:duty'] = true },
                        answers = { contentsJoinAskInBasaClass = 1 },
                    })
                assertDelegated(rec, { 'contentsJoinAskInBasaClass' }, 'the relaunch')
                assertCalls(rec, withLaunch({ 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }), 'the relaunch')
                assert(rec.transition == nil and #callsMatching(rec, '^nextPhase:') == 0
                    and rec.prog == 10 and rec.phase == 5,
                    'the relaunch spends no milestone and holds Prog 10 at journal 5')
                assertNineIviesLaunch(rec, 'the relaunch')
            end)

            it('hands a trigger push at Prog 0 or 15 to the template', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 15 }) do
                    local rec = driveHook(quest, 'onPush', prog, bahamut.enpcClass.NINE_IVIES_TRIGGER,
                        { zoneId = EAST_SHROUD, answers = { contentsJoinAskInBasaClass = 1 } })
                    assertCalls(rec, { 'endEvent', 'updateENpcs' }, 'the trigger push at Prog ' .. prog)
                end

                local inside = driveHook(quest, 'onPush', 10, bahamut.enpcClass.NINE_IVIES_TRIGGER,
                    { zoneId = EAST_SHROUD, privateArea = CONTENT, answers = { contentsJoinAskInBasaClass = 1 } })
                assertCalls(inside, { 'endEvent', 'updateENpcs' }, 'a push inside the duty')
            end)

            -- Guards the veil: inside the duty the waiter parks on the win; outside
            -- it only derives the rows.
            it('lifts the veil and parks on the win in the duty, and only derives rows outside it', function()
                local quest = loadDispatchQuest(row)
                local rec, pl = makeDutyFixture(10, { zoneId = EAST_SHROUD, privateArea = CONTENT })
                runWaiter(quest, rec, pl)
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignal:' .. WIN_SIGNAL,
                    }, 'the duty notice')
                assert(#rec.parks == 1 and rec.parks[1].prog == 10, 'the duty notice parks once at Prog 10')
                assert(WIN_SIGNAL == 'man402ScoutRescued', 'the win signal is man402ScoutRescued')

                for _, case in ipairs(
                    {
                        { prog = 10, opts = { zoneId = EAST_SHROUD },                        label = 'a Prog 10 notice outside the duty' },
                        { prog = 15, opts = { zoneId = EAST_SHROUD, privateArea = CONTENT }, label = 'a Prog 15 notice in the duty' },
                    }) do
                    local outside, outsidePlayer = makeDutyFixture(case.prog, case.opts)
                    runWaiter(quest, outside, outsidePlayer)
                    assertCalls(outside, { 'delegateEvent:questBaseRewardSeting', 'endEvent', 'updateENpcs' }, case.label)
                    assert(#outside.parks == 0 and outside.transition == nil, case.label .. ' moves and parks nothing')
                end

                local stranger, strangerPlayer = makeDutyFixture(10, { holds = false, privateArea = CONTENT })
                runWaiter(quest, stranger, strangerPlayer)
                assertCalls(stranger, {}, 'a notice without the quest')
            end)

            -- Guards the exit (CzOZbg9oq38 03:15-03:25): man40220 inside the duty,
            -- the journal line before the unbind, then the public warp onto the
            -- scene's mark. A rejected record unbinds no one.
            it('completes the duty with the unbind line after the record and warps to the man40220 mark', function()
                local quest = loadDispatchQuest(row)
                local unbound = bahamut.gameMessage.UNBOUND_FROM_DUTY
                local live, livePlayer = makeDutyFixture(10,
                    { zoneId = EAST_SHROUD, privateArea = CONTENT, signals = { WIN_SIGNAL } })
                runWaiter(quest, live, livePlayer)
                assertCallOrder(live,
                    {
                        'waitForSignal:' .. WIN_SIGNAL,
                        'kickEventContinue:noticeEvent',
                        'delegateEvent:pE20',
                        'transition:scout:rescued',
                        'updateENpcs',
                        'gameMessage:' .. unbound,
                        'endEvent',
                        'contentFinished',
                        'changeZone',
                    }, 'the completion')
                assert(callIndex(live, 'transition:scout:rescued') > callIndex(live, 'delegateEvent:pE20'),
                    'the record follows the scene')
                assertTuple(live.delegateArgs['pE20'], nil, 'pE20')
                assert(live.transition.prog.from == 10 and live.transition.prog.to == 15
                    and live.transition.journal.phase == 15 and live.transition.cause == 'coroutineComplete',
                    'the win records scout:rescued as Prog 10 -> 15 at journal 15')
                local lines = messagesWithId(live, unbound)
                assert(#lines == 1 and #live.messages == 1 and not lines[1].withActor
                    and lines[1].owner == live.worldMaster and lines[1].channel == bahamut.messageType.SYSTEM
                    and lines[1].params.n == 0,
                    'the win sends the unbind line once, a plain world-master system line')
                assert(live.zoneChange.zoneId == EAST_SHROUD and live.zoneChange.area == nil
                    and live.zoneChange.level == 0 and live.zoneChange.spawnType == 15,
                    'the exit warps to public zone 151')
                assertLanding(live.zoneChange, EXIT, 'the exit')
                assert(live.noticeDirector == nil and #live.kicks == 0, 'the exit rides no after-warp director')

                local stale, stalePlayer = makeDutyFixture(10,
                    { zoneId = EAST_SHROUD, privateArea = CONTENT, signals = { WIN_SIGNAL }, applied = { ['scout:rescued'] = true } })
                runWaiter(quest, stale, stalePlayer)
                assert(#messagesWithId(stale, unbound) == 0 and stale.zoneChange == nil
                    and not callsContain(stale, 'contentFinished'),
                    'a rejected record neither unbinds nor releases the duty')
            end)

            -- Guards the fallback trigger (the Together We Stand round 3 shape): the
            -- scout's talk raises the win only after both kills.
            it('raises the win from the scout only after both kills', function()
                local quest = loadDispatchQuest(row)
                local route, _npcs, section = bahamut.test.dispatch.npcRoute(quest, EAST_SHROUD, 'Man402_Wounded_Rebel_Warrior')
                assert(route ~= nil and section.check(nil, 10) and not section.check(nil, 5) and not section.check(nil, 15),
                    'the scout route belongs to the Prog 10 section alone')
                local scout = 1001239

                local early, earlyPlayer, earlyOwned = makeDutyFixture(10, { zoneId = EAST_SHROUD, privateArea = CONTENT })
                driveSectionOn(early, earlyPlayer, earlyOwned, quest, EAST_SHROUD, 'Man402_Wounded_Rebel_Warrior', scout)
                assertCalls(early, { 'endEvent' }, 'the scout before the kills')
                assert(#early.sent == 0, 'the scout raises nothing before the kills')

                local won, wonPlayer, wonOwned = makeDutyFixture(10,
                    { zoneId = EAST_SHROUD, privateArea = CONTENT, flagNames = { 'HoundsDefeated' } })
                driveSectionOn(won, wonPlayer, wonOwned, quest, EAST_SHROUD, 'Man402_Wounded_Rebel_Warrior', scout)
                assertCalls(won, { 'sendSignal:' .. WIN_SIGNAL, 'endEvent' }, 'the scout after the kills')

                local companion, companionPlayer, companionOwned = makeDutyFixture(10,
                    { zoneId = EAST_SHROUD, privateArea = CONTENT, flagNames = { 'HoundsDefeated' } })
                driveSectionOn(companion, companionPlayer, companionOwned, quest, EAST_SHROUD, 'Path_Companion',
                    COMPANION_CLASS_ID)
                assertCalls(companion, { 'endEvent' }, 'the companion in the duty')
            end)

            -- Guards the report (CzOZbg9oq38 05:29-05:48): man40230 rides the
            -- after-warp director out to the Ul'dah street and pays nothing yet.
            it('rides the report scene out to the Ul\'dah street, owing the reward', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(15, { zoneId = MERCHANTS_WARD })
                local paid = withRecorders(rec, function()
                    quest.onTalk(player, owned, newNpc(bahamut.enpcClass.TATARU))
                end)
                assertDelegated(rec, { 'pE30' }, 'the report')
                assertTuple(rec.delegateArgs['pE30'], nil, 'pE30')
                assert(isFlagSet(rec, 'RewardSceneSeen'), 'the scene records itself')
                assertCalls(rec,
                    {
                        'delegateEvent:pE30',
                        'endEvent',
                        'setFlag:RewardSceneSeen=true',
                        'setCharVar:' .. bahamut.quest.noticeKickerVar .. '=' .. quest.questId,
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                    }, 'the report')
                assert(rec.noticeDirector.classPath == 'AfterQuestWarpDirector' and rec.noticeDirectorZoneId == ULDAH,
                    'the notice director is minted in zone 175, where the warp lands')
                assert(rec.zoneChange.zoneId == ULDAH and rec.zoneChange.area == nil and rec.zoneChange.level == 0
                    and rec.zoneChange.spawnType == 15,
                    'the report warps to public Ul\'dah')
                assertLanding(rec.zoneChange, ULDAH_STREET, 'the report warp')
                assert(rec.transition == nil and #paid == 0 and rec.completed == nil
                    and not callsContain(rec, 'delegateEvent:sqrwa'),
                    'the scene neither pays nor completes')
            end)

            -- Guards the payout: the veil, the linkshell end, the panel and the
            -- completion at journal 15, once, with no pearl and no item, then grants the sequel.
            it('pays the reward and completes the quest on the after-warp notice', function()
                local quest = loadDispatchQuest(row)
                assert(quest.afterWarpDirector == 'AfterQuestWarpDirector', 'the reward rides the shared notice director')
                local rec, player, owned = makeDutyFixture(15, { zoneId = ULDAH, flagNames = { 'RewardSceneSeen' } })
                local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endOfNpcLsMsgs',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'grant',
                        'completeQuest:' .. OF_MEN_THEY_SING,
                        'addQuest:' .. FUTURES_PERFECT,
                        'sequelStart',
                        'endEvent',
                    },
                    'the after-warp notice')
                local panel = rec.delegateArgs['sqrwa']
                assert(panel.n == 4 and panel[1] == 39000 and panel[2] == 1 and panel[3] == 1 and panel[4] == 2,
                    'the reward panel carries the declared exp and (1, 1, 2)')
                assert(rec.transition.prog.from == 15 and rec.transition.prog.to == 16
                    and rec.transition.journal.phase == 15 and rec.transition.cause == 'coroutineComplete',
                    'the completion records Prog 15 -> 16 at journal 15')
                assert(#paid == 1 and paid[1].exp == 39000 and paid[1].gil == 126000
                    and paid[1].npcLinkshells == nil and paid[1].items == nil,
                    'the notice pays 39000 exp and 126000 gil once, with no pearl and no item')
                assert(rec.completed == OF_MEN_THEY_SING and rec.addedQuest == FUTURES_PERFECT
                    and rec.addedQuestSilent == true,
                    'the notice completes the quest and grants Futures Perfect silently')

                local repeated = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assert(#repeated == 0, 'a repeated notice pays nothing')

                for _, case in ipairs(
                    {
                        { prog = 15, flagNames = {},                    label = 'a notice before the report scene' },
                        { prog = 10, flagNames = { 'RewardSceneSeen' }, label = 'a Prog 10 notice' },
                    }) do
                    local early, earlyPlayer, earlyOwned = makeDutyFixture(case.prog, { zoneId = ULDAH, flagNames = case.flagNames })
                    local earlyPaid = withRecorders(early, function()
                        quest.onNotice(earlyPlayer, earlyOwned, nil)
                    end)
                    assertCalls(early, { 'endEvent' }, case.label)
                    assert(#earlyPaid == 0, case.label .. ' pays nothing')
                end
            end)

            -- Guards the lost-notice fallback: Tataru pays in the public ward and in
            -- both past copies of the Sands, through the alias group.
            it('pays from the fallback Tataru talk when the notice is lost', function()
                local quest = loadDispatchQuest(row)
                local route, _, section = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Tataru')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes the Tataru alias group')
                assert(section.priority == bahamut.questPriority.ACTIVE, 'the fallback answers at ACTIVE priority')
                for _, uniqueId in ipairs({ 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' }) do
                    local rec, player, owned = makeDutyFixture(15,
                        { zoneId = MERCHANTS_WARD, flagNames = { 'RewardSceneSeen' } })
                    assert(section.check(player, 15, owned) == true, 'the fallback answers Prog 15 once the scene is seen')
                    local active = bahamut.questDispatch.findActiveRoute(player, uniqueId)
                    assert(active ~= nil and active.entry.npc.onTrigger == route.onTrigger
                        and active.entry.priority == bahamut.questPriority.ACTIVE,
                        uniqueId .. ' routes to the fallback through the alias group')
                    local paid = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(bahamut.enpcClass.TATARU), owned)
                    end)
                    assertCalls(rec,
                        {
                            'endOfNpcLsMsgs',
                            'delegateEvent:sqrwa',
                            'transition:completion:event',
                            'grant',
                            'completeQuest:' .. OF_MEN_THEY_SING,
                            'addQuest:' .. FUTURES_PERFECT,
                            'sequelStart',
                            'endEvent',
                        }, 'the fallback at ' .. uniqueId)
                    assert(#paid == 1 and paid[1].exp == 39000 and paid[1].gil == 126000,
                        'the fallback pays the declared reward once')
                    assert(rec.zoneChange == nil and #rec.kicks == 0 and rec.addedQuest == FUTURES_PERFECT
                        and rec.addedQuestSilent == true,
                        'the fallback neither warps nor kicks another notice, and grants Futures Perfect silently')
                    local repeated = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(bahamut.enpcClass.TATARU), owned)
                    end)
                    assert(#repeated == 0, 'a repeated fallback talk pays nothing')
                end

                local _, unseenPlayer, unseenOwned = makeDutyFixture(15, { zoneId = MERCHANTS_WARD })
                assert(section.check(unseenPlayer, 15, unseenOwned) == false
                    and bahamut.questDispatch.findActiveRoute(unseenPlayer, 'Merchward_Tataru') == nil,
                    'before the report scene the engine-hook route owns Tataru')
            end)

            -- Guards the journal parameters: only row 224 reads one, the nickname at 6.
            it('reports the nickname as journal parameter 6', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 0, 5, 10, 15, 16 }) do
                    local _, player, owned = makeFixture(prog)
                    local a, b, c, d, e, f = quest.getJournalInformation(player, owned)
                    assert(a == 0 and b == 0 and c == 0 and d == 0 and e == 0 and f == COMPANION_NICKNAME,
                        'Prog ' .. prog .. ' reports (0, 0, 0, 0, 0, nickname), got (' .. tostring(a) .. ', '
                        .. tostring(b) .. ', ' .. tostring(c) .. ', ' .. tostring(d) .. ', ' .. tostring(e) .. ', '
                        .. tostring(f) .. ')')
                end
            end)
        end,
    },
    {
        name = 'Futures Perfect',
        questPath = 'scripts/quests/main_scenario/11_Futures_Perfect.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: Futures Perfect
            -----------------------------------

            dofile('scripts/utils/utils.lua')
            dofile('scripts/enum/zone.lua')
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/quest_graphic.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
            dofile('scripts/enum/npc_linkshell.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/display_name.lua')
            dofile('scripts/enum/quest_text.lua')
            dofile('scripts/enum/initial_town.lua')
            dofile('scripts/enum/game_message.lua')
            dofile('scripts/data/instance_routes.lua')

            local FUTURES_PERFECT = bahamut.quest.mainScenario.FUTURES_PERFECT
            local OF_MEN_THEY_SING = bahamut.quest.mainScenario.OF_MEN_THEY_SING
            local ULDAH = bahamut.zone.ULDAH
            local MERCHANTS_WARD = bahamut.zone.MERCHANTS_WARD
            local PEASANTS_WARD = bahamut.zone.PEASANTS_WARD
            local MOR_DHONA = bahamut.zone.MOR_DHONA
            local PATH_OF_THE_TWELVE = bahamut.npcLinkshell.PATH_OF_THE_TWELVE
            local ASHCROWN_CONSORTIUM = bahamut.npcLinkshell.ASHCROWN_CONSORTIUM
            local enpc = bahamut.enpcClass

            -- data/quests.yaml row 110019: the quest gates on class level 46.
            local QUEST_LEVEL = 46

            local COMPANION_CLASS_ID = 1070005
            local COMPANION_PERSONALITY = 4
            local COMPANION_NICKNAME = 'Corwin'
            local INITIAL_TOWN = 3
            local CONJURER_CLASS_ID = 23

            local HALL_CONTENT = 'SimpleContentMan40601'
            local FIELD_CONTENT = 'SimpleContentMan40602'
            local CAVE_CONTENT = 'SimpleContentMan40603'
            local AFTERMATH_CONTENT = 'SimpleContentMan40604'
            local AMBUSH_SIGNAL = 'man406ImperialsCornered'
            local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan40602.winSignal
            -- xtx/npcLsBfrxtx row 38 through the worldMaster 51035 macro.
            local TATARU_PEARL_ROW = 38

            local HALL_LANDING = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
            local OFFICE_HALL = { x = -142.750, y = 1.000, z = -160.000, rot = -1.600 }
            local SOLAR = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 }
            local PEASANTS_WARD_SOLAR = { x = -126.200, y = 1.500, z = -160.000, rot = 1.600 }
            local FIELD_LANDING = { x = -218.470, y = 18.542, z = -666.627, rot = -2.817 }
            local CAVE_LANDING = { x = 265.470, y = 56.408, z = -799.867, rot = -1.654 }
            local AFTERMATH_LANDING = { x = -205.201, y = 18.645, z = -680.202, rot = 2.266 }
            local ULDAH_STREET = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

            -- Row 110019 renders its objective only at journals 0-25 in steps of 5, so the holder sits at 1.
            local journalByProg = { [0] = 1, [5] = 0, [10] = 5, [15] = 10, [20] = 15, [25] = 20, [30] = 25, [31] = 25 }

            local function journalFor(prog)
                return journalByProg[prog] or prog
            end

            local function flagBit(name)
                local definition = Quest.getByQuestId(FUTURES_PERFECT)
                assert(definition ~= nil and definition.flags[name] ~= nil,
                    'Futures Perfect declares flag ' .. tostring(name))
                return definition.flags[name]
            end

            local function flagName(bit)
                local definition = Quest.getByQuestId(FUTURES_PERFECT)
                for name, declared in pairs(definition and definition.flags or {}) do
                    if declared == bit then
                        return name
                    end
                end

                return tostring(bit)
            end

            local function isFlagSet(rec, name)
                return rec.flags[flagBit(name)] == true
            end

            local function copyOf(source)
                local copy = {}
                for key, value in pairs(source or {}) do
                    copy[key] = value
                end

                return copy
            end

            local function makeFixture(prog, opts)
                opts = opts or {}
                local rec =
                {
                    calls = {},
                    prog = prog,
                    phase = opts.phase or journalFor(prog),
                    icons = {},
                    talked = {},
                    emoted = {},
                    pushed = {},
                    flags = {},
                    delegated = {},
                    delegateArgs = {},
                    answers = opts.answers or {},
                    areas = {},
                    kicks = {},
                    warps = {},
                    contentWarps = {},
                    applied = copyOf(opts.applied),
                    messages = {},
                    npcLs = {},
                    parks = {},
                    signals = copyOf(opts.signals),
                    vars = copyOf(opts.vars),
                    level = opts.level or QUEST_LEVEL,
                    zoneId = opts.zoneId or MERCHANTS_WARD,
                    privateArea = opts.privateArea,
                    privateAreaType = opts.privateAreaType or 1,
                    holds = opts.holds ~= false,
                    completedQuests = opts.completedQuests or {},
                    worldMaster = { actorId = 0x5FF80001 },
                    companion = opts.companion or
                        {
                            actorClassId = COMPANION_CLASS_ID,
                            skin = 5,
                            personality = COMPANION_PERSONALITY,
                            coordinate = 1,
                            nickname = COMPANION_NICKNAME,
                        },
                }
                for _, name in ipairs(opts.flagNames or {}) do
                    rec.flags[flagBit(name)] = true
                end

                local owned
                owned =
                {
                    questId = FUTURES_PERFECT,
                    getPhase = function() return rec.phase end,
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
                    setQuestFlag = function(_self, bit, value)
                        rec.flags[bit] = value
                        rec.calls[#rec.calls + 1] = 'setFlag:' .. flagName(bit) .. '=' .. tostring(value)
                    end,
                    transition = function(_self, spec)
                        if rec.applied[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        rec.applied[spec.milestone] = true
                        rec.transition = spec
                        rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                        rec.prog = spec.prog.to
                        rec.phase = spec.journal and spec.journal.phase or spec.prog.to
                        return 'applied'
                    end,
                    nextPhase = function(_self, value)
                        rec.phase = value
                        rec.calls[#rec.calls + 1] = 'nextPhase:' .. tostring(value)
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
                        rec.emoted[classId] = emote
                        rec.pushed[classId] = push
                    end,
                }
                local player =
                {
                    getQuest = function(_self, id)
                        if rec.holds and id == FUTURES_PERFECT then
                            return owned
                        end

                        return nil
                    end,
                    hasQuest = function(_self, id) return rec.holds and id == FUTURES_PERFECT end,
                    hasCompletedQuest = function(_self, id) return rec.completedQuests[id] == true end,
                    getCharVar = function(_self, name)
                        if name:match('Prog$') then
                            return rec.prog
                        end

                        return rec.vars[name] or 0
                    end,
                    setCharVar = function(_self, name, value)
                        rec.vars[name] = value
                        rec.calls[#rec.calls + 1] = 'setCharVar:' .. tostring(name) .. '=' .. tostring(value)
                    end,
                    getClassLevel = function() return rec.level end,
                    getClass = function() return CONJURER_CLASS_ID end,
                    getZoneId = function() return rec.zoneId end,
                    -- The engine answers a { name, type } table or nil.
                    getPrivateArea = function()
                        if rec.privateArea == nil then
                            return nil
                        end

                        return { name = rec.privateArea, type = rec.privateAreaType }
                    end,
                    getInitialTown = function() return bahamut.initialTown.ULDAH end,
                    getSNpcActorClassId = function() return rec.companion.actorClassId end,
                    getSNpcSkin = function() return rec.companion.skin end,
                    getSNpcPersonality = function() return rec.companion.personality end,
                    getSNpcCoordinate = function() return rec.companion.coordinate end,
                    getSNpcNickname = function() return rec.companion.nickname end,
                    getActorInInstance = function() return nil end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id, silent)
                        rec.addedQuest = id
                        rec.addedQuestSilent = silent
                        rec.calls[#rec.calls + 1] = 'addQuest:' .. tostring(id)
                    end,
                    completeQuest = function(_self, id)
                        rec.completed = id
                        rec.calls[#rec.calls + 1] = 'completeQuest:' .. tostring(id)
                    end,
                    -- The trailing parameters are the macro's arguments, the string last.
                    sendGameMessageLocalizedDisplayName = function(_self, owner, textId, channel, displayId, ...)
                        rec.npcLs[#rec.npcLs + 1] =
                        {
                            kind = 'displayId',
                            owner = owner,
                            textId = textId,
                            channel = channel,
                            displayId = displayId,
                            params = { n = select('#', ...), ... },
                        }
                        rec.calls[#rec.calls + 1] = 'npcLs:' .. tostring(textId)
                    end,
                    -- The with-actor overload leads with two actor handles, the
                    -- plain one with the text owner.
                    sendGameMessage = function(_self, a, b, ...)
                        local entry
                        if type(a) == 'table' and type(b) == 'table' then
                            local id, channel = ...
                            entry =
                            {
                                withActor = true,
                                source = a,
                                owner = b,
                                id = id,
                                channel = channel,
                                params = { n = math.max(select('#', ...) - 2, 0), select(3, ...) },
                            }
                        else
                            entry =
                            {
                                withActor = false,
                                owner = a,
                                id = b,
                                channel = (...),
                                params = { n = math.max(select('#', ...) - 1, 0), select(2, ...) },
                            }
                        end

                        rec.messages[#rec.messages + 1] = entry
                        rec.calls[#rec.calls + 1] = 'gameMessage:' .. tostring(entry.id)
                    end,
                }
                return rec, player, owned
            end

            local function makeNoticeDirector(rec, classPath, immediate)
                rec.noticeDirector =
                {
                    classPath = classPath,
                    immediate = immediate,
                    startDirector = function()
                        rec.calls[#rec.calls + 1] = 'startNoticeDirector'
                    end,
                }
                rec.calls[#rec.calls + 1] = 'createNoticeDirector'
                return rec.noticeDirector
            end

            -- The duty surface: the Hall is built from the current area, the three Mor Dhona
            -- areas from the zone, and every area hands back the same director.
            local function installDutyMocks(rec, player)
                local director =
                {
                    startDirector = function(_self, flag)
                        rec.calls[#rec.calls + 1] = 'startDirector:' .. tostring(flag)
                    end,
                }
                rec.director = director
                local function factory(source)
                    return function(_self, _player, path, actor, content, directorPath, zoneId)
                        rec.areas[#rec.areas + 1] =
                        {
                            source = source,
                            path = path,
                            actor = actor,
                            content = content,
                            director = directorPath,
                            zoneId = zoneId,
                        }
                        rec.calls[#rec.calls + 1] = 'createContentArea'
                        return { getContentDirector = function() return director end }
                    end
                end
                player.currentArea = { createContentArea = factory('currentArea') }
                player.getZone = function()
                    return
                    {
                        createContentArea = factory('zone'),
                        contentFinished = function()
                            rec.calls[#rec.calls + 1] = 'contentFinished'
                        end,
                        createDirector = function(_self, classPath, immediate)
                            return makeNoticeDirector(rec, classPath, immediate)
                        end,
                    }
                end
                local function directorLabel(added, verb)
                    if added == director then
                        return verb
                    end

                    if rec.noticeDirector ~= nil and added == rec.noticeDirector then
                        return verb .. ':notice'
                    end

                    return verb .. ':other'
                end
                player.addDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'addDirector')
                end
                player.setLoginDirector = function(_self, added)
                    rec.calls[#rec.calls + 1] = directorLabel(added, 'setLoginDirector')
                end
                player.kickEvent = function(_self, target, trigger, flag)
                    rec.kicks[#rec.kicks + 1] = { target = target, trigger = trigger, flag = flag }
                    rec.calls[#rec.calls + 1] = 'kickEvent'
                end
            end

            local function makeDutyFixture(prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                installDutyMocks(rec, player)
                return rec, player, owned
            end

            -- A scripted answer of NO_ANSWER is the client returning nothing.
            local NO_ANSWER = {}

            local function installClientMocks(rec)
                local saved =
                {
                    callClientFunction = _G.callClientFunction,
                    getWorldManager = _G.getWorldManager,
                    getWorldMaster = _G.getWorldMaster,
                }
                _G.callClientFunction = function(_player, verb, _target, _actor, eventName, ...)
                    if verb ~= 'delegateEvent' then
                        rec.calls[#rec.calls + 1] = tostring(verb)
                        local answer = rec.answers[verb]
                        if type(answer) == 'table' then
                            return unpack(answer)
                        end

                        return answer
                    end

                    rec.delegated[#rec.delegated + 1] = eventName
                    rec.delegateArgs[eventName] = { n = select('#', ...), ... }
                    rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    local answer = rec.answers[eventName]
                    if answer == NO_ANSWER then
                        return nil
                    end

                    if type(answer) == 'table' then
                        return unpack(answer)
                    end

                    if answer == nil then
                        return true
                    end

                    return answer
                end
                _G.getWorldMaster = function() return rec.worldMaster end
                _G.getWorldManager = function()
                    return
                    {
                        changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                            rec.zoneChange =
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
                            rec.calls[#rec.calls + 1] = 'changeZone'
                        end,
                        changeZoneContent = function(_self, _pl, area, x, y, z, rot, spawnType)
                            rec.contentWarps[#rec.contentWarps + 1] =
                            { area = area, x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                            rec.calls[#rec.calls + 1] = 'changeZoneContent'
                        end,
                        warpToPosition = function(_self, _pl, x, y, z, rot)
                            rec.warps[#rec.warps + 1] = { x = x, y = y, z = z, rot = rot }
                            rec.calls[#rec.calls + 1] = 'warpToPosition'
                        end,
                        warpToPrivateArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPrivateArea'
                        end,
                        warpToPublicArea = function()
                            rec.calls[#rec.calls + 1] = 'warpToPublicArea'
                        end,
                        getArea = function(_self, zoneId)
                            rec.noticeDirectorZoneId = zoneId
                            return
                            {
                                createDirector = function(_area, classPath, immediate)
                                    return makeNoticeDirector(rec, classPath, immediate)
                                end,
                            }
                        end,
                    }
                end
                return saved
            end

            local function restoreClientMocks(saved)
                _G.callClientFunction = saved.callClientFunction
                _G.getWorldManager = saved.getWorldManager
                _G.getWorldMaster = saved.getWorldMaster
            end

            -- The field waiter parks on the ambush and win pair. The queue answers each
            -- park in order. An exhausted queue or a name the park does not hold moves
            -- the Prog off the duty, which ends the loop the way a fail does.
            local function installSignalMocks(rec)
                local saved =
                {
                    waitForSignal = _G.waitForSignal,
                    waitForSignalOr = _G.waitForSignalOr,
                    kickEventContinue = _G.kickEventContinue,
                }
                rec.stashed = {}
                local function answer(first, second)
                    local fired = table.remove(rec.signals, 1)
                    if fired ~= first and fired ~= second then
                        if fired ~= nil then
                            rec.stashed[#rec.stashed + 1] = fired
                        end

                        rec.prog = 0
                        return first
                    end

                    return fired
                end
                _G.waitForSignal = function(name)
                    rec.parks[#rec.parks + 1] = { name, kind = 'single', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignal:' .. tostring(name)
                    return answer(name)
                end
                _G.waitForSignalOr = function(first, second)
                    rec.parks[#rec.parks + 1] = { first, second, kind = 'pair', prog = rec.prog }
                    rec.calls[#rec.calls + 1] = 'waitForSignalOr:' .. tostring(first) .. '|' .. tostring(second)
                    return answer(first, second)
                end
                _G.kickEventContinue = function(_player, _actor, trigger)
                    rec.calls[#rec.calls + 1] = 'kickEventContinue:' .. tostring(trigger)
                end
                return saved
            end

            local function restoreSignalMocks(saved)
                _G.waitForSignal = saved.waitForSignal
                _G.waitForSignalOr = saved.waitForSignalOr
                _G.kickEventContinue = saved.kickEventContinue
            end

            -- The pcall keeps a failure inside a hook from leaking the swapped
            -- globals into the specs that run after this one.
            local function withClient(rec, body)
                local saved = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(saved)
                assert(ok, err)
            end

            -- The declared reward is paid by the transition, so it is recorded
            -- beside the client calls.
            local function withRecorders(rec, body)
                local paid = {}
                local savedReward = bahamut.questReward
                bahamut.questReward =
                {
                    grant = function(_player, reward)
                        paid[#paid + 1] = reward
                        rec.calls[#rec.calls + 1] = 'grant'
                    end,
                }
                local savedClient = installClientMocks(rec)
                local ok, err = pcall(body)
                restoreClientMocks(savedClient)
                bahamut.questReward = savedReward
                assert(ok, err)
                return paid
            end

            local function newNpc(classId)
                return { getActorClassId = function() return classId end }
            end

            local function driveHookOn(rec, player, owned, quest, hook, classId)
                withClient(rec, function()
                    quest[hook](player, owned, newNpc(classId))
                end)
                return rec
            end

            local function driveHook(quest, hook, prog, classId, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                return driveHookOn(rec, player, owned, quest, hook, classId)
            end

            local function driveSectionOn(rec, player, owned, quest, zoneId, uniqueId, classId)
                local route = bahamut.test.dispatch.npcRoute(quest, zoneId, uniqueId)
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes ' .. uniqueId)
                local npc = newNpc(classId)
                withClient(rec, function() route.onTrigger(player, npc, owned) end)
                return npc
            end

            local function driveSection(quest, zoneId, uniqueId, classId, prog, opts)
                local rec, player, owned = makeDutyFixture(prog, opts)
                driveSectionOn(rec, player, owned, quest, zoneId, uniqueId, classId)
                return rec
            end

            -- The director waiter is a coroutine in production; the park mocks
            -- answer it straight through.
            local function runWaiter(quest, rec, player)
                local savedClient = installClientMocks(rec)
                local savedSignals = installSignalMocks(rec)
                local ok, err = pcall(function()
                    quest.onEventStarted(player, { actorId = 1 }, 'noticeEvent')
                end)
                restoreSignalMocks(savedSignals)
                restoreClientMocks(savedClient)
                assert(ok, err)
                return rec
            end

            local function driveFieldWaiter(quest, opts)
                opts = opts or {}
                opts.zoneId = MOR_DHONA
                opts.privateArea = FIELD_CONTENT
                local rec, player = makeDutyFixture(20, opts)
                return runWaiter(quest, rec, player)
            end

            local function derive(quest, prog, opts)
                local rec, player, owned = makeFixture(prog, opts)
                quest.onStateChange(player, owned)
                return rec
            end

            local function markersAt(quest, prog, opts)
                local _, player, owned = makeFixture(prog, opts)
                return { quest.getJournalMarkers(player, owned) }
            end

            local function assertCalls(rec, expected, label)
                assert(#rec.calls == #expected and table.concat(rec.calls, ',') == table.concat(expected, ','),
                    label .. ' must record exactly {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.calls, ',') .. '}')
            end

            local function assertLanding(got, expected, label)
                assert(got ~= nil, label .. ' must record a landing')
                assert(got.x == expected.x and got.y == expected.y
                    and got.z == expected.z and got.rot == expected.rot,
                    label .. ' must land at ' .. expected.x .. ',' .. expected.y
                    .. ',' .. expected.z .. ',' .. expected.rot .. ', got '
                    .. tostring(got.x) .. ',' .. tostring(got.y) .. ','
                    .. tostring(got.z) .. ',' .. tostring(got.rot))
            end

            local function assertDelegated(rec, expected, label)
                assert(#rec.delegated == #expected,
                    label .. ' must delegate {' .. table.concat(expected, ',') .. '}, got {'
                    .. table.concat(rec.delegated, ',') .. '}')
                for index, eventName in ipairs(expected) do
                    assert(rec.delegated[index] == eventName,
                        label .. ' must delegate ' .. eventName .. ' at ' .. index .. ', got '
                        .. tostring(rec.delegated[index]))
                end
            end

            local function assertPlainLines(rec, ids, label)
                assert(#rec.messages == #ids, label .. ' sends ' .. #ids .. ' lines, got ' .. #rec.messages)
                for index, id in ipairs(ids) do
                    local line = rec.messages[index]
                    assert(line.id == id and not line.withActor and line.owner == rec.worldMaster
                        and line.channel == bahamut.messageType.SYSTEM and line.params.n == 0,
                        label .. ' line ' .. index .. ' is the plain world-master system line ' .. id)
                end
            end

            local function assertMarkers(got, expected, label)
                table.sort(got)
                table.sort(expected)
                assert(#got == #expected and table.concat(got, ',') == table.concat(expected, ','),
                    label .. ' marks {' .. table.concat(expected, ',') .. '}, got {' .. table.concat(got, ',') .. '}')
            end

            -- The companion tuple rides every man406 scene with eight arguments as A3..A7.
            local function assertTuple(args, label)
                local tuple = { COMPANION_NICKNAME, 5, COMPANION_PERSONALITY, 1, INITIAL_TOWN }
                assert(args ~= nil, label .. ' must be delegated')
                for index, value in ipairs(tuple) do
                    assert(args[index] == value, label .. ' slot ' .. index .. ' should be '
                        .. tostring(value) .. ', got ' .. tostring(args[index]))
                end

                assert(args.n == #tuple, label .. ' carries ' .. #tuple .. ' values, got ' .. tostring(args.n))
            end

            local function assertNoArgs(args, label)
                assert(args ~= nil and args.n == 0, label .. ' passes nothing, got ' .. tostring(args and args.n))
            end

            local function assertRow(rec, classId, icon, talk, push, label)
                assert(rec.icons[classId] == icon and rec.talked[classId] == talk and rec.pushed[classId] == push,
                    label .. ' declares ENpc ' .. tostring(classId) .. ' as icon ' .. tostring(icon) .. ', talk '
                    .. tostring(talk) .. ', push ' .. tostring(push) .. ', got icon ' .. tostring(rec.icons[classId])
                    .. ', talk ' .. tostring(rec.talked[classId]) .. ', push ' .. tostring(rec.pushed[classId]))
            end

            local LAUNCH =
            {
                'createContentArea',
                'addDirector',
                'startDirector:false',
                'setLoginDirector',
                'kickEvent',
                'changeZoneContent',
            }

            local function withLaunch(prefix)
                local order = copyOf(prefix)
                for _, call in ipairs(LAUNCH) do
                    order[#order + 1] = call
                end

                return order
            end

            local AREAS =
            {
                hall =
                {
                    actor = 'Man40601',
                    content = HALL_CONTENT,
                    director = 'Quest/QuestDirectorEventMan40601',
                    zoneId = MERCHANTS_WARD,
                    source = 'currentArea',
                    landing = HALL_LANDING,
                },
                field =
                {
                    actor = 'Man40602',
                    content = FIELD_CONTENT,
                    director = 'Quest/QuestDirectorMan40601',
                    zoneId = MOR_DHONA,
                    source = 'zone',
                    landing = FIELD_LANDING,
                },
                cave =
                {
                    actor = 'Man40603',
                    content = CAVE_CONTENT,
                    director = 'Quest/QuestDirectorMan40601',
                    zoneId = MOR_DHONA,
                    source = 'zone',
                    landing = CAVE_LANDING,
                },
                aftermath =
                {
                    actor = 'Man40604',
                    content = AFTERMATH_CONTENT,
                    director = 'Quest/QuestDirectorEventMan40602',
                    zoneId = MOR_DHONA,
                    source = 'zone',
                    landing = AFTERMATH_LANDING,
                },
            }

            local function assertLaunch(rec, name, label)
                local spec = AREAS[name]
                assert(#rec.areas == 1, label .. ' builds one content area, got ' .. #rec.areas)
                local area = rec.areas[1]
                assert(area.path == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                    and area.actor == spec.actor and area.content == spec.content and area.director == spec.director
                    and area.zoneId == spec.zoneId and area.source == spec.source,
                    label .. ' builds ' .. spec.content .. ' in zone ' .. spec.zoneId .. ' under ' .. spec.director
                    .. ' from the ' .. spec.source .. ', got ' .. tostring(area.content) .. ' in zone '
                    .. tostring(area.zoneId) .. ' under ' .. tostring(area.director))
                assert(#rec.kicks == 1 and rec.kicks[1].trigger == 'noticeEvent' and rec.kicks[1].flag == true,
                    label .. ' arms the loading veil with the notice kick')
                assert(#rec.contentWarps == 1 and rec.contentWarps[1].spawnType == 16,
                    label .. ' makes one content warp with spawn type 16')
                assertLanding(rec.contentWarps[1], spec.landing, label)
            end

            local SANDS_CROWD =
            {
                enpc.SERANELIEN,
                enpc.SAHJA_ZHWAN,
                enpc.NENEKANI,
                enpc.GODFREY,
                enpc.FENANA,
                enpc.NONORU,
            }

            -- The Hall talkers by roster unique id, with the line each speaker says.
            local BRIEFERS =
            {
                { uniqueId = 'Man406_Resistance_Leader', classId = enpc.ALA_MHIGAN_RESISTANCE_CAPTAIN,   flag = 'CaptainBriefed',       line = 'processEvent010_1' },
                { uniqueId = 'Man406_Resistance_Hf',     classId = enpc.BRUTISH_RESISTANCE_MEMBER,       flag = 'BrutishBriefed',       line = 'processEvent010_2' },
                { uniqueId = 'Man406_Resistance_Rd',     classId = enpc.STRAPPING_RESISTANCE_MEMBER,     flag = 'StrappingBriefed',     line = 'processEvent010_3' },
                { uniqueId = 'Man406_Resistance_Hf2',    classId = enpc.CAREWORN_REBEL_WARRIOR,          flag = 'CarewornBriefed',      line = 'processEvent010_4' },
                { uniqueId = 'Man406_Resistance_Rrm',    classId = enpc.DISPASSIONATE_RESISTANCE_MEMBER, flag = 'DispassionateBriefed', line = 'processEvent010_5' },
                { uniqueId = 'Man406_Resistance_Bb',     classId = enpc.HARDENED_REBEL_WARRIOR,          flag = 'HardenedBriefed',      line = 'processEvent010_6' },
            }

            local function otherFlags(skipped)
                local names = {}
                for _, briefer in ipairs(BRIEFERS) do
                    if skipped[briefer.flag] == nil then
                        names[#names + 1] = briefer.flag
                    end
                end

                return names
            end

            -- Guards the holder grant: Of Men They Sing's payout runs this on the
            -- resumed notice, and the journal 1 write prints the one grant-time line.
            it('seeds the holder at Prog 0, journal 1, and arms the Path pearl', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                withClient(rec, function() quest.onStart(player, owned) end)
                assert(rec.transition and rec.transition.milestone == 'quest:start'
                    and rec.transition.prog.to == 0 and rec.transition.journal.phase == 1
                    and rec.transition.cause == 'coroutineComplete',
                    'onStart records quest:start at Prog 0 with journal 1')
                assertCalls(rec,
                    { 'endEvent', 'transition:quest:start', 'updateENpcs', 'newNpcLsMsg:' .. PATH_OF_THE_TWELVE },
                    'onStart')
                assert(PATH_OF_THE_TWELVE == 6, 'the pearl rides the Path of the Twelve linkshell 6')
            end)

            it('only ends the event when the grant found no scenario slot', function()
                local quest = loadDispatchQuest(row)
                local rec, player = makeFixture(0)
                withClient(rec, function() quest.onStart(player, nil) end)
                assertCalls(rec, { 'endEvent' }, 'a slotless onStart')
                assert(rec.transition == nil, 'a slotless onStart records nothing')
            end)

            -- Guards the pearl: every Prog 0 read sends the 51035 macro on row 38 from Tataru,
            -- the first read alone steps the linkshell, and a name 0x0165 cannot carry sends nothing.
            it('sends Tataru\'s pearl on every Prog 0 read and reads it once', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeFixture(0)
                assert(bahamut.gameMessage.NPC_LINKSHELL_BEFORE_QUEST == 51035, 'the pearl is worldMaster row 51035')
                assert(bahamut.messageType.NPC_LINKSHELL == 39 and bahamut.displayName.TATARU == 1500054,
                    'the pearl rides channel 39 from display 1500054')
                local expectedParams = { TATARU_PEARL_ROW, 1, 2, 3, 4, 5, COMPANION_NICKNAME }
                for step = 1, 2 do
                    local mark = #rec.calls
                    withClient(rec, function() quest.onNpcLS(player, owned, PATH_OF_THE_TWELVE, step) end)
                    assert(#rec.npcLs == step, 'read ' .. step .. ' sends exactly one pearl line')
                    local line = rec.npcLs[step]
                    assert(line.kind == 'displayId' and line.owner == rec.worldMaster and line.textId == 51035
                        and line.channel == 39 and line.displayId == 1500054,
                        'read ' .. step .. ' sends 51035 on the pearl channel from Tataru\'s display')
                    assert(line.params.n == #expectedParams,
                        'read ' .. step .. ' carries seven macro parameters, got ' .. tostring(line.params.n))
                    for index, value in ipairs(expectedParams) do
                        assert(line.params[index] == value, 'read ' .. step .. ' parameter ' .. index .. ' is '
                            .. tostring(value) .. ', got ' .. tostring(line.params[index]))
                    end

                    local expected = step == 1 and { 'npcLs:51035', 'readNpcLsMsg', 'endEvent', 'updateENpcs' }
                        or { 'npcLs:51035', 'endEvent', 'updateENpcs' }
                    local calls = callsSince(rec, mark)
                    assert(table.concat(calls, ',') == table.concat(expected, ','),
                        'read ' .. step .. ' records {' .. table.concat(expected, ',') .. '}, got {'
                        .. table.concat(calls, ',') .. '}')
                end

                assert(not callsContain(rec, 'endOfNpcLsMsgs'), 'no read ends the linkshell')
                assert(rec.transition == nil, 'the pearl never advances the quest')

                for _, case in ipairs(
                    {
                        { prog = 5, sheetRow = PATH_OF_THE_TWELVE,  label = 'the Path pearl at Prog 5' },
                        { prog = 0, sheetRow = ASHCROWN_CONSORTIUM, label = 'the Ashcrown pearl at Prog 0' },
                    }) do
                    local other, otherPlayer, otherOwned = makeFixture(case.prog)
                    withClient(other, function() quest.onNpcLS(otherPlayer, otherOwned, case.sheetRow, 1) end)
                    assert(#other.npcLs == 0, case.label .. ' sends nothing')
                    assertCalls(other, { 'endEvent', 'updateENpcs' }, case.label)
                end

                local function companionNamed(nickname)
                    return
                    {
                        actorClassId = COMPANION_CLASS_ID,
                        skin = 5,
                        personality = COMPANION_PERSONALITY,
                        coordinate = 1,
                        nickname = nickname,
                    }
                end

                local longest, longestPlayer, longestOwned = makeFixture(0, { companion = companionNamed(string.rep('a', 19)) })
                withClient(longest, function() quest.onNpcLS(longestPlayer, longestOwned, PATH_OF_THE_TWELVE, 1) end)
                assert(#longest.npcLs == 1, 'a 19-byte nickname still fits 0x0165')

                local long, longPlayer, longOwned = makeFixture(0, { companion = companionNamed(string.rep('a', 20)) })
                withClient(long, function() quest.onNpcLS(longPlayer, longOwned, PATH_OF_THE_TWELVE, 1) end)
                assert(#long.npcLs == 0, 'a 20-byte nickname sends no pearl line')
                assertCalls(long, { 'readNpcLsMsg', 'endEvent', 'updateENpcs' }, 'a 20-byte nickname')
            end)

            it('keeps canAcceptQuest truthful and canCompleteQuest false', function()
                local quest = loadDispatchQuest(row)
                local finished = { [OF_MEN_THEY_SING] = true }
                for _, case in ipairs(
                    {
                        { opts = { holds = false, completedQuests = finished },                          offered = true,  label = 'an Of Men They Sing finisher' },
                        { opts = { holds = false, completedQuests = finished, level = QUEST_LEVEL - 1 }, offered = false, label = 'a finisher below level 46' },
                        { opts = { holds = false },                                                      offered = false, label = 'a stranger' },
                        { opts = { completedQuests = finished },                                         offered = false, label = 'a holder' },
                        {
                            opts = { holds = false, completedQuests = { [OF_MEN_THEY_SING] = true, [FUTURES_PERFECT] = true } },
                            offered = false,
                            label = 'a Futures Perfect finisher',
                        },
                    }) do
                    local _, player = makeFixture(0, case.opts)
                    assert(quest.canAcceptQuest(player) == case.offered,
                        case.label .. ' is ' .. (case.offered and '' or 'not ') .. 'offered the quest')
                end

                for _, prog in ipairs({ 0, 5, 10, 15, 20, 25, 30, 31 }) do
                    local _, player = makeFixture(prog)
                    assert(quest.canCompleteQuest(player) == false, 'Prog ' .. prog .. ' answers false')
                end
            end)

            -- Guards the flag bits: the field tick and the Hall talks address these by name.
            it('declares the flags on their fixed bits', function()
                loadDispatchQuest(row)
                local definition = Quest.getByQuestId(FUTURES_PERFECT)
                local expected =
                {
                    CaptainBriefed = 0,
                    BrutishBriefed = 1,
                    StrappingBriefed = 2,
                    CarewornBriefed = 3,
                    DispassionateBriefed = 4,
                    HardenedBriefed = 5,
                    CampSceneSeen = 6,
                    AmbushSeen = 7,
                    RewardSceneSeen = 8,
                }
                local count = 0
                for name, bit in pairs(expected) do
                    count = count + 1
                    assert(definition.flags[name] == bit,
                        name .. ' is bit ' .. bit .. ', got ' .. tostring(definition.flags[name]))
                end

                local declaredCount = 0
                for _ in pairs(definition.flags) do
                    declaredCount = declaredCount + 1
                end

                assert(declaredCount == count, 'the quest declares ' .. count .. ' flags, got ' .. declaredCount)
            end)

            it('lists Tataru\'s topic except for an under-level holder', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 0,  level = QUEST_LEVEL - 1, classId = enpc.TATARU,     offered = false },
                        { prog = 0,  level = QUEST_LEVEL,     classId = enpc.TATARU,     offered = true },
                        { prog = 5,  level = QUEST_LEVEL - 1, classId = enpc.TATARU,     offered = true },
                        { prog = 30, level = QUEST_LEVEL - 1, classId = enpc.TATARU,     offered = true },
                        { prog = 30, level = QUEST_LEVEL,     classId = enpc.TATARU,     offered = true },
                        { prog = 0,  level = QUEST_LEVEL - 1, classId = enpc.SERANELIEN, offered = true },
                    }) do
                    local _, player, owned = makeFixture(case.prog, { level = case.level })
                    assert(quest.isTalkTopicOffered(player, owned, newNpc(case.classId)) == case.offered,
                        'ENpc ' .. case.classId .. ' at Prog ' .. case.prog .. ' level ' .. case.level .. ' is '
                        .. (case.offered and '' or 'not ') .. 'offered the topic')
                end
            end)

            -- Guards the speaker binding: the Sands answer by journal phase, and only the
            -- pE16, pE17, pE18 and pE61 lines read the companion tuple.
            it('answers the Sands talkers by journal phase', function()
                local quest = loadDispatchQuest(row)
                local holder =
                {
                    [enpc.TATARU] = 'processEvent000_1',
                    [enpc.SERANELIEN] = 'processEvent000_2',
                    [enpc.SAHJA_ZHWAN] = 'processEvent000_3',
                    [enpc.NENEKANI] = 'processEvent000_4',
                    [enpc.GODFREY] = 'processEvent000_5',
                    [enpc.FENANA] = 'processEvent000_6',
                    [enpc.NONORU] = 'processEvent000_7',
                }
                local briefing =
                {
                    [enpc.TATARU] = 'processEvent010_8',
                    [enpc.SERANELIEN] = 'processEvent000_2',
                    [enpc.SAHJA_ZHWAN] = 'processEvent000_3',
                    [enpc.NENEKANI] = 'processEvent000_4',
                    [enpc.GODFREY] = 'processEvent000_5',
                    [enpc.FENANA] = 'processEvent000_6',
                    [enpc.NONORU] = 'processEvent000_7',
                }
                local lobby =
                {
                    [enpc.TATARU] = 'pE17',
                    [enpc.SERANELIEN] = 'pE18',
                    [enpc.MINFILIA] = 'pE16',
                    [enpc.SAHJA_ZHWAN] = 'processEvent000_3',
                    [enpc.NENEKANI] = false,
                }
                local report =
                {
                    [enpc.SERANELIEN] = 'pE61',
                    [enpc.SAHJA_ZHWAN] = 'processEvent060_2',
                    [enpc.NENEKANI] = 'processEvent060_3',
                    [enpc.GODFREY] = 'processEvent060_4',
                    [enpc.FENANA] = 'processEvent060_5',
                    [enpc.NONORU] = 'processEvent060_6',
                    [enpc.TATARU] = false,
                }
                local tupled = { pE16 = true, pE17 = true, pE18 = true, pE61 = true }
                for _, case in ipairs(
                    {
                        { prog = 0,  lines = holder,   label = 'journal 1' },
                        { prog = 5,  lines = briefing, label = 'journal 0' },
                        { prog = 10, lines = briefing, label = 'journal 5' },
                        { prog = 15, lines = lobby,    label = 'journal 10' },
                        { prog = 20, lines = lobby,    label = 'journal 15' },
                        { prog = 25, lines = lobby,    label = 'journal 20' },
                        { prog = 30, lines = report,   label = 'journal 25', flagNames = { 'RewardSceneSeen' } },
                    }) do
                    for classId, line in pairs(case.lines) do
                        local label = 'ENpc ' .. classId .. ' at ' .. case.label
                        local rec = driveHook(quest, 'onTalk', case.prog, classId, { flagNames = case.flagNames })
                        if line then
                            assertDelegated(rec, { line }, label)
                            assertCalls(rec, { 'delegateEvent:' .. line, 'endEvent', 'updateENpcs' }, label)
                            if tupled[line] then
                                assertTuple(rec.delegateArgs[line], line)
                            else
                                assertNoArgs(rec.delegateArgs[line], label)
                            end
                        else
                            assertCalls(rec, { 'endEvent', 'updateENpcs' }, label)
                        end
                    end
                end
            end)

            -- Guards the doors: an explicit NONE icon and push true on every door row,
            -- so the level gate lives in onPush and the door never goes dead below level 46.
            it('arms the office doors with explicit icons and push true', function()
                local quest = loadDispatchQuest(row)
                local NONE = bahamut.questIcon.NONE
                assert(enpc.OFFICE_WEST_DOOR == 1090161 and enpc.OFFICE_EAST_DOOR == 1090162,
                    'the office doors are classes 1090161 and 1090162')
                for _, level in ipairs({ QUEST_LEVEL, QUEST_LEVEL - 1 }) do
                    local holder = derive(quest, 0, { level = level })
                    assertRow(holder, enpc.OFFICE_WEST_DOOR, NONE, false, true, 'journal 1 at level ' .. level)
                    assert(holder.icons[enpc.OFFICE_EAST_DOOR] == nil, 'journal 1 declares no east door row')
                end

                for _, prog in ipairs({ 5, 10 }) do
                    local label = 'journal ' .. journalFor(prog)
                    local rows = derive(quest, prog, { level = QUEST_LEVEL - 1 })
                    assertRow(rows, enpc.OFFICE_WEST_DOOR, NONE, false, true, label)
                    assertRow(rows, enpc.OFFICE_EAST_DOOR, NONE, false, true, label)
                end

                local lobby = derive(quest, 15)
                assert(lobby.icons[enpc.OFFICE_WEST_DOOR] == nil and lobby.icons[enpc.OFFICE_EAST_DOOR] == nil,
                    'journal 10 declares no door rows')
            end)

            it('walks an under-level holder and a declined ask like the door template', function()
                local quest = loadDispatchQuest(row)
                local low = driveHook(quest, 'onPush', 0, enpc.OFFICE_WEST_DOOR,
                    { level = QUEST_LEVEL - 1, answers = { eventDoorMoveAsk = 1 } })
                assertCalls(low, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'an under-level push')
                assertLanding(low.warps[1], SOLAR, 'an under-level push')
                assert(#low.delegated == 0 and low.transition == nil, 'an under-level push offers nothing')

                local declined = driveHook(quest, 'onPush', 0, enpc.OFFICE_WEST_DOOR,
                    { level = QUEST_LEVEL - 1, answers = { eventDoorMoveAsk = 2 } })
                assertCalls(declined, { 'eventDoorMoveAsk', 'endEvent' }, 'a declined door ask')
                assert(#declined.warps == 0, 'a declined door ask moves no one')

                local ward = driveHook(quest, 'onPush', 0, enpc.OFFICE_WEST_DOOR,
                    { level = QUEST_LEVEL - 1, zoneId = PEASANTS_WARD, answers = { eventDoorMoveAsk = 1 } })
                assertCalls(ward, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'the ward copy\'s push')
                assertLanding(ward.warps[1], PEASANTS_WARD_SOLAR, 'the ward copy\'s push')
            end)

            -- Guards the accept: the ask and pES park first, the transition follows
            -- the last park, the linkshell ends, then the Hall warp releases man40600.
            it('offers the quest at the west door and enters the Hall on 1 or true', function()
                local quest = loadDispatchQuest(row)
                for _, answer in ipairs({ 1, true }) do
                    local label = 'answer ' .. tostring(answer)
                    local rec = driveHook(quest, 'onPush', 0, enpc.OFFICE_WEST_DOOR,
                        { answers = { eventDoorMoveAsk = 1, pES = answer } })
                    assertCalls(rec,
                        withLaunch(
                            {
                                'eventDoorMoveAsk',
                                'delegateEvent:pES',
                                'endEvent',
                                'transition:hall:accept',
                                'updateENpcs',
                                'endOfNpcLsMsgs',
                            }), label)
                    assertTuple(rec.delegateArgs['pES'], 'pES on ' .. label)
                    assert(rec.transition.prog.from == 0 and rec.transition.prog.to == 5
                        and rec.transition.journal.phase == 0 and rec.transition.cause == 'coroutineComplete',
                        label .. ' records hall:accept as Prog 0 -> 5 at journal 0')
                    assertLaunch(rec, 'hall', label)
                end
            end)

            it('walks a declined offer into the solar with no Prog write', function()
                local quest = loadDispatchQuest(row)
                for _, answer in ipairs({ 2, NO_ANSWER }) do
                    local label = answer == NO_ANSWER and 'an empty answer' or 'answer ' .. tostring(answer)
                    local rec = driveHook(quest, 'onPush', 0, enpc.OFFICE_WEST_DOOR,
                        { answers = { eventDoorMoveAsk = 1, pES = answer } })
                    assertCalls(rec, { 'eventDoorMoveAsk', 'delegateEvent:pES', 'endEvent', 'warpToPosition' }, label)
                    assertLanding(rec.warps[1], SOLAR, label)
                    assert(rec.transition == nil and #rec.areas == 0, label .. ' records no transition and builds no area')
                end
            end)

            it('re-enters the Hall from the west door during the briefing', function()
                local quest = loadDispatchQuest(row)
                for _, prog in ipairs({ 5, 10 }) do
                    local label = 'a Prog ' .. prog .. ' re-entry'
                    local rec = driveHook(quest, 'onPush', prog, enpc.OFFICE_WEST_DOOR,
                        { flagNames = { 'CaptainBriefed', 'StrappingBriefed' }, answers = { eventDoorMoveAsk = 1 } })
                    assertCalls(rec, withLaunch({ 'eventDoorMoveAsk', 'endEvent' }), label)
                    assertLaunch(rec, 'hall', label)
                    assert(rec.transition == nil and rec.prog == prog, label .. ' writes no Prog')
                    assert(isFlagSet(rec, 'CaptainBriefed') and isFlagSet(rec, 'StrappingBriefed')
                        and not isFlagSet(rec, 'BrutishBriefed'),
                        label .. ' keeps the talk flags')
                end
            end)

            -- Guards the Hall exit (V06YaIOWyQw 03:27-03:32): the door leaves with the farewell's two lines.
            it('leaves the Hall by its own door with the farewell\'s two lines, and walks the public door', function()
                local quest = loadDispatchQuest(row)
                local inside = driveHook(quest, 'onPush', 5, enpc.OFFICE_EAST_DOOR,
                    { privateArea = HALL_CONTENT, answers = { eventDoorMoveAsk = 1 } })
                assertCalls(inside,
                    {
                        'eventDoorMoveAsk',
                        'endEvent',
                        'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        'gameMessage:' .. bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                        'contentFinished',
                        'changeZone',
                    }, 'the Hall door')
                assertPlainLines(inside, { bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                    'the Hall door')
                assert(inside.zoneChange.zoneId == MERCHANTS_WARD and inside.zoneChange.area == nil
                    and inside.zoneChange.level == 0 and inside.zoneChange.spawnType == 15,
                    'the Hall door warps to public zone 181')
                assertLanding(inside.zoneChange, OFFICE_HALL, 'the Hall door')
                assert(inside.transition == nil and #callsMatching(inside, '^nextPhase:') == 0,
                    'the Hall door writes no Prog or journal')

                local public = driveHook(quest, 'onPush', 5, enpc.OFFICE_EAST_DOOR, { answers = { eventDoorMoveAsk = 1 } })
                assertCalls(public, { 'eventDoorMoveAsk', 'endEvent', 'warpToPosition' }, 'the public east door')
                assertLanding(public.warps[1], OFFICE_HALL, 'the public east door')

                local declined = driveHook(quest, 'onPush', 5, enpc.OFFICE_EAST_DOOR,
                    { privateArea = HALL_CONTENT, answers = { eventDoorMoveAsk = 2 } })
                assertCalls(declined, { 'eventDoorMoveAsk', 'endEvent' }, 'a declined Hall door')
            end)

            it('hands every other push back', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs(
                    {
                        { prog = 15, classId = enpc.REVENANTS_TOLL_TRIGGER, privateArea = FIELD_CONTENT, label = 'the camp trigger inside a duty' },
                        { prog = 25, classId = enpc.ECHO_CAVE_EXIT_TRIGGER, privateArea = nil,           label = 'the cave exit outside the cave' },
                        { prog = 30, classId = enpc.REVENANTS_TOLL_TRIGGER, privateArea = nil,           label = 'the camp trigger at Prog 30' },
                    }) do
                    local rec = driveHook(quest, 'onPush', case.prog, case.classId,
                        {
                            zoneId = MOR_DHONA,
                            privateArea = case.privateArea,
                            answers = { contentsJoinAskInBasaClass = 1 },
                        })
                    assertCalls(rec, { 'endEvent', 'updateENpcs' }, case.label)
                end
            end)

            -- Guards the marker set against data/journal_markers.yaml.
            it('marks one destination per journal phase', function()
                local quest = loadDispatchQuest(row)
                local marker = bahamut.journalMarker.futuresPerfect
                assert(marker.MARKET_ENTRANCE == 11001901 and marker.HALL == 11001902
                    and marker.REVENANTS_TOLL == 11001903 and marker.ECHO_CAVE == 11001904
                    and marker.TATARU_REPORT == 11001905 and marker.BATTLEFIELD == 11001906,
                    'the Man406 markers are client rows 11001901-11001906')
                for _, case in ipairs(
                    {
                        { prog = 0,  opts = {},                                                      expected = { marker.HALL },            label = 'journal 1 in the Sands' },
                        { prog = 0,  opts = { zoneId = ULDAH },                                      expected = { marker.MARKET_ENTRANCE }, label = 'journal 1 outside the Sands' },
                        { prog = 0,  opts = { level = QUEST_LEVEL - 1 },                             expected = {},                         label = 'journal 1 below level 46 in the Sands' },
                        { prog = 0,  opts = { level = QUEST_LEVEL - 1, zoneId = ULDAH },             expected = {},                         label = 'journal 1 below level 46 outside' },
                        { prog = 5,  opts = { privateArea = HALL_CONTENT },                          expected = { marker.HALL },            label = 'journal 0 in the Hall' },
                        { prog = 5,  opts = { zoneId = ULDAH },                                      expected = { marker.HALL },            label = 'journal 0 outside' },
                        { prog = 10, opts = {},                                                      expected = { marker.HALL },            label = 'journal 5' },
                        { prog = 15, opts = { zoneId = MOR_DHONA },                                  expected = { marker.REVENANTS_TOLL },  label = 'journal 10' },
                        { prog = 20, opts = { zoneId = MOR_DHONA, privateArea = FIELD_CONTENT },     expected = { marker.BATTLEFIELD },     label = 'journal 15 in the field' },
                        { prog = 20, opts = { zoneId = MOR_DHONA },                                  expected = { marker.REVENANTS_TOLL },  label = 'journal 15 in public Mor Dhona' },
                        { prog = 20, opts = { zoneId = ULDAH },                                      expected = { marker.REVENANTS_TOLL },  label = 'journal 15 in Ul\'dah' },
                        { prog = 25, opts = { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT },      expected = { marker.ECHO_CAVE },       label = 'journal 20 in the cave' },
                        { prog = 25, opts = { zoneId = MOR_DHONA },                                  expected = { marker.REVENANTS_TOLL },  label = 'journal 20 in public Mor Dhona' },
                        { prog = 30, opts = {},                                                      expected = { marker.TATARU_REPORT },   label = 'journal 25 in the Sands' },
                        { prog = 30, opts = { zoneId = MOR_DHONA, privateArea = AFTERMATH_CONTENT }, expected = { marker.MARKET_ENTRANCE }, label = 'journal 25 in the aftermath' },
                        { prog = 30, opts = { zoneId = ULDAH },                                      expected = { marker.MARKET_ENTRANCE }, label = 'journal 25 in Ul\'dah' },
                    }) do
                    assertMarkers(markersAt(quest, case.prog, case.opts), case.expected, case.label)
                end
            end)

            -- Guards the camp trigger: a HIDE push row armed in public zone 190 only, and the
            -- cave exit armed inside the cave only.
            it('arms the camp trigger with HIDE in public Mor Dhona only, and the cave exit inside the cave', function()
                local quest = loadDispatchQuest(row)
                local trigger = enpc.REVENANTS_TOLL_TRIGGER
                local exit = enpc.ECHO_CAVE_EXIT_TRIGGER
                local HIDE = bahamut.questIcon.HIDE
                local NONE = bahamut.questIcon.NONE
                assert(trigger == 1090191 and exit == 1090192, 'the camp trigger is class 1090191 and the cave exit 1090192')
                for _, prog in ipairs({ 15, 20, 25 }) do
                    local label = 'journal ' .. journalFor(prog)
                    assertRow(derive(quest, prog, { zoneId = MOR_DHONA }), trigger, HIDE, false, true,
                        label .. ' in public zone 190')
                    for _, content in ipairs({ FIELD_CONTENT, CAVE_CONTENT, AFTERMATH_CONTENT }) do
                        assertRow(derive(quest, prog, { zoneId = MOR_DHONA, privateArea = content }), trigger, HIDE, false,
                            false, label .. ' inside ' .. content)
                    end

                    assertRow(derive(quest, prog, { zoneId = MERCHANTS_WARD }), trigger, HIDE, false, false,
                        label .. ' in the Sands')
                end

                for _, prog in ipairs({ 15, 20 }) do
                    assert(derive(quest, prog, { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT }).icons[exit] == nil,
                        'journal ' .. journalFor(prog) .. ' declares no cave exit row')
                end

                assertRow(derive(quest, 25, { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT }), exit, NONE, false, true,
                    'journal 20 inside the cave')
                assertRow(derive(quest, 25, { zoneId = MOR_DHONA }), exit, NONE, false, false,
                    'journal 20 in public Mor Dhona')
                assertRow(derive(quest, 25, { zoneId = MOR_DHONA, privateArea = FIELD_CONTENT }), exit, NONE, false, false,
                    'journal 20 inside the field')

                for _, prog in ipairs({ 0, 5, 10, 30 }) do
                    assert(derive(quest, prog, { zoneId = MOR_DHONA }).icons[trigger] == nil,
                        'journal ' .. journalFor(prog) .. ' declares no camp trigger row')
                end
            end)

            -- Guards the per-member "!": a gated MAP row until the member's first talk.
            it('gives each Resistance member a mark until his first talk', function()
                local quest = loadDispatchQuest(row)
                local flagged = { CaptainBriefed = true, HardenedBriefed = true }
                local rows = derive(quest, 5, { privateArea = HALL_CONTENT, flagNames = { 'CaptainBriefed', 'HardenedBriefed' } })
                for _, briefer in ipairs(BRIEFERS) do
                    local icon = flagged[briefer.flag] and bahamut.questIcon.NONE or bahamut.questIcon.MAP
                    assertRow(rows, briefer.classId, icon, true, false, 'journal 0 ' .. briefer.uniqueId)
                end

                local after = derive(quest, 10, { privateArea = HALL_CONTENT })
                assertRow(after, enpc.ALA_MHIGAN_RESISTANCE_CAPTAIN, bahamut.questIcon.MAP, true, false,
                    'journal 5 captain')
                for index = 2, #BRIEFERS do
                    assert(after.icons[BRIEFERS[index].classId] == nil,
                        'journal 5 declares no row for ' .. BRIEFERS[index].uniqueId)
                end
            end)

            -- Pins the report row: retail draws a blue "!" over Tataru, unlike the Hall's white MAP bubbles.
            it('gives Tataru the report PLATE at journal 25 in the Sands', function()
                local quest = loadDispatchQuest(row)
                assertRow(derive(quest, 30, {}), enpc.TATARU, bahamut.questIcon.PLATE, true, false,
                    'journal 25 Tataru')
            end)

            -- Guards the speaker routing: each roster id plays its own speaker's line.
            it('routes each member\'s talk to his own line and sets his flag', function()
                local quest = loadDispatchQuest(row)
                assert(enpc.ALA_MHIGAN_RESISTANCE_CAPTAIN == 1000477 and enpc.BRUTISH_RESISTANCE_MEMBER == 1000478
                    and enpc.STRAPPING_RESISTANCE_MEMBER == 1000479 and enpc.DISPASSIONATE_RESISTANCE_MEMBER == 1000480
                    and enpc.HARDENED_REBEL_WARRIOR == 1000481 and enpc.CAREWORN_REBEL_WARRIOR == 1000483,
                    'the Resistance classes are 1000477-1000481 and 1000483')
                for _, briefer in ipairs(BRIEFERS) do
                    local rec, player, owned = makeDutyFixture(5, { privateArea = HALL_CONTENT })
                    local expected =
                    { 'delegateEvent:' .. briefer.line, 'setFlag:' .. briefer.flag .. '=true', 'endEvent', 'updateENpcs' }
                    driveSectionOn(rec, player, owned, quest, MERCHANTS_WARD, briefer.uniqueId, briefer.classId)
                    assertCalls(rec, expected, briefer.uniqueId)
                    assertNoArgs(rec.delegateArgs[briefer.line], briefer.uniqueId)
                    driveSectionOn(rec, player, owned, quest, MERCHANTS_WARD, briefer.uniqueId, briefer.classId)
                    local again = copyOf(expected)
                    for _, call in ipairs({ 'delegateEvent:' .. briefer.line, 'endEvent', 'updateENpcs' }) do
                        again[#again + 1] = call
                    end

                    assertCalls(rec, again, 'a repeat talk on ' .. briefer.uniqueId .. ' replays the line')
                    assert(rec.transition == nil, briefer.uniqueId .. ' alone closes nothing')
                end
            end)

            -- Guards man40610 (x8IacxNOFKI 01:30-01:40): the sixth distinct talk, whoever says it,
            -- plays pE10 after his line and records hall:briefed after the last park.
            it('closes the sixth distinct talk into man40610 and advances to Prog 10', function()
                local quest = loadDispatchQuest(row)
                for _, briefer in ipairs(BRIEFERS) do
                    local rec = driveSection(quest, MERCHANTS_WARD, briefer.uniqueId, briefer.classId, 5,
                        { privateArea = HALL_CONTENT, flagNames = otherFlags({ [briefer.flag] = true }) })
                    assertCalls(rec,
                        {
                            'delegateEvent:' .. briefer.line,
                            'setFlag:' .. briefer.flag .. '=true',
                            'delegateEvent:pE10',
                            'endEvent',
                            'transition:hall:briefed',
                            'updateENpcs',
                        }, briefer.uniqueId .. ' as the sixth talk')
                    assertTuple(rec.delegateArgs['pE10'], 'pE10')
                    assert(rec.transition.prog.from == 5 and rec.transition.prog.to == 10
                        and rec.transition.journal.phase == 5 and rec.transition.cause == 'coroutineComplete',
                        'the sixth talk records hall:briefed as Prog 5 -> 10 at journal 5')
                end

                for index, briefer in ipairs(BRIEFERS) do
                    local unheard = BRIEFERS[index % #BRIEFERS + 1]
                    local rec = driveSection(quest, MERCHANTS_WARD, briefer.uniqueId, briefer.classId, 5,
                        { privateArea = HALL_CONTENT, flagNames = otherFlags({ [briefer.flag] = true, [unheard.flag] = true }) })
                    assert(not callsContain(rec, 'delegateEvent:pE10') and rec.transition == nil,
                        briefer.uniqueId .. ' as the fifth talk plays no pE10')
                end
            end)

            -- Guards the farewell: pE15, the record after it, then both lines by hand and
            -- the lobby warp that releases man40615.
            it('plays the captain\'s farewell at Prog 10 and leaves the Hall', function()
                local quest = loadDispatchQuest(row)
                local rec = driveSection(quest, MERCHANTS_WARD, 'Man406_Resistance_Leader',
                    enpc.ALA_MHIGAN_RESISTANCE_CAPTAIN, 10, { privateArea = HALL_CONTENT })
                assertCalls(rec,
                    {
                        'delegateEvent:pE15',
                        'endEvent',
                        'transition:hall:farewell',
                        'updateENpcs',
                        'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        'gameMessage:' .. bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                        'contentFinished',
                        'changeZone',
                    }, 'the farewell')
                assertTuple(rec.delegateArgs['pE15'], 'pE15')
                assertPlainLines(rec, { bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                    'the farewell')
                assert(rec.transition.prog.from == 10 and rec.transition.prog.to == 15
                    and rec.transition.journal.phase == 10 and rec.transition.cause == 'coroutineComplete',
                    'the farewell records hall:farewell as Prog 10 -> 15 at journal 10')
                assert(rec.zoneChange.zoneId == MERCHANTS_WARD and rec.zoneChange.area == nil
                    and rec.zoneChange.level == 0 and rec.zoneChange.spawnType == 15,
                    'the farewell warps to public zone 181')
                assertLanding(rec.zoneChange, OFFICE_HALL, 'the farewell')
                assert(not callsContain(rec, 'delegateEvent:processEvent010_1'), 'the farewell replays no briefing line')
            end)

            it('lets Minfilia and the companion speak in the Hall', function()
                local quest = loadDispatchQuest(row)
                for _, case in ipairs({ { prog = 5, line = 'processEvent010_7' }, { prog = 10, line = 'processEvent010_9' } }) do
                    local minfilia = driveSection(quest, MERCHANTS_WARD, 'Man406_Hall_Minfilia', enpc.MINFILIA, case.prog,
                        { privateArea = HALL_CONTENT })
                    assertCalls(minfilia, { 'delegateEvent:' .. case.line, 'endEvent' }, 'Minfilia at Prog ' .. case.prog)
                    assertNoArgs(minfilia.delegateArgs[case.line], 'Minfilia at Prog ' .. case.prog)

                    local companion = driveSection(quest, MERCHANTS_WARD, 'Path_Companion', COMPANION_CLASS_ID, case.prog,
                        { privateArea = HALL_CONTENT })
                    assertCalls(companion, { 'delegateEvent:pE01', 'endEvent' }, 'the companion at Prog ' .. case.prog)
                    assertTuple(companion.delegateArgs['pE01'], 'pE01')
                end
            end)

            it('leaves the player at the camp on a declined ask', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 15, enpc.REVENANTS_TOLL_TRIGGER,
                    { zoneId = MOR_DHONA, answers = { contentsJoinAskInBasaClass = 2 } })
                assertCalls(rec, { 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }, 'the declined ask')
                assert(rec.transition == nil and #rec.areas == 0 and #rec.contentWarps == 0,
                    'a declined ask builds nothing')
            end)

            -- Guards the first entry (Do1YA267ZOk 10:32-11:42): the ask, the hand-made bind, man40620
            -- on its after-warp fade whatever it returns, the record, the unbind, the launch.
            it('asks, binds, plays man40620 and launches the field on the first entry', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 15, enpc.REVENANTS_TOLL_TRIGGER,
                    { zoneId = MOR_DHONA, answers = { contentsJoinAskInBasaClass = 1, processEvent020 = NO_ANSWER } })
                assertCalls(rec,
                    withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'gameMessage:' .. bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                            'gameMessage:' .. bahamut.gameMessage.BOUND_BY_DUTY,
                            'delegateEvent:processEvent020',
                            'setFlag:CampSceneSeen=true',
                            'endEvent',
                            'transition:camp:duty',
                            'updateENpcs',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        }), 'the first entry')
                local fade = rec.delegateArgs['processEvent020']
                assert(fade.n == 1 and fade[1] == false, 'man40620 takes exactly (false), the after-warp fade')
                assertPlainLines(rec,
                    {
                        bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                        bahamut.gameMessage.BOUND_BY_DUTY,
                        bahamut.gameMessage.UNBOUND_FROM_DUTY,
                    }, 'the first entry')
                assert(rec.transition.prog.from == 15 and rec.transition.prog.to == 20
                    and rec.transition.journal.phase == 15 and rec.transition.cause == 'coroutineComplete',
                    'the first entry records camp:duty as Prog 15 -> 20 at journal 15')
                assertLaunch(rec, 'field', 'the first entry')
            end)

            -- Guards the retry: the ask and the lines again, without the scene or a journal write.
            it('relaunches the field without the scene or a journal write', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 20, enpc.REVENANTS_TOLL_TRIGGER,
                    {
                        zoneId = MOR_DHONA,
                        flagNames = { 'CampSceneSeen' },
                        applied = { ['camp:duty'] = true },
                        answers = { contentsJoinAskInBasaClass = 1 },
                    })
                assertDelegated(rec, { 'contentsJoinAskInBasaClass' }, 'the relaunch')
                assertCalls(rec,
                    withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'gameMessage:' .. bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
                            'gameMessage:' .. bahamut.gameMessage.BOUND_BY_DUTY,
                            'endEvent',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                        }), 'the relaunch')
                assert(rec.transition == nil and rec.prog == 20 and rec.phase == 15,
                    'the relaunch spends no milestone and holds Prog 20 at journal 15')
                assertLaunch(rec, 'field', 'the relaunch')
            end)

            -- Guards the cave relaunch: the ask, then the cave, with no line at the camp.
            it('relaunches the cave from the camp at Prog 25', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 25, enpc.REVENANTS_TOLL_TRIGGER,
                    { zoneId = MOR_DHONA, answers = { contentsJoinAskInBasaClass = 1 } })
                assertCalls(rec, withLaunch({ 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }), 'the cave relaunch')
                assert(#rec.messages == 0 and rec.transition == nil, 'the cave relaunch prints and records nothing')
                assertLaunch(rec, 'cave', 'the cave relaunch')
            end)

            -- Guards the veil: inside the field the waiter parks on the pair, while every other
            -- area only derives its rows.
            it('lifts the veil and parks in the field, and only derives rows elsewhere', function()
                local quest = loadDispatchQuest(row)
                local rec = driveFieldWaiter(quest)
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endEvent',
                        'updateENpcs',
                        'waitForSignalOr:' .. AMBUSH_SIGNAL .. '|' .. WIN_SIGNAL,
                    }, 'the field notice')
                assert(#rec.parks == 1 and rec.parks[1].kind == 'pair' and rec.parks[1].prog == 20,
                    'the field notice parks once at Prog 20')
                assert(WIN_SIGNAL == 'man406CenturionEscaped', 'the win signal is man406CenturionEscaped')

                for _, case in ipairs(
                    {
                        { prog = 5,  opts = { privateArea = HALL_CONTENT },                          label = 'the Hall notice' },
                        { prog = 25, opts = { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT },      label = 'the cave notice' },
                        { prog = 30, opts = { zoneId = MOR_DHONA, privateArea = AFTERMATH_CONTENT }, label = 'the aftermath notice' },
                        { prog = 20, opts = { zoneId = MOR_DHONA },                                  label = 'a Prog 20 notice outside the field' },
                    }) do
                    local other, otherPlayer = makeDutyFixture(case.prog, case.opts)
                    runWaiter(quest, other, otherPlayer)
                    assertCalls(other, { 'delegateEvent:questBaseRewardSeting', 'endEvent', 'updateENpcs' }, case.label)
                    assert(#other.parks == 0 and other.transition == nil, case.label .. ' moves and parks nothing')
                end

                local stranger, strangerPlayer = makeDutyFixture(20,
                    { holds = false, zoneId = MOR_DHONA, privateArea = FIELD_CONTENT })
                runWaiter(quest, stranger, strangerPlayer)
                assertCalls(stranger, {}, 'a notice without the quest')
            end)

            -- Guards the ambush: MAN40625 plays once and writes only its flag, so the
            -- waiter can park again without a Prog write.
            it('plays MAN40625 once on the ambush raise and parks again', function()
                local quest = loadDispatchQuest(row)
                local park = 'waitForSignalOr:' .. AMBUSH_SIGNAL .. '|' .. WIN_SIGNAL
                local rec = driveFieldWaiter(quest, { signals = { AMBUSH_SIGNAL, AMBUSH_SIGNAL } })
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endEvent',
                        'updateENpcs',
                        park,
                        'kickEventContinue:noticeEvent',
                        'delegateEvent:processEvent025',
                        'setFlag:AmbushSeen=true',
                        'endEvent',
                        park,
                        park,
                    }, 'the ambush')
                assertNoArgs(rec.delegateArgs['processEvent025'], 'MAN40625')
                assert(rec.transition == nil, 'the ambush records no transition')
                assert(rec.parks[2].prog == 20 and rec.parks[3].prog == 20, 'the waiter parks again at Prog 20')
            end)

            -- Guards the win (D57ud5qfi4w 04:55-09:00): pE30 inside the field, the record after it,
            -- the unbind, the finish, then the cave warp that releases the scene.
            it('finishes the field with pE30 and warps into the cave', function()
                local quest = loadDispatchQuest(row)
                local rec = driveFieldWaiter(quest, { signals = { WIN_SIGNAL } })
                assertCalls(rec,
                    withLaunch(
                        {
                            'delegateEvent:questBaseRewardSeting',
                            'endEvent',
                            'updateENpcs',
                            'waitForSignalOr:' .. AMBUSH_SIGNAL .. '|' .. WIN_SIGNAL,
                            'kickEventContinue:noticeEvent',
                            'delegateEvent:pE30',
                            'transition:field:won',
                            'updateENpcs',
                            'gameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY,
                            'endEvent',
                            'contentFinished',
                        }), 'the win')
                assertTuple(rec.delegateArgs['pE30'], 'pE30')
                assertPlainLines(rec, { bahamut.gameMessage.UNBOUND_FROM_DUTY }, 'the win')
                assert(rec.transition.prog.from == 20 and rec.transition.prog.to == 25
                    and rec.transition.journal.phase == 20 and rec.transition.cause == 'coroutineComplete',
                    'the win records field:won as Prog 20 -> 25 at journal 20')
                assertLaunch(rec, 'cave', 'the win')

                local stale = driveFieldWaiter(quest, { signals = { WIN_SIGNAL }, applied = { ['field:won'] = true } })
                assert(#stale.messages == 0 and not callsContain(stale, 'contentFinished') and #stale.areas == 0,
                    'a rejected record neither unbinds nor leaves the field')
            end)

            it('plays the children\'s optional lines in the cave', function()
                local quest = loadDispatchQuest(row)
                local children =
                {
                    { uniqueId = 'Man406_Shuddering_Child', classId = enpc.SHUDDERING_CHILD, line = 'processEvent045_1' },
                    { uniqueId = 'Man406_Cowering_Child',   classId = enpc.COWERING_CHILD,   line = 'processEvent045_2' },
                    { uniqueId = 'Man406_Shivering_Child',  classId = enpc.SHIVERING_CHILD,  line = 'processEvent045_3' },
                    { uniqueId = 'Man406_Cried_Out_Child',  classId = enpc.CRIED_OUT_CHILD,  line = 'processEvent045_4' },
                    { uniqueId = 'Man406_Terrified_Child',  classId = enpc.TERRIFIED_CHILD,  line = 'processEvent045_5' },
                }
                for _, child in ipairs(children) do
                    local rec = driveSection(quest, MOR_DHONA, child.uniqueId, child.classId, 25,
                        { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT })
                    assertCalls(rec, { 'delegateEvent:' .. child.line, 'endEvent' }, child.uniqueId)
                    assertNoArgs(rec.delegateArgs[child.line], child.uniqueId)
                    local _, _, section = bahamut.test.dispatch.npcRoute(quest, MOR_DHONA, child.uniqueId)
                    assert(section.check(nil, 25) and not section.check(nil, 30) and not section.check(nil, 20),
                        child.uniqueId .. ' belongs to the Prog 25 section alone')
                end
            end)

            -- Guards the cave exit (Do1YA267ZOk 25:06-29:04): the ask, man40650, the record, the
            -- finish and the aftermath launch, with no unbind (the cave is not bound).
            it('asks at the cave exit and plays the vision into the aftermath', function()
                local quest = loadDispatchQuest(row)
                local rec = driveHook(quest, 'onPush', 25, enpc.ECHO_CAVE_EXIT_TRIGGER,
                    { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT, answers = { contentsJoinAskInBasaClass = 1 } })
                assertCalls(rec,
                    withLaunch(
                        {
                            'delegateEvent:contentsJoinAskInBasaClass',
                            'delegateEvent:pE50',
                            'endEvent',
                            'transition:cave:vision',
                            'updateENpcs',
                            'contentFinished',
                        }), 'the cave exit')
                assertTuple(rec.delegateArgs['pE50'], 'pE50')
                assert(#rec.messages == 0, 'the cave exit prints no line')
                assert(rec.transition.prog.from == 25 and rec.transition.prog.to == 30
                    and rec.transition.journal.phase == 25 and rec.transition.cause == 'coroutineComplete',
                    'the cave exit records cave:vision as Prog 25 -> 30 at journal 25')
                assertLaunch(rec, 'aftermath', 'the cave exit')

                local declined = driveHook(quest, 'onPush', 25, enpc.ECHO_CAVE_EXIT_TRIGGER,
                    { zoneId = MOR_DHONA, privateArea = CAVE_CONTENT, answers = { contentsJoinAskInBasaClass = 2 } })
                assertCalls(declined, { 'delegateEvent:contentsJoinAskInBasaClass', 'endEvent' }, 'a declined cave exit')
            end)

            it('plays pE52 on the aftermath companion', function()
                local quest = loadDispatchQuest(row)
                local rec = driveSection(quest, MOR_DHONA, 'Path_Companion', COMPANION_CLASS_ID, 30,
                    { zoneId = MOR_DHONA, privateArea = AFTERMATH_CONTENT })
                assertCalls(rec, { 'delegateEvent:pE52', 'endEvent' }, 'the aftermath companion')
                assertTuple(rec.delegateArgs['pE52'], 'pE52')
            end)

            -- Guards the report: man40660 rides the after-warp director out to the Ul'dah
            -- street and pays nothing yet.
            it('rides the report out to the Ul\'dah street, owing the reward', function()
                local quest = loadDispatchQuest(row)
                local rec, player, owned = makeDutyFixture(30)
                local paid = withRecorders(rec, function()
                    quest.onTalk(player, owned, newNpc(enpc.TATARU))
                end)
                assertDelegated(rec, { 'pE60' }, 'the report')
                assertTuple(rec.delegateArgs['pE60'], 'pE60')
                assert(isFlagSet(rec, 'RewardSceneSeen'), 'the scene records itself')
                assertCalls(rec,
                    {
                        'delegateEvent:pE60',
                        'endEvent',
                        'setFlag:RewardSceneSeen=true',
                        'setCharVar:' .. bahamut.quest.noticeKickerVar .. '=' .. quest.questId,
                        'createNoticeDirector',
                        'addDirector:notice',
                        'startNoticeDirector',
                        'setLoginDirector:notice',
                        'kickEvent',
                        'changeZone',
                    }, 'the report')
                assert(rec.noticeDirector.classPath == 'AfterQuestWarpDirector' and rec.noticeDirectorZoneId == ULDAH,
                    'the notice director is minted in zone 175, where the warp lands')
                assert(rec.zoneChange.zoneId == ULDAH and rec.zoneChange.area == nil and rec.zoneChange.level == 0
                    and rec.zoneChange.spawnType == 15,
                    'the report warps to public Ul\'dah')
                assertLanding(rec.zoneChange, ULDAH_STREET, 'the report warp')
                assert(rec.transition == nil and #paid == 0 and rec.completed == nil
                    and not callsContain(rec, 'delegateEvent:sqrwa'),
                    'the scene neither pays nor completes')
            end)

            -- Guards the payout: the veil, the linkshell end, the panel and the completion at
            -- journal 25, once, with no item and no sequel.
            it('pays the reward and completes on the after-warp notice', function()
                local quest = loadDispatchQuest(row)
                assert(quest.afterWarpDirector == 'AfterQuestWarpDirector', 'the reward rides the shared notice director')
                local rec, player, owned = makeDutyFixture(30, { zoneId = ULDAH, flagNames = { 'RewardSceneSeen' } })
                local paid = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assertCalls(rec,
                    {
                        'delegateEvent:questBaseRewardSeting',
                        'endOfNpcLsMsgs',
                        'delegateEvent:sqrwa',
                        'transition:completion:event',
                        'grant',
                        'completeQuest:' .. FUTURES_PERFECT,
                        'endEvent',
                    },
                    'the after-warp notice')
                local panel = rec.delegateArgs['sqrwa']
                assert(panel.n == 4 and panel[1] == 46000 and panel[2] == 1 and panel[3] == 1 and panel[4] == 2,
                    'the reward panel carries 46000 exp and (1, 1, 2)')
                assert(rec.transition.prog.from == 30 and rec.transition.prog.to == 31
                    and rec.transition.journal.phase == 25 and rec.transition.cause == 'coroutineComplete',
                    'the completion records Prog 30 -> 31 at journal 25')
                assert(#paid == 1 and paid[1].exp == 46000 and paid[1].gil == 138000
                    and paid[1].npcLinkshells == nil and paid[1].items == nil,
                    'the notice pays 46000 exp and 138000 gil once, with no pearl and no item')
                assert(rec.completed == FUTURES_PERFECT and rec.addedQuest == nil,
                    'the notice completes the quest and grants nothing')

                local repeated = withRecorders(rec, function() quest.onNotice(player, owned, nil) end)
                assert(#repeated == 0, 'a repeated notice pays nothing')

                for _, case in ipairs(
                    {
                        { prog = 30, flagNames = {},                    label = 'a notice before the report scene' },
                        { prog = 25, flagNames = { 'RewardSceneSeen' }, label = 'a Prog 25 notice' },
                    }) do
                    local early, earlyPlayer, earlyOwned = makeDutyFixture(case.prog, { zoneId = ULDAH, flagNames = case.flagNames })
                    local earlyPaid = withRecorders(early, function()
                        quest.onNotice(earlyPlayer, earlyOwned, nil)
                    end)
                    assertCalls(early, { 'endEvent' }, case.label)
                    assert(#earlyPaid == 0, case.label .. ' pays nothing')
                end
            end)

            -- Guards the lost-notice fallback: Tataru pays in the public ward and in
            -- both past copies of the Sands, through the alias group.
            it('pays from the fallback Tataru talk when the notice is lost', function()
                local quest = loadDispatchQuest(row)
                local route, _, section = bahamut.test.dispatch.npcRoute(quest, MERCHANTS_WARD, 'Tataru')
                assert(route ~= nil and type(route.onTrigger) == 'function', 'a section routes the Tataru alias group')
                assert(section.priority == bahamut.questPriority.ACTIVE, 'the fallback answers at ACTIVE priority')
                for _, uniqueId in ipairs({ 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' }) do
                    local rec, player, owned = makeDutyFixture(30, { flagNames = { 'RewardSceneSeen' } })
                    assert(section.check(player, 30, owned) == true, 'the fallback answers Prog 30 once the scene is seen')
                    local active = bahamut.questDispatch.findActiveRoute(player, uniqueId)
                    assert(active ~= nil and active.entry.npc.onTrigger == route.onTrigger
                        and active.entry.priority == bahamut.questPriority.ACTIVE,
                        uniqueId .. ' routes to the fallback through the alias group')
                    local paid = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(enpc.TATARU), owned)
                    end)
                    assertCalls(rec,
                        {
                            'endOfNpcLsMsgs',
                            'delegateEvent:sqrwa',
                            'transition:completion:event',
                            'grant',
                            'completeQuest:' .. FUTURES_PERFECT,
                            'endEvent',
                        }, 'the fallback at ' .. uniqueId)
                    assert(#paid == 1 and paid[1].exp == 46000 and paid[1].gil == 138000,
                        'the fallback pays the declared reward once')
                    assert(rec.zoneChange == nil and #rec.kicks == 0 and rec.addedQuest == nil,
                        'the fallback neither warps, kicks another notice nor grants a sequel')
                    local repeated = withRecorders(rec, function()
                        active.entry.npc.onTrigger(player, newNpc(enpc.TATARU), owned)
                    end)
                    assert(#repeated == 0, 'a repeated fallback talk pays nothing')
                end

                local _, unseenPlayer, unseenOwned = makeDutyFixture(30)
                assert(section.check(unseenPlayer, 30, unseenOwned) == false
                    and bahamut.questDispatch.findActiveRoute(unseenPlayer, 'Merchward_Tataru') == nil,
                    'before the report scene the engine-hook route owns Tataru')
            end)

            -- Guards the journal parameters: rows 231 and 232 read the initial
            -- town at position 3 and the nickname at 6.
            it('reports the town at journal position 3 and the nickname at 6', function()
                local quest = loadDispatchQuest(row)
                assert(bahamut.initialTown.ULDAH == INITIAL_TOWN, 'Ul\'dah is initial town 3')
                for _, prog in ipairs({ 0, 5, 10, 15, 20, 25, 30, 31 }) do
                    local _, player, owned = makeFixture(prog)
                    local a, b, c, d, e, f = quest.getJournalInformation(player, owned)
                    assert(a == 0 and b == 0 and c == INITIAL_TOWN and d == 0 and e == 0 and f == COMPANION_NICKNAME,
                        'Prog ' .. prog .. ' reports (0, 0, 3, 0, 0, nickname), got (' .. tostring(a) .. ', '
                        .. tostring(b) .. ', ' .. tostring(c) .. ', ' .. tostring(d) .. ', ' .. tostring(e) .. ', '
                        .. tostring(f) .. ')')
                end
            end)
        end,
    },
    {
        name = 'The House Always Wins',
        questPath = 'scripts/quests/class/pgl/01_The_House_Always_Wins.lua',
        spec = function(row)
            -----------------------------------
            -- Spec: The House Always Wins
            -----------------------------------

            dofile('scripts/enum/quest_graphic.lua')
            dofile('scripts/enum/message_type.lua')
            dofile('scripts/enum/game_message.lua')

            local HOUSE = bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS
            local PUGILIST_CLASS_ID = 2
            local GLADIATOR_CLASS_ID = 3

            -- The transition stub tracks applied milestone ids.
            local function makeFixture(phase, counters)
                local rec =
                {
                    calls = {},
                    activeClassId = PUGILIST_CLASS_ID,
                    level = 20,
                    phase = phase,
                    icons = {},
                    talked = {},
                    pushed = {},
                    counters = counters or {},
                    flags = {},
                    appliedMilestones = {},
                }
                local owned
                owned =
                {
                    questId = HOUSE,
                    getPhase = function() return rec.phase end,
                    getCounter = function(_self, idx) return rec.counters[idx] or 0 end,
                    incrementCounter = function(_self, idx, amount)
                        rec.counters[idx] = (rec.counters[idx] or 0) + amount
                    end,
                    setCounter = function(_self, idx, value) rec.counters[idx] = value end,
                    -- The coin rows read their per-chip flags through the legacy bit handle.
                    getQuestFlag = function(_self, bit) return rec.flags[bit] == true end,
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
                    getClass = function() return rec.activeClassId end,
                    getClassLevel = function() return rec.level end,
                    isDiscipleOfWar = function() return rec.activeClassId == PUGILIST_CLASS_ID end,
                    isDiscipleOfMagic = function() return false end,
                    endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
                    addQuest = function(_self, id) rec.addedQuest = id end,
                    completeQuest = function(_self, target) rec.completed = target end,
                    sendGameMessage = function(_self, _owner, msgId)
                        rec.calls[#rec.calls + 1] = 'sendGameMessage:' .. tostring(msgId)
                    end,
                }
                return rec, player, owned
            end

            local function npcAt(classId)
                return { getActorClassId = function() return classId end }
            end

            local loadDispatchQuest = bahamut.test.dispatch.loadQuest

            describe('Phases and engine beats', function()
                it('derives its per-phase markers, gating two on the Titinin counters', function()
                    local quest = loadDispatchQuest(row)
                    local marker = bahamut.journalMarker.theHouseAlwaysWins

                    local function markersAt(phase, counters)
                        local rec, player, owned = makeFixture(phase, counters)
                        quest.onStateChange(player, owned)
                        return { quest.getJournalMarkers(player, owned) }
                    end

                    assert(markersAt(0)[1] == marker.TITININ, 'SEQ_000 marks Titinin')
                    assert(markersAt(5)[1] == marker.ESPERAUNCE, 'SEQ_005 marks Esperaunce')
                    assert(markersAt(10)[1] == marker.OBJECTIVE, 'SEQ_010 marks the coin objective')

                    local unheard15 = markersAt(15, {})
                    assert(#unheard15 == 0, 'SEQ_015 shows no marker before Titinin is heard')
                    assert(markersAt(15, { [1] = 1 })[1] == marker.NAIDA_ZAMAIDA,
                        'SEQ_015 marks the Wise Miser once Titinin is heard')

                    local unheard25 = markersAt(25, {})
                    assert(#unheard25 == 0, 'SEQ_025 shows no marker before Titinin is heard')
                    assert(markersAt(25, { [2] = 1 })[1] == marker.OBJECTIVE2,
                        'SEQ_025 marks the guild entrance once Titinin is heard')

                    assert(markersAt(30)[1] == marker.SINGLETON, 'SEQ_030 marks Singleton')
                    assert(markersAt(35)[1] == marker.TITININ2, 'SEQ_035 marks the reward turn-in')
                end)

                it('offers itself to Gagaruna at OFFER priority, accepting only on result 1', function()
                    local quest = loadDispatchQuest(row)

                    local offers = rawget(quest, '_offerList')
                    assert(offers and #offers == 1,
                        'The House Always Wins should declare exactly one offer group')
                    assert(offers[1].priority == bahamut.questPriority.OFFER,
                        'the offer must sit at OFFER priority')
                    local zoneTable = offers[1][bahamut.zone.ULDAH]
                    local npcSpec = zoneTable and zoneTable['Gagaruna']
                    assert(npcSpec and type(npcSpec.onTrigger) == 'function',
                        'the offer must key the public Gagaruna actor with an onTrigger')

                    local oldCCF = _G.callClientFunction
                    local addedQuest, startedTransition
                    local owned =
                    {
                        getCharVar = function() return 0 end,
                        transition = function(_self, value)
                            startedTransition = value
                            return 'applied'
                        end,
                    }
                    local player =
                    {
                        runEventFunction = function() end,
                        addQuest = function(_self, id) addedQuest = id end,
                        getQuest = function() return owned end,
                        getCharVar = function() return 0 end,
                    }

                    local oldGetStaticActor = _G.getStaticActor
                    _G.getStaticActor = function(name) return { name = name } end
                    _G.callClientFunction = function() return 1 end
                    local action = npcSpec.onTrigger(player, {})
                    action:perform(player)
                    assert(addedQuest == HOUSE, 'a result of 1 accepts the quest')
                    assert(startedTransition and startedTransition.milestone == 'quest:start'
                        and startedTransition.cause == 'coroutineComplete',
                        'accepting seeds the start milestone on the resumed coroutine')

                    addedQuest = nil
                    _G.callClientFunction = function() return 2 end
                    _G.getStaticActor = oldGetStaticActor or _G.getStaticActor
                    action = npcSpec.onTrigger(player, {})
                    action:perform(player)
                    assert(addedQuest == nil, 'a non-1 result does not accept the quest')

                    _G.callClientFunction = oldCCF
                end)

                it('tallies the Esperaunce talk, advancing only on the third', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(5)
                    local oldCCF = _G.callClientFunction
                    local delegated = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end

                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.ESPERAUNCE))
                    assert(callsContain(rec, 'sendGameMessage:117'), 'the first talk sends message 117')
                    assert(rec.transition == nil, 'the first talk must not advance the phase')

                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.ESPERAUNCE))
                    assert(callsContain(rec, 'sendGameMessage:118'), 'the second talk sends message 118')
                    assert(rec.transition == nil, 'the second talk must not advance the phase')

                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.ESPERAUNCE))
                    assert(delegated[#delegated] == 'processEvent020', 'the third talk plays processEvent020')
                    assert(rec.transition and rec.transition.prog.from == 5 and rec.transition.prog.to == 10
                        and rec.transition.milestone == 'goldsmiths:audience',
                        'the third talk advances Prog 5 -> 10')

                    _G.callClientFunction = oldCCF
                end)

                it('answers the GSM hall and Pugilists door pushes', function()
                    local quest = loadDispatchQuest(row)
                    local oldCCF = _G.callClientFunction
                    local oldGWM = _G.getWorldManager

                    local rec, player, owned = makeFixture(5)
                    local warp
                    _G.getWorldManager = function()
                        return
                        {
                            warpToPrivateArea = function(_self, _pl, area, level, x, y, z, rot)
                                warp = { area = area, level = level, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.GSM_DOOR_TRIGGER))
                    assert(warp and warp.level == 9 and warp.x == -121.990 and warp.y == 201.500
                        and warp.z == 257.620, 'the GSM door warps into level 9 at the door position')

                    rec, player, owned = makeFixture(25)
                    local delegated = {}
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        delegated[#delegated + 1] = eventName
                    end
                    quest.onPush(player, owned, npcAt(bahamut.enpcClass.PGL_DOOR_TRIGGER))
                    assert(delegated[1] == 'processEvent050', 'the PGL door delegates processEvent050')
                    assert(rec.transition and rec.transition.prog.from == 25 and rec.transition.prog.to == 30
                        and rec.transition.milestone == 'lewena:heard',
                        'the PGL door advances Prog 25 -> 30')

                    _G.callClientFunction = oldCCF
                    _G.getWorldManager = oldGWM
                end)

                it('never pays the duel on the Singleton confirm alone', function()
                    local quest = loadDispatchQuest(row)
                    local oldCCF = _G.callClientFunction
                    local oldGWM = _G.getWorldManager

                    -- A stale run stops the launch before any content area exists.
                    local rec, player, owned = makeFixture(30)
                    owned.isValid = function() return false end
                    local warp
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        if eventName == 'processEvent050_4' then return 1 end
                    end
                    _G.getWorldManager = function()
                        return
                        {
                            changeZone = function(_self, _pl, area, level, spawnType, x, y, z, rot, zoneId)
                                warp = { zoneId = zoneId }
                            end,
                        }
                    end
                    local oldGetWorldMaster = _G.getWorldMaster
                    _G.getWorldMaster = function() return { actorId = 0 } end
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.SINGLETON))
                    _G.getWorldMaster = oldGetWorldMaster
                    assert(rec.transition == nil, 'a result of 1 must not advance Prog 30 -> 35')
                    assert(rec.counters[3] == nil, 'a result of 1 must not set the duty-won counter')
                    assert(warp == nil, 'a result of 1 must not warp into zone 209 as a win')

                    rec, player, owned = makeFixture(30)
                    owned.isValid = function() return true end
                    warp = nil
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        if eventName == 'processEvent050_4' then return 2 end
                    end
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.SINGLETON))
                    assert(rec.transition == nil, 'a non-1 result must not advance the phase')
                    assert(warp == nil, 'a non-1 result must not warp the player')

                    _G.callClientFunction = oldCCF
                    _G.getWorldManager = oldGWM
                end)

                it('turns the tale in at Titinin, idempotently, paying 1760 exp once', function()
                    local quest = loadDispatchQuest(row)
                    local completion
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        local onFinish = zoneTable and zoneTable.onFinish
                        if onFinish and onFinish['processEvent070'] then
                            completion = onFinish['processEvent070']
                        end
                    end

                    assert(completion, 'the reward section owns its completion')

                    local rec, player, owned = makeFixture(35)
                    local npc = { setQuestGraphic = function(_self, _player, value) rec.graphic = value end }
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward = { grant = function(_player, reward) paid[#paid + 1] = reward end }
                    local oldCCF = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    completion(player, npc, owned, 'processEvent070', 'eventFinish', nil)
                    _G.callClientFunction = oldCCF
                    bahamut.questReward = savedQuestReward

                    local sqrwaAt, transitionAt
                    for index, call in ipairs(rec.calls) do
                        if call == 'delegateEvent:sqrwa' then sqrwaAt = sqrwaAt or index end

                        if call == 'transition:completion:event' then transitionAt = transitionAt or index end
                    end

                    assert(sqrwaAt ~= nil and transitionAt ~= nil and sqrwaAt < transitionAt,
                        'the reward dialog must park before completion:event records')
                    assert(rec.completed == HOUSE, 'the turn-in completes the quest by its id')
                    assert(rec.graphic == bahamut.questGraphic.NONE, 'the turn-in clears Titinin\'s quest graphic')
                    assert(#paid == 1 and paid[1].exp == 1760, 'the turn-in pays the declared 1760 exp once')

                    rec.completed = nil
                    rec.graphic = nil
                    paid = {}
                    savedQuestReward = bahamut.questReward
                    bahamut.questReward = { grant = function(_player, reward) paid[#paid + 1] = reward end }
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    oldCCF = _G.callClientFunction
                    _G.callClientFunction = function() end
                    completion(player, npc, owned, 'processEvent070', 'eventFinish', nil)
                    _G.callClientFunction = oldCCF
                    bahamut.questReward = savedQuestReward
                    assert(#paid == 0, 'a repeat turn-in must not pay the reward again')
                    assert(rec.completed == nil, 'a repeat turn-in must not complete the quest again')
                    assert(rec.graphic == nil, 'a repeat turn-in must not re-clear the quest graphic')
                end)

                it('holds the section turn-in while another class is active', function()
                    local quest = loadDispatchQuest(row)
                    local turnIn
                    for _, section in ipairs(quest.sections or {}) do
                        local zoneTable = section[bahamut.zone.ULDAH]
                        if zoneTable and zoneTable.onFinish and zoneTable.onFinish['processEvent070'] then
                            turnIn = { check = section.check, finish = zoneTable.onFinish['processEvent070'] }
                        end
                    end

                    assert(turnIn, 'the reward section owns its completion')

                    local rec, player, owned = makeFixture(35)
                    assert(turnIn.check(player, 35), 'the Pugilist is admitted to the turn-in')

                    rec.activeClassId = GLADIATOR_CLASS_ID
                    assert(not turnIn.check(player, 35), 'a Gladiator is not admitted to the turn-in')

                    local npc = { setQuestGraphic = function(_self, _player, value) rec.graphic = value end }
                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward = { grant = function(_player, reward) paid[#paid + 1] = reward end }
                    local oldCCF = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    bahamut.quest.clearCompletions(0)
                    bahamut.quest.armCompletion(player, owned, 'eventFinish')
                    turnIn.finish(player, npc, owned, 'processEvent070', 'eventFinish', nil)
                    _G.callClientFunction = oldCCF
                    bahamut.questReward = savedQuestReward

                    assert(not callsContain(rec, 'delegateEvent:sqrwa'), 'the off-class turn-in plays no reward scene')
                    assert(rec.transition == nil, 'the off-class turn-in must not record completion:event')
                    assert(rec.completed == nil, 'the off-class turn-in must not complete the quest')
                    assert(#paid == 0, 'the off-class turn-in must not pay the reward')
                end)

                it('holds the Titinin talk turn-in while another class is active', function()
                    local quest = loadDispatchQuest(row)
                    local rec, player, owned = makeFixture(35)
                    rec.activeClassId = GLADIATOR_CLASS_ID

                    local paid = {}
                    local savedQuestReward = bahamut.questReward
                    bahamut.questReward = { grant = function(_player, reward) paid[#paid + 1] = reward end }
                    local oldCCF = _G.callClientFunction
                    _G.callClientFunction = function(_player, _name, _target, _actor, eventName)
                        rec.calls[#rec.calls + 1] = 'delegateEvent:' .. tostring(eventName)
                    end
                    quest.onTalk(player, owned, npcAt(bahamut.enpcClass.TITININ))
                    _G.callClientFunction = oldCCF
                    bahamut.questReward = savedQuestReward

                    assert(not callsContain(rec, 'delegateEvent:processEvent070'),
                        'the off-class talk plays no turn-in scene')
                    assert(not callsContain(rec, 'delegateEvent:sqrwa'), 'the off-class talk plays no reward scene')
                    assert(callsContain(rec, 'endEvent'), 'the off-class talk closes the event')
                    assert(rec.transition == nil, 'the off-class talk must not record completion:event')
                    assert(rec.completed == nil, 'the off-class talk must not complete the quest')
                    assert(#paid == 0, 'the off-class talk must not pay the reward')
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
