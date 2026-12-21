-----------------------------------
-- Spec: Playing with Fire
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

describe('Playing with Fire walkthrough', function()
    local questId = bahamut.quest.side.PLAYING_WITH_FIRE
    local questPath = 'scripts/quests/side/Playing_with_Fire.lua'
    local prefix = 'Quest[110655]'
    local hearths =
    {
        { name = 'Etc1g1_Extinguished_Hearth_1', class = 1090196, zone = bahamut.zone.NORTH_SHROUD,   x = -1538.210, y = 32.100, z = -1759.280, milestone = 'hearth:first' },
        { name = 'Etc1g1_Extinguished_Hearth_2', class = 1090197, zone = bahamut.zone.CENTRAL_SHROUD, x = -448.000,  y = 6.107,  z = -460.000,  milestone = 'hearth:second' },
        { name = 'Etc1g1_Extinguished_Hearth_3', class = 1090198, zone = bahamut.zone.CENTRAL_SHROUD, x = -192.830,  y = 3.800,  z = -628.220,  milestone = 'hearth:third' },
    }

    local function start(level)
        return bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                x = -340.550,
                y = 8.000,
                z = -1679.170,
                mainSkill = 3,
                level = level or 15,
                gmLevel = 3,
            })
    end

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function maroile(p)
        assert(p.player:gotoZone(bahamut.zone.GRIDANIA_206, -340.550, 8.000, -1679.170))
        p.player:completeZoneIn()
        local actor = p.app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Maroile')
        assert(actor ~= 0)
        return p:trigger(actor, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function accept(p)
        maroile(p):expectDelegatedEvent('processEventMaroileStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        p:assertCounter(questId, 0, 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000141) == 1)
        for _, row in ipairs(hearths) do
            p:assertQuestEnpc(questId, row.class, bahamut.questIcon.HIDE, row.name)
        end
    end

    local function pushHearth(p, index)
        local row = hearths[index]
        assert(p.player:gotoZone(row.zone, row.x, row.y, row.z))
        p.player:completeZoneIn()
        local actor = p.app:scriptActorId(row.zone, row.name)
        assert(actor ~= 0, row.name .. ' needs its production placement')
        return p:trigger(actor, 'pushDefault', 'push')
    end

    local function light(p, index)
        pushHearth(p, index):expectSucceeded():expectDelegatedEvent('processBUSH')
        p:advanceEvent():expectSucceeded():expectEnd()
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
            light(p, index)
            p:assertCounter(questId, 0, index)
        end

        p:assertPhase(questId, 1):assertQuestEnpc(questId, 1000512, bahamut.questIcon.PLATE)
        assert(p.player:getCharVar(prefix .. 'Prog') == 1)
    end

    local function finish(p)
        maroile(p):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000141) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8090402) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'the Gladiator receives EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'completion is published once')
        assert(messageCount(p, nil, 0x04, 25246) == 1, 'the retail item is awarded once')
    end

    it('pins the client hearths, markers, journal fields and 500 EXP settlement', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(questId == 110655 and quest.settlement == 'native')
        assert(reward.exp == 500 and reward.gil == nil and reward.seal_amount == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 8090402)
        assert(#reward.consume == 1 and reward.consume[1].itemId == 11000141 and reward.consume[1].quantity == 1)
        assert(reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.phases[0].enpcs[1] == 1000512)
        for index, marker in ipairs({ 11065501, 11065502, 11065503 }) do
            local enpc = quest.phases[0].enpcs[index + 1]
            assert(quest.phases[0].markers[index].marker == marker)
            assert(enpc.enpc == hearths[index].class and enpc.uniqueId == hearths[index].name)
            assert(enpc.talk == false and enpc.icon == bahamut.questIcon.HIDE and type(enpc.push) == 'function')
        end

        assert(quest.phases[1].markers[1] == 11065504 and next(quest.phases[2]) == nil)
        local player = { getItemPackage = function() return { hasItem = function() return true end } end }
        local fields = { quest.getJournalInformation(player) }
        assert(#fields == 5 and fields[1] == 1 and fields[2] == 0 and fields[3] == 0 and fields[4] == 0 and fields[5] == 3)
    end)

    it('refuses level 14 at Maroile', function()
        maroile(start(14)):expectNoDelegatedEvent('processEventMaroileStart'):assertNoQuest(questId)
    end)

    it('accepts only result 1 from Maroile', function()
        local p = start()
        maroile(p):expectDelegatedEvent('processEventMaroileStart')
        p:advanceEvent(0):expectSucceeded():assertNoQuest(questId)
        accept(p)
    end)

    it('lights distinct production hearths in any order and settles only once', function()
        local p = start()
        accept(p)
        for count, index in ipairs({ 2, 3, 1 }) do
            light(p, index)
            p:assertCounter(questId, 0, count)
            assert(p.player:getCharVar(prefix .. 'Milestone:' .. hearths[index].milestone) == 1)
            pushHearth(p, index):expectNoDelegatedEvent('processBUSH'):assertCounter(questId, 0, count)
        end

        p:assertPhase(questId, 1)
        finish(p)
        maroile(p):expectNoDelegatedEvent('processEvent010'):expectNoDelegatedEvent('processEventMaroileStart')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8090402) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, 25246) == 0)
    end)

    it('preserves a partial route and terminal report across real login replacement', function()
        local p = start()
        accept(p)
        light(p, 1)
        p:assertCounter(questId, 0, 1)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 0):assertCounter(questId, 0, 1)
        assert(p.player:getCharVar(prefix .. 'Milestone:hearth:first') == 1)
        pushHearth(p, 1):expectNoDelegatedEvent('processBUSH'):assertCounter(questId, 0, 1)
        light(p, 3)
        p:assertCounter(questId, 0, 2)
        light(p, 2)
        p:assertPhase(questId, 1):assertCounter(questId, 0, 3)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 1):assertCounter(questId, 0, 3)
        finish(p)
    end)

    it('clears objective receipts on abandonment before accepting a fresh run', function()
        local p = start()
        accept(p)
        light(p, 1)
        p:assertCounter(questId, 0, 1)
        chat(p, '!quest remove 110655')
        p:assertNoQuest(questId)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000141) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8090402) == 0)
        assert(p.player:getCharVar(prefix .. 'Milestone:hearth:first') == 0)
        accept(p)
        maroile(p):expectDelegatedEvent('processEvent000')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, 11000141) == 1)
        light(p, 1)
        p:assertCounter(questId, 0, 1):assertPhase(questId, 0)
    end)

    it('retries an interrupted hearth scene and refuses its abandoned continuation', function()
        local p = start()
        accept(p)
        pushHearth(p, 1):expectSucceeded():expectDelegatedEvent('processBUSH')
        chat(p, '!release')
        p:assertCounter(questId, 0, 0)
        light(p, 1)
        p:assertCounter(questId, 0, 1)
        pushHearth(p, 2):expectSucceeded():expectDelegatedEvent('processBUSH')
        chat(p, '!quest remove 110655')
        chat(p, '!quest add 110655')
        p:advanceEvent():expectSucceeded():assertHasQuest(questId):assertPhase(questId, 0):assertCounter(questId, 0, 0)
        assert(p.player:getCharVar(prefix .. 'Milestone:hearth:second') == 0)
    end)

    it('retries an interrupted report without relighting the hearths', function()
        local p = start()
        readyToFinish(p)
        maroile(p):expectDelegatedEvent('processEvent010')
        chat(p, '!release')
        p:assertHasQuest(questId):assertPhase(questId, 1):assertCounter(questId, 0, 3)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    -- An active terminal phase with no completion receipt is the state a failed settlement leaves behind.
    it('retries an unsettled terminal report after login and pays once', function()
        local p = start()
        readyToFinish(p)
        assert(p.player:getCharVar(prefix .. 'Milestone:completion:event') == 0)
        assert(p.player:login().succeeded)
        p:assertHasQuest(questId):assertPhase(questId, 1):assertCounter(questId, 0, 3)
        finish(p)
        maroile(p):expectNoDelegatedEvent('processEvent010')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, 8090402) == 1)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, 25246) == 0)
    end)
end)
