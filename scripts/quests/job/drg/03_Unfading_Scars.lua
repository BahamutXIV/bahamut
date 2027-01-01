-----------------------------------
-- Quest: Unfading Scars
-- Quest ID: 111323
-- Quest Actor: Drg0j3
-- xivl-client-data:docs/quest-marker-rows.md (quest marker 11226201)
-- Seq 0: Defeat Spitfire in Coerthas Eastern Lowlands as a Dragoon
-- Seq 1: Completed
-- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv (111323)
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.UNFADING_SCARS)

quest.settlement = 'native'

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { exp = 4260 },
    ['command:learned'] = { commands = { bahamut.action.ELUSIVE_JUMP } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player) and
        player:getJob() == bahamut.jobId.DRG and
        player:hasCompletedQuest(bahamut.quest.job.dragoon.LANCE_OF_FURY)
end

quest.canCompleteQuest = function()
    return false
end

quest.phases =
{
    [0] =
    {
        enpcs = { bahamut.enpcClass.ALBERIC },
        markers = { bahamut.journalMarker.unfadingScars.SPITFIRE },
    },
    [1] = {},
}

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if bnpcClassId ~= bahamut.bnpcClass.SPITFIRE or
        player:getZoneId() ~= bahamut.zone.COERTHAS_EASTERN_LOWLANDS or
        player:getJob() ~= bahamut.jobId.DRG or not quest:meetsLevelRequirement(player) or
        not bahamut.quest.isSameRun(quest, player, activeQuest, 0) then
        return
    end

    -- Native settlement cannot grant commands; learning an owned command is idempotent.
    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 0, to = 1 },
            journal = { phase = 1 },
            cause = 'immediate',
            complete = true,
        }, activeQuest)
end

quest.offers =
{
    {
        [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
        {
            ['Alberic'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:offerStep('processEventALBERICStart', 'Drg0j3'),
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS] =
        {
            ['Alberic'] = quest:progressEvent('processEvent000_ALBERICS'),
        },
    },
}

return quest
