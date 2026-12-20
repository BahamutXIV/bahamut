-----------------------------------
-- Quest: Paladin's Pledge
-- Quest ID: 111281
-- Quest Actor: Pld0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.PALADINS_PLEDGE)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.COVER } },
}

return quest
