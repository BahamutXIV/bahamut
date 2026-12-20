-----------------------------------
-- Quest: Insulted Intelligence
-- Quest ID: 111222
-- Quest Actor: Mnk0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.monk.INSULTED_INTELLIGENCE)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.SPINNING_HEEL } },
}

return quest
