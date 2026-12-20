-----------------------------------
-- Quest: Curious Gorge Goes to the Bazaar
-- Quest ID: 111203
-- Quest Actor: War0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.warrior.CURIOUS_GORGE_GOES_TO_THE_BAZAAR)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.COLLUSION } },
}

return quest
