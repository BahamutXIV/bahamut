-----------------------------------
-- Quest: Doing It the Bard Way
-- Quest ID: 111304
-- Quest Actor: Brd0j4
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.bard.DOING_IT_THE_BARD_WAY)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.RAIN_OF_DEATH } },
}

return quest
