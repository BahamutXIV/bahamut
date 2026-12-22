-----------------------------------
-- Spec: Proceed with Caution
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/globals/interaction/quest_items.lua')

describe('Proceed with Caution walkthrough', function()
    local questId = bahamut.quest.side.PROCEED_WITH_CAUTION
    local questPath = 'scripts/quests/side/Proceed_with_Caution.lua'
    local prefix = 'Quest[110654]'
    local watchers =
    {
        { name = 'Etc1g0_Watcher_1', class = 1090193, x = 390.000,  y = 5.000,  z = -532.000, milestone = 'watcher:first' },
        { name = 'Etc1g0_Watcher_2', class = 1090194, x = 55.000,   y = 20.500, z = -709.000, milestone = 'watcher:second' },
        { name = 'Etc1g0_Watcher_3', class = 1090195, x = -193.780, y = 3.600,  z = -995.770, milestone = 'watcher:third' },
    }

    local function start(level)
        return bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                x = -201.360,
                y = 17.990,
                z = -1469.750,
                mainSkill = 3,
                level = level or 10,
                gmLevel = 3,
            })
    end

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function sandre(p)
        assert(p.player:gotoZone(bahamut.zone.GRIDANIA_206, -201.360, 17.990, -1469.750))
        p.player:completeZoneIn()
        local actor = p.app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Sandre')
        assert(actor ~= 0)
        return p:trigger(actor, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function accept(p)
        sandre(p):expectDelegatedEvent('processEventSandreStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        p:assertCounter(questId, 0, 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000140) == 1)
        for _, row in ipairs(watchers) do
            p:assertQuestEnpc(questId, row.class, bahamut.questIcon.MAP, row.name)
        end
    end

    local function fuel(p, index)
        local row = watchers[index]
        assert(p.player:gotoZone(bahamut.zone.CENTRAL_SHROUD, row.x, row.y, row.z))
        p.player:completeZoneIn()
        local actor = p.app:scriptActorId(bahamut.zone.CENTRAL_SHROUD, row.name)
        assert(actor ~= 0, row.name .. ' needs its production placement')
        p:trigger(actor, 'talkDefault', 'talk')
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

    local function readyToFinish(p)
        accept(p)
        for index = 1, 3 do
            fuel(p, index)
            p:expectSucceeded():expectEnd():assertCounter(questId, 0, index)
        end

        p:assertPhase(questId, 1):assertQuestEnpc(questId, 1001102, bahamut.questIcon.PLATE)
        assert(p.player:getCharVar(prefix .. 'Prog') == 1)
    end

    local function finish(p)
        sandre(p):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000140) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8080617) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'the Gladiator receives EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'completion is published once')
        assert(messageCount(p, nil, 0x04, 25246) == 1, 'the retail item is awarded once')
    end

    it('pins the client actors, markers, journal fields and 300 EXP settlement', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(questId == 110654 and quest.settlement == 'native')
        assert(reward.exp == 300 and reward.gil == nil and reward.seal_amount == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 8080617)
        assert(#reward.consume == 1 and reward.consume[1].itemId == 11000140 and reward.consume[1].quantity == 1)
        assert(reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.phases[0].enpcs[1] == 1001102)
        for index, marker in ipairs({ 11065401, 11065402, 11065403 }) do
            assert(quest.phases[0].markers[index].marker == marker)
            assert(quest.phases[0].enpcs[index + 1].enpc == watchers[index].class)
            assert(quest.phases[0].enpcs[index + 1].uniqueId == watchers[index].name)
        end

        assert(quest.phases[1].markers[1] == 11065404 and next(quest.phases[2]) == nil)
        local player = { getItemPackage = function() return { hasItem = function() return true end } end }
        local fields = { quest.getJournalInformation(player) }
        assert(#fields == 5 and fields[1] == 1 and fields[2] == 0 and fields[3] == 0 and fields[4] == 0 and fields[5] == 3)
    end)

    it('refuses level 9 at Sandre', function()
        sandre(start(9)):expectNoDelegatedEvent('processEventSandreStart'):assertNoQuest(questId)
    end)

    it('accepts only result 1 from Sandre', function()
        local p = start()
        sandre(p):expectDelegatedEvent('processEventSandreStart')
        p:advanceEvent(0):expectSucceeded():assertNoQuest(questId)
        accept(p)
    end)

    it('fuels distinct production Watchers in any order and settles only once', function()
        local p = start()
        accept(p)
        for count, index in ipairs({ 3, 1, 2 }) do
            fuel(p, index)
            p:expectSucceeded():expectEnd():assertCounter(questId, 0, count)
            assert(p.player:getCharVar(prefix .. 'Milestone:' .. watchers[index].milestone) == 1)
            fuel(p, index)
            p:assertCounter(questId, 0, count)
        end

        p:assertPhase(questId, 1)
        finish(p)
        sandre(p):expectNoDelegatedEvent('processEvent010'):expectNoDelegatedEvent('processEventSandreStart')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8080617) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, 25246) == 0)
    end)

    it('preserves a partial route and terminal report across real login replacement', function()
        local p = start()
        accept(p)
        fuel(p, 2)
        p:expectSucceeded():assertCounter(questId, 0, 1)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 0):assertCounter(questId, 0, 1)
        assert(p.player:getCharVar(prefix .. 'Milestone:watcher:second') == 1)
        fuel(p, 2)
        p:assertCounter(questId, 0, 1)
        fuel(p, 1)
        p:expectSucceeded():assertCounter(questId, 0, 2)
        fuel(p, 3)
        p:expectSucceeded():assertPhase(questId, 1):assertCounter(questId, 0, 3)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 1):assertCounter(questId, 0, 3)
        finish(p)
    end)

    it('clears objective receipts on abandonment before accepting a fresh run', function()
        local p = start()
        accept(p)
        fuel(p, 1)
        p:expectSucceeded():assertCounter(questId, 0, 1)
        chat(p, '!quest remove 110654')
        p:assertNoQuest(questId)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000140) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8080617) == 0)
        assert(p.player:getCharVar(prefix .. 'Milestone:watcher:first') == 0)
        accept(p)
        sandre(p):expectDelegatedEvent('processEvent000')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000140) == 1)
        fuel(p, 1)
        p:expectSucceeded():assertCounter(questId, 0, 1):assertPhase(questId, 0)
    end)

    it('retries interrupted reports and fences a report from an abandoned run', function()
        local p = start()
        readyToFinish(p)
        sandre(p):expectDelegatedEvent('processEvent010')
        chat(p, '!release')
        p:assertHasQuest(questId):assertPhase(questId, 1)
        sandre(p):expectDelegatedEvent('processEvent010')
        chat(p, '!quest remove 110654')
        chat(p, '!quest add 110654')
        p:advanceEvent():expectSucceeded():assertHasQuest(questId):assertPhase(questId, 0)
        assert(p.player:getCharVar(prefix .. 'Prog') == 0)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
    end)

    -- An active terminal phase with no completion receipt is the state a failed settlement leaves behind.
    it('retries an unsettled terminal report after login and pays once', function()
        local p = start()
        readyToFinish(p)
        assert(p.player:getCharVar(prefix .. 'Milestone:completion:event') == 0)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 1):assertCounter(questId, 0, 3)
        finish(p)
        sandre(p):expectNoDelegatedEvent('processEvent010')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8080617) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, 25246) == 0)
    end)
end)
