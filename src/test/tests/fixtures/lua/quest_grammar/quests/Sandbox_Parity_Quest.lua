-- Fixture: a side quest written in the converted grammar - declaration
-- literals, player-form flags, a completion shorthand and enum references. The
-- entity-sandbox parity spec loads it; no retail beat is modelled here, and
-- the borrowed quest id only proves the enum resolves inside the sandbox.
local quest = Quest:new(bahamut.quest.side.THE_USUAL_SUSPECT, 'Quest/QuestDirectorEtc5u1')

quest.flags =
{
    MetTheBroker = 0,
    ToldTheTale = 1,
}

-- The instance declarations a quest with a content surface writes; the sandbox
-- fills their framework defaults the way a declaration consumer does.
quest.openingTutorial =
{
    finalEvent = 'processEventFixture002',
}

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CECILIA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.courtInTheSands.MOMODI },
    },
}

local tellTheTale = quest:transition(
    {
        milestone = 'fixture:told',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

quest.offers =
{
    -- The broker calls the player over before the quest is taken
    {
        [bahamut.zone.ULDAH] =
        {
            ['Broker'] = quest:progressEvent('processEventFixture000'),
        },
    },
}

quest.sections =
{
    -- The broker hears the tale once the meeting is behind the player
    {
        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, 'MetTheBroker')
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Broker'] = quest:progressEvent('processEventFixture001'),

            onFinish =
            {
                ['processEventFixture001'] = quest:setFlagAction('MetTheBroker'),
            },
        },
    },
}

quest.onEventStarted = function(player)
    local ownedQuest = player:getQuest(quest.questId)
    quest:setFlag(player, 'ToldTheTale', true)
    bahamut.quest.armCompletion(player, ownedQuest, 'coroutineComplete')
    tellTheTale(player)
    quest:updateENpcs(player)
    player:endEvent()
end

return quest
