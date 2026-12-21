-----------------------------------
-- Spec: Uldah
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

local loadFixtureScript = bahamut.test.msq.loadFixtureScript
dofile('scripts/enum/aetheryte.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/tribe.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/data/starter_profiles.lua')
local starterProfile = bahamut.starterProfile

-- Answers the NpcBaseClass.switchEvent topic list with (nav 0, row): two
-- int32 Lua params, the second the 1-based row.
local function chooseTopicRow(p, row)
    p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, row })
    return p
end

describe('Uldah MSQ chain walkthrough', function()
    local uldahOpeningExitActorId = 0xA0FC0003
    local uldahMomodiActorId = 0xA0FC0013
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local MAN0U1 = bahamut.quest.mainScenario.COURT_IN_THE_SANDS

    local function npcActorId(zoneId, actorNumber)
        return 1073741824 + (zoneId * 524288) + actorNumber
    end
    local function contentNpcActorId(zoneId, battleNpcId)
        return npcActorId(zoneId, 0x40000 + (battleNpcId % 1000))
    end

    it('binds the private opening gates and keeps blocker circles at six yalms', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = bahamut.zone.ULDAH,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
                x = 0,
                y = 196.000,
                z = 145,
                quests = { { id = FLOWERS_FOR_ALL, phase = 10 } },
            })
        local login = player:login()
        assert(login.succeeded, 'the opening private city login must succeed')
        for door, instanceLow in pairs({ Man0u0_Seq10_Door1_Closed = 0x09, Man0u0_Seq10_Door2_Closed = 0x0D }) do
            local actorId = app:scriptActorId(bahamut.zone.ULDAH, door, 'PrivateAreaMasterPast', 3)
            -- DoorStandard receives big-endian Int32 layout 421 and instance 2825/2829.
            local expected = { 0, 0, 0, 1, 0xA5, 0, 0, 0, 0x0B, instanceLow }
            local found = false
            for index = 1, #login.zoneInClientSends do
                local packet = login.zoneInClientSends[index]
                if packet.opcode == 0x00CC and packet.sourceId == actorId then
                    for offset = 1, #packet.payload - #expected + 1 do
                        local matches = true
                        for byte = 1, #expected do
                            matches = matches and packet.payload[offset + byte - 1] == expected[byte]
                        end

                        found = found or matches
                    end
                end
            end

            assert(found, door .. ' must receive its existing map-object binding')
        end

        local arrival = app:newPlayer(
            {
                zoneId = bahamut.zone.ULDAH,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
                x = -22.810,
                y = 196.000,
                z = 87.820,
                quests = { { id = FLOWERS_FOR_ALL, phase = 10 } },
            }):login()
        assert(arrival.succeeded, 'the arrival near both blockers must succeed')
        for _, name in ipairs({ 'Blocker1', 'Blocker2' }) do
            local actorId = app:scriptActorId(bahamut.zone.ULDAH, name, 'PrivateAreaMasterPast', 3)
            local found = false
            for index = 1, #arrival.zoneInClientSends do
                local packet = arrival.zoneInClientSends[index]
                if packet.opcode == 0x016F and packet.sourceId == actorId then
                    assert(packet.payload[1] == 0 and packet.payload[2] == 0 and
                        packet.payload[3] == 0xC0 and packet.payload[4] == 0x40,
                        name .. ' must retain radius 6 through the quest overlay')
                    found = true
                end
            end

            assert(found, name .. ' must publish its push circle')
        end
    end)

    it('drives the full Flowers for All runthrough: opener -> Man0u1', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 184,
                mainSkill = 3,
                level = 1,
                quests = { { id = FLOWERS_FOR_ALL, phase = 5 } },
            })
        p.player:seedCharVar('Quest[110009]Prog', 5)
        local directorId = p:seedDirector('Quest/QuestDirectorMan0u001')
        p:seedContentArea(directorId)

        local mob1 = contentNpcActorId(184, 184000)
        local position = starterProfile.towns[starterProfile.townByZone[184]].position
        p:registerMob(
            {
                actorId = mob1,
                classId = 8,
                zoneId = 184,
                allegiance = 0,
                homeX = position.x,
                homeY = position.y,
                homeZ = position.z,
                roamRadius = 0.0,
                hp = 100,
                hpMax = 100,
            })

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerActive')

        p:driveSignal('playerActive')
        p:advanceTime(1.0)
        p:trigger(directorId, 'noticeEvent', 5)
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerAttack')

        p:engage(mob1):advanceActionTick(5000)
        assert(p.app:mobAIState(mob1) ~= 'Dead', 'tutorial precondition: the automatic swing must leave the goobbue alive')
        p:assertWaitSignal('tpOver1000')
        p:addTp(1000)
        p:assertWaitSignal('weaponskillUsed')

        p:driveSignal('weaponskillUsed')
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob1, 100)
        assert(p.app:mobAIState(mob1) == 'Dead',
            'the goobbue should die from the lethal hit, firing battleComplete')

        p:advanceTime(3.0)                      -- wait(3) render-settle -> win tail
        p:advanceTime(2.0)                      -- wait(2) -> kickEventContinue park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent020 park
        p.player:updateEvent(directorId, 5)     -- resume delegate -> nextPhase(10) + warp
        p:assertPhase(FLOWERS_FOR_ALL, 10)

        p:assertHasQuest(FLOWERS_FOR_ALL):assertNoQuest(MAN0U1)

        p:trigger(uldahOpeningExitActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEventMomodiStart')
        p:assertNoQuest(FLOWERS_FOR_ALL):assertHasQuest(MAN0U1)

        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(FLOWERS_FOR_ALL):assertHasQuest(MAN0U1):assertPhase(MAN0U1, 0)

        p:trigger(uldahMomodiActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p:assertPhase(MAN0U1, 0)

        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(MAN0U1):assertPhase(MAN0U1, 5)
        p:assertZone(175):assertPrivateAreaType(0)
        p:expectOpcode(0x012F)
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x012F then
                assert(packet.payload[0x31] == 0x03,
                    'the tutorial Notice Kick must stage its owner until the director is ready')
            end
        end
    end)

    it('retains the Man0u1 Notice event through tutorial Confirm at SEQ_005', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 175,
                quests = { { id = MAN0U1, phase = 5 } },
            })
        local directorId = p:seedDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the shared Notice director must be registered for Man0u1')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(packet.opcode ~= 0x0131, 'target clearing must retain the Notice event')
        end

        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventTu_001')
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(packet.opcode ~= 0x0131, 'Confirm must complete before EndEvent')
        end

        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertHasQuest(MAN0U1):assertPhase(MAN0U1, 5)
    end)

    it('preserves the Man0u1 phase-0 Notice introduction', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 175,
                quests = { { id = MAN0U1, phase = 0 } },
            })
        local directorId = p:seedDirector('AfterQuestWarpDirector')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000_1')
            :expectNoDelegatedEvent('processEventTu_001')
            :expectEnd()
        p:assertPhase(MAN0U1, 0)
    end)
end)

describe('Man0u0 exit trigger blocked push', function()
    local populaceEntity

    setup(function()
        dofile('scripts/globals/events.lua')
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        loadFixtureScript('scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua')
        populaceEntity = dofile('scripts/actor_templates/populace/PopulaceStandard.lua')
    end)

    it('bounces the player and plays the block dialogue when the tutorial is unfinished', function()
        local delegate = nil
        local warp = nil
        local endCount = 0
        local calls = {}

        local blockedQuest = { getQuestFlag = function() return false end }

        getWorldManager = function()
            return
            {
                movePlayerInZone = function(self, player, x, y, z, rot)
                    calls[#calls + 1] = 'bounce'
                    warp = { x = x, y = y, z = z, rot = rot }
                end,
            }
        end
        local flowersQuest = Quest.getByQuestId(110009)
        local flowersEnv = getfenv(flowersQuest.onEventStarted)
        flowersEnv.getWorldManager = getWorldManager
        flowersEnv.getStaticActor = function() return {} end
        local startTutorialMode = function()
            calls[#calls + 1] = 'startTutorialMode'
        end
        local endTutorialMode = function()
            calls[#calls + 1] = 'endTutorialMode'
        end
        local previousWidgets = flowersEnv.bahamut.widgets
        flowersEnv.bahamut.widgets =
        {
            startTutorial = startTutorialMode,
            endTutorial = endTutorialMode,
        }

        local player =
        {
            getQuest = function() return blockedQuest end,
            getZoneId = function() return bahamut.zone.ULDAH_184 end,
            getEventType = function() return 2 end,
            -- The tutorial widget rides sendUserData; the quest file's own
            -- startTutorialMode stub above is what the call log records.
            sendUserData = function() end,
            hasQuest = function(_self, id) return id == 110009 end,
            getCharVar = function() return 0 end,
            getEventResult = function() return nil end,
            runEventFunction = function(self, name, ...)
                calls[#calls + 1] = 'delegateEvent'
                delegate = { name = name, args = { ... } }
            end,
            endEvent = function()
                calls[#calls + 1] = 'endEvent'
                endCount = endCount + 1
            end,
        }

        local npc =
        {
            actorName = 'Exit_Trigger',
        }
        local co = coroutine.create(populaceEntity.onEventStarted)
        local ok, waitKind = coroutine.resume(co, player, npc)
        flowersEnv.bahamut.widgets = previousWidgets

        assert(ok, 'exit trigger onEventStarted should run to the delegate yield: ' .. tostring(waitKind))
        assert(delegate ~= nil, 'a blocked push should emit a delegateEvent')
        assert(delegate.name == 'delegateEvent',
            'the block dialogue should ride delegateEvent, got ' .. tostring(delegate.name))
        assert(delegate.args[3] == 'processTtrBlkNml001',
            'the blocked push should delegate processTtrBlkNml001, got '
            .. tostring(delegate.args[3]))
        assert(waitKind == '_WAIT_EVENT',
            'the blocked push should park on the delegate answer')
        assert(warp == nil, 'the bounce must not fire before the delegate answers')
        assert(#calls == 3
            and calls[1] == 'startTutorialMode'
            and calls[2] == 'endTutorialMode'
            and calls[3] == 'delegateEvent',
            'the block delegate must be preceded by startTutorialMode: ' .. table.concat(calls, ','))

        local ok2 = coroutine.resume(co)
        assert(ok2, 'exit trigger should resume after the delegate answer')
        assert(warp ~= nil, 'the blocked push should bounce the player via movePlayerInZone')
        assert(warp.x == -22.000 and warp.y == 196.000,
            'the bounce should target the strip re-entry point')
        assert(endCount == 1, 'the blocked push should end the event exactly once')
        assert(#calls == 5
            and calls[4] == 'bounce'
            and calls[5] == 'endEvent',
            'the delegate answer must bounce and endEvent after the delegated dialogue')
    end)
end)

describe('MSQ opener parity - Uldah (man0u0)', function()
    setup(function()
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        loadFixtureScript('scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua')
        loadFixtureScript('scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua')
    end)

    -- A quest that declares its phases reads flags by name through the handle
    -- surface, so a double that stands in for one carries the same methods.
    local function mkQuest(phase, flags)
        local recorded = {}
        return
        {
            _recorded = recorded,
            questId = bahamut.quest.mainScenario.FLOWERS_FOR_ALL,
            getPhase = function() return phase end,
            getQuestFlag = function(self, idx) return flags[idx] == true end,
            getFlag = bahamut.handleMethods.quest.getFlag,
            setFlag = bahamut.handleMethods.quest.setFlag,
            setENpc = function(self, classId, f) recorded[classId] = f end,
        }
    end

    -- A phase predicate written in the player form resolves its own owned quest,
    -- so the derivation hooks need an acting player rather than nil. This opener
    -- moves Prog and the journal phase together, so the seeded phase is the
    -- honest answer for a Prog read.
    local function actingPlayer(activeQuest)
        return
        {
            getQuest = function() return activeQuest end,
            getCharVar = function(_self, name)
                return name:match('Prog$') and activeQuest:getPhase() or 0
            end,
        }
    end

    local function markerSet(questDef, q)
        local out = {}
        for _, id in ipairs({ questDef.getJournalMarkers(actingPlayer(q), q) }) do
            out[id] = true
        end

        return out
    end

    local U_ASCILIA1 = 2  -- TalkedToAscilia (her opening talk)
    local U_MINITUT1 = 4  -- AsciliaLessonDone (her follow-up lesson)
    local U_MINITUT2 = 8  -- FarmhandLessonDone
    local U_MINITUT3 = 16 -- MistressLessonDone
    local U_TALK0 = 3     -- TalkedToYayatoki
    local U_MRKR_YAYATOKI = 11000901
    local U_MRKR_ASCILIA = 11000902
    local U_MRKR_FRETFUL = 11000903
    local U_MRKR_GIL = 11000904
    local U_MRKR_ADVGUILD = 11000906

    -- The opener emits the enum's markers, so these literals are what pins the
    -- enum to the client-locked ids.
    local function assertMarkerEnum()
        local marker = bahamut.journalMarker.flowersForAll
        assert(marker.YAYATOKI == U_MRKR_YAYATOKI and marker.ASCILIA == U_MRKR_ASCILIA and
            marker.FRETFUL_FARMHAND == U_MRKR_FRETFUL and
            marker.GIL_DIGGING_MISTRESS == U_MRKR_GIL and
            marker.ADV_GUILD == U_MRKR_ADVGUILD,
            'the journal marker enum must match the ids Flowers for All emits')
    end

    it('Ul\'dah journal markers walk the sequential mini-tutorial chain', function()
        assertMarkerEnum()
        local u = Quest.getByQuestId(bahamut.quest.mainScenario.FLOWERS_FOR_ALL)

        local m = markerSet(u, mkQuest(0, { [U_ASCILIA1] = true }))
        assert(m[U_MRKR_ASCILIA] and not m[U_MRKR_FRETFUL] and not m[U_MRKR_GIL],
            'only Ascilia after her first talk')

        m = markerSet(u, mkQuest(0, { [U_ASCILIA1] = true, [U_MINITUT1] = true }))
        assert(m[U_MRKR_FRETFUL] and not m[U_MRKR_ASCILIA] and not m[U_MRKR_GIL],
            'Fretful follows the Ascilia follow-up')

        m = markerSet(u, mkQuest(0, { [U_ASCILIA1] = true, [U_MINITUT1] = true, [U_MINITUT2] = true }))
        assert(m[U_MRKR_GIL] and not m[U_MRKR_FRETFUL], 'Gil-digging follows Fretful')

        m = markerSet(u, mkQuest(10, {}))
        assert(m[U_MRKR_YAYATOKI] and m[U_MRKR_ADVGUILD], 'SEQ_010 marks Yayatoki and the guild')
        m = markerSet(u, mkQuest(10, { [U_TALK0] = true }))
        assert(not m[U_MRKR_YAYATOKI] and m[U_MRKR_ADVGUILD], 'Yayatoki marker clears after his talk')
    end)

    it('Ul\'dah SEQ_000 gates Fretful / Gil-digging markers sequentially', function()
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon
        local u = Quest.getByQuestId(bahamut.quest.mainScenario.FLOWERS_FOR_ALL)

        local q = mkQuest(0, { [U_ASCILIA1] = true })
        u.onStateChange(actingPlayer(q), q)
        assert(q._recorded[enpc.FRETFUL_FARMHAND] == flag.NONE, 'Fretful dark before its step')
        assert(q._recorded[enpc.GIL_DIGGING_MISTRESS] == flag.NONE, 'Gil dark before its step')

        q = mkQuest(0, { [U_ASCILIA1] = true, [U_MINITUT1] = true })
        u.onStateChange(actingPlayer(q), q)
        assert(q._recorded[enpc.FRETFUL_FARMHAND] == flag.MAP, 'Fretful lights on its step')
        assert(q._recorded[enpc.GIL_DIGGING_MISTRESS] == flag.NONE, 'Gil still dark')
    end)
end)

describe('starter director walkthrough - Flowers_for_All (Uldah, Man0u0)', function()
    local msq_director = bahamut.test.msq.director
    local makeSandbox = msq_director.makeSandbox
    local loadDirector = msq_director.loadDirector
    local drive = msq_director.drive
    local assertSignalSequence = msq_director.assertSignalSequence
    local callsContain = msq_director.callsContain
    local callsMatch = msq_director.callsMatch

    describe('Flowers_for_All (Uldah, Man0u0)', function()
        it('DoW branch yields the 5-signal combat chain', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfWar = function() return true end
            local quest = loadDirector(
                'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive',
                    'playerAttack',
                    'tpOver1000',
                    'weaponskillUsed',
                    'battleComplete',
                }, 'Uldah Flowers_for_All DoW')
        end)

        it('DoM branch yields battleComplete only', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfMagic = function() return true end
            local quest = loadDirector(
                'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec, { 'battleComplete' },
                'Uldah Flowers_for_All DoM')
        end)

        for _, discipline in ipairs({ 'isDiscipleOfHand', 'isDiscipleOfLand' }) do
            it(discipline .. ' starters fight and get the action lesson', function()
                local env, rec, player, director = makeSandbox()
                player[discipline] = function() return true end
                local quest = loadDirector(
                    'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua', env)
                drive(quest, player, director)
                assertSignalSequence(rec, { 'playerActive', 'abilityUsed', 'battleComplete' },
                    'Uldah Flowers_for_All ' .. discipline)
                assert(callsContain(rec, 'nextPhase:10'),
                    'Uldah DoH/DoL should still reach nextPhase(10)')
            end)
        end

        it('ends with nextPhase(10), contentFinished, zone-change to 175', function()
            local env, rec, player, director = makeSandbox()
            -- The sandbox player has no HP model of its own; this test patches
            -- one on to reach the shared tutorial's end-of-duty HP restore.
            local hpSet
            player.getMaxHP = function() return 9999 end
            player.setHP = function(_self, hp) hpSet = hp end
            drive(loadDirector(
                    'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua', env),
                player, director)
            assert(hpSet == 9999,
                'Uldah should restore HP to max at the end of the opening duty')
            assert(callsContain(rec, 'nextPhase:10'),
                'Uldah should call quest:nextPhase(10)')
            assert(callsContain(rec, 'contentFinished'),
                'Uldah should call player:getZone():contentFinished()')
            assert(callsMatch(rec,
                    'changeZone:175:PrivateAreaMasterPast'),
                'Uldah should changeZone to zone 175 (PrivateAreaMasterPast)')
        end)
    end)
end)

describe('starter content instances - Uldah', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

    describe('onCreate spawn, party, and director wiring', function()
        local function makeInstanceSandbox()
            local rec =
            {
                spawns = {},          -- { id, contentArea, actor } in call order
                actorsById = {},      -- battle npc id -> actor handle
                spawnActorCalls = {}, -- contentArea:spawnActor args in call order
                partyAdds = {},       -- currentParty:addMember actorId values in order
                setMods = {},         -- starterPlayer:setMod { mod, val } in order
                storyAllies = {},     -- actors handed to bahamut.ally.applyStoryStats
                directorAdds = {},    -- director:addMember member refs in order
                startContentGroupCalls = 0,
            }

            local env = {}
            env._G = env
            for _, name in ipairs(
                {
                    'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                    'select', 'string', 'table', 'math', 'print',
                    'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                    'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
                }) do
                env[name] = _G[name]
            end

            local mockWorldManager = {}
            mockWorldManager.spawnBattleNpcById = function(id, contentArea)
                local actor = { actorId = id }
                rec.spawns[#rec.spawns + 1] = { id = id, contentArea = contentArea, actor = actor }
                rec.actorsById[id] = actor
                return actor
            end

            local mockContentArea = { runId = 1 }
            -- The two trailing arguments are optional: an idle animation and a
            -- custom display name the spawn packet carries instead of the
            -- class row's own name.
            mockContentArea.spawnActor = function(_self, classId, name, x, y, z, rot, animationId, displayName)
                local actor = { actorId = classId, name = name }
                rec.spawnActorCalls[#rec.spawnActorCalls + 1] =
                {
                    classId = classId,
                    name = name,
                    x = x,
                    y = y,
                    z = z,
                    rot = rot,
                    animationId = animationId,
                    displayName = displayName,
                }
                return actor
            end

            local mockParty = {}
            mockParty.addMember = function(_self, actorId)
                rec.partyAdds[#rec.partyAdds + 1] = actorId
            end

            local starterPlayer = { currentParty = mockParty, actorId = 0x100 }
            starterPlayer.setMod = function(_self, mod, val)
                rec.setMods[#rec.setMods + 1] = { mod = mod, val = val }
            end
            -- The Path companion the naming duty spawns is the preset the
            -- client picked, standing under the stored nickname.
            rec.companion = { actorClassId = 1070005, nickname = '???' }
            starterPlayer.getSNpcActorClassId = function() return rec.companion.actorClassId end
            starterPlayer.getSNpcNickname = function() return rec.companion.nickname end

            local mockDirector = {}
            mockDirector.addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end
            mockDirector.startContentGroup = function(_self)
                rec.startContentGroupCalls = rec.startContentGroupCalls + 1
            end

            env.bahamut =
            {
                modifier = { MINIMUM_HP_LOCK = 114 },
                messageType = bahamut.messageType,
                gameMessage = bahamut.gameMessage,
                battleNpcSpawn = bahamut.battleNpcSpawn,
                ally = { applyStoryStats = function(actor) rec.storyAllies[#rec.storyAllies + 1] = actor end },
            }
            env.getWorldManager = function() return mockWorldManager end

            return env, rec, starterPlayer, mockContentArea, mockDirector
        end

        local function loadContentObject(path, env)
            local chunk, err = loadfile(path)
            assert(chunk, 'failed to loadfile ' .. path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local contentObject = chunk()
            assert(type(contentObject) == 'table',
                path .. ' should return a content table, got ' .. type(contentObject))
            assert(type(contentObject.onCreate) == 'function',
                path .. ' should expose onCreate, got ' .. type(contentObject.onCreate))
            return contentObject
        end

        describe('Uldah (SimpleContent30079)', function()
            it('spawns the goobbue fight, parties the allies, and starts the content group', function()
                local env, rec, starterPlayer, contentArea, director = makeInstanceSandbox()
                local contentObject = loadContentObject(
                    'scripts/instances/quests/Uldah/Flowers_for_All.lua', env)

                contentObject.onCreate(starterPlayer, contentArea, director)

                local spawnIds = {}
                for i, spawn in ipairs(rec.spawns) do spawnIds[i] = spawn.id end

                assert(#spawnIds == 3
                    and spawnIds[1] == 184001 and spawnIds[2] == 184002
                    and spawnIds[3] == 184000,
                    'Uldah should spawn its zone-qualified Thancred, Niellefresne, then mob1 rows'
                    .. ' in that order, got ' .. table.concat(spawnIds, ','))

                assert(#rec.partyAdds == 2
                    and rec.partyAdds[1] == rec.actorsById[184002].actorId
                    and rec.partyAdds[2] == rec.actorsById[184001].actorId,
                    'Uldah should party-add niellefresne then thancred')

                assert(#rec.setMods == 1
                    and rec.setMods[1].mod == 114 and rec.setMods[1].val == 1,
                    'Uldah should set MINIMUM_HP_LOCK to 1')

                assert(#rec.storyAllies == 2,
                    'both story allies should get the shared ally stat rules, got ' .. #rec.storyAllies)

                assert(#rec.spawnActorCalls == 0,
                    'Uldah ships no arena stopper prop; an armed stopper outlives'
                    .. ' teardown and crashes the 1.23b client after the warp')

                local expectedDirectorAdds =
                {
                    starterPlayer,
                    director,
                    rec.actorsById[184002],
                    rec.actorsById[184001],
                    rec.actorsById[184000],
                }
                assert(#rec.directorAdds == #expectedDirectorAdds,
                    'Uldah director roster should have ' .. #expectedDirectorAdds
                    .. ' members, got ' .. #rec.directorAdds)
                for i, expected in ipairs(expectedDirectorAdds) do
                    assert(rec.directorAdds[i] == expected,
                        'Uldah director roster member #' .. i .. ' mismatch')
                end

                assert(rec.startContentGroupCalls == 1,
                    'Uldah should call director:startContentGroup exactly once')
            end)
        end)

        describe('Merchants Ward (SimpleContent30080)', function()
            it('stands the chosen Path companion up under its stored nickname', function()
                local env, rec, starterPlayer, contentArea, director = makeInstanceSandbox()
                local contentObject = loadContentObject(
                    'scripts/instances/quests/Merchants_Ward/Fade_to_White.lua', env)

                contentObject.onCreate(starterPlayer, contentArea, director)

                assert(#rec.spawnActorCalls == 1,
                    'the naming scene spawns one actor, got ' .. #rec.spawnActorCalls)
                local companion = rec.spawnActorCalls[1]
                assert(companion.classId == rec.companion.actorClassId,
                    'the companion spawns as the preset class id the client chose, got '
                    .. tostring(companion.classId))
                assert(companion.name == 'Path_Companion',
                    'the naming section routes this spawn by its unique id')
                assert(companion.x == -203.470 and companion.y == 0.000
                    and companion.z == -159.578 and companion.rot == 1.552,
                    'the companion stands at the naming scene mark')
                assert(companion.displayName == rec.companion.nickname,
                    'the companion carries its stored nickname as the display name, got '
                    .. tostring(companion.displayName))

                assert(#rec.directorAdds == 3,
                    'the naming roster should hold the player, the director and the companion, got '
                    .. #rec.directorAdds)
                assert(rec.directorAdds[1] == starterPlayer and rec.directorAdds[2] == director,
                    'the naming roster opens with the player and the director')
                assert(rec.directorAdds[3].name == 'Path_Companion',
                    'the naming roster closes with the companion the scene spawned')

                assert(rec.startContentGroupCalls == 1,
                    'the naming scene should call director:startContentGroup exactly once')
            end)

            it('reports the name to the director waiter once and again every five seconds', function()
                local env, rec, starterPlayer, contentArea, director = makeInstanceSandbox()

                rec.flags = {}
                rec.signals = {}
                env.Quest =
                {
                    getByQuestId = function()
                        return
                        {
                            getFlag = function(_self, _subject, flag)
                                return rec.flags and rec.flags[flag] == true
                            end,
                        }
                    end,
                }
                env.sendSignal = function(signal) rec.signals[#rec.signals + 1] = signal end
                env.bahamut.quest =
                { mainScenario = { FADE_TO_WHITE = bahamut.quest.mainScenario.FADE_TO_WHITE } }
                starterPlayer.getQuest = function()
                    return { questId = bahamut.quest.mainScenario.FADE_TO_WHITE }
                end

                local contentObject = loadContentObject(
                    'scripts/instances/quests/Merchants_Ward/Fade_to_White.lua', env)
                contentObject.onCreate(starterPlayer, contentArea, director)

                for _ = 1, 3 do
                    contentObject.onUpdate(starterPlayer, contentArea)
                end

                assert(#rec.signals == 0,
                    'no signal fires while the naming flag is still false')

                rec.flags.CompanionNamed = true

                contentObject.onUpdate(starterPlayer, contentArea)
                assert(#rec.signals == 1 and rec.signals[1] == 'companionNamed',
                    'the first true tick reports the name to the director waiter')

                for _ = 1, 4 do
                    contentObject.onUpdate(starterPlayer, contentArea)
                end

                assert(#rec.signals == 1,
                    'the resend has not reached five seconds since naming yet, signals: '
                    .. #rec.signals)

                contentObject.onUpdate(starterPlayer, contentArea)
                assert(#rec.signals == 2,
                    'the fifth tick after naming resends the signal')

                for _ = 1, 5 do
                    contentObject.onUpdate(starterPlayer, contentArea)
                end

                assert(#rec.signals == 3,
                    'the tenth tick after naming resends the signal again')
            end)
        end)
    end)

    describe('quest-script content-area handoff', function()
        setup(function()
            dofile('scripts/globals/events.lua')
            dofile('scripts/enum/quest.lua')
            dofile('scripts/enum/quest_icon.lua')
            dofile('scripts/enum/enpc_class.lua')
            dofile('scripts/enum/journal_marker.lua')
        end)

        it('Uldah push-gate creates man0u01/SimpleContent30079 and warps to -24.34,192,34.22,0.78:16', function()
            -- The content-area declaration lives in the director companion, so
            -- load the pair the way production does.
            local path = 'scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua'
            local quest = loadFixtureScript(path)
            local warp = nil
            local function fixtureWorldManager()
                return
                {
                    changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                        warp = { x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                    end,
                }
            end
            getWorldManager = fixtureWorldManager
            -- The quest pair loads in the fixture loader's environment, so the
            -- engine helpers have to be planted there rather than beside this spec.
            getfenv(quest.onEventStarted).getWorldManager = fixtureWorldManager
            local createArgs, director = nil, { startDirector = function() end }
            local contentArea = { getContentDirector = function() return director end }
            local zone =
            {
                createContentArea = function(_self, _player, basePath, contentArg, contentName, directorPath)
                    createArgs =
                    {
                        basePath = basePath,
                        contentArg = contentArg,
                        contentName = contentName,
                        directorPath = directorPath,
                    }
                    return contentArea
                end,
            }
            local transitionSpec
            local questMock =
            {
                questId = 110009,
                clearQuestData = function() end,
                getPhase = function() return 0 end,
                getQuestFlag = function() return true end,
                getFlag = bahamut.handleMethods.quest.getFlag,
                setFlag = bahamut.handleMethods.quest.setFlag,
                updateENpcs = function() end,
                transition = function(_self, spec)
                    transitionSpec = spec
                    return 'applied'
                end,
            }
            local player =
            {
                endEvent = function() end,
                getZone = function() return zone end,
                getCharVar = function(_self, name)
                    return name:match('Prog$') and 0 or 0
                end,
                getZoneId = function() return bahamut.zone.ULDAH_184 end,
                hasQuest = function(_self, id) return id == 110009 end,
                getQuest = function(_self, id) return id == 110009 and questMock or nil end,
                getEventResult = function() return nil end,
                kickEvent = function() end,
                setLoginDirector = function() end,
            }
            local npc =
            {
                actorName = 'Exit_Trigger',
                getActorClassId = function() return bahamut.enpcClass.ULDAH_EXIT_TRIGGER end,
            }

            -- The finished door's push itself enters the instance: a push slice
            -- has no valid Prog transition slot, so the handoff is silent.
            local outcome = bahamut.questDispatch.tryRouteEvent(
                player, npc, npc.actorName)
            assert(outcome, 'the Exit_Trigger push should route')
            assert(transitionSpec == nil,
                'the silent handoff must not apply a quest transition')

            assert(createArgs ~= nil, 'Uldah should call createContentArea')
            assert(createArgs.basePath == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                and createArgs.contentArg == 'man0u01'
                and createArgs.contentName == 'SimpleContent30079'
                and createArgs.directorPath == 'Quest/QuestDirectorMan0u001',
                'Uldah createContentArea args should be man0u01/SimpleContent30079/QuestDirectorMan0u001')

            assert(warp ~= nil, 'Uldah should call changeZoneContent')
            assert(warp.x == -24.340 and warp.y == 192.000 and warp.z == 34.220
                and warp.rot == 0.780 and warp.spawnType == 16,
                'Uldah entry position should be -24.34,192,34.22,0.78 with spawnType 16')
        end)
    end)
end)

describe('MSQ chain-quest dispatched beats - Uldah (man0u1)', function()
    local msq_entity = bahamut.test.msq.entity
    local makeSandbox = msq_entity.makeSandbox
    local loadEntity = msq_entity.loadEntity
    local drive = msq_entity.drive
    local callsMatch = msq_entity.callsMatch

    local CHAIN =
    {
        {
            path = 'scripts/quests/main_scenario/Uldah/02_Court_in_the_Sands.lua',
            -- Man0u1's onEventStarted is phase-gated (it multiplexes the
            -- coliseum and escort directors, see the file's own comment on
            -- quest.onEventStarted); SEQ_015 drives the coliseum arm, whose
            -- resume guard requires the phase to still read SEQ_015.
            phase = 15,
            advance = 'transition:coliseum:complete',
        },
    }

    for _, c in ipairs(CHAIN) do
        it(c.path .. ' fires onEventStarted and its advance sticks', function()
            local env, rec, player, actor = makeSandbox()
            rec.phase = c.phase
            rec.prog = c.phase
            drive(loadEntity(c.path, env), player, actor)
            assert(callsMatch(rec, c.advance),
                'beat should record ' .. c.advance .. '; calls: '
                .. table.concat(rec.calls, ','))
        end)
    end
end)

describe('MSQ chain quest entities - Uldah', function()
    setup(function()
        dofile('scripts/enum/quest.lua')
    end)

    local CHAIN =
    {
        {
            path = 'scripts/quests/main_scenario/Uldah/02_Court_in_the_Sands.lua',
            name = 'COURT_IN_THE_SANDS',
            director = 'Quest/QuestDirectorMan0u101',
            escortDirector = 'Quest/QuestDirectorMan0u102',
        },
    }

    local function loadChain(path)
        local quest = loadFixtureScript(path)
        assert(type(quest) == 'table', path .. ' should return a quest table')
        return quest
    end

    for _, c in ipairs(CHAIN) do
        it(c.path .. ' registers under both of its director classes', function()
            local id = bahamut.quest._byName[c.name]
            assert(id ~= nil,
                'enum bahamut.quest.' .. c.name .. ' should be defined')

            local quest = loadChain(c.path)
            assert(quest.questId == id,
                'entity questId should be ' .. tostring(id)
                .. ', got ' .. tostring(quest.questId))
            assert(rawequal(Quest.getByQuestId(id), quest),
                'entity should register under getByQuestId(' .. tostring(id) .. ')')
            assert(quest.directorClassPath == c.director,
                'directorClassPath should be ' .. tostring(c.director)
                .. ', got ' .. tostring(quest.directorClassPath))
            -- The escort runs its own director class, aliased onto the same
            -- definition by the director companion.
            assert(rawequal(bahamut.director._byClassPath[c.escortDirector], quest),
                'the escort director class should resolve to the same definition')
        end)
    end
end)

describe('MSQ opener -> chain quest hand-off - Uldah', function()
    it('Uldah exit replaces Flowers for All (110009) with Man0u1 (110010)', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 175,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 3,
                quests = { { id = 110009, phase = 10 } },
            })
        p.player:seedCharVar('Quest[110009]Prog', 10)
        p:trigger(0xA0FC0003, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEventMomodiStart')
        p:assertNoQuest(110009):assertHasQuest(110010)
        p:advanceEvent():expectSucceeded()
        p:assertZone(175):assertPrivateAreaType(4)
    end)
end)

-- Man0u1 walkthrough coverage uses real dispatch with a focused fixture.
describe('Man0u1 Court in the Sands walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local SEQ_000, SEQ_005, SEQ_010, SEQ_012, SEQ_015 = 0, 5, 10, 12, 15
    local SEQ_045, SEQ_050, SEQ_057, SEQ_058 = 45, 50, 57, 58
    local SEQ_060, SEQ_065, SEQ_070, SEQ_080, SEQ_085 = 60, 65, 70, 80, 85
    local SEQ_090, SEQ_095, SEQ_100, SEQ_105, SEQ_110 = 90, 95, 100, 105, 110

    local CNTR_GOLDSMITH, CNTR_GLADIATOR = 0, 1
    local CNTR_TEACH_STEP, CNTR_MANIC_CALM = 2, 3
    local FLAG_MADDENED_CALMED = 1
    local FLAG_STAGE_PAID = 2

    local itemVelodynaCosmos = 11000089
    local itemColiseumPass = 11000126

    local enpc
    local quest

    setup(function()
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        dofile('scripts/enum/message_type.lua')
        enpc = bahamut.enpcClass
        bahamut.questReward = bahamut.questReward or {}
        -- loadFixtureScript picks up the director companion the way production's
        -- sorted loader does.
        quest = loadFixtureScript('scripts/quests/main_scenario/Uldah/02_Court_in_the_Sands.lua')
    end)

    -- Covers every handle operation the quest and its companion call. Returns
    -- the mock, its call recorder, and the raw state table (assertions read
    -- state directly rather than re-deriving phase/counters from the log).
    local function mkQuest(init)
        init = init or {}
        local state =
        {
            phase = init.phase or 0,
            counters = init.counters or {},
            flags = init.flags or {},
            npcLsFrom = init.npcLsFrom or 0,
            milestones = init.milestones or {},
        }
        local rec = { calls = {}, state = state }
        local q = { questId = COURT_IN_THE_SANDS }
        q.getPhase = function() return state.phase end
        q.nextPhase = function(_self, p)
            state.phase = p
            table.insert(rec.calls, 'nextPhase:' .. tostring(p))
        end
        q.getCounter = function(_self, i) return state.counters[i] or 0 end
        q.setCounter = function(_self, i, v)
            state.counters[i] = v
            table.insert(rec.calls, 'setCounter:' .. i .. ':' .. tostring(v))
        end
        q.incrementCounter = function(_self, i, delta)
            state.counters[i] = (state.counters[i] or 0) + (delta or 1)
            table.insert(rec.calls, 'incrementCounter:' .. i)
        end
        q.transition = function(_self, spec)
            -- The resolver checks the milestone marker before the prog
            -- precondition; keep that order.
            if state.milestones[spec.milestone] then
                return 'alreadyApplied'
            end

            local prog = spec.prog or {}
            if prog.from ~= nil and state.phase ~= prog.from then
                return 'preconditionFailed'
            end

            if prog.to ~= nil then
                state.phase = prog.to
            end

            local counters = spec.journal and spec.journal.counters
            if counters then
                for i, value in pairs(counters) do
                    state.counters[i] = value
                end
            end

            state.milestones[spec.milestone] = true
            table.insert(rec.calls, 'transition:' .. tostring(spec.milestone))
            return 'applied'
        end
        q.getQuestFlag = function(_self, i) return state.flags[i] == true end
        q.setQuestFlag = function(_self, i, v)
            state.flags[i] = v
            table.insert(rec.calls, 'setQuestFlag:' .. i .. ':' .. tostring(v))
        end
        -- Named-flag resolution belongs to the real handle surface.
        q.getFlag = bahamut.handleMethods.quest.getFlag
        q.setFlag = bahamut.handleMethods.quest.setFlag
        q.saveData = function() end
        q.getNpcLsFrom = function() return state.npcLsFrom end
        q.newNpcLsMsg = function(_self, from)
            state.npcLsFrom = from
            table.insert(rec.calls, 'newNpcLsMsg:' .. tostring(from))
        end
        q.readNpcLsMsg = function(_self)
            table.insert(rec.calls, 'readNpcLsMsg')
        end
        q.endOfNpcLsMsgs = function(_self)
            state.npcLsFrom = 0
            table.insert(rec.calls, 'endOfNpcLsMsgs')
        end
        q.setENpc = function(_self, classId, f, _talk, emote, push)
            table.insert(rec.calls, 'setENpc:' .. tostring(classId) .. ':' .. tostring(f))
            -- Push and emote arming are recorded separately so existing setENpc
            -- assertions keep their two-field shape.
            if push == true then
                table.insert(rec.calls, 'setENpcPush:' .. tostring(classId))
            end

            if emote == true then
                table.insert(rec.calls, 'setENpcEmote:' .. tostring(classId))
            end
        end
        q.updateENpcs = function(_self)
            table.insert(rec.calls, 'updateENpcs')
        end
        return q, rec, state
    end

    -- Quest-hook player tables have no flat positionX/Y/Z/rotation fields
    -- getPos() is the real read surface (src/map/lua/lua_host_runtime.cpp
    -- MakePlayerArgument, NumberIndex 0..4 = x,y,z,rotation,zoneId). A spec
    -- that fabricated the flat fields would mask a script that reads them.
    local function mkPlayer(rec, q, zoneId)
        local p = {}
        local charVars = {}
        p.getID = function() return 0x5d0 end
        p.getPos = function() return { [0] = 1.0, [1] = 2.0, [2] = 3.0, [3] = 0.5, [4] = 209 } end
        p.getQuest = function(_self, _id) return q end
        p.hasQuest = function(_self, id) return id == COURT_IN_THE_SANDS end
        -- Prog is the section routing source; a written prog overrides the
        -- journal-phase fallback so a prog-moving route reads its own write.
        p.getCharVar = function(_self, name)
            if charVars[name] ~= nil then
                return charVars[name]
            end

            return name:match('Prog$') and q:getPhase() or 0
        end
        p.setCharVar = function(_self, name, value)
            charVars[name] = value
            table.insert(rec.calls, 'setCharVar:' .. tostring(name) .. ':' .. tostring(value))
        end
        p.getZoneId = function() return zoneId or bahamut.zone.ULDAH end
        p.getEventType = function() return 1 end
        p.getEventName = function() return nil end
        p.getEventResult = function() return nil end
        p.runEventFunction = function() return true end
        p.endEvent = function() table.insert(rec.calls, 'endEvent') end
        p.sendUserData = function(_self, operation, _a, _b, textId)
            table.insert(rec.calls, 'sendUserData:' .. tostring(operation)
                .. (textId ~= nil and (':' .. tostring(textId)) or ''))
        end
        p.sendGameMessage = function(_self, _owner, id, _logType, param)
            table.insert(rec.calls, 'sendGameMessage:' .. tostring(id)
                .. (param ~= nil and (':' .. tostring(param)) or ''))
        end
        p.sendGameMessageLocalizedDisplayName = function(_self, _owner, id)
            table.insert(rec.calls, 'sendGameMessageLocalizedDisplayName:' .. tostring(id))
        end
        p.doEmote = function(_self, _npcId, emoteId)
            table.insert(rec.calls, 'doEmote:' .. tostring(emoteId))
        end
        p.completeQuest = function(_self, _q)
            table.insert(rec.calls, 'completeQuest')
        end
        local mockDirector = { startDirector = function() end }
        local mockContentArea = { getContentDirector = function() return mockDirector end }
        local function createContentArea(_self, _player, _basePath, _contentArg, contentName, directorPath, _zoneId)
            table.insert(rec.calls, 'createContentArea:' .. tostring(contentName) .. ':' .. tostring(directorPath))
            return mockContentArea
        end
        local mockZone =
        {
            contentFinished = function() table.insert(rec.calls, 'contentFinished') end,
            createContentArea = createContentArea,
            createDirector = function(_self, classPath, eventless)
                assert(classPath == 'AfterQuestWarpDirector' and eventless == false)
                table.insert(rec.calls, 'createNoticeDirector')
                return mockDirector
            end,
        }
        p.getZone = function() return mockZone end
        p.currentArea =
        {
            createContentArea = createContentArea,
        }
        p.addDirector = function() end
        p.kickEvent = function(_self, director, trigger, staged)
            if trigger == 'noticeEvent' then
                assert(director == mockDirector and staged == true,
                    'the fresh post-warp Notice must stage its director target')
            end

            table.insert(rec.calls, 'kickEvent')
        end
        p.setLoginDirector = function() table.insert(rec.calls, 'setLoginDirector') end
        return p
    end

    local function mkNpc(name, classId)
        return
        {
            actorName = name,
            getActorClassId = function() return classId or 0 end,
        }
    end

    local msq_entity = bahamut.test.msq.entity
    local callsContain = msq_entity.callsContain
    local callsMatch = msq_entity.callsMatch

    local function callsCount(rec, needle)
        local n = 0
        for _, c in ipairs(rec.calls) do
            if c == needle then n = n + 1 end
        end

        return n
    end

    -- The dispatch performs its actions in the framework's own environment, so
    -- these stubs have to land on the real global table; the originals are put
    -- back at teardown or a later spec inherits a non-yielding host.
    local hostGlobals =
    {
        'callClientFunction',
        'getWorldManager',
        'getWorldMaster',
        'wait',
        'waitForSignal',
        'kickEventContinue',
    }
    local savedHostGlobals = {}

    local function captureHostGlobals()
        if next(savedHostGlobals) ~= nil then
            return
        end

        for _, name in ipairs(hostGlobals) do
            savedHostGlobals[name] = { value = _G[name] }
        end
    end

    teardown(function()
        for name, saved in pairs(savedHostGlobals) do
            _G[name] = saved.value
        end

        savedHostGlobals = {}
    end)

    -- Plain (non-coroutine) host stubs. The dispatch-routed hooks do not
    -- suspend, so callClientFunction answers synchronously (the msq_sandbox
    -- handoff module's shape). delegateReturns maps a delegated event-function
    -- name to the scripted client answer.
    local function installPlainGlobals(rec, delegateReturns)
        captureHostGlobals()
        local function plainCallClientFunction(_player, fname, _p, _quest, eventFn, ...)
            local label = tostring(fname)
            if fname == 'delegateEvent' and eventFn then
                label = label .. ':' .. tostring(eventFn)
            end

            table.insert(rec.calls, 'callClientFunction:' .. label)
            if eventFn and delegateReturns then
                return delegateReturns[eventFn]
            end

            return nil
        end
        callClientFunction = plainCallClientFunction
        _G.callClientFunction = plainCallClientFunction
        -- onEventStarted is always the quest file's own closure (onNpcLS is a
        -- framework-synthesized hook derived from quest.npcLsFlow and shares
        -- quest_dispatch.lua's environment instead), so its fenv is the
        -- reliable handle on the quest file's own per-load environment.
        local questEnv = getfenv(quest.onEventStarted)
        questEnv.callClientFunction = plainCallClientFunction
        local function plainWorldManager()
            return
            {
                -- level/spawnType/coords ride along so a pattern can pin the
                -- exact PA level (multiple flows share zone 209/170 across
                -- different PrivateAreaMasterPast levels); shorter existing
                -- patterns ('changeZone:209:PrivateAreaMasterPast') still
                -- match as a substring.
                changeZone = function(_self, _player, area, level, spawnType, x, y, z, rot, zoneId)
                    table.insert(rec.calls, 'changeZone:' .. tostring(zoneId) .. ':' .. tostring(area)
                        .. ':' .. tostring(level) .. ':' .. tostring(spawnType)
                        .. ':' .. tostring(x) .. ':' .. tostring(y) .. ':' .. tostring(z) .. ':' .. tostring(rot))
                end,
                changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                    table.insert(rec.calls, 'changeZoneContent:' .. tostring(x) .. ':' .. tostring(y)
                        .. ':' .. tostring(z) .. ':' .. tostring(rot) .. ':' .. tostring(spawnType))
                end,
            }
        end
        getWorldManager = plainWorldManager
        _G.getWorldManager = plainWorldManager
        questEnv.getWorldManager = plainWorldManager
        local function plainWorldMaster() return { actorId = 1000 } end
        getWorldMaster = plainWorldMaster
        _G.getWorldMaster = plainWorldMaster
        questEnv.getWorldMaster = plainWorldMaster
        local function plainWait(seconds) table.insert(rec.calls, 'wait:' .. tostring(seconds)) end
        wait = plainWait
        questEnv.wait = plainWait
    end

    -- Coroutine-yielding variant for the companion's onEventStarted, which
    -- truly suspends across waitForSignal/wait/kickEventContinue.
    local function installEventStartedGlobals(rec)
        captureHostGlobals()
        local questEnv = getfenv(quest.onEventStarted)
        local function eventWaitForSignal(signal)
            table.insert(rec.calls, 'waitForSignal:' .. tostring(signal))
            return coroutine.yield('_WAIT_SIGNAL', signal)
        end
        local function eventWait(seconds)
            table.insert(rec.calls, 'wait:' .. tostring(seconds))
            return coroutine.yield('_WAIT_TIME', seconds)
        end
        local function eventCallClientFunction(_player, fname, _p, _quest, eventFn)
            local label = tostring(fname)
            if fname == 'delegateEvent' and eventFn then
                label = label .. ':' .. tostring(eventFn)
            end

            table.insert(rec.calls, 'callClientFunction:' .. label)
            return coroutine.yield('_WAIT_EVENT')
        end
        waitForSignal = eventWaitForSignal
        questEnv.waitForSignal = eventWaitForSignal
        wait = eventWait
        questEnv.wait = eventWait
        callClientFunction = eventCallClientFunction
        _G.callClientFunction = eventCallClientFunction
        questEnv.callClientFunction = eventCallClientFunction
        local function eventKickEventContinue(_player, _actor, trigger)
            table.insert(rec.calls, 'kickEventContinue:' .. tostring(trigger))
            return coroutine.yield('_WAIT_EVENT')
        end
        kickEventContinue = eventKickEventContinue
        questEnv.kickEventContinue = eventKickEventContinue
        local function eventWorldManager()
            return
            {
                changeZone = function(_self, _player, area, level, spawnType, x, y, z, rot, zoneId)
                    table.insert(rec.calls, 'changeZone:' .. tostring(zoneId) .. ':' .. tostring(area)
                        .. ':' .. tostring(level) .. ':' .. tostring(spawnType)
                        .. ':' .. tostring(x) .. ':' .. tostring(y) .. ':' .. tostring(z) .. ':' .. tostring(rot))
                end,
            }
        end
        getWorldManager = eventWorldManager
        _G.getWorldManager = eventWorldManager
        questEnv.getWorldManager = eventWorldManager
        local function eventWorldMaster() return { actorId = 1000 } end
        getWorldMaster = eventWorldMaster
        _G.getWorldMaster = eventWorldMaster
        questEnv.getWorldMaster = eventWorldMaster
    end

    -- Drains a suspended onEventStarted coroutine to completion; the
    -- "driveSignal" resume never carries a payload the quest script reads.
    local function drainEventStarted(co)
        while coroutine.status(co) == 'suspended' do
            local ok, err = coroutine.resume(co)
            assert(ok, 'onEventStarted resume failed: ' .. tostring(err))
        end
    end

    -- One dispatch pass over a live route: the zone script's event start, then
    -- the completion. A section whose start yields (any quest:progressEvent
    -- push) never reaches onEventUpdate live, so its answer arrives on the
    -- coroutine-complete key - pass finishKey = 'coroutineComplete' to drive
    -- that surface; the default drives the client-finish key.
    local function route(rec, player, npc, eventType, emoteName, eventResult, finishKey)
        local before = #rec.calls
        player.getEventType = function() return eventType or 1 end
        player.getEventResult = function() return eventResult end
        if emoteName ~= nil then
            player.getEventName = function() return emoteName end
        end

        local routed = bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName)
        local delegated
        for index = before + 1, #rec.calls do
            local prefix = 'callClientFunction:delegateEvent:'
            if rec.calls[index]:find(prefix, 1, true) == 1 then
                delegated = rec.calls[index]:sub(#prefix + 1)
            end
        end

        if routed and delegated ~= nil then
            player.getEventName = function() return delegated end
            if finishKey == 'coroutineComplete' then
                bahamut.questDispatch.tryRouteCoroutineComplete(player, npc, npc.actorName, delegated)
            else
                bahamut.questDispatch.tryRouteEventFinish(player, npc, npc.actorName, delegated)
            end
        end

        return routed, delegated
    end

    local function derive(phase, counters, flags)
        local q, rec = mkQuest({ phase = phase, counters = counters, flags = flags })
        local player = mkPlayer(rec, q)
        quest.onStateChange(player, q)
        return rec, q
    end

    it('SEQ_000 Momodi talk grants the pending pearl call and advances to SEQ_005', function()
        local q, rec, state = mkQuest({ phase = SEQ_000 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local routed, delegated = route(rec, player, mkNpc('Momodi'))

        assert(routed and delegated == 'processEvent010',
            'the SEQ_000 Momodi talk should delegate processEvent010, got ' .. tostring(delegated))
        assert(callsContain(rec, 'newNpcLsMsg:1'),
            'the SEQ_000 Momodi talk should grant the pending pearl call')
        assert(state.phase == SEQ_005,
            'the SEQ_000 Momodi talk should advance to SEQ_005, got ' .. tostring(state.phase))
        assert(callsMatch(rec, 'changeZone:175:nil:0:15:1:2:3:0.5'),
            'the beat should reload the public guild in place, calls: ' .. table.concat(rec.calls, ','))
        local ending, kicking, warping
        for index, call in ipairs(rec.calls) do
            if call == 'endEvent' and ending == nil then ending = index end

            if call == 'kickEvent' then kicking = index end

            if call:find('changeZone:', 1, true) == 1 then warping = index end
        end

        assert(ending and kicking and warping and ending < kicking and kicking < warping,
            'the talk must end before Notice staging, which must precede the warp')
    end)

    it('does not re-grant the pearl on a second SEQ_000 talk (npcLsFrom guard)', function()
        local q, rec = mkQuest({ phase = SEQ_000, npcLsFrom = 1 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        route(rec, player, mkNpc('Man0u1_Momodi'))

        assert(not callsContain(rec, 'newNpcLsMsg:1'),
            'a client that already has a pending pearl call must not get a second one')
    end)

    it('onNpcLS delivers text 320 without advancing at SEQ_005/010/012', function()
        for _, phase in ipairs({ SEQ_005, SEQ_010, SEQ_012 }) do
            local q, rec, state = mkQuest({ phase = phase, npcLsFrom = 1 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)

            quest.onNpcLS(player, q, 1, 1)

            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                    bahamut.questText.courtInTheSands.CAMP_BLACK_BRUSH_DIRECTIONS),
                'phase ' .. phase .. ' should deliver text 320')
            assert(state.phase == phase,
                'phase ' .. phase .. ' must not advance, got ' .. tostring(state.phase))
            assert(callsContain(rec, 'sendUserData:7') == (phase == SEQ_005),
                'only the first linkpearl read must end its tutorial mode')
            if phase == SEQ_005 then
                assert(callsContain(rec, 'sendUserData:2:' .. bahamut.uiText.NPC_LINKPEARL_SUCCESS))
                assert(callsContain(rec, 'sendUserData:5'))
            end
        end
    end)

    describe('AetheryteParent COURT_IN_THE_SANDS arm (SEQ_005 -> SEQ_010)', function()
        local aetheryteEntity

        setup(function()
            dofile('scripts/globals/guildleve.lua')
            dofile('scripts/globals/aetheryte.lua')
            aetheryteEntity = dofile('scripts/actor_templates/object/aetheryte/AetheryteParent.lua')
        end)

        -- Prog is tracked apart from the journal phase here on purpose: the
        -- arm must move both, and a lockstep mock would mask a journal-only
        -- advance.
        local function drive(npcLsFrom)
            local q, rec, state = mkQuest({ phase = SEQ_005, npcLsFrom = npcLsFrom })
            state.prog = SEQ_005
            local journalTransition = q.transition
            q.transition = function(self, spec)
                if spec.prog ~= nil and spec.prog.from ~= nil and
                    spec.prog.from ~= state.prog then
                    return 'preconditionFailed'
                end

                local result = journalTransition(self, spec)
                if result == 'applied' and spec.prog ~= nil and spec.prog.to ~= nil then
                    state.prog = spec.prog.to
                end

                return result
            end
            local player =
            {
                hasAetheryteNodeUnlocked = function() return true end,
                unlockAetheryteNode = function() end,
                getZoneId = function() return bahamut.zone.CENTRAL_THANALAN end,
                sendMessage = function() end,
                getAnima = function() return 100 end,
                getGuildleveDirector = function() return nil end,
                getPendingGuildleveRewards = function() return {} end,
                hasQuest = function(_self, id) return id == bahamut.quest.mainScenario.COURT_IN_THE_SANDS end,
                getQuest = function(_self, _id) return q end,
                getCharVar = function(_self, name)
                    return name:match('Prog$') and state.prog or 0
                end,
                endEvent = function() table.insert(rec.calls, 'endEvent') end,
            }
            bahamut.aetheryte = bahamut.aetheryte or {}
            bahamut.aetheryte.parentLinks = {}
            -- installPlainGlobals reaches the quest file's own environment,
            -- where the hook's callClientFunction resolves; a bare _G stub
            -- would miss the delegate.
            installPlainGlobals(rec)
            aetheryteEntity.onEventStarted(player,
                mkNpc('Aetheryte', bahamut.aetheryte.CAMP_BLACK_BRUSH), 'pushDefault')
            return rec, state
        end

        it('consumes an unread pending call and advances 5 -> 10', function()
            local rec, state = drive(1)
            assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent013'),
                'should delegate processEvent013, calls: ' .. table.concat(rec.calls, ','))
            assert(callsContain(rec, 'endOfNpcLsMsgs'),
                'an unread pending call should be consumed so the pearl drops to possessed-idle')
            assert(state.phase == SEQ_010, 'should advance to SEQ_010, got ' .. tostring(state.phase))
            assert(state.prog == SEQ_010,
                'the attunement must advance prog with the journal phase, got ' .. tostring(state.prog))
        end)

        it('does not call endOfNpcLsMsgs when the pearl was already read', function()
            local rec, state = drive(0)
            assert(not callsContain(rec, 'endOfNpcLsMsgs'),
                'an already-read pearl must not be force-closed again')
            assert(state.phase == SEQ_010, 'should still advance to SEQ_010, got ' .. tostring(state.phase))
            assert(state.prog == SEQ_010,
                'the attunement must advance prog with the journal phase, got ' .. tostring(state.prog))
        end)
    end)

    it('Momodi chain SEQ_010 -> SEQ_012 -> SEQ_015, with the 25117 coliseum-pass toast', function()
        local q, rec, state = mkQuest({ phase = SEQ_010 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Momodi'))
        assert(delegated == 'processEvent015', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_012,
            'SEQ_010 Momodi talk should advance to SEQ_012, got ' .. tostring(state.phase))

        _routed, delegated = route(rec, player, mkNpc('Momodi'))
        assert(delegated == 'processEvent017', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_015,
            'SEQ_012 Momodi talk should advance to SEQ_015, got ' .. tostring(state.phase))
        assert(callsContain(rec, 'sendGameMessage:' .. bahamut.gameMessage.OBTAIN_KEY_ITEM .. ':' .. itemColiseumPass),
            'SEQ_012 Momodi talk should send the 25117 coliseum-pass toast')
    end)

    it('Elecotte sale grants 2000 gil and moves the goldsmith counter', function()
        local q, rec, state = mkQuest({ phase = SEQ_015 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)
        local grants = {}
        local oldGrant = bahamut.questReward.grant
        bahamut.questReward.grant = function(_player, rewards) table.insert(grants, rewards) end

        local _routed, delegated = route(rec, player, mkNpc('Elecotte'))
        bahamut.questReward.grant = oldGrant

        assert(delegated == 'processEvent020', 'got ' .. tostring(delegated))
        assert(#grants == 1 and grants[1].gil == 2000, 'Elecotte should grant 2000 gil')
        assert(state.counters[CNTR_GOLDSMITH] == 1, 'the goldsmith counter should move to 1')
        assert(not callsContain(rec, 'newNpcLsMsg:1'),
            'the flower leg alone (gladiator still 0) must not grant the pack-1 pending call')
    end)

    -- The armed arena trigger uses icon.HIDE for a bare "!".
    -- icon.MAP would also add a map marker.
    it('armed arena trigger (gladiator 2) is recorded with icon.HIDE', function()
        local rec = derive(SEQ_015, { [CNTR_GLADIATOR] = 2 })

        assert(callsContain(rec, 'setENpc:' .. enpc.ARENA_TRIGGER .. ':' .. bahamut.questIcon.HIDE),
            'the armed arena trigger should record setENpc with icon.HIDE, calls: '
            .. table.concat(rec.calls, ','))
    end)

    -- The stairs trigger arms at gladiator 4 and disarms at 5 after the
    -- gathering scene. The stairs push returns the player to the public area.
    it('the stairs trigger arms at gladiator 4 and disarms at 5', function()
        local rec4 = derive(SEQ_015, { [CNTR_GLADIATOR] = 4 })
        assert(callsContain(rec4, 'setENpcPush:' .. enpc.STAIRS_TRIGGER),
            'gladiator 4 should arm the stairs push')

        local rec5 = derive(SEQ_015, { [CNTR_GLADIATOR] = 5 })
        assert(not callsContain(rec5, 'setENpcPush:' .. enpc.STAIRS_TRIGGER),
            'gladiator 5 must disarm the stairs push')
    end)

    -- Pin: the kick must ride the warp flush -- an earlier
    -- kickEvent corrupts the notice record and the client never receives the
    -- content-actor spawn, leaving the gladiator engaged server-side but
    -- invisible (the man0u1 arena softlock). The coords are the pinned spawn.
    it('the coliseum entry warps to the pinned spawn with the kick recorded after endEvent', function()
        local q, rec, state = mkQuest({ phase = SEQ_015, counters = { [CNTR_GLADIATOR] = 2 } })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

        route(rec, player, mkNpc('Man0u1_Coliseum_Entry_Trig'), 2, nil, 1)

        assert(state.counters[CNTR_GLADIATOR] == 3, 'the arena handoff should advance the counter to 3')
        assert(callsMatch(rec, 'createContentArea:SimpleContentMan0u101:Quest/QuestDirectorMan0u101'))
        assert(callsMatch(rec, 'changeZoneContent:-199.878:175.024:160.217:1.549:16'),
            'the coliseum entry should warp to the owner-pinned spawn, calls: '
            .. table.concat(rec.calls, ','))

        local iEnd, iKick = nil, nil
        for i, c in ipairs(rec.calls) do
            if c == 'endEvent' then iEnd = i end

            if c == 'kickEvent' then iKick = i end
        end

        assert(iEnd and iKick, 'the coliseum entry should both endEvent and kickEvent, calls: '
            .. table.concat(rec.calls, ','))
        assert(iKick > iEnd,
            'the kick must be recorded after endEvent so it rides the warp flush, calls: '
            .. table.concat(rec.calls, ','))
    end)

    it('GLD leg: entry push -> Lulutsu -> arena handoff -> coliseumFought -> stairs push -> pack 1 (15 -> 45)', function()
        local q, rec, state = mkQuest({ phase = SEQ_015, counters = { [CNTR_GOLDSMITH] = 1 } })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

        -- Gladiator step 0 begins at the public coliseum entry trigger.
        local _routed, delegated = route(rec, player, mkNpc('Man0u1_Coliseum_Entry_Trig'), 2)
        assert(delegated == 'processEvent030', 'got ' .. tostring(delegated))
        assert(state.counters[CNTR_GLADIATOR] == 1, 'the entry-trigger push should advance the counter to 1')
        assert(state.counters[CNTR_GOLDSMITH] == 1,
            'the entry-trigger push must not wipe the flower leg counter')
        assert(callsMatch(rec,
                'changeZone:209:PrivateAreaMasterPast:10:15:-192.241:194.5:195.317:-0.008'),
            'the entry-trigger push should warp into 209/PA10 at the lobby entrance, calls: '
            .. table.concat(rec.calls, ','))

        _routed, delegated = route(rec, player, mkNpc('Lulutsu'))
        assert(delegated == 'processEvent030_2', 'got ' .. tostring(delegated))
        assert(state.counters[CNTR_GLADIATOR] == 2, 'Lulutsu should advance the counter to 2')

        route(rec, player, mkNpc('Man0u1_Arena_Gate_Trig'), 2, nil, 1)
        assert(state.counters[CNTR_GLADIATOR] == 3, 'the arena handoff should advance the counter to 3')
        assert(callsMatch(rec, 'createContentArea:SimpleContentMan0u101:Quest/QuestDirectorMan0u101'))

        installEventStartedGlobals(rec)
        local co = coroutine.create(quest.onEventStarted)
        local ok, kind = coroutine.resume(co, player, {}, 'noticeEvent')
        assert(ok, tostring(kind))
        local sig
        ok, kind, sig = coroutine.resume(co)
        assert(ok and kind == '_WAIT_SIGNAL' and sig == 'coliseumFought',
            'onEventStarted should park on coliseumFought, got ' .. tostring(sig))
        drainEventStarted(co) -- driveSignal("coliseumFought")

        assert(state.counters[CNTR_GLADIATOR] == 4, 'the coliseumFought resume should set the counter to 4')
        assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent035'))
        -- The post-fight warp returns the loser to the guild pit side of
        -- PA 209/6.
        assert(callsMatch(rec,
                'changeZone:209:PrivateAreaMasterPast:6:15:-177.767:189.973:216.744:3.118'),
            'the post-fight warp should land in 209/PA6 at the pit, calls: ' .. table.concat(rec.calls, ','))

        -- The gathering scene fires from the stairs proximity push, then ejects
        -- straight to the public hall -- no PA7 gathering copy.
        installPlainGlobals(rec, {})
        _routed, delegated = route(rec, player, mkNpc('Man0u1_Stairs_Trig'), 2)
        assert(delegated == 'processEvent040', 'got ' .. tostring(delegated))
        assert(state.counters[CNTR_GLADIATOR] == 5, 'the stairs push should advance the counter to 5')
        assert(state.counters[CNTR_GOLDSMITH] == 1,
            'the stairs push must not wipe the flower leg counter')
        assert(callsMatch(rec,
                'changeZone:209:nil:0:15:-192.279:194.5:203.949:2.947'),
            'the stairs push should eject to the public hall, calls: '
            .. table.concat(rec.calls, ','))
        assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
            'the stairs push should light the pack-1 pearl exactly once, calls: '
            .. table.concat(rec.calls, ','))

        -- The phase advance is keyed on the pack's START sequence, not the last
        -- message step (onNpcLS sets advancePhase as soon as sequence is 15,
        -- unconditionally on msgStep); the pack's remaining lines still resolve
        -- afterward since SEQ_045 maps to the same pack.
        quest.onNpcLS(player, q, 1, 1)
        assert(state.phase == SEQ_045,
            'the first pack-1 message should advance SEQ_015 -> SEQ_045, got ' .. tostring(state.phase))
        assert(callsContain(rec, 'transition:linkshell:045'),
            'the pearl advance must run its linkshell transition')
        quest.onNpcLS(player, q, 1, 2)
        assert(state.phase == SEQ_045, 'the phase should stay at SEQ_045 for the remaining messages')
        quest.onNpcLS(player, q, 1, 3)
        assert(state.phase == SEQ_045, 'the phase should stay at SEQ_045 after the last message')
    end)

    it('gladiator leg first, then the flower sale, lights the pack-1 pearl', function()
        local q, rec, state = mkQuest({ phase = SEQ_015 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

        route(rec, player, mkNpc('Man0u1_Coliseum_Entry_Trig'), 2)
        route(rec, player, mkNpc('Lulutsu'))
        route(rec, player, mkNpc('Man0u1_Arena_Gate_Trig'), 2, nil, 1)

        installEventStartedGlobals(rec)
        local co = coroutine.create(quest.onEventStarted)
        local ok, kind = coroutine.resume(co, player, {}, 'noticeEvent')
        assert(ok, tostring(kind))
        local sig
        ok, kind, sig = coroutine.resume(co)
        assert(ok and kind == '_WAIT_SIGNAL' and sig == 'coliseumFought',
            'onEventStarted should park on coliseumFought, got ' .. tostring(sig))
        drainEventStarted(co)

        installPlainGlobals(rec, {})
        route(rec, player, mkNpc('Man0u1_Stairs_Trig'), 2)
        assert(state.counters[CNTR_GLADIATOR] == 5, 'the stairs push should advance the counter to 5')
        assert(not callsContain(rec, 'newNpcLsMsg:1'),
            'the gladiator leg alone (goldsmith still 0) must not light the pack-1 pearl')

        installPlainGlobals(rec, {})
        local grants = {}
        local oldGrant = bahamut.questReward.grant
        bahamut.questReward.grant = function(_player, rewards) table.insert(grants, rewards) end
        route(rec, player, mkNpc('Elecotte'))
        bahamut.questReward.grant = oldGrant

        assert(state.counters[CNTR_GOLDSMITH] == 1, 'the flower sale should move the goldsmith counter to 1')
        assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
            'the flower sale should light the pack-1 pearl exactly once, calls: '
            .. table.concat(rec.calls, ','))
        assert(#grants == 1 and grants[1].gil == 2000, 'the flower sale should grant 2000 gil once')
    end)

    it('a wiped goldsmith counter heals on the next Elecotte talk', function()
        local q, rec, state = mkQuest(
            {
                phase = SEQ_015,
                counters = { [CNTR_GLADIATOR] = 5 },
                milestones = { ['gladiator:flower'] = true },
            })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec, {})
        local grants = {}
        local oldGrant = bahamut.questReward.grant
        bahamut.questReward.grant = function(_player, rewards) table.insert(grants, rewards) end

        route(rec, player, mkNpc('Elecotte'))

        assert(state.counters[CNTR_GOLDSMITH] == 1,
            'the healed talk should restore the goldsmith counter to 1 despite the standing milestone')
        assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
            'the healed talk should light the pack-1 pearl exactly once, calls: '
            .. table.concat(rec.calls, ','))
        assert(#grants == 0, 'the already-applied milestone must not re-pay the flower gil')

        route(rec, player, mkNpc('Elecotte'))
        bahamut.questReward.grant = oldGrant

        assert(state.counters[CNTR_GOLDSMITH] == 1, 'a second talk should not move the counter again')
        assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
            'a second talk must not re-light the pack-1 pearl, calls: '
            .. table.concat(rec.calls, ','))
        assert(#grants == 0, 'a second talk must not pay the flower gil again')
    end)

    -- Bare actorName values from sql/actor_spawn_locations.sql route from
    -- zone 209 through the 209 -> 175 fallback.
    it('the arena gate push routes the duty confirm from zone 209', function()
        local q, rec, state = mkQuest({ phase = SEQ_015, counters = { [CNTR_GLADIATOR] = 2 } })
        local player = mkPlayer(rec, q, bahamut.zone.ULDAH_209)
        installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

        local routed, delegated = route(rec, player, mkNpc('Man0u1_Arena_Gate_Trig'), 2, nil, 1)

        assert(routed and delegated == 'contentsJoinAskInBasaClass',
            'the arena gate push should delegate contentsJoinAskInBasaClass from zone 209, got '
            .. tostring(delegated))
        assert(state.counters[CNTR_GLADIATOR] == 3,
            'the accepted confirm should advance the counter to 3')
    end)

    -- The stairs trigger also uses its bare spawn name through that fallback.
    it('the stairs push routes the recap dialogue from zone 209', function()
        local q, rec, state = mkQuest({ phase = SEQ_015, counters = { [CNTR_GLADIATOR] = 4 } })
        local player = mkPlayer(rec, q, bahamut.zone.ULDAH_209)
        installPlainGlobals(rec, {})

        local routed, delegated = route(rec, player, mkNpc('Man0u1_Stairs_Trig'), 2)

        assert(routed and delegated == 'processEvent040',
            'the stairs push should delegate processEvent040 from zone 209, got ' .. tostring(delegated))
        assert(state.counters[CNTR_GLADIATOR] == 5,
            'the stairs push should advance the counter to 5')
    end)

    -- Crowd rewiring: each SEQ_015 lobby-flavor route's processEvent030_N id,
    -- pinned against man0u1.lua so a future edit cannot silently swap two NPCs'
    -- lines. None of these talks advance the phase or a counter.
    it('SEQ_015 crowd flavor talks delegate their rewired processEvent030_N ids', function()
        local CROWD =
        {
            { npc = 'Man0u1_Papawa_Lobby',           event = 'processEvent030_4' },
            { npc = 'Man0u1_Abylgo_Hamylgo',         event = 'processEvent030_3' },
            { npc = 'Man0u1_Fruhybolg',              event = 'processEvent030_5' },
            { npc = 'Man0u1_Swerdahrm',              event = 'processEvent030_6' },
            { npc = 'Man0u1_Qmhalawi',               event = 'processEvent030_7' },
            { npc = 'Man0u1_Aggrieved_Gladiator',    event = 'processEvent030_8' },
            { npc = 'Man0u1_Undefeated_Gladiator',   event = 'processEvent030_9' },
            { npc = 'Man0u1_Poorly_Outfitted_Glad',  event = 'processEvent030_10' },
            { npc = 'Man0u1_Disheartened_Gladiator', event = 'processEvent030_11' },
        }
        for _, c in ipairs(CROWD) do
            local q, rec, state = mkQuest({ phase = SEQ_015 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)

            local _routed, delegated = route(rec, player, mkNpc(c.npc))

            assert(delegated == c.event,
                c.npc .. ' should delegate ' .. c.event .. ', got ' .. tostring(delegated))
            assert(state.phase == SEQ_015, c.npc .. ' flavor talk must not advance the phase')
            assert(state.counters[CNTR_GLADIATOR] == nil or state.counters[CNTR_GLADIATOR] == 0,
                c.npc .. ' flavor talk must not move the gladiator counter')
        end
    end)

    it('SEQ_045 Linette talk advances to SEQ_050', function()
        local q, rec, state = mkQuest({ phase = SEQ_045 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Linette'))

        assert(delegated == 'processEvent050', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_050, 'got ' .. tostring(state.phase))
        assert(callsMatch(rec,
                'changeZone:209:PrivateAreaMasterPast:5:15:-94.85:195.5:316.685:2.965'),
            'the Linette warp should land at the Concern spot, calls: '
            .. table.concat(rec.calls, ','))
        assert(callsContain(rec, 'updateENpcs'),
            'the SEQ_050 cast must re-derive before the warp or icons paint one talk late')
    end)

    it('emote teach steps 1..6 advance the teach counter and reach SEQ_057', function()
        local q, rec, state = mkQuest({ phase = SEQ_050 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        for i = 1, 6 do
            route(rec, player, mkNpc('Man0u1_Flhaminn_Teach'), 3, 'emoteDefault' .. i)
            assert(state.counters[CNTR_TEACH_STEP] == i,
                'step ' .. i .. ' should advance the teach counter to ' .. i
                .. ', got ' .. tostring(state.counters[CNTR_TEACH_STEP]))
        end

        assert(state.phase == SEQ_057,
            'the sixth correct emote should advance to SEQ_057, got ' .. tostring(state.phase))
        assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent051_8'))
        assert(callsContain(rec, 'updateENpcs'),
            'teach completion must re-derive or the teach icon survives to the next interaction')
    end)

    it('miner calming: manic soothe/furious/laugh first, the maddened beckon closes the beat', function()
        local q, rec, state = mkQuest({ phase = SEQ_057 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)
        local manic = mkNpc('Man0u1_Manic_Miner', enpc.MANIC_MINER)
        local maddened = mkNpc('Man0u1_Maddened_Miner', enpc.MADDENED_MINER)

        -- Wiki order: the Maddened Miner's beckon is the LAST emote; while the
        -- manic sequence is unfinished it only earns a rebuff.
        route(rec, player, maddened, 3, 'emoteDefault2')
        assert(not q:getQuestFlag(FLAG_MADDENED_CALMED),
            'an early maddened beckon must be rebuffed while the manic sequence is unfinished')

        route(rec, player, manic, 3, 'emoteDefault6')
        assert(state.counters[CNTR_MANIC_CALM] == 1, 'the first correct manic step should set the counter to 1')

        route(rec, player, manic, 3, 'emoteDefault1')
        assert(state.counters[CNTR_MANIC_CALM] == 2, 'the second correct manic step should set the counter to 2')

        route(rec, player, manic, 3, 'emoteDefault3')
        assert(state.counters[CNTR_MANIC_CALM] == 3, 'the third correct manic step should complete the sequence')
        assert(state.phase == SEQ_057, 'the phase must not advance before the maddened beckon lands')

        route(rec, player, maddened, 3, 'emoteDefault2')
        assert(q:getQuestFlag(FLAG_MADDENED_CALMED), 'the closing beckon should set MaddenedCalmed')
        assert(state.phase == SEQ_058,
            'the closing beckon should advance SEQ_057 -> SEQ_058, got ' .. tostring(state.phase))
        assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent060'),
            'the completion should delegate processEvent060, calls: ' .. table.concat(rec.calls, ','))
        assert(callsMatch(rec,
                'changeZone:209:PrivateAreaMasterPast:8:15:-106.69:194.2:322.54:-0.275'),
            'the recovered scene should reload into 209/PA8, calls: ' .. table.concat(rec.calls, ','))
    end)

    -- player:getQuest() returns a snapshot that cannot see writes in the same
    -- invocation. Completion must still fire on the closing beckon.
    it('miner calming completes with frozen per-invocation quest reads', function()
        local q, rec, state = mkQuest({ phase = SEQ_057 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local snap = { counters = {}, flags = {} }
        local function refreshSnap()
            snap.counters = {}
            for k, v in pairs(state.counters) do snap.counters[k] = v end

            snap.flags = {}
            for k, v in pairs(state.flags) do snap.flags[k] = v end
        end
        q.getCounter = function(_self, i) return snap.counters[i] or 0 end
        q.getQuestFlag = function(_self, i) return snap.flags[i] == true end

        local sequence =
        {
            { 'Man0u1_Manic_Miner',    enpc.MANIC_MINER,    'emoteDefault6' },
            { 'Man0u1_Manic_Miner',    enpc.MANIC_MINER,    'emoteDefault1' },
            { 'Man0u1_Manic_Miner',    enpc.MANIC_MINER,    'emoteDefault3' },
            { 'Man0u1_Maddened_Miner', enpc.MADDENED_MINER, 'emoteDefault2' },
        }
        for _, step in ipairs(sequence) do
            refreshSnap()
            route(rec, player, mkNpc(step[1], step[2]), 3, step[3])
        end

        assert(state.phase == SEQ_058,
            'the closing beckon must advance despite frozen reads, got ' .. tostring(state.phase))
        assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent060'),
            'the frozen-read completion should still delegate processEvent060')
        local warpCount = 0
        for _, call in ipairs(rec.calls) do
            if call:find('changeZone:', 1, true) == 1 then
                warpCount = warpCount + 1
            end
        end

        assert(warpCount == 1, 'the completion must fire exactly once, warps: ' .. warpCount)
    end)

    -- Every emote (1..6) at either miner answers with its own
    -- mapped dialogue event, correct or not. Each iteration uses a fresh mock
    -- so a correct answer's write cannot shift a later iteration's branch.
    it('every miner emote (1..6) at each miner delegates its exact mapped event', function()
        local manicEmoteEvents =
        {
            'processEvent055_1',
            'processEvent055_3',
            'processEvent055_2',
            'processEvent055_3',
            'processEvent055_1',
            'processEvent055_3',
        }
        local maddenedEmoteEvents =
        {
            'processEvent056_1',
            'processEvent056_2',
            'processEvent056_3',
            'processEvent056_2',
            'processEvent056_1',
            'processEvent056_3',
        }
        for performed = 1, 6 do
            local q, rec = mkQuest({ phase = SEQ_057 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)
            local _routed, delegated = route(rec, player,
                mkNpc('Man0u1_Manic_Miner', enpc.MANIC_MINER),
                3, 'emoteDefault' .. performed)
            assert(delegated == manicEmoteEvents[performed],
                'Manic Miner emote ' .. performed .. ' should delegate '
                .. manicEmoteEvents[performed] .. ', got ' .. tostring(delegated))
        end

        for performed = 1, 6 do
            local q, rec = mkQuest({ phase = SEQ_057 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)
            local _routed, delegated = route(rec, player,
                mkNpc('Man0u1_Maddened_Miner', enpc.MADDENED_MINER),
                3, 'emoteDefault' .. performed)
            assert(delegated == maddenedEmoteEvents[performed],
                'Maddened Miner emote ' .. performed .. ' should delegate '
                .. maddenedEmoteEvents[performed] .. ', got ' .. tostring(delegated))
        end
    end)

    it('SEQ_058 arms Flhaminn (icon.MAP) as the advancer, Corguevais ambient (icon.NONE)', function()
        local rec = derive(SEQ_058)

        assert(callsContain(rec, 'setENpc:' .. enpc.FLHAMINN_SCENE .. ':' .. bahamut.questIcon.MAP),
            'Flhaminn should be armed with icon.MAP as the SEQ_058 advancer, calls: '
            .. table.concat(rec.calls, ','))
        assert(callsContain(rec, 'setENpc:' .. enpc.CORGUEVAIS_SCENE .. ':' .. bahamut.questIcon.NONE),
            'Corguevais should be ambient (icon.NONE), calls: ' .. table.concat(rec.calls, ','))
    end)

    it('Flhaminn talk (SEQ_058) advances to SEQ_060 with a keep-position public eject', function()
        local q, rec, state = mkQuest({ phase = SEQ_058 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Man0u1_Flhaminn_Scene'))

        assert(delegated == 'processEvent070', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_060, 'Flhaminn should advance to SEQ_060, got ' .. tostring(state.phase))
        -- Pin the literal getPos() values (not re-read from the stub) so a
        -- script that regressed to the nil flat fields fails this assertion
        -- instead of tautologically matching itself.
        local pos = player:getPos()
        assert(pos[0] ~= nil and pos[1] ~= nil and pos[2] ~= nil and pos[3] ~= nil,
            'the stub getPos() must return non-nil x/y/z/rotation')
        assert(callsMatch(rec, 'changeZone:209:nil:0:15:1:2:3:0.5'),
            'the SEQ_058 advance should eject at the player\'s own getPos() position, calls: '
            .. table.concat(rec.calls, ','))
    end)

    it('the recovered scene cast (SEQ_058) is ambient and does not advance the phase', function()
        for _, name in ipairs(
            {
                'Man0u1_Corguevais_Scene', 'Man0u1_Tyago_Moui', 'Man0u1_Displeased_Dancer',
            }) do
            local q, rec, state = mkQuest({ phase = SEQ_058 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)

            local _routed, delegated = route(rec, player, mkNpc(name))

            assert(delegated == 'processEvent060_7',
                name .. ' is ambient flavor at SEQ_058, got ' .. tostring(delegated))
            assert(state.phase == SEQ_058, name .. ' must not advance the phase')
        end
    end)

    describe('SEQ_060 escort start: the trigger push opens the duty confirm', function()
        it('the Gate of Nald trigger push opens the confirm and starts the escort', function()
            local q, rec = mkQuest({ phase = SEQ_060 })
            local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
            installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

            route(rec, player, mkNpc('Gate_Trig'), 2, nil, 1, 'coroutineComplete')

            assert(callsMatch(rec, 'callClientFunction:delegateEvent:contentsJoinAskInBasaClass'))
            assert(callsMatch(rec, 'createContentArea:SimpleContentMan0u102:Quest/QuestDirectorMan0u102'))
            assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent075'),
                'man0u175 processEvent075 is the single gate greeting, calls: ' .. table.concat(rec.calls, ','))
            assert(callsMatch(rec, 'changeZoneContent'))
        end)

        -- Retail reports 65 for the whole escort (client
        -- journal row 18, xivl-client-data:manifests/tables.json xtx_quest.csv row 110010),
        -- so the duty entry owns the advance rather than the completion.
        it('the gate accept advances SEQ_060 -> SEQ_065 before the content-zone warp', function()
            local q, rec, state = mkQuest({ phase = SEQ_060 })
            local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
            installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })

            route(rec, player, mkNpc('Man0u1_Gate_Trig'), 2, nil, 1, 'coroutineComplete')

            assert(state.phase == SEQ_065,
                'the gate accept should advance SEQ_060 -> SEQ_065 at duty entry, got ' .. tostring(state.phase))

            local transitionAt, warpAt
            for i, c in ipairs(rec.calls) do
                if c == 'transition:escort:start' then transitionAt = i end

                if c:find('changeZoneContent:', 1, true) == 1 then warpAt = i end
            end

            assert(transitionAt ~= nil and warpAt ~= nil and transitionAt < warpAt,
                'the advance must land before the content-zone warp, calls: ' .. table.concat(rec.calls, ','))
        end)

        it('a declined confirm does not start the escort', function()
            local q, rec, state = mkQuest({ phase = SEQ_060 })
            local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
            installPlainGlobals(rec, { contentsJoinAskInBasaClass = 0 })

            route(rec, player, mkNpc('Gate_Trig'), 2, nil, 0, 'coroutineComplete')

            assert(callsMatch(rec, 'callClientFunction:delegateEvent:contentsJoinAskInBasaClass'),
                'a declined confirm still opens the window')
            assert(not callsMatch(rec, 'createContentArea'),
                'a declined confirm must not create the escort content area, calls: '
                .. table.concat(rec.calls, ','))
            assert(state.phase == SEQ_060,
                'a declined confirm must leave the phase at SEQ_060, got ' .. tostring(state.phase))
        end)

        -- F'lhaminn Gate is a cutscene and duty actor, not a world talk spawn.
        it('FLHAMINN_GATE is gone; SEQ_060 arms only the trigger, not a talk gate', function()
            assert(enpc.FLHAMINN_GATE == nil,
                'FLHAMINN_GATE should no longer be a registered quest enpc actor')

            local rec = derive(SEQ_060)
            assert(callsContain(rec, 'setENpc:' .. enpc.GATE_OF_NALD_TRIGGER .. ':' .. bahamut.questIcon.HIDE),
                'SEQ_060 should arm the Gate of Nald trigger with icon.HIDE, calls: '
                .. table.concat(rec.calls, ','))
            local setENpcCount = 0
            for _, call in ipairs(rec.calls) do
                if call:find('setENpc:', 1, true) == 1 then
                    setENpcCount = setENpcCount + 1
                end
            end

            assert(setENpcCount == 1,
                'SEQ_060 should arm nothing besides the trigger (no flhaminn_gate), calls: '
                .. table.concat(rec.calls, ','))

            -- This class has no world talk route.
            local q, rec2 = mkQuest({ phase = SEQ_060 })
            local player = mkPlayer(rec2, q, bahamut.zone.CENTRAL_THANALAN)
            installPlainGlobals(rec2)
            local routed = route(rec2, player, mkNpc('Man0u1_Flhaminn_Gate', 1099100))
            assert(not routed and not callsMatch(rec2, 'createContentArea'),
                'a talk on the old flhaminn_gate spawn point must not reach a Court route')
        end)

        -- A failed escort ejects the player at SEQ_065 in public 170; the
        -- zone-in re-derive must put the Gate of Nald trigger back or the
        -- character can never retry (bahamut-only arm; retail had no duty here).
        it('SEQ_065 re-arms the Gate of Nald trigger so a failed escort can retry', function()
            local rec = derive(SEQ_065)
            assert(callsContain(rec, 'setENpcPush:' .. enpc.GATE_OF_NALD_TRIGGER),
                'a failed escort ejects the player at SEQ_065; the gate must stay armed, calls: '
                .. table.concat(rec.calls, ','))
        end)
    end)

    -- The quest side owns the phase advance: player:getQuest() hands scripts a
    -- frozen per-hook snapshot, so the companion's getPhase() inside this parked
    -- coroutine reads the entry phase SEQ_065 for the whole invocation,
    -- waitForSignal resume included -- resuming at all means success, since
    -- SimpleContentMan0u102's escortFail sends no signal.
    describe('SEQ_065 escort completion (onEventStarted resume guard)', function()
        it('a resume advances to SEQ_070 via the escort transition despite the frozen snapshot', function()
            local q, rec, state = mkQuest({ phase = SEQ_065 })
            local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
            installEventStartedGlobals(rec)

            local snap = { phase = state.phase }
            q.getPhase = function() return snap.phase end

            local co = coroutine.create(quest.onEventStarted)
            local ok, kind = coroutine.resume(co, player, {}, 'noticeEvent')
            assert(ok, tostring(kind))
            local sig
            ok, kind, sig = coroutine.resume(co)
            assert(ok and kind == '_WAIT_SIGNAL' and sig == 'man0u1EscortComplete',
                'onEventStarted should park on man0u1EscortComplete, got ' .. tostring(sig))

            -- snap.phase is never refreshed again, so the guard reads the frozen
            -- SEQ_065 for the rest of this invocation.
            drainEventStarted(co)

            assert(state.phase == SEQ_070,
                'the resume should still advance the underlying state to SEQ_070, got ' .. tostring(state.phase))
            assert(callsMatch(rec, 'kickEventContinue:noticeEvent'),
                'the resume should kick the parked noticeEvent before playing the arrival beat')
            assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent080'),
                'the resume should play the camp-arrival beat itself, calls: ' .. table.concat(rec.calls, ','))
            assert(callsMatch(rec, 'transition:escort:complete'),
                'the advance must ride the escort transition, not an unobservable frozen read')
            assert(callsContain(rec, 'sendGameMessage:' .. bahamut.gameMessage.UNBOUND_FROM_DUTY))
            assert(callsMatch(rec,
                    'changeZone:170:PrivateAreaMasterPast:4:15:51.855:200.027:-482.399:-2.953'),
                'the resume should warp straight into 170/PA4 at the camp arrival, calls: '
                .. table.concat(rec.calls, ','))
        end)

        -- escortFail sends no signal; its contentFinished clears the
        -- stale park (src/map/map_runtime_content.cpp
        -- content-finished-stale-park). A retry's fresh park is the one and only
        -- one that can ever be driven to success (one park slot per session).
        it('a failed escort leaves its park stale; a retry re-parks and only its own success signal advances the phase', function()
            local q, rec, state = mkQuest({ phase = SEQ_060 })
            local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)

            local snap = { phase = state.phase }
            local function refreshSnap() snap.phase = state.phase end
            local liveGetPhase = q.getPhase

            installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })
            route(rec, player, mkNpc('Gate_Trig'), 2, nil, 1, 'coroutineComplete')
            assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent075'),
                'the first attempt should delegate the gate greeting')
            assert(state.phase == SEQ_065,
                'the gate accept should advance SEQ_060 -> SEQ_065 at duty entry, got ' .. tostring(state.phase))

            installEventStartedGlobals(rec)
            refreshSnap()
            q.getPhase = function() return snap.phase end
            local co1 = coroutine.create(quest.onEventStarted)
            local ok, kind = coroutine.resume(co1, player, {}, 'noticeEvent')
            assert(ok, tostring(kind))
            local sig
            ok, kind, sig = coroutine.resume(co1)
            assert(ok and kind == '_WAIT_SIGNAL' and sig == 'man0u1EscortComplete',
                'the first attempt should park on man0u1EscortComplete, got ' .. tostring(sig))

            -- escortFail sends no signal, leaving the first coroutine parked.
            assert(state.phase == SEQ_065, 'a fail must leave the phase at SEQ_065, got ' .. tostring(state.phase))

            -- Retry: re-pushing the trigger starts a fresh content area and a
            -- second onEventStarted invocation, whose park overwrites co1. The
            -- gate accepts SEQ_065 too, and the duty entry's own guard must skip
            -- the redundant advance or the re-accept would re-fire the
            -- journal-updated toast.
            q.getPhase = liveGetPhase
            installPlainGlobals(rec, { contentsJoinAskInBasaClass = 1 })
            route(rec, player, mkNpc('Gate_Trig'), 2, nil, 1, 'coroutineComplete')
            assert(callsMatch(rec, 'callClientFunction:delegateEvent:processEvent075'),
                'the retry should also delegate the gate greeting')
            assert(callsCount(rec, 'transition:escort:start') == 1,
                'the re-accept at SEQ_065 must not re-apply the start transition, calls: '
                .. table.concat(rec.calls, ','))

            installEventStartedGlobals(rec)
            refreshSnap()
            q.getPhase = function() return snap.phase end
            local co2 = coroutine.create(quest.onEventStarted)
            ok, kind = coroutine.resume(co2, player, {}, 'noticeEvent')
            assert(ok, tostring(kind))
            ok, kind, sig = coroutine.resume(co2)
            assert(ok and kind == '_WAIT_SIGNAL' and sig == 'man0u1EscortComplete',
                'the retry should re-park on man0u1EscortComplete, got ' .. tostring(sig))

            drainEventStarted(co2) -- the retry's own success signal

            assert(state.phase == SEQ_070,
                'the retry\'s success resume should advance to SEQ_070, got ' .. tostring(state.phase))
        end)
    end)

    it('SEQ_070 arms the camp-echo trigger (HIDE) and Ascilia (MAP)', function()
        local rec = derive(SEQ_070)

        assert(callsContain(rec, 'setENpc:' .. enpc.CAMP_ECHO_TRIGGER .. ':' .. bahamut.questIcon.HIDE),
            'the camp-echo trigger should be armed with icon.HIDE, calls: ' .. table.concat(rec.calls, ','))
        assert(callsContain(rec, 'setENpc:' .. enpc.ASCILIA_CAMP .. ':' .. bahamut.questIcon.MAP),
            'Ascilia should be armed with icon.MAP inside the PA, calls: ' .. table.concat(rec.calls, ','))
    end)

    -- Rescue path only: the SEQ_065 resume plays the arrival beat (and its warp)
    -- on its own, so this public trigger only replays the cutscene for a
    -- character already stranded at SEQ_070 and must not touch the phase.
    it('SEQ_070 rescue: the camp-echo push replays processEvent080 without advancing the phase', function()
        local q, rec, state = mkQuest({ phase = SEQ_070 })
        local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Man0u1_Camp_Echo_Trig'), 2)

        assert(delegated == 'processEvent080',
            'the camp-echo push should delegate the man0u180 arrival cutscene, got ' .. tostring(delegated))
        assert(not callsMatch(rec, 'nextPhase'),
            'the rescue push must not call nextPhase, calls: ' .. table.concat(rec.calls, ','))
        assert(state.phase == SEQ_070, 'the push alone must not advance the phase')
    end)

    it('the Ascilia echo talk delegates processEvent090 and alone advances SEQ_070 -> SEQ_080', function()
        local q, rec, state = mkQuest({ phase = SEQ_070 })
        local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
        installPlainGlobals(rec)

        -- processEvent090 plays both the man0u190 and man0u200 cutscenes (the
        -- camp-leader exchange rides inside them); there is no separate leader-says
        -- talk step.
        local _routed, delegated = route(rec, player, mkNpc('Man0u1_Ascilia_Echo'))

        assert(delegated == 'processEvent090', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_080,
            'the Ascilia echo talk alone should advance SEQ_070 -> SEQ_080, got ' .. tostring(state.phase))
        assert(callsMatch(rec, 'changeZone:170:nil:0:15:34.8:201:-480.5:-1.5'),
            'the advance should warp back to public 170 at the camp, calls: '
            .. table.concat(rec.calls, ','))
    end)

    -- The private-area crowd stays flavor-only; Ascilia owns the exchange.
    it('the PA crowd flavor talks (e.g. Helpless Hyur) do not advance SEQ_070', function()
        local q, rec, state = mkQuest({ phase = SEQ_070 })
        local player = mkPlayer(rec, q, bahamut.zone.CENTRAL_THANALAN)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Man0u1_Helpless_Hyur'))

        assert(delegated == 'processEvent080_2', 'got ' .. tostring(delegated))
        assert(state.phase == SEQ_070,
            'the camp leader flavor talk alone must not advance the phase, got ' .. tostring(state.phase))
    end)

    it('stage push (SEQ_080) pays 3000 gil once and keep-position reloads into SEQ_085; '
        .. 'the pearl read then advances SEQ_085 -> SEQ_090', function()
            local q, rec, state = mkQuest({ phase = SEQ_080 })
            local player = mkPlayer(rec, q)
            installPlainGlobals(rec)
            local grants = {}
            local oldGrant = bahamut.questReward.grant
            bahamut.questReward.grant = function(_player, rewards) table.insert(grants, rewards) end

            -- Retail keeps the Concern stage empty until this beat and renders
            -- F'lhaminn in the cutscene; the payment fires from the proximity stage
            -- push, not a Momodi talk. The exact event is pinned so a regression to
            -- the processEvent200 camp-replay cannot hide behind a substring match.
            local _routed, delegated = route(rec, player, mkNpc('Man0u1_Stage_Trig'), 2)
            assert(delegated == 'processEvent205',
                'the stage push should delegate the payment cutscene (man0u205), got ' .. tostring(delegated))
            -- The player, not the troupe, receives the 3000 gil at this push.
            assert(#grants == 1 and grants[1].gil == 3000, 'the stage push should grant 3000 gil to the player')
            assert(q:getQuestFlag(FLAG_STAGE_PAID), 'the stage push should latch StagePaid')
            assert(callsContain(rec, 'newNpcLsMsg:1'), 'the stage push should grant the Concern pearl pending call')
            assert(state.phase == SEQ_085,
                'the stage push should advance SEQ_080 -> SEQ_085 itself, got ' .. tostring(state.phase))
            -- processEvent205 is a non-warp default fade (man0u1 client corpus), so
            -- the player reloads at their own getPos() stub position.
            assert(callsMatch(rec, 'changeZone:209:nil:0:15:1:2:3:0.5'),
                'the SEQ_080 push should keep-position reload public zone 209, calls: '
                .. table.concat(rec.calls, ','))

            -- Rescue semantics: a re-push at SEQ_080 with StagePaid set (a
            -- disconnect during the cutscene left the flag latched before the
            -- rewards ran) replays the scene and re-advances, but the gil and the
            -- pearl stay one-shot.
            state.phase = SEQ_080
            state.npcLsFrom = 1
            -- The advance runs at cutscene completion, so a mid-cutscene disconnect
            -- never wrote its milestone marker either.
            state.milestones['concern:payment'] = nil
            rec.calls = {}
            route(rec, player, mkNpc('Man0u1_Stage_Trig'), 2)
            assert(#grants == 1, 'a re-push must not grant gil again, grants: ' .. #grants)
            assert(callsContain(rec, 'callClientFunction:delegateEvent:processEvent205'),
                'a re-push replays the payment cutscene as the disconnect rescue, calls: '
                .. table.concat(rec.calls, ','))
            assert(not callsContain(rec, 'newNpcLsMsg:1'),
                'a re-push must not re-grant the Concern pearl pending call')
            assert(state.phase == SEQ_085,
                'a re-push re-advances to SEQ_085, got ' .. tostring(state.phase))

            -- Restore the real post-push phase and drive the pearl read; the advance
            -- fires on the pack's first read (advancePhase is keyed on the phase,
            -- not on msgStep). Client journal row 22 (xivl-client-data:manifests/tables.json
            -- xtx_quest.csv row 110010) matches this beat exactly.
            state.phase = SEQ_085
            quest.onNpcLS(player, q, 1, 1)
            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.courtInTheSands.AMAJINA_TASTE_OF_WORK))
            assert(state.phase == SEQ_090,
                'the first Concern message should advance SEQ_085 -> SEQ_090, got ' .. tostring(state.phase))
            assert(callsContain(rec, 'transition:linkshell:090'),
                'the pearl advance must run its linkshell transition')
            quest.onNpcLS(player, q, 1, 2)
            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.courtInTheSands.CAVEIN_REPORT))
            assert(state.phase == SEQ_090)
            quest.onNpcLS(player, q, 1, 3)
            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.courtInTheSands.PHRONTISTERY_WORK_HINT))
            assert(state.phase == SEQ_090, 'the phase should stay at SEQ_090 after the last message')
            bahamut.questReward.grant = oldGrant
        end)

    it('the stage trigger arms at SEQ_080 even when already paid, and not at SEQ_085', function()
        -- Unconditional arm is the disconnect rescue: a character whose flag
        -- latched mid-cutscene must still be able to re-push.
        local rec80 = derive(SEQ_080, nil, { [FLAG_STAGE_PAID] = true })
        assert(callsContain(rec80, 'setENpcPush:' .. enpc.STAGE_TRIGGER),
            'SEQ_080 should arm the stage push even with StagePaid set')

        local rec85 = derive(SEQ_085)
        assert(not callsContain(rec85, 'setENpcPush:' .. enpc.STAGE_TRIGGER),
            'SEQ_085 must not arm the stage push')
    end)

    -- Nogeloix's SEQ_090 talk delegates processEvent210 directly, with no
    -- intervening talk step.
    it('Nogeloix (SEQ_090) delegates processEvent210 and advances to SEQ_095', function()
        local q, rec, state = mkQuest({ phase = SEQ_090 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Nogeloix'))

        assert(delegated == 'processEvent210',
            'Nogeloix should delegate the Frondale\'s Apothecary reception cutscene (man0u210), got '
            .. tostring(delegated))
        assert(state.phase == SEQ_095,
            'Nogeloix should advance to SEQ_095, got ' .. tostring(state.phase))
    end)

    it('the ward door push (SEQ_095) delegates processEvent220, warps to the zone-180 ward, '
        .. 'and advances to SEQ_100', function()
            local q, rec, state = mkQuest({ phase = SEQ_095 })
            -- The zone 209 door routes through the 209 -> 175 fallback.
            local player = mkPlayer(rec, q, bahamut.zone.ULDAH_209)
            installPlainGlobals(rec)

            local routed, delegated = route(rec, player, mkNpc('Ward_Door'), 2)

            assert(routed, 'the ward door push should find a section from zone 209')
            assert(delegated == 'processEvent220',
                'the ward door push should delegate the ward-interior cutscene (man0u220), got '
                .. tostring(delegated))
            -- The ward warp lands in public zone 180 with no private area.
            assert(callsContain(rec, 'changeZone:180:nil:0:15:-204.944:0:-159.944:1.591'),
                'the ward door push should warp to the zone-180 ward coordinates, calls: '
                .. table.concat(rec.calls, ','))
            assert(state.phase == SEQ_100,
                'the ward door push should advance SEQ_095 -> SEQ_100, got ' .. tostring(state.phase))
        end)

    -- Ward_Door exists only at the zone 209 approach.
    it('the ward door does not route from inside the zone-180 ward', function()
        local q, rec = mkQuest({ phase = SEQ_095 })
        local player = mkPlayer(rec, q, bahamut.zone.MARKET_WARDS_180)
        installPlainGlobals(rec)

        local routed = route(rec, player, mkNpc('Ward_Door'), 2)

        assert(not routed, 'Ward_Door should not route from inside zone 180')
    end)

    -- Pin all five ward flavor assignments against accidental swaps.
    it('the sickroom ward flavor talks keep their five pinned assignments', function()
        local assignments =
        {
            { npc = 'Man0u1_Worrisome_Assistant', event = 'processEvent210_3' },
            { npc = 'Man0u1_Wellwashed_Leech',    event = 'processEvent210_5' },
            { npc = 'Man0u1_Qualmish_Miner',      event = 'processEvent210_6' },
            { npc = 'Man0u1_Muscular_Miner_Ward', event = 'processEvent210_7' },
            { npc = 'Man0u1_Slowwitted_Miner',    event = 'processEvent210_8' },
        }

        for _, a in ipairs(assignments) do
            local q, rec = mkQuest({ phase = SEQ_105 })
            local player = mkPlayer(rec, q, bahamut.zone.MARKET_WARDS_180)
            installPlainGlobals(rec)

            local _routed, delegated = route(rec, player, mkNpc(a.npc))

            assert(delegated == a.event,
                'expected ' .. a.event .. ' for ' .. a.npc .. ', got ' .. tostring(delegated))
        end
    end)

    -- A character stranded outside zone 180 (warp failure, teleport out) can
    -- still talk to Nogeloix at SEQ_100; the talk delegates the reception
    -- cutscene again and rolls the phase back to SEQ_095 so the ward door
    -- re-arms (the Nogeloix rescue case).
    it('Nogeloix at SEQ_100 delegates processEvent210 and rolls the phase back to SEQ_095', function()
        local q, rec, state = mkQuest({ phase = SEQ_100 })
        -- Nogeloix also routes through the 209 -> 175 fallback.
        local player = mkPlayer(rec, q, bahamut.zone.ULDAH_209)
        installPlainGlobals(rec)

        local _routed, delegated = route(rec, player, mkNpc('Nogeloix'))

        assert(delegated == 'processEvent210',
            'the SEQ_100 Nogeloix rescue should delegate processEvent210, got ' .. tostring(delegated))
        assert(state.phase == SEQ_095,
            'the SEQ_100 Nogeloix rescue should roll the phase back to SEQ_095, got '
            .. tostring(state.phase))
    end)

    it('the sickroom-rounds trigger (SEQ_100) delegates processEvent230 and advances '
        .. 'to SEQ_105 with no warp; the pearl read then advances SEQ_105 -> SEQ_110', function()
            local q, rec, state = mkQuest({ phase = SEQ_100 })
            local player = mkPlayer(rec, q, bahamut.zone.MARKET_WARDS_180)
            installPlainGlobals(rec)

            local _routed, delegated = route(rec, player, mkNpc('Man0u1_Seq100_Trig'), 2, nil, nil, 'coroutineComplete')

            assert(delegated == 'processEvent230',
                'the rounds trigger should delegate the Warburton death scene (man0u230), got '
                .. tostring(delegated))
            assert(state.phase == SEQ_105,
                'the rounds trigger should advance SEQ_100 -> SEQ_105, got ' .. tostring(state.phase))
            -- The rounds push has no zone change at all; processEvent230 ends in
            -- startFadeInCutSceneDefault, not the after-warp fade.
            assert(not callsMatch(rec, 'changeZone'),
                'the rounds trigger must not warp the player, calls: ' .. table.concat(rec.calls, ','))
            -- Assert the push's pearl flash before invoking onNpcLS directly.
            assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
                'the rounds trigger should grant the pearl pending call, calls: ' .. table.concat(rec.calls, ','))
            assert(state.npcLsFrom == 1,
                'the rounds trigger should leave the pearl linkshell lit, got ' .. tostring(state.npcLsFrom))

            -- As with the pack-1/pack-2 legs, the advance fires on the pack's first
            -- read (advancePhase is keyed on the phase, not on msgStep).
            quest.onNpcLS(player, q, 1, 1)
            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.courtInTheSands.MINERS_MOSTLY_SAFE))
            assert(state.phase == SEQ_110,
                'the first pack-3 message should advance SEQ_105 -> SEQ_110, got ' .. tostring(state.phase))
            assert(callsContain(rec, 'transition:linkshell:110'),
                'the pearl advance must run its linkshell transition')
            quest.onNpcLS(player, q, 1, 2)
            assert(callsContain(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.courtInTheSands.QUICKSAND_KEEPSAKE))
            assert(state.phase == SEQ_110, 'the phase should stay at SEQ_110 after the last message')
        end)

    -- Momodi restores the rounds pearl without taking over her default talk.
    it('Momodi at SEQ_105 re-grants the rounds pearl with no milestone and declines the talk, '
        .. 'from both zone 209 and the base city', function()
            for _, zoneId in ipairs({ bahamut.zone.ULDAH_209, bahamut.zone.ULDAH }) do
                local q, rec, state = mkQuest({ phase = SEQ_105 })
                local player = mkPlayer(rec, q, zoneId)
                installPlainGlobals(rec)

                local routed = route(rec, player, mkNpc('Momodi'))

                assert(not routed,
                    'the rescue should decline the talk so the default Momodi greeting answers, zone '
                    .. tostring(zoneId))
                assert(callsCount(rec, 'newNpcLsMsg:1') == 1,
                    'the rescue should grant the pearl pending call, calls: ' .. table.concat(rec.calls, ','))
                assert(state.npcLsFrom == 1, 'the rescue should leave the pearl linkshell lit')
                assert(state.phase == SEQ_105,
                    'the rescue must not move the phase, got ' .. tostring(state.phase))
                assert(not callsMatch(rec, 'transition:'),
                    'the rescue must carry no milestone, calls: ' .. table.concat(rec.calls, ','))

                rec.calls = {}
                route(rec, player, mkNpc('Momodi'))
                assert(not callsContain(rec, 'newNpcLsMsg:1'),
                    'a re-touch with the linkshell already lit must not re-grant the pearl')
            end
        end)

    -- The ward exit push is a bare zone change with nothing delegated - no
    -- cutscene, no fade, no sequence advance, at either phase that arms it.
    it('the ward exit trigger warps to zone 209 with no phase advance and no cutscene, '
        .. 'at both SEQ_105 and SEQ_110', function()
            for _, phase in ipairs({ SEQ_105, SEQ_110 }) do
                local q, rec, state = mkQuest({ phase = phase })
                local player = mkPlayer(rec, q, bahamut.zone.MARKET_WARDS_180)
                installPlainGlobals(rec)

                route(rec, player, mkNpc('Man0u1_Seq105_Trig'), 2)

                assert(callsContain(rec, 'changeZone:209:nil:0:15:-215.248:229.5:297.833:2.895'),
                    'the exit trigger should warp to the literal zone-209 exit coordinates at phase '
                    .. tostring(phase) .. ', calls: ' .. table.concat(rec.calls, ','))
                assert(not callsMatch(rec, 'callClientFunction'),
                    'the exit trigger should delegate no cutscene, calls: ' .. table.concat(rec.calls, ','))
                assert(state.phase == phase,
                    'the exit trigger must not advance the phase, got ' .. tostring(state.phase))
            end
        end)

    it('completion (SEQ_110 Momodi) grants 6000 gil + 200 exp and calls completeQuest', function()
        local q, rec, state = mkQuest({ phase = SEQ_110 })
        local player = mkPlayer(rec, q)
        installPlainGlobals(rec)
        local grants = {}
        local oldGrant = bahamut.questReward.grant
        bahamut.questReward.grant = function(_player, rewards) table.insert(grants, rewards) end

        local _routed, delegated = route(rec, player, mkNpc('Momodi'))
        bahamut.questReward.grant = oldGrant

        assert(delegated == 'processEventComplete', 'got ' .. tostring(delegated))
        assert(#grants == 1 and grants[1].gil == 6000 and grants[1].exp == 200,
            'the declared completion reward should pay 6000 gil and 200 exp exactly once')
        assert(callsContain(rec, 'completeQuest'), 'completion should call player:completeQuest')
    end)

    it('getJournalInformation returns the velodyna/pass items at the right phases', function()
        local q0 = mkQuest({ phase = SEQ_000 })
        local _, velodyna0, pass0 = quest.getJournalInformation(nil, q0)
        assert(velodyna0 == itemVelodynaCosmos and pass0 == 0,
            'before SEQ_012 the flower is pending and the pass is not yet tracked')

        local q1 = mkQuest({ phase = SEQ_012 })
        local _, velodyna1, pass1 = quest.getJournalInformation(nil, q1)
        assert(velodyna1 == itemVelodynaCosmos and pass1 == itemColiseumPass,
            'at SEQ_012 with both legs pending, both items should be tracked')

        local q2 = mkQuest(
            {
                phase = SEQ_015,
                counters = { [CNTR_GOLDSMITH] = 1, [CNTR_GLADIATOR] = 4 },
            })
        local _, velodyna2, pass2 = quest.getJournalInformation(nil, q2)
        assert(velodyna2 == 0 and pass2 == 0,
            'once both legs are done, neither item should be tracked')
    end)

    it('getJournalMarkers tracks the Momodi/camp-black-brush/coliseum markers', function()
        local function markers(phase, counters)
            local q, rec = mkQuest({ phase = phase, counters = counters })
            return { quest.getJournalMarkers(mkPlayer(rec, q), q) }
        end

        assert(markers(SEQ_000)[1] == 11001001, 'SEQ_000 should mark Momodi')
        assert(markers(SEQ_005)[1] == 11001002, 'SEQ_005 should mark Camp Black Brush')

        local m = markers(SEQ_015)
        assert(m[1] == 11001005 and m[2] == 11001006,
            'SEQ_015 with both legs pending should mark Eshtaime and the coliseum')

        -- The generated enum carries the same client-locked ids this quest emits.
        local marker = bahamut.journalMarker.courtInTheSands
        assert(marker.MOMODI == 11001001 and marker.CAMP_BLACK_BRUSH == 11001002 and
            marker.ESHTAIME == 11001005 and marker.COLISEUM == 11001006,
            'the journal marker enum must match the ids Court in the Sands emits')
    end)
end)

-- Man0u1 content-instance coverage loads the script in a sandbox, drives
-- onCreate/onUpdate/onAbort, and asserts the recorded operation log.
describe('SimpleContentMan0u101 coliseum contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

    local contentPath = 'scripts/instances/quests/Uldah/Court_in_the_Sands.lua'

    local SPAWN_BASE = 20000
    local GLADIATOR_BNPC_ID = 209000
    local GLADIATOR_ID = SPAWN_BASE + GLADIATOR_BNPC_ID
    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry, engage target
    -- Hook and roster objects share an actor id but expose different methods
    -- (SimpleContentMan0g101 test precedent above).
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000

    local TEXT_BOUND_BY_DUTY = bahamut.gameMessage.BOUND_BY_DUTY
    local ROUND_LIMIT_MINUTES = 5
    local ROUND_LIMIT_S = ROUND_LIMIT_MINUTES * 60
    local MINIMUM_HP_LOCK = 114

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgText(text) return function(o) return o.tag == 'msg' and o.text == text end end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isSetMod(actorId)
        return function(o) return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK end
    end
    local function isChangeState(actorId, state)
        return function(o) return o.tag == 'changestate' and o.actorId == actorId and o.state == state end
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    -- Roster actor (area:getPlayers()/getMobs() shape): exposes
    -- combat/state methods the hook player does not. setMod/changeState
    -- record ops (unlike the Man0g101 precedent's no-op stubs) because
    -- this contract is asserted on both. Used directly for the player,
    -- and as the shape a battle-npc handle is promoted to once it joins
    -- the roster (see makeSpawnHandle/promoteSpawnHandle below).
    local function makeActor(id, rec, x, y, z)
        local a =
        {
            actorId = id,
            positionX = x or 0,
            positionY = y or 0,
            positionZ = z or 0,
            _engaged = false,
            _hp = 100,
            _maxHp = 100,
        }
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp) self._hp = hp end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        return a
    end

    -- spawnBattleNpcById's live return surface (makeStarterBattleNpcLookupEntries
    -- in src/map/lua/lua_world_bindings.cpp): changeState/setMod/moveTo only. A
    -- script calling anything else on the fresh handle -- before it is
    -- promoted into the roster below -- fails here the way it crashed
    -- onCreate live (the man0u1 arena softlock: an empty handle
    -- surface nil-called gladiator:changeState/setMod).
    local function makeSpawnHandle(id, rec)
        local a = { actorId = id, positionX = 0.000, positionY = 0.000, positionZ = 0.000 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z)
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- Promotes a spawn handle to the roster surface once it joins
    -- area:getMobs(): isEngaged/getHP/getMaxHP/setHP join
    -- changeState/setMod/moveTo. Mutated in place so identity stays
    -- stable across the onCreate -> onUpdate boundary.
    local function promoteSpawnHandle(a)
        a._engaged = false
        a._hp, a._maxHp = 100, 100
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp) self._hp = hp end
        return a
    end

    -- Hook-only surface: sendMessage/setMod routed to the wrong actor
    -- surface would silently no-op against a roster actor instead.
    local function makeHookPlayer(id, rec)
        local h = { actorId = id }
        h.sendMessage = function(_self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msg', text = text }
        end
        h.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        return h
    end

    local function makeWorld()
        local rec = { ops = {}, spawnIds = {}, directorAdds = {} }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, _area)
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            return makeSpawnHandle(SPAWN_BASE + bnpcId, rec)
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            battleNpcSpawn = bahamut.battleNpcSpawn,
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                    -- Mirrors the real engine: engaging latches the actor
                    -- engaged so a repeat tick does not re-fire the pull.
                    if actor then actor._engaged = true end
                end,
            },
        }

        local area = { runId = 1, _players = {}, _mobs = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.sendGameMessage = function(_self, owner, id, _logType, param)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param }
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        local hookPlayer = makeHookPlayer(HOOK_ID, rec)
        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
        }

        -- onCreate seeds arenaState keyed by the hook player's actorId.
        content.onCreate(hookPlayer, area, director)

        local gladiator = nil
        for i = 1, #rec.directorAdds do
            local m = rec.directorAdds[i]
            if m and m.actorId == GLADIATOR_ID then gladiator = m end
        end

        assert(gladiator, 'onCreate should have spawned and rostered the gladiator')
        -- Promote the onCreate handle before onUpdate reads it from getMobs().
        promoteSpawnHandle(gladiator)

        local player = makeActor(PLAYER_ID, rec, 0, 0, 0)
        area._players = { player }
        area._mobs = { gladiator }

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            gladiator = gladiator,
        }
        w.tick = function() content.onUpdate(hookPlayer, area) end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        return w
    end

    it('onCreate spawns bnpc 36 and applies MinimumHpLock to both combatants', function()
        local w = makeWorld()
        assert(#w.rec.spawnIds == 1 and w.rec.spawnIds[1] == GLADIATOR_BNPC_ID,
            'onCreate should spawnBattleNpcById the gladiator (bnpc 36) exactly once, got '
            .. table.concat(w.rec.spawnIds, ','))

        assert(#w.rec.directorAdds == 3,
            'onCreate should director:addMember exactly 3 times, got ' .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')
        assert(w.rec.directorAdds[3].actorId == GLADIATOR_ID, 'member 3 should be the gladiator')

        assert(opCount(w.rec, isChangeState(GLADIATOR_ID, 2)) == 1,
            'the gladiator should be set to hostile battle stance (changeState 2)')
        assert(opCount(w.rec, isSetMod(GLADIATOR_ID)) == 1,
            'the gladiator should get the MinimumHpLock mod')
        assert(opCount(w.rec, isSetMod(HOOK_ID)) == 1,
            'the player should get the MinimumHpLock mod')
    end)

    it('first onUpdate sighting emits the bound-by-duty banner and engages the gladiator onto the player', function()
        local w = makeWorld()
        w.tick()
        w.tick() -- a repeat tick must not re-fire either latch

        assert(opCount(w.rec, isMsgId(TEXT_BOUND_BY_DUTY)) == 1,
            'the bound-by-duty banner should fire exactly once')
        assert(opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == GLADIATOR_ID and o.target == PLAYER_ID
        end) == 1, 'the gladiator should engage the player exactly once')

        local iBanner = opIndex(w.rec, isMsgId(TEXT_BOUND_BY_DUTY))
        local iEngage = opIndex(w.rec, isTag('engage'))
        assert(iBanner < iEngage,
            'the duty banner must fire before the gladiator engages')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'no round outcome should fire while the player is healthy and time remains')
    end)

    it('pinning the player at 1 HP pacifies the gladiator, restores HP, emits the defeat line, and signals once', function()
        local w = makeWorld()
        w.tick()         -- first sighting: banner + engage
        w.player._hp = 1 -- simulate the fight pinning the player at the floor
        w.tick()         -- the completion tick

        assert(opCount(w.rec, isChangeState(GLADIATOR_ID, 0)) == 1,
            'the gladiator should be pacified (changeState 0) exactly once')
        assert(w.player:getHP() == w.player:getMaxHP(),
            'the player should be restored to full HP for the post-match scene, got '
            .. tostring(w.player:getHP()))
        assert(opCount(w.rec, isMsgText('You are defeated.')) == 1,
            'the defeat line should fire exactly once through the hook player')
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'coliseumFought should signal exactly once')

        local opsBefore = #w.rec.ops
        w.tick() -- post-completion: must be a no-op
        assert(#w.rec.ops == opsBefore,
            'a post-completion onUpdate must not record any further ops, went from '
            .. opsBefore .. ' to ' .. #w.rec.ops)
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'a post-completion onUpdate must not re-signal coliseumFought')
    end)

    it('the round timing out at full HP also pacifies the gladiator and signals coliseumFought once', function()
        local w = makeWorld()
        for _ = 1, ROUND_LIMIT_S do w.tick() end

        assert(w.player:getHP() == 100, 'the player should still be at full HP going into the timeout')
        assert(opCount(w.rec, isChangeState(GLADIATOR_ID, 0)) == 1,
            'the timeout should pacify the gladiator exactly once')
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'the timeout should signal coliseumFought exactly once')

        w.tick()
        w.tick()
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'further post-timeout ticks must not re-signal coliseumFought')
    end)

    -- Belt and braces behind the engine MinimumHpLock clamp: if the gladiator
    -- ever leaves the roster mid-match, the roster lookup would otherwise fail
    -- every tick and the duty would never complete.
    it('a gladiator gone from the roster mid-match completes the round instead of stalling', function()
        local w = makeWorld()
        w.tick()          -- first sighting: banner + engage
        w.area._mobs = {} -- killed despite the lock
        w.tick()          -- the fallback completion tick

        assert(w.player:getHP() == w.player:getMaxHP(),
            'the fallback should restore the player to full HP, got ' .. tostring(w.player:getHP()))
        assert(opCount(w.rec, isMsgText('You are defeated.')) == 1,
            'the fallback should emit the defeat line exactly once')
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'the fallback should signal coliseumFought exactly once')

        w.tick()
        w.tick()
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'further ticks after the fallback must not re-signal coliseumFought')
    end)

    -- No banner means the match never started, so a missing gladiator is a
    -- pre-start roster gap, not a loss.
    it('a missing gladiator before the banner does not complete the round', function()
        local w = makeWorld()
        w.area._mobs = {}
        w.tick()

        assert(opCount(w.rec, isSignal('coliseumFought')) == 0,
            'a pre-start roster gap must not signal coliseumFought')
        assert(opCount(w.rec, isMsgId(TEXT_BOUND_BY_DUTY)) == 0,
            'a pre-start roster gap must not emit the duty banner')
    end)

    it('onAbort before completion also signals coliseumFought exactly once', function()
        local w = makeWorld()
        w.abort()
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'onAbort should signal coliseumFought exactly once')

        w.abort() -- a repeat abort must not re-signal
        assert(opCount(w.rec, isSignal('coliseumFought')) == 1,
            'a repeat onAbort must not re-signal coliseumFought')
    end)
end)

describe('SimpleContentMan0u102 escort contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Central_Thanalan/Court_in_the_Sands.lua'

    local SPAWN_BASE = 20000
    local FLHAMINN_BNPC_ID = 170000
    local CHINCHILLA_BNPC_FIRST, CHINCHILLA_BNPC_LAST = 170001, 170008
    local RING_BNPC_ID = 170009
    local FLHAMINN_ID = SPAWN_BASE + FLHAMINN_BNPC_ID
    local RING_ID = SPAWN_BASE + RING_BNPC_ID
    local PLAYER_ID = 40001
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MINIMUM_HP_LOCK = 114

    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local ESCORT_LIMIT_MINUTES = 30
    local LEAD_DISTANCE = 5.0
    local RUN_STEP = 6.8
    local ARRIVAL_GOAL = { x = 34.800, y = 201.000, z = -480.500 }

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isSetMod(actorId)
        return function(o) return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK end
    end
    local function isChangeState(actorId, state)
        return function(o) return o.tag == 'changestate' and o.actorId == actorId and o.state == state end
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    -- Roster actor (area:getAllies()/getMobs() shape). Used directly
    -- for the player, and as the shape a battle-npc handle is promoted to
    -- once it joins the roster (see makeSpawnHandle/promoteSpawnHandle).
    local function makeActor(id, rec, x, y, z)
        local a =
        {
            actorId = id,
            positionX = x or 0,
            positionY = y or 0,
            positionZ = z or 0,
            moves = {},
            _engaged = false,
        }
        a.moveTo = function(self, tx, ty, tz, rot, state)
            self.moves[#self.moves + 1] =
            { x = tx, y = ty, z = tz, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = tx, ty, tz
        end
        a.isEngaged = function(self) return self._engaged == true end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        return a
    end

    -- spawnBattleNpcById's live return surface (makeStarterBattleNpcLookupEntries
    -- in src/map/lua/lua_world_bindings.cpp): changeState/setMod/moveTo only. A
    -- script calling anything else on the fresh handle -- before it is
    -- promoted into the roster below -- fails here the way it crashed
    -- onCreate live (the man0u1 arena softlock).
    local function makeSpawnHandle(id, rec)
        local a = { actorId = id, positionX = 0.000, positionY = 0.000, positionZ = 0.000, moves = {} }
        a.moveTo = function(self, tx, ty, tz, rot, state)
            self.moves[#self.moves + 1] =
            { x = tx, y = ty, z = tz, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = tx, ty, tz
        end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        return a
    end

    -- Promotes a spawn handle to the roster surface once it joins
    -- area:getAllies()/getMobs(): isEngaged joins changeState/setMod/
    -- moveTo. Mutated in place so identity stays stable across the
    -- onCreate -> onUpdate boundary.
    local function promoteSpawnHandle(a)
        a._engaged = false
        a.isEngaged = function(self) return self._engaged == true end
        return a
    end

    local function makeHookPlayer(id, rec)
        local h = { actorId = id }
        h.sendMessage = function(_self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msg', text = text }
        end
        h.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        return h
    end

    local function makeWorld()
        local rec = { ops = {}, spawnIds = {}, directorAdds = {} }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, _area)
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            return makeSpawnHandle(SPAWN_BASE + bnpcId, rec)
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            assert(type(actor) == 'table' and actor.actorId ~= nil,
                'warpToPublicArea requires the player as its leading argument')
            rec.ops[#rec.ops + 1] =
            {
                tag = 'warp',
                actorId = actor.actorId,
                x = x,
                y = y,
                z = z,
                rot = rot,
            }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            questText = bahamut.questText,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                    if actor then actor._engaged = true end
                end,
            },
        }
        env.bahamut.utils = bahamut.utils

        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, _logType, param)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param }
        end
        area.sendGameMessageLocalizedDisplayName =
            function(_self, owner, id, _logType, displayId)
                rec.ops[#rec.ops + 1] =
                { tag = 'msgLoc', owner = owner, id = id, displayId = displayId }
            end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] =
            { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        local hookPlayer = makeHookPlayer(HOOK_ID, rec)
        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
        }

        content.onCreate(hookPlayer, area, director)

        local flhaminn, ring = nil, nil
        for i = 1, #rec.directorAdds do
            local m = rec.directorAdds[i]
            if m and m.actorId == FLHAMINN_ID then
                flhaminn = m
            elseif m and m.actorId == RING_ID then
                ring = m
            end
        end

        assert(flhaminn, 'onCreate should have spawned and rostered F\'lhaminn')
        assert(ring, 'onCreate should have spawned and rostered the ring')
        -- Promote the onCreate handle before onUpdate reads it from getAllies().
        promoteSpawnHandle(flhaminn)
        promoteSpawnHandle(ring)

        local player = makeActor(PLAYER_ID, rec, 0, 0, 0)

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            flhaminn = flhaminn,
            ring = ring,
        }
        w.setScene = function(playerPos, flhaminnPos, mobs, allies)
            player.positionX, player.positionY, player.positionZ =
                playerPos.x, playerPos.y, playerPos.z
            flhaminn.positionX, flhaminn.positionY, flhaminn.positionZ =
                flhaminnPos.x, flhaminnPos.y, flhaminnPos.z
            ring.positionX, ring.positionY, ring.positionZ =
                flhaminnPos.x, flhaminnPos.y, flhaminnPos.z
            area._players = { player }
            area._mobs = mobs or {}
            area._allies = allies or { flhaminn, ring }
        end
        w.tick = function() content.onUpdate(hookPlayer, area) end
        return w
    end

    it('onCreate spawns F\'lhaminn, eight chinchillas, and the ring, then locks the player at the HP floor', function()
        local w = makeWorld()
        local expectedSpawnIds =
        {
            170000,
            170001,
            170002,
            170003,
            170004,
            170005,
            170006,
            170007,
            170008,
            170009,
        }
        assert(#w.rec.spawnIds == #expectedSpawnIds,
            'onCreate should spawnBattleNpcById exactly ' .. #expectedSpawnIds
            .. ' times, got ' .. #w.rec.spawnIds)
        for i, expected in ipairs(expectedSpawnIds) do
            assert(w.rec.spawnIds[i] == expected,
                'spawn #' .. i .. ' should be bnpcId ' .. expected
                .. ', got ' .. tostring(w.rec.spawnIds[i]))
        end

        assert(#w.rec.directorAdds == 12,
            'onCreate should director:addMember exactly 12 times, got '
            .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')
        assert(w.rec.directorAdds[3].actorId == FLHAMINN_ID, 'member 3 should be F\'lhaminn')
        assert(w.rec.directorAdds[4].actorId == RING_ID, 'member 4 should be the ring')
        for i = 1, 8 do
            assert(w.rec.directorAdds[4 + i].actorId == SPAWN_BASE + CHINCHILLA_BNPC_FIRST - 1 + i,
                'member ' .. (4 + i) .. ' should be chinchilla bnpcId ' .. (CHINCHILLA_BNPC_FIRST - 1 + i))
        end

        assert(opCount(w.rec, isChangeState(FLHAMINN_ID, 0)) == 1,
            'F\'lhaminn should be set to civilian idle (changeState 0)')
        assert(opCount(w.rec, function(o) return o.tag == 'changestate' and o.state == 2 end) == 8,
            'all eight chinchillas should be set to hostile battle stance (changeState 2)')
        assert(opCount(w.rec, isSetMod(HOOK_ID)) == 1,
            'the player should get the MinimumHpLock mod exactly once')
        assert(opCount(w.rec, function(o) return o.tag == 'setmod' end) == 1,
            'only the player should get a MinimumHpLock mod (not F\'lhaminn)')
    end)

    -- The quest side owns the phase advance (its onEventStarted resume
    -- guard treats any resume as success); the content script only signals.
    it('ARRIVAL: reaching the goal with no live threats signals man0u1EscortComplete exactly once, with no setQuestPhase', function()
        local w = makeWorld()
        local g = ARRIVAL_GOAL
        w.setScene({ x = g.x, y = g.y, z = g.z }, { x = g.x, y = g.y, z = g.z - 2 }, {}, nil)
        for _ = 1, 3 do w.tick() end -- repeat post-arrival ticks must stay idempotent

        assert(opCount(w.rec, isTag('setphase')) == 0,
            'arrival must not call area:setQuestPhase; the quest side advances via nextPhase instead')
        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 1,
            'man0u1EscortComplete should signal exactly once across repeated post-arrival ticks')
        assert(opCount(w.rec, isTag('warp')) == 0,
            'arrival must not warp the player (only the FAIL path ejects)')
        assert(opCount(w.rec, isTag('contentFinished')) == 0,
            'arrival must not call contentFinished (only the FAIL path drains via it)')
    end)

    -- escortFail sends no signal at all -- a drained park
    -- would otherwise run the arrival beat on a failed run. The quest-side
    -- resume guard is left with a stale, un-resumed park (see the retry
    -- regression in the quest-script describe block above).
    it('FAIL: F\'lhaminn dropping from the ally roster after being seen does not setQuestPhase, sends no signal, and ejects', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz }, {}, nil)
        w.tick()                    -- tick 1: F'lhaminn present -> sawEscortee latches
        w.area._allies = { w.ring } -- F'lhaminn drops out of the roster
        w.tick()                    -- tick 2: escortFail fires

        assert(opCount(w.rec, isTag('setphase')) == 0,
            'the FAIL path must never call setQuestPhase')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'the FAIL path must not signal man0u1EscortComplete; a signal would resume the quest-side park as success')
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warp'))
        assert(iUnbound and iFin and iWarp,
            'F\'lhaminn dropping out should run the full fail flow')
        assert(iUnbound < iFin and iFin < iWarp,
            'the fail order must be 50012(unbound) -> contentFinished -> warpToPublicArea')
        assert(opCount(w.rec, isTag('warp')) == 1, 'the fail warp fires exactly once')
    end)

    it('FAIL: escort timer expiry does not setQuestPhase, sends no signal, and ejects', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz }, {}, nil)
        for _ = 1, ESCORT_LIMIT_MINUTES * 60 + 5 do w.tick() end

        assert(opCount(w.rec, isTag('setphase')) == 0,
            'the timer FAIL path must never call setQuestPhase')
        assert(opCount(w.rec, isTag('warp')) == 1,
            'the timer fail warp should fire exactly once (state.done latches), got '
            .. opCount(w.rec, isTag('warp')))
        assert(opCount(w.rec, isTag('signal')) == 0,
            'the timer FAIL path must not signal man0u1EscortComplete')
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warp'))
        assert(iUnbound and iFin and iWarp,
            'the timer-fail flow should record 50012, contentFinished, and warp')
        assert(iUnbound < iFin and iFin < iWarp,
            'the fail order must be 50012(unbound) -> contentFinished -> warpToPublicArea')
    end)

    it('the ring follows F\'lhaminn via moveTo on every tick, snapshotting her pre-step position', function()
        local w = makeWorld()
        local px, py, pz = 50, 10, 50
        w.setScene({ x = px, y = py, z = pz }, { x = px - 20, y = py, z = pz }, {}, nil)
        local fx, fy, fz = w.flhaminn.positionX, w.flhaminn.positionY, w.flhaminn.positionZ
        w.tick()

        assert(#w.ring.moves == 1,
            'the ring should record exactly one moveTo per tick, got ' .. #w.ring.moves)
        local mv = w.ring.moves[1]
        assert(mv.x == fx and mv.y == fy and mv.z == fz,
            'the ring should track F\'lhaminn\'s pre-step position, expected ('
            .. fx .. ',' .. fy .. ',' .. fz .. ') got (' .. mv.x .. ',' .. mv.y .. ',' .. mv.z .. ')')
        assert(mv.rot == 0.000 and mv.state == 2,
            'the ring moveTo should use rot 0.0 and moveState 2 (the halo idiom)')

        -- F'lhaminn herself should have advanced toward the player by one
        -- RUN_STEP this same tick -- the ring snapshot above must predate it.
        assert(w.flhaminn.positionX ~= fx,
            'F\'lhaminn should have stepped toward the player this tick')
        local stepLen = math.sqrt((w.flhaminn.positionX - fx) ^ 2 + (w.flhaminn.positionZ - fz) ^ 2)
        assert(math.abs(stepLen - RUN_STEP) <= 0.05,
            'F\'lhaminn should advance one RUN_STEP (6.8), got ' .. stepLen)
    end)

    it('an engaged straggler at the goal releases arrival after the grace', function()
        local w = makeWorld()
        local g = ARRIVAL_GOAL
        local mobId = SPAWN_BASE + CHINCHILLA_BNPC_FIRST
        local straggler = makeActor(mobId, w.rec, g.x, g.y, g.z)
        straggler._engaged = true -- the harness keeps her engaged for the whole test
        w.setScene({ x = g.x, y = g.y, z = g.z }, { x = g.x, y = g.y, z = g.z - 2 },
            { straggler }, nil)

        for _ = 1, 9 do w.tick() end

        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 0,
            'the engaged straggler should still gate arrival before the grace elapses')

        w.tick() -- 10th tick at the goal: ARRIVAL_GRACE_TICKS has now accumulated
        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 1,
            'the grace should release arrival on the 10th tick even though the straggler stays engaged')
    end)

    it('the arrival grace only accumulates at the goal', function()
        local w = makeWorld()
        local g = ARRIVAL_GOAL
        local px, py, pz = g.x + 200, g.y, g.z + 200 -- well outside ARRIVAL_RADIUS
        local mobId = SPAWN_BASE + CHINCHILLA_BNPC_FIRST
        local straggler = makeActor(mobId, w.rec, px, py, pz)
        straggler._engaged = true
        w.setScene({ x = px, y = py, z = pz }, { x = px - 2, y = py, z = pz },
            { straggler }, nil)

        for _ = 1, 30 do w.tick() end

        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 0,
            'no signal should fire while the player stays outside the arrival radius')

        -- Bring the player to the goal; arrivalHoldTicks must restart from
        -- zero rather than resume from the 30 off-goal ticks above.
        w.player.positionX, w.player.positionY, w.player.positionZ = g.x, g.y, g.z
        for _ = 1, 9 do w.tick() end

        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 0,
            'the grace must not be pre-credited from the off-goal ticks')

        w.tick() -- 10th fresh tick at the goal
        assert(opCount(w.rec, isSignal('man0u1EscortComplete')) == 1,
            'the release should land on the 10th fresh at-goal tick, proving arrivalHoldTicks reset while off-goal')
    end)
end)

-- Man1u0 runs on engine hooks, so every advance below is driven through the
-- production dispatch against the real spawn rows rather than a fixture cast.
describe('Man0u1 stranded camp arrival', function()
    local MAN0U1 = bahamut.quest.mainScenario.COURT_IN_THE_SANDS

    it('warps into the camp echo once the rescue cutscene ends', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.CENTRAL_THANALAN,
                mainSkill = 3,
                level = 8,
                quests = { { id = MAN0U1, phase = 70 } },
                completed = { bahamut.quest.mainScenario.FLOWERS_FOR_ALL },
            })
        p.player:seedCharVar('Quest[110010]Prog', 70)
        local triggerActorId = p.app:scriptActorId(bahamut.zone.CENTRAL_THANALAN, 'Man0u1_Camp_Echo_Trig')
        assert(triggerActorId ~= 0, 'the camp echo trigger should resolve from the production spawn rows')

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent080')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN0U1, 70)
        p:assertZone(bahamut.zone.CENTRAL_THANALAN):assertPrivateArea('PrivateAreaMasterPast', 4)
    end)
end)

describe('Man1u0 Golden Sacrifices walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local NOT_REGISTERED = -1

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
    end)

    -- Seeds the journal row and the Prog CharVar together: the quest reads its
    -- phase from Prog, and the harness only seeds the row.
    local function startAt(zoneId, phase)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = 8,
                quests = { { id = MAN1U0, phase = phase } },
                completed = { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS },
            })
        p.player:seedCharVar('Quest[110011]Prog', phase)
        return p
    end

    -- onStart ends the offer scene before its transition, which is only legal
    -- under the 'coroutineComplete' cause the offer resume carries; the real
    -- offer route proves both against the engine's provenance check.
    it('accepts Golden Sacrifices from the production Momodi offer', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ULDAH,
                mainSkill = 3,
                level = 8,
                quests = {},
                completed = { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS },
            })

        p:trigger(p.app:scriptActorId(bahamut.zone.ULDAH, 'Momodi'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEventMomodiStart')

        p:advanceEvent():expectSucceeded()

        p:assertHasQuest(MAN1U0):assertPhase(MAN1U0, 0)
        p:assertZone(bahamut.zone.ULDAH):assertPrivateArea('PrivateAreaMasterPast', 0)
    end)

    -- Each Ossuary advance warps inside the hook that applies it. The echo cast
    -- streams from the ENpc state the session holds at that moment, and a warp
    -- that stays in zone 209 gets no zone-in refresh of its own, so the refresh
    -- the advancing hook queues is the only thing that arms the next trigger
    -- and clears the finished actor's marker.
    it('refreshes the Ossuary ENpc state before each warp', function()
        local YAYAKE = bahamut.enpcClass.YAYAKE
        local HALL_TRIGGER = bahamut.enpcClass.THAUMATURGE_HALL_TRIGGER
        local NIELLE_FRESNE = bahamut.enpcClass.NIELLE_FRESNE
        local p = startAt(bahamut.zone.ULDAH_209, 45)
        local yayakeActorId = p.app:scriptActorId(bahamut.zone.ULDAH_209, 'Yayake')
        local hallTriggerActorId = p.app:scriptActorId(
            bahamut.zone.ULDAH_209, 'Man1u0_Thauma2_Trig', 'PrivateAreaMasterPast', 4)
        local niellefresneActorId = p.app:scriptActorId(
            bahamut.zone.ULDAH_209, 'Man1u0_Niellefresne_Funeral', 'PrivateAreaMasterPast', 4)
        assert(yayakeActorId ~= 0 and hallTriggerActorId ~= 0 and niellefresneActorId ~= 0,
            'the Ossuary cast should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN1U0, YAYAKE, bahamut.questIcon.MAP)

        p:trigger(yayakeActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 50)
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea('PrivateAreaMasterPast', 4)
        -- Yayake stands only in the public zone, so her row survives the
        -- advance as the escaped adventurer's way back into the hall.
        p:assertQuestEnpc(MAN1U0, YAYAKE, bahamut.questIcon.MAP)
        p:assertQuestEnpc(MAN1U0, HALL_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(hallTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 55)
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea('PrivateAreaMasterPast', 4)
        p:assertQuestEnpc(MAN1U0, NIELLE_FRESNE, bahamut.questIcon.MAP)
        -- The hall triggers stay armed through the testimony.
        p:assertQuestEnpc(MAN1U0, HALL_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(niellefresneActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent080')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 60)
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea('PrivateAreaMasterPast', 4)
        -- The testimony re-arms the hall triggers for the farewell scene.
        p:assertQuestEnpc(MAN1U0, HALL_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(hallTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent090')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 65)
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
        p:assertQuestEnpc(MAN1U0, HALL_TRIGGER, NOT_REGISTERED)
        -- The pearl carries SEQ_065, so Yayake is left talkable without a marker.
        p:assertQuestEnpc(MAN1U0, YAYAKE, bahamut.questIcon.NONE)
    end)

    -- The bridge leg crosses no seam, so the pushing session stays in zone 170
    -- and the roadside echo lives under 170 as well.
    it('walks the natural bridge leg in Central Thanalan', function()
        local FLHAMINN_TRIGGER = bahamut.enpcClass.FLHAMINN_TRIGGER
        local BRIDGE_TRIGGER = bahamut.enpcClass.NATURAL_BRIDGE_TRIGGER
        local ASCILIA = bahamut.enpcClass.ASCILIA
        local p = startAt(bahamut.zone.CENTRAL_THANALAN, 28)
        local flhaminnTriggerActorId = p.app:scriptActorId(
            bahamut.zone.CENTRAL_THANALAN, 'Man1u0_Flhaminn_Trig')
        local bridgeTriggerActorId = p.app:scriptActorId(
            bahamut.zone.CENTRAL_THANALAN, 'Man1u0_Bridge_Trig')
        local asciliaActorId = p.app:scriptActorId(
            bahamut.zone.CENTRAL_THANALAN, 'Man1u0_Ascilia', 'PrivateAreaMasterPast', 0)
        assert(flhaminnTriggerActorId ~= 0 and bridgeTriggerActorId ~= 0
            and asciliaActorId ~= 0,
            'the Thanalan cast should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN1U0, FLHAMINN_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(flhaminnTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 30)
        p:assertZone(bahamut.zone.CENTRAL_THANALAN):assertPublicArea()
        p:assertQuestEnpc(MAN1U0, BRIDGE_TRIGGER, bahamut.questIcon.HIDE)
        p:assertQuestEnpc(MAN1U0, FLHAMINN_TRIGGER, NOT_REGISTERED)

        p:trigger(bridgeTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 35)
        p:assertZone(bahamut.zone.CENTRAL_THANALAN):assertPrivateArea('PrivateAreaMasterPast', 0)
        p:assertQuestEnpc(MAN1U0, ASCILIA, bahamut.questIcon.MAP)

        p:trigger(asciliaActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 40)
        p:assertZone(bahamut.zone.CENTRAL_THANALAN):assertPublicArea()
    end)

    -- The Platinum Mirage leg is the one that crosses zones: the hall door asks
    -- the client's own move question, then the lobby and the room are two
    -- private levels of the Merchants Ward.
    it('crosses into the Platinum Mirage echoes', function()
        local p = startAt(bahamut.zone.ULDAH, 10)
        local hallDoorActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Gambhall_Trig')
        assert(hallDoorActorId ~= 0,
            'the gambling hall door should resolve from the production spawn rows')

        p:trigger(hallDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:assertPhase(MAN1U0, 10)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 6)

        local roomTriggerActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man1u0_Room_Trig', 'PrivateAreaMasterPast', 6)
        assert(roomTriggerActorId ~= 0,
            'the gambling room trigger should resolve from the lobby spawn rows')
        p:trigger(roomTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 15)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 7)

        local thancredActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man1u0_Thancred', 'PrivateAreaMasterPast', 7)
        assert(thancredActorId ~= 0,
            'Thancred should resolve from the gambling room spawn rows')
        p:trigger(thancredActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent021')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1U0, 20)
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
    end)
end)

-- Man2u0 runs on engine hooks, so every advance below is driven through the
-- production dispatch against the real spawn rows rather than a fixture cast.
describe('Man2u0 Calamity Cometh walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    -- The Momodi offer sits at FALLBACK, so the two quests that hold higher
    -- priorities on the same bucket have to be off the board to reach it.
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    local CALAMITY_LEVEL = 13

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/battle_npc_spawn.lua')
    end)

    local completedBefore = { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES }

    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte
    -- (src/map/actor/script/script_actor_lookup.cpp).
    local function contentNpcActorId(zoneId, spawnSlot)
        return 1073741824 + (zoneId * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    -- Seeds the journal row and the Prog CharVar together: the quest reads its
    -- phase from Prog, and the harness only seeds the row.
    local function startAt(zoneId, phase)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = CALAMITY_LEVEL,
                quests = { { id = MAN2U0, phase = phase } },
                completed = completedBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN2U0 .. ']Prog', phase)
        return p
    end

    -- onStart ends the offer scene before its transition, which is only legal
    -- under the 'coroutineComplete' cause the offer resume carries; the real
    -- offer route proves both against the engine's provenance check.
    it('accepts Calamity Cometh from the production Momodi offer', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ULDAH,
                mainSkill = 3,
                level = CALAMITY_LEVEL,
                quests = {},
                completed = completedBefore,
            })

        p:trigger(p.app:scriptActorId(bahamut.zone.ULDAH, 'Momodi'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEventMomodiStart')

        p:advanceEvent():expectSucceeded()

        p:assertHasQuest(MAN2U0):assertPhase(MAN2U0, 0)
        -- The Quicksand accept plays where the adventurer stands; Rururaji's
        -- coach is the next beat, not a warp.
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
        p:assertQuestEnpc(MAN2U0, bahamut.enpcClass.RURURAJI, bahamut.questIcon.MAP)
    end)

    -- Rururaji is a chocobo lender first: the template calls the quest's own
    -- coach hook by name and only runs its rental menu when that returns false.
    it('boards the coach through the chocobo-lender template into the duty', function()
        local p = startAt(bahamut.zone.ULDAH, 0)
        local rururajiActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Rururaji')
        assert(rururajiActorId ~= 0,
            'the chocobo lender should resolve from the production spawn rows')

        p:trigger(rururajiActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent005')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN2U0, 10)
        p:assertZone(bahamut.zone.CENTRAL_THANALAN)
    end)

    -- The duty raises minemitesRouted and the director waiter carries the
    -- journal, the unbinding and the ride back to the stables.
    it('routes the minemites and lands the adventurer back at the stables', function()
        local p = startAt(bahamut.zone.CENTRAL_THANALAN, 10)
        local directorId = p:seedDirector('Quest/QuestDirectorMan2u001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan2u001')

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        p:assertWaitSignal('minemitesRouted')
        p:assertPhase(MAN2U0, 10)

        p:driveSignal('minemitesRouted')        -- resume signal -> wait(2) park
        p:assertWaitTime(2)
        p:advanceTime(2.0)                      -- resume wait(2) -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent030 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030')
        p.player:updateEvent(directorId, 5) -- resume delegate -> minemites:routed + eject

        p:assertPhase(MAN2U0, 15)
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
    end)

    -- The door class owns the client's move question, and this route answers
    -- ahead of the door template, so a No has to leave everything where it was.
    it('leaves the adventurer outside the Phrontistery on a declined ward door', function()
        local p = startAt(bahamut.zone.ULDAH_209, 15)
        local wardDoorActorId = p.app:scriptActorId(bahamut.zone.ULDAH_209, 'Ward_Door')
        assert(wardDoorActorId ~= 0,
            'the ward door should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN2U0, bahamut.enpcClass.WARD_DOOR, bahamut.questIcon.HIDE)

        p:trigger(wardDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(0):expectSucceeded()
        p:expectNoDelegatedEvent('processEvent040')
        p:assertPhase(MAN2U0, 15)
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
    end)

    -- The Phrontistery leg crosses a zone seam and then three private levels of
    -- the Merchants Ward, each warp driven by the quest's own hook.
    it('walks the ward door, the sickroom and the corridor collapse', function()
        local p = startAt(bahamut.zone.ULDAH_209, 15)
        local wardDoorActorId = p.app:scriptActorId(bahamut.zone.ULDAH_209, 'Ward_Door')
        assert(wardDoorActorId ~= 0,
            'the ward door should resolve from the production spawn rows')

        p:trigger(wardDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN2U0, 20)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 8)

        local sickroomDoorActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Sickroom_Trig', 'PrivateAreaMasterPast', 8)
        assert(sickroomDoorActorId ~= 0,
            'the sickroom door should resolve from the antechamber spawn rows')
        p:trigger(sickroomDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN2U0, 25)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 9)

        local sickroomExitActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Sickroom_Exit_Trig', 'PrivateAreaMasterPast', 9)
        assert(sickroomExitActorId ~= 0,
            'the sickroom exit should resolve from the sickroom spawn rows')
        p:trigger(sickroomExitActorId, 'pushDefault', 'push'):expectSucceeded()
        p:assertPhase(MAN2U0, 25)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 10)

        local corridorActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Phrontistery_Exit_Trig',
            'PrivateAreaMasterPast', 10)
        assert(corridorActorId ~= 0,
            'the corridor trigger should resolve from the corridor spawn rows')
        p:trigger(corridorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded()
        -- The collapse plays where the adventurer stands and arms Momodi's
        -- pearl instead of moving him.
        p:assertPhase(MAN2U0, 30)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 10)
    end)

    -- The Damielliot scene belongs to the first entry. A later push on the ward
    -- door only walks the adventurer back inside.
    it('re-enters the Phrontistery without replaying the Damielliot scene', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20)
        local wardDoorActorId = p.app:scriptActorId(bahamut.zone.ULDAH_209, 'Ward_Door')
        assert(wardDoorActorId ~= 0,
            'the ward door should resolve from the production spawn rows')

        p:trigger(wardDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:expectNoDelegatedEvent('processEvent040')
        p:assertPhase(MAN2U0, 20)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 8)
        -- The way out beside the landing carries no icon. The sickroom door keeps its cue.
        p:assertQuestEnpc(MAN2U0, bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER, bahamut.questIcon.NONE)
        p:assertQuestEnpc(MAN2U0, bahamut.enpcClass.SICKROOM_TRIGGER, bahamut.questIcon.HIDE)
    end)

    -- PHRONTISTERY_RETURN_TRIGGER hands the adventurer back to ULDAH_209 with
    -- no scene, and the ward door re-admits them the same way it did the
    -- first time; the interior walk to the sickroom then proceeds unchanged.
    it('leaves the Phrontistery, re-enters, and walks back to the sickroom', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20)
        local wardDoorActorId = p.app:scriptActorId(bahamut.zone.ULDAH_209, 'Ward_Door')
        assert(wardDoorActorId ~= 0,
            'the ward door should resolve from the production spawn rows')

        p:trigger(wardDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:expectNoDelegatedEvent('processEvent040')
        p:assertPhase(MAN2U0, 20)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 8)

        local wardExitActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Ward_Exit_Trig', 'PrivateAreaMasterPast', 8)
        assert(wardExitActorId ~= 0,
            'the ward exit should resolve from the antechamber spawn rows')
        p:trigger(wardExitActorId, 'pushDefault', 'push'):expectSucceeded()
        p:assertPhase(MAN2U0, 20)
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()

        p:trigger(wardDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:expectNoDelegatedEvent('processEvent040')
        p:assertPhase(MAN2U0, 20)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 8)

        local sickroomDoorActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Sickroom_Trig', 'PrivateAreaMasterPast', 8)
        assert(sickroomDoorActorId ~= 0,
            'the sickroom door should resolve from the antechamber spawn rows')
        p:trigger(sickroomDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN2U0, 25)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 9)

        local sickroomExitActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man2u0_Sickroom_Exit_Trig', 'PrivateAreaMasterPast', 9)
        assert(sickroomExitActorId ~= 0,
            'the sickroom exit should resolve from the sickroom spawn rows')
        p:trigger(sickroomExitActorId, 'pushDefault', 'push'):expectSucceeded()
        p:assertPhase(MAN2U0, 25)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('PrivateAreaMasterPast', 10)
    end)

    -- The crypt chain closes the story on its own warp: the client is walked
    -- from the crypt echo to the Quicksand awakening in one handler.
    it('walks the crypt chain to the Quicksand awakening', function()
        local p = startAt(bahamut.zone.ULDAH_209, 45)
        local cryptTriggerActorId = p.app:scriptActorId(
            bahamut.zone.ULDAH_209, 'Man2u0_Crypt_Trig', 'PrivateAreaMasterPast', 7)
        assert(cryptTriggerActorId ~= 0,
            'the crypt gate should resolve from the Ossuary spawn rows')

        p:trigger(cryptTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent085')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN2U0, 55)
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
    end)

    -- Momodi pays the tale out at the Quicksand once the crypt chain lands
    -- there, the shape Baderon and Miounne use for their own turn-ins.
    it('turns the tale in to Momodi at the Quicksand', function()
        local p = startAt(bahamut.zone.ULDAH, 55)
        local momodiActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Momodi')
        assert(momodiActorId ~= 0,
            'Momodi should resolve from the production spawn rows')

        p:trigger(momodiActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEventSystemMessage')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN2U0)
    end)

    -- The gold dust is handed over on a talk inside the duty, where
    -- Niellefresne is a battle NPC on the content roster rather than an ENpc:
    -- the engine resolves his ally template from the roster's spawn metadata
    -- and the template routes the talk to the quest section keyed on his
    -- roster name. seedContentArea attaches that metadata the way the spawn
    -- paths do, so the whole route is walked here.
    it('hands over the gold dust on a talk to the Niellefresne the duty spawned', function()
        local p = startAt(bahamut.zone.CENTRAL_THANALAN, 10)
        local directorId = p:seedDirector('Quest/QuestDirectorMan2u001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan2u001')

        local niellefresneActorId = contentNpcActorId(
            bahamut.zone.CENTRAL_THANALAN, bahamut.battleNpcSpawn.CENTRAL_THANALAN.NIELLE_FRESNE_1)
        p:trigger(niellefresneActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent005_3')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN2U0, 10)
    end)
end)

-- Man200 runs on engine hooks and one quest-owned template hook, so every
-- advance below is driven through the production dispatch against the real
-- spawn rows rather than a fixture cast.
describe('Man200 Fade to White walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110013: the quest gates on class level 18.
    local FADE_TO_WHITE_LEVEL = 18
    -- The ward menu answers with the quest area's place name, which is the
    -- Ul'dah row of CITY_INFO in scripts/actor_templates/object/MarketEntrance.lua.
    local MERCHANTS_WARD_PLACE_NAME = 3095
    -- One of the shipped companion presets, with actor_class_graphic.base 4.
    local COMPANION_CLASS_ID = 1070005
    local COMPANION_SKIN = 5
    local COMPANION_PERSONALITY = 4

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
    end)

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0 }

    -- Seeds the journal row and the Prog CharVar together: the quest reads its
    -- phase from Prog, and the harness only seeds the row.
    local function startAt(zoneId, phase)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = FADE_TO_WHITE_LEVEL,
                quests = { { id = MAN200, phase = phase } },
                completed = completedBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN200 .. ']Prog', phase)
        return p
    end

    -- The ward menu owns the choice loop, so the quest hands the template a
    -- hook by name and the template only warps when that hook declines.
    it('accepts Fade to White from the production ward menu', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ULDAH,
                mainSkill = 3,
                level = FADE_TO_WHITE_LEVEL,
                quests = {},
                completed = completedBefore,
            })
        local entranceActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Market_Entrance_Uldah')
        assert(entranceActorId ~= 0,
            'the market entrance should resolve from the production spawn rows')

        p:trigger(entranceActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('eventPushChoiceAreaOrQuest')
        p:advanceEvent(MERCHANTS_WARD_PLACE_NAME)
            :expectSucceeded()
            :expectDelegatedEvent('pE00')
        p:advanceEvent():expectSucceeded()

        p:assertHasQuest(MAN200):assertPhase(MAN200, 0)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
        p:assertQuestEnpc(MAN200, bahamut.enpcClass.OFFICE_WEST_DOOR, bahamut.questIcon.HIDE)
    end)

    -- The Solar door plays the audience scene on the way in and walks the
    -- adventurer to the same spot on every later push.
    it('walks the Solar door into the audience and back again', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 0)
        local westDoorActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door')
        assert(westDoorActorId ~= 0,
            'the west office door should resolve from the production spawn rows')

        p:trigger(westDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN200, 5)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
        p:assertQuestEnpc(MAN200, bahamut.enpcClass.MINFILIA, bahamut.questIcon.MAP)

        -- The scene belongs to the first push; a later one only moves him.
        p:trigger(westDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:expectNoDelegatedEvent('pE10')
        p:assertPhase(MAN200, 5)
    end)

    -- Minfilia holds two talks: the audience the Echo opens, and the
    -- invitation to walk the Path.
    it('recounts the Echo and joins the Path with Minfilia', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 5)
        local minfiliaActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Merchward_Minfilia')
        assert(minfiliaActorId ~= 0,
            'Minfilia should resolve from the production spawn rows')

        p:trigger(minfiliaActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent(1):expectSucceeded()
        p:assertPhase(MAN200, 10)

        p:trigger(minfiliaActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE25')
        p:advanceEvent(1):expectSucceeded()
        p:assertPhase(MAN200, 20)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
        p:assertQuestEnpc(MAN200, bahamut.enpcClass.TATARU, bahamut.questIcon.MAP)
    end)

    -- The client picks the preset and answers its actor class id; the server
    -- stores the skin and derives the personality from the graphic row.
    it('stores the skin and the derived personality from Tataru\'s register', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 20)
        local tataruActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        assert(tataruActorId ~= 0,
            'Tataru should resolve from the production spawn rows')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processSnpcSelect')
        p:advanceEvent(COMPANION_CLASS_ID):expectSucceeded()
        p:assertPhase(MAN200, 25)

        assert(p.player:getSNpcSkin() == COMPANION_SKIN,
            'the stored skin is the preset id offset from the band base, got '
            .. tostring(p.player:getSNpcSkin()))
        assert(p.player:getSNpcPersonality() == COMPANION_PERSONALITY,
            'the stored personality is the graphic row base, not the class band, got '
            .. tostring(p.player:getSNpcPersonality()))

        -- A second talk reopens past the introduction the client already played.
        p:trigger(tataruActorId, 'talkDefault', 'talk'):expectSucceeded()
        p:expectNoDelegatedEvent('processSnpcSelect')
    end)

    -- Tataru rings the moment the adventurer steps into any of the three
    -- guilds; the read moves the journal, so every entrance is its own push.
    it('rings the Path pearl at every Quicksand entrance in Ul\'dah', function()
        local p = startAt(bahamut.zone.ULDAH, 25)
        local triggerActorIds = {}
        for _, uniqueId in ipairs(
            { 'Man200_Quicksand_Trig', 'Man200_Quicksand2_Trig', 'Man200_Quicksand3_Trig' }) do
            local actorId = p.app:scriptActorId(bahamut.zone.ULDAH, uniqueId)
            assert(actorId ~= 0,
                'the guild pearl trigger ' .. uniqueId
                .. ' should resolve from the production spawn rows')
            triggerActorIds[#triggerActorIds + 1] = actorId
        end

        p:assertQuestEnpc(MAN200, bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER,
            bahamut.questIcon.HIDE)

        for _, actorId in ipairs(triggerActorIds) do
            p:trigger(actorId, 'pushDefault', 'push'):expectSucceeded()
        end

        p:assertPhase(MAN200, 25)
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
    end)

    it('rings the Path pearl at every Drowning Wench entrance in Limsa Lominsa', function()
        local p = startAt(bahamut.zone.LIMSA_LOMINSA, 25)
        local triggerActorIds = {}
        for _, uniqueId in ipairs(
            { 'Man200_Drowning_Wench_Trig', 'Man200_Drowning_Wench2_Trig', 'Man200_Drowning_Wench3_Trig' }) do
            local actorId = p.app:scriptActorId(bahamut.zone.LIMSA_LOMINSA, uniqueId)
            assert(actorId ~= 0,
                'the guild pearl trigger ' .. uniqueId
                .. ' should resolve from the production spawn rows')
            triggerActorIds[#triggerActorIds + 1] = actorId
        end

        p:assertQuestEnpc(MAN200, bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER,
            bahamut.questIcon.HIDE)

        for _, actorId in ipairs(triggerActorIds) do
            p:trigger(actorId, 'pushDefault', 'push'):expectSucceeded()
        end

        p:assertPhase(MAN200, 25)
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
    end)

    it('rings the Path pearl at the Carline Canopy entrance in Gridania', function()
        local p = startAt(bahamut.zone.GRIDANIA, 25)
        local guildTriggerActorId = p.app:scriptActorId(
            bahamut.zone.GRIDANIA, 'Man200_Carline_Canopy_Trig')
        assert(guildTriggerActorId ~= 0,
            'the guild pearl trigger should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN200, bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER,
            bahamut.questIcon.HIDE)

        p:trigger(guildTriggerActorId, 'pushDefault', 'push'):expectSucceeded()
        p:assertPhase(MAN200, 25)
        p:assertZone(bahamut.zone.GRIDANIA):assertPublicArea()
    end)

    -- The naming duty is the ward's own simple content area, entered on the
    -- warp flush the notice kick rides.
    it('hands the adventurer into the naming duty on Tataru\'s ask', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 27)
        local tataruActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        assert(tataruActorId ~= 0,
            'Tataru should resolve from the production spawn rows')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE050')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN200, 27)
        p:assertZone(bahamut.zone.MERCHANTS_WARD)
    end)

    -- The notice arms the client's veil, the delegate dismisses it, the
    -- heartbeat's signal drives the unbinding and the ride back.
    it('dismisses the loading veil and returns the named adventurer to the Sands', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 27)
        local directorId = p:seedDirector('Quest/QuestDirectorEventMan20001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContent30080')

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        p:assertWaitSignal('companionNamed')
        p:assertPhase(MAN200, 27)

        p.player:seedCharVar('Quest[' .. MAN200 .. ']CompanionNamed', 1)
        p:driveSignal('companionNamed')         -- resume signal -> wait(2) park
        p:assertWaitTime(2)
        p:advanceTime(2.0)                      -- resume wait(2) -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> updateENpcs + eject
            :expectSucceeded()

        p:assertPhase(MAN200, 27)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
    end)

    -- A declined ask leaves the adventurer in the Sands. Its own case: one
    -- walkthrough player per case, since two fixtures share one schema.
    it('leaves the adventurer in the Sands on a declined naming ask', function()
        local declined = startAt(bahamut.zone.MERCHANTS_WARD, 27)
        local tataruActorId = declined.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        declined:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        declined:advanceEvent(0):expectSucceeded()
        declined:expectNoDelegatedEvent('pE050')
        declined:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
    end)

    -- Momodi pays the tale out at the Quicksand once the companion carries a
    -- name, and the sequel is granted from the same turn-in.
    it('turns the tale in to Momodi with a named companion', function()
        local p = startAt(bahamut.zone.ULDAH, 27)
        p.player:seedCharVar('Quest[' .. MAN200 .. ']CompanionNamed', 1)
        local momodiActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Momodi')
        assert(momodiActorId ~= 0,
            'Momodi should resolve from the production spawn rows')

        p:trigger(momodiActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE060')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN200)
        p:assertHasQuest(bahamut.quest.mainScenario.TOGETHER_WE_STAND)
    end)
end)

-- Man206 runs on engine hooks, a director waiter and one content script, so the
-- beats below are driven through the production dispatch against the real spawn
-- rows rather than a fixture cast.
describe('Man206 Together We Stand walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110014: the quest gates on class level 22.
    local TOGETHER_WE_STAND_LEVEL = 22
    -- The Man206 roster lives in the zone 181 level-11 copy, rows 1441-1459.
    local SANDS_AREA = 'PrivateAreaMasterPast'
    local SANDS_AREA_TYPE = 11

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
    end)

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200 }

    -- Seeds the journal row and the Prog CharVar together: the quest reads its
    -- phase from Prog, and the harness only seeds the row.
    local function startAt(zoneId, phase)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = TOGETHER_WE_STAND_LEVEL,
                quests = { { id = MAN206, phase = phase } },
                completed = completedBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN206 .. ']Prog', phase)
        return p
    end

    -- Puts the adventurer in the grove duty's director seat: the content area
    -- the camp trigger builds, with the waiter armed on its notice.
    local function seedGroveDuty(p)
        local directorId = p:seedDirector('Quest/QuestDirectorMan20601')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan20601')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        return directorId
    end

    -- The archway is this quest's only way into the copy that holds its roster,
    -- so the push has to land in the private area and not the public Sands.
    it('walks the archway into the level-11 Waking Sands', function()
        local p = startAt(bahamut.zone.ULDAH, 5)
        local entranceActorId = p.app:scriptActorId(bahamut.zone.ULDAH, 'Market_Entrance_Uldah')
        assert(entranceActorId ~= 0,
            'the market entrance should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN206, bahamut.enpcClass.MARKET_ENTRANCE, bahamut.questIcon.HIDE)

        p:trigger(entranceActorId, 'pushDefault', 'push'):expectSucceeded()

        p:assertPhase(MAN206, 5)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(SANDS_AREA, SANDS_AREA_TYPE)
        for _, uniqueId in ipairs(
            { 'Man206_Ws_Minfilia', 'Man206_Ws_Tataru',
                'Man206_Ws_Zoxio', 'Man206_Ws_Diluxio', 'Man206_Ws_Almxio',
            }) do
            assert(p.app:scriptActorId(bahamut.zone.MERCHANTS_WARD, uniqueId,
                    SANDS_AREA, SANDS_AREA_TYPE) ~= 0,
                uniqueId .. ' should resolve from the level-11 spawn rows')
        end
    end)

    -- The door class asks the client's own move question before it moves
    -- anyone, and the office door replays it ahead of the audience scene.
    it('asks before the west office door plays the audience scene', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = TOGETHER_WE_STAND_LEVEL,
                quests = { { id = MAN206, phase = 0 } },
                completed = completedBefore,
                privateArea = SANDS_AREA,
                privateAreaType = SANDS_AREA_TYPE,
            })
        p.player:seedCharVar('Quest[' .. MAN206 .. ']Prog', 0)
        local westDoorActorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man206_Ws_Office_W_Door', SANDS_AREA, SANDS_AREA_TYPE)
        assert(westDoorActorId ~= 0,
            'the west office door should resolve from the level-11 spawn rows')

        p:trigger(westDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('processEventUdowntownrectStart')
        p:advanceEvent():expectSucceeded()

        p:assertNamedFlag(MAN206, 'OfficeSceneSeen', true)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(SANDS_AREA, SANDS_AREA_TYPE)
    end)

    -- The camp trigger is the duty entrance; the plea plays once and the launch
    -- rides the warp flush behind it.
    it('takes the sylphs\' plea at Camp Nine Ivies into the grove duty', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 15)
        local campTriggerActorId = p.app:scriptActorId(
            bahamut.zone.EAST_SHROUD, 'Man206_Nineivies_Trig')
        assert(campTriggerActorId ~= 0,
            'the camp trigger should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN206, bahamut.enpcClass.CNJ_GUILD_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(campTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE13')
        p:advanceEvent(1):expectSucceeded()

        p:assertPhase(MAN206, 20)
        p:assertNamedFlag(MAN206, 'NineIviesSceneSeen', true)
        p:assertZone(bahamut.zone.EAST_SHROUD)
    end)

    -- A declined ask leaves the adventurer at the camp. Its own case: one
    -- walkthrough player per case, since two fixtures share one schema.
    it('leaves the adventurer at the camp on a declined duty ask', function()
        local declined = startAt(bahamut.zone.EAST_SHROUD, 15)
        local campTriggerActorId = declined.app:scriptActorId(
            bahamut.zone.EAST_SHROUD, 'Man206_Nineivies_Trig')
        declined:trigger(campTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        declined:advanceEvent(0):expectSucceeded()
        declined:expectNoDelegatedEvent('pE13')
        declined:assertPhase(MAN206, 15)
        declined:assertZone(bahamut.zone.EAST_SHROUD):assertPublicArea()
    end)

    -- The notice arms the client's veil, the delegate dismisses it, and the
    -- content script's signal drives the grove scene from the park.
    it('dismisses the loading veil and plays the grove scene on its signal', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 20)
        local directorId = seedGroveDuty(p)
        p:assertWaitSignal('man206GroveScene')

        p:driveSignal('man206GroveScene')       -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent016 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent016')
        p.player:updateEvent(directorId, 5) -- resume delegate -> flag + re-park

        p:assertNamedFlag(MAN206, 'GroveSceneSeen', true)
        p:assertPhase(MAN206, 20)
        p:assertQuestEnpc(MAN206, bahamut.enpcClass.DOKIXIA, bahamut.questIcon.HIDE)
        p:assertWaitSignal('man206GroveScene')
    end)

    -- The podling is the only beat that moves the journal without the Prog, so
    -- the waiter must hand it over and leave the phase where the duty needs it.
    it('grants the podling on the pickup signal with the Prog held at 20', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 20)
        p.player:seedCharVar('Quest[' .. MAN206 .. ']GroveSceneSeen', 1)
        local directorId = seedGroveDuty(p)

        p:driveSignal('man206PodlingPickup')    -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE20 park
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p.player:updateEvent(directorId, 5) -- resume delegate -> item, status, flag

        p:assertNamedFlag(MAN206, 'CarryingPodling', true)
        -- The waiter writes the journal-only 25 and the Prog holds at 20.
        p:assertPhase(MAN206, 25)
        assert(p.player:getCharVar('Quest[' .. MAN206 .. ']Prog') == 20,
            'the pickup holds the Prog at 20')
        p:assertQuestEnpc(MAN206, bahamut.enpcClass.FLAXIO, bahamut.questIcon.HIDE)
        p:assertWaitSignal('man206PodlingDelivered')
    end)

    -- The delivery is the duty's own exit: it advances, unbinds and rides the
    -- adventurer out to the public camp in one resume.
    it('hands the podling over and rides out to the public East Shroud', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 20)
        p.player:seedCharVar('Quest[' .. MAN206 .. ']GroveSceneSeen', 1)
        p.player:seedCharVar('Quest[' .. MAN206 .. ']CarryingPodling', 1)
        local directorId = seedGroveDuty(p)
        p:assertWaitSignal('man206PodlingDelivered')

        p:driveSignal('man206PodlingDelivered') -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE30 park
            :expectSucceeded()
            :expectDelegatedEvent('pE30')
        p.player:updateEvent(directorId, 5) -- resume delegate -> advance + eject

        p:assertPhase(MAN206, 30)
        p:assertNamedFlag(MAN206, 'CarryingPodling', false)
        p:assertZone(bahamut.zone.EAST_SHROUD):assertPublicArea()
    end)

    -- Tataru pays the tale out inside the level-11 copy, so the turn-in route is
    -- keyed on her spawn there and not the public 181 one.
    local function startAtTurnIn()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = TOGETHER_WE_STAND_LEVEL,
                quests = { { id = MAN206, phase = 30 } },
                completed = completedBefore,
                privateArea = SANDS_AREA,
                privateAreaType = SANDS_AREA_TYPE,
            })
        p.player:seedCharVar('Quest[' .. MAN206 .. ']Prog', 30)
        return p
    end

    local function tataruActorId(p)
        local actorId = p.app:scriptActorId(
            bahamut.zone.MERCHANTS_WARD, 'Man206_Ws_Tataru', SANDS_AREA, SANDS_AREA_TYPE)
        assert(actorId ~= 0, 'Tataru should resolve from the level-11 spawn rows')
        return actorId
    end

    -- The reward panel fades in only after a warp, so the turn-in scene ends on
    -- the ride out to the Merchant Wards and the notice pays on the far side.
    it('rides the turn-in scene out to Ul\'dah before any reward', function()
        local p = startAtTurnIn()

        p:trigger(tataruActorId(p), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa')

        p:assertNamedFlag(MAN206, 'RewardSceneSeen', true)
        p:assertHasQuest(MAN206):assertPhase(MAN206, 30)
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
    end)

    it('pays the reward from the after-warp notice and completes the tale', function()
        local p = startAtTurnIn()

        p:trigger(tataruActorId(p), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH)

        -- The turn-in names the destination zone, so the director it minted
        -- rides the arrival bundle and the case drives that one.
        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0,
            'the turn-in\'s own after-warp director should survive the zone-in')
        -- The veil lift comes first, and the reward panel is asked on its answer.
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN206)
    end)

    -- A notice lost on the way out leaves the scene seen and the reward owed,
    -- so the next Tataru talk has to pay it instead of replaying the scene.
    it('pays the reward from the fallback Tataru talk when the notice is lost', function()
        local p = startAtTurnIn()
        p.player:seedCharVar('Quest[' .. MAN206 .. ']RewardSceneSeen', 1)
        p:assertNamedFlag(MAN206, 'RewardSceneSeen', true)

        p:trigger(tataruActorId(p), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('sqrwa')
            :expectNoDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN206)
    end)
end)

describe('SimpleContentMan2u001 fight onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/item.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Central_Thanalan/Calamity_Cometh.lua'

    local ZONE = bahamut.zone.CENTRAL_THANALAN
    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte, and the
    -- content script recovers the slot from the actor id that way.
    local function contentNpcActorId(spawnSlot)
        return 1073741824 + (ZONE * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    local NIELLEFRESNE_BNPC_ID = bahamut.battleNpcSpawn.CENTRAL_THANALAN.NIELLE_FRESNE_1
    local GREINFARR_BNPC_ID = bahamut.battleNpcSpawn.CENTRAL_THANALAN.GREINFARR_1
    local MINEMITE_BNPC_IDS =
    {
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_1,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_2,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_3,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_4,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_5,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_6,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_7,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_8,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_9,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_10,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_11,
        bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_12,
    }
    local NIELLEFRESNE_ID = contentNpcActorId(NIELLEFRESNE_BNPC_ID)
    local GREINFARR_ID = contentNpcActorId(GREINFARR_BNPC_ID)

    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry and the enmity subject
    -- Hook and roster objects share an actor id but expose different methods
    -- (SimpleContentMan2g001 fight precedent in gridania.lua).
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local QUEST_ACTOR_ID = bahamut.actorId.QUEST_MASK + MAN2U0

    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENGAGED = bahamut.gameMessage.MOB_ENGAGED
    local TEXT_DEFEATED = bahamut.gameMessage.MOB_DEFEATED
    local TEXT_WIPE = bahamut.gameMessage.M51_PARTY_DEFEATED_DUTY_WILL_NOW
    local TEXT_BARK = bahamut.questText.calamityCometh.LURE_BLOODY_THINGS_ILL_SEE
    local TEXT_WIN = bahamut.questText.calamityCometh.SHE_MUST_TAKEN_PHRONTISTERY_QUICKLY
    -- Rows 176 to 178 of the client man2u0 sheet are absent from
    -- data/quest_texts.yaml, so the ids are written out here. The item id is
    -- the parameter this tree sends and the layout is unverified, because no
    -- capture of the request exists.
    local TEXT_DUST_CLOSE = 176
    local TEXT_DUST_NO_EFFECT = 177
    local TEXT_DUST_WEARS_OFF = 178
    local DUST_ITEM = bahamut.item.NIELLEFRESNES_GOLD_DUST
    local DUST_RANGE_YALMS = 10.0
    local DUST_SECONDS = 20

    local DUTY_LIMIT_S = 30 * 60
    local AFTER_WIN_GRACE_S = 15 * 60
    local WIN_RESEND_S = 5
    local FIRST_WAVE_S = 10
    local WAVE_INTERVAL_S = 22
    local LIVE_CAP = 2
    local TOTAL_MINEMITES = 12
    local SPAWN_GRACE_S = 10
    local ALLY_STRIKE_DAMAGE = 60
    local ALLY_STRIKE_INTERVAL_S = 8
    local GREINFARR_BARK_S = 40
    local REMIND_20_S = 600
    local REMIND_10_S = 1200
    local REMIND_5_S = 1500

    local NIELLEFRESNE_HP = 2000
    local GREINFARR_HP = 3000
    local MINEMITE_HP = 420
    local PLAYER_MAX_HP = 100
    local MINIMUM_HP_LOCK = 114
    local WIN_SIGNAL = 'minemitesRouted'

    -- The Calamity Cometh mob_spawn_locations rows: the two allies over the
    -- wounded, and the twelve minemite marks on the ring around the landing.
    local NIELLEFRESNE_POS = { x = -119.108, y = 215.858, z = -770.667 }
    local GREINFARR_POS = { x = -116.000, y = 215.623, z = -764.000 }
    local MINEMITE_POS =
    {
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_1] = { x = -94.500, y = 215.811, z = -768.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_2] = { x = -97.715, y = 215.495, z = -756.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_3] = { x = -106.500, y = 210.472, z = -747.715 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_4] = { x = -118.500, y = 215.312, z = -744.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_5] = { x = -130.500, y = 216.237, z = -747.715 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_6] = { x = -139.285, y = 215.623, z = -756.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_7] = { x = -142.500, y = 215.987, z = -768.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_8] = { x = -139.285, y = 216.527, z = -780.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_9] = { x = -130.500, y = 216.694, z = -789.285 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_10] = { x = -118.500, y = 216.666, z = -792.500 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_11] = { x = -106.500, y = 220.608, z = -789.285 },
        [bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_12] = { x = -97.715, y = 216.687, z = -780.500 },
    }
    -- The landing the quest's own changeZoneContent gives the adventurer, and
    -- the stables every fail path ejects him to.
    local DUTY_ENTRY_POS = { x = -117.242, y = 215.653, z = -769.757 }
    local STABLES_POS = { x = -36.571, y = 192.000, z = 19.598, rot = -3.019 }

    local function approx(a, b, eps)
        return type(a) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgParam(id, param)
        return function(o) return o.tag == 'msg' and o.id == id and o.param == param end
    end
    local function isDialogue(id)
        return function(o) return o.tag == 'msg' and o.owner == QUEST_ACTOR_ID and o.id == id end
    end
    -- The item id is the parameter this tree sends for rows 176 to 178. Row
    -- 177 also names the refused target, so the display name id follows it.
    local function isDustMsg(id)
        return function(o)
            return o.tag == 'msg' and o.owner == QUEST_ACTOR_ID and o.id == id
                and o.param == DUST_ITEM
        end
    end
    local function isDustMsgAt(id, displayNameId)
        return function(o)
            return o.tag == 'msg' and o.owner == QUEST_ACTOR_ID and o.id == id
                and o.param == DUST_ITEM and o.param2 == displayNameId
        end
    end
    local function isMsgLoc(id, displayId)
        return function(o) return o.tag == 'msgLoc' and o.id == id and o.displayId == displayId end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isEngage(actorId, targetId)
        return function(o) return o.tag == 'engage' and o.actor == actorId and o.target == targetId end
    end
    local function isSetMod(actorId)
        return function(o) return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK end
    end
    local function isChangeState(actorId, state)
        return function(o) return o.tag == 'changestate' and o.actorId == actorId and o.state == state end
    end
    local function isSetCharVar(name, value)
        return function(o) return o.tag == 'setCharVar' and o.name == name and o.value == value end
    end
    local function isHookHeal()
        return function(o)
            return o.tag == 'sethp' and o.surface == 'hook' and o.actorId == HOOK_ID
                and o.hp == PLAYER_MAX_HP
        end
    end
    -- The objective line has no game message of its own, so it is matched on
    -- the text the content script sends.
    local function isText(needle)
        return function(o)
            return o.tag == 'msgText' and type(o.text) == 'string'
                and o.text:find(needle, 1, true) ~= nil
        end
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    -- Roster actor (area:getAllies()/getMobs() shape). rotation and
    -- clearEnmity are part of that surface, so a stealth script reading a
    -- facing vector or dropping enmity resolves here and not against nil.
    local function makeActor(id, rec, hp)
        local a =
        {
            actorId = id,
            positionX = 0.000,
            positionY = 0.000,
            positionZ = 0.000,
            rotation = 0.000,
            _engaged = false,
            _hp = hp or 100,
            _maxHp = hp or 100,
        }
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, value)
            self._hp = value
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = value, surface = 'roster' }
        end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.clearEnmity = function(self)
            self._engaged = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        return a
    end

    -- The roster player: the owner the content reads out of area:getPlayers().
    local function makeRosterPlayer(id, rec)
        local a = makeActor(id, rec, PLAYER_MAX_HP)
        a.getName = function() return 'Wandering Adventurer' end
        a.sendMessage = function(self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msgText', actorId = self.actorId, text = text, surface = 'roster' }
        end
        return a
    end

    -- spawnBattleNpcById's live return surface: changeState/setMod/moveTo only.
    local function makeSpawnHandle(id, rec)
        local a = { actorId = id, positionX = 0.000, positionY = 0.000, positionZ = 0.000 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z)
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- Promotes a spawn handle to the roster surface once it joins getAllies()
    -- or getMobs(). Mutated in place so identity stays stable across the
    -- onCreate -> onUpdate boundary.
    local function promoteSpawnHandle(a, rec, hp, post)
        a._engaged = false
        a._hp, a._maxHp = hp, hp
        a.positionX, a.positionY, a.positionZ = post.x, post.y, post.z
        a.rotation = post.rot or 0
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, value)
            self._hp = value
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = value, surface = 'roster' }
        end
        a.clearEnmity = function(self)
            self._engaged = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        return a
    end

    -- Hook-only surface (the starterPlayer handle): setMod and the party seats
    -- in onCreate, the objective line, and the full-handle heal on the fail path.
    local function makeHookPlayer(id, rec)
        local h = { actorId = id, _hp = PLAYER_MAX_HP, _maxHp = PLAYER_MAX_HP }
        h.currentParty =
        {
            addMember = function(_self, memberActorId)
                rec.ops[#rec.ops + 1] = { tag = 'party', actorId = memberActorId }
            end,
        }
        h.getName = function() return 'Wandering Adventurer' end
        h.sendMessage = function(self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msgText', actorId = self.actorId, text = text, surface = 'hook' }
        end
        h.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        h.getHP = function(self) return self._hp end
        h.getMaxHP = function(self) return self._maxHp end
        h.setHP = function(self, value)
            self._hp = value
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = value, surface = 'hook' }
        end
        return h
    end

    local function makeWorld()
        local rec =
        {
            ops = {},
            spawnIds = {},
            spawnHandles = {},
            directorAdds = {},
            questLookups = {},
            charVars = {},
            spawnedActors = {},
        }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, _area)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            local handle = makeSpawnHandle(contentNpcActorId(bnpcId), rec)
            rec.spawnHandles[bnpcId] = handle
            return handle
        end
        worldManager.changeZone = function(_self, actor, area, level, spawnType, x, y, z, rot, zoneId)
            assert(type(actor) == 'table' and actor.actorId ~= nil,
                'changeZone requires the player handle as its leading argument')
            rec.ops[#rec.ops + 1] =
            {
                tag = 'changeZone',
                actorId = actor.actorId,
                zoneId = zoneId,
                area = area,
                level = level,
                spawnType = spawnType,
                x = x,
                y = y,
                z = z,
                rot = rot,
            }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The dust channel: the quest's own in-duty talk writes the var and the
        -- fight reads it every tick to pick the next enmity target.
        env.Quest =
        {
            getByQuestId = function(id)
                rec.questLookups[#rec.questLookups + 1] = id
                return
                {
                    setCharVar = function(_self, subject, name, value)
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] =
                        {
                            tag = 'setCharVar',
                            actorId = subject and subject.actorId,
                            name = name,
                            value = value,
                        }
                    end,
                    getCharVar = function(_self, _subject, name)
                        return rec.charVars[name] or 0
                    end,
                }
            end,
        }
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            questText = bahamut.questText,
            enpcClass = bahamut.enpcClass,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            item = bahamut.item,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                    -- Mirrors the real engine: engaging latches the actor
                    -- engaged so a repeat tick does not re-fire the pull.
                    if actor then actor._engaged = true end
                end,
            },
        }
        env.bahamut.utils = bahamut.utils

        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, _logType, param, param2)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param, param2 = param2 }
        end
        area.sendGameMessageLocalizedDisplayName =
            function(_self, owner, id, _logType, displayId)
                rec.ops[#rec.ops + 1] = { tag = 'msgLoc', owner = owner, id = id, displayId = displayId }
            end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] = { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end
        -- The seventh argument is the idle motion pack the engine writes into
        -- the actor's sub-stat. Absent or 0 keeps the class default.
        area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot, motionPack)
            local handle = { actorId = 50000 + #rec.spawnedActors }
            rec.spawnedActors[#rec.spawnedActors + 1] =
            {
                actorId = handle.actorId,
                classId = classId,
                uniqueId = uniqueId,
                x = x,
                y = y,
                z = z,
                rot = rot,
                motionPack = motionPack,
            }
            rec.ops[#rec.ops + 1] = { tag = 'spawnActor', classId = classId, uniqueId = uniqueId }
            return handle
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        local hookPlayer = makeHookPlayer(HOOK_ID, rec)
        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
        }
        -- A minemite spawned mid-run joins the roster through the area's own
        -- director handle, not the one onCreate was handed.
        area.getContentDirector = function() return director end

        -- onCreate seeds the run state keyed by the hook player's actorId.
        content.onCreate(hookPlayer, area, director)

        local niellefresne = promoteSpawnHandle(
            rec.spawnHandles[NIELLEFRESNE_BNPC_ID], rec, NIELLEFRESNE_HP, NIELLEFRESNE_POS)
        local greinfarr = promoteSpawnHandle(
            rec.spawnHandles[GREINFARR_BNPC_ID], rec, GREINFARR_HP, GREINFARR_POS)

        local player = makeRosterPlayer(PLAYER_ID, rec)
        player.positionX, player.positionY, player.positionZ =
            DUTY_ENTRY_POS.x, DUTY_ENTRY_POS.y, DUTY_ENTRY_POS.z
        area._players = { player }
        area._allies = { niellefresne, greinfarr }
        area._mobs = {}

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            niellefresne = niellefresne,
            greinfarr = greinfarr,
            arrived = {},
        }
        w.tick = function() content.onUpdate(hookPlayer, area) end
        w.ticks = function(count)
            for _ = 1, count do w.tick() end
        end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        -- The banner tick is the whole of the first tick: the retail capture
        -- puts nothing else between the banner and the first wave.
        w.banner = function() w.tick() end
        w.spawnedMinemites = function()
            local slots = {}
            for _, bnpcId in ipairs(rec.spawnIds) do
                if MINEMITE_POS[bnpcId] ~= nil then slots[#slots + 1] = bnpcId end
            end

            return slots
        end
        -- Walks a spawned slot onto the roster at its own spawn mark, which is
        -- 24 yalms out from the landing and so out of every reach by default.
        w.arrive = function(slot)
            local handle = rec.spawnHandles[slot]
            assert(handle, 'slot ' .. slot .. ' should have been spawned')
            promoteSpawnHandle(handle, rec, MINEMITE_HP, MINEMITE_POS[slot])
            area._mobs[#area._mobs + 1] = handle
            w.arrived[slot] = true
            return handle
        end
        w.arriveAll = function()
            local arrivals = 0
            for _, slot in ipairs(w.spawnedMinemites()) do
                if not w.arrived[slot] then
                    w.arrive(slot)
                    arrivals = arrivals + 1
                end
            end

            return arrivals
        end
        w.killAll = function()
            area._mobs = {}
        end
        -- Moves a live minemite onto a planar offset from an ally, which is how
        -- the strike gate and Greinfarr's reach are told apart in a test.
        w.placeMob = function(mob, post, planarYalms)
            mob.positionX = post.x + (planarYalms or 0)
            mob.positionY = post.y
            mob.positionZ = post.z
        end
        -- The pinch the quest's in-duty talk hands over.
        w.holdDust = function()
            rec.charVars['GoldDust'] = 1
        end
        -- The quest's item-use hook writes the cursor target and bumps the
        -- counter the tick watches.
        w.requestLure = function(targetActorId)
            rec.charVars['DustLureTarget'] = targetActorId or 0
            rec.charVars['DustLureRequest'] = (rec.charVars['DustLureRequest'] or 0) + 1
        end
        return w
    end

    -- Every fail path ejects the same way: 50012, contentFinished, then the
    -- 9-argument changeZone to the Ul'dah stables, with the journal untouched
    -- and the starter player healed through the full handle.
    local function assertStablesEjection(w, label)
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iZone = opIndex(w.rec, isTag('changeZone'))
        assert(iUnbound and iFin and iZone,
            label .. ' should record 50012, contentFinished, and changeZone')
        assert(iUnbound < iFin and iFin < iZone,
            label .. ' order must be 50012 -> contentFinished -> changeZone')
        local z = w.rec.ops[iZone]
        assert(z.actorId == HOOK_ID, label .. ' must warp the starter player handle')
        assert(z.zoneId == bahamut.zone.ULDAH and z.area == nil
            and z.level == 0 and z.spawnType == 15,
            label .. ' must warp to public Ul\'dah with spawnType 15')
        assert(approx(z.x, STABLES_POS.x) and approx(z.y, STABLES_POS.y)
            and approx(z.z, STABLES_POS.z) and approx(z.rot, STABLES_POS.rot),
            label .. ' must land at the chocobo stables, got '
            .. tostring(z.x) .. ',' .. tostring(z.y) .. ',' .. tostring(z.z))
        assert(opCount(w.rec, isTag('setphase')) == 0,
            label .. ' never writes the journal: phases[10] re-arms the route back into the fight')
        assert(opCount(w.rec, isHookHeal()) == 1,
            label .. ' restores the starter player to full HP through the full handle exactly once')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0,
            label .. ' must not claim the win')
    end

    it('onCreate spawns the two allies and the two bystanders, parties the allies and locks the player', function()
        local w = makeWorld()
        assert(#w.rec.spawnIds == 2 and w.rec.spawnIds[1] == NIELLEFRESNE_BNPC_ID
            and w.rec.spawnIds[2] == GREINFARR_BNPC_ID,
            'onCreate should spawn Niellefresne then Greinfarr, got '
            .. table.concat(w.rec.spawnIds, ','))
        assert(opCount(w.rec, isChangeState(GREINFARR_ID, bahamut.actorState.ACTIVE)) == 1,
            'Greinfarr is the only ally who fights, so he stands in battle stance')
        assert(opCount(w.rec, isChangeState(NIELLEFRESNE_ID, bahamut.actorState.PASSIVE)) == 1
            and opCount(w.rec, isChangeState(NIELLEFRESNE_ID, bahamut.actorState.ACTIVE)) == 0,
            'Niellefresne carries no main hand, so the civilian idle keeps him out of the T-pose')

        assert(#w.rec.spawnedActors == 2,
            'the two bystanders have no mob row, so they are simple content actors, got '
            .. #w.rec.spawnedActors)
        local flhaminnSpawn = w.rec.spawnedActors[1]
        assert(flhaminnSpawn.classId == bahamut.enpcClass.FLHAMINN
            and flhaminnSpawn.uniqueId == 'Flhaminn',
            'the first content actor is the wounded F\'lhaminn')
        -- Motion pack 1001 is the ground, on front pose. Retail lays her flat
        -- between Niellefresne and the adventurer's landing.
        assert(approx(flhaminnSpawn.x, -120.3) and approx(flhaminnSpawn.y, 215.704)
            and approx(flhaminnSpawn.z, -770.1) and approx(flhaminnSpawn.rot, 1.192)
            and flhaminnSpawn.motionPack == 1001,
            'F\'lhaminn lies on her mark in the downed pose, got '
            .. tostring(flhaminnSpawn.x) .. ',' .. tostring(flhaminnSpawn.y) .. ','
            .. tostring(flhaminnSpawn.z) .. ' pack ' .. tostring(flhaminnSpawn.motionPack))

        local asciliaSpawn = w.rec.spawnedActors[2]
        assert(asciliaSpawn.classId == bahamut.enpcClass.ASCILIA
            and asciliaSpawn.uniqueId == 'Ascilia',
            'the second content actor is Ascilia')
        -- Motion pack 1077 is the ground, kneeling defeated pose.
        assert(approx(asciliaSpawn.x, -120.0) and approx(asciliaSpawn.y, 216.016)
            and approx(asciliaSpawn.z, -771.9) and approx(asciliaSpawn.rot, -0.36)
            and asciliaSpawn.motionPack == 1077,
            'Ascilia kneels between F\'lhaminn and Niellefresne, got '
            .. tostring(asciliaSpawn.x) .. ',' .. tostring(asciliaSpawn.y) .. ','
            .. tostring(asciliaSpawn.z) .. ' pack ' .. tostring(asciliaSpawn.motionPack))

        assert(opCount(w.rec, isSetMod(HOOK_ID)) == 1,
            'the player should get the MinimumHpLock mod exactly once')
        assert(opCount(w.rec, isSetMod(NIELLEFRESNE_ID)) == 0
            and opCount(w.rec, isSetMod(GREINFARR_ID)) == 0,
            'neither ally carries MinimumHpLock: a fallen ally is what fails the duty')
        assert(opCount(w.rec, isTag('party')) == 2,
            'onCreate seats the two allies in the party, got ' .. opCount(w.rec, isTag('party')))

        assert(opCount(w.rec, isSetCharVar('GoldDust', 0)) == 1,
            'onCreate clears the dust so a retry cannot inherit the last run\'s pinch')
        assert(opCount(w.rec, isSetCharVar('DustLureRequest', 0)) == 1
            and opCount(w.rec, isSetCharVar('DustLureTarget', 0)) == 1,
            'onCreate clears the lure channel once so no request from the last run is answered')

        assert(#w.rec.directorAdds == 6,
            'onCreate should director:addMember the player, the director, both allies and both bystanders, got '
            .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')

        assert(opCount(w.rec, isTag('setphase')) == 0, 'onCreate never writes the journal')
        assert(opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('msg')) == 0,
            'onCreate sends nothing and signals nothing')
    end)

    it('the first full-roster tick banners the duty, the objective and the limit', function()
        local w = makeWorld()
        -- A tick before both allies reach the roster holds the banner back, so
        -- the wave clock never starts from an empty field.
        w.area._allies = {}
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 0,
            'the banner waits for both allies to reach the roster')

        w.area._allies = { w.niellefresne, w.greinfarr }
        w.banner()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1,
            'the bound-by-duty banner should fire exactly once')
        assert(opCount(w.rec, isText('Protect Niellefresne\'s group from harm.')) == 1,
            'the objective line is a literal: no game message carries the possessive form')
        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 30)) == 1,
            'the banner tick states the thirty-minute limit once')
        local iBound = opIndex(w.rec, isMsgId(TEXT_BOUND))
        local iObjective = opIndex(w.rec, isText('Protect Niellefresne\'s group from harm.'))
        local iTime = opIndex(w.rec, isMsgParam(TEXT_TIME, 30))
        assert(iBound < iObjective and iObjective < iTime,
            'retail banners the duty, states the objective, then the limit')
        assert(#w.rec.spawnIds == 2,
            'the banner tick brings no minemite onto the field')

        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 30)) == 1,
            'a repeat tick re-banners nothing')
    end)

    it('the first wave lands ten seconds after the banner and the next twenty-two after that', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S - 1)
        assert(#w.spawnedMinemites() == 0, 'no minemite comes inside the opening grace')

        w.tick()
        local slots = w.spawnedMinemites()
        assert(#slots == 1 and slots[1] == MINEMITE_BNPC_IDS[1],
            'the first wave spawns its first Minemite, got ' .. table.concat(slots, ','))
        assert(opCount(w.rec, isChangeState(contentNpcActorId(slots[1]), bahamut.actorState.ACTIVE)) == 1,
            'a spawned minemite is set to battle stance exactly once')
        local rostered = false
        for _, member in ipairs(w.rec.directorAdds) do
            if type(member) == 'table' and member.actorId == contentNpcActorId(slots[1]) then
                rostered = true
            end
        end

        assert(rostered, 'a spawned minemite joins the director roster')

        w.arrive(slots[1])
        w.ticks(WAVE_INTERVAL_S - 1)
        assert(#w.spawnedMinemites() == 1,
            'the second wave waits out the twenty-two second cadence, got '
            .. #w.spawnedMinemites())
        w.tick()
        assert(#w.spawnedMinemites() == 2,
            'the second wave comes twenty-two seconds after the first')

        -- Two seats is the cap: nothing else comes while both are held.
        w.arrive(w.spawnedMinemites()[2])
        w.ticks(2 * WAVE_INTERVAL_S)
        assert(#w.spawnedMinemites() == LIVE_CAP,
            'the field holds at ' .. LIVE_CAP .. ' minemites, got ' .. #w.spawnedMinemites())
    end)

    it('a slot that never reaches the roster lapses instead of holding the win open', function()
        local w = makeWorld()
        w.banner()
        -- Every slot but the last is walked on and off the roster; the twelfth
        -- never arrives, so only its lapse lets the win check close.
        local lastSpawnTick, winTick
        for tickIndex = 1, 600 do
            w.tick()
            if lastSpawnTick == nil and #w.spawnedMinemites() == TOTAL_MINEMITES then
                lastSpawnTick = tickIndex
            end

            if opCount(w.rec, isSignal(WIN_SIGNAL)) > 0 then
                winTick = tickIndex
                break
            end

            local arrivals = 0
            for index, slot in ipairs(w.spawnedMinemites()) do
                if index < TOTAL_MINEMITES and not w.arrived[slot] then
                    w.arrive(slot)
                    arrivals = arrivals + 1
                end
            end

            if arrivals == 0 then w.killAll() end
        end

        assert(lastSpawnTick and winTick, 'the ladder should spawn twelve slots and end in a win')
        assert(w.arrived[w.spawnedMinemites()[TOTAL_MINEMITES]] ~= true,
            'the last slot never reached the roster')
        assert((winTick - lastSpawnTick) >= SPAWN_GRACE_S,
            'the win must wait out the last slot\'s arrival grace, closed '
            .. tostring(winTick - lastSpawnTick) .. ' ticks after that slot spawned')
    end)

    it('the waves cycle their enmity and holding the dust never bends the rotation', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        local first = w.arrive(w.spawnedMinemites()[1])
        w.tick()
        assert(opCount(w.rec, isEngage(first.actorId, PLAYER_ID)) == 1,
            'the first wave comes for the adventurer')
        assert(opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.MINEMITE)) == 1,
            'each arrival announces the minemite engaged exactly once')
        w.tick()
        assert(opCount(w.rec, isEngage(first.actorId, PLAYER_ID)) == 1
            and opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.MINEMITE)) == 1,
            'a later tick neither re-pulls the arrival nor re-announces it')

        w.ticks(WAVE_INTERVAL_S)
        local second = w.arrive(w.spawnedMinemites()[2])
        w.tick()
        assert(opCount(w.rec, isEngage(second.actorId, GREINFARR_ID)) == 1,
            'the second wave goes for Greinfarr, who holds the line')

        -- Holding the pinch is not an enmity flip: the lure is the only thing the
        -- dust does, so the rotation runs on to Niellefresne unchanged.
        w.holdDust()
        w.killAll()
        w.tick()
        w.ticks(WAVE_INTERVAL_S)
        local third = w.arrive(w.spawnedMinemites()[3])
        w.tick()
        assert(opCount(w.rec, isEngage(third.actorId, NIELLEFRESNE_ID)) == 1,
            'the third wave keeps the rotation and comes for Niellefresne')
        assert(opCount(w.rec, isEngage(third.actorId, PLAYER_ID)) == 0,
            'holding the dust never draws a wave onto the adventurer on its own')
    end)

    it('a dust request pulls a beast in reach onto the adventurer until it wears off', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        w.arrive(w.spawnedMinemites()[1])
        w.tick()
        -- The second wave is the one whose rotation target is Greinfarr, so
        -- the enmity handed back at the expiry is telling.
        w.ticks(WAVE_INTERVAL_S)
        local mob = w.arrive(w.spawnedMinemites()[2])
        w.tick()
        local backOnRotation = opCount(w.rec, isEngage(mob.actorId, GREINFARR_ID))
        assert(backOnRotation == 1,
            'the second wave arrives on Greinfarr, got ' .. tostring(backOnRotation))

        w.holdDust()
        -- Inside the lure's reach of the adventurer's own landing.
        w.placeMob(mob, DUTY_ENTRY_POS, DUST_RANGE_YALMS - 1)
        local before = opCount(w.rec, isEngage(mob.actorId, PLAYER_ID))
        w.requestLure(mob.actorId)
        w.tick()
        assert(opCount(w.rec, isEngage(mob.actorId, PLAYER_ID)) == before + 1,
            'the request pulls the beast onto the adventurer')
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_CLOSE)) == 0
            and opCount(w.rec, isDustMsg(TEXT_DUST_NO_EFFECT)) == 0,
            'a resolved request says neither refusal')

        w.ticks(DUST_SECONDS - 1)
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 0,
            'the lure holds out its twenty seconds')
        assert(opCount(w.rec, isEngage(mob.actorId, PLAYER_ID)) == before + DUST_SECONDS,
            'the lure re-seeds the enmity every tick it lasts, got '
            .. tostring(opCount(w.rec, isEngage(mob.actorId, PLAYER_ID)) - before))
        assert(opCount(w.rec, isEngage(mob.actorId, GREINFARR_ID)) == backOnRotation,
            'a held lure never hands the beast back')
        w.tick()
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 1,
            'the expiry says the effect wears off exactly once')
        assert(opCount(w.rec, isEngage(mob.actorId, GREINFARR_ID)) == backOnRotation + 1,
            'the expiry hands the beast back to its own wave target, got '
            .. tostring(opCount(w.rec, isEngage(mob.actorId, GREINFARR_ID))))
        w.ticks(5)
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 1,
            'the cleared lure is not announced again')
        assert(opCount(w.rec, isEngage(mob.actorId, PLAYER_ID)) == before + DUST_SECONDS,
            'the cleared lure stops re-seeding the adventurer')
    end)

    it('a dust request with no target, a wrong target or a distant beast is refused', function()
        local none = makeWorld()
        none.banner()
        none.ticks(FIRST_WAVE_S)
        none.arrive(none.spawnedMinemites()[1])
        none.tick()
        none.holdDust()
        none.requestLure(0)
        none.tick()
        assert(opCount(none.rec, isDustMsg(TEXT_DUST_CLOSE)) == 1,
            'a request with no cursor target says the close-target refusal once')

        local wrong = makeWorld()
        wrong.banner()
        wrong.ticks(FIRST_WAVE_S)
        wrong.arrive(wrong.spawnedMinemites()[1])
        wrong.tick()
        wrong.holdDust()
        wrong.requestLure(GREINFARR_ID)
        wrong.tick()
        assert(opCount(wrong.rec,
                isDustMsgAt(TEXT_DUST_NO_EFFECT, bahamut.displayName.GREINFARR)) == 1,
            'one of the four in the fight is named after the item in the no-effect refusal')
        assert(opCount(wrong.rec, isDustMsg(TEXT_DUST_CLOSE)) == 0,
            'a wrong target is not the close-target refusal')

        local bystander = makeWorld()
        bystander.banner()
        bystander.ticks(FIRST_WAVE_S)
        bystander.arrive(bystander.spawnedMinemites()[1])
        bystander.tick()
        bystander.holdDust()
        -- The bystanders join no roster, so only the handles onCreate kept can
        -- name them.
        bystander.requestLure(bystander.rec.spawnedActors[1].actorId)
        bystander.tick()
        assert(opCount(bystander.rec,
                isDustMsgAt(TEXT_DUST_NO_EFFECT, bahamut.displayName.FLHAMINN)) == 1,
            'the wounded F\'lhaminn is named from the handle onCreate kept')

        local stranger = makeWorld()
        stranger.banner()
        stranger.ticks(FIRST_WAVE_S)
        stranger.arrive(stranger.spawnedMinemites()[1])
        stranger.tick()
        stranger.holdDust()
        stranger.requestLure(987654)
        stranger.tick()
        assert(opCount(stranger.rec, isDustMsg(TEXT_DUST_CLOSE)) == 1
            and opCount(stranger.rec, isDustMsg(TEXT_DUST_NO_EFFECT)) == 0,
            'an actor this run cannot name reads as the close-target refusal')

        local far = makeWorld()
        far.banner()
        far.ticks(FIRST_WAVE_S)
        local distant = far.arrive(far.spawnedMinemites()[1])
        far.tick()
        far.holdDust()
        far.placeMob(distant, DUTY_ENTRY_POS, DUST_RANGE_YALMS + 1)
        local before = opCount(far.rec, isEngage(distant.actorId, PLAYER_ID))
        far.requestLure(distant.actorId)
        far.tick()
        assert(opCount(far.rec, isDustMsg(TEXT_DUST_CLOSE)) == 1,
            'a live beast beyond the reach says the close-target refusal once')
        far.ticks(DUST_SECONDS + 2)
        assert(opCount(far.rec, isEngage(distant.actorId, PLAYER_ID)) == before
            and opCount(far.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 0,
            'a refused request never sets a lure')
    end)

    it('a dust request from an adventurer who never took the pinch is ignored', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        local mob = w.arrive(w.spawnedMinemites()[1])
        w.tick()
        w.placeMob(mob, DUTY_ENTRY_POS, DUST_RANGE_YALMS - 1)
        local before = opCount(w.rec, isEngage(mob.actorId, PLAYER_ID))
        w.requestLure(mob.actorId)
        w.ticks(DUST_SECONDS + 2)
        assert(opCount(w.rec, isEngage(mob.actorId, PLAYER_ID)) == before,
            'a request without the pinch pulls nothing')
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_CLOSE)) == 0
            and opCount(w.rec, isDustMsg(TEXT_DUST_NO_EFFECT)) == 0
            and opCount(w.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 0,
            'a request without the pinch says nothing at all')
    end)

    it('a lured beast that dies clears the lure without the wear-off line', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        local mob = w.arrive(w.spawnedMinemites()[1])
        w.tick()
        w.holdDust()
        w.placeMob(mob, DUTY_ENTRY_POS, DUST_RANGE_YALMS - 1)
        w.requestLure(mob.actorId)
        w.tick()
        w.killAll()
        w.ticks(DUST_SECONDS + 2)
        assert(opCount(w.rec, isDustMsg(TEXT_DUST_WEARS_OFF)) == 0,
            'the lured beast died, so nothing wore off')
    end)

    it('Greinfarr steps onto the nearest beast in reach and calls the rest onto his blade', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        local mob = w.arrive(w.spawnedMinemites()[1])
        w.tick()
        assert(opCount(w.rec, isEngage(GREINFARR_ID, mob.actorId)) == 0,
            'a beast on its own spawn mark is outside Greinfarr\'s reach')

        w.placeMob(mob, GREINFARR_POS, 5.0)
        w.tick()
        assert(opCount(w.rec, isEngage(GREINFARR_ID, mob.actorId)) == 1,
            'Greinfarr steps onto what closes on the wounded')
        w.tick()
        assert(opCount(w.rec, isEngage(GREINFARR_ID, mob.actorId)) == 1,
            'an engaged Greinfarr is not sent out again')

        local bark = makeWorld()
        bark.banner()
        bark.ticks(GREINFARR_BARK_S - 1)
        assert(opCount(bark.rec, isDialogue(TEXT_BARK)) == 0,
            'the bark waits out its forty seconds')
        bark.tick()
        assert(opCount(bark.rec, isDialogue(TEXT_BARK)) == 1,
            'Greinfarr calls the beasts onto his blade forty seconds after the banner')
        bark.ticks(GREINFARR_BARK_S)
        assert(opCount(bark.rec, isDialogue(TEXT_BARK)) == 1,
            'the bark is said once per run')
    end)

    it('a beast in reach chips an ally every eight seconds and a fallen ally fails the duty', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        local mob = w.arrive(w.spawnedMinemites()[1])
        w.placeMob(mob, NIELLEFRESNE_POS, 2.0)
        local before = w.niellefresne:getHP()
        w.tick()
        assert(w.niellefresne:getHP() == before - ALLY_STRIKE_DAMAGE,
            'a beast within four yalms costs the ally ' .. ALLY_STRIKE_DAMAGE
            .. ' HP, lost ' .. tostring(before - w.niellefresne:getHP()))
        w.ticks(ALLY_STRIKE_INTERVAL_S - 1)
        assert(w.niellefresne:getHP() == before - ALLY_STRIKE_DAMAGE,
            'the chip waits out its eight-second beat')
        w.tick()
        assert(w.niellefresne:getHP() == before - (2 * ALLY_STRIKE_DAMAGE),
            'the next beat lands a second chip')

        -- The ally falls: the duty states the party defeat and ejects.
        w.niellefresne._hp = ALLY_STRIKE_DAMAGE
        w.ticks(ALLY_STRIKE_INTERVAL_S)
        assert(w.niellefresne:getHP() == 0,
            'the chip that would overrun the ally floors him at zero instead')
        assert(opCount(w.rec, isMsgId(TEXT_WIPE)) == 1,
            'a fallen ally states the party defeat exactly once')
        local iWipe = opIndex(w.rec, isMsgId(TEXT_WIPE))
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        assert(iUnbound and iWipe < iUnbound, 'the defeat line precedes the unbound line')
        assertStablesEjection(w, 'the fallen ally')

        w.ticks(2)
        assert(opCount(w.rec, isTag('changeZone')) == 1, 'the fail ejects once')
    end)

    it('a slot leaving the roster announces the minemite defeated', function()
        local w = makeWorld()
        w.banner()
        w.ticks(FIRST_WAVE_S)
        w.arrive(w.spawnedMinemites()[1])
        w.tick()
        assert(opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.MINEMITE)) == 0,
            'a live beast is not a kill')

        w.killAll()
        w.tick()
        assert(opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.MINEMITE)) == 1,
            'the kill announces the minemite defeated exactly once')
        w.tick()
        assert(opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.MINEMITE)) == 1,
            'a later tick does not re-announce the same kill')
        assert(opCount(w.rec, isTag('addExp')) == 0,
            'the kill exp is the quest hook\'s award, not the duty\'s')
    end)

    local function routeEveryMinemite(w)
        for _ = 1, 600 do
            w.tick()
            if opCount(w.rec, isSignal(WIN_SIGNAL)) > 0 then
                return true
            end

            if w.arriveAll() == 0 then
                w.killAll()
            end
        end

        return false
    end

    it('the last minemite falling turns Greinfarr to the wounded and signals the win', function()
        local w = makeWorld()
        w.banner()
        assert(routeEveryMinemite(w), 'the twelve-slot ladder should end in a win')

        assert(#w.spawnedMinemites() == TOTAL_MINEMITES,
            'the fight sends ' .. TOTAL_MINEMITES .. ' minemites, got '
            .. #w.spawnedMinemites())
        assert(opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.MINEMITE)) == TOTAL_MINEMITES,
            'every minemite has to fall before the win, announced '
            .. opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.MINEMITE))
            .. ' defeats')
        assert(opCount(w.rec, isDialogue(TEXT_WIN)) == 1,
            'the win turns Greinfarr to the wounded exactly once')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1,
            'minemitesRouted should signal exactly once on the winning tick')
        assert(opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0
            and opCount(w.rec, isTag('contentFinished')) == 0
            and opCount(w.rec, isTag('changeZone')) == 0,
            'the win leaves the journal and the ejection to the director waiter')
    end)

    it('the win signal is re-sent every five seconds while the waiter holds', function()
        local w = makeWorld()
        w.banner()
        assert(routeEveryMinemite(w), 'the twelve-slot ladder should end in a win')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'the winning tick signals once')

        -- A win raised while the waiter sits on a client event is stashed and
        -- then dropped by that branch's endEvent, so the done branch re-sends.
        w.ticks(WIN_RESEND_S)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 2,
            'five ticks past the win the first resend brings the count to 2, got '
            .. opCount(w.rec, isSignal(WIN_SIGNAL)))
        w.ticks(2 * WIN_RESEND_S)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 4,
            'the ten- and fifteen-second resends bring the count to 4, got '
            .. opCount(w.rec, isSignal(WIN_SIGNAL)))
    end)

    it('ejects the adventurer if the waiter never resumes within the post-win grace', function()
        local w = makeWorld()
        w.banner()
        assert(routeEveryMinemite(w), 'the twelve-slot ladder should end in a win')
        w.ticks(AFTER_WIN_GRACE_S - 1)
        assert(opCount(w.rec, isTag('changeZone')) == 0,
            'no ejection fires inside the fifteen-minute grace')
        w.tick()
        local iZone = opIndex(w.rec, isTag('changeZone'))
        assert(iZone, 'the grace ends in an ejection')
        assert(w.rec.ops[iZone].zoneId == bahamut.zone.ULDAH,
            'the grace ejection lands in public Ul\'dah')
        w.ticks(2)
        assert(opCount(w.rec, isTag('changeZone')) == 1, 'the grace ejection fires once')
    end)

    it('the thirty-minute limit ejects the adventurer after the 20/10/5 reminders', function()
        local w = makeWorld()
        for elapsed = 1, DUTY_LIMIT_S do
            w.tick()
            -- One beast held on its own spawn mark keeps the win check open
            -- without ever coming into reach of an ally.
            local slots = w.spawnedMinemites()
            if slots[1] ~= nil and not w.arrived[slots[1]] then
                w.arrive(slots[1])
            end

            if elapsed == REMIND_20_S - 1 then
                assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 0,
                    'the first reminder waits out its ten minutes')
            end

            if elapsed == REMIND_20_S then
                assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 1,
                    'the first reminder names twenty minutes remaining')
            end

            if elapsed == REMIND_10_S then
                assert(opCount(w.rec, isMsgParam(TEXT_TIME, 10)) == 1,
                    'the second reminder names ten minutes remaining')
            end

            if elapsed == REMIND_5_S then
                assert(opCount(w.rec, isMsgParam(TEXT_TIME, 5)) == 1,
                    'the third reminder names five minutes remaining')
            end

            if elapsed == DUTY_LIMIT_S - 1 then
                assert(opCount(w.rec, isTag('changeZone')) == 0, 'no ejection before the limit')
            end
        end

        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 10)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 5)) == 1,
            'each reminder is stated once')
        assert(opCount(w.rec, isTag('changeZone')) == 1
            and opCount(w.rec, isTag('contentFinished')) == 1,
            'the timeout fires once')
        assertStablesEjection(w, 'the timeout')
    end)

    it('onAbort fails the duty once and is a no-op after a win', function()
        local w = makeWorld()
        w.banner()
        w.abort()
        assertStablesEjection(w, 'the abort')
        w.abort()
        w.tick()
        assert(opCount(w.rec, isTag('changeZone')) == 1,
            'a second abort or a later tick must not eject again')

        local won = makeWorld()
        won.banner()
        assert(routeEveryMinemite(won), 'the twelve-slot ladder should end in a win')
        local opsBefore = #won.rec.ops
        won.abort()
        assert(#won.rec.ops == opsBefore, 'an abort after the win records nothing')
    end)
end)

describe('SimpleContentMan20601 stealth escort onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/status_effect.lua')
    dofile('scripts/enum/inventory_location.lua')
    dofile('scripts/data/instance_routes.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/East_Shroud/Together_We_Stand.lua'

    local ZONE = bahamut.zone.EAST_SHROUD
    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte, and the
    -- content script recovers the slot from the actor id that way.
    local function contentNpcActorId(spawnSlot)
        return 1073741824 + (ZONE * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local QUEST_ACTOR_ID = bahamut.actorId.QUEST_MASK + MAN206
    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry and the detection subject
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MINIMUM_HP_LOCK = 114

    local text = bahamut.questText.togetherWeStand
    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENTERED = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE
    -- The standing objective is a formatted item reference with no enum pin.
    local TEXT_OBJECTIVE = 51004
    local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan20601.winSignal

    local DUTY_LIMIT_S = 30 * 60
    local REMIND_20_S = 600
    local CONCEAL_S = 30
    local SIGNAL_RESEND_S = 5
    local HANDOFF_RANGE = 8.0
    local SIGHT_RANGE = 10.0
    local CONCEALED_SIGHT_RANGE = 3.0
    local HALT_RANGE = 4.0
    local LEASH_RANGE = 40.0
    -- The escort ring's exit radius, which the distance fail follows.
    local COMPANION_FAIL_DISTANCE = 60.0
    local COMPANION_FAIL_TICKS = 10
    local ASSIST_RANGE = 15.0
    local ASSIST_LEASH = 20.0
    local OPENING_LINE_S = 5
    local RETRY_PHASE = 15

    local COMPANION_CLASS_ID = 1070005
    local COMPANION_PERSONALITY = 4
    local COMPANION_NICKNAME = 'Corwin'
    local COMPANION_BNPC_ID = bahamut.battleNpcSpawn.EAST_SHROUD.PATH_COMPANION_1
    -- Spawn row 151008 and group 151036's hp in data/zones/east_shroud/mobs.yaml.
    -- The fake stands in for the engine's promoted position and pool.
    local COMPANION_POST = { x = 1879.470, y = 34.153, z = -1018.649, rot = 1.392 }
    local COMPANION_MAX_HP = 1200

    -- The recorded entry point, and the sentry posts the spawn rows author.
    local LANDING = { x = 1882.422, y = 34.153, z = -1018.115, rot = 1.392 }
    local IMPERIAL_POSTS =
    {
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_1] = { x = 2045.685, y = 32.202, z = -1066.061, rot = -2.886 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_2] = { x = 2197.018, y = 31.981, z = -1276.283, rot = -1.602 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_1] = { x = 2180.387, y = 40.930, z = -1417.888, rot = -1.169 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_2] = { x = 2154.995, y = 49.733, z = -1589.024, rot = 1.203 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_HASTATUS_1] = { x = 2159.232, y = 49.156, z = -1477.923, rot = 2.284 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_SPECULATOR_1] = { x = 2032.731, y = 39.953, z = -1099.115, rot = -0.486 },
        [bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_3] = { x = 2135.319, y = 31.936, z = -1084.873, rot = -1.318 },
    }
    local IMPERIAL_ORDER =
    {
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_1,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_2,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_1,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_TRIARIUS_2,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_HASTATUS_1,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_SPECULATOR_1,
        bahamut.battleNpcSpawn.EAST_SHROUD.IMPERIAL_RETIARIUS_3,
    }
    local RING_BNPC_ID = bahamut.battleNpcSpawn.EAST_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1
    local STATION_IDS = { 'Zoxio', 'Almxio', 'Diluxio', 'Dokixia', 'Flaxio' }

    local GROVE_SCENE_POS = { x = 1927.550, z = -1058.200 }

    local function approx(a, b, eps)
        return type(a) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgParam(id, param)
        return function(o) return o.tag == 'msg' and o.id == id and o.param == param end
    end
    local function isMsgFrom(owner, id)
        return function(o) return o.tag == 'msg' and o.owner == owner and o.id == id end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isClearEnmity(actorId)
        return function(o) return o.tag == 'clearenmity' and o.actorId == actorId end
    end
    local function isEngage(actorId)
        return function(o) return o.tag == 'engage' and o.actor == actorId end
    end
    local function isRemoveEnmity(actorId, target)
        return function(o) return o.tag == 'removeenmity' and o.actorId == actorId and o.target == target end
    end
    local function isMoveOf(actorId)
        return function(o) return o.tag == 'moveto' and o.actorId == actorId end
    end
    local function isSetPhase(phase)
        return function(o)
            return o.tag == 'setphase' and o.questActorId == QUEST_ACTOR_ID
                and o.phase == phase
        end
    end

    local function opCount(rec, pred)
        local n = 0
        for _, op in ipairs(rec.ops) do
            if pred(op) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred)
        for i, op in ipairs(rec.ops) do
            if pred(op) then return i end
        end

        return nil
    end

    -- The roster surface a promoted battle NPC exposes: a facing vector for the
    -- half-plane sight test and the enmity drop the leash needs.
    local function makeRosterActor(id, rec, post)
        local a =
        {
            actorId = id,
            positionX = post.x,
            positionY = post.y or 0,
            positionZ = post.z,
            rotation = post.rot or 0,
            _engaged = false,
        }
        a.isEngaged = function(self) return self._engaged == true end
        a.moveTo = function(self, x, y, z, rot, state)
            rec.ops[#rec.ops + 1] =
            { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        a.clearEnmity = function(self)
            self._engaged = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        return a
    end

    -- spawnBattleNpcById's live return surface: changeState/setMod/moveTo only.
    -- Mutated in place on promotion so identity stays stable across the
    -- onCreate -> onUpdate boundary.
    local function makeSpawnHandle(id, rec)
        local a = { actorId = id, positionX = 0.000, positionY = 0.000, positionZ = 0.000 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z, rot, state)
            rec.ops[#rec.ops + 1] =
            { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- _enmity is the engine's enmity table and _engaged the combatEngaged mirror
    -- isEngaged reads. The world copies one onto the other after each tick, so
    -- a release still reads engaged for the rest of its own tick.
    local function promoteSpawnHandle(a, rec, post, maxHp)
        a.positionX, a.positionY, a.positionZ = post.x, post.y or 0, post.z
        a.rotation = post.rot or 0
        a._enmity = false
        a._engaged = false
        a._maxHp = maxHp or 1
        a._hp = a._maxHp
        a.isEngaged = function(self) return self._engaged == true end
        a.clearEnmity = function(self)
            self._enmity = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        a.removeEnmity = function(self, target)
            rec.ops[#rec.ops + 1] = { tag = 'removeenmity', actorId = self.actorId, target = target }
        end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, val = hp }
        end
        return a
    end

    local function makeWorld(opts)
        opts = opts or {}
        local rec =
        {
            ops = {},
            spawnIds = {},
            spawns = {},
            spawnHandles = {},
            directorAdds = {},
            spawnedActors = {},
            charVars = opts.charVars or {},
            lookups = {},
            keyItems = opts.keyItems or {},
            statuses = opts.statuses or {},
            prog = opts.prog or 20,
        }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local instanceActors = {}

        local worldManager = {}
        -- The two trailing arguments are the actor class override and the
        -- display name the companion spawn passes.
        worldManager.spawnBattleNpcById = function(bnpcId, spawnArea, classId, displayName)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            rec.spawns[#rec.spawns + 1] =
            { bnpcId = bnpcId, area = spawnArea, classId = classId, displayName = displayName }
            local handle = makeSpawnHandle(contentNpcActorId(bnpcId), rec)
            rec.spawnHandles[bnpcId] = handle
            return handle
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            rec.ops[#rec.ops + 1] =
            { tag = 'warpPublic', actorId = actor and actor.actorId, x = x, y = y, z = z, rot = rot }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The carry and the grove scene are quest flags, so the content script
        -- reads and writes them through the quest definition, not the area.
        env.Quest =
        {
            getByQuestId = function(id)
                rec.lookups[#rec.lookups + 1] = id
                return
                {
                    getProg = function() return rec.prog end,
                    getFlag = function(_self, _subject, name)
                        return rec.charVars[name] == true
                    end,
                    setFlag = function(_self, _subject, name, value)
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setflag', name = name, value = value }
                    end,
                    getCharVar = function(_self, _subject, name)
                        return rec.charVars[name]
                    end,
                    setCharVar = function(_self, _subject, name, value)
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setcharvar', name = name, value = value }
                    end,
                }
            end,
        }
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            questText = bahamut.questText,
            enpcClass = bahamut.enpcClass,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            item = bahamut.item,
            statusEffect = bahamut.statusEffect,
            inventoryLocation = bahamut.inventoryLocation,
            instance = bahamut.instance,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
                    if actor then
                        actor._enmity = true
                        actor._engaged = true
                    end
                end,
            },
        }
        env.bahamut.utils = bahamut.utils
        -- assist and follow are the real helpers; engage stays the recording fake.
        local engageTarget = env.bahamut.ally.engageTarget
        local allyChunk, allyErr = loadfile('scripts/globals/ally.lua')
        assert(allyChunk, 'failed to loadfile ally: ' .. tostring(allyErr))
        setfenv(allyChunk, env)
        allyChunk()
        env.bahamut.ally.engageTarget = engageTarget

        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }
        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, _logType, param, param2)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, param = param, param2 = param2 }
        end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] = { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end
        -- The seventh argument is the idle motion pack.
        area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot, motionPack)
            local handle = makeRosterActor(60000 + #rec.spawnedActors, rec,
                { x = x, y = y, z = z, rot = rot })
            rec.spawnedActors[#rec.spawnedActors + 1] =
            {
                actorId = handle.actorId,
                classId = classId,
                uniqueId = uniqueId,
                x = x,
                y = y,
                z = z,
                rot = rot,
                motionPack = motionPack,
            }
            rec.ops[#rec.ops + 1] = { tag = 'spawnActor', classId = classId, uniqueId = uniqueId }
            instanceActors[handle.actorId] = handle
            return handle
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table',
            'content chunk should return a table, got ' .. type(content))
        assert(type(content.onUpdate) == 'function',
            'content should expose onUpdate, got ' .. type(content.onUpdate))

        -- Hook-only surface: the party seat and the lock in onCreate, the key
        -- item and the status on the fail path, and the companion re-resolve.
        local hookPlayer = { actorId = HOOK_ID }
        hookPlayer.currentParty =
        {
            addMember = function(_self, memberActorId)
                rec.ops[#rec.ops + 1] = { tag = 'party', actorId = memberActorId }
            end,
        }
        hookPlayer.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        hookPlayer.getSNpcActorClassId = function() return COMPANION_CLASS_ID end
        hookPlayer.getSNpcNickname = function() return COMPANION_NICKNAME end
        hookPlayer.getSNpcPersonality = function() return COMPANION_PERSONALITY end
        hookPlayer.getItemPackage = function(_self, location)
            rec.itemLocation = location
            return
            {
                hasItem = function(_pkg, itemId) return rec.keyItems[itemId] == true end,
                removeItem = function(_pkg, itemId, count)
                    rec.keyItems[itemId] = nil
                    rec.ops[#rec.ops + 1] = { tag = 'removeItem', itemId = itemId, count = count }
                end,
            }
        end
        -- The status surface is read off the handle rather than through it, so
        -- these two are plain functions and not methods.
        hookPlayer.statusEffects =
        {
            hasStatusEffect = function(id) return rec.statuses[id] == true end,
            removeStatusEffect = function(id)
                rec.statuses[id] = nil
                rec.ops[#rec.ops + 1] = { tag = 'removeStatus', id = id }
            end,
        }
        -- The content script reaches the companion through this session lookup.
        hookPlayer.getActorInInstance = function(_self, actorId)
            rec.ops[#rec.ops + 1] = { tag = 'resolve', actorId = actorId }
            return instanceActors[actorId]
        end

        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
            startContentGroup = function(_self)
                rec.ops[#rec.ops + 1] = { tag = 'startContentGroup' }
            end,
        }

        content.onCreate(hookPlayer, area, director)

        local player = makeRosterActor(PLAYER_ID, rec, LANDING)
        area._players = { player }

        local soldiers = {}
        for _, bnpcId in ipairs(IMPERIAL_ORDER) do
            local handle = rec.spawnHandles[bnpcId]
            assert(handle, 'onCreate should have spawned battle npc ' .. bnpcId)
            promoteSpawnHandle(handle, rec, IMPERIAL_POSTS[bnpcId])
            soldiers[#soldiers + 1] = handle
            area._mobs[#area._mobs + 1] = handle
        end

        local ring = rec.spawnHandles[RING_BNPC_ID]
        if ring ~= nil then
            promoteSpawnHandle(ring, rec, LANDING)
            area._allies[#area._allies + 1] = ring
        end

        -- The companion is a non-hostile battle NPC, so getAllies lists it
        -- beside the ring.
        local companion = rec.spawnHandles[COMPANION_BNPC_ID]
        if companion ~= nil then
            promoteSpawnHandle(companion, rec, COMPANION_POST, COMPANION_MAX_HP)
            instanceActors[companion.actorId] = companion
            area._allies[#area._allies + 1] = companion
        end

        local promoted = {}
        for _, handle in ipairs(soldiers) do promoted[#promoted + 1] = handle end

        if ring ~= nil then promoted[#promoted + 1] = ring end

        if companion ~= nil then promoted[#promoted + 1] = companion end

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            soldiers = soldiers,
            ring = ring,
            companion = companion,
        }
        w.setFlag = function(name, value) rec.charVars[name] = value end
        -- A sylph's talk bumps the quest's request counter.
        w.requestConcealment = function()
            rec.charVars.ConcealRequest = (rec.charVars.ConcealRequest or 0) + 1
        end
        w.tick = function()
            content.onUpdate(hookPlayer, area)
            for _, handle in ipairs(promoted) do
                handle._engaged = handle._enmity
            end
        end
        w.ticks = function(count)
            for _ = 1, count do w.tick() end
        end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        -- The banner tick is the whole of the first tick: nothing else happens
        -- before the opening line five seconds later.
        w.banner = function() w.tick() end
        w.placePlayer = function(x, z)
            player.positionX, player.positionZ = x, z
        end
        -- Keeps the companion at the player's heel so the distance fail and the
        -- follower step stay out of a case that is about something else.
        w.holdCompanion = function()
            w.companion.positionX = player.positionX
            w.companion.positionZ = player.positionZ
        end
        w.place = function(mob, x, z, rotation)
            mob.positionX, mob.positionZ = x, z
            if rotation ~= nil then mob.rotation = rotation end
        end
        -- The forward half-plane is the whole sight test, so a sentry facing
        -- down -x sees a player standing at a smaller x.
        w.faceTowardMinusX = -math.pi / 2
        w.faceTowardPlusX = math.pi / 2
        -- The stations' points as the content script spawned them.
        w.station = function(uniqueId)
            for _, spawn in ipairs(rec.spawnedActors) do
                if spawn.uniqueId == uniqueId then
                    return spawn
                end
            end

            assert(false, 'onCreate should have spawned station ' .. uniqueId)
        end
        -- An engagement the engine starts on its own, as when a sentry strikes
        -- the companion or the player strikes a sentry.
        w.engineEngage = function(actor)
            actor._enmity = true
            actor._engaged = true
        end
        -- Ops recorded since a mark, so a case can read one tick on its own.
        w.mark = function() return #rec.ops end
        w.countSince = function(mark, pred)
            local n = 0
            for index = mark + 1, #rec.ops do
                if pred(rec.ops[index]) then n = n + 1 end
            end

            return n
        end
        return w
    end
    -- Guards the spawn set: a sentry missing from the roster is a hole in the
    -- stealth line, and a companion spawned off a literal id is not the
    -- player's own.
    it('onCreate spawns the sentries, the stations and the player\'s own companion', function()
        local w = makeWorld({ charVars = { ConcealRequest = 7 } })

        assert(#w.rec.spawnIds == #IMPERIAL_ORDER + 2,
            'onCreate spawns the seven sentries, the escort ring and the companion, got '
            .. #w.rec.spawnIds)
        for index, bnpcId in ipairs(IMPERIAL_ORDER) do
            assert(w.rec.spawnIds[index] == bnpcId,
                'sentry ' .. index .. ' should be battle npc ' .. bnpcId
                .. ', got ' .. tostring(w.rec.spawnIds[index]))
        end

        assert(w.rec.spawnIds[#IMPERIAL_ORDER + 1] == RING_BNPC_ID,
            'the escort ring follows the sentries')

        -- The companion is a battle NPC off its own spawn row, carrying the
        -- player's Path actor class and stored nickname.
        local companionSpawn = w.rec.spawns[#w.rec.spawns]
        assert(companionSpawn.bnpcId == COMPANION_BNPC_ID
            and companionSpawn.area == w.area
            and companionSpawn.classId == COMPANION_CLASS_ID
            and companionSpawn.displayName == COMPANION_NICKNAME,
            'the companion spawns from PATH_COMPANION_1 with the player\'s class and nickname, got '
            .. tostring(companionSpawn.bnpcId) .. ',' .. tostring(companionSpawn.classId)
            .. ',' .. tostring(companionSpawn.displayName))
        for index = 1, #IMPERIAL_ORDER + 1 do
            assert(w.rec.spawns[index].classId == nil and w.rec.spawns[index].displayName == nil,
                'only the companion overrides its class and name')
        end

        local companionId = w.companion.actorId
        assert(opCount(w.rec, function(o)
                return o.tag == 'changestate' and o.actorId == companionId
                    and o.state == bahamut.actorState.PASSIVE
            end) == 1,
            'the companion waits in the passive state until it is sent at a sentry')
        assert(opCount(w.rec, function(o)
                return o.tag == 'setmod' and o.actorId == companionId
                    and o.mod == MINIMUM_HP_LOCK and o.val == 1
            end) == 1,
            'the companion takes the minimum-HP lock so it cannot fall')

        assert(#w.rec.spawnedActors == #STATION_IDS,
            'only the five sylph stations are content actors, got ' .. #w.rec.spawnedActors)
        for index, uniqueId in ipairs(STATION_IDS) do
            assert(w.rec.spawnedActors[index].uniqueId == uniqueId,
                'station ' .. index .. ' should be ' .. uniqueId)
        end

        assert(opCount(w.rec, function(o)
                return o.tag == 'spawnActor' and o.uniqueId == 'Path_Companion'
            end) == 0,
            'the companion is a battle NPC off its spawn row')

        assert(opCount(w.rec, function(o)
                return o.tag == 'party' and o.actorId == companionId
            end) == 1 and opCount(w.rec, isTag('party')) == 1,
            'onCreate seats the companion alone in the party')
        assert(opCount(w.rec, function(o)
                return o.tag == 'setmod' and o.actorId == HOOK_ID and o.mod == MINIMUM_HP_LOCK
            end) == 1,
            'the player takes the minimum-HP lock exactly once')

        -- The carry, the grove scene and the concealment request outlive a
        -- failed run, so a retry must not inherit them.
        assert(w.rec.charVars.CarryingPodling == false
            and w.rec.charVars.GroveSceneSeen == false,
            'onCreate clears both run flags')
        assert(w.rec.charVars.ConcealRequest == 0,
            'onCreate zeroes the concealment request')
        assert(#w.rec.directorAdds == 1 + 1 + 1 + 1 + 5 + #IMPERIAL_ORDER,
            'onCreate rosters the player, the director, the companion, the ring, the five '
            .. 'stations and the seven sentries, got ' .. #w.rec.directorAdds)
        assert(opCount(w.rec, isTag('startContentGroup')) == 1,
            'onCreate starts the content group once')
        assert(opCount(w.rec, isTag('msg')) == 0 and opCount(w.rec, isTag('signal')) == 0,
            'onCreate sends nothing and signals nothing')
    end)

    -- Guards the banner: the content transfer already sent the entered-instance
    -- line, and the objective names the podling rather than reading as plain English.
    it('the first tick banners the duty, the objective and the limit', function()
        local w = makeWorld()
        w.banner()

        assert(opCount(w.rec, isMsgId(TEXT_ENTERED)) == 0,
            'the entered-instance line is the transfer\'s, never the tick\'s')
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1,
            'the bound-by-duty banner fires exactly once')
        assert(opCount(w.rec, isMsgParam(TEXT_OBJECTIVE, bahamut.item.PODLING)) == 1,
            'the objective line is a formatted item reference naming the podling')
        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 30)) == 1,
            'the banner states the thirty-minute limit once')
        local iBound = opIndex(w.rec, isMsgId(TEXT_BOUND))
        local iObjective = opIndex(w.rec, isMsgParam(TEXT_OBJECTIVE, bahamut.item.PODLING))
        local iTime = opIndex(w.rec, isMsgParam(TEXT_TIME, 30))
        assert(iBound < iObjective and iObjective < iTime,
            'the entry states the duty, the objective, then the limit')

        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1,
            'a repeat tick re-banners nothing')

        -- The companion's opening line waits out the entry burst.
        assert(opCount(w.rec, isMsgFrom(w.companion.actorId,
                542 + COMPANION_PERSONALITY - 1)) == 0,
            'the opening line does not ride the banner tick')
        w.ticks(OPENING_LINE_S)
        assert(opCount(w.rec, isMsgFrom(w.companion.actorId,
                542 + COMPANION_PERSONALITY - 1)) == 1,
            'the companion opens with its own personality line once')
    end)

    -- Guards the session lookup: the tick reaches the companion by its stored
    -- actor id, and the ring rides the companion.
    it('re-resolves the companion through the session on every tick', function()
        local w = makeWorld()
        w.ticks(3)

        assert(opCount(w.rec, function(o)
                return o.tag == 'resolve' and o.actorId == w.companion.actorId
            end) == 3,
            'each tick resolves the companion by its stored actor id')
        for _, mob in ipairs(w.area._mobs) do
            assert(mob.actorId ~= w.companion.actorId,
                'the companion is not a mob roster member')
        end

        assert(opCount(w.rec, isMoveOf(w.ring.actorId)) > 0,
            'the escort ring is stepped onto the companion from the ally roster')
    end)

    -- Guards the half-plane sight test: a sentry that spotted through its own
    -- back would make the stealth line impossible to walk.
    it('spots a player in front of a sentry and misses one behind it', function()
        local front = makeWorld()
        local frontPost = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local frontSentry = front.soldiers[1]
        front.placePlayer(frontPost.x - 8.0, frontPost.z)
        front.holdCompanion()
        front.place(frontSentry, frontPost.x, frontPost.z, front.faceTowardMinusX)
        front.tick()
        assert(opCount(front.rec, isMsgFrom(frontSentry.actorId, text.ENEMIES_SIGHTED)) == 1,
            'a sentry facing the player at eight yalms calls the sighting')
        assert(opCount(front.rec, isEngage(frontSentry.actorId)) == 1,
            'the sighting pulls the sentry onto the player')

        local rear = makeWorld()
        local rearPost = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local rearSentry = rear.soldiers[1]
        rear.placePlayer(rearPost.x - 8.0, rearPost.z)
        rear.holdCompanion()
        rear.place(rearSentry, rearPost.x, rearPost.z, rear.faceTowardPlusX)
        rear.tick()
        assert(opCount(rear.rec, isMsgFrom(rearSentry.actorId, text.ENEMIES_SIGHTED)) == 0,
            'the same sentry turned around sees nothing at eight yalms')
        assert(opCount(rear.rec, isEngage(rearSentry.actorId)) == 0,
            'a sentry that saw nothing pulls nothing')
    end)

    -- Guards the concealment shortening: an aura that did not cut the sight
    -- range would leave the sylphs' whole contribution decorative.
    it('cuts the sight range inside a sylph aura', function()
        local function concealedWorld(offset)
            local w = makeWorld()
            local zoxio = w.station('Zoxio')
            local sentry = w.soldiers[2]
            w.placePlayer(zoxio.x, zoxio.z)
            w.holdCompanion()
            -- The first tick reads the request baseline with the sentry turned away.
            w.place(sentry, zoxio.x + offset, zoxio.z, w.faceTowardPlusX)
            w.tick()
            w.requestConcealment()
            w.place(sentry, zoxio.x + offset, zoxio.z, w.faceTowardMinusX)
            w.holdCompanion()
            w.tick()
            assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 1,
                'the request opens the aura on the tick it lands')
            return w, sentry
        end

        local suppressed, sentry = concealedWorld(8.0)
        assert(opCount(suppressed.rec, isEngage(sentry.actorId)) == 0,
            'a concealed player is invisible to a sentry eight yalms off')

        local close, closeSentry = concealedWorld(2.0)
        assert(opCount(close.rec, isEngage(closeSentry.actorId)) == 1,
            'concealment is not invisibility: two yalms is inside the shortened range')
    end)

    -- Guards the talk-driven aura: a station cloaks the pair only through its talk.
    it('standing beside a station leaves the pair in plain sight', function()
        for _, uniqueId in ipairs(STATION_IDS) do
            local w = makeWorld()
            local station = w.station(uniqueId)
            w.placePlayer(station.x, station.z)
            w.holdCompanion()
            w.ticks(3)
            assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 0,
                'standing beside ' .. uniqueId .. ' opens no aura')
            assert(opCount(w.rec, isMsgFrom(station.actorId, text.ONE_WILL_HIDE_WOKEN_ONES)) == 0
                and opCount(w.rec, function(o)
                    return o.tag == 'msg' and o.owner == station.actorId
                end) == 0,
                uniqueId .. ' says nothing from the content script, its line is the client talk turn')
        end

        -- A sentry beside Zoxio still sees at full range.
        local w = makeWorld()
        local zoxio = w.station('Zoxio')
        local sentry = w.soldiers[2]
        w.placePlayer(zoxio.x, zoxio.z)
        w.holdCompanion()
        w.place(sentry, zoxio.x + 8.0, zoxio.z, w.faceTowardMinusX)
        w.tick()
        assert(opCount(w.rec, isEngage(sentry.actorId)) == 1,
            'a sentry eight yalms from a player beside Zoxio sights them')
    end)

    -- Guards the aura cycle: each request casts one aura, and an aura that
    -- never expired would make the rest of the grove walkable at a stroll.
    it('cloaks on a concealment request and expires with no re-cloak until the next', function()
        local w = makeWorld()
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 0,
            'the baseline request casts nothing')

        w.requestConcealment()
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 1,
            'a new request announces the aura once')
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_HAVE_WORN_OFF)) == 0,
            'the aura does not expire on the tick it takes hold')

        for _ = 1, CONCEAL_S - 1 do
            w.holdCompanion()
            w.tick()
        end

        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_HAVE_WORN_OFF)) == 0,
            'the aura holds for its full thirty seconds')

        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_HAVE_WORN_OFF)) == 1,
            'the aura expires thirty seconds after it took hold')

        for _ = 1, CONCEAL_S do
            w.holdCompanion()
            w.tick()
        end

        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 1,
            'without a new request the aura is not cast again')

        w.requestConcealment()
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 2,
            'the next request casts the next aura')
    end)

    -- Guards the halt line, which is what tells the player they have been run
    -- down rather than merely spotted.
    it('calls the halt once when an engaged sentry closes', function()
        local w = makeWorld()
        local post = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local sentry = w.soldiers[1]
        w.placePlayer(post.x - 8.0, post.z)
        w.holdCompanion()
        w.place(sentry, post.x, post.z, w.faceTowardMinusX)
        w.tick()
        assert(opCount(w.rec, isMsgFrom(sentry.actorId, text.HALT)) == 0,
            'the halt is not the sighting: eight yalms is still a chase')

        w.holdCompanion()
        w.place(sentry, w.player.positionX + HALT_RANGE, w.player.positionZ)
        w.tick()
        assert(opCount(w.rec, isMsgFrom(sentry.actorId, text.HALT)) == 1,
            'a sentry that has closed to four yalms calls the halt')

        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(sentry.actorId, text.HALT)) == 1,
            'the halt is called once per pursuit')
    end)

    -- Guards the leash and the walk home: a sentry that kept its enmity would
    -- follow the player across the grove, and one sent to its handle's position
    -- would walk to the world origin.
    it('drops the enmity at the leash and walks the sentry back to its authored post', function()
        local w = makeWorld()
        local post = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local sentry = w.soldiers[1]
        w.placePlayer(post.x - 8.0, post.z)
        w.holdCompanion()
        w.place(sentry, post.x, post.z, w.faceTowardMinusX)
        w.tick()
        assert(opCount(w.rec, isEngage(sentry.actorId)) == 1, 'the sentry is in pursuit')
        assert(opCount(w.rec, isClearEnmity(sentry.actorId)) == 0,
            'a quarry inside the leash keeps the pursuit alive')

        -- The leash measures the quarry against the sentry's own post, and the
        -- sentry has left that post to give chase.
        w.place(sentry, post.x - 20.0, post.z)
        w.placePlayer(post.x - (LEASH_RANGE + 5.0), post.z)
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isClearEnmity(sentry.actorId)) == 1,
            'a quarry forty-five yalms from the post drops the sentry\'s enmity')

        w.holdCompanion()
        w.tick()
        local homeAt = opIndex(w.rec, function(o)
            return o.tag == 'moveto' and o.actorId == sentry.actorId
        end)
        assert(homeAt ~= nil, 'a released sentry is sent back to its post')
        local move = w.rec.ops[homeAt]
        assert(approx(move.x, post.x) and approx(move.y, post.y) and approx(move.z, post.z)
            and approx(move.rot, post.rot),
            'the sentry walks to the point its spawn row authors, got '
            .. tostring(move.x) .. ',' .. tostring(move.y) .. ',' .. tostring(move.z))
    end)

    -- Guards the three proximity hand-overs, each on its own point and none on
    -- another's: the approach before the grove scene, Dokixia's podling after
    -- it, Flaxio's delivery on the carry. Retail shows no prompt at either
    -- sylph in the sampled frames (d6EBh9gFSVY 00:09:13-00:09:28 and
    -- 00:13:48-00:13:58).
    it('raises the grove scene, the pickup and the delivery on their points', function()
        local grove = makeWorld()
        grove.placePlayer(GROVE_SCENE_POS.x, GROVE_SCENE_POS.z)
        grove.holdCompanion()
        grove.tick()
        assert(opCount(grove.rec, isSignal('man206GroveScene')) == 1,
            'standing on the approach raises the grove scene once')
        assert(opCount(grove.rec, isSignal('man206PodlingPickup')) == 0,
            'the approach is not the podling')

        local early = makeWorld()
        local dokixia = early.station('Dokixia')
        early.placePlayer(dokixia.x, dokixia.z)
        early.holdCompanion()
        early.tick()
        assert(opCount(early.rec, isSignal('man206PodlingPickup')) == 0,
            'Dokixia hands nothing over before the grove scene has played')

        local pickup = makeWorld()
        pickup.setFlag('GroveSceneSeen', true)
        dokixia = pickup.station('Dokixia')
        pickup.placePlayer(dokixia.x + HANDOFF_RANGE + 1.0, dokixia.z)
        pickup.holdCompanion()
        pickup.tick()
        assert(opCount(pickup.rec, isSignal('man206PodlingPickup')) == 0,
            'a player outside the circle around Dokixia raises nothing')
        pickup.placePlayer(dokixia.x, dokixia.z)
        pickup.holdCompanion()
        pickup.tick()
        assert(opCount(pickup.rec, isSignal('man206PodlingPickup')) == 1,
            'standing beside Dokixia after the grove scene raises the pickup once')
        assert(opCount(pickup.rec, isSignal('man206GroveScene')) == 0,
            'the pickup is not the approach')
        -- A raise that lands while the waiter sits on a client event is dropped,
        -- so the tick repeats it on the resend cadence while the player stays.
        for _ = 1, SIGNAL_RESEND_S - 1 do
            pickup.holdCompanion()
            pickup.tick()
        end

        assert(opCount(pickup.rec, isSignal('man206PodlingPickup')) == 1,
            'the resend has not reached five seconds yet')
        pickup.holdCompanion()
        pickup.tick()
        assert(opCount(pickup.rec, isSignal('man206PodlingPickup')) == 2,
            'the fifth tick after the raise repeats the pickup')

        local delivery = makeWorld()
        delivery.setFlag('GroveSceneSeen', true)
        delivery.setFlag('CarryingPodling', true)
        local flaxio = delivery.station('Flaxio')
        delivery.placePlayer(flaxio.x, flaxio.z)
        delivery.holdCompanion()
        delivery.tick()
        assert(opCount(delivery.rec, isSignal(WIN_SIGNAL)) == 1,
            'standing beside Flaxio with the podling raises the delivery once')
        assert(opCount(delivery.rec, isSignal('man206PodlingPickup')) == 0,
            'a carried podling is not picked up again')

        local carryAtDokixia = makeWorld()
        carryAtDokixia.setFlag('GroveSceneSeen', true)
        carryAtDokixia.setFlag('CarryingPodling', true)
        dokixia = carryAtDokixia.station('Dokixia')
        carryAtDokixia.placePlayer(dokixia.x, dokixia.z)
        carryAtDokixia.holdCompanion()
        carryAtDokixia.tick()
        assert(opCount(carryAtDokixia.rec, isSignal(WIN_SIGNAL)) == 0
            and opCount(carryAtDokixia.rec, isSignal('man206PodlingPickup')) == 0,
            'a carried podling changes hands at Flaxio only')
    end)

    -- Guards the three raises in one run: each hand-over fires on arrival
    -- rather than on an earlier raise's resend clock, and none fires while the
    -- companion stands beyond the ring.
    it('walks the grove scene, the pickup and the delivery in one run on their own clocks', function()
        local w = makeWorld()
        w.placePlayer(LANDING.x, LANDING.z)
        w.holdCompanion()
        w.ticks(2)
        w.placePlayer(GROVE_SCENE_POS.x, GROVE_SCENE_POS.z)
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isSignal('man206GroveScene')) == 1,
            'the approach raises the grove scene on the third tick')

        -- One tick after the grove raise, an offset no resend cadence answers.
        w.setFlag('GroveSceneSeen', true)
        local dokixia = w.station('Dokixia')
        w.placePlayer(dokixia.x, dokixia.z)
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isSignal('man206PodlingPickup')) == 1,
            'the pickup raises on arrival and not on the grove scene\'s resend clock')

        w.setFlag('CarryingPodling', true)
        local flaxio = w.station('Flaxio')
        w.placePlayer(flaxio.x, flaxio.z)
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1,
            'the delivery raises on arrival and not on the pickup\'s resend clock')
        assert(opCount(w.rec, isSignal('man206GroveScene')) == 1
            and opCount(w.rec, isSignal('man206PodlingPickup')) == 1,
            'the earlier raises do not repeat once their beat has played')

        -- The gap is measured after the follower's 6.8-yalm step, as the
        -- distance fail measures it.
        local apart = makeWorld()
        apart.setFlag('GroveSceneSeen', true)
        dokixia = apart.station('Dokixia')
        apart.placePlayer(dokixia.x, dokixia.z)
        apart.place(apart.companion, dokixia.x + COMPANION_FAIL_DISTANCE + 5.0 + 6.8, dokixia.z)
        apart.tick()
        assert(opCount(apart.rec, isSignal('man206PodlingPickup')) == 0,
            'no hand-over while the companion stands beyond the ring')
        apart.holdCompanion()
        apart.tick()
        assert(opCount(apart.rec, isSignal('man206PodlingPickup')) == 1,
            'the hand-over raises once the pair stands together')
    end)

    -- Guards the carry phase: the waiter writes the journal-only 25, so a second
    -- write from the content script would race its ENpc refresh.
    it('leaves the carry journal phase to the waiter and re-cloaks the pair once on the carry', function()
        local w = makeWorld()
        w.placePlayer(LANDING.x, LANDING.z)
        w.holdCompanion()
        w.tick()

        w.setFlag('CarryingPodling', true)
        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 1,
            'the sylphs cloak the pair again as the podling changes hands')

        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(QUEST_ACTOR_ID, text.SYLPHS_MAGICKS_ALLOW_BLEND_INTO)) == 1,
            'the carry cloak is cast once')
        assert(opCount(w.rec, isTag('setphase')) == 0,
            'the content script writes no journal phase on the carry')
    end)

    -- Sets the first sentry at its post facing the player eight yalms west, with
    -- the companion ten yalms behind the player: inside the assist leash and
    -- outside the follower's lead distance, so any step it takes is recorded.
    local function sightedWorld()
        local w = makeWorld()
        local post = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local sentry = w.soldiers[1]
        w.placePlayer(post.x - 8.0, post.z)
        w.place(sentry, post.x, post.z, w.faceTowardMinusX)
        w.companion.positionX = w.player.positionX - 10.0
        w.companion.positionZ = w.player.positionZ
        return w, sentry, post
    end

    local function isCompanionEngage(w, target)
        return function(o)
            return o.tag == 'engage' and o.actor == w.companion.actorId and o.target == target
        end
    end

    -- Guards the assist: the companion fights the sentry that spots the player,
    -- and a per-tick follow step would undo the engine's chase.
    it('sends the companion at the sentry that sights the player', function()
        local w, sentry = sightedWorld()
        w.tick()
        assert(opCount(w.rec, isEngage(sentry.actorId)) == 1, 'the sentry sights the player')
        assert(opCount(w.rec, isCompanionEngage(w, sentry.actorId)) == 1,
            'the companion engages that sentry on the detection tick')
        local engageAt = opIndex(w.rec, isEngage(sentry.actorId))
        local assistAt = opIndex(w.rec, isCompanionEngage(w, sentry.actorId))
        assert(engageAt < assistAt, 'the companion follows the sentry\'s own engage')
        assert(opCount(w.rec, isMoveOf(w.companion.actorId)) == 0,
            'the follower does not step an engaged companion')

        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, sentry.actorId)) == 1,
            'an assigned companion is not sent again')
        assert(opCount(w.rec, isMoveOf(w.companion.actorId)) == 0,
            'the follower stays paused while the companion is engaged')
    end)

    -- Guards the release on concealment: enmity never decays, so a companion
    -- left in the sentry's table would be struck and re-engaged by the engine.
    it('lets the companion go when the sylphs release the sentry', function()
        local w, sentry = sightedWorld()
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, sentry.actorId)) == 1, 'the companion is engaged')

        w.requestConcealment()
        local mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isClearEnmity(sentry.actorId)) == 1,
            'the aura clears the sentry\'s enmity')
        assert(w.countSince(mark, isRemoveEnmity(sentry.actorId, w.companion.actorId)) == 1,
            'the release strikes the companion from the sentry\'s table')
        assert(w.countSince(mark, isClearEnmity(w.companion.actorId)) == 1,
            'the release clears the companion\'s own enmity')
        assert(w.countSince(mark, function(o)
                return o.tag == 'sethp' and o.actorId == w.companion.actorId
                    and o.val == COMPANION_MAX_HP
            end) == 1,
            'the release restores the companion to full')
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 0,
            'the follower waits while the engaged mirror still reads true')

        mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 1,
            'the follower resumes once the mirror catches up')
        assert(w.countSince(mark, isClearEnmity(w.companion.actorId)) == 0,
            'a released companion is not released again')
    end)

    -- Guards the release on death: a dead sentry leaves the live roster, and a
    -- companion still assigned to it would stand idle beside the corpse.
    it('drops a sentry that dies', function()
        local w, sentry = sightedWorld()
        w.tick()
        w.companion._hp = 300
        for index, mob in ipairs(w.area._mobs) do
            if mob == sentry then
                table.remove(w.area._mobs, index)
                break
            end
        end

        local mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isClearEnmity(w.companion.actorId)) == 1,
            'the companion lets go of a dead sentry')
        assert(w.countSince(mark, isTag('removeenmity')) == 0,
            'a dead sentry has no table left to strike')
        assert(w.companion:getHP() == COMPANION_MAX_HP,
            'the release restores the companion to full')
    end)

    -- Guards the leash: a companion left fighting while the player walks on
    -- would pull the ring off the player and trip the distance fail.
    it('breaks the companion off when the player leaves it behind', function()
        local w, sentry, post = sightedWorld()
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, sentry.actorId)) == 1, 'the companion is engaged')

        -- The sentry keeps its chase three yalms off the player, but the player
        -- stands past the leash from the companion.
        w.placePlayer(w.companion.positionX, w.companion.positionZ + ASSIST_LEASH + 5.0)
        w.place(sentry, w.player.positionX + 3.0, w.player.positionZ)
        assert(bahamut.utils.horizontalDistance(w.player.positionX, w.player.positionZ, post.x, post.z)
            < LEASH_RANGE,
            'the player stays inside the sentry\'s own leash')
        local mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isRemoveEnmity(sentry.actorId, w.companion.actorId)) == 1,
            'the break-off strikes the companion from the sentry\'s table')
        assert(w.countSince(mark, isClearEnmity(w.companion.actorId)) == 1,
            'the break-off clears the companion\'s enmity')
        assert(w.countSince(mark, isClearEnmity(sentry.actorId)) == 0,
            'the sentry keeps chasing the player')
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 0,
            'the follower waits out the mirror on the break-off tick')

        mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 1,
            'the companion then runs after the player')
        assert(w.countSince(mark, isCompanionEngage(w, sentry.actorId)) == 0,
            'a companion past the leash is not sent back in')
    end)

    -- Guards an engagement the script never ordered: a sentry that strikes the
    -- companion re-engages it inside the engine with no Lua call.
    it('releases an engine-started engagement and resumes the follower after the mirror lag', function()
        local w, sentry, post = sightedWorld()
        -- Past the leash on the sighting tick, so the companion is not sent.
        w.companion.positionX = w.player.positionX - (ASSIST_LEASH + 5.0)
        w.tick()
        assert(opCount(w.rec, isEngage(sentry.actorId)) == 1, 'the sentry sights the player')
        assert(opCount(w.rec, isCompanionEngage(w, sentry.actorId)) == 0,
            'a companion past the leash is not sent at the sentry')

        -- The player breaks out of assist range while the sentry, still inside
        -- its own leash, strikes the companion beside it.
        w.placePlayer(post.x - (ASSIST_RANGE + 5.0), post.z)
        w.companion.positionX = post.x - 3.0
        w.companion.positionZ = post.z
        w.engineEngage(w.companion)
        local mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isClearEnmity(sentry.actorId)) == 0,
            'the sentry is still engaged on the player')
        assert(w.countSince(mark, isClearEnmity(w.companion.actorId)) == 1,
            'an engine-started engagement with no valid target is released')
        assert(w.countSince(mark, isRemoveEnmity(sentry.actorId, w.companion.actorId)) == 1,
            'the release strikes the companion from the engaged sentry\'s table')
        assert(w.countSince(mark, isTag('removeenmity')) == #w.soldiers,
            'with no known striker the release strikes every live sentry once')
        assert(w.countSince(mark, function(o)
                return o.tag == 'engage' and o.actor == w.companion.actorId
            end) == 0,
            'a sentry out of assist range is not taken up')
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 0,
            'the follower waits while the engaged mirror still reads true')

        mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isMoveOf(w.companion.actorId)) == 1,
            'the follower resumes once the mirror catches up')
    end)

    -- Guards the struck sentry: the sight test never sees a sentry the player
    -- strikes from behind it, so the engine's engagement is what the assist reads.
    it('sends the companion at a sentry the engine engages outside its sight', function()
        local w = makeWorld()
        local post = IMPERIAL_POSTS[IMPERIAL_ORDER[1]]
        local sentry = w.soldiers[1]
        w.placePlayer(post.x - (SIGHT_RANGE + 2.0), post.z)
        w.holdCompanion()
        w.place(sentry, post.x, post.z, w.faceTowardPlusX)
        w.tick()
        assert(opCount(w.rec, isEngage(sentry.actorId)) == 0,
            'a sentry facing away beyond sight range sights nothing')

        w.engineEngage(sentry)
        w.holdCompanion()
        local mark = w.mark()
        w.tick()
        assert(w.countSince(mark, isCompanionEngage(w, sentry.actorId)) == 1,
            'the next tick sends the companion at the struck sentry')
        assert(w.countSince(mark, isMsgFrom(sentry.actorId, text.ENEMIES_SIGHTED)) == 0,
            'an applied sentry calls no sighting')
        assert(w.countSince(mark, isEngage(sentry.actorId)) == 0,
            'the script does not engage an applied sentry again')
    end)

    -- Guards the release lag: the engaged mirror reads a released sentry as
    -- engaged for a tick or more, and applying it would undo the release.
    it('does not re-apply a sentry the sylphs released while its mirror lags', function()
        local w, sentry = sightedWorld()
        w.tick()
        w.requestConcealment()
        w.tick()
        assert(opCount(w.rec, isClearEnmity(sentry.actorId)) == 1,
            'the aura releases the sentry')

        local mark = w.mark()
        for _ = 1, 2 do
            -- The mirror still reads the released fight.
            sentry._engaged = true
            w.tick()
        end

        assert(w.countSince(mark, isCompanionEngage(w, sentry.actorId)) == 0,
            'a sentry released inside the lag window is not taken up again')
    end)

    -- Guards the distance fail: a companion left behind is the eLeMeN force-end,
    -- and it has to survive more than one stray tick.
    it('fails the duty when the companion is left behind for ten ticks', function()
        local w = makeWorld()
        -- Measured where the code measures it: the follower closes 6.8 yalms in
        -- the same tick, so the gap is 63 at the end of each one.
        local preStepGap = COMPANION_FAIL_DISTANCE + 3.0 + 6.8
        for _ = 1, COMPANION_FAIL_TICKS - 1 do
            w.placePlayer(w.companion.positionX + preStepGap, w.companion.positionZ)
            w.tick()
        end

        assert(opCount(w.rec, isTag('contentFinished')) == 0,
            'nine ticks apart is a stray, not a fail')

        w.placePlayer(w.companion.positionX + preStepGap, w.companion.positionZ)
        w.tick()
        assert(opCount(w.rec, isTag('contentFinished')) == 1,
            'ten ticks apart ends the run')

        -- The fail follows the ring's exit radius, so a gap inside the drawn
        -- boundary is never a fail however long it lasts.
        local inside = makeWorld()
        local insideGap = COMPANION_FAIL_DISTANCE - 5.0 + 6.8
        for _ = 1, COMPANION_FAIL_TICKS * 2 do
            inside.placePlayer(inside.companion.positionX + insideGap, inside.companion.positionZ)
            inside.tick()
        end

        assert(opCount(inside.rec, isTag('contentFinished')) == 0,
            'a companion inside the ring\'s exit radius never fails the run')
    end)

    -- Guards the limit: a duty with no wall would let a spotted player wait the
    -- sentries out forever.
    it('fails the duty at the thirty-minute wall', function()
        local w = makeWorld()
        for _ = 1, DUTY_LIMIT_S - 1 do
            w.holdCompanion()
            w.tick()
        end

        assert(opCount(w.rec, isTag('contentFinished')) == 0,
            'the duty runs to its wall')
        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 1,
            'the twenty-minute reminder fires once on the way')

        w.holdCompanion()
        w.tick()
        assert(opCount(w.rec, isTag('contentFinished')) == 1,
            'the thirtieth minute ends the run')
    end)

    -- Guards the fail order and the carry cleanup: a retry that inherited the
    -- podling would deliver a run it never walked.
    it('ejects in the pinned order and takes the podling back', function()
        local w = makeWorld(
            {
                keyItems = { [bahamut.item.PODLING] = true },
                statuses = { [bahamut.statusEffect.INTACT_PODLING_TOTING] = true },
            })
        w.setFlag('CarryingPodling', true)
        w.holdCompanion()
        w.tick()

        w.abort()

        local iPhase = opIndex(w.rec, isSetPhase(RETRY_PHASE))
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFinished = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warpPublic'))
        assert(iPhase and iUnbound and iFinished and iWarp,
            'the fail writes the journal, unbinds, closes the content and warps')
        assert(iPhase < iUnbound and iUnbound < iFinished and iFinished < iWarp,
            'the fail order is journal, 50012, contentFinished, warp')

        local warp = w.rec.ops[iWarp]
        assert(warp.actorId == HOOK_ID, 'the fail warps the starter player handle')
        assert(approx(warp.x, LANDING.x) and approx(warp.y, LANDING.y)
            and approx(warp.z, LANDING.z) and approx(warp.rot, LANDING.rot),
            'the fail ejects onto the public copy of the landing point')

        assert(w.rec.itemLocation == bahamut.inventoryLocation.KEYITEMS,
            'the podling is taken back out of the key items')
        assert(w.rec.keyItems[bahamut.item.PODLING] == nil,
            'the fail takes the podling back')
        assert(w.rec.statuses[bahamut.statusEffect.INTACT_PODLING_TOTING] == nil,
            'the fail takes the carry status back')
        assert(w.rec.charVars.CarryingPodling == false,
            'the fail clears the carry flag so a retry starts empty')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0,
            'a fail must not claim the win')

        local opsBefore = #w.rec.ops
        w.abort()
        assert(#w.rec.ops == opsBefore, 'a second abort records nothing')
    end)
end)

describe('Man300 Toll of the Warden walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local MAN304 = bahamut.quest.mainScenario.FOREVER_TAKEN
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110015: the quest gates on class level 30.
    local TOLL_OF_THE_WARDEN_LEVEL = 30
    -- The Sands roster lives in the zone 181 level-11 copy (rows 1441-1459),
    -- the Consortium in the zone 161 copies, level 1 and the level-2 report copy.
    local PAST_AREA = 'PrivateAreaMasterPast'
    local SANDS_AREA_TYPE = 11
    local WARD_AREA_TYPE = 1
    local REPORT_AREA_TYPE = 2
    -- The ward menu answers with the quest area's place name: the Gridania row
    -- of CITY_INFO in scripts/actor_templates/object/MarketEntrance.lua.
    local PEASANTS_WARD_PLACE_NAME = 2095
    local SETTLED_SIGNAL = 'man300TribesSettled'

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
    end)

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206 }

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. MAN300 .. ']Prog')
    end

    -- Seeds the journal row and the Prog CharVar apart: Prog 0 sits at journal 5
    -- and Prog 5 at journal 0, and the harness seeds only the row.
    local function startAt(zoneId, phase, prog, privateArea, privateAreaType)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = TOLL_OF_THE_WARDEN_LEVEL,
                quests = { { id = MAN300, phase = phase } },
                completed = completedBefore,
                privateArea = privateArea,
                privateAreaType = privateAreaType,
            })
        p.player:seedCharVar('Quest[' .. MAN300 .. ']Prog', prog)
        return p
    end

    local function actorIn(p, zoneId, uniqueId, privateArea, privateAreaType)
        local actorId = p.app:scriptActorId(zoneId, uniqueId, privateArea, privateAreaType)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    -- Puts the adventurer in the mesa duty's director seat, with the waiter
    -- armed on its notice and the veil answered.
    local function seedMesaDuty(p)
        local directorId = p:seedDirector('Quest/QuestDirectorMan30001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan30001')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        return directorId
    end

    -- Together We Stand's payout grants this quest on the notice that pays it,
    -- so the holder state is written on the far side of the Ul'dah warp.
    it('grants the holder state on Together We Stand\'s after-warp notice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = TOLL_OF_THE_WARDEN_LEVEL,
                quests = { { id = MAN206, phase = 30 } },
                completed = { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200 },
                privateArea = PAST_AREA,
                privateAreaType = SANDS_AREA_TYPE,
            })
        p.player:seedCharVar('Quest[' .. MAN206 .. ']Prog', 30)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man206_Ws_Tataru', PAST_AREA, SANDS_AREA_TYPE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH)

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the turn-in\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN206):assertHasQuest(MAN300):assertPhase(MAN300, 5)
        assert(progOf(p) == 0, 'the holder sits at Prog 0, got ' .. tostring(progOf(p)))
    end)

    -- The west office door is the Solar's entrance: the ask comes first, then
    -- the first push plays the briefing and arms Tataru's accept. A Prog 0
    -- holder standing in level 11 with the flag unset walks in without the
    -- level-12 area flip.
    it('plays the Solar scene on the west office door and cues Tataru', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 5, 0, PAST_AREA, SANDS_AREA_TYPE)
        local westDoorActorId =
            actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man206_Ws_Office_W_Door', PAST_AREA, SANDS_AREA_TYPE)

        p:trigger(westDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000')
        p:advanceEvent():expectSucceeded()

        p:assertNamedFlag(MAN300, 'OfficeSceneSeen', true)
        p:assertPhase(MAN300, 5)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(PAST_AREA, SANDS_AREA_TYPE)
        p:assertQuestEnpc(MAN300, bahamut.enpcClass.TATARU, bahamut.questIcon.MAP)
    end)

    -- The pre-briefing copy: the briefing ends in a same-zone flip to level 11,
    -- where the zone-in derive arms Tataru's accept.
    it('flips the level-12 briefing into the level-11 copy', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 5, 0, PAST_AREA, 12)
        local westDoorActorId =
            actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man300_Ws_Office_W_Door', PAST_AREA, 12)
        assert(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man300_Ws_Tataru', PAST_AREA, 12) ~= 0,
            'Tataru should resolve from the level-12 spawn rows')

        p:trigger(westDoorActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000')
        p:advanceEvent():expectSucceeded()

        p:assertNamedFlag(MAN300, 'OfficeSceneSeen', true)
        p:assertPhase(MAN300, 5)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(PAST_AREA, SANDS_AREA_TYPE)
        p:drain()
        p:assertQuestEnpc(MAN300, bahamut.enpcClass.TATARU, bahamut.questIcon.MAP)
    end)

    it('takes Tataru\'s accept to Prog 5 at journal 0', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 5, 0, PAST_AREA, SANDS_AREA_TYPE)
        p.player:seedCharVar('Quest[' .. MAN300 .. ']OfficeSceneSeen', 1)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man206_Ws_Tataru', PAST_AREA, SANDS_AREA_TYPE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pEStart')
        p:advanceEvent(1):expectSucceeded()

        p:assertPhase(MAN300, 0)
        assert(progOf(p) == 5, 'the accept moves the Prog to 5, got ' .. tostring(progOf(p)))
    end)

    -- The Gridania ward menu owns the choice loop; the quest hands the
    -- template its Peasants Ward hooks by name.
    it('enters the Peasants Ward from the production Gridania ward menu', function()
        local p = startAt(bahamut.zone.GRIDANIA_206, 0, 5)
        local entranceActorId = actorIn(p, bahamut.zone.GRIDANIA_206, 'Market_Entrance_Gridania')

        p:trigger(entranceActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('eventPushChoiceAreaOrQuest')
        p:advanceEvent(PEASANTS_WARD_PLACE_NAME)
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN300, 10)
        assert(progOf(p) == 10, 'the first entry moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.PEASANTS_WARD):assertPrivateArea(PAST_AREA, WARD_AREA_TYPE)
        actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw_Hedyn', PAST_AREA, WARD_AREA_TYPE)
        p:assertQuestEnpc(MAN300, bahamut.enpcClass.HEDYN, bahamut.questIcon.MAP)
    end)

    -- pE20 fades in after a warp, so the briefing ends at the reception door
    -- inside the same copy.
    it('takes Hedyn\'s briefing to Prog 15 inside the ward', function()
        local p = startAt(bahamut.zone.PEASANTS_WARD, 10, 10, PAST_AREA, WARD_AREA_TYPE)
        local hedynActorId = actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw_Hedyn', PAST_AREA, WARD_AREA_TYPE)

        p:trigger(hedynActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN300, 15)
        assert(progOf(p) == 15, 'the briefing moves the Prog to 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.PEASANTS_WARD):assertPrivateArea(PAST_AREA, WARD_AREA_TYPE)
    end)

    -- The camp push is journal-only: counter 0 turns the row to 266 and the
    -- Prog waits for the pearl read. The dispatch case 'rings the Drybone
    -- pearl once and holds the Prog at 15' owns the second push.
    it('rings the Drybone pearl on the camp push and holds the Prog', function()
        local p = startAt(bahamut.zone.EASTERN_THANALAN, 15, 15)
        local triggerActorId = actorIn(p, bahamut.zone.EASTERN_THANALAN, 'Man300_Drybone_Trig')

        p:trigger(triggerActorId, 'pushDefault', 'push'):expectSucceeded()
        p:assertCounter(MAN300, 0, 5):assertPhase(MAN300, 15)
        assert(progOf(p) == 15, 'the camp push holds the Prog at 15, got ' .. tostring(progOf(p)))
    end)

    -- The dispatch 'the mesa push' beat and 'builds the mesa content area and
    -- forwards the companion tuples' own the content area the launch enters.
    it('launches the mesa duty from its trigger', function()
        local p = startAt(bahamut.zone.EASTERN_THANALAN, 20, 20)
        local triggerActorId = actorIn(p, bahamut.zone.EASTERN_THANALAN, 'Man300_Mesa_Trig')
        p:assertQuestEnpc(MAN300, bahamut.enpcClass.CNJ_GUILD_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE30')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN300, 25)
        assert(progOf(p) == 25, 'the launch moves the Prog to 25, got ' .. tostring(progOf(p)))
    end)

    -- The briefing plays inside the notice event after the veil, a calibration on captures that
    -- show man30040 within 15 s of entry (AWFs4RDjIfA 00:02:34).
    -- A waiter that parks again cannot advance the Prog, so it only marks the scene seen for the
    -- content tick and parks on the settle pair. A seeded area runs no onCreate or tick.
    it('plays the briefing after the veil and parks the Prog 25 waiter on the settle pair', function()
        local p = startAt(bahamut.zone.EASTERN_THANALAN, 25, 25)
        local directorId = seedMesaDuty(p)
        p:expectSucceeded():expectDelegatedEvent('pE40')
        p:assertNamedFlag(MAN300, 'BriefingSeen', false)

        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        p:assertNamedFlag(MAN300, 'BriefingSeen', true)
        p:assertWaitSignal(SETTLED_SIGNAL)
        p:assertPhase(MAN300, 25)
        assert(progOf(p) == 25, 'the waiter leaves the Prog at 25, got ' .. tostring(progOf(p)))
    end)

    -- A Parley win settles its tribe in the handler; the waiter only wakes,
    -- refreshes the shaman's route and parks again. A Prog 30 landing plays no briefing.
    it('wakes the waiter on a Parley win without a scene', function()
        local p = startAt(bahamut.zone.EASTERN_THANALAN, 30, 30)
        seedMesaDuty(p)
        p:expectSucceeded():expectNoDelegatedEvent('pE40')
        p:assertNamedFlag(MAN300, 'BriefingSeen', false)
        p:assertWaitSignal(SETTLED_SIGNAL)

        p.player:seedCharVar('Quest[' .. MAN300 .. ']AmaljaaSettled', 1)
        p:driveSignal('parley:won')
        assert(#p:eventFunctions() == 0, 'the Parley wake delegates nothing')
        p:assertPhase(MAN300, 30)
        p:assertWaitSignal(SETTLED_SIGNAL)
    end)

    -- Both tribes settled: the waiter plays the Ascian scene, advances and
    -- rides the adventurer out to the public mesa.
    it('completes the duty on the settle signal', function()
        local p = startAt(bahamut.zone.EASTERN_THANALAN, 30, 30)
        p.player:seedCharVar('Quest[' .. MAN300 .. ']AmaljaaSettled', 1)
        p.player:seedCharVar('Quest[' .. MAN300 .. ']IxalSettled', 1)
        local directorId = seedMesaDuty(p)
        p:assertWaitSignal(SETTLED_SIGNAL)

        p:driveSignal(SETTLED_SIGNAL)           -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE50 park
            :expectSucceeded()
            :expectDelegatedEvent('pE50')
        p.player:updateEvent(directorId, 5) -- resume delegate -> advance + exit

        p:assertPhase(MAN300, 35)
        assert(progOf(p) == 35, 'the settle moves the Prog to 35, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.EASTERN_THANALAN):assertPublicArea()
    end)

    -- man30060 fades in only after a warp, so the report rides out to Gridania
    -- and the notice there completes the quest.
    it('rides the report out to Gridania and completes on the notice', function()
        local p = startAt(bahamut.zone.PEASANTS_WARD, 35, 35, PAST_AREA, REPORT_AREA_TYPE)
        local hedynActorId =
            actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw2_Hedyn', PAST_AREA, REPORT_AREA_TYPE)

        p:trigger(hedynActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE60')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa')
        p:assertNamedFlag(MAN300, 'RewardSceneSeen', true)
        p:assertHasQuest(MAN300):assertPhase(MAN300, 35)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN300)
        p:assertHasQuest(MAN304):assertPhase(MAN304, 1)
    end)
end)

describe('SimpleContentMan30001 mesa onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/data/instance_routes.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Eastern_Thanalan/Toll_of_the_Warden.lua'

    local ZONE = bahamut.zone.EASTERN_THANALAN
    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte.
    local function contentNpcActorId(spawnSlot)
        return 1073741824 + (ZONE * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local QUEST_ACTOR_ID = bahamut.actorId.QUEST_MASK + MAN300
    local PLAYER_ID = 40001 -- the area:getPlayers() roster entry and the hook player share the actor id
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MINIMUM_HP_LOCK = 114
    local FIGHTER_HP = 2400

    local SAY = bahamut.messageType.SAY
    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENTERED = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE
    local TEXT_DISENGAGE = bahamut.gameMessage.M32_TARGET_WILL_DISENGAGED_20_SECONDS
    -- worldMaster rows the message enum does not pin.
    local TEXT_SECONDS = 25019
    local TEXT_OBJECTIVE = 51022
    local TEXT_WILL_TO_FIGHT = 51002
    local SETTLED_SIGNAL = 'man300TribesSettled'

    local DUTY_LIMIT_S = 30 * 60
    local SETTLE_DELAY_S = 15
    local SIGNAL_RESEND_S = 5
    -- 32606 reads "disengaged in 20 seconds"; a subdued fighter stays past it.
    local CLAIM_RELEASE_S = 20
    local RETRY_PHASE = 20

    local COMPANION_CLASS_ID = 1070005
    local COMPANION_NICKNAME = 'Corwin'
    local COMPANION_MAX_HP = 2400

    local spawn = bahamut.battleNpcSpawn.EASTERN_THANALAN
    local COMPANION_BNPC_ID = spawn.PATH_COMPANION_1
    -- The landing, and the public exit on Nananoby's marker 11001506.
    local LANDING = { x = 1001.755, y = 252.750, z = -280.197, rot = 1.010 }
    local PUBLIC_EJECT = { x = 1034.830, y = 251.660, z = -269.040, rot = -2.860 }

    -- Display ids, engage rows and withdrawal rows per the retail attributions:
    -- drubber 521/527, bowyer 522/528, swordfighters 524/525 and 530/531.
    local FIGHTERS =
    {
        {
            bnpcId = spawn.IXALI_SWORDFIGHTER_1,
            tribe = 'ixal',
            display = 3206404,
            engage = 524,
            withdraw = 530,
            post = { x = LANDING.x + 4.0, z = LANDING.z },
        },
        {
            bnpcId = spawn.IXALI_SWORDFIGHTER_2,
            tribe = 'ixal',
            display = 3206404,
            engage = 525,
            withdraw = 531,
            post = { x = LANDING.x - 4.0, z = LANDING.z },
        },
        {
            bnpcId = spawn.AMALJAA_DRUBBER_1,
            tribe = 'amaljaa',
            display = 3206503,
            engage = 521,
            withdraw = 527,
            post = { x = LANDING.x, z = LANDING.z + 4.0 },
        },
        {
            bnpcId = spawn.AMALJAA_BOWYER_1,
            tribe = 'amaljaa',
            display = 3206511,
            engage = 522,
            withdraw = 528,
            post = { x = LANDING.x, z = LANDING.z - 4.0 },
        },
    }

    local MESA_CROWD =
    {
        { classId = bahamut.enpcClass.NANANOBY,            uniqueId = 'Man300_Nananoby',            x = 1034.830, y = 251.660, z = -269.040, rot = -0.974 },
        { classId = bahamut.enpcClass.ALMXIO,              uniqueId = 'Man300_Almxio',              x = 1032.456, y = 251.827, z = -271.512, rot = -1.297 },
        { classId = bahamut.enpcClass.ZOXIO,               uniqueId = 'Man300_Zoxio',               x = 1032.292, y = 252.210, z = -273.272, rot = -1.387 },
        { classId = bahamut.enpcClass.LOYAL_IXAL,          uniqueId = 'Man300_Loyal_Ixal',          x = 1025.807, y = 251.071, z = -238.023, rot = -1.907 },
        { classId = bahamut.enpcClass.ABLE_BODIED_AMALJAA, uniqueId = 'Man300_Able_Bodied_Amaljaa', x = 1013.015, y = 251.960, z = -272.674, rot = 0.713 },
    }
    local BALLOON = { classId = bahamut.enpcClass.IXALI_BALLOON, uniqueId = 'Man300_Ixali_Balloon', x = 1037.955, y = 251.258, z = -231.589, rot = -1.968 }

    local function approx(a, b, eps)
        return type(a) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgFrom(owner, id)
        return function(o) return o.tag == 'msg' and o.owner == owner and o.id == id end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isDespawn(actorId) return function(o) return o.tag == 'despawn' and o.actorId == actorId end end
    local function isMoveOf(actorId) return function(o) return o.tag == 'moveto' and o.actorId == actorId end end
    local function isClearEnmityOf(actorId) return function(o) return o.tag == 'clearenmity' and o.actorId == actorId end end
    local function isUnattackable(actorId)
        return function(o) return o.tag == 'setattackable' and o.actorId == actorId and o.value == false end
    end
    local function isAttackableOp(actorId)
        return function(o) return o.tag == 'setattackable' and o.actorId == actorId end
    end
    local function isCompanionEngage(w, target)
        return function(o) return o.tag == 'engage' and o.actor == w.companion.actorId and o.target == target end
    end
    local function isWillToFight(display, count)
        return function(o)
            return o.tag == 'msg' and o.id == TEXT_WILL_TO_FIGHT and o.owner == WORLD_MASTER_ID
                and o.params[1] == display and o.params[2] == count
        end
    end
    local function isSetFlag(name, value)
        return function(o) return o.tag == 'setflag' and o.name == name and o.value == value end
    end

    local function opCount(rec, pred, from, to)
        local n = 0
        for index = (from or 0) + 1, to or #rec.ops do
            if pred(rec.ops[index]) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred, from)
        for index = (from or 0) + 1, #rec.ops do
            if pred(rec.ops[index]) then return index end
        end

        return nil
    end

    local function makeHandle(id, rec)
        local a = { actorId = id, positionX = 0, positionY = 0, positionZ = 0 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z, rot, state)
            rec.ops[#rec.ops + 1] =
            { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- _enmity is the engine's enmity table and _engaged the combatEngaged mirror
    -- isEngaged reads; the world copies one onto the other after each tick.
    local function promote(a, rec, post, maxHp)
        a.positionX, a.positionY, a.positionZ = post.x, post.y or LANDING.y, post.z
        a._enmity = false
        a._engaged = false
        a._maxHp = maxHp
        a._hp = maxHp
        a.isEngaged = function(self) return self._engaged == true end
        a.clearEnmity = function(self)
            self._enmity = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        a.setAttackable = function(self, value)
            rec.ops[#rec.ops + 1] = { tag = 'setattackable', actorId = self.actorId, value = value }
        end
        a.removeEnmity = function(self, target)
            rec.ops[#rec.ops + 1] = { tag = 'removeenmity', actorId = self.actorId, target = target }
        end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, val = hp }
        end
        return a
    end

    local function makeWorld(opts)
        opts = opts or {}
        local rec =
        {
            ops = {},
            spawnIds = {},
            spawns = {},
            spawnHandles = {},
            directorAdds = {},
            spawnedActors = {},
            charVars = opts.charVars or {},
            prog = opts.prog or 30,
        }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local instanceActors = {}
        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, spawnArea, classId, displayName)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            rec.spawns[#rec.spawns + 1] =
            { bnpcId = bnpcId, area = spawnArea, classId = classId, displayName = displayName }
            if opts.noCompanion and bnpcId == COMPANION_BNPC_ID then
                return nil
            end

            local handle = makeHandle(contentNpcActorId(bnpcId), rec)
            rec.spawnHandles[bnpcId] = handle
            return handle
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            rec.ops[#rec.ops + 1] =
            { tag = 'warpPublic', actorId = actor and actor.actorId, x = x, y = y, z = z, rot = rot }
        end
        -- The engine's non-lethal removal drops the member from the live roster.
        worldManager.despawnActor = function(a, b)
            local actorId = type(a) == 'table' and b or a
            rec.ops[#rec.ops + 1] = { tag = 'despawn', actorId = actorId }
            for index, mob in ipairs(area._mobs) do
                if mob.actorId == actorId then
                    table.remove(area._mobs, index)
                    break
                end
            end
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The hook's full player handle. The roster entry has no quest surface,
        -- so every quest read and write must name this handle.
        local hookPlayer = { actorId = HOOK_ID }
        local ownedQuest = { questId = MAN300 }
        hookPlayer.getQuest = function(_self, id)
            if id == MAN300 then
                return ownedQuest
            end

            return nil
        end
        -- Spent milestones, as the engine keeps them on the quest.
        local spentMilestones = {}
        local function assertHookSubject(subject, method)
            assert(rawequal(subject, hookPlayer),
                'Quest:' .. method .. ' must take the hook player, not the area:getPlayers() roster entry')
        end
        env.Quest =
        {
            getByQuestId = function(_id)
                return
                {
                    getProg = function(_self, subject)
                        assertHookSubject(subject, 'getProg')
                        return rec.prog
                    end,
                    getFlag = function(_self, subject, name)
                        assertHookSubject(subject, 'getFlag')
                        return rec.charVars[name] == true
                    end,
                    setFlag = function(_self, subject, name, value)
                        assertHookSubject(subject, 'setFlag')
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setflag', name = name, value = value }
                    end,
                    getCharVar = function(_self, subject, name)
                        assertHookSubject(subject, 'getCharVar')
                        return rec.charVars[name]
                    end,
                    setCharVar = function(_self, subject, name, value)
                        assertHookSubject(subject, 'setCharVar')
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setcharvar', name = name, value = value }
                    end,
                    -- The engine's answers: a spent milestone or a Prog off prog.from applies nothing.
                    transition = function(_self, subject, spec)
                        assertHookSubject(subject, 'transition')
                        if spentMilestones[spec.milestone] then
                            return 'alreadyApplied'
                        end

                        if spec.prog.from ~= rec.prog then
                            return 'preconditionFailed'
                        end

                        spentMilestones[spec.milestone] = true
                        rec.ops[#rec.ops + 1] =
                        {
                            tag = 'transition',
                            milestone = spec.milestone,
                            cause = spec.cause,
                            from = spec.prog.from,
                            to = spec.prog.to,
                            phase = spec.journal and spec.journal.phase,
                        }
                        rec.prog = spec.prog.to
                        return 'applied'
                    end,
                }
            end,
        }
        -- The real quest namespace with the ENpc refresh recorded.
        local questNamespace = setmetatable(
            {
                refreshENpcs = function(activeQuest)
                    rec.ops[#rec.ops + 1] = { tag = 'refreshENpcs', quest = activeQuest }
                    return true
                end,
            }, { __index = bahamut.quest })
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = questNamespace,
            questText = bahamut.questText,
            enpcClass = bahamut.enpcClass,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            instance = bahamut.instance,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    { tag = 'engage', actor = actor and actor.actorId, target = target and target.actorId }
                    if actor then
                        actor._enmity = true
                        actor._engaged = true
                    end
                end,
            },
        }
        env.bahamut.utils = bahamut.utils
        -- assist and follow are the real helpers; engage stays the recording fake.
        local engageTarget = env.bahamut.ally.engageTarget
        local allyChunk, allyErr = loadfile('scripts/globals/ally.lua')
        assert(allyChunk, 'failed to loadfile ally: ' .. tostring(allyErr))
        setfenv(allyChunk, env)
        allyChunk()
        env.bahamut.ally.engageTarget = engageTarget

        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, logType, ...)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, logType = logType, params = { n = select('#', ...), ... } }
        end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] = { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end
        area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot, motionPack)
            local handle = makeHandle(60000 + #rec.spawnedActors, rec)
            handle.positionX, handle.positionY, handle.positionZ = x, y, z
            rec.spawnedActors[#rec.spawnedActors + 1] =
            {
                actorId = handle.actorId,
                classId = classId,
                uniqueId = uniqueId,
                x = x,
                y = y,
                z = z,
                rot = rot,
                motionPack = motionPack,
            }
            rec.ops[#rec.ops + 1] = { tag = 'spawnActor', classId = classId, uniqueId = uniqueId }
            instanceActors[handle.actorId] = handle
            return handle
        end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table' and type(content.onUpdate) == 'function',
            'the content chunk returns a table with onUpdate')

        local w = { content = content, rec = rec, area = area, dead = false, elapsed = 0 }
        hookPlayer.currentParty =
        {
            addMember = function(_self, memberActorId)
                rec.ops[#rec.ops + 1] = { tag = 'party', actorId = memberActorId }
            end,
        }
        hookPlayer.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        hookPlayer.getSNpcActorClassId = function() return COMPANION_CLASS_ID end
        hookPlayer.getSNpcNickname = function() return COMPANION_NICKNAME end
        hookPlayer.getSNpcPersonality = function() return 4 end
        hookPlayer.getActorInInstance = function(_self, actorId) return instanceActors[actorId] end
        hookPlayer.isDead = function() return w.dead end

        local director =
        {
            addMember = function(_self, member) rec.directorAdds[#rec.directorAdds + 1] = member end,
            startContentGroup = function(_self) rec.ops[#rec.ops + 1] = { tag = 'startContentGroup' } end,
        }

        content.onCreate(hookPlayer, area, director)

        -- The engine's contentRoster entry: positions and, while an attack is
        -- active, the target id. It has no disengage and no quest surface.
        local player = { actorId = PLAYER_ID, positionX = LANDING.x, positionY = LANDING.y, positionZ = LANDING.z }
        area._players = { player }
        -- Disengage ends the active attack, so the roster entry drops its target.
        hookPlayer.disengage = function(self)
            rec.ops[#rec.ops + 1] = { tag = 'disengage', actorId = self.actorId }
            player.target = nil
        end

        local fighters = {}
        for index, fighter in ipairs(FIGHTERS) do
            local handle = rec.spawnHandles[fighter.bnpcId]
            assert(handle, 'onCreate should have spawned battle npc ' .. tostring(fighter.bnpcId))
            promote(handle, rec, fighter.post, FIGHTER_HP)
            fighters[index] = handle
            area._mobs[#area._mobs + 1] = handle
        end

        local companion = rec.spawnHandles[COMPANION_BNPC_ID]
        if companion ~= nil then
            promote(companion, rec, { x = LANDING.x - 2.0, z = LANDING.z }, COMPANION_MAX_HP)
            instanceActors[companion.actorId] = companion
            area._allies[#area._allies + 1] = companion
        end

        local promoted = {}
        for _, handle in ipairs(fighters) do promoted[#promoted + 1] = handle end

        if companion ~= nil then promoted[#promoted + 1] = companion end

        w.hookPlayer, w.director, w.player, w.ownedQuest = hookPlayer, director, player, ownedQuest
        w.fighters, w.companion = fighters, companion
        w.sword1, w.sword2, w.drubber, w.bowyer = fighters[1], fighters[2], fighters[3], fighters[4]
        w.set = function(name, value) rec.charVars[name] = value end
        w.tick = function()
            w.elapsed = w.elapsed + 1
            content.onUpdate(hookPlayer, area)
            for _, handle in ipairs(promoted) do
                handle._engaged = handle._enmity
            end
        end
        w.ticks = function(count)
            for _ = 1, count do w.tick() end
        end
        w.tickTo = function(second)
            while w.elapsed < second do w.tick() end
        end
        -- An engagement the engine starts on its own, as when the player strikes a fighter.
        w.engineEngage = function(actor)
            actor._enmity = true
            actor._engaged = true
        end
        w.floor = function(actor) actor._hp = 1 end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        w.mark = function() return #rec.ops end
        return w
    end

    local function assertFail(w, from, eject, label)
        local iPhase = opIndex(w.rec, function(o)
            return o.tag == 'setphase' and o.questActorId == QUEST_ACTOR_ID and o.phase == RETRY_PHASE
        end, from)
        local iUnbound = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), from)
        local iFinished = opIndex(w.rec, isTag('contentFinished'), from)
        assert(iPhase and iFinished and iPhase < iFinished,
            label .. ' writes journal 20 and finishes the content')
        if iUnbound ~= nil then
            assert(iPhase < iUnbound and iUnbound < iFinished,
                label .. ' keeps the pinned order: journal, unbind line, contentFinished')
        end

        local iWarp = opIndex(w.rec, isTag('warpPublic'), from)
        if eject then
            assert(iWarp ~= nil and iFinished < iWarp, label .. ' ejects after the content closes')
            local warp = w.rec.ops[iWarp]
            assert(warp.actorId == HOOK_ID and approx(warp.x, PUBLIC_EJECT.x) and approx(warp.y, PUBLIC_EJECT.y)
                and approx(warp.z, PUBLIC_EJECT.z) and approx(warp.rot, PUBLIC_EJECT.rot),
                label .. ' ejects the starter to the public exit on marker 11001506')
        else
            assert(iWarp == nil, label .. ' ejects no one')
        end
    end

    -- Guards the roster: four fighters off their spawn rows with the floor,
    -- the five mesa actors on their points, the player's own companion held
    -- passive, the balloon last, and a retry that starts both tribes fresh.
    it('onCreate spawns the fighters, the cast, the companion and the balloon', function()
        local w = makeWorld(
            {
                charVars =
                {
                    AmaljaaIntroduced = true,
                    IxalIntroduced = true,
                    AmaljaaSettled = true,
                    IxalSettled = true,
                    ParleyUnlockShown = true,
                    ParleyWinSeen = true,
                    ParleyTutorialSeen = true,
                    ParleyInProgress = 1,
                    DutyExpired = 1,
                },
            })
        local rec = w.rec

        assert(#rec.spawnIds == #FIGHTERS + 1, 'four fighters and the companion spawn off their rows, got '
            .. #rec.spawnIds)
        for index, fighter in ipairs(FIGHTERS) do
            assert(rec.spawnIds[index] == fighter.bnpcId, 'fighter ' .. index .. ' is battle npc ' .. fighter.bnpcId)
            assert(rec.spawns[index].classId == nil and rec.spawns[index].displayName == nil,
                'fighter ' .. index .. ' keeps its pool class and name')
            local actorId = w.fighters[index].actorId
            assert(opCount(rec, function(o)
                return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK and o.val == 1
            end) == 1, 'fighter ' .. index .. ' takes the HP floor of 1')
            assert(opCount(rec, function(o)
                return o.tag == 'changestate' and o.actorId == actorId and o.state == bahamut.actorState.ACTIVE
            end) == 1, 'fighter ' .. index .. ' renders hostile')
        end

        local companionSpawn = rec.spawns[#FIGHTERS + 1]
        assert(companionSpawn.bnpcId == COMPANION_BNPC_ID and companionSpawn.classId == COMPANION_CLASS_ID
            and companionSpawn.displayName == COMPANION_NICKNAME,
            'the companion spawns with the player\'s class and nickname')
        local companionId = w.companion.actorId
        assert(opCount(rec, function(o)
            return o.tag == 'changestate' and o.actorId == companionId and o.state == bahamut.actorState.PASSIVE
        end) == 1, 'the companion holds passive')
        assert(opCount(rec, function(o)
            return o.tag == 'setmod' and o.actorId == companionId and o.mod == MINIMUM_HP_LOCK and o.val == 1
        end) == 1, 'the companion is locked above 0 HP')
        assert(opCount(rec, isTag('party')) == 1 and opCount(rec, function(o)
            return o.tag == 'party' and o.actorId == companionId
        end) == 1, 'the companion alone joins the party')
        assert(opCount(rec, function(o) return o.tag == 'setmod' and o.actorId == HOOK_ID end) == 0,
            'the player takes no HP lock: a knockout fails the duty')

        assert(#rec.spawnedActors == #MESA_CROWD + 1, 'the five mesa actors and the balloon spawn by class')
        for index, expected in ipairs(MESA_CROWD) do
            local got = rec.spawnedActors[index]
            assert(got.classId == expected.classId and got.uniqueId == expected.uniqueId
                and approx(got.x, expected.x) and approx(got.y, expected.y) and approx(got.z, expected.z)
                and approx(got.rot, expected.rot) and (got.motionPack or 0) == 0,
                'mesa actor ' .. index .. ' is ' .. expected.uniqueId .. ' on its point')
        end

        local balloon = rec.spawnedActors[#rec.spawnedActors]
        assert(balloon.classId == BALLOON.classId and balloon.uniqueId == BALLOON.uniqueId
            and approx(balloon.x, BALLOON.x) and approx(balloon.z, BALLOON.z),
            'the balloon spawns last')

        for _, name in ipairs(
            { 'AmaljaaIntroduced', 'IxalIntroduced', 'AmaljaaSettled', 'IxalSettled',
                'ParleyUnlockShown', 'ParleyWinSeen',
            }) do
            assert(opCount(rec, isSetFlag(name, false)) == 1 and rec.charVars[name] == false,
                'onCreate clears ' .. name)
        end

        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'ParleyTutorialSeen' end) == 0
            and rec.charVars.ParleyTutorialSeen == true,
            'the tutorial flag holds for the quest\'s whole run')
        assert(rec.charVars.ParleyInProgress == 0 and rec.charVars.DutyExpired == 0,
            'onCreate clears the open-game and expiry vars')
        assert(#rec.directorAdds == 1 + 1 + 1 + #MESA_CROWD + #FIGHTERS + 1,
            'the director rosters the player, itself, the companion, the cast, the fighters and the balloon')
        assert(rec.ops[#rec.ops].tag == 'startContentGroup', 'the content group starts last')
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('signal')) == 0,
            'onCreate sends nothing')
    end)

    it('fails a run with no companion, ejecting the player', function()
        local w = makeWorld({ noCompanion = true })
        assertFail(w, 0, true, 'a companionless run')
        assert(opCount(w.rec, isTag('startContentGroup')) == 0, 'a companionless run starts no group')
        local mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a finished run ticks nothing')
    end)

    -- Guards the entry lines in the retail order after the transfer's own
    -- entered-instance line, with the banner naming both tribes' fighters in the plural.
    it('sends the entry lines once, in the retail order', function()
        local w = makeWorld()
        w.tick()
        assert(opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_ENTERED)) == nil,
            'the entered-instance line is the transfer\'s, never the tick\'s')
        local iBound = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND))
        local iObjective = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_OBJECTIVE))
        local iTime = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.id == TEXT_TIME and o.params[1] == 30
        end)
        assert(iBound and iObjective and iTime and iBound < iObjective and iObjective < iTime,
            'the entry states the duty, the objective, then the limit')
        local objective = w.rec.ops[iObjective]
        assert(objective.params.n == 4 and objective.params[1] == 3206503 and objective.params[2] == 2
            and objective.params[3] == 3206404 and objective.params[4] == 2,
            'the banner names (3206503, 2, 3206404, 2)')
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isTag('msg'), mark) == 0, 'a later tick repeats no entry line')
    end)

    -- Guards the reminder schedule: 20, 10 and 5 minutes left, then the
    -- 30-second line, each once.
    it('reminds at 20, 10 and 5 minutes and 30 seconds left, once each', function()
        local w = makeWorld()
        local function reminders(id, value)
            return opCount(w.rec, function(o) return o.tag == 'msg' and o.id == id and o.params[1] == value end)
        end
        local schedule =
        {
            { second = 600,               id = TEXT_TIME,    value = 20 },
            { second = 1200,              id = TEXT_TIME,    value = 10 },
            { second = 1500,              id = TEXT_TIME,    value = 5 },
            { second = DUTY_LIMIT_S - 30, id = TEXT_SECONDS, value = 30 },
        }
        for _, step in ipairs(schedule) do
            w.tickTo(step.second - 1)
            assert(reminders(step.id, step.value) == 0, step.id .. ' (' .. step.value .. ') waits for '
                .. step.second .. ' s')
            w.tick()
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires at '
                .. step.second .. ' s')
        end

        w.tickTo(DUTY_LIMIT_S - 1)
        for _, step in ipairs(schedule) do
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires once')
        end
    end)

    -- Guards the engage dialogue: each fighter's own row, once, as speech.
    it('gives each engaged fighter its own engage line once', function()
        for index, fighter in ipairs(FIGHTERS) do
            local w = makeWorld()
            w.tick()
            local mob = w.fighters[index]
            w.engineEngage(mob)
            w.ticks(3)
            local lines = opCount(w.rec, function(o)
                return o.tag == 'msg' and o.owner == mob.actorId and o.id == fighter.engage and o.logType == SAY
            end)
            assert(lines == 1, 'fighter ' .. index .. ' says row ' .. fighter.engage .. ' once, got ' .. lines)
        end
    end)

    -- Guards the non-lethal withdrawal: the lines, the claim release as the fighter gives up (AWFs4RDjIfA
    -- 00:04:50 to 00:05:00), then out of combat for good. No capture shows a subdued fighter walk off or vanish.
    it('withdraws a fighter at the floor and keeps it on the field, unattackable', function()
        local w = makeWorld()
        w.tick()
        local drubber, bowyer = w.drubber, w.bowyer
        drubber.positionX, drubber.positionZ = w.player.positionX + 3.0, w.player.positionZ
        w.player.target = drubber.actorId
        w.floor(drubber)
        local mark = w.mark()
        w.tick()
        local withdrawnAt = w.elapsed

        local iCount = opIndex(w.rec, isWillToFight(3206503, 1), mark)
        local iLine = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.owner == drubber.actorId and o.id == 527 and o.logType == SAY
        end, mark)
        local iRelease = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_DISENGAGE), mark)
        local iClear = opIndex(w.rec, isClearEnmityOf(drubber.actorId), mark)
        local iUnattackable = opIndex(w.rec, isUnattackable(drubber.actorId), mark)
        local iDisengage = opIndex(w.rec, isTag('disengage'), mark)
        assert(iCount and iLine and iRelease and iClear and iUnattackable and iDisengage
            and iCount < iLine and iLine < iRelease and iRelease < iClear and iClear < iUnattackable
            and iUnattackable < iDisengage,
            'the withdrawal prints 51002, the fighter\'s line and 32606, clears enmity, turns unattackable, '
            .. 'then disengages')
        assert(w.rec.ops[iRelease].params.n == 0, 'the claim-release line carries no parameter')
        assert(opCount(w.rec, isAttackableOp(drubber.actorId)) == 1, 'the fighter turns unattackable once')
        assert(opCount(w.rec, isSetFlag('AmaljaaSettled', true)) == 0, 'one fighter does not settle the tribe')

        w.player.target = nil
        w.floor(bowyer)
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isWillToFight(3206511, 2), mark) == 1, 'the tribe\'s second fighter prints count 2')
        assert(opCount(w.rec, isUnattackable(bowyer.actorId), mark) == 1, 'the second fighter turns unattackable')
        assert(opCount(w.rec, isTag('disengage'), mark) == 0, 'no disengage when the owner targets another actor')
        assert(opCount(w.rec, isSetFlag('AmaljaaSettled', true), mark) == 1, 'the second withdrawal settles the tribe')

        local function assertStays(label)
            for _, mob in ipairs({ drubber, bowyer }) do
                assert(opCount(w.rec, isDespawn(mob.actorId)) == 0, label .. ': the fighter is never removed')
                assert(opCount(w.rec, isMoveOf(mob.actorId)) == 0, label .. ': the fighter never walks')
                assert(opCount(w.rec, isClearEnmityOf(mob.actorId)) == 1
                    and opCount(w.rec, isAttackableOp(mob.actorId)) == 1,
                    label .. ': the withdrawal alone touches its enmity and its attackability')
            end
        end
        w.tickTo(withdrawnAt + CLAIM_RELEASE_S)
        assertStays('20 s on')
        w.tickTo(withdrawnAt + 60)
        assertStays('60 s on')
        w.tickTo(DUTY_LIMIT_S)
        assert(opCount(w.rec, isTag('contentFinished')) == 1, 'the duty ends at its wall')
        w.ticks(3)
        assertStays('at the duty\'s end')
    end)

    -- Guards the fight route end to end on the tick side: two swordfighters
    -- at the floor settle the Ixal, and both stay on the field.
    it('settles the Ixal when both swordfighters withdraw', function()
        local w = makeWorld()
        w.tick()
        w.floor(w.sword1)
        w.tick()
        local first = w.elapsed
        assert(opCount(w.rec, isWillToFight(3206404, 1)) == 1, 'the first swordfighter prints count 1')
        w.floor(w.sword2)
        w.tick()
        assert(opCount(w.rec, isWillToFight(3206404, 2)) == 1, 'the second swordfighter prints count 2')
        assert(opCount(w.rec, isSetFlag('IxalSettled', true)) == 1 and w.rec.charVars.IxalSettled == true,
            'the second withdrawal settles the Ixal')
        w.tickTo(first + 60)
        for _, mob in ipairs({ w.sword1, w.sword2 }) do
            assert(opCount(w.rec, isUnattackable(mob.actorId)) == 1, 'each swordfighter turns unattackable once')
            assert(opCount(w.rec, isDespawn(mob.actorId)) == 0 and opCount(w.rec, isMoveOf(mob.actorId)) == 0,
                'each swordfighter stays where it gave up')
        end
    end)

    -- Guards the Parley route's field: a tribe settled by Parley keeps its fighters
    -- attackable, and a fighter that withdrew before the win stays on the field.
    it('keeps a Parley-settled tribe\'s fighters on the field', function()
        local w = makeWorld()
        w.set('AmaljaaSettled', true)
        w.tick()
        w.floor(w.drubber)
        w.ticks(30)
        assert(opCount(w.rec, function(o) return o.tag == 'msg' and o.id == TEXT_WILL_TO_FIGHT end) == 0,
            'a settled tribe\'s fighter at the floor prints no 51002')
        assert(opCount(w.rec, function(o) return o.tag == 'msg' and o.owner == w.drubber.actorId end) == 0,
            'it says nothing')
        assert(opCount(w.rec, isMoveOf(w.drubber.actorId)) == 0, 'it walks nowhere')
        assert(opCount(w.rec, isDespawn(w.drubber.actorId)) == 0, 'it is never removed')
        assert(opCount(w.rec, isAttackableOp(w.drubber.actorId)) == 0, 'it stays attackable')
        w.engineEngage(w.drubber)
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, w.drubber.actorId)) == 1,
            'the companion still joins the player on it')

        local running = makeWorld()
        running.tick()
        running.floor(running.drubber)
        running.tick()
        local withdrawnAt = running.elapsed
        running.tickTo(withdrawnAt + 5)
        running.set('AmaljaaSettled', true)
        running.floor(running.bowyer)
        running.tickTo(withdrawnAt + CLAIM_RELEASE_S + 10)
        assert(opCount(running.rec, isDespawn(running.drubber.actorId)) == 0
            and opCount(running.rec, isUnattackable(running.drubber.actorId)) == 1,
            'a fighter that withdrew before the win stays on the field, unattackable')
        assert(opCount(running.rec, isDespawn(running.bowyer.actorId)) == 0
            and opCount(running.rec, isAttackableOp(running.bowyer.actorId)) == 0
            and opCount(running.rec, isWillToFight(3206511, 2)) == 0,
            'the standing fighter of the settled tribe stays attackable and counts nothing')
    end)

    -- Guards the companion hold: it waits until the player engages a
    -- fighter and drops a fighter that withdraws.
    it('holds the companion until the player engages and drops a withdrawn fighter', function()
        local w = makeWorld()
        w.ticks(5)
        assert(opCount(w.rec, isTag('engage')) == 0, 'with no fighter engaged the companion never engages')

        w.engineEngage(w.sword1)
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, w.sword1.actorId)) == 1,
            'a fighter engaged within range draws the companion')

        w.floor(w.sword1)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, function(o)
            return o.tag == 'removeenmity' and o.actorId == w.sword1.actorId and o.target == w.companion.actorId
        end, mark) == 1, 'the withdrawn fighter strikes the companion from its table')
        assert(opCount(w.rec, function(o) return o.tag == 'clearenmity' and o.actorId == w.companion.actorId end, mark) == 1,
            'the companion drops the withdrawn fighter')
        assert(opCount(w.rec, isCompanionEngage(w, w.sword1.actorId)) == 1, 'it is not sent back in')
    end)

    -- Guards the follower: the companion closes on the player at run pace (6.8
    -- yalms per tick) at the player's ground Y, stops within 5 yalms, and never
    -- steps while it is engaged.
    it('walks the companion after the player and holds it while engaged', function()
        local w = makeWorld()
        w.player.positionX = w.companion.positionX + 22.0
        w.player.positionY = w.companion.positionY + 1.5
        local mark = w.mark()
        w.tick()
        local steps = {}
        for k = mark + 1, #w.rec.ops do
            local o = w.rec.ops[k]
            if o.tag == 'moveto' and o.actorId == w.companion.actorId then steps[#steps + 1] = o end
        end

        assert(#steps == 1, 'one step per tick, got ' .. #steps)
        assert(math.abs(steps[1].x - (w.player.positionX - 22.0 + 6.8)) < 1e-6
            and math.abs(steps[1].z - w.player.positionZ) < 1e-6
            and steps[1].y == w.player.positionY
            and steps[1].state == bahamut.actorState.ACTIVE,
            'the step runs 6.8 yalms toward the player at the player\'s Y')
        w.ticks(2)
        assert(opCount(w.rec, isMoveOf(w.companion.actorId), mark) == 3, 'it keeps closing, one step per tick')
        w.player.positionX = w.companion.positionX + 4.0
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isMoveOf(w.companion.actorId), mark) == 0, 'within 5 yalms it stands')

        w.player.positionX = w.companion.positionX + 22.0
        w.companion._enmity, w.companion._engaged = true, true
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isMoveOf(w.companion.actorId), mark) == 0, 'an engaged companion is not stepped')
    end)

    -- Guards the assist trigger: the player's active attack target draws the
    -- companion before the fighter engages, and outranks a nearer engaged one.
    it('sends the companion at the fighter the player attacks', function()
        local w = makeWorld()
        w.bowyer.positionX, w.bowyer.positionZ = w.player.positionX + 3.0, w.player.positionZ
        w.player.target = w.bowyer.actorId
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, w.bowyer.actorId)) == 1,
            'the player\'s target draws the companion without a fighter engage')

        local preferring = makeWorld()
        preferring.sword1.positionX, preferring.sword1.positionZ =
            preferring.companion.positionX + 1.0, preferring.companion.positionZ
        preferring.engineEngage(preferring.sword1)
        preferring.bowyer.positionX, preferring.bowyer.positionZ =
            preferring.player.positionX + 3.0, preferring.player.positionZ
        preferring.player.target = preferring.bowyer.actorId
        preferring.tick()
        assert(opCount(preferring.rec, isCompanionEngage(preferring, preferring.bowyer.actorId)) == 1
            and opCount(preferring.rec, isCompanionEngage(preferring, preferring.sword1.actorId)) == 0,
            'the player\'s target outranks the nearer engaged fighter')
    end)

    -- Guards the settle signal: 15 s after both tribes hold at Prog 30, then
    -- every 5 s until the waiter moves the Prog.
    it('raises the settle signal 15 seconds after both tribes settle, then every 5', function()
        local w = makeWorld()
        w.ticks(5)
        w.set('AmaljaaSettled', true)
        w.set('IxalSettled', true)
        local settledAt = w.elapsed + 1
        w.tickTo(settledAt + SETTLE_DELAY_S - 1)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 0, 'nothing for 14 s')
        w.tick()
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 1, 'the signal at 15 s')
        w.tickTo(settledAt + SETTLE_DELAY_S + SIGNAL_RESEND_S - 1)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 1, 'no repeat inside 5 s')
        w.tick()
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 2, 'a repeat 5 s on')
        w.tickTo(settledAt + SETTLE_DELAY_S + 2 * SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 3, 'and again 5 s after that')
    end)

    -- BriefingSeen stays unset here, so the tick never moves the Prog off 25.
    it('raises no settle signal before the briefing is seen', function()
        local w = makeWorld({ prog = 25 })
        w.set('AmaljaaSettled', true)
        w.set('IxalSettled', true)
        w.ticks(40)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 0, 'Prog 25 never raises the settle signal')
    end)

    -- Guards the briefing's Prog move: the waiter plays man30040 on landing but parks again and cannot
    -- advance, so the first tick after BriefingSeen moves 25 -> 30 with the immediate cause, once.
    it('moves the Prog to 30 once the briefing is seen, on one tick', function()
        local w = makeWorld({ prog = 25, charVars = { BriefingSeen = true } })
        w.tick()
        assert(opCount(w.rec, isTag('transition')) == 1, 'the first tick records one transition')
        local iTransition = opIndex(w.rec, isTag('transition'))
        local transition = w.rec.ops[iTransition]
        assert(transition.milestone == 'nananoby:briefed' and transition.cause == 'immediate'
            and transition.from == 25 and transition.to == 30 and transition.phase == 30,
            'the tick records nananoby:briefed, immediate, 25 -> 30 at journal 30')
        local iRefresh = opIndex(w.rec, isTag('refreshENpcs'), iTransition)
        assert(iRefresh ~= nil and w.rec.ops[iRefresh].quest == w.ownedQuest,
            'the applied move refreshes the owned quest\'s ENpcs')
        local mark = w.mark()
        w.ticks(3)
        assert(opCount(w.rec, isTag('transition'), mark) == 0 and opCount(w.rec, isTag('refreshENpcs'), mark) == 0,
            'later ticks move nothing')
    end)

    it('holds the Prog without the briefing, and past it', function()
        for _, case in ipairs(
            {
                { prog = 25, charVars = {},                      label = 'Prog 25 before the briefing' },
                { prog = 30, charVars = { BriefingSeen = true }, label = 'Prog 30' },
            }) do
            local w = makeWorld({ prog = case.prog, charVars = case.charVars })
            w.ticks(5)
            assert(opCount(w.rec, isTag('transition')) == 0 and w.rec.prog == case.prog,
                case.label .. ' records no transition')
        end
    end)

    -- Guards the knockout fail: the duty releases (YgxMAHU1yB8 00:00:00) without an eject.
    it('fails the duty when the player is knocked out, without an eject', function()
        local w = makeWorld()
        w.ticks(3)
        w.set('ParleyInProgress', 1)
        w.dead = true
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, false, 'the knockout')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), mark) == 1, 'the knockout unbinds')
        assert(w.rec.charVars.ParleyInProgress == 0, 'the fail closes the open-game var')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a failed run ticks nothing')
    end)

    -- Guards the plain timeout: at 30 minutes with no game open and the
    -- tribes unsettled the fail runs once, in the pinned order.
    it('fails the duty at the thirty-minute wall', function()
        local w = makeWorld()
        w.tickTo(DUTY_LIMIT_S - 1)
        assert(opCount(w.rec, isTag('contentFinished')) == 0 and opCount(w.rec, isTag('setphase')) == 0,
            'the duty runs to its wall')
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, true, 'the timeout')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND)) == 1, 'the timeout unbinds once')
        assert(w.rec.charVars.DutyExpired == 0 and opCount(w.rec, function(o)
            return o.tag == 'setcharvar' and o.name == 'DutyExpired' and o.value == 1
        end) == 0, 'an unheld expiry never marks the clock expired')
        assert(opCount(w.rec, function(o) return o.tag == 'setcharvar' and o.name == 'Prog' end) == 0,
            'the fail never writes the Prog')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'the fail runs once')
    end)

    -- Guards the retail clock (6OEydPWGAUo 00:00:40 unbound, 00:03:50 won): an open game holds
    -- the expired clock, the unbind line goes out once at expiry, and the fail waits for it to close.
    it('holds an expired clock while a game is open, then fails once it closes', function()
        local w = makeWorld()
        w.tick()
        w.set('ParleyInProgress', 1)
        w.tickTo(DUTY_LIMIT_S - 1)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), mark) == 1, 'the unbind line at expiry')
        assert(w.rec.charVars.DutyExpired == 1, 'the expiry is recorded for the waiter')
        assert(opCount(w.rec, isTag('contentFinished'), mark) == 0 and opCount(w.rec, isTag('setphase'), mark) == 0,
            'an open game holds the fail')
        w.tickTo(DUTY_LIMIT_S + 4)
        w.engineEngage(w.sword1)
        w.tick()
        assert(opCount(w.rec, function(o)
                return o.tag == 'msg' and o.owner == w.sword1.actorId and o.id == 524
            end, mark) == 1 and opCount(w.rec, isCompanionEngage(w, w.sword1.actorId), mark) == 1,
            'the fighters and the companion keep ticking after expiry')
        w.tickTo(DUTY_LIMIT_S + 29)
        assert(opCount(w.rec, function(o) return o.tag == 'msg' and (o.id == TEXT_TIME or o.id == TEXT_SECONDS) end,
            mark) == 0, 'no reminder after expiry')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'still held while the game is open')
        w.set('ParleyInProgress', 0)
        w.set('AmaljaaSettled', true)
        local closeMark = w.mark()
        w.tick()
        assertFail(w, closeMark, true, 'the fail after the game closes')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND)) == 1, 'no second unbind line')
    end)

    -- Guards the retail post-expiry win: a game won after expiry that
    -- settles the second tribe completes the duty.
    it('completes after expiry when the last tribe is won in overtime', function()
        local w = makeWorld()
        w.tick()
        w.set('AmaljaaSettled', true)
        w.set('ParleyInProgress', 1)
        w.tickTo(DUTY_LIMIT_S + 29)
        w.set('IxalSettled', true)
        w.set('ParleyInProgress', 0)
        w.tick()
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'a win in overtime does not fail')
        local settledAt = w.elapsed
        w.tickTo(settledAt + SETTLE_DELAY_S - 1)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 0, 'the settle signal waits its 15 s')
        w.tick()
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 1, 'the settle signal 15 s after the overtime win')
        w.tickTo(settledAt + SETTLE_DELAY_S + SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 2, 'repeated 5 s on')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND)) == 1, 'no second unbind line')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the waiter, not the tick, ends the duty')
    end)

    it('holds the clock for tribes settling as it expires', function()
        local w = makeWorld()
        w.tickTo(DUTY_LIMIT_S - 6)
        w.set('AmaljaaSettled', true)
        w.set('IxalSettled', true)
        w.tickTo(DUTY_LIMIT_S)
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'no fail at 30 minutes while settling')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND)) == 1, 'the expiry still unbinds')
        w.tickTo(DUTY_LIMIT_S + 9)
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 0, 'the settle signal waits its 15 s')
        w.tick()
        assert(opCount(w.rec, isSignal(SETTLED_SIGNAL)) == 1, 'the settle signal at 1810 s')
    end)

    it('fails an expired clock at Prog 25 even with both tribes settled', function()
        local w = makeWorld({ prog = 25 })
        w.tick()
        w.set('AmaljaaSettled', true)
        w.set('IxalSettled', true)
        w.tickTo(DUTY_LIMIT_S - 1)
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, true, 'the expiry at Prog 25')
    end)

    it('runs the finisher once on abort', function()
        local w = makeWorld()
        w.ticks(2)
        local mark = w.mark()
        w.abort()
        assertFail(w, mark, true, 'the abort')
        mark = w.mark()
        w.abort()
        assert(#w.rec.ops == mark, 'a second abort records nothing')
    end)
end)

describe('Man304 Forever Taken walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local MAN304 = bahamut.quest.mainScenario.FOREVER_TAKEN
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110016: the quest gates on class level 34.
    local FOREVER_TAKEN_LEVEL = 34
    -- Hedyn stands in the zone 161 level-2 copy, the atrium and the hall
    -- trigger in the zone 181 level-12 copy (rows 1762, 1785-1800, 3071).
    local PAST_AREA = 'PrivateAreaMasterPast'
    local WARD_AREA_TYPE = 2
    local ATRIUM_AREA_TYPE = 12
    local GM_LEVEL = 3
    -- The wind crystal, element 3's charge.
    local WIND_CRYSTAL = 1000011
    local WIND = 3

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
    end)

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300 }

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. MAN304 .. ']Prog')
    end

    local function drainVar(point)
        return 'Quest[' .. MAN304 .. ']DrainUntil' .. point
    end

    -- Seeds the journal row and the Prog CharVar apart: Prog 0 sits at journal 1
    -- and Prog 1 at journal 0, and the harness seeds only the row.
    local function startAt(zoneId, phase, prog, privateArea, privateAreaType, counters, gmLevel)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = FOREVER_TAKEN_LEVEL,
                quests = { { id = MAN304, phase = phase, counters = counters } },
                completed = completedBefore,
                privateArea = privateArea,
                privateAreaType = privateAreaType,
                gmLevel = gmLevel,
            })
        p.player:seedCharVar('Quest[' .. MAN304 .. ']Prog', prog)
        return p
    end

    local function actorIn(p, zoneId, uniqueId, privateArea, privateAreaType)
        local actorId = p.app:scriptActorId(zoneId, uniqueId, privateArea, privateAreaType)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function seedFlags(p, names)
        for _, name in ipairs(names) do
            p.player:seedCharVar('Quest[' .. MAN304 .. ']' .. name, 1)
        end
    end

    -- Toll of the Warden's payout grants this quest on the notice that pays it,
    -- so the holder state is written on the far side of the Gridania warp.
    it('grants the holder state on Toll of the Warden\'s after-warp notice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.PEASANTS_WARD,
                mainSkill = 3,
                level = FOREVER_TAKEN_LEVEL,
                quests = { { id = MAN300, phase = 35 } },
                completed = { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206 },
                privateArea = PAST_AREA,
                privateAreaType = WARD_AREA_TYPE,
            })
        p.player:seedCharVar('Quest[' .. MAN300 .. ']Prog', 35)
        local hedynActorId = actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw2_Hedyn', PAST_AREA, WARD_AREA_TYPE)

        p:trigger(hedynActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE60')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.GRIDANIA_206)

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN300):assertHasQuest(MAN304):assertPhase(MAN304, 1)
        assert(progOf(p) == 0, 'the holder sits at Prog 0, got ' .. tostring(progOf(p)))
    end)

    -- pES carries the quest-offer widget, and its answer is the accept.
    it('takes Hedyn\'s offer to Prog 1 at journal 0 with a rolled element', function()
        local p = startAt(bahamut.zone.PEASANTS_WARD, 1, 0, PAST_AREA, WARD_AREA_TYPE)
        local hedynActorId = actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw2_Hedyn', PAST_AREA, WARD_AREA_TYPE)
        p:assertQuestEnpc(MAN304, bahamut.enpcClass.HEDYN, bahamut.questIcon.MAP)

        p:trigger(hedynActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pES')
        p:advanceEvent(1):expectSucceeded()

        p:assertPhase(MAN304, 0)
        assert(progOf(p) == 1, 'the accept moves the Prog to 1, got ' .. tostring(progOf(p)))
        local element = p.player:questCounter(MAN304, 1)
        assert(element >= 1 and element <= 6, 'the accept rolls an element in 1..6, got ' .. tostring(element))
    end)

    -- A bury takes the element's crystal from the CURRENCY package and starts the
    -- point's drain clock on the host's UTC second.
    it('buries a wind crystal at the first Silvertear point', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 0, 1, nil, nil, { 0, WIND }, GM_LEVEL)
        assert(p.player:sendChat('!addcurrency ' .. WIND_CRYSTAL .. ' 1').succeeded,
            'addcurrency should grant the wind crystal')
        local soilActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man304_Soil_1')
        p:assertQuestEnpc(MAN304, bahamut.enpcClass.SILVERTEAR_SOIL_1, bahamut.questIcon.MAP)

        p:trigger(soilActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000_20')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEvent000_22')

        p:assertNamedFlag(MAN304, 'Buried1', true)
        assert(p.player:getCharVar(drainVar(1)) > 0, 'the bury writes the ripen second')
        assert(progOf(p) == 1, 'a bury holds the Prog at 1, got ' .. tostring(progOf(p)))

        -- The only crystal went into the first point, so the second is short: the server
        -- prints row 494 (a 0x0167 game message) and never delegates the client's 000_22.
        p:trigger(actorIn(p, bahamut.zone.MOR_DHONA, 'Man304_Soil_2'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000_20')
        p:advanceEvent(1)
            :expectSucceeded()
            :expectNoDelegatedEvent('processEvent000_22')
            :expectOpcode(0x0167)
            :expectEnd()
        p:assertNamedFlag(MAN304, 'Buried2', false)
    end)

    it('answers a draining point with no scene', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 0, 1, nil, nil, { 0, WIND })
        seedFlags(p, { 'Buried1' })
        p.player:seedCharVar(drainVar(1), 2147483647)
        local soilActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man304_Soil_1')

        p:trigger(soilActorId, 'talkDefault', 'talk'):expectSucceeded()
        assert(#p:eventFunctions() == 0, 'a draining point delegates nothing')
        p:assertNamedFlag(MAN304, 'Buried1', true):assertNamedFlag(MAN304, 'Collected1', false)
        p:assertCounter(MAN304, 0, 0)
    end)

    it('collects a ripe point and counts it', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 0, 1, nil, nil, { 0, WIND })
        seedFlags(p, { 'Buried1' })
        p.player:seedCharVar(drainVar(1), 1)
        local soilActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man304_Soil_1')

        p:trigger(soilActorId, 'talkDefault', 'talk'):expectSucceeded()
        p:assertNamedFlag(MAN304, 'Collected1', true):assertNamedFlag(MAN304, 'Buried1', false)
        p:assertCounter(MAN304, 0, 1):assertPhase(MAN304, 0)
        assert(progOf(p) == 1, 'collects one to four hold the Prog at 1, got ' .. tostring(progOf(p)))
    end)

    -- The fifth collect completes a client round trip on the empty stub before it advances.
    it('advances to Prog 5 on the fifth collect', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 0, 1, nil, nil, { 4, WIND })
        seedFlags(p, { 'Collected1', 'Collected2', 'Collected3', 'Collected4', 'Buried5' })
        p.player:seedCharVar(drainVar(5), 1)
        local soilActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man304_Soil_5')

        p:trigger(soilActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent000_21')
        p:advanceEvent():expectSucceeded()

        p:assertCounter(MAN304, 0, 5):assertPhase(MAN304, 5)
        assert(progOf(p) == 5, 'the fifth collect moves the Prog to 5, got ' .. tostring(progOf(p)))
    end)

    it('takes the crystals to Hedyn and moves to Prog 10', function()
        local p = startAt(bahamut.zone.PEASANTS_WARD, 5, 5, PAST_AREA, WARD_AREA_TYPE, { 5, WIND })
        local hedynActorId = actorIn(p, bahamut.zone.PEASANTS_WARD, 'Man300_Pw2_Hedyn', PAST_AREA, WARD_AREA_TYPE)

        p:trigger(hedynActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN304, 10)
        assert(progOf(p) == 10, 'the delivery moves the Prog to 10, got ' .. tostring(progOf(p)))
    end)

    -- The archway is the way into the copy that holds the atrium and the hall trigger.
    it('walks the Ul\'dah archway into the level-12 Waking Sands', function()
        local p = startAt(bahamut.zone.ULDAH, 10, 10)
        local entranceActorId = actorIn(p, bahamut.zone.ULDAH, 'Market_Entrance_Uldah')
        p:assertQuestEnpc(MAN304, bahamut.enpcClass.MARKET_ENTRANCE, bahamut.questIcon.HIDE)

        p:trigger(entranceActorId, 'pushDefault', 'push'):expectSucceeded()

        p:assertPhase(MAN304, 10)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(PAST_AREA, ATRIUM_AREA_TYPE)
        actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man304_Ws_Hall_Trig', PAST_AREA, ATRIUM_AREA_TYPE)
        p:assertQuestEnpc(MAN304, bahamut.enpcClass.SANDS_HALL_TRIGGER, bahamut.questIcon.HIDE)
    end)

    -- The dispatch 'the assembly' beat owns the content area the launch enters.
    it('launches the assembly from the main-hall trigger', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 10, 10, PAST_AREA, ATRIUM_AREA_TYPE)
        local triggerActorId =
            actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man304_Ws_Hall_Trig', PAST_AREA, ATRIUM_AREA_TYPE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN304, 20)
        assert(progOf(p) == 20, 'the launch moves the Prog to 20, got ' .. tostring(progOf(p)))
    end)

    -- A seeded area runs no onCreate or tick, so the companion's spawn and talk
    -- are the instance contract's and the dispatch row's.
    it('lifts the veil on the content notice and parks nothing', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 20, 20)
        local directorId = p:seedDirector('Quest/QuestDirectorEventMan30401')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan30401')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded():expectEnd()
        assert(#p:eventFunctions() == 0, 'the veil lift plays no scene')
        assert(p.player:coroutineWaitSignal() == '', 'the veil lift parks no waiter')
        p:assertPhase(MAN304, 20)
        assert(progOf(p) == 20, 'the veil lift holds the Prog at 20, got ' .. tostring(progOf(p)))
    end)

    -- man30430 fades in after the warp out, so the notice in Ul'dah pays the reward.
    it('pays the reward and completes on the after-warp notice in Ul\'dah', function()
        local p = startAt(bahamut.zone.ULDAH, 25, 25)
        seedFlags(p, { 'RewardSceneSeen' })
        local directorId = p:seedDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN304)
    end)
end)

describe('SimpleContentMan30401 assembly onUpdate contract', function()
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/game_message.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Merchants_Ward/Forever_Taken.lua'

    local PLAYER_ID = 40001
    local WORLD_MASTER_ID = 1000
    local COMPANION_CLASS_ID = 1070005
    local COMPANION_NICKNAME = 'Corwin'
    local COMPANION_ACTOR_ID = 60000
    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    -- man30420's end mark on the upper landing inside door 1.
    local COMPANION_MARK = { x = -189.581, y = -1.999, z = -184.934, rot = 3.119 }

    local function makeWorld(opts)
        opts = opts or {}
        local rec = { ops = {}, spawns = {}, members = {} }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'setmetatable', 'getmetatable', 'rawget', 'rawset', 'unpack',
            }) do
            env[name] = _G[name]
        end

        env.bahamut = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
        env.bahamut.utils = bahamut.utils
        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table' and type(content.onCreate) == 'function'
            and type(content.onUpdate) == 'function' and type(content.onAbort) == 'function',
            'the content chunk returns onCreate, onUpdate and onAbort')

        local starter =
        {
            actorId = PLAYER_ID,
            getSNpcActorClassId = function() return COMPANION_CLASS_ID end,
            getSNpcNickname = function() return COMPANION_NICKNAME end,
        }
        local companion = { actorId = COMPANION_ACTOR_ID }
        local contentArea =
        {
            runId = 1,
            spawnActor = function(_self, ...)
                rec.spawns[#rec.spawns + 1] = { n = select('#', ...), ... }
                rec.ops[#rec.ops + 1] = { tag = 'spawnActor' }
                if opts.noCompanion then
                    return nil
                end

                return companion
            end,
        }
        local director = {}
        director.addMember = function(_self, member)
            rec.members[#rec.members + 1] = member
            rec.ops[#rec.ops + 1] = { tag = 'addMember', member = member }
        end
        director.startContentGroup = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'startContentGroup' }
        end

        -- The engine's contentRoster entry, before the landing reaches the session.
        local roster = { actorId = PLAYER_ID, positionX = 0, positionY = 0, positionZ = 0 }
        local area =
        {
            runId = 1,
            getPlayers = function(_self)
                local done = false
                return function()
                    if done then return nil end

                    done = true
                    return roster
                end
            end,
            sendGameMessage = function(_self, owner, id, channel, ...)
                rec.ops[#rec.ops + 1] =
                { tag = 'msg', owner = owner, id = id, channel = channel, params = { n = select('#', ...), ... } }
            end,
        }

        local w =
        {
            content = content,
            rec = rec,
            area = area,
            starter = starter,
            director = director,
            contentArea = contentArea,
            companion = companion,
            roster = roster,
        }
        function w.create() content.onCreate(starter, contentArea, director) end
        function w.tick() content.onUpdate(starter, area) end
        function w.land() roster.positionX, roster.positionY, roster.positionZ = -191.581, -2.0, -184.934 end
        function w.abort() content.onAbort(starter, contentArea, director) end
        function w.messages()
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == 'msg' then found[#found + 1] = op end
            end

            return found
        end
        return w
    end

    -- Guards the companion spawn from the live skin and nickname: the starter's
    -- own class and name at man30420's end mark, then the group with him in it.
    it('spawns the companion at the scene\'s end mark and starts the group', function()
        local w = makeWorld()
        w.create()
        local spawn = w.rec.spawns[1]
        assert(#w.rec.spawns == 1 and spawn.n == 8 and spawn[1] == COMPANION_CLASS_ID
            and spawn[2] == 'Path_Companion' and spawn[3] == COMPANION_MARK.x and spawn[4] == COMPANION_MARK.y
            and spawn[5] == COMPANION_MARK.z and spawn[6] == COMPANION_MARK.rot and spawn[7] == 0
            and spawn[8] == COMPANION_NICKNAME,
            'onCreate spawns one Path_Companion from the starter\'s class and nickname at the end mark')
        local members = w.rec.members
        assert(#members == 3 and members[1] == w.starter and members[2] == w.director
            and members[3] == w.companion,
            'onCreate adds the starter, the director and the companion')
        assert(w.rec.ops[#w.rec.ops].tag == 'startContentGroup', 'the group starts last')
        assert(#w.messages() == 0, 'onCreate sends nothing')
    end)

    it('starts the group without a companion handle', function()
        local w = makeWorld({ noCompanion = true })
        w.create()
        local members = w.rec.members
        assert(#members == 2 and members[1] == w.starter and members[2] == w.director,
            'a nil spawn still adds the starter and the director')
        assert(w.rec.ops[#w.rec.ops].tag == 'startContentGroup', 'the group still starts')
    end)

    -- Guards the entry line: the transfer leads with 34108, so the tick sends 50011 alone, once,
    -- and only once the landing has reached the roster.
    it('sends the bound-by-duty line alone once the player has landed', function()
        local w = makeWorld()
        w.create()
        w.tick()
        assert(#w.messages() == 0, 'a pre-landing tick sends nothing')
        w.land()
        w.tick()
        local sent = w.messages()
        assert(#sent == 1 and sent[1].id == TEXT_BOUND and sent[1].owner == WORLD_MASTER_ID
            and sent[1].channel == bahamut.messageType.SYSTEM and sent[1].params.n == 0,
            'the first live tick sends 50011 alone from the world master')
        assert(TEXT_BOUND == 50011, 'the bound line is 50011')
        w.tick()
        w.tick()
        assert(#w.messages() == 1, 'later ticks send nothing')
    end)

    it('drops the run on abort', function()
        local w = makeWorld()
        w.create()
        w.abort()
        w.land()
        w.tick()
        assert(#w.messages() == 0, 'a tick after the abort sends nothing')
    end)
end)

describe('Man308 Lord Errant walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local MAN304 = bahamut.quest.mainScenario.FOREVER_TAKEN
    local MAN308 = bahamut.quest.mainScenario.LORD_ERRANT
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110017: the quest gates on class level 38.
    local LORD_ERRANT_LEVEL = 38
    -- Forever Taken's hall trigger stands in the zone 181 level-12 copy (row 3071).
    local PAST_AREA = 'PrivateAreaMasterPast'
    local ATRIUM_AREA_TYPE = 12
    -- A content area is its name at level 1.
    local CONTENT_AREA_TYPE = 1
    local GOLD_COURT = 'SimpleContentMan30801'
    local CELL = 'SimpleContentMan30802'
    local BOWL = 'SimpleContentMan30803'
    local CAPTIVES_SIGNAL = 'man308CaptivesStopped'
    local PARLEY_WON_SIGNAL = 'parley:won'
    local WIN_SIGNAL = 'man308AmaljaaDefeated'
    local REWARD_EXP = 32500
    -- The world master's parameterless lines ride 0x0166 and the parameterised
    -- ones 0x0167; both carry the text id at payload offset 0x04.
    local MESSAGE_OPCODES = { [0x0166] = true, [0x0167] = true }
    -- The engine projects every journal write as this line, so it marks where
    -- a Prog advance sits among a step's sends.
    local JOURNAL_PROJECTION = 25116
    local OP_DELEGATE = 0x0130

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/game_message.lua')
        dofile('scripts/data/instance_routes.lua')
    end)

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300, MAN304 }

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. MAN308 .. ']Prog')
    end

    -- Seeds the journal row and the Prog CharVar apart: Prog 0 sits at journal 1
    -- and Prog 5 at journal 0, and the harness seeds only the row.
    local function startAt(zoneId, phase, prog, privateArea, privateAreaType)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = LORD_ERRANT_LEVEL,
                quests = { { id = MAN308, phase = phase } },
                completed = completedBefore,
                privateArea = privateArea,
                privateAreaType = privateAreaType,
            })
        p.player:seedCharVar('Quest[' .. MAN308 .. ']Prog', prog)
        return p
    end

    local function actorIn(p, zoneId, uniqueId, privateArea, privateAreaType)
        local actorId = p.app:scriptActorId(zoneId, uniqueId, privateArea, privateAreaType)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function seedFlags(p, names)
        for _, name in ipairs(names) do
            p.player:seedCharVar('Quest[' .. MAN308 .. ']' .. name, 1)
        end
    end

    -- MakeContentSpawnActorId packs the spawnActor ordinal above 0x80 in the low
    -- byte, and the session's first content area takes instance slot 0, so the
    -- actors a content script spawns in onCreate order resolve from their ordinal.
    local function contentSpawnActorId(zoneId, ordinal)
        return 1073741824 + (zoneId * 524288) + 0x40000 + 0x80 + ordinal
    end

    local function expectNoGameMessage(p, textId)
        local sends = p.last and p.last.clientSends
        if sends ~= nil then
            for index = 1, #sends do
                local packet = sends[index]
                if MESSAGE_OPCODES[packet.opcode]
                    and packet.payload[5] + packet.payload[6] * 0x100 == textId then
                    error('expected no game message with text id ' .. tostring(textId), 2)
                end
            end
        end

        return p
    end

    -- A string parameter is framed as tag 0x02, the bytes, then NUL.
    local function payloadHasString(payload, name)
        for start = 1, #payload - (#name + 1) do
            if payload[start] == 0x02 and payload[start + #name + 1] == 0x00 then
                local matched = true
                for offset = 1, #name do
                    if payload[start + offset] ~= string.byte(name, offset) then
                        matched = false
                        break
                    end
                end

                if matched then
                    return true
                end
            end
        end

        return false
    end

    -- Each step names a game message or a delegated event; every one must be
    -- in the last step's sends, each after the one before it.
    local function expectSendOrder(p, steps)
        local sends = p.last and p.last.clientSends
        local previous = 0
        for _, step in ipairs(steps) do
            local found = nil
            for index = previous + 1, sends and #sends or 0 do
                local packet = sends[index]
                if step.message ~= nil and MESSAGE_OPCODES[packet.opcode]
                    and packet.payload[5] + packet.payload[6] * 0x100 == step.message then
                    found = index
                    break
                elseif step.delegate ~= nil and packet.opcode == OP_DELEGATE
                    and payloadHasString(packet.payload, step.delegate) then
                    found = index
                    break
                end
            end

            if found == nil then
                error('expected ' .. (step.message and ('game message ' .. step.message)
                    or ('delegated event ' .. step.delegate)) .. ' after send ' .. previous, 2)
            end

            previous = found
        end

        return p
    end

    -- An int32 parameter is framed as tag 0x00 then four big-endian bytes.
    local function expectDelegatedInt32(p, value)
        local bytes =
        {
            0x00,
            math.floor(value / 0x1000000) % 0x100,
            math.floor(value / 0x10000) % 0x100,
            math.floor(value / 0x100) % 0x100,
            value % 0x100,
        }
        local sends = p.last and p.last.clientSends
        if sends ~= nil then
            for index = 1, #sends do
                local packet = sends[index]
                if packet.opcode == 0x0130 then
                    for start = 1, #packet.payload - #bytes + 1 do
                        local matched = true
                        for offset = 1, #bytes do
                            if packet.payload[start + offset - 1] ~= bytes[offset] then
                                matched = false
                                break
                            end
                        end

                        if matched then
                            return p
                        end
                    end
                end
            end
        end

        error('expected a delegated int32 parameter ' .. tostring(value), 2)
    end

    -- Walks the capture from the public approach into the cell content, where
    -- onCreate spawns the prisoners (1, 2), the companion (3) and the cave exit (4).
    local function enterCell()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 5, 10)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')
        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPrivateArea(CELL, CONTENT_AREA_TYPE)
        return p
    end

    -- Puts the adventurer in the Bowl duty's director seat through the public
    -- approach relaunch, the shortest route into the real content area: the
    -- waiter reads the area name, which a seeded area never carries. The flags
    -- are seeded after the launch, since the content's onCreate resets the
    -- captive flags. The notice is armed on the director the launch made and
    -- the veil answered.
    local function enterBowl(prog, flags)
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 15, 25)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')
        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(bahamut.zone.THE_BOWL_OF_EMBERS):assertPrivateArea(BOWL, CONTENT_AREA_TYPE)
        p.player:seedCharVar('Quest[' .. MAN308 .. ']Prog', prog)
        seedFlags(p, flags)

        local directorId = p:findDirector('Quest/QuestDirectorEventMan30802')
        assert(directorId ~= 0, 'the Bowl director should be the content area\'s own')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        return p, directorId
    end

    -- Forever Taken's payout grants this quest on the notice that pays it, so the
    -- holder state is written on the far side of the Ul'dah warp.
    it('grants the holder state on Forever Taken\'s after-warp notice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = LORD_ERRANT_LEVEL,
                quests = { { id = MAN304, phase = 10 } },
                completed =
                { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300 },
                privateArea = PAST_AREA,
                privateAreaType = ATRIUM_AREA_TYPE,
            })
        p.player:seedCharVar('Quest[' .. MAN304 .. ']Prog', 10)
        local triggerActorId =
            actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Man304_Ws_Hall_Trig', PAST_AREA, ATRIUM_AREA_TYPE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea('SimpleContentMan30401', CONTENT_AREA_TYPE)

        p:trigger(contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, 1), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE30')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN304):assertHasQuest(MAN308):assertPhase(MAN308, 1)
        assert(progOf(p) == 0, 'the holder sits at Prog 0, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.GOLD_COURT_TRIGGER, bahamut.questIcon.HIDE)
    end)

    -- The Gold Court trigger's push row routes the holder into the content copy
    -- of its own zone, where the content script spawns the companion.
    it('launches the Gold Court from the plaza trigger push', function()
        local p = startAt(bahamut.zone.ULDAH_209, 1, 0)
        local triggerActorId = actorIn(p, bahamut.zone.ULDAH_209, 'Man308_Gold_Court_Trigger')
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.GOLD_COURT_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push'):expectSucceeded()

        p:assertPhase(MAN308, 1)
        assert(progOf(p) == 0, 'the launch holds the Prog at 0, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(GOLD_COURT, CONTENT_AREA_TYPE)
        assert(p:findDirector('Quest/QuestDirectorMan30801') ~= 0,
            'the Gold Court director should be the content area\'s own')
    end)

    -- pES carries the quest-offer widget, and its answer is the accept: the bind
    -- drops and the holder stands on the same plaza in public Ul'dah.
    it('takes the companion\'s Gold Court offer to Prog 5 at journal 0', function()
        local p = startAt(bahamut.zone.ULDAH_209, 1, 0)
        p:trigger(actorIn(p, bahamut.zone.ULDAH_209, 'Man308_Gold_Court_Trigger'), 'pushDefault', 'push'):expectSucceeded()

        p:trigger(contentSpawnActorId(bahamut.zone.ULDAH_209, 1), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pES')
        p:advanceEvent(1):expectSucceeded()

        p:assertPhase(MAN308, 0)
        assert(progOf(p) == 5, 'the accept moves the Prog to 5, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
    end)

    it('leaves the holder in the Gold Court on a declined offer', function()
        local p = startAt(bahamut.zone.ULDAH_209, 1, 0)
        p:trigger(actorIn(p, bahamut.zone.ULDAH_209, 'Man308_Gold_Court_Trigger'), 'pushDefault', 'push'):expectSucceeded()

        p:trigger(contentSpawnActorId(bahamut.zone.ULDAH_209, 1), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pES')
        p:advanceEvent(0):expectSucceeded():expectEnd()

        p:assertPhase(MAN308, 1)
        assert(progOf(p) == 0, 'a declined offer holds the Prog at 0, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(GOLD_COURT, CONTENT_AREA_TYPE)
    end)

    -- The gate scene is an open-world push with no bind; the refresh it queues
    -- arms the approach trigger.
    it('plays the gate scene on the Paglth\'an gate push', function()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 0, 5)
        local gateActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Gate_Trigger')
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.PAGLTHAN_GATE_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(gateActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('pE01')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN308, 5)
        assert(progOf(p) == 10, 'the gate scene moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPublicArea()
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, bahamut.questIcon.HIDE)
    end)

    -- The approach is the duty door: the ask comes first, then the capture scene
    -- bound as its own instance ahead of pE10, and the release rides the Prog
    -- advance ahead of the cell content.
    it('launches the cell from the approach push', function()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 5, 10)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')
        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)

        p:advanceEvent(1):expectSucceeded()
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                { message = bahamut.gameMessage.BOUND_BY_DUTY },
                { delegate = 'pE10' },
            })
        expectNoGameMessage(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        p:assertPhase(MAN308, 5)
        assert(progOf(p) == 10, 'the capture scene holds the Prog at 10, got ' .. tostring(progOf(p)))

        p:advanceEvent():expectSucceeded()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)

        p:assertPhase(MAN308, 10)
        assert(progOf(p) == 15, 'the capture moves the Prog to 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPrivateArea(CELL, CONTENT_AREA_TYPE)
        assert(p:findDirector('Quest/QuestDirectorEventMan30801') ~= 0,
            'the cell director should be the content area\'s own')
    end)

    it('leaves the holder on the approach on a declined ask', function()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 5, 10)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('pE10'):expectEnd()
        expectNoGameMessage(p, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE)
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)

        p:assertPhase(MAN308, 5)
        assert(progOf(p) == 10, 'a declined ask holds the Prog at 10, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPublicArea()
    end)

    -- A relog dropped the cell: the public push row stays open at journal 10 and
    -- relaunches the content without the capture scene or its instance lines.
    it('relaunches a dropped cell from the approach without the capture scene', function()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 10, 15)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pE10')
        expectNoGameMessage(p, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE)
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)
        expectNoGameMessage(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)

        p:assertPhase(MAN308, 10)
        assert(progOf(p) == 15, 'the relaunch holds the Prog at 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPrivateArea(CELL, CONTENT_AREA_TYPE)
    end)

    -- The companion repeats its line any time, and the briefing flag only sets
    -- once both prisoners have been heard.
    it('hears both prisoners and the companion\'s briefing in the cell', function()
        local p = enterCell()
        local cloudyId = contentSpawnActorId(bahamut.zone.SOUTHERN_THANALAN, 1)
        local emotionless = contentSpawnActorId(bahamut.zone.SOUTHERN_THANALAN, 2)
        local companionId = contentSpawnActorId(bahamut.zone.SOUTHERN_THANALAN, 3)

        p:trigger(companionId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent():expectSucceeded()
        p:assertNamedFlag(MAN308, 'CompanionBriefed', false)

        p:trigger(cloudyId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020_1')
        p:advanceEvent():expectSucceeded()
        p:assertNamedFlag(MAN308, 'CloudyTalked', true):assertNamedFlag(MAN308, 'EmotionlessTalked', false)

        p:trigger(emotionless, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020_2')
        p:advanceEvent():expectSucceeded()
        p:assertNamedFlag(MAN308, 'EmotionlessTalked', true):assertNamedFlag(MAN308, 'CompanionBriefed', false)

        p:trigger(companionId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p:advanceEvent():expectSucceeded()
        p:assertNamedFlag(MAN308, 'CompanionBriefed', true)

        p:assertPhase(MAN308, 10)
        assert(progOf(p) == 15, 'the cell talks hold the Prog at 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPrivateArea(CELL, CONTENT_AREA_TYPE)
    end)

    it('holds the cave exit until the companion is briefed', function()
        local p = enterCell()

        p:trigger(contentSpawnActorId(bahamut.zone.SOUTHERN_THANALAN, 4), 'pushDefault', 'push')
            :expectSucceeded()
            :expectNoDelegatedEvent('contentsJoinAskInBasaClass')
            :expectEnd()

        p:assertPhase(MAN308, 10)
        assert(progOf(p) == 15, 'an unbriefed exit holds the Prog at 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPrivateArea(CELL, CONTENT_AREA_TYPE)
    end)

    -- Heading outside asks the duty question, then Darabb Teh's scene, the
    -- journal line, the unbind and the Bowl content.
    it('opens the Bowl from the cave exit push', function()
        local p = enterCell()
        seedFlags(p, { 'CloudyTalked', 'EmotionlessTalked', 'CompanionBriefed' })

        p:trigger(contentSpawnActorId(bahamut.zone.SOUTHERN_THANALAN, 4), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE30')
        expectNoGameMessage(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        p:advanceEvent():expectSucceeded()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })

        p:assertPhase(MAN308, 15)
        assert(progOf(p) == 25, 'the exit moves the Prog to 25, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.THE_BOWL_OF_EMBERS):assertPrivateArea(BOWL, CONTENT_AREA_TYPE)
        assert(p:findDirector('Quest/QuestDirectorEventMan30802') ~= 0,
            'the Bowl director should be the content area\'s own')
    end)

    -- The summoning and the turning play inside the notice event after the veil.
    -- A waiter that parks again cannot advance the Prog, so it only marks the
    -- scenes seen for the content tick and parks on the captive pair.
    it('plays the ritual after the veil and parks the Prog 25 waiter on the captive pair', function()
        local p, directorId = enterBowl(25, {})
        p:expectSucceeded():expectDelegatedEvent('pE50')
        p:assertNamedFlag(MAN308, 'RitualSeen', false)

        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded():expectDelegatedEvent('pE60')
        p:assertNamedFlag(MAN308, 'RitualSeen', false)

        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded():expectEnd()
        p:assertNamedFlag(MAN308, 'RitualSeen', true)
        p:assertWaitSignal(CAPTIVES_SIGNAL)
        p:assertPhase(MAN308, 15)
        assert(progOf(p) == 25, 'the waiter leaves the Prog at 25, got ' .. tostring(progOf(p)))
    end)

    -- A Parley win settles its captive in the handler; the waiter only wakes,
    -- refreshes the captive's route and parks again. A landing with the ritual
    -- seen plays no scene.
    it('wakes the waiter on a Parley win without a scene', function()
        local p = enterBowl(25, { 'RitualSeen' })
        p:expectSucceeded():expectNoDelegatedEvent('pE50')
        p:assertWaitSignal(CAPTIVES_SIGNAL)

        seedFlags(p, { 'MaidSettled' })
        p:driveSignal(PARLEY_WON_SIGNAL)
        assert(#p:eventFunctions() == 0, 'the Parley wake delegates nothing')
        p:assertPhase(MAN308, 15)
        assert(progOf(p) == 25, 'the Parley wake holds the Prog at 25, got ' .. tostring(progOf(p)))
        p:assertWaitSignal(CAPTIVES_SIGNAL)
    end)

    -- The content tick owns CaptivesStopped and raises the captives signal after
    -- it; both Bowl phases share Prog 25, so the wake only re-derives the rows
    -- and re-parks on the pair the flag selects.
    it('re-parks the waiter on the win once the captives signal carries the flag', function()
        local p = enterBowl(25, { 'RitualSeen' })
        p:assertWaitSignal(CAPTIVES_SIGNAL)

        p:driveSignal(CAPTIVES_SIGNAL)
        assert(#p:eventFunctions() == 0, 'a captives wake without the flag delegates nothing')
        p:assertWaitSignal(CAPTIVES_SIGNAL)

        seedFlags(p, { 'CaptivesStopped' })
        p:driveSignal(CAPTIVES_SIGNAL)
        assert(#p:eventFunctions() == 0, 'the captives wake delegates nothing')
        p:assertPhase(MAN308, 15)
        assert(progOf(p) == 25, 'the captives signal holds the Prog at 25, got ' .. tostring(progOf(p)))
        p:assertWaitSignal(WIN_SIGNAL)
    end)

    -- Retail plays both release scenes inside the duty and warps after them, so
    -- the win rides no after-warp director: the waiter advances, unbinds and
    -- lands the adventurer in the open canyon near the gates.
    it('completes the duty on the win signal', function()
        local p, directorId = enterBowl(25, { 'RitualSeen', 'CaptivesStopped' })
        p:expectSucceeded():expectNoDelegatedEvent('pE50')
        p:assertWaitSignal(WIN_SIGNAL)

        p:driveSignal(WIN_SIGNAL)               -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE80 park
            :expectSucceeded()
            :expectDelegatedEvent('pE80')
        p.last = p.player:updateEvent(directorId, 5) -- resume delegate -> advance + exit
        p:expectSucceeded()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })

        p:assertPhase(MAN308, 20)
        assert(progOf(p) == 35, 'the win moves the Prog to 35, got ' .. tostring(progOf(p)))
        p:assertNamedFlag(MAN308, 'BowlWon', true)
        p:assertZone(bahamut.zone.SOUTHERN_THANALAN):assertPublicArea()
    end)

    -- A run dropped during the wave restarts whole: the public push at Prog 25
    -- asks, relaunches the Bowl without the ritual and the content's onCreate
    -- clears the captive phase's flags, so the duty replays from the captives.
    it('relaunches the Bowl from the public approach at Prog 25', function()
        local p = startAt(bahamut.zone.SOUTHERN_THANALAN, 15, 25)
        local triggerActorId = actorIn(p, bahamut.zone.SOUTHERN_THANALAN, 'Man308_Paglthan_Approach_Trigger')
        seedFlags(p, { 'RitualSeen', 'CaptivesStopped' })
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pE10'):expectNoDelegatedEvent('pE30')
        expectNoGameMessage(p, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE)
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)

        p:assertPhase(MAN308, 15)
        assert(progOf(p) == 25, 'the relaunch holds the Prog at 25, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.THE_BOWL_OF_EMBERS):assertPrivateArea(BOWL, CONTENT_AREA_TYPE)
        p:assertNamedFlag(MAN308, 'RitualSeen', true):assertNamedFlag(MAN308, 'CaptivesStopped', false)
    end)

    -- man30900 fades in only after a warp, so the report rides out to the Ul'dah
    -- street and the notice there pays and completes the quest.
    it('rides Tataru\'s report out to Ul\'dah and completes on the notice', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 20, 35)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        p:assertQuestEnpc(MAN308, bahamut.enpcClass.TATARU, bahamut.questIcon.PLATE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE90')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa')
        p:assertNamedFlag(MAN308, 'RewardSceneSeen', true)
        p:assertHasQuest(MAN308):assertPhase(MAN308, 20)
        assert(progOf(p) == 35, 'the report holds the Prog at 35, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN308)
    end)

    -- A notice lost on the way out leaves the scene seen and the reward unpaid, so
    -- Tataru's next talk pays it through the section route instead of the topic list.
    it('pays a lost notice on Tataru\'s next talk', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 20, 35)
        seedFlags(p, { 'RewardSceneSeen' })
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectNoDelegatedEvent('pE90')
            :expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN308)
    end)
end)

describe('Man402 Of Men They Sing walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local MAN304 = bahamut.quest.mainScenario.FOREVER_TAKEN
    local MAN308 = bahamut.quest.mainScenario.LORD_ERRANT
    local MAN402 = bahamut.quest.mainScenario.OF_MEN_THEY_SING
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110018: the quest gates on class level 42.
    local OF_MEN_LEVEL = 42
    -- A content area is its name at level 1.
    local CONTENT_AREA_TYPE = 1
    local NINE_IVIES = 'SimpleContentMan40201'
    local WIN_SIGNAL = 'man402ScoutRescued'
    local REWARD_EXP = 39000
    -- The world master's lines ride 0x0166 to 0x0168 by parameter size (the gil
    -- line takes 0x0168); each carries the text id at payload offset 0x04.
    local MESSAGE_OPCODES = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
    -- The engine projects every journal write as this line, so it marks where
    -- a Prog advance sits among a step's sends.
    local JOURNAL_PROJECTION = 25116
    local QUEST_COMPLETE = 25086
    local OBTAIN_ITEM = 25246
    -- addExp rides a CommandResultX01 (0x0139) whose world-master text id sits at
    -- payload offset 0x2E; Gladiator (mainSkill 3) earns row 33935.
    local OP_COMMAND_RESULT = 0x0139
    local EXP_TEXT_OFFSET = 0x2E
    local GLADIATOR_EXP_TEXT = 33935
    local OP_DELEGATE = 0x0130

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/game_message.lua')
        dofile('scripts/data/instance_routes.lua')
    end)

    local lordErrantBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300, MAN304 }

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300, MAN304, MAN308 }

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. MAN402 .. ']Prog')
    end

    -- Seeds the journal row and the Prog CharVar apart: Prog 0 sits at journal 0,
    -- Prog 5 at journal 1 and Prog 10 at journal 5, and the harness seeds only the row.
    local function startAt(zoneId, phase, prog, privateArea, privateAreaType)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = OF_MEN_LEVEL,
                quests = { { id = MAN402, phase = phase } },
                completed = completedBefore,
                privateArea = privateArea,
                privateAreaType = privateAreaType,
            })
        p.player:seedCharVar('Quest[' .. MAN402 .. ']Prog', prog)
        return p
    end

    local function actorIn(p, zoneId, uniqueId, privateArea, privateAreaType)
        local actorId = p.app:scriptActorId(zoneId, uniqueId, privateArea, privateAreaType)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function seedFlags(p, names)
        for _, name in ipairs(names) do
            p.player:seedCharVar('Quest[' .. MAN402 .. ']' .. name, 1)
        end
    end

    local function expectNoGameMessage(p, textId)
        local sends = p.last and p.last.clientSends
        if sends ~= nil then
            for index = 1, #sends do
                local packet = sends[index]
                if MESSAGE_OPCODES[packet.opcode]
                    and packet.payload[5] + packet.payload[6] * 0x100 == textId then
                    error('expected no game message with text id ' .. tostring(textId), 2)
                end
            end
        end

        return p
    end

    -- A string parameter is framed as tag 0x02, the bytes, then NUL.
    local function payloadHasString(payload, name)
        for start = 1, #payload - (#name + 1) do
            if payload[start] == 0x02 and payload[start + #name + 1] == 0x00 then
                local matched = true
                for offset = 1, #name do
                    if payload[start + offset] ~= string.byte(name, offset) then
                        matched = false
                        break
                    end
                end

                if matched then
                    return true
                end
            end
        end

        return false
    end

    -- An int32 parameter is framed as tag 0x00 then four big-endian bytes.
    local function int32Bytes(value)
        return
        {
            0x00,
            math.floor(value / 0x1000000) % 0x100,
            math.floor(value / 0x10000) % 0x100,
            math.floor(value / 0x100) % 0x100,
            value % 0x100,
        }
    end

    local function payloadHasInt32(payload, value)
        local bytes = int32Bytes(value)
        for start = 1, #payload - #bytes + 1 do
            local matched = true
            for offset = 1, #bytes do
                if payload[start + offset - 1] ~= bytes[offset] then
                    matched = false
                    break
                end
            end

            if matched then
                return true
            end
        end

        return false
    end

    local function isGameMessage(packet, textId)
        return MESSAGE_OPCODES[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId
    end

    -- Counts the last step's game messages with this text id whose int32 parameter is the quest id.
    local function questMessageCount(p, textId, questId)
        local sends = p.last and p.last.clientSends
        local count = 0
        for index = 1, sends and #sends or 0 do
            local packet = sends[index]
            if isGameMessage(packet, textId) and payloadHasInt32(packet.payload, questId) then
                count = count + 1
            end
        end

        return count
    end

    -- Each step names a game message, an exp command result or a delegated event, and
    -- every one must be in the last step's sends, each after the one before it.
    local function expectSendOrder(p, steps)
        local sends = p.last and p.last.clientSends
        local previous = 0
        for _, step in ipairs(steps) do
            local found = nil
            for index = previous + 1, sends and #sends or 0 do
                local packet = sends[index]
                if step.message ~= nil and isGameMessage(packet, step.message) then
                    found = index
                    break
                elseif step.commandText ~= nil and packet.opcode == OP_COMMAND_RESULT
                    and packet.payload[EXP_TEXT_OFFSET + 1] + packet.payload[EXP_TEXT_OFFSET + 2] * 0x100
                    == step.commandText then
                    found = index
                    break
                elseif step.delegate ~= nil and packet.opcode == OP_DELEGATE
                    and payloadHasString(packet.payload, step.delegate) then
                    found = index
                    break
                end
            end

            if found == nil then
                error('expected ' .. (step.message and ('game message ' .. step.message)
                    or step.commandText and ('command result text ' .. step.commandText)
                    or ('delegated event ' .. step.delegate)) .. ' after send ' .. previous, 2)
            end

            previous = found
        end

        return p
    end

    local function expectDelegatedInt32(p, value)
        local sends = p.last and p.last.clientSends
        for index = 1, sends and #sends or 0 do
            local packet = sends[index]
            if packet.opcode == OP_DELEGATE and payloadHasInt32(packet.payload, value) then
                return p
            end
        end

        error('expected a delegated int32 parameter ' .. tostring(value), 2)
    end

    -- Walks the camp trigger into the search duty: the ask, man40210 on the first
    -- entry, then the content area with its own director.
    local function enterNineIvies()
        local p = startAt(bahamut.zone.EAST_SHROUD, 1, 5)
        local triggerActorId = actorIn(p, bahamut.zone.EAST_SHROUD, 'Man402_Nine_Ivies_Trigger')
        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()
        return p
    end

    -- Lord Errant's payout grants this quest on the notice that pays it, so the
    -- holder state is written on the far side of the Ul'dah warp, with no journal line.
    it('grants the holder state on Lord Errant\'s after-warp notice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = OF_MEN_LEVEL,
                quests = { { id = MAN308, phase = 20 } },
                completed = lordErrantBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN308 .. ']Prog', 35)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE90')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assert(questMessageCount(p, JOURNAL_PROJECTION, MAN402) == 0,
            'the grant prints no journal line for Of Men They Sing')

        p:assertNoQuest(MAN308):assertHasQuest(MAN402):assertPhase(MAN402, 0)
        assert(progOf(p) == 0, 'the holder sits at Prog 0, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(MAN402, bahamut.enpcClass.TATARU, bahamut.questIcon.MAP)
    end)

    -- pES carries the quest-offer widget; the accept writes journal 1, the one
    -- journal line retail prints after man40200.
    it('takes Tataru\'s offer to Prog 5 at journal 1', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 0, 0)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        p:assertQuestEnpc(MAN402, bahamut.enpcClass.TATARU, bahamut.questIcon.MAP)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pES')
        p:advanceEvent(1):expectSucceeded()
        assert(questMessageCount(p, JOURNAL_PROJECTION, MAN402) == 1,
            'the accept prints one journal line for Of Men They Sing')

        p:assertPhase(MAN402, 1)
        assert(progOf(p) == 5, 'the accept moves the Prog to 5, got ' .. tostring(progOf(p)))
    end)

    it('asks, plays the camp scene and launches the search from the camp trigger', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 1, 5)
        local triggerActorId = actorIn(p, bahamut.zone.EAST_SHROUD, 'Man402_Nine_Ivies_Trigger')
        p:assertQuestEnpc(MAN402, bahamut.enpcClass.NINE_IVIES_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()

        p:assertZone(bahamut.zone.EAST_SHROUD):assertPrivateArea(NINE_IVIES, CONTENT_AREA_TYPE)
        p:assertPhase(MAN402, 5)
        assert(progOf(p) == 10, 'the launch moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertNamedFlag(MAN402, 'CampSceneSeen', true)
        assert(p:findDirector('Quest/QuestDirectorMan40201') ~= 0,
            'the search director should be the content area\'s own')
    end)

    -- A failure or a relog leaves Prog 10 at journal 5: the public trigger
    -- relaunches without man40210 and without a journal line.
    it('relaunches without the scene from journal 5 at Prog 10', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 5, 10)
        local triggerActorId = actorIn(p, bahamut.zone.EAST_SHROUD, 'Man402_Nine_Ivies_Trigger')
        seedFlags(p, { 'CampSceneSeen' })

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pE10')
        expectNoGameMessage(p, JOURNAL_PROJECTION)

        p:assertPhase(MAN402, 5)
        assert(progOf(p) == 10, 'the relaunch holds the Prog at 10, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.EAST_SHROUD):assertPrivateArea(NINE_IVIES, CONTENT_AREA_TYPE)
    end)

    it('leaves the player at the camp on a declined ask', function()
        local p = startAt(bahamut.zone.EAST_SHROUD, 1, 5)
        local triggerActorId = actorIn(p, bahamut.zone.EAST_SHROUD, 'Man402_Nine_Ivies_Trigger')

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(2):expectSucceeded():expectNoDelegatedEvent('pE10'):expectEnd()

        p:assertPhase(MAN402, 1)
        assert(progOf(p) == 5, 'a declined ask holds the Prog at 5, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.EAST_SHROUD):assertPublicArea()
    end)

    -- The content tick raises the win; the waiter plays man40220 inside the duty,
    -- then the journal line, the unbind and the public warp onto the scene's mark.
    it('parks on the win and exits onto the man40220 mark', function()
        local p = enterNineIvies()
        local directorId = p:findDirector('Quest/QuestDirectorMan40201')
        assert(directorId ~= 0, 'the search director should be the content area\'s own')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        p:assertWaitSignal(WIN_SIGNAL)

        p:driveSignal(WIN_SIGNAL)               -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE20 park
            :expectSucceeded()
            :expectDelegatedEvent('pE20')
        p.last = p.player:updateEvent(directorId, 5) -- resume delegate -> advance + exit
        p:expectSucceeded()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })

        p:assertPhase(MAN402, 15)
        assert(progOf(p) == 15, 'the win moves the Prog to 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.EAST_SHROUD):assertPublicArea()
    end)

    -- man40230 fades in only after a warp, so the report rides out to the Ul'dah
    -- street and the notice there pays and completes the quest. bahamut prints
    -- the reward as exp, gil, complete; retail prints gil, complete, exp.
    it('rides Tataru\'s report out to Ul\'dah and completes on the notice', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 15, 15)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        p:assertQuestEnpc(MAN402, bahamut.enpcClass.TATARU, bahamut.questIcon.PLATE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE30')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa')
        p:assertNamedFlag(MAN402, 'RewardSceneSeen', true)
        p:assertHasQuest(MAN402):assertPhase(MAN402, 15)
        assert(progOf(p) == 15, 'the report holds the Prog at 15, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()
        expectSendOrder(p,
            {
                { commandText = GLADIATOR_EXP_TEXT },
                { message = OBTAIN_ITEM },
                { message = QUEST_COMPLETE },
            })

        p:assertNoQuest(MAN402)
    end)

    -- A notice lost on the way out leaves the scene seen and the reward unpaid, so
    -- Tataru's next talk pays it through the section route instead of the topic list.
    it('pays a lost notice on Tataru\'s next talk', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 15, 15)
        seedFlags(p, { 'RewardSceneSeen' })
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectNoDelegatedEvent('pE30')
            :expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN402)
    end)
end)

describe('Man406 Futures Perfect walkthrough', function()
    local FLOWERS_FOR_ALL = bahamut.quest.mainScenario.FLOWERS_FOR_ALL
    local COURT_IN_THE_SANDS = bahamut.quest.mainScenario.COURT_IN_THE_SANDS
    local MAN1U0 = bahamut.quest.mainScenario.GOLDEN_SACRIFICES
    local MAN2U0 = bahamut.quest.mainScenario.CALAMITY_COMETH
    local MAN200 = bahamut.quest.mainScenario.FADE_TO_WHITE
    local MAN206 = bahamut.quest.mainScenario.TOGETHER_WE_STAND
    local MAN300 = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
    local MAN304 = bahamut.quest.mainScenario.FOREVER_TAKEN
    local MAN308 = bahamut.quest.mainScenario.LORD_ERRANT
    local MAN402 = bahamut.quest.mainScenario.OF_MEN_THEY_SING
    local MAN406 = bahamut.quest.mainScenario.FUTURES_PERFECT
    local CUTTHROAT_PRICES = bahamut.quest.side.CUTTHROAT_PRICES
    -- data/quests.yaml row 110019: the quest gates on class level 46.
    local FUTURES_LEVEL = 46
    -- A content area is its name at level 1.
    local CONTENT_AREA_TYPE = 1
    local HALL = 'SimpleContentMan40601'
    local FIELD = 'SimpleContentMan40602'
    local CAVE = 'SimpleContentMan40603'
    local AFTERMATH = 'SimpleContentMan40604'
    local HALL_DIRECTOR = 'Quest/QuestDirectorEventMan40601'
    local FIELD_DIRECTOR = 'Quest/QuestDirectorMan40601'
    local AMBUSH_SIGNAL = 'man406ImperialsCornered'
    local WIN_SIGNAL = 'man406CenturionEscaped'
    local REWARD_EXP = 46000
    -- The world master's lines ride 0x0166 to 0x0168 by parameter size (the gil
    -- line takes 0x0168); each carries the text id at payload offset 0x04.
    local MESSAGE_OPCODES = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
    -- The engine projects every journal write as this line, so it marks where
    -- a Prog advance sits among a step's sends.
    local JOURNAL_PROJECTION = 25116
    local QUEST_COMPLETE = 25086
    local OBTAIN_ITEM = 25246
    -- addExp rides a CommandResultX01 (0x0139) whose world-master text id sits at
    -- payload offset 0x2E; Gladiator (mainSkill 3) earns row 33935.
    local OP_COMMAND_RESULT = 0x0139
    local EXP_TEXT_OFFSET = 0x2E
    local GLADIATOR_EXP_TEXT = 33935
    local OP_DELEGATE = 0x0130
    -- 0x0161-0x0165 carry the sender's display id at payload offset 0 and the text id at 0x08.
    local DISPLAY_ID_SENDER = { [0x0161] = true, [0x0162] = true, [0x0163] = true, [0x0164] = true, [0x0165] = true }
    local NPC_LS_COMMAND = 0xA0F05E95
    -- The Path of the Twelve is linkshell 6, index 5 counted from zero.
    local PATH_INDEX = 5
    local PEARL_TEXT = 51035
    local TATARU_DISPLAY = 1500054

    setup(function()
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/quest_graphic.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/game_message.lua')
        dofile('scripts/data/instance_routes.lua')
    end)

    local ofMenBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300, MAN304, MAN308 }

    local completedBefore =
    { FLOWERS_FOR_ALL, COURT_IN_THE_SANDS, MAN1U0, CUTTHROAT_PRICES, MAN2U0, MAN200, MAN206, MAN300, MAN304, MAN308, MAN402 }

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. MAN406 .. ']Prog')
    end

    -- Seeds the journal row and the Prog CharVar apart: Prog 0 sits at journal 1, Prog 5 at
    -- journal 0 and every later Prog five below its own number, and the harness seeds only the row.
    local function startAt(zoneId, phase, prog, level)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = level or FUTURES_LEVEL,
                quests = { { id = MAN406, phase = phase } },
                completed = completedBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN406 .. ']Prog', prog)
        return p
    end

    local function actorIn(p, zoneId, uniqueId)
        local actorId = p.app:scriptActorId(zoneId, uniqueId)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function seedFlags(p, names)
        for _, name in ipairs(names) do
            p.player:seedCharVar('Quest[' .. MAN406 .. ']' .. name, 1)
        end
    end

    -- MakeContentSpawnActorId packs the spawnActor ordinal above 0x80 in the low
    -- byte, and the session's first content area takes instance slot 0, so the
    -- actors a content script spawns in onCreate order resolve from their ordinal.
    local function contentSpawnActorId(zoneId, ordinal)
        return 1073741824 + (zoneId * 524288) + 0x40000 + 0x80 + ordinal
    end

    -- MakeContentBattleNpcActorId packs the spawn row's member number in the low byte.
    local function contentBattleNpcActorId(zoneId, member)
        return 1073741824 + (zoneId * 524288) + 0x40000 + member
    end

    -- The harness answers no zone-in, so a content area created by a warp ticks only after
    -- the client's zone-in complete lands.
    local function completeZoneIn(p)
        local ok, verb = pcall(function() return p.player.completeZoneIn end)
        assert(ok and verb ~= nil, 'the walkthrough harness needs player:completeZoneIn to release the content tick gate')
        p.player:completeZoneIn()
        return p
    end

    local function tickContent(p)
        p:tickContentUpdate()
        p:drain()
        return p
    end

    local function isGameMessage(packet, textId)
        return MESSAGE_OPCODES[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId
    end

    local function expectNoGameMessage(p, textId)
        local sends = p.last and p.last.clientSends
        if sends ~= nil then
            for index = 1, #sends do
                if isGameMessage(sends[index], textId) then
                    error('expected no game message with text id ' .. tostring(textId), 2)
                end
            end
        end

        return p
    end

    local function gameMessageCount(p, textId)
        local sends = p.last and p.last.clientSends
        local count = 0
        for index = 1, sends and #sends or 0 do
            if isGameMessage(sends[index], textId) then
                count = count + 1
            end
        end

        return count
    end

    -- A string parameter is framed as tag 0x02, the bytes, then NUL.
    local function payloadHasString(payload, name)
        for start = 1, #payload - (#name + 1) do
            if payload[start] == 0x02 and payload[start + #name + 1] == 0x00 then
                local matched = true
                for offset = 1, #name do
                    if payload[start + offset] ~= string.byte(name, offset) then
                        matched = false
                        break
                    end
                end

                if matched then
                    return true
                end
            end
        end

        return false
    end

    -- An int32 parameter is framed as tag 0x00 then four big-endian bytes.
    local function int32Bytes(value)
        return
        {
            0x00,
            math.floor(value / 0x1000000) % 0x100,
            math.floor(value / 0x10000) % 0x100,
            math.floor(value / 0x100) % 0x100,
            value % 0x100,
        }
    end

    local function payloadHasInt32(payload, value)
        local bytes = int32Bytes(value)
        for start = 1, #payload - #bytes + 1 do
            local matched = true
            for offset = 1, #bytes do
                if payload[start + offset - 1] ~= bytes[offset] then
                    matched = false
                    break
                end
            end

            if matched then
                return true
            end
        end

        return false
    end

    -- Counts the last step's game messages with this text id whose int32 parameter is the quest id.
    local function questMessageCount(p, textId, questId)
        local sends = p.last and p.last.clientSends
        local count = 0
        for index = 1, sends and #sends or 0 do
            local packet = sends[index]
            if isGameMessage(packet, textId) and payloadHasInt32(packet.payload, questId) then
                count = count + 1
            end
        end

        return count
    end

    -- Each step names a game message, an exp command result or a delegated event, and
    -- every one must be in the last step's sends, each after the one before it.
    local function expectSendOrder(p, steps)
        local sends = p.last and p.last.clientSends
        local previous = 0
        for _, step in ipairs(steps) do
            local found = nil
            for index = previous + 1, sends and #sends or 0 do
                local packet = sends[index]
                if step.message ~= nil and isGameMessage(packet, step.message) then
                    found = index
                    break
                elseif step.commandText ~= nil and packet.opcode == OP_COMMAND_RESULT
                    and packet.payload[EXP_TEXT_OFFSET + 1] + packet.payload[EXP_TEXT_OFFSET + 2] * 0x100
                    == step.commandText then
                    found = index
                    break
                elseif step.delegate ~= nil and packet.opcode == OP_DELEGATE
                    and payloadHasString(packet.payload, step.delegate) then
                    found = index
                    break
                end
            end

            if found == nil then
                error('expected ' .. (step.message and ('game message ' .. step.message)
                    or step.commandText and ('command result text ' .. step.commandText)
                    or ('delegated event ' .. step.delegate)) .. ' after send ' .. previous, 2)
            end

            previous = found
        end

        return p
    end

    local function expectDelegatedInt32(p, value)
        local sends = p.last and p.last.clientSends
        for index = 1, sends and #sends or 0 do
            local packet = sends[index]
            if packet.opcode == OP_DELEGATE and payloadHasInt32(packet.payload, value) then
                return p
            end
        end

        error('expected a delegated int32 parameter ' .. tostring(value), 2)
    end

    local function uint32At(payload, offset)
        return payload[offset + 1] + payload[offset + 2] * 0x100 + payload[offset + 3] * 0x10000
            + payload[offset + 4] * 0x1000000
    end

    -- The Hall roster in onCreate order: six talkers, Minfilia, the companion and the door.
    local HALL_MEMBERS =
    {
        { ordinal = 1, classId = 1000477, line = 'processEvent010_1', flag = 'CaptainBriefed' },
        { ordinal = 2, classId = 1000478, line = 'processEvent010_2', flag = 'BrutishBriefed' },
        { ordinal = 3, classId = 1000479, line = 'processEvent010_3', flag = 'StrappingBriefed' },
        { ordinal = 4, classId = 1000480, line = 'processEvent010_5', flag = 'DispassionateBriefed' },
        { ordinal = 5, classId = 1000481, line = 'processEvent010_6', flag = 'HardenedBriefed' },
        { ordinal = 6, classId = 1000483, line = 'processEvent010_4', flag = 'CarewornBriefed' },
    }
    local HALL_DOOR = 9
    local CAVE_EXIT = 6
    -- A public Ul'dah street point, 711 yalms from the aftermath landing, where a teleport lands.
    local ULDAH_STREET = { x = -216.520, y = 190.000, z = 30.500 }

    -- Of Men They Sing's payout grants this quest on the notice that pays it.
    local function grantHolder()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = FUTURES_LEVEL,
                quests = { { id = MAN402, phase = 15 } },
                completed = ofMenBefore,
            })
        p.player:seedCharVar('Quest[' .. MAN402 .. ']Prog', 15)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE30')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        return p
    end

    -- Walks the west door into the Hall: the ask, pES, then the Hall with its own director,
    -- whose notice lifts the veil.
    local function enterHall()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 1, 0)
        p:trigger(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pES')
        p:advanceEvent(1):expectSucceeded()
        return p
    end

    local function liftVeil(p, directorPath)
        local directorId = p:findDirector(directorPath)
        assert(directorId ~= 0, directorPath .. ' should be the content area\'s own director')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        return directorId
    end

    local function talkTo(p, actorId, line)
        p:trigger(actorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent(line)
        p:advanceEvent():expectSucceeded()
        return p
    end

    -- Walks the camp trigger into the field on its first entry.
    local function enterField()
        local p = startAt(bahamut.zone.MOR_DHONA, 10, 15)
        p:trigger(actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(FIELD, CONTENT_AREA_TYPE)
        return p
    end

    -- Plays MAN40625 on the ambush raise. The waiter writes only the flag and parks again.
    local function playAmbush(p, directorId)
        p:assertWaitSignal(AMBUSH_SIGNAL)
        p:driveSignal(AMBUSH_SIGNAL)            -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent025 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent025')
        p.last = p.player:updateEvent(directorId, 5) -- resume delegate -> flag + re-park
        p:expectSucceeded()
        p:assertNamedFlag(MAN406, 'AmbushSeen', true)
        p:assertWaitSignal(AMBUSH_SIGNAL)
        return p
    end

    -- From the field's notice to the cave: MAN40625, then the win's pE30 chain and the hop.
    local function enterCave()
        local p = enterField()
        local directorId = liftVeil(p, FIELD_DIRECTOR)
        playAmbush(p, directorId)
        p:driveSignal(WIN_SIGNAL)               -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> pE30 park
            :expectSucceeded()
            :expectDelegatedEvent('pE30')
        p.last = p.player:updateEvent(directorId, 5) -- resume delegate -> advance + hop
        p:expectSucceeded()
        return p
    end

    -- Asks at the cave exit and wakes in the camp aftermath.
    local function enterAftermath()
        local p = enterCave()
        p:trigger(contentSpawnActorId(bahamut.zone.MOR_DHONA, CAVE_EXIT), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE50')
        p:advanceEvent():expectSucceeded()
        return p
    end

    -- The grant prints the holder's journal 1 line once, the recorded divergence: retail's
    -- grant writes nothing.
    it('grants the holder state on Of Men They Sing\'s after-warp notice', function()
        local p = grantHolder()
        assert(questMessageCount(p, JOURNAL_PROJECTION, MAN406) == 1,
            'the grant prints one journal line for Futures Perfect')

        p:assertNoQuest(MAN402):assertHasQuest(MAN406):assertPhase(MAN406, 1)
        assert(progOf(p) == 0, 'the holder sits at Prog 0, got ' .. tostring(progOf(p)))
    end)

    -- The grant arms the Path pearl, and its read sends worldMaster 51035 on Tataru's row 38
    -- with the nickname as the macro's string.
    it('opens Tataru\'s pearl with row 38 and the nickname', function()
        local p = grantHolder()
        local nickname = p.player:getSNpcNickname()
        assert(nickname ~= '', 'the walkthrough character carries a companion nickname')

        p:trigger(NPC_LS_COMMAND, 'commandContent', 'command', PATH_INDEX)
            :expectSucceeded()
            :expectEnd()
        local pearls = 0
        local sends = p.last.clientSends
        for index = 1, #sends do
            local packet = sends[index]
            if DISPLAY_ID_SENDER[packet.opcode] then
                local textId = packet.payload[9] + packet.payload[10] * 0x100
                if textId == PEARL_TEXT then
                    pearls = pearls + 1
                    assert(uint32At(packet.payload, 0) == TATARU_DISPLAY, 'the pearl names Tataru\'s display 1500054')
                    assert(payloadHasString(packet.payload, nickname), 'the pearl carries the nickname')
                end
            end
        end

        assert(pearls == 1, 'the read sends one 51035 pearl line, got ' .. pearls)
        p:assertHasQuest(MAN406):assertPhase(MAN406, 1)
        assert(progOf(p) == 0, 'the read holds the Prog at 0, got ' .. tostring(progOf(p)))
    end)

    -- The west door offers through pES and the accept writes journal 0 inside the Hall copy.
    it('offers at the west door and enters the Hall bound', function()
        local p = enterHall()
        assert(questMessageCount(p, JOURNAL_PROJECTION, MAN406) == 1,
            'the accept prints one journal line for Futures Perfect')
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(HALL, CONTENT_AREA_TYPE)
        p:assertPhase(MAN406, 0)
        assert(progOf(p) == 5, 'the accept moves the Prog to 5, got ' .. tostring(progOf(p)))

        liftVeil(p, HALL_DIRECTOR)
        for _, member in ipairs(HALL_MEMBERS) do
            p:assertQuestEnpc(MAN406, member.classId, bahamut.questIcon.MAP)
        end

        completeZoneIn(p)
        tickContent(p)
        expectSendOrder(p, { { message = bahamut.gameMessage.BOUND_BY_DUTY } })
    end)

    it('walks an under-level holder into the solar', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 1, 0, FUTURES_LEVEL - 1)
        p:trigger(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pES')

        p:assertPhase(MAN406, 1)
        assert(progOf(p) == 0, 'an under-level push holds the Prog at 0, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
    end)

    -- Any five talks in any order clear their marks, and the sixth plays man40610 after its line.
    it('briefs the six members in any order and closes into man40610', function()
        local p = enterHall()
        for _, ordinal in ipairs({ 3, 1, 6, 2, 5 }) do
            local member = HALL_MEMBERS[ordinal]
            talkTo(p, contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, ordinal), member.line)
            p:assertQuestEnpc(MAN406, member.classId, bahamut.questIcon.NONE)
            p:assertNamedFlag(MAN406, member.flag, true)
        end

        assert(progOf(p) == 5, 'five talks hold the Prog at 5, got ' .. tostring(progOf(p)))
        p:trigger(contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, 4), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010_5')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('pE10')
        p:advanceEvent():expectSucceeded()

        p:assertPhase(MAN406, 5)
        assert(progOf(p) == 10, 'man40610 moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(MAN406, 1000477, bahamut.questIcon.MAP)
        for index = 2, #HALL_MEMBERS do
            assert(p.player:questEnpcFlag(MAN406, HALL_MEMBERS[index].classId) ~= bahamut.questIcon.MAP,
                'after man40610 only the captain keeps his mark')
        end
    end)

    -- The Hall door leaves with the farewell's two lines and no journal line, and the west door
    -- brings the briefing back.
    it('leaves by the Hall door and returns by the west door with the flags kept', function()
        local p = enterHall()
        for _, ordinal in ipairs({ 1, 3, 6 }) do
            talkTo(p, contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, ordinal), HALL_MEMBERS[ordinal].line)
        end

        p:trigger(contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, HALL_DOOR), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
            })
        assert(gameMessageCount(p, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE) == 1,
            'the Hall door says it entered an instance once')
        expectNoGameMessage(p, JOURNAL_PROJECTION)
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
        assert(progOf(p) == 5, 'the Hall door holds the Prog at 5, got ' .. tostring(progOf(p)))

        p:trigger(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pES')
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPrivateArea(HALL, CONTENT_AREA_TYPE)
        for _, member in ipairs(HALL_MEMBERS) do
            local talked = member.ordinal == 1 or member.ordinal == 3 or member.ordinal == 6
            p:assertNamedFlag(MAN406, member.flag, talked)
            p:assertQuestEnpc(MAN406, member.classId, talked and bahamut.questIcon.NONE or bahamut.questIcon.MAP)
        end
    end)

    -- man40615 fades in only after a warp: the journal line, then both instance lines by hand.
    it('plays the farewell and lands in the lobby at journal 10', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 5, 10)
        p:trigger(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded()
        p:assertPrivateArea(HALL, CONTENT_AREA_TYPE)

        p:trigger(contentSpawnActorId(bahamut.zone.MERCHANTS_WARD, 1), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('pE15')
            :expectNoDelegatedEvent('processEvent010_1')
        p:advanceEvent():expectSucceeded()
        expectSendOrder(p,
            {
                { message = JOURNAL_PROJECTION },
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
            })

        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
        p:assertPhase(MAN406, 10)
        assert(progOf(p) == 15, 'the farewell moves the Prog to 15, got ' .. tostring(progOf(p)))
    end)

    -- The camp trigger is the duty door: the ask, the bind by hand, man40620, then the journal
    -- line and the unbind ahead of the field, whose trio spawn on their member numbers.
    it('asks at the camp and launches the field', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 10, 15)
        local triggerActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger')
        p:assertQuestEnpc(MAN406, bahamut.enpcClass.REVENANTS_TOLL_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                { message = bahamut.gameMessage.BOUND_BY_DUTY },
                { delegate = 'processEvent020' },
            })
        p:advanceEvent():expectSucceeded()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })

        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(FIELD, CONTENT_AREA_TYPE)
        p:assertPhase(MAN406, 15)
        assert(progOf(p) == 20, 'the launch moves the Prog to 20, got ' .. tostring(progOf(p)))
        p:assertNamedFlag(MAN406, 'CampSceneSeen', true)
        assert(p:findDirector(FIELD_DIRECTOR) ~= 0, 'the field director should be the content area\'s own')

        local rows =
        {
            { member = 0, x = -208.597, z = -691.408, label = 'the centurion' },
            { member = 1, x = -213.322, z = -689.771, label = 'the hoplomachus' },
            { member = 2, x = -210.960, z = -690.589, label = 'the sagittarius' },
        }
        for _, row in ipairs(rows) do
            local position = p.app:mobPosition(contentBattleNpcActorId(bahamut.zone.MOR_DHONA, row.member))
            assert(position ~= nil, row.label .. ' spawns on member ' .. row.member)
            assert(math.abs(position.x - row.x) < 0.001 and math.abs(position.z - row.z) < 0.001,
                row.label .. ' stands on its spawn row')
        end
    end)

    -- A failure or a relog leaves Prog 20 at journal 15: the camp relaunches without man40620
    -- and without a journal line.
    it('relaunches the field without the scene from journal 15', function()
        local p = startAt(bahamut.zone.MOR_DHONA, 15, 20)
        local triggerActorId = actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger')
        seedFlags(p, { 'CampSceneSeen' })

        p:trigger(triggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEvent020')
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                { message = bahamut.gameMessage.BOUND_BY_DUTY },
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
            })
        expectNoGameMessage(p, JOURNAL_PROJECTION)

        p:assertPhase(MAN406, 15)
        assert(progOf(p) == 20, 'the relaunch holds the Prog at 20, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(FIELD, CONTENT_AREA_TYPE)
    end)

    -- The waiter plays MAN40625 on the ambush raise, then pE30 on the win, and the same-zone
    -- hop lands the adventurer in the cave copy.
    it('plays MAN40625 on the ambush raise and finishes into the cave', function()
        local p = enterCave()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION }, { message = bahamut.gameMessage.UNBOUND_FROM_DUTY } })

        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(CAVE, CONTENT_AREA_TYPE)
        p:assertPhase(MAN406, 20)
        assert(progOf(p) == 25, 'the win moves the Prog to 25, got ' .. tostring(progOf(p)))
    end)

    -- The cave is unbound, so the exit prints only the journal line. The aftermath binds itself.
    it('asks at the cave exit and wakes in the camp aftermath', function()
        local p = enterAftermath()
        expectSendOrder(p, { { message = JOURNAL_PROJECTION } })
        expectNoGameMessage(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)

        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(AFTERMATH, CONTENT_AREA_TYPE)
        p:assertPhase(MAN406, 25)
        assert(progOf(p) == 30, 'the vision moves the Prog to 30, got ' .. tostring(progOf(p)))

        talkTo(p, contentSpawnActorId(bahamut.zone.MOR_DHONA, 1), 'pE52')

        completeZoneIn(p)
        tickContent(p)
        expectSendOrder(p, { { message = bahamut.gameMessage.BOUND_BY_DUTY } })
    end)

    -- man40660 fades in only after a warp, so the report rides out to the Ul'dah street and the
    -- notice there pays and completes the quest. bahamut prints exp, gil, complete.
    it('rides Tataru\'s report out to Ul\'dah and completes on the notice', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 25, 30)
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        p:assertQuestEnpc(MAN406, bahamut.enpcClass.TATARU, bahamut.questIcon.PLATE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE60')
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa')
        p:assertNamedFlag(MAN406, 'RewardSceneSeen', true)
        p:assertHasQuest(MAN406):assertPhase(MAN406, 25)
        assert(progOf(p) == 30, 'the report holds the Prog at 30, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
            :expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()
        expectSendOrder(p,
            {
                { commandText = GLADIATOR_EXP_TEXT },
                { message = OBTAIN_ITEM },
                { message = QUEST_COMPLETE },
            })

        p:assertNoQuest(MAN406)
    end)

    -- A notice lost on the way out leaves the scene seen and the reward unpaid, so
    -- Tataru's next talk pays it through the section route instead of the topic list.
    it('pays a lost notice on Tataru\'s next talk', function()
        local p = startAt(bahamut.zone.MERCHANTS_WARD, 25, 30)
        seedFlags(p, { 'RewardSceneSeen' })
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectNoDelegatedEvent('pE60')
            :expectDelegatedEvent('sqrwa')
        expectDelegatedInt32(p, REWARD_EXP)
        p:advanceEvent():expectSucceeded()

        p:assertNoQuest(MAN406)
    end)

    -- Only the journal-keyed hook route claims the doors, so a player with no door quest
    -- gets the template's ask and walk.
    it('leaves the office doors to the template for a player without Man406', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MERCHANTS_WARD,
                mainSkill = 3,
                level = FUTURES_LEVEL,
                quests = {},
                completed = completedBefore,
            })
        p:trigger(actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Office_W_Door'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectEventFn('eventDoorMoveAsk')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('pES')
        p:assertZone(bahamut.zone.MERCHANTS_WARD):assertPublicArea()
    end)

    -- A Return out of the field runs no hook, so the copy's own tick ends it and clears its
    -- parked waiter before the relaunch parks again.
    it('abandons the field by Return, relaunches it and replays the ambush', function()
        local p = enterField()
        local staleDirector = liftVeil(p, FIELD_DIRECTOR)
        completeZoneIn(p)
        playAmbush(p, staleDirector)

        assert(p.player:gotoZone(bahamut.zone.MOR_DHONA), 'the Return lands in public Mor Dhona')
        for _ = 1, 2 do
            tickContent(p)
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.LEAVING_INSTANCE,
                    bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE,
                    bahamut.gameMessage.UNBOUND_FROM_DUTY,
                    bahamut.gameMessage.DUTY_FAILED_KO,
                }) do
                expectNoGameMessage(p, textId)
            end

            p:assertZone(bahamut.zone.MOR_DHONA):assertPublicArea()
        end

        p:trigger(actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEvent020')
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE },
                { message = bahamut.gameMessage.BOUND_BY_DUTY },
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
            })
        expectNoGameMessage(p, JOURNAL_PROJECTION)
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(FIELD, CONTENT_AREA_TYPE)
        p:assertNamedFlag(MAN406, 'AmbushSeen', false)

        -- The finished copy can keep its director, and the relaunch mints the next ordinal.
        local directorId = p:findDirector(FIELD_DIRECTOR)
        if directorId == staleDirector then
            directorId = staleDirector + 1
        end

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        playAmbush(p, directorId)
        assert(progOf(p) == 20, 'the replayed ambush holds the Prog at 20, got ' .. tostring(progOf(p)))
    end)

    -- A knockout fails the field where the player fell, and the main-menu Return releases the
    -- corpse home. The camp relaunch in the same session survives its first tick with its notice parked.
    it('relaunches the field after a knockout and a main-menu Return', function()
        local TELEPORT_COMMAND = 0xA0F05E9C
        local p = enterField()
        local staleDirector = liftVeil(p, FIELD_DIRECTOR)
        completeZoneIn(p)
        tickContent(p)

        p.last = p.player:knockOut()
        p:expectSucceeded()
        assert(p.player.lifeState == 'KO', 'the blow knocks the player out')
        tickContent(p)
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.DUTY_FAILED_KO },
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
            })

        p.player:seedHomePoint(bahamut.aetheryte.ULDAH)
        p:trigger(TELEPORT_COMMAND, 'commandContent', 'command', 1)
            :expectSucceeded()
            :expectDelegatedEvent('eventConfirm')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
        -- The corpse gets up at the home point 1.5 s after the zone-in. The harness
        -- clock trails the wall clock that deadline uses, so step well past it.
        completeZoneIn(p)
        p.player:advancePlayerKOTick(10000)
        local lifeAfterReturn = p.player.lifeState

        assert(p.player:gotoZone(bahamut.zone.MOR_DHONA), 'the walk back lands in public Mor Dhona')
        p:trigger(actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEvent020')
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(FIELD, CONTENT_AREA_TYPE)

        local directorId = p:findDirector(FIELD_DIRECTOR)
        if directorId == staleDirector then
            directorId = staleDirector + 1
        end

        -- The live order: the notice parks, the zone-in lands, then the copy's first tick.
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        completeZoneIn(p)
        tickContent(p)
        assert(gameMessageCount(p, bahamut.gameMessage.DUTY_FAILED_KO) == 0,
            'the relaunch fails as a knockout on its first tick; life state after the Return was '
            .. tostring(lifeAfterReturn))
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        p:assertWaitSignal(AMBUSH_SIGNAL)
        assert(lifeAfterReturn == 'Normal', 'the Return releases the knockout, got ' .. tostring(lifeAfterReturn))
    end)

    -- A teleport out of the aftermath makes one zone change, prints no leave line and leaves
    -- the report to complete as before. Without the guard the stale boundary measures the far
    -- landing and warps the player a second time, whose zone-in the tick would drain. The teleport
    -- releases the copy's content group, so the next landing re-establishes Tataru's plate.
    it('teleports out of the aftermath with one zone change and no leave lines', function()
        local p = enterAftermath()
        completeZoneIn(p)
        assert(p.player:gotoZone(bahamut.zone.ULDAH, ULDAH_STREET.x, ULDAH_STREET.y, ULDAH_STREET.z),
            'the teleport lands in public Ul\'dah')
        p:drain()
        for _ = 1, 3 do
            tickContent(p)
            assert(#p.last.clientSends == 0,
                'a tick after the teleport sends nothing, got ' .. #p.last.clientSends .. ' packets')
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.LEAVING_INSTANCE,
                    bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE,
                    bahamut.gameMessage.UNBOUND_FROM_DUTY,
                }) do
                expectNoGameMessage(p, textId)
            end

            p:assertZone(bahamut.zone.ULDAH):assertPublicArea()
        end

        assert(p.player:gotoZone(bahamut.zone.MERCHANTS_WARD), 'the walk to the Sands lands in zone 181')
        local tataruActorId = actorIn(p, bahamut.zone.MERCHANTS_WARD, 'Merchward_Tataru')
        p.last = p.player:completeZoneIn()
        -- The PLATE row rides wire graphic 0x4.
        p:expectSucceeded():expectQuestGraphic(tataruActorId, bahamut.questGraphic.COMPLETE)

        p:trigger(tataruActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        chooseTopicRow(p, 1)
            :expectSucceeded()
            :expectDelegatedEvent('pE60')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH):assertPublicArea()

        local directorId = p:findDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'the report\'s own after-warp director should survive the zone-in')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(MAN406)
    end)

    -- A Return out of the cave ends the copy on its tick, and the camp relaunches the cave with no
    -- line and its exit still plays the vision.
    it('leaves the cave by Return, relaunches it from the camp and exits into the aftermath', function()
        local p = enterCave()
        completeZoneIn(p)
        assert(p.player:gotoZone(bahamut.zone.MOR_DHONA), 'the Return lands in public Mor Dhona')
        tickContent(p)

        p:trigger(actorIn(p, bahamut.zone.MOR_DHONA, 'Man406_Revenants_Toll_Trigger'), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        expectNoGameMessage(p, bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE)
        expectNoGameMessage(p, bahamut.gameMessage.BOUND_BY_DUTY)
        expectNoGameMessage(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(CAVE, CONTENT_AREA_TYPE)

        p:trigger(contentSpawnActorId(bahamut.zone.MOR_DHONA, CAVE_EXIT), 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('pE50')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.MOR_DHONA):assertPrivateArea(AFTERMATH, CONTENT_AREA_TYPE)
        assert(progOf(p) == 30, 'the vision moves the Prog to 30, got ' .. tostring(progOf(p)))

        completeZoneIn(p)
        tickContent(p)
        expectSendOrder(p, { { message = bahamut.gameMessage.BOUND_BY_DUTY } })
        for _, textId in ipairs(
            {
                bahamut.gameMessage.LEAVING_INSTANCE,
                bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE,
                bahamut.gameMessage.UNBOUND_FROM_DUTY,
            }) do
            expectNoGameMessage(p, textId)
        end

        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'only the aftermath binds')
    end)

    -- The field's own leash through the engine: a player left at the landing falls behind the
    -- trail, is warned once and on the tenth tick away lands on public Mor Dhona, Prog kept.
    it('ejects a player the trail left behind onto public Mor Dhona', function()
        local p = enterField()
        liftVeil(p, FIELD_DIRECTOR)
        completeZoneIn(p)
        local warnings = 0
        for _ = 1, 60 do
            tickContent(p)
            warnings = warnings + gameMessageCount(p, bahamut.gameMessage.LEAVING_INSTANCE)
            if p.player:currentPrivateAreaName() ~= FIELD then
                break
            end
        end

        assert(warnings == 1, 'the leash warns once, got ' .. warnings)
        expectSendOrder(p,
            {
                { message = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                { message = bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE },
            })
        p:assertZone(bahamut.zone.MOR_DHONA):assertPublicArea()
        p:assertPhase(MAN406, 15)
        assert(progOf(p) == 20, 'the eject holds the Prog at 20, got ' .. tostring(progOf(p)))
    end)
end)
