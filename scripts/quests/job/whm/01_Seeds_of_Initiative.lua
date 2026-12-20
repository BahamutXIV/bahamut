-----------------------------------
-- Quest: Seeds of Initiative
-- Quest ID: 111241
-- Quest Actor: Whm0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.whiteMage.SEEDS_OF_INITIATIVE)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.PRESENCE_OF_MIND } },
}

return quest
