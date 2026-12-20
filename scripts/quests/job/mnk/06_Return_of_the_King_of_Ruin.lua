-----------------------------------
-- Quest: Return of the King...of Ruin
-- Quest ID: 111226
-- Quest Actor: Mnk0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.monk.RETURN_OF_THE_KINGOF_RUIN)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.HUNDRED_FISTS } },
}

return quest
