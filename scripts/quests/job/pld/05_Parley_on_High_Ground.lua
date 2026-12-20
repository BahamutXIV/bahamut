-----------------------------------
-- Quest: Parley on High Ground
-- Quest ID: 111285
-- Quest Actor: Pld0j5
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.paladin.PARLEY_ON_HIGH_GROUND)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.SPIRITS_WITHIN } },
}

return quest
