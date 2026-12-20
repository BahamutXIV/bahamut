-----------------------------------
-- Spec: Walkthrough DSL Contract
-----------------------------------

describe('walkthrough DSL MSQ verb contract', function()
    it('seeds quest phase + flags and reads them back', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                sessionId = 0x100,
                quests = { { id = 110001, phase = 10, flags = 0x5 } },
            })
        assert(player:login().succeeded, 'login should process')

        assert(player:questPhase(110001) == 10,
            'seeded phase 10 should read back')
        assert(player:questFlag(110001, 0),
            'flag bit 0 (0x5) should be set')
        assert(not player:questFlag(110001, 1),
            'flag bit 1 (0x5) should be clear')
        assert(player:questFlag(110001, 2),
            'flag bit 2 (0x5) should be set')
    end)
end)
