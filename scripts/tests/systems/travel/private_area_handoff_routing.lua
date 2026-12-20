-----------------------------------
-- Spec: Private Area Handoff Routing
-----------------------------------

describe('PrivateAreaMasterPast handoff NPC routing (real runtime)', function()
    local gridaniaOpeningExitActorId = 0xA0FC0001

    it('talking to Gridania_Opening_Exit routes to its handoff script', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 155,
                privateArea = 'PrivateAreaMasterPast',
                privateAreaType = 1,
                quests = { { id = 110005, phase = 10 } },
            })
        p.player:seedCharVar('Quest[110005]Prog', 10)

        p:assertHasQuest(110005)
        -- One delegated event: the route hands the quest over and plays the
        -- Man0g1 scene in the same beat.
        p:trigger(gridaniaOpeningExitActorId, 'talkDefault', 'talk')
            :expectSucceeded()
            :expectDelegatedEvent('processEvent100')

        p:assertNoQuest(110005):assertHasQuest(110006)
        p:assertZone(155):assertPrivateAreaType(1)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(155):assertPrivateAreaType(2)
    end)
end)
