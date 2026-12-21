-----------------------------------
-- Spec: GM Nameplate Badge Toggle
-----------------------------------

local iconGm = 0x00020000

local function textAt(payload, offset, maxLen)
    local out = {}
    for i = 0, maxLen - 1 do
        local byte = payload[offset + i + 1]
        if not byte or byte == 0 then
            break
        end

        out[#out + 1] = string.char(byte)
    end

    return table.concat(out)
end

local function iconWords(sends)
    local words = {}
    for i = 1, #sends do
        local send = sends[i]
        if send.opcode == 0x0145 then
            local p = send.payload
            words[#words + 1] = p[1] + p[2] * 0x100 + p[3] * 0x10000 + p[4] * 0x1000000
        end
    end

    return words
end

describe('GM togglegm command', function()
    it('toggles the persistent badge and tells the caller\'s own client', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 1 })
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'togglegm login should succeed (error=' .. loginResult.errorName .. ')')

        local on = player:sendChat('!togglegm')
        assert(on.succeeded, 'togglegm chat should process (error=' .. on.errorName .. ')')
        local onWords = iconWords(player:drainPendingSessionSends().clientSends)
        assert(#onWords == 1 and onWords[1] == iconGm,
            'enabling should send the GM bit to the caller')
        local confirmed = false
        for i = 1, #on.clientSends do
            local send = on.clientSends[i]
            if send.opcode == 0x0003 and textAt(send.payload, 0x24, 0x100) == 'GM badge enabled for Aldric.' then
                confirmed = true
            end
        end

        assert(confirmed, 'enabling should confirm to the caller')

        local off = player:sendChat('!togglegm')
        assert(off.succeeded, 'second togglegm chat should process (error=' .. off.errorName .. ')')
        local offWords = iconWords(player:drainPendingSessionSends().clientSends)
        assert(#offWords == 1 and offWords[1] == 0,
            'disabling should send an empty status word to the caller')
    end)

    it('is refused below permission 1', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 0 })
        assert(player:login().succeeded, 'togglegm denial login should succeed')

        player:sendChat('!togglegm')
        assert(#iconWords(player:drainPendingSessionSends().clientSends) == 0,
            'a non-GM must not receive a badge')
    end)
end)
