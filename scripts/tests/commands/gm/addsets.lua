-----------------------------------
-- Spec: GM Job Gear Set Grants
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/equipment.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/data/job_gear_sets.lua')
dofile('scripts/globals/gm_commands.lua')

local function loadCommand()
    local env = setmetatable(
        {
            getItemData = function(itemId)
                if itemId == 0 then
                    return nil
                end

                return { itemId = itemId, category = 'Normal/StandardItem', maxStack = 1 }
            end,
        }, { __index = _G })
    env._G = env

    local function load(path)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    load('scripts/utils/item_lookup.lua')
    return load('scripts/commands/gm/addsets.lua'), env
end

local function makePlayer(result)
    local calls = {}
    local messages = {}
    local player =
    {
        getItemPackage = function(_, location)
            assert(location == bahamut.inventoryLocation.NORMAL, 'sets are granted to the normal package')
            return
            {
                addItems = function(_, itemIds)
                    calls[#calls + 1] = itemIds
                    return result or bahamut.invError.SUCCESS
                end,
            }
        end,
        sendMessage = function(_, messageType, sender, text)
            messages[#messages + 1] = { messageType, sender, text }
        end,
    }
    return player, calls, messages
end

local function hasChat(result, expected)
    -- clientSends and payload are host userdata: index them, do not iterate.
    for sendIndex = 1, #result.clientSends do
        local send = result.clientSends[sendIndex]
        if send.opcode == 0x0003 then
            local text = {}
            for index = 0x25, 0x24 + 0x200 do
                local byte = send.payload[index]
                if not byte or byte == 0 then
                    break
                end

                text[#text + 1] = string.char(byte)
            end

            if table.concat(text) == expected then
                return true
            end
        end
    end

    return false
end

describe('GM addsets', function()
    it('catalogs five artifact pieces per job and no shared slots', function()
        local artifactTotal = 0
        local jobCount = 0
        for jobId in pairs(bahamut.jobName) do
            jobCount = jobCount + 1
            local jobSet = bahamut.jobGearSets[jobId]
            assert(jobSet ~= nil, 'job ' .. jobId .. ' needs a gear set')
            assert(#jobSet.artifact == 5, 'job ' .. jobId .. ' needs five artifact pieces')
            assert(#jobSet.relic == (jobId == bahamut.jobId.PLD and 2 or 1),
                'job ' .. jobId .. ' relic piece count')
            artifactTotal = artifactTotal + #jobSet.artifact

            local slots = {}
            for _, group in ipairs({ jobSet.artifact, jobSet.relic }) do
                for _, piece in ipairs(group) do
                    assert(piece.itemId ~= nil and piece.slot ~= nil, 'every piece names an item and a slot')
                    assert(slots[piece.slot] == nil, 'job ' .. jobId .. ' shares slot ' .. piece.slot)
                    slots[piece.slot] = true
                end
            end
        end

        assert(jobCount == 7, 'the catalog covers the seven jobs')
        assert(artifactTotal == 35, 'the catalog holds the 35 artifact armor rows')
    end)

    it('grants one job by name, abbreviation, or id in one batch', function()
        for _, value in ipairs({ 'Paladin', 'pld', '16' }) do
            local command = loadCommand()
            local player, calls, messages = makePlayer()
            command.onTrigger(player, value)
            local jobSet = bahamut.jobGearSets[bahamut.jobId.PLD]
            assert(#calls == 1, value .. ' must grant in one batch')
            assert(#calls[1] == #jobSet.artifact + #jobSet.relic, value .. ' must grant every piece')
            assert(calls[1][1] == bahamut.item.GALLANT_CORONET, 'the artifact armor comes first')
            assert(calls[1][#calls[1]] == bahamut.item.HOLY_SHIELD, 'Paladin ends with Holy Shield')
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM)
            assert(messages[1][2] == '[addsets] ')
            assert(messages[1][3] == 'Added the Paladin artifact set and relic: 7 items.')
        end
    end)

    it('grants every job in one batch for all', function()
        local command = loadCommand()
        local player, calls, messages = makePlayer()
        command.onTrigger(player, 'ALL')
        assert(#calls == 1 and #calls[1] == 43, 'all must grant 35 armor pieces and 8 relic pieces in one batch')
        assert(messages[1][1] == bahamut.messageType.SYSTEM)
        assert(messages[1][3] == 'Added the artifact sets and relics for 7 jobs: 43 items.')
    end)

    it('rejects a missing, unknown, or base class job with usage and no grant', function()
        for _, value in ipairs({ false, '', 'blue mage', 'GLA', '3', '999' }) do
            local command = loadCommand()
            local player, calls, messages = makePlayer()
            command.onTrigger(player, value or nil)
            assert(#calls == 0, tostring(value) .. ' must not grant')
            assert(#messages == 2, tostring(value) .. ' must report a reason and usage')
            assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][3] == 'Usage: !addsets <job name, abbreviation, or id|all>')
            if value and value ~= '' then
                assert(messages[1][3]:find(value, 1, true), 'the reason must name the rejected input')
            end
        end
    end)

    it('refuses a missing catalog row or an invalid item before granting', function()
        local command, env = loadCommand()
        local paladinSet = bahamut.jobGearSets[bahamut.jobId.PLD]
        bahamut.jobGearSets[bahamut.jobId.PLD] = nil
        local player, calls, messages = makePlayer()
        command.onTrigger(player, 'all')
        command.onTrigger(player, 'PLD')
        bahamut.jobGearSets[bahamut.jobId.PLD] = paladinSet
        assert(#calls == 0, 'a missing catalog row must not grant any job')
        assert(#messages == 2 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][3] == 'No gear set is defined for Paladin.')

        local invalidPlayer, invalidCalls, invalidMessages = makePlayer()
        env.getItemData = function(itemId)
            if itemId ~= bahamut.item.HOLY_SHIELD then
                return { itemId = itemId, category = 'Normal/StandardItem', maxStack = 1 }
            end
        end

        command.onTrigger(invalidPlayer, 'all')
        assert(#invalidCalls == 0, 'an invalid item must stop the whole request')
        assert(invalidMessages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(invalidMessages[1][3] == string.format(
            'The Paladin gear set names unknown item %d.', bahamut.item.HOLY_SHIELD))
    end)

    it('reports a full inventory as a refusal without success text', function()
        local command = loadCommand()
        local player, calls, messages = makePlayer(bahamut.invError.FULL)
        command.onTrigger(player, 'Monk')
        assert(#calls == 1, 'the batch is requested once')
        assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][3] == 'The inventory has no room for 6 items; nothing was added.')
    end)

    it('dispatches through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 3 })
        assert(player:login().succeeded, 'set grant login should succeed')
        for _, step in ipairs(
            {
                { '!addsets Paladin', 'Added the Paladin artifact set and relic: 7 items.' },
                { '!addsets bard',    'Added the Bard artifact set and relic: 6 items.' },
            }) do
            local result = player:sendChat(step[1])
            assert(result.succeeded, step[1] .. ' should dispatch successfully')
            assert(hasChat(result, step[2]), step[1] .. ' should report ' .. step[2])
        end
    end)
end)
