-----------------------------------
-- Quest: A Time to Kill
-- Quest ID: 111262
-- Quest Actor: Blm0j2
-- Wiki: https://bahamut.miraheze.org/wiki/A_Time_to_Kill
-- Seq 0: Lalai sends the Black Mage after Daddy Longlegs in Western Thanalan; journal phase 0
-- Seq 10: the kill is credited and the completion notice is due, or back to Lalai
-- Seq 20: completed; journal phase 1
-----------------------------------

local quest = Quest:new(bahamut.quest.job.blackMage.A_TIME_TO_KILL)

-- Experience and completion are one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv, client_quest_id 111262.
    ['completion:event'] = { exp = 3360 },
    -- Native settlement cannot pay a command, so completion learns this one first.
    -- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
    ['command:learned'] = { commands = { bahamut.action.FREEZE } },
}

local function isOnJob(player)
    return player:getJob() == bahamut.jobId.BLM
end

local function canSettle(player)
    return isOnJob(player) and quest:meetsLevelRequirement(player)
end

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        player:hasCompletedQuest(bahamut.quest.job.blackMage.HEARING_VOICES) and
        canSettle(player)
end

quest.canCompleteQuest = function()
    return false
end

-- The client has one journal instruction, so the kill does not turn the page. INFERRED.
local journalByProg = { [0] = 0, [10] = 0, [20] = 1 }
quest.journalByProg = journalByProg

-- Native settlement cannot pay a command. The grant skips a held one, so a retry is safe.
local function completeHunt(player, activeQuest)
    -- The run and its progress are taken before the wait, so an abandon and
    -- re-add while a scene is open cannot settle the new run.
    local owned = player:getQuest(quest.questId)
    local progFrom = quest:getProg(player)

    -- CALIBRATION: the trigger for this refusal scene is inferred from its text.
    if not canSettle(player) then
        quest:delegate(player, activeQuest, 'processEventChuui2')
        player:endEvent()
        return
    end

    -- Client method: xivl-client-scripts:docs/job-grand-company-event-contracts.md. Its retail
    -- trigger is unknown. INFERRED: it plays as the delegated completion scene.
    quest:delegate(player, activeQuest, 'onJobQuestCompleteSecond')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not canSettle(player) then
        return
    end

    for _, commandId in ipairs(quest.rewards['command:learned'].commands) do
        player:learnCommand(commandId)
    end

    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 20 },
            journal = { phase = journalByProg[20] },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)
end

-- The kill has no client event to carry the scene, so a notice opens one.
quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if bnpcClassId ~= bahamut.bnpcClass.DADDY_LONGLEGS or not isOnJob(player) or quest:getProg(player) ~= 0 then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'daddyLonglegs:defeated',
            prog = { from = 0, to = 10 },
            journal = { phase = journalByProg[10] },
            cause = 'immediate',
        })
    if result == 'applied' then
        quest:kickNoticeDirector(player)
    end
end

quest.onNotice = function(player, activeQuest)
    dismissNowLoadingVeil(player, activeQuest)
    if quest:getProg(player) ~= 10 then
        player:endEvent()
        return
    end

    completeHunt(player, activeQuest)
end

-- Event names: xivl-client-scripts:lua/registry.json (Blm0j2). The job linkpearl is
-- row 31 of xivl-client-data:csv/xtx_npclslist.csv.
local function lalaiOfferOnTrigger()
    return quest:sequence(
        quest:event('processEventLALAIStart'):actor(getStaticActor('Blm0j2')):expect(1),
        quest:lambda(function(player)
            player:addQuest(quest.questId)
            if player:getQuest(quest.questId) == nil then
                return true
            end

            player:grantNpcLinkshell(bahamut.npcLinkshell.LALAI_THE_ABJECT)
            quest:advanceTo(player, 0, 'quest:start')
            return true
        end))
end

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Lalai'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = lalaiOfferOnTrigger,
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

        [bahamut.zone.ULDAH_209] =
        {
            -- INFERRED from the method name: the giver's reminder.
            ['Lalai'] = quest:progressEvent('processEvent000_LALAI'),
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH_209] =
        {
            -- CALIBRATION: the retail recovery for a missed notice is unknown.
            ['Lalai'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = function(player, npc, activeQuest)
                    completeHunt(player, activeQuest)
                end,
            },
        },
    },
}

return quest
