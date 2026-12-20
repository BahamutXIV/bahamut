-----------------------------------
-- Test Engine Wiring
-----------------------------------

describe('bahamut_test engine wiring', function()
    local kickClientOrderEvent = 0x012F

    describe('TestPlayer login', function()
        it('drives session-begin + language-code through MapRuntime', function()
            local app = bahamut.test.newApplication()
            local player = app:newPlayer(0x100)
            local result = player:login()
            assert(result.succeeded,
                'login should succeed (error=' .. result.errorName .. ')')
            assert(result.bytesRead > 0, 'login should advance the byte cursor')
        end)
    end)

    describe('TestPlayer kickEvent', function()
        it('emits a KickClientOrderEvent packet targeting the player', function()
            local app = bahamut.test.newApplication()
            local player = app:newPlayer(0x100)
            local loginResult = player:login()
            assert(loginResult.succeeded,
                'pre-kick login should succeed (error=' .. loginResult.errorName .. ')')
            local result = player:kickEvent(0x300, 'noticeEvent', 5, { 0x04, 0x0F })
            assert(result.succeeded,
                'kickEvent should succeed (error=' .. result.errorName .. ')')
            assert(#result.clientSends == 1,
                'kickEvent should produce exactly one client packet, got '
                .. tostring(#result.clientSends))

            local packet = result.clientSends[1]
            assert(packet.opcode == kickClientOrderEvent,
                string.format(
                    'opcode should be KickClientOrderEvent (0x%04X), got 0x%04X',
                    kickClientOrderEvent, packet.opcode))
            assert(packet.targetId == 0x100,
                'packet should target the player session, got '
                .. tostring(packet.targetId))
        end)
    end)
end)
