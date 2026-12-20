-----------------------------------
-- Spec: Side quest dialogue methods the client classes define
-----------------------------------

dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')

describe('side quest client dialogue', function()
    local function start(zoneId, questId, prog)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = bahamut.classId.THM,
                level = 50,
                quests = questId and { { id = questId, phase = prog } } or {},
                gmLevel = 3,
            })
        if questId then
            p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
        end

        return p
    end

    local function talk(p, zoneId, uniqueId)
        local actorId = p.app:scriptActorId(zoneId, uniqueId)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return p:trigger(actorId, 'talkDefault', 'talk'):expectSucceeded()
    end

    it('offers Fishing for Answers through the only offer method of its class', function()
        local questId = bahamut.quest.side.FISHING_FOR_ANSWERS
        local p = start(bahamut.zone.LIMSA_LOMINSA_230)
        talk(p, bahamut.zone.LIMSA_LOMINSA_230, 'Robairlain'):expectDelegatedEvent('processEventEadbertStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId)
    end)

    it('reminds the A Call to Arms holder with the class reminder', function()
        local p = start(bahamut.zone.ULDAH_209, bahamut.quest.side.A_CALL_TO_ARMS, 0)
        talk(p, bahamut.zone.ULDAH_209, 'Fruhybolg'):expectDelegatedEvent('processEvent000')
        p:advanceEvent():expectSucceeded():expectEnd()
    end)

    it('leaves Stangyth to the airship desk after his Cutthroat Prices errand', function()
        local questId = bahamut.quest.side.CUTTHROAT_PRICES
        local p = start(bahamut.zone.ULDAH_209, questId, 1)
        talk(p, bahamut.zone.ULDAH_209, 'Stangyth'):expectNoDelegatedEvent('processEvent_005_01')
        p:assertHasQuest(questId)
    end)

    it('ends a talk quietly for an actor its default talk class has no line for', function()
        local p = start(bahamut.zone.GRIDANIA_206)
        local miniaeth = talk(p, bahamut.zone.GRIDANIA_206, 'Miniaeth_Arc'):expectEnd()
        assert(#miniaeth:eventFunctions() == 0, 'no delegated method should be sent')
    end)
end)
