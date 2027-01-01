-----------------------------------
-- Quest: Lance of Fury
-- Quest ID: 111322
-- Quest Actor: Drg0j2
-- Wiki: https://wikiwiki.jp/ff14n/旧データ/クエスト/ジョブクエスト/竜騎士
-- Seq 0: Defeat Bomb Baron in Cassiopeia Hollow as a Dragoon
-- Seq 1: Completed
-- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv (111322)
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.LANCE_OF_FURY)

quest.settlement = 'native'

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['quest:start'] = { npcLinkshells = { bahamut.npcLinkshell.SER_ALBERIC_BALE } },
    ['completion:event'] = { exp = 3360 },
    ['command:learned'] = { commands = { bahamut.action.DISEMBOWEL } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and quest:meetsLevelRequirement(player) and
        player:getJob() == bahamut.jobId.DRG and
        player:hasCompletedQuest(bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON)
end

quest.canCompleteQuest = function()
    return false
end

quest.phases =
{
    [0] =
    {
        enpcs = { bahamut.enpcClass.ALBERIC },
        markers = { bahamut.journalMarker.lanceOfFury.HUNT_AREA },
    },
    [1] = {},
}

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if bnpcClassId ~= bahamut.bnpcClass.BOMB_BARON or
        player:getZoneId() ~= bahamut.zone.CASSIOPEIA_HOLLOW or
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
                onTrigger = quest:offerStep('processEventALBERICStart', 'Drg0j2'),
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
