-----------------------------------
-- Spec: GM Grand Company Setup
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/globals/gm_commands.lua')

local function fixture()
    local calls = {}
    local messages = {}
    local player =
    {
        gcCurrent = 2,
        gcRankLimsa = 11,
        gcRankGridania = 127,
        gcRankUldah = 0,
        getName = function()
            return 'Caller'
        end,
        setGrandCompany = function(_self, company, rank)
            calls[#calls + 1] = { company, rank }
        end,
        sendMessage = function(_self, kind, sender, message)
            messages[#messages + 1] = { kind, sender, message }
        end,
    }
    local target =
    {
        getName = function()
            return 'Online Player'
        end,
        setGrandCompany = function(_self, company, rank)
            calls[#calls + 1] = { company, rank, 'Online Player' }
        end,
    }
    local env = setmetatable(
        {
            getWorldManager = function()
                return
                {
                    getPCInWorld = function(_self, name)
                        if name == 'Online Player' then
                            return target
                        end
                    end,
                }
            end,
        }, { __index = _G })
    local chunk = assert(loadfile('scripts/commands/gm/setgc.lua'))
    setfenv(chunk, env)
    return chunk(), player, calls, messages
end

describe('GM setgc command', function()
    it('parses numeric and case insensitive company names', function()
        for _, row in ipairs(
            {
                { '3 127',        3, 127 },
                { 'MaElStRoM 11', 1, 11 },
                { 'ADDER 0',      2, 0 },
                { 'flames 51',    3, 51 },
                { '0 0',          0, 0 },
            }) do
            local command, player, calls, messages = fixture()
            command.onTrigger(player, row[1])
            assert(#calls == 1 and calls[1][1] == row[2] and calls[1][2] == row[3])
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM)
        end
    end)

    it('accepts every rank in the enum table', function()
        for rank in pairs(bahamut.grandCompany.rankSealCap) do
            local command, player, calls = fixture()
            command.onTrigger(player, '1 ' .. tostring(rank))
            assert(#calls == 1 and calls[1][2] == rank)
        end
    end)

    it('routes a named online player including spaces', function()
        local command, player, calls, messages = fixture()
        command.onTrigger(player, '  flames 127 Online Player  ')
        assert(#calls == 1 and calls[1][3] == 'Online Player')
        assert(messages[1][3]:find('Online Player', 1, true))
    end)

    it('prints current membership and all three ranks without mutating', function()
        local command, player, calls, messages = fixture()
        command.onTrigger(player)
        assert(#calls == 0 and #messages == 1)
        assert(messages[1][1] == bahamut.messageType.SYSTEM)
        assert(messages[1][3] == 'Company 2; ranks: Maelstrom 11, Adder 127, Flames 0.')
    end)

    it('refuses missing, invalid, fractional and offline inputs with usage', function()
        for _, argument in ipairs(
            {
                '3', '4 127', '-1 127', '1.5 127', 'unknown 127',
                '1 12', '1 -1', '1 11.5', '1 256', '1 nope',
                '0 12', '3 127 Missing Player',
            }) do
            local command, player, calls, messages = fixture()
            command.onTrigger(player, argument)
            assert(#calls == 0 and #messages == 2)
            assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][3]:find('Usage: !setgc', 1, true))
        end
    end)
end)
