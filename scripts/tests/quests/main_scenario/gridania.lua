-----------------------------------
-- Spec: Gridania
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/message_type.lua')

local loadFixtureScript = bahamut.test.msq.loadFixtureScript

dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/aetheryte.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/tribe.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/data/starter_profiles.lua')
local starterProfile = bahamut.starterProfile

describe('Gridania MSQ chain walkthrough', function()
    local gridaniaOpeningExitActorId = 0xA0FC0001
    local gridaniaMiounneActorId = 0xA0FC0011
    local SUNDERED_SKIES = bahamut.quest.mainScenario.SUNDERED_SKIES
    local MAN0G1 = bahamut.quest.mainScenario.SOULS_GONE_WILD
    local MAN1G0 = bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD

    local function npcActorId(zoneId, actorNumber)
        return 1073741824 + (zoneId * 524288) + actorNumber
    end
    local function contentNpcActorId(zoneId, battleNpcId)
        return npcActorId(zoneId, 0x40000 + (battleNpcId % 1000))
    end

    it('delegates the Gridania blocker scene on its quest actor', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = SUNDERED_SKIES, phase = 10 } },
            })
        p.player:seedCharVar('Quest[110005]Prog', 10)
        local blocker = p.app:scriptActorId(bahamut.zone.GRIDANIA,
            'Gridania_Blocker1', 'PrivateAreaMasterPast', 1)
        assert(blocker ~= 0, 'the blocker must resolve from the private city roster')
        p:trigger(blocker, 'pushDefault', 'push'):expectSucceeded()
            :expectDelegatedEvent('processTtrBlkNml001')
        local foundActor = false
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x0130 then
                -- Parameters start at 0x49: player ActorId, then quest ActorId.
                assert(packet.payload[0x4A] == 0x06 and packet.payload[0x4F] == 0x06,
                    'delegateEvent requires player and quest actor references')
                local actorId = packet.payload[0x50] * 16777216 + packet.payload[0x51] * 65536
                    + packet.payload[0x52] * 256 + packet.payload[0x53]
                assert(actorId == 0xA0F00000 + SUNDERED_SKIES,
                    'the delegated actor must be Man0g0')
                foundActor = true
            end
        end

        assert(foundActor, 'the blocker must send its delegated event')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(bahamut.zone.GRIDANIA):assertPrivateAreaType(1)
        p:assertPhase(SUNDERED_SKIES, 10)
    end)

    it('spawns the closed Gridania opening gate on its map object', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = bahamut.zone.GRIDANIA,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                x = 185,
                y = -1,
                z = -1154,
                quests = { { id = SUNDERED_SKIES, phase = 10 } },
            })
        local gate = app:scriptActorId(bahamut.zone.GRIDANIA,
            'Man0g0_Closed_Gridania_Gate', 'PrivateAreaMasterPast', 1)
        local login = player:login()
        assert(login.succeeded, 'the opening private city login must succeed')
        -- DoorStandard consumes big-endian Int32 layout 321 and instance 2937.
        local expected = { 0, 0, 0, 1, 0x41, 0, 0, 0, 0x0B, 0x79 }
        local found = false
        for index = 1, #login.zoneInClientSends do
            local packet = login.zoneInClientSends[index]
            if packet.opcode == 0x00CC and packet.sourceId == gate then
                for offset = 1, #packet.payload - #expected + 1 do
                    local matches = true
                    for byte = 1, #expected do
                        matches = matches and packet.payload[offset + byte - 1] == expected[byte]
                    end

                    found = found or matches
                end
            end
        end

        assert(found, 'the closed gate must receive its layout and instance in the spawn packet')
    end)

    it('spawns the open Gridania gate on its map object in the public city', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = bahamut.zone.GRIDANIA,
                x = 185,
                y = -1,
                z = -1154,
            })
        local gate = app:scriptActorId(bahamut.zone.GRIDANIA, 'Man0g1_Open_Gridania_Gate')
        assert(gate ~= 0, 'the open gate must resolve from the public city roster')
        local login = player:login()
        assert(login.succeeded, 'the public city login must succeed')
        -- Spawn tail carries big-endian layout 321 and instance 2937, then the
        -- 0x00D8 binding carries little-endian instance and layout.
        local function contains(payload, expected)
            for offset = 1, #payload - #expected + 1 do
                local matches = true
                for byte = 1, #expected do
                    matches = matches and payload[offset + byte - 1] == expected[byte]
                end

                if matches then return true end
            end

            return false
        end

        local tail = { 0, 0, 0, 1, 0x41, 0, 0, 0, 0x0B, 0x79 }
        local binding = { 0x79, 0x0B, 0, 0, 0x41, 0x01, 0, 0 }
        local foundTail, foundBinding = false, false
        for index = 1, #login.zoneInClientSends do
            local packet = login.zoneInClientSends[index]
            if packet.sourceId == gate then
                if packet.opcode == 0x00CC and contains(packet.payload, tail) then
                    foundTail = true
                elseif packet.opcode == 0x00D8 and contains(packet.payload, binding) then
                    foundBinding = true
                end
            end
        end

        assert(foundTail, 'the open gate must receive its layout and instance in the spawn packet')
        assert(foundBinding, 'the open gate must be bound to its map object')
    end)

    it('recovers a saved wolves phase through the normal opening route', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 166,
                mainSkill = 23,
                privateArea = 'SimpleContent30010',
                privateAreaType = 1,
                quests = { { id = SUNDERED_SKIES, phase = 5, flags = 15, counters = { 1, 2, 3, 4 } } },
            })
        p:assertPhase(SUNDERED_SKIES, 0):assertCounter(SUNDERED_SKIES, 0, 0)
        assert(p.player:currentPrivateAreaName() == '' and p.player:currentPrivateAreaType() == 0,
            'login must close the saved wolves content area')
        local opening = p:findDirector('OpeningDirector')
        assert(opening ~= 0, 'the normal login must create its recovery director')
        p:trigger(opening, 'noticeEvent', 5):expectSucceeded()
            :expectDelegatedEvent('processTtrNomal001withHQ')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertQuestEnpc(SUNDERED_SKIES, bahamut.enpcClass.YDA, bahamut.questIcon.MAP)
        local yda = p.app:scriptActorId(166, 'Yda')
        assert(yda ~= 0, 'Yda must resolve from the production roster')
        p:trigger(yda, 'pushDefault', 'push'):expectSucceeded()
            :expectDelegatedEvent('processTtrNomal002')
        p:advanceEvent():expectSucceeded()
        p:trigger(yda, 'talkDefault', 'talk'):expectSucceeded()
            :expectDelegatedEvent('processTtrNomal003')
        p:advanceEvent():expectSucceeded()
        p:trigger(yda, 'talkDefault', 'talk'):expectSucceeded()
            :expectDelegatedEvent('processEvent000_3')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(SUNDERED_SKIES, 0)
        assert(p:findDirector('Quest/QuestDirectorMan0g001') == 0,
            'Yda repeat before Papalymo must not create the wolves duty')
        local papalymo = p.app:scriptActorId(166, 'Papalymo')
        assert(papalymo ~= 0, 'Papalymo must resolve from the production roster')
        p:trigger(papalymo, 'talkDefault', 'talk'):expectSucceeded()
            :expectDelegatedEvent('processEvent000_2')
        p:advanceEvent():expectSucceeded()
        p:trigger(yda, 'talkDefault', 'talk'):expectSucceeded()
            :expectDelegatedEvent('processEvent010_1')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(SUNDERED_SKIES, 5)
        local director = p:findDirector('Quest/QuestDirectorMan0g001')
        assert(director ~= 0, 'the quest must create the real wolves director')
        local staleBoundary = npcActorId(166, 3)
        p.last = p.player:startEvent(staleBoundary, 'pushCommand', 2, staleBoundary)
        p:expectSucceeded()
        p.last = p.player:startEvent(staleBoundary, 'pushCommand', 2, staleBoundary)
        p:expectSucceeded()
        p:trigger(director, 'noticeEvent', 5):expectSucceeded()
            :expectDelegatedEvent('processTtrBtl001')
    end)

    it('preserves an opener already past the wolves fight on relog', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 166,
                quests = { { id = SUNDERED_SKIES, phase = 10 } },
            })
        p:assertPhase(SUNDERED_SKIES, 10)
        assert(p:findDirector('OpeningDirector') == 0,
            'a completed fight must not receive an opening recovery director')
    end)

    it('drives the full Sundered Skies runthrough: opener -> Man0g1', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 166,
                mainSkill = 3,
                quests = { { id = SUNDERED_SKIES, phase = 5 } },
            })
        p.player:seedCharVar('Quest[110005]Prog', 5)
        local directorId = p:seedDirector('Quest/QuestDirectorMan0g001')
        p:seedContentArea(directorId)

        local mob1, mob2, mob3 = contentNpcActorId(166, 166000), contentNpcActorId(166, 166001), contentNpcActorId(166, 166002)
        local position = starterProfile.towns[starterProfile.townByZone[166]].position
        for _, mob in ipairs({ mob1, mob2, mob3 }) do
            p:registerMob(
                {
                    actorId = mob,
                    classId = 2,
                    zoneId = 166,
                    allegiance = 0,
                    homeX = position.x,
                    homeY = position.y,
                    homeZ = position.z,
                    roamRadius = 0.0,
                    hp = 100,
                    hpMax = 100,
                })
        end

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerActive')

        p:driveSignal('playerActive')
        p:advanceTime(1.0)
        p:trigger(directorId, 'noticeEvent', 5)
        p.player:updateEvent(directorId, 5)
        p:assertWaitSignal('playerAttack')

        p:engage(mob1):advanceActionTick(5000)
        p:assertWaitSignal('tpOver1000')
        p:addTp(1000)
        p:assertWaitSignal('weaponskillUsed')

        p:driveSignal('weaponskillUsed')
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob1, 100)
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob2, 100)
        p:assertWaitSignal('battleComplete')
        p:damageMob(mob3, 100)

        p:advanceTime(3.0)                      -- wait(3) render-settle -> win tail
        p:advanceTime(2.0)                      -- wait(2) -> kickEventContinue park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent020_1 park
        p.player:updateEvent(directorId, 5)     -- resume delegate -> nextPhase(10) + warp
        p:assertPhase(SUNDERED_SKIES, 10)

        p:assertHasQuest(SUNDERED_SKIES):assertNoQuest(MAN0G1)

        p:trigger(gridaniaOpeningExitActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent100')
        p:assertNoQuest(SUNDERED_SKIES):assertHasQuest(MAN0G1):assertPhase(MAN0G1, 0)
        p:assertZone(155):assertPrivateAreaType(1)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(155):assertPrivateAreaType(2)

        p:trigger(gridaniaMiounneActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent110')
        p:assertPhase(MAN0G1, 0)

        p:advanceEvent():expectSucceeded()
        p:expectOpcode(0x012F)
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x012F then
                assert(packet.payload[0x31] == 0x03,
                    'the tutorial Notice Kick must stage its owner until the director is ready')
            end
        end

        p:assertHasQuest(MAN0G1):assertPhase(MAN0G1, 5)
        p:assertZone(155)
    end)

    -- Man0l1 declares the same class path; the notice must route by hasQuest
    -- through the one shared registration.
    it('routes the shared AfterQuestWarpDirector noticeEvent to Man0g1 onNotice', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 155,
                quests = { { id = MAN0G1, phase = 5 } },
            })
        -- Man0g1 onNotice keys on the journal phase alone, so no prog seed.
        local directorId = p:seedDirector('AfterQuestWarpDirector')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        for index = 1, #p.last.clientSends do
            assert(p.last.clientSends[index].opcode ~= 0x0131,
                'clearing the Notice target must not end its event')
        end

        p:advanceEvent()
            :expectSucceeded()
            :expectDelegatedEvent('processEventTu_001')
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(packet.opcode ~= 0x0131,
                'the tutorial must retain its Notice event until the client continuation')
        end

        p:assertHasQuest(MAN0G1):assertPhase(MAN0G1, 5)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertHasQuest(MAN0G1):assertPhase(MAN0G1, 5)
    end)

    it('drives the Man0g1 SEQ_050 drill: six kid emotes -> phase 55', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = MAN0G1, phase = 50 } },
            })
        p.player:seedCharVar('Quest[110006]Prog', 50)

        local function drillActor(name)
            local uniqueId = 'Man0g1_' .. name .. '_Drill'
            return assert(bahamut.test.findActorId(bahamut.zone.GRIDANIA_206, uniqueId),
                'missing production actor: ' .. uniqueId)
        end
        local kidAunillie = drillActor('Aunillie')
        local kidNicollaux = drillActor('Nicollaux')
        local kidSansa = drillActor('Sansa')
        local kidPowle = drillActor('Powle')
        local kidRyd = drillActor('Ryd')
        local kidElyn = drillActor('Elyn')

        local firstFive =
        {
            { actor = kidRyd,       done = 'processEvent142_5' },
            { actor = kidAunillie,  done = 'processEvent142_1' },
            { actor = kidNicollaux, done = 'processEvent142_2' },
            { actor = kidSansa,     done = 'processEvent142_3' },
            { actor = kidPowle,     done = 'processEvent142_4' },
        }
        for _, kid in ipairs(firstFive) do
            p:trigger(kid.actor, 'emoteDefault1', 'emote'):expectSucceeded()
            p:advanceTime(2.5):expectDelegatedEvent(kid.done)
            p.last = p.player:updateEvent(nil, 3)
            p:expectSucceeded():expectEnd()
        end

        p:trigger(kidRyd, 'emoteDefault1', 'emote'):expectSucceeded()
        p:advanceTime(2.5):expectEnd()
        p:assertPhase(MAN0G1, 50)

        p:trigger(kidElyn, 'emoteDefault1', 'emote'):expectSucceeded()
        p:advanceTime(2.5):expectDelegatedEvent('processEvent142_6')
        p.last = p.player:updateEvent(nil, 3)
        p:expectSucceeded():expectDelegatedEvent('processEvent150')
        p.last = p.player:updateEvent(nil, 3)
        p:expectSucceeded()
        p:assertPhase(MAN0G1, 55)
    end)

    -- Each Whispers echo advance warps inside the hook that applies it. The
    -- Echo cast streams from the ENpc state the session holds at that moment,
    -- and a warp that stays in zone 206 gets no zone-in refresh of its own, so
    -- the refresh the advancing hook queues is the only thing that arms the
    -- next trigger and clears the finished actor's marker.
    it('refreshes the Whispers echo ENpc state before each warp', function()
        local ANAIDJAA = bahamut.enpcClass.ANAIDJAA
        local CRP_TRIGGER = bahamut.enpcClass.CRP_ECHO_TRIGGER
        local FYE = bahamut.enpcClass.FYE
        local ORCHARD_EXIT = bahamut.enpcClass.ORCHARD_EXIT_TRIGGER
        local MIOUNNE = bahamut.enpcClass.MIOUNNE
        local NOT_REGISTERED = -1
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                mainSkill = 3,
                level = 8,
                quests = { { id = MAN1G0, phase = 0 } },
                completed = { SUNDERED_SKIES, MAN0G1 },
            })
        p.player:seedCharVar('Quest[110007]Prog', 0)
        local anaidjaaActorId = p.app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Anaidjaa')
        local crpTriggerActorId = p.app:scriptActorId(
            bahamut.zone.GRIDANIA_206, 'Man1g0_Crp_Trig', 'PrivateAreaMasterPast', 6)
        local fyeActorId = p.app:scriptActorId(
            bahamut.zone.GRIDANIA_206, 'Man1g0_Fye_Echo', 'PrivateAreaMasterPast', 7)
        local orchardExitActorId = p.app:scriptActorId(
            bahamut.zone.GRIDANIA_206, 'Man1g0_Orchard_Trig', 'PrivateAreaMasterPast', 8)
        assert(anaidjaaActorId ~= 0 and crpTriggerActorId ~= 0 and fyeActorId ~= 0
            and orchardExitActorId ~= 0,
            'the Whispers echo cast should resolve from the production spawn rows')
        p:assertQuestEnpc(MAN1G0, ANAIDJAA, bahamut.questIcon.MAP)

        p:trigger(anaidjaaActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 5)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateAreaType(6)
        -- A'naidjaa is declared in the Atrium echo as well, so her row
        -- survives the advance; only her map marker comes off with it.
        p:assertQuestEnpc(MAN1G0, ANAIDJAA, bahamut.questIcon.NONE)
        p:assertQuestEnpc(MAN1G0, CRP_TRIGGER, bahamut.questIcon.HIDE)

        p:trigger(crpTriggerActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 10)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateAreaType(7)
        p:assertQuestEnpc(MAN1G0, CRP_TRIGGER, NOT_REGISTERED)
        p:assertQuestEnpc(MAN1G0, FYE, bahamut.questIcon.MAP)

        p:trigger(fyeActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 15)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateAreaType(8)
        p:assertQuestEnpc(MAN1G0, FYE, NOT_REGISTERED)
        p:assertQuestEnpc(MAN1G0, ORCHARD_EXIT, bahamut.questIcon.HIDE)

        p:trigger(orchardExitActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 20)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateAreaType(0)
        p:assertQuestEnpc(MAN1G0, ORCHARD_EXIT, NOT_REGISTERED)
        -- The pearl carries SEQ_020, so Miounne is the only row left and she
        -- holds no marker while the call is pending.
        p:assertQuestEnpc(MAN1G0, MIOUNNE, bahamut.questIcon.NONE)
    end)

    it('walks the Whispers stump leg after leaving Gridania for Central Shroud', function()
        local STUMP_APPROACH = bahamut.enpcClass.STUMP_APPROACH_TRIGGER
        local STUMP_ECHO = bahamut.enpcClass.STUMP_ECHO_TRIGGER
        local OPYLTYL = bahamut.enpcClass.OPYLTYL
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                x = -647.727,
                y = 22.629,
                z = -1097.815,
                rotation = -2.641,
                mainSkill = 3,
                level = 8,
                quests = { { id = MAN1G0, phase = 30 } },
                completed = { SUNDERED_SKIES, MAN0G1 },
            })
        p.player:seedCharVar('Quest[110007]Prog', 30)
        -- The city-to-field seam changes the active zone before the stump.
        assert(p.player:gotoZone(bahamut.zone.CENTRAL_SHROUD))
        p:assertZone(bahamut.zone.CENTRAL_SHROUD)
        local approachActorId = p.app:scriptActorId(bahamut.zone.CENTRAL_SHROUD, 'Man1g0_Stump_Trig')
        local echoActorId = p.app:scriptActorId(
            bahamut.zone.CENTRAL_SHROUD, 'Man1g0_Stump_Echo_Trig', 'PrivateAreaMasterPast', 13)
        assert(approachActorId ~= 0 and echoActorId ~= 0,
            'the stump triggers should resolve from the zone 150 spawn rows')
        assert(p.app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Man1g0_Stump_Trig') == 0,
            'the stump approach trigger must not be keyed to the city zone')
        p:assertQuestEnpc(MAN1G0, STUMP_APPROACH, bahamut.questIcon.HIDE)

        p:trigger(approachActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 35)
        p:assertZone(bahamut.zone.CENTRAL_SHROUD):assertPrivateAreaType(13)
        local echoSpawned = false
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CC and packet.sourceId == echoActorId then
                echoSpawned = true
            end
        end

        assert(echoSpawned, 'the echo trigger must stream in the field private area')
        -- Phase 35 declares both triggers, so the approach row survives the
        -- advance and the echo trigger arms beside it.
        p:assertQuestEnpc(MAN1G0, STUMP_ECHO, bahamut.questIcon.HIDE)
        p:assertQuestEnpc(MAN1G0, STUMP_APPROACH, bahamut.questIcon.HIDE)

        p:trigger(echoActorId, 'pushDefault', 'push')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(MAN1G0, 40)
        p:assertZone(bahamut.zone.CENTRAL_SHROUD):assertPrivateAreaType(0)
        p:assertQuestEnpc(MAN1G0, OPYLTYL, bahamut.questIcon.MAP)
    end)

    -- onStart ends the offer scene before its transition, which is only legal
    -- under the 'coroutineComplete' cause the offer resume carries; the real
    -- offer route proves both against the engine's provenance check.
    it('keeps Beckon\'s turn-in marker on Miounne over a side quest offer', function()
        -- Stands on her spawn row, so the zone-in spawns her.
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = bahamut.zone.GRIDANIA,
                x = 55.940,
                y = 4.000,
                z = -1196.440,
                mainSkill = bahamut.classId.LNC,
                level = 15,
                quests = { { id = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS, phase = 0 } },
            })
        assert(player:login().succeeded)
        player:seedCharVar(
            string.format('Quest[%d]Prog', bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS), 60)
        local result = player:completeZoneIn()
        assert(result.succeeded, result.errorName)

        local miounne = app:scriptActorId(bahamut.zone.GRIDANIA, 'Miounne')
        local icon
        for index = 1, #result.clientSends do
            local packet = result.clientSends[index]
            if packet.opcode == 0x00E3 and packet.sourceId == miounne then
                icon = packet.payload[1]
            end
        end

        assert(icon == bahamut.questGraphic.COMPLETE, 'got ' .. tostring(icon))
    end)

    it('accepts Whispers in the Wood from the production Miounne offer', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA,
                mainSkill = 3,
                level = 8,
                quests = {},
                completed = { SUNDERED_SKIES, MAN0G1 },
            })

        p:trigger(p.app:scriptActorId(bahamut.zone.GRIDANIA, 'Miounne'), 'talkDefault', 'talk')
            :expectSucceeded()
            :expectEventFn('switchEvent')
        -- Select the first offer with the client's (navigation, row) answer.
        p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, 1 })
        p:expectSucceeded()
            :expectDelegatedEvent('processEventMiounneStart')

        p:advanceEvent():expectSucceeded()

        p:assertHasQuest(MAN1G0):assertPhase(MAN1G0, 0)
        p:assertZone(bahamut.zone.GRIDANIA):assertPrivateAreaType(0)
    end)
