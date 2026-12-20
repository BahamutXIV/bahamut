-----------------------------------
-- Quest: Into the Dragon's Maw
-- Quest ID: 111326
-- Quest Actor: Drg0j6
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.job.dragoon.INTO_THE_DRAGONS_MAW)

-- Reward owner: xivl-decomp:docs/script/job-action-grants.md.
quest.rewards =
{
    ['completion:event'] = { commands = { bahamut.action.DRAGONFIRE_DIVE } },
}

return quest
