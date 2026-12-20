-----------------------------------
-- Spec: Interaction NPC Base
-----------------------------------

describe('interaction bases', function()
    describe('Npc server-driven event chain', function()
        local kickClientOrderEvent = 0x012F

        it('dispatches a kickEvent for an Npc-derived actor id', function()
            local app = bahamut.test.newApplication()
            local player = app:newPlayer(0x100)
            local loginResult = player:login()
            assert(loginResult.succeeded,
                'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

            local result = player:kickEvent(0x300, 'onTalk', 0, {})
            assert(result.succeeded,
                'kickEvent onTalk should succeed (error=' .. result.errorName .. ')')
            assert(#result.clientSends == 1,
                'kickEvent should produce exactly one client packet, got '
                .. tostring(#result.clientSends))
            assert(result.clientSends[1].opcode == kickClientOrderEvent,
                string.format(
                    'kickEvent opcode should be KickClientOrderEvent (0x%04X), got 0x%04X',
                    kickClientOrderEvent, result.clientSends[1].opcode))
            assert(result.clientSends[1].targetId == 0x100,
                'kickEvent packet should target the player session, got '
                .. tostring(result.clientSends[1].targetId))
        end)
    end)
end)