end)

describe('quest director main() content-group start (Man0g001)', function()
    local function makeSandbox()
        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'coroutine', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local mockQuest = {}
        env.bahamut =
        {
            questPriority =
            {
                FALLBACK = 1,
                ACTIVE = 50,
            },
            zone =
            {
                CENTRAL_SHROUD = 150,
                CENTRAL_SHROUD_166 = 166,
                GRIDANIA = 155,
                GRIDANIA_206 = 206,
            },
            quest =
            {
                mainScenario =
                {
                    SUNDERED_SKIES = 110005,
                },
            },
            enpcClass = setmetatable({}, { __index = function() return 0 end }),
            questIcon = { NONE = 0, MAP = 1, PLATE = 2, HIDE = 3 },
            journalMarker =
            {
                sunderedSkies = setmetatable({}, { __index = function() return 0 end }),
            },
            questText = bahamut.questText,
            displayName = bahamut.displayName,
            messageType = bahamut.messageType,
        }
        -- Quest is a top-level framework global, so its stub sits
        -- directly on env rather than nested under env.bahamut.
        env.Quest =
        {
            new = function(_self, questId, _classPath)
                mockQuest.questId = questId
                return mockQuest
            end,
        }
        mockQuest.addSection = function() end
        -- The declaration helpers a quest file calls at load are borrowed from
        -- the real surface; this sandbox only stands in for the wire calls.
        mockQuest.setFlagAction = Quest.setFlagAction
        mockQuest.transition = Quest.transition
        -- The opening chain's cross-quest handoff closes over the real
        -- globals it needs, so a sandboxed caller reaches the same code.
        mockQuest.beginNextQuest = Quest.beginNextQuest
        mockQuest.progressEvent = function(_self, eventName, ...)
            return
            {
                id = eventName,
                options = { ... },
                _isAction = true,
            }
        end

        return env
    end

    local function loadDirector(path, env)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to loadfile ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        local quest = chunk()
        assert(type(quest) == 'table',
            'director chunk should return a quest table, got ' .. type(quest))
        assert(type(quest.main) == 'function',
            'director should set quest.main to a function, got '
            .. type(quest.main))
        return quest
    end

    local function makeDirector()
        local rec = { calls = {} }
        local playersMarker = { marker = 'players' }
        local zoneMarker = { marker = 'zone' }
        local director = {}

        director.getPlayerMembers = function(self)
            assert(self == director, 'getPlayerMembers should be called on the director')
            table.insert(rec.calls, 'director:getPlayerMembers')
            return playersMarker
        end
        director.getZone = function(self)
            assert(self == director, 'getZone should be called on the director')
            table.insert(rec.calls, 'director:getZone')
            return zoneMarker
        end
        director.startContentGroup = function(self)
            assert(self == director, 'startContentGroup should be called on the director')
            table.insert(rec.calls, 'director:startContentGroup')
        end

        return director, rec, playersMarker, zoneMarker
    end

    local directorPath = 'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua'

    it('calls startContentGroup exactly once on the director passed to main', function()
        local quest = loadDirector(directorPath, makeSandbox())
        local director, rec = makeDirector()
        local contentGroupSentinel = { marker = 'contentGroup' }

        quest.main(director, contentGroupSentinel)

        local startCount = 0
        for _, call in ipairs(rec.calls) do
            if call == 'director:startContentGroup' then
                startCount = startCount + 1
            end
        end

        assert(startCount == 1,
            'main() should call startContentGroup exactly once, got '
            .. startCount)
    end)

    it('reads the director roster and zone before starting the content group', function()
        local quest = loadDirector(directorPath, makeSandbox())
        local director, rec = makeDirector()

        quest.main(director, { marker = 'contentGroup' })

        assert(#rec.calls == 3,
            'main() should record exactly 3 director calls, got ' .. #rec.calls
            .. ' (' .. table.concat(rec.calls, ',') .. ')')
        local seen = {}
        for _, call in ipairs(rec.calls) do
            seen[call] = true
        end

        assert(seen['director:getPlayerMembers'],
            'main() should read getPlayerMembers')
        assert(seen['director:getZone'],
            'main() should read getZone')
        assert(rec.calls[3] == 'director:startContentGroup',
            'main() should start the content group last, got ' .. tostring(rec.calls[3]))
    end)
end)

