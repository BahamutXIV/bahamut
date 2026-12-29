-----------------------------------
-- Spec: Monk job quests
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
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/data/instance_routes.lua')

describe('Brother from Another Mother', function()
    local questId = bahamut.quest.job.monk.BROTHER_FROM_ANOTHER_MOTHER
    local questPath = 'scripts/quests/job/mnk/01_Brother_from_Another_Mother.lua'
    local contentPath = 'scripts/instances/quests/Eastern_Thanalan/Brother_from_Another_Mother.lua'
    local contentName = 'SimpleContentMnk0j101'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorMnk0j101'
    local winSignal = 'mnk0j1ImpsDefeated'
    local uldah = bahamut.zone.ULDAH
    local thanalan = bahamut.zone.EASTERN_THANALAN
    local soul = bahamut.item.SOUL_OF_THE_MONK
    local hymn = bahamut.item.THE_KEEPERS_HYMN
    local houseAlwaysWins = bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS
    local pirates = bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES
    local progName = 'Quest[' .. questId .. ']Prog'
    -- World master lines ride 0x0166 to 0x016A with the text id at payload offset 0x04.
    local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true, [0x0169] = true, [0x016A] = true }
    local questCompleteText = 25086
    local linkpearlText = 25118
    local soulText = 25249

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The harness seeds one class level, so the Lancer level comes from the GM commands.
    local function start(zoneId, prog, opts)
        opts = opts or {}
        local quests = {}
        if prog ~= nil then
            local journal = { [0] = 0, [10] = 1 }
            quests[1] = { id = questId, phase = journal[prog] }
        end

        for _, extra in ipairs(opts.quests or {}) do
            quests[#quests + 1] = extra
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = bahamut.classId.PUG,
                level = opts.pugilist or 30,
                quests = quests,
                completed = opts.completed or { houseAlwaysWins, pirates },
                gmLevel = 4,
            })
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        chat(p, '!setjob lancer')
        chat(p, '!setplayerlevel ' .. (opts.lancer or 15))
        chat(p, '!setjob pugilist')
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
        return p:trigger(actorIn(p, thanalan, 'Mnk0j1_Battle_Entry'), 'pushDefault', 'push'):expectSucceeded()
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

    -- Accepts, takes Erik's briefing and walks into the duty, so Prog is saved as in play.
    local function enterDuty()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Gagaruna'):expectDelegatedEvent('processEventGAGARUNAStart')
        p:advanceEvent(1):expectSucceeded()
        talkTo(p, uldah, 'Erik'):expectDelegatedEvent('processEvent005')
        p:advanceEvent():expectSucceeded()
        p.player:completeZoneIn()
        chat(p, '!zone ' .. thanalan)
        p.player:completeZoneIn()
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(thanalan):assertPrivateArea(contentName, 1)
        return p
    end

    -- Runs the director from the win signal to the first closing scene.
    local function winToScene(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'no objectives line before the win')

        p:driveSignal(winSignal)
        p:assertWaitTime(5)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1)
        p:advanceTime(5):expectSucceeded()
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent010')
        assert(progOf(p) == 10, 'nothing is paid before the scenes close')
    end

    -- Returns how often each payment line went out across the three scenes.
    local function finishScenes(p)
        local seen = { soul = 0, pearl = 0, complete = 0, unbound = 0 }
        local function count()
            seen.soul = seen.soul + gameMessageCount(p, soulText)
            seen.pearl = seen.pearl + gameMessageCount(p, linkpearlText)
            seen.complete = seen.complete + gameMessageCount(p, questCompleteText)
            seen.unbound = seen.unbound + gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        end

        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent010_2_system')
        count()
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent010_3_system')
        count()
        p:advanceEvent():expectSucceeded()
        count()
        return seen
    end

    local function assertPaidOnce(p)
        p:assertNoQuest(questId)
        assert(keyItems(p, soul) == 1, 'one Soul of the Monk')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1, 'one Keeper\'s Hymn')
        chat(p, '!addactions mnk')
        assert(hasChat(p, 'Granted 4 job actions; 1 already known.'), 'Shoulder Tackle should be learned once')
    end

    local function assertUnpaid(p)
        p:assertHasQuest(questId)
        assert(progOf(p) == 10, 'the quest waits at Prog 10, got ' .. tostring(progOf(p)))
        assert(keyItems(p, soul) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 0)
    end

    it('declares the native reward, the duty and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 2661 and reward.gil == nil and reward.keyItems == nil and reward.commands == nil and
            reward.npcLinkshells == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 3020410 and reward.items[1].quantity == 1)
        assert(quest.rewards['command:learned'].commands[1] == 27108)
        assert(quest.canCompleteQuest() == false)
        local area = quest.contentAreas.imps
        assert(area.content == contentName and area.actor == 'Mnk0j101' and area.contentZoneId == thanalan and
            area.maxPartySize == 4)
        assert(quest.phases[0].markers[1] == 11221001)
        assert(quest.phases[1].markers[1] == 11221002)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Mnk0j1_Battle_Entry')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(bahamut.instance.lookup[contentName] == 'Eastern_Thanalan/Brother_from_Another_Mother')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('offers at Gagaruna and accepts into Prog 0', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Gagaruna'):expectDelegatedEvent('processEventGAGARUNAStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ERIK, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Gagaruna'):expectDelegatedEvent('processEventGAGARUNAStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    -- One walkthrough application per test: the character fixture is released between tests.
    for _, levels in ipairs({ { pugilist = 29 }, { lancer = 14 } }) do
        local label = 'Pugilist ' .. (levels.pugilist or 30) .. ' and Lancer ' .. (levels.lancer or 15)
        it('does not offer at ' .. label, function()
            local p = start(uldah, nil, levels)
            talkTo(p, uldah, 'Gagaruna'):expectNoDelegatedEvent('processEventGAGARUNAStart')
            p:assertNoQuest(questId)
        end)
    end

    local taken = {}
    for row = 1, 2 do
        it('lists both offers when Here There Be Pirates is also open, row ' .. row, function()
            local p = start(uldah, nil, { completed = { houseAlwaysWins } })
            talkTo(p, uldah, 'Gagaruna'):expectEventFn('switchEvent')
            chooseTopicRow(p, row):expectSucceeded()
            local offer = pcall(p.expectDelegatedEvent, p, 'processEventGAGARUNAStart')
                and 'processEventGAGARUNAStart' or 'processEventGagarunaStart'
            p:expectDelegatedEvent(offer)
            p:advanceEvent(1):expectSucceeded()
            local opened = p.player:hasQuest(questId) and questId or pirates
            assert(p.player:hasQuest(opened), 'the row must open an offer')
            assert(taken[opened] == nil, 'each row must open its own offer')
            taken[opened] = true
        end)
    end

    it('takes Erik\'s briefing to Prog 10 and arms the entry', function()
        local p = start(uldah, 0)
        talkTo(p, uldah, 'Erik'):expectDelegatedEvent('processEvent005')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Mnk0j1_Battle_Entry')
    end)

    for _, row in ipairs(
        {
            { npc = 'Gagaruna', prog = 0,  event = 'processEvent000_1' },
            { npc = 'Gagaruna', prog = 10, event = 'processEvent000_1' },
            { npc = 'Erik',     prog = 10, event = 'processEvent005_1' },
        }) do
        it('repeats ' .. row.npc .. '\'s reminder at Prog ' .. row.prog, function()
            local p = start(uldah, row.prog)
            talkTo(p, uldah, row.npc):expectDelegatedEvent(row.event)
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == row.prog)
        end)
    end

    -- A held step and this quest's reminder share the talk, so Gagaruna asks which.
    local reached = {}
    for row = 1, 2 do
        it('lists the reminder beside a held Pugilist step, row ' .. row, function()
            local p = start(uldah, 0, { completed = { houseAlwaysWins }, quests = { { id = pirates, phase = 90 } } })
            p.player:seedCharVar('Quest[' .. pirates .. ']Prog', 90)
            talkTo(p, uldah, 'Gagaruna'):expectEventFn('switchEvent')
            chooseTopicRow(p, row):expectSucceeded()
            local opened = pcall(p.expectDelegatedEvent, p, 'processEvent090')
                and 'processEvent090' or 'processEvent000_1'
            p:expectDelegatedEvent(opened)
            assert(reached[opened] == nil, 'each row must open its own talk')
            reached[opened] = true
        end)
    end

    for _, prog in ipairs({ 60, 70 }) do
        it('keeps Gagaruna\'s marker for Two Sides at Prog ' .. prog, function()
            local twoSides = bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP
            -- The spec state registers no quests, so both claimants of the talk are loaded here.
            bahamut.questDispatch.reset()
            for _, path in ipairs(
                {
                    'scripts/quests/class/pgl/03_Two_Sides_to_Every_Chip.lua',
                    'scripts/quests/job/mnk/01_Brother_from_Another_Mother.lua',
                }) do
                assert(loadfile(path))()
            end

            local held = { [questId] = 0, [twoSides] = prog }
            local player =
            {
                getZoneId = function() return uldah end,
                hasQuest = function(_, id) return held[id] ~= nil end,
                hasCompletedQuest = function(_, id) return id == houseAlwaysWins or id == pirates end,
                getQuest = function(_, id)
                    return held[id] and { getPhase = function() return held[id] end } or nil
                end,
                getCharVar = function(_, name)
                    return tonumber(name:match('%d+')) == twoSides and prog or 0
                end,
            }
            local sent = {}
            local npc = { setQuestGraphic = function(_, _, graphic) sent[#sent + 1] = graphic end }
            bahamut.questDispatch.applySpawnGraphic(player, npc, 'Gagaruna', false, true)
            assert(#sent == 1 and sent[1] == bahamut.questGraphic.AVAILABLE,
                'sent ' .. table.concat(sent, ','))
        end)
    end

    it('refuses the entry on another class', function()
        local p = start(thanalan, 10)
        chat(p, '!setjob lancer')
        pushEntry(p):expectDelegatedEvent('processEventChuui2')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPublicArea()
    end)

    it('refuses the entry with a full bag', function()
        local p = start(thanalan, 10)
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        pushEntry(p):expectNoDelegatedEvent('contentsJoinAskInBasaClass'):expectEnd()
        p:assertPublicArea()
    end)

    it('stays outside when the join ask is declined', function()
        local p = start(thanalan, 10)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded()
        p:assertZone(thanalan):assertPublicArea()
        assert(progOf(p) == 10)
    end)

    it('enters the duty with three imps', function()
        local p = enterDuty()
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
        local spawned = {}
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CA then
                spawned[packet.sourceId] = true
            end
        end

        -- Content member 0x40000 + the member numbers 105 to 107 of the three spawn rows.
        local base = 1073741824 + thanalan * 524288 + 0x40000
        for member = 105, 107 do
            assert(spawned[base + member], 'the zone-in must spawn member ' .. member)
        end
    end)

    it('pays each reward once, completes and returns to the open desert', function()
        local p = enterDuty()
        winToScene(p)
        local seen = finishScenes(p)
        assert(seen.soul == 1, 'the soul line')
        assert(seen.pearl == 1, 'one linkpearl line')
        assert(seen.complete == 1, 'one completion line')
        assert(seen.unbound == 1)
        p:assertZone(thanalan):assertPublicArea()

        -- The duty must not fail the finished quest afterwards.
        p.player:completeZoneIn()
        p:advanceTime(90)
        p:tickContentUpdate()
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0)
        assertPaidOnce(p)
    end)

    it('pays nothing when the bag fills during the fight', function()
        local p = enterDuty()
        p.player:completeZoneIn()
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:driveSignal(winSignal)
        p:advanceTime(5):expectSucceeded()
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectNoDelegatedEvent('processEvent010')
        p:assertZone(thanalan):assertPublicArea()
        assertUnpaid(p)
    end)

    -- A refight after an interrupted payment finds some grants already held.
    for _, held in ipairs({ 'soul', 'action', 'linkpearl', 'all three' }) do
        it('gives one of each when the ' .. held .. ' was already granted', function()
            local p = enterDuty()
            if held == 'soul' or held == 'all three' then
                chat(p, '!addkeyitem ' .. soul)
            end

            if held == 'action' or held == 'all three' then
                chat(p, '!addactions mnk')
            end

            if held == 'linkpearl' or held == 'all three' then
                chat(p, '!setnpcls 28 active')
            end

            winToScene(p)
            local seen = finishScenes(p)
            assert(seen.complete == 1)
            assert(seen.soul == ((held == 'soul' or held == 'all three') and 0 or 1))
            assert(seen.pearl == ((held == 'linkpearl' or held == 'all three') and 0 or 1))
            p:assertNoQuest(questId)
            assert(keyItems(p, soul) == 1)
            assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1)
        end)
    end

    describe('the win handler', function()
        -- Runs the director handler against recorded calls up to its end.
        local function run(overrides)
            overrides = overrides or {}
            local ops = {}
            local owned = { updateENpcs = function() end }
            local state = { sameRun = true, inDuty = true, level = true, room = true }
            local zone = { contentFinished = function() ops[#ops + 1] = { 'finished' } end }
            local env = setmetatable(
                {
                    dismissNowLoadingVeil = function() end,
                    waitForSignal = function() end,
                    wait = function() end,
                    kickEventContinue = function() ops[#ops + 1] = { 'kick' } end,
                    getWorldMaster = function() return {} end,
                    getWorldManager = function()
                        return
                        {
                            changeZone = function(_, _, _, _, _, x, y, z, rot, zoneId)
                                ops[#ops + 1] = { 'warp', x, y, z, rot, zoneId }
                            end,
                        }
                    end,
                }, { __index = _G })

            local chunk = assert(loadfile(questPath))
            setfenv(chunk, env)
            local quest = chunk()
            local player =
            {
                getQuest = function() return owned end,
                ownsContentArea = function() return overrides.owns ~= false end,
                getPrivateArea = function() return state.inDuty and { name = contentName } or nil end,
                getZone = function() return zone end,
                isDead = function() return overrides.dead == true end,
                raise = function() ops[#ops + 1] = { 'raise' } end,
                sendUserData = function() ops[#ops + 1] = { 'toast' } end,
                sendGameMessage = function(_, _, id) ops[#ops + 1] = { 'msg', id } end,
                endEvent = function() ops[#ops + 1] = { 'end' } end,
                learnCommand = function(_, id) ops[#ops + 1] = { 'learn', id } end,
                grantNpcLinkshell = function(_, id) ops[#ops + 1] = { 'pearl', id } end,
            }
            quest.meetsLevelRequirement = function() return state.level end
            quest.delegate = function(_, _, _, eventName, ...)
                ops[#ops + 1] = { eventName, ... }
                if eventName == overrides.changeAt then
                    state[overrides.change] = false
                end
            end

            quest.transition = function(_, _, spec, handle)
                assert(handle == owned)
                ops[#ops + 1] = { 'settle', spec.milestone, spec.prog.from, spec.prog.to, spec.complete }
                return 'applied'
            end

            local savedSameRun = bahamut.quest.isSameRun
            local savedReward, savedItems = bahamut.questReward, bahamut.questItems
            local checked
            bahamut.quest.isSameRun = function() return state.sameRun end
            bahamut.questReward =
            {
                check = function(_, rewards)
                    checked = rewards
                    return state.room and bahamut.invError.SUCCESS or bahamut.invError.FULL
                end,
            }
            bahamut.questItems =
            {
                giveRewardKeyItem = function(_, itemId)
                    ops[#ops + 1] = { 'soul', itemId }
                    return overrides.soul ~= false
                end,
            }
            local ok, err = pcall(quest.onEventStarted, player, {}, 'noticeEvent')
            bahamut.quest.isSameRun = savedSameRun
            bahamut.questReward, bahamut.questItems = savedReward, savedItems
            assert(ok, err)
            return ops, checked
        end

        local function names(ops)
            local found = {}
            for index, op in ipairs(ops) do
                found[index] = op[1]
            end

            return table.concat(found, ' ')
        end

        local scenes = 'processEvent010 processEvent010_2_system processEvent010_3_system'

        it('plays the scenes once in order, then pays and closes in one slice', function()
            local ops, checked = run()
            assert(names(ops) == 'end toast msg kick ' .. scenes .. ' end learn soul pearl settle msg finished warp',
                names(ops))
            assert(checked.keyItems[1] == 2000202 and checked.items[1].itemId == 3020410)
            assert(ops[6][2] == 2000202, 'the second scene names the soul')
            assert(ops[9][2] == 27108 and ops[10][2] == 2000202 and ops[11][2] == 29)
            assert(ops[12][3] == 10 and ops[12][4] == 20 and ops[12][5] == true)
            assert(ops[13][2] == bahamut.gameMessage.UNBOUND_FROM_DUTY)
            local warp = ops[15]
            assert(warp[2] == 1283.36 and warp[4] == -127.5 and warp[6] == thanalan)
        end)

        it('raises a downed starter before the scene', function()
            local ops = run({ dead = true })
            assert(names(ops):find('toast msg raise kick', 1, true), names(ops))
        end)

        it('leaves a helper uncredited', function()
            local ops = run({ owns = false })
            assert(names(ops) == 'end', names(ops))
        end)

        it('checks the key items before any grant', function()
            local ops = run({ changeAt = 'processEvent010_3_system', change = 'room' })
            assert(names(ops) == 'end toast msg kick ' .. scenes .. ' end msg finished warp', names(ops))
        end)

        it('pays nothing when the class changes during a scene', function()
            local ops = run({ changeAt = 'processEvent010', change = 'level' })
            assert(not names(ops):find('learn', 1, true) and not names(ops):find('settle', 1, true), names(ops))
        end)

        for _, change in ipairs({ 'sameRun', 'inDuty' }) do
            it('stops without paying when ' .. change .. ' is lost in a scene', function()
                local ops = run({ changeAt = 'processEvent010', change = change })
                assert(names(ops) == 'end toast msg kick processEvent010 end', names(ops))
            end)
        end

        it('does not settle without the soul', function()
            local ops = run({ soul = false })
            assert(names(ops) == 'end toast msg kick ' .. scenes .. ' end learn soul msg finished warp', names(ops))
        end)
    end)

    describe('enemy actions', function()
        local function use(caster)
            local seen = {}
            local script = bahamut.test.msq.loadFixtureScript('scripts/actions/mobskills/impish_incantations.lua')
            local action =
            {
                param = 1,
                doAction = function() seen.hit = true end,
                tryStatus = function() seen.status = true end,
            }
            caster.pushActionResult = function(_, _, amount, _, _, _, textId) seen.text, seen.amount = textId, amount end
            script.onMobWeaponSkill(caster, { actorId = 1 }, { basePotency = 100 }, action, {})
            return seen
        end

        it('fails Impish Incantations in this fight only', function()
            local spawns = bahamut.battleNpcSpawn.EASTERN_THANALAN
            for _, id in ipairs({ spawns.RUNAGATE_IMP_1, spawns.RUNAGATE_IMP_2, spawns.RUNAGATE_IMP_3 }) do
                local seen = use({ battleNpcId = id })
                assert(seen.text == 30208 and seen.amount == 0 and not seen.hit and not seen.status)
            end

            local seen = use({ battleNpcId = 0 })
            assert(seen.hit and seen.status and seen.text == nil)
        end)
    end)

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
                local at = ({ { 1279.36, -149.0 }, { 1283.36, -149.0 }, { 1281.36, -145.5 } })[#area.mobs + 1]
                local mob =
                {
                    actorId = mobBase + #spawned,
                    hp = 4050,
                    engaged = false,
                    positionX = at[1],
                    positionY = 257.0,
                    positionZ = at[2],
                    rotation = 3.142,
                }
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

            local starter =
            {
                actorId = starterId,
                dead = false,
                privateArea = nil,
                prog = 10,
                x = 1281.23,
                z = -170.937,
                positionX = 1281.23,
                positionY = 256.668,
                positionZ = -170.937,
            }
            starter.isDead = function(self) return self.dead end
            starter.raise = function(self)
                self.dead = false
                rec.ops[#rec.ops + 1] = { tag = 'raise' }
            end
            starter.eventName = ''
            starter.getEventName = function(self) return self.eventName end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return { [0] = self.x, [1] = 256.67, [2] = self.z } end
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
                local helper = { actorId = helperId, dead = false, positionX = 1281.23, positionY = 256.668, positionZ = -170.937 }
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
            assert(#phases == 1 and phases[1].phase == 1 and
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

        it('spawns the three imps and sends the entry lines in retail order', function()
            local w = load()
            local spawnIds = bahamut.battleNpcSpawn.EASTERN_THANALAN
            assert(#w.rec.spawns == 3)
            assert(w.rec.spawns[1] == spawnIds.RUNAGATE_IMP_1 and w.rec.spawns[2] == spawnIds.RUNAGATE_IMP_2 and
                w.rec.spawns[3] == spawnIds.RUNAGATE_IMP_3)
            assert(#w.rec.members == 5 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#tagged(w, 'group') == 1)

            w.tick(2)
            local messages = tagged(w, 'msg')
            assert(#messages == 2)
            assert(messages[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[1].param == bahamut.displayName.RUNAGATE_IMP and messages[1].count == 3)
            assert(messages[2].id == bahamut.gameMessage.BOUND_BY_DUTY)
            w.tick(5)
            assert(lines(w, bahamut.gameMessage.TIME_REMAINING) == 1)
        end)

        -- The imps face the entry, 22 yalms off it. Range and facing are the duty's own test.
        for _, mover in ipairs({ 'starter', 'helper' }) do
            it('engages all three when the ' .. mover .. ' comes within sight', function()
                local w = load()
                local helper = w.addHelper()
                local walker = mover == 'starter' and w.starter or helper
                w.tick(3)
                walker.positionZ = -165.0
                w.tick()
                assert(#tagged(w, 'engage') == 0, 'sixteen yalms is out of sight')
                walker.positionZ = -163.0
                w.tick()
                local engages = tagged(w, 'engage')
                assert(#engages == 3)
                for _, engage in ipairs(engages) do
                    assert(engage.target == walker.actorId)
                end
            end)
        end

        it('does not see a player behind them', function()
            local w = load()
            w.starter.positionZ = -140.0
            w.tick(3)
            assert(#tagged(w, 'engage') == 0)
        end)

        it('engages when the helper lands the first hit from out of sight', function()
            local w = load()
            w.addHelper()
            w.tick()
            w.mob(2).hp = 4000
            w.mob(2).engaged = true
            w.tick()
            assert(#tagged(w, 'engage') == 2, 'the other two join the one that was hit')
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
            w.tick(5)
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
            w.tick(6)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0)
            assert(#tagged(w, 'signal') >= 1)
        end)

        it('ends a won run whose scene never opens', function()
            local w = load()
            w.tick()
            killAll(w)
            w.tick(6)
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
            w.tick(6)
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

        it('raises a starter down at the win before signalling it', function()
            local w = load()
            w.addHelper()
            w.starter.dead = true
            w.tick()
            killAll(w)
            w.tick(10)

            local order = {}
            for _, op in ipairs(w.rec.ops) do
                if op.tag == 'raise' or op.tag == 'signal' then
                    order[#order + 1] = op.tag
                end
            end

            assert(order[1] == 'raise' and order[2] == 'signal', table.concat(order, ' '))
            assert(#tagged(w, 'raise') == 1 and #tagged(w, 'finished') == 0)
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

        it('ejects outside the entry circle when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#tagged(w, 'phase') == 0)
            w.tick(2)
            assertFailed(w, true)
            local eject = tagged(w, 'eject')[1]
            assert((eject.x - 1283.36) ^ 2 + (eject.z - -155.49) ^ 2 > 36, 'the failure spot must not re-arm the entry')
        end)

        it('warns, then tells an owner who leaves that the instance is left', function()
            local w = load()
            w.tick()
            w.starter.z = 200
            w.starter.positionZ = 200
            w.tick()
            assert(lines(w, bahamut.gameMessage.LEAVING_INSTANCE) == 1 and #tagged(w, 'finished') == 0)
            w.tick(10)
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

            assert(#w.area.mobs == 3 and w.starter.prog == 10)
        end)
    end)
end)
