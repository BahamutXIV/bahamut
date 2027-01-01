-----------------------------------
-- Spec: GM Job Action Grants
-----------------------------------

dofile('scripts/enum/message_type.lua')

local questFiles =
{
    'blm/01_Hearing_Voices.lua',
    'blm/02_A_Time_to_Kill.lua',
    'blm/03_International_Relations.lua',
    'blm/04_The_Voidgate_Breathes_Gloomy.lua',
    'blm/06_Always_Bet_on_Black.lua',
    'brd/01_A_Song_of_Bards_and_Bowmen.lua',
    'brd/02_The_Archers_Anthem.lua',
    'brd/03_Bards_Eye_View.lua',
    'brd/04_Doing_It_the_Bard_Way.lua',
    'brd/06_Requiem_for_the_Fallen.lua',
    'drg/01_Eye_of_the_Dragon.lua',
    'drg/02_Lance_of_Fury.lua',
    'drg/03_Unfading_Scars.lua',
    'drg/05_Fatal_Seduction.lua',
    'drg/06_Into_the_Dragons_Maw.lua',
    'mnk/01_Brother_from_Another_Mother.lua',
    'mnk/02_Insulted_Intelligence.lua',
    'mnk/03_The_Pursuit_of_Power.lua',
    'mnk/04_Good_Vibrations.lua',
    'mnk/06_Return_of_the_King_of_Ruin.lua',
    'pld/01_Paladins_Pledge.lua',
    'pld/02_Honor_Lost.lua',
    'pld/03_Power_Struggles.lua',
    'pld/05_Parley_on_High_Ground.lua',
    'pld/06_Keeping_the_Oath.lua',
    'war/01_Pride_and_Duty_Will_Take_You_from_the_Mountain.lua',
    'war/02_Embracing_the_Beast.lua',
    'war/03_Curious_Gorge_Goes_to_the_Bazaar.lua',
    'war/05_Proof_is_in_the_Pudding.lua',
    'war/06_How_to_Quit_You.lua',
    'whm/01_Seeds_of_Initiative.lua',
    'whm/02_When_Sheep_Attack.lua',
    'whm/03_Lost_in_Rage.lua',
    'whm/04_The_Wheel_of_Disaster.lua',
    'whm/06_The_Chorus_of_Cataclysm.lua',
}

local function loadCommand()
    local env = setmetatable(
        {
            bahamut = { messageType = bahamut.messageType, nameKey = bahamut.nameKey },
            Quest = false,
        }, { __index = _G })
    env._G = env

    local function load(path)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    load('scripts/enum/action.lua')
    load('scripts/enum/class_name.lua')
    load('scripts/enum/quest.lua')
    -- A full quest file names these enums and helpers as it loads.
    load('scripts/enum/zone.lua')
    load('scripts/enum/item.lua')
    load('scripts/enum/enpc_class.lua')
    load('scripts/enum/npc_linkshell.lua')
    load('scripts/enum/quest_icon.lua')
    load('scripts/enum/quest_graphic.lua')
    load('scripts/enum/journal_marker.lua')
    load('scripts/enum/inventory_location.lua')
    load('scripts/globals/interaction/quest.lua')
    load('scripts/globals/interaction/quest_scene.lua')
    -- An offer names its tier. The dispatcher that owns the enum is not loaded.
    env.bahamut.questPriority = bahamut.questPriority
    -- Route dispatch is not under test.
    env.Quest.progressEvent = function() return {} end
    env.bahamut.questPriority = bahamut.questPriority
    load('scripts/globals/gm_commands.lua')
    for _, path in ipairs(questFiles) do
        load('scripts/quests/job/' .. path)
    end

    return load('scripts/commands/gm/addactions.lua'), env
end