describe('MSQ opener parity - Gridania (man0g0)', function()
    setup(function()
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/quest_icon.lua')
        dofile('scripts/enum/enpc_class.lua')
        dofile('scripts/enum/journal_marker.lua')
        loadFixtureScript('scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua')
        loadFixtureScript('scripts/quests/main_scenario/Gridania/02_Souls_Gone_Wild.lua')
        loadFixtureScript('scripts/quests/main_scenario/Uldah/01_Flowers_for_All.lua')
    end)

    -- A quest that declares its phases reads flags by name through the handle
    -- surface, so a double that stands in for one carries the same methods.
    local function mkQuest(phase, flags, counters, questId)
        local recorded = {}
        return
        {
            _recorded = recorded,
            questId = questId,
            getPhase = function() return phase end,
            getQuestFlag = function(self, idx) return flags[idx] == true end,
            getFlag = bahamut.handleMethods.quest.getFlag,
            setFlag = bahamut.handleMethods.quest.setFlag,
            getCounter = function(self, idx) return (counters or {})[idx] or 0 end,
            setENpc = function(self, classId, f) recorded[classId] = f end,
        }
    end

    local function gQuest(phase, flags)
        return mkQuest(phase, flags, nil,
            bahamut.quest.mainScenario.SUNDERED_SKIES)
    end

    -- Souls Gone Wild derives every ENpc field from quest.phases and rewinds a
    -- failed escort from the same derivation, so its double records whole wire
    -- tuples and the journal writes the rewind makes.
    local function soulsQuest(phase, flags, counters, transitionResult, npcLsFrom)
        local recorded = {}
        local tuples = {}
        local store = flags or {}
        local owned
        owned =
        {
            _recorded = recorded,
            _tuples = tuples,
            _flags = store,
            questId = bahamut.quest.mainScenario.SOULS_GONE_WILD,
            getPhase = function() return phase end,
            getQuestFlag = function(self, idx) return store[idx] == true end,
            setQuestFlag = function(self, idx, value) store[idx] = value end,
            getFlag = bahamut.handleMethods.quest.getFlag,
            setFlag = bahamut.handleMethods.quest.setFlag,
            getCounter = function(self, idx) return (counters or {})[idx] or 0 end,
            getNpcLsFrom = function() return npcLsFrom or 0 end,
            saveData = function() end,
            updateENpcs = function() end,
            nextPhase = function(self, next) owned._nextPhase = next end,
            transition = function(self, spec)
                owned._transition = spec
                return transitionResult or 'applied'
            end,
            setENpc = function(self, classId, icon, talk, emote, push)
                recorded[classId] = icon
                tuples[classId] = { icon, talk, emote, push }
            end,
        }
        return owned
    end

    -- A phase predicate written in the player form resolves its own owned
    -- quest, so the derivation hooks need an acting player rather than nil.
    local function actingPlayer(activeQuest)
        return
        {
            getQuest = function() return activeQuest end,
            -- These openers move Prog and the journal phase together, so the
            -- seeded phase is the honest answer for a Prog read.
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

    local function invokeStateChange(questDef, activeQuest)
        local previousSetENpc = questDef.setENpc
        questDef.setENpc = activeQuest.setENpc
        local ok, err = pcall(
            questDef.onStateChange, actingPlayer(activeQuest), activeQuest)
        questDef.setENpc = previousSetENpc
        assert(ok, err)
    end

    local G_TALK_TUT = 0 -- OpeningTalkDone (talked Yda)
    local G_MINITUT1 = 1 -- TalkedToPapalymo
    local G_TKEBBE = 2   -- TalkedToTkebbe
    local G_MRKR_YDA = 11000502
    local G_MRKR_PAPALYMO = 11000503
    local G_MRKR_GUILD = 11000504

    -- The opener emits the enum's markers, so these literals are what pins the
    -- enum to the client-locked ids.
    local function assertMarkerEnum()
        local marker = bahamut.journalMarker.sunderedSkies
        assert(marker.YDA == G_MRKR_YDA and marker.PAPALYMO == G_MRKR_PAPALYMO and
            marker.ADVENTURERS_GUILD == G_MRKR_GUILD,
            'the journal marker enum must match the ids Sundered Skies emits')
    end

    local U_ASCILIA1 = 2  -- FLAG_TUTORIAL3_DONE (Ascilia first talk)
    local U_MINITUT1 = 4  -- FLAG_MINITUT_DONE1 (Ascilia talked again)
    local U_MINITUT2 = 8  -- FLAG_MINITUT_DONE2 (Fretful)
    local U_MINITUT3 = 16 -- FLAG_MINITUT_DONE3 (Gil-digging)
    local U_TALK0 = 3     -- FLAG_SEQ010_TALK0 (Yayatoki)
    local U_MRKR_YAYATOKI = bahamut.journalMarker.flowersForAll.YAYATOKI
    local U_MRKR_ASCILIA = bahamut.journalMarker.flowersForAll.ASCILIA
    local U_MRKR_FRETFUL = bahamut.journalMarker.flowersForAll.FRETFUL_FARMHAND
    local U_MRKR_GIL = bahamut.journalMarker.flowersForAll.GIL_DIGGING_MISTRESS
    local U_MRKR_ADVGUILD = bahamut.journalMarker.flowersForAll.ADV_GUILD

    local function routePlayer(zoneId, questId, prog, owned, eventName)
        return
        {
            getZoneId = function() return zoneId end,
            getCharVar = function(_, name)
                return name == string.format('Quest[%d]Prog', questId) and prog or 0
            end,
            hasQuest = function(_, id) return id == questId end,
            getQuest = function(_, id) return id == questId and owned or nil end,
            getEventName = function() return eventName end,
            getEventResult = function() return nil end,
            runEventFunction = function() return true end,
            endEvent = function() end,
        }
    end

    local function routeNpc(actorName)
        return
        {
            actorName = actorName,
            getActorClassId = function() return 0 end,
        }
    end

    local function startRoute(player, npc)
        local selected = bahamut.questDispatch.findActiveRoute(player, npc.actorName)
        assert(selected ~= nil, 'expected an active Quest route for ' .. npc.actorName)
        local trigger = selected.entry.npc.onTrigger
        local action
        if type(trigger) == 'function' then
            action = trigger(player, npc, selected.activeQuest)
        else
            action = bahamut.actionParser.parseActionDef(trigger)
        end

        assert(action and action.id, 'expected a keyed event action for ' .. npc.actorName)
        return action
    end

    it('Gridania journal markers follow the Yda -> Papalymo -> Yda handoff', function()
        assertMarkerEnum()
        local g = Quest.getByQuestId(bahamut.quest.mainScenario.SUNDERED_SKIES)

        local m = markerSet(g, gQuest(0, {}))
        assert(m[G_MRKR_YDA] and not m[G_MRKR_PAPALYMO], 'fresh SEQ_000 should mark Yda only')

        m = markerSet(g, gQuest(0, { [G_TALK_TUT] = true }))
        assert(m[G_MRKR_PAPALYMO] and not m[G_MRKR_YDA], 'after Yda talk, mark Papalymo only')

        m = markerSet(g, gQuest(0, { [G_TALK_TUT] = true, [G_MINITUT1] = true }))
        assert(m[G_MRKR_YDA] and not m[G_MRKR_PAPALYMO], 'after Papalymo, return to Yda')

        m = markerSet(g, gQuest(10, {}))
        assert(m[G_MRKR_GUILD], 'SEQ_010 should mark the Adventurers Guild')
    end)

    it('Gridania SEQ_010 clears the T\'kebbe marker once he is talked to', function()
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon
        local g = Quest.getByQuestId(bahamut.quest.mainScenario.SUNDERED_SKIES)

        local q = gQuest(10, {})
        g.onStateChange(actingPlayer(q), q)
        assert(q._recorded[enpc.TKEBBE] == flag.MAP, 'T\'kebbe marked before talk')

        q = gQuest(10, { [G_TKEBBE] = true })
        g.onStateChange(actingPlayer(q), q)
        assert(q._recorded[enpc.TKEBBE] == flag.NONE, 'T\'kebbe marker cleared after talk')
    end)

    it('opener push-progression triggers carry the QFLAG_PUSH wire flag (HIDE)', function()
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon
        local g = Quest.getByQuestId(bahamut.quest.mainScenario.SUNDERED_SKIES)
        local u = Quest.getByQuestId(bahamut.quest.mainScenario.FLOWERS_FOR_ALL)

        -- SEQ_010 uses wire flag 0x3 for the guild trigger and 0x0 for the blocker.
        local q = gQuest(10, {})
        g.onStateChange(actingPlayer(q), q)
        assert(q._recorded[enpc.PUSH_ADV_GUILD] == flag.HIDE, 'guild-advance trigger uses HIDE')
        assert(q._recorded[enpc.BLOCKER1] == flag.NONE, 'plain blocker stays NONE')

        q = mkQuest(10, {})
        invokeStateChange(u, q)
        assert(q._recorded[enpc.OPENING_EXIT] == flag.HIDE, 'Ul\'dah guild-advance trigger uses HIDE')

        q = mkQuest(0, { [U_ASCILIA1] = true, [U_MINITUT1] = true })
        invokeStateChange(u, q)
        assert(q._recorded[enpc.ULDAH_EXIT_TRIGGER] == flag.NONE, 'exit door dark mid-chain')
        q = mkQuest(0, { [U_ASCILIA1] = true, [U_MINITUT1] = true, [U_MINITUT2] = true, [U_MINITUT3] = true })
        invokeStateChange(u, q)
        assert(q._recorded[enpc.ULDAH_EXIT_TRIGGER] == flag.HIDE, 'exit door hides icon once chain is done')

        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)
        q = soulsQuest(15, {}, { [0] = 0, [1] = 0 })
        invokeStateChange(s, q)
        assert(q._recorded[enpc.CNJ_TRIG] == flag.NONE, 'CNJ trigger dark before Soileine')
        q = soulsQuest(15, {}, { [0] = 0, [1] = 1 })
        invokeStateChange(s, q)
        assert(q._recorded[enpc.CNJ_TRIG] == flag.HIDE, 'CNJ trigger hides icon while armed')
        q = soulsQuest(55, {})
        invokeStateChange(s, q)
        assert(q._recorded[enpc.KIDS_TRIGGER] == flag.HIDE, 'kids trigger uses HIDE')
        q = soulsQuest(60, {})
        invokeStateChange(s, q)
        assert(q._recorded[enpc.GATE_TRIGGER] == flag.HIDE, 'gate trigger uses HIDE')
        q = soulsQuest(70, {})
        invokeStateChange(s, q)
        assert(q._recorded[enpc.STUMP_TRIGGER] == flag.HIDE, 'stump trigger uses HIDE')
        q = soulsQuest(71, {})
        invokeStateChange(s, q)
        assert(q._recorded[enpc.STUMP_EXIT_TRIGGER] == flag.HIDE, 'stump exit trigger uses HIDE')
        q = soulsQuest(72, {})
        invokeStateChange(s, q)
        assert(q._recorded[enpc.BTN_TRIGGER] == flag.HIDE, 'botanist return trigger uses HIDE')
    end)

    -- Souls Gone Wild derives 46 ENpc states from quest.phases, so the wire
    -- tuple (icon, talk, emote, push) is asserted per reachable state rather
    -- than by icon alone.
    it('Souls Gone Wild derives its Seq 15 errand icons from the guild counters', function()
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon
        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)

        local q = soulsQuest(15, {}, { [0] = 0, [1] = 0 })
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.MAP,
            'Hereward is marked while the leatherwork errand is owed')
        assert(q._tuples[enpc.SOILEINE][1] == flag.MAP,
            'Soileine is marked while the conjurer errand is owed')
        assert(q._tuples[enpc.SWETHYNA][1] == flag.NONE,
            'Swethyna stays dark until the conjurer errand reaches its report')
        assert(q._tuples[enpc.MIOUNNE][1] == flag.NONE,
            'Miounne holds no marker while the errands run')

        q = soulsQuest(15, {}, { [0] = 1, [1] = 1 })
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.NONE,
            'leatherwork-first: Hereward is dark once step 0 is done and the conjurer errand has not caught up')
        assert(q._tuples[enpc.SOILEINE][1] == flag.NONE,
            'Soileine goes dark once her errand is stepped')

        q = soulsQuest(15, {}, { [0] = 1, [1] = 2 })
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.NONE,
            'Hereward stays dark before the conjurer errand reaches its report step')
        assert(q._tuples[enpc.SWETHYNA][1] == flag.MAP,
            'Swethyna is marked for the conjurer report')

        q = soulsQuest(15, {}, { [0] = 1, [1] = 3 }, nil, 0)
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.MAP,
            'a character saved at step 1 with the conjurer report done and no pearl keeps the Hereward close marker')

        q = soulsQuest(15, {}, { [0] = 1, [1] = 3 }, nil, 1)
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.NONE,
            'leatherwork-first: a pending errand-close pearl from either side suppresses the marker')

        q = soulsQuest(15, {}, { [0] = 2, [1] = 3 }, nil, 0)
        invokeStateChange(s, q)
        assert(q._tuples[enpc.HEREWARD][1] == flag.NONE,
            'Hereward goes dark for good once both of his talks are consumed')

        -- The conjurer door is a push trigger: it carries HIDE and push only
        -- while it is armed, and never accepts a talk.
        q = soulsQuest(15, {}, { [0] = 0, [1] = 1 })
        invokeStateChange(s, q)
        local armed = q._tuples[enpc.CNJ_TRIG]
        assert(armed[1] == flag.HIDE and armed[2] == false
            and armed[3] == false and armed[4] == true,
            'the armed conjurer door is HIDE, no talk, no emote, push')

        q = soulsQuest(15, {}, { [0] = 0, [1] = 2 })
        invokeStateChange(s, q)
        local idle = q._tuples[enpc.CNJ_TRIG]
        assert(idle[1] == flag.NONE and idle[2] == false
            and idle[3] == false and idle[4] == false,
            'the idle conjurer door drops its icon and its push')
    end)

    it('Souls Gone Wild lights each Seq 50 kid until she has been danced with', function()
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon
        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)

        -- Flag bits 1-6 are the six dance beats, in the journal's kid order.
        local kids =
        {
            { bit = 1, actor = enpc.AUNILLE },
            { bit = 2, actor = enpc.NICOLLAUX },
            { bit = 3, actor = enpc.SANSA },
            { bit = 4, actor = enpc.POWLE },
            { bit = 5, actor = enpc.RYD },
            { bit = 6, actor = enpc.ELYN },
        }

        local q = soulsQuest(50, {})
        invokeStateChange(s, q)
        for _, kid in ipairs(kids) do
            local tuple = q._tuples[kid.actor]
            assert(tuple[1] == flag.MAP and tuple[2] == true
                and tuple[3] == true and tuple[4] == false,
                'an undanced kid is MAP with her emote open (bit '
                .. kid.bit .. ')')
        end

        -- One kid at a time: her own bit clears her marker and her emote, and
        -- leaves every other kid alone.
        for _, danced in ipairs(kids) do
            local flags = {}
            flags[danced.bit] = true
            q = soulsQuest(50, flags)
            invokeStateChange(s, q)
            for _, kid in ipairs(kids) do
                local tuple = q._tuples[kid.actor]
                local expected = kid.bit == danced.bit and flag.NONE or flag.MAP
                assert(tuple[1] == expected,
                    'kid bit ' .. kid.bit .. ' icon after dancing bit '
                    .. danced.bit)
                assert(tuple[3] == (kid.bit ~= danced.bit),
                    'kid bit ' .. kid.bit .. ' emote after dancing bit '
                    .. danced.bit)
            end

            assert(q._tuples[enpc.OPYLTYL][1] == flag.MAP,
                'Opyltyl keeps the drill marker through the dance beats')
            assert(q._tuples[enpc.FUFUCHA][1] == flag.NONE,
                'Fufucha stays dark through the dance beats')
        end
    end)

    it('Souls Gone Wild leaves its deferred guildleve journal field zero', function()
        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)
        local q = soulsQuest(15, {}, { [0] = 1, [1] = 2 })
        local tutorial, leatherworker, conjurer =
            s.getJournalInformation(actingPlayer(q), q)

        assert(tutorial == 0, 'the unsupported guildleve tutorial field stays zero')
        assert(leatherworker == 5 and conjurer == 10,
            'the supported guild errand counters retain their journal values')
    end)

    it('Souls Gone Wild journal markers follow its four marked phases', function()
        local marker = bahamut.journalMarker.soulsGoneWild
        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)

        -- The ids are client-locked, so these literals pin the enum members the
        -- phases declaration names.
        assert(marker.MIOUNNE == 11000601 and marker.KID_TRIGGER == 11000602
            and marker.GATE_TRIGGER == 11000603
            and marker.STUMP_TRIGGER == 11000612,
            'the Souls Gone Wild marker enum must match the ids it emits')

        local function markers(phase)
            local q = soulsQuest(phase, {})
            local out = {}
            for _, id in ipairs({ s.getJournalMarkers(actingPlayer(q), q) }) do
                out[#out + 1] = id
            end

            return out
        end

        for _, phase in ipairs({ 10, 12, 105 }) do
            local out = markers(phase)
            assert(#out == 1 and out[1] == marker.MIOUNNE,
                'phase ' .. phase .. ' should mark Miounne alone')
        end

        assert(markers(55)[1] == marker.KID_TRIGGER, 'phase 55 marks the kids trigger')
        assert(markers(60)[1] == marker.GATE_TRIGGER, 'phase 60 marks White Wolf Gate')
        assert(markers(70)[1] == marker.STUMP_TRIGGER, 'phase 70 marks the Lifemend Stump')
        for _, phase in ipairs({ 0, 5, 15, 40, 50, 65, 71, 72, 75, 80, 100 }) do
            assert(#markers(phase) == 0,
                'phase ' .. phase .. ' should emit no journal marker')
        end
    end)

    it('Souls Gone Wild Seq 65 re-arms White Wolf Gate for an abandoned run', function()
        local s = Quest.getByQuestId(bahamut.quest.mainScenario.SOULS_GONE_WILD)
        local enpc = bahamut.enpcClass
        local flag = bahamut.questIcon

        -- The mid-duty rebuild re-arms the gate push so an abandoned run can
        -- restart a fresh instance, and never moves the journal.
        local q = soulsQuest(65, {})
        invokeStateChange(s, q)
        local tuple = q._tuples[enpc.GATE_TRIGGER]
        assert(tuple ~= nil and tuple[1] == flag.HIDE and tuple[2] == false
            and tuple[3] == false and tuple[4] == true,
            'the mid-duty phase must re-arm the gate push')
        assert(q._transition == nil and q._nextPhase == nil,
            'the mid-duty rebuild must not move the journal')
    end)

    it('Papalymo delegates processEvent000_2 and advances only after Yda\'s talk', function()
        local delegates = {}
        _G.getStaticActor = function() return {} end
        callClientFunction = function(pl, verb, p, q, name)
            delegates[#delegates + 1] = name
        end

        local function drive(startedTalkTut)
            local store = { [0] = startedTalkTut }
            local enpcsRefreshed = false
            local owned =
            {
                questId = 110005,
                getPhase = function() return 0 end,
                getQuestFlag = function(self, idx) return store[idx] == true end,
                setQuestFlag = function(self, idx, v) store[idx] = v end,
                getFlag = bahamut.handleMethods.quest.getFlag,
                setFlag = bahamut.handleMethods.quest.setFlag,
                saveData = function() end,
                updateENpcs = function(self) enpcsRefreshed = true end,
            }
            local player = routePlayer(166, 110005, 0, owned, 'processEvent000_2')
            delegates = {}
            local npc = routeNpc('Papalymo')
            if bahamut.questDispatch.findActiveRoute(player, npc.actorName) ~= nil then
                local action = startRoute(player, npc)
                delegates[1] = action.id
                bahamut.questDispatch.tryRouteEventFinish(
                    player, npc, 'Papalymo', 'processEvent000_2')
            end

            return store, delegates, enpcsRefreshed
        end

        local store, dels, refreshed = drive(true)
        assert(dels[1] == 'processEvent000_2', 'Papalymo must delegate processEvent000_2, got ' .. tostring(dels[1]))
        assert(store[1] == true, 'Papalymo should advance TalkedToPapalymo after Yda\'s talk')
        assert(refreshed == true, 'Papalymo should UpdateENPCs so Yda\'s icon re-lights')

        local store2, dels2, refreshed2 = drive(false)
        assert(dels2[1] == nil, 'Papalymo should not dispatch while Yda\'s talk flag is unset')
        assert(store2[1] ~= true, 'Papalymo must not advance the chain before Yda\'s talk')
        assert(refreshed2 == false, 'Papalymo should not UpdateENPCs before Yda\'s talk')
    end)

    it('Yda\'s second talk after Papalymo advances SUNDERED_SKIES to SEQ_005 before the content warp', function()
        callClientFunction = function() end
        _G.getStaticActor = function() return {} end

        local store = { [0] = true, [1] = true }
        local enpcsRefreshed = false
        local transitionSpec
        local owned =
        {
            questId = 110005,
            getPhase = function() return 0 end,
            getQuestFlag = function(self, idx) return store[idx] == true end,
            setQuestFlag = function(self, idx, v) store[idx] = v end,
            getFlag = bahamut.handleMethods.quest.getFlag,
            setFlag = bahamut.handleMethods.quest.setFlag,
            saveData = function() end,
            clearQuestData = function() end,
            transition = function(self, spec)
                transitionSpec = spec
                return 'applied'
            end,
            updateENpcs = function(self) enpcsRefreshed = true end,
        }
        local zone = { createContentArea = function() return nil end }
        local player = routePlayer(166, 110005, 0, owned, 'processEvent010_1')
        player.getZone = function() return zone end

        local npc = routeNpc('Yda')
        local action = startRoute(player, npc)
        assert(action.id == 'processEvent010_1', 'Yda after Papalymo should delegate processEvent010_1')
        bahamut.questDispatch.tryRouteEventFinish(
            player, npc, 'Yda', 'processEvent010_1')

        assert(transitionSpec and transitionSpec.prog.from == 0
            and transitionSpec.prog.to == 5,
            'Yda should transition Prog 0 -> 5 before the content warp')
        assert(enpcsRefreshed == true, 'Yda should updateENpcs so the stale town markers drain')
    end)

    it('T\'kebbe and Yayatoki record their optional-talk flags', function()
        callClientFunction = function() end
        _G.getStaticActor = function() return {} end

        local tStore = {}
        local tEnpcsRefreshed = false
        local tOwned =
        {
            questId = 110005,
            getPhase = function() return 10 end,
            getQuestFlag = function(self, idx) return tStore[idx] == true end,
            setQuestFlag = function(self, idx, v) tStore[idx] = v end,
            getFlag = bahamut.handleMethods.quest.getFlag,
            setFlag = bahamut.handleMethods.quest.setFlag,
            saveData = function() end,
            updateENpcs = function() tEnpcsRefreshed = true end,
        }
        local tPlayer = routePlayer(155, 110005, 10, tOwned, 'processEvent020_5')
        local tNpc = routeNpc('Tkebbe')
        local tAction = startRoute(tPlayer, tNpc)
        assert(tAction.id == 'processEvent020_5', 'Tkebbe should delegate processEvent020_5')
        bahamut.questDispatch.tryRouteEventFinish(
            tPlayer, tNpc, 'Tkebbe', 'processEvent020_5')
        assert(tStore[G_TKEBBE] == true, 'T\'kebbe should set TalkedToTkebbe')
        assert(tEnpcsRefreshed == true, 'T\'kebbe should refresh the quest ENpc set after the flag flip')

        local yStore = {}
        local yOwned =
        {
            getPhase = function() return 10 end,
            getQuestFlag = function(self, idx) return yStore[idx] == true end,
            setQuestFlag = function(self, idx, v) yStore[idx] = v end,
            saveData = function() end,
            updateENpcs = function() end,
        }
        local yPlayer = routePlayer(175, 110009, 10, yOwned, 'processEvent020_8')
        local yNpc = routeNpc('Yayatoki_MasterPast_3')
        local yAction = startRoute(yPlayer, yNpc)
        assert(yAction.id == 'processEvent020_8',
            'Yayatoki should delegate processEvent020_8')
        bahamut.questDispatch.tryRouteCoroutineComplete(
            yPlayer, yNpc, 'Yayatoki_MasterPast_3', 'processEvent020_8')
        assert(yStore[U_TALK0] == true, 'Yayatoki should set FLAG_SEQ010_TALK0')
    end)

    it('Farrimond, Cecilia, Swethyna, and Lonsygg delegate their SEQ_010 scenes and gate on prog', function()
        local flavorNpcs =
        {
            { name = 'Farrimond', event = 'processEvent020_4' },
            { name = 'Cecilia',   event = 'processEvent020_3' },
            { name = 'Swethyna',  event = 'processEvent020_2' },
            { name = 'Lonsygg',   event = 'processEvent020_6' },
        }

        for _, entry in ipairs(flavorNpcs) do
            local owned = mkQuest(10, {})
            local player = routePlayer(155, 110005, 10, owned, entry.event)
            local npc = routeNpc(entry.name)
            local action = startRoute(player, npc)
            assert(action.id == entry.event,
                entry.name .. ' should delegate ' .. entry.event .. ', got ' .. tostring(action.id))

            local wrongProgPlayer = routePlayer(155, 110005, 0, mkQuest(0, {}), entry.event)
            assert(bahamut.questDispatch.findActiveRoute(wrongProgPlayer, entry.name) == nil,
                entry.name .. ' should not route while SEQ_000 is active')
        end
    end)

    it('Gridania_Blocker1 push delegates processTtrBlkNml001 and warps into the guild yard', function()
        local moved
        local delegatedActor
        local delegates = {}
        local realCallClientFunction = _G.callClientFunction
        local realGetWorldManager = _G.getWorldManager
        local realGetStaticActor = _G.getStaticActor
        local expectedActor = { actorId = 0xA0F00000 + 110005 }
        _G.getStaticActor = function(name)
            assert(name == 'Man0g0')
            return expectedActor
        end
        _G.callClientFunction = function(_pl, verb, _p, _q, name)
            delegatedActor = _q
            delegates[#delegates + 1] = name
        end
        _G.getWorldManager = function()
            return
            {
                movePlayerInZone = function(_self, _pl, x, y, z, rot, spawnType)
                    moved = { x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                end,
            }
        end

        local owned = mkQuest(10, {})
        local player = routePlayer(155, 110005, 10, owned, nil)
        player.getEventType = function() return 2 end
        local npc = routeNpc('Gridania_Blocker1')

        local routed = bahamut.questDispatch.tryRouteEvent(player, npc, 'Gridania_Blocker1')

        _G.callClientFunction = realCallClientFunction
        _G.getWorldManager = realGetWorldManager
        _G.getStaticActor = realGetStaticActor

        assert(routed == true, 'the blocker push should route')
        assert(delegatedActor == expectedActor,
            'the blocker must delegate on the static quest actor')
        assert(delegates[1] == 'processTtrBlkNml001',
            'the blocker push should delegate processTtrBlkNml001, got ' .. tostring(delegates[1]))
        -- No explicit spawn type: an 0x11 sent mid-event parks the client's
        -- warp cascade; the engine default is the clean bounce shape.
        assert(moved and moved.x == 109.966 and moved.y == 7.559
            and moved.z == -1206.117 and moved.rot == -2.792 and moved.spawnType == nil,
            'the blocker push should warp the player to 109.966,7.559,-1206.117,-2.792')
    end)
end)

describe('starter director walkthrough - Sundered_Skies (Gridania, Man0g0)', function()
    local msq_director = bahamut.test.msq.director
    local makeSandbox = msq_director.makeSandbox
    local loadDirector = msq_director.loadDirector
    local drive = msq_director.drive
    local assertSignalSequence = msq_director.assertSignalSequence
    local callsContain = msq_director.callsContain
    local callsMatch = msq_director.callsMatch

    local function installTransition(player, rec, initialPhase)
        rec.phase = initialPhase
        rec.prog = 0
        local owned = player:getQuest()
        owned.transition = function(self, first, second)
            local spec = second or first
            assert(spec.prog.from == rec.prog,
                'transition should read the sandbox Prog store')
            rec.prog = spec.prog.to
            rec.phase = spec.prog.to
            rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
            return 'applied'
        end
        return owned
    end

    describe('Sundered_Skies (Gridania, Man0g0)', function()
        it('DoW branch yields the 5-signal combat chain', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfWar = function() return true end
            installTransition(player, rec, 5)
            local quest = loadDirector(
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive',
                    'playerAttack',
                    'tpOver1000',
                    'weaponskillUsed',
                    'battleComplete',
                }, 'Gridania Sundered_Skies DoW')
        end)

        it('DoM branch teaches active mode before magic', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfMagic = function() return true end
            local owned = installTransition(player, rec, 5)
            local messages = 0
            player.sendGameMessageLocalizedDisplayName = function(_, owner, text, log, sender)
                messages = messages + 1
                assert(owner.questId == owned.questId and text == 89 and log == bahamut.messageType.SAY and
                    sender == bahamut.displayName.YDA, 'the first spell must send Yda text 89')
                assert(#rec.signals == 2, 'Yda must speak after the spellUsed gate')
            end
            local quest = loadDirector(
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive', 'spellUsed', 'battleComplete',
                }, 'Gridania Sundered_Skies DoM')
            assert(callsMatch(rec, 'processTtrBtl001')
                and callsMatch(rec, 'processTtrBtl002'),
                'Conjurer must retain the entry, draw and normal Papalymo target dialogue')
            assert(not callsMatch(rec, 'processTtrBtlMagic001'),
                'the post-draw lesson must not restart the entry cutscene')
            assert(messages == 1, 'Yda must speak once after the first spell')
        end)

        it('DoM completion before the first spell skips Yda and exits', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfMagic = function() return true end
            env.waitForSignalOr = function(first)
                return first == 'playerActive' and 'playerActive' or 'battleComplete'
            end
            player.sendGameMessageLocalizedDisplayName = function()
                error('a finished fight must not send the first-spell message')
            end
            installTransition(player, rec, 5)
            drive(loadDirector(
                    'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env),
                player, director)
            assert(rec.phase == 10, 'allies finishing before a spell must reach the exit phase')
        end)

        it('DoM completion before active mode skips the magic lesson', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfMagic = function() return true end
            env.waitForSignalOr = function() return 'battleComplete' end
            installTransition(player, rec, 5)
            local quest = loadDirector(
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env)
            drive(quest, player, director)
            assert(not callsMatch(rec, 'processTtrBtlMagic001'),
                'a finished fight must not park on an unowned magic lesson')
            assert(rec.phase == 10, 'early completion must reach the normal exit phase')
        end)

        it('DoH branch yields abilityUsed + battleComplete', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfHand = function() return true end
            installTransition(player, rec, 5)
            local quest = loadDirector(
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive', 'abilityUsed', 'battleComplete',
                }, 'Gridania Sundered_Skies DoH')
        end)

        it('DoL branch yields abilityUsed + battleComplete', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfLand = function() return true end
            installTransition(player, rec, 5)
            local quest = loadDirector(
                'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env)
            drive(quest, player, director)
            assertSignalSequence(rec,
                {
                    'playerActive', 'abilityUsed', 'battleComplete',
                }, 'Gridania Sundered_Skies DoL')
        end)

        it('ends with one applied Prog/journal transition, contentFinished, zone-change to 155', function()
            local env, rec, player, director = makeSandbox()
            player.isDiscipleOfWar = function() return true end
            -- Records are keyed by character, so this block reads its own
            -- rather than whatever an earlier one left in the default bucket.
            player.getID = function() return 0x5a1 end
            bahamut.quest.clearCompletions(0x5a1)
            installTransition(player, rec, 5)
            -- The sandbox player has no HP model of its own; this test patches
            -- one on to reach the tutorial's own end-of-duty HP restore.
            local hpSet
            player.getMaxHP = function() return 9999 end
            player.setHP = function(_self, hp) hpSet = hp end
            drive(loadDirector(
                    'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua', env),
                player, director)
            assert(hpSet == 9999,
                'Gridania should restore HP to max at the end of the opening duty')
            assert(callsContain(rec, 'transition:tutorial:complete'),
                'Gridania should apply the tutorial completion transition')
            assert(callsContain(rec, 'contentFinished'),
                'Gridania should call player:getZone():contentFinished()')
            assert(callsMatch(rec,
                    'changeZone:155:PrivateAreaMasterPast'),
                'Gridania should changeZone to zone 155 (PrivateAreaMasterPast)')
            assert(rec.transitionCause == 'coroutineComplete',
                'the tutorial completion should reach the engine with its own resumed-coroutine provenance')
            assert(bahamut.quest.takeCompletion(player) == nil,
                'the transition should spend the record the tutorial armed')
        end)
    end)
end)

describe('starter content instances - Gridania', function()
    dofile('scripts/enum/battle_npc_spawn.lua')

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
            mobMods = {},         -- battle npc id -> { [mod] = val }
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
            actor.setMobMod = function(_self, mod, val)
                rec.mobMods[id] = rec.mobMods[id] or {}
                rec.mobMods[id][mod] = val
            end
            rec.spawns[#rec.spawns + 1] = { id = id, contentArea = contentArea, actor = actor }
            rec.actorsById[id] = actor
            return actor
        end

        local mockContentArea = { runId = 1 }
        mockContentArea.spawnActor = function(_self, classId, name, x, y, z, rot)
            local actor = { actorId = classId, name = name }
            rec.spawnActorCalls[#rec.spawnActorCalls + 1] =
            { classId = classId, name = name, x = x, y = y, z = z, rot = rot }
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
            mobModifier = { NO_LINK = 28 },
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

    describe('Gridania (SimpleContent30010)', function()
        it('spawns the wolf-pack fight, parties the allies, spawns the opening stopper, and does not start the group', function()
            local env, rec, starterPlayer, contentArea, director = makeInstanceSandbox()
            local contentObject = loadContentObject(
                'scripts/instances/quests/Central_Shroud/Sundered_Skies.lua', env)

            contentObject.onCreate(starterPlayer, contentArea, director)

            local spawnIds = {}
            for i, spawn in ipairs(rec.spawns) do spawnIds[i] = spawn.id end

            assert(#spawnIds == 5
                and spawnIds[1] == 166003 and spawnIds[2] == 166004
                and spawnIds[3] == 166000 and spawnIds[4] == 166001 and spawnIds[5] == 166002,
                'Gridania should spawn its zone-qualified Yda, Papalymo, then mob1..3 rows'
                .. ' in that order, got ' .. table.concat(spawnIds, ','))

            assert(#rec.partyAdds == 2
                and rec.partyAdds[1] == rec.actorsById[166004].actorId
                and rec.partyAdds[2] == rec.actorsById[166003].actorId,
                'Gridania should party-add Papalymo then Yda')

            assert(#rec.setMods == 1
                and rec.setMods[1].mod == 114 and rec.setMods[1].val == 1,
                'Gridania should set MINIMUM_HP_LOCK to 1')

            assert(#rec.storyAllies == 2,
                'both story allies should get the shared ally stat rules, got ' .. #rec.storyAllies)

            assert(#rec.spawnActorCalls == 1, 'Gridania should spawnActor exactly once')
            local stopper = rec.spawnActorCalls[1]
            assert(stopper.classId == 1090384 and stopper.name == 'Opening_Stoper'
                and stopper.x == 356.090 and stopper.y == 3.740
                and stopper.z == -701.620 and stopper.rot == -1.410,
                'Gridania should spawnActor the openingstoper at 356.09,3.74,-701.62,-1.41')

            local expectedDirectorAdds =
            {
                starterPlayer,
                director,
                rec.actorsById[166004],
                rec.actorsById[166003],
                rec.actorsById[166000],
                rec.actorsById[166001],
                rec.actorsById[166002],
            }
            assert(#rec.directorAdds == #expectedDirectorAdds,
                'Gridania director roster should have ' .. #expectedDirectorAdds
                .. ' members, got ' .. #rec.directorAdds)
            for i, expected in ipairs(expectedDirectorAdds) do
                assert(rec.directorAdds[i] == expected,
                    'Gridania director roster member #' .. i .. ' mismatch')
            end

            assert(rec.startContentGroupCalls == 0,
                'Gridania onCreate ships startContentGroup commented out')
        end)
    end)

    describe('quest-script content-area handoff', function()
        setup(function()
            dofile('scripts/globals/events.lua')
            dofile('scripts/enum/quest.lua')
        end)

        it('Gridania talk-gate creates man0g01/SimpleContent30010 and warps to 362.409,4.000,-703.817,1.542:16', function()
            -- Load through this test's environment so the engine-global stubs
            -- below are visible to the quest callback.
            local path = 'scripts/quests/main_scenario/Gridania/01_Sundered_Skies.lua'
            bahamut._currentLoadingFile = path
            bahamut.questDispatch.clearFromSource(path)
            bahamut.quest.clearFromSource(path)
            bahamut.director.clearFromSource(path)
            local quest = dofile(path)
            bahamut._currentLoadingFile = nil
            local warp = nil
            getWorldManager = function()
                return
                {
                    changeZoneContent = function(_self, _player, _area, x, y, z, rot, spawnType)
                        warp = { x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                    end,
                }
            end

            local createArgs, director = nil, { startDirector = function() end }
            local contentArea = { getContentDirector = function() return director end }
            local zone =
            {
                createContentArea = function(_self, _player, basePath, contentArg, contentName, resultDirectorPath)
                    createArgs =
                    {
                        basePath = basePath,
                        contentArg = contentArg,
                        contentName = contentName,
                        directorPath = resultDirectorPath,
                    }
                    return contentArea
                end,
            }
            local questMock =
            {
                clearQuestData = function() end,
                updateENpcs = function() end,
                getPhase = function() return 0 end,
                getQuestFlag = function() return true end,
                transition = function(_self, spec)
                    assert(spec.prog.from == 0, 'handoff fixture starts at Prog 0')
                    return 'applied'
                end,
            }
            local player =
            {
                _charVars = {},
                endEvent = function() end,
                getQuest = function(self) return questMock end,
                getCharVar = function(self, name) return self._charVars[name] or 0 end,
                setCharVar = function(self, name, value) self._charVars[name] = value end,
                getZone = function() return zone end,
                kickEvent = function() end,
                setLoginDirector = function() end,
                changeState = function() end,
            }
            local npc = { getActorClassId = function() return bahamut.enpcClass.YDA end }

            local completion
            for _, section in ipairs(quest.sections or {}) do
                local zone = section[bahamut.zone.CENTRAL_SHROUD_166]
                local route = zone and zone.Yda
                local onFinish = route and (route.onFinish or zone.onFinish)
                local callback = onFinish and onFinish.processEvent010_1
                if callback then
                    completion = callback
                    break
                end
            end

            assert(completion ~= nil,
                'Gridania Yda route should own processEvent010_1 completion')
            -- Dispatch records the provenance around a completion handler, so a
            -- direct call stands the same record up before invoking one.
            local previous = bahamut.quest.beginCompletion(player,
                { activeQuest = questMock, cause = 'eventFinish' })
            completion(player, npc, questMock, 'processEvent010_1', 'eventFinish')
            bahamut.quest.endCompletion(player, previous)

            assert(createArgs ~= nil, 'Gridania should call createContentArea')
            assert(createArgs.basePath == '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
                and createArgs.contentArg == 'man0g01'
                and createArgs.contentName == 'SimpleContent30010'
                and createArgs.directorPath == 'Quest/QuestDirectorMan0g001',
                'Gridania createContentArea args should be man0g01/SimpleContent30010/QuestDirectorMan0g001')

            assert(warp ~= nil, 'Gridania should call changeZoneContent')
            assert(warp.x == 362.409 and warp.y == 4.000 and warp.z == -703.817
                and warp.rot == 1.542 and warp.spawnType == 16,
                'Gridania entry position should be 362.409,4.000,-703.817,1.542 with spawnType 16')
        end)
    end)
end)

describe('MSQ chain-quest dispatched beats - Gridania (man0g1)', function()
    local msq_entity = bahamut.test.msq.entity
    local makeSandbox = msq_entity.makeSandbox
    local loadEntity = msq_entity.loadEntity
    local drive = msq_entity.drive
    local callsMatch = msq_entity.callsMatch

    local CHAIN =
    {
        {
            path = 'scripts/quests/main_scenario/Gridania/02_Souls_Gone_Wild.lua',
            escortPhase = 65, -- SEQ_065: the live escort duty
            failPhase = 60,   -- SEQ_060: escortFail reset + eject
            advance = 'nextPhase:70',
        },
    }

    for _, c in ipairs(CHAIN) do
        it(c.path .. ' fires onEventStarted and its advance sticks', function()
            local env, rec, player, actor = makeSandbox()
            rec.phase = c.escortPhase
            rec.prog = c.escortPhase
            local owned = player:getQuest()
            owned.transition = function(self, first, second)
                local spec = second or first
                assert(spec.prog.from == rec.prog,
                    'escort transition should require the live escort Prog')
                rec.prog = spec.prog.to
                rec.phase = spec.prog.to
                rec.calls[#rec.calls + 1] = 'transition:' .. tostring(spec.milestone)
                return 'applied'
            end
            drive(loadEntity(c.path, env), player, actor)
            assert(callsMatch(rec, 'transition:escort:complete'),
                'beat should record the escort transition; calls: '
                .. table.concat(rec.calls, ','))
        end)

        it(c.path .. ' onEventStarted no-ops a stale escortComplete after a failed run', function()
            local env, rec, player, actor = makeSandbox()
            rec.phase = c.failPhase
            rec.prog = c.failPhase
            drive(loadEntity(c.path, env), player, actor)
            assert(not callsMatch(rec, c.advance),
                'a resume outside the escort phase must not advance; calls: '
                .. table.concat(rec.calls, ','))
            assert(not callsMatch(rec, 'changeZone'),
                'a resume outside the escort phase must not change zone; calls: '
                .. table.concat(rec.calls, ','))
        end)
    end

    it('Gridania partial guild progress selects linkshell pack 2', function()
        local env, rec, player = makeSandbox()
        rec.phase = 15
        rec.prog = 15
        rec.counters = { [0] = 1, [1] = 0 }
        local quest = loadEntity(
            'scripts/quests/main_scenario/Gridania/02_Souls_Gone_Wild.lua', env)

        quest.onNpcLS(player, quest, 1, 1)

        assert(callsMatch(rec, 'sendGameMessageLocalizedDisplayName:' ..
                bahamut.questText.soulsGoneWild.PURIFICATION_RITE_DIRECTIONS),
            'partial SEQ_015 progress should narrate pack 2; calls: '
            .. table.concat(rec.calls, ','))
        assert(callsMatch(rec, 'readNpcLsMsg'),
            'the first line of pack 2 should leave more lines pending')
        assert(callsMatch(rec, 'endEvent'),
            'the linkshell click should close its event')
    end)
end)

describe('MSQ chain quest entities - Gridania', function()
    setup(function()
        dofile('scripts/enum/quest.lua')
    end)

    local CHAIN =
    {
        {
            path = 'scripts/quests/main_scenario/Gridania/02_Souls_Gone_Wild.lua',
            name = 'SOULS_GONE_WILD',
            director = 'Quest/QuestDirectorMan0g101',
            contentArea = 'escort',
        },
        {
            path = 'scripts/quests/main_scenario/Gridania/03_Whispers_in_the_Wood.lua',
            name = 'WHISPERS_IN_THE_WOOD',
        },
        {
            path = 'scripts/quests/main_scenario/Gridania/04_Beckon_of_the_Elementals.lua',
            name = 'BECKON_OF_THE_ELEMENTALS',
            director = 'Quest/QuestDirectorMan2g001',
            contentArea = 'spiritOfTheWood',
        },
    }

    for _, c in ipairs(CHAIN) do
        it(c.path .. ' registers and exposes its sequence constants', function()
            local id = bahamut.quest._byName[c.name]
            assert(id ~= nil,
                'enum bahamut.quest.' .. c.name .. ' should be defined')

            local quest = loadFixtureScript(c.path)
            assert(quest.questId == id,
                'entity questId should be ' .. tostring(id)
                .. ', got ' .. tostring(quest.questId))
            assert(rawequal(Quest.getByQuestId(id), quest),
                'entity should register under getByQuestId(' .. tostring(id) .. ')')
            assert(quest.directorClassPath == c.director,
                'directorClassPath should be ' .. tostring(c.director)
                .. ', got ' .. tostring(quest.directorClassPath))
            -- The content-area declaration rides the same definition object
            -- the fixture loads beside the quest file, so only a
            -- director-backed leg carries one, under its own name.
            if c.contentArea ~= nil then
                assert(quest.contentAreas ~= nil
                    and quest.contentAreas[c.contentArea] ~= nil,
                    'the leg should declare the ' .. c.contentArea
                    .. ' content area on the quest')
            end

            assert(type(rawget(quest, 'phases')) == 'table',
                c.path .. ' should declare its per-phase ENpc and marker table')
        end)
    end
end)

describe('MSQ opener -> chain quest hand-off - Gridania', function()
    it('Gridania exit replaces Sundered Skies (110005) with Man0g1 (110006)', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 155,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = 110005, phase = 10 } },
            })
        p.player:seedCharVar('Quest[110005]Prog', 10)
        p:trigger(0xA0FC0001, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent100')
        p:assertNoQuest(110005):assertHasQuest(110006)
        p:assertZone(155):assertPrivateAreaType(1)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(155):assertPrivateAreaType(2)
    end)
end)

describe('Man0g1 escort content walkthrough', function()
    local MAN0G1 = bahamut.quest.mainScenario.SOULS_GONE_WILD
    local SEQ_ESCORT = 65
    local SEQ_STUMP = 70

    it('completes the escort on escortComplete: SEQ_065 -> SEQ_070 in zone 150', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 150,
                quests = { { id = MAN0G1, phase = SEQ_ESCORT } },
            })
        local directorId = p:seedDirector('Quest/QuestDirectorMan0g101')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan0g101')
        p.player:seedCharVar('Quest[110006]Prog', SEQ_ESCORT)

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        p:assertWaitSignal('escortComplete')

        p:tickContentUpdate():tickContentUpdate():tickContentUpdate()
        p:assertWaitSignal('escortComplete')
        p:assertPhase(MAN0G1, SEQ_ESCORT)

        p:driveSignal('escortComplete')         -- resume signal -> wait(2) park
        p:advanceTime(2.0)                      -- resume wait(2) -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> processEvent180 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent180')
        p.player:updateEvent(directorId, 5) -- resume delegate -> nextPhase(70) + warp

        p:assertPhase(MAN0G1, SEQ_STUMP)
        p:assertZone(150):assertPrivateAreaType(0)
    end)
end)

describe('SimpleContentMan0g101 escort onUpdate contract', function()
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/Central_Shroud/Souls_Gone_Wild.lua'

    local SPAWN_BASE = 20000
    local POWLE_ID = SPAWN_BASE + 150000
    local SANSA_ID = SPAWN_BASE + 150001
    local RING_ID = SPAWN_BASE + 150008
    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry, engage target, warp recipient
    -- Hook and roster objects share an actor id but expose different methods.
    local HOOK_ID = PLAYER_ID
    local MOB_BASE = 50000
    local WORLD_MASTER_ID = 1000
    local QUEST_ACTOR_ID = 2700193206

    local RUN_STEP = 6.8
    local SEQ_060 = 60
    local ESCORT_LIMIT_MINUTES = 30
    local TEXT_PROTECT = bahamut.gameMessage.PROTECT_FROM_HARM
    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY

    local ARRIVAL_GOAL = { x = -756.770, y = 22.770, z = -1092.330 }

    local function approx(a, b, eps)
        return math.abs(a - b) <= (eps or 0.001)
    end

    -- Roster actors intentionally omit hook-only methods.
    local function makeActor(id, x, y, z)
        local a =
        {
            actorId = id,
            positionX = x or 0,
            positionY = y or 0,
            positionZ = z or 0,
            moves = {},
            markerRefreshes = 0,
            _engaged = false,
            _hp = 100,
            _maxHp = 100,
        }
        a.moveTo = function(self, tx, ty, tz, rot, state)
            self.moves[#self.moves + 1] =
            { x = tx, y = ty, z = tz, rot = rot, state = state }
            self.positionX, self.positionY, self.positionZ = tx, ty, tz
        end
        a.refreshMapMarker = function(self) self.markerRefreshes = self.markerRefreshes + 1 end
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp) self._hp = hp end
        a.setMod = function(_self, _mod, _val) end
        a.engage = function(_self, _target) end
        return a
    end

    local function makeHookPlayer(id)
        local h = { actorId = id }
        h.setMod = function(_self, _mod, _val) end
        return h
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

    local function isMsg(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isPhase(phase)
        return function(o)
            return o.tag == 'setphase' and o.phase == phase
                and o.questActorId == QUEST_ACTOR_ID
        end
    end
    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isDialogue(textId)
        return function(o)
            return o.tag == 'msg' and o.owner == QUEST_ACTOR_ID and o.id == textId
        end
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
            return { actorId = SPAWN_BASE + bnpcId }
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
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            questText = bahamut.questText,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            modifier = { MINIMUM_HP_LOCK = 114 },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    {
                        tag = 'engage',
                        actor = actor and actor.actorId,
                        target = target and target.actorId,
                    }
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

        local hookPlayer = makeHookPlayer(HOOK_ID)
        local director =
        {
            addMember = function(_self, member)
                rec.directorAdds[#rec.directorAdds + 1] = member
            end,
        }

        -- onCreate seeds actor ids without adding recorded operations.
        content.onCreate(hookPlayer, area, director)

        local player = makeActor(PLAYER_ID, 0, 0, 0)
        local powle = makeActor(POWLE_ID, 0, 0, 0)
        local sansa = makeActor(SANSA_ID, 0, 0, 0)
        local ring = makeActor(RING_ID, 0, 0, 0)

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            powle = powle,
            sansa = sansa,
            ring = ring,
        }
        w.setScene = function(playerPos, kidsPos, mobs, allies)
            player.positionX, player.positionY, player.positionZ =
                playerPos.x, playerPos.y, playerPos.z
            powle.positionX, powle.positionY, powle.positionZ =
                kidsPos.x, kidsPos.y, kidsPos.z
            sansa.positionX, sansa.positionY, sansa.positionZ =
                kidsPos.x, kidsPos.y, kidsPos.z
            ring.positionX, ring.positionY, ring.positionZ =
                kidsPos.x, kidsPos.y, kidsPos.z
            area._players = { player }
            area._mobs = mobs or {}
            area._allies = allies or { powle, sansa, ring }
        end
        w.tick = function() content.onUpdate(hookPlayer, area) end
        return w
    end

    it('onCreate spawns Powle, Sansa, six biters, and the ring, then rosters them', function()
        local w = makeWorld()
        local expectedSpawnIds =
        {
            150000,
            150001,
            150002,
            150003,
            150004,
            150005,
            150006,
            150007,
            150008,
        }
        assert(#w.rec.spawnIds == #expectedSpawnIds,
            'onCreate should spawnBattleNpcById exactly ' .. #expectedSpawnIds
            .. ' times, got ' .. #w.rec.spawnIds)
        for i, expected in ipairs(expectedSpawnIds) do
            assert(w.rec.spawnIds[i] == expected,
                'spawn #' .. i .. ' should be bnpcId ' .. expected
                .. ', got ' .. tostring(w.rec.spawnIds[i]))
        end

        assert(#w.rec.directorAdds == 11,
            'onCreate should director:addMember exactly 11 times, got '
            .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')
        assert(w.rec.directorAdds[3].actorId == POWLE_ID, 'member 3 should be Powle')
        assert(w.rec.directorAdds[4].actorId == SANSA_ID, 'member 4 should be Sansa')
        assert(w.rec.directorAdds[5].actorId == RING_ID, 'member 5 should be the ring')
        for i = 1, 6 do
            assert(w.rec.directorAdds[5 + i].actorId == SPAWN_BASE + 150001 + i,
                'member ' .. (5 + i) .. ' should be mob bnpcId ' .. (150001 + i))
        end
    end)

    it('opens with the protect/bound/time banners then the duty dialogue', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz }, {}, nil)
        w.tick()
        local iProtect = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.id == TEXT_PROTECT
        end)
        local iBound = opIndex(w.rec, isMsg(TEXT_BOUND))
        local iTime = opIndex(w.rec, function(o)
            return o.tag == 'msg' and o.id == TEXT_TIME and o.param == ESCORT_LIMIT_MINUTES
        end)
        local iDuty = opIndex(w.rec, isDialogue(bahamut.questText.soulsGoneWild.DUTY_START))
        assert(iProtect and iBound and iTime and iDuty,
            'all four first-sighting sends should fire on the first tick')
        assert(iProtect < iBound and iBound < iTime and iTime < iDuty,
            'banner order must be 51005 -> 50011 -> 25018(30) -> dutyStart dialogue')
        -- Text 51005 resolves Powle's name from his actor id.
        assert(w.rec.ops[iProtect].param == POWLE_ID,
            '51005 must carry Powle actorId, got '
            .. tostring(w.rec.ops[iProtect].param))
    end)

    it('steps Powle toward the player when beyond the lead distance', function()
        local w = makeWorld()
        local px, py, pz = 50, 10, 50
        w.setScene({ x = px, y = py, z = pz }, { x = px - 20, y = py, z = pz }, {}, nil)
        local sx, sz = w.powle.positionX, w.powle.positionZ
        w.tick()
        assert(#w.powle.moves == 1,
            'Powle should record exactly one follow moveTo, got ' .. #w.powle.moves)
        local mv = w.powle.moves[1]
        assert(mv.state == 2, 'the follow moveTo must run (moveState 2), got ' .. tostring(mv.state))
        local stepLen = math.sqrt((mv.x - sx) ^ 2 + (mv.z - sz) ^ 2)
        assert(approx(stepLen, RUN_STEP, 0.05),
            'the step should be one RUN_STEP (6.8), got ' .. stepLen)
        assert(approx(mv.y, py, 0.001), 'the step Y should track the player ground Y')
        local dBefore = math.sqrt((px - sx) ^ 2 + (pz - sz) ^ 2)
        local dAfter = math.sqrt((px - mv.x) ^ 2 + (pz - mv.z) ^ 2)
        assert(dAfter < dBefore, 'the step should move Powle closer to the player')
    end)

    it('moves the ring to the commanded step and refreshes its marker once', function()
        local w = makeWorld()
        local px, py, pz = 50, 10, 50
        w.setScene({ x = px, y = py, z = pz }, { x = px - 20, y = py, z = pz }, {}, nil)
        w.tick()
        w.player.positionX = w.powle.positionX + 20
        local powleMoves, ringMoves, refreshes = #w.powle.moves, #w.ring.moves, w.ring.markerRefreshes
        w.tick()
        assert(#w.powle.moves == powleMoves + 1, 'Powle takes one follow step')
        assert(#w.ring.moves == ringMoves + 1, 'the ring moves once on the walking tick')
        assert(w.ring.markerRefreshes == refreshes + 1, 'the marker is refreshed once per ring move')
        local step = w.powle.moves[#w.powle.moves]
        local ringStep = w.ring.moves[#w.ring.moves]
        assert(approx(ringStep.x, step.x) and approx(ringStep.z, step.z),
            'the ring must go to the commanded position, not the previous one')
    end)

    it('engages a biter within 18.0 onto the player', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        local inBiter = makeActor(MOB_BASE + 1, px + 10, py, pz) -- within ENGAGE_RADIUS
        local farBiter = makeActor(MOB_BASE + 2, px + 300, py, pz)
        w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz },
            { inBiter, farBiter }, nil)
        w.tick()
        assert(opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == inBiter.actorId
        end) == 1, 'the in-range biter should engage exactly once')
        assert(opCount(w.rec, function(o)
            return o.tag == 'engage' and o.actor == farBiter.actorId
        end) == 0, 'the far biter must not engage')
        local pull = opIndex(w.rec, function(o)
            return o.tag == 'engage' and o.actor == inBiter.actorId
        end)
        assert(w.rec.ops[pull].target == PLAYER_ID,
            'the ambush biter should pull onto the player, target='
            .. tostring(w.rec.ops[pull].target))
    end)

    local KID_DEATH_CASES =
    {
        { label = 'Powle', survivor = function(w) return { w.sansa, w.ring } end },
        { label = 'Sansa', survivor = function(w) return { w.powle, w.ring } end },
    }
    for _, case in ipairs(KID_DEATH_CASES) do
        it('fails when ' .. case.label .. ' drops from the ally roster after being seen', function()
            local w = makeWorld()
            local px, py, pz = 100, 10, 100
            w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz }, {}, nil)
            w.tick() -- tick 1: both kids present -> the sawKids latch arms.
            w.area._allies = case.survivor(w)
            w.tick()
            local iPhase = opIndex(w.rec, isPhase(SEQ_060))
            local iUnbound = opIndex(w.rec, isMsg(TEXT_UNBOUND))
            local iFin = opIndex(w.rec, isTag('contentFinished'))
            local iWarp = opIndex(w.rec, isTag('warp'))
            assert(iPhase and iUnbound and iFin and iWarp,
                case.label .. ' death should run the full fail flow')
            assert(iPhase < iUnbound and iUnbound < iFin and iFin < iWarp,
                'the death fail order must be setQuestPhase(60) -> 50012 -> contentFinished -> warpToPublicArea')
            assert(opCount(w.rec, isTag('warp')) == 1, 'the fail warp fires once')
            assert(opCount(w.rec, isTag('signal')) == 0,
                'the death fail path must NOT send escortComplete')
        end)
    end

    it('fails to SEQ_060 with no signal when the escort timer expires', function()
        local w = makeWorld()
        local px, py, pz = 100, 10, 100
        w.setScene({ x = px, y = py, z = pz }, { x = px + 3, y = py, z = pz }, {}, nil)
        for _ = 1, ESCORT_LIMIT_MINUTES * 60 + 5 do w.tick() end

        assert(opCount(w.rec, isTag('warp')) == 1,
            'the fail warp should fire exactly once (state.done latches), got '
            .. opCount(w.rec, isTag('warp')))
        local iPhase = opIndex(w.rec, isPhase(SEQ_060))
        local iUnbound = opIndex(w.rec, isMsg(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iWarp = opIndex(w.rec, isTag('warp'))
        assert(iPhase and iUnbound and iFin and iWarp,
            'the timer-fail flow should record setQuestPhase, 50012, contentFinished, warp')
        assert(iPhase < iUnbound and iUnbound < iFin and iFin < iWarp,
            'fail order must be setQuestPhase(60) -> 50012 -> contentFinished -> warpToPublicArea')
        assert(opCount(w.rec, isTag('signal')) == 0,
            'the timer fail path must NOT send escortComplete')
    end)

    it('signals escortComplete exactly once on arrival with the kids in tow', function()
        local w = makeWorld()
        local g = ARRIVAL_GOAL
        w.setScene({ x = g.x, y = g.y, z = g.z }, { x = g.x, y = g.y, z = g.z - 2 }, {}, nil)
        for _ = 1, 3 do w.tick() end

        assert(opCount(w.rec, isTag('signal')) == 1,
            'escortComplete should fire exactly once across repeated post-arrival ticks')
        local sig = opIndex(w.rec, isTag('signal'))
        assert(w.rec.ops[sig].name == 'escortComplete',
            'the signal name should be escortComplete')
        assert(opCount(w.rec, isDialogue(bahamut.questText.soulsGoneWild.ARRIVAL_THANKS)) == 1,
            'the Powle arrival dialogue should fire exactly once')
        assert(opCount(w.rec, isDialogue(bahamut.questText.soulsGoneWild.STUMP_IN_SIGHT)) == 1,
            'the Sansa arrival dialogue should fire exactly once')
    end)
end)

describe('Man2g0 fight content walkthrough', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    local MAN2G0 = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS
    local function contentNpcActorId(zoneId, battleNpcId)
        return 1073741824 + (zoneId * 524288) + 0x40000 + (battleNpcId % 1000)
    end
    local SEQ_DUTY = 4
    local SEQ_AFTERMATH = 5

    -- An event update never rewrites the session's current event owner, name
    -- or type (src/map/session/session_handlers_event.cpp, ApplyEventUpdate), so the parked
    -- delegate resumes on the director's own event while this int32 payload
    -- carries the client's menu answer back into callClientFunction. The byte
    -- layout is the one scripts/tests/helpers/walkthrough.lua encodes.
    local LUA_PARAM_INT32 = 0x00
    local function int32Params(value)
        return
        {
            LUA_PARAM_INT32,
            math.floor(value / 0x1000000) % 0x100,
            math.floor(value / 0x10000) % 0x100,
            math.floor(value / 0x100) % 0x100,
            value % 0x100,
        }
    end

    it('answers a ward request, then completes on spiritOfTheWoodDefeated: SEQ_004 -> SEQ_005', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 153,
                quests = { { id = MAN2G0, phase = SEQ_DUTY } },
            })
        local directorId = p:seedDirector('Quest/QuestDirectorMan2g001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')
        p:seedContentArea(directorId, 'SimpleContentMan2g001')
        p.player:seedCharVar('Quest[110008]Prog', SEQ_DUTY)

        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectDelegatedEvent('questBaseRewardSeting')
        p.player:updateEvent(directorId, 5) -- answer the veil delegate -> endEvent + signal park
        p:assertWaitSignal('wardRequest')
        p:assertPhase(MAN2G0, SEQ_DUTY)

        -- The ward menu rides the same director waiter, but the menu's `ask`
        -- lives on the NPC classes, so the waiter kicks the notice on the
        -- O-App-Pesi ally the duty recorded and the delegate runs with him as
        -- the event owner. The engine resumes a parked kick on the session
        -- actor alone, so this trigger cannot tell which actor was kicked,
        -- and dispatch_gridania.lua guards the kick target instead.
        -- seedContentArea builds the roster without running onCreate (the
        -- fight contract spec covers that write), so the walkthrough seeds
        -- the O-App-Pesi content actor id itself: zone 153, spawn slot 153007.
        local wardNpcId = contentNpcActorId(153, bahamut.battleNpcSpawn.WEST_SHROUD.O_APP_PESI_1)
        p.player:seedCharVar('Quest[' .. MAN2G0 .. ']WardNpc', wardNpcId)
        p:driveSignal('wardRequest')           -- resume signal -> kick park
        p:trigger(wardNpcId, 'noticeEvent', 5) -- resume kick -> processEventTrial001 park
            :expectSucceeded()
            :expectDelegatedEvent('processEventTrial001')
        p.last = p.player:updateEvent(wardNpcId, 5, int32Params(2))
        p:expectSucceeded():expectDelegatedEvent('processEventTrial002')
        p.player:updateEvent(wardNpcId, 5) -- resume Trial002 -> WardAnswer + endEvent + re-park
        p:assertWaitSignal('wardRequest')
        p:assertPhase(MAN2G0, SEQ_DUTY)

        p:driveSignal('spiritOfTheWoodDefeated') -- resume signal -> wait(2) park
        p:assertWaitTime(2)
        p:advanceTime(2.0)                       -- resume wait(2) -> kick park
        p:trigger(directorId, 'noticeEvent', 5)  -- resume kick -> processEvent010 park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent010')
        p.player:updateEvent(directorId, 5) -- resume delegate -> ranging:aftermath + eject

        p:assertPhase(MAN2G0, SEQ_AFTERMATH)
        p:assertZone(206):assertPrivateAreaType(0)
    end)
end)

describe('SimpleContentMan2g001 fight onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/status_effect.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/West_Shroud/Beckon_of_the_Elementals.lua'

    local SPAWN_BASE = 20000
    -- Zone 153 mob_spawn_locations rows (data/enums/battle_npc_spawn.yaml).
    local GRINNAUX_BNPC_ID = 153000
    local HANDELOUP_BNPC_ID = 153001
    local TKEBBE_BNPC_ID = 153002
    local SPIRIT_BNPC_ID = 153003
    local GRINNAUX_RESERVE_BNPC_ID = 153004
    local HANDELOUP_RESERVE_BNPC_ID = 153005
    local TKEBBE_RESERVE_BNPC_ID = 153006
    local OAPPPESI_BNPC_ID = 153007
    local GRINNAUX_ID = SPAWN_BASE + GRINNAUX_BNPC_ID
    local HANDELOUP_ID = SPAWN_BASE + HANDELOUP_BNPC_ID
    local TKEBBE_ID = SPAWN_BASE + TKEBBE_BNPC_ID
    local SPIRIT_ID = SPAWN_BASE + SPIRIT_BNPC_ID
    local OAPPPESI_ID = SPAWN_BASE + OAPPPESI_BNPC_ID
    local PLAYER_ID = 40001 -- roster player: area:getPlayers() entry, message, exp and ward-approach subject
    -- Hook and roster objects share an actor id but expose different methods
    -- (SimpleContentMan2l001 duel precedent in limsa_lominsa.lua).
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local OWNER_NAME = 'Wandering Adventurer'
    local MAN2G0 = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS
    local QUEST_ACTOR_ID = bahamut.actorId.QUEST_MASK + MAN2G0

    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENGAGED = bahamut.gameMessage.MOB_ENGAGED
    local TEXT_DEFEATED = bahamut.gameMessage.MOB_DEFEATED
    local TEXT_WIPE = bahamut.gameMessage.M51_PARTY_DEFEATED_DUTY_WILL_NOW
    local TEXT_ASPECT = bahamut.questText.beckonOfTheElementals.ELEMENTALS_ASPECT_HAS_CHANGED

    local DUTY_LIMIT_S = 30 * 60
    local AFTER_WIN_GRACE_S = 15 * 60
    local FIRST_ASPECT_S = 25
    local ASPECT_INTERVAL_S = 32
    local STRIKE_INTERVAL_S = 8
    local STRIKE_DAMAGE = 120
    local PLAYER_STRIKE_DAMAGE = 30
    local AFFLICTION_EARTH = bahamut.statusEffect.RASP
    local AFFLICTION_WIND = bahamut.statusEffect.CHOKE
    -- The first strike beat lands eight seconds into the thirty-two second window.
    local AFFLICTION_WINDOW_S = ASPECT_INTERVAL_S - STRIKE_INTERVAL_S
    -- One sixty-second window bounds both halves of a ward: the armed request
    -- nobody walks to, and the asked request nobody answers.
    local WARD_TIMEOUT_S = 60
    local WARD_APPROACH_YALMS = 4.0
    local WARD_CALL_REPEAT_S = 15
    local WIN_RESEND_S = 5
    local REPLACEMENT_DELAY_S = 10
    local ALLY_HP = 1500
    local SPIRIT_HP = 900
    local PLAYER_MAX_HP = 100
    local MINIMUM_HP_LOCK = 114
    -- aspectOrder is earth, wind, water, numbered as the WardElement CharVar is.
    local ASPECT_EARTH = 2
    local ASPECT_WIND = 1

    -- O-App-Pesi's spawn row, and the landing the quest's changeZoneContent
    -- gives the adventurer: about ten yalms off, so a run that never walks over
    -- stays outside the ward gate.
    local OAPPPESI_POS = { x = -2013.375, y = -11.986, z = -926.686 }
    local DUTY_ENTRY_POS = { x = -2011.420, y = -11.679, z = -916.309 }
    -- Deliberately 60 yalms off OAPPPESI_POS on x: the roster entry and the
    -- spawn-row fallback must sit apart so the two ward-gate paths (a live
    -- ally position vs oAppPesiPost) are told apart in a test.
    local OAPPPESI_ROSTER_POS = { x = OAPPPESI_POS.x + 60, y = OAPPPESI_POS.y, z = OAPPPESI_POS.z }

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
    local function isRosterHp(actorId)
        return function(o) return o.tag == 'sethp' and o.surface == 'roster' and o.actorId == actorId end
    end
    local function isHookHeal()
        return function(o)
            return o.tag == 'sethp' and o.surface == 'hook' and o.actorId == HOOK_ID
                and o.hp == PLAYER_MAX_HP
        end
    end
    local function isHookHp()
        return function(o)
            return o.tag == 'sethp' and o.surface == 'hook' and o.actorId == HOOK_ID
        end
    end
    local function isAddStatus(effectId)
        return function(o) return o.tag == 'addStatus' and o.effectId == effectId end
    end
    -- The aspect lines have no message id of their own, so they are matched on
    -- the text the content script builds.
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

    -- Roster actor (area:getAllies()/getMobs() shape).
    local function makeActor(id, rec, hp)
        local a =
        {
            actorId = id,
            positionX = 0.000,
            positionY = 0.000,
            positionZ = 0.000,
            target = nil,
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
        return a
    end

    -- The roster player: the owner the content reads out of area:getPlayers().
    local function makeRosterPlayer(id, rec)
        local a = makeActor(id, rec, PLAYER_MAX_HP)
        a.getName = function() return OWNER_NAME end
        a.sendMessage = function(self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msgText', actorId = self.actorId, text = text, surface = 'roster' }
        end
        a.addExp = function(self, amount, skill, param)
            rec.ops[#rec.ops + 1] =
            { tag = 'addExp', actorId = self.actorId, amount = amount, skill = skill, param = param }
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
    local function promoteSpawnHandle(a, rec, hp)
        a._engaged = false
        a._hp, a._maxHp = hp, hp
        a.isEngaged = function(self) return self._engaged == true end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, value)
            self._hp = value
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, hp = value, surface = 'roster' }
        end
        return a
    end

    -- Hook-only surface (the starterPlayer handle): setMod and the party seat
    -- in onCreate, the full-handle setHP/getMaxHP on the fail path, the exp
    -- skill slot, and the CharVar subject.
    local function makeHookPlayer(id, rec)
        local h = { actorId = id, _hp = PLAYER_MAX_HP, _maxHp = PLAYER_MAX_HP }
        h.charaWork = { parameterSave = { state_mainSkill = { [0] = bahamut.classId.CNJ } } }
        h.currentParty =
        {
            addMember = function(_self, memberActorId)
                rec.ops[#rec.ops + 1] = { tag = 'party', actorId = memberActorId }
            end,
        }
        h.getName = function() return OWNER_NAME end
        h.sendMessage = function(self, _logType, _prefix, text)
            rec.ops[#rec.ops + 1] = { tag = 'msgText', actorId = self.actorId, text = text, surface = 'hook' }
        end
        h.sendUserData = function(self, operation, ...)
            rec.ops[#rec.ops + 1] =
            {
                tag = 'userData', actorId = self.actorId, operation = operation, args = { ... },
            }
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
        h.addStatusEffect = function(self, effectId, tier, power, duration, tick)
            rec.ops[#rec.ops + 1] =
            {
                tag = 'addStatus',
                actorId = self.actorId,
                effectId = effectId,
                tier = tier,
                power = power,
                duration = duration,
                tick = tick,
            }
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
            local handle = makeSpawnHandle(SPAWN_BASE + bnpcId, rec)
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
        -- The ward channel: the content writes the request serial and reads
        -- the waiter's answer through the quest definition's CharVar surface.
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
            statusEffect = bahamut.statusEffect,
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
        area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot)
            local handle = { actorId = SPAWN_BASE + 900 + #rec.spawnedActors }
            rec.spawnedActors[#rec.spawnedActors + 1] =
            { classId = classId, uniqueId = uniqueId, x = x, y = y, z = z, rot = rot }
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
        -- A replacement spawned mid-run joins the roster through the area's
        -- own director handle, not the one onCreate was handed.
        area.getContentDirector = function() return director end

        -- onCreate seeds the run state keyed by the hook player's actorId.
        content.onCreate(hookPlayer, area, director)

        local function promoted(bnpcId, hp)
            local handle = rec.spawnHandles[bnpcId]
            assert(handle, 'onCreate should have spawned battle npc ' .. bnpcId)
            return promoteSpawnHandle(handle, rec, hp)
        end
        local grinnaux = promoted(GRINNAUX_BNPC_ID, ALLY_HP)
        local handeloup = promoted(HANDELOUP_BNPC_ID, ALLY_HP)
        local tkebbe = promoted(TKEBBE_BNPC_ID, ALLY_HP)
        local spirit = promoted(SPIRIT_BNPC_ID, SPIRIT_HP)
        -- The ward NPC rides the same ally roster, but carrying his own roster
        -- position, distinct from his spawn-row fallback: the spawn handle
        -- onCreate is handed has none.
        local oapppesi = promoted(OAPPPESI_BNPC_ID, ALLY_HP)
        oapppesi.positionX, oapppesi.positionY, oapppesi.positionZ =
            OAPPPESI_ROSTER_POS.x, OAPPPESI_ROSTER_POS.y, OAPPPESI_ROSTER_POS.z

        local player = makeRosterPlayer(PLAYER_ID, rec)
        player.positionX, player.positionY, player.positionZ =
            DUTY_ENTRY_POS.x, DUTY_ENTRY_POS.y, DUTY_ENTRY_POS.z
        area._players = { player }
        area._allies = { grinnaux, handeloup, tkebbe, oapppesi }
        area._mobs = { spirit }

        local w =
        {
            content = content,
            env = env,
            rec = rec,
            area = area,
            hookPlayer = hookPlayer,
            director = director,
            player = player,
            grinnaux = grinnaux,
            handeloup = handeloup,
            tkebbe = tkebbe,
            spirit = spirit,
            oapppesi = oapppesi,
        }
        w.tick = function() content.onUpdate(hookPlayer, area) end
        w.ticks = function(count)
            for _ = 1, count do w.tick() end
        end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        -- The banner tick, then the tick that pulls the roster onto the spirit.
        w.engage = function()
            w.tick()
            w.tick()
        end
        w.promoteReserve = function(bnpcId)
            local handle = rec.spawnHandles[bnpcId]
            assert(handle, 'the replacement should have spawned battle npc ' .. bnpcId)
            return promoteSpawnHandle(handle, rec, ALLY_HP)
        end
        -- The ward gate is planar, so a stand states its XZ distance from
        -- O-App-Pesi's roster position (the live gate while he rides the
        -- roster) and may sit at any height.
        w.stand = function(planarYalms, heightOffset)
            player.positionX = OAPPPESI_ROSTER_POS.x + (planarYalms or 0)
            player.positionY = OAPPPESI_ROSTER_POS.y + (heightOffset or 0)
            player.positionZ = OAPPPESI_ROSTER_POS.z
        end
        w.approach = function() w.stand(0, 0) end
        return w
    end

    -- Every fail path ejects the same way: 50012, contentFinished, then the
    -- 9-argument changeZone to public Gridania outside Quiver's Hold, with the
    -- journal untouched and the starter player healed through the full handle.
    local function assertHoldEjection(w, label)
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        local iFin = opIndex(w.rec, isTag('contentFinished'))
        local iZone = opIndex(w.rec, isTag('changeZone'))
        assert(iUnbound and iFin and iZone,
            label .. ' should record 50012, contentFinished, and changeZone')
        assert(iUnbound < iFin and iFin < iZone,
            label .. ' order must be 50012 -> contentFinished -> changeZone')
        local z = w.rec.ops[iZone]
        assert(z.actorId == HOOK_ID,
            label .. ' must warp the starter player handle')
        assert(z.zoneId == bahamut.zone.GRIDANIA_206 and z.area == nil
            and z.level == 0 and z.spawnType == 15,
            label .. ' must warp to public zone 206 with spawnType 15')
        assert(approx(z.x, 220.416) and approx(z.y, 10.750) and approx(z.z, -1248.641)
            and approx(z.rot, -0.061),
            label .. ' must land outside Quiver\'s Hold, got '
            .. tostring(z.x) .. ',' .. tostring(z.y) .. ',' .. tostring(z.z))
        assert(opCount(w.rec, isTag('setphase')) == 0,
            label .. ' never writes the journal: phases[4] re-arms Nonolato and O-App-Pesi')
        assert(opCount(w.rec, isHookHeal()) == 1,
            label .. ' restores the starter player to full HP through the full handle exactly once')
    end

    it('onCreate spawns the three allies, the spirit and O-App-Pesi, parties all four and locks the player', function()
        local w = makeWorld()
        assert(bahamut.battleNpcSpawn.WEST_SHROUD.GRINNAUX_1 == GRINNAUX_BNPC_ID
            and bahamut.battleNpcSpawn.WEST_SHROUD.HANDELOUP_1 == HANDELOUP_BNPC_ID
            and bahamut.battleNpcSpawn.WEST_SHROUD.TKEBBE_1 == TKEBBE_BNPC_ID
            and bahamut.battleNpcSpawn.WEST_SHROUD.SPIRIT_OF_THE_WOOD_1 == SPIRIT_BNPC_ID,
            'battle_npc_spawn.lua must pin the zone 153 live fight rows')
        assert(bahamut.battleNpcSpawn.WEST_SHROUD.GRINNAUX_2 == GRINNAUX_RESERVE_BNPC_ID
            and bahamut.battleNpcSpawn.WEST_SHROUD.HANDELOUP_2 == HANDELOUP_RESERVE_BNPC_ID
            and bahamut.battleNpcSpawn.WEST_SHROUD.TKEBBE_2 == TKEBBE_RESERVE_BNPC_ID,
            'battle_npc_spawn.lua must pin the three zone 153 reserve rows')
        assert(bahamut.battleNpcSpawn.WEST_SHROUD.O_APP_PESI_1 == OAPPPESI_BNPC_ID,
            'battle_npc_spawn.lua must pin O_APP_PESI 153007, the ally row the duty spawns him from')

        assert(#w.rec.spawnIds == 5 and w.rec.spawnIds[1] == GRINNAUX_BNPC_ID
            and w.rec.spawnIds[2] == HANDELOUP_BNPC_ID
            and w.rec.spawnIds[3] == TKEBBE_BNPC_ID
            and w.rec.spawnIds[4] == SPIRIT_BNPC_ID
            and w.rec.spawnIds[5] == OAPPPESI_BNPC_ID,
            'onCreate should spawn the five zone 153 battle NPC rows, got '
            .. table.concat(w.rec.spawnIds, ','))

        for _, id in ipairs({ GRINNAUX_ID, HANDELOUP_ID, TKEBBE_ID, SPIRIT_ID }) do
            assert(opCount(w.rec, isChangeState(id, 2)) == 1,
                'actor ' .. id .. ' should be set to battle stance (changeState 2) exactly once')
        end

        assert(opCount(w.rec, isChangeState(OAPPPESI_ID, 0)) == 1
            and opCount(w.rec, isChangeState(OAPPPESI_ID, 2)) == 0,
            'O-App-Pesi stands civilian (changeState 0): he never fights')

        assert(opCount(w.rec, isSetMod(HOOK_ID)) == 1,
            'the player should get the MinimumHpLock mod exactly once')
        assert(opCount(w.rec, isSetMod(GRINNAUX_ID)) == 0
            and opCount(w.rec, isSetMod(SPIRIT_ID)) == 0,
            'no combatant carries MinimumHpLock: an ally may fall and be replaced')

        assert(opCount(w.rec, isTag('party')) == 4,
            'onCreate should seat the three allies and O-App-Pesi in the party, got '
            .. opCount(w.rec, isTag('party')))

        assert(#w.rec.spawnedActors == 0,
            'O-App-Pesi is an ally battle NPC now, so the duty spawns no content actor')

        assert(#w.rec.directorAdds >= 7,
            'onCreate should director:addMember the player, the director, the allies, the spirit and O-App-Pesi, got '
            .. #w.rec.directorAdds)
        assert(w.rec.directorAdds[1] == w.hookPlayer, 'member 1 should be the starter player')
        assert(w.rec.directorAdds[2] == w.director, 'member 2 should be the director itself')
        local rostered = {}
        for i = 1, #w.rec.directorAdds do
            local m = w.rec.directorAdds[i]
            if type(m) == 'table' and m.actorId ~= nil then rostered[m.actorId] = true end
        end

        for _, id in ipairs({ GRINNAUX_ID, HANDELOUP_ID, TKEBBE_ID, SPIRIT_ID, OAPPPESI_ID }) do
            assert(rostered[id] == true, 'actor ' .. id .. ' should join the director roster')
        end

        assert(opCount(w.rec, isSetCharVar('WardElement', 0)) == 1
            and opCount(w.rec, isSetCharVar('WardRequest', 0)) == 1
            and opCount(w.rec, isSetCharVar('WardAnswer', 0)) == 1,
            'onCreate should zero all three ward CharVars')
        assert(opCount(w.rec, isSetCharVar('WardNpc', OAPPPESI_ID)) == 1,
            'onCreate should record the O-App-Pesi actor id in WardNpc for the quest waiter')
        assert(opIndex(w.rec, isSetCharVar('WardNpc', OAPPPESI_ID))
            > opIndex(w.rec, isSetCharVar('WardAnswer', 0)),
            'WardNpc is written after the three zeroes, so a retry cannot clear it')

        assert(opCount(w.rec, isTag('setphase')) == 0, 'onCreate never writes the journal')
        assert(opCount(w.rec, isTag('signal')) == 0 and opCount(w.rec, isTag('msg')) == 0,
            'onCreate sends nothing and signals nothing')
    end)

    it('a stale ward element from a failed run does not shield the retry\'s first aspect', function()
        local w = makeWorld()
        -- The ward channel is character state, so a failed run leaves the last
        -- element behind; earth is the first aspect the retry turns to, and a
        -- retry that inherited it would take no strike at all.
        w.rec.charVars['WardElement'] = ASPECT_EARTH
        w.content.onCreate(w.hookPlayer, w.area, w.director)
        assert(w.rec.charVars['WardElement'] == 0,
            'the second onCreate should clear the stale WardElement, got '
            .. tostring(w.rec.charVars['WardElement']))

        w.engage()
        w.approach()
        local hpBefore = w.grinnaux:getHP()
        -- Tick 27 turns the aspect to earth, tick 35 lands the first strike.
        w.ticks(FIRST_ASPECT_S + STRIKE_INTERVAL_S)
        assert(w.grinnaux:getHP() == hpBefore - STRIKE_DAMAGE,
            'the tick-35 earth strike should cost the ally ' .. STRIKE_DAMAGE
            .. ' HP on a fresh run, lost ' .. tostring(hpBefore - w.grinnaux:getHP()))
    end)

    it('the first full-roster tick banners the duty then the thirty-minute limit', function()
        local w = makeWorld()
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1,
            'the bound-by-duty banner should fire exactly once')
        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 30)) == 1,
            'the banner tick states the thirty-minute limit once')
        local iBound = opIndex(w.rec, isMsgId(TEXT_BOUND))
        local iTime = opIndex(w.rec, isMsgParam(TEXT_TIME, 30))
        assert(iBound < iTime, 'retail banners the duty before it states the limit')
        assert(opCount(w.rec, isTag('userData')) == 0,
            'the limit is stated in chat only, with no UserData')
        assert(opCount(w.rec, isTag('engage')) == 0,
            'the banner tick must not pull the roster')

        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_BOUND)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 30)) == 1,
            'a repeat tick re-banners nothing')
    end)

    it('engages the three allies on the spirit, announces it once, and re-seeds a lapsed ally', function()
        local w = makeWorld()
        w.engage()
        assert(opCount(w.rec, isEngage(GRINNAUX_ID, SPIRIT_ID)) == 1
            and opCount(w.rec, isEngage(HANDELOUP_ID, SPIRIT_ID)) == 1
            and opCount(w.rec, isEngage(TKEBBE_ID, SPIRIT_ID)) == 1,
            'each ally should be pulled onto the spirit exactly once')
        assert(opCount(w.rec, isEngage(SPIRIT_ID, GRINNAUX_ID))
            + opCount(w.rec, isEngage(SPIRIT_ID, HANDELOUP_ID))
            + opCount(w.rec, isEngage(SPIRIT_ID, TKEBBE_ID)) == 1,
            'the spirit should be pulled onto one live ally exactly once')
        assert(opCount(w.rec, isEngage(OAPPPESI_ID, SPIRIT_ID)) == 0
            and opCount(w.rec, isEngage(SPIRIT_ID, OAPPPESI_ID)) == 0,
            'O-App-Pesi rides the ally roster without ever being pulled into the fight')
        assert(opCount(w.rec, isMsgLoc(TEXT_ENGAGED, bahamut.displayName.SPIRIT_OF_THE_WOOD)) == 1
            and opCount(w.rec, isTag('msgLoc')) == 1,
            'the fight start announces the Spirit of the Wood exactly once')

        local engagesBefore = opCount(w.rec, isTag('engage'))
        w.tick()
        assert(opCount(w.rec, isTag('engage')) == engagesBefore
            and opCount(w.rec, isTag('msgLoc')) == 1,
            'a later tick neither re-pulls the engaged roster nor re-announces')

        w.grinnaux._engaged = false
        w.tick()
        assert(opCount(w.rec, isEngage(GRINNAUX_ID, SPIRIT_ID)) == 2,
            'a lapsed ally should be re-seeded on the spirit')
        assert(opCount(w.rec, isEngage(HANDELOUP_ID, SPIRIT_ID)) == 1,
            'a still-engaged ally must not be pulled again')
    end)

    it('the first aspect lands twenty-five seconds after the engage and asks for a ward', function()
        local w = makeWorld()
        w.engage()
        w.approach()
        w.ticks(FIRST_ASPECT_S - 1)
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 0
            and opCount(w.rec, isTag('signal')) == 0,
            'no aspect turns inside the opening grace')

        w.tick()
        assert(opCount(w.rec, isText('earth')) == 1,
            'the first aspect names earth, the head of the rotation')
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 1,
            'the elemental announces the aspect change through quest text 265')
        assert(opCount(w.rec, isText(OWNER_NAME .. ', pray come to me!')) == 1,
            'O-App-Pesi calls the adventurer by name, which the sheet row cannot do')
        assert(opCount(w.rec, isSetCharVar('WardRequest', 1)) == 1,
            'the first ward request is serial 1')
        assert(opCount(w.rec, isSignal('wardRequest')) == 1,
            'the ward menu is offered through the director waiter exactly once')

        local iAspect = opIndex(w.rec, isText('earth'))
        local iText = opIndex(w.rec, isDialogue(TEXT_ASPECT))
        local iCall = opIndex(w.rec, isText(OWNER_NAME .. ', pray come to me!'))
        local iVar = opIndex(w.rec, isSetCharVar('WardRequest', 1))
        local iSignal = opIndex(w.rec, isSignal('wardRequest'))
        assert(iAspect < iText and iText < iCall and iCall < iVar and iVar < iSignal,
            'the serial must be recorded before the waiter is resumed; ops order broke')
    end)

    it('an aspect change arms the ward but signals nothing while the adventurer stands off', function()
        local w = makeWorld()
        w.engage()
        w.ticks(FIRST_ASPECT_S)

        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 1
            and opCount(w.rec, isText('earth')) == 1
            and opCount(w.rec, isText(OWNER_NAME .. ', pray come to me!')) == 1,
            'the aspect still turns and O-App-Pesi still calls from where he stands')
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'the ward menu is asked at O-App-Pesi\'s side, so a distant adventurer resumes no waiter')
        assert(opCount(w.rec, isSetCharVar('WardRequest', 1)) == 0
            and w.rec.charVars['WardRequest'] == 0,
            'no serial is raised for a request the adventurer has not reached')
    end)

    it('O-App-Pesi repeats his call every fifteen seconds until the ward is asked', function()
        local w = makeWorld()
        w.engage()
        local function calls()
            return opCount(w.rec, isText(OWNER_NAME .. ', pray come to me!'))
        end

        w.ticks(FIRST_ASPECT_S)
        assert(calls() == 1, 'the aspect change carries the first call')

        w.ticks(WARD_CALL_REPEAT_S - 1)
        assert(calls() == 1, 'the call holds for the whole repeat interval, got ' .. calls())

        w.tick()
        assert(calls() == 2, 'the fifteen-second beat repeats the call, got ' .. calls())

        w.ticks(WARD_CALL_REPEAT_S)
        assert(calls() == 3, 'the next beat repeats it again, got ' .. calls())
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 1,
            'a repeated call is not a new aspect change')
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'repeating the call never opens the menu on its own')
    end)

    it('closing to four yalms of O-App-Pesi raises the request once', function()
        local w = makeWorld()
        w.engage()
        w.ticks(FIRST_ASPECT_S)

        -- The gate is planar, so the height these stands carry never opens or
        -- closes it.
        w.stand(WARD_APPROACH_YALMS + 1, 40)
        w.tick()
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'a yalm outside the gate is still outside it')

        w.stand(WARD_APPROACH_YALMS - 1, 40)
        w.tick()
        assert(opCount(w.rec, isSetCharVar('WardRequest', 1)) == 1,
            'reaching him raises ward serial 1')
        assert(opCount(w.rec, isSignal('wardRequest')) == 1,
            'reaching him resumes the director waiter exactly once')
        local iVar = opIndex(w.rec, isSetCharVar('WardRequest', 1))
        local iSignal = opIndex(w.rec, isSignal('wardRequest'))
        assert(iVar < iSignal,
            'the serial must be recorded before the waiter is resumed; ops order broke')
        -- The request re-asserts the kick target beside the serial, so a run
        -- whose onCreate missed the definition still names the right actor.
        assert(opCount(w.rec, isSetCharVar('WardNpc', OAPPPESI_ID)) == 2,
            'WardNpc is written by onCreate and again by the request')
        assert(w.rec.ops[iSignal - 1].tag == 'setCharVar' and w.rec.ops[iSignal - 1].name == 'WardRequest'
            and w.rec.ops[iSignal - 2].tag == 'setCharVar' and w.rec.ops[iSignal - 2].name == 'WardNpc',
            'the request writes WardNpc, then WardRequest, then resumes the waiter')

        local callsAtAsk = opCount(w.rec, isText(OWNER_NAME .. ', pray come to me!'))
        w.ticks(WARD_CALL_REPEAT_S + 1)
        assert(opCount(w.rec, isSignal('wardRequest')) == 1,
            'an asked request is not re-asked while it waits on an answer')
        assert(opCount(w.rec, isText(OWNER_NAME .. ', pray come to me!')) == callsAtAsk,
            'once the ward is asked O-App-Pesi stops calling')
    end)

    it('the ward gate falls back to the spawn post when O-App-Pesi is off the roster', function()
        -- Pins oAppPesiPost to data/zones/west_shroud/mobs.yaml spawn 153007.
        local w = makeWorld()
        w.area._allies = { w.grinnaux, w.handeloup, w.tkebbe }
        w.engage()
        w.ticks(FIRST_ASPECT_S)
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'the player stands at the duty entry, off both gate points')

        w.player.positionX, w.player.positionY, w.player.positionZ =
            OAPPPESI_ROSTER_POS.x, OAPPPESI_ROSTER_POS.y, OAPPPESI_ROSTER_POS.z
        w.tick()
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'his roster point means nothing while he is off the roster')

        w.player.positionX, w.player.positionY, w.player.positionZ =
            OAPPPESI_POS.x, OAPPPESI_POS.y, OAPPPESI_POS.z
        w.tick()
        assert(opCount(w.rec, isSignal('wardRequest')) == 1,
            'standing at the spawn-row fallback raises the request once he is off the roster')
    end)

    it('an armed request nobody walks to lapses after sixty seconds', function()
        local w = makeWorld()
        w.engage()

        w.ticks(FIRST_ASPECT_S) -- tick 27: the first aspect arms
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'the arm alone signals nothing')

        w.ticks(ASPECT_INTERVAL_S) -- tick 59
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 2,
            'the second aspect should have turned by tick 59')
        assert(opCount(w.rec, isSignal('wardRequest')) == 0
            and opCount(w.rec, isSetCharVar('WardRequest', 1)) == 0,
            'a second aspect re-aims the armed request, it does not raise a serial for it')

        -- Tick 87 is the first tick where elapsed - 27 reaches WARD_TIMEOUT_S.
        w.ticks(WARD_TIMEOUT_S - ASPECT_INTERVAL_S)
        w.approach()
        w.tick()
        assert(opCount(w.rec, isSignal('wardRequest')) == 0,
            'an arm that lapsed is not answered by a late approach')

        w.ticks(3) -- tick 91: the third aspect arms afresh
        assert(opCount(w.rec, isSetCharVar('WardRequest', 1)) == 1
            and opCount(w.rec, isSignal('wardRequest')) == 1,
            'the next aspect arms again and the adventurer standing there is asked at serial 1')
    end)

    it('the second aspect lands thirty-two seconds later and turns earth to wind', function()
        local w = makeWorld()
        w.engage()
        w.approach()
        w.ticks(FIRST_ASPECT_S)
        -- Answer the first request so the second one is free to ask again.
        w.rec.charVars['WardAnswer'] = 1
        w.rec.charVars['WardElement'] = ASPECT_EARTH

        w.ticks(ASPECT_INTERVAL_S - 1)
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 1,
            'the aspect holds for the whole interval')

        w.tick()
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 2,
            'the second aspect announces itself')
        assert(opCount(w.rec, isText('wind')) == 1,
            'the rotation turns earth to wind')
        assert(opCount(w.rec, isSetCharVar('WardRequest', 2)) == 1,
            'the second ward request is serial 2')
    end)

    it('an unanswered ward request holds the next aspect and is re-asked after the timeout', function()
        local w = makeWorld()
        w.engage()
        w.approach()

        -- Tick 27: the two engage ticks plus FIRST_ASPECT_S.
        w.ticks(FIRST_ASPECT_S)
        assert(opCount(w.rec, isSetCharVar('WardRequest', 1)) == 1
            and opCount(w.rec, isSignal('wardRequest')) == 1,
            'the tick-27 aspect should raise ward serial 1 and signal the waiter once')

        -- WardAnswer is left unwritten, so the request is still pending when
        -- the second aspect turns at tick 59 (27 + ASPECT_INTERVAL_S).
        w.ticks(ASPECT_INTERVAL_S)
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 2,
            'the second aspect should have turned by tick 59')
        assert(opCount(w.rec, isSignal('wardRequest')) == 1,
            'the tick-59 aspect must not re-signal the waiter while serial 1 is unanswered')
        assert(opCount(w.rec, isSetCharVar('WardRequest', 2)) == 0,
            'serial 2 must not be raised at tick 59: serial 1 is still pending')

        -- The pending flag clears on tick 87, the first tick where
        -- elapsed - 27 reaches WARD_TIMEOUT_S, so the third aspect at tick 91
        -- is free to ask again.
        w.ticks(ASPECT_INTERVAL_S)
        assert(opCount(w.rec, isDialogue(TEXT_ASPECT)) == 3,
            'the third aspect should have turned by tick 91')
        assert(opCount(w.rec, isSetCharVar('WardRequest', 2)) == 1,
            'the tick-91 aspect raises serial 2 once the tick-87 timeout clears the pending flag')
        assert(opCount(w.rec, isSignal('wardRequest')) == 2,
            'the waiter should have been signalled twice by tick 91')
    end)

    it('an unwarded ally loses the strike damage on every strike beat', function()
        local w = makeWorld()
        w.engage()
        w.ticks(FIRST_ASPECT_S)
        assert(opCount(w.rec, isTag('sethp')) == 0,
            'the aspect tick itself deals no damage')

        w.ticks(STRIKE_INTERVAL_S - 1)
        assert(opCount(w.rec, isTag('sethp')) == 0,
            'no strike lands inside the first strike interval')

        w.tick()
        for _, id in ipairs({ GRINNAUX_ID, HANDELOUP_ID, TKEBBE_ID }) do
            assert(opCount(w.rec, isRosterHp(id)) == 1,
                'ally ' .. id .. ' should take exactly one strike')
        end

        assert(w.grinnaux:getHP() == ALLY_HP - STRIKE_DAMAGE,
            'an unwarded ally should lose ' .. STRIKE_DAMAGE .. ' HP, got '
            .. tostring(w.grinnaux:getHP()))
        assert(opCount(w.rec, isRosterHp(SPIRIT_ID)) == 0
            and opCount(w.rec, isRosterHp(OAPPPESI_ID)) == 0,
            'the elemental strikes neither itself nor O-App-Pesi')
        assert(w.hookPlayer:getHP() == PLAYER_MAX_HP - PLAYER_STRIKE_DAMAGE,
            'the first beat should drop the hook player by ' .. PLAYER_STRIKE_DAMAGE
            .. ' HP, got ' .. tostring(PLAYER_MAX_HP - w.hookPlayer:getHP()))
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 1,
            'the first beat should afflict the earth window exactly once')
        local addEarth = w.rec.ops[opIndex(w.rec, isAddStatus(AFFLICTION_EARTH))]
        assert(addEarth.tier == 1 and addEarth.power == 0
            and addEarth.duration == AFFLICTION_WINDOW_S and addEarth.tick == 0,
            'the affliction should carry tier 1, power 0, duration ' .. AFFLICTION_WINDOW_S
            .. ' and no tick, got tier ' .. tostring(addEarth.tier) .. ' power '
            .. tostring(addEarth.power) .. ' duration ' .. tostring(addEarth.duration)
            .. ' tick ' .. tostring(addEarth.tick))

        w.ticks(STRIKE_INTERVAL_S)
        assert(w.hookPlayer:getHP() == PLAYER_MAX_HP - 2 * PLAYER_STRIKE_DAMAGE,
            'a second beat should drop the hook player again, got '
            .. tostring(w.hookPlayer:getHP()))
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 1,
            'the earth window afflicts once per window, not once per beat')
    end)

    it('a ward matching the aspect suppresses the strike', function()
        local w = makeWorld()
        w.engage()
        w.ticks(FIRST_ASPECT_S)
        -- The waiter's answer: earth is the live aspect, so the ward holds.
        w.rec.charVars['WardAnswer'] = 1
        w.rec.charVars['WardElement'] = ASPECT_EARTH

        w.ticks(STRIKE_INTERVAL_S)
        assert(opCount(w.rec, isTag('sethp')) == 0,
            'a ward on the live aspect stops the strike damage')
        assert(opCount(w.rec, isTag('addStatus')) == 0,
            'a ward on the live aspect also stops the affliction')

        -- A ward on the wrong element protects nothing.
        w.rec.charVars['WardElement'] = ASPECT_WIND
        w.ticks(STRIKE_INTERVAL_S)
        assert(opCount(w.rec, isRosterHp(GRINNAUX_ID)) >= 1,
            'a ward on the wrong element leaves the allies exposed')
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 1,
            'a ward on the wrong element leaves the affliction exposed too')
    end)

    it('a late first beat stamps only the window\'s remaining seconds', function()
        local w = makeWorld()
        w.engage()
        w.approach()
        w.ticks(FIRST_ASPECT_S)                      -- tick 27: earth turns and the matching ward is asked at his side
        w.rec.charVars['WardAnswer'] = 1
        w.rec.charVars['WardElement'] = ASPECT_EARTH -- holds through beats at tick 35 and tick 43

        w.ticks(2 * STRIKE_INTERVAL_S)               -- tick 43: two warded beats land, neither afflicts
        assert(opCount(w.rec, isTag('addStatus')) == 0,
            'a ward held through the first two beats causes no affliction yet')

        w.rec.charVars['WardElement'] = ASPECT_WIND -- a wrong answer given late in the window
        w.ticks(STRIKE_INTERVAL_S)                  -- tick 51: the third beat, the window's first unwarded one
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 1,
            'the third beat is the first unwarded one, so it afflicts exactly once')
        local addEarth = w.rec.ops[opIndex(w.rec, isAddStatus(AFFLICTION_EARTH))]
        assert(addEarth.duration == ASPECT_INTERVAL_S - 3 * STRIKE_INTERVAL_S,
            'the icon must not outlive the aspect: a beat landing late should stamp only the '
            .. (ASPECT_INTERVAL_S - 3 * STRIKE_INTERVAL_S) .. ' seconds left in the window, got '
            .. tostring(addEarth.duration))
    end)

    it('the second aspect afflicts wind as Choke once the earth ward goes stale', function()
        local w = makeWorld()
        w.engage()
        w.approach()
        w.ticks(FIRST_ASPECT_S)
        -- The earth window is warded right after it turns, before any beat
        -- lands, so it never afflicts.
        w.rec.charVars['WardAnswer'] = 1
        w.rec.charVars['WardElement'] = ASPECT_EARTH

        w.ticks(ASPECT_INTERVAL_S)
        assert(opCount(w.rec, isTag('addStatus')) == 0,
            'the wind change alone lands no addStatus: the first beat has not landed yet')

        w.ticks(STRIKE_INTERVAL_S)
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 0,
            'the earth window was warded throughout, so it never afflicted')
        assert(opCount(w.rec, isAddStatus(AFFLICTION_WIND)) == 1,
            'the wind window inherits the stale earth ward and afflicts Choke on its first beat')
        local addWind = w.rec.ops[opIndex(w.rec, isAddStatus(AFFLICTION_WIND))]
        assert(addWind.duration == AFFLICTION_WINDOW_S,
            'the wind affliction should carry duration ' .. AFFLICTION_WINDOW_S .. ', got '
            .. tostring(addWind.duration))
    end)

    it('the chip floors the adventurer at one hit point', function()
        local w = makeWorld()
        w.engage()
        -- Four unwarded beats: three in the earth window, then the wind
        -- change resets the strike clock and its first beat lands 8 s later:
        -- 100 -> 70 -> 40 -> 10 -> 1.
        w.ticks(FIRST_ASPECT_S + ASPECT_INTERVAL_S + STRIKE_INTERVAL_S)
        assert(w.hookPlayer:getHP() == 1,
            'four unwarded beats should floor the adventurer at one HP, got '
            .. tostring(w.hookPlayer:getHP()))
        assert(opCount(w.rec, function(o) return isHookHp()(o) and o.hp < 1 end) == 0,
            'no hook sethp op should drop below the HP floor')
        -- The window boundary re-arms the affliction: earth once, then wind once.
        assert(opCount(w.rec, isAddStatus(AFFLICTION_EARTH)) == 1
            and opCount(w.rec, isAddStatus(AFFLICTION_WIND)) == 1,
            'each unwarded window afflicts once: earth in the first, wind in the second')
    end)

    it('replaces a fallen ally with its reserve after ten seconds', function()
        local w = makeWorld()
        w.engage()
        w.area._allies = { w.handeloup, w.tkebbe, w.oapppesi }
        w.tick()
        assert(w.rec.spawnHandles[GRINNAUX_RESERVE_BNPC_ID] == nil,
            'the replacement waits out its delay before it spawns')

        w.ticks(REPLACEMENT_DELAY_S - 1)
        assert(w.rec.spawnHandles[GRINNAUX_RESERVE_BNPC_ID] == nil,
            'no reserve spawns inside the replacement delay')

        w.tick()
        local reserve = w.rec.spawnHandles[GRINNAUX_RESERVE_BNPC_ID]
        assert(reserve ~= nil,
            'the fallen slot should spawn battle npc ' .. GRINNAUX_RESERVE_BNPC_ID)
        assert(opCount(w.rec, isTag('party')) == 5,
            'the reserve takes the fallen ally\'s party seat beside the four onCreate seated')

        w.ticks(REPLACEMENT_DELAY_S + 1)
        assert(#w.rec.spawnIds == 6,
            'a slot spawns its reserve once, got ' .. #w.rec.spawnIds .. ' spawns')
    end)

    it('the spirit falling announces the defeat and signals the win without another kill award', function()
        local w = makeWorld()
        w.engage()
        w.area._mobs = {}
        w.tick()

        assert(opCount(w.rec, isMsgLoc(TEXT_DEFEATED, bahamut.displayName.SPIRIT_OF_THE_WOOD)) == 1,
            'the win announces the Spirit of the Wood defeated exactly once')
        assert(opCount(w.rec, isTag('addExp')) == 0,
            'the content callback must not duplicate the native credited kill award')
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 1,
            'spiritOfTheWoodDefeated should signal exactly once')
        assert(opCount(w.rec, isTag('setphase')) == 0
            and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0
            and opCount(w.rec, isTag('contentFinished')) == 0
            and opCount(w.rec, isTag('changeZone')) == 0,
            'the win leaves the journal and the ejection to the director waiter')

        -- The first two ticks after the kill fall between the WIN_RESEND_S
        -- beats, so the done branch records nothing at all.
        local opsBefore = #w.rec.ops
        w.tick()
        w.tick()
        assert(#w.rec.ops == opsBefore,
            'the two ticks after the kill sit between resend beats and record nothing, went from '
            .. opsBefore .. ' to ' .. #w.rec.ops)
    end)

    it('the win signal is re-sent every five seconds while the waiter holds', function()
        local w = makeWorld()
        w.engage()
        w.area._mobs = {}
        w.tick()
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 1,
            'the kill tick signals the win once')

        -- A win raised while the ward menu holds the waiter on a client event
        -- is dropped by that branch's endEvent, so the done branch re-sends.
        w.ticks(WIN_RESEND_S)
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 2,
            'five ticks past the kill the first resend brings the win signal to 2, got '
            .. opCount(w.rec, isSignal('spiritOfTheWoodDefeated')))

        w.ticks(2 * WIN_RESEND_S)
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 4,
            'the ten- and fifteen-second resends bring the win signal to 4, got '
            .. opCount(w.rec, isSignal('spiritOfTheWoodDefeated')))
    end)

    it('ejects the player if the waiter never resumes within the post-win grace', function()
        local w = makeWorld()
        w.engage()
        w.area._mobs = {}
        w.tick()
        w.ticks(AFTER_WIN_GRACE_S - 1)
        assert(opCount(w.rec, isTag('changeZone')) == 0,
            'no ejection fires inside the fifteen-minute grace')
        -- The done branch re-sends the win on every WIN_RESEND_S beat of the
        -- grace, so the count here is the kill signal plus one per beat.
        local resends = math.floor((AFTER_WIN_GRACE_S - 1) / WIN_RESEND_S)
        local signalsInGrace = opCount(w.rec, isSignal('spiritOfTheWoodDefeated'))
        assert(signalsInGrace == 1 + resends,
            'the grace should hold the kill signal plus ' .. resends
            .. ' five-second resends, got ' .. signalsInGrace)

        w.tick()
        assertHoldEjection(w, 'the grace ejection')
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == signalsInGrace,
            'the tick that ends the grace ejects instead of re-sending the win')

        w.ticks(2)
        assert(opCount(w.rec, isTag('changeZone')) == 1, 'the grace ejection fires once')
    end)

    it('the thirty-minute limit ejects the player after the 20/10/5 reminders', function()
        local w = makeWorld()
        for i = 1, DUTY_LIMIT_S + 5 do
            w.tick()
            if i == DUTY_LIMIT_S - 1 then
                assert(opCount(w.rec, isTag('changeZone')) == 0, 'no ejection before the limit')
            end

            if i == DUTY_LIMIT_S then
                assert(opCount(w.rec, isTag('changeZone')) == 1, 'the limit ejects on its own tick')
            end
        end

        assert(opCount(w.rec, isMsgParam(TEXT_TIME, 20)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 10)) == 1
            and opCount(w.rec, isMsgParam(TEXT_TIME, 5)) == 1,
            'the reminders name 20, 10, and 5 minutes once each')
        local i20 = opIndex(w.rec, isMsgParam(TEXT_TIME, 20))
        local i10 = opIndex(w.rec, isMsgParam(TEXT_TIME, 10))
        local i5 = opIndex(w.rec, isMsgParam(TEXT_TIME, 5))
        assert(i20 < i10 and i10 < i5, 'the reminders count down')
        assert(opCount(w.rec, isTag('changeZone')) == 1
            and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 1
            and opCount(w.rec, isTag('contentFinished')) == 1,
            'the timeout fires once (state.done latches)')
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 0,
            'the timeout must not claim the win')
        assertHoldEjection(w, 'the timeout')
    end)

    it('onAbort fails the duty once and is a no-op after a win', function()
        local w = makeWorld()
        w.engage()
        w.abort()
        assertHoldEjection(w, 'the abort')
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 0,
            'the abort must not claim the win')
        w.abort()
        w.tick()
        assert(opCount(w.rec, isTag('changeZone')) == 1,
            'a second abort or a later tick must not eject again')

        local won = makeWorld()
        won.engage()
        won.area._mobs = {}
        won.tick()
        local opsBefore = #won.rec.ops
        won.abort()
        assert(#won.rec.ops == opsBefore, 'an abort after the win records nothing')
    end)

    it('a wipe with no reserve left ends the duty', function()
        local w = makeWorld()
        w.engage()

        -- The whole line falls; the three reserves take their places. O-App-Pesi
        -- holds the ally roster throughout and never counts as a seat.
        w.area._allies = { w.oapppesi }
        w.tick()
        w.ticks(REPLACEMENT_DELAY_S)
        local reserves =
        {
            w.promoteReserve(GRINNAUX_RESERVE_BNPC_ID),
            w.promoteReserve(HANDELOUP_RESERVE_BNPC_ID),
            w.promoteReserve(TKEBBE_RESERVE_BNPC_ID),
            w.oapppesi,
        }
        w.area._allies = reserves
        w.tick()
        assert(opCount(w.rec, isMsgId(TEXT_WIPE)) == 0,
            'a line that still stands is not a wipe')

        -- The reserves fall too, and no slot has one left to send.
        w.area._allies = { w.oapppesi }
        w.ticks(REPLACEMENT_DELAY_S + 1)
        assert(opCount(w.rec, isMsgId(TEXT_WIPE)) == 1,
            'a wipe with no reserve left states 51147 exactly once')
        local iWipe = opIndex(w.rec, isMsgId(TEXT_WIPE))
        local iUnbound = opIndex(w.rec, isMsgId(TEXT_UNBOUND))
        assert(iUnbound and iWipe < iUnbound,
            'the wipe line precedes the unbound line')
        assert(opCount(w.rec, isSignal('spiritOfTheWoodDefeated')) == 0,
            'the wipe must not claim the win')
        assertHoldEjection(w, 'the wipe')
    end)
