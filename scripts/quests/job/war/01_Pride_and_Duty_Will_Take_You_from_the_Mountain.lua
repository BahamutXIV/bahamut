-----------------------------------
-- Quest: Pride and Duty (Will Take You from the Mountain)
-- Quest ID: 111201
-- Quest Actor: War0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.VENGEANCE } },
}

return quest
