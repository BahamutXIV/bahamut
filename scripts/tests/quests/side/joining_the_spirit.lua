-----------------------------------
-- Spec: Joining the Spirit
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/inv_error.lua')

describe('Joining the Spirit walkthrough', function()
    local questId = bahamut.quest.side.JOINING_THE_SPIRIT
    local questPath = 'scripts/quests/side/Joining_the_Spirit.lua'
    local prefix = 'Quest[110813]'

    local function start(level, classId)
        return bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.CENTRAL_THANALAN,
                x = 255.596,
                y = 248.700,
                z = -1030.060,
                mainSkill = classId or bahamut.classId.MIN,
                level = level or 18,
                gmLevel = 3,
            })
    end

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        return p:expectSucceeded()
    end

    local function kokosamu(p)
        local actor = p.app:scriptActorId(bahamut.zone.CENTRAL_THANALAN, 'Kokosamu')
        assert(actor ~= 0, 'Kokosamu needs his production placement')
        return p:trigger(actor, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function messageCount(p, opcode, offset, textId)
        local found = 0
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if (opcode == nil and packet.opcode >= 0x0166 and packet.opcode <= 0x0168 or packet.opcode == opcode) and
                packet.payload[offset + 1] + packet.payload[offset + 2] * 256 == textId then
                found = found + 1
            end
        end

        return found
    end

    local function accept(p)
        kokosamu(p):expectDelegatedEvent('processEventKokosamuStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        assert(messageCount(p, 0x0139, 0x2E, 33926) == 1, 'Fingerprints of the Gods is learned once')
        assert(p.player:getCharVar(prefix .. 'Milestone:catalyst:award') == 0)
        p:assertQuestEnpc(questId, 1001729, bahamut.questIcon.NONE)
    end

    -- The Lua test API has no native DOL step driver; seed the receipt for settlement coverage.
    local function readyToFinish(p)
        chat(p, '!quest reset 110813 1'):assertHasQuest(questId):assertPhase(questId, 1)
        p.player:seedCharVar(prefix .. 'Milestone:catalyst:award', 1)
    end

    local function finish(p)
        kokosamu(p):expectDelegatedEvent('processEvent_005')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33921) == 1, 'the reward EXP arrives once')
        -- The reward row carries the Miner class id as its param, then hitNum 1.
        assert(messageCount(p, 0x0139, 0x34, bahamut.classId.MIN + 256) == 1)
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'completion is published once')
        assert(messageCount(p, nil, 0x04, 25246) == 0, 'the reward has no item or gil grant')
    end

    it('pins Kokosamu, the catalyst markers and the 780 EXP settlement', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(questId == 110813 and quest.settlement == 'native')
        assert(reward.exp == 780 and reward.items == nil and reward.gil == nil and reward.seal_amount == nil)
        assert(reward.consume == nil, 'the gathered catalyst is not handed in')
        assert(quest.phases[0].enpcs[1] == 1001729 and quest.phases[0].markers[1] == 11211202)
        assert(quest.phases[1].enpcs[1].enpc == 1001729 and quest.phases[1].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.phases[1].markers[1] == 11211201 and next(quest.phases[2]) == nil)
        assert(bahamut.action.FINGERPRINTS_OF_THE_GODS == 29742)
    end)

    it('requires the active gathering class to be level 18', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        for _, classId in ipairs({ bahamut.classId.MIN, bahamut.classId.BTN, bahamut.classId.FSH, bahamut.classId.GLA }) do
            for _, level in ipairs({ 17, 18, 19 }) do
                local player =
                {
                    hasQuest = function() return false end,
                    hasCompletedQuest = function() return false end,
                    getClass = function() return classId end,
                    isDiscipleOfLand = function() return classId ~= bahamut.classId.GLA end,
                    getClassLevel = function() return level end,
                }
                assert(quest.canAcceptQuest(player) == (classId ~= bahamut.classId.GLA and level >= 18))
            end
        end

        kokosamu(start(17)):expectNoDelegatedEvent('processEventKokosamuStart'):assertNoQuest(questId)
    end)

    it('refuses a level 18 Disciple of War', function()
        kokosamu(start(18, bahamut.classId.GLA)):expectNoDelegatedEvent('processEventKokosamuStart'):assertNoQuest(questId)
    end)

    it('accepts only result 1 and teaches Fingerprints of the Gods', function()
        local p = start()
        kokosamu(p):expectDelegatedEvent('processEventKokosamuStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33926) == 0)
        accept(p)
    end)

    it('keeps reminders and inventory catalyst grants at sequence 0', function()
        local p = start()
        accept(p)
        chat(p, '!additem 10013006 1 1')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, bahamut.item.CARBONIZED_MATTER) == 1)
        for _ = 1, 2 do
            kokosamu(p):expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent('processEvent_005')
            p:advanceEvent():expectSucceeded():expectEnd():assertPhase(questId, 0)
            assert(p.player:getCharVar(prefix .. 'Prog') == 0)
            assert(p.player:getCharVar(prefix .. 'Milestone:catalyst:award') == 0)
            assert(messageCount(p, 0x0139, 0x2E, 33926) == 0)
        end
    end)

    it('refuses a sequence 1 report without its catalyst receipt', function()
        local p = start()
        chat(p, '!quest reset 110813 1')
        kokosamu(p):expectNoDelegatedEvent('processEvent_005'):assertHasQuest(questId):assertPhase(questId, 1)
        assert(messageCount(p, 0x0139, 0x2E, 33921) == 0)
    end)

    it('holds the report while another class is active and pays once as a Miner again', function()
        local p = start()
        readyToFinish(p)
        chat(p, '!setjob gladiator')
        kokosamu(p):expectNoDelegatedEvent('processEvent_005')
        p:assertHasQuest(questId):assertPhase(questId, 1)
        assert(p.player:getCharVar(prefix .. 'Prog') == 1, 'an off-class talk keeps Prog 1')
        assert(p.player:getCharVar(prefix .. 'Milestone:catalyst:award') == 1, 'an off-class talk keeps the receipt')
        assert(messageCount(p, 0x0139, 0x2E, 33921) == 0, 'no EXP for the off-class talk')
        assert(messageCount(p, nil, 0x04, 25086) == 0, 'completion is not published off class')

        chat(p, '!setjob miner')
        finish(p)
    end)

    it('settles a catalyst receipt once and retains completion across login', function()
        local p = start()
        readyToFinish(p)
        finish(p)
        assert(p.player:login().succeeded)
        kokosamu(p):expectNoDelegatedEvent('processEvent_005'):expectNoDelegatedEvent('processEventKokosamuStart')
        assert(messageCount(p, 0x0139, 0x2E, 33921) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('retries an interrupted report and refuses an abandoned continuation', function()
        local p = start()
        readyToFinish(p)
        kokosamu(p):expectDelegatedEvent('processEvent_005')
        chat(p, '!release'):assertHasQuest(questId):assertPhase(questId, 1)
        kokosamu(p):expectDelegatedEvent('processEvent_005')
        chat(p, '!quest remove 110813')
        chat(p, '!quest add 110813')
        p:advanceEvent():expectSucceeded():assertHasQuest(questId):assertPhase(questId, 0)
        assert(p.player:getCharVar(prefix .. 'Milestone:catalyst:award') == 0)
        assert(messageCount(p, 0x0139, 0x2E, 33921) == 0)
        kokosamu(p):expectDelegatedEvent('processEvent_000')
        p:advanceEvent():expectSucceeded():expectEnd():assertPhase(questId, 0)
    end)
end)
