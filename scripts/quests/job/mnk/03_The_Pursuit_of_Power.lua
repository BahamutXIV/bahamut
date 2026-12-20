-----------------------------------
-- Quest: The Pursuit of Power
-- Quest ID: 111223
-- Quest Actor: Mnk0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.monk.THE_PURSUIT_OF_POWER)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.FISTS_OF_WIND } },
}

return quest
