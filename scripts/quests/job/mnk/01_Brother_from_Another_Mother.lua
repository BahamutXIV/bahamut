-----------------------------------
-- Quest: Brother from Another Mother
-- Quest ID: 111221
-- Quest Actor: Mnk0j1
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.monk.BROTHER_FROM_ANOTHER_MOTHER)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.SHOULDER_TACKLE } },
}

return quest
