-----------------------------------
-- Quest: When Sheep Attack
-- Quest ID: 111242
-- Quest Actor: Whm0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.whiteMage.WHEN_SHEEP_ATTACK)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.REGEN } },
}

return quest
