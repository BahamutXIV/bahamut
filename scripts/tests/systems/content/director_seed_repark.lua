-----------------------------------
-- Spec: Director Seed Repark
-----------------------------------

describe('director seed + coroutine re-park (real runtime)', function()
    local SUNDERED_SKIES = bahamut.quest.mainScenario.SUNDERED_SKIES
    local OP_EVENT_FUNCTION = 0x0130 -- StartServerOrderEventFunction (delegateEvent)
    local OP_END_EVENT = 0x0131      -- EndClientOrderEvent (player:endEvent)

    local function hasOpcode(result, opcode)
        local sends = result.clientSends
        for index = 1, #sends do
            if sends[index].opcode == opcode then
                return true
            end
        end

        return false
    end

    it('seedDirector drives the real combat-tutorial director and re-parks on playerActive', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 166,
                mainSkill = 3,
                quests = { { id = SUNDERED_SKIES, phase = 5 } },
            })
        p:assertHasQuest(SUNDERED_SKIES)

        local directorId = p:seedDirector('Quest/QuestDirectorMan0g001')
        assert(directorId ~= 0, 'seedDirector should return the director actor id')

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        assert(hasOpcode(p.last, OP_EVENT_FUNCTION),
            'the seeded director onEventStarted should delegate a client event (0x0130)')

        -- Resume emits 0x0131 and parks on playerActive.
        local advanced = p.player:updateEvent(directorId, 5)
        assert(advanced.succeeded,
            'advancing the director event should succeed, error=' .. tostring(advanced.errorName))
        assert(hasOpcode(advanced, OP_END_EVENT),
            'resuming the director should emit endEvent (0x0131) before re-parking')
        p:assertWaitSignal('playerActive')
    end)
end)
