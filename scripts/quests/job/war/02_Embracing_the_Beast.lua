-----------------------------------
-- Quest: Embracing the Beast
-- Quest ID: 111202
-- Quest Actor: War0j2
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.warrior.EMBRACING_THE_BEAST)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.ANTAGONIZE } },
}

return quest
