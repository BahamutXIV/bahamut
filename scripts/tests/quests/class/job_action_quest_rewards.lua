-----------------------------------
-- Spec: Job action quest rewards
-----------------------------------

dofile('scripts/enum/action.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/inv_error.lua')

local unpackRow = table.unpack or unpack

describe('job action quest rewards', function()
    local savedReward
    local savedDefinitions

    before_each(function()
        savedReward = bahamut.questReward
        savedDefinitions = {}
        bahamut.questReward = {}
        dofile('scripts/globals/interaction/quest_rewards.lua')
    end)

    after_each(function()
        bahamut.questReward = savedReward
        for questId, definition in pairs(savedDefinitions) do
            bahamut.quest._byQuestId[questId] = definition or nil
        end
    end)

    -- Independent quest/action expectations: xivl-decomp:docs/script/job-action-grants.md.
    local rewards =
    {
        { 111281, 27146, 'scripts/quests/job/pld/01_Paladins_Pledge.lua' },
        { 111282, 27147, 'scripts/quests/job/pld/02_Honor_Lost.lua' },
        { 111286, 27148, 'scripts/quests/job/pld/06_Keeping_the_Oath.lua' },
        { 111283, 27149, 'scripts/quests/job/pld/03_Power_Struggles.lua' },
        { 111285, 27159, 'scripts/quests/job/pld/05_Parley_on_High_Ground.lua' },
        { 111201, 27186, 'scripts/quests/job/war/01_Pride_and_Duty_Will_Take_You_from_the_Mountain.lua' },
        { 111202, 27187, 'scripts/quests/job/war/02_Embracing_the_Beast.lua' },
        { 111203, 27188, 'scripts/quests/job/war/03_Curious_Gorge_Goes_to_the_Bazaar.lua' },
        { 111206, 27189, 'scripts/quests/job/war/06_How_to_Quit_You.lua' },
        { 111205, 27192, 'scripts/quests/job/war/05_Proof_is_in_the_Pudding.lua' },
        { 111226, 27106, 'scripts/quests/job/mnk/06_Return_of_the_King_of_Ruin.lua' },
        { 111222, 27107, 'scripts/quests/job/mnk/02_Insulted_Intelligence.lua' },
        { 111221, 27108, 'scripts/quests/job/mnk/01_Brother_from_Another_Mother.lua' },
        { 111223, 27109, 'scripts/quests/job/mnk/03_The_Pursuit_of_Power.lua' },
        { 111224, 27118, 'scripts/quests/job/mnk/04_Good_Vibrations.lua' },
        { 111321, 27266, 'scripts/quests/job/drg/01_Eye_of_the_Dragon.lua' },
        { 111323, 27267, 'scripts/quests/job/drg/03_Unfading_Scars.lua' },
        { 111326, 27268, 'scripts/quests/job/drg/06_Into_the_Dragons_Maw.lua' },
        { 111322, 27272, 'scripts/quests/job/drg/02_Lance_of_Fury.lua' },
        { 111325, 27277, 'scripts/quests/job/drg/05_Fatal_Seduction.lua' },
        { 111306, 27227, 'scripts/quests/job/brd/06_Requiem_for_the_Fallen.lua' },
        { 111304, 27232, 'scripts/quests/job/brd/04_Doing_It_the_Bard_Way.lua' },
        { 111301, 27237, 'scripts/quests/job/brd/01_A_Song_of_Bards_and_Bowmen.lua' },
        { 111303, 27238, 'scripts/quests/job/brd/03_Bards_Eye_View.lua' },
        { 111302, 27239, 'scripts/quests/job/brd/02_The_Archers_Anthem.lua' },
        { 111241, 27344, 'scripts/quests/job/whm/01_Seeds_of_Initiative.lua' },
        { 111246, 27345, 'scripts/quests/job/whm/06_The_Chorus_of_Cataclysm.lua' },
        { 111243, 27357, 'scripts/quests/job/whm/03_Lost_in_Rage.lua' },
        { 111242, 27358, 'scripts/quests/job/whm/02_When_Sheep_Attack.lua' },
        { 111244, 27359, 'scripts/quests/job/whm/04_The_Wheel_of_Disaster.lua' },
        { 111261, 27305, 'scripts/quests/job/blm/01_Hearing_Voices.lua' },
        { 111266, 27316, 'scripts/quests/job/blm/06_Always_Bet_on_Black.lua' },
        { 111264, 27317, 'scripts/quests/job/blm/04_The_Voidgate_Breathes_Gloomy.lua' },
        { 111263, 27318, 'scripts/quests/job/blm/03_International_Relations.lua' },
        { 111262, 27319, 'scripts/quests/job/blm/02_A_Time_to_Kill.lua' },
    }

    it('grants exactly the declared action once for each of the 35 quest completions', function()
        for _, row in ipairs(rewards) do
            local questId, commandId, path = unpackRow(row)
            savedDefinitions[questId] = bahamut.quest._byQuestId[questId] or false
            local quest = dofile(path)
            local context = 'quest ' .. questId .. ', command ' .. commandId
            assert(quest and quest.questId == questId, context .. ': wrong reward owner')
            local declared = quest.rewards['completion:event'].commands
            assert(#declared == 1 and declared[1] == commandId, context .. ': wrong command reward')

            local vars = {}
            local grants = {}
            local completed = false
            local owned =
            {
                transition = function(_, spec)
                    if vars.milestone then
                        return 'alreadyApplied'
                    end

                    vars.milestone = true
                    vars.prog = spec.prog.to
                    return 'applied'
                end,
            }
            local player =
            {
                getQuest = function(_, requestedId)
                    assert(requestedId == questId, context .. ': wrong owned quest lookup')
                    return owned
                end,
                getCharVar = function(_, name)
                    if name == 'Quest[' .. questId .. ']Prog' then
                        return vars.prog or 0
                    end

                    return vars.milestone and 1 or 0
                end,
                hasQuest = function() return not completed end,
                hasCompletedQuest = function() return completed end,
                completeQuest = function(_, requestedId)
                    assert(requestedId == questId, context .. ': wrong completed quest')
                    completed = true
                    return true
                end,
                learnCommand = function(_, actionId)
                    grants[#grants + 1] = actionId
                end,
            }
            local completion =
            {
                milestone = 'completion:event',
                prog = { from = 0, to = 1 },
                cause = 'immediate',
                complete = true,
            }
            assert(quest:transition(player, completion) == 'applied' and completed,
                context .. ': completion did not apply')
            assert(#grants == 1 and grants[1] == commandId,
                context .. ': completion must grant only its evidence action')
            assert(quest:transition(player, completion) == 'alreadyApplied' and #grants == 1,
                context .. ': completion replay granted again')
        end
    end)
end)
