-----------------------------------
-- Quest: Unfading Scars
-- Quest ID: 111323
-- Quest Actor: Drg0j3
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.UNFADING_SCARS)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.ELUSIVE_JUMP } },
}

return quest