end)

describe('Gridania migration transitions', function()
    local cases =
    {
        {
            name = 'Whispers in the Wood final completion',
            id = 110007,
            path = 'scripts/quests/main_scenario/Gridania/03_Whispers_in_the_Wood.lua',
            milestone = 'completion:event',
            from = 65,
            to = 70,
            cause = 'eventFinish',
        },
        {
            name = 'Beckon of the Elementals final completion',
            id = 110008,
            path = 'scripts/quests/main_scenario/Gridania/04_Beckon_of_the_Elementals.lua',
            milestone = 'completion:event',
            from = 60,
            to = 61,
            cause = 'eventFinish',
        },
    }

    local function loadQuest(case)
        local existing = Quest.getByQuestId(case.id)
        if existing ~= nil then return existing end

        local chunk, err = loadfile(case.path)
        assert(chunk, 'failed to load ' .. case.path .. ': ' .. tostring(err))
        return chunk()
    end

    for _, case in ipairs(cases) do
        it(case.name .. ' forwards the exact transition result', function()
            local quest = loadQuest(case)
            assert(type(quest.getProg) == 'function',
                case.name .. ' must expose namespaced Prog polling')
            assert(type(quest.canCompleteQuest) == 'function',
                case.name .. ' must expose objective polling')

            local expected =
            {
                milestone = case.milestone,
                prog = { from = case.from, to = case.to },
                journal = { phase = case.to },
                cause = case.cause,
            }
            local owned =
            {
                transition = function(_self, spec)
                    assert(spec.milestone == expected.milestone,
                        case.name .. ' milestone mismatch')
                    assert(spec.prog.from == expected.prog.from
                        and spec.prog.to == expected.prog.to,
                        case.name .. ' Prog transition mismatch')
                    assert(spec.journal.phase == expected.journal.phase,
                        case.name .. ' journal phase mismatch')
                    assert(spec.cause == expected.cause,
                        case.name .. ' fixed cause mismatch')
                    return 'applied'
                end,
            }
            local player =
            {
                getQuest = function(_self, id)
                    assert(id == case.id, case.name .. ' quest id mismatch')
                    return owned
                end,
            }
            -- A completion milestone pays its declared reward through the
            -- transition layer, which the mock player cannot bank.
            local savedQuestReward = bahamut.questReward
            bahamut.questReward = { grant = function() end }
            local result = quest:transition(player, expected)
            bahamut.questReward = savedQuestReward
            assert(result == 'applied',
                case.name .. ' transition should report applied')
        end)
    end
end)

describe('Gridania arrival boundary', function()
    it('runs the Passerby boundary event and returns inside the Roost', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 2,
                quests = { { id = bahamut.quest.mainScenario.SOULS_GONE_WILD, phase = 0 } },
            })
        local blocker = p.app:scriptActorId(bahamut.zone.GRIDANIA,
            'Man0g1_Seq000_Blocker1', 'PrivateAreaMasterPast', 2)
        assert(blocker ~= 0, 'the arrival boundary must resolve from its production placement')
        -- The row must reach the client registry, or the push circle is never armed.
        p:assertQuestEnpc(bahamut.quest.mainScenario.SOULS_GONE_WILD,
            bahamut.enpcClass.ULDAH_EXIT_TRIGGER, bahamut.questIcon.HIDE)
        p:trigger(blocker, 'pushDefault', 'push'):expectSucceeded()
            :expectDelegatedEvent('processTtrBlkNml001')
        p:advanceEvent():expectSucceeded():expectEnd():expectOpcode(0x00CE)
        p:assertZone(bahamut.zone.GRIDANIA):assertPrivateAreaType(2)
        p:assertPhase(bahamut.quest.mainScenario.SOULS_GONE_WILD, 0)
    end)
end)