local function makePlayer(activeJob)
    local known = {}
    local grants = {}
    local messages = {}
    local placements = {}
    local player =
    {
        -- A job reports its base class from getClass (Black Mage is class 22).
        getClass = function() return activeJob ~= nil and 22 or 0 end,
        getJob = function() return activeJob or 0 end,
        equipAbility = function(_, slot, commandId)
            placements[#placements + 1] = { slot, commandId }
        end,
        hasCommand = function(_, commandId) return known[commandId] == true end,
        learnCommand = function(_, commandId)
            grants[#grants + 1] = commandId
            known[commandId] = true
        end,
        sendMessage = function(_, messageType, sender, text)
            messages[#messages + 1] = { messageType, sender, text }
        end,
    }
    return player, known, grants, messages, placements
end

local function blackMageActions(env)
    local action = env.bahamut.action
    return
    {
        [action.CONVERT] = true,
        [action.FREEZE] = true,
        [action.FLARE] = true,
        [action.SLEEPGA] = true,
        [action.BURST] = true,
    }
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

describe('GM addactions', function()
    it('learns all 35 declared job actions without quest operations', function()
        for _, argument in ipairs({ false, '' }) do
            local command, env = loadCommand()
            local player, known, grants, messages = makePlayer()
            command.onTrigger(player, argument or nil)
            assert(#grants == 35, 'an omitted job must grant all 35 actions')
            local expectedCount = 0
            for _, quest in pairs(env.bahamut.quest._byQuestId) do
                for _, reward in pairs(quest.rewards) do
                    for _, commandId in ipairs(reward.commands or {}) do
                        assert(known[commandId], 'missing quest action ' .. commandId)
                        expectedCount = expectedCount + 1
                    end
                end
            end

            assert(expectedCount == 35, 'the loaded quest fixture must cover 35 actions')
            assert(#messages == 1 and messages[1][1] == bahamut.messageType.SYSTEM)
            assert(messages[1][2] == '[addactions] ')
            assert(messages[1][3] == 'Granted 35 job actions; 0 already known.')
        end
    end)

    it('limits names, abbreviations, and ids to exactly the selected five actions', function()
        for _, value in ipairs({ 'Black Mage', 'blm', '26', 'black_mage' }) do
            local command, env = loadCommand()
            local player, known, grants, messages = makePlayer()
            command.onTrigger(player, value)
            local expected = blackMageActions(env)
            assert(#grants == 5, value .. ' must grant exactly five actions')
            for commandId in pairs(known) do
                assert(expected[commandId], value .. ' must not grant another job action')
            end

            for commandId in pairs(expected) do
                assert(known[commandId], value .. ' must grant action ' .. commandId)
            end

            assert(messages[1][3] == 'Granted 5 job actions; 0 already known.')
        end
    end)

    it('reads action membership from the current loaded quest rewards', function()
        local command, env = loadCommand()
        local quest = env.Quest.getByQuestId(env.bahamut.quest.job.blackMage.HEARING_VOICES)
        quest.rewards['command:learned'].commands = {}
        local player, known, grants, messages = makePlayer()
        command.onTrigger(player, 'BLM')
        assert(#grants == 4 and not known[env.bahamut.action.CONVERT],
            'changing a loaded reward must change the actions granted')
        assert(messages[1][3] == 'Granted 4 job actions; 0 already known.')
    end)

    it('places learned actions on the hotbar only for the active job', function()
        local command, env = loadCommand()
        local player, known, grants, messages, placements = makePlayer(26)
        command.onTrigger(player, 'BLM')
        local expected = blackMageActions(env)
        assert(#placements == 5, 'the active job must have its five new actions placed')
        for _, placement in ipairs(placements) do
            assert(placement[1] == 0, 'placement must take the first open slot')
            assert(expected[placement[2]], 'only the active job actions may be placed')
        end

        assert(messages[1][3] == 'Granted 5 job actions; 0 already known. Requested 5 hotbar placements; rerun to retry any the game reports as not placed.')
        command.onTrigger(player, 'BLM')
        assert(#placements == 10, 'a rerun must request known active job actions again, in case the bar was full')
        assert(#grants == 5, 'a rerun must not learn known actions again')

        local otherCommand = loadCommand()
        local otherPlayer, _, _, otherMessages, otherPlacements = makePlayer(17)
        otherCommand.onTrigger(otherPlayer, 'BLM')
        assert(#otherPlacements == 0, 'actions of another job must not be placed')
        assert(otherMessages[1][3] == 'Granted 5 job actions; 0 already known.')
    end)

    it('skips known actions and reports a replay as zero grants', function()
        local command, env = loadCommand()
        local player, known, grants, messages = makePlayer()
        known[env.bahamut.action.CONVERT] = true
        command.onTrigger(player, 'BLM')
        assert(#grants == 4, 'a known action must not call learnCommand again')
        assert(messages[1][3] == 'Granted 4 job actions; 1 already known.')
        command.onTrigger(player, 'BLM')
        assert(#grants == 4, 'repeating a job grant must not call learnCommand again')
        assert(messages[2][3] == 'Granted 0 job actions; 5 already known.')
        command.onTrigger(player)
        assert(#grants == 34, 'an all-job grant must skip the five known job actions')
        assert(messages[3][3] == 'Granted 30 job actions; 5 already known.')
        command.onTrigger(player)
        assert(#grants == 34, 'repeating all-job grants must not call learnCommand again')
        assert(messages[4][3] == 'Granted 0 job actions; 35 already known.')
    end)

    it('rejects unknown jobs and base classes with usage and no grants', function()
        for _, value in ipairs({ 'blue mage', '999', '26.5', 'GLA', 'Gladiator', '3' }) do
            local command = loadCommand()
            local player, known, grants, messages = makePlayer()
            command.onTrigger(player, value)
            assert(#grants == 0 and next(known) == nil, value .. ' must not grant actions')
            assert(#messages == 2, value .. ' must report a reason and usage')
            assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[2][1] == bahamut.messageType.SYSTEM_ERROR)
            assert(messages[1][2] == '[addactions] ' and messages[2][2] == '[addactions] ')
            assert(messages[1][3]:find(value, 1, true), 'the reason must name the rejected input')
            assert(messages[2][3] == 'Usage: !addactions [job name, abbreviation, or id]')
        end
    end)

    it('dispatches grants and skips learned actions through the real Lua host', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 3 })
        assert(player:login().succeeded, 'job action grant login should succeed')
        for _, step in ipairs(
            {
                { '!addactions Black Mage', 'Granted 5 job actions; 0 already known.' },
                { '!addactions blm',        'Granted 0 job actions; 5 already known.' },
                { '!addactions',            'Granted 30 job actions; 5 already known.' },
                { '!addactions',            'Granted 0 job actions; 35 already known.' },
            }) do
            local result = player:sendChat(step[1])
            assert(result.succeeded, step[1] .. ' should dispatch successfully')
            assert(hasChat(result, step[2]), step[1] .. ' should report ' .. step[2])
        end
    end)
end)
