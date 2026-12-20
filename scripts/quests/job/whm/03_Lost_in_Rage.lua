-----------------------------------
-- Quest: Lost in Rage
-- Quest ID: 111243
-- Quest Actor: Whm0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.whiteMage.LOST_IN_RAGE)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.ESUNA } },
}

return quest
