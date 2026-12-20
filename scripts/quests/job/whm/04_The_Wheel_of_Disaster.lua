-----------------------------------
-- Quest: The Wheel of Disaster
-- Quest ID: 111244
-- Quest Actor: Whm0j4
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.whiteMage.THE_WHEEL_OF_DISASTER)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.HOLY } },
}

return quest
