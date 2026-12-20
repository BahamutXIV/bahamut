-----------------------------------
-- Quest: A Time to Kill
-- Quest ID: 111262
-- Quest Actor: Blm0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.blackMage.A_TIME_TO_KILL)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.FREEZE } },
}

return quest
