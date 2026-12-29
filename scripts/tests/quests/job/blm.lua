-----------------------------------
-- Spec: Black Mage job quests
-----------------------------------

-- A --file filter that names only this spec skips the framework files.
if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/status_effect.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/tests/helpers/job_hunt.lua')

describe('Hearing Voices', function()
    local questId = bahamut.quest.job.blackMage.HEARING_VOICES
    local questPath = 'scripts/quests/job/blm/01_Hearing_Voices.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Hearing_Voices.lua'
    local contentName = 'SimpleContentBlm0j101'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorBlm0j101'
    local winSignal = 'blm0j1GnatsDefeated'
    local uldah = bahamut.zone.ULDAH_209
    local thanalan = bahamut.zone.WESTERN_THANALAN
    local soul = bahamut.item.SOUL_OF_THE_BLACK_MAGE
    local gem = bahamut.item.GEM_OF_SHATOTTO
    local hymn = bahamut.item.THE_KEEPERS_HYMN
    local cityQuest = bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET
    local bigPayback = bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK
    local revelry = bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY
    local progName = 'Quest[' .. questId .. ']Prog'
    -- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
    local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true, [0x0169] = true, [0x016A] = true }
    local questCompleteText = 25086
    local journalUpdatedText = 25116
    local keyItemText = 25117
    local soulText = 25249

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The harness seeds one class level, so the Pugilist level comes from the GM commands.
    local function start(zoneId, prog, opts)
        opts = opts or {}
        local quests = {}
        if prog ~= nil then
            local journal = { [0] = 0, [10] = 1, [20] = 2 }
            quests[1] = { id = questId, phase = journal[prog] }
        end

        for _, extra in ipairs(opts.quests or {}) do
            quests[#quests + 1] = extra
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = bahamut.classId.THM,
                level = opts.thaumaturge or 30,
                x = opts.at and opts.at.x,
                y = opts.at and opts.at.y,
                z = opts.at and opts.at.z,
                quests = quests,
                completed = opts.completed or {},
                gmLevel = 4,
            })
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        chat(p, '!setjob pugilist')
        chat(p, '!setplayerlevel ' .. (opts.pugilist or 15))
        chat(p, '!setjob thaumaturge')
        return p
    end

    local function actorIn(p, zoneId, uniqueId)
        local actorId = p.app:scriptActorId(zoneId, uniqueId)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function talkTo(p, zoneId, uniqueId)
        return p:trigger(actorIn(p, zoneId, uniqueId), 'talkDefault', 'talk'):expectSucceeded()
    end

    local function pushEntry(p)
        return p:trigger(actorIn(p, thanalan, 'Blm0j1_Battle_Entry'), 'pushDefault', 'push'):expectSucceeded()
    end

    -- Answers the switchEvent topic list with (nav 0, row).
    local function chooseTopicRow(p, row)
        p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, row })
        return p
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function gameMessageCount(p, textId)
        local count = 0
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if messageOpcodes[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId then
                count = count + 1
            end
        end

        return count
    end

    local function keyItems(p, itemId)
        return p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, itemId)
    end

    -- The GM echo (SendMessage, opcode 0x0003) reports how many job actions were already known.
    local function hasChat(p, expected)
        for sendIndex = 1, #p.last.clientSends do
            local send = p.last.clientSends[sendIndex]
            if send.opcode == 0x0003 then
                local text = {}
                for index = 0x25, 0x24 + 0x200 do
                    local byte = send.payload[index]
                    if not byte or byte == 0 then
                        break
                    end

                    text[#text + 1] = string.char(byte)
                end

                if table.concat(text) == expected then
                    return true
                end
            end
        end

        return false
    end

    local function enterDuty()
        local p = start(thanalan, 0)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(thanalan):assertPrivateArea(contentName, 1)
        return p
    end

    -- Runs the director from the win signal to the scene after the objectives line.
    local function winToScene(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)

        p:driveSignal(winSignal)
        p:assertWaitTime(5)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1)
        p:advanceTime(5):expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent010')
        assert(progOf(p) == 0, 'Prog waits for the scene to close')
    end

    -- Native settlement reads the saved progress, which a seeded variable never writes.
    local function atTurnIn()
        local p = enterDuty()
        winToScene(p)
        p:advanceEvent():expectSucceeded()
        p.player:completeZoneIn()
        chat(p, '!zone ' .. uldah)
        p.player:completeZoneIn()
        p:assertZone(uldah)
        assert(progOf(p) == 10)
        return p
    end

    local function playTurnIn(p)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
    end

    local function assertPaidOnce(p)
        p:assertNoQuest(questId)
        assert(keyItems(p, soul) == 1, 'one Soul of the Black Mage')
        assert(keyItems(p, gem) == 0, 'the gem does not outlive the quest')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1, 'one Keeper\'s Hymn')
        chat(p, '!addactions blm')
        assert(hasChat(p, 'Granted 4 job actions; 1 already known.'), 'Convert should be learned once')
    end

    local function assertUnpaid(p)
        p:assertHasQuest(questId)
        assert(progOf(p) == 10, 'the turn-in waits at Prog 10, got ' .. tostring(progOf(p)))
        assert(keyItems(p, soul) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 0)
    end

    it('declares the native reward, the duty and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 2661 and reward.gil == nil and reward.keyItems == nil and reward.commands == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 3020410 and reward.items[1].quantity == 1)
        assert(quest.rewards['command:learned'].commands[1] == 27305)
        local area = quest.contentAreas.gnats
        assert(area.content == contentName and area.actor == 'Blm0j101' and area.contentZoneId == thanalan and
            area.maxPartySize == 4)
        assert(quest.phases[0].markers[1] == 11223002)
        assert(quest.phases[1].markers[1] == 11223001)
        local trigger = quest.phases[0].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Blm0j1_Battle_Entry')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Hearing_Voices')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('offers at Yayake and accepts into Prog 0 with the entry armed', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.YAYAKE, 0)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    -- One walkthrough application per test: the character fixture is released between tests.
    for _, levels in ipairs({ { thaumaturge = 29 }, { pugilist = 14 } }) do
        local label = 'Thaumaturge ' .. (levels.thaumaturge or 30) .. ' and Pugilist ' .. (levels.pugilist or 15)
        it('does not offer at ' .. label, function()
            local p = start(uldah, nil, levels)
            talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEventYayakeStart')
            p:assertNoQuest(questId)
        end)
    end

    local taken = {}
    for row = 1, 2 do
        it('lists both offers when Revelry in Rivalry is also open, row ' .. row, function()
            local p = start(uldah, nil, { completed = { cityQuest, bigPayback } })
            talkTo(p, uldah, 'Yayake'):expectEventFn('switchEvent')
            chooseTopicRow(p, row):expectSucceeded():expectDelegatedEvent('processEventYayakeStart')
            p:advanceEvent(1):expectSucceeded()
            local opened = p.player:hasQuest(questId) and questId or revelry
            assert(p.player:hasQuest(opened), 'the row must open an offer')
            assert(taken[opened] == nil, 'each row must open its own offer')
            taken[opened] = true
        end)
    end

    it('lists the reminder beside an open offer', function()
        local p = start(uldah, 0, { completed = { cityQuest, bigPayback } })
        talkTo(p, uldah, 'Yayake'):expectEventFn('switchEvent')
    end)

    -- The spawn hook marks Yayake last, so the offer must not replace the held turn-in.
    it('keeps Revelry\'s turn-in marker on Yayake beside the offer', function()
        local p = start(uldah, nil,
            {
                completed = { cityQuest, bigPayback },
                quests = { { id = revelry, phase = 30 } },
                at = { x = -292.890, y = 206.460, z = 219.880 },
            })
        p.player:seedCharVar('Quest[' .. revelry .. ']Prog', 30)
        p.last = p.player:completeZoneIn()
        p:expectSucceeded():expectQuestGraphic(actorIn(p, uldah, 'Yayake'), bahamut.questGraphic.COMPLETE)
    end)

    -- Revelry in Rivalry held at a Yayake step, beside the Black Mage offer or reminder.
    for _, held in ipairs(
        {
            { prog = 22, event = 'processEvent035' },
            { prog = 30, event = 'processEvent050' },
        }) do
        for _, blm in ipairs(
            {
                { label = 'the offer',    event = 'processEventYayakeStart' },
                { label = 'the reminder', prog = 0,                         event = 'processEventYayake000Follow' },
            }) do
            local reached = {}
            for row = 1, 2 do
                it('lists Revelry at Prog ' .. held.prog .. ' beside ' .. blm.label .. ', row ' .. row, function()
                    local p = start(uldah, blm.prog,
                        {
                            completed = { cityQuest, bigPayback },
                            quests = { { id = revelry, phase = held.prog } },
                        })
                    p.player:seedCharVar('Quest[' .. revelry .. ']Prog', held.prog)
                    talkTo(p, uldah, 'Yayake'):expectEventFn('switchEvent')
                    chooseTopicRow(p, row):expectSucceeded()
                    local opened = pcall(p.expectDelegatedEvent, p, held.event) and held.event or blm.event
                    p:expectDelegatedEvent(opened)
                    assert(reached[opened] == nil, 'each row must open its own talk')
                    reached[opened] = true
                end)
            end
        end
    end

    it('repeats Yayake\'s reminder at Prog 0', function()
        local p = start(uldah, 0)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayake000Follow')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 0)
    end)

    for _, row in ipairs(
        {
            { 'Kazagg_Chah',                 'Kazaggchah' },
            { 'Dozol_Meloc',                 'Dozolmeloc' },
            { '269th_Order_Mendicant_Da_Za', 'Daza' },
        }) do
        for _, step in ipairs({ { 0, '000' }, { 10, '010' } }) do
            it('plays the optional talk at ' .. row[1] .. ' at Prog ' .. step[1], function()
                local p = start(thanalan, step[1])
                talkTo(p, thanalan, row[1]):expectDelegatedEvent('processEvent' .. row[2] .. step[2] .. 'Follow')
                p:advanceEvent():expectSucceeded()
                assert(progOf(p) == step[1])
            end)
        end
    end

    it('stays outside when the join ask is declined', function()
        local p = start(thanalan, 0)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded()
        p:assertZone(thanalan):assertPublicArea()
        assert(progOf(p) == 0)
    end)

    it('enters the duty with three gnats', function()
        local p = enterDuty()
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
        local spawned = {}
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CA then
                spawned[packet.sourceId] = true
            end
        end

        -- Content member 0x40000 + the member numbers 119 to 121 of the three spawn rows.
        local base = 1073741824 + thanalan * 524288 + 0x40000
        for member = 119, 121 do
            assert(spawned[base + member], 'the zone-in must spawn member ' .. member)
        end
    end)

    it('advances to Prog 10 and returns to the open desert on the win', function()
        local p = enterDuty()
        winToScene(p)
        assert(gameMessageCount(p, keyItemText) == 0)

        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'the line is sent once per win')
        assert(gameMessageCount(p, journalUpdatedText) == 1)
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
        assert(gameMessageCount(p, keyItemText) == 0, 'the scene itself announces the gem')
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10)
        assert(keyItems(p, gem) == 1)
        p:assertZone(thanalan):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Blm0j1_Battle_Entry')
    end)

    it('pays each reward once and completes', function()
        local p = atTurnIn()
        assert(keyItems(p, gem) == 1)
        playTurnIn(p)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assert(gameMessageCount(p, keyItemText) == 0)
        assertPaidOnce(p)

        talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEvent020')
    end)

    it('announces the soul with its own line', function()
        local p = atTurnIn()
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, soulText) == 1)
    end)

    for _, learned in ipairs({ false, true }) do
        it('repeats harmlessly after a turn-in cut off, action held: ' .. tostring(learned), function()
            local p = atTurnIn()
            chat(p, '!addkeyitem ' .. soul)
            if learned then
                chat(p, '!addactions blm')
            end

            playTurnIn(p)
            p:assertNoQuest(questId)
            assert(keyItems(p, soul) == 1)
            assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1)
        end)
    end

    it('changes nothing with a full bag', function()
        local p = start(uldah, 10)
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEvent020'):expectEnd()
        assertUnpaid(p)
    end)

    it('refuses the turn-in on another class', function()
        local p = start(uldah, 10)
        chat(p, '!setjob pugilist')
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventChuui2')
            :expectNoDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        assertUnpaid(p)
    end)

    it('pays nothing when the class changes during a scene', function()
        local p = start(uldah, 10)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEvent020')
        chat(p, '!setjob pugilist')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assertUnpaid(p)
    end)

    describe('enemy actions', function()
        local function cast(path, hook, caster)
            local seen = {}
            local script = bahamut.test.msq.loadFixtureScript(path)
            local action =
            {
                doAction = function() seen.hit = true end,
                tryStatus = function() seen.status = true end,
                doActionNoDamage = function() seen.noDamage = true end,
            }
            local params = { basePotency = 100 }
            script[hook](caster, {}, params, action, {})
            return seen, params
        end

        it('puts Shock on the target at 4 a tick', function()
            local saved = bahamut.actions
            local seen
            bahamut.actions = { potencyHitAndStatus = function(_, _, params) seen = params end }
            local ok, err = pcall(cast, 'scripts/actions/spells/shock.lua', 'onSpellCast', { isPlayer = false })
            bahamut.actions = saved
            assert(ok, err)
            assert(seen.statusId == 223150 and seen.statusMagnitude == 4)
        end)

        it('inflicts no status with Shockbreath in this fight only', function()
            local spawns = bahamut.battleNpcSpawn.WESTERN_THANALAN
            for _, id in ipairs({ spawns.GUANO_GNAT_1, spawns.GUANO_GNAT_2, spawns.GUANO_GNAT_3 }) do
                local seen = cast('scripts/actions/mobskills/shockbreath.lua', 'onMobWeaponSkill', { battleNpcId = id })
                assert(seen.hit and not seen.status)
            end

            local seen = cast('scripts/actions/mobskills/shockbreath.lua', 'onMobWeaponSkill', { battleNpcId = 0 })
            assert(seen.hit and seen.status)
        end)
    end)

    -- A helper on the same step shares the director but owns no content area.
    for _, owns in ipairs({ false, true }) do
        it('waits for the win only as the starter, owner: ' .. tostring(owns), function()
            local waited = {}
            local advanced = 0
            local activeQuest = { updateENpcs = function() end }
            local env = setmetatable(
                {
                    dismissNowLoadingVeil = function() end,
                    waitForSignal = function(name)
                        waited[#waited + 1] = name
                        coroutine.yield()
                    end,
                }, { __index = _G })

            local chunk = assert(loadfile('scripts/quests/job/blm/01_Hearing_Voices.lua'))
            setfenv(chunk, env)
            local loaded = chunk()
            loaded.advanceTo = function() advanced = advanced + 1 end
            local savedIsSameRun = bahamut.quest.isSameRun
            bahamut.quest.isSameRun = function() return true end

            local player =
            {
                getQuest = function() return activeQuest end,
                endEvent = function() end,
                ownsContentArea = function() return owns end,
            }
            local run = coroutine.create(loaded.onEventStarted)
            local ok, err = coroutine.resume(run, player, {}, 'noticeEvent')
            bahamut.quest.isSameRun = savedIsSameRun

            assert(ok, err)
            assert(#waited == (owns and 1 or 0))
            assert(advanced == 0)
            assert(coroutine.status(run) == (owns and 'suspended' or 'dead'))
        end)
    end

    describe('duty content script', function()
        local starterId = 0x100
        local helperId = 0x200
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001

        local function load()
            local rec = { ops = {}, spawns = {}, members = {} }
            local spawned = {}
            local area
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #spawned, hp = 4050, engaged = false }
                mob.changeState = function() end
                mob.getHP = function(self) return self.hp end
                mob.getMaxHP = function() return 4050 end
                mob.isEngaged = function(self) return self.engaged end
                spawned[#spawned + 1] = mob
                area.mobs[#area.mobs + 1] = mob
                return mob
            end
            worldManager.warpToPublicArea = function(_, _, x, y, z, rot)
                rec.ops[#rec.ops + 1] = { tag = 'eject', x = x, y = y, z = z, rot = rot }
            end

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    sendSignal = function(name)
                        rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
                    end,
                    bahamut = setmetatable(
                        {
                            ally =
                            {
                                engageTarget = function(actor, target)
                                    actor.engaged = true
                                    rec.ops[#rec.ops + 1] = { tag = 'engage', actor = actor.actorId, target = target.actorId }
                                end,
                            },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil, prog = 0, x = -828.54, z = -59.15 }
            starter.isDead = function(self) return self.dead end
            starter.raise = function(self)
                rec.ops[#rec.ops + 1] = { tag = 'raise' }
                self.dead = false
            end
            starter.eventName = ''
            starter.getEventName = function(self) return self.eventName end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return { [0] = self.x, [1] = 120.15, [2] = self.z } end
            starter.run = { valid = true, isValid = function(self) return self.valid end }
            starter.getQuest = function(self, id)
                return id == questId and self.run.valid and self.run or nil
            end
            starter.getActorInInstance = function(_, actorId)
                return spawned[actorId - mobBase + 1]
            end

            local director = {}
            director.addMember = function(_, member) rec.members[#rec.members + 1] = member end
            director.startContentGroup = function() rec.ops[#rec.ops + 1] = { tag = 'group' } end

            area = { contentAreaId = 1, runId = 1, players = { starter }, mobs = {} }
            area.getPlayers = function(self)
                local index = 0
                return function()
                    repeat
                        index = index + 1
                    until self.players[index] == nil or not self.players[index].dead
                    return self.players[index]
                end
            end
            area.getMobs = function(self) return self.mobs end
            area.sendGameMessage = function(_, _, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param, count = count }
            end
            area.setQuestPhase = function(_, questActorId, phase)
                rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase }
            end
            area.contentFinished = function() rec.ops[#rec.ops + 1] = { tag = 'finished' } end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = contentName, type = 1 }

            local w = { rec = rec, area = area, starter = starter, director = director, content = content }
            w.tick = function(count)
                for _ = 1, count or 1 do
                    content.onUpdate(starter, area)
                end
            end
            w.addHelper = function()
                local helper = { actorId = helperId, dead = false }
                area.players[#area.players + 1] = helper
                return helper
            end
            w.kill = function(index)
                local mob = spawned[index]
                mob.hp = 0
                for position, live in ipairs(area.mobs) do
                    if live == mob then
                        table.remove(area.mobs, position)
                        break
                    end
                end
            end
            w.mob = function(index) return spawned[index] end
            return w
        end

        local function tagged(w, tag)
            local found = {}
            for _, op in ipairs(w.rec.ops) do
                if op.tag == tag then
                    found[#found + 1] = op
                end
            end

            return found
        end

        local function lines(w, textId)
            local count = 0
            for _, op in ipairs(tagged(w, 'msg')) do
                if op.id == textId then
                    count = count + 1
                end
            end

            return count
        end

        local function assertFailed(w, ejected)
            local phases = tagged(w, 'phase')
            assert(#phases == 1 and phases[1].phase == 0 and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + questId,
                'a failure restores the duty step once')
            assert(lines(w, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
            assert(#tagged(w, 'finished') == 1)
            assert(#tagged(w, 'eject') == (ejected and 1 or 0))
            assert(#tagged(w, 'signal') == 0, 'a failure never raises the win')
        end

        local function killAll(w)
            for index = 1, 3 do
                w.kill(index)
            end
        end

        it('spawns the three gnats and sends the entry lines in retail order', function()
            local w = load()
            local spawnIds = bahamut.battleNpcSpawn.WESTERN_THANALAN
            assert(#w.rec.spawns == 3)
            assert(w.rec.spawns[1] == spawnIds.GUANO_GNAT_1 and w.rec.spawns[2] == spawnIds.GUANO_GNAT_2 and
                w.rec.spawns[3] == spawnIds.GUANO_GNAT_3)
            assert(#w.rec.members == 5 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#tagged(w, 'group') == 1)

            w.tick(2)
            local messages = tagged(w, 'msg')
            assert(#messages == 2)
            assert(messages[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[1].param == bahamut.displayName.GUANO_GNAT_3200609 and messages[1].count == 3)
            assert(messages[2].id == bahamut.gameMessage.BOUND_BY_DUTY)
            w.tick(5)
            assert(lines(w, bahamut.gameMessage.TIME_REMAINING) == 1)
        end)

        it('stands idle until one is hit, then all three engage', function()
            local w = load()
            w.tick(10)
            assert(#tagged(w, 'engage') == 0)
            w.mob(3).hp = 4000
            w.tick()
            local engages = tagged(w, 'engage')
            assert(#engages == 3, 'the whole group answers the first hit')
            for _, engage in ipairs(engages) do
                assert(engage.target == starterId)
            end

            w.tick(3)
            assert(#tagged(w, 'engage') == 3, 'an engaged enemy is left alone')
        end)

        it('wins only when all three are down', function()
            local w = load()
            w.tick()
            w.kill(1)
            w.kill(2)
            w.tick(20)
            assert(#tagged(w, 'signal') == 0, 'two deaths do not win')
            w.kill(3)
            w.tick(3)
            assert(#tagged(w, 'signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = tagged(w, 'signal')
            assert(#signals == 1 and signals[1].name == winSignal)

            w.starter.dead = true
            w.tick(3)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0, 'a won fight does not fail')
        end)

        it('does not time out a run won at the end of the clock', function()
            local w = load()
            w.tick(30 * 60 - 2)
            killAll(w)
            w.tick(20)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0)
        end)

        it('takes a last kill in the final second over the clock and a knockout', function()
            local w = load()
            w.tick(30 * 60 - 1)
            killAll(w)
            w.starter.dead = true
            w.tick(5)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0)
            assert(#tagged(w, 'signal') >= 1)
        end)

        it('ends a won run whose scene never opens', function()
            local w = load()
            w.tick()
            killAll(w)
            w.tick(4)
            assert(#tagged(w, 'signal') == 1)
            w.tick(59)
            assert(#tagged(w, 'finished') == 0, 'the deadline covers the wait before the scene')
            w.tick(2)
            assert(#tagged(w, 'finished') == 1 and #tagged(w, 'eject') == 1)
        end)

        it('keeps a won run whose scene is still open past the deadline', function()
            local w = load()
            w.tick()
            killAll(w)
            w.tick(4)
            w.starter.eventName = 'noticeEvent'
            w.tick(900)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0)
        end)

        it('goes on while a helper stands, and fails on a full wipe', function()
            local w = load()
            local helper = w.addHelper()
            w.mob(1).engaged = true
            w.tick()
            w.starter.dead = true
            for index = 1, 3 do
                w.mob(index).engaged = false
            end

            w.tick()
            local engages = tagged(w, 'engage')
            assert(engages[#engages].target == helperId)
            assert(#tagged(w, 'finished') == 0)

            helper.dead = true
            w.tick()
            assertFailed(w, false)
        end)

        it('raises the win when a helper lands every kill', function()
            local w = load()
            w.addHelper()
            w.starter.dead = true
            w.tick()
            killAll(w)
            w.tick(10)
            local signals = tagged(w, 'signal')
            assert(#signals >= 1 and signals[1].name == winSignal)
            assert(#tagged(w, 'finished') == 0)
        end)

        it('raises a starter down when a helper lands the last kill', function()
            local w = load()
            w.addHelper()
            w.tick()
            w.starter.dead = true
            killAll(w)
            w.tick(10)
            assert(#tagged(w, 'raise') == 1 and not w.starter.dead)
            assert(#tagged(w, 'signal') >= 1 and #tagged(w, 'finished') == 0)
        end)

        it('ejects outside the entry circle when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#tagged(w, 'phase') == 0)
            w.tick(2)
            assertFailed(w, true)
            local eject = tagged(w, 'eject')[1]
            assert((eject.x - -828.54) ^ 2 + (eject.z - -59.15) ^ 2 > 36, 'the failure spot must not re-arm the entry')
        end)

        it('warns, then tells an owner who leaves that the instance is left', function()
            local w = load()
            w.tick()
            w.starter.z = 200
            w.tick()
            assert(lines(w, bahamut.gameMessage.LEAVING_INSTANCE) == 1 and #tagged(w, 'finished') == 0)
            w.tick(5)
            assertFailed(w, true)

            local order = {}
            for _, op in ipairs(tagged(w, 'msg')) do
                if op.id == bahamut.gameMessage.LEAVING_INSTANCE or
                    op.id == bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE or
                    op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
                    order[#order + 1] = op.id
                end
            end

            assert(table.concat(order, ' ') == '34109 34110 50012', table.concat(order, ' '))
        end)

        it('spawns three again on the attempt after a failure', function()
            local w = load()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)

            w.area.runId = 2
            w.area.mobs = {}
            w.content.onCreate(w.starter, w.area, w.director)
            assert(#w.rec.spawns == 6)
            for index = 1, 3 do
                assert(w.rec.spawns[index + 3] == w.rec.spawns[index])
            end

            assert(#w.area.mobs == 3 and w.starter.prog == 0)
        end)
    end)
end)

bahamut.test.jobHunt.describe(
    {
        title = 'A Time to Kill',
        path = 'scripts/quests/job/blm/02_A_Time_to_Kill.lua',
        questId = bahamut.quest.job.blackMage.A_TIME_TO_KILL,
        unlockId = bahamut.quest.job.blackMage.HEARING_VOICES,
        classId = bahamut.classId.THM,
        className = 'thaumaturge',
        secondaryId = bahamut.classId.PUG,
        jobId = bahamut.jobId.BLM,
        jobName = 'blm',
        jobKey = 'blm',
        commandId = 27319,
        targetId = 2105513,
        otherId = 2100309,
        pearlRow = 31,
        zoneId = bahamut.zone.ULDAH_209,
        giver = 'Lalai',
        offerEvent = 'processEventLALAIStart',
        reminderEvent = 'processEvent000_LALAI',
    })
