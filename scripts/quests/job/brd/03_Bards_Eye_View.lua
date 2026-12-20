-----------------------------------
-- Quest: Bard's-Eye View
-- Quest ID: 111303
-- Quest Actor: Brd0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.bard.BARDS_EYE_VIEW)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.PAEON_OF_WAR } },
}

return quest
