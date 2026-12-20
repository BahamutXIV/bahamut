-----------------------------------
-- Quest: How to Quit You
-- Quest ID: 111206
-- Quest Actor: War0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.warrior.HOW_TO_QUIT_YOU)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.MIGHTY_STRIKES } },
}

return quest
