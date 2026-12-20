-----------------------------------
-- Quest: Fatal Seduction
-- Quest ID: 111325
-- Quest Actor: Drg0j5
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.FATAL_SEDUCTION)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.RING_OF_TALONS } },
}

return quest
