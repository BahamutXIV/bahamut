-----------------------------------
-- Spec: GM Command Registry
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/weather.lua')
dofile('scripts/globals/gm_commands.lua')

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

local function helpLines(clientSends)
    local lines = {}
    for i = 1, #clientSends do
        local send = clientSends[i]
        if send.opcode == 0x0003 then
            lines[#lines + 1] = textAt(send.payload, 0x24, 0x100)
        end
    end

    return lines
end

-- A listed content module may add commands from its own folder; only core
-- commands have a file under scripts/commands/gm/.
local function isCoreCommand(name)
    return loadfile('scripts/commands/gm/' .. name .. '.lua') ~= nil
end

local function loadCommand(name)
    local path = 'scripts/commands/gm/' .. name .. '.lua'
    local chunk, err = loadfile(path)
    assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
    -- Metadata only: the encounter modules ifrit and garuda require stay unloaded.
    setfenv(chunk, setmetatable({ require = function() end }, { __index = _G }))
    return chunk()
end

local function gmHelpLines(gmLevel)
    local app = bahamut.test.newApplication()
    local player = app:newPlayer({ sessionId = 0x100, gmLevel = gmLevel })
    local loginResult = player:login()
    assert(loginResult.succeeded,
        'real GM registry login should succeed (error=' .. loginResult.errorName .. ')')

    local helpResult = player:sendChat('!help')
    assert(helpResult.succeeded,
        'real GM registry !help should process (error=' .. helpResult.errorName .. ')')

    return helpLines(helpResult.clientSends)
end

describe('GM command registry', function()
    it('registers each command with the parameters its file declares', function()
        local lines = gmHelpLines(5)
        assert(#lines > 0, 'real GM registry !help should list commands')
        for _, line in ipairs(lines) do
            local name, parameters = line:match('^!(%S+)%s*(.*)$')
            assert(name, 'unreadable help line: ' .. line)
            if isCoreCommand(name) then
                assert(loadCommand(name).cmdprops.parameters == parameters,
                    name .. ' should be registered with the parameters its file declares, got "' .. parameters .. '"')
            end
        end
    end)

    it('offers an ordinary player only !return', function()
        local core = {}
        for _, line in ipairs(gmHelpLines(0)) do
            if isCoreCommand(line:match('^!(%S+)')) then
                core[#core + 1] = line
            end
        end

        assert(#core == 1 and core[1] == '!return s', 'got ' .. table.concat(core, ', '))
    end)

    it('lists the registered commands in sorted order', function()
        local lines = gmHelpLines(5)
        assert(#lines > 0, 'real GM registry !help should list commands')

        local seen = {}
        local previous = ''
        for _, line in ipairs(lines) do
            seen[line] = true
            local name = line:match('^!(%S+)')
            assert(name > previous, '!help should list ' .. name .. ' after ' .. previous)
            previous = name
        end

        assert(seen['!pos s'], '!help should list !pos')
        assert(seen['!zone rs'], '!help should list !zone')
    end)
end)
